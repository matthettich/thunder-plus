// U33: the …pump synths hosted natively (pumpsynth.h). The render is PsynCore.render / finish / latency of pump/synth/pump-synth-engine.js, line for line.
#include "engine/pumpsynth.h"

#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <mutex>

#include "engine/xeng_util.h"
#include "rt/jsmath.h"

// pump's C interface (core/pump: wasm/pump_synth.cpp, built strict as thunder_pump_synth; the same entry points pump-synth.wasm exports). Where pump is not built (MSVC, THUNDER_WITH_PUMP=OFF)
// every instance is refused (make() is false), as a pump effect slot is left out there.
#if defined(THUNDER_HAVE_PUMP)
extern "C" {
int psyn_types();
int psyn_nparams(int type);
float* psyn_stage();
int psyn_new(int type, double sr);
void psyn_free(int h);
float* psyn_values(int h);
void psyn_commit(int h);
void psyn_midi(int h, int frame, int status, int d1, int d2);
float* psyn_out(int ch);
void psyn_process(int h, int n);
int psyn_latency(int h);
void psyn_tempo(int h, double bpm);
float* psyn_buf(int n);
void psyn_file(int h, int n, double sr);
void psyn_file_slot(int h, int slot, int n, double sr);
int psyn_warm_type(int type, int units);
// PL (host builds: third_party/prepare-pump.sh): an instance outside the handle table, played into the caller's buffers
void* psyn_prepare(int type, double sr, const float* values, int n);
void psyn_discard(void* inst);
float* psyn_i_values(void* inst);
int psyn_i_nvalues(void* inst);
void psyn_i_commit(void* inst);
void psyn_i_midi(void* inst, int frame, int status, int d1, int d2);
void psyn_i_process(void* inst, float* L, float* R, int n);
int psyn_i_latency(void* inst);
void psyn_i_tempo(void* inst, double bpm);
void psyn_i_file(void* inst, const float* data, int n, double sr);
void psyn_i_file_slot(void* inst, int slot, const float* data, int n, double sr);
}
#else
static int psyn_nparams(int) { return 0; }
static float* psyn_stage() { static float st[512]; return st; }
static int psyn_new(int, double) { return -1; }
static void psyn_free(int) {}
static float* psyn_values(int) { return nullptr; }
static void psyn_commit(int) {}
static void psyn_midi(int, int, int, int, int) {}
static float* psyn_out(int) { static float o[4096]; return o; }
static void psyn_process(int, int) {}
static int psyn_latency(int) { return 0; }
static void psyn_tempo(int, double) {}
static float* psyn_buf(int) { return nullptr; }
static void psyn_file_slot(int, int, int, double) {}
static int psyn_warm_type(int, int) { return 0; }
static void* psyn_prepare(int, double, const float*, int) { return nullptr; }
static void psyn_discard(void*) {}
static float* psyn_i_values(void*) { return nullptr; }
static int psyn_i_nvalues(void*) { return 0; }
static void psyn_i_commit(void*) {}
static void psyn_i_midi(void*, int, int, int, int) {}
static void psyn_i_process(void*, float*, float*, int) {}
static int psyn_i_latency(void*) { return 0; }
static void psyn_i_tempo(void*, double) {}
static void psyn_i_file_slot(void*, int, const float*, int, double) {}
#endif

