// DRY LIVE (N3): the live engines (bass, vox, acid, mach, the pump synths' live twins, …waves live) on the dry path: a hand-played note with NO TRACK (dry_bus.h) of a pad the caller made live here
// (live.h thunder_live_dry_pad_live) plays the pad's ENGINE instead of its render. docs/port/NOTE-ON-BRIDGE.md "Live engines on the dry path" has the contract and why it is built this way.
//
// WHERE A NODE LIVES. kDryLiveSlots slots, each ONE LivePool that holds ONE pad on ONE track (its track 0): the song's own node code, so a pad sounds here as in a song. Not in the song's pool: that pool is rebuilt whole
// when a pad joins it (every node of every pad, and a replaced pool that sounds keeps the next one waiting), follows the song's track masks and budget, and is part of what "the song is bit for bit what it is without the dry
// bus" promises. WHO MAKES AND FREES IT. The control side (LiveHost::dryPadLive), whole, before the audio side hears of it; the audio side takes it out of a message (a pointer), and hands the pool it replaces back when that
// one is silent (a TAIL until then); collect() frees it. What it COSTS: one track's nodes and one instance: bass 60 KB, acid / mach 40 KB, vox 240 KB, a pump synth 0.2 MB (ZIP, BREAK, COIL, KIT 3 to 6 MB), a …waves
// patch one runner, and about 0.2 MB for the pool; CPU only while it sounds (a sleeping node is skipped).
//
// VOICES. The caller's voice names (0 .. 31) stay; map_ says which pool and column a voice's last live note went to. With POLY a note takes one of the pad's four lanes (vox, pump, waves: the song's polyVox / polyPs); without it, and
// on the mono engines always, it takes the pad's engine over, its other voices let go (the song's mono rule, inside this pad only: another pad's voices are the caller's to end). off: the
// gate goes low and the engine's own release sounds, as in a song. cut: that too, and when no gate of the pad is open any more its sound fades out in 20 ms (a cut for this quantum; one booked further ahead only lets go), until its next note (a note in the same quantum: nothing is heard of it).
// A pad that still makes sound then (a …waves patch with no gate), or 20 s after its last release, is SPENT, as one whose engine latched a failure: the control side makes it a fresh pool (LiveHost::dryRenew), the old one goes.
//
// REAL TIME. Everything here but the constructor is the audio thread's: no allocation, no lock.
#ifndef THUNDER_LIVE_DRY_LIVE_H
#define THUNDER_LIVE_DRY_LIVE_H
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/live_pool.h"
#include "rt/spsc.h"

namespace thunder {

constexpr int kDryLiveSlots = 4;      // pads live at once (THUNDER_LIVE_DRY_LIVE_PADS); a fifth takes the place of the one asked for longest ago
constexpr int kDryTails = 8;          // replaced pools that still sound; from the fifth on the oldest is faded out (20 ms)
constexpr int kDryTailsSoft = 4;
constexpr int kDryLiveMsgs = 64;      // the message rings. The control side has at most half of that out, so neither can be full and a quantum takes all there is (a note never overtakes the pad it was sent after)
constexpr double kDryFade = 0.02;
constexpr double kDryMute = 1;        // seconds a pad that was cut may go on sounding unheard (a release) before it gets a fresh pool
constexpr double kDrySpent = 20;      // seconds a pad may sound on with every voice let go and past its 4 s (LivePool C4)

struct DryLiveMsg {
  enum Op { Set, Params, Waves, Clear };
  int op = Set, slot = 0, pad = -1; double bpm = 120;
  std::unique_ptr<LivePool> pool;     // Set: the new pool
  LivePadConfig cfg;                  // Params
  std::vector<WavesParamOp> wops; uint64_t whash = 0;   // Waves: parameter edits of the waves screen
};

class DryLive {
 public:
  static constexpr int kVoices = 32;
  explicit DryLive(double sr) : sr_(sr) {}
  ~DryLive() {   // (no audio thread any more)
    DryLiveMsg* m; while (in_.pop(m)) delete m; while (back_.pop(m)) delete m;
    LivePool* p; while (pools_.pop(p)) delete p;
    for (Slot& s : slots_) delete s.pool;
    for (int i = 0; i < nTails_; i++) delete tails_[i].pool;
  }
  DryLive(const DryLive&) = delete; DryLive& operator=(const DryLive&) = delete;

  // CONTROL: the message rings (LiveHost counts what is out: never more than kDryLiveMsgs of either).
  void send(DryLiveMsg* m) { in_.push(m); }
  bool takeBack(DryLiveMsg*& m) { return back_.pop(m); }
  bool takePool(LivePool*& p) { return pools_.pop(p); }
  bool spent(int slot) const { return (fail_.load(std::memory_order_relaxed) >> slot & 1u) != 0; }   // its pool failed, or is to be replaced (above)

