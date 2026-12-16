// U24: the FM layers (index.html makeOsc's fm2 / fmfb / fmmetal / fmcross and fmOsc with FM_MODELS / FM_ALGS4 / FM_ALGS6). See layer_u24.h.
#include "engine/layer_u24.h"

#include <algorithm>
#include <cmath>

#include "rt/jsmath.h"

namespace thunder {
namespace {
// fmRatio(a) = RATIOS[Math.round(a * (RATIOS.length - 1))]: an index outside the table is undefined (NaN in the arithmetic)
inline double fmRatio(double a) { const double i = js_round(a * 23); return (i >= 0 && i <= 23) ? kRatios[(int)i] : (double)NAN; }

struct Alg { int n; int nm[6]; int m[6][2]; int nc; int cars[6]; };   // mods[k] = m[k][0..nm[k]), cars
#define NOM {0, 0}
const Alg kAlgs4[8] = {
  {4, {0, 1, 1, 1}, {NOM, {0, 0}, {1, 0}, {2, 0}}, 1, {3}},            // 1: chain 0->1->2->3
  {4, {0, 1, 1, 1}, {NOM, {0, 0}, {1, 0}, {1, 0}}, 1, {3}},            // 2: two mods into the last
  {4, {0, 1, 2, 1}, {NOM, {0, 0}, {0, 1}, {2, 0}}, 1, {3}},            // 3
  {4, {0, 1, 1, 1}, {NOM, {0, 0}, {1, 0}, {2, 0}}, 2, {2, 3}},         // 4: two carriers
  {4, {0, 1, 1, 1}, {NOM, {0, 0}, {1, 0}, {2, 0}}, 3, {0, 1, 3}},      // 5
  {4, {0, 0, 1, 1}, {NOM, NOM, {0, 0}, {1, 0}}, 2, {2, 3}},            // 6: two pairs
  {4, {0, 0, 1, 2}, {NOM, NOM, {0, 0}, {0, 1}}, 2, {2, 3}},            // 7
  {4, {0, 0, 0, 0}, {NOM, NOM, NOM, NOM}, 4, {0, 1, 2, 3}},            // 8: additive
};
const Alg kAlgs6[5] = {
  {6, {0, 1, 1, 1, 1, 1}, {NOM, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}}, 1, {5}},           // long chain
  {6, {0, 1, 1, 1, 1, 1}, {NOM, {0, 0}, {1, 0}, {1, 0}, {3, 0}, {4, 0}}, 1, {5}},
  {6, {0, 1, 1, 1, 1, 1}, {NOM, {0, 0}, {0, 0}, {2, 0}, {3, 0}, {4, 0}}, 2, {3, 5}},
  {6, {0, 0, 1, 1, 1, 1}, {NOM, NOM, {0, 0}, {1, 0}, {3, 0}, {4, 0}}, 2, {1, 5}},
  {6, {0, 0, 0, 0, 0, 0}, {NOM, NOM, NOM, NOM, NOM, NOM}, 6, {0, 1, 2, 3, 4, 5}},           // additive
};
const double kR4[4] = {1, 2, 3, 4}, kR6[6] = {1, 1, 2, 3, 4, 5}, kRGen[4] = {1, 2, 4, 8}, kRSb[4] = {1, 2, 4, 6}, kRArc[4] = {1, 1.007, 2, 3.01};
const Alg* algsOf(LType t, int* count) { if (t == LType::Fm6) { *count = 5; return kAlgs6; } *count = 8; return kAlgs4; }
}  // namespace

// ---- fm2 / fmfb / fmmetal / fmcross ------------------------------------------------------------------------------------------------------------------------
void U24Fm::init(int k, double a, double b) {
  kind = k; A = a; B = b; p = p1 = p2 = pa = pb = 0; I = 0; fb = 0;
  switch (k) {
    case 0: ratio = fmRatio(a); I0 = b * b * 12; break;
    case 1: break;
    case 2: r1 = 1.4142 + a * 2.4; r2 = 1.6818 + a * 1.3; r3 = 2.613 + a * 3.1; break;
    default: ratio = fmRatio(a); break;
  }
}
void U24Fm::blk(double env) {
  switch (kind) {
    case 0: I = I0 * (0.15 + 0.85 * env) * 0.159155; break;
    case 1: fb = A * 1.8 * (1 - B + B * env) * 0.159155; break;
    case 2: I = B * B * 9 * (0.2 + 0.8 * env) * 0.159155; break;
    default: I = B * 1.8 * (0.2 + 0.8 * env) * 0.159155; break;
  }
}
double U24Fm::s(double inc) {
  switch (kind) {
    case 0: { const double y = eng_sinT(p + I * eng_sinT(p * ratio)); p += inc; return y; }
    case 1: { const double y = eng_sinT(p + fb * (p1 + p2) * 0.5); p2 = p1; p1 = y; p += inc; return y; }
    case 2: { const double y = 0.5 * (eng_sinT(p + I * eng_sinT(p * r1)) + eng_sinT(p * r2 + I * eng_sinT(p * r3))); p += inc; return y; }
    default: { const double a = eng_sinT(p + I * pb), b = eng_sinT(p * ratio + I * pa); pa = a; pb = b; p += inc; return (a + b) * 0.5; }
  }
}

