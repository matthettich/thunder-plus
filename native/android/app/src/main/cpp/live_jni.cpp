// N2 H1a: the Android glue of the LIVE host: miniaudio (AAudio) opens the output and calls tpa::LiveEngine::render; JNI entry points for Kotlin's LiveNative (LiveNative.kt).
// Beside the N0 glue (jni.cpp, its own device and its own thunder_core): the two are never started together (Kotlin stops the one before starting the other). Everything with a decision in it
// is in live_engine.cpp / pad_filler.cpp, which a Linux test runs; this file is the part only a phone can run (UNVERIFIED on a device: CI compiles it).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   // 1 Dec: cpu_set_t / CPU_ISSET for sched_getaffinity (the screen-off diagnostics)
#endif
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#include <time.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "a5_xrun.h"
#include "buf_tune.h"
#include "engine_slot.h"
#include "core_mask.h"
#include "floor_policy.h"
#include "jni_guard.h"
#include "live_engine.h"
#include "load_meter.h"
#include "midi_in.h"
#include "midi_out.h"
#include "out_select.h"
#include "miniaudio.h"
#include "pad_block.h"
#include "pad_filler.h"
#include "render_job.h"   // n1/native-render
#include "load_commit.h"
#include "rt_snapshot.h"
#include "songfit.h"
#include "rt/json.h"
#include "thunder/rtlog.h"
#ifdef THUNDER_HAVE_LXR
#include "thunder/lxr_seam.h"
#include "thunder/lxr_module.h"   // the optional drum module (native/lxr): registered once at start
#endif

#define LOG_TAG "ThunderLive"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

struct Live {
  tpa::Slot<tpa::LiveEngine> eng;                    // ANY thread reads it through get() (a copy for the whole call); only start / teardown (g_life) replace it. The MIDI control runner and the MIDI-in sink hold copies too.
  std::atomic<tpa::LiveEngine*> audioEng{nullptr};   // the audio callback's raw pointer: set before the stream starts, cleared after it stopped (the callback takes no lock and copies no shared_ptr)
  ma_device device;
  std::atomic<bool> deviceInit{false};
  void* aaLib = nullptr;
  int32_t (*aaXrun)(void*) = nullptr;
  int32_t (*aaBuf)(void*) = nullptr;
  int32_t (*aaTs)(void*, int32_t, int64_t*, int64_t*) = nullptr;   // H2: the clock map's AAudio pair (read by the audio callback only)
  int64_t (*aaWritten)(void*) = nullptr;
  int32_t (*aaSetBuf)(void*, int32_t) = nullptr;   // F4: the buffer tuner's three AAudio calls (nativeStatus only, under g_dev + rerouteLock)
  int32_t (*aaCap)(void*) = nullptr;
  int32_t (*aaBurst)(void*) = nullptr;
  std::atomic<bool> midiOn{false};     // H2: the MIDI host runs on this engine. Set before the stream starts, cleared after it stopped (the callback reads it plainly)
  std::atomic<int64_t> lastLatNs{-1};   // the latency floor the MIDI host has accepted (set by the poller's tick hook only on rc 0)
  std::atomic<int64_t> pendLatNs{-1};   // the floor nativeStatus wants applied: the poller thread does it (B1: no caller thread waits on the control thread), and retries while it answers BUSY (B5)
  int64_t rev = 0;
  std::vector<int> lastSlots;   // pads the previous project filled (to remove the ones a reload does not fill)
  // H1b: what the page last sent (song.load, kit.load): the texts SongFit and the kit entries read. Guarded by g_life.
  std::shared_ptr<std::string> songText, kitText;
  std::shared_ptr<thunder::JsonDoc> kitDoc;   // parses kitText (its Json refers into it: both live as long as this)
  double bpm = 120, lpb = 4;
  bool vtrk = false;   // "a kit slot per track", the last song's vars.vtrk (off before the first): what the kit's pads are filled with
  std::shared_ptr<tpa::PendingLoad> pendSong, pendKit;   // NAT-021: a song / kit load that timed out RUNNING (-1001): promoted into the cache above once its task says it published. Guarded by g_life.
};
Live g;
std::mutex g_dev;    // the ma_device fields other threads read (sample rate, the AAudio stream pointer, its state): held by start / teardown / reopen around init, start and uninit; the ANY-thread readers (status, stream state) only TRY it and skip a round while the stream is rebuilt
std::mutex g_life;   // start / shutdown / the state a load reads and writes: short holds ONLY. A load does NOT hold it across renderPads or the engine call (a shutdown must not wait 20 s behind a load): ANR fix 25 Nov
// NAT-021: promote a load that timed out running (-1001) and then published. g_life held. Mirrors tpd::LiveHost::resolvePendingLocked (desktop/shared/live_host.cpp).
void resolvePendingLocked() {
  if (g.pendSong && g.pendSong->published.load()) { g.songText = g.pendSong->songText; g.bpm = g.pendSong->bpm; g.lpb = g.pendSong->lpb; g.vtrk = g.pendSong->vtrk; g.pendSong.reset(); }
  if (g.pendKit && g.pendKit->published.load()) {
    g.kitText = g.pendKit->kitText; g.kitDoc = g.pendKit->kitDoc;
    if (g.pendKit->padSlot < 0) g.lastSlots = g.pendKit->slots; else tpa::padSlotUpdate(g.lastSlots, g.pendKit->padSlot, g.pendKit->rendered, true);
    g.pendKit.reset();
  }
}
// The setting a fill uses now: a song load still running (NAT-021) is ahead of it in the control queue. g_life held.
tpa::TrackSlots trackSlotsLocked() { return (g.pendSong ? g.pendSong->vtrk : g.vtrk) ? tpa::TrackSlots::On : tpa::TrackSlots::Off; }
std::mutex g_loadM;  // the three loads (project / song / kit) run one at a time, as g_life made them before; shutdown never takes it
rtlog g_lrt;         // A5's clock-drift logger on the live callback. Written by the AUDIO CALLBACK only while a stream runs (NAT-036): another thread asks for a reset with g_lrtReset and the callback does it
std::atomic<bool> g_lrtReset{false};   // NAT-036: a reset is wanted; the callback performs it at its next start, then clears this (reset first, clear after: a snapshot reads `pending` until the logger is whole again)
std::atomic<int> g_lrtSr{0};           // the logger's sample rate for the snapshot text (g_lrt.sample_rate itself is the callback's)
tpa::XrunGate g_xrun;   // the stream's xrun count since the A5 run began: fed to g_lrt by the status poll (verify-n2 F2)
std::atomic<double> g_loadAvg{0.0}; std::atomic<int> g_cbFrames{0};   // F4b: the AVERAGE load (no peak hold) and the last callback's size, for the tuner line
std::atomic<int> g_cbMax{0};   // F4d: the largest callback of this stream (the callback raises it, the tuner zeroes it on a new stream): the buffer must hold two of THESE, whatever the burst is
std::atomic<double> g_load{0.0};   // CORE-BRIDGE 7 G9: the callback's time over its period, peak-held with decay (written by the audio thread, read by Kotlin)

// F4 (docs/port/SCREENOFF-NOTES.md): the output buffer tuner. The low-latency stream opens near its minimum (about 2 bursts) and nothing grew it: the first real native run on the Fold (28 Nov,
// ELECTRO, 40 pads) counted 12 234 xruns. nativeStatus (the session poller, every 500 ms) sets a safer start size once per stream, then grows it by one burst in each round where AAudio counted new
// xruns, up to a cap (and the stream's capacity). It never shrinks during a stream. Not the audio thread: AAudioStream_setBufferSizeInFrames is documented as callable while the stream runs.
// State: only nativeStatus writes `stream` / `lastX` (under g_dev + rerouteLock); the display copies are atomics.
constexpr ma_uint32 kCallbackMs = 16;   // F4c: the forced callback size, used only when kForceCallback
// F4d step 2 (28 Nov): back to AAudio's own burst-sized callbacks on the low-latency profile, with the ADPF hint (step 1) raising the clock and the tuner below still growing the
// BUFFER on xruns. F4c's forced 16 ms callbacks (true here) stay one switch away: 768 fr still counted 1 980 xruns, so the size alone was not the fix.
constexpr bool kForceCallback = false;
// F4d (29 Nov): noFixedSizedCallback. Without it miniaudio puts its own intermediary buffer between AAudio and dataCallback, sized periodSizeInFrames; with no period asked for, the AAudio backend
// reports period = the stream's whole CAPACITY (getFramesPerDataCallback answers 0), so dataCallback was asked for 1536 frames once every 16 bursts, inside one 2 ms burst callback: 32 ms of
// audio to render before a 30 ms buffer ran dry. That, not the engine, was the Fold's "callback 1536 fr", the xruns of every run since F4, and a load figure measured against a 32 ms period.
// With it the callback gets exactly what AAudio asks for (the burst on the low-latency path; any size: LiveEngine::render takes what comes).
// n1/android-devices (dev.open): the output the page chose, set by nativeSetOutput (Kotlin: OutDevices) before nativeStart / nativeReopenStream, read under g_life. g_wantOutId is an AAudio device id
// (AudioDeviceInfo.id; 0 = the system default); g_wantBuf the callback size in frames (0 = AAudio's own burst); g_wantSr the rate nativeStart opens at (0 = the device's own). g_openOutId is the id that really
// opened; g_outFell is set when the wanted device did not open and the default did (the want is then reset to the default; Kotlin keeps the SAVED choice and says so to the page, nativeOutState takes the flag).
std::atomic<int32_t> g_wantOutId{0}, g_openOutId{0}, g_outFellFrom{0};
std::atomic<int> g_wantBuf{0}, g_wantSr{0};
std::atomic<bool> g_outFell{false};

inline void applyCallbackSize(ma_device_config& cfg) {
  cfg.performanceProfile = ma_performance_profile_low_latency;
  cfg.noFixedSizedCallback = MA_TRUE;
  const tpa::OutPeriod op = tpa::outPeriod(g_wantBuf.load());   // the page's buf (dev.open): forced callbacks of that size; 0 keeps the F4d default
  if (op.forced) { cfg.periodSizeInFrames = op.frames; cfg.periods = op.periods; cfg.aaudio.allowSetBufferCapacity = MA_TRUE; return; }
  if (!kForceCallback) return;
  cfg.periodSizeInMilliseconds = kCallbackMs; cfg.periods = 3;
  cfg.aaudio.allowSetBufferCapacity = MA_TRUE;   // miniaudio then sets capacity = period x periods and framesPerDataCallback = period (API > 30 only)
}

// Opens the output: the wanted device first, then the system default (tpa::outTries). Under g_dev; cfg is complete except pDeviceID. true: g.device is initialised (g_openOutId says on which device).
inline bool initOutput(ma_device_config& cfg) {
  int32_t ids[2]; const int32_t want = g_wantOutId.load(); const int n = tpa::outTries(want, ids);
  for (int i = 0; i < n; i++) {
    ma_device_id did; std::memset(&did, 0, sizeof did); did.aaudio = (ma_int32)ids[i];
    cfg.playback.pDeviceID = ids[i] != 0 ? &did : nullptr;
    if (ma_device_init(nullptr, &cfg, &g.device) == MA_SUCCESS) {
      g_openOutId.store(ids[i]);
      if (i > 0) { g_outFellFrom.store(want); g_outFell.store(true); g_wantOutId.store(0); LOGI("output device %d did not open: the system default plays", (int)want); }
      return true;
    }
  }
  return false;
}
constexpr int kHintTargetPct = 50;       // F4d: the ADPF target as a share of the callback period (GUESS: half; lower = more clock and more battery)
constexpr ma_uint32 kMinStatFrames = 32;
constexpr int kTuneRefusals = 3;
constexpr double kTuneStartS = 0.012;   // the start size, at least 2 bursts (GUESS: 12 ms keeps the latency near what the web path had on screen-on while leaving room for a heavy block)
constexpr double kTuneStartAheadS = 0.006;   // F4d step 3: the start size with render-ahead (GUESS: the callback is a copy, 2 % of its period on the Fold with 0 xruns at 768 fr; the tuner still grows it on xruns)
std::atomic<bool> g_aheadRunning{false};     // the running engine renders ahead (set at nativeStart)
constexpr double kTuneMaxS = 0.080;     // the cap: past ~80 ms a bigger buffer only hides a callback that is too slow (the `load` figure then says so)
std::atomic<int> g_tuneGen{0};   // bumped by a miniaudio re-route (onDeviceNotification) and by nativeReopenStream: AAudio may hand the new stream the old pointer, so the pointer alone cannot say "new stream"
struct Tune {
  void* stream = nullptr; int lastX = 0; int gen = -1; int stuck = 0, refused = 0;   // stuck: the size at which setBufferSizeInFrames stopped growing this stream (0 = not met), after kTuneRefusals refusals in a row
  std::atomic<int> stuckPub{0};   // (for the line)
  std::atomic<int> buf{0}, cap{0}, burst{0}, grows{0}, startBuf{0}, lastXr{0}, ceil{0};
};
Tune g_tune;
tpa::OutLatEstimator g_outEst;   // 3 Dec: AAudio-timestamp output latency (poller thread only; reset with g_outLat)
std::atomic<int> g_latRawF{-1}, g_latSmF{0}, g_tsOk{0}, g_tsFail{0}, g_tsErr{0};   // for the tuner line: the timestamp latency raw / smoothed (frames), reads that worked / failed, the last AAudio error
void* g_estStream = nullptr;   // the stream g_outEst was last fed from (a new stream starts it afresh)
tpa::OutLatency g_outLat;   // P2-1: the output buffer nativeStatus last read, as ms for nativeRtSnapshot; 0 = not measured / engine off

// Under g_dev + rerouteLock with a live stream. Returns the buffer size after tuning. The arithmetic is buf_tune.h (host-tested).
int tuneLocked(void* stream, int x, int b, int sr) {
  if (!g.aaSetBuf || !g.aaBurst || sr <= 0) return b;
  const int burst = g.aaBurst(stream), cap = g.aaCap ? g.aaCap(stream) : 0;
  if (burst <= 0 || x < 0) return b;   // a negative count is an AAudio error (a disconnected stream), not a new stream
  const int gen = g_tuneGen.load(std::memory_order_relaxed);
  const bool fresh = stream != g_tune.stream || gen != g_tune.gen || x < g_tune.lastX;   // a new stream (start, reopen, miniaudio's own re-route; its xrun counter starts at 0 again)
  if (fresh) { g_tune.stream = stream; g_tune.gen = gen; g_tune.lastX = x; g_tune.grows = 0; g_tune.stuck = 0; g_tune.refused = 0; }   // (g_cbMax is zeroed where a stream is MADE: start, reopen, the re-route notice. Not here: the first poll would throw away the callbacks already seen)
  int ceil = tpa::tuneCeil(burst, cap, sr, kTuneMaxS);
  if (g_tune.stuck > 0) ceil = std::min(ceil, g_tune.stuck);   // AAudio refused to go past this size on this stream: stop asking
  const int cbMax = kForceCallback ? std::max(g_cbMax.load(std::memory_order_relaxed), (int)((int64_t)sr * kCallbackMs / 1000)) : g_cbMax.load(std::memory_order_relaxed);
  auto setTo = [&](int want) {   // true when the buffer really grew (setBufferSizeInFrames answers the size it kept: > 0 also when it kept the old one)
    if (want <= b) return false;
    const int r = g.aaSetBuf(stream, want);
    if (r > b) { b = r; g_tune.refused = 0; return true; }
    // a positive answer that is not bigger: AAudio kept the size. That can be a passing state (the stream is starting or being re-routed: audit 29 Nov A2), so only kTuneRefusals in a row end the asking
    if (r > 0 && ++g_tune.refused >= kTuneRefusals) g_tune.stuck = r;
    return false;
  };
  // every round, not only the first: the first poll of a stream can come before its first callback, and the floor depends on the callback size seen
  const int floor = tpa::tuneFloor(burst, cbMax, sr, g_aheadRunning.load(std::memory_order_relaxed) ? kTuneStartAheadS : kTuneStartS, ceil);
  if (b < floor) setTo(floor);
  // F4d step 3b: with render-ahead a NEW stream is brought DOWN to the start size, once (the Fold opens at 768 fr = 16 ms, which the tuner, growing only, left as it was: 10 ms of pad latency for a
  // callback that takes 2 % of its period). From there the tuner grows it on xruns as ever; it is never shrunk again on this stream.
  else if (fresh && b > floor && g_aheadRunning.load(std::memory_order_relaxed)) { const int r = g.aaSetBuf(stream, floor); if (r > 0) b = r; }
  if (fresh) g_tune.startBuf = b;
  else if (x > g_tune.lastX) { g_tune.lastX = x; if (b < ceil && setTo(tpa::tuneGrow(b, burst, ceil))) g_tune.grows++; }   // +25 % (whole bursts) in a round with new xruns
  g_tune.buf = b; g_tune.cap = cap; g_tune.burst = burst; g_tune.lastXr = x; g_tune.ceil = ceil; g_tune.stuckPub = g_tune.stuck;
  return b;
}

// F4d step 1 (28 Nov, docs/port/SCREENOFF-NOTES.md): an ADPF performance hint session on the audio thread. The Fold's per-frame cost on the low-latency path was ~3x the power-saving path's
// (768 fr callbacks: 70 % of 16 ms = ~14.6 us/frame; 4800 fr: 24 % of 100 ms = ~5 us/frame), the signature of a thread the scheduler keeps on a slow core / low clock because each callback looks
// small. APerformanceHint (API 33, libandroid; dlsym because minSdk is 29) tells it the deadline (the callback period) and the work each callback actually took, so it can raise the clock.
// Threads: the CALLBACK publishes its tid and reports every callback (report / updateTarget only: what Oboe's AdpfWrapper does from its callback). The POLLER (nativeStatus, under g_dev) creates
// the session for that tid (a binder call: never on the audio thread) and publishes it. A re-route runs a new callback thread: the poller makes a new session and RETIRES the old one, which is only
// closed after the stream is gone (teardown / reopen / failed start: no callback can still hold it).
struct Hint {
  bool resolved = false;   // under g_dev
  void* (*getManager)() = nullptr;
  void* (*create)(void*, const int32_t*, size_t, int64_t) = nullptr;
  int (*update)(void*, int64_t) = nullptr;
  int (*report)(void*, int64_t) = nullptr;
  void (*close)(void*) = nullptr;
  std::atomic<void*> sess{nullptr};
  std::atomic<int64_t> sessTarget{0};   // the target `sess` was created with: stored BEFORE sess is published, read by the callback when it meets a new sess
  std::atomic<int32_t> cbTid{0};        // written by the callback
  std::atomic<int64_t> periodNs{0};     // written by the callback: the deadline the session is created with
  int32_t sessTid = 0;                  // poller only (under g_dev)
  std::vector<void*> retired;           // poller only (under g_dev)
  void* cbSess = nullptr; int64_t cbTarget = 0; uint32_t cbN = 0, cbRetry = 0;   // the callback's own copies
  std::atomic<int> reports{0}, fails{0}, sessions{0}, cpu{-1};
  std::atomic<int> state{0};            // 0 not tried, 1 no API on this phone, 2 session up, 3 createSession failed
};
Hint g_hint;

// Under g_dev. Resolves the five calls once per process (libandroid stays loaded: the library links it).
void hintResolveLocked() {
  if (g_hint.resolved) return;
  g_hint.resolved = true;
  void* lib = dlopen("libandroid.so", RTLD_NOW);
  if (!lib) return;
  g_hint.getManager = (void* (*)())dlsym(lib, "APerformanceHint_getManager");
  g_hint.create = (void* (*)(void*, const int32_t*, size_t, int64_t))dlsym(lib, "APerformanceHint_createSession");
  g_hint.update = (int (*)(void*, int64_t))dlsym(lib, "APerformanceHint_updateTargetWorkDuration");
  g_hint.report = (int (*)(void*, int64_t))dlsym(lib, "APerformanceHint_reportActualWorkDuration");
  g_hint.close = (void (*)(void*))dlsym(lib, "APerformanceHint_closeSession");
}

