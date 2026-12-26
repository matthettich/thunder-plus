// H7 (Windows): the PC's MIDI, plain WinMM (U36-SPEC decision 9a) behind MidiBackend (midi_backend.h). Plain C++ over winmm.dll's C API. UNVERIFIED without hardware: CI compiles it and runs a smoke test against
// whatever the runner has (the "Microsoft GS Wavetable Synth" output); the owner's PC and a MIDI device test the rest. Design and decisions: docs/port/WINMM-NOTES.md.
//   PORTS     outputs = midiOut devices, inputs = midiIn devices. WinMM's index changes on every hot-plug and its names are cut to 31 characters, so the KEY is not the index: midi_slots.h makes it from (name, occurrence
//             of the name) and the index is looked up again at open time. The page's ids are "n:" + the name (midi_registry.h).
//   OUT       one handle per output (midiOutOpen, CALLBACK_NULL). send() runs on tpa::MidiHost's sender thread only (never real-time): midiOutShortMsg for channel / system messages, prepare + midiOutLongMsg for SysEx
//             (waited to completion, then unprepared). WinMM has no send time: outputStamped() is false, so the core hands a message over when it is due and the sender holds it until then (midi_out.h).
//   IN        midiInOpen(CALLBACK_FUNCTION) + midiInStart. THE WinMM CALLBACK (a thread winmm owns) packs the short message into bytes and pushes it into the port's lock-free ring (midi_rx.h) with the host clock
//             at arrival, and does nothing else: no allocation, no lock, no log, no WinMM call. SysEx in is NOT received: the parser drops it anyway (midi_in.h), so no input buffer is ever prepared or queued, which also
//             removes the documented-unsafe midiInAddBuffer-from-the-callback (MIM_LONGDATA never arrives). A reader thread (midi_manager.cpp) does the rest.
//   HOT-PLUG  WinMM has no notification. main_win.cpp forwards WM_DEVICECHANGE (DBT_DEVNODES_CHANGED) to winMmDeviceChanged() (a flag set on the manager); the manager scans every 3 s as well.
//   TIMING    timeBeginPeriod(1) for as long as the backend lives (sender sleeps and Sleep() fallbacks); the sender thread gets MMCSS "Pro Audio" (or THREAD_PRIORITY_TIME_CRITICAL when MMCSS refuses).
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <algorithm>
#include <memory>
#include <windows.h>
#include <mmsystem.h>
#include <avrt.h>

#include <atomic>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

#include "host_clock.h"
#include "midi_backend.h"
#include "midi_slots.h"