  // AUDIO, at the top of a quantum, before its dry notes. seqBpm: the running sequencer's tempo, 0 when none runs (then the tempo each pad came with).
  void begin(double t0, double seqBpm) {
    now_ = t0; seqBpm_ = seqBpm;
    for (Slot& s : slots_) if (s.pool) s.pool->setTime(t0);
    for (int i = 0; i < nTails_; i++) tails_[i].pool->setTime(t0);
    for (int i = 0; i < nTails_;) if ((tails_[i].to == 0 && tails_[i].g == 0) || ((tails_[i].pool->tailFading() || tails_[i].pool->active() == 0) && tails_[i].pool->tailEnded())) dropTail(i); else i++;   // (LivePool's own rule for a replaced pool; one faded out while it is held ends with its fade)
    DryLiveMsg* m; while (in_.pop(m)) { take(*m); back_.push(m); }
    for (Slot& s : slots_) if (s.pool && !s.pool->asleep()) { const double b = bpmOf(s); if (b != s.last) { s.pool->tempo(t0, b); s.last = b; } }
    uint32_t f = 0;
    for (int i = 0; i < kDryLiveSlots; i++) {
      Slot& s = slots_[i]; if (!s.pool) continue;
      const bool mute = s.to == 0 && s.g == 0;
      if (s.pool->asleep()) { s.over = -1; if (mute) s.g = s.to = 1; }   // silent: ready for its next note
      else if (!mute && s.pool->active() > 0) s.over = -1;
      else if (s.over < 0) s.over = t0; else if (!mute && t0 - s.over > kDrySpent) { s.to = 0; s.over = t0; }
      if ((mute && s.over >= 0 && t0 - s.over > kDryMute) || s.pool->failedNodes()) f |= 1u << i;
    }
    if (f != failA_) { failA_ = f; fail_.store(f, std::memory_order_relaxed); }
  }
  bool has(int pad) const { return find(pad) != nullptr; }
  bool holds(int voice) const { return map_[voice].pool != nullptr; }

  // 1: it plays; 0: refused; -1: a tie that found nothing to move. e: as DryBus::note's; its gain is the level (the engines' velocity is full, as a song note without a VOL column).
  int note(SeqEvent e, int pad, bool poly, bool tie, double glide) {
    const int v = e.track; Voice& V = map_[v]; Slot* s = find(pad);
    if (tie && s && V.pool && V.pool != s->pool && !V.poly) { e.gain = V.gain; e.pan = V.pan; tie = false; }   // (its note sounds on an engine that was replaced: a new note on this one)
    if (tie) {
      double r = 0; if (!s || V.pool != s->pool || V.poly || !s->pool->heldRate(V.col, e.t, &r)) return -1;
      e.gain = V.gain; e.pan = V.pan; e.has |= SH_SLIDE; e.slideFrom = r; e.slideDur = glide > 0 ? glide : 1e-4;   // the song's slide: the gate stays high, the pitch moves
    } else if (!s) return 0;
    LivePool* p = s->pool; const LiveKind k = s->kind;
    const bool lanes = poly && (k == LiveKind::Vox || k == LiveKind::Psyn || k == LiveKind::Waves);
    if (V.pool && V.pool != p) let(v, e.t);
    const int col = V.pool == p ? V.col : freeCol(p);
    e.track = 0; e.pad = pad; e.poly = lanes; e.col = col; e.vel = 1; e.vc = -1;
    const double b = bpmOf(*s);
    if (!p->note(e, pad, b, nullptr)) return 0;
    s->last = b; s->to = 1; s->over = -1;
    if (!lanes) for (Voice& o : map_) if (o.pool == p && &o != &V) o.pool = nullptr;   // (the note took the engine over: they have let go)
    V.pool = p; V.col = col; V.poly = lanes; V.gain = e.gain; V.pan = e.pan; V.age = ++age_;
    return 1;
  }
  // Voice v's live note lets go at t (a note booked for later on it is taken back). Nothing live on it: nothing. The voice is free from this call on: an off booked for later cannot be brought forward.
  void let(int v, double t, bool cut = false) {
    Voice& V = map_[v]; if (!V.pool) return; LivePool* const p = V.pool;
    SeqEvent e; e.type = SEV_OFF; e.t = t; e.track = 0; e.has = SH_COLS; e.cols = (uint8_t)(1u << V.col);
    p->off(e); V.pool = nullptr;
    if (cut && t < now_ + 2.0 * LivePool::kQuantum / sr_ && !p->gateOpen(std::max(t, now_))) { for (Slot& s : slots_) if (s.pool == p) s.to = 0; for (int i = 0; i < nTails_; i++) if (tails_[i].pool == p) tails_[i].to = 0; }
  }

  bool awake() const { for (const Slot& s : slots_) if (s.pool && !s.pool->asleep()) return true; return nTails_ > 0; }
  int active() const { int n = 0; for (const Slot& s : slots_) if (s.pool) n += s.pool->active(); for (int i = 0; i < nTails_; i++) n += tails_[i].pool->active(); return n; }
  // AUDIO, once EVERY quantum (the nodes' clocks run on; asleep it adds nothing and costs a few tests): adds into L / R.
  void render(float* L, float* R, int frames, int64_t frame0) {
    for (Slot& s : slots_) if (s.pool) one(*s.pool, s.g, s.to, L, R, frames, frame0);
    for (int i = 0; i < nTails_; i++) one(*tails_[i].pool, tails_[i].g, tails_[i].to, L, R, frames, frame0);
  }
  int tails() const { return nTails_; }   // tests
  const LivePool* poolOf(int pad) const { for (const Slot& s : slots_) if (s.pool && s.pad == pad) return s.pool; return nullptr; }   // tests