// Under g_dev, from the poller: a session for the callback thread it has not got one for yet.
void hintPollLocked() {
  hintResolveLocked();
  if (!g_hint.getManager || !g_hint.create || !g_hint.report || !g_hint.close) { g_hint.state = 1; return; }
  const int32_t tid = g_hint.cbTid.load(std::memory_order_relaxed);
  const int64_t target = g_hint.periodNs.load(std::memory_order_relaxed);
  if (tid <= 0 || target <= 0 || tid == g_hint.sessTid) return;
  void* mgr = g_hint.getManager();
  void* s = mgr ? g_hint.create(mgr, &tid, 1, target) : nullptr;
  g_hint.sessTid = tid;   // one try per thread: a failed create is not retried every 500 ms
  if (!s) { g_hint.state = 3; return; }
  g_hint.sessTarget.store(target, std::memory_order_relaxed);   // before the exchange below publishes the session (release): the callback's acquire load of sess sees it
  if (void* old = g_hint.sess.exchange(s, std::memory_order_acq_rel)) g_hint.retired.push_back(old);
  g_hint.sessions++; g_hint.state = 2;
}

// Under g_dev, with NO stream running (after ma_device_uninit): closes every session; the next stream's poll makes a new one.
void hintCloseLocked() {
  void* s = g_hint.sess.exchange(nullptr, std::memory_order_acq_rel);
  if (g_hint.close) { if (s) g_hint.close(s); for (void* r : g_hint.retired) g_hint.close(r); }
  g_hint.retired.clear();
  g_hint.sessTid = 0; g_hint.cbTid = 0; g_hint.periodNs = 0; g_hint.cbSess = nullptr; g_hint.cbTarget = 0; g_hint.cbRetry = 0; g_hint.sessTarget.store(0, std::memory_order_relaxed);
  if (g_hint.state == 2 || g_hint.state == 3) g_hint.state = 0;
}

// The audio callback's part: no lock, no allocation. tid once per thread, the CPU every 64 callbacks (for the tune line), then the target (only when the period changed) and the report.
// `session` false (F4d step 3, render-ahead: the callback only copies): the cpu figure only. The callback thread then never publishes its tid, so the poller makes no session for it.
inline void hintCallback(int64_t periodNs, int64_t workNs, bool session) {
  if ((g_hint.cbN++ & 63) == 0) g_hint.cpu.store(sched_getcpu(), std::memory_order_relaxed);
  if (!session) return;
  static thread_local int32_t myTid = 0;
  if (!myTid) myTid = (int32_t)gettid();
  if (g_hint.cbTid.load(std::memory_order_relaxed) != myTid) g_hint.cbTid.store(myTid, std::memory_order_relaxed);
  if (g_hint.periodNs.load(std::memory_order_relaxed) != periodNs) g_hint.periodNs.store(periodNs, std::memory_order_relaxed);
  void* s = g_hint.sess.load(std::memory_order_acquire);
  if (!s) return;
  if (s != g_hint.cbSess) { g_hint.cbSess = s; g_hint.cbTarget = g_hint.sessTarget.load(std::memory_order_relaxed); }   // the target the poller created it with (the size may have changed since)
  if ((periodNs > 2 * g_hint.cbTarget || 2 * periodNs < g_hint.cbTarget) && g_hint.update && (g_hint.cbN & 255) >= g_hint.cbRetry) {
    if (g_hint.update(s, periodNs) == 0) { g_hint.cbTarget = periodNs; g_hint.cbRetry = 0; }
    else { g_hint.fails.fetch_add(1, std::memory_order_relaxed); g_hint.cbRetry = 255; }   // a failed call is tried again, but once in 256 callbacks, not in every one (audit 29 Nov A4)
  }   // only a real change of size (2x): AAudio may vary the callback by a few frames, and this is a binder call
  if (g_hint.report(s, workNs > 0 ? workNs : 1) == 0) g_hint.reports.fetch_add(1, std::memory_order_relaxed); else g_hint.fails.fetch_add(1, std::memory_order_relaxed);
}

