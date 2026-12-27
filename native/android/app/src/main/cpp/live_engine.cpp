// N2 H1a: LiveEngine (live_engine.h). Read the header first.
#include "live_engine.h"
#include "load_meter.h"
#include "thread_fault.h"

#include <time.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#if defined(__linux__)
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#if defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace tpa {

void setFlushToZero() {
#if defined(__aarch64__)
  uint64_t fpcr; asm volatile("mrs %0, fpcr" : "=r"(fpcr)); fpcr |= (1ull << 24); asm volatile("msr fpcr, %0" : : "r"(fpcr));
#elif defined(__x86_64__)
  _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
}

// F4d step 3: the renderer's sleep and the callback's wake. A futex on the wake word: FUTEX_WAKE never blocks (the one syscall the callback may make, and only when the renderer says it sleeps);
// FUTEX_WAIT returns at once when the word is no longer `seen`, so a wake between the renderer's last look and its sleep is not lost. Elsewhere (no futex): a short sleep, no wake.
namespace {
constexpr int kQ = THUNDER_LIVE_QUANTUM;
constexpr int64_t kRendererNapNs = 20000000LL;   // the backstop: a sleeping renderer looks again after 20 ms whatever happens
#if defined(__linux__)
inline void futexWait(std::atomic<uint32_t>* w, uint32_t seen, int64_t ns) {
  timespec ts; ts.tv_sec = (time_t)(ns / 1000000000LL); ts.tv_nsec = (long)(ns % 1000000000LL);
  syscall(SYS_futex, reinterpret_cast<uint32_t*>(w), FUTEX_WAIT_PRIVATE, seen, &ts, nullptr, 0);
}
inline void futexWake(std::atomic<uint32_t>* w) { syscall(SYS_futex, reinterpret_cast<uint32_t*>(w), FUTEX_WAKE_PRIVATE, 1, nullptr, nullptr, 0); }
#else
inline void futexWait(std::atomic<uint32_t>* w, uint32_t seen, int64_t) { if (w->load() == seen) std::this_thread::sleep_for(std::chrono::microseconds(500)); }
inline void futexWake(std::atomic<uint32_t>*) {}
#endif
static_assert(sizeof(std::atomic<uint32_t>) == sizeof(uint32_t), "the futex word is the atomic itself");
}  // namespace

int64_t LiveEngine::monoNs() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec; }

bool LiveEngine::create(const Config& c, std::string* err) {
  if (L_) { if (err) *err = "already created"; return false; }
  cfg_ = c; chainsOn_ = false;
  readyGen_ = 0; readyHave_ = false;   // (Fable review, 11 Dec) a new host counts its live.ready gen from 0 again: the one last sent belonged to the host before (no control thread runs yet)
  thunder_live_opts o; std::memset(&o, 0, sizeof o);
  o.size = (uint32_t)sizeof o;
  o.sample_rate = c.sampleRate;
  o.max_pad_bytes = c.padBytes;
  o.max_block = c.renderAhead && c.maxBlock < THUNDER_LIVE_QUANTUM ? THUNDER_LIVE_QUANTUM : c.maxBlock;   // the renderer asks for whole quanta whatever the callback's limit is
  o.flags = THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_METERS | THUNDER_LIVE_F_MIDI;
#ifdef THUNDER_LIVE_F_CHAINS
  if (c.chains) { o.flags |= THUNDER_LIVE_F_CHAINS; o.chains_bytes = c.chainsBytes; chainsOn_ = true; }
#endif
  char e[256] = {0};
  L_ = thunder_live_create(&o, e, sizeof e);
  if (!L_) { if (err) *err = e[0] ? e : "thunder_live_create failed"; return false; }
#ifdef THUNDER_LIVE_CAP_LOWLAT
  thunder_live_low_latency(L_, 1);   // LOW LATENCY (live pads): ON by default in the native apps (owner, 5 Dec); the page's Settings row (lowlat.set) may switch it off. Taken at the next play.
#endif
  l_.assign((size_t)c.maxBlock, 0.f); r_.assign((size_t)c.maxBlock, 0.f); scopeM_.assign(THUNDER_LIVE_SCOPE_MAX_FRAMES, 0.f); tscopeM_.assign(THUNDER_LIVE_TSCOPE_MAX_FRAMES, 0.f); telT_.assign(THUNDER_LIVE_FXTEL_MAX, 0.f); stateTxt_.assign(65536, 0); telR_.assign((size_t)THUNDER_LIVE_FXTEL_RINGS * 8192, 0.f);   // ML
  chTelF_.reset(new (std::nothrow) thunder_live_chtel_frame()); if (chTelF_) { std::memset(chTelF_.get(), 0, sizeof *chTelF_); }   // n1/chains-readouts
  frame0_ = 0; calls_.store(0); procCalls_.store(0);
  if (c.renderAhead) {
    ring_.init(c.ringFrames);
    fade_.init(c.sampleRate);
    ql_.assign((size_t)kQ, 0.f); qr_.assign((size_t)kQ, 0.f);
    depth_.store(std::min(std::max(c.aheadQuanta, kAheadMin), kAheadMax));
    askNs_.store(0); cbMaxSeen_.store(0); wakeWord_.store(0); rSleeping_.store(false); cbSeq_.store(0); cbFrame_.store(0); cbNs_.store(0);
    adaptOn_.store(c.adaptive); adArmedPub_.store(false); adEpisodePub_.store(false); adReset_.store(false); adaptCap_.store(std::min(std::max(c.adaptCapQuanta, kAdaptStep), kAheadMax)); adapt_.store(0); adaptGrows_.store(0); adaptPeak_.store(0);
    adArmed_ = false; adDecayed_ = false; adEpisode_ = false; adSeenShort_ = 0; adSeenFrames_ = 0; adSeenCb_ = 0; adLastGood_ = 0; adNextDecayAt_ = 0; adHoldFrames_ = (uint64_t)(std::max(c.adaptHoldSec, 0.0) * c.sampleRate);
    catching_ = false; catchT0_ = 0; catchups_.store(0); catchMaxNs_.store(0); catchLastNs_.store(0); catchingPub_.store(false);
    hidShortReads_.store(0); hidShortFrames_.store(0); hidGapMaxNs_.store(0);
    shortReads_.store(0); shortFrames_.store(0); rQuanta_.store(0); fillLast_.store(0); fillMin_.store(-1); rWakeNs_.store(0); rWakeMaxNs_.store(0); fillMinEver_.store(-1);
    rLoadPeak_.store(0.0); rLoadAvg_.store(0.0); rWorstNs_.store(0);
    { std::lock_guard<std::mutex> g(pm_); parkWant_.store(false); parked_ = false; parkedPub_.store(false); }
  }
  { std::lock_guard<std::mutex> g(sm_); st_ = Status(); }
  return true;
}