namespace thunder {
using namespace xe;

#include "engine/pumpsynthtable.inc"
// The table is generated from the pinned pump and holds all 21 instruments (pump PR #14 added ACID, KIT, MODAL, PHASE, PRISM, VECTOR, ZIP, BREAK as ids 13-20, appended: the first 13 keep their ids). This host runs
// all 21 for the RENDERED path (xeng_psyn) and, through PsynLiveInst, in the live host (step C: the live twins, engine/live_pool.cpp).
static_assert(kPsynDefN == kPsynTypes, "the table holds exactly the hosted instruments");

namespace {
int maxParams() { int m = 0; for (int i = 0; i < kPsynTypes; i++) m = kPsynDefs[i].n > m ? kPsynDefs[i].n : m; return m; }
const bool kTableOk = maxParams() <= kPsynMaxParams;

// KINDS of pump-synth-engine.js: key, plugin key, type id, len, trim, kit, drums, bpm. (The page's order is by type id: pmono 0 ... pwob 12 after plife 10 / pfreeze 11, then pacid 13 ... pbreak 20.)
// KIT's drums (8) the page derives from its parameter names as for the other kits; BREAK is a kit of K.slices = 16 slices (K.drums = K.slices).
const PsynKind kKinds[kPsynTypes] = {
  {"pmono", "mono", 0, 2, 1, false, 0, false},   {"ppoly", "poly", 1, 4, 1.5, false, 0, false}, {"pcoil", "coil", 2, 4, 1, false, 0, false},   {"porbit", "orbit", 3, 3, 1, false, 0, false},
  {"pfold", "fold", 4, 2, 1, false, 0, false},   {"pgloss", "gloss", 5, 2, 1, false, 0, false}, {"ptract", "tract", 6, 4, 1, false, 0, false},
  {"pstrike", "strike", 7, 1.5, 1, true, 8, false}, {"pboing", "boing", 8, 1.5, 1, true, 8, false}, {"px0x", "x0x", 9, 1.5, 1, true, 11, false},
  {"plife", "life", 10, 1.5, 1, true, 8, false}, {"pfreeze", "freeze", 11, 4, 1, false, 0, false}, {"pwob", "wob", 12, 2, 1, false, 0, true},
  {"pacid", "acid", 13, 1.5, 1, false, 0, false}, {"pkit", "kit", 14, 1.5, 1, true, 8, false},   {"pmodal", "modal", 15, 3, 1, false, 0, false}, {"pphase", "phase", 16, 2, 1, false, 0, false},
  {"pprism", "prism", 17, 3, 1, false, 0, false}, {"pvector", "vector", 18, 3, 1, false, 0, false}, {"pzip", "zip", 19, 3, 1, false, 0, true}, {"pbreak", "break", 20, 2, 1, true, 16, true},
};
// BREAK (K.slices): a slice plays on through the break until another takes over, so the render sends all notes off (CC 123) with the note-off (PsynCore.render)
constexpr int kTypePrism = 17, kTypeZip = 19, kTypeBreak = 20;
inline bool slices(const PsynKind* K) { return K->type == kTypeBreak; }
// FIXED of pump-synth-engine.js: px0x {seq_mode: 0}, plife {mode: 0}, pacid {seq_mode: 0}, pbreak {seq_mode: 0} (the plugins' own sequencers off: the tracker plays them)
inline const char* fixedSym(int type) { return type == 9 || type == 13 || type == kTypeBreak ? "seq_mode" : type == 10 ? "mode" : nullptr; }

// Math.fround of a double without the C++ conversion's undefined behaviour above the float range (a value at or above FLT_MAX + half an ulp is Infinity)
inline float fround(double d) {
  if (d != d) return std::nanf("");
  if (d >= 3.4028235677973366e38) return INFINITY;
  if (d <= -3.4028235677973366e38) return -INFINITY;
  return (float)d;
}
inline bool refused(int type, double rate) { return type < 0 || type >= kPsynTypes || !(rate > 1000.0 && rate <= 768000.0); }   // psyn_new's own refusal
inline bool hasSources(int type) { return type == kTypePrism || type == kTypeZip || type == kTypeBreak; }
// A File slot's sound as the page hands it over (PsynCore.render / the worklet: n = min(length, round(sr * sec)), psyn_buf refuses n < 1 or > 192000 * 40): its length, 0 for none
int fileLen(int type, const PsynFileSlot& f) {
  if (!f.data || !(f.len > 0)) return 0;
  const double nn = mn(f.len, js_round(f.sr * psyn_file_secs(type)));
  return nn == nn && nn >= 1 && nn <= 192000.0 * 40 ? (int)nn : 0;
}
const PsynFileSlot* fileSlot(const PsynFile& F, int slot) { return slot == 0 ? &F : slot == 1 ? &F.b : nullptr; }
// psyn_warm_type until 0, at most kPsynWarmCalls calls (the review of #640: the loop had no bound). false: the bound was reached
bool warmAll(int type) {
  for (int k = 0; k < kPsynWarmCalls; k++) if (psyn_warm_type(type, 1 << 20) <= 0) return true;
  return psyn_warm_type(type, 0) <= 0;   // (0 units: only asks how many are left)
}
// the control threads among themselves (pump's stage, handle table and warm caches are process-global); NEVER taken on the audio thread
std::mutex& ctlMu() { static std::mutex m; return m; }
}  // namespace

int psyn_file_slots(int type) { return type == 11 || type == kTypeZip || type == kTypeBreak ? 1 : type == kTypePrism ? 2 : 0; }
double psyn_file_secs(int type) { return type == kTypeBreak ? 30 : 20; }
const PsynKind* psyn_kind(int type) { return type >= 0 && type < kPsynTypes ? &kKinds[type] : nullptr; }
const PsynKind* psyn_kind_by_key(const char* key) { for (const PsynKind& k : kKinds) if (std::strcmp(k.key, key) == 0) return &k; return nullptr; }
int psyn_param_count(int type) { return type >= 0 && type < kPsynDefN && kTableOk ? kPsynDefs[type].n : 0; }
const PsynParamInfo* psyn_param(int type, int i) {
  if (type < 0 || type >= kPsynDefN || i < 0 || i >= kPsynDefs[type].n) return nullptr;
  return &kPsynParams[kPsynDefs[type].first + i];
}
int psyn_param_index(int type, const char* sym) {
  for (int i = 0, n = psyn_param_count(type); i < n; i++) if (std::strcmp(kPsynParams[kPsynDefs[type].first + i].sym, sym) == 0) return i;
  return -1;
}
const PsynKind* psyn_kind_of_key(const char* key, size_t n, bool* live) {
  if (live) *live = false;
  char b[32]; if (!key || n == 0 || n >= sizeof b) return nullptr;
  std::memcpy(b, key, n); b[n] = 0;
  if (const PsynKind* k = psyn_kind_by_key(b)) return k;
  if (b[n - 1] != 'l') return nullptr;
  b[n - 1] = 0;
  const PsynKind* k = psyn_kind_by_key(b);
  if (k && live) *live = true;
  return k;
}
const char* psyn_pad_key(const char* sym) {
  if (!std::strcmp(sym, "drive")) return "o_drive";
  if (!std::strcmp(sym, "tune")) return "o_tune";
  if (!std::strcmp(sym, "level")) return "o_level";
  return sym;
}

PsynPad::PsynPad() { for (double& x : v) x = std::nan(""); }
void PsynPad::setDefaults() { for (int i = 0, n = psyn_param_count(type); i < n; i++) v[i] = kPsynParams[kPsynDefs[type].first + i].def; }

// ---- PumpSynth -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
bool PumpSynth::make(int type, double sr, const double* values, int n) {
  destroy();
  std::lock_guard<std::mutex> lk(ctlMu());
  if (type < 0 || type >= kPsynTypes || !kTableOk || psyn_nparams(type) != kPsynDefs[type].n) return false;
  float* st = psyn_stage();
  for (int i = 0; i < kPsynDefs[type].n && i < 512; i++) {
    const double v = values && i < n ? values[i] : std::nan("");
    st[i] = std::isfinite(v) ? fround(v) : std::nanf("");   // unwritten (NaN) = the default, as pump's stage; a non-finite value is the default, as the page's render
  }
  h_ = psyn_new(type, sr); type_ = h_ >= 0 ? type : -1;
  // PRISM / ZIP / BREAK: psyn_new's sync() has said which built-in sounds this instance plays; make them now, to the end (control thread), so psyn_process never finishes one itself
  // (pump's lazy warm: allocations and up to hundreds of ms inside the block). FREEZE needs nothing here: PUMP_FREEZE_EAGER builds its seven spectra in psyn_new.
  if (h_ >= 0 && hasSources(type) && !warmAll(type)) { psyn_free(h_); h_ = -1; type_ = -1; }   // bounded (kPsynWarmCalls): refused rather than played half warm
  return h_ >= 0;
}
void PumpSynth::destroy() { if (h_ >= 0) { std::lock_guard<std::mutex> lk(ctlMu()); psyn_free(h_); } h_ = -1; }
int PumpSynth::latency() const { return h_ >= 0 ? psyn_latency(h_) : 0; }
void PumpSynth::tempo(double bpm) { if (h_ >= 0) psyn_tempo(h_, bpm); }
void PumpSynth::file(const float* mono, int n, double sr, int slot) {
  if (h_ < 0 || !mono || n < 1 || slot < 0 || slot >= psyn_file_slots(type_)) return;
  float* p = psyn_buf(n); if (!p) return;
  std::memcpy(p, mono, (size_t)n * sizeof(float));
  psyn_file_slot(h_, slot, n, sr);   // the analysis (FREEZE / ZIP spectra, PRISM's analyse, BREAK's copy) runs here, on this (control) thread
}
void PumpSynth::set(int i, double v) {
  if (h_ < 0) return;
  float* p = psyn_values(h_); if (!p) return;
  if (i < 0 || i >= psyn_param_count(type_)) return;
  p[i] = fround(v);
  psyn_commit(h_);
}
void PumpSynth::midi(int frame, int status, int d1, int d2) { if (h_ >= 0) psyn_midi(h_, frame, status, d1, d2); }
void PumpSynth::process(int n) { if (h_ >= 0) psyn_process(h_, n); }
const float* PumpSynth::out(int ch) { return psyn_out(ch); }
void PumpSynth::builtins() {
  // an instance per built-in source: make() builds it (FREEZE: all seven spectra, which are ZIP's too; PRISM: the analysed source A; BREAK: the break), then a block
  auto each = [](int type, const char* sym, int from, int to) {
    const int src = psyn_param_index(type, sym);
    for (int a = from; a <= to; a++) {
      double v[kPsynMaxParams]; for (double& x : v) x = std::nan("");
      if (src >= 0) v[src] = a;
      PumpSynth s; if (!s.make(type, 48000.0, v, kPsynDefs[type].n)) continue;
      s.process(256);
    }
  };
  each(11, "source", 1, 7);                                   // FREEZE: 0 is File
  each(kTypePrism, "source_a", 1, 7);                         // PRISM: 0 is File A (source B 2..8 are the same seven)
  { const PsynParamInfo* p = psyn_param(kTypeBreak, psyn_param_index(kTypeBreak, "source"));
    each(kTypeBreak, "source", 0, p ? (int)p->mx - 1 : -1); }   // BREAK: the last one is File
}

// ---- PL: the live host's instances (pumpsynth.h) -------------------------------------------------------------------------------------------------------------------------------------------
namespace {
// the plugin's values as pump stages them (float; NaN = the default; a non-finite value is the default, as the page's render)
int stageOf(int type, const double* values, int n, float* st) {
  const int np = kPsynDefs[type].n < 512 ? kPsynDefs[type].n : 512;
  for (int i = 0; i < np; i++) { const double v = values && i < n ? values[i] : std::nan(""); st[i] = std::isfinite(v) ? fround(v) : std::nanf(""); }
  return np;
}
bool liveTypeOk(int type) { return type >= 0 && type < kPsynTypes && kTableOk && psyn_nparams(type) == kPsynDefs[type].n; }
}  // namespace

bool psyn_live_available() {
#if defined(THUNDER_HAVE_PUMP)
  return true;
#else
  return false;
#endif
}
size_t psyn_live_inst_bytes(int type, double sr) {
  // measured 6 Dec (pump eadd48d, psyn_prepare at 48 kHz, the shared warm caches and a File source's analysis (FREEZE, ZIP, PRISM, BREAK; web 791) not counted): MONO 44 K, POLY 58 K, COIL 5.07 M, ORBIT 72 K, FOLD 63 K, GLOSS 472 K, TRACT 106 K, STRIKE 616 K, BOING 2.82 M,
  // X0X 54 K, LIFE 351 K, FREEZE 620 K, WOB 94 K, ACID 43 K, KIT 50 K, MODAL 72 K, PHASE 80 K, PRISM 119 K, VECTOR 210 K, ZIP 2.94 M, BREAK 2.73 M
  static const size_t kB[kPsynTypes] = {43792, 57712, 5069408, 71760, 63024, 472464, 105824, 615584, 2819616, 53904, 350784, 619984, 94336, 42704, 50272, 71600, 79872, 119216, 210432, 2935232, 2731296};
  if (type < 0 || type >= kPsynTypes) return 0;
  const double k = sr > 48000 ? sr / 48000 : 1;
  return (size_t)((double)kB[type] * 1.25 * k);
}
bool PsynLiveInst::make(int type, double sr, const double* values, int n, const PsynFile* file) {
  destroy();
  if (!liveTypeOk(type) || refused(type, sr)) return false;
  float st[512]; const int np = stageOf(type, values, n, st);
  std::lock_guard<std::mutex> lk(ctlMu());
  void* p = psyn_prepare(type, sr, st, np);
  if (!p) return false;
  if (hasSources(type) && !warmAll(type)) { psyn_discard(p); return false; }   // every source the values ask for (psyn_prepare's sync() asked for them), finished here
  // the File sources (FREEZE, ZIP, PRISM A / B, BREAK): copied and analysed by the instrument (allocates, tens to hundreds of ms: here, before any audio thread sees the instance)
  if (file) for (int sl = 0, ns = psyn_file_slots(type); sl < ns; sl++) { const PsynFileSlot* f = fileSlot(*file, sl); const int fn = fileLen(type, *f); if (fn > 0) psyn_i_file_slot(p, sl, f->data, fn, f->sr); }
  p_ = p; type_ = type;
  return true;
}
void PsynLiveInst::destroy() { if (p_) { std::lock_guard<std::mutex> lk(ctlMu()); psyn_discard(p_); } p_ = nullptr; type_ = -1; }
int PsynLiveInst::latency() const { return p_ ? psyn_i_latency(p_) : 0; }
float* PsynLiveInst::values() { return p_ ? psyn_i_values(p_) : nullptr; }
int PsynLiveInst::nvalues() const { return p_ ? psyn_i_nvalues(p_) : 0; }
void PsynLiveInst::commit() { if (p_) psyn_i_commit(p_); }
void PsynLiveInst::midi(int frame, int status, int d1, int d2) { if (p_) psyn_i_midi(p_, frame, status, d1, d2); }
void PsynLiveInst::tempo(double bpm) { if (p_) psyn_i_tempo(p_, bpm); }
void PsynLiveInst::process(float* L, float* R, int n) { if (p_) psyn_i_process(p_, L, R, n); }

bool psyn_warm_for(int type, double sr, const double* values, int n) {
  if (!liveTypeOk(type) || refused(type, sr)) return false;
  if (!hasSources(type)) return true;
  float st[512]; const int np = stageOf(type, values, n, st);
  std::lock_guard<std::mutex> lk(ctlMu());
  void* p = psyn_prepare(type, sr, st, np);   // its sync() asks for the sources these values play
  if (!p) return false;
  const bool ok = warmAll(type);
  psyn_discard(p);
  return ok;
}

void psyn_live_prime(int type) {
  static std::atomic<bool> done[kPsynTypes];
  if (!liveTypeOk(type) || done[type].load(std::memory_order_acquire)) return;
  PsynLiveInst s; if (!s.make(type, 48000.0, nullptr, 0)) return;
  float L[256], R[256];
  const PsynKind* K = psyn_kind(type); const int note = K && K->kit ? 48 : 60;
  s.tempo(120.0);
  s.midi(0, 0xE0, 0, 72); s.midi(1, 0x90, note, 100); s.midi(2, 0x90, note + 7, 90); s.process(L, R, 256);
  s.midi(0, 0xE0, 127, 127); s.midi(10, 0x80, note, 0); s.midi(11, 0x80, note + 7, 0); s.midi(12, 0xB0, 123, 0); s.process(L, R, 256);
  for (int b = 0; b < 4; b++) s.process(L, R, 256);
  float* v = s.values(); if (v && s.nvalues() > 0) { s.commit(); s.process(L, R, 64); }
  done[type].store(true, std::memory_order_release);
}

// ---- the rendered path -------------------------------------------------------------------------------------------------------------------------------------------------------------------------
namespace {
struct Plan {
  const PsynKind* K = nullptr; bool ok = false;
  double rate = 0, holdS = 0, offAt = 0, maxS = 0; int note = 60, vel = 100;
};
Plan planOf(const PsynPad& P, double sr, double hold, double vlen) {
  Plan q; q.K = psyn_kind(P.type); if (!q.K) return q;
  const double tune = orz(P.tune), semis = q.K->kit ? 0 : js_round(tune), frac = tune - semis;
  q.rate = sr * js_pow(2, -frac / 12);
  if (refused(P.type, q.rate)) return q;
  q.ok = true;
  const double kd = mx(0, mn((q.K->drums ? q.K->drums : 8) - 1, js_round(orz(P.kd))));
  const int wk = (int)kd;   // an integer 0..drums-1
  static const int kWhite[7] = {0, 2, 4, 5, 7, 9, 11};
  q.note = q.K->kit ? 48 + kWhite[wk % 7] + 12 * (wk / 7) : (int)mx(0, mn(127, 60 + semis));
  q.vel = (int)mx(1, mn(127, js_round(orv(P.vel, 100))));
  q.holdS = mn(12, mx(0.02, orv(hold, orv(vlen, q.K->len))));
  q.offAt = js_round(q.holdS * q.rate);
  q.maxS = js_round(mn(12, q.holdS + 8) * q.rate);
  return q;
}
}  // namespace

bool xeng_psyn_accepts(const PsynPad& P, double sr) {
#if defined(THUNDER_HAVE_PUMP)
  return planOf(P, sr, 0, 0).ok;
#else
  (void)P; (void)sr; return false;
#endif
}

int xeng_psyn_latency(int type, double sr) {
  const double r = orv(sr, 48000);
  if (refused(type, r)) return 0;
  PumpSynth s; if (!s.make(type, r, nullptr, 0)) return 0;
  return s.latency();
}

size_t xeng_psyn_st(const PsynPad& P, double sr, double hold, double vlen, double bpm, const PsynFile* file, float* out, float* outR, size_t cap, bool* stereo) {
  if (stereo) *stereo = false;
  const Plan q = planOf(P, sr, hold, vlen);
  if (!q.ok) { if (out && cap >= 1) out[0] = 0; return out ? (cap >= 1 ? 1 : 0) : 1; }   // Float32Array(1)
  const size_t work = (size_t)q.maxS + (size_t)kPsynBlock;   // raw = new Float32Array(maxS + BLK)
  if (!out) return work;
  if (cap < work) return 0;

  // values staged: the page's st[i] = fx[sym] != null ? fx[sym] : P[al(sym)], a number that is finite or the default
  double v[kPsynMaxParams];
  const int np = kPsynDefs[q.K->type].n;
  for (int i = 0; i < np; i++) v[i] = P.v[i];
  if (const char* f = fixedSym(q.K->type)) { const int i = psyn_param_index(q.K->type, f); if (i >= 0) v[i] = 0; }   // FIXED: X0X's, ACID's and BREAK's own sequencers off, LIFE's mode 0
  PumpSynth s;
  if (!s.make(q.K->type, q.rate, v, np)) { out[0] = 0; return 1; }   // h < 0: Float32Array(1)
  if (bpm > 0) s.tempo(bpm);                                          // the song's tempo (WOB's wobble; ZIP's / BREAK's clocks), for any instrument as the JS does
  if (file) for (int sl = 0, ns = psyn_file_slots(q.K->type); sl < ns; sl++) {   // the File sources (PsynCore.render: fileOf, FILE_SPEC[k].sec; FREEZE psyn_file, the rest psyn_file_slot)
    const PsynFileSlot* f = fileSlot(*file, sl); const int fn = fileLen(q.K->type, *f);
    if (fn > 0) s.file(f->data, fn, f->sr, sl);
  }
  const int lat = s.latency();
  s.midi(0, 0x90, q.note, q.vel);
  const double g = q.K->trim;
  // STEREO RENDERS (web build 834): raw = the mid (0.5 g (L + R)), rawL = g L, rawR = g R; the two sides differ when any |g (L - R)| is above 2e-4, and then the render is (rawL, rawR), else raw. `out` holds rawL
  // and `outR` rawR (the caller's, or ours when it passed none); the mid is ours.
  std::vector<float> rawR_own, raw; float* rR = outR;
  if (!rR) { rawR_own.assign(work, 0.f); rR = rawR_own.data(); }
  raw.assign(work, 0.f);
  std::memset(out, 0, work * sizeof(float)); std::memset(rR, 0, work * sizeof(float));
  size_t n = 0; int quiet = 0; bool off = false; double dif = 0;   // n: samples rendered so far (a multiple of BLK)
  while ((double)n < q.maxS + lat) {
    if (!off && q.offAt < (double)n + kPsynBlock) {
      const int at = (int)mx(0, q.offAt - (double)n);
      s.midi(at, 0x80, q.note, 0);
      if (slices(q.K)) s.midi(at, 0xB0, 123, 0);   // BREAK: all notes off fades the slice (it plays on through the break otherwise)
      off = true;
    }
    s.process(kPsynBlock);
    const float* L = PumpSynth::out(0); const float* R = PumpSynth::out(1);
    double pk = 0;
    for (int i = 0; i < kPsynBlock; i++) {
      const double y = 0.5 * g * ((double)L[i] + (double)R[i]);
      const long long j = (long long)n + i - lat;
      if (j >= 0 && (double)j < (double)work) {
        raw[(size_t)j] = (float)y; out[j] = (float)(g * (double)L[i]); rR[j] = (float)(g * (double)R[i]);
        const double d = g * ((double)L[i] - (double)R[i]), ad = d < 0 ? -d : d; if (ad > dif) dif = ad;
      }
      const double a = y < 0 ? -y : y; if (a > pk) pk = a;
    }
    n += kPsynBlock;
    quiet = pk < 3e-5 ? quiet + kPsynBlock : 0;
    if (off && (double)n > q.offAt + q.rate * 0.02 && quiet > q.rate * 0.3) break;   // released and died away
  }
  long long len = (long long)n - lat; if (len < 1) len = 1; if ((double)len > (double)work) len = (long long)work;
  const bool st = dif > 2e-4;
  if (!st) std::memcpy(out, raw.data(), (size_t)len * sizeof(float));
  // finish(out, P, sr, outR): Level and Drive on each side (no normalising), the silent end trimmed (both sides below 1e-4), a 3 ms fade on both
  level_drive(out, (size_t)len, P.level, P.drive, 1.0);
  if (!st) { if (stereo) *stereo = false; return trim_fade(out, (size_t)len, sr, 0.003); }
  level_drive(rR, (size_t)len, P.level, P.drive, 1.0);
  size_t end = (size_t)len; while (end > 1 && jabs((double)out[end - 1]) < 1e-4 && jabs((double)rR[end - 1]) < 1e-4) end--;
  const size_t rl = end > 1 ? end : 1;
  const double flr = js_round(sr * 0.003); const size_t fl = (double)rl < flr ? rl : (size_t)(flr > 0 ? flr : 0);
  for (size_t i = 0; i < fl; i++) { const double k = (double)i / (double)fl; out[rl - 1 - i] = (float)((double)out[rl - 1 - i] * k); rR[rl - 1 - i] = (float)((double)rR[rl - 1 - i] * k); }
  if (stereo) *stereo = true;
  return rl;
}

// The mono-buffer form: the render's left channel (the mid when the two sides match), cut to the same length as the stereo render.
size_t xeng_psyn(const PsynPad& P, double sr, double hold, double vlen, double bpm, const PsynFile* file, float* out, size_t cap) {
  return xeng_psyn_st(P, sr, hold, vlen, bpm, file, out, nullptr, cap, nullptr);
}

}  // namespace thunder
