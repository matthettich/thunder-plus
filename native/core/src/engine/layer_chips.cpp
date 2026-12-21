// The chip layers: see layer_chips.h. Every function below is named after the index.html function it ports (nkKernel, nkRegs, nkPitch, nkStream, nkOsc, nkoRegs, nkoPitch, nkoOsc, nkmRegs, nkmPitch, nkmOsc, ymoRegs, ymlRegs,
// ymnRegs, ymmRegs, ymFnum, ymnPitch, ymOsc) and the resampler of dsp/chip-common/chip_resample.h (push / pull / RS_RENDER).
#include "engine/layer_chips.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

#include "engine/chip_dev.h"
#include "engine/layer_u24.h"
#include "rt/jsmath.h"

namespace thunder {
namespace {
constexpr double kPi = 3.141592653589793;
constexpr int TAPS = 96, PH = 256, RING = 128, CHUNK = 64;   // NK_TAPS, NK_PH, the module's history ring, nkStream's CH
const double NK_RATE = 14318180.0 / 288;                      // OPL3 (Nuked): the chip's sample rate, Hz
const double NKO_RATE = (53693175.0 / 7) / 144;               // OPN2 (Nuked): NKO_CLK / 144
const double NKM_RATE = 3579545.0 / 64;                       // OPM (Nuked): NKM_CLK / 64
constexpr int NKM_CH = 7;                                     // the channel the OPM voice uses

// ---- the resampler's kernel table (nkKernel): a Kaiser-windowed sinc, 257 rows of 96 taps (plus one zero row: a row index of 256 reads the next one, the wasm reads whatever follows its table) ---------------------------
std::shared_ptr<const std::vector<float>> designKernel(double outRate, double inRate) {
  std::shared_ptr<std::vector<float>> t(new (std::nothrow) std::vector<float>((size_t)(PH + 2) * TAPS, 0.0f));
  if (!t) return nullptr;
  float* tab = t->data();
  const double rin = (inRate != 0 && inRate == inRate) ? inRate : NK_RATE;   // inRate || NK_RATE
  const double onyq = 0.5 * u24_min(1, outRate / rin), trans = 72 / (14.36 * TAPS), beta = 7.86, C = TAPS / 2 - 1, W = TAPS / 2;
  const double strict = u24_min(0.5, outRate / rin - 0.5), stop = u24_min(onyq, u24_max(strict, 20000 / rin + trans)), fc = u24_max(0.05, stop - trans / 2);
  auto i0 = [](double x) { double s = 1, tt = 1; for (int k = 1; k < 40; k++) { tt *= (x / (2 * k)) * (x / (2 * k)); s += tt; } return s; };
  const double I0b = i0(beta);
  for (int p = 0; p <= PH; p++) {
    const double d = p / (double)PH; double sum = 0;
    for (int k = 0; k < TAPS; k++) {
      const double x = k - C - d, u = x / W, z = 2 * fc * x, sinc = std::fabs(z) < 1e-9 ? 1 : js_sin(kPi * z) / (kPi * z);
      const double v = std::fabs(u) >= 1 ? 0 : 2 * fc * sinc * i0(beta * std::sqrt(1 - u * u)) / I0b;
      tab[p * TAPS + k] = (float)v; sum += v;
    }
    for (int k = 0; k < TAPS; k++) tab[p * TAPS + k] = (float)((double)tab[p * TAPS + k] / sum);   // tab[i] /= sum: a Float32Array element
  }
  return t;
}
struct KEntry { double sr, rin; std::shared_ptr<const std::vector<float>> t; };
std::mutex g_kMu; std::vector<KEntry> g_kernels;
std::shared_ptr<const std::vector<float>> kernelFor(double sr, double rin) {   // nkSetup: one table per (output rate, chip rate), shared by every layer
  std::lock_guard<std::mutex> g(g_kMu);
  for (const KEntry& e : g_kernels) if (e.sr == sr && e.rin == rin) return e.t;
  auto t = designKernel(sr, rin); if (!t) return nullptr;
  if (g_kernels.size() >= 8) g_kernels.erase(g_kernels.begin());   // (a layer that still uses an old table keeps it alive)
  g_kernels.push_back({sr, rin, t}); return t;
}

// ---- the resampler (chip_resample.h): a 96-tap windowed-sinc polyphase, 256 phases, linear between phases, in float ----------------------------------------------------------------------------------------------------
struct Rs {
  const float* tab = nullptr; float hist[2][RING * 2]; int w = 0; double pos = 0, step = 1.0;
  void reset() { std::memset(hist, 0, sizeof hist); w = 0; pos = 0; }
  void push(float l, float r) { w = (w + 1) & (RING - 1); hist[0][w] = hist[0][w + RING] = l; hist[1][w] = hist[1][w + RING] = r; }
  void pull(float* o) {   // output between the window's two middle taps, `pos` past the first of them
    const float f = (float)(pos * PH); const int p = (int)f; const float fr = f - (float)p;
    const float* a = tab + p * TAPS; const float* b = a + TAPS;
    for (int c = 0; c < 2; c++) {
      const float* h = &hist[c][w + RING - TAPS + 1]; float s = 0;
      for (int k = 0; k < TAPS; k++) s += h[k] * (a[k] + (b[k] - a[k]) * fr);
      o[c] = s;
    }
  }
};

// ---- the registers --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
struct Reg { uint32_t r, v; };
typedef std::vector<Reg> Regs;
inline double plusOr0(double a) { return (a != 0 && a == a) ? a : 0; }                                   // +A || 0
inline int clampI(double v, int lo, int hi) { return (int)u24_max(lo, u24_min(hi, js_round(v))); }       // Math.max(lo, Math.min(hi, Math.round(v))) (v is not NaN here)
inline int ymInt(double v, int lo, int hi, double d) { if (v != v) v = d; return clampI(v, lo, hi); }   // ymInt(v, lo, hi, d)
inline int oplMode(double A) { return clampI(plusOr0(A) * 5, 0, 5); }
inline int oplFb(double B) { return clampI(plusOr0(B) * 7, 0, 7); }
inline int nkoAlg(double A) { return clampI(plusOr0(A) * 7, 0, 7); }
inline int nkoFb(double B) { return clampI(plusOr0(B) * 7, 0, 7); }
inline int ymInst(double A) { return clampI(plusOr0(A) * 15, 0, 15); }

const int kConnN[6] = {2, 2, 4, 4, 4, 4};
const int kConnOut[6][4] = {{0, 1, 0, 0}, {1, 1, 0, 0}, {0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}, {1, 0, 1, 1}};
const int NK_OFF[4] = {0, 3, 8, 11};
const int NK_CNT[6][2] = {{0, 0}, {1, 0}, {0, 0}, {1, 0}, {0, 1}, {1, 1}};
const double OPL_OPD[4][12] = {{2, 0, 22, 0, 15, 5, 4, 6, 0, 0, 0, 0}, {1, 0, 0, 0, 15, 4, 3, 6, 0, 0, 0, 0}, {1, 0, 20, 0, 15, 5, 4, 6, 0, 0, 0, 0}, {1, 0, 0, 0, 15, 4, 3, 6, 0, 0, 0, 0}};
const double OPN_OPD[4][11] = {{1, 0, 42, 0, 31, 10, 0, 4, 6, 0, 0}, {1, 0, 38, 0, 31, 9, 0, 4, 6, 0, 0}, {1, 0, 30, 0, 31, 8, 0, 4, 6, 0, 0}, {1, 0, 0, 0, 31, 6, 0, 4, 6, 0, 0}};
const double OPM_OPD[4][11] = {{1, 0, 0, 42, 0, 31, 10, 0, 4, 6, 0}, {1, 0, 0, 38, 0, 31, 9, 0, 4, 6, 0}, {1, 0, 0, 30, 0, 31, 8, 0, 4, 6, 0}, {1, 0, 0, 0, 0, 31, 6, 0, 4, 6, 0}};
const double OPM_VOICE[10] = {0, 0, 200, 2, 0, 0, 0, 0, 0, 16};   // mChp mDac mLfr mLfw mPmd mAmd mPms mAms mNoi mNfq
const int NKO_OFF[4] = {0, 8, 4, 12};
const int NKM_OFF[4] = {0, 16, 8, 24};
const int NKO_CARRIERS[8] = {1, 1, 1, 1, 2, 3, 3, 4};
const int YMN_CH[5] = {0, 0, 1, 0, 0};
const double YM_LV[11] = {7.9, 7.9, 4.0, 10.8, 3.7, 7.4, 7.4, 5.4, 5.4, 3.6, 3.9};
const int NKM_NOTE[12] = {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14};

// nkRegs(L): the patch of an OPL layer, without the pitch / key-on registers. op[j][i]: o<j+1><M W L K A D S R E Q T V>
void nkRegs(Regs& r, const double op[4][12], double oAmD, double oVbD, int mode, int fb) {
  const int n = kConnN[mode]; const bool four = n == 4;
  r.push_back({0x105, 1});
  if (four) r.push_back({0x104, 1});
  r.push_back({0xBD, (uint32_t)((js_to_int32(oAmD) ? 0x80 : 0) | (js_to_int32(oVbD) ? 0x40 : 0))});
  for (int j = 0; j < n; j++) {
    const int o = NK_OFF[j];
    auto g = [&](int i, int lo, int hi) { const double v = op[j][i]; return clampI(v != v ? OPL_OPD[j][i] : v, lo, hi); };   // fld: absent / NaN = the web default
    r.push_back({(uint32_t)(0x20 + o), (uint32_t)((g(10, 0, 1) << 7) | (g(11, 0, 1) << 6) | (g(8, 0, 1) << 5) | (g(9, 0, 1) << 4) | g(0, 0, 15))});
    r.push_back({(uint32_t)(0x40 + o), (uint32_t)((g(3, 0, 3) << 6) | g(2, 0, 63))});
    r.push_back({(uint32_t)(0x60 + o), (uint32_t)((g(4, 0, 15) << 4) | g(5, 0, 15))});
    r.push_back({(uint32_t)(0x80 + o), (uint32_t)((g(6, 0, 15) << 4) | g(7, 0, 15))});
    r.push_back({(uint32_t)(0xE0 + o), (uint32_t)g(1, 0, 7)});
  }
  r.push_back({0xC0, (uint32_t)(0x30 | (fb << 1) | NK_CNT[mode][0])});   // bits 4 and 5: left and right outputs on
  if (four) r.push_back({0xC3, (uint32_t)(0x30 | NK_CNT[mode][1])});
}
// ymoRegs(L, chip): OPL / OPL2 / OPL3: nkRegs' registers, cut down to what the chip has (waves, 4-op, OPL3 mode)
void ymoRegs(Regs& out, const EngLayer& L, int chip) {
  int mode = oplMode(L.a);
  if (chip < 2 && mode > 1) mode = 0;   // no 4-op types on OPL / OPL2: plays 2-op FM
  double op[4][12]; std::memcpy(op, L.opl.op, sizeof op);
  for (int k = 0; k < 4; k++) { const int w = ymInt(L.opl.op[k][1], 0, 7, 0); op[k][1] = chip == 0 ? 0 : chip == 1 ? (w & 3) : w; }
  Regs r; nkRegs(r, op, L.opl.oAmD, L.opl.oVbD, mode, oplFb(L.b));
  for (const Reg& q : r) { if (chip < 2 && (q.r == 0x105 || q.r == 0x104 || q.r == 0xC3)) continue; out.push_back(q); }
  if (chip == 1) out.insert(out.begin(), Reg{0x01, 0x20});   // waveform select enable
}
// ymlRegs(L): OPLL custom instrument 0: operator 1 = modulator, operator 2 = carrier; the carrier's Level is the channel volume (3 dB steps)
void ymlRegs(Regs& r, const EngLayer& L) {
  auto f = [&](int k, int i, int lo, int hi) { return ymInt(L.opl.op[k - 1][i], lo, hi, OPL_OPD[k - 1][i]); };
  for (int k = 1; k <= 2; k++) r.push_back({(uint32_t)(k - 1), (uint32_t)((f(k, 10, 0, 1) << 7) | (f(k, 11, 0, 1) << 6) | (f(k, 8, 0, 1) << 5) | (f(k, 9, 0, 1) << 4) | f(k, 0, 0, 15))});
  r.push_back({2, (uint32_t)((f(1, 3, 0, 3) << 6) | f(1, 2, 0, 63))});
  r.push_back({3, (uint32_t)((f(2, 3, 0, 3) << 6) | ((f(2, 1, 0, 7) == 1 ? 1 : 0) << 4) | ((f(1, 1, 0, 7) == 1 ? 1 : 0) << 3) | oplFb(L.b))});
  r.push_back({4, (uint32_t)((f(1, 4, 0, 15) << 4) | f(1, 5, 0, 15))}); r.push_back({5, (uint32_t)((f(2, 4, 0, 15) << 4) | f(2, 5, 0, 15))});
  r.push_back({6, (uint32_t)((f(1, 6, 0, 15) << 4) | f(1, 7, 0, 15))}); r.push_back({7, (uint32_t)((f(2, 6, 0, 15) << 4) | f(2, 7, 0, 15))});
  const int inst = ymInst(L.a), vol = inst ? 0 : (int)u24_min(15, js_round(f(2, 2, 0, 63) / 4.0));
  r.push_back({0x30, (uint32_t)((inst << 4) | vol)});
}
// nkoRegs(L, ch): the OPN2 / OPN patch on channel `ch` (port 0)
void nkoRegs(Regs& r, const EngLayer& L, int ch) {
  const EngChip& C = L.chip;
  auto fld = [&](int k, int i, int lo, int hi) { const double v = C.n[k - 1][i]; return clampI(v != v ? OPN_OPD[k - 1][i] : v, lo, hi); };   // M0 D1 L2 K3 A4 R5 S6 E7 Q8 T9 G10
  const int lfo = clampI(plusOr0(C.nLfo), 0, 8);
  r.push_back({0x22, (uint32_t)(lfo ? 0x08 | (lfo - 1) : 0)});
  for (int k = 1; k <= 4; k++) {
    const int o = NKO_OFF[k - 1], dt = fld(k, 1, -3, 3), ssg = fld(k, 10, 0, 8);
    r.push_back({(uint32_t)(0x30 + o + ch), (uint32_t)(((dt < 0 ? 4 - dt : dt) << 4) | fld(k, 0, 0, 15))});
    r.push_back({(uint32_t)(0x40 + o + ch), (uint32_t)fld(k, 2, 0, 127)});
    r.push_back({(uint32_t)(0x50 + o + ch), (uint32_t)((fld(k, 3, 0, 3) << 6) | fld(k, 4, 0, 31))});
    r.push_back({(uint32_t)(0x60 + o + ch), (uint32_t)((fld(k, 9, 0, 1) << 7) | fld(k, 5, 0, 31))});
    r.push_back({(uint32_t)(0x70 + o + ch), (uint32_t)fld(k, 6, 0, 31)});
    r.push_back({(uint32_t)(0x80 + o + ch), (uint32_t)((fld(k, 7, 0, 15) << 4) | fld(k, 8, 0, 15))});
    r.push_back({(uint32_t)(0x90 + o + ch), (uint32_t)(ssg ? 0x08 | (ssg - 1) : 0)});
  }
  r.push_back({(uint32_t)(0xB0 + ch), (uint32_t)((nkoFb(L.b) << 3) | nkoAlg(L.a))});
  r.push_back({(uint32_t)(0xB4 + ch), (uint32_t)(0xC0 | (clampI(plusOr0(C.nAms), 0, 3) << 4) | clampI(plusOr0(C.nFms), 0, 7))});   // 0xB4: left + right on
}
// ymnRegs(L, chip): the OPN family on the chip's channel, without the LFO / AMS / FMS / pan registers the YM2203 has no use for
void ymnRegs(Regs& out, const EngLayer& L, int chip) {
  const int ch = YMN_CH[chip]; Regs r; nkoRegs(r, L, ch);
  for (const Reg& q : r) { if (chip == 0 && (q.r == 0x22 || q.r == (uint32_t)(0xB4 + ch))) continue; out.push_back(q); }
}
// nkmRegs(L): the OPM patch on channel NKM_CH
void nkmRegs(Regs& r, const EngLayer& L) {
  const EngChip& C = L.chip;
  auto fld = [&](int k, int i, int lo, int hi) { const double v = C.m[k - 1][i]; return clampI(v != v ? OPM_OPD[k - 1][i] : v, lo, hi); };   // M0 D1 E2 L3 K4 A5 R6 S7 Y8 Q9 T10
  auto vf = [&](int i, int lo, int hi) { const double v = C.mv[i]; return clampI(v != v ? OPM_VOICE[i] : v, lo, hi); };                      // mChp0 mDac1 mLfr2 mLfw3 mPmd4 mAmd5 mPms6 mAms7 mNoi8 mNfq9
  const int ch = NKM_CH;
  r.push_back({0x0F, (uint32_t)((vf(8, 0, 1) << 7) | vf(9, 0, 31))}); r.push_back({0x18, (uint32_t)vf(2, 0, 255)}); r.push_back({0x19, (uint32_t)vf(5, 0, 127)});
  r.push_back({0x19, (uint32_t)(0x80 | vf(4, 0, 127))}); r.push_back({0x1B, (uint32_t)vf(3, 0, 3)});
  for (int k = 1; k <= 4; k++) {
    const int o = NKM_OFF[k - 1] + ch, dt = fld(k, 1, -3, 3);
    r.push_back({(uint32_t)(0x40 + o), (uint32_t)(((dt < 0 ? 4 - dt : dt) << 4) | fld(k, 0, 0, 15))});
    r.push_back({(uint32_t)(0x60 + o), (uint32_t)fld(k, 3, 0, 127)});
    r.push_back({(uint32_t)(0x80 + o), (uint32_t)((fld(k, 4, 0, 3) << 6) | fld(k, 5, 0, 31))});
    r.push_back({(uint32_t)(0xA0 + o), (uint32_t)((fld(k, 10, 0, 1) << 7) | fld(k, 6, 0, 31))});
    r.push_back({(uint32_t)(0xC0 + o), (uint32_t)((fld(k, 2, 0, 3) << 6) | fld(k, 7, 0, 31))});
    r.push_back({(uint32_t)(0xE0 + o), (uint32_t)((fld(k, 8, 0, 15) << 4) | fld(k, 9, 0, 15))});
  }
  r.push_back({(uint32_t)(0x20 + ch), (uint32_t)(0xC0 | (nkoFb(L.b) << 3) | nkoAlg(L.a))});
  r.push_back({(uint32_t)(0x38 + ch), (uint32_t)((vf(6, 0, 7) << 4) | vf(7, 0, 3))});   // 0x20: left + right on; the algorithms are the YM2612's, same numbers
}
// ymmRegs(L, chip): OPM / OPZ on channel 7 (the noise generator replaces that channel's operator 4)
void ymmRegs(Regs& out, const EngLayer& L, int chip) {
  Regs r; nkmRegs(r, L);
  if (chip == 1) {   // OPZ: pan right is bit 7 of 0x20 (bit 6 is its key-on); a volume register; per-operator waveform (0x40 + op with bit 7 set), written BEFORE the other registers (ymfm treats them as loading a preset)
    const int ch = NKM_CH;
    for (Reg& q : r) if (q.r == (uint32_t)(0x20 + ch)) q.v = 0x80 | (q.v & 0x3F);
    out.push_back({(uint32_t)ch, 0});
    for (int k = 1; k <= 4; k++) out.push_back({(uint32_t)(0x40 + NKM_OFF[k - 1] + ch), (uint32_t)(0x80 | (ymInt(L.chip.mW[k - 1], 0, 7, 0) << 4))});
  }
  for (const Reg& q : r) out.push_back(q);
}

// ---- the pitch ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
struct BF { int b, fn; };
BF nkPitch(double f) {   // block 0..7, F-number 1..1023
  f = u24_max(1, u24_min(f, 12000));
  const double bd = u24_max(0, u24_min(7, std::ceil(js_log2(f / 48.4)))); const int b = (int)bd;
  return {b, (int)u24_max(1, u24_min(1023, js_round(f * (double)(1 << (20 - b)) / NK_RATE)))};
}
BF nkoPitch(double f, double rate) {   // OPN2 / OPN family: f = fn * rate / 2^(21 - block), F-number 1..2047 (nkoPitch with NKO_RATE, ymnPitch with the chip's)
  f = u24_max(1, u24_min(f, 12000));
  const double x = f * 2097152 / rate, bd = u24_max(0, u24_min(7, std::ceil(js_log2(x / 2047)))); const int b = (int)bd;
  return {b, (int)u24_max(1, u24_min(2047, js_round(x / (double)(1 << b))))};
}
BF ymFnum(double f, double rate, int bits, int sh) {   // OPL / OPLL
  f = u24_max(1, u24_min(f, 12000));
  const int top = (1 << bits) - 1; const double bd = u24_max(0, u24_min(7, std::ceil(js_log2(f * (double)(1 << sh) / rate / top)))); const int b = (int)bd;
  return {b, (int)u24_max(1, u24_min(top, js_round(f * (double)(1 << (sh - b)) / rate)))};
}
struct KCKF { int kc, kf; };
KCKF nkmPitch(double f) {   // frequency (Hz) -> KC + KF; A4 = 440 Hz is KC 0x4A
  const int t = (int)u24_max(0, u24_min(95 * 64 + 63, js_round((12 * js_log2(u24_max(1, f) / 440) + 56) * 64))), idx = t >> 6;
  return {((idx / 12) << 4) | NKM_NOTE[idx % 12], t & 63};
}
}  // namespace

// ---- the layer: nkOsc / nkoOsc / nkmOsc / ymOsc + nkStream ----------------------------------------------------------------------------------------------------------------------------------------------------------
enum class CKind : uint8_t { Nkopl, Nkopn2, Nkopm, YmOpl, YmOpll, YmOpn, YmOpm };
struct ChipLayer {
  std::unique_ptr<ChipDev> dev; std::shared_ptr<const std::vector<float>> ktab; Rs rs; float obuf[CHUNK * 2];
  CKind kind = CKind::Nkopl; double sr = 48000, gain = 0, offAt = INFINITY, dcR = 0, rate = 0;
  float out[CHUNK]; int have = 0, idx = 0; double cnt = 0, fHz = 261.63, dcx = 0, dcy = 0; bool released = false, first = false;
  int wB = -1, wF = -1, wK = -1, wP = -1;   // the key function's memory
  int id = 0, ch = 0; bool four = false, opz = false; uint32_t alg = 0;