// F4d step 3 (29 Nov, docs/port/SCREENOFF-NOTES.md "the render-ahead thread"). The switch and the depth: what the NEXT nativeStart uses (Kotlin sets both before it; the depth also reaches a running engine).
// true: the engine renders on its own ordinary thread into a ring and dataCallback only copies. false: the direct path of every build before this one (dataCallback calls the core).
std::atomic<bool> g_renderAhead{true};
std::atomic<int> g_aheadQ{4};            // quanta of 128 frames (GUESS: 4 = 10.7 ms of ring; the owner plays pads live, so start small and count the short reads)
std::atomic<bool> g_background{false};   // the shell: the app is not in front (the activity paused: screen off, another app). The ring then runs at least kBgQuanta deep; back in front, at the user's depth
using tpa::kBgQuanta;                    // 48 q = 128 ms at 48 kHz (GUESS. 24 was the first try: the Fold, 29 Nov 17:43, "screen off for a bit, stutter when it turned on": 218 short reads, 16160 frames). floor_policy.h has the numbers
// 1 Dec (the Fold, SM-F956U1, Android 17, ELECTRO on the speaker, one PLAY, ~30 s screen off: ALL 48 short reads were under the 48-quanta floor while hidden, the ring ran dry at least once, 22 catch-ups): while the app
// is REALLY hidden (MainActivity.onStop: not the short busy / focus floors, not a PLAY boost) the floor is kHiddenQuanta. Nobody plays pads with the app hidden, so the latency is free; a renderer the system keeps off the CPU for
// up to that long no longer starves the callback. Costs: the ring holds up to 384 ms (ring memory 256 KiB, LiveEngine::Config::ringFrames), and a Stop / Play from the notification is heard up to that much later (see
// docs/port/SCREENOFF-NOTES.md "1 Dec: deep ring while hidden"). On screen the floors stay kBgQuanta; the ring drains to them by reads alone when the app comes back.
std::atomic<bool> g_hidden{false};
std::atomic<bool> g_wakeHeld{false};      // the shell's partial wake lock (status line only)
std::atomic<int> g_wakeAcquires{0};
using tpa::kHiddenQuanta;                // 144 q = 384 ms at 48 kHz (GUESS: about 3x the 128 ms that ran dry; no measurement of how long the system holds the renderer off)
// What the floor did, for the status line (the line is not refreshed while the screen is off, so these are totals): how often it was set, and the short reads that happened UNDER it.
std::atomic<int> g_bgCount{0};
std::atomic<uint64_t> g_bgShortAt{0}, g_bgShorts{0};
// PLAY boost (30 Nov, the Fold: "clicks when playback starts"; a fresh start read `short reads 174 (12416 fr)`, `lowest fill ever 0` with the floor never set: the ring ran dry AFTER the first second, which is
// the start of playback, not the engine's start). The first quanta of a play are the dearest (effects commit and wake, voices start, the CPU comes up from idle) and a 10.7 ms ring has no room for them.
// So a play raises the floor to kPlayQuanta BEFORE the command is posted, waits (at most kPlayFillWaitMs, on the caller's bridge / notification thread, never the audio or the main one) until the renderer has
// filled it with the cheap quanta of a stopped transport, and the poller's tick lifts it kPlayBoostNs later; the ring then drains back to the user's depth by itself. The cost: PLAY sounds up to
// kPlayQuanta later, and pads are that much later for the boost's length. Not confirmed on the device: the status line counts the short reads since the last PLAY.
// ADAPTIVE DEPTH (1 Dec, the Fold on its own speaker: ELECTRO clicked mid-song at depth 4 with the renderer at avg 64 % / peak 88 % of real time: 79 short reads; the owner's hand setting of 8 stopped it).
// The engine learns a depth from its short reads on screen (LiveEngine::Config::adaptive): +4 quanta a short read up to kAdaptCapQuanta, back down a quantum at a time after 30 s without one.
// The user's depth (the panel's + / -) stays the least it will be; the floors above (background, PLAY, Bluetooth) are deeper than the cap and are not learned from.
std::atomic<bool> g_adaptive{true};
constexpr int kAdaptCapQuanta = 16;                   // 42.7 ms at 48 kHz (GUESS: the most pad latency the engine may add by itself)
using tpa::kPlayQuanta;                               // 32 q = 85 ms at 48 kHz (GUESS)
constexpr int64_t kPlayBoostNs = 1500000000LL;        // GUESS
constexpr int kPlayFillWaitMs = 150;
std::atomic<int64_t> g_boostUntilNs{0};               // 0: no boost
// The floor the shell wants now: hidden (the deepest), else the background's (busy / focus / Bluetooth / the grace after the app is seen again) or a play boost's, else none.
inline int floorWanted() { return tpa::floorOf(g_hidden.load(std::memory_order_relaxed), g_background.load(), g_boostUntilNs.load() != 0); }
std::atomic<int> g_playCount{0};
std::atomic<uint64_t> g_playShortAt{0};
constexpr int kRendHintPct = 50;         // the renderer's ADPF target as a share of one quantum's length (GUESS, as kHintTargetPct)
// The renderer thread's own business, done ON that thread through LiveEngine's hooks: its nice value and its ADPF session. It is an ordinary (CFS) thread, so the binder call that makes the session is fine here.
// The five APerformanceHint calls are g_hint's (resolved under g_dev in nativeStart before the thread exists; never changed afterwards).
struct RendHint {
  void* sess = nullptr; uint32_t n = 0;   // the renderer thread's alone
  std::atomic<int> state{0}, reports{0}, fails{0}, cpu{-1}, nice{0}, tid{0};   // state as g_hint.state
};
RendHint g_rh;
// 1 Dec: SCREEN-OFF DIAGNOSTICS (so the next COPY RESULTS settles why the renderer is held off). Relaxed atomics only, nothing allocated on the renderer thread.
//   g_cpuHid: how many samples of sched_getcpu() the renderer took while hidden, per CPU number (16+ in the last bin). Sampled every 16 quanta while hidden (every 64 shown, as before).
//   g_aff*: the renderer thread's allowed-CPU mask (sched_getaffinity, CPUs 0..63 as bits), read ONCE about kAffDelayNs after each change of hidden / shown (the system may move a background process to little cores or a cpuset only after a moment).
inline int64_t monoNs() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec; }
constexpr int kCpuBins = 16;
std::atomic<uint32_t> g_cpuHid[kCpuBins];
constexpr int64_t kAffDelayNs = 1000000000LL;   // GUESS: 1 s after the change
std::atomic<int64_t> g_affAtNs{0};              // 0: no read pending
std::atomic<uint64_t> g_affShown{0}, g_affHid{0};
std::atomic<bool> g_affShownSet{false}, g_affHidSet{false};
// 2 Dec: the renderer keeps off the slowest cores (core_mask.h). Capacities are read once at rendStart (cpu_capacity, else cpuinfo_max_freq for ALL cpus; any unreadable = no change), the mask is applied ON the renderer
// thread at its start, about kAffDelayNs after each hidden / shown change (with the diagnostic read), and again whenever a check (every kAffCheckNs) finds the thread's mask is no longer the one asked for.
// ALWAYS, shown too (the lead's preference: on screen the adaptive depth already had to learn 6 q; no reason found against). The audio CALLBACK thread is not touched.
constexpr int kMaxCpus = 64;
int64_t g_cap[kMaxCpus]; int g_nCpu = 0;                  // the renderer's alone (written at rendStart, read by the status text after: a status figure)
std::atomic<uint64_t> g_lowMask{0}, g_affAsked{0}, g_affNow{0};   // the lowest class's CPUs; the mask last asked for (0: nothing asked); the thread's mask at the last look
std::atomic<int> g_affApplied{0}, g_affFails{0}, g_capKind{0};     // sched_setaffinity calls made / refused; 1 cpu_capacity, 2 cpuinfo_max_freq, 0 none readable
constexpr int64_t kAffCheckNs = 2000000000LL;                      // GUESS: look at the mask every 2 s
std::atomic<int64_t> g_affCheckAt{0};
bool readLong(const char* path, int64_t* v) { FILE* f = std::fopen(path, "r"); if (!f) return false; long long x = -1; const int r = std::fscanf(f, "%lld", &x); std::fclose(f); if (r != 1 || x < 0) return false; *v = x; return true; }
void readCapacities() {
  long n = sysconf(_SC_NPROCESSORS_CONF); g_nCpu = n < 1 ? 0 : (n > kMaxCpus ? kMaxCpus : (int)n); g_capKind = 0; g_lowMask = 0;
  for (int kind = 1; kind <= 2 && g_capKind.load() == 0; kind++) {
    bool ok = g_nCpu > 0;
    for (int i = 0; i < g_nCpu && ok; i++) { char p[96]; std::snprintf(p, sizeof p, kind == 1 ? "/sys/devices/system/cpu/cpu%d/cpu_capacity" : "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i); ok = readLong(p, &g_cap[i]); }
    if (ok) g_capKind = kind;
  }
  if (g_capKind.load() == 0) { for (int i = 0; i < g_nCpu; i++) g_cap[i] = -1; return; }
  int64_t lo = g_cap[0]; for (int i = 1; i < g_nCpu; i++) if (g_cap[i] < lo) lo = g_cap[i];
  uint64_t m = 0; for (int i = 0; i < g_nCpu; i++) if (g_cap[i] == lo) m |= 1ull << i;
  g_lowMask = m;
}
// The thread's mask now (0 when the call fails); on the renderer thread. Applies core_mask.h's answer when it differs and remembers what was asked.
uint64_t affinityNow(pid_t tid) { cpu_set_t set; CPU_ZERO(&set); uint64_t m = 0; if (sched_getaffinity(tid, sizeof set, &set) == 0) { for (int i = 0; i < 64; i++) if (CPU_ISSET(i, &set)) m |= 1ull << i; } return m; }
void applyCores(pid_t tid) {
  uint64_t cur = affinityNow(tid);
  if (cur == 0) return;
  const uint64_t want = tpa::coresToUse(g_cap, g_nCpu, cur);
  if (want != cur) {
    cpu_set_t set; CPU_ZERO(&set); for (int i = 0; i < 64; i++) if (want >> i & 1) CPU_SET(i, &set);
    g_affApplied.fetch_add(1, std::memory_order_relaxed);
    if (sched_setaffinity(tid, sizeof set, &set) != 0) { if (g_affFails.fetch_add(1, std::memory_order_relaxed) == 0) LOGI("renderer cores: sched_setaffinity(0x%llx) failed: errno %d", (unsigned long long)want, errno); }
    else cur = affinityNow(tid) ? affinityNow(tid) : want;
  }
  g_affAsked.store(want, std::memory_order_relaxed); g_affNow.store(cur, std::memory_order_relaxed);
}
// Hidden-only load figures (2 Dec; the lifetime ones above mix shown and hidden): per quantum while hidden, by the renderer alone (relaxed stores).
std::atomic<uint64_t> g_hidQ{0}, g_hidWorkNs{0}, g_hidOver{0}, g_hidQNs{0};   // quanta, their work, those over a quantum of real time, the quantum's length
std::atomic<double> g_hidPeak{0.0};
std::atomic<uint64_t> g_shQ{0}, g_shWorkNs{0}, g_shOver{0}, g_shQNs{0};   // the same three figures for the quanta rendered while SHOWN (the lead's ask 2 Dec: the 20 short reads on screen)
std::atomic<double> g_shPeak{0.0};
std::atomic<uint64_t> g_clsLowN{0}, g_clsLowNs{0}, g_clsOtherN{0}, g_clsOtherNs{0};   // sampled quanta (every 16th while hidden) by the class of the cpu they ran on: work ns
void rendStart(void*, int64_t quantumNs) {
  pthread_setname_np(pthread_self(), "ThunderRender");
  const int tid = (int)gettid();
  g_affAtNs.store(monoNs() + kAffDelayNs, std::memory_order_relaxed);   // 1 Dec: the mask of this thread, read about a second after it started (shown or hidden, whichever holds then)
  readCapacities(); g_affAsked.store(0); g_affCheckAt.store(monoNs() + kAffCheckNs, std::memory_order_relaxed);
  g_rh.tid = tid; g_rh.n = 0; g_rh.reports = 0; g_rh.fails = 0; g_rh.cpu = -1; g_rh.sess = nullptr;
  // nice -19 (Android's THREAD_PRIORITY_URGENT_AUDIO), -16 (AUDIO) if that is refused; the scheduling class stays the ordinary one (the point of this thread: the low-latency callback thread is the one the Fold runs slowly)
  if (setpriority(PRIO_PROCESS, (id_t)tid, -19) != 0) setpriority(PRIO_PROCESS, (id_t)tid, -16);
  errno = 0; g_rh.nice = getpriority(PRIO_PROCESS, (id_t)tid);
  applyCores((pid_t)tid);   // 2 Dec: before the first quantum
  if (!g_hint.getManager || !g_hint.create || !g_hint.report || !g_hint.close) { g_rh.state = 1; return; }
  void* mgr = g_hint.getManager();
  const int32_t t = (int32_t)tid;
  g_rh.sess = mgr ? g_hint.create(mgr, &t, 1, quantumNs * kRendHintPct / 100) : nullptr;
  g_rh.state = g_rh.sess ? 2 : 3;
}
void rendWork(void*, int64_t workNs, int64_t quantumNs) {
  const bool hid = g_hidden.load(std::memory_order_relaxed);
  if (hid) {   // 2 Dec: the hidden-only load (single writer: this thread)
    g_hidQ.store(g_hidQ.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    g_hidWorkNs.store(g_hidWorkNs.load(std::memory_order_relaxed) + (uint64_t)(workNs > 0 ? workNs : 0), std::memory_order_relaxed);
    g_hidQNs.store((uint64_t)quantumNs, std::memory_order_relaxed);
    if (quantumNs > 0) {
      const double now = (double)workNs / (double)quantumNs, prev = g_hidPeak.load(std::memory_order_relaxed);
      g_hidPeak.store(now > prev ? now : prev * 0.95 + now * 0.05, std::memory_order_relaxed);   // the same peak-hold as the lifetime one
      if (workNs > quantumNs) g_hidOver.store(g_hidOver.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }
  }
  else {
    g_shQ.store(g_shQ.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    g_shWorkNs.store(g_shWorkNs.load(std::memory_order_relaxed) + (uint64_t)(workNs > 0 ? workNs : 0), std::memory_order_relaxed);
    g_shQNs.store((uint64_t)quantumNs, std::memory_order_relaxed);
    if (quantumNs > 0) {
      const double now = (double)workNs / (double)quantumNs, prev = g_shPeak.load(std::memory_order_relaxed);
      g_shPeak.store(now > prev ? now : prev * 0.95 + now * 0.05, std::memory_order_relaxed);
      if (workNs > quantumNs) g_shOver.store(g_shOver.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }
  }
  if ((g_rh.n++ & (hid ? 15u : 63u)) == 0) {
    const int c = sched_getcpu();
    g_rh.cpu.store(c, std::memory_order_relaxed);
    if (hid) {
      g_cpuHid[c < 0 ? 0 : (c >= kCpuBins ? kCpuBins - 1 : c)].fetch_add(1, std::memory_order_relaxed);
      const bool low = c >= 0 && c < 64 && (g_lowMask.load(std::memory_order_relaxed) >> c & 1);   // the lowest capacity class (none known: every sample counts as "other")
      std::atomic<uint64_t>& cn = low ? g_clsLowN : g_clsOtherN; std::atomic<uint64_t>& cw = low ? g_clsLowNs : g_clsOtherNs;
      cn.store(cn.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed); cw.store(cw.load(std::memory_order_relaxed) + (uint64_t)(workNs > 0 ? workNs : 0), std::memory_order_relaxed);
    }
    const int64_t nowNs = monoNs(), at = g_affAtNs.load(std::memory_order_relaxed);
    const bool diag = at != 0 && nowNs >= at, check = nowNs >= g_affCheckAt.load(std::memory_order_relaxed);
    if (diag || check) {   // (a vDSO clock read; a syscall or two about every 2 s: neither allocates nor blocks)
      g_affCheckAt.store(nowNs + kAffCheckNs, std::memory_order_relaxed);
      const pid_t tid = (pid_t)g_rh.tid.load();
      const uint64_t seen = affinityNow(tid), asked = g_affAsked.load(std::memory_order_relaxed);
      if (diag || (seen != 0 && seen != asked)) applyCores(tid);   // the system reset it, or a hidden / shown change: apply again (a no-op when the mask is already right)
      const uint64_t m = g_affNow.load(std::memory_order_relaxed);
      if (diag) {
        if (hid) { g_affHid.store(m, std::memory_order_relaxed); g_affHidSet.store(true, std::memory_order_relaxed); } else { g_affShown.store(m, std::memory_order_relaxed); g_affShownSet.store(true, std::memory_order_relaxed); }
        g_affAtNs.store(0, std::memory_order_relaxed);
      }
    }
  }
  if (!g_rh.sess) return;
  if (g_hint.report(g_rh.sess, workNs > 0 ? workNs : 1) == 0) g_rh.reports.fetch_add(1, std::memory_order_relaxed); else g_rh.fails.fetch_add(1, std::memory_order_relaxed);
}
// 30 Nov (build 1010, ELECTRO at 70 % renderer load: a click switching apps). While the renderer CATCHES UP to a raised floor (LiveEngine's pace hook: the app leaving the screen, a PLAY, an unfold), its ADPF target
// is kRendCatchupPct of a quantum instead of kRendHintPct: the same work reported against a tighter deadline is the session's "I need more clock" (and a big core), at the moment the floor is raised, which is the
// moment the system is busiest. Back to kRendHintPct when the ring has reached the floor. One binder call at each edge, on the renderer thread (an ordinary thread), never per quantum.
// (Review, 30 Nov.) What this can and cannot do: the hint only says "over target" louder. A song whose quanta already cost more than kRendHintPct (ELECTRO: avg 70 %) is over target ALL the time, so for it the
// catch-up changes the size of the miss, not its sign; the songs it really changes are the ones under 50 %. It cannot shorten a catch-up below (frames missing) / (1 / load - 1): at 70 % load the 4864 frames to
// the background floor take at least ~240 ms, at 86 % ~620 ms. Harmless either way (one oneway binder call an edge; session made, updated, reported and closed on this one thread). 15 % kept.
constexpr int kRendCatchupPct = 15;      // GUESS (the reports stay the real work: ~70 % of a quantum on ELECTRO against 15 % = the strongest ask the session can make without lying about the work)
std::atomic<int> g_rhPaceFails{0};
void rendPace(void*, bool on, int64_t quantumNs) {
  if (!g_rh.sess || !g_hint.update) return;
  if (g_hint.update(g_rh.sess, quantumNs * (on ? kRendCatchupPct : kRendHintPct) / 100) != 0) g_rhPaceFails.fetch_add(1, std::memory_order_relaxed);
}
void rendStop(void*) {
  if (g_rh.sess && g_hint.close) g_hint.close(g_rh.sess);
  g_rh.sess = nullptr; g_rh.state = 0; g_rh.tid = 0;
}

std::mutex g_inMu;
std::shared_ptr<tpa::LiveEngine> g_inEng;   // the engine the MIDI-in sink pushes to (a copy under g_inMu: the reader thread never meets a freed one)


// THE AUDIO CALLBACK: the logger, then LiveEngine::render (direct: flush-to-zero, thunder_live_process, interleave; render-ahead: a copy out of the ring, zeros and a count when it is short). No allocation, no lock, no JNI, no log.
void dataCallback(ma_device* dev, void* out, const void*, ma_uint32 frames) {
  const int64_t t0 = monoNs();
  Live* lv = static_cast<Live*>(dev->pUserData);
  tpa::LiveEngine* e = lv->audioEng.load(std::memory_order_acquire);
  if (frames == 0) return;   // (noFixedSizedCallback: the size is the device's; nothing to render, and no period to measure against)
  if (g_lrtReset.load(std::memory_order_acquire)) { rtlog_reset(&g_lrt, (int)dev->sampleRate); g_lrtReset.store(false, std::memory_order_release); }   // NAT-036: one atomic read a callback; the reset is a dozen stores
  if (!e) { std::memset(out, 0, sizeof(float) * 2 * (size_t)frames); return; }
  rtlog_begin(&g_lrt, t0);
  const int64_t hostF = e->hostFrameNow();
  e->render(static_cast<float*>(out), (int)frames, t0);
  if (lv->midiOn) tpa::host().audioBlockLive((int)frames, hostF, e->engineOffsetRT(), t0);   // H2: AFTER process, the clock map (engine frame = host frame - offset); the sender thread pumps
  const int64_t t1 = monoNs();
  rtlog_end(&g_lrt, t1, (int)frames);
  if (frames >= kMinStatFrames) {   // a callback of a few frames is rendered like any other, but its time over its period says nothing (a fixed cost over a tiny period) and would hand the hint a target of microseconds (audit 29 Nov A3)
  const double period = (double)frames / (double)dev->sampleRate, work = (double)(t1 - t0) * 1e-9;
  const double now = work / period;
  tpa::loadMeterUpdate(g_load, g_loadAvg, now, period);   // 5 Dec: peak hold + ~1 s average, relaxed atomics and arithmetic (no allocation, no lock)
  g_cbFrames.store((int)frames, std::memory_order_relaxed);
  if ((int)frames > g_cbMax.load(std::memory_order_relaxed)) g_cbMax.store((int)frames, std::memory_order_relaxed);
  // F4d step 1: after the load figures, so its own cost is not in them. The TARGET is kHintTargetPct of the callback period, not the whole of it: a session told "the period" is satisfied by work that
  // just fits (the Fold sat at 84 % of its period stopped or playing, on a small core or a big one: the clock was lowered until the work filled the target), which leaves nothing for a heavy block.
  hintCallback((int64_t)frames * 1000000000LL / (int64_t)dev->sampleRate * kHintTargetPct / 100, t1 - t0, !e->renderAhead());
  }
}

// miniaudio's notification callback. It runs on miniaudio's OWN thread (the job thread that re-routed the stream, or the thread that started / stopped it): atomics only, no lock, no JNI, no log.
// After a re-route (headphones, Bluetooth: miniaudio closed the stream and opened another by itself) AAudio's xrun counter belongs to the new stream and restarts at 0: tell the A5 gate.
void onDeviceNotification(const ma_device_notification* n) {
  if (n->type == ma_device_notification_type_rerouted) {
    g_xrun.newStream();
    g_tuneGen.fetch_add(1, std::memory_order_relaxed);   // the tuner sets the new stream's start size
    g_cbMax.store(0, std::memory_order_relaxed);          // the new stream's callbacks are measured afresh. No callback can run at this point (audit 29 Nov A1, checked in miniaudio's
                                                          // ma_device_reinit__aaudio): the old stream is CLOSED (AAudio joins its callback) and the new one is opened but not started until this returns
    if (g.midiOn.load(std::memory_order_relaxed)) tpa::host().remap();   // a new AAudio stream is a new timestamp pair: MidiHost::remap() is one atomic store (midi_out.h); host() is a function-local static, already built by the engine start
  }
}

// H2: the AAudio timestamp pair for the MIDI clock map (spec 3.4). Called by audioBlockLive on the audio thread, at most every 20 ms: the only reader of getTimestamp.
// It does NOT take rerouteLock (lead's read 25 Nov, A): the reroute job holds that lock while it closes the stream, and AAudioStream_close waits for the running data callback, so a lock here would
// deadlock. It needs none: this runs INSIDE the callback of the stream it reads, and AAudio does not free a stream whose callback is running (close joins it); a stream that is being replaced answers an error.
bool liveTsRead(void*, tpa::TsPair* p) {
  void* stream = (void*)g.device.aaudio.pStreamPlayback;
  if (!stream || !g.aaTs || !g.aaWritten) return false;
  int64_t pos = 0, ns = 0;
  if (g.aaTs(stream, CLOCK_MONOTONIC, &pos, &ns) != 0) return false;
  p->pos = pos; p->ns = ns; p->written = g.aaWritten(stream);
  return true;
}

// n1/clock-follow: the page's midi.clkIn (wanted: set by nativeClockFollow, kept over engine restarts) and whether the CORE follows now (active: wanted and the engine accepted thunder_live_clock_enable).
std::atomic<bool> g_clockWanted{false}, g_clockActive{false};

// H2: a message from a device's MIDI port: one bridge event. `f` = the host frame of that moment (the CLOCK events map it to wall time); note messages are kept when the queue must drop.
void midiInSink(uint64_t token, int64_t ns, const tpa::MidiInMsg& m) {
  std::shared_ptr<tpa::LiveEngine> e;
  { std::lock_guard<std::mutex> lk(g_inMu); e = g_inEng; }
  if (!e) return;
  const int64_t now = ns > 0 ? ns : monoNs();
  if (g_clockActive.load(std::memory_order_relaxed) && tpa::midiInIsClock(m) && e->clockIn(token, m.b, m.len, now)) return;   // n1/clock-follow: the core follows the clock; the page does not see these bytes
  e->pushEvent(tpa::midiInJson(e->hostFrameAt(now), now, token, m), tpa::midiInIsNote(m));
}

std::string jsonEscape(const std::string& s) { std::string o; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 0x20) o += ' '; else o += c; } return o; }

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeCaps(JNIEnv*, jobject) { return (jint)thunder_live_caps(); }
// n1/caps2 (live.h CAPS2): the second caps word; 0 with a core header that has no caps2 (an old core has none of its parts)
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeCaps2(JNIEnv*, jobject) {
#ifdef THUNDER_LIVE_CAPS2
  return (jint)thunder_live_caps2();
#else
  return 0;
#endif
}

// H2: the MIDI host runs on this engine (its start, MIDI out and MIDI in).
JNIEXPORT jboolean JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeMidiOn(JNIEnv*, jobject) { TPA_JNI_TRY return (g.deviceInit && g.eng.get() && g.midiOn) ? JNI_TRUE : JNI_FALSE;  TPA_JNI_CATCH("nativeMidiOn", JNI_FALSE) }

// Undoes a start that got past ma_device_init: everything nativeStart may have made by then, in the order the failed-stream path always used. g_life held. Safe on a partly made start (the engine
// may not be created or its threads not started: create / stopThreads / destroy are all no-ops then; midiInStop returns at once when the reader never started). Used when ma_device_start fails
// and (NAT-002) when anything between the device init and the stream start throws. Must not throw: the caller is a destructor.
static void rollbackStartLocked(const std::shared_ptr<tpa::LiveEngine>& eng) noexcept {
  try {
    g.audioEng.store(nullptr, std::memory_order_release);
    g.eng.take();
    tpa::setMidiInSink(nullptr); tpa::midiInStop(); { std::lock_guard<std::mutex> lk(g_inMu); g_inEng.reset(); }
    if (eng) eng->stopThreads();
    if (g.midiOn) { g.midiOn = false; tpa::host().engineStop(); }
    if (eng) eng->destroy();
    { std::lock_guard<std::mutex> dl(g_dev); if (g.deviceInit) { ma_device_uninit(&g.device); g.deviceInit = false; } hintCloseLocked();
      if (g.aaLib) { dlclose(g.aaLib); g.aaLib = nullptr; } g.aaXrun = nullptr; g.aaBuf = nullptr; g.aaTs = nullptr; g.aaWritten = nullptr; g.aaSetBuf = nullptr; g.aaCap = nullptr; g.aaBurst = nullptr; g_tune.stream = nullptr; g_outLat.clear(); g_outEst.reset(); g_estStream = nullptr; }
  } catch (...) { LOGI("start rollback threw: ignored"); }
}
// NAT-002: armed when the device is open; an exception on the way out of nativeStart (std::bad_alloc, std::system_error from a thread) rolls the whole start back, so g.deviceInit is not left true over a
// half-made engine and the next start begins clean. Disarmed on every return that does its own cleanup, and on success.
struct StartRollback {
  const std::shared_ptr<tpa::LiveEngine>& eng; bool armed = false;
  explicit StartRollback(const std::shared_ptr<tpa::LiveEngine>& e) : eng(e) {}
  ~StartRollback() { if (armed) rollbackStartLocked(eng); }
};

// n1/live-soundfont: the app's AssetManager (the page's files, sounds/ among them), handed over once by LiveEngine.kt before nativeStart. A global reference keeps the Java object (and so the native
// AAssetManager) alive for the process. gmFontBytes() reads sounds/FluidR3Mono_GM.sf3 (24 MB, stored uncompressed: build.gradle.kts noCompress "sf3") on the CALLER's thread (a load, never the control or the
// audio thread), only when a load needs it (pad_filler.h sfNeedsGmFont): the live host copies it in font_add and the shell's copy is freed when the load returns.
static std::mutex g_assetsM; static jobject g_assetsRef = nullptr; static AAssetManager* g_assets = nullptr;
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetAssets(JNIEnv* env, jobject, jobject am) { TPA_JNI_TRY
  if (!am) return;
  std::lock_guard<std::mutex> lk(g_assetsM);
  if (g_assets) return;   // once per process (the application's AssetManager does not change)
  g_assetsRef = env->NewGlobalRef(am);
  g_assets = g_assetsRef ? AAssetManager_fromJava(env, g_assetsRef) : nullptr;
TPA_JNI_CATCH("nativeSetAssets", (void)0) }
static bool haveAssets() { std::lock_guard<std::mutex> lk(g_assetsM); return g_assets != nullptr; }
static std::shared_ptr<std::vector<uint8_t>> gmFontBytes() {
  AAssetManager* am; { std::lock_guard<std::mutex> lk(g_assetsM); am = g_assets; }
  if (!am) return nullptr;
  AAsset* a = AAssetManager_open(am, tpa::kGmFontPath, AASSET_MODE_BUFFER);
  if (!a) { LOGI("SoundFont: %s is not among the assets", tpa::kGmFontPath); return nullptr; }
  auto v = std::make_shared<std::vector<uint8_t>>();
  const off64_t n = AAsset_getLength64(a);
  if (n > 0 && n < ((off64_t)256 << 20)) {
    v->resize((size_t)n);
    const void* buf = AAsset_getBuffer(a);
    if (buf) std::memcpy(v->data(), buf, (size_t)n);
    else { size_t got = 0; while (got < (size_t)n) { const int k = AAsset_read(a, v->data() + got, (size_t)n - got); if (k <= 0) break; got += (size_t)k; } if (got != (size_t)n) v->clear(); }
  }
  AAsset_close(a);
  if (v->empty()) return nullptr;
  return v;
}

// Opens the output, creates the live host at the stream's rate, starts the control and poller threads, then the stream. Returns the sample rate, or a negative code.
// An exception anywhere in it (NAT-002) is caught at the end: the start is rolled back by StartRollback and the call returns -2.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeStart(JNIEnv*, jobject, jboolean chains) {
  std::lock_guard<std::mutex> lk(g_life);
  TPA_JNI_TRY
  if (g.deviceInit) return (jint)g.device.sampleRate;
#ifdef THUNDER_HAVE_LXR
  thunder_lxr_module_register();   // idempotent registry of one pointer (lxr_seam.h); pads of the LXR engines are rendered through it
#endif
  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.sampleRate = (ma_uint32)std::max(0, g_wantSr.load());   // 0: the device's native rate (n1/android-devices: or the rate the page chose in dev.open)
  cfg.dataCallback = dataCallback;
  cfg.pUserData = &g;
  applyCallbackSize(cfg);   // F4d step 2: burst-sized callbacks unless kForceCallback
  cfg.aaudio.usage = ma_aaudio_usage_media;
  cfg.notificationCallback = onDeviceNotification;
  auto eng = std::make_shared<tpa::LiveEngine>();
  StartRollback rb(eng);   // destroyed before `lk` (declared after it): the rollback runs under g_life
  { std::lock_guard<std::mutex> dl(g_dev);
    if (!initOutput(cfg)) { LOGI("ma_device_init failed"); return -1; }   // n1/android-devices: the chosen device, else the default
    g.deviceInit = true;
    rb.armed = true;
    hintResolveLocked(); }   // (F4d step 3) before the renderer thread exists: it makes its own session with these calls
  tpa::LiveEngine::Config ec; ec.sampleRate = (double)g.device.sampleRate; ec.maxBlock = 4096; ec.chains = chains == JNI_TRUE;
  ec.renderAhead = g_renderAhead.load(); ec.aheadQuanta = g_aheadQ.load(); ec.adaptive = g_adaptive.load(); ec.adaptCapQuanta = kAdaptCapQuanta;   // F4d step 3: the mode is fixed for this engine's life; the depth can still be changed (nativeSetAhead)
  std::string err;
  if (!eng->create(ec, &err)) { rb.armed = false; LOGI("live create failed: %s", err.c_str()); { std::lock_guard<std::mutex> dl(g_dev); ma_device_uninit(&g.device); g.deviceInit = false; hintCloseLocked(); } return -2; }
  // H2: the MIDI host on the live handle's thunder_midi (U37-P5-NOTES call order: create, thunder_midiout_create + devices / ports on the control thread, then the audio callback). Before the control
  // thread starts, this thread IS the control thread; afterwards every MIDI control call goes through the control thread's queue (the runner).
  g.midiOn = false;
  if (thunder_midi* cm = thunder_live_midi(eng->handle())) g.midiOn = tpa::host().engineStartExternal(cm, (double)g.device.sampleRate, &liveTsRead, nullptr);
  if (!g.midiOn) LOGI("MIDI host did not start (MIDI out and in are off)");
  eng->setTickHook([er = eng.get()] {   // (er: the hook runs on the engine's own poller thread, which the engine joins before it dies; a shared copy here could end the engine ON that thread)
    // the poller thread: the clock map's latency floor (nativeStatus only posts it); a BUSY answer keeps it pending, so it is tried again at the next tick (B5)
    { int64_t u = g_boostUntilNs.load(); if (u != 0 && monoNs() > u && g_boostUntilNs.compare_exchange_strong(u, 0)) er->setAheadFloor(floorWanted()); }   // the play boost ends here (about every 100 ms: exactness does not matter)
    const int64_t v = g.pendLatNs.load();
    if (v < 0 || !g.midiOn) return;
    const int rc = tpa::host().setOutLatencyNs(v);
    if (rc == 0) g.lastLatNs = v;
    if (rc != THUNDER_LIVE_E_BUSY) { int64_t exp = v; g.pendLatNs.compare_exchange_strong(exp, -1); }
  });
  g_boostUntilNs.store(0); g_playShortAt.store(0);
  g_aheadRunning.store(ec.renderAhead); eng->setHidden(g_hidden.load()); eng->setAheadFloor(floorWanted());
  g_bgShortAt.store(0);   // a new engine counts its short reads from 0: the floor's own count starts there too
  { tpa::RendererHooks rh; rh.start = &rendStart; rh.work = &rendWork; rh.stop = &rendStop; rh.pace = &rendPace; eng->setRendererHooks(rh); }   // F4d step 3: used only with renderAhead; the renderer starts in startThreads and fills the ring before the stream runs
  eng->setStateHook([](int st) { if (g.midiOn && st == THUNDER_LIVE_STATE_ENDED) tpa::host().setPlaying(false); });   // a song that ends by itself: the clock box goes quiet (the play and stop calls set it themselves)
  if (!eng->startThreads()) return -2;   // NAT-040: a thread failed to start: StartRollback (armed) rolls the device and engine back
  if (g.midiOn) {
    tpa::host().setControlRunner([eng](std::function<int()> fn) {
      const int rc = eng->call([fn](thunder_live*) { return fn(); }, 1500);
      return (rc == -1000 && eng->running()) ? THUNDER_LIVE_E_BUSY : rc;   // a timeout BEFORE fn started (-1000 with the thread up) is BUSY (fn never runs on this thread, F11; nothing changed, a retry is safe); -1001 (fn was already running: unknown, it may still apply) passes through as an error, NOT as BUSY (a retry could apply it twice); -1000 without a thread stays "no control thread"
    });   // a copy of the engine: the runner cannot meet a freed one
    { std::lock_guard<std::mutex> lk(g_inMu); g_inEng = eng; }
    tpa::setMidiInSink(&midiInSink);
    tpa::midiInStart();
    g_clockActive.store(false, std::memory_order_relaxed);
    if (g_clockWanted.load() && (thunder_live_caps() & THUNDER_LIVE_CAP_CLOCK_FOLLOW)) g_clockActive.store(eng->call([](thunder_live* L) { return thunder_live_clock_enable(L, 1); }) == 0, std::memory_order_relaxed);   // n1/clock-follow: a rebuilt engine starts with follow off
  }
  { std::lock_guard<std::mutex> dl(g_dev);   // resolved before the stream runs: the status call reads the xrun count and buffer size through these (under g_dev)
    g.aaLib = dlopen("libaaudio.so", RTLD_NOW);
    if (g.aaLib) { g.aaXrun = (int32_t(*)(void*))dlsym(g.aaLib, "AAudioStream_getXRunCount"); g.aaBuf = (int32_t(*)(void*))dlsym(g.aaLib, "AAudioStream_getBufferSizeInFrames");
                   g.aaTs = (int32_t(*)(void*, int32_t, int64_t*, int64_t*))dlsym(g.aaLib, "AAudioStream_getTimestamp"); g.aaWritten = (int64_t(*)(void*))dlsym(g.aaLib, "AAudioStream_getFramesWritten");
                   g.aaSetBuf = (int32_t(*)(void*, int32_t))dlsym(g.aaLib, "AAudioStream_setBufferSizeInFrames"); g.aaCap = (int32_t(*)(void*))dlsym(g.aaLib, "AAudioStream_getBufferCapacityInFrames");
                   g.aaBurst = (int32_t(*)(void*))dlsym(g.aaLib, "AAudioStream_getFramesPerBurst"); } }
  g_tune.stream = nullptr; g_tune.lastX = 0; g_tune.grows = 0; g_tune.buf = 0; g_outLat.clear(); g_outEst.reset(); g_estStream = nullptr; g_cbMax.store(0, std::memory_order_relaxed);
  rtlog_reset(&g_lrt, (int)g.device.sampleRate); g_lrtSr.store((int)g.device.sampleRate, std::memory_order_relaxed); g_lrtReset.store(false, std::memory_order_release); g_xrun.restart();   // the stream is not started yet (ma_device_start is below): no callback
  g.eng.set(eng);
  g.audioEng.store(eng.get(), std::memory_order_release);   // before the stream starts: the callback never sees a half-made engine
  int started;
  { std::lock_guard<std::mutex> dl(g_dev); started = ma_device_start(&g.device); }
  if (started != MA_SUCCESS) {
    rb.armed = false;
    rollbackStartLocked(eng);
    return -3;
  }
  rb.armed = false;   // started: from here the engine is up, and the log call below cannot undo it
  LOGI("live engine started at %u Hz (%s)", g.device.sampleRate, eng->renderAhead() ? "render-ahead" : "direct render");
  return (jint)g.device.sampleRate;
  TPA_JNI_CATCH("nativeStart", -2)
}

// The destroy order (live.h destroy, N0's nativeStop): stop the transport, let two callbacks run it, stop the stream (no more process), join the threads, destroy. g_life held.
// The slot is emptied FIRST: from then on no new JNI call gets the engine; a call already inside it holds its own copy, and destroy() below waits for / refuses it (live_engine.h).
// Also right after a failed reopen (the stream is gone, deviceInit false, the engine still there): the engine is destroyed all the same.
void teardownLocked() {
  std::shared_ptr<tpa::LiveEngine> eng = g.eng.take();
  if (!eng && !g.deviceInit) return;
  if (eng && g.deviceInit) {
    eng->call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 500);
    const int64_t c0 = eng->engineCalls();   // process calls (F4d step 3: the renderer's, with render-ahead; they go on while the stream reads the ring)
    for (int i = 0; i < 100 && eng->engineCalls() < c0 + 2; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  { std::lock_guard<std::mutex> dl(g_dev); if (g.deviceInit) { ma_device_uninit(&g.device); g.deviceInit = false; } hintCloseLocked(); }   // stops the callback
  g.audioEng.store(nullptr, std::memory_order_release);
  tpa::setMidiInSink(nullptr);
  tpa::midiInStop();   // B3: the reader leaves with the engine (joined, 200 ms bound); the next start restarts it
  { std::lock_guard<std::mutex> lk(g_inMu); g_inEng.reset(); }
  if (eng) eng->stopThreads();   // the control thread is the live handle's ONE control thread: it ends before this thread makes the MIDI control calls below. The renderer thread (F4d step 3) is joined here too, parked or not: no process call after this line
  if (g.midiOn) { g.midiOn = false; tpa::host().engineStop(); }   // the sender delivers the Stop (<= about 0.5 s), then thunder_midiout_free: BEFORE destroy (live.h thunder_live_midi)
  if (eng) eng->destroy();       // joins what is left, then thunder_live_destroy
  eng.reset();
  g.lastSlots.clear();
  g.lastLatNs = -1; g.pendLatNs = -1;
  g.pendSong.reset(); g.pendKit.reset();
  g.vtrk = false;
  g.songText.reset(); g.kitText.reset(); g.kitDoc.reset();   // the page re-sends song and kit after an engine reset: a verdict must never be judged with the old kit
  { std::lock_guard<std::mutex> dl(g_dev); if (g.aaLib) { dlclose(g.aaLib); g.aaLib = nullptr; } g.aaXrun = nullptr; g.aaBuf = nullptr; g.aaTs = nullptr; g.aaWritten = nullptr;
    g.aaSetBuf = nullptr; g.aaCap = nullptr; g.aaBurst = nullptr; g_tune.stream = nullptr; g_outLat.clear(); g_outEst.reset(); g_estStream = nullptr; }
}

JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeShutdown(JNIEnv*, jobject) { TPA_JNI_TRY
  std::lock_guard<std::mutex> lk(g_life);
  teardownLocked();
TPA_JNI_CATCH("nativeShutdown", (void)0)
}

// Before nativeReopenStream. An exception inside it left the stream in an unknown state (g_life is still held by the caller's lock_guard, g_dev was released by the unwinding): end the host as a failed
// reopen does, so the shell reports "engine down" and the page re-sends everything.
static int reopenThrew() noexcept {
  try { teardownLocked(); } catch (...) { LOGI("reopen: teardown after an exception threw too: ignored"); }
  return -1;
}

// H1c: the output changed under the host (a device was unplugged, a Bluetooth sink came or went, the stream died). The HOST stays: its sample rate, song and pads are kept. Only the stream is rebuilt, and at the
// ENGINE's rate (the new device may run at another rate: Android's mixer converts, miniaudio converts if it does not; no new create, no pad re-render, no song re-publish). The transport is stopped first
// and is NOT restarted (a defined state: stopped; the owner presses Play). process() takes the new frame0 count as a re-anchor (live.h TIME), so no seam is possible.
// Returns the stream's rate (the engine's), or -1 when no stream could be opened (the host is then ended too: the shell reports "engine down" and the page re-sends everything).
// An exception in it (NAT-002 family) leaves the stream in an unknown state: the host is ended like any other failed reopen (teardownLocked) and the call returns -1.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeReopenStream(JNIEnv*, jobject) {
  std::lock_guard<std::mutex> lk(g_life);
  TPA_JNI_TRY
  auto eng = g.eng.get();
  if (!g.deviceInit || !eng) return -2;
  eng->call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 500);
  const int64_t c0 = eng->engineCalls();
  for (int i = 0; i < 40 && eng->engineCalls() < c0 + 2; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));   // a dead stream makes no calls (and, with render-ahead, a full ring no quantum): the wait is 200 ms at most
  eng->parkRenderer();   // F4d step 3: BEFORE the stream goes. From here no process call runs until unparkRenderer (a failed reopen below goes to teardown, which joins a parked renderer)
  std::unique_lock<std::mutex> dl(g_dev);   // status / stream-state readers skip their round while the stream is rebuilt
  ma_device_uninit(&g.device);
  g.deviceInit = false;
  hintCloseLocked();   // the old stream's callback thread is gone: its session goes with it
  g_cbMax.store(0, std::memory_order_relaxed);
  eng->discardRing();   // parked and no callback: what was rendered for the old stream is dropped (the transport is stopped: tails at most), the new stream's callbacks are measured afresh
  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.sampleRate = (ma_uint32)eng->config().sampleRate;
  cfg.dataCallback = dataCallback;
  cfg.pUserData = &g;
  applyCallbackSize(cfg);   // F4d step 2: burst-sized callbacks unless kForceCallback
  cfg.aaudio.usage = ma_aaudio_usage_media;
  cfg.notificationCallback = onDeviceNotification;
  if (!initOutput(cfg)) { dl.unlock(); LOGI("reopen: ma_device_init failed: the host ends"); teardownLocked(); return -1; }   // n1/android-devices: the chosen device, else the default (a device that went away falls back here)
  g.deviceInit = true;
  eng->unparkRenderer();   // before the start: the ring is full again when the first callback reads
  if (ma_device_start(&g.device) != MA_SUCCESS) { dl.unlock(); LOGI("reopen: ma_device_start failed: the host ends"); teardownLocked(); return -1; }
  g_xrun.newStream();   // AAudio counts xruns per stream
  g_tuneGen.fetch_add(1, std::memory_order_relaxed);
  if (g.midiOn) tpa::host().remap();   // a new stream is a new AAudio timestamp pair: the clock map is published again at the next callback
  LOGI("stream reopened at the engine's %u Hz", g.device.sampleRate);
  return (jint)g.device.sampleRate;
  TPA_JNI_CATCH("nativeReopenStream", reopenThrew())
}

// n1/android-devices (dev.open): the output the NEXT nativeStart / nativeReopenStream opens: AAudio device id (0 = the system default), callback frames (0 = AAudio's burst), rate (0 = the device's own; nativeStart only).
// Not the audio thread; takes no lock (three atomics read under g_life by the start / reopen).
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetOutput(JNIEnv*, jobject, jint id, jint buf, jint sr) { TPA_JNI_TRY
  g_wantOutId.store((int32_t)id); g_wantBuf.store(tpa::outBufClamp((int)buf)); g_wantSr.store(sr > 0 ? (int)sr : 0);
  TPA_JNI_CATCH("nativeSetOutput", (void)0) }

// What opened: {"id": AAudio id of the device (0 = the default), "buf": the callback size asked (0 = AAudio's), "cb": the last callback's frames, "fell": the wanted device did not open (with take = true the flag is cleared by this call, so one reader says it once), "from": that device's id}.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeOutState(JNIEnv* env, jobject, jboolean take) { TPA_JNI_TRY
  const bool fell = take == JNI_TRUE ? g_outFell.exchange(false) : g_outFell.load();
  char b[160];
  std::snprintf(b, sizeof b, "{\"id\":%d,\"buf\":%d,\"cb\":%d,\"fell\":%s,\"from\":%d}", (int)g_openOutId.load(), g_wantBuf.load(), g_cbFrames.load(std::memory_order_relaxed), fell ? "true" : "false", (int)g_outFellFrom.load());
  return env->NewStringUTF(b);
TPA_JNI_CATCH("nativeOutState", env->NewStringUTF("{}"))
}