bool LiveEngine::startThreads() {
  if (!L_) return false;
  if (run_.exchange(true)) return true;   // already running
  fonts_.bind([this](std::function<int(thunder_live*)> f, int ms) { return call(std::move(f), ms); }, [this](std::string e) { pushEvent(std::move(e), true); }, [this] { return padRoom(); }, &sf_);   // N5
  try {   // NAT-045: all or nothing. A thread that cannot be created takes back the ones already made, so the engine is stopped (run_ false, nothing joinable) and can be started again
    // NAT-006: each body runs through guardedRun (thread_guard.h): an exception ends that thread and is recorded, never std::terminate
    threadFaultPoint(); control_ = std::thread([this] { if (!guardedRun("live control", &fault_, [this] { controlLoop(); })) { { std::lock_guard<std::mutex> g(qm_); controlDead_ = true; } drainQueue(); } });   // waiters are let go, call() answers -1000
    threadFaultPoint(); poller_ = std::thread([this] { guardedRun("live poller", &fault_, [this] { pollLoop(); }); });
    if (cfg_.renderAhead) { threadFaultPoint(); renderer_ = std::thread([this] { if (!guardedRun("live renderer", &fault_, [this] { renderLoop(); })) guardedRun("live renderer stop hook", &fault_, [this] { if (hooks_.stop) hooks_.stop(hooks_.user); }); }); }
  } catch (...) {
    stopThreads();   // run_ is true: wakes and joins whatever was started (every join is guarded by joinable())
    return false;
  }
  return true;
}

void LiveEngine::stopThreads() {
  if (!run_.exchange(false)) return;
  { std::lock_guard<std::mutex> g(qm_); }
  qcv_.notify_all();
  if (control_.joinable()) control_.join();
  { std::lock_guard<std::mutex> g(qm_); controlDead_ = false; }   // a restart may start a new control thread
  drainQueue();   // B4: BEFORE the poller join: the poller's state / tick hook may be waiting in call() on a task the control thread never popped
  if (poller_.joinable()) poller_.join();
  drainQueue();
  // the renderer last: a sleeping one is woken, a parked one is released (its loop sees run_ false), a waiter in parkRenderer() is let go
  wakeWord_.fetch_add(1); futexWake(&wakeWord_);
  { std::lock_guard<std::mutex> g(pm_); }
  pcv_.notify_all();
  if (renderer_.joinable()) renderer_.join();
  fonts_.stop();   // N5: its worker's call() answers -1000 by now; a decode in progress is waited for
}

void LiveEngine::drainQueue() {
  std::lock_guard<std::mutex> g(qm_);
  for (auto& t : q_) { std::lock_guard<std::mutex> g2(t->m); t->done = true; t->rc = -1000; t->cv.notify_all(); }
  q_.clear();
}

void LiveEngine::destroy() {
  stopThreads();
  std::unique_lock<std::shared_mutex> w(lifeM_);   // waits for every any-thread reader (statsJson, engineOffset) that is inside the host; later ones see L_ == nullptr
  if (L_) { thunder_live_destroy(L_); L_ = nullptr; }
  l_.clear(); l_.shrink_to_fit(); r_.clear(); r_.shrink_to_fit();
  ring_.release(); ql_.clear(); ql_.shrink_to_fit(); qr_.clear(); qr_.shrink_to_fit();
}

// THE AUDIO CALLBACK BODY. Direct: flush-to-zero, thunder_live_process in pieces, interleave. The scratch is the engine's, made at create. With renderAhead: renderFromRing (a copy).
void LiveEngine::render(float* out, int frames, int64_t wallNs) {
  setFlushToZero();
  if (!L_ || l_.empty()) { std::memset(out, 0, sizeof(float) * 2 * (size_t)frames); return; }
  if (cfg_.renderAhead) { renderFromRing(out, frames, wallNs); return; }
  float* const l = l_.data(); float* const r = r_.data();
  const int mb = cfg_.maxBlock;
  cbFrame_.store(frame0_, std::memory_order_relaxed); cbNs_.store(wallNs, std::memory_order_relaxed);
  int done = 0;
  while (done < frames) {
    int n = frames - done; if (n > mb) n = mb;
    const int rc = thunder_live_process(L_, l, r, n, frame0_, done == 0 ? wallNs : 0);   // the outputs are written even on an error (zeros)
    (void)rc;
    float* o = out + 2 * (size_t)done;
    for (int i = 0; i < n; i++) { o[2 * i] = l[i]; o[2 * i + 1] = r[i]; }
    frame0_ += n; done += n;
  }
  applyDuck(out, frames);
  outPeak(out, frames);
  procCalls_.fetch_add(1, std::memory_order_release);
  calls_.fetch_add(1, std::memory_order_release);
}

// the shell's gain: a linear ramp to the target over 150 ms, per call (no allocation, no lock)
void LiveEngine::applyDuck(float* out, int frames) {
  const float tgt = duckTarget_.load(std::memory_order_relaxed);
  if (duckCur_ != tgt || duckCur_ != 1.f) {
    const float step = (float)(1.0 / (0.15 * cfg_.sampleRate));
    float g = duckCur_;
    for (int i = 0; i < frames; i++) {
      if (g < tgt) { g += step; if (g > tgt) g = tgt; } else if (g > tgt) { g -= step; if (g < tgt) g = tgt; }
      out[2 * (size_t)i] *= g; out[2 * (size_t)i + 1] *= g;
    }
    duckCur_ = g;
  }
}

// F4d: the panel's peak is what THIS callback sent to the device (after the duck), held with a ~0.3 s fall. It was the meter bank's master peak, which only exists while a meters command
// keeps the bank on: a page that never asked for meters (or switched them off) read "peak 0.00" over audible sound. One pass over the block, two relaxed stores; no meter record is needed.
// Both paths (direct, and the ring's copy with its zeros) end with it.
void LiveEngine::outPeak(const float* out, int frames) {
  float pl = 0.f, pr = 0.f;
  for (int i = 0; i < frames; i++) { const float a = std::fabs(out[2 * (size_t)i]), b = std::fabs(out[2 * (size_t)i + 1]); if (a > pl) pl = a; if (b > pr) pr = b; }
  float fall = 1.f - (float)frames / (float)(0.3 * cfg_.sampleRate); if (fall < 0.f) fall = 0.f;
  const float hl = outPk_[0].load(std::memory_order_relaxed) * fall, hr = outPk_[1].load(std::memory_order_relaxed) * fall;
  outPk_[0].store(pl > hl ? pl : hl, std::memory_order_relaxed); outPk_[1].store(pr > hr ? pr : hr, std::memory_order_relaxed);
}

// ---------------------------------------------------------------- F4d step 3: render-ahead ----------------------------------------------------------------

