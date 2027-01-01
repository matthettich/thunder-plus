// See live_pool.h. The JS: core/core-processor.js liveNote / liveStart / kill (the mono branch), the page's StereoPanner / GainNode after the node (__tcPost).
#include "engine/live_pool.h"
#include "voice/voice.h"
#include "waves/waves.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace thunder {

namespace {
constexpr double kPi = 3.14159265358979323846;

template <class SH>
class LiveEngT final : public LiveEng {
 public:
  explicit LiveEngT(double sr) : sh_(sr) {}
  SH& shell() { return sh_; }
  void process(float* L, float* R, uint32_t n, const LiveEvent* ev, uint32_t nev) override { sh_.process(L, R, n, ev, nev); }
  void seek(uint64_t c) override { sh_.seek(c); }
  uint64_t clock() const override { return sh_.clock(); }
  uint32_t latency() const override { return SH::latency(); }
  bool failed() const override { return sh_.failed(); }
  void setRateFeed(const Auto* a, double sr, const double* before1) override { sh_.setRateFeed(a, sr, before1); }
  void setEngFeed(const EngFeed* f) override { sh_.setEngFeed(f); }
  size_t bytes() const override { return sizeof(*this); }
  uint32_t shellDropped() const override { return sh_.dropped(); }
  uint32_t shellForced() const override { return sh_.forced(); }
  bool idle() const override { return sh_.idle(); }
  void fastForward(uint64_t H) override { sh_.fastForward(H); }
  void setParams(const LivePadConfig& c) override {
    if constexpr (std::is_same<SH, LiveBass>::value) sh_.core().set(c.bass);
    else if constexpr (std::is_same<SH, LiveVox>::value) sh_.core().setFields(c.vox);
    else if constexpr (std::is_same<SH, LiveAcid>::value) sh_.core().set(c.acid);
    else sh_.core().set(c.mach);
  }
 private:
  SH sh_;
};
}  // namespace


