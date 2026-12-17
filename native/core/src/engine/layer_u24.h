// U24: the layer oscillators of the FM family (fm2 fmfb fmmetal fmcross fm4 fm6 genesis sb arcade), the additive family (addsaw addodd membrane bell bar chord) and karplus / vosim / formant:
// index.html's makeOsc / newOsc / fmOsc / addOsc / KSString, line for line. One object per layer, living on the caller's stack (no heap). The JS is the specification, quirks included:
// every Number is a double in the JS's order of operations, the float32 values are the ones the JS writes into Float32Arrays (the Karplus-Strong delay line and excitation), Math.sin / cos /
// exp / pow / round are the js_* functions. `blk` is the per-16-sample block hook (osc.blk(t, e0, inc) of renderLayer); `s` is the sample.
// What the JS throws on (a chord shape or an FM ratio read past its table) is refused here with kEngUnsupported by u24_layer_ok (the JS has no value for it: never silence). More than 64 partials is NOT a JS throw: it is a limit of this port's fixed arrays, also refused.
#ifndef THUNDER_ENGINE_LAYER_U24_H
#define THUNDER_ENGINE_LAYER_U24_H
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "engine/engine.h"

namespace thunder {

bool u24_is(LType t);                                  // a layer type of this unit
LType u24_layer_type(const char* name, size_t n);      // the JS name -> LType (Other if it is not one of this unit's)
bool u24_layer_ok(const EngLayer& L);                  // false: the JS throws, or this port's fixed arrays cannot hold the layer (more than 64 partials: the port's limit, the JS does not throw) (see layer_add.cpp)

// Math.max / Math.min on two doubles (NaN wins; +0 beats -0 for max, -0 beats +0 for min), and `x || d`
inline double u24_max(double a, double b) { if (a != a || b != b) return NAN; if (a == 0 && b == 0) return std::signbit(a) ? b : a; return a > b ? a : b; }
inline double u24_min(double a, double b) { if (a != a || b != b) return NAN; if (a == 0 && b == 0) return std::signbit(a) ? a : b; return a < b ? a : b; }

constexpr int kU24AddMax = 64;                         // partials of addOsc (addsaw: 1 + round(a * 31) = 32 at the most for a in [0, 1])

// the one-, two- and three-sine FM layers: fm2, fmfb, fmmetal, fmcross
struct U24Fm {
  int kind = 0;                                        // 0 fm2, 1 fmfb, 2 fmmetal, 3 fmcross
  double A = 0, B = 0, ratio = 1, I0 = 0, I = 0, r1 = 0, r2 = 0, r3 = 0, fb = 0;
  double p = 0, p1 = 0, p2 = 0, pa = 0, pb = 0;
  void init(int k, double a, double b);
  void blk(double env);
  double s(double inc);
};
// fmOsc: the operator models fm4, fm6, genesis, sb, arcade
struct U24FmOp {
  int n = 4; int alg = 0; int wf = 0; int q = 0;       // wf 0 sine, 1 opl (half-sine modulators), 2 fold
  const double* ratios = nullptr; double idx = 0, fbMax = 0, fb = 0, I = 0, base = 0;
  double ph[6] = {}, o[6] = {}, f1 = 0, f2 = 0;
  void init(LType t, double a, double b);
  void blk(double env);
  double s(double inc);
};
// addOsc: a bank of decaying sines at fixed ratios of the phase
struct U24Add {
  int n = 0, live = 0; double rs[kU24AddMax], am[kU24AddMax], dm[kU24AddMax], g[kU24AddMax]; double norm = 1, ph = 0;
  void init(LType t, double a, double b);
  void blk(double t, double env, double inc);
  double s(double inc);
};
struct U24Karplus {
  static constexpr int N = 4096;
  float b[N]; int w = 0; double lp = 0, dc = 0, dx = 0, g = 0, cP = 0, cT = 0; bool on = false, haveC = false;
  double A = 0, a = 0, t60 = 0; double sr = 0;
  void init(double sr, double a, double b);
  double s(double inc, EngRng& R);
};
struct U24Formant { double ratio = 1, wd = 0, ph = 0; void init(double a, double b); double s(double inc); };
struct U24Vosim { double ratio = 1, dec = 0, ph = 0, dc = 0; void init(double a, double b); double s(double inc); };

// FM OPL (web build 837 oplOsc): OPL2 / OPL3-style FM at the chip's 49716 Hz, resampled linearly; integer phase / EG / log-sine + exp tables as the JS. Tables are built once (opl_tables, eng_init()).
struct U24Opl {
  int n = 2, nc = 1, fb = 0, mode = 0;
  int wv[4], tl4[4], kslS[4], arR[4], drR[4], rrR[4], slA[4], egt[4], ksr[4], am[4], vib[4], m2[4];
  const int* src = nullptr; const int* isOut = nullptr;
  double deep = 5.33, vibK = 0, gain = 0, step = 1, offAt = INFINITY;
  double att[4]; int st[4], acc[4], pinc[4], kslA[4], rA[4], rD[4], rR[4], out[4];
  double lastInc = -1, lfoA = 0, lfoV = 0, dcx = 0, dcy = 0, cnt = 0, cph = 0, y0 = 0, y1 = 0, vf = 1, sr = 48000;
  int fp0 = 0, fp1 = 0; bool released = false;
  void init(const EngLayer& L, double sr, double a, double b, double gate);   // gate: the key-off in seconds (Infinity: never)
  void setPitch(double inc);
  double chip();
  void blk(double inc) { if (inc != lastInc) { lastInc = inc; setPitch(inc); } }
  double s();
};
void u24_opl_tables();   // builds the tables (idempotent, thread-safe); eng_init() calls it

struct ChipLayer;   // layer_chips.h: the chip layers (nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm), heap-held (a chip is large)
struct U24Osc {
  LType t = LType::Other;
  U24Fm fm; U24FmOp fo; U24Add add; U24Karplus ks; U24Formant fmt; U24Vosim vs; U24Opl opl;
  ChipLayer* chip = nullptr;
  U24Osc() = default; U24Osc(const U24Osc&) = delete; U24Osc& operator=(const U24Osc&) = delete; ~U24Osc();
  void init(const EngLayer& L, double sr, EngRng& R, double gate = INFINITY);
  void blk(double t, double env, double inc);
  double s(double inc, EngRng& R);
};

}  // namespace thunder
#endif