// THE AUDIO CALLBACK BODY with renderAhead: publish where the callback is, copy, zero what is missing and count it, conceal the cut, the duck ramp, wake the renderer. No core call, no lock, never waits.
void LiveEngine::renderFromRing(float* out, int frames, int64_t wallNs) {
  // (frame, time) of this callback, as a pair the renderer can read whole: seq odd while it is written
  cbSeq_.fetch_add(1); cbFrame_.store((int64_t)ring_.readPos()); cbNs_.store(wallNs); cbSeq_.fetch_add(1);
  if (frames > cbMaxSeen_.load(std::memory_order_relaxed)) cbMaxSeen_.store(frames, std::memory_order_relaxed);
  const int have = ring_.avail();
  fillLast_.store(have, std::memory_order_relaxed);
  { const int m = fillMin_.load(std::memory_order_relaxed); if (m < 0 || have < m) fillMin_.store(have, std::memory_order_relaxed); }
  if ((double)ring_.readPos() > cfg_.sampleRate) { const int m = fillMinEver_.load(std::memory_order_relaxed); if (m < 0 || have < m) fillMinEver_.store(have, std::memory_order_relaxed); }   // (the first second of audio read, the start, is left out: by frames, whatever the callback size)
  const int n = ring_.pop(out, frames);
  if (n < frames) {
    std::memset(out + 2 * (size_t)n, 0, sizeof(float) * 2 * (size_t)(frames - n));
    if (hidden_.load(std::memory_order_relaxed)) { hidShortFrames_.fetch_add((uint64_t)(frames - n), std::memory_order_relaxed); hidShortReads_.fetch_add(1, std::memory_order_relaxed); }   // 1 Dec: the same read, counted again as a hidden one (two relaxed adds)
    shortFrames_.fetch_add((uint64_t)(frames - n), std::memory_order_relaxed); shortReads_.fetch_add(1, std::memory_order_release);   // (the count LAST and released: a reader that sees it (acquire) also sees the frames and this callback's size above: adaptTick)
  }
  fade_.apply(out, frames, n);   // conceal the cut (fade out before the zeros, back in after them); a full read with nothing to fade is not touched
  applyDuck(out, frames);
  outPeak(out, frames);
  calls_.fetch_add(1, std::memory_order_release);
  // the FIRST callback that leaves the ring a quantum short stamps the time; later ones do not move it (a renderer held up for 200 ms is then seen as 200 ms, not as the last callback's half millisecond)
  if (wallNs > 0 && askNs_.load(std::memory_order_relaxed) == 0 && ring_.avail() + kQ <= aheadTarget()) askNs_.store(wallNs, std::memory_order_relaxed);
  wakeRenderer();
}

// Sequentially consistent on purpose (word, then the sleeping flag; the renderer: flag, then the fill and the word): with weaker orders both sides could miss the other's store.
void LiveEngine::wakeRenderer() {
  wakeWord_.fetch_add(1);
  if (rSleeping_.load()) futexWake(&wakeWord_);
}

int LiveEngine::targetOf(int d) const {
  if (!ring_.ready()) return 0;
  const int cb = cbMaxSeen_.load(std::memory_order_relaxed);
  const int byCb = (cb + kQ - 1) / kQ * kQ + 2 * kQ;
  return std::min(std::max(d * kQ, byCb), ring_.capacity() - kQ);
}
int LiveEngine::aheadTarget() const { return targetOf(std::max(std::max(depth_.load(std::memory_order_relaxed), adapt_.load(std::memory_order_relaxed)), floor_.load(std::memory_order_relaxed))); }
int LiveEngine::aheadTargetNoFloor() const { return targetOf(std::max(depth_.load(std::memory_order_relaxed), adapt_.load(std::memory_order_relaxed))); }

void LiveEngine::setAdaptive(bool on, int capQuanta) {
  if (capQuanta > 0) adaptCap_.store(std::min(std::max(capQuanta, kAdaptStep), kAheadMax), std::memory_order_relaxed);
  const bool was = adaptOn_.exchange(on, std::memory_order_relaxed);
  if (on && !was) adReset_.store(true, std::memory_order_relaxed);   // off -> on: start from nothing learned (the renderer clears it at its next look; it may not have seen the off)
  if (cfg_.renderAhead && run_.load()) { wakeWord_.fetch_add(1); futexWake(&wakeWord_); }
}

// 1 Dec: THE ADAPTIVE DEPTH (Config::adaptive has the rules and the reasons). The renderer's own, between quanta: the callback only counts its short reads, as before.
// Time is frames RENDERED (the ring's write position): the renderer renders what the callback reads, so that is the stream's clock, and a test can run it faster than a wall clock.
void LiveEngine::adaptResetLearned() {
  if (adapt_.load(std::memory_order_relaxed) != 0) adapt_.store(0, std::memory_order_relaxed);
  adLastGood_ = 0; adDecayed_ = false; adArmed_ = false; adEpisode_ = false; adNextDecayAt_ = 0;
  adHoldFrames_ = (uint64_t)(std::max(cfg_.adaptHoldSec, 0.0) * cfg_.sampleRate);   // back to the configured hold (a doubled one belongs to what was learned)
}