  void nkRender(int n) {   // nk_render(n): n output frames, chip -> DAC -> resampler into obuf
    for (int i = 0; i < n; i++) {
      while (rs.pos >= 1.0) { float l, r; dev->frame(&l, &r); rs.push(l, r); rs.pos -= 1.0; }
      rs.pull(obuf + 2 * i); rs.pos += rs.step;
    }
  }
  void key(bool rel) {   // keyFn(fHz, released)
    switch (kind) {
      case CKind::Nkopl: {
        const BF p = nkPitch(fHz); const int kb = rel ? 0 : 1;
        if (p.b != wB || p.fn != wF || kb != wK) { dev->write(0xA0, p.fn & 255); dev->write(0xB0, (kb << 5) | (p.b << 2) | (p.fn >> 8)); wB = p.b; wF = p.fn; wK = kb; }
        break; }
      case CKind::Nkopn2: {
        const BF p = nkoPitch(fHz, NKO_RATE);
        if (p.b != wB || p.fn != wF) { dev->write(0xA4, (p.b << 3) | (p.fn >> 8)); dev->write(0xA0, p.fn & 255); wB = p.b; wF = p.fn; }
        if (wK < 0) { dev->flush(); dev->write(0x28, 0xF0); wK = 1; }   // key-on (all four operators, channel 1): what the patch's register writes took is not played
        if (rel && wK == 1) { dev->write(0x28, 0x00); wK = 0; }
        break; }
      case CKind::Nkopm: {
        const KCKF p = nkmPitch(fHz); const int pp = (p.kc << 8) | p.kf;
        if (pp != wP) { dev->write(0x28 + NKM_CH, p.kc); dev->write(0x30 + NKM_CH, p.kf << 2); wP = pp; }
        if (wK < 0) { dev->flush(); dev->write(0x08, 0x78 | NKM_CH); wK = 1; }
        if (rel && wK == 1) { dev->write(0x08, NKM_CH); wK = 0; }
        break; }
      case CKind::YmOpl: case CKind::YmOpll: {
        const bool oll = kind == CKind::YmOpll;
        const BF p = oll ? ymFnum(fHz, rate, 9, 19) : ymFnum(fHz, rate, 10, 20); const int kb = rel ? 0 : 1, pp = (p.b << 12) | p.fn;
        if (pp != wP || kb != wK) {
          if (oll) { dev->write(0x10, p.fn & 255); dev->write(0x20, (kb << 4) | (p.b << 1) | (p.fn >> 8)); }
          else { dev->write(0xA0, p.fn & 255); dev->write(0xB0, (kb << 5) | (p.b << 2) | (p.fn >> 8));
            if (four) dev->write(0xB3, (kb << 5) | (p.b << 2) | (p.fn >> 8)); }   // ymfm keys the second channel's operators (3, 4) with that channel's own key bit
          wP = pp; wK = kb; }
        break; }
      case CKind::YmOpn: {
        const BF p = nkoPitch(fHz, rate); const int pp = (p.b << 12) | p.fn;
        if (pp != wP) { dev->write(0xA4 + ch, (p.b << 3) | (p.fn >> 8)); dev->write(0xA0 + ch, p.fn & 255); wP = pp; }
        if (wK < 0) { dev->write(0x28, 0xF0 | ch); wK = 1; }
        if (rel && wK == 1) { dev->write(0x28, ch); wK = 0; }
        break; }
      case CKind::YmOpm: {
        const KCKF p = nkmPitch(fHz); const int pp = (p.kc << 8) | p.kf;
        if (pp != wP) { dev->write(0x28 + NKM_CH, p.kc); dev->write(0x30 + NKM_CH, (p.kf << 2) | (opz ? 1 : 0)); wP = pp; }
        if (wK < 0) { if (opz) { dev->write(0x08, NKM_CH); dev->write(0x20 + NKM_CH, alg | 0x40); } else dev->write(0x08, 0x78 | NKM_CH); wK = 1; }
        if (rel && wK == 1) { if (opz) dev->write(0x20 + NKM_CH, alg); else dev->write(0x08, NKM_CH); wK = 0; }
        break; }
    }
  }
  void refill() {
    if (!released && cnt >= offAt) released = true;
    key(released);
    int n = CHUNK; if (!released && offAt - cnt < CHUNK) n = (int)u24_max(1, std::ceil(offAt - cnt));
    nkRender(n);
    for (int i = 0; i < n; i++) {
      const double v = ((double)obuf[2 * i] + (double)obuf[2 * i + 1]) * gain;
      if (first) { dcx = v; first = false; }
      const double y = v - dcx + dcR * dcy; dcx = v; dcy = y; out[i] = (float)y;
    }
    cnt += n; have = n; idx = 0;
  }
};

bool chip_is(LType t) { return t >= LType::Nkopl && t <= LType::Ymopm; }
LType chip_layer_type(const char* name, size_t n) {
  static const struct { const char* s; LType t; } T[] = {{"nkopl", LType::Nkopl}, {"nkopn2", LType::Nkopn2}, {"nkopm", LType::Nkopm}, {"ymopl", LType::Ymopl}, {"ymopll", LType::Ymopll}, {"ymopn", LType::Ymopn}, {"ymopm", LType::Ymopm}};
  for (const auto& e : T) if (std::strlen(e.s) == n && std::memcmp(e.s, name, n) == 0) return e.t;
  return LType::Other;
}

ChipLayer* chip_layer_new(const EngLayer& L, double sr, double gate) {
  std::unique_ptr<ChipLayer> c(new (std::nothrow) ChipLayer());
  if (!c) return nullptr;
  Regs regs; double rate = 0; double gain = 0; bool prime = true;
  const double A = L.a;
  switch (L.type) {
    case LType::Nkopl: {   // nkOsc
      c->kind = CKind::Nkopl; prime = false; rate = NK_RATE;
      c->dev.reset(chip_make_nuked_opl3((uint32_t)js_round(NK_RATE))); if (!c->dev) return nullptr;
      c->dev->dac(js_to_int32(L.chip.oDac) ? 0 : 1);
      const int mode = oplMode(L.a); nkRegs(regs, L.opl.op, L.opl.oAmD, L.opl.oVbD, mode, oplFb(L.b));
      int nc = 0; for (int j = 0; j < 4; j++) nc += kConnOut[oplMode(A)][j];
      gain = 0.5 * 8 / std::sqrt((double)(nc ? nc : 1));
      break; }
    case LType::Nkopn2: {   // nkoOsc
      c->kind = CKind::Nkopn2; rate = NKO_RATE;
      c->dev.reset(chip_make_nuked_opn2()); if (!c->dev) return nullptr;
      const int dac = clampI((double)js_to_int32(L.chip.nDac), 0, 2); c->dev->dac(dac);
      nkoRegs(regs, L, 0);
      gain = 0.9 * (32768.0 / 768) * 0.5 / std::sqrt((double)NKO_CARRIERS[nkoAlg(A)]);
      break; }
    case LType::Nkopm: {   // nkmOsc
      c->kind = CKind::Nkopm; rate = NKM_RATE;
      const uint32_t chipT = js_to_int32(plusOr0(L.chip.mv[0])) ? 1 : 0; const uint32_t dac = js_to_int32(plusOr0(L.chip.mv[1])) ? 1 : 0;   // +L.mChp | 0, +L.mDac | 0
      c->dev.reset(chip_make_nuked_opm(chipT)); if (!c->dev) return nullptr;
      c->dev->dac(dac);
      nkmRegs(regs, L);
      gain = 0.9 * (32768.0 / 8176) * 0.5 / std::sqrt((double)NKO_CARRIERS[nkoAlg(A)]);
      break; }
    default: {   // ymOsc: ymopl / ymopll / ymopn / ymopm
      int nc = 1; uint32_t dac = 0;
      if (L.type == LType::Ymopl) {
        const int cip = ymInt(L.chip.yoC, 0, 2, 2); c->id = 0 + cip; c->kind = CKind::YmOpl; ymoRegs(regs, L, cip);
        int m = oplMode(A); if (cip < 2 && m > 1) m = 0; nc = 0; for (int j = 0; j < 4; j++) nc += kConnOut[m][j];
        c->four = c->id == 2 && oplMode(A) >= 2; dac = js_to_int32(L.chip.oDac) ? 1 : 0;
      } else if (L.type == LType::Ymopll) { c->id = 3; c->kind = CKind::YmOpll; ymlRegs(regs, L); }
      else if (L.type == LType::Ymopn) {
        const int cip = ymInt(L.chip.ynC, 0, 4, 1); c->id = 4 + cip; c->kind = CKind::YmOpn; ymnRegs(regs, L, cip); nc = NKO_CARRIERS[nkoAlg(A)]; c->ch = YMN_CH[cip];
        dac = js_to_int32(L.chip.ynD) ? 1 : 0;
      } else {
        const int cip = ymInt(L.chip.ymC, 0, 1, 0); c->id = 9 + cip; c->kind = CKind::YmOpm; ymmRegs(regs, L, cip); nc = NKO_CARRIERS[nkoAlg(A)]; c->opz = c->id == 10;
        dac = js_to_int32(L.chip.mv[1]) ? 1 : 0;   // L.mDac | 0
        for (const Reg& q : regs) if (q.r == (uint32_t)(0x20 + NKM_CH)) { c->alg = q.v; break; }   // regs.find(q => q[0] === 0x20 + c7)[1]
      }
      c->dev.reset(chip_make_ymfm((uint32_t)c->id)); if (!c->dev) return nullptr;
      c->dev->dac(dac); rate = c->dev->rate();
      gain = YM_LV[c->id] * 0.5 / std::sqrt((double)nc);
      break; }
  }
  c->ktab = kernelFor(sr, rate); if (!c->ktab) return nullptr;
  c->rs.tab = c->ktab->data(); c->rs.reset(); c->rs.step = rate / sr;   // nk_init's resampler reset, then nkSetup's nk_step(rin / sr)
  c->rate = rate; c->sr = sr; c->gain = gain; c->first = prime;
  for (const Reg& q : regs) c->dev->write(q.r, q.v);
  c->offAt = std::isfinite(gate) ? u24_max(0, gate) * sr : INFINITY; c->dcR = 1 - 2 * kPi * 40 / sr;
  return c.release();
}
void chip_layer_free(ChipLayer* c) { delete c; }
void chip_layer_blk(ChipLayer* c, double inc) { if (!c) return; const double f = inc * c->sr; c->fHz = std::isfinite(f) ? f : 1; }   // (an infinite or NaN tune from a damaged song: the pitch functions turn it into table indexes)
double chip_layer_s(ChipLayer* c) {
  if (!c) return 0;
  if (c->idx >= c->have) c->refill();
  return (double)c->out[c->idx++];
}
}  // namespace thunder