// The stream as the watchdog sees it: {"calls": audio callbacks since create, "state": ma_device state (3 = started), "sr", "duck"}. "{}" when no host or while the stream is being rebuilt.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeStreamState(JNIEnv* env, jobject) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return env->NewStringUTF("{}");
  std::unique_lock<std::mutex> dl(g_dev, std::try_to_lock);
  if (!dl.owns_lock() || !g.deviceInit) return env->NewStringUTF("{}");
  char b[160];
  std::snprintf(b, sizeof b, "{\"calls\":%lld,\"state\":%d,\"sr\":%u,\"duck\":%.3f}", (long long)eng->audioCalls(), (int)ma_device_get_state(&g.device), g.device.sampleRate, (double)eng->duck());
  return env->NewStringUTF(b);
TPA_JNI_CATCH("nativeStreamState", env->NewStringUTF("{}"))
}

// The shell's output gain (audio-focus ducking): 0..1, ramped by the audio thread.
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetDuck(JNIEnv*, jobject, jfloat gain) { TPA_JNI_TRY auto eng = g.eng.get(); if (eng) eng->setDuck(gain);  TPA_JNI_CATCH("nativeSetDuck", (void)0) }

// A .thunder project's bytes (UTF-8): the song and the kit. The pads are rendered HERE (the caller's thread, not the control thread, not the audio thread), then ONE control call publishes the
// song and the pads. Returns a JSON object {ok, rc, err, pads, skipped, dry, renderMs, notes[]}.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLoadProject(JNIEnv* env, jobject, jbyteArray bytes) { TPA_JNI_TRY
  std::lock_guard<std::mutex> ll(g_loadM);
  auto fail = [&](const char* why, int rc) { char b[300]; std::snprintf(b, sizeof b, "{\"ok\":false,\"rc\":%d,\"err\":\"%s\"}", rc, why); return env->NewStringUTF(b); };
  // g_life only to copy what the load needs; it is NOT held across renderPads or the engine call (a shutdown meanwhile returns at once, and the call comes back -1000 / -1001)
  std::shared_ptr<tpa::LiveEngine> eng; double sr = 0; int64_t rev = 0; std::vector<int> prevSlots;
  { std::lock_guard<std::mutex> lk(g_life); eng = g.eng.get(); if (eng) { sr = (double)g.device.sampleRate; rev = ++g.rev; prevSlots = g.lastSlots; } }
  if (!eng) return fail("engine not started", -2);
  if (!bytes) return fail("no bytes", -1);
  const jsize n = env->GetArrayLength(bytes);
  if (n <= 0) return fail("empty file", -1);
  // The task below may outlive this call if the wait times out (LiveEngine::call): everything it touches is owned by shared_ptrs it captures.
  auto textP = std::make_shared<std::string>((size_t)n, '\0');
  std::string& text = *textP;
  env->GetByteArrayRegion(bytes, 0, n, reinterpret_cast<jbyte*>(&text[0]));
  if (env->ExceptionCheck()) { env->ExceptionClear(); return fail("could not read the bytes", -1); }
  const std::string_view songT = tpa::extractMember(text, "song"), kitT = tpa::extractMember(text, "kit");
  if (songT.empty()) return fail("not a .thunder project: no song member", -3);
  double bpm = 120, lpb = 4;
  { thunder::JsonDoc sd; if (sd.parse(songT)) { bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); } }
  auto psP = std::make_shared<tpa::PadSet>();
  tpa::PadSet& ps = *psP;
  if (!kitT.empty() && !tpa::renderPads(kitT, bpm, lpb, sr, &ps, tpa::TrackSlots::Off)) return fail("the kit is unreadable", -3);
  tpa::SfHostState* sfs = &eng->sfState();   // n1/live-soundfont (the control thread exists only while the engine does: a raw pointer, no cycle through the task)
  std::shared_ptr<std::vector<uint8_t>> gmP = tpa::sfNeedsGmFont(ps, *sfs) ? gmFontBytes() : nullptr;
  auto serrP = std::make_shared<std::array<char, 256>>(); serrP->fill(0);
  std::vector<int> slots; for (auto& p : ps.pads) slots.push_back(p.slot);
  auto goneP = std::make_shared<std::vector<int>>(); std::vector<int>& gone = *goneP; for (int s : prevSlots) { bool keep = false; for (int t : slots) if (t == s) keep = true; if (!keep) gone.push_back(s); }
  auto songP = std::make_shared<const std::string>(songT); auto needP = tpa::liveSongNeed(songT, false);   // n1/live-pad-masks: the tracks each pad is played on (parsed here, off the control thread; a project load publishes no vars: vtrk off)
  tpa::LiveMaskState* lms = &eng->maskState(); tpa::KitSlotState* kss = &eng->kitSlots();
  const int rc = eng->call([=](thunder_live* L) -> int {
    tpa::PadSet& ps = *psP; char* serr = serrP->data();
    const std::string_view songT = tpa::extractMember(*textP, "song");
    int r = thunder_live_song_publish(L, (const uint8_t*)songT.data(), songT.size(), nullptr, 0, rev, serr, serrP->size());
    if (r) return r;
    kss->vtrk = false;
    for (int s : *goneP) kss->page[s] = false;
    for (auto& p : ps.pads) kss->page[p.slot] = false;
    tpa::liveMasksSong(L, *lms, songP, needP ? needP->data() : nullptr, false, false);   // n1/live-pad-masks: the state takes the song; applyLivePads below gives each live pad its tracks
    for (int s : *goneP) { r = thunder_live_pad_set(L, s, nullptr, nullptr, 0, sr); if (r) return r; }
    for (auto& p : ps.pads) {
      if (p.kitDone) continue;   // an E_BUSY retry repeats the lambda from the start: the song publish is idempotent, a pad whose take AND kit worked is already in
      if (p.block) {             // not taken yet (a taken pad has block == nullptr: its take must not be repeated, only its kit may be missing)
        r = thunder_live_pad_take(L, p.slot, p.block, p.stereo, p.frames, sr); if (r) return r;
        p.block = nullptr;
      }
      r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r;
      p.kitDone = true;
    }
    tpa::applySfPads(L, *psP, *sfs, gmP.get());   // n1/live-soundfont: the SoundFont pads (a refused one is silent and marked for SongFit)
    r = thunder_live_pads_publish(L); if (r) return r;
    tpa::applyLivePads(L, *psP, nullptr, lms);   // live engines (bass, vox, acid, mach, the pump synths' live twins): after the pads, so the twin is in place first; a refused one keeps its twin. n1/live-pad-masks: only the song's tracks
    return 0;
  }, 20000);
  { std::lock_guard<std::mutex> lk(g_life);   // write back only to the engine this load ran on (a shutdown / reset meanwhile: the results are dropped)
    if (g.eng.get() == eng) {
      if (rc == 0) { g.lastSlots = slots; g.vtrk = false; }
      else { for (int t : slots) { bool have = false; for (int s : g.lastSlots) if (s == t) have = true; if (!have) g.lastSlots.push_back(t); } }   // a failed / timed-out load may have put some pads in: the next load removes the union
    } }
  std::string notes;
  for (size_t i = 0; i < ps.notes.size() && i < 8; i++) { if (i) notes += ","; notes += "\"" + jsonEscape(ps.notes[i]) + "\""; }
  // A-05: no fixed-size buffer (a long escaped `err` cut the tail and the JSON); every byte goes through toJniUtf8 (a pad name cut mid-character, an emoji: invalid modified UTF-8 aborts under CheckJNI)
  const std::string errJ = jsonEscape(serrP->data());
  const int hn = std::snprintf(nullptr, 0, "{\"ok\":%s,\"rc\":%d,\"err\":\"%s\",\"pads\":%zu,\"skipped\":%d,\"dry\":%d,\"renderMs\":%.0f,\"bpm\":%.1f,\"notes\":[", rc == 0 ? "true" : "false", rc, errJ.c_str(), ps.pads.size(), ps.skipped, ps.dry, ps.ms, bpm);
  std::string head((size_t)(hn > 0 ? hn : 0) + 1, '\0');
  if (hn > 0) std::snprintf(&head[0], head.size(), "{\"ok\":%s,\"rc\":%d,\"err\":\"%s\",\"pads\":%zu,\"skipped\":%d,\"dry\":%d,\"renderMs\":%.0f,\"bpm\":%.1f,\"notes\":[", rc == 0 ? "true" : "false", rc, errJ.c_str(), ps.pads.size(), ps.skipped, ps.dry, ps.ms, bpm);
  head.resize((size_t)(hn > 0 ? hn : 0));
  return env->NewStringUTF(tpa::toJniUtf8(head + notes + "]}").c_str());
TPA_JNI_CATCH("nativeLoadProject", env->NewStringUTF("{\"ok\":false,\"rc\":-5,\"err\":\"out of memory\"}"))
}