// ---- fmOsc: fm4 / fm6 / genesis / sb / arcade ----------------------------------------------------------------------------------------------------------------
// FM_MODELS: fm4 {n 4, ratios 1 2 3 4, idx 6, fbMax 1.2}, fm6 {6, 1 1 2 3 4 5, 5, 1.2, FM_ALGS6}, genesis {4, 1 2 4 8, 6, 1.8, q 511}, sb {4, 1 2 4 6, 7, 1.0, 'opl'}, arcade {4, 1 1.007 2 3.01, 8, 2.2, 'fold'}
void U24FmOp::init(LType t, double A, double B) {
  int na = 0; const Alg* algs = algsOf(t, &na); (void)algs;
  n = t == LType::Fm6 ? 6 : 4; wf = 0; q = 0;
  switch (t) {
    case LType::Fm4: ratios = kR4; idx = 6; fbMax = 1.2; break;
    case LType::Fm6: ratios = kR6; idx = 5; fbMax = 1.2; break;
    case LType::Genesis: ratios = kRGen; idx = 6; fbMax = 1.8; q = 511; break;
    case LType::Sb: ratios = kRSb; idx = 7; fbMax = 1.0; wf = 1; break;
    default: ratios = kRArc; idx = 8; fbMax = 2.2; wf = 2; break;   // arcade
  }
  const double ai = u24_max(0, u24_min(na - 1, js_round(A * (na - 1))));   // NaN: the JS would throw on algs[NaN].order; 0 here (u24_layer_ok refuses it)
  alg = ai == ai ? (int)ai : 0;
  fb = B * fbMax * 0.159155; base = idx; I = 0; f1 = f2 = 0;
  for (int k = 0; k < 6; k++) ph[k] = o[k] = 0;
}
void U24FmOp::blk(double env) { I = base * (0.15 + 0.85 * ((env != 0 && env == env) ? env : 0)) * 0.159155; }   // base * (0.15 + 0.85 * (env || 0)) * 0.159155
double U24FmOp::s(double inc) {
  const Alg& al = (n == 6 ? kAlgs6 : kAlgs4)[alg];
  for (int k = 0; k < al.n; k++) {
    double sum = 0; const int nm = al.nm[k];
    if (nm) { for (int j = 0; j < nm; j++) sum += o[al.m[k][j]]; sum *= I / nm; }
    double p = ph[k] + sum;
    if (k == 0 && (fb != 0 && fb == fb)) p += fb * (f1 + f2) * 0.5;
    double y;
    if (q) y = js_round(eng_sinT(p) * q) / q;
    else if (wf == 1) y = (k & 1) ? std::fabs(eng_sinT(p)) * 2 - 1 : eng_sinT(p);
    else if (wf == 2) y = eng_sinT(eng_sinT(p) * 0.8);
    else y = eng_sinT(p);
    if (k == 0) { f2 = f1; f1 = y; }
    o[k] = y; ph[k] += inc * ratios[k];
  }
  double out = 0; for (int c = 0; c < al.nc; c++) out += o[al.cars[c]];
  return out / al.nc;
}