void LiveEngine::adaptTick() {
  struct Pub { LiveEngine* e; ~Pub() { if (e->adArmedPub_.load(std::memory_order_relaxed) != e->adArmed_) e->adArmedPub_.store(e->adArmed_, std::memory_order_relaxed); if (e->adEpisodePub_.load(std::memory_order_relaxed) != e->adEpisode_) e->adEpisodePub_.store(e->adEpisode_, std::memory_order_relaxed); } } pub{this};   // (the status line's and the tests' view of `armed` / `episode`)
  if (!adaptOn_.load(std::memory_order_relaxed)) { adReset_.store(false, std::memory_order_relaxed); adaptResetLearned(); return; }
  if (adReset_.exchange(false, std::memory_order_relaxed)) adaptResetLearned();   // discardRing / an off -> on toggle: set from another thread, the ad* fields are touched here only
  const uint64_t sr = shortReads_.load(std::memory_order_acquire);   // FIRST, acquire: the callback's frames and size stored before its count are then seen too
  const uint64_t sf = shortFrames_.load(std::memory_order_relaxed), w = ring_.written();
  { const int cb = cbMaxSeen_.load(std::memory_order_relaxed);
    if (cb != adSeenCb_) {   // a larger callback than ever (or a new stream's first): the target has just moved with it, and the fill and target of this look are from before / around that move. Disarm and leave: it arms at a later look, counting from there
      adSeenCb_ = cb; adArmed_ = false; adEpisode_ = false; adSeenShort_ = sr; adSeenFrames_ = sf;
      return;
    } }
  if (!adArmed_) {   // the ring is filling (a start, after a park / a stream rebuild): what the callback misses now is not a late renderer
    adSeenShort_ = sr; adSeenFrames_ = sf;
    if (ring_.fill() + kQ > aheadTarget()) { adArmed_ = true; adNextDecayAt_ = w + adHoldFrames_; }
    return;
  }
  const int depth = depth_.load(std::memory_order_relaxed), ad = adapt_.load(std::memory_order_relaxed), own = std::max(depth, ad);
  if (sr != adSeenShort_) {
    const uint64_t lost = sf - adSeenFrames_;
    adSeenShort_ = sr; adSeenFrames_ = sf;
    if (floor_.load(std::memory_order_relaxed) > own) return;   // the shell's floor set the target (deeper than this may go): nothing to learn about the on-screen depth
    adNextDecayAt_ = w + adHoldFrames_;                           // a short read at this depth: it is needed, the quiet time starts again
    const int cap = std::max(adaptCap_.load(std::memory_order_relaxed), depth);
    if (own >= cap) return;
    // ONE shortfall, ONE growth: while the episode is open (no look has yet seen the ring back at its target) more short reads add to its deficit and the depth is worked out again
    // from the depth the episode began at and the whole deficit, so it is the same whether the renderer looked once or twice in between
    if (!adEpisode_) { adEpisode_ = true; adEpGrew_ = false; adEpBase_ = own; adEpLost_ = 0; adEpDecayed_ = adDecayed_; }
    adEpLost_ += lost;
    const int need = (int)std::min<uint64_t>((adEpLost_ + (uint64_t)kQ - 1) / (uint64_t)kQ, (uint64_t)kAheadMax) + 2;
    // after a step down: back to the depth that was enough before it, not past it (unless more than a step's worth was missing); otherwise a step, or what was missing + 2
    const int nv = std::min(adEpDecayed_ ? std::max(std::max(adLastGood_, adEpBase_ + 1), need > kAdaptStep ? adEpBase_ + need : 0) : adEpBase_ + std::max(kAdaptStep, need), cap);
    if (nv > own) {
      if (!adEpGrew_) {
        adEpGrew_ = true;
        adaptGrows_.fetch_add(1, std::memory_order_relaxed);
        if (adDecayed_) {   // it had stepped down and that was too far: hold twice as long before the next step down
          adDecayed_ = false;
          const uint64_t mx = (uint64_t)(kAdaptHoldMaxSec * cfg_.sampleRate);
          adHoldFrames_ = adHoldFrames_ * 2 > mx ? std::max(mx, adHoldFrames_) : adHoldFrames_ * 2;
          adNextDecayAt_ = w + adHoldFrames_;
        }
      }
      adapt_.store(nv, std::memory_order_relaxed);
      if (nv > adaptPeak_.load(std::memory_order_relaxed)) adaptPeak_.store(nv, std::memory_order_relaxed);
    }
    return;
  }
  if (adEpisode_ && ring_.fill() + kQ > aheadTarget()) adEpisode_ = false;   // a look with no new short read and the ring back at its target: the shortfall is over
  if (ad == 0) return;
  if (ad <= depth) { adapt_.store(0, std::memory_order_relaxed); return; }   // the user's own depth is at least as deep now
  { const int cap = adaptCap_.load(std::memory_order_relaxed); if (ad > cap) { adapt_.store(cap <= depth ? 0 : cap, std::memory_order_relaxed); return; } }   // (the cap was lowered: setAdaptive)
  if (w >= adNextDecayAt_) {
    adapt_.store(ad - 1 <= depth ? 0 : ad - 1, std::memory_order_relaxed);   // one quantum: the callback drains the ring down to it by itself
    adDecayed_ = true; adLastGood_ = ad;
    adNextDecayAt_ = w + (uint64_t)(std::max(cfg_.adaptDecaySec, 0.0) * cfg_.sampleRate);
  }
}

// 30 Nov: the catch-up edges. ON when the target is more than one ordinary (floorless) target above the fill: only a raised floor does that, never the callback's own reads
// (one read takes at most the largest callback, and the ordinary target is that plus two quanta), so a steady background ring that the callback drains by a callback and
// the renderer refills does not flap. OFF when the ring is within a quantum of the target, or the floor was lifted.
void LiveEngine::pace(int fill, int target, int64_t quantumNs) {
  const int normal = aheadTargetNoFloor();
  bool want = catching_;
  if (!catching_) want = target > normal && fill + normal <= target;
  else if (fill + kQ > target || target <= normal) want = false;
  if (want == catching_) return;
  catching_ = want; catchingPub_.store(want, std::memory_order_relaxed);
  const int64_t now = monoNs();
  if (want) { catchT0_ = now; catchups_.fetch_add(1, std::memory_order_relaxed); }
  else { const int64_t d = now - catchT0_; catchLastNs_.store(d, std::memory_order_relaxed); if (d > catchMaxNs_.load(std::memory_order_relaxed)) catchMaxNs_.store(d, std::memory_order_relaxed); }
  if (hooks_.pace) hooks_.pace(hooks_.user, want, quantumNs);
}

bool LiveEngine::aheadFull() const { return !cfg_.renderAhead || !ring_.ready() || ring_.fill() + kQ > aheadTarget(); }

void LiveEngine::setAheadFloor(int quanta) {
  floor_.store(quanta <= 0 ? 0 : std::min(std::max(quanta, kAheadMin), kFloorMax), std::memory_order_relaxed);
  if (cfg_.renderAhead && run_.load()) { wakeWord_.fetch_add(1); futexWake(&wakeWord_); }
}

int LiveEngine::setAhead(int quanta) {
  const int q = std::min(std::max(quanta, kAheadMin), kAheadMax);
  depth_.store(q, std::memory_order_relaxed);
  if (cfg_.renderAhead && run_.load()) { wakeWord_.fetch_add(1); futexWake(&wakeWord_); }   // a deeper target is filled now, not at the next callback
  return q;
}

int64_t LiveEngine::wallOfFrame(int64_t f) const {
  int64_t fr = 0, ns = 0;
  for (int i = 0; i < 4; i++) {   // the callback writes the pair in well under a microsecond: a fourth torn read in a row is taken as it is (the value is an estimate for the CLOCK record)
    const uint32_t s1 = cbSeq_.load();
    fr = cbFrame_.load(); ns = cbNs_.load();
    if (!(s1 & 1u) && cbSeq_.load() == s1) break;
  }
  if (ns <= 0) return 0;
  return ns + (int64_t)((double)(f - fr) * 1e9 / cfg_.sampleRate);
}

void LiveEngine::parkRenderer() {
  if (!cfg_.renderAhead || !run_.load() || !renderer_.joinable()) return;
  std::unique_lock<std::mutex> lk(pm_);
  parkWant_.store(true);
  wakeWord_.fetch_add(1); futexWake(&wakeWord_);
  pcv_.wait(lk, [&] { return parked_ || !run_.load(); });
}

void LiveEngine::unparkRenderer() {
  { std::lock_guard<std::mutex> g(pm_); parkWant_.store(false); }
  pcv_.notify_all();
}