// Before a play command is posted (see kPlayQuanta). The caller's thread sleeps here, at most kPlayFillWaitMs.
static void playBoost(tpa::LiveEngine* eng) {
  if (!eng->renderAhead()) return;
  g_boostUntilNs.store(monoNs() + kPlayBoostNs); eng->setAheadFloor(floorWanted());
  for (int i = 0; i < kPlayFillWaitMs / 2 && !eng->aheadFull(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  g_playCount.fetch_add(1); g_playShortAt.store(eng->shortReads());
}

JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlay(JNIEnv*, jobject, jint row) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  playBoost(eng.get());
  const uint32_t seed = (uint32_t)(monoNs() & 0x7fffffff) | 1u;
  tpa::LiveMaskState* lms = &eng->maskState();   // n1/live-pad-masks (a raw pointer: no cycle through the task)
  return eng->call([=](thunder_live* L) {
    thunder_live_play_opts po; std::memset(&po, 0, sizeof po);
    po.size = (uint32_t)sizeof po; po.t0 = THUNDER_LIVE_NOW; po.mode = THUNDER_LIVE_MODE_SONG; po.row = row; po.pdc_mode = 1; po.random_seed = seed; po.spp = -1;
    int r = thunder_live_meters_want(L, 30.0); (void)r;
    tpa::liveMasksPlay(L, *lms, po.mode, po.track, po.sect, po.phrase);   // n1/live-pad-masks: a song-mode play after a section / phrase one: the song's own tracks again
    if (g.midiOn) tpa::host().setPlayingDirect(true);   // before play: a port set after play() is in force for its Start (live.h), the transport flag first
    return thunder_live_play(L, &po);
  });
TPA_JNI_CATCH("nativePlay", THUNDER_LIVE_E_MEMORY)
}

JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeTransportStop(JNIEnv*, jobject, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([=](thunder_live* L) { const int r = thunder_live_stop(L, at); if (r == 0 && g.midiOn) tpa::host().setPlayingDirect(false); return r; });
TPA_JNI_CATCH("nativeTransportStop", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeBpm(JNIEnv*, jobject, jdouble bpm, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([=](thunder_live* L) { return thunder_live_bpm(L, bpm, at); });
TPA_JNI_CATCH("nativeBpm", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLoop(JNIEnv*, jobject, jint has, jint y0, jint y1, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([=](thunder_live* L) { return thunder_live_loop(L, has, y0, y1, at); });
TPA_JNI_CATCH("nativeLoop", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeMixSet(JNIEnv*, jobject, jint track, jint key, jdouble value, jdouble ramp, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([=](thunder_live* L) { return thunder_live_mix_set(L, track, key, value, ramp, at); });
TPA_JNI_CATCH("nativeMixSet", THUNDER_LIVE_E_MEMORY)
}

// The poller's latest state as JSON. Also hands AAudio's xrun count and buffer size to the host (the poller thread passes them to thunder_live_host_stats every 100 ms).
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeStatus(JNIEnv* env, jobject) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return env->NewStringUTF("{}");
  int64_t newLatNs = -1;
  { std::unique_lock<std::mutex> dl(g_dev, std::try_to_lock);   // the stream pointer and the two AAudio calls on it: start / teardown / reopen change them only under g_dev; a busy lock skips this round
    if (dl.owns_lock() && g.deviceInit) {
      // miniaudio re-routes an AAudio stream BY ITSELF (headphones, Bluetooth): its job closes and reopens pStreamPlayback under rerouteLock on its own thread. Every read of the pointer and every AAudio call on it is inside this lock (taken after g_dev; ma_device_uninit, which destroys it, runs under g_dev too).
      // ma_mutex is a pthread mutex on Android: TRY-lock (this call can come from the main thread, and a reroute holds the lock for as long as the reopen takes): a busy lock skips this round, like g_dev above.
      if (pthread_mutex_trylock((pthread_mutex_t*)&g.device.aaudio.rerouteLock) == 0) {
        void* stream = (void*)g.device.aaudio.pStreamPlayback;
        if (stream) {
          const int x = g.aaXrun ? g.aaXrun(stream) : 0;
          const int b = tuneLocked(stream, x, g.aaBuf ? g.aaBuf(stream) : 0, (int)g.device.sampleRate);   // F4: may grow the buffer first; the stats then report the new size
          // 3 Dec: the output latency is what AAudio's timestamp says (buffer + HAL + DAC), not just the buffer: the page delays its playhead by it. Read here on the poller (rerouteLock held, so the stream cannot close);
          // a missing timestamp falls back to the buffer size. The audio thread is not involved.
          if (stream != g_estStream) { g_estStream = stream; g_outEst.reset(); }
          int64_t tp = 0, tn = 0; int tsRc = -1; const bool tsOk = g.aaTs && g.aaWritten && (tsRc = g.aaTs(stream, CLOCK_MONOTONIC, &tp, &tn)) == 0;
          if (tsOk) g_tsOk.fetch_add(1, std::memory_order_relaxed); else { g_tsFail.fetch_add(1, std::memory_order_relaxed); g_tsErr.store(tsRc, std::memory_order_relaxed); }
          const int latF = g_outEst.update(tsOk, tp, tn, tsOk ? g.aaWritten(stream) : 0, monoNs(), (int)g.device.sampleRate, b);
          g_outLat.set(latF, (int)g.device.sampleRate); g_latSmF.store(latF, std::memory_order_relaxed); g_latRawF.store((int)g_outEst.raw(), std::memory_order_relaxed);
          const uint64_t sh = eng->shortReads();   // F4d step 3: a short read of the ring is heard like an xrun: the host's underrun figure is the two together
          eng->setHostStats(latF, (x > 0 ? x : 0) + (int)(sh > 0x3fffffffu ? 0x3fffffffu : sh));   // outLat = the AAudio-timestamp latency (floor: the buffer size; the buffer size alone when no timestamp)
          // F2: the xruns AAudio counted since the A5 run began reach the gate's logger (N0 does the same in jni.cpp): "0 underruns" is then a measurement
          rtlog_host_underruns(&g_lrt, g_xrun.onStream(x));
          if (g.midiOn && b > 0 && g.device.sampleRate > 0) {   // the clock map's floor: one output buffer (an upper bound, as the host stats use it); only when it changed
            const int64_t ns = (int64_t)b * 1000000000LL / (int64_t)g.device.sampleRate;
            if (ns != g.lastLatNs.load()) newLatNs = ns; else g.pendLatNs.store(-1);   // back at the accepted value: drop a stale pending one;   // handed to the poller below: setOutLatencyNs goes through the control thread (up to 1.5 s): never on this (maybe main) thread
          }
        }
        ma_mutex_unlock(&g.device.aaudio.rerouteLock);
      }
      hintPollLocked();   // F4d step 1: a hint session for the callback thread (g_dev held, the stream up)
    } }
  if (newLatNs >= 0) g.pendLatNs.store(newLatNs);   // B1: posted, not called
  return env->NewStringUTF(eng->statusJson().c_str());
TPA_JNI_CATCH("nativeStatus", env->NewStringUTF("{}"))
}
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeStats(JNIEnv* env, jobject) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return env->NewStringUTF("{}");
  return env->NewStringUTF(eng->statsJson().c_str());
TPA_JNI_CATCH("nativeStats", env->NewStringUTF("{}"))
}

JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRtReset(JNIEnv*, jobject) { TPA_JNI_TRY std::lock_guard<std::mutex> dl(g_dev); if (g.deviceInit) { g_lrtSr.store((int)g.device.sampleRate, std::memory_order_relaxed); g_lrtReset.store(true, std::memory_order_release); g_xrun.beginRun(); }  TPA_JNI_CATCH("nativeRtReset", (void)0) }   // NAT-036: the callback resets the logger (it was reset here, under g_dev, which the callback never takes)
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRtSnapshot(JNIEnv* env, jobject) { TPA_JNI_TRY
  char b[600];
  if (g_lrtReset.load(std::memory_order_acquire)) { std::snprintf(b, sizeof b, "{\"pending\":1,\"sr\":%d}", g_lrtSr.load(std::memory_order_relaxed)); return env->NewStringUTF(b); }   // NAT-036: a reset the callback has not done yet (Rt.kt reads `pending`, as for the N0 host)
  tpa::formatRtSnapshot(b, sizeof b, g_lrtSr.load(std::memory_order_relaxed), rtlog_read(&g_lrt), g_outLat.ms());
  return env->NewStringUTF(b);
TPA_JNI_CATCH("nativeRtSnapshot", env->NewStringUTF("{}"))
}


// ============================== H1b: the CORE-BRIDGE v1 messages (docs/port/N2-PLAN.md section 2) ================================================================================
// Every call below runs on the caller's thread and hands its CONTROL work to the control thread (LiveEngine::call). Big messages arrive as the page's raw JSON text (UTF-8 bytes) and the members are cut
// out with extractMember, so the song is parsed once, by the core.
namespace {
std::shared_ptr<std::vector<uint8_t>> bytesOf(JNIEnv* env, jbyteArray a) {
  auto v = std::make_shared<std::vector<uint8_t>>();
  if (!a) return v;
  const jsize n = env->GetArrayLength(a);
  if (n <= 0) return v;
  v->resize((size_t)n);
  env->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte*>(v->data()));
  if (env->ExceptionCheck()) { env->ExceptionClear(); v->clear(); }
  return v;
}
long long numOf(std::string_view s, long long def) { if (s.empty()) return def; return std::strtoll(std::string(s).c_str(), nullptr, 10); }
jstring jstr(JNIEnv* env, const std::string& s) { return env->NewStringUTF(s.c_str()); }
std::string loadJson(bool ok, int rc, const std::string& err, const char* extra = "") {
  char b[600]; std::snprintf(b, sizeof b, "{\"ok\":%s,\"rc\":%d,\"err\":\"%s\"%s}", ok ? "true" : "false", rc, jsonEscape(err).c_str(), extra); return b;
}
}  // namespace

// song.load {S, vars, rev}: the whole song text to thunder_live_song_publish (ruling D3: no patches). Remembers the song's bpm and lpb for the pad render of the next kit.load.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSongLoad(JNIEnv* env, jobject, jbyteArray msg) { TPA_JNI_TRY
  std::lock_guard<std::mutex> ll(g_loadM);
  std::shared_ptr<tpa::LiveEngine> eng; long long nextRev = 0;
  { std::lock_guard<std::mutex> lk(g_life); eng = g.eng.get(); if (eng) { resolvePendingLocked(); nextRev = ++g.rev; } }
  if (!eng) return jstr(env, loadJson(false, -2, "engine not started"));
  auto m = bytesOf(env, msg);
  const std::string_view mv((const char*)m->data(), m->size());
  std::string_view S = tpa::extractMember(mv, "S"), V = tpa::extractMember(mv, "vars");
  if (S.empty()) return jstr(env, loadJson(false, -3, "song.load without S"));
  if (V == "null") V = std::string_view();
  const long long rev = numOf(tpa::extractMember(mv, "rev"), nextRev);
  auto text = std::make_shared<std::string>(S);
  auto vars = std::make_shared<std::string>(V);
  auto serr = std::make_shared<std::array<char, 256>>(); serr->fill(0);
  double bpm = 120, lpb = 4;
  thunder::JsonDoc sd; if (sd.parse(*text)) { bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); }
  auto pend = std::make_shared<tpa::PendingLoad>(); pend->songText = text; pend->bpm = bpm; pend->lpb = lpb;
  const bool vtrk = tpa::liveVarsVtrk(*vars); pend->vtrk = vtrk;
  // "A kit slot per track" changed: the slots whose kind follows it are rendered again here (the hold differs), outside g_life and the engine call.
  std::shared_ptr<std::string> kitText; std::shared_ptr<thunder::JsonDoc> kitDoc; double sr = 0; tpa::TrackSlots was = tpa::TrackSlots::Off;
  { std::lock_guard<std::mutex> lk(g_life);
    if (g.eng.get() == eng) { was = trackSlotsLocked(); kitText = g.pendKit ? g.pendKit->kitText : g.kitText; kitDoc = g.pendKit ? g.pendKit->kitDoc : g.kitDoc; sr = (double)g.device.sampleRate; } }
  auto kcP = std::make_shared<tpa::KindChange>();
  if (kitText && vtrk != (was == tpa::TrackSlots::On)) tpa::renderKindChange(*kitText, bpm, lpb, sr, vtrk, kcP.get());
  tpa::KitSlotState* kss = &eng->kitSlots(); auto needP = tpa::liveSongNeed(*text, vtrk); tpa::LiveMaskState* lms = &eng->maskState();   // n1/live-pad-masks: parsed here, off the control thread
  int rc = eng->call([=](thunder_live* L) { const int x = pend->published.load() ? 0 : thunder_live_song_publish(L, (const uint8_t*)text->data(), text->size(), vars->empty() ? nullptr : (const uint8_t*)vars->data(), vars->size(), rev, serr->data(), serr->size()); if (x == 0) { if (!pend->published.exchange(true)) tpa::liveMasksSong(L, *lms, text, needP ? needP->data() : nullptr, vtrk); kss->vtrk = vtrk; if (kitDoc && tpa::applyKindChange(L, kitDoc->root(), *kcP, *kss, sr) == THUNDER_LIVE_E_BUSY) return (int)THUNDER_LIVE_E_BUSY; } return x; }, 20000);   // (masks: an edit that adds a track to a live pad widens it; a refusal of the widen is not the load's error)
  if (rc == THUNDER_LIVE_E_BUSY && pend->published.load()) rc = 0;   // (the song IS in: pads that found no room for the whole wait are not its error; a retry above never publishes it twice)
  {
    std::lock_guard<std::mutex> lk(g_life);
    if (g.eng.get() == eng) {   // only to the engine the song went to
      if (rc == 0) { g.songText = text; g.bpm = bpm; g.lpb = lpb; g.vtrk = vtrk; g.pendSong.reset(); }   // confirmed
      else if (rc == -1001) { resolvePendingLocked(); g.pendSong = pend; resolvePendingLocked(); }   // running when the wait ended: the task promotes it when it publishes (NAT-021)
    }   // -1000 / any other failure: nothing was published, the cache keeps the song the core has
  }
  return jstr(env, loadJson(rc == 0, rc, serr->data()));
TPA_JNI_CATCH("nativeSongLoad", env->NewStringUTF("{\"ok\":false,\"rc\":-5,\"err\":\"out of memory\"}"))
}

// kit.load {kit, rev}: the core renders every pad it can (PadFiller) and publishes them with the kit entries; a pad it cannot render stays empty for the page to `put`. The answer says which.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeKitLoad(JNIEnv* env, jobject, jbyteArray msg) { TPA_JNI_TRY
  std::lock_guard<std::mutex> ll(g_loadM);
  std::shared_ptr<tpa::LiveEngine> eng; double bpm = 120, lpb = 4, sr = 0; std::vector<int> prevSlots; tpa::TrackSlots ts = tpa::TrackSlots::Off;
  { std::lock_guard<std::mutex> lk(g_life); eng = g.eng.get(); if (eng) { resolvePendingLocked(); ts = trackSlotsLocked(); bpm = g.bpm; lpb = g.lpb; sr = (double)g.device.sampleRate; prevSlots = g.lastSlots; } }
  if (!eng) return jstr(env, loadJson(false, -2, "engine not started"));
  auto m = bytesOf(env, msg);
  const std::string_view kitT = tpa::extractMember(std::string_view((const char*)m->data(), m->size()), "kit");
  if (kitT.empty()) return jstr(env, loadJson(false, -3, "kit.load without kit"));
  auto kitText = std::make_shared<std::string>(kitT);
  auto kitDoc = std::make_shared<thunder::JsonDoc>();
  if (!kitDoc->parse(*kitText)) return jstr(env, loadJson(false, -3, "the kit is unreadable"));   // NAT-020: a refusal changes nothing: the published pads and the cached kit stay as they are
  auto psP = std::make_shared<tpa::PadSet>();
  if (!tpa::renderPads(*kitText, bpm, lpb, sr, psP.get(), ts)) return jstr(env, loadJson(false, -3, "the kit is unreadable"));   // NAT-020: valid JSON that is no kit (no voices array): refused BEFORE any pad is removed or published
  tpa::SfHostState* sfs = &eng->sfState();   // n1/live-soundfont
  std::shared_ptr<std::vector<uint8_t>> gmP = tpa::sfNeedsGmFont(*psP, *sfs) ? gmFontBytes() : nullptr;
  std::vector<int> slots; for (auto& p : psP->pads) slots.push_back(p.slot);
  auto goneP = std::make_shared<std::vector<int>>(); for (int s : prevSlots) { bool keep = false; for (int t : slots) if (t == s) keep = true; if (!keep) goneP->push_back(s); }
  auto pend = std::make_shared<tpa::PendingLoad>(); pend->kitText = kitText; pend->kitDoc = kitDoc; pend->slots = slots;
  tpa::LiveMaskState* lms = &eng->maskState(); tpa::KitSlotState* kss = &eng->kitSlots();   // n1/live-pad-masks
  const int rc = eng->call([=](thunder_live* L) -> int {
    int r;
    for (int s : *goneP) { r = thunder_live_pad_set(L, s, nullptr, nullptr, 0, sr); if (r) return r; kss->page[s] = false; }
    for (auto& p : psP->pads) {
      if (p.kitDone) continue;   // an E_BUSY retry repeats the lambda from the start: a pad whose take AND kit worked is in
      if (p.block) {             // a taken pad (block == nullptr) is never taken again; only its kit may be missing
        r = thunder_live_pad_take(L, p.slot, p.block, p.stereo, p.frames, sr); if (r) return r;
        p.block = nullptr; kss->page[p.slot] = false;
      }
      r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r;
      p.kitDone = true;
    }
    tpa::applySfPads(L, *psP, *sfs, gmP.get());   // n1/live-soundfont: the SoundFont pads (a refused one is silent and marked for SongFit)
    r = thunder_live_pads_publish(L); if (r) return r;
    tpa::applyLivePads(L, *psP, nullptr, lms);   // live engines (bass, vox, acid, mach, the pump synths' live twins): after the pads, so the twin is in place first; a refused one keeps its twin. n1/live-pad-masks: the song's tracks only
    pend->published.store(true);            // NAT-021: a wait that timed out while this ran learns of the success from here (an atomic: no lock on the control thread)
    return 0;
  }, 20000);
  { std::lock_guard<std::mutex> lk(g_life);   // write back only to the engine this load ran on (a shutdown / reset meanwhile: the results are dropped)
    if (g.eng.get() == eng) {
      if (rc == 0) { g.kitText = kitText; g.kitDoc = kitDoc; g.lastSlots = slots; g.pendKit.reset(); }   // NAT-022: the cached kit follows a CONFIRMED publish only (a dropped task, -1000, never ran)
      else {
        if (rc == -1001) { resolvePendingLocked(); g.pendKit = pend; resolvePendingLocked(); }   // may still publish: promoted when it does
        if (rc != -1000) for (int t : slots) { bool have = false; for (int s : g.lastSlots) if (s == t) have = true; if (!have) g.lastSlots.push_back(t); } }   // a failed / timed-out load (-1000, -1001) may have put some pads in: the next load removes the union
    } }
  std::string empty; for (size_t i = 0; i < kitDoc->root().arr("voices").size() && i < 256; i++) { bool have = false; for (int s : slots) if (s == (int)i) have = true; if (!have && kitDoc->root().arr("voices").at(i).isObj()) { if (!empty.empty()) empty += ","; empty += std::to_string(i); } }
  char extra[200]; std::snprintf(extra, sizeof extra, ",\"pads\":%zu,\"skipped\":%d,\"dry\":%d,\"renderMs\":%.0f,\"empty\":[%s]", psP->pads.size(), psP->skipped, psP->dry, psP->ms, empty.c_str());
  return jstr(env, loadJson(rc == 0, rc, "", extra));
TPA_JNI_CATCH("nativeKitLoad", env->NewStringUTF("{\"ok\":false,\"rc\":-5,\"err\":\"out of memory\"}"))
}

// pad.set {slot, voice, rev}: ONE pad's voice changed (the kit's voice list did not). Renders that voice only (renderOnePad, outside g_life and outside the engine call), publishes it (publishOnePad: take + kit, or a pad_set with no frames
// when the core cannot render it; pads_publish; pad_live / pad_live_clear for THAT slot), and patches the stored kit text for the slot (nativeFit / nativePadTake read it). {ok, rc, err, pads, skipped, dry, renderMs, empty:[slot if not rendered]};
// rc -3: no kit yet / a slot that is not a voice of the kit: the page then sends kit.load.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePadSet(JNIEnv* env, jobject, jbyteArray msg) { TPA_JNI_TRY
  std::lock_guard<std::mutex> ll(g_loadM);
  std::shared_ptr<tpa::LiveEngine> eng; double bpm = 120, lpb = 4, sr = 0; std::shared_ptr<std::string> oldKit; tpa::TrackSlots ts = tpa::TrackSlots::Off;
  { std::lock_guard<std::mutex> lk(g_life); eng = g.eng.get(); if (eng) { resolvePendingLocked(); ts = trackSlotsLocked(); bpm = g.bpm; lpb = g.lpb; sr = (double)g.device.sampleRate; oldKit = g.kitText; } }
  if (!eng) return jstr(env, loadJson(false, -2, "engine not started"));
  if (!oldKit) return jstr(env, loadJson(false, -3, "pad.set before any kit.load"));
  auto m = bytesOf(env, msg);
  const std::string_view mv((const char*)m->data(), m->size());
  const std::string_view slotT = tpa::extractMember(mv, "slot"), voiceT = tpa::extractMember(mv, "voice");
  if (slotT.empty() || voiceT.empty()) return jstr(env, loadJson(false, -3, "pad.set without slot or voice"));
  const long long slot = numOf(slotT, -1);
  if (slot < 0 || slot >= THUNDER_LIVE_PADS) return jstr(env, loadJson(false, -3, "pad.set: slot out of range"));
  auto kitText = std::make_shared<std::string>();
  if (!tpa::kitWithVoice(*oldKit, (size_t)slot, voiceT, kitText.get())) return jstr(env, loadJson(false, -3, "pad.set: the slot is not a voice of the kit (send kit.load)"));
  auto kitDoc = std::make_shared<thunder::JsonDoc>();
  if (!kitDoc->parse(*kitText)) return jstr(env, loadJson(false, -3, "the kit is unreadable"));
  auto psP = std::make_shared<tpa::PadSet>();
  if (!tpa::renderOnePad(*kitText, (size_t)slot, bpm, lpb, sr, psP.get(), ts)) return jstr(env, loadJson(false, -3, "pad.set: the slot is not a voice of the kit"));
  const bool rendered = !psP->pads.empty();
  const int sl = (int)slot;
  tpa::SfHostState* sfs = &eng->sfState();   // n1/live-soundfont
  std::shared_ptr<std::vector<uint8_t>> gmP = tpa::sfNeedsGmFont(*psP, *sfs, sl) ? gmFontBytes() : nullptr;
  auto pend = std::make_shared<tpa::PendingLoad>(); pend->kitText = kitText; pend->kitDoc = kitDoc; pend->padSlot = sl; pend->rendered = rendered;
  tpa::LiveMaskState* lms = &eng->maskState(); tpa::KitSlotState* kss = &eng->kitSlots();   // n1/live-pad-masks
  const int rc = eng->call([=](thunder_live* L) -> int { const int x = tpa::publishOnePad(L, *psP, sl, sr, sfs, gmP.get(), lms); if (x == 0) { pend->published.store(true); kss->page[sl] = false; } return x; }, 20000);
  { std::lock_guard<std::mutex> lk(g_life);   // write back only to the engine this ran on
    if (g.eng.get() == eng) {
      if (rc == 0) { g.kitText = kitText; g.kitDoc = kitDoc; g.pendKit.reset(); }   // NAT-022: the patched kit is cached only after a CONFIRMED publish
      else if (rc == -1001) { resolvePendingLocked(); g.pendKit = pend; resolvePendingLocked(); }
      if (rc != -1000) tpa::padSlotUpdate(g.lastSlots, sl, rendered, rc == 0);   // (a failed or unknown call may have put the pad in; a dropped task -1000 changed nothing)
    } }
  char extra[200]; std::snprintf(extra, sizeof extra, ",\"pads\":%zu,\"skipped\":%d,\"dry\":%d,\"renderMs\":%.0f,\"empty\":[%s],\"padSet\":true", psP->pads.size(), psP->skipped, psP->dry, psP->ms, rendered ? "" : std::to_string(sl).c_str());
  return jstr(env, loadJson(rc == 0, rc, "", extra));
TPA_JNI_CATCH("nativePadSet", env->NewStringUTF("{\"ok\":false,\"rc\":-5,\"err\":\"out of memory\"}"))
}

