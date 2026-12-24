#include <algorithm>
#include "live_host.h"

#include "host_clock.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>

#include "app_scheme.h"   // readWholeFile (n1/live-soundfont)
#include "pad_block.h"
#include "pad_filler.h"
#include "load_meter.h"
#include "thunder/live.h"
#ifdef THUNDER_HAVE_LXR
#include "thunder/lxr_module.h"
#include "thunder/lxr_seam.h"
#endif

namespace tpd {

namespace {
constexpr uint64_t kPadBudgetBytes = (uint64_t)512 << 20;   // the engine's pad budget (opts.max_pad_bytes) and the bridge's size preflight (NAT-012)
int64_t steadyNs() { return hostNowNs(); }   // H7: the shell's one clock (host_clock.h)
long long numOf(std::string_view s, long long def) { if (s.empty()) return def; return std::strtoll(std::string(s).c_str(), nullptr, 10); }
LoadResult fail(int rc, const std::string& err) { LoadResult r; r.ok = false; r.rc = rc; r.err = err; return r; }
}  // namespace

// THE AUDIO CALLBACK (the output's thread): the A5 logger (atomics), LiveEngine::render (flush-to-zero, thunder_live_process, interleave), then, MIDI on, the MIDI service's clock map (the Android shell's
// dataCallback order: AFTER process), and the load figure. No allocation, no lock, no system call beyond the clock read, no log.
void LiveHost::audioCb(void* user, float* out, int frames, int64_t wallNs) {
  LiveHost* h = static_cast<LiveHost*>(user);
  h->cbCount_.fetch_add(1, std::memory_order_relaxed);
  tpa::LiveEngine* e = h->audioEng_.load(std::memory_order_acquire);
  if (!e) { std::memset(out, 0, sizeof(float) * 2 * (size_t)frames); return; }
  const int64_t t0 = steadyNs();
  rtlog_begin(&h->rt_, t0);
  const int64_t hostF = e->hostFrameNow();
  const int64_t wall = wallNs ? wallNs : t0;
  // n1/link-engine: Link's session at the moment this callback's first frame is heard, to the core, BEFORE the render (live.h section 13: between process calls, on this thread). Not with the render-ahead
  // thread (process runs there; the desktop does not use it). The session is counted in linkUsers_ so setLinkSession(nullptr) can wait for this callback before the session is destroyed.
  LinkSession* ls = nullptr; double latUs = 0;
  if (h->linkFeed_.load(std::memory_order_acquire) && !e->renderAhead()) {
    h->linkUsers_.fetch_add(1, std::memory_order_seq_cst);
    ls = h->link_.load(std::memory_order_seq_cst);
    if (!ls) h->linkUsers_.fetch_sub(1, std::memory_order_seq_cst);
    else {
      const double sr = h->sr_.load(std::memory_order_relaxed); AudioOut* o = h->outRaw_.load(std::memory_order_acquire);
      const int lat = o ? o->latencyFrames() : 0; latUs = sr > 0 && lat > 0 ? (double)lat * 1e6 / sr : 0;
      LinkAudioSample a;
      if (thunder_live* L = e->handle()) if (ls->audioSample(hostF, latUs, &a)) {
        thunder_live_link_tl tl; std::memset(&tl, 0, sizeof tl); tl.size = sizeof tl; tl.frame = a.frame; tl.beat = a.beat; tl.tempo = a.tempo; tl.quantum = kLinkQuantum; tl.play_beat = a.playBeat;
        tl.playing = a.playing ? 1 : 0; tl.peers = a.peers; tl.sync = a.sync ? 1 : 0;
        thunder_live_link_audio(L, &tl);
      }
    }
  }
  e->render(out, frames, wall);
  if (ls) {   // the core's requests for the session (our start on the bar, our stop), at the times they are heard
    if (thunder_live* L = e->handle()) { thunder_live_link_req q; std::memset(&q, 0, sizeof q); q.size = sizeof q; while (thunder_live_link_take(L, &q) == 1) { ls->audioRequest(q.kind, q.frame, q.play != 0, latUs); std::memset(&q, 0, sizeof q); q.size = sizeof q; } }
    h->linkUsers_.fetch_sub(1, std::memory_order_seq_cst);
  }
  if (MidiService* m = h->audioMidi_.load(std::memory_order_acquire)) m->audioBlock(frames, hostF, e->engineOffsetRT(), wall);
  const int64_t t1 = steadyNs();
  rtlog_end(&h->rt_, t1, frames);
  const double period = (double)frames / h->sr_.load(std::memory_order_relaxed), work = (double)(t1 - t0) * 1e-9, now = work / period;
  tpa::loadMeterUpdate(h->load_, h->loadAvg_, now, period);   // 5 Dec: the peak hold as before plus a ~1 s average (load_meter.h: relaxed atomics and arithmetic)
}

int LiveHost::start(bool chains, std::string* err) {
  std::lock_guard<std::mutex> lk(life_);
  if (out_) return (int)sr_.load();
#ifdef THUNDER_HAVE_LXR
  thunder_lxr_module_register();   // idempotent registry of one pointer (lxr_seam.h)
#endif
  // The configured device first; when it will not open (unplugged since the page chose it) the system default, and the note says so.
  note_ = OpenNote();
  std::unique_ptr<AudioOut> out; double sr = 0; std::string e;
  for (int attempt = 0; attempt < 2; attempt++) {
    if (attempt == 1 && cfg_.outId.empty()) break;   // there is no other device to try
    AudioConfig c = cfg_; if (attempt == 1) { c.outId.clear(); c.sampleRate = 0; c.bufferFrames = 0; }
    out = factory_();
    if (!out) break;
    out->configure(c);
    std::string oe;
    if (out->open(&LiveHost::audioCb, this, &sr, &oe)) { if (attempt == 1) { note_.fellBack = true; note_.requested = cfg_.outId; } break; }
    if (attempt == 0) e = oe;
    out.reset();
  }
  if (!out) { if (err) *err = e.empty() ? "no audio output could be opened" : e; return -1; }
  note_.actualName = out->name(); note_.actualId = out->deviceId();
  sr_.store(sr);
  auto eng = std::make_shared<tpa::LiveEngine>();
  tpa::LiveEngine::Config ec; ec.sampleRate = sr; ec.maxBlock = 4096; ec.chains = chains;
  ec.padBytes = kPadBudgetBytes; ec.chainsBytes = (uint64_t)512 << 20;   // a desktop has the memory a phone has not (decision for the lead, H6-NOTES)
  if (!eng->create(ec, &e)) { out->close(); if (err) *err = e; return -2; }
  // H7, the Android shell's order (live_jni.cpp): the MIDI host on the live handle's thunder_midi BEFORE the control thread starts (this thread is the control thread until then), then the threads,
  // then the control runner and the MIDI-in reader.
  midiOn_ = midi_ && midi_->engineAttach(eng, sr);
  tpa::LiveEngine* rawEng = eng.get();
  eng->setTickHook([this, rawEng] {   // the poller thread, every ~100 ms: the output's latency for the core's stats and the MIDI clock map's floor (atomics only: it never takes life_)
    AudioOut* o = outRaw_.load(std::memory_order_acquire);
    if (!o) return;
    const int rr = o->reroutes();
    if (rr != lastReroutes_.exchange(rr, std::memory_order_relaxed)) {
      o->onReroute();   // NAT-007: the OS moved the stream: the output re-reads its name and latency HERE (this thread, never the audio callback) before the figures below are used
      if (MidiService* m = audioMidi_.load(std::memory_order_acquire)) m->streamRemap();
    }
    const int lat = o->latencyFrames();
    rawEng->setHostStats(lat > 0 ? lat : 0, 0);
    const double r = sr_.load(std::memory_order_relaxed);
    if (lat > 0 && r > 0) if (MidiService* m = audioMidi_.load(std::memory_order_acquire)) m->setOutLatencyNs((int64_t)((double)lat * 1e9 / r));
  });
  if (midiOn_) eng->setStateHook([this](int st) { if (st == THUNDER_LIVE_STATE_ENDED) if (MidiService* m = audioMidi_.load(std::memory_order_acquire)) m->songEnded(); });   // a song that ends by itself: the clock boxes go quiet (play and stop set the flag themselves)
  // NAT-045 / NAT-014: a worker thread that cannot be created must not leave the MIDI attach, the engine or the open output behind (teardownLocked cannot do it: nothing is published yet).
  // Nothing here is on an audio thread: the output's stream is closed first, so no callback runs while the engine is taken apart.
  if (!eng->startThreads() || (midiOn_ && !midi_->engineStarted())) {
    out->close();
    if (midiOn_) midi_->engineStopping();   // joins the MIDI-in reader if it started, drops the manager's engine reference
    eng->stopThreads();
    if (midiOn_) midi_->engineDetached();   // the sender is joined, thunder_midiout freed: BEFORE thunder_live_destroy
    midiOn_ = false;
    eng->destroy();
    sr_.store(0);
    if (err) *err = "a worker thread could not be created";
    return -4;
  }
  rtlog_reset(&rt_, (int)sr);
  lastReroutes_.store(0);
  eng_.set(eng);
  out_ = std::move(out);
  outRaw_.store(out_.get(), std::memory_order_release);
  audioEng_.store(eng.get(), std::memory_order_release);   // before the stream starts: the callback never sees a half-made engine
  audioMidi_.store(midiOn_ ? midi_ : nullptr, std::memory_order_release);
  std::string se; bool started = false;
  try { started = out_->start(&se); } catch (const std::exception& ex) { se = ex.what(); }   // NAT-046: a backend that throws (a worker thread it could not create) takes the same way back as one that returns false
  if (!started) {
    audioEng_.store(nullptr, std::memory_order_release);
    teardownLocked();
    if (err) *err = se.empty() ? "the audio output did not start" : se;
    return -3;
  }
  return (int)sr;
}

// The destroy order (live.h destroy; the Android shell's teardownLocked): stop the transport, let two callbacks run it, stop the stream (no more process), MIDI in off, join the threads, MIDI out stopped
// (the sender delivers the Stop, thunder_midiout freed), destroy. The output OBJECT outlives the engine's threads (the poller reads its latency): it is closed first and freed after stopThreads. life_ held.
void LiveHost::teardownLocked() {
  std::shared_ptr<tpa::LiveEngine> eng = eng_.take();
  if (!eng && !out_) return;
  if (eng && out_) {
    eng->call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 500);
    if (midiOn_ && midi_) eng->call([this](thunder_live*) { midi_->transport(false); return 0; }, 500);
    const int64_t c0 = eng->audioCalls();
    for (int i = 0; i < 100 && eng->audioCalls() < c0 + 2; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (out_) out_->close();   // no callback after this
  audioEng_.store(nullptr, std::memory_order_release);
  audioMidi_.store(nullptr, std::memory_order_release);
  if (midiOn_ && midi_) midi_->engineStopping();
  if (eng) eng->stopThreads();   // the control thread is the live handle's ONE control thread: it ends before the MIDI control calls below
  outRaw_.store(nullptr, std::memory_order_release);
  out_.reset();
  if (midiOn_ && midi_) { midi_->engineDetached(); }
  midiOn_ = false;
  if (eng) eng->destroy();
  eng.reset();
  lastSlots_.clear();
  pendSong_.reset(); pendKit_.reset();
  vtrk_ = false;
  songText_.reset(); kitText_.reset(); kitDoc_.reset();   // the page re-sends song and kit after an engine reset: a verdict must never be judged with the old kit
  sr_.store(0); load_.store(0); loadAvg_.store(0);
}

void LiveHost::shutdown() { std::lock_guard<std::mutex> lk(life_); teardownLocked(); }

std::string LiveHost::audioName() const { std::lock_guard<std::mutex> lk(life_); return out_ ? out_->name() : std::string(); }

int LiveHost::call(std::function<int(thunder_live*)> fn, int timeoutMs) {
  auto eng = eng_.get(); if (!eng) return -2;
  return eng->call(std::move(fn), timeoutMs);
}

// NAT-021: promote a load that timed out running (-1001) and then published. life_ held. Cheap: two pointer tests.
void LiveHost::resolvePendingLocked() {
  if (pendSong_ && pendSong_->published.load()) { songText_ = pendSong_->songText; bpm_ = pendSong_->bpm; lpb_ = pendSong_->lpb; vtrk_ = pendSong_->vtrk; pendSong_.reset(); }
  if (pendKit_ && pendKit_->published.load()) {
    kitText_ = pendKit_->kitText; kitDoc_ = pendKit_->kitDoc;
    if (pendKit_->padSlot < 0) lastSlots_ = pendKit_->slots; else tpa::padSlotUpdate(lastSlots_, pendKit_->padSlot, pendKit_->rendered, true);
    pendKit_.reset();
  }
}

LoadResult LiveHost::songLoad(const std::string& raw) {
  std::lock_guard<std::mutex> ll(loadM_);
  std::shared_ptr<tpa::LiveEngine> eng; long long nextRev = 0; std::shared_ptr<std::function<void()>> hook;
  { std::lock_guard<std::mutex> lk(life_); eng = eng_.get(); if (eng) { resolvePendingLocked(); nextRev = ++rev_; hook = taskHook_; } }
  if (!eng) return fail(-2, "engine not started");
  const std::string_view mv(raw);
  std::string_view S = tpa::extractMember(mv, "S"), V = tpa::extractMember(mv, "vars");
  if (S.empty()) return fail(-3, "song.load without S");
  if (V == "null") V = std::string_view();
  const long long rev = numOf(tpa::extractMember(mv, "rev"), nextRev);
  auto text = std::make_shared<std::string>(S);
  auto vars = std::make_shared<std::string>(V);
  auto serr = std::make_shared<std::array<char, 256>>(); serr->fill(0);
  double bpm = 120, lpb = 4;
  thunder::JsonDoc sd; if (sd.parse(*text)) { bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); }
  auto pend = std::make_shared<tpa::PendingLoad>(); pend->songText = text; pend->bpm = bpm; pend->lpb = lpb;
  const bool vtrk = tpa::liveVarsVtrk(*vars); pend->vtrk = vtrk;
  // "A kit slot per track" changed: the slots whose kind follows it are rendered again here (the hold differs), outside life_ and the engine call.
  std::shared_ptr<std::string> kitText; std::shared_ptr<thunder::JsonDoc> kitDoc; double sr = 0; tpa::TrackSlots was = tpa::TrackSlots::Off;
  { std::lock_guard<std::mutex> lk(life_);
    if (eng_.get() == eng) { was = trackSlotsLocked(); kitText = pendKit_ ? pendKit_->kitText : kitText_; kitDoc = pendKit_ ? pendKit_->kitDoc : kitDoc_; sr = sr_.load(); } }
  auto kcP = std::make_shared<tpa::KindChange>();
  if (kitText && vtrk != (was == tpa::TrackSlots::On)) tpa::renderKindChange(*kitText, bpm, lpb, sr, vtrk, kcP.get());
  tpa::KitSlotState* kss = &eng->kitSlots();
  auto needP = tpa::liveSongNeed(*text, vtrk); tpa::LiveMaskState* lms = &eng->maskState();   // n1/live-pad-masks: the tracks each pad is played on (parsed here, off the control thread)
  int rc = eng->call([=](thunder_live* L) { if (hook) (*hook)(); const int x = pend->published.load() ? 0 : thunder_live_song_publish(L, (const uint8_t*)text->data(), text->size(), vars->empty() ? nullptr : (const uint8_t*)vars->data(), vars->size(), rev, serr->data(), serr->size()); if (x == 0) { if (!pend->published.exchange(true)) tpa::liveMasksSong(L, *lms, text, needP ? needP->data() : nullptr, vtrk); kss->vtrk = vtrk; if (kitDoc && tpa::applyKindChange(L, kitDoc->root(), *kcP, *kss, sr) == THUNDER_LIVE_E_BUSY) return (int)THUNDER_LIVE_E_BUSY; } return x; }, loadTimeoutMs_.load());   // (masks: an edit that adds a track to a live pad widens it; a refused widen is not the load's error)
  if (rc == THUNDER_LIVE_E_BUSY && pend->published.load()) rc = 0;   // (the song IS in: pads that found no room for the whole wait are not its error; a retry above never publishes it twice)
  {
    std::lock_guard<std::mutex> lk(life_);
    if (eng_.get() == eng) {   // only to the engine the song went to
      if (rc == 0) { songText_ = text; bpm_ = bpm; lpb_ = lpb; vtrk_ = vtrk; pendSong_.reset(); }   // confirmed
      else if (rc == -1001) { resolvePendingLocked(); pendSong_ = pend; resolvePendingLocked(); }              // running when the wait ended: the task promotes it when it publishes (NAT-021)
    }   // -1000 / any other failure: nothing was published, the cache keeps the song the core has
  }
  LoadResult r; r.ok = rc == 0; r.rc = rc; r.err = serr->data();
  return r;
}

// n1/live-soundfont: the GM font's bytes from the page's files (nullptr when there is no web folder or no such file). The caller's thread (a load), never the control or the audio thread.
static std::shared_ptr<std::vector<uint8_t>> gmFontBytes(const std::string& webDir) {
  if (webDir.empty()) return nullptr;
  std::string text;
  if (!readWholeFile(webDir + "/" + tpa::kGmFontPath, &text) || text.empty()) return nullptr;
  return std::make_shared<std::vector<uint8_t>>(text.begin(), text.end());
}
static bool haveGmFont(const std::string& webDir) {
  if (webDir.empty()) return false;
  std::error_code ec; return std::filesystem::is_regular_file(std::filesystem::u8path(webDir + "/" + tpa::kGmFontPath), ec);
}

LoadResult LiveHost::kitLoad(const std::string& raw) {
  std::lock_guard<std::mutex> ll(loadM_);
  std::shared_ptr<tpa::LiveEngine> eng; double bpm = 120, lpb = 4, sr = 0; std::vector<int> prevSlots; std::shared_ptr<std::function<void()>> hook; tpa::TrackSlots ts = tpa::TrackSlots::Off;
  { std::lock_guard<std::mutex> lk(life_); eng = eng_.get(); if (eng) { resolvePendingLocked(); ts = trackSlotsLocked(); bpm = bpm_; lpb = lpb_; sr = sr_.load(); prevSlots = lastSlots_; hook = taskHook_; } }
  if (!eng) return fail(-2, "engine not started");
  const std::string_view kitT = tpa::extractMember(std::string_view(raw), "kit");
  if (kitT.empty()) return fail(-3, "kit.load without kit");
  auto kitText = std::make_shared<std::string>(kitT);
  auto kitDoc = std::make_shared<thunder::JsonDoc>();
  if (!kitDoc->parse(*kitText)) return fail(-3, "the kit is unreadable");   // NAT-020: a refusal changes nothing: the published pads and the cached kit stay as they are
  auto psP = std::make_shared<tpa::PadSet>();
  if (!tpa::renderPads(*kitText, bpm, lpb, sr, psP.get(), ts)) return fail(-3, "the kit is unreadable");   // NAT-020: valid JSON that is no kit (no voices array): refused BEFORE any pad is removed or published
  tpa::SfHostState* sfs = &eng->sfState();   // n1/live-soundfont (the control thread exists only while the engine does: a raw pointer, no cycle through the task)
  std::string web; { std::lock_guard<std::mutex> lk(life_); web = webDir_; }
  std::shared_ptr<std::vector<uint8_t>> gmP = tpa::sfNeedsGmFont(*psP, *sfs) ? gmFontBytes(web) : nullptr;
  std::vector<int> slots; for (auto& p : psP->pads) slots.push_back(p.slot);
  auto goneP = std::make_shared<std::vector<int>>(); for (int s : prevSlots) { bool keep = false; for (int t : slots) if (t == s) keep = true; if (!keep) goneP->push_back(s); }
  auto pend = std::make_shared<tpa::PendingLoad>(); pend->kitText = kitText; pend->kitDoc = kitDoc; pend->slots = slots;
  tpa::LiveMaskState* lms = &eng->maskState(); tpa::KitSlotState* kss = &eng->kitSlots();   // n1/live-pad-masks
  const int rc = eng->call([=](thunder_live* L) -> int {
    if (hook) (*hook)();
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
  }, loadTimeoutMs_.load());
  { std::lock_guard<std::mutex> lk(life_);   // write back only to the engine this load ran on
    if (eng_.get() == eng) {
      if (rc == 0) { kitText_ = kitText; kitDoc_ = kitDoc; lastSlots_ = slots; pendKit_.reset(); }   // NAT-022: the cached kit follows a CONFIRMED publish only (a dropped task, -1000, never ran)
      else {
        if (rc == -1001) { resolvePendingLocked(); pendKit_ = pend; resolvePendingLocked(); }   // may still publish: promoted when it does
        if (rc != -1000) for (int t : slots) { bool have = false; for (int s : lastSlots_) if (s == t) have = true; if (!have) lastSlots_.push_back(t); } }   // a failed load may have put some pads in: the next load removes the union
    } }
  LoadResult r; r.ok = rc == 0; r.rc = rc; r.pads = (int)psP->pads.size(); r.skipped = psP->skipped; r.dry = psP->dry; r.renderMs = psP->ms;
  std::string empty;
  const auto voices = kitDoc->root().arr("voices");
  for (size_t i = 0; i < voices.size() && i < 256; i++) { bool have = false; for (int s : slots) if (s == (int)i) have = true; if (!have && voices.at(i).isObj()) { if (!empty.empty()) empty += ","; empty += std::to_string(i); } }
  r.empty = empty;
  return r;
}

int LiveHost::wavesEdit(const std::string& ed, const std::string& doc) {
  std::lock_guard<std::mutex> ll(loadM_);   // with the loads: the kit text it edits is the last load's
  std::shared_ptr<tpa::LiveEngine> eng; std::shared_ptr<std::string> oldKit;
  { std::lock_guard<std::mutex> lk(life_); eng = eng_.get(); if (eng) { resolvePendingLocked(); oldKit = kitText_; } }
  if (!eng) return -2;
  auto e = std::make_shared<std::string>(ed), d = std::make_shared<std::string>(doc);
  const int rc = eng->call([=](thunder_live* L) { return thunder_live_waves_edit(L, (const uint8_t*)e->data(), e->size(), d->empty() ? nullptr : (const uint8_t*)d->data(), d->size()); }, 10000);   // (a structural edit loads the patch into new runners: 10 s as master.config)
  if (rc != 0 || !oldKit) return rc;
  auto kitText = std::make_shared<std::string>(); auto kitDoc = std::make_shared<thunder::JsonDoc>();
  if (!tpa::kitWithWavesEdit(*oldKit, *e, *d, kitText.get()) || !kitDoc->parse(*kitText)) return rc;   // (a kit with no waves patch: nothing to keep in step)
  { std::lock_guard<std::mutex> lk(life_); if (eng_.get() == eng && kitText_ == oldKit) { kitText_ = kitText; kitDoc_ = kitDoc; } }   // (a load that landed meanwhile carries its own patch)
  return rc;
}

LoadResult LiveHost::padSet(const std::string& raw) {
  std::lock_guard<std::mutex> ll(loadM_);   // with the other loads: one at a time (the kit text this patches is the last load's)
  std::shared_ptr<tpa::LiveEngine> eng; double bpm = 120, lpb = 4, sr = 0; std::shared_ptr<std::string> oldKit; std::shared_ptr<std::function<void()>> hook; tpa::TrackSlots ts = tpa::TrackSlots::Off;
  { std::lock_guard<std::mutex> lk(life_); eng = eng_.get(); if (eng) { resolvePendingLocked(); ts = trackSlotsLocked(); bpm = bpm_; lpb = lpb_; sr = sr_.load(); oldKit = kitText_; hook = taskHook_; } }
  if (!eng) return fail(-2, "engine not started");
  if (!oldKit) return fail(-3, "pad.set before any kit.load");
  const std::string_view mv(raw);
  const std::string_view slotT = tpa::extractMember(mv, "slot"), voiceT = tpa::extractMember(mv, "voice");
  if (slotT.empty() || voiceT.empty()) return fail(-3, "pad.set without slot or voice");
  const long long slot = numOf(slotT, -1);
  if (slot < 0 || slot >= THUNDER_LIVE_PADS) return fail(-3, "pad.set: slot out of range");
  auto kitText = std::make_shared<std::string>();
  if (!tpa::kitWithVoice(*oldKit, (size_t)slot, voiceT, kitText.get())) return fail(-3, "pad.set: the slot is not a voice of the kit (send kit.load)");
  auto kitDoc = std::make_shared<thunder::JsonDoc>();
  if (!kitDoc->parse(*kitText)) return fail(-3, "the kit is unreadable");
  auto psP = std::make_shared<tpa::PadSet>();
  if (!tpa::renderOnePad(*kitText, (size_t)slot, bpm, lpb, sr, psP.get(), ts)) return fail(-3, "pad.set: the slot is not a voice of the kit");   // (rendered outside every lock)
  const bool rendered = !psP->pads.empty();
  const int s = (int)slot;
  tpa::SfHostState* sfs = &eng->sfState();   // n1/live-soundfont
  std::string web; { std::lock_guard<std::mutex> lk(life_); web = webDir_; }
  std::shared_ptr<std::vector<uint8_t>> gmP = tpa::sfNeedsGmFont(*psP, *sfs, s) ? gmFontBytes(web) : nullptr;
  auto pend = std::make_shared<tpa::PendingLoad>(); pend->kitText = kitText; pend->kitDoc = kitDoc; pend->padSlot = s; pend->rendered = rendered;
  tpa::LiveMaskState* lms = &eng->maskState(); tpa::KitSlotState* kss = &eng->kitSlots();   // n1/live-pad-masks
  const int rc = eng->call([=](thunder_live* L) -> int { if (hook) (*hook)(); const int x = tpa::publishOnePad(L, *psP, s, sr, sfs, gmP.get(), lms); if (x == 0) { pend->published.store(true); kss->page[s] = false; } return x; }, loadTimeoutMs_.load());
  { std::lock_guard<std::mutex> lk(life_);   // write back only to the engine this ran on
    if (eng_.get() == eng) {
      if (rc == 0) { kitText_ = kitText; kitDoc_ = kitDoc; pendKit_.reset(); }   // NAT-022: the patched kit is cached only after a CONFIRMED publish
      else if (rc == -1001) { resolvePendingLocked(); pendKit_ = pend; resolvePendingLocked(); }
      if (rc != -1000) tpa::padSlotUpdate(lastSlots_, s, rendered, rc == 0);   // (a failed or unknown call may have put the pad in; a dropped task -1000 changed nothing)
    } }
  LoadResult r; r.ok = rc == 0; r.rc = rc; r.pads = (int)psP->pads.size(); r.skipped = psP->skipped; r.dry = psP->dry; r.renderMs = psP->ms;
  if (!rendered) r.empty = std::to_string(s);
  return r;
}

bool LiveHost::fit(int64_t rev, int flags, tpa::FitResult* out, std::string* json) {
  // Review P2-2: life_ only to copy the engine and the two texts (shared_ptrs: they keep the strings alive); songFit parses the whole song (up to 16 MiB) and runs OUTSIDE it, so a shutdown / start / reset never waits behind a fit (the nativePadTake rule, A3).
  std::shared_ptr<std::string> song, kit; FitFn fitFn;
  uint32_t caps = thunder_live_caps();
  std::shared_ptr<tpa::LiveEngine> fitEng; std::string web;   // n1/live-soundfont: the engine kept alive while songFit reads its SoundFont state
  { std::lock_guard<std::mutex> lk(life_);
    auto eng = eng_.get(); fitEng = eng; web = webDir_;
    if (eng) resolvePendingLocked();   // NAT-021: a load that timed out running and then published
    if (!eng || !songText_) { if (json) *json = "{\"t\":\"fit\",\"ok\":false,\"reasons\":[{\"code\":\"none\",\"text\":\"no song loaded\"}]}"; return false; }
#ifdef THUNDER_LIVE_F_CHAINS
    if (!eng->chainsOn()) caps &= ~(uint32_t)THUNDER_LIVE_CAP_CHAINS;
#endif
    song = songText_; kit = kitText_; fitFn = fitFn_; }
  if (!(flags & 4)) caps &= ~(uint32_t)THUNDER_LIVE_CAP_CLOCK_FOLLOW;   // n1/clock-follow: the core follows the clock only after `clock.follow {on}`; until then clock-in still needs the page's engine (SongFit `clock-follow`)
  tpa::FitContext ctx; ctx.lxpActive = (flags & 1) != 0; ctx.clockIn = (flags & 2) != 0;
  ctx.sfGmFont = haveGmFont(web); ctx.sf = fitEng ? &fitEng->sfState() : nullptr;   // n1/live-soundfont
  tpa::FitResult r = (fitFn ? fitFn : FitFn(tpa::songFit))(*song, kit ? std::string_view(*kit) : std::string_view(), caps, 0, hasLxr(), ctx);
  if (json) *json = r.json(rev);
  if (out) *out = std::move(r);
  return true;
}

int LiveHost::padTake(int pad, const uint8_t* l, const uint8_t* r, int frames, double rate) {
  std::shared_ptr<tpa::LiveEngine> eng; std::shared_ptr<std::string> kitText; std::shared_ptr<thunder::JsonDoc> kitDoc;
  { std::lock_guard<std::mutex> lk(life_);
    eng = eng_.get(); if (!eng) return -2;
    kitText = kitText_; kitDoc = kitDoc_; }
  if (frames <= 0 || pad < 0 || pad >= THUNDER_LIVE_PADS || !l) return -1;
  const int ch = r ? 2 : 1;
  if (const int lim = tpa::padUploadCheck(frames, ch, kPadBudgetBytes)) return lim;   // NAT-012: judged BEFORE the staging block is allocated and copied
  float* b = thunder_live_alloc((int64_t)frames * ch);
  if (!b) return THUNDER_LIVE_E_MEMORY;
  auto blk = tpa::adoptPadBlock(b);   // NAT-013: the raw block is freed by a guard if the holder's allocation throws, then by the holder on every failure, including a task dropped at the timeout
  std::memcpy(b, l, (size_t)frames * 4);
  if (r) std::memcpy(b + frames, r, (size_t)frames * 4);
  tpa::KitSlotState* kss = &eng->kitSlots();
  return eng->call([=](thunder_live* L) {
    if (blk->owned) {   // an E_BUSY retry repeats the lambda from the start: once the core has the block (owned == false) pad_take must NOT be called again, only pad_kit
      const int x = thunder_live_pad_take(L, pad, blk->p, r ? 1 : 0, frames, rate);
      if (x) return x;
      blk->owned = false;
      kss->page[pad] = true;
    }
    int choke = 0; bool syn = false; double rel = 0;   // worked out HERE (the control thread), so a song with another "kit slot per track" cannot overtake it
    if (kitText && kitDoc) tpa::kitEntryOf(kitDoc->root(), (size_t)pad, &choke, &syn, &rel, kss->vtrk ? tpa::TrackSlots::On : tpa::TrackSlots::Off);
    return thunder_live_pad_kit(L, pad, choke, syn ? 1 : 0, rel);
  }, 10000);
}

int LiveHost::padRemove(int pad) {
  const double sr = sr_.load();
  if (pad < 0 || pad >= THUNDER_LIVE_PADS) return -1;
  auto eng = eng_.get(); if (!eng) return -2;
  tpa::KitSlotState* kss = &eng->kitSlots();
  return eng->call([=](thunder_live* L) { const int x = thunder_live_pad_set(L, pad, nullptr, nullptr, 0, sr); if (x == 0) kss->page[pad] = true; return x; }, 10000);
}

int LiveHost::padsPublish() { return call([](thunder_live* L) { return thunder_live_pads_publish(L); }, 10000); }

int LiveHost::varSet(int ii, int kind, int num, int pad, const uint8_t* l, int frames, double rate) {
  if (!eng_.get()) return -2;
  if (!l || frames <= 0) return -1;
  if (const int lim = tpa::padUploadCheck(frames, 1, kPadBudgetBytes)) return lim;   // NAT-012: the staging vector is made only for a size the core could accept
  auto v = std::make_shared<std::vector<float>>((size_t)frames);
  std::memcpy(v->data(), l, (size_t)frames * 4);
  return call([=](thunder_live* L) { return thunder_live_var_set(L, ii, kind, num, pad, v->data(), frames, rate); }, 10000);
}

int LiveHost::padChop(int pad, double loopSecs, int nSlices, const std::vector<double>& framePts) {
  const double sr = sr_.load();
  if (sr <= 0) return -2;
  // NAT-012: the core reads at most 64 points: only those are copied (the caller's array may be as long as its message)
  auto v = std::make_shared<std::vector<double>>(framePts.begin(), framePts.begin() + (std::ptrdiff_t)(framePts.size() < tpa::kMaxChopPoints ? framePts.size() : tpa::kMaxChopPoints));
  for (auto& x : *v) x /= sr;   // the page sends frames at the engine rate; the core takes seconds (render.h CHOP DATA)
  return call([=](thunder_live* L) {
    int r = thunder_live_pad_chop(L, pad, loopSecs > 0 ? loopSecs : 0.0); if (r) return r;
    const int cnt = (int)v->size();
    if (cnt == 0 || nSlices < 2) return thunder_live_pad_hits(L, pad, 2, nullptr, 0);
    return thunder_live_pad_hits(L, pad, nSlices > 64 ? 64 : nSlices, v->data(), cnt > nSlices ? nSlices : cnt);
  }, 10000);
}

int LiveHost::play(int mode, int row, int track, int sect, int phrase, int hasLoop, int y0, int y1, int64_t t0, int hasSeed, int seed, int pdc, uint64_t onlyBits, int hasOnly, int countIn) {
  const uint32_t rs = (uint32_t)(steadyNs() & 0x7fffffff) | 1u;
  auto eng = eng_.get(); if (!eng) return -2;
  tpa::LiveMaskState* lms = &eng->maskState();   // n1/live-pad-masks (a raw pointer: no cycle through the task)
  return eng->call([=](thunder_live* L) {
    thunder_live_play_opts po; std::memset(&po, 0, sizeof po);
    po.size = (uint32_t)sizeof po; po.t0 = t0 < 0 ? THUNDER_LIVE_NOW : t0; po.mode = mode; po.row = row; po.track = track; po.sect = sect; po.phrase = phrase;
    po.has_loop = hasLoop; po.loop_y0 = y0; po.loop_y1 = y1; po.has_seed = hasSeed; po.seed = (uint32_t)seed; po.random_seed = rs; po.spp = -1; po.pdc_mode = pdc;
    po.only = onlyBits; po.has_only = hasOnly; po.count_in = countIn;   // REC-NATIVE
    (void)thunder_live_meters_want(L, 30.0);   // the 70-float track / master `meters` record at 30 a second (the core maximum; a 512-sample window read 10 times a second pulsed and missed drum hits) for the page's meters (as the Android shell does at each PLAY, live_jni.cpp); off until asked, so without this a desktop run had no track / master meters unless the page happened to ask for something else
    tpa::liveMasksPlay(L, *lms, mode, track, sect, phrase);   // n1/live-pad-masks: a section / phrase play adds its track to the pads its chain / phrase plays (before the play: the pool is offered first)
    if (midiOn_ && midi_) midi_->transport(true);   // before play: a port set after play() is in force for its Start (live.h), the transport flag first
    return thunder_live_play(L, &po);
  });
}

int LiveHost::stop(int64_t at) {
  return call([=](thunder_live* L) { const int r = thunder_live_stop(L, at); if (r == 0 && midiOn_ && midi_) midi_->transport(false); return r; });
}

LiveHost::AudioInfo LiveHost::audioInfo() const {
  std::lock_guard<std::mutex> g(life_);
  AudioInfo i;
  if (!out_) return i;
  i.open = true; i.name = out_->name(); i.id = out_->deviceId(); i.sampleRate = sr_.load(); i.periodFrames = out_->periodFrames(); i.latencyFrames = out_->latencyFrames(); i.lost = out_->lost();
  i.hardwareLatencyFrames = out_->hwLatencyFrames(); i.exclusive = out_->exclusive(); i.exclusiveWanted = cfg_.exclusive; i.why = out_->sharedWhy();
  return i;
}

void LiveHost::rtReset() { std::lock_guard<std::mutex> g(life_); if (out_) rtlog_reset(&rt_, (int)sr_.load()); }

std::string LiveHost::rtSnapshotJson() const {
  rtlog* g = const_cast<rtlog*>(&rt_);
  const rtlog_snapshot sn = rtlog_read(g);
  char b[400];
  std::snprintf(b, sizeof b, "\"sr\":%d,\"frames\":%lld,\"calls\":%lld,\"late\":%lld,\"under\":%lld,\"audioS\":%.6f,\"wallS\":%.6f,\"ratioPpm\":%.2f,\"maxGapMs\":%.3f,\"maxWorkMs\":%.3f,\"pass\":%d",
    rtlog_sr(g), (long long)sn.frames, (long long)sn.calls, (long long)sn.late, (long long)sn.underruns, sn.audio_s, sn.wall_s, sn.ratio_ppm, sn.max_gap_ms, sn.max_work_ms, sn.pass);
  return b;
}

std::string LiveHost::drainEvents() { auto e = eng_.get(); return e ? e->drainEvents() : std::string(); }
bool LiveHost::chainsOn() const { auto e = eng_.get(); return e && e->chainsOn(); }
bool LiveHost::hasLxr() {
#ifdef THUNDER_HAVE_LXR
  return thunder_lxr_api() != nullptr;
#else
  return false;
#endif
}
uint32_t LiveHost::liveCaps() const { return thunder_live_caps(); }
uint32_t LiveHost::liveCaps2() const {   // n1/caps2: an old core (no THUNDER_LIVE_CAPS2) has none of the caps2 parts
#ifdef THUNDER_LIVE_CAPS2
  return thunder_live_caps2();
#else
  return 0;
#endif
}

// n1/link-engine
void LiveHost::setLinkSession(LinkSession* s) {
  link_.store(s, std::memory_order_seq_cst);
  if (!s) while (linkUsers_.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();   // a callback that took the old pointer finishes with it first
}
int LiveHost::setLinkFollow(bool on) {
  linkFeed_.store(on && hasLink(), std::memory_order_release);
  auto eng = eng_.get(); if (!eng) return -2;
  return eng->call([on](thunder_live* L) { return thunder_live_link_enable(L, on ? 1 : 0); });
}
std::string LiveHost::statsJson() const { auto e = eng_.get(); return e ? e->statsJson() : "{}"; }
std::string LiveHost::statusJson() const { auto e = eng_.get(); return e ? e->statusJson() : "{}"; }

}  // namespace tpd