int LiveEngine::discardRing() {
  if (!cfg_.renderAhead || !ring_.ready()) return 0;
  cbMaxSeen_.store(0, std::memory_order_relaxed); fillMin_.store(-1, std::memory_order_relaxed);
  adReset_.store(true, std::memory_order_relaxed);   // a new stream: the learned depth and its hold are forgotten. A flag, not the fields: the renderer owns them and this may run while it is not parked
  return ring_.discard();
}

AheadStats LiveEngine::aheadStats(bool resetWindow) {
  AheadStats a;
  std::shared_lock<std::shared_mutex> rd(lifeM_);   // a status reader may still hold the engine while destroy() frees the ring (its size is a plain field): as statsJson
  a.on = cfg_.renderAhead && L_ != nullptr;
  if (!a.on) return a;
  a.parked = parkedPub_.load(std::memory_order_relaxed);
  a.depth = depth_.load(std::memory_order_relaxed); a.target = aheadTarget(); a.fill = fillLast_.load(std::memory_order_relaxed); a.cbMax = cbMaxSeen_.load(std::memory_order_relaxed);
  a.fillMin = resetWindow ? fillMin_.exchange(-1, std::memory_order_relaxed) : fillMin_.load(std::memory_order_relaxed);
  a.shortReads = shortReads_.load(std::memory_order_relaxed); a.shortFrames = shortFrames_.load(std::memory_order_relaxed); a.quanta = rQuanta_.load(std::memory_order_relaxed);
  a.loadPeak = rLoadPeak_.load(std::memory_order_relaxed); a.loadAvg = rLoadAvg_.load(std::memory_order_relaxed);
  a.worstNs = resetWindow ? rWorstNs_.exchange(0, std::memory_order_relaxed) : rWorstNs_.load(std::memory_order_relaxed);
  a.wakeNs = resetWindow ? rWakeNs_.exchange(0, std::memory_order_relaxed) : rWakeNs_.load(std::memory_order_relaxed);
  a.floor = floor_.load(std::memory_order_relaxed);
  a.wakeMaxNs = rWakeMaxNs_.load(std::memory_order_relaxed); a.fillMinEver = fillMinEver_.load(std::memory_order_relaxed);
  a.adaptOn = adaptOn_.load(std::memory_order_relaxed); a.adaptArmed = adArmedPub_.load(std::memory_order_relaxed); a.adaptEpisode = adEpisodePub_.load(std::memory_order_relaxed); a.adapt = adapt_.load(std::memory_order_relaxed); a.adaptCap = adaptCap_.load(std::memory_order_relaxed);
  a.adaptGrows = adaptGrows_.load(std::memory_order_relaxed); a.adaptPeak = adaptPeak_.load(std::memory_order_relaxed);
  a.hidden = hidden_.load(std::memory_order_relaxed); a.hidShortReads = hidShortReads_.load(std::memory_order_relaxed); a.hidShortFrames = hidShortFrames_.load(std::memory_order_relaxed); a.hidGapMaxNs = hidGapMaxNs_.load(std::memory_order_relaxed);
  a.catchups = catchups_.load(std::memory_order_relaxed); a.catchupMaxNs = catchMaxNs_.load(std::memory_order_relaxed); a.catchupLastNs = catchLastNs_.load(std::memory_order_relaxed); a.catching = catchingPub_.load(std::memory_order_relaxed);
  return a;
}

// THE RENDERER THREAD: the one caller of thunder_live_process with renderAhead. Whole quanta while the ring is under its target, then asleep until a callback has read (or 20 ms).
// It is the core's "audio thread" in every sense but the device's: flush-to-zero, no lock and no allocation inside the quantum. Parking and the hooks are outside it.
void LiveEngine::renderLoop() {
  setFlushToZero();
  const int64_t quantumNs = (int64_t)((double)kQ * 1e9 / cfg_.sampleRate);
  if (hooks_.start) hooks_.start(hooks_.user, quantumNs);
  float* const l = ql_.data(); float* const r = qr_.data();
  int64_t prevStartNs = 0; bool prevUnder = false;   // 1 Dec (the renderer's alone): when the last quantum began, and whether the ring was STILL under its target when it ended (then the next one is due at once: a long gap before it is the system's)
  while (run_.load()) {
    if (parkWant_.load()) {
      prevUnder = false;
      std::unique_lock<std::mutex> lk(pm_);
      if (parkWant_.load() && run_.load()) {
        adArmed_ = false; adEpisode_ = false; adArmedPub_.store(false, std::memory_order_relaxed); adEpisodePub_.store(false, std::memory_order_relaxed);   // (the adaptive depth: reads that come up short while it is parked, and until the ring is full again, are not a late renderer)
        parked_ = true; parkedPub_.store(true); pcv_.notify_all();
        pcv_.wait(lk, [&] { return !parkWant_.load() || !run_.load(); });
        parked_ = false; parkedPub_.store(false);
      }
      continue;
    }
    const uint32_t seen = wakeWord_.load();   // BEFORE the fill is read: a callback that reads after this changes the word, and the wait below returns at once
    adaptTick();   // (may move the target: read it after; it samples the fill and the target itself)
    const int fillNow = ring_.fill(), tgtNow = aheadTarget();
    pace(fillNow, tgtNow, quantumNs);   // (an edge only: a flag test otherwise)
    if (fillNow + kQ <= tgtNow) {
      const int64_t t0 = monoNs();
      if (prevUnder && hidden_.load(std::memory_order_relaxed) && t0 - prevStartNs > hidGapMaxNs_.load(std::memory_order_relaxed)) hidGapMaxNs_.store(t0 - prevStartNs, std::memory_order_relaxed);   // 1 Dec: a gap between two back-to-back quanta (nothing allocated: two relaxed loads)
      prevStartNs = t0;
      { const int64_t ask = askNs_.exchange(0, std::memory_order_relaxed); const int64_t w = ask > 0 ? t0 - ask : 0; if (w > 0 && w < 10000000000LL) { if (w > rWakeNs_.load(std::memory_order_relaxed)) rWakeNs_.store(w, std::memory_order_relaxed); if (w > rWakeMaxNs_.load(std::memory_order_relaxed)) rWakeMaxNs_.store(w, std::memory_order_relaxed); } }   // (a figure for the status line; a host with another clock for its callbacks gets nonsense here, nothing depends on it)
      const int64_t f0 = (int64_t)ring_.written();   // the host's frame count IS the frames rendered: always the previous call's end, never a re-anchor
      const int rc = thunder_live_process(L_, l, r, kQ, f0, wallOfFrame(f0));   // the outputs are written even on an error (zeros)
      (void)rc;
      ring_.push(l, r, kQ);
      procCalls_.fetch_add(1, std::memory_order_release);
      const int64_t work = monoNs() - t0;
      const double now = (double)work / (double)quantumNs;
      loadMeterUpdate(rLoadPeak_, rLoadAvg_, now, (double)quantumNs * 1e-9);   // 5 Dec: peak hold + ~1 s average (a quantum is 128 frames, so the old 0.99 per quantum was ~0.3 s): relaxed atomics and arithmetic
      if (work > rWorstNs_.load(std::memory_order_relaxed)) rWorstNs_.store(work, std::memory_order_relaxed);
      rQuanta_.fetch_add(1, std::memory_order_relaxed);
      prevUnder = ring_.fill() + kQ <= aheadTarget();
      if (hooks_.work) hooks_.work(hooks_.user, work, quantumNs);
      continue;
    }
    prevUnder = false;   // asleep on a full ring is not a stall
    rSleeping_.store(true);
    if (ring_.fill() + kQ > aheadTarget() && !parkWant_.load() && run_.load()) { askNs_.store(0, std::memory_order_relaxed); futexWait(&wakeWord_, seen, kRendererNapNs); }   // (the ring is at its target: nothing is outstanding. A callback that reads now stamps afresh, and has changed the wake word: the wait returns at once)
    rSleeping_.store(false);
  }
  if (catching_) { catching_ = false; catchingPub_.store(false, std::memory_order_relaxed); if (hooks_.pace) hooks_.pace(hooks_.user, false, quantumNs); }   // (a shell that tightened its target puts it back)
  if (hooks_.stop) hooks_.stop(hooks_.user);
}