 private:
  struct Slot { LivePool* pool = nullptr; int pad = -1; LiveKind kind = LiveKind::None; double bpm = 120, last = 0; float g = 1, to = 1; double over = -1; };   // g -> to: the cut's fade; over: since when every voice is let go and past its time, and it still sounds
  struct Tail { LivePool* pool = nullptr; float g = 1, to = 1; };
  struct Voice { LivePool* pool = nullptr; int col = 0; bool poly = false; double gain = 1, pan = 128; uint64_t age = 0; };
  double bpmOf(const Slot& s) const { return seqBpm_ > 0 ? seqBpm_ : s.bpm; }
  void one(LivePool& p, float& g, float to, float* L, float* R, int frames, int64_t frame0) {
    float* l[kVoiceTracks] = {L}; float* r[kVoiceTracks] = {R};
    if (g == 1 && to == 1) { p.render(l, r, frames, frame0); return; }
    float a[LivePool::kQuantum] = {}, b[LivePool::kQuantum] = {}; l[0] = a; r[0] = b; p.render(l, r, frames, frame0);   // (frames <= kQuantum, or the pool renders nothing)
    const float up = (float)(1 / (0.001 * sr_)), down = (float)(1 / (kDryFade * sr_));   // (up: a note on a pad that was cut a moment ago and still rings)
    for (int i = 0; i < frames && i < LivePool::kQuantum; i++) { g = to > g ? std::min(to, g + up) : std::max(to, g - down); L[i] += a[i] * g; R[i] += b[i] * g; }
  }
  Slot* find(int pad) { for (Slot& s : slots_) if (s.pool && s.pad == pad) return &s; return nullptr; }
  const Slot* find(int pad) const { return const_cast<DryLive*>(this)->find(pad); }
  int freeCol(const LivePool* p) {   // a column of the pool no voice holds; none: the one held longest, taken from its voice
    uint32_t used = 0; Voice* old = nullptr;
    for (Voice& o : map_) if (o.pool == p) { used |= 1u << o.col; if (!old || o.age < old->age) old = &o; }
    for (int c = 0; c < 8; c++) if (!(used >> c & 1u)) return c;
    const int c = old->col; for (Voice& o : map_) if (o.pool == p && o.col == c) o.pool = nullptr;
    return c;
  }
  void give(LivePool* p) { for (Voice& o : map_) if (o.pool == p) o.pool = nullptr; pools_.push(p); }
  void dropTail(int i) { give(tails_[i].pool); for (int k = i; k + 1 < nTails_; k++) tails_[k] = tails_[k + 1]; tails_[--nTails_] = Tail(); }
  void retire(Slot& s) {   // the slot's pool leaves it
    LivePool* p = s.pool; const float g = s.g, to = s.to; s.pool = nullptr; s.g = s.to = 1; s.over = -1;
    if (p->asleep() || (g == 0 && to == 0)) { give(p); return; }
    if (nTails_ == kDryTails) dropTail(0);   // (four more replaced within its 20 ms fade: it stops here)
    if (nTails_ >= kDryTailsSoft) tails_[nTails_ - kDryTailsSoft].pool->tailFadeStart(kDryFade);
    tails_[nTails_].pool = p; tails_[nTails_].g = g; tails_[nTails_++].to = to;
  }
  void take(DryLiveMsg& m) {
    Slot& s = slots_[m.slot];
    switch (m.op) {
      case DryLiveMsg::Set: { if (s.pool) retire(s); s.pool = m.pool.release(); s.pool->setTime(now_); s.pad = m.pad; s.kind = s.pool->kindOf(m.pad); s.bpm = m.bpm; s.last = 0; break; }
      case DryLiveMsg::Params: if (s.pool && s.pad == m.pad) { s.pool->setParams(m.pad, m.cfg); s.bpm = m.bpm; } break;
      case DryLiveMsg::Waves: if (s.pool && s.pad == m.pad) s.pool->wavesParams(m.pad, m.wops.data(), m.wops.size(), m.whash); break;
      case DryLiveMsg::Clear: if (s.pool) { s.pad = -1; s.pool->releaseHeld(now_); retire(s); } break;
    }
  }
  double sr_, now_ = 0, seqBpm_ = 0; uint64_t age_ = 0;
  Slot slots_[kDryLiveSlots]; Tail tails_[kDryTails]; int nTails_ = 0;
  Voice map_[kVoices];
  uint32_t failA_ = 0; std::atomic<uint32_t> fail_{0};   // slots whose pool is spent
  Spsc<DryLiveMsg*, kDryLiveMsgs> in_, back_; Spsc<LivePool*, kDryLiveMsgs> pools_;
};

}  // namespace thunder
#endif
