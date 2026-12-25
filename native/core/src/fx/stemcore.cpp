// See stemcore.h. Statement by statement from class StemCore of index.html.
#include "fx/stemcore.h"

#include <algorithm>
#include <cmath>

#include "rt/jsmath.h"

namespace thunder {

static const double kPi = 3.141592653589793, kSqrt2 = 1.4142135623730951;   // Math.PI, Math.SQRT2

StemCore::StemCore(double sr) : sr_(sr), n_(std::max(1, (int)js_round(sr * 0.005))) {
  const auto r = [this](double v) { return Ramp{v, v, n_}; };
  gain_ = r(1); hpG_ = r(0); hpMix_ = r(0); lpG_ = r(0); lpMix_ = r(0);
}
void StemCore::to(Ramp& r, double v) { if (v == r.b) return; r.a = at(r, r.i); r.b = v; r.i = 0; if (first_) { r.a = v; r.i = n_; } }
void StemCore::cut(Ramp& g, Ramp& mix, double hz) {
  if (!(hz > 0)) { to(mix, 0); return; }
  const double v = js_tan(kPi * std::min(std::max(hz, 10.0), sr_ * 0.45) / sr_);
  if (mix.b == 0 && at(mix, mix.i) == 0) snap(g, v); else to(g, v);
  to(mix, 1);
}
void StemCore::process(float* L, float* R, int n, const StemDp& p) {
  to(gain_, p.gain); cut(hpG_, hpMix_, p.lc); cut(lpG_, lpMix_, p.hc); first_ = false;
  const int N = n_; Ramp &G = gain_, &hg = hpG_, &hm = hpMix_, &lg = lpG_, &lm = lpMix_;
  const bool hp = hm.i < N || hm.b != 0, lp = lm.i < N || lm.b != 0;
  if (!hp) z_[0][0] = z_[0][1] = z_[1][0] = z_[1][1] = 0;
  if (!lp) z_[0][2] = z_[0][3] = z_[1][2] = z_[1][3] = 0;
  if (!hp && !lp && G.i >= N && G.b == 1) return;
  double ha1 = 0, ha2 = 0, ha3 = 0, la1 = 0, la2 = 0, la3 = 0;
  const double K = kSqrt2;
  if (hp) { const double g = at(hg, hg.i); ha1 = 1 / (1 + g * (g + K)); ha2 = g * ha1; ha3 = g * ha2; }
  if (lp) { const double g = at(lg, lg.i); la1 = 1 / (1 + g * (g + K)); la2 = g * la1; la3 = g * la2; }
  for (int k = 0; k < n; k++) {
    const double gl = at(G, G.i + k);
    if (hp) {
      if (hg.i + k < N) { const double g = at(hg, hg.i + k); ha1 = 1 / (1 + g * (g + K)); ha2 = g * ha1; ha3 = g * ha2; }
      else if (hg.i < N) { const double g = hg.b; ha1 = 1 / (1 + g * (g + K)); ha2 = g * ha1; ha3 = g * ha2; }
    }
    if (lp) {
      if (lg.i + k < N) { const double g = at(lg, lg.i + k); la1 = 1 / (1 + g * (g + K)); la2 = g * la1; la3 = g * la2; }
      else if (lg.i < N) { const double g = lg.b; la1 = 1 / (1 + g * (g + K)); la2 = g * la1; la3 = g * la2; }
    }
    const double mh = hp ? at(hm, hm.i + k) : 0, ml = lp ? at(lm, lm.i + k) : 0;
    for (int c = 0; c < 2; c++) {
      float* B = c ? R : L; double* s = z_[c]; double x = B[k];
      if (hp) { const double v3 = x - s[1], v1 = ha1 * s[0] + ha2 * v3, v2 = s[1] + ha2 * s[0] + ha3 * v3; s[0] = 2 * v1 - s[0]; s[1] = 2 * v2 - s[1]; x += mh * (x - K * v1 - v2 - x); }
      if (lp) { const double v3 = x - s[3], v1 = la1 * s[2] + la2 * v3, v2 = s[3] + la2 * s[2] + la3 * v3; s[2] = 2 * v1 - s[2]; s[3] = 2 * v2 - s[3]; x += ml * (v2 - x); }
      B[k] = (float)(x * gl);
    }
  }
  for (Ramp* r : {&G, &hg, &hm, &lg, &lm}) r->i = n >= N - r->i ? N : r->i + n;
  for (int c = 0; c < 2; c++) for (int j = 0; j < 4; j++) { const double v = std::fabs(z_[c][j]); if (v < 1e-30 || !(v < 1e6)) z_[c][j] = 0; }   // no denormal tails, and a NaN from an earlier slot does not stay
}

}  // namespace thunder