namespace tpd {
namespace {

std::string wideToUtf8(const wchar_t* w) {
  if (!w || !*w) return "";
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (n <= 1) return "";
  std::string s((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
  s.resize((size_t)n - 1);
  return s;
}

// The one change handler (the manager's flag-setter) and the one WM_DEVICECHANGE entry point: a plain mutex, taken from the UI thread / the scan thread only (never from a WinMM callback).
std::mutex& handlerMutex() { static std::mutex m; return m; }
std::function<void()>& handlerFn() { static std::function<void()> f; return f; }

// The bytes of a short message by its status byte (channel messages: 0xC0 and 0xD0 have one data byte; system common 0xF1 / 0xF3 one, 0xF2 two; the rest one byte).
inline int shortLen(uint8_t st) {
  if (st < 0x80) return 1;
  if (st < 0xF0) return (st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0 ? 2 : 3;
  switch (st) { case 0xF1: case 0xF3: return 2; case 0xF2: return 3; default: return 1; }
}

// ---- output --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

// Messages dropped because the device stayed busy (MIDIERR_NOTREADY) for longer than the retry allows. Counted on the sender thread; read by winMmBusyDrops().
std::atomic<uint64_t> g_busyDrops{0};

class WinOut : public tpa::PortIo {
 public:
  explicit WinOut(HMIDIOUT h) : h_(h) {}
  ~WinOut() override { if (h_) midiOutClose(h_); }   // no midiOutReset: that is the all-notes-off a PANIC uses (the core has already sent its own note-offs and Stop)
  int send(const uint8_t* b, int len, int64_t) override {   // the sender thread. The time is ignored: WinMM sends now.
    if (len <= 0) return 0;
    if (b[0] != 0xF0 && len <= 3) {
      DWORD m = b[0];
      if (len > 1) m |= (DWORD)b[1] << 8;
      if (len > 2) m |= (DWORD)b[2] << 16;
      MMRESULT r = midiOutShortMsg(h_, m);
      // MIDIERR_NOTREADY: the hardware is busy with other data. BUSY, not gone: tpa::MidiHost treats ANY send() < 0 as the device being gone (sendTo -> -1, counted dropped_gone / send_errors), so
      // a busy port must not return < 0. Retry with Sleep(1) for about 5 ms (the sender thread is not real-time); still busy: drop this one message, return 0 and count it (winMmBusyDrops()).
      if (r == MIDIERR_NOTREADY) {
        const int64_t until = hostNowNs() + 5000000LL;
        while (r == MIDIERR_NOTREADY && hostNowNs() < until) { Sleep(1); r = midiOutShortMsg(h_, m); }
        if (r == MIDIERR_NOTREADY) { g_busyDrops.fetch_add(1, std::memory_order_relaxed); return 0; }
      }
      return r == MMSYSERR_NOERROR ? 0 : -1;   // any other error: the device is gone
    }
    return sendLong(b, len);
  }
 private:
  struct Long { MIDIHDR hdr; std::vector<char> data; };
  int sendLong(const uint8_t* b, int len) {
    std::unique_ptr<Long> own(new Long());   // NAT-033: owned before anything below can throw (the payload assign may std::bad_alloc)
    Long* l = own.get();
    std::memset(&l->hdr, 0, sizeof l->hdr);
    l->data.assign((const char*)b, (const char*)b + len);
    l->hdr.lpData = l->data.data(); l->hdr.dwBufferLength = (DWORD)len; l->hdr.dwBytesRecorded = (DWORD)len;
    if (midiOutPrepareHeader(h_, &l->hdr, sizeof l->hdr) != MMSYSERR_NOERROR) { return -1; }
    int rc = -1;
    MMRESULT lr = midiOutLongMsg(h_, &l->hdr, sizeof l->hdr);
    if (lr == MIDIERR_NOTREADY) {   // busy, not gone (see the short message): retry about 5 ms, then drop this message and count it
      const int64_t until = hostNowNs() + 5000000LL;
      while (lr == MIDIERR_NOTREADY && hostNowNs() < until) { Sleep(1); lr = midiOutLongMsg(h_, &l->hdr, sizeof l->hdr); }
      if (lr == MIDIERR_NOTREADY) { g_busyDrops.fetch_add(1, std::memory_order_relaxed); rc = 0; }
    }
    if (lr == MMSYSERR_NOERROR) {
      // synchronous: the driver clears the buffer when the last byte is out (31250 baud is 0.32 ms a byte; the wait allows 1 ms a byte plus half a second)
      const int64_t until = hostNowNs() + 500000000LL + (int64_t)len * 1000000LL;
      while (!(*(volatile DWORD*)&l->hdr.dwFlags & MHDR_DONE) && hostNowNs() < until) Sleep(1);
      if (*(volatile DWORD*)&l->hdr.dwFlags & MHDR_DONE) rc = 0;
      else midiOutReset(h_);   // never finished: cancel it so the header can be released
    }
    MMRESULT u = MIDIERR_STILLPLAYING;
    for (int i = 0; i < 200 && u == MIDIERR_STILLPLAYING; i++) { u = midiOutUnprepareHeader(h_, &l->hdr, sizeof l->hdr); if (u == MIDIERR_STILLPLAYING) Sleep(1); }
    if (u != MMSYSERR_NOERROR) own.release();   // the driver may still touch it: leaked on purpose (a stuck driver; a few bytes); otherwise `own` frees it here
    return rc;
  }
  HMIDIOUT h_;
};

// ---- input ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

// One open input. Parked (never freed while the backend lives) when it closes: a callback already in flight cannot touch freed memory.
struct InCtx { std::shared_ptr<MidiRxRing> ring; MidiRxRing* r = nullptr; HMIDIIN h = nullptr; };

// THE WinMM INPUT CALLBACK. A thread winmm owns. Short messages only (no SysEx buffer is ever queued): bytes into the ring. Nothing else.
void CALLBACK inProc(HMIDIIN, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR) {
  if (msg != MIM_DATA) return;   // MIM_OPEN / MIM_CLOSE / MIM_ERROR: nothing to do; MIM_LONGDATA cannot arrive (no buffers)
  InCtx* c = reinterpret_cast<InCtx*>(inst);
  if (!c || !c->r) return;
  const uint8_t b[3] = {(uint8_t)(p1 & 0xFF), (uint8_t)((p1 >> 8) & 0xFF), (uint8_t)((p1 >> 16) & 0xFF)};
  c->r->push(hostNowNs(), b, (uint32_t)shortLen(b[0]));   // hostNowNs = one QueryPerformanceCounter read (user mode, no system call): the arrival time, see docs/port/WINMM-NOTES.md
}

// ---- the sender thread's priority (midi_out.cpp calls these on the MIDI sender thread, never the audio thread) ------------------------------------------------------------------------------------------

thread_local HANDLE t_mmcss = nullptr;
void senderEnter() {
  DWORD task = 0;
  t_mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
  if (!t_mmcss) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);   // no MMCSS (the service is off): plain time-critical
}
void senderLeave() { if (t_mmcss) { AvRevertMmThreadCharacteristics(t_mmcss); t_mmcss = nullptr; } }

// ---- the backend -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------

class WinMm : public MidiBackend {
 public:
  WinMm() { timeBeginPeriod(1); }
  ~WinMm() override {
    { std::lock_guard<std::mutex> g(handlerMutex()); handlerFn() = nullptr; }
    std::vector<std::shared_ptr<InCtx>> open;
    { std::lock_guard<std::mutex> g(m_); for (auto& kv : conn_) open.push_back(kv.second); conn_.clear(); }
    for (auto& c : open) stopClose(*c);
    timeEndPeriod(1);
  }
  std::vector<MidiPortScan> listOutputs() override { std::lock_guard<std::mutex> g(m_); return MidiSlotTable::scan(outRows()); }
  std::vector<MidiPortScan> listInputs() override { std::lock_guard<std::mutex> g(m_); return MidiSlotTable::scan(inRows()); }
  std::shared_ptr<tpa::PortIo> openOutput(int64_t key) override {
    int idx;
    { std::lock_guard<std::mutex> g(m_); idx = MidiSlotTable::indexOf(outRows(), key); }   // the index NOW (it moves with hot-plug)
    if (idx < 0) return nullptr;
    HMIDIOUT h = nullptr;
    if (midiOutOpen(&h, (UINT)idx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !h) return nullptr;   // e.g. MMSYSERR_ALLOCATED: another program has the device (WinMM drivers are mostly exclusive)
    // NAT-032: the handle has no owner until the wrapper exists; if its allocation throws, close the handle here and report the ordinary open-failed result (null).
    try { return std::make_shared<WinOut>(h); } catch (...) { midiOutClose(h); return nullptr; }
  }
  bool openInput(int64_t key, std::shared_ptr<MidiRxRing> ring) override {
    int idx;
    { std::lock_guard<std::mutex> g(m_); idx = MidiSlotTable::indexOf(inRows(), key); }
    if (idx < 0) return false;
    auto c = std::make_shared<InCtx>();
    c->ring = std::move(ring); c->r = c->ring.get();
    // NAT-031: the owning map entry is made BEFORE the OS callback is registered, so the only allocation that can throw happens while no callback holds c.get(). Nothing after midiInOpen can throw.
    // m_ is held across the WinMM calls: inProc never takes it, so this cannot deadlock.
    std::lock_guard<std::mutex> g(m_);
    conn_[key] = c;
    HMIDIIN h = nullptr;
    if (midiInOpen(&h, (UINT)idx, (DWORD_PTR)&inProc, (DWORD_PTR)c.get(), CALLBACK_FUNCTION) != MMSYSERR_NOERROR || !h) { conn_.erase(key); return false; }
    c->h = h;
    if (midiInStart(h) != MMSYSERR_NOERROR) { midiInClose(h); c->h = nullptr; conn_.erase(key); return false; }
    return true;
  }
  void closeInput(int64_t key) override {
    std::shared_ptr<InCtx> c;
    { std::lock_guard<std::mutex> g(m_); auto it = conn_.find(key); if (it == conn_.end()) return; c = it->second; parked_.push_back(c); conn_.erase(it); }   // NAT-031: park first (the only call that can throw), then erase (noexcept): a throw leaves the entry connected and owned
    const bool closed = stopClose(*c);   // outside the lock: midiInReset / midiInClose wait for a callback in flight
    // D-10: midiInClose succeeded, so no callback can still hold the context: free it (and its ring) instead of parking it for the whole process. A failed close leaves it parked
    if (closed) { std::lock_guard<std::mutex> g(m_); parked_.erase(std::remove(parked_.begin(), parked_.end(), c), parked_.end()); }
  }
  void setChangeHandler(std::function<void()> f) override { std::lock_guard<std::mutex> g(handlerMutex()); handlerFn() = std::move(f); }
  bool outputStamped() const override { return false; }   // WinMM sends at once: the core tells the sender to hold each message until it is due
  // ticksToNs: the default (identity): the callback already pushes host_clock ns
 private:
  static bool stopClose(InCtx& c) {
    if (!c.h) return true;
    midiInStop(c.h); midiInReset(c.h); const bool closed = midiInClose(c.h) == MMSYSERR_NOERROR;   // no callback after midiInClose returns; the parked context makes a straggler harmless anyway
    c.h = nullptr;
    return closed;
  }
  std::vector<MidiSlotTable::Row> outRows() {   // m_ held
    std::vector<std::string> names; std::vector<int> idx;
    const UINT n = midiOutGetNumDevs();
    for (UINT i = 0; i < n; i++) { MIDIOUTCAPSW c; std::memset(&c, 0, sizeof c); if (midiOutGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) { names.push_back(wideToUtf8(c.szPname)); idx.push_back((int)i); } }
    return fix(outSlots_.match(names), idx);
  }
  std::vector<MidiSlotTable::Row> inRows() {   // m_ held
    std::vector<std::string> names; std::vector<int> idx;
    const UINT n = midiInGetNumDevs();
    for (UINT i = 0; i < n; i++) { MIDIINCAPSW c; std::memset(&c, 0, sizeof c); if (midiInGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) { names.push_back(wideToUtf8(c.szPname)); idx.push_back((int)i); } }
    return fix(inSlots_.match(names), idx);
  }
  // match() numbers rows by position in `names`; a device whose caps failed leaves a gap in the OS indices: put the real OS index back
  static std::vector<MidiSlotTable::Row> fix(std::vector<MidiSlotTable::Row> rows, const std::vector<int>& idx) {
    for (size_t i = 0; i < rows.size() && i < idx.size(); i++) rows[i].index = idx[i];
    return rows;
  }
  std::mutex m_;
  MidiSlotTable outSlots_, inSlots_;
  std::map<int64_t, std::shared_ptr<InCtx>> conn_;
  std::vector<std::shared_ptr<InCtx>> parked_;
};

}  // namespace

uint64_t winMmBusyDrops() { return g_busyDrops.load(std::memory_order_relaxed); }

void winMmDeviceChanged() {
  std::function<void()> f;
  { std::lock_guard<std::mutex> g(handlerMutex()); f = handlerFn(); }
  if (f) f();
}

std::shared_ptr<MidiBackend> makeWinMmBackend() {
  tpa::MidiHost::setSenderThreadHooks(&senderEnter, &senderLeave);
  return std::make_shared<WinMm>();
}

}  // namespace tpd
#endif