int LiveEngine::call(std::function<int(thunder_live*)> fn, int timeoutMs) {
  if (!run_.load()) return -1000;
  auto t = std::make_shared<Task>();
  t->fn = std::move(fn);
  t->deadlineNs = monoNs() + (int64_t)timeoutMs * 1000000LL;
  { std::lock_guard<std::mutex> g(qm_);
    if (!run_.load() || controlDead_) return -1000;   // (NAT-006: the control thread died) A5 (verifier): stopThreads may have drained q_ since the check above: a task pushed now would never be run or completed
    q_.push_back(t); }
  qcv_.notify_all();
  std::unique_lock<std::mutex> lk(t->m);
  if (!t->cv.wait_for(lk, std::chrono::milliseconds(timeoutMs + 500), [&] { return t->done; })) { t->abandoned = true; return t->started ? -1001 : -1000; }   // under t->m: the control thread sets `started` under it before fn, so -1000 = dropped, -1001 = may still apply
  return t->rc;
}

void LiveEngine::controlLoop() {
  while (run_.load()) {
    std::shared_ptr<Task> t;
    {
      std::unique_lock<std::mutex> lk(qm_);
      if (q_.empty()) qcv_.wait_for(lk, std::chrono::milliseconds(5));
      if (!q_.empty()) { t = q_.front(); q_.pop_front(); }
    }
    if (!t) { thunder_live_collect(L_); readyTick(); continue; }
    int rc = -1000;
    bool skip; { std::lock_guard<std::mutex> g(t->m); skip = t->abandoned; if (!skip) t->started = true; }
    if (!skip) {
      for (;;) {
        rc = THUNDER_LIVE_E_INTERNAL;   // NAT-006: a task that throws completes with an error (its caller is told at once, not at the timeout); the control thread goes on
        guardedRun("live control task", &fault_, [&] { rc = t->fn(L_); });
        if (rc != THUNDER_LIVE_E_BUSY || !run_.load() || monoNs() > t->deadlineNs) break;
        // E_BUSY: nothing changed, the caller owns the retry, and only a process call empties a ring: wait for the next one (at most 20 ms), collect, retry.
        const int64_t c0 = procCalls_.load(std::memory_order_acquire);   // (F4d step 3: the process call, whoever makes it: the callback, or the renderer thread)
        for (int i = 0; i < 20 && procCalls_.load(std::memory_order_acquire) == c0 && run_.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        thunder_live_collect(L_);
      }
      if (rc == THUNDER_LIVE_E_BUSY && !run_.load()) rc = -1000;   // ANR fix: the engine is being shut down while this task still waited for room: nothing was applied (E_BUSY changes nothing), the caller is told like a dropped task
    }
    { std::lock_guard<std::mutex> g(t->m); t->rc = rc; t->done = true; }
    t->cv.notify_all();
    readyTick();   // n1/live-pad-note-on: a task may have offered a live pool (kit / pad / song / play)
  }
}

// n1/live-pad-note-on. CONTROL thread only (thunder_live_live_ready is a control call). Allocates only when it sends (the event's text).
void LiveEngine::readyTick() {
#if defined(THUNDER_LIVE_CAP2_LIVE_PAD)
  if (!L_) return;
  uint32_t g = 0;
  if (thunder_live_live_ready(L_, nullptr, 0, &g) < 0) return;
  const bool again = readyResend_.exchange(false, std::memory_order_relaxed);
  if (readyHave_ && g == readyGen_ && !again) return;
  if (!readyHave_ && g == 0 && !again) return;   // nothing reported yet and nothing to report: the page's default (no pad ready) stands
  uint64_t m[THUNDER_LIVE_PADS];
  if (thunder_live_live_ready(L_, m, THUNDER_LIVE_PADS, &g) < 0) return;
  std::string js = "{\"t\":\"live.ready\",\"gen\":" + std::to_string(g) + ",\"pads\":[";
  bool first = true;
  for (int p = 0; p < THUNDER_LIVE_PADS; p++) {
    const uint32_t lo = (uint32_t)(m[p] & 0xFFFFFFFFu);   // tracks 0 .. 31 (bit 32, the master column, is never a note.on track)
    if (!lo) continue;
    js += (first ? "[" : ",[") + std::to_string(p) + "," + std::to_string(lo) + "]"; first = false;
  }
  js += "]}";
  readyGen_ = g; readyHave_ = true;
  events_.push(std::move(js), true);
  readySent_.fetch_add(1, std::memory_order_relaxed);
#endif
}

void LiveEngine::pollLoop() {
  alignas(8) unsigned char buf[512];
  int64_t lastHs = 0;
  while (run_.load()) {
    bool any = false;
    for (;;) {
      const int n = thunder_live_poll(L_, buf, (int)sizeof buf);
      if (n <= 0) break;
      any = true;
      int hookState = -1;
      {   // the lock covers the parse only: the state hook (H2: the MIDI transport flag) runs after it, because it waits for the control thread
      std::lock_guard<std::mutex> g(sm_);
      int off = 0;
      while (off + (int)sizeof(thunder_live_ev_head) <= n) {
        thunder_live_ev_head h; std::memcpy(&h, buf + off, sizeof h);
        if (h.bytes < sizeof h || (int64_t)off + (int64_t)h.bytes > (int64_t)n) break;   // 64-bit: a huge `bytes` cannot wrap the sum
        st_.records++;
        if (st_.lastSeq && h.seq != st_.lastSeq + 1) st_.gaps++;
        st_.lastSeq = h.seq;
        const unsigned char* p = buf + off;
        { std::string js; if (eventToJson(p, h.bytes, &js)) {
          // 3 Dec: a clock record also says the shell's own clock NOW (CLOCK_MONOTONIC ns). Its wall_ns is when the frame will be READ from the render-ahead ring (ahead of now by the ring's depth), so a page that
          // derives its clock offset as (arrival - wallNs) lands that much early; (arrival - nowNs) only ever adds the delivery delay, which its lower envelope removes.
          if (h.type == THUNDER_LIVE_EV_CLOCK && !js.empty() && js.back() == '}') { js.pop_back(); js += ",\"nowNs\":" + std::to_string((long long)monoNs()) + "}"; }
          events_.push(std::move(js), recordIsCritical(p, h.bytes)); } }
        switch (h.type) {
          case THUNDER_LIVE_EV_CLOCK: { thunder_live_ev_clock c; if (h.bytes < sizeof c) break; std::memcpy(&c, p, sizeof c); st_.clockF = c.h.f; st_.voices = c.voices; st_.under = c.under; st_.outLat = c.out_lat; break; }
          case THUNDER_LIVE_EV_POS: { thunder_live_ev_pos q; if (h.bytes < sizeof q) break; std::memcpy(&q, p, sizeof q); st_.row = q.row; st_.step = q.step; st_.bpm = q.bpm10 / 10.0; break; }
          case THUNDER_LIVE_EV_STATE: { thunder_live_ev_state s; if (h.bytes < sizeof s) break; std::memcpy(&s, p, sizeof s); st_.state = stateOfRecord(s.state); hookState = st_.state; break; }   // the hook, like everything above the poller, speaks THUNDER_LIVE_STATE_* (F3)
          case THUNDER_LIVE_EV_HELD: st_.state = THUNDER_LIVE_STATE_HELD; hookState = st_.state; break;
          case THUNDER_LIVE_EV_SONG: { thunder_live_ev_song s; if (h.bytes < sizeof s) break; std::memcpy(&s, p, sizeof s); st_.songRev = s.rev; break; }
          case THUNDER_LIVE_EV_PADS: { thunder_live_ev_pads s; if (h.bytes < sizeof s) break; std::memcpy(&s, p, sizeof s); st_.padsId = s.id; break; }
          case THUNDER_LIVE_EV_METERS: { thunder_live_ev_meters m; if (h.bytes < sizeof m) break; std::memcpy(&m, p, sizeof m); st_.masterPk[0] = m.a[66]; st_.masterPk[1] = m.a[68]; break; }
          case THUNDER_LIVE_EV_ERROR: {
            thunder_live_ev_error e; if (h.bytes < sizeof e) break; std::memcpy(&e, p, sizeof e);
            st_.errors++; if (e.fatal) st_.fatal++;
            char b[96]; std::snprintf(b, sizeof b, "where %d code %d fatal %d value %d", e.where, e.code, e.fatal, e.value); st_.lastError = b; break; }
          case THUNDER_LIVE_EV_LATE: { thunder_live_ev_late l; if (h.bytes < sizeof l) break; std::memcpy(&l, p, sizeof l); st_.notesLate = l.notes_late; st_.runnerSkips = l.runner_skips; break; }
          default: break;   // ROWS, HELD: a reader skips what it does not use, by `bytes`
        }
        off += h.bytes;
      }
      }
      if (hookState >= 0 && stateHook_) stateHook_(hookState);
    }
    // ML (docs/port/MASTER-LEARN-NATIVE.md): the pump windows' reports, as fx.tel events. Only a watched slot has any (fx.telOn); otherwise this is four atomic loads. This thread is fx_tel_poll's one consumer.
    if (!telT_.empty()) for (int k = 0; k < 8; k++) {
      thunder_live_fx_tel th; std::memset(&th, 0, sizeof th); th.size = sizeof th;
      if (thunder_live_fx_tel_poll(L_, &th, telT_.data(), (int)telT_.size(), telR_.data(), (int)telR_.size()) != 1) break;
      events_.push(fxTelToJson(&th, telT_.data(), telR_.data()), false); any = true;
    }
    // n1/spectrum-tap (docs/port/SCOPE-TAP.md): the master's window as a scope event, when one is ready (thunder_live_scope_set switched the tap on). Off: one atomic load. At most one a pass: the newest window is all the page draws.
    { thunder_live_scope sc; std::memset(&sc, 0, sizeof sc); sc.size = sizeof sc;
      if (thunder_live_scope_poll(L_, &sc, scopeM_.data(), (int)scopeM_.size()) == 1) { events_.push(scopeToJson(&sc, scopeM_.data()), false); any = true; } }
    // n1/track-analysers (docs/port/SCOPE-TAP.md 'Per-track taps'): the watched tracks' windows as scope events with `tr`. Nothing watched: a few atomic loads. At most one window per slot a pass (4 slots).
    for (int k = 0; k < THUNDER_LIVE_TSCOPE_SLOTS; k++) { thunder_live_tscope ts; std::memset(&ts, 0, sizeof ts); ts.size = sizeof ts;
      if (thunder_live_track_scope_poll(L_, &ts, tscopeM_.data(), (int)tscopeM_.size()) != 1) break; events_.push(trackScopeToJson(&ts, tscopeM_.data()), false); any = true; }
    // n1/chains-readouts (docs/port/CHAINS-TELEMETRY.md): the chains screen's live read-outs, as chains.tel events: only while chains.tel watches (otherwise this is a few atomic loads). This thread is chains_tel_poll's one consumer.
    if (chTelF_) for (int k = 0; k < 4; k++) {
      chTelF_->size = (uint32_t)sizeof *chTelF_;
      if (thunder_live_chains_tel_poll(L_, chTelF_.get()) != 1) break;
      events_.push(chainsTelToJson(chTelF_.get()), false); any = true;
    }
    // ML-3d: what pump MASTER learned (read by the control side while stopped), as fx.state events: critical (rare, and the song keeps it)
    for (int k = 0; k < 4; k++) {
      thunder_live_fx_state sh; std::memset(&sh, 0, sizeof sh); sh.size = sizeof sh;
      int rc = thunder_live_fx_state_poll(L_, &sh, stateTxt_.data(), (int)stateTxt_.size());
      if (rc == THUNDER_LIVE_E_LIMIT && sh.len > 0 && sh.len < (1 << 22)) { stateTxt_.resize((size_t)sh.len + 1); rc = thunder_live_fx_state_poll(L_, &sh, stateTxt_.data(), (int)stateTxt_.size()); }
      if (rc != 1) break;
      events_.push(fxStateToJson(&sh, stateTxt_.data()), true); any = true;
    }
    // C4 (live.h 6c): Resample takes (copied by the control side's collect), as chains.resample.chunk events and a closing chains.resample (live_events.h). Critical: a take is rare and the page loads it into a pad.
    // At most 2 a pass (a take is up to 12 MiB of floats at 48 kHz). The scratch grows to the take's length here, on the poller thread (never an audio thread); a take is at most 32 s, so 2^25 frames bounds it at 384 kHz.
    for (int k = 0; k < 2; k++) {
      thunder_live_resample rh; std::memset(&rh, 0, sizeof rh); rh.size = sizeof rh;
      int rc = thunder_live_resample_poll(L_, &rh, rsL_.data(), rsR_.data(), (int)rsL_.size());
      if (rc == THUNDER_LIVE_E_LIMIT && rh.frames > 0 && rh.frames <= (1 << 25)) { rsL_.resize((size_t)rh.frames); rsR_.resize((size_t)rh.frames); rc = thunder_live_resample_poll(L_, &rh, rsL_.data(), rsR_.data(), (int)rsL_.size()); }
      if (rc != 1) break;
      std::vector<std::string> evs; resampleToJson(&rh, rsL_.data(), rsR_.data(), ++rsRid_, &evs);
      for (std::string& e : evs) events_.push(std::move(e), true);
      any = true;
    }
    const int64_t now = monoNs();
    if (now - lastHs > 100000000LL) { lastHs = now; if (tickHook_) tickHook_(); thunder_live_host_stats(L_, outLat_.load(std::memory_order_relaxed), under_.load(std::memory_order_relaxed)); }
    if (!any) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}

std::string LiveEngine::statusJson() {
  std::lock_guard<std::mutex> g(sm_);
  char b[512];
  std::snprintf(b, sizeof b,
    "{\"state\":%d,\"row\":%d,\"step\":%d,\"bpm\":%.1f,\"clockF\":%lld,\"voices\":%d,\"under\":%u,\"outLat\":%d,\"songRev\":%lld,\"padsId\":%lld,\"records\":%llu,\"gaps\":%llu,"
    "\"pkL\":%.4f,\"pkR\":%.4f,\"errors\":%d,\"fatal\":%d,\"lastError\":\"%s\",\"notesLate\":%u,\"runnerSkips\":%u}",
    st_.state, st_.row, st_.step, st_.bpm, (long long)st_.clockF, st_.voices, st_.under, st_.outLat, (long long)st_.songRev, (long long)st_.padsId,
    (unsigned long long)st_.records, (unsigned long long)st_.gaps, (double)outPk_[0].load(std::memory_order_relaxed), (double)outPk_[1].load(std::memory_order_relaxed), st_.errors, st_.fatal, st_.lastError.c_str(), st_.notesLate, st_.runnerSkips);
  return b;
}

bool LiveEngine::clockIn(uint64_t token, const uint8_t* bytes, int n, int64_t ns) {
  std::shared_lock<std::shared_mutex> rd(lifeM_);   // destroy() cannot free the host while this runs
  if (!L_) return false;
  const int64_t hf = cbNs_.load(std::memory_order_relaxed) > 0 ? hostFrameAt(ns) : -1;   // -1: no callback yet, so no place on the host's frame count
  return thunder_live_clock_in(L_, token, bytes, n, ns, hf) == THUNDER_LIVE_OK;
}

int64_t LiveEngine::engineOffset() {
  std::shared_lock<std::shared_mutex> rd(lifeM_);
  int64_t o = 0;
  if (L_) thunder_live_engine_offset(L_, &o);
  return o;
}

uint64_t LiveEngine::padRoom() {
  std::shared_lock<std::shared_mutex> rd(lifeM_);
  thunder_live_stats s; std::memset(&s, 0, sizeof s); s.size = (uint32_t)sizeof s;
  if (!L_ || thunder_live_stats_get(L_, &s) != 0) return 0;
  return cfg_.padBytes > s.pad_bytes_held ? cfg_.padBytes - s.pad_bytes_held : 0;
}

std::string LiveEngine::statsJson() {
  std::shared_lock<std::shared_mutex> rd(lifeM_);   // destroy() cannot free the host while this runs
  if (!L_) return "{}";
  thunder_live_stats s; std::memset(&s, 0, sizeof s); s.size = (uint32_t)sizeof s;
  if (thunder_live_stats_get(L_, &s) != 0) return "{}";
  char b[768];
  std::snprintf(b, sizeof b,
    "{\"state\":%d,\"frames\":%lld,\"quanta\":%llu,\"calls\":%llu,\"steps\":%llu,\"seqDropped\":%llu,\"runnerSkips\":%llu,\"padBytes\":%llu,\"padBudget\":%llu,\"latencyFrames\":%d,\"voices\":%d,\"peakVoices\":%d,"
    "\"notesPlayed\":%d,\"notesLive\":%d,\"notesLate\":%d,\"notesNoPad\":%d,\"notesVarMissing\":%d,\"cmdBusy\":%u,\"cmdLate\":%u,\"evtDropped\":%u,\"fxRemakes\":%u,\"fxAdopts\":%u,\"fxSpareDropped\":%u}",
    s.state, (long long)s.frames, (unsigned long long)s.quanta, (unsigned long long)s.calls, (unsigned long long)s.steps, (unsigned long long)s.seq_dropped, (unsigned long long)s.runner_skips,
    (unsigned long long)s.pad_bytes_held, (unsigned long long)s.pad_budget, s.latency_frames, s.voices, s.peak_voices, s.notes_played, s.notes_live, s.notes_late, s.notes_no_pad, s.notes_var_missing, s.cmd_busy, s.cmd_late, s.evt_dropped, s.fx_remakes, s.fx_spare_adopts, s.fx_spare_dropped);   // PS: pump instances made in the audio thread / wakes that took a spare / requests the ring refused
  std::string out = b;
  if (!out.empty() && out.back() == '}') {   // n1/live-pad-masks: the live-engine nodes' bytes (they scale with the pads' track masks) and the live notes no node took (a track outside a mask)
    char m[160]; std::snprintf(m, sizeof m, ",\"liveBytes\":%llu,\"liveUnplayed\":%d,\"maskWidens\":%u,\"maskRefused\":%u}", (unsigned long long)s.live_bytes, s.notes_live - s.notes_live_played,
                                masks_.widens.load(std::memory_order_relaxed), masks_.refused.load(std::memory_order_relaxed));
    out.pop_back(); out += m;
  }
#ifdef THUNDER_LIVE_F_CHAINS
  if (chainsOn_ && !out.empty() && out.back() == '}') {   // the chains host's counters (C2): nodes > 0 means a song's chain is running
    char x[220];
    std::snprintf(x, sizeof x, ",\"chainsNodes\":%u,\"chainsPlans\":%u,\"chainsRefused\":%u,\"chainsOver\":%u,\"chainsFailed\":%llu,\"chainsBlocks\":%llu}",
      s.chains_nodes, s.chains_plans, s.chains_refused, s.chains_over_budget, (unsigned long long)s.chains_failed_blocks, (unsigned long long)s.chains_blocks);
    out.pop_back(); out += x;
  }
#endif
  return out;
}

}  // namespace tpa