// SongFit over the last song and kit: the bridge's `fit` event (songfit.h). Chains count as available only when the host was made with F_CHAINS.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFit(JNIEnv* env, jobject, jlong rev, jint flags) { TPA_JNI_TRY   // flags: bit 0 the page's live transpose is on (lxp), bit 1 it follows an external MIDI clock
  // Review P2-2: g_life only to copy the engine flag and the two texts (shared_ptrs keep the strings alive); songFit parses the whole song (up to 16 MiB) OUTSIDE it: a shutdown / start / reset never waits behind a fit (as nativePadTake, A3)
  std::shared_ptr<std::string> song, kit;
  uint32_t caps = thunder_live_caps();
  bool lxr = false;
  std::shared_ptr<tpa::LiveEngine> fitEng;   // n1/live-soundfont: kept alive while songFit reads its SoundFont state
  { std::lock_guard<std::mutex> lk(g_life);
    auto eng = g.eng.get(); fitEng = eng; if (eng) resolvePendingLocked(); if (!eng || !g.songText) return jstr(env, "{\"t\":\"fit\",\"ok\":false,\"reasons\":[{\"code\":\"none\",\"text\":\"no song loaded\"}]}");
#ifdef THUNDER_LIVE_F_CHAINS
    if (!eng->chainsOn()) caps &= ~(uint32_t)THUNDER_LIVE_CAP_CHAINS;
#endif
    song = g.songText; kit = g.kitText; }
#ifdef THUNDER_HAVE_LXR
  lxr = thunder_lxr_api() != nullptr;
#endif
  if (!(flags & 4)) caps &= ~(uint32_t)THUNDER_LIVE_CAP_CLOCK_FOLLOW;   // n1/clock-follow: bit 2 = `clock.follow` is on; until then clock-in needs the page's engine
  tpa::FitContext ctx; ctx.lxpActive = (flags & 1) != 0; ctx.clockIn = (flags & 2) != 0;
  ctx.sfGmFont = haveAssets(); ctx.sf = fitEng ? &fitEng->sfState() : nullptr;   // n1/live-soundfont
  return jstr(env, tpa::songFit(*song, kit ? std::string_view(*kit) : std::string_view(), caps, 0, lxr, ctx).json(rev));
TPA_JNI_CATCH("nativeFit", env->NewStringUTF("{\"t\":\"fit\",\"ok\":false,\"reasons\":[{\"code\":\"none\",\"text\":\"out of memory\"}]}"))
}

// put + buf.use kind 'pad': `l` (and `r` for a stereo pad) are little-endian float32 as the page sent them. The block comes from thunder_live_alloc, all of L then all of R (pad_take's layout).
// The kit entry (choke, syn, rel) is the one of the last kit.load for that slot (0, 0, 0 without one). The caller publishes with nativePadsPublish.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePadTake(JNIEnv* env, jobject, jint pad, jbyteArray l, jbyteArray r, jint frames, jdouble rate) { TPA_JNI_TRY
  // A3 (verifier): g_life only to copy the engine and the kit entry; it is NOT held across the alloc, the copy or the control call (up to 10 s): a shutdown / start / reopen must not wait behind a pad take
  std::shared_ptr<tpa::LiveEngine> eng; std::shared_ptr<std::string> kitText; std::shared_ptr<thunder::JsonDoc> kitDoc;
  { std::lock_guard<std::mutex> lk(g_life);
    eng = g.eng.get(); if (!eng) return -2;
    kitText = g.kitText; kitDoc = g.kitDoc; }
  if (frames <= 0 || pad < 0 || pad >= THUNDER_LIVE_PADS || !l) return -1;
  const jsize nl = env->GetArrayLength(l), nr = r ? env->GetArrayLength(r) : 0;
  const int ch = r ? 2 : 1;
  if ((jlong)nl < (jlong)frames * 4 || (r && (jlong)nr < (jlong)frames * 4)) return -1;
  if (const int lim = tpa::padUploadCheck(frames, ch, eng->config().padBytes)) return lim;   // NAT-012: judged BEFORE the staging block is allocated and copied
  float* b = thunder_live_alloc((int64_t)frames * ch);
  if (!b) return THUNDER_LIVE_E_MEMORY;
  auto blk = tpa::adoptPadBlock(b);   // NAT-013: the raw block is freed by a guard if the holder's allocation throws, then by the holder on every failure, including a task dropped at the timeout (verify-n2 F9)
  env->GetByteArrayRegion(l, 0, (jsize)frames * 4, reinterpret_cast<jbyte*>(b));
  if (r) env->GetByteArrayRegion(r, 0, (jsize)frames * 4, reinterpret_cast<jbyte*>(b + frames));
  if (env->ExceptionCheck()) { env->ExceptionClear(); return -1; }
  tpa::KitSlotState* kss = &eng->kitSlots();
  const int rc = eng->call([=](thunder_live* L) {
    if (blk->owned) {   // an E_BUSY retry repeats the lambda from the start: once the core has the block (owned == false) pad_take must NOT be called again, only pad_kit
      int x = thunder_live_pad_take(L, pad, blk->p, r ? 1 : 0, frames, rate);   // E_BUSY: not taken, the retry repeats it
      if (x) return x;
      blk->owned = false;   // the core has the block
      kss->page[pad] = true;
    }
    int choke = 0; bool syn = false; double rel = 0;   // worked out HERE (the control thread), so a song with another "kit slot per track" cannot overtake it
    if (kitText && kitDoc) tpa::kitEntryOf(kitDoc->root(), (size_t)pad, &choke, &syn, &rel, kss->vtrk ? tpa::TrackSlots::On : tpa::TrackSlots::Off);
    return thunder_live_pad_kit(L, pad, choke, syn ? 1 : 0, rel);
  }, 10000);
  return rc;
TPA_JNI_CATCH("nativePadTake", THUNDER_LIVE_E_MEMORY)
}
// buf.use kind 'pad' with frames 0: the page took the pad out (live.h pad_set: frames == 0 removes; its variations and chop data go with it). Audible at the page's pads.commit.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePadRemove(JNIEnv*, jobject, jint pad) { TPA_JNI_TRY
  std::shared_ptr<tpa::LiveEngine> eng; double sr = 0;
  { std::lock_guard<std::mutex> lk(g_life); eng = g.eng.get(); if (!eng) return -2; sr = (double)g.device.sampleRate; }
  if (pad < 0 || pad >= THUNDER_LIVE_PADS) return -1;
  tpa::KitSlotState* kss = &eng->kitSlots();
  return eng->call([=](thunder_live* L) { const int x = thunder_live_pad_set(L, pad, nullptr, nullptr, 0, sr); if (x == 0) kss->page[pad] = true; return x; }, 10000);
TPA_JNI_CATCH("nativePadRemove", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePadsPublish(JNIEnv*, jobject) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([](thunder_live* L) { return thunder_live_pads_publish(L); }, 10000);
TPA_JNI_CATCH("nativePadsPublish", THUNDER_LIVE_E_MEMORY)
}
// A MUT / GEN variation (buf.use kind 'var'): mono float32 in `l`.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeVarSet(JNIEnv* env, jobject, jint ii, jint kind, jint num, jint pad, jbyteArray l, jint frames, jdouble rate) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng || !l || frames <= 0) return -2;
  if ((jlong)env->GetArrayLength(l) < (jlong)frames * 4) return -1;
  if (const int lim = tpa::padUploadCheck(frames, 1, eng->config().padBytes)) return lim;   // NAT-012: the staging vector is made only for a size the core could accept
  auto v = std::make_shared<std::vector<float>>((size_t)frames);
  env->GetByteArrayRegion(l, 0, (jsize)frames * 4, reinterpret_cast<jbyte*>(v->data()));
  return eng->call([=](thunder_live* L) { return thunder_live_var_set(L, ii, kind, num, pad, v->data(), frames, rate); }, 10000);
TPA_JNI_CATCH("nativeVarSet", THUNDER_LIVE_E_MEMORY)
}

// play {mode,row,at?,...}: every field of thunder_live_play_opts the page can send. t0 < 0: the next quantum + 0.08 s.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlayEx(JNIEnv*, jobject, jint mode, jint row, jint track, jint sect, jint phrase, jint hasLoop, jint y0, jint y1, jlong t0, jint hasSeed, jint seed, jint pdc, jlong onlyBits, jint hasOnly, jint countIn) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  playBoost(eng.get());
  const uint32_t rs = (uint32_t)(monoNs() & 0x7fffffff) | 1u;
  tpa::LiveMaskState* lms = &eng->maskState();   // n1/live-pad-masks (a raw pointer: no cycle through the task)
  return eng->call([=](thunder_live* L) {
    thunder_live_play_opts po; std::memset(&po, 0, sizeof po);
    po.size = (uint32_t)sizeof po; po.t0 = t0 < 0 ? THUNDER_LIVE_NOW : t0; po.mode = mode; po.row = row; po.track = track; po.sect = sect; po.phrase = phrase;
    po.has_loop = hasLoop; po.loop_y0 = y0; po.loop_y1 = y1; po.has_seed = hasSeed; po.seed = (uint32_t)seed; po.random_seed = rs; po.spp = -1; po.pdc_mode = pdc;
    po.only = (uint64_t)onlyBits; po.has_only = hasOnly; po.count_in = countIn;   // REC-NATIVE
    (void)thunder_live_meters_want(L, 30.0);   // 2 Dec (owner, beta 1099: no meters): the page's PLAY comes HERE, and only nativePlay (the shell's own test PLAY) asked for the 70-float `meters` record, so the Mixer's track / master meters (build 722) had no record unless a meters.want happened to be in force. As nativePlay and the desktop LiveHost::play: 30 a second at every PLAY
    tpa::liveMasksPlay(L, *lms, mode, track, sect, phrase);   // n1/live-pad-masks: a section / phrase play adds its track to the pads its chain / phrase plays (before the play: the pool is offered first)
    if (g.midiOn) tpa::host().setPlayingDirect(true);
    return thunder_live_play(L, &po);
  });
TPA_JNI_CATCH("nativePlayEx", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeHold(JNIEnv*, jobject, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_hold(L, at); });  TPA_JNI_CATCH("nativeHold", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLead(JNIEnv*, jobject, jdouble s, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_lead(L, s, at); });  TPA_JNI_CATCH("nativeLead", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePerf(JNIEnv*, jobject, jint what, jint index, jdouble v, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_perf(L, what, index, v, at); });  TPA_JNI_CATCH("nativePerf", THUNDER_LIVE_E_MEMORY) }
// n1/clock-follow: the page's midi.clkIn (midi.cfg clockIn) -> thunder_live_clock_enable and the MIDI reader's routing (clock bytes to the core, not the page). 0: applied; -2: no engine (the setting is kept for the next one);
// -3: this core has no THUNDER_LIVE_CAP_CLOCK_FOLLOW (the page follows the clock itself, SongFit gives `clock-follow`).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeClockFollow(JNIEnv*, jobject, jboolean on) { TPA_JNI_TRY
  const bool want = on != JNI_FALSE; g_clockWanted.store(want);
  if (!(thunder_live_caps() & THUNDER_LIVE_CAP_CLOCK_FOLLOW)) { g_clockActive.store(false); return -3; }
  auto eng = g.eng.get(); if (!eng) { g_clockActive.store(false); return -2; }
  if (!want) g_clockActive.store(false, std::memory_order_relaxed);   // the reader stops routing first; then the core
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_clock_enable(L, want ? 1 : 0); });
  g_clockActive.store(want && rc == 0, std::memory_order_relaxed);
  return rc;
  TPA_JNI_CATCH("nativeClockFollow", THUNDER_LIVE_E_MEMORY) }

// n1/live-lxp: the page's live transpose (live.h thunder_live_lxp: KEY FOLLOW instruments, from the next note the sequencer books)
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLxp(JNIEnv*, jobject, jint st) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_lxp(L, st); });  TPA_JNI_CATCH("nativeLxp", THUNDER_LIVE_E_MEMORY) }
// n1/note-on-bridge: a hand-played note (live.h thunder_live_note_on / note_off, THUNDER_LIVE_CAP_NOTE_ON). IDLE or PLAYING; the arguments were range-checked by BridgeTranslator, the core checks them again (E_ARG).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeNoteOn(JNIEnv*, jobject, jint track, jint pad, jdouble note, jdouble vel, jint pan, jint col, jint flags, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_note_on(L, track, pad, note, vel, pan, col, flags, at < 0 ? THUNDER_LIVE_NOW : (int64_t)at); });  TPA_JNI_CATCH("nativeNoteOn", THUNDER_LIVE_E_MEMORY) }
// BridgeTranslator.NX_LEN (14) doubles (nativeNoteOnX's order) as the core's shape.
static thunder_live_note_x noteXOf(const jdouble* v) {
  const auto toI = [](double d) { return (d == d && d >= -1e9 && d <= 1e9) ? (int)d : -1000000; };   // NaN / huge: a value the core refuses
  thunder_live_note_x x; std::memset(&x, 0, sizeof x);
  x.has = (v[0] == v[0] && v[0] >= 0 && v[0] <= 255) ? (uint32_t)v[0] : 0xFFFFu; x.ofs = v[1]; x.ofs_sec = v[2]; x.dur_sec = v[3]; x.rel = v[4];
  x.st_mode = toI(v[5]); x.st_bpm = v[6]; x.st_beats = v[7]; x.st_grain = toI(v[8]); x.st_sx = toI(v[9]); x.st_gs = v[10]; x.st_rp = toI(v[11]); x.st_x = toI(v[12]); x.st_pt = toI(v[13]);
  return x;
}
// n1/note-on-chop: thunder_live_note_on_x (caps2 THUNDER_LIVE_CAP2_NOTE_CHOP). `x`: BridgeTranslator.NX_LEN (14) doubles [has, ofs, ofsSec, durSec, rel, stMode, stBpm, stBeats, stGrain, stSx, stGs, stRp, stX, stPt],
// range-checked by BridgeTranslator; the core checks them again (E_ARG). The doubles are copied out before the call (no JNI array held across it).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeNoteOnX(JNIEnv* env, jobject, jint track, jint pad, jdouble note, jdouble vel, jint pan, jint col, jint flags, jlong at, jdoubleArray xa) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  if (!xa || env->GetArrayLength(xa) < 14) return THUNDER_LIVE_E_ARG;
  jdouble v[14]; env->GetDoubleArrayRegion(xa, 0, 14, v);
  const thunder_live_note_x x = noteXOf(v);
  return eng->call([=](thunder_live* L) { return thunder_live_note_on_x(L, track, pad, note, vel, pan, col, flags, at < 0 ? THUNDER_LIVE_NOW : (int64_t)at, &x); });
  TPA_JNI_CATCH("nativeNoteOnX", THUNDER_LIVE_E_MEMORY) }
// N1: a hand-played note with no track (live.h DRY NOTES, caps2 THUNDER_LIVE_CAP2_DRY). `xa`: the shape as nativeNoteOnX's, or null. Copied out before the call; `n.x` points at the lambda's own copy.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeNoteOnDry(JNIEnv* env, jobject, jint voice, jint pad, jdouble note, jdouble vel, jint pan, jint flags, jdouble from, jdouble glide, jdouble release, jlong at, jdoubleArray xa) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  thunder_live_note_x x; std::memset(&x, 0, sizeof x);
  if (xa) { if (env->GetArrayLength(xa) < 14) return THUNDER_LIVE_E_ARG; jdouble v[14]; env->GetDoubleArrayRegion(xa, 0, 14, v); x = noteXOf(v); }
  thunder_live_dry_note d; std::memset(&d, 0, sizeof d);
  d.size = sizeof d; d.voice = voice; d.pad = pad; d.pan = pan; d.flags = (uint32_t)flags; d.note = note; d.vel = vel; d.from = from; d.glide = glide; d.release = release; d.at = at < 0 ? THUNDER_LIVE_NOW : (int64_t)at;
  return eng->call([=](thunder_live* L) { thunder_live_dry_note n = d; n.x = x.has ? &x : nullptr; return thunder_live_note_on_dry(L, &n); });
  TPA_JNI_CATCH("nativeNoteOnDry", THUNDER_LIVE_E_MEMORY) }