// ---- opl: FM OPL (index.html oplOsc / oplOut / OPL_T, web build 837) ----------------------------------------------------------------------------------------
// Integer math (int32 phase / EG / log-sine + exp tables) exactly as the JS; the doubles (rates, LFOs, AC coupling) in the JS's order, Math.* as js_*.
namespace {
constexpr double kOplRate = 49716;
const double kOplMult[16] = {0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15};
const int kOplKsl[4] = {0, 2, 1, 4};
// OPL_CONN: src[k] = the operator that modulates k (-1 none); out[k] = 1 when k reaches the output
const int kOplN[6] = {2, 2, 4, 4, 4, 4};
const int kOplSrc[6][4] = {{-1, 0, 0, 0}, {-1, -1, 0, 0}, {-1, 0, 1, 2}, {-1, -1, 1, 2}, {-1, 0, -1, 2}, {-1, -1, 1, -1}};
const int kOplOut[6][4] = {{0, 1, 0, 0}, {1, 1, 0, 0}, {0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}, {1, 0, 1, 1}};
struct OplT { int ls[256], ex[256], ksl[16]; double dc[64], at[64]; };
OplT g_oplT; bool g_oplBuilt = false;
void oplBuild() {
  OplT& T = g_oplT; const double PI = 3.141592653589793;
  for (int i = 0; i < 256; i++) { T.ls[i] = (int)js_round(-js_log2(js_sin((i + 0.5) * PI / 512)) * 256); T.ex[i] = (int)js_round(js_pow(2, (255 - i) / 256.0) * 1024); }
  T.ksl[0] = 0;
  for (int n = 1; n < 16; n++) T.ksl[n] = (int)js_round(32 + 8 * js_log2(n));
  for (int R = 0; R < 64; R++) T.dc[R] = T.at[R] = 0;
  for (int R = 1; R < 64; R++) {
    T.dc[R] = 511 * js_pow(2, (R - 4) / 4.0) / (39.28 * kOplRate);
    T.at[R] = R >= 60 ? 0 : js_exp(-6.24 / (2.826 * js_pow(2, -(R - 4) / 4.0) * kOplRate));
  }
}
inline const OplT& oplT() { if (!g_oplBuilt) { oplBuild(); g_oplBuilt = true; } return g_oplT; }   // after eng_init() this only reads
inline int oplQS(const OplT& T, int p) { return T.ls[(p & 256) ? 255 - (p & 255) : p & 255]; }
// One operator's output for a 10-bit phase p and an attenuation att (EG steps, 0..511)
int oplOut(const OplT& T, int w, int p, int att) {
  int ls = 0, neg = 0;
  switch (w) {
    case 0: ls = oplQS(T, p); neg = p & 512; break;
    case 1: if (p & 512) return 0; ls = oplQS(T, p); break;
    case 2: ls = oplQS(T, p); break;
    case 3: if (p & 256) return 0; ls = T.ls[p & 255]; break;
    case 4: { if (p & 512) return 0; const int q = (p << 1) & 1023; ls = oplQS(T, q); neg = q & 512; break; }
    case 5: if (p & 512) return 0; ls = oplQS(T, (p << 1) & 1023); break;
    case 6: neg = p & 512; break;
    default: if (p & 512) { ls = (1023 - p) << 3; neg = 1; } else ls = p << 3;
  }
  const int t = ls + (att << 3), sh = t >> 8;
  if (sh >= 13) return 0;
  const int v = (T.ex[t & 255] << 1) >> sh;
  return neg ? -v : v;
}
inline int oplG(double v, int lo, int hi) { const double r = u24_max(lo, u24_min(hi, js_round(v))); return r == r ? (int)r : lo; }   // Math.max(lo, Math.min(hi, Math.round(v)))
}  // namespace

void u24_opl_tables() { (void)oplT(); }