// ---- STEP C: a …pump synth's live twin (pump/synth/pump-synth-worklet.js, PsynProc, line for line where it is not the AudioParam plumbing) ----------------------------------------------------------
// The worklet reads its lanes' AudioParams per sample; here the four lanes' note events (NoteOn: v = the velocity, leg; NoteOff; End) come at their sample (LiveEvent::lane), each lane's rate is its Node's rate lane
// (read at the sample, as the a-rate `r` param), the bpm and the twelve engine targets are k-rate (read once a quantum, at its start, as the worklet's P.bpm[0] / modRead). latency() is 0: an event is MIDI at its
// own frame of pump's next block (pump's queue is sample-accurate), no look-ahead needed. Audio thread: no allocation, no lock, no pump global but the warm caches' finished sources (PsynLiveInst).
// WHERE IT DIFFERS from the worklet (docs/port/PUMP-SYNTHS-LIVE-NOTES.md): (1) a non-finite output block: the worklet frees the instance and makes a new one (an allocation on the audio thread); here the block is
// zeroed and the node FAILS (silent; LiveHost's next padLive rebuilds fresh nodes, as for the other live kinds); (2) a k-rate bpm change booked inside a quantum is taken at the next quantum's start (the worklet
// reads its k-rate value at the quantum's start: the same); (3) the File sources of ZIP / PRISM / BREAK are not here (the page leaves them out too); FREEZE's File is copied into the instance at make.
namespace {
constexpr int kPsLanes = kVoicePoly;
// TMAP (the worklet's engine-target table): per type, for cut res env atk dec sus rel: the plugin's symbol, min, max, units a second (0: 1000, ms)
struct PsTgt { const char* sym; double lo, hi, u; };
struct PsTmap { int type; PsTgt t[7]; };
const PsTmap kPsTmap[] = {
  {0, {{"cutoff", 20, 20000, 0}, {"res", 0, 100, 0}, {"filter_env", -100, 100, 0}, {"a_a", 0.5, 10000, 0}, {"a_d", 1, 10000, 0}, {"a_s", 0, 100, 0}, {"a_r", 1, 15000, 0}}},   // MONO
  {1, {{"cutoff", 20, 20000, 0}, {"res", 0, 100, 0}, {"filter_env", -100, 100, 0}, {"a_a", 0.5, 10000, 0}, {"a_d", 1, 10000, 0}, {"a_s", 0, 100, 0}, {"a_r", 1, 15000, 0}}},   // POLY
  {3, {{"cutoff", 30, 18000, 0}, {"reso", 0, 100, 0}, {"env_cut", -100, 100, 0}, {"attack", 0.5, 5000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 10000, 0}}},   // ORBIT
  {5, {{"cutoff", 30, 20000, 0}, {"res", 0, 100, 0}, {"filter_env", -100, 100, 0}, {"attack", 0.5, 3000, 0}, {"decay", 5, 5000, 0}, {"sustain", 0, 100, 0}, {"release", 2, 5000, 0}}},   // GLOSS
  {2, {{nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {"decay", 0.1, 15, 1}, {nullptr, 0, 0, 0}, {"release", 0.02, 8, 1}}},   // COIL (seconds)
  {6, {{nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {"attack", 1, 8000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 12000, 0}}},   // TRACT
  {11, {{nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {"attack", 1, 8000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 12000, 0}}},   // FREEZE
  {12, {{"cutoff", 20, 16000, 0}, {"res", 0, 100, 0}, {"filter_env", -4, 8, 0}, {"attack", 0.5, 5000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 10000, 0}}},   // WOB
  {13, {{"cutoff", 40, 12000, 0}, {"res", 0, 100, 0}, {"env_mod", 0, 100, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}}},   // ACID: cutoff, resonance, envelope amount; no DEC (its Decay is the filter envelope's), atk / sus / rel do nothing in the live sound
  {15, {{nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {"decay", 0.05, 20, 1}, {nullptr, 0, 0, 0}, {"damp", 0.02, 10, 1}}},   // MODAL (seconds, as COIL): ring time and key-up damping
  {17, {{nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {nullptr, 0, 0, 0}, {"attack", 0.5, 5000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 10000, 0}}},   // PRISM: amp envelope only
  {18, {{"cutoff", 30, 18000, 0}, {"reso", 0, 100, 0}, {"env_cut", -100, 100, 0}, {"attack", 0.5, 5000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 10000, 0}}},   // VECTOR
  {19, {{"cutoff", 20, 20000, 0}, {"reso", 0, 100, 0}, {"env_amt", -100, 100, 0}, {"attack", 1, 8000, 0}, {"decay", 1, 10000, 0}, {"sustain", 0, 100, 0}, {"release", 1, 12000, 0}}},   // ZIP
};
// FIXED (rendered and live: the plugins' own sequencers off) and LIVE_FIXED (pump-synth-engine.js: the widest bend, so a slide is one bend): {type, symbol, value}
struct PsFix { int type; const char* sym; double v; };
const PsFix kPsFix[] = {{9, "seq_mode", 0}, {10, "mode", 0}, {13, "seq_mode", 0}, {20, "seq_mode", 0},
                        {0, "bend_range", 24}, {1, "bend_range", 24}, {2, "bend", 12}, {5, "bend_range", 24}, {13, "bend_range", 24}, {16, "bend", 24}};
// liveSpec's range: COIL 12; a LIVE_FIXED bend_range 24; a kit 24; else 2 (ORBIT, FOLD, TRACT ... and PHASE, whose LIVE_FIXED is `bend`, not `bend_range`: the page's rule, kept)
int psRange(int type, const PsynKind* K) {
  if (type == 2) return 12;
  for (const PsFix& f : kPsFix) if (f.type == type && !std::strcmp(f.sym, "bend_range")) return 24;
  return K && K->kit ? 24 : 2;
}
inline float toF32(double v) { return v >= 3.4028235677973366e38 ? INFINITY : v <= -3.4028235677973366e38 ? -INFINITY : (float)v; }   // a Float32Array store
inline double psClamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
// BUILT-IN SEQUENCERS (web build 788, pump-synth-engine.js LIVE_SEQ / pump-synth-worklet.js): the plugin's seq_mode for FREE (ACID 3, BREAK 2; 0: no built-in sequencer on this twin), the beats per step of
// seq_rate 0..4 (1/32, 1/16T, 1/16, 1/8T, 1/8: SEQ_BEATS), the most catch-up frames played a quantum (CATCH_MAX)
inline int psSeqFree(int type) { return type == 13 ? 3 : type == 20 ? 2 : 0; }
const double kSeqBeats[5] = {0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.5};
constexpr int64_t kCatchMax = 2048;

class PsynEng final : public LiveEng {
 public:
  explicit PsynEng(double sr) : sr_(sr) {
    for (double& x : own_) x = std::nan("");
    for (double& x : fixed_) x = std::nan("");
    for (int i = 0; i < 7; i++) { ix_[i] = -1; ef_[i] = last_[i] = std::nan(""); }
    std::memset(oL_, 0, sizeof oL_); std::memset(oR_, 0, sizeof oR_);
  }
  // Control thread: the node's settings (no instance: the pad's instances are bound at a note, see LivePool::runPsyn) and the type's one-time prime. false: not a type.
  bool make(const LivePadConfig& c, const PsSeqClk* clk) {
    type_ = c.psyn.type; const PsynKind* K = psyn_kind(type_); if (!K) return false;
    np_ = psyn_param_count(type_); if (np_ <= 0) return false;
    clk_ = clk; seqFree_ = psSeqFree(type_);   // BUILT-IN SEQUENCER: seq_mode is held 0 by kPsFix (the instances are made so) and set by values() from the song's transport and the pad's seqon
    if (seqFree_) { seqIx_ = psyn_param_index(type_, "seq_mode"); lenIx_ = psyn_param_index(type_, "seq_length"); rateIx_ = psyn_param_index(type_, "seq_rate"); swingIx_ = psyn_param_index(type_, "swing"); if (seqIx_ < 0) seqFree_ = 0; }
    nb_ = K->kit ? 48 : 60; range_ = psRange(type_, K); trim_ = K->trim;
    for (const PsFix& f : kPsFix) if (f.type == type_) { const int i = psyn_param_index(type_, f.sym); if (i >= 0) fixed_[i] = f.v; }
    for (const PsTmap& m : kPsTmap) if (m.type == type_) { tm_ = &m; for (int k = 0; k < 7; k++) ix_[k] = m.t[k].sym ? psyn_param_index(type_, m.t[k].sym) : -1; }
    if (tm_) { bool any = false; for (int k = 0; k < 7; k++) if (ix_[k] >= 0) any = true; if (!any) tm_ = nullptr; }
    apply(c);
    psyn_live_prime(type_);
    return true;
  }
  // Control thread: one of the pad's instances (PsynLiveInst::make: allocates; PRISM / ZIP / BREAK sources finished, bounded), with this node's values (open(): the fixed values over the pad's; NaN: the default)
  bool makeInst(PsynLiveInst& in, const LivePadConfig& c) const {
    double v[kPsynMaxParams]; for (int i = 0; i < np_; i++) { const double f = fixed_[i]; v[i] = f == f ? f : own_[i]; }
    PsynFile F;   // the File sources: copied and analysed by PsynLiveInst::make (here, on the control thread)
    if (!c.psynFile.empty()) { F.data = c.psynFile.data(); F.len = (double)c.psynFile.size(); F.sr = c.psynFileSr; }
    if (!c.psynFileB.empty()) { F.b.data = c.psynFileB.data(); F.b.len = (double)c.psynFileB.size(); F.b.sr = c.psynFileBSr; }
    return in.make(type_, sr_, v, np_, &F);
  }
  // Audio thread, allocation-free. bind(): the node plays `p` from now (its lanes start empty; the values are committed and the tempo given at the next block; the first bend is always sent). unbind(): given back.
  bool bound() const { return inst_ != nullptr; }
  void bind(PsynLiveInst* p) { inst_ = p; for (Lane& l : ln_) l.note = -1; sent_ = -1; dirty_ = true; modOn_ = false; for (double& x : last_) x = std::nan(""); quiet_ = 1e9; if (p && bpm_ > 0) p->tempo(bpm_); gen_ = 0; catchN_ = 0; modeNow_ = -1; }   // (a sequencer that runs: the instance catches up where the song is, chunk())
  PsynLiveInst* unbind() { PsynLiveInst* p = inst_; inst_ = nullptr; return p; }
  bool armed() const { return seqFree_ && seqon_ >= 0.5; }   // BUILT-IN SEQUENCER: this.p.seqon >= 0.5 on a twin that has one (ACID / BREAK live)
  void process(float* L, float* R, uint32_t n, const LiveEvent* ev, uint32_t nev) override {
    for (uint32_t i = 0; i < nev; i++) if (ev[i].at >= n) dropped_++;
    for (uint32_t base = 0; base < n; base += kQ) { const uint32_t m = n - base < kQ ? n - base : kQ; chunk(L + base, R + base, m, ev, nev, base); }
  }
  void seek(uint64_t c) override { clock_ = c; }
  uint64_t clock() const override { return clock_; }
  uint32_t latency() const override { return 0; }
  bool failed() const override { return failed_; }
  void setRateFeed(const Auto* a, double, const double* before1) override { setLaneRate(0, a, before1); }
  void setLaneRate(int j, const Auto* a, const double* before1) override { if (j >= 0 && j < kPsLanes) { ln_[j].rate = a; ln_[j].first = before1; } }
  void setEngFeed(const EngFeed* f) override { eng_ = f; }
  size_t bytes() const override { return sizeof(*this); }   // (the pad's instances are counted by the pool)
  uint32_t shellDropped() const override { return dropped_; }
  uint32_t shellForced() const override { return 0; }
  bool idle() const override { return failed_ || (!held() && quiet_ > sr_ && !(armed() && inst_)); }   // the worklet's sleep: no note held and a second of silence. A bound instance whose Sequencer is On stays (the web's node, kept: the next PLAY restarts its pattern)
  void fastForward(uint64_t H) override { if (H > clock_) clock_ = H; }       // (asleep, the worklet runs nothing: the instance does not move)
  void setParams(const LivePadConfig& c) override { if (c.kind != LiveKind::Psyn || c.psyn.type != type_) return; apply(c); dirty_ = true; }   // port {set}: applied at the next block (values(), commit)
 private:
  static constexpr uint32_t kQ = 128;   // the worklet's quantum: k-rate values are read once per kQ
  struct Lane { int note = -1; const Auto* rate = nullptr; const double* first = nullptr; };
  void apply(const LivePadConfig& c) {   // this.p: the pad's values, Tune / Level / Drive
    for (int i = 0; i < np_ && i < kPsynMaxParams; i++) own_[i] = c.psyn.v[i];
    seqon_ = std::isfinite(c.psyn.seqon) ? c.psyn.seqon : 0;   // this.p.seqon (build 788)
    tune_ = std::isfinite(c.psyn.tune) ? c.psyn.tune : 0;   // +this.p.tune || 0
    const double lv = std::isfinite(c.psyn.level) ? c.psyn.level : 0, dv = std::isfinite(c.psyn.drive) ? c.psyn.drive : 0;
    tr_ = trim_ * js_pow(10, lv / 20); dr_ = dv > 0.001 ? 1 + dv * dv * 10 : 0; dn_ = dr_ ? 1 / js_tanh(dr_) : 1;
  }
  bool held() const { for (const Lane& l : ln_) if (l.note >= 0) return true; return false; }
  // the worklet's values(): the fixed values over the pad's, then (ACID / BREAK live) seq_mode = `mode` (FREE while the song plays and the pad's Sequencer is On, else 0)
  void values(float* a, int mode) const { if (!a) return; for (int i = 0; i < np_; i++) { const double f = fixed_[i], v = f == f ? f : own_[i]; if (std::isfinite(v)) a[i] = toF32(v); } if (seqFree_) a[seqIx_] = (float)mode; }
  int seqMode() const { return armed() && clk_ && clk_->on ? seqFree_ : 0; }                   // this.run && this.p.seqon >= 0.5 ? this.seqFree : 0
  // the pattern's loop in frames (068ca7c): length x the step's beats at the song's tempo, twice that when swing meets an odd length
  int64_t seqLoop() const {
    auto pv = [&](int ix, double d) { if (ix < 0) return d; const double v = own_[ix]; return v == v ? v : d; };
    const double len = psClamp(js_round(pv(lenIx_, 16)), 1, 16), ri = psClamp(js_round(pv(rateIx_, 2)), 0, 4), sw = pv(swingIx_, 0);
    const double bpm0 = bpm_ > 0 ? bpm_ : 120;
    return (int64_t)js_round(len * kSeqBeats[(int)ri] * (sw != 0 && (int)len % 2 ? 2 : 1) * 60 / std::fmax(1, bpm0) * sr_);
  }
  // A start of the song the instance has not seen (the worklet frees it and opens a fresh one, whose FREE clock starts at 0, then plays the time it is late into nowhere). Here, without an allocation: pump's engines
  // reset their pattern (seqReset: step, clock freePos = 0) when seq_mode changes, so the instance is committed with seq_mode 0 and run for ONE frame (thrown away) when its mode was not already 0, and FREE is committed
  // in this chunk (dirty_): its clock starts at 0 at this quantum. Then catchN_ = the time since the start (mod one loop, at most 8 s), played a kCatchMax at a time, the output muted until it is done.
  void seqRestart(uint64_t c0) {
    int64_t late = (int64_t)js_round((double)c0 - clk_->at * sr_); if (late < 0) late = 0;
    const int64_t loop = seqLoop(); if (loop > 0) late %= loop;
    catchN_ = std::min<int64_t>(late, (int64_t)(sr_ * 8));
    if (modeNow_ != 0) { values(inst_->values(), 0); inst_->commit(); inst_->process(oL_, oR_, 1); modeNow_ = 0; }
    dirty_ = true;
  }
  double ownT(int k) const { const int i = ix_[k]; if (i < 0) return std::nan(""); const double f = fixed_[i], v = f == f ? f : own_[i]; return std::isfinite(v) ? v : std::nan(""); }
  double rateAt(int j, uint64_t s) const {
    const Lane& l = ln_[j]; if (!l.rate) return 1;
    const double t = sample_time((int64_t)s, sr_); if (l.first && t < *l.first) return 1;
    const double v = l.rate->at(t); return v == v ? psClamp(v, 0, 256) : 1;
  }
  double semis(double r) const { return tune_ + 12 * js_log2(r > 1e-6 ? r : 1e-6); }
  int bendOf(double r, int note) const { const double b = nb_ + semis(r) - note, k = psClamp(b / range_, -1, 1); return (int)psClamp(js_round(8192 + k * 8191), 0, 16383); }
  void bend(uint32_t i, double r, int note) { const int v = bendOf(r, note); if (v != sent_) { inst_->midi((int)i, 0xE0, v & 127, v >> 7); sent_ = v; } }
  void modT(int i, double c, double o) {
    if (ix_[i] < 0 || (c < 0 && o == 0)) return;
    const double own = ownT(i); if (own != own) return;
    const PsTgt& m = tm_->t[i]; const double u = m.u ? m.u : 1000, base = c < 0 ? own / u : 0.008 * js_pow(4 / 0.008, std::fmin(c, 254) / 254);
    ef_[i] = psClamp(base * js_pow(4 / 0.008, o / 254), m.lo / u, m.hi / u) * u;
  }
  bool modRead(const double v[12]) {   // the worklet's modRead (v: cCut cRes cDec cAtk cRel, oCut oRes oEnv oAtk oDec oSus oRel)
    const double cCut = v[0], cRes = v[1], cDec = v[2], cAtk = v[3], cRel = v[4], oCut = v[5], oRes = v[6], oEnv = v[7], oAtk = v[8], oDec = v[9], oSus = v[10], oRel = v[11];
    for (double& x : ef_) x = std::nan("");
    if (!(cCut >= 0 || cRes >= 0 || cDec >= 0 || cAtk >= 0 || cRel >= 0 || oCut != 0 || oRes != 0 || oEnv != 0 || oAtk != 0 || oDec != 0 || oSus != 0 || oRel != 0)) return false;
    const double K = 18000.0 / 30;
    if (ix_[0] >= 0 && (cCut >= 0 || oCut != 0)) { const double own = ownT(0); const PsTgt& m = tm_->t[0]; if (own == own || cCut >= 0) { const double base = cCut < 0 ? own : 30 * js_pow(K, cCut / 255); ef_[0] = psClamp(base * js_pow(K, oCut / 255), m.lo, m.hi); } }
    if (ix_[1] >= 0 && (cRes >= 0 || oRes != 0)) { const double own = ownT(1); const PsTgt& m = tm_->t[1]; const double span = m.hi - m.lo; if (own == own || cRes >= 0) { const double b = cRes < 0 ? (own - m.lo) / span : cRes / 255; ef_[1] = m.lo + psClamp(b + oRes / 255, 0, 1) * span; } }
    if (ix_[2] >= 0 && oEnv != 0) { const double own = ownT(2); const PsTgt& m = tm_->t[2]; if (own == own) ef_[2] = psClamp(own + (oEnv / 255) * (m.hi - m.lo), m.lo, m.hi); }
    modT(3, cAtk, oAtk); modT(4, cDec, oDec);
    if (ix_[5] >= 0 && oSus != 0) { const double own = ownT(5); const PsTgt& m = tm_->t[5]; const double span = m.hi - m.lo; if (own == own) ef_[5] = m.lo + psClamp((own - m.lo) / span + oSus / 255, 0, 1) * span; }
    modT(6, cRel, oRel);
    return true;
  }
  bool modDiff() const { for (int i = 0; i < 7; i++) { const double x = ef_[i], y = last_[i]; if (x != y && (x == x || y == y)) return true; } return false; }
  void setBpm(double v) { v = psClamp(v, 10, 999); if (v != bpm_) { if (inst_) inst_->tempo(v); bpm_ = v; } }
  void chunk(float* L, float* R, uint32_t m, const LiveEvent* ev, uint32_t nev, uint32_t base) {
    const uint64_t c0 = clock_;
    // k-rate: the bpm (an event at the quantum's first sample now, a later one at the next quantum; kept while no instance is bound), the engine targets (their lanes at the quantum's start)
    if (pendBpm_ == pendBpm_) { setBpm(pendBpm_); pendBpm_ = std::nan(""); }
    for (uint32_t k = 0; k < nev; k++) if (ev[k].type == LiveEvType::Bpm && ev[k].at >= base && ev[k].at < base + m && std::isfinite(ev[k].v)) { if (ev[k].at == base) setBpm(ev[k].v); else pendBpm_ = ev[k].v; }
    if (failed_ || !inst_) { std::memset(L, 0, m * sizeof(float)); std::memset(R, 0, m * sizeof(float)); clock_ += m; return; }
    // BUILT-IN SEQUENCER (ACID / BREAK live): a start not seen yet restarts the pattern (with the catch-up); a change of mode (the stop, the pad's Sequencer switched) is committed in this chunk
    const int md = seqFree_ ? seqMode() : 0;
    if (seqFree_) {
      if (clk_ && clk_->on && clk_->gen != gen_) { gen_ = clk_->gen; if (md) seqRestart(c0); }
      if (md != modeNow_) dirty_ = true;
    }
    bool mo = false;
    if (tm_) { if (eng_ && eng_->on) { double v[12]; engRead(*eng_, sample_time((int64_t)c0, sr_), v); mo = modRead(v); } else for (double& x : ef_) x = std::nan(""); }
    if (mo || modOn_) {   // the effective values over the pad's own in the staged array; one commit when they change, one more with the plain values when the modulation ends
      const bool ch = dirty_ || modOn_ != mo || modDiff();
      if (ch) { float* a = inst_->values(); values(a, md); modeNow_ = md; if (a) for (int i = 0; i < 7; i++) if (ix_[i] >= 0 && ef_[i] == ef_[i]) a[ix_[i]] = toF32(ef_[i]);
        inst_->commit(); dirty_ = false; std::memcpy(last_, ef_, sizeof last_); }
      modOn_ = mo;
    } else if (dirty_) { values(inst_->values(), md); modeNow_ = md; inst_->commit(); dirty_ = false; }
    for (int64_t cap = kCatchMax; catchN_ > 0 && cap > 0;) { const int k = (int)std::min<int64_t>(std::min<int64_t>((int64_t)kQ, catchN_), cap); inst_->process(oL_, oR_, k); catchN_ -= k; cap -= k; }   // (the late start: at most kCatchMax frames a quantum)
    // the lanes' notes as MIDI at their frames (the events come sorted by sample, then lane: the worklet's lanes in order at one sample)
    bool any = false; uint32_t bfrom = 0;
    for (uint32_t k = 0; k < nev; k++) {
      const LiveEvent& e = ev[k]; if (e.at < base || e.at >= base + m) continue;
      const uint32_t i = e.at - base; const int j = e.lane < kPsLanes ? e.lane : 0; Lane& ln = ln_[j];
      if (e.type == LiveEvType::NoteOn) {
        const double r = rateAt(j, c0 + i);
        const bool leg = e.leg && ln.note >= 0;   // tg !== ln.lt && ln.lg && l >= 0.5: a slide into a note while the lane's gate is still high
        const int note = (int)psClamp(nb_ + js_round(semis(r)), 0, 127), vel = (int)psClamp(js_round(std::isfinite(e.v) ? e.v : 100), 1, 127);
        const int old = ln.note;
        if (old >= 0 && !leg) inst_->midi((int)i, 0x80, old, 0);
        bl_ = j; bfrom = i; bend(i, r, note);
        inst_->midi((int)i, 0x90, note, vel);
        if (old >= 0 && leg && old != note) inst_->midi((int)i, 0x80, old, 0);   // legato: the new note before the old one's off (MONO then does not retrigger)
        ln.note = note; any = true;
      } else if (e.type == LiveEvType::NoteOff || e.type == LiveEvType::End) {
        if (ln.note >= 0) { inst_->midi((int)i, 0x80, ln.note, 0); if (type_ == 20) inst_->midi((int)i, 0xB0, 123, 0); }   // BREAK: a slice plays on through the break; all notes off fades it
        ln.note = -1;
      }
    }
    // the pitch between notes: the last-played lane's rate as bend, every 32 samples from where its note started (a constant rate gives one bend: the rest are the same value); COIL: one a block, a change worth hearing
    const Lane& B = ln_[bl_];
    if (B.note >= 0) {
      if (type_ == 2) { const int v = bendOf(rateAt(bl_, c0 + bfrom), B.note); if (std::abs(v - sent_) > 6) { inst_->midi((int)bfrom, 0xE0, v & 127, v >> 7); sent_ = v; } }
      else for (uint32_t i = bfrom; i < m; i += 32) bend(i, rateAt(bl_, c0 + i), B.note);
    }
    // asleep: no note held and the output silent for a second: the engine is skipped until a note comes
    if (!held() && !any && quiet_ > sr_ && md == 0) { std::memset(L, 0, m * sizeof(float)); std::memset(R, 0, m * sizeof(float)); clock_ += m; return; }   // (a running built-in sequencer plays on its own: never asleep)
    inst_->process(oL_, oR_, (int)m);
    double pk = 0, sm = 0;
    for (uint32_t i = 0; i < m; i++) {   // the pad's Level and Drive as the render applies them, and the trim
      double a = (double)oL_[i] * tr_, b = (double)oR_[i] * tr_; if (dr_) { a = js_tanh(a * dr_) * dn_; b = js_tanh(b * dr_) * dn_; }
      L[i] = (float)a; R[i] = (float)b; const double q = (a < 0 ? -a : a) + (b < 0 ? -b : b); if (q > pk) pk = q; sm += q;
    }
    if (!(sm - sm == 0)) { std::memset(L, 0, m * sizeof(float)); std::memset(R, 0, m * sizeof(float)); failed_ = true; clock_ += m; return; }   // a NaN / Infinity: silent from here (see the top)
    if (catchN_ > 0) { std::memset(L, 0, m * sizeof(float)); std::memset(R, 0, m * sizeof(float)); }   // (still catching up with the song: silent until the pattern is where the song is)
    quiet_ = held() || pk > 2e-5 ? 0 : quiet_ + m;
    clock_ += m;
  }
  double sr_;
  PsynLiveInst* inst_ = nullptr;   // one of the pad's instances while bound (LivePool::runPsyn), else none: the node is silent and plays no note
  int type_ = -1, np_ = 0, nb_ = 60, range_ = 24, bl_ = 0, sent_ = 8192;
  double trim_ = 1, tune_ = 0, tr_ = 1, dr_ = 0, dn_ = 1;
  double own_[kPsynMaxParams], fixed_[kPsynMaxParams];
  bool dirty_ = false, modOn_ = false, failed_ = false;
  const PsTmap* tm_ = nullptr; int ix_[7]; double ef_[7], last_[7];
  Lane ln_[kPsLanes];
  double quiet_ = 1e9, bpm_ = -1, pendBpm_ = std::nan("");
  uint64_t clock_ = 0; uint32_t dropped_ = 0;
  const EngFeed* eng_ = nullptr;
  float oL_[kQ], oR_[kQ];
  // BUILT-IN SEQUENCER (ACID / BREAK live): the pool's transport clock, FREE's seq_mode (0: none), the parameters' indices, the pad's seqon, the start last seen, the catch-up left, the seq_mode last committed (-1: unknown)
  const PsSeqClk* clk_ = nullptr; int seqFree_ = 0, seqIx_ = -1, lenIx_ = -1, rateIx_ = -1, swingIx_ = -1; double seqon_ = 0;
  uint32_t gen_ = 0; int64_t catchN_ = 0; int modeNow_ = -1;
};
}  // namespace

// ---- N1/WAVES-LIVE: …waves live (waves/waves-worklet.js WavesLiveProc), its four note lanes on one waves::WavesLive runner -------------------------------------------------------------------------
// The worklet reads its lanes' AudioParams (r rate, g gate, t counter, l legato, v velocity) per 128-frame block: a note starts at the BLOCK's start, and a held lane's pitch is moved once a block to its rate at the block's
// end. Here every event is posted to the runner at its own sample (WavesLive: the block is cut there; output kLiveLatency = 127 samples late, which the pool's run-ahead (L4) absorbs: the note is heard on its own sample),
// and a held lane's pitch is posted once a quantum (from the quantum's start, or from the lane's note in it) as its rate at the quantum's last sample. The pitch is the page's pitch(r) (waves_live_pitch: 36 + tune +
// 12 log2 r - 60), the velocity v / 127 (the VOL column, else the pad's `vel`, as polyPs gives a pump synth), the bpm and the patch knobs at their sample. Level, Drive and Bus are the runner's own stage (the worklet's).
// The sleep: no note held and two seconds under 2e-5 (|L| + |R|): the pool gives the runner back. WHERE IT DIFFERS from the worklet: note timing (sample-exact, not block-quantised); the pitch once a quantum, not a
// block (the same 128 frames when the host's quanta are 128); the engine's random draws come from the runner's own Host (deterministic), not Math.random.
namespace {
class WavesEng final : public LiveEng {
 public:
  explicit WavesEng(double sr) : sr_(sr) { for (double& k : kn_) k = -1; }
  void make(const LivePadConfig& c) { apply(c); }
  // Audio thread, allocation-free. bind(): the node plays `w` from now (its lanes start empty; Level / Drive / Bus, the tempo and the knobs are posted at the next process()). unbind(): given back.
  bool bound() const { return w_ != nullptr; }
  void bind(waves::WavesLive* w) { w_ = w; for (Lane& l : ln_) l.held = false; quiet_ = 0; dirty_ = true; knDirty_ = true; bpmDirty_ = bpm_ > 0; }
  waves::WavesLive* unbind() { waves::WavesLive* w = w_; w_ = nullptr; w2_ = nullptr; return w; }   // (a runner fading out of a swap is let go with it: it is the edit message's, which the host hands back)
  // n1/waves-live-edits (parity row 88): a STRUCTURAL edit of the patch while this lead plays. Audio thread, between quanta, allocation-free. `w` (a runner of the new set, made and loaded on the control thread) takes over
  // from the bound one: it gets the lead's state at its engine sample 0 (Level / Drive / Bus, the tempo, the knobs, and a note on every held lane at the lane's pitch and velocity: the voices of a fresh patch start
  // again, as the page's own nodes restart a module it adds) and runs kLiveLatency samples of pre-roll here, so from the next process() its output is aligned with the old runner's (each runner's events are posted
  // at its own hostPos() + the offset); then the old runner keeps running beside it for `fade` samples, the two crossfaded linearly, and is let go (fading() false: the host hands the old set back to be freed).
  void swapTo(waves::WavesLive* w, int fade) {
    if (!w_ || !w) return;
    w2_ = w_; w_ = w; xfN_ = fade < 1 ? 1 : fade; xfI_ = 0;
    waves::WavesLive* old = w2_; w2_ = nullptr;   // (prime the new one alone)
    post(waves::LiveEvent::Level, 0, 0, level_); post(waves::LiveEvent::Drive, 0, 0, drive_); post(waves::LiveEvent::Bus, 0, 0, bus_);
    if (bpm_ > 0) post(waves::LiveEvent::Tempo, 0, 0, bpm_);
    for (int k = 1; k <= 8; k++) post(waves::LiveEvent::Knob, 0, 0, k, kn_[k]);
    for (int j = 0; j < kWLanes; j++) if (ln_[j].held) post(waves::LiveEvent::NoteOn, 0, j, waves::waves_live_pitch(tune_, rateAt(j, clock_)), ln_[j].vel, false);
    dirty_ = knDirty_ = bpmDirty_ = false;   // (all posted above)
    w_->process(xL_, xR_, waves::kLiveLatency);   // the pre-roll (its output, the ring's first kLiveLatency samples, is silence: discarded)
    w2_ = old;
  }
  bool fading() const { return w2_ != nullptr; }
  waves::WavesLive* runner() const { return w_; }
  void process(float* L, float* R, uint32_t n, const LiveEvent* ev, uint32_t nev) override {
    if (!w_) {   // no runner: the lane's state is kept (tempo, knobs); a note is not heard (the pool counts it noNode)
      for (uint32_t k = 0; k < nev; k++) { const LiveEvent& e = ev[k]; if (e.at >= n) { dropped_++; continue; }
        if (e.type == LiveEvType::Bpm && std::isfinite(e.v)) { bpm_ = wClamp(e.v, 10, 999); }
        else if (e.type == LiveEvType::Knob && e.knob >= 1 && e.knob <= 8 && std::isfinite(e.v)) kn_[e.knob] = wClamp(e.v, -1, 1); }
      std::memset(L, 0, n * sizeof(float)); std::memset(R, 0, n * sizeof(float)); clock_ += n; return;
    }
    const int64_t base = 0;   // (n1/waves-live-edits: post() adds each runner's own hostPos(): during a swap's crossfade two runners get every event)
    if (dirty_) { post(waves::LiveEvent::Level, base, 0, level_); post(waves::LiveEvent::Drive, base, 0, drive_); post(waves::LiveEvent::Bus, base, 0, bus_); dirty_ = false; }
    if (bpmDirty_) { post(waves::LiveEvent::Tempo, base, 0, bpm_); bpmDirty_ = false; }
    if (knDirty_) { for (int k = 1; k <= 8; k++) post(waves::LiveEvent::Knob, base, 0, k, kn_[k]); knDirty_ = false; }
    int on[kWLanes]; for (int& x : on) x = -1;
    for (uint32_t k = 0; k < nev; k++) {
      const LiveEvent& e = ev[k]; if (e.at >= n) { dropped_++; continue; }
      const int j = e.lane < kWLanes ? e.lane : 0; Lane& ln = ln_[j];
      switch (e.type) {
        case LiveEvType::NoteOn: {
          const double vel = wClamp(std::isfinite(e.v) ? e.v : 100, 1, 127) / 127;   // Math.max(1, Math.min(127, v)) / 127
          post(waves::LiveEvent::NoteOn, base + e.at, j, waves::waves_live_pitch(tune_, rateAt(j, clock_ + e.at)), vel, e.leg);
          ln.held = true; if (!(e.leg && ln.held0)) ln.vel = vel; ln.held0 = true; on[j] = (int)e.at; break;
        }
        case LiveEvType::NoteOff: case LiveEvType::End: post(waves::LiveEvent::NoteOff, base + e.at, j, 0); ln.held = false; ln.held0 = false; on[j] = -1; break;
        case LiveEvType::Bpm: if (std::isfinite(e.v)) { const double b = wClamp(e.v, 10, 999); if (b != bpm_) post(waves::LiveEvent::Tempo, base + e.at, 0, b); bpm_ = b; } break;   // (the AudioParam's 10..999)
        case LiveEvType::Knob: if (e.knob >= 1 && e.knob <= 8 && std::isfinite(e.v)) { kn_[e.knob] = wClamp(e.v, -1, 1); post(waves::LiveEvent::Knob, base + e.at, 0, e.knob, kn_[e.knob]); quiet_ = 0; } break;   // (a knob change wakes the sleep: the worklet's quiet = 0)
        default: break;
      }
    }
    for (int j = 0; j < kWLanes; j++) if (ln_[j].held) post(waves::LiveEvent::Pitch, base + (on[j] > 0 ? on[j] : 0), j, waves::waves_live_pitch(tune_, rateAt(j, clock_ + n - 1)));   // the lane's pitch between notes (slides, bends, vibrato)
    w_->process(L, R, (int)n);
    if (w2_) {   // n1/waves-live-edits: the swap's crossfade, old -> new, linear over xfN_ samples (n <= 128: the pool's quanta and the pre-roll)
      const uint32_t m = n < 128 ? n : 128; w2_->process(xL_, xR_, (int)m);
      for (uint32_t i = 0; i < m; i++) { const double x = xfI_ < xfN_ ? (double)xfI_ / xfN_ : 1.0; L[i] = (float)((double)L[i] * x + (double)xL_[i] * (1 - x)); R[i] = (float)((double)R[i] * x + (double)xR_[i] * (1 - x)); if (xfI_ < xfN_) xfI_++; }
      if (xfI_ >= xfN_ || m < n) w2_ = nullptr;   // (faded: let go; the host hands it back to the control thread)
    }
    double pk = 0; for (uint32_t i = 0; i < n; i++) { const double m = std::fabs((double)L[i]) + std::fabs((double)R[i]); if (m > pk) pk = m; }
    quiet_ = held() || pk > 2e-5 ? 0 : quiet_ + n;
    clock_ += n;
  }
  void seek(uint64_t c) override { clock_ = c; }
  uint64_t clock() const override { return clock_; }
  uint32_t latency() const override { return (uint32_t)waves::kLiveLatency; }
  bool failed() const override { return false; }   // (the runner zeroes a failed block and a non-finite sample itself and plays on, as the worklet's catch / scrub)
  void setRateFeed(const Auto* a, double, const double* before1) override { setLaneRate(0, a, before1); }
  void setLaneRate(int j, const Auto* a, const double* before1) override { if (j >= 0 && j < kWLanes) { ln_[j].rate = a; ln_[j].first = before1; } }
  void setEngFeed(const EngFeed*) override {}   // (the worklet has no engine targets)
  size_t bytes() const override { return sizeof(*this); }   // (the pad's runners are counted by the pool)
  uint32_t shellDropped() const override { return dropped_; }
  uint32_t shellForced() const override { return 0; }
  bool idle() const override { return !held() && quiet_ > 2 * sr_; }   // the worklet's sleep: !held && quiet > sampleRate * 2
  void fastForward(uint64_t H) override { if (H > clock_) clock_ = H; }   // (asleep the runner is not bound: nothing moves)
  void setParams(const LivePadConfig& c) override { if (c.kind != LiveKind::Waves) return; apply(c); dirty_ = true; }   // port {set}: Level / Drive / Bus at the next process(); Tune from the next note / pitch
 private:
  static constexpr int kWLanes = kVoicePoly;
  struct Lane { bool held = false, held0 = false; double vel = 100.0 / 127; const Auto* rate = nullptr; const double* first = nullptr; };   // (vel: the held note's velocity, held0: a note was started and not let go: n1/waves-live-edits re-sounds them on a swap)
  static double wClamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
  void apply(const LivePadConfig& c) {
    tune_ = std::isfinite(c.wl.tune) ? c.wl.tune : 0; level_ = std::isfinite(c.wl.level) ? c.wl.level : 0; drive_ = std::isfinite(c.wl.drive) ? c.wl.drive : 0;
    bus_ = std::isfinite(c.wl.bus) ? c.wl.bus : 1;   // (the runner floors and clamps it to 1..8: busOf())
  }
  bool held() const { for (const Lane& l : ln_) if (l.held) return true; return false; }
  double rateAt(int j, uint64_t s) const {
    const Lane& l = ln_[j]; if (!l.rate) return 1;
    const double t = sample_time((int64_t)s, sr_); if (l.first && t < *l.first) return 1;
    const double v = l.rate->at(t); return v == v ? wClamp(v, 0, 256) : 1;
  }
  // `at`: the offset from this process() call's start; each runner gets it at its own hostPos() + at (n1/waves-live-edits: the old runner of a swap fades out with every event the new one gets)
  void post(waves::LiveEvent::Kind k, int64_t at, int lane, double a, double b = 0, bool leg = false) {
    waves::LiveEvent e; e.kind = k; e.lane = (uint8_t)lane; e.a = a; e.b = b; e.legato = leg;
    e.at = w_->hostPos() + at; if (!w_->post(e)) dropped_++;
    if (w2_) { e.at = w2_->hostPos() + at; w2_->post(e); }
  }
  double sr_;
  waves::WavesLive* w_ = nullptr;
  waves::WavesLive* w2_ = nullptr; int xfN_ = 1, xfI_ = 0; float xL_[128], xR_[128];   // n1/waves-live-edits: the runner fading out of a swap (the edit message owns it), the crossfade, its scratch
  Lane ln_[kWLanes];
  double tune_ = 0, level_ = 0, drive_ = 0, bus_ = 1, bpm_ = -1, quiet_ = 1e18;
  double kn_[9];
  bool dirty_ = false, knDirty_ = false, bpmDirty_ = false;
  uint64_t clock_ = 0; uint32_t dropped_ = 0;
};
}  // namespace

size_t waves_module_extra_bytes(const char* type, size_t n) {   // KB, measured (see live_pool.h); 0 for a type under 8 KB
  struct E { const char* t; size_t kb; };
  static const E kTab[] = {{"allpass", 21}, {"autotune", 119}, {"bbd", 272}, {"beads", 966}, {"blipdrum", 465}, {"chorus", 25}, {"clouds", 221}, {"comb", 39}, {"convolve", 20179}, {"delay", 1522}, {"dline", 566}, {"elements", 296}, {"ensemble", 13}, {"flanger", 13}, {"flex", 5894}, {"gatedly", 104}, {"gdelay", 2258}, {"harm", 106}, {"lverb", 219}, {"marbles", 24}, {"mixer", 10}, {"pdelay", 1163}, {"pingpong", 1129}, {"pitchfol", 20}, {"pitchtrk", 10}, {"plaits", 297}, {"plate", 216}, {"preverb", 1163}, {"pshift", 286}, {"reson", 55}, {"retrig", 1241}, {"reverb", 1141}, {"reverse", 2320}, {"rings", 195}, {"room", 1164}, {"sdelay", 2256}, {"space", 22280}, {"spectral", 269}, {"spring", 86}, {"stretch", 7532}, {"string", 55}, {"tape", 15}, {"tides", 12}, {"xmod", 88}};
  for (const E& e : kTab) if (std::strlen(e.t) == n && !std::memcmp(e.t, type, n)) return e.kb * 1024;
  return 0;
}

LivePool::PadSlot::PadSlot() = default;
LivePool::PadSlot::~PadSlot() = default;
LivePool::PadSlot::PadSlot(PadSlot&&) noexcept = default;
LivePool::PadSlot& LivePool::PadSlot::operator=(PadSlot&&) noexcept = default;

LivePool::LivePool(double sampleRate, waves::WavesLiveList* serviced) : sr_(sampleRate), wavesList_(serviced), scr_(new float[2 * kQuantum]()) { evs_.reset(new LiveEvent[(size_t)kVoicePoly * (kTimeline + 1)]); }
LivePool::~LivePool() = default;

bool LivePool::setParams(int pad, const LivePadConfig& cfg) {
  if (pad < 0 || pad >= kLivePads || pads_[pad].kind == LiveKind::None || pads_[pad].kind != cfg.kind) return false;
  if (cfg.kind == LiveKind::Psyn && cfg.psyn.type != pads_[pad].psynType) return false;   // another instrument: the rebuild path
  if (cfg.kind == LiveKind::Waves && cfg.wavesHash != pads_[pad].wavesHash) return false;   // n1/waves-live: another patch: the rebuild path (the hash: no string compare on the audio thread)
  for (auto& n : pads_[pad].nodes) if (n->eng) n->eng->setParams(cfg);   // (a pump synth's lanes 1..3 have no engine: the lead's)
  if (cfg.kind == LiveKind::Psyn) pads_[pad].hit = std::isfinite(cfg.psyn.vel) && cfg.psyn.vel ? cfg.psyn.vel : 100;
  if (cfg.kind == LiveKind::Waves) pads_[pad].hit = std::isfinite(cfg.wl.vel) && cfg.wl.vel ? cfg.wl.vel : 100;
  return true;
}

// n1/waves-live-edits (parity row 88): the waves screen's edits on a pad's runners while it plays. Audio thread, between quanta, allocation-free (live_pool.h).
bool LivePool::wavesParams(int pad, const WavesParamOp* ops, size_t n, uint64_t hash) {
  if (pad < 0 || pad >= kLivePads || pads_[pad].kind != LiveKind::Waves) return false;
  PadSlot& ps = pads_[pad];
  for (auto& w : ps.wli) if (w) for (size_t i = 0; i < n; i++) w->engine().setParamAt(ops[i].mod, ops[i].par, ops[i].id, ops[i].v);   // (a runner fading out of a swap is not edited: it is gone in kWavesSwapFadeS)
  ps.wavesHash = hash;
  return true;
}
bool LivePool::wavesFading(int pad) const {
  if (pad < 0 || pad >= kLivePads || pads_[pad].kind != LiveKind::Waves) return false;
  for (const auto& nd : pads_[pad].nodes) if (nd->lead == nd.get() && nd->eng && static_cast<const WavesEng&>(*nd->eng).fading()) return true;
  return false;
}
bool LivePool::wavesSwap(int pad, std::unique_ptr<waves::WavesLive>* set, size_t n, uint64_t hash, int fade) {
  if (pad < 0 || pad >= kLivePads || !set) return false;
  PadSlot& ps = pads_[pad];
  if (ps.kind != LiveKind::Waves || n != ps.wli.size() || wavesFading(pad)) return false;
  for (size_t i = 0; i < n; i++) if (!set[i]) return false;
  for (size_t i = 0; i < n; i++) {
    ps.wli[i].swap(set[i]);   // set[i]: the old runner now (the caller's, freed on the control thread after the crossfade)
    if (Node* L = ps.wliOwner[i]) static_cast<WavesEng&>(*L->eng).swapTo(ps.wli[i].get(), fade);   // (a free runner: nothing plays on it, the swap is all)
  }
  ps.wavesHash = hash;
  return true;
}

bool LivePool::addPad(int pad, const LivePadConfig& cfg) {
  if (pad < 0 || pad >= kLivePads) return false;
  if (cfg.kind != LiveKind::Bass && cfg.kind != LiveKind::Vox && cfg.kind != LiveKind::Acid && cfg.kind != LiveKind::Mach && cfg.kind != LiveKind::Psyn && cfg.kind != LiveKind::Waves) return false;
  if (cfg.kind == LiveKind::Psyn && (!psyn_live_available() || !psyn_kind(cfg.psyn.type))) return false;
  PadSlot fresh; fresh.kind = cfg.kind;
  if (cfg.kind == LiveKind::Vox) { fresh.poly.assign((size_t)kVoiceTracks * kVoicePoly, nullptr); fresh.vg.assign((size_t)kVoiceTracks, VoxG()); }
  if (cfg.kind == LiveKind::Psyn) { fresh.poly.assign((size_t)kVoiceTracks * kVoicePoly, nullptr); fresh.psynType = cfg.psyn.type; fresh.hit = std::isfinite(cfg.psyn.vel) && cfg.psyn.vel ? cfg.psyn.vel : 100; }   // (xParams(V).vel || 100)
  JsonDoc wdoc;   // n1/waves-live: the patch, parsed once for the pad's runners
  if (cfg.kind == LiveKind::Waves) {
    if (!wdoc.parse(cfg.wavesDoc) || !wdoc.root().isObj()) return false;
    fresh.poly.assign((size_t)kVoiceTracks * kVoicePoly, nullptr); fresh.hit = std::isfinite(cfg.wl.vel) && cfg.wl.vel ? cfg.wl.vel : 100; fresh.wavesHash = cfg.wavesHash;
  }
  auto make = [&](int t, int j) -> Node* {
    std::unique_ptr<Node> n(new Node());
    n->pad = pad; n->track = t; n->kind = cfg.kind; n->j = j;
    bool ok = true;
    switch (cfg.kind) {
      case LiveKind::Bass: { auto* e = new LiveEngT<LiveBass>(sr_); n->eng.reset(e); e->shell().core().set(cfg.bass); break; }
      case LiveKind::Vox: { auto* e = new LiveEngT<LiveVox>(sr_); n->eng.reset(e); ok = e->shell().core().set(cfg.vox); break; }   // (false: the lyrics could not be parsed)
      case LiveKind::Acid: { auto* e = new LiveEngT<LiveAcid>(sr_); n->eng.reset(e); e->shell().core().set(cfg.acid); break; }
      case LiveKind::Psyn: if (j == 0) { auto* e = new PsynEng(sr_); n->eng.reset(e); ok = e->make(cfg, &sclk_); } break;   // step C: the lead (lane 0) holds the instance; lanes 1..3 none (false: pump refused it)
      case LiveKind::Waves: if (j == 0) { auto* e = new WavesEng(sr_); n->eng.reset(e); e->make(cfg); } break;   // n1/waves-live: as Psyn, the lead binds one of the pad's runners at a note
      default: { auto* e = new LiveEngT<LiveMach>(sr_); n->eng.reset(e); e->shell().core().set(cfg.mach); break; }
    }
    if (!ok) return nullptr;
    n->engL.reset(new Node::EngLanes()); for (int i = 0; i < 12; i++) n->feed.a[i] = &n->engL->a[i];
    if (n->eng) { n->eng->setRateFeed(&n->rate, sr_, &n->rateT0); n->eng->setEngFeed(&n->feed); }
    fresh.bytes += sizeof(Node) + sizeof(Node::EngLanes) + (n->eng ? n->eng->bytes() : 0);
    Node* raw = n.get(); fresh.nodes.push_back(std::move(n)); return raw;
  };
  for (int t = 0; t < kVoiceTracks; t++) {
    if (cfg.trackMask && !(cfg.trackMask >> t & 1)) continue;
    Node* m = make(t, 0); if (!m) return false;
    fresh.byTrack[t] = m;
    if (cfg.kind == LiveKind::Vox) for (int j = 1; j <= kVoicePoly; j++) { Node* p = make(t, j); if (!p) return false; fresh.poly[(size_t)t * kVoicePoly + (size_t)(j - 1)] = p; }
    if (cfg.kind == LiveKind::Psyn || cfg.kind == LiveKind::Waves) {   // step C: lanes 1..3 (poly[t * 4 + j - 1], as vox's numbering; the fourth entry stays null), each led by lane 0, whose engine reads their rate lanes
      m->grp[0] = m;
      for (int j = 1; j < kVoicePoly; j++) { Node* p = make(t, j); if (!p) return false; p->lead = m; m->grp[j] = p; fresh.poly[(size_t)t * kVoicePoly + (size_t)(j - 1)] = p; m->eng->setLaneRate(j, &p->rate, &p->rateT0); }
    }
  }
  if (cfg.kind == LiveKind::Psyn) {   // step C: the pad's instances, bound to a track's lead node at its note (runPsyn): as many as the tracks, at most kPsynInsts (a COIL instance is 5 MB)
    int tracks = 0; for (int t = 0; t < kVoiceTracks; t++) if (fresh.byTrack[t]) tracks++;
    const int k = std::min(tracks, kPsynInsts);
    PsynEng* proto = nullptr; for (int t = 0; t < kVoiceTracks && !proto; t++) if (fresh.byTrack[t]) proto = static_cast<PsynEng*>(fresh.byTrack[t]->eng.get());
    for (int i = 0; i < k; i++) { std::unique_ptr<PsynLiveInst> in(new PsynLiveInst()); if (!proto || !proto->makeInst(*in, cfg)) return false; fresh.psi.push_back(std::move(in)); }
    fresh.psiOwner.assign((size_t)k, nullptr);
    fresh.bytes += (size_t)k * psyn_live_inst_bytes(cfg.psyn.type, sr_);
  }
  if (cfg.kind == LiveKind::Waves) {   // n1/waves-live: the pad's runners (each holds the patch built for kWavesVoices voices), at most kWavesInsts; made and loaded here, on the control thread
    int tracks = 0; for (int t = 0; t < kVoiceTracks; t++) if (fresh.byTrack[t]) tracks++;
    const int k = std::min(tracks, kWavesInsts);
    for (int i = 0; i < k; i++) {
      std::unique_ptr<waves::WavesLive> w(new waves::WavesLive(sr_, kWavesVoices));
      if (!w->valid() || !w->engine().loadPatch(wdoc.root())) return false;   // (live_pad_config's probe loaded the same patch: a refusal here is out of memory)
      w->join(wavesList_); if (wavesInline_) w->engine().setInlineService(true);
      fresh.wli.push_back(std::move(w));
    }
    fresh.wliOwner.assign((size_t)k, nullptr);
    fresh.bytes += (size_t)k * (size_t)((double)cfg.wavesBytes * std::max(1.0, sr_ / 48000));
  }
  pads_[pad] = std::move(fresh);   // (the nodes are made first: a throw above leaves the pad as it was)
  rebuildActive();
  return true;
}
void LivePool::removePad(int pad) { if (pad < 0 || pad >= kLivePads) return; pads_[pad] = PadSlot(); rebuildActive(); }
void LivePool::rebuildActive() {
  active_.clear(); size_t n = 0; for (const PadSlot& p : pads_) n += p.nodes.size();
  active_.reserve(n);
  for (PadSlot& p : pads_) for (auto& nd : p.nodes) active_.push_back(nd.get());
  for (auto& v : byTrack_) v.clear();
  for (Node* n : active_) byTrack_[n->track].push_back(n);
}
LiveStats LivePool::stats() const { LiveStats s = st_; for (const Node* n : active_) if (n->eng) { s.queueDropped += n->eng->shellDropped(); s.forcedOff += n->eng->shellForced(); } return s; }
uint32_t LivePool::failedNodes() const { uint32_t k = 0; for (const Node* n : active_) if (n->eng && n->eng->failed()) k++; return k; }

// ---- the timeline ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------
void LivePool::cancelFrom(Node& n, int64_t T) {   // AudioParam.cancelScheduledValues(t) on gate / trig / leg: what is booked at or after T goes (a note at the same sample takes back a booked off: D4)
  int w = 0; for (int i = 0; i < n.ntl; i++) if (n.tl[i].T < T || (n.tl[i].type != LiveEvType::NoteOn && n.tl[i].type != LiveEvType::NoteOff)) n.tl[w++] = n.tl[i];   // (gate, trig, leg: the note events; tempo and wob stay)
  n.ntl = w; rec(n, 'c', 0, 0, T);
}
void LivePool::book(Node& n, const TEv& e) {
  wake(n);   // (a pump synth lane: its lead)
  if (n.ntl >= kTimeline) {
    if (e.type != LiveEvType::NoteOff && e.type != LiveEvType::End) { st_.queueDropped++; return; }   // L5: a NoteOn (and a Bpm / Wob event) is dropped and counted
    // a note-off always wins: it discards what is booked at or after it and is kept
    st_.forcedOff++;
    int w = 0; for (int i = 0; i < n.ntl; i++) { if (n.tl[i].T < e.T) n.tl[w++] = n.tl[i]; else st_.queueDropped++; }
    n.ntl = w;
    if (n.ntl >= kTimeline) {   // (all of it is earlier: the latest rate / tempo / wobble event gives way, else the latest event; counted)
      int v = n.ntl - 1; for (int i = n.ntl - 1; i >= 0; i--) if (n.tl[i].type != LiveEvType::NoteOn && n.tl[i].type != LiveEvType::NoteOff) { v = i; break; }
      for (int i = v; i + 1 < n.ntl; i++) n.tl[i] = n.tl[i + 1];
      n.ntl--; st_.queueDropped++;
    }
  }
  int pos = n.ntl; while (pos > 0 && n.tl[pos - 1].T > e.T) { n.tl[pos] = n.tl[pos - 1]; pos--; }
  n.tl[pos] = e; n.ntl++;
}

// F4 (the pool's entry): what reaches a core. A field the JS would have thrown on or an AudioParam cannot hold (NaN, Inf) is refused: a feature's flag is cleared (the bend, the vibrato, `mul`, cut, rel, wob, arp, a gain / pan step), the rest of the event stands;
// a magnitude is clamped to +-1e6 (gain, bendMul, mul, vibSpd, vibDep); each refusal is counted (LiveStats::refused). The time of an off / stp / mod must be finite, else the event is refused whole. rate, gain, pan and the slide of a NOTE are
// refused whole (the JS throws in liveStart). Clamps the JS has stay where they were (rate 0..256 in the shell, bpm 10..999, wob 0..64).
static inline double mag(double v) { return v < -1e6 ? -1e6 : v > 1e6 ? 1e6 : v; }
void LivePool::sanitize(SeqEvent& e, const double* arp) {
  const auto f = [](double v) { return std::isfinite(v); };
  auto drop = [&](uint32_t bit) { e.has &= ~bit; st_.refused++; };
  if ((e.has & SH_GAIN) && !f(e.gain)) drop(SH_GAIN);
  if ((e.has & SH_PAN) && !f(e.pan)) drop(SH_PAN);
  if ((e.has & SH_MUL) && !f(e.mul)) drop(SH_MUL);
  if ((e.has & SH_BEND) && (!f(e.bendMul) || !f(e.bendT1))) drop(SH_BEND);
  if ((e.has & SH_VIB) && (!f(e.vibSpd) || !f(e.vibDep) || !f(e.vibT1))) drop(SH_VIB);
  if ((e.has & SH_CUT) && !f(e.cut)) drop(SH_CUT);
  if ((e.has & SH_REL) && !f(e.rel)) drop(SH_REL);
  if ((e.has & SH_WOB) && !f(e.wob)) drop(SH_WOB);
  if (e.has & SH_ARP) { bool ok = arp && e.arpN >= 0 && e.arpN <= 4096; for (int q = 0; ok && q < 2 * e.arpN; q++) if (!f(arp[q])) ok = false; if (!ok) drop(SH_ARP); }
  if (f(e.gain)) e.gain = mag(e.gain);
  if (f(e.mul)) e.mul = mag(e.mul);
  if (f(e.bendMul)) e.bendMul = mag(e.bendMul);
  if (f(e.vibSpd)) e.vibSpd = mag(e.vibSpd);
  if (f(e.vibDep)) e.vibDep = mag(e.vibDep);
}

// D7 (cancelAndHoldAtTime, index.html bassNote): the lane keeps the value it has at t, and a ramp that is still running is cut THERE (it goes on gliding up to t); the core's Auto::hold would drop the ramp's end event and
// leave the lane at the ramp's start value until a step at t.
static void holdRamp(Auto& a, double t) {
  const double v = a.at(t); bool ramp = false;
  for (int i = 0; i < a.size(); i++) { const AutoEv& e = a.event(i); if (e.t >= t) { ramp = e.k == 1; break; } }
  a.cancel(t); if (ramp) a.lin(v, t); else a.set(v, t);
}

// ---- notes -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
bool LivePool::note(const SeqEvent& e0, int pad, double bpm, const double* arp, int choke, bool* poly) {
  if (poly) *poly = false;
  if (!has(pad)) return false;
  PadSlot& ps = pads_[pad];
  Node* n = e0.track >= 0 && e0.track < kVoiceTracks ? ps.byTrack[e0.track] : nullptr;
  if (!n) { st_.noNode++; return false; }
  if (!std::isfinite(e0.t) || !std::isfinite(e0.rate) || !std::isfinite(e0.gain) || !std::isfinite(e0.pan) || ((e0.has & SH_SLIDE) && (!std::isfinite(e0.slideFrom) || !std::isfinite(e0.slideDur)))) { st_.refused++; return false; }   // (the JS would throw inside liveStart: nothing is booked)
  SeqEvent e = e0; sanitize(e, arp);
  if (ps.kind == LiveKind::Vox && e.poly) { if (poly) *poly = true; curChoke_ = choke; return polyVox(e, ps, bpm, arp); }
  if ((ps.kind == LiveKind::Psyn || ps.kind == LiveKind::Waves) && e.poly) { if (poly) *poly = true; curChoke_ = choke; return polyPs(e, ps, bpm, arp); }   // (…waves live: lk.ps too, index.html coreKitV)   // polyPs: takes nothing over, chokes nothing (the core's branch)
  // the mono branch (liveNote): every voice of the track but this node's own gives way (its gate goes low at the note), the list is cleared, then the choke group of the other tracks
  for (Node* o : byTrack_[e.track]) { if (o != n && o->inT) kill(*o, e.t); o->inT = false; }
  chokeKill(e.track, choke, e.t);
  curChoke_ = choke;
  startNote(*n, e, bpm, arp);
  st_.played++;
  return true;
}

// polyVox (core-processor.js liveNote, the `ev.poly && lk.vox` branch): four nodes a track; the syllable of the note (notes within 4 ms share one), the node it takes: the same column still sounding, else a free one, else the one
// that started longest ago (ties: the first); a note that would take the node that started at the very same time with none free is consumed and silent.
bool LivePool::polyVox(const SeqEvent& e, PadSlot& ps, double bpm, const double* arp) {
  Node* nodes[kVoicePoly]; for (int j = 0; j < kVoicePoly; j++) { nodes[j] = ps.poly[(size_t)e.track * kVoicePoly + (size_t)j]; if (!nodes[j]) { st_.noNode++; return false; } }
  for (int j = 0; j < kVoicePoly; j++) nodes[j]->bound = true;   // (lnode made all four)
  VoxG& G = ps.vg[(size_t)e.track];
  const bool leg = (e.has & SH_SLIDE) && e.slideDur > 0;
  double kk;
  if (std::fabs(e.t - G.lastT) < 0.004) kk = G.lastK; else { kk = leg ? std::max(0.0, G.sylN - 1) : G.sylN++; G.lastT = e.t; G.lastK = kk; }
  Node* free_[kVoicePoly]; int nf = 0;
  for (int j = 0; j < kVoicePoly; j++) if (!nodes[j]->curLive || nodes[j]->curStop) free_[nf++] = nodes[j];
  Node* pick = nullptr;
  for (int j = 0; j < kVoicePoly && !pick; j++) { const Node* b = nodes[j]; if (b->curLive && (!b->curStop || b->stopAt > e.t - 1e-6) && b->curCol == e.col && b->lastOn < e.t - 0.004) pick = nodes[j]; }   // sameCol
  if (!pick) { Node** src = nf ? free_ : nodes; const int cnt = nf ? nf : kVoicePoly; pick = src[0]; for (int j = 1; j < cnt; j++) if (!(pick->lastOn <= src[j]->lastOn)) pick = src[j]; }
  if (pick->lastOn >= e.t - 1e-6 && std::fabs(pick->lastOn - e.t) < 0.004 && nf == 0) return true;
  startNote(*pick, e, bpm, arp, kk, true);
  st_.played++;
  return true;
}

// polyPs (core-processor.js liveNote, the `ev.poly && lk.ps` branch): the node's four lanes; the lane it takes: the same column still sounding, else a free one, else the one that started longest ago (ties: the first).
// The lane's last voice leaves the track's list (T.splice) and the note starts on it; nothing else is taken over or choked.
bool LivePool::polyPs(const SeqEvent& e, PadSlot& ps, double bpm, const double* arp) {
  Node* lead = e.track >= 0 && e.track < kVoiceTracks ? ps.byTrack[e.track] : nullptr;
  if (!lead) { st_.noNode++; return false; }
  Node* const* nodes = lead->grp; for (int j = 0; j < kVoicePoly; j++) if (!nodes[j]) { st_.noNode++; return false; }
  Node* free_[kVoicePoly]; int nf = 0;
  for (int j = 0; j < kVoicePoly; j++) if (!nodes[j]->curLive || nodes[j]->curStop) free_[nf++] = nodes[j];
  Node* pick = nullptr;
  for (int j = 0; j < kVoicePoly && !pick; j++) { const Node* b = nodes[j]; if (b->curLive && (!b->curStop || b->stopAt > e.t - 1e-6) && b->curCol == e.col && b->lastOn < e.t - 0.004) pick = nodes[j]; }   // sameCol
  if (!pick) { Node* const* src = nf ? free_ : nodes; const int cnt = nf ? nf : kVoicePoly; pick = src[0]; for (int j = 1; j < cnt; j++) if (!(pick->lastOn <= src[j]->lastOn)) pick = src[j]; }
  pick->inT = false;   // for (q of T) if (T[q].live === pick) T.splice(q, 1)
  startNote(*pick, e, bpm, arp);
  st_.played++;
  return true;
}

void LivePool::startNote(Node& n, const SeqEvent& e, double bpm, const double* arp, double fk, bool hasFk) {
  const double t = std::isfinite(e.t) ? std::max(e.t, now_) : now_;   // Math.max(ev.t, currentTime)
  const int64_t T = sample_at_or_after(t, sr_);
  const bool leg = (e.has & SH_SLIDE) && e.slideDur > 0;
  cancelFrom(n, T);                                                    // gate, trig, leg
  // the rate: hold, then the slide or the step (the list is folded like the sampler's rather than a point dropped: P5)
  if (n.rate.size() + 3 > n.rate.capacity()) { n.rate.prune(now_); if (n.rate.size() + 3 > n.rate.capacity()) { n.rate.prune(t); n.rate.cancel(t); } }
  n.rateT0 = std::min(n.rateT0, t);
  holdRamp(n.rate, t);   // D7: the page's cancelAndHoldAtTime
  if (leg) { n.rate.set(e.slideFrom, t); n.rate.lin(e.rate, t + e.slideDur); } else n.rate.set(e.rate, t);
  Node& L = *n.lead;   // step C: a pump synth lane's node (its lead holds the bpm, the gain / pan and the engine targets: the JS's node L); every other kind: n itself
  if ((n.kind == LiveKind::Bass || n.kind == LiveKind::Psyn || n.kind == LiveKind::Waves) && std::isfinite(bpm) && bpm != L.lastBpm) { bookCtl(L, LiveEvType::Bpm, t, bpm); L.lastBpm = bpm; }   // P4: the bpm lane follows the tempo (SEV_TEMPO comes after its step's notes, never before the first); a pump synth's k-rate `bpm` (WOB, ACID, ZIP, BREAK)
  TEv on; on.T = T; on.type = LiveEvType::NoteOn; on.leg = leg; on.acc = n.kind != LiveKind::Bass && n.kind != LiveKind::Vox && n.kind != LiveKind::Psyn && n.kind != LiveKind::Waves && e.acc;
  if (n.kind == LiveKind::Vox) { on.v = hasFk ? fk : leg ? std::max(0.0, n.sylN - 1) : n.sylN++; on.same = leg; }   // syl lane: the node's own counter, or polyVox's; `same` lane: the slide
  double gain = e.gain;
  if (n.kind == LiveKind::Psyn || n.kind == LiveKind::Waves) {   // the VOL column is the note's velocity, as on the plugin (none: the pad's Velocity), so the level keeps only the instrument's volume (and RET's fades)
    const double vc = e.vc == e.vc && e.vc >= 0 ? e.vc : -1, hit = pads_[n.pad].hit, vl = std::isfinite(e.vel) ? e.vel : 1;
    on.v = std::max(1.0, std::min(127.0, js_round((vc >= 0 ? 127 : hit) * vl)));
    if (vc >= 0) { const double c = js_pow(std::max(0.0, std::min(255.0, vc)) / 255, 2); gain = c > 1e-4 ? e.gain / c : 0; }
  }
  book(n, on); rec(n, 'n', t, on.v, T, leg, on.acc, on.same);
  if (L.g.size() + 2 > L.g.capacity()) L.g.prune(now_);
  if (L.pn.size() + 2 > L.pn.capacity()) L.pn.prune(now_);
  L.g.set(gain, t); L.pn.set(std::max(-1.0, std::min(1.0, (e.pan - 128) / 127)), t);
  if (n.kind == LiveKind::Bass && (e.has & SH_WOB) && std::isfinite(e.wob)) bookCtl(n, LiveEvType::Wob, t, e.wob);
  n.bound = true; L.bound = true;
  { const EngSt& es = engSt_[n.track]; if (es.has) engPut(L, es.c, es.o, t, false); }   // the track's commands and LFOs as they are now (cp:731)
  n.serial = nextSerial_; n.choke = curChoke_; n.done = false; n.quiet = 0;
  n.lastOn = t; n.curLive = true; n.curStop = false; n.curCol = e.col; n.base = e.rate; n.vrate = e.rate; n.inT = true; n.used = true;
  if (!leg) pitchMods(n, t, e.rate, e, arp);
  if (e.has & SH_CUT) kill(n, e.cut);
  if (e.has & SH_REL) kill(n, e.rel);
}

// engEv / engPut (core-processor.js :386-399): the track's state, then the twelve lanes of each node of the track that exists. A `set` for the commands, a ramp from the last point for the offsets once the node has the targets on.
void LivePool::engPut(Node& n, const double c[5], const double o[7], double at, bool ramp) {
  const bool rp = ramp && n.engOn; n.feed.on = true;
  for (int k = 0; k < 5; k++) if (std::isfinite(c[k])) { AutoN<kAutoEng>& A = n.engL->a[k]; if (A.size() + 2 > A.capacity()) A.prune(now_); A.set(c[k], at); }
  for (int k = 0; k < 7; k++) if (std::isfinite(o[k])) { AutoN<kAutoEng>& A = n.engL->a[5 + k]; if (A.size() + 2 > A.capacity()) A.prune(now_); if (rp) A.lin(o[k], at); else A.set(o[k], at); }
  n.engOn = true;
}
void LivePool::eng(const SeqEvent& e) {
  if (e.track < 0 || e.track >= kVoiceTracks) { st_.refused++; return; }   // F4 (the new entry point): a track that is not one, a time that is not a number: refused whole, counted
  if (!std::isfinite(e.t)) { st_.refused++; return; }
  { bool bad = false; for (int k = 0; k < 5; k++) if (!std::isfinite(e.engC[k])) bad = true; for (int k = 0; k < 7; k++) if (!std::isfinite(e.engO[k])) bad = true; if (bad) st_.refused++; }   // (a value that is not a number is not put: an AudioParam cannot hold it; the rest of the event stands; once an event)
  const double at = std::max(e.t, now_);
  bool def = true; for (int k = 0; k < 5; k++) if (!(e.engC[k] < 0)) def = false; for (int k = 0; k < 7; k++) if (e.engO[k] != 0 && e.engO[k] == e.engO[k]) def = false;   // (!(c < 0): NaN is not a default; a falsy offset is 0 or NaN)
  EngSt& es = engSt_[e.track]; es.has = !def; if (!def) { for (int k = 0; k < 5; k++) es.c[k] = e.engC[k]; for (int k = 0; k < 7; k++) es.o[k] = e.engO[k]; }
  for (Node* n : byTrack_[e.track]) { if (n->lead != n || !n->bound) continue; if (def && !n->engOn) continue; engPut(*n, e.engC, e.engO, at, true); }   // (a pump synth's lanes 1..3: their lead has the lanes)
}

void LivePool::bookCtl(Node& n, LiveEvType type, double t, double v) {
  TEv e; e.T = sample_at_or_after(std::max(t, now_), sr_); e.type = type; e.v = v; book(n, e);
}

// pitchMods (core-processor.js :525-545) on the node's rate lane. An ARP row books arpN + 1 points: the list is folded before it would overflow, and only if that is not enough the new arpeggio replaces what is booked from its first step on (P5; as the sampler's).
void LivePool::pitchMods(Node& n, double t, double base, const SeqEvent& e, const double* arp) {
  n.rateT0 = std::min(n.rateT0, t);
  AutoN<kAutoRate>& pr = n.rate;
  if (e.has & SH_ARP) {
    if (pr.size() + e.arpN + 1 > pr.capacity()) {
      const double t1 = e.arpN ? std::max(arp[0], t) : t;
      pr.prune(now_);
      if (pr.size() + e.arpN + 1 > pr.capacity()) { pr.prune(t1); pr.cancel(t1); }
    }
    for (int q = 0; q < e.arpN; q++) pr.set(base * arp[2 * q + 1], std::max(arp[2 * q], t));
    if (e.arpN) pr.set(base, arp[2 * (e.arpN - 1)] + (e.arpN > 1 ? arp[2] - arp[0] : 0.02));
  } else if (e.has & SH_BEND) {
    if (pr.size() + 2 > pr.capacity()) pr.prune(now_);
    pr.set(base, t); pr.lin(base * e.bendMul, e.bendT1); n.vrate = base * e.bendMul;
  } else if ((e.has & SH_VIB) && e.vibDep != 0 && e.vibDep == e.vibDep) {
    const double d = std::max(0.02, e.vibT1 - t), hz = 1 + e.vibSpd * 1.2, st = e.vibDep / 15 * 1.5, t0 = t + 0.0005, dd = d - 0.001;
    if (pr.size() + 2 > pr.capacity()) pr.prune(now_);
    pr.set(base, t);
    Curve cv; cv.fn = voice_vib_curve; cv.p[0] = base; cv.p[1] = st; cv.p[2] = hz; cv.p[3] = d; cv.p[4] = t0; cv.p[5] = dd;
    pr.curve(cv, t0, dd);
  }
}

// modVoice for a live voice: gain and pan on the node's level, `mul` and the bends on its rate, cut / rel as kills; D6 (the page's modVoice): a `wob` moves the bass node's wobble at the row's time.
void LivePool::modVoice(Node& n, const SeqEvent& e, const double* arp) {
  wake(n);
  Node& L = *n.lead;   // (a pump synth lane: the gain / pan are its lead's, the JS's v.g = ov.g)
  if (e.has & SH_GAIN) { if (L.g.size() + 2 > L.g.capacity()) L.g.prune(now_); L.g.set(e.gain, e.t); }
  if (e.has & SH_PAN) { if (L.pn.size() + 2 > L.pn.capacity()) L.pn.prune(now_); L.pn.set(std::max(-1.0, std::min(1.0, (e.pan - 128) / 127)), e.t); }
  if (e.has & SH_MUL) { n.rateT0 = std::min(n.rateT0, e.t); n.vrate = n.base * e.mul; if (n.rate.size() + 2 > n.rate.capacity()) n.rate.prune(now_); n.rate.set(n.vrate, e.t); }
  pitchMods(n, e.t, n.vrate, e, arp);
  if (e.has & SH_CUT) kill(n, e.cut);
  if (e.has & SH_REL) kill(n, e.rel);
  if (n.kind == LiveKind::Bass && (e.has & SH_WOB) && std::isfinite(e.wob)) bookCtl(n, LiveEvType::Wob, e.t, e.wob);
}

void LivePool::mod(const SeqEvent& e0, const double* arp) {
  if (e0.track < 0 || e0.track >= kVoiceTracks) return;
  if (!std::isfinite(e0.t)) { st_.refused++; return; }
  SeqEvent e = e0; sanitize(e, arp);
  for (Node* n : byTrack_[e.track]) if (n->inT && n->curLive && !(n->curStop && n->stopAt <= e.t)) modVoice(*n, e, arp);   // live1
}
void LivePool::off(const SeqEvent& e) {
  if (e.track < 0 || e.track >= kVoiceTracks) return;
  if (!std::isfinite(e.t)) { st_.refused++; return; }
  for (Node* n : byTrack_[e.track]) {
    if (!n->inT) continue;
    if ((e.has & SH_COLS) && !(n->curCol >= 0 && n->curCol < 8 && ((e.cols >> n->curCol) & 1))) continue;
    kill(*n, e.t); n->inT = false;
  }
}
void LivePool::stp(const SeqEvent& e) {
  if (!std::isfinite(e.t)) { st_.refused++; return; }
  for (int k = 0; k < kVoiceTracks; k++) if (e.flag || k == e.track) for (Node* n : byTrack_[k]) if (n->inT) { kill(*n, e.t); n->inT = false; }
}
void LivePool::stopTrack(int track, double t) {
  if (!(track >= 0 && track < kVoiceTracks)) return;
  const double at = std::max(now_, t == t ? t : 0.0);   // Math.max(currentTime, d.t == null ? 0 : d.t)
  if (!std::isfinite(at)) { st_.refused++; return; }
  for (Node* n : byTrack_[track]) if (n->inT) { kill(*n, at); n->inT = false; }
}
void LivePool::tempo(double t, double bpm) {
  if (!std::isfinite(bpm) || !std::isfinite(t)) { st_.refused++; return; }
  for (Node* n : active_) if (n->kind == LiveKind::Bass || ((n->kind == LiveKind::Psyn || n->kind == LiveKind::Waves) && n->lead == n)) { bookCtl(*n, LiveEvType::Bpm, t, bpm); n->lastBpm = bpm; }   // (a pump synth: its lead; the page's tempoTo moves every node's bpm)
}
void LivePool::stopAll(double at) {   // stopAll(at): every node's voice lets go at `at`; what is booked at or after it is taken back, the gate goes low; the syllable counters and voxG start again
  const double t = std::max(at, now_); const int64_t T = sample_at_or_after(t, sr_);
  for (Node* n : active_) {
    if (n->curLive && !(n->curStop && n->stopAt <= at)) { n->curStop = true; n->stopAt = at; n->stopT = T; }
    if (n->used) { cancelFrom(*n, T); TEv off; off.T = T; off.type = LiveEvType::NoteOff; book(*n, off); rec(*n, 'o', t, 0, T); }
    n->sylN = 0; n->inT = false;
    if (n->bound && n->feed.on) { for (int k = 0; k < 12; k++) { AutoN<kAutoEng>& A = n->engL->a[k]; A.cancel(at); A.set(k < 5 ? -1 : 0, at); } }   // ENGINE TARGETS: the twelve back to their defaults
    n->engOn = false;
  }
  for (EngSt& s : engSt_) s = EngSt();
  for (PadSlot& p : pads_) for (VoxG& g : p.vg) g = VoxG();
}
double LivePool::debugRateAt(int track, int pad, int j, double t) const {
  if (pad < 0 || pad >= kLivePads || track < 0 || track >= kVoiceTracks) return std::nan("");
  const PadSlot& ps = pads_[pad]; const Node* n = j == 0 ? ps.byTrack[track] : (ps.poly.empty() ? nullptr : ps.poly[(size_t)track * kVoicePoly + (size_t)(j - 1)]);
  return n ? n->rate.at(t) : std::nan("");
}

bool LivePool::debugNode(int track, int pad, int j, LiveDebugNode* o) const {
  if (pad < 0 || pad >= kLivePads || track < 0 || track >= kVoiceTracks) return false;
  const PadSlot& ps = pads_[pad]; const Node* n = j == 0 ? ps.byTrack[track] : (ps.poly.empty() ? nullptr : ps.poly[(size_t)track * kVoicePoly + (size_t)(j - 1)]);
  if (!n) return false;
  if (n->feed.on) for (int k = 0; k < 12; k++) o->eng[k] = n->feed.a[k]; o->engBound = n->bound; o->engOn = n->engOn;
  o->tl = n->tl; o->ntl = n->ntl; o->rate = &n->rate; o->g = &n->g; o->pn = &n->pn; o->sylN = n->sylN; o->lastOn = n->lastOn; o->inT = n->inT; o->curLive = n->curLive; o->curStop = n->curStop; o->stopAt = n->stopAt; o->curCol = n->curCol;
  return true;
}
bool LivePool::debugVoxG(int track, int pad, double* sylN, double* lastT, double* lastK) const {
  if (pad < 0 || pad >= kLivePads || track < 0 || track >= kVoiceTracks || pads_[pad].vg.empty()) return false;
  const VoxG& g = pads_[pad].vg[(size_t)track]; *sylN = g.sylN; *lastT = g.lastT; *lastK = g.lastK; return true;
}

// ---- the track's one voice list (the live part) ----------------------------------------------------------------------------------------------------------------------------------------------
static inline bool live1(bool inT, bool curLive, bool curStop, double stopAt, double t) { return inT && curLive && !(curStop && stopAt <= t); }
void LivePool::chokeKill(int track, int ck, double t) {   // for (k != track) for (v of T(k)) if (v.choke === ck) kill(v, t)
  if (!ck) return;
  for (int k = 0; k < kVoiceTracks; k++) if (k != track) for (Node* o : byTrack_[k]) if (o->inT && o->choke == ck) kill(*o, t);
}
void LivePool::take(const SeqEvent& e, int choke) {
  if (e.track < 0 || e.track >= kVoiceTracks) return;
  for (Node* o : byTrack_[e.track]) if (o->inT && !live1(o->inT, o->curLive, o->curStop, o->stopAt, e.t)) o->inT = false;   // (the sweep)
  if (!e.poly) for (Node* o : byTrack_[e.track]) if (o->inT) { kill(*o, e.t); o->inT = false; }
  chokeKill(e.track, choke, e.t);
}
int LivePool::liveOnTrack(int track, double t) const {
  int c = 0; if (track >= 0 && track < kVoiceTracks) for (const Node* o : byTrack_[track]) if (live1(o->inT, o->curLive, o->curStop, o->stopAt, t)) c++;
  return c;
}
bool LivePool::oldestOnTrack(int track, uint64_t& serial) const {
  bool h = false; if (track >= 0 && track < kVoiceTracks) for (const Node* o : byTrack_[track]) if (o->inT && (!h || o->serial < serial)) { serial = o->serial; h = true; }
  return h;
}
void LivePool::releaseOldest(int track, double t) {
  Node* b = nullptr; if (track >= 0 && track < kVoiceTracks) for (Node* o : byTrack_[track]) if (o->inT && (!b || o->serial < b->serial)) b = o;
  if (b) { kill(*b, t); b->inT = false; }
}
void LivePool::bookEnd(int64_t T) { for (Node* n : active_) { TEv e; e.T = T; e.type = LiveEvType::End; book(*n, e); } }
int LivePool::active() const { int c = 0; for (const Node* n : active_) if (n->curLive && !n->done) c++; return c; }
bool LivePool::tailEnded() {
  if (fadeN_ > 0) { if (fadeLeft_ > 0) return false; tailFadeClear(); return true; }   // (cleared: the players' own pool is used again)
  bool cut = false; for (const Node* n : active_) if (n->curLive && n->done && n->quiet < 4096) cut = true;   // done by the 4 s limit, not by silence
  if (!cut) return true;
  fadeN_ = fadeLeft_ = std::max(1, (int)(0.02 * sr_)); return false;
}
void LivePool::tailFade(float* L, float* R, int frames) const {
  for (int i = 0; i < frames; i++) { const float g = (float)std::max(0, fadeLeft_ - 1 - i) / (float)fadeN_; L[i] *= g; R[i] *= g; }
}
void LivePool::releaseHeld(double at) { for (Node* n : active_) if (n->curLive && !n->curStop) kill(*n, at); }

void LivePool::kill(Node& n, double at) {   // kill(v, at) for a live voice: the gate goes low at `at`; a stop before a booked later note takes that note back
  if (!n.curLive || (n.curStop && n.stopAt <= at)) return;
  n.curStop = true; n.stopAt = at;
  const double t = std::max(at, now_); const int64_t T = sample_at_or_after(t, sr_); n.stopT = T;
  if (t < n.lastOn - 1e-6) cancelFrom(n, T);
  TEv off; off.T = T; off.type = LiveEvType::NoteOff; book(n, off); rec(n, 'o', t, 0, T);
}

// ---- rendering -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
void LivePool::deliver(Node& n, uint32_t count, LiveEvent* out, uint32_t* nout) {
  const int64_t clk = (int64_t)n.lead->eng->clock(), end = clk + (int64_t)count;   // (a pump synth lane: its lead's engine)
  int k = 0; uint32_t m = 0;
  while (k < n.ntl && n.tl[k].T < end) {
    const TEv& e = n.tl[k++]; LiveEvent& o = out[m++];
    o = LiveEvent(); o.type = e.type; o.leg = e.leg; o.acc = e.acc; o.same = e.same; o.v = e.v; o.knob = e.knob;
    if (e.T < clk) { if (e.type == LiveEvType::NoteOn) st_.late++; o.at = 0; } else o.at = (uint32_t)(e.T - clk);
  }
  if (k) { std::memmove(n.tl, n.tl + k, (size_t)(n.ntl - k) * sizeof(TEv)); n.ntl -= k; }
  *nout = m;
}

// The idle skip (LIVE ROUTE 1b). A node whose voice has ended and whose output is silent (nothing booked, the core idle, the rate lane constant) is not processed: it adds exact zeros, so nothing is mixed. Whatever
// processing it would have done is done at once by wake() when something is next booked on it (book(): a note, an off, a tempo / wobble event) or its rate lane is written without a booking (modVoice): the shell's clock and control-block grid, the core's carried state
// (the vox pitch latch). The tests compare a skipping pool with a processing one bit for bit.
void LivePool::pruneLanes(Node& n, int64_t q0) {
  const double tb0 = (double)q0 / sr_;
  n.g.prune(tb0); n.pn.prune(tb0); { const int64_t keep = (int64_t)n.lead->eng->clock() - 2 * (int64_t)LiveBass::kBlk; if (keep > 0) n.rate.prune((double)keep / sr_); if (n.feed.on) for (int k = 0; k < 12; k++) n.engL->a[k].prune((double)keep / sr_); }   // (the shell's next control block starts at or after clock - kBlk)
}
void LivePool::wake(Node& n0) {
  Node& n = *n0.lead;   // (a pump synth lane: its lead is the node that is skipped)
  if (!n.skip) return;
  n.skip = false; skipped_--;
  LiveEng& eng = *n.eng; const uint32_t lat = eng.latency();
  if (!n.started) { eng.seek((uint64_t)qEnd_); n.started = true; }   // (a node that never ran: its idle blocks leave no state a note reads, the core's go_ latches the pitch at every block: where it "started" does not show)
  eng.fastForward((uint64_t)(qEnd_ + (int64_t)lat));   // (the lanes are pruned by the next quantum that runs: the lists' values do not depend on when)
}
void LivePool::setIdleSkip(bool on) { if (!on) for (Node* n : active_) wake(*n); idleSkip_ = on; }
uint32_t LivePool::idleNodes() const { return skipped_; }

void LivePool::runNode(Node& n, int64_t q0, int frames, float* const* inL, float* const* inR) {
  if (n.lead != &n) return;   // a pump synth's lanes 1..3: their lead runs the instance for all four
  if (n.kind == LiveKind::Psyn) { runPsyn(n, q0, frames, inL, inR); return; }
  if (n.kind == LiveKind::Waves) { runWaves(n, q0, frames, inL, inR); return; }
  if (n.skip) { if (tap_) { std::memset(scr_.get(), 0, 2 * kQuantum * sizeof(float)); tap_(tapUser_, n.track, n.pad, n.j, scr_.get(), scr_.get() + kQuantum, frames, q0); } return; }   // (a skipped node's engine output is silence: a tap reads zeros, so the JS parity runs with the skip on)
  LiveEng& eng = *n.eng; const uint32_t lat = eng.latency();
  if (!n.started && idleSkip_ && n.ntl == 0) { n.skip = true; skipped_++; if (tap_) { std::memset(scr_.get(), 0, 2 * kQuantum * sizeof(float)); tap_(tapUser_, n.track, n.pad, n.j, scr_.get(), scr_.get() + kQuantum, frames, q0); } return; }   // (a node nothing was ever booked on)
  float* sL = scr_.get(); float* sR = scr_.get() + kQuantum;
  LiveEvent ev[kTimeline + 1]; uint32_t nev = 0;
  if (!n.started) {   // the first call: the shell starts at this quantum and runs lat samples of pre-roll, so that it is lat ahead of the mixer
    eng.seek((uint64_t)q0); n.started = true;
    deliver(n, lat, ev, &nev); eng.process(sL, sR, lat, ev, nev);
  }
  deliver(n, (uint32_t)frames, ev, &nev);
  eng.process(sL, sR, (uint32_t)frames, ev, nev);   // the engine's samples for [q0, q0 + frames)
  if (tap_) tap_(tapUser_, n.track, n.pad, n.j, sL, sR, frames, q0);
  if (n.curLive && !n.done && n.curStop) {   // C4: the voice ends when its gate is off and the output stays under 1e-5 for 4096 samples, or 4 s after the off
    const int64_t end = q0 + frames;
    if (end > n.stopT) {
      const int from = (int)std::max<int64_t>(0, n.stopT - q0); float pk = 0; for (int i = from; i < frames; i++) pk = std::max(pk, std::max(std::fabs(sL[i]), std::fabs(sR[i])));
      if (pk < 1e-5f) n.quiet += frames - from; else n.quiet = 0;
      if (n.quiet >= 4096 || (double)(end - n.stopT) >= 4 * sr_) n.done = true;
    }
  }
  if (idleSkip_ && n.ntl == 0 && (!n.curLive || n.done) && eng.idle()) {   // the idle skip: the rate lane must stay as it is (the idle core latches the pitch from it)
    double rv; const int64_t t0 = (int64_t)eng.clock() - 2 * (int64_t)(lat + 1);
    if (n.rate.constFrom(t0 > 0 ? (double)t0 / sr_ : 0.0, &rv)) { n.skip = true; skipped_++; }
  }
  if (fadeN_ > 0) tailFade(sL, sR, frames);
  // the page's GainNode and StereoPanner after the node (__tcPost), then into the track's input
  float* oL = inL ? inL[n.track] : nullptr; float* oR = inR ? inR[n.track] : nullptr; if (!oL) return;
  const double dt = 1 / sr_, tb0 = (double)q0 / sr_, tb1 = tb0 + frames * dt;
  pruneLanes(n, q0);
  double gc = 0, pc = 0; const bool gok = n.g.constBlk(tb0, tb1, &gc), pok = n.pn.constBlk(tb0, tb1, &pc);
  const bool mono = n.kind == LiveKind::Acid || n.kind == LiveKind::Mach;   // mono engines (two equal channels): the StereoPanner's mono law, as their renders
  for (int i = 0; i < frames; i++) {
    const double t = tb0 + i * dt, g = gok ? gc : n.g.at(t), p = pok ? pc : n.pn.at(t);
    const double l = (double)sL[i] * g, r = (double)sR[i] * g;
    double a, b;
    if (mono) { const double x = (p + 1) * kPi / 4; a = l * std::cos(x); b = l * std::sin(x); }
    else if (p <= 0) { const double x = (p + 1) * kPi / 2; a = l + r * std::cos(x); b = r * std::sin(x); }
    else { const double x = p * kPi / 2; a = l * std::cos(x); b = r + l * std::sin(x); }
    oL[i] = (float)((double)oL[i] + (double)(float)a);
    if (oR) oR[i] = (float)((double)oR[i] + (double)(float)b); else oL[i] = (float)((double)oL[i] + (double)(float)b);
  }
}

// step C: a pump synth's lead node, runNode for the four lanes at once. The lanes' timelines are delivered against the one engine's clock, merged (by sample, then lane), played into the instance once; the C4 end of each
// lane's voice is judged on the shared output; the node is skipped when every lane is quiet and the engine sleeps (its rate lanes need not be constant: an asleep instance reads none); the lead's gain / pan after.
void LivePool::runPsyn(Node& n, int64_t q0, int frames, float* const* inL, float* const* inR) {
  float* sL = scr_.get(); float* sR = scr_.get() + kQuantum;
  auto silentTap = [&]() { if (tap_) { std::memset(sL, 0, 2 * kQuantum * sizeof(float)); tap_(tapUser_, n.track, n.pad, n.j, sL, sR, frames, q0); } };
  if (n.skip) { silentTap(); return; }
  LiveEng& eng = *n.eng;
  int booked = 0; for (Node* l : n.grp) if (l) booked += l->ntl;
  if (!n.started && idleSkip_ && booked == 0) { n.skip = true; skipped_++; silentTap(); return; }
  if (!n.started) { eng.seek((uint64_t)q0); n.started = true; }   // (latency 0: no pre-roll)
  PsynEng& pe = static_cast<PsynEng&>(eng); PadSlot& ps = pads_[n.pad];
  // BUILT-IN SEQUENCER: a pad whose Sequencer is On keeps the instance it binds (its pattern plays on that track), so it binds for a NOTE only: the tempo (booked on every lead at PLAY) or an off must not bind it
  // to a track the pad does not play on. (Other pads bind for anything booked, as before: nothing is heard from an instance with no note, and it goes back after a second.)
  if (!pe.bound() && booked > 0 && pe.armed()) { booked = 0; for (Node* l : n.grp) if (l) for (int i = 0; i < l->ntl; i++) if (l->tl[i].type == LiveEvType::NoteOn) booked++; }
  if (!pe.bound() && booked > 0) {   // a note (or an off) for a track with no instance: a free one of the pad's (none free: the node stays silent, counted noNode)
    bool got = false;
    for (size_t i = 0; i < ps.psi.size() && !got; i++) if (!ps.psiOwner[i]) { ps.psiOwner[i] = &n; pe.bind(ps.psi[i].get()); got = true; }
    (void)got;
  }
  uint32_t m = 0;
  for (int j = 0; j < kVoicePoly; j++) { Node* l = n.grp[j]; if (!l) continue; uint32_t k = 0; deliver(*l, (uint32_t)frames, evs_.get() + m, &k); for (uint32_t i = m; i < m + k; i++) evs_[i].lane = (uint8_t)j; m += k; }
  for (uint32_t i = 1; i < m; i++) { const LiveEvent x = evs_[i]; uint32_t k = i; while (k > 0 && (evs_[k - 1].at > x.at || (evs_[k - 1].at == x.at && evs_[k - 1].lane > x.lane))) { evs_[k] = evs_[k - 1]; k--; } evs_[k] = x; }   // (stable: each lane's own order kept)
  if (!pe.bound()) for (uint32_t i = 0; i < m; i++) if (evs_[i].type == LiveEvType::NoteOn) st_.noNode++;   // every instance of the pad is sounding on other tracks: this note is not heard
  eng.process(sL, sR, (uint32_t)frames, evs_.get(), m);
  if (tap_) tap_(tapUser_, n.track, n.pad, n.j, sL, sR, frames, q0);
  const int64_t end = q0 + frames;
  bool quiet = true;
  for (Node* l : n.grp) {
    if (!l) continue;
    if (l->curLive && !l->done && l->curStop && end > l->stopT) {   // C4 on the shared output
      const int from = (int)std::max<int64_t>(0, l->stopT - q0); float pk = 0; for (int i = from; i < frames; i++) pk = std::max(pk, std::max(std::fabs(sL[i]), std::fabs(sR[i])));
      if (pk < 1e-5f) l->quiet += frames - from; else l->quiet = 0;
      if (l->quiet >= 4096 || (double)(end - l->stopT) >= 4 * sr_) l->done = true;
    }
    if (l->ntl != 0 || (l->curLive && !l->done)) quiet = false;
  }
  if (quiet && eng.idle() && pe.bound() && !eng.failed()) {   // the voices have ended and the instance sleeps (no note held, a second of silence): it goes back to the pad (a failed node keeps its broken one)
    PsynLiveInst* p = pe.unbind(); for (size_t i = 0; i < ps.psi.size(); i++) if (ps.psi[i].get() == p) ps.psiOwner[i] = nullptr;
  }
  if (idleSkip_ && quiet && eng.idle()) { n.skip = true; skipped_++; }
  if (fadeN_ > 0) tailFade(sL, sR, frames);
  float* oL = inL ? inL[n.track] : nullptr; float* oR = inR ? inR[n.track] : nullptr; if (!oL) return;
  const double dt = 1 / sr_, tb0 = (double)q0 / sr_, tb1 = tb0 + frames * dt;
  for (Node* l : n.grp) if (l) pruneLanes(*l, q0);
  double gc = 0, pc = 0; const bool gok = n.g.constBlk(tb0, tb1, &gc), pok = n.pn.constBlk(tb0, tb1, &pc);
  for (int i = 0; i < frames; i++) {
    const double t = tb0 + i * dt, g = gok ? gc : n.g.at(t), p = pok ? pc : n.pn.at(t);
    const double l = (double)sL[i] * g, r = (double)sR[i] * g;
    double a, b;
    if (p <= 0) { const double x = (p + 1) * kPi / 2; a = l + r * std::cos(x); b = r * std::sin(x); }
    else { const double x = p * kPi / 2; a = l * std::cos(x); b = r + l * std::sin(x); }
    oL[i] = (float)((double)oL[i] + (double)(float)a);
    if (oR) oR[i] = (float)((double)oR[i] + (double)(float)b); else oL[i] = (float)((double)oL[i] + (double)(float)b);
  }
}

// n1/waves-live: a waves live lead node, runPsyn's order with the runner's latency: bound at a NOTE (the tempo every lead gets at PLAY, an off or a knob must not take one of the pad's runners for a track that plays
// nothing); the first call runs lat() samples of pre-roll (the L4 run-ahead, as runNode); the four lanes' events merged (by sample, then lane) into the one engine; C4 per lane on the shared output; the runner goes back
// when every lane's voice has ended and it sleeps (no note held, two seconds quiet); the lead's gain / pan after.
void LivePool::runWaves(Node& n, int64_t q0, int frames, float* const* inL, float* const* inR) {
  float* sL = scr_.get(); float* sR = scr_.get() + kQuantum;
  auto silentTap = [&]() { if (tap_) { std::memset(sL, 0, 2 * kQuantum * sizeof(float)); tap_(tapUser_, n.track, n.pad, n.j, sL, sR, frames, q0); } };
  if (n.skip) { silentTap(); return; }
  LiveEng& eng = *n.eng; WavesEng& we = static_cast<WavesEng&>(eng); PadSlot& ps = pads_[n.pad];
  int booked = 0, notes = 0; for (Node* l : n.grp) if (l) { booked += l->ntl; for (int i = 0; i < l->ntl; i++) if (l->tl[i].type == LiveEvType::NoteOn) notes++; }
  if (!n.started && idleSkip_ && booked == 0) { n.skip = true; skipped_++; silentTap(); return; }
  if (!we.bound() && notes > 0) for (size_t i = 0; i < ps.wli.size(); i++) if (!ps.wliOwner[i]) { ps.wliOwner[i] = &n; we.bind(ps.wli[i].get()); break; }   // (none free: silent, the notes counted noNode)
  auto merged = [&](uint32_t count) {
    uint32_t m = 0;
    for (int j = 0; j < kVoicePoly; j++) { Node* l = n.grp[j]; if (!l) continue; uint32_t k = 0; deliver(*l, count, evs_.get() + m, &k); for (uint32_t i = m; i < m + k; i++) evs_[i].lane = (uint8_t)j; m += k; }
    for (uint32_t i = 1; i < m; i++) { const LiveEvent x = evs_[i]; uint32_t k = i; while (k > 0 && (evs_[k - 1].at > x.at || (evs_[k - 1].at == x.at && evs_[k - 1].lane > x.lane))) { evs_[k] = evs_[k - 1]; k--; } evs_[k] = x; }
    if (!we.bound()) for (uint32_t i = 0; i < m; i++) if (evs_[i].type == LiveEvType::NoteOn) st_.noNode++;
    return m;
  };
  if (!n.started) { const uint32_t lat = eng.latency(); eng.seek((uint64_t)q0); n.started = true; const uint32_t m = merged(lat); eng.process(sL, sR, lat, evs_.get(), m); }   // (lat <= kQuantum: the scratch holds it)
  const uint32_t m = merged((uint32_t)frames);
  eng.process(sL, sR, (uint32_t)frames, evs_.get(), m);
  if (tap_) tap_(tapUser_, n.track, n.pad, n.j, sL, sR, frames, q0);
  const int64_t end = q0 + frames;
  bool quiet = true;
  for (Node* l : n.grp) {
    if (!l) continue;
    if (l->curLive && !l->done && l->curStop && end > l->stopT) {   // C4 on the shared output
      const int from = (int)std::max<int64_t>(0, l->stopT - q0); float pk = 0; for (int i = from; i < frames; i++) pk = std::max(pk, std::max(std::fabs(sL[i]), std::fabs(sR[i])));
      if (pk < 1e-5f) l->quiet += frames - from; else l->quiet = 0;
      if (l->quiet >= 4096 || (double)(end - l->stopT) >= 4 * sr_) l->done = true;
    }
    if (l->ntl != 0 || (l->curLive && !l->done)) quiet = false;
  }
  if (quiet && eng.idle() && we.bound()) { waves::WavesLive* w = we.unbind(); for (size_t i = 0; i < ps.wli.size(); i++) if (ps.wli[i].get() == w) ps.wliOwner[i] = nullptr; }
  if (idleSkip_ && quiet && (eng.idle() || !we.bound())) { n.skip = true; skipped_++; }
  if (fadeN_ > 0) tailFade(sL, sR, frames);
  mixOut(n, q0, frames, sL, sR, inL, inR);
}

// The lead's GainNode and StereoPanner (__tcPost), then into the track's input: runNode's tail (runPsyn has its own copy, unchanged).
void LivePool::mixOut(Node& n, int64_t q0, int frames, const float* sL, const float* sR, float* const* inL, float* const* inR) {
  float* oL = inL ? inL[n.track] : nullptr; float* oR = inR ? inR[n.track] : nullptr; if (!oL) return;
  const double dt = 1 / sr_, tb0 = (double)q0 / sr_, tb1 = tb0 + frames * dt;
  for (Node* l : n.grp) if (l) pruneLanes(*l, q0);
  double gc = 0, pc = 0; const bool gok = n.g.constBlk(tb0, tb1, &gc), pok = n.pn.constBlk(tb0, tb1, &pc);
  for (int i = 0; i < frames; i++) {
    const double t = tb0 + i * dt, g = gok ? gc : n.g.at(t), p = pok ? pc : n.pn.at(t);
    const double l = (double)sL[i] * g, r = (double)sR[i] * g;
    double a, b;
    if (p <= 0) { const double x = (p + 1) * kPi / 2; a = l + r * std::cos(x); b = r * std::sin(x); }
    else { const double x = p * kPi / 2; a = l * std::cos(x); b = r + l * std::sin(x); }
    oL[i] = (float)((double)oL[i] + (double)(float)a);
    if (oR) oR[i] = (float)((double)oR[i] + (double)(float)b); else oL[i] = (float)((double)oL[i] + (double)(float)b);
  }
}

void LivePool::knob(int track, int k, double v, double t) {
  if (track < 0 || track >= kVoiceTracks || k < 1 || k > 8 || !std::isfinite(v) || !std::isfinite(t)) { st_.refused++; return; }
  for (Node* n : byTrack_[track]) if (n->kind == LiveKind::Waves && n->lead == n) { TEv e; e.T = sample_at_or_after(std::max(t, now_), sr_); e.type = LiveEvType::Knob; e.v = v; e.knob = (uint8_t)k; book(*n, e); }
}

void LivePool::seqGo(bool on, double at) {
  if (!std::isfinite(at)) { st_.refused++; return; }
  SqT x; x.T = sample_at_or_after(at, sr_); x.at = at; x.on = on;
  if (nsq_ == 8) { sqApply(sq_[0]); for (int i = 1; i < nsq_; i++) sq_[i - 1] = sq_[i]; nsq_--; }   // (eight waiting: the oldest is taken now)
  int pos = nsq_; while (pos > 0 && sq_[pos - 1].T > x.T) { sq_[pos] = sq_[pos - 1]; pos--; }
  sq_[pos] = x; nsq_++;
}

void LivePool::render(float* const* inL, float* const* inR, int frames, int64_t frame0) {
  if (frames <= 0 || frames > kQuantum) return;
  { int k = 0; while (k < nsq_ && sq_[k].T <= frame0) sqApply(sq_[k++]); if (k) { for (int i = k; i < nsq_; i++) sq_[i - k] = sq_[i]; nsq_ -= k; } }   // BUILT-IN SEQUENCERS: the starts / stops due at this quantum
  for (Node* n : active_) runNode(*n, frame0, frames, inL, inR);
  if (fadeLeft_ > 0) fadeLeft_ -= frames;
  qEnd_ = frame0 + frames; lastQ0_ = frame0;
}

}  // namespace thunder