// N3: `dry.live` (live.h LIVE ENGINES ON THE DRY PATH, caps2 THUNDER_LIVE_CAP2_DRY_LIVE). The strings are copied out and parsed before the one control call; the answer is the event's text (the shell only forwards it).
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeDryLive(JNIEnv* env, jobject, jint pad, jbyteArray voice, jbyteArray waves, jdouble bpm) { TPA_JNI_TRY
  auto res = std::make_shared<tpa::DryLiveRes>();
  auto eng = g.eng.get(); if (!eng) return jstr(env, tpa::dryLiveEvent(pad, -2, *res));
  const bool hadVoice = voice != nullptr;
  auto text = std::make_shared<std::string>(); int kind = 0;
  if (hadVoice) {
    auto v = bytesOf(env, voice); auto w = waves ? bytesOf(env, waves) : std::make_shared<std::vector<uint8_t>>();
    kind = tpa::dryLiveVoice(std::string((const char*)v->data(), v->size()), std::string((const char*)w->data(), w->size()), text.get());
  }
  const int rc = eng->call([=](thunder_live* L) { return tpa::dryLiveApply(L, pad, hadVoice, kind, *text, bpm, res.get()); }, 10000);
  return jstr(env, tpa::dryLiveEvent(pad, rc, rc > -1000 ? *res : tpa::DryLiveRes()));   // (-1000 dropped, -1001 timed out: the task may still be writing res)
  TPA_JNI_CATCH("nativeDryLive", env->NewStringUTF("")) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeNoteOffDry(JNIEnv*, jobject, jlong voices, jboolean cut, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_note_off_dry(L, (uint32_t)voices, cut != JNI_FALSE ? 1 : 0, at < 0 ? THUNDER_LIVE_NOW : (int64_t)at); });  TPA_JNI_CATCH("nativeNoteOffDry", THUNDER_LIVE_E_MEMORY) }
// N4: the buffer player (live.h BUFFER PLAYER, caps2 THUNDER_LIVE_CAP2_PLAYER). A dropped or timed-out control task is -8. The bytes of a chunk are copied once, into a shared buffer the task keeps (it may outlive the wait).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlayerOpen(JNIEnv*, jobject, jint clip, jint ch, jlong frames, jdouble rate) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_player_open(L, clip, ch, (int64_t)frames, rate); }, 10000);
  return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc;
  TPA_JNI_CATCH("nativePlayerOpen", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlayerData(JNIEnv* env, jobject, jint clip, jlong off, jint ch, jint n, jbyteArray bytes) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  if (!bytes || (ch != 1 && ch != 2) || n <= 0 || (int64_t)env->GetArrayLength(bytes) != (int64_t)n * 4 * ch) return THUNDER_LIVE_E_ARG;
  auto buf = bytesOf(env, bytes); if (buf->size() != (size_t)n * 4 * (size_t)ch) return THUNDER_LIVE_E_MEMORY;
  const int rc = eng->call([=](thunder_live* L) { const uint8_t* l = buf->data(); return thunder_live_player_data(L, clip, (int64_t)off, l, ch == 2 ? l + (size_t)n * 4 : nullptr, n); });
  return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc;
  TPA_JNI_CATCH("nativePlayerData", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlayerClose(JNIEnv*, jobject, jint clip) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_player_close(L, clip); });
  return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc;
  TPA_JNI_CATCH("nativePlayerClose", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlayerPlay(JNIEnv*, jobject, jint voice, jint clip, jint flags, jlong tag, jlong from, jlong to, jlong pos, jdouble rate, jdouble gain, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  thunder_live_player_note n; std::memset(&n, 0, sizeof n);
  n.size = sizeof n; n.voice = voice; n.clip = clip; n.flags = (uint32_t)flags; n.tag = (uint32_t)tag; n.from = (int64_t)from; n.to = (int64_t)to; n.pos = (int64_t)pos; n.rate = rate; n.gain = gain; n.at = at < 0 ? THUNDER_LIVE_NOW : (int64_t)at;
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_player_play(L, &n); });
  return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc;
  TPA_JNI_CATCH("nativePlayerPlay", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePlayerStop(JNIEnv*, jobject, jint voices, jdouble fade, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_player_stop(L, (uint32_t)voices, fade, at < 0 ? THUNDER_LIVE_NOW : (int64_t)at); });
  return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc;
  TPA_JNI_CATCH("nativePlayerStop", THUNDER_LIVE_E_MEMORY) }
// N5: the owner's own fonts (own_fonts.h). OwnFonts takes its own lock and makes its own control calls. The data's bytes are read where they are (no JNI call while it runs; data() copies them to the font's block).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFontOpen(JNIEnv* env, jobject, jlong key, jbyteArray name, jlong n, jlong pcm) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  auto nm = bytesOf(env, name);
  return eng->fonts().open((int64_t)key, std::string((const char*)nm->data(), nm->size()), (int64_t)n, (int64_t)pcm);
  TPA_JNI_CATCH("nativeFontOpen", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFontData(JNIEnv* env, jobject, jlong key, jlong off, jbyteArray bytes) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  if (!bytes) return THUNDER_LIVE_E_ARG;
  const jsize n = env->GetArrayLength(bytes);
  struct Held { JNIEnv* env; jbyteArray a; jbyte* p; ~Held() { if (p) env->ReleaseByteArrayElements(a, p, JNI_ABORT); } } held{env, bytes, env->GetByteArrayElements(bytes, nullptr)};   // released on a throw too
  if (!held.p) { env->ExceptionClear(); return THUNDER_LIVE_E_MEMORY; }
  return eng->fonts().data((int64_t)key, (int64_t)off, reinterpret_cast<const uint8_t*>(held.p), (int64_t)n);
  TPA_JNI_CATCH("nativeFontData", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFontClose(JNIEnv*, jobject, jlong key) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  const int rc = eng->fonts().close((int64_t)key);
  return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc;
  TPA_JNI_CATCH("nativeFontClose", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jlong JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFontRoom(JNIEnv*, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); return eng ? (jlong)eng->fonts().room() : 0;  TPA_JNI_CATCH("nativeFontRoom", 0) }
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFontReset(JNIEnv*, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); if (eng) eng->fonts().reset();  TPA_JNI_CATCH("nativeFontReset", (void)0) }
// n1/live-pad-note-on: `live.ready {}` (hello caps.livePad): LiveEngine::resendReady (an atomic flag; the control thread sends the `live.ready` event at its next look). No engine: nothing.
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLiveReadyResend(JNIEnv*, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); if (eng) eng->resendReady();  TPA_JNI_CATCH("nativeLiveReadyResend", (void)0) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeNoteOff(JNIEnv*, jobject, jint track, jint cols, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_note_off(L, track, cols, at < 0 ? THUNDER_LIVE_NOW : (int64_t)at); });  TPA_JNI_CATCH("nativeNoteOff", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeMetersWant(JNIEnv*, jobject, jdouble hz) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_meters_want(L, hz); });  TPA_JNI_CATCH("nativeMetersWant", THUNDER_LIVE_E_MEMORY) }

// n1/spectrum-tap: scope.want {on, hz, frames} -> thunder_live_scope_set (a REPLACEMENT state; live.h section 11). The windows are polled by the engine's poller (live_engine.cpp pollLoop) and leave as `scope` events.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeScopeSet(JNIEnv*, jobject, jboolean on, jdouble hz, jint frames) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  thunder_live_scope_spec sp; std::memset(&sp, 0, sizeof sp); sp.size = sizeof sp; sp.on = on ? 1 : 0; sp.hz = hz; sp.frames = frames;
  return eng->call([=](thunder_live* L) { return thunder_live_scope_set(L, &sp); });
TPA_JNI_CATCH("nativeScopeSet", THUNDER_LIVE_E_MEMORY)
}
// n1/track-analysers: scope.want {tr: 0..31} -> thunder_live_track_scope_set (live.h section 11b); the windows leave as `scope` events with `tr`, polled by the same poller.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeTrackScopeSet(JNIEnv*, jobject, jint track, jboolean on, jdouble hz, jint frames) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  thunder_live_tscope_spec sp; std::memset(&sp, 0, sizeof sp); sp.size = sizeof sp; sp.track = track; sp.on = on ? 1 : 0; sp.hz = hz; sp.frames = frames;
  return eng->call([=](thunder_live* L) { return thunder_live_track_scope_set(L, &sp); });
TPA_JNI_CATCH("nativeTrackScopeSet", THUNDER_LIVE_E_MEMORY)
}
// fx.plan / fx.commit / fx.param / master.config (live.h section 5): the page's own JSON as bytes, passed through.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxPlan(JNIEnv* env, jobject, jint track, jbyteArray slots, jdouble bpm) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  auto b = bytesOf(env, slots);
  return eng->call([=](thunder_live* L) { return thunder_live_fx_plan(L, track, b->empty() ? nullptr : b->data(), b->size(), bpm); }, 10000);
TPA_JNI_CATCH("nativeFxPlan", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxCommit(JNIEnv*, jobject, jint track, jlong at) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_fx_commit(L, track, at); });  TPA_JNI_CATCH("nativeFxCommit", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxParam(JNIEnv* env, jobject, jint track, jint slot, jdoubleArray p, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng || !p || env->GetArrayLength(p) < 12) return -1;
  auto v = std::make_shared<std::array<double, 12>>(); env->GetDoubleArrayRegion(p, 0, 12, v->data());
  return eng->call([=](thunder_live* L) { return thunder_live_fx_param(L, track, slot, v->data(), at); });
TPA_JNI_CATCH("nativeFxParam", THUNDER_LIVE_E_MEMORY)
}
// M4: meters.want with the effect lists -> thunder_live_meters_set (a REPLACEMENT state; live.h M1). kinds = THUNDER_LIVE_MK_* bits, fxTracks: bit t (0..31) a track's effects, bit 32 the master's.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeMetersSet(JNIEnv*, jobject, jdouble hz, jint kinds, jlong fxTracks, jlong chainsTracks) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  thunder_live_meters_spec sp; std::memset(&sp, 0, sizeof sp);
  sp.size = sizeof sp; sp.kinds = (uint32_t)kinds; sp.rate_hz = hz; sp.fx_tracks = (uint64_t)fxTracks; sp.chains_hz = 0; sp.chains_tracks = (uint64_t)chainsTracks;   // M3: chains_hz 0 = the core's 16 a second
  return eng->call([=](thunder_live* L) { return thunder_live_meters_set(L, &sp); });
TPA_JNI_CATCH("nativeMetersSet", THUNDER_LIVE_E_MEMORY)
}
// PP: fx.values {tr, slot, kind: 1 pump | 2 mod, v:[..]} -> thunder_live_fx_values (instant knob values of a pump or a modular slot). Refusals (E_ARG: the EQ's phase / lin_quality, a linear-phase EQ, a wrong count; E_STATE; E_BUSY) are returned as codes, never thrown.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxValues(JNIEnv* env, jobject, jint track, jint slot, jint kind, jdoubleArray v, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  if (!v) return -1;
  jsize n = env->GetArrayLength(v); if (n <= 0 || n > 4096) return -1;
  auto d = std::make_shared<std::vector<double>>((size_t)n); env->GetDoubleArrayRegion(v, 0, n, d->data());
  return eng->call([=](thunder_live* L) { return thunder_live_fx_values(L, track, slot, kind, d->data(), (int)d->size(), at); });
TPA_JNI_CATCH("nativeFxValues", THUNDER_LIVE_E_MEMORY)
}
// ML (docs/port/MASTER-LEARN-NATIVE.md): a pump window's hold and its watching; the reports come back as fx.tel events from the poller (live_engine.cpp).
static std::string jtype(JNIEnv* env, jstring s) { std::string o; if (!s) return o; const char* c = env->GetStringUTFChars(s, nullptr); if (c) { o = c; env->ReleaseStringUTFChars(s, c); } return o.size() > 15 ? std::string() : o; }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxHold(JNIEnv* env, jobject, jint track, jint slot, jstring type, jint kind, jdouble a, jdouble b, jdouble c, jdouble d) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  const std::string ty = jtype(env, type);
  return eng->call([=](thunder_live* L) { return thunder_live_fx_hold(L, track, slot, ty.c_str(), kind, a, b, c, d); });
TPA_JNI_CATCH("nativeFxHold", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxTelOn(JNIEnv* env, jobject, jint track, jint slot, jstring type, jint back, jint mask) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  const std::string ty = jtype(env, type);
  return eng->call([=](thunder_live* L) { return thunder_live_fx_tel_on(L, track, slot, ty.c_str(), back, (uint32_t)mask); });
TPA_JNI_CATCH("nativeFxTelOn", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeFxTelOff(JNIEnv*, jobject, jint track, jint slot) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([=](thunder_live* L) { return thunder_live_fx_tel_off(L, track, slot); });
TPA_JNI_CATCH("nativeFxTelOff", THUNDER_LIVE_E_MEMORY)
}
// n1/chains-readouts: the chains screen's live read-outs (docs/port/CHAINS-TELEMETRY.md). The frames come back as chains.tel events from the poller (live_engine.cpp).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeChainsTel(JNIEnv*, jobject, jint on, jint track, jdouble rate) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  return eng->call([=](thunder_live* L) { return thunder_live_chains_tel(L, on, track, rate); });
TPA_JNI_CATCH("nativeChainsTel", THUNDER_LIVE_E_MEMORY)
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeMasterConfig(JNIEnv* env, jobject, jbyteArray mst, jint safety) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  auto b = bytesOf(env, mst);
  return eng->call([=](thunder_live* L) { return thunder_live_master_config(L, b->empty() ? nullptr : b->data(), b->size(), safety); }, 10000);
TPA_JNI_CATCH("nativeMasterConfig", THUNDER_LIVE_E_MEMORY)
}
// waves.edit {ed, doc?} (n1/waves-live-edits): thunder_live_waves_edit (live.h), then, when it succeeds, the stored kit text's waves patch edited the same way (tpa::kitWithWavesEdit), so a later pad.set builds the
// …waves live voices and twins with the edited patch. With the loads (g_loadM): the kit text it edits is the last load's. -2: engine not started.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeWavesEdit(JNIEnv* env, jobject, jbyteArray ed, jbyteArray doc) { TPA_JNI_TRY
  std::lock_guard<std::mutex> ll(g_loadM);
  std::shared_ptr<tpa::LiveEngine> eng; std::shared_ptr<std::string> oldKit;
  { std::lock_guard<std::mutex> lk(g_life); eng = g.eng.get(); if (eng) { resolvePendingLocked(); oldKit = g.kitText; } }
  if (!eng) return -2;
  auto e = bytesOf(env, ed); auto d = doc ? bytesOf(env, doc) : std::make_shared<std::vector<uint8_t>>();
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_waves_edit(L, e->data(), e->size(), d->empty() ? nullptr : d->data(), d->size()); }, 10000);   // (a structural edit loads the patch into new runners)
  if (rc != 0 || !oldKit) return rc;
  auto kitText = std::make_shared<std::string>(); auto kitDoc = std::make_shared<thunder::JsonDoc>();
  if (!tpa::kitWithWavesEdit(*oldKit, std::string_view((const char*)e->data(), e->size()), std::string_view((const char*)d->data(), d->size()), kitText.get()) || !kitDoc->parse(*kitText)) return rc;
  { std::lock_guard<std::mutex> lk(g_life); if (g.eng.get() == eng && g.kitText == oldKit) { g.kitText = kitText; g.kitDoc = kitDoc; } }   // (a load that landed meanwhile carries its own patch)
  return rc;
TPA_JNI_CATCH("nativeWavesEdit", THUNDER_LIVE_E_MEMORY)
}
// chain.edit {ops, at?}: needs the chains host (n1/c2-live, #311); without it E_UNSUPPORTED (-9).
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeChainEdit(JNIEnv* env, jobject, jbyteArray ops, jlong at) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
#ifdef THUNDER_LIVE_F_CHAINS
  auto b = bytesOf(env, ops);
  return eng->call([=](thunder_live* L) { return thunder_live_chain_edit(L, b->empty() ? nullptr : b->data(), b->size(), at); });
#else
  (void)env; (void)ops; (void)at; return THUNDER_LIVE_E_UNSUPPORTED;
#endif
TPA_JNI_CATCH("nativeChainEdit", THUNDER_LIVE_E_MEMORY)
}
// Whether the optional drum module is linked AND registered in this build: the page's engine list must not claim lx* engines the core cannot render (verify-n2 F13).
JNIEXPORT jboolean JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeHasLxr(JNIEnv*, jobject) {
#ifdef THUNDER_HAVE_LXR
  return thunder_lxr_api() != nullptr ? JNI_TRUE : JNI_FALSE;
#else
  return JNI_FALSE;
#endif
}
JNIEXPORT jboolean JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeChainsOn(JNIEnv*, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); return eng && eng->chainsOn() ? JNI_TRUE : JNI_FALSE;  TPA_JNI_CATCH("nativeChainsOn", JNI_FALSE) }
// The poller's events since the last call, one JSON object per line ("" when none).
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeDrainEvents(JNIEnv* env, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return jstr(env, ""); return jstr(env, eng->drainEvents());  TPA_JNI_CATCH("nativeDrainEvents", env->NewStringUTF("")) }
JNIEXPORT jlong JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeEngineOffset(JNIEnv*, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); return (jlong)(eng ? eng->engineOffset() : 0);  TPA_JNI_CATCH("nativeEngineOffset", 0) }


JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLowLat(JNIEnv*, jobject, jint on) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_low_latency(L, on); }, 10000);  TPA_JNI_CATCH("nativeLowLat", THUNDER_LIVE_E_MEMORY) }   // LOW LATENCY (live pads), taken at the next play
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeIdleFade(JNIEnv*, jobject, jint seconds) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_idle_fade(L, seconds); }, 10000);  TPA_JNI_CATCH("nativeIdleFade", THUNDER_LIVE_E_MEMORY) }   // FADE OUT WHEN IDLE
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePdcSet(JNIEnv*, jobject, jint mode) { TPA_JNI_TRY auto eng = g.eng.get(); if (!eng) return -2; return eng->call([=](thunder_live* L) { return thunder_live_pdc_set(L, mode); }, 10000);  TPA_JNI_CATCH("nativePdcSet", THUNDER_LIVE_E_MEMORY) }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeMetro(JNIEnv*, jobject, jint on, jfloat level, jint every) { TPA_JNI_TRY   // NC
  auto eng = g.eng.get(); if (!eng) return -2;
  thunder_live_metro_spec sp; std::memset(&sp, 0, sizeof sp); sp.size = sizeof sp; sp.mode = (uint32_t)on; sp.level = level; sp.accent_every = (uint32_t)every;
  return eng->call([=](thunder_live* L) { return thunder_live_metro(L, &sp); }, 10000);
TPA_JNI_CATCH("nativeMetro", THUNDER_LIVE_E_MEMORY)
}
// pad.chop {pad, loopSecs, slices}: the chop data of a pad (live.h pad_chop / pad_hits). `pts` are SECONDS (render.h CHOP DATA); the page sends frames, the shell divides by the engine's rate.
// loopSecs <= 0 removes the loop; nSlices < 2 or an empty `pts` removes the hits.
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativePadChop(JNIEnv* env, jobject, jint pad, jdouble loopSecs, jint nSlices, jdoubleArray pts) { TPA_JNI_TRY
  auto eng = g.eng.get(); if (!eng) return -2;
  auto v = std::make_shared<std::vector<double>>();
  if (pts) { jsize n = env->GetArrayLength(pts); if ((size_t)n > tpa::kMaxChopPoints) n = (jsize)tpa::kMaxChopPoints;   // NAT-012: the core reads at most 64 points: only those are copied
    v->resize((size_t)n); if (n > 0) env->GetDoubleArrayRegion(pts, 0, n, v->data()); }
  // NAT-025: the engine's own rate (fixed for its life), not g.device's, which a stream reopen zeroes and rewrites with no lock held here
  const double sr = eng->config().sampleRate;
  if (!(sr > 0)) return -2;   // never send inf / NaN chop points to the core
  for (auto& x : *v) x /= sr;
  return eng->call([=](thunder_live* L) {
    int r = thunder_live_pad_chop(L, pad, loopSecs > 0 ? loopSecs : 0.0); if (r) return r;
    const int cnt = (int)v->size();
    if (cnt == 0 || nSlices < 2) return thunder_live_pad_hits(L, pad, 2, nullptr, 0);
    return thunder_live_pad_hits(L, pad, nSlices > 64 ? 64 : nSlices, v->data(), cnt > nSlices ? nSlices : cnt);
  }, 10000);
TPA_JNI_CATCH("nativePadChop", THUNDER_LIVE_E_MEMORY)
}
// F4: the tuner's line for the dark panel / COPY RESULTS: buffer now, its start size, the cap AAudio allows, burst, how often it grew, the stream's xruns, the callback load (peak-held).
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeTune(JNIEnv* env, jobject) { TPA_JNI_TRY
  // NAT-025: g.device / g.aaSetBuf are copied under a TRY of g_dev, as the other any-thread readers do; while a stream is rebuilt the engine's rate stands in
  int sr = 0; bool hasSetBuf = false, rebuilding = false;
  { std::unique_lock<std::mutex> dl(g_dev, std::try_to_lock);
    if (dl.owns_lock()) { if (g.deviceInit) sr = (int)g.device.sampleRate; hasSetBuf = g.aaSetBuf != nullptr; }
    else { rebuilding = true; if (auto e0 = g.eng.get()) sr = (int)e0->config().sampleRate; } }
  auto ms = [sr](int f) { return sr > 0 ? 1000.0 * f / sr : 0.0; };
  char b[3072];   // (30 Nov: the catch-up figures made the ahead line longer; 1 Dec: the screen-off line)
  const int cbMax = g_cbMax.load(std::memory_order_relaxed);
  auto eng = g.eng.get();
  tpa::AheadStats ah; if (eng) ah = eng->aheadStats(true);   // (the reader of the line resets the two windows: lowest fill, slowest quantum)
  std::snprintf(b, sizeof b, "buffer %d fr (%.1f ms; start %d, max %d of cap %d, burst %d%s) grew %d  xruns %d  load peak %.0f%% avg %.0f%% of the callback period  callback %d fr, largest %d  (%s)%s%s", g_tune.buf.load(), ms(g_tune.buf.load()), g_tune.startBuf.load(), g_tune.ceil.load(), g_tune.cap.load(),
                g_tune.burst.load(), g_tune.stuckPub.load() > 0 ? ", device refused more" : "", g_tune.grows.load(), g_tune.lastXr.load(), 100.0 * g_load.load(std::memory_order_relaxed), 100.0 * g_loadAvg.load(std::memory_order_relaxed), g_cbFrames.load(std::memory_order_relaxed), cbMax, kForceCallback ? "forced 16 ms callbacks" : "device callbacks",
                tpa::tuneHoldsTwo(g_tune.buf.load(), cbMax) ? "" : "  BUFFER UNDER 2 CALLBACKS", rebuilding ? "  (stream rebuilding)" : (hasSetBuf ? "" : "  (no setBufferSize: tuner off)"));
  static const char* const kHint[] = {"not yet", "no API on this phone", "on", "createSession failed"};
  const int hs = g_hint.state.load();
  const size_t n = std::strlen(b);
  { const int rawF = g_latRawF.load(std::memory_order_relaxed);   // 3 Dec: what the page delays its playhead by (AAudio timestamp; the buffer size alone when no timestamp)
    std::snprintf(b + n, sizeof b - n, "  OUTPUT LATENCY %d fr (%.1f ms; timestamp raw %s%.1f ms, reads ok %d / failed %d, last error %d)", g_latSmF.load(std::memory_order_relaxed), ms(g_latSmF.load(std::memory_order_relaxed)), rawF < 0 ? "none " : "", rawF < 0 ? 0.0 : ms(rawF), g_tsOk.load(std::memory_order_relaxed), g_tsFail.load(std::memory_order_relaxed), g_tsErr.load(std::memory_order_relaxed)); }
  const size_t n2 = std::strlen(b);
  if (ah.on) std::snprintf(b + n2, sizeof b - n2, "  callback hint not used (it only copies)  cpu %d", g_hint.cpu.load());
  else std::snprintf(b + n2, sizeof b - n2, "  hint %s (target %d%%, sessions %d, reports %d, fails %d)  cpu %d", kHint[hs >= 0 && hs < 4 ? hs : 0], kHintTargetPct, g_hint.sessions.load(), g_hint.reports.load(), g_hint.fails.load(), g_hint.cpu.load());
  // F4d step 3: the ring and the renderer. `min` = the lowest fill a callback met since this line was last read (0 with short reads counted = the renderer was late); the load is the engine's real cost now.
  const size_t m = std::strlen(b);
  if (ah.on) {
    const int rs = g_rh.state.load();
    std::snprintf(b + m, sizeof b - m, "\nahead depth %d q (target %d fr, %.1f ms)%s  ring fill %d (min %d)  short reads %llu (%llu fr)  renderer load peak %.0f%% avg %.0f%% of real time, worst %.1f ms, worst wait %.1f ms (ever %.1f), lowest fill ever %d, floor set %d times (short reads under it %llu), plays %d (short reads since the last %llu), catch-ups %d%s (longest %.0f ms, last %.0f ms), quanta %llu  cpu %d, nice %d, hint %s (target %d%%, catch-up %d%%, reports %d, fails %d)",
                  ah.depth, ah.target, ms(ah.target), ah.parked ? " PARKED" : (ah.floor > ah.depth ? (g_background.load() ? " BACKGROUND FLOOR" : " PLAY FLOOR") : ""), ah.fill, ah.fillMin, (unsigned long long)ah.shortReads, (unsigned long long)ah.shortFrames, 100.0 * ah.loadPeak, 100.0 * ah.loadAvg, (double)ah.worstNs * 1e-6, (double)ah.wakeNs * 1e-6, (double)ah.wakeMaxNs * 1e-6, ah.fillMinEver, g_bgCount.load(),
                  (unsigned long long)(g_bgShorts.load() + (g_background.load() && ah.shortReads > g_bgShortAt.load() ? ah.shortReads - g_bgShortAt.load() : 0)),
                  g_playCount.load(), (unsigned long long)(ah.shortReads > g_playShortAt.load() ? ah.shortReads - g_playShortAt.load() : 0),
                  ah.catchups, ah.catching ? " NOW" : "", (double)ah.catchupMaxNs * 1e-6, (double)ah.catchupLastNs * 1e-6,
                  (unsigned long long)ah.quanta, g_rh.cpu.load(), g_rh.nice.load(), kHint[rs >= 0 && rs < 4 ? rs : 0], kRendHintPct, kRendCatchupPct, g_rh.reports.load(), g_rh.fails.load() + g_rhPaceFails.load());
    const size_t k = std::strlen(b);
    if (ah.adaptOn) std::snprintf(b + k, sizeof b - k, "\nadaptive depth %d q%s (cap %d, raised %d times, highest %d)", ah.adapt > ah.depth ? ah.adapt : ah.depth, ah.adapt > ah.depth ? " LEARNED" : " (the set depth)", ah.adaptCap, ah.adaptGrows, ah.adaptPeak);
    else std::snprintf(b + k, sizeof b - k, "\nadaptive depth off");
    // 1 Dec: the screen-off line (docs/port/SCREENOFF-NOTES.md "1 Dec"). A pass for the deep ring + wake lock: short reads while hidden 0.
    const size_t h = std::strlen(b);
    int w = std::snprintf(b + h, sizeof b - h, "\nscreen-off: %s, hidden floor %d q (%.0f ms), wake lock %s (taken %d times)  short reads hidden %llu (%llu fr), shown %llu  longest renderer gap under target while hidden %.1f ms  renderer cpus while hidden (samples per cpu)",
                          ah.hidden ? "HIDDEN now" : "shown now", kHiddenQuanta, ms(kHiddenQuanta * 128), g_wakeHeld.load() ? "HELD" : "not held", g_wakeAcquires.load(), (unsigned long long)ah.hidShortReads, (unsigned long long)ah.hidShortFrames,
                          (unsigned long long)(ah.shortReads > ah.hidShortReads ? ah.shortReads - ah.hidShortReads : 0), (double)ah.hidGapMaxNs * 1e-6);
    size_t at = h + (w > 0 ? (size_t)w : 0);
    bool any = false;
    for (int i = 0; i < kCpuBins && at + 24 < sizeof b; i++) { const uint32_t n = g_cpuHid[i].load(std::memory_order_relaxed); if (!n) continue; any = true; at += (size_t)std::snprintf(b + at, sizeof b - at, " cpu%d%s:%u", i, i == kCpuBins - 1 ? "+" : "", n); }
    if (!any && at + 8 < sizeof b) at += (size_t)std::snprintf(b + at, sizeof b - at, " none yet");
    if (at + 120 < sizeof b) {
      char sm[24] = "not read yet", hm[24] = "not read yet";
      if (g_affShownSet.load()) std::snprintf(sm, sizeof sm, "0x%llx", (unsigned long long)g_affShown.load());
      if (g_affHidSet.load()) std::snprintf(hm, sizeof hm, "0x%llx", (unsigned long long)g_affHid.load());
      at += (size_t)std::snprintf(b + at, sizeof b - at, "  renderer allowed-cpu mask: shown %s, hidden %s", sm, hm);
    }
    // 2 Dec: the renderer's load WHILE HIDDEN (not mixed into the lifetime figures above) and the cores it keeps off. Settles "slower than real time on the little cores" next time.
    if (at + 400 < sizeof b) {
      const uint64_t hq = g_hidQ.load(), ln = g_clsLowN.load(), on = g_clsOtherN.load(); const double qn = (double)g_hidQNs.load();
      auto pct = [qn](uint64_t ns, uint64_t n) { return n && qn > 0 ? 100.0 * ((double)ns / (double)n) / qn : 0.0; };
      at += (size_t)std::snprintf(b + at, sizeof b - at, "\nrenderer while hidden: %llu quanta, load avg %.0f%% peak %.0f%% of real time, %llu quanta over real time (%.1f%%)  sampled work on the lowest core class %.0f%% (%llu samples, cpus 0x%llx), on the others %.0f%% (%llu samples)",
        (unsigned long long)hq, pct(g_hidWorkNs.load(), hq), 100.0 * g_hidPeak.load(), (unsigned long long)g_hidOver.load(), hq ? 100.0 * (double)g_hidOver.load() / (double)hq : 0.0,
        pct(g_clsLowNs.load(), ln), (unsigned long long)ln, (unsigned long long)g_lowMask.load(), pct(g_clsOtherNs.load(), on), (unsigned long long)on);
    }
    if (at + 200 < sizeof b) {
      const uint64_t sq = g_shQ.load(); const double sn = (double)g_shQNs.load();
      at += (size_t)std::snprintf(b + at, sizeof b - at, "\nrenderer while shown: %llu quanta, load avg %.0f%% peak %.0f%% of real time, %llu quanta over real time (%.1f%%)", (unsigned long long)sq, sq && sn > 0 ? 100.0 * ((double)g_shWorkNs.load() / (double)sq) / sn : 0.0, 100.0 * g_shPeak.load(), (unsigned long long)g_shOver.load(), sq ? 100.0 * (double)g_shOver.load() / (double)sq : 0.0);
    }
    if (at + 300 < sizeof b) {
      at += (size_t)std::snprintf(b + at, sizeof b - at, "\nrenderer cores: asked 0x%llx, has 0x%llx (set %d times, refused %d), capacities (%s)", (unsigned long long)g_affAsked.load(), (unsigned long long)g_affNow.load(), g_affApplied.load(), g_affFails.load(),
        g_capKind.load() == 1 ? "cpu_capacity" : g_capKind.load() == 2 ? "cpuinfo_max_freq" : "unreadable: no change");
      for (int i = 0; i < g_nCpu && g_capKind.load() != 0 && at + 20 < sizeof b; i++) at += (size_t)std::snprintf(b + at, sizeof b - at, " %d:%lld", i, (long long)g_cap[i]);
    }
  } else std::snprintf(b + m, sizeof b - m, "\nahead OFF (direct render: the callback runs the engine)");
  return env->NewStringUTF(b);
TPA_JNI_CATCH("nativeTune", env->NewStringUTF(""))
}
// The page's CPU meter: the time the ENGINE takes over the time it has. Direct: the callback's. Render-ahead: the renderer's quantum over a quantum's length (the callback is a copy).
JNIEXPORT jdouble JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLoad(JNIEnv*, jobject) { TPA_JNI_TRY
  auto eng = g.eng.get();
  if (eng && eng->renderAhead()) return (jdouble)eng->rendererLoad();
  return (jdouble)g_load.load(std::memory_order_relaxed);
TPA_JNI_CATCH("nativeLoad", 0.0)
}
// The same, as the ~1 s AVERAGE (the page's header meter shows this; nativeLoad stays the peak hold).
JNIEXPORT jdouble JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeLoadAvg(JNIEnv*, jobject) { TPA_JNI_TRY
  auto eng = g.eng.get();
  if (eng && eng->renderAhead()) return (jdouble)eng->rendererLoadAvg();
  return (jdouble)g_loadAvg.load(std::memory_order_relaxed);
TPA_JNI_CATCH("nativeLoadAvg", 0.0)
}

// F4d step 3: the switch (for the NEXT engine start; a running engine keeps its mode) and the ring depth in quanta (2 .. 64; a running engine takes it at once). Any thread.
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetRenderAhead(JNIEnv*, jobject, jboolean on) { g_renderAhead.store(on == JNI_TRUE); }
JNIEXPORT jboolean JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRenderAhead(JNIEnv*, jobject) { return g_renderAhead.load() ? JNI_TRUE : JNI_FALSE; }
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetAhead(JNIEnv*, jobject, jint quanta) { TPA_JNI_TRY
  const int q = std::min(std::max((int)quanta, tpa::LiveEngine::kAheadMin), tpa::LiveEngine::kAheadMax);
  g_aheadQ.store(q);
  auto eng = g.eng.get(); if (eng) eng->setAhead(q);
  return (jint)q;
TPA_JNI_CATCH("nativeSetAhead", THUNDER_LIVE_E_MEMORY)
}
// The shell: the app left the front (true) or came back (false). In the background the ring runs at least kBgQuanta deep (nobody plays pads then; the user's depth is kept for the return).
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetBackground(JNIEnv*, jobject, jboolean on) { TPA_JNI_TRY
  const bool was = g_background.exchange(on == JNI_TRUE);
  auto eng = g.eng.get(); if (eng) eng->setAheadFloor(floorWanted());   // (hidden stays deeper: floorWanted)
  if (eng && on == JNI_TRUE && !was) { g_bgCount.fetch_add(1); g_bgShortAt.store(eng->shortReads()); }
  if (eng && on != JNI_TRUE && was) { const uint64_t s = eng->shortReads(), a = g_bgShortAt.load(); if (s > a) g_bgShorts.fetch_add(s - a); }
TPA_JNI_CATCH("nativeSetBackground", (void)0)
}
// 1 Dec: the app is REALLY hidden (MainActivity.onStop: true) or shown again (onStart: false). The floor becomes kHiddenQuanta while hidden (floorWanted); on return it falls to what the on-screen floors say (the
// grace's kBgQuanta, set by nativeSetBackground) and the ring drains to it by reads alone. Also starts the hidden diagnostics (the CPU histogram, the affinity read about a second later).
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetHidden(JNIEnv*, jobject, jboolean on) { TPA_JNI_TRY
  const bool was = g_hidden.exchange(on == JNI_TRUE);
  if (was != (on == JNI_TRUE)) g_affAtNs.store(monoNs() + kAffDelayNs, std::memory_order_relaxed);
  auto eng = g.eng.get(); if (eng) { eng->setHidden(on == JNI_TRUE); eng->setAheadFloor(floorWanted()); }
TPA_JNI_CATCH("nativeSetHidden", (void)0)
}
// 1 Dec: the shell holds (true) or has released (false) its partial wake lock while a song plays (LiveSession.updateWake); only for the status line.
JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeSetWakeLock(JNIEnv*, jobject, jboolean held) {
  const bool was = g_wakeHeld.exchange(held == JNI_TRUE);
  if (held == JNI_TRUE && !was) g_wakeAcquires.fetch_add(1, std::memory_order_relaxed);
}
JNIEXPORT jint JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeAhead(JNIEnv*, jobject) { TPA_JNI_TRY auto eng = g.eng.get(); return (jint)(eng && eng->renderAhead() ? eng->ahead() : g_aheadQ.load());  TPA_JNI_CATCH("nativeAhead", THUNDER_LIVE_E_MEMORY) }

// ---- n1/native-render (CORE-BRIDGE 7.4; render_job.h): the app's export on the core. The job runs on its own thread over a snapshot made on the engine's control thread; LiveBridge.kt polls its events
// with the engine's and hands the finished file to the save dialog (WebFiles.saveFile). Strings cross as UTF-8 bytes (a file name may hold any character; NewStringUTF wants modified UTF-8).
static tpa::RenderJobs g_renders;
static jbyteArray jbytes(JNIEnv* env, const std::string& s) { jbyteArray a = env->NewByteArray((jsize)s.size()); if (a && !s.empty()) env->SetByteArrayRegion(a, 0, (jsize)s.size(), (const jbyte*)s.data()); return a; }
JNIEXPORT jbyteArray JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRenderStart(JNIEnv* env, jobject, jbyteArray msg, jbyteArray outPath, jbyteArray tmpDir) { TPA_JNI_TRY
  auto m = bytesOf(env, msg), o = bytesOf(env, outPath), t = bytesOf(env, tmpDir);
  tpa::RenderSpec spec;
  std::string why = tpa::renderSpecFromJson(std::string_view((const char*)m->data(), m->size()), false, &spec);
  if (!why.empty()) return jbytes(env, why);
  spec.out.assign((const char*)o->data(), o->size()); spec.tmpDir.assign((const char*)t->data(), t->size());
  auto eng = g.eng.get(); if (!eng) return jbytes(env, "engine not started");
  if (g_renders.busy()) return jbytes(env, "busy: another render is running");
  struct Box { thunder_live_render_snap* s = nullptr; ~Box() { thunder_live_render_snap_free(s); } };
  auto box = std::make_shared<Box>();   // (shared: a call that times out may still run the task later)
  const int rc = eng->call([box](thunder_live* L) { int r = 0; thunder_live_render_snap* s = thunder_live_render_snap_make(L, &r); thunder_live_render_snap_free(box->s); box->s = s; return r; }, 20000);
  if (rc != 0 || !box->s) return jbytes(env, "the engine could not snapshot the song (rc " + std::to_string(rc) + (rc == THUNDER_LIVE_E_STATE ? ": no song loaded" : "") + ")");
  thunder_live_render_snap* snap = box->s; box->s = nullptr;
  return jbytes(env, g_renders.start(snap, spec));
  TPA_JNI_CATCH("nativeRenderStart", nullptr) }
JNIEXPORT jboolean JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRenderCancel(JNIEnv*, jobject, jlong rid) { TPA_JNI_TRY return g_renders.cancel((int64_t)rid) ? JNI_TRUE : JNI_FALSE;  TPA_JNI_CATCH("nativeRenderCancel", JNI_FALSE) }
JNIEXPORT jbyteArray JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRenderPoll(JNIEnv* env, jobject) { TPA_JNI_TRY return jbytes(env, g_renders.poll());  TPA_JNI_CATCH("nativeRenderPoll", nullptr) }
JNIEXPORT jboolean JNICALL Java_app_thunderplus_nativetest_LiveNative_nativeRenderBusy(JNIEnv*, jobject) { TPA_JNI_TRY return g_renders.busy() ? JNI_TRUE : JNI_FALSE;  TPA_JNI_CATCH("nativeRenderBusy", JNI_FALSE) }

}  // extern "C"