void U24Opl::init(const EngLayer& L, double sampleRate, double A, double B, double gate) {
  const OplT& T = oplT(); (void)T;
  sr = sampleRate;
  const double ma = u24_max(0, u24_min(5, js_round((A != 0 && A == A) ? A * 5 : 0))), fbv = u24_max(0, u24_min(7, js_round((B != 0 && B == B) ? B * 7 : 0)));   // oplMode / oplFb: +A || 0
  mode = (int)ma; fb = (int)fbv; n = kOplN[mode]; src = kOplSrc[mode]; isOut = kOplOut[mode];
  deep = js_to_int32(L.opl.oAmD) ? 25.6 : 5.33; vibK = js_pow(2, (js_to_int32(L.opl.oVbD) ? 14 : 7) / 1200.0) - 1;
  nc = 0;
  for (int j = 0; j < n; j++) {
    const double* f = L.opl.op[j];
    m2[j] = 0; const int mi = oplG(f[0], 0, 15); const double m2d = kOplMult[mi] * 2; m2[j] = (int)m2d;   // 0.5 * 2 = 1: an integer
    wv[j] = oplG(f[1], 0, 7); tl4[j] = oplG(f[2], 0, 63) * 4; kslS[j] = kOplKsl[oplG(f[3], 0, 3)];
    arR[j] = oplG(f[4], 0, 15); drR[j] = oplG(f[5], 0, 15); const int sl = oplG(f[6], 0, 15); slA[j] = sl == 15 ? 496 : sl * 16; rrR[j] = oplG(f[7], 0, 15);
    egt[j] = oplG(f[8], 0, 1); ksr[j] = oplG(f[9], 0, 1); am[j] = oplG(f[10], 0, 1); vib[j] = oplG(f[11], 0, 1);
    if (isOut[j]) nc++;
  }
  gain = 1 / std::sqrt((double)(nc ? nc : 1)) / 4096;
  for (int j = 0; j < 4; j++) { att[j] = 511; st[j] = acc[j] = pinc[j] = kslA[j] = rA[j] = rD[j] = rR[j] = out[j] = 0; }
  lastInc = -1; fp0 = fp1 = 0; lfoA = lfoV = dcx = dcy = cnt = cph = y0 = y1 = 0; vf = 1; released = false;
  offAt = std::isfinite(gate) ? u24_max(0, gate) * kOplRate : INFINITY; step = kOplRate / sr;
}
void U24Opl::setPitch(double inc) {   // block + F-number as the chip holds them, then the per-operator phase steps, key-scale values and rates
  const OplT& T = oplT();
  const double f = u24_max(1, u24_min(inc * sr, 12000));
  const int b = (int)u24_max(0, u24_min(7, std::ceil(js_log2(f / 48.4))));
  const double fnd = u24_max(1, u24_min(1023, js_round(f * (double)(1 << (20 - b)) / kOplRate)));
  const int fn = fnd == fnd ? (int)fnd : 0;
  const int kc = (b << 1) | (fn >> 9);
  for (int j = 0; j < n; j++) {
    pinc[j] = ((fn << b) * m2[j]) >> 1;
    const int kv = std::max(0, T.ksl[fn >> 6] - 8 * (7 - b)); kslA[j] = std::min(511, kv * kslS[j]);
    const int rof = ksr[j] ? kc : kc >> 2;
    auto rateOf = [&](int r) { return r ? std::min(63, r * 4 + rof) : 0; };
    rA[j] = rateOf(arR[j]); rD[j] = rateOf(drR[j]); rR[j] = rateOf(rrR[j]);
  }
}
double U24Opl::chip() {
  const OplT& T = oplT();
  if (!released && cnt >= offAt) { released = true; for (int j = 0; j < n; j++) st[j] = 3; }
  cnt++;
  lfoA += 3.7 / kOplRate; if (lfoA >= 1) lfoA -= 1; lfoV += 6.1 / kOplRate; if (lfoV >= 1) lfoV -= 1;
  const double trem = (1 - std::fabs(2 * lfoA - 1)) * deep;
  vf = 1 + (1 - std::fabs(2 * lfoV - 1)) * 2 * vibK - vibK;
  int sum = 0;
  for (int j = 0; j < n; j++) {
    double a = att[j];
    switch (st[j]) {
      case 0: { const int r = rA[j]; if (!r) break; if (r >= 60) a = 0; else a *= T.at[r]; if (a < 1) { a = 0; st[j] = 1; } break; }
      case 1: { const int r = rD[j]; if (r) a += T.dc[r]; if (a >= slA[j]) { a = slA[j]; st[j] = egt[j] ? 2 : 3; } break; }
      case 3: { const int r = rR[j]; if (r) a += T.dc[r]; if (a > 511) a = 511; break; }
      default: break;
    }
    att[j] = a;
    const int inc = vib[j] ? (int)js_round(pinc[j] * vf) : pinc[j];
    acc[j] = (acc[j] + inc) & 0xFFFFF;
    int p = acc[j] >> 10;
    if (j == 0) { if (fb) p += (fp0 + fp1) >> (9 - fb); } else if (src[j] >= 0) p += out[src[j]] >> 1;
    const int tot = std::min(511, (int)a + tl4[j] + kslA[j] + (am[j] ? (int)trem : 0));
    const int y = oplOut(T, wv[j], p & 1023, tot);
    out[j] = y; if (j == 0) { fp1 = fp0; fp0 = y; }
    if (isOut[j]) sum += y;
  }
  const double x = sum * gain, y = x - dcx + 0.995 * dcy; dcx = x; dcy = y;   // the chip's output is AC-coupled
  return y;
}
double U24Opl::s() { cph += step; while (cph >= 1) { cph -= 1; y0 = y1; y1 = chip(); } return y0 + (y1 - y0) * cph; }

}  // namespace thunder
