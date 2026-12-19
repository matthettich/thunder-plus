// U11: master-worklet.js in C++. See master.h. Every statement follows the JS in order, with its float32 stores (Float32Array) kept.
#include "master/master.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "rt/jsmath.h"

namespace thunder {
namespace {

#ifdef THUNDER_MASTER_NO_SLEEP
constexpr bool kSleepDefault = false;
#else
constexpr bool kSleepDefault = true;
#endif
const double TAU = 3.141592653589793 * 2;   // Math.PI * 2
inline double dbToLin(double d) { return js_pow(10, d / 20); }
inline double linToDb(double x) { return 20 * std::log10(std::max(x, 1e-12)); }   // (std::log10: V8's is its own fdlibm port)
inline double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline bool finite(double v) { return (v - v) == 0; }   // the worklet's `fin` test: not NaN, not +-Infinity
inline float f32(double v) { return (float)v; }

struct Biq { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
struct BiqC { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
inline double bqRun(const BiqC& c, Biq& s, double x) {
  const double y = c.b0 * x + c.b1 * s.x1 + c.b2 * s.x2 - c.a1 * s.y1 - c.a2 * s.y2;
  s.x2 = s.x1; s.x1 = x; s.y2 = s.y1; s.y1 = y; return y;
}
inline bool dead4(const Biq& h) { return std::fabs(h.x1) < 1e-20 && std::fabs(h.x2) < 1e-20 && std::fabs(h.y1) < 1e-20 && std::fabs(h.y2) < 1e-20; }

}  // namespace

// ---- FFT (radix-2, in place, complex), N fixed at 2048 -----------------------------------------------------------------------------
struct FFTN {
  int n; std::vector<uint32_t> rev; std::vector<double> cs, sn;
  std::vector<double> twr, twi;   // 30 Nov (perf): cs / sn again, stage by stage and contiguous (stage `size` at [size/2 - 1, size - 1)): the inner loop reads them in order and vectorizes
  explicit FFTN(int n_) : n(n_), rev((size_t)n_), cs((size_t)n_ / 2), sn((size_t)n_ / 2) {
    int bits = 0; while ((1 << bits) < n) bits++;   // Math.log2(n) | 0 for a power of two
    for (int i = 0; i < n; i++) { uint32_t r = 0; for (int b = 0; b < bits; b++) r = (r << 1) | (uint32_t)((i >> b) & 1); rev[(size_t)i] = r; }
    for (int i = 0; i < n / 2; i++) { cs[(size_t)i] = std::cos(TAU * i / n); sn[(size_t)i] = -std::sin(TAU * i / n); }
    twr.assign((size_t)(n > 1 ? n - 1 : 1), 0.0); twi.assign(twr.size(), 0.0);
    for (int size = 2; size <= n; size <<= 1) { const int half = size >> 1, step = n / size; for (int j = 0; j < half; j++) { twr[(size_t)(half - 1 + j)] = cs[(size_t)(j * step)]; twi[(size_t)(half - 1 + j)] = sn[(size_t)(j * step)]; } }
  }
  // 30 Nov (perf, bit for bit): the same butterflies with the same operands in the same expression. Each butterfly reads and writes only its own two points, so the order in which a
  // stage visits them changes nothing; the twiddles are the same doubles from a contiguous table, so the j loop vectorizes (lanes do the scalar arithmetic: no fused multiply-add, the
  // core is built with -ffp-contract=off); the direction is a template (no branch inside); the inverse's /n is * (1/n) when n is a power of two (exact: the same correctly rounded
  // x * 2^-k either way).
  void run(double* re, double* im, bool inverse) const { if (inverse) runT<true>(re, im); else runT<false>(re, im); }
  template <bool kInv> void runT(double* __restrict re, double* __restrict im) const {
    for (int i = 0; i < n; i++) { const int j = (int)rev[(size_t)i]; if (j > i) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (int size = 2; size <= n; size <<= 1) {
      const int half = size >> 1;
      const double* __restrict TR = twr.data() + (half - 1); const double* __restrict TI = twi.data() + (half - 1);
      for (int i = 0; i < n; i += size) {
        double* __restrict ra = re + i; double* __restrict ia = im + i; double* __restrict rb = re + i + half; double* __restrict ib = im + i + half;
        for (int j = 0; j < half; j++) {
          const double wr = TR[j], wi = kInv ? -TI[j] : TI[j];
          const double tr = rb[j] * wr - ib[j] * wi, ti = rb[j] * wi + ib[j] * wr;
          rb[j] = ra[j] - tr; ib[j] = ia[j] - ti; ra[j] += tr; ia[j] += ti;
        }
      }
    }
    if (kInv) {
      if ((n & (n - 1)) == 0) { const double r = 1.0 / n; for (int i = 0; i < n; i++) { re[i] *= r; im[i] *= r; } }
      else { for (int i = 0; i < n; i++) { re[i] /= n; im[i] /= n; } }
    }
  }
};

// ---- Resonance suppressor ----------------------------------------------------------------------------------------------------------
class Suppressor {
 public:
  struct P { double depth = .5, sharp = .5, sel = 3, atk = 8, rel = 90, lo = 150, hi = 12000, mix = 1; bool delta = false; } p;
  explicit Suppressor(double sr)
      : sr_(sr), fft_(2048), win_((size_t)N), inL_((size_t)N), inR_((size_t)N), olaL_((size_t)(N + H)), olaR_((size_t)(N + H)),
        reL_((size_t)N), imL_((size_t)N), reR_((size_t)N), imR_((size_t)N), db_((size_t)K), env_((size_t)K), pre_((size_t)K + 1), pw_((size_t)K),
        red_((size_t)K), redS_((size_t)K), tmp_((size_t)K), fw_((size_t)K), dryL_((size_t)(N + H)), dryR_((size_t)(N + H)) {
    for (int i = 0; i < N; i++) win_[(size_t)i] = f32(std::sqrt(0.5 - 0.5 * std::cos(TAU * i / N)));
    setFocus();
  }
  void set(const P& np) {
    const bool same = np.depth == p.depth && np.sharp == p.sharp && np.sel == p.sel && np.atk == p.atk && np.rel == p.rel && np.lo == p.lo && np.hi == p.hi && np.mix == p.mix && np.delta == p.delta;
    p = np; setFocus();
    if (!same) { fixedA_ = false; rz_ = false; }   // (SLEEP: a changed setting wakes it; the analysis has to settle again under it)
  }
  // review (beta #910): switched back on, the rings and the overlap-add held the audio from when it went off (a ~50 ms replay): start empty. Same state as master-worklet.js Suppressor.reset();
  // the sleep bookkeeping goes back to "not proven zero" (exact: it only ever skips work that is an identity).
  void reset() {
    for (auto* v : {&inL_, &inR_, &olaL_, &olaR_, &dryL_, &dryR_, &redS_, &red_}) std::fill(v->begin(), v->end(), 0.0f);
    std::fill(pw_.begin(), pw_.end(), 0.0); std::fill(env_.begin(), env_.end(), 0.0f);
    w_ = 0; cnt_ = 0; rd_ = 0; stage_ = 0; rdSnap_ = 0; dw_ = 0;
    zrun_ = 0; nextTry_ = 0; fixedA_ = false; rz_ = false;
  }
  void setFocus() {
    const double lo = p.lo, hi = p.hi, binHz = sr_ / N;
    for (int k = 0; k < K; k++) {
      const double f = std::max(1.0, k * binHz), a = std::log2(f / lo), b = std::log2(hi / f);
      fw_[(size_t)k] = f32(clampd(a * 2 + 1, 0, 1) * clampd(b * 2 + 1, 0, 1));
    }
  }
  int latency() const { return N + D; }
  // SLEEP (exact, N1 master sleep): the heavy work of a hop (the loads, the four FFTs, the gain, the overlap) is arithmetic on the window; a window that is all +0 gives all-zero
  // spectra, a zero gain and a zero overlap-add, so those steps are skipped when the window is provably zero (zrun_ >= N: the last N input samples were all +0 bits) and the analysis
  // (analyse(true)) runs with m = 0, the same arithmetic as before. Once the analysis state itself has stopped moving (pw_ and redS_ unchanged by a zero-fed analysis) and every ring
  // holds only +0, the whole call is replayed as counter arithmetic (skipZero). Every skip is an identity on the state, so the output is bit for bit the unskipped one (test master_sleep).
  // (One state bit can differ and never reaches the output: an overlap entry that is -0 (a negative sum that underflowed) is made +0 by the unskipped overlap-add of a zero window and stays -0 when that is skipped. A zero
  // window only covers frames whose dry sample is +0, and with a +0 dry sample both mixes give +0 for either sign; the entry is set to +0 when it is read. The ring scan counts a -0 as not zero, so the deep sleep waits for it.)
  void setSleep(bool on) { sleepOn_ = on; if (!on) { rz_ = false; fixedA_ = false; } }
  bool sleeping() const { return rz_ && fixedA_ && scr0_ && sleepOn_; }   // the last call (or the next) is pure counter arithmetic
  uint32_t lightHops() const { return lightHops_; }     // hops whose window was all zero (FFTs skipped)
  uint32_t sleptCalls() const { return sleptCalls_; }   // process() calls replayed by skipZero
  static bool bitsZero(const float* a, int n) { uint32_t o = 0; for (int i = 0; i < n; i++) { uint32_t u; std::memcpy(&u, a + i, 4); o |= u; } return o == 0; }
  void process(float* L, float* R, int n) {
    const bool allz = sleepOn_ && bitsZero(L, n) && bitsZero(R, n);
    if (!allz) { rz_ = false; nextTry_ = 0; }   // a non-zero sample wakes it: this whole call runs normally (state is exactly what the unskipped run has). (nextTry_: zrun_ starts again from 0, so a retry mark left by a failed ring scan must not outlive the silence it was set in: it held the next deep sleep back until the new silence was as long as the old one)
    if (allz && rz_ && fixedA_ && scr0_) { skipZero(n); sleptCalls_++; return; }
    if (stage_) step();
    for (int i = 0; i < n; i++) {
      inL_[(size_t)w_] = L[i]; inR_[(size_t)w_] = R[i];
      { uint32_t a, b; std::memcpy(&a, L + i, 4); std::memcpy(&b, R + i, 4); zrun_ = (a | b) == 0 ? (zrun_ < kZSat ? zrun_ + 1 : zrun_) : 0; }
      const double dl = dryL_[(size_t)dw_], dr = dryR_[(size_t)dw_]; dryL_[(size_t)dw_] = L[i]; dryR_[(size_t)dw_] = R[i]; if (++dw_ == M) dw_ = 0;   // (x + 1) % M, without the division
      if (++w_ == N) w_ = 0;
      const double wl = olaL_[(size_t)rd_], wr = olaR_[(size_t)rd_]; olaL_[(size_t)rd_] = 0; olaR_[(size_t)rd_] = 0; if (++rd_ == M) rd_ = 0;
      if (p.delta) { L[i] = f32(dl - wl); R[i] = f32(dr - wr); }
      else { L[i] = f32(dl + (wl - dl) * p.mix); R[i] = f32(dr + (wr - dr) * p.mix); }
      if (++cnt_ >= H) { cnt_ = 0; if (stage_) finish(); stage_ = 1; rdSnap_ = rd_; zwin_ = sleepOn_ && zrun_ >= N; step(); }
    }
    if (allz && !rz_ && fixedA_ && scr0_ && zrun_ >= kDeepZ && zrun_ >= nextTry_) {   // the rings are zero by the arithmetic of the run lengths; scan once to be sure (rare: only once the analysis has settled)
      rz_ = ringsZero(); if (!rz_) nextTry_ = zrun_ + 1024;
    }
  }
  bool ringsZero() const {
    return bitsZero(inL_.data(), N) && bitsZero(inR_.data(), N) && bitsZero(dryL_.data(), M) && bitsZero(dryR_.data(), M) && bitsZero(olaL_.data(), M) && bitsZero(olaR_.data(), M);
  }
  // The call process() would make on n all-zero samples with the rings all +0, the analysis settled (fixedA_) and the scratch zero (scr0_): every step() is then an identity on the state, so only the counters move:
  // the stage machine (one step at the top of the call, a hop's finish + step 1 at each hop edge), the hop count, the three ring positions and rdSnap_. The output block is already +0 bits (= what the rings give).
  void skipZero(int n) {
    if (stage_) stage_ = stage_ == 4 ? 0 : stage_ + 1;
    zrun_ = zrun_ + n < kZSat ? zrun_ + n : kZSat;
    int done = 0;
    while (done < n) {
      const int t = std::min(n - done, H - cnt_);
      cnt_ += t; done += t;
      if (cnt_ >= H) { cnt_ = 0; rdSnap_ = (rd_ + done) % M; stage_ = 2; }   // finish() of the last hop (an identity), then step 1 (an identity): stage 2 waits
    }
    w_ = (w_ + n) % N; dw_ = (dw_ + n) % M; rd_ = (rd_ + n) % M;
  }
  void finish() { while (stage_) step(); }
  void step() {
    const int st = stage_; double *reL = reL_.data(), *imL = imL_.data(), *reR = reR_.data(), *imR = imR_.data();
    if (st == 1) {
      if (zwin_) {   // the window is all +0: its spectra are all zero (a zero window times the Hann, then the FFT of zeros), so the loads and the first FFT are skipped; the scratch is made zero once
        if (!scr0_) { std::fill(reL_.begin(), reL_.end(), 0.0); std::fill(imL_.begin(), imL_.end(), 0.0); std::fill(reR_.begin(), reR_.end(), 0.0); std::fill(imR_.begin(), imR_.end(), 0.0); scr0_ = true; }
        lightHops_++;
      } else {
        fixedA_ = false; scr0_ = false;
        for (int i = 0; i < N; i++) { const int j = (w_ + i) & (N - 1); reL[i] = inL_[(size_t)j] * (double)win_[(size_t)i]; imL[i] = 0; reR[i] = inR_[(size_t)j] * (double)win_[(size_t)i]; imR[i] = 0; } fft_.run(reL, imL, false);
      }
    }
    else if (st == 2) { if (scr0_) analyse(true); else { fft_.run(reR, imR, false); analyse(false); } }
    else if (st == 3) { if (!scr0_) { gain(); fft_.run(reL, imL, true); } }
    else { if (!scr0_) { fft_.run(reR, imR, true); overlap(); } stage_ = 0; return; }
    stage_ = st + 1;
  }
  void analyse(bool zeroIn) {
    const double *reL = reL_.data(), *imL = imL_.data(), *reR = reR_.data(), *imR = imR_.data();
    float* db = db_.data();
    const double av = 1 - js_exp(-((double)H / sr_) / 0.06);
    uint64_t chg = 0;   // SLEEP: any pw_ / redS_ value that this analysis changed (bit pattern)
    for (int k = 0; k < K; k++) {
      const double m = zeroIn ? 0.0 : (reL[k] * reL[k] + imL[k] * imL[k] + reR[k] * reR[k] + imR[k] * imR[k]) * 0.5;   // (zeroIn: the scratch is all zero, the sum is +0)
      const double o = pw_[(size_t)k]; pw_[(size_t)k] += (m - pw_[(size_t)k]) * av; db[k] = f32(10 * std::log10(pw_[(size_t)k] + 1e-20));
      uint64_t a, b; std::memcpy(&a, &o, 8); std::memcpy(&b, &pw_[(size_t)k], 8); chg |= a ^ b;
    }
    const double sharp = clampd(p.sharp, 0, 1);   // safe on its own: sharp > 1 would index pre[] past K (chain.cpp clamps too); in 0..1 this is the identity
    const double oct = 0.25 + (1 - sharp) * 1.25, half = js_pow(2, oct / 2); double* pre = pre_.data();
    pre[0] = 0; for (int k = 0; k < K; k++) pre[k + 1] = pre[k] + (double)db[k];
    for (int k = 1; k < K; k++) {
      const double a = std::max(1.0, std::floor(k / half)), b = std::min((double)(K - 1), std::ceil(k * half));
      env_[(size_t)k] = f32((pre[(int)b + 1] - pre[(int)a]) / (b - a + 1));
    }
    env_[0] = env_[1];
    const double maxCut = 18 * p.depth + 2, sc = 0.35 + 1.15 * p.depth;
    for (int k = 0; k < K; k++) { const double ex = (double)db[k] - (double)env_[(size_t)k] - p.sel; tmp_[(size_t)k] = ex > 0 ? f32(std::min(maxCut, ex * sc) * (double)fw_[(size_t)k]) : 0.0f; }
    const double radd = js_round(1 + (1 - sharp) * 5); const int rad = (int)radd;
    // the weight of a neighbour d bins away, (1 - d / (radd + 1)), the same expression once per d instead of once per pair (perf, bit for bit). rad is 1..6 for sharp in 0..1;
    // the table holds 16: a sharpness outside 0..1 that makes rad larger falls back to the expression itself
    double wt[16]; const bool tab = rad >= 0 && rad < 16;
    if (tab) for (int d = 0; d <= rad; d++) wt[d] = 1 - (double)d / (radd + 1);
    for (int k = 0; k < K; k++) {
      double m = 0; const int a = std::max(0, k - rad), b = std::min(K - 1, k + rad);
      if (tab) { for (int j = a; j <= b; j++) { const double v = (double)tmp_[(size_t)j] * wt[std::abs(j - k)]; if (v > m) m = v; } }
      else { for (int j = a; j <= b; j++) { const double v = (double)tmp_[(size_t)j] * (1 - (double)std::abs(j - k) / (radd + 1)); if (v > m) m = v; } }
      red_[(size_t)k] = f32(m);
    }
    const double fr = (double)H / sr_, ca = js_exp(-fr / std::max(0.001, p.atk / 1000)), cr = js_exp(-fr / std::max(0.005, p.rel / 1000));
    for (int k = 0; k < K; k++) {
      const double t = red_[(size_t)k], c = t > redS_[(size_t)k] ? ca : cr; const float o = redS_[(size_t)k]; redS_[(size_t)k] = f32(t + ((double)redS_[(size_t)k] - t) * c);
      uint32_t a, b; std::memcpy(&a, &o, 4); std::memcpy(&b, &redS_[(size_t)k], 4); chg |= (uint64_t)(a ^ b);
    }
    fixedA_ = sleepOn_ && zeroIn && chg == 0;   // a zero-fed analysis that moved nothing: the next one (same parameters, same zero input) moves nothing either
  }
  void gain() {
    double *reL = reL_.data(), *imL = imL_.data(), *reR = reR_.data(), *imR = imR_.data();
    for (int k = 0; k < K; k++) {
      if (redS_[(size_t)k] == 0.0f) continue;   // (perf, bit for bit) no reduction: js_pow(10, -0 / 20) is exactly 1 and x * 1 is x (half the bins: above `hi` the focus weight is 0)
      const double g = js_pow(10, -(double)redS_[(size_t)k] / 20);
      reL[k] *= g; imL[k] *= g; reR[k] *= g; imR[k] *= g;
      if (k > 0 && k < N / 2) { const int m = N - k; reL[m] *= g; imL[m] *= g; reR[m] *= g; imR[m] *= g; }
    }
  }
  void overlap() {
    int j = (rdSnap_ + D) % M;   // then + 1 a step with the wrap (was (rdSnap_ + D + i) % M per sample)
    for (int i = 0; i < N; i++, j = j + 1 == M ? 0 : j + 1) {
      olaL_[(size_t)j] = f32((double)olaL_[(size_t)j] + reL_[(size_t)i] * (double)win_[(size_t)i] * 0.5);
      olaR_[(size_t)j] = f32((double)olaR_[(size_t)j] + reR_[(size_t)i] * (double)win_[(size_t)i] * 0.5);
    }
  }
  void bands(int n, float* out) const {
    const double binHz = sr_ / N;
    for (int b = 0; b < n; b++) {
      const double f0 = 20 * js_pow(1000, (double)b / n), f1 = 20 * js_pow(1000, (double)(b + 1) / n);
      const int k0 = (int)std::max(1.0, std::floor(f0 / binHz)), k1 = (int)std::min((double)(K - 1), std::max((double)k0, std::ceil(f1 / binHz)));
      double m = 0; for (int k = k0; k <= k1; k++) if ((double)redS_[(size_t)k] > m) m = redS_[(size_t)k];
      out[b] = f32(m);
    }
  }
  static constexpr int N = 2048, H = 512, K = N / 2 + 1, D = H, M = N + D;
  static_assert((N & (N - 1)) == 0, "step() wraps the input ring with & (N - 1)");
 private:
  double sr_; FFTN fft_;
  std::vector<float> win_, inL_, inR_, olaL_, olaR_;
  std::vector<double> reL_, imL_, reR_, imR_;
  std::vector<float> db_, env_; std::vector<double> pre_, pw_;
  std::vector<float> red_, redS_, tmp_, fw_, dryL_, dryR_;
  int stage_ = 0, rdSnap_ = 0, w_ = 0, cnt_ = 0, rd_ = 0, dw_ = 0;
  // SLEEP bookkeeping (not audio state): zrun_ the trailing run of all-+0 input frames (saturating), zwin_ this hop's window is all zero, scr0_ the four scratch arrays are all zero, fixedA_ the analysis
  // state is at its fixed point under zero input, rz_ every ring was scanned and holds only +0 (valid while the input stays +0).
  static constexpr int kZSat = 1 << 30, kDeepZ = 2 * N + D + H + 4 * 128;   // (the last window with a sample in it ends N after it; its overlap-add is read out D + N later; plus the stage steps' delay)
  int zrun_ = 0, nextTry_ = 0; bool sleepOn_ = kSleepDefault, zwin_ = false, scr0_ = true, fixedA_ = false, rz_ = false; uint32_t lightHops_ = 0, sleptCalls_ = 0;
};

// ---- Compressor --------------------------------------------------------------------------------------------------------------------
class Compressor {
 public:
  struct P { double thr = -14, ratio = 2, atk = 10, rel = 150, knee = 6, makeup = 0, mix = 1, hpf = 80; bool autoRel = true, automk = true; } p;
  double gr = 0, load = 0, detMax = -200;
  explicit Compressor(double sr) : sr_(sr) { setHpf(); }
  void set(const P& np) { p = np; setHpf(); }
  void setHpf() {
    const double f = std::max(10.0, p.hpf != 0 ? p.hpf : 10.0), w = TAU * f / sr_, c = std::cos(w), s = std::sin(w), a = s / (2 * 0.7071067811865476);   // Math.SQRT1_2
    const double a0 = 1 + a; hc_.b0 = (1 + c) / 2 / a0; hc_.b1 = -(1 + c) / a0; hc_.b2 = (1 + c) / 2 / a0; hc_.a1 = -2 * c / a0; hc_.a2 = (1 - a) / a0;
    hpOn_ = p.hpf > 15;   // ((hpf || 0) > 15)
  }
  bool quiet() const { if (!(gr > -1e-12)) return false; for (int c = 0; c < 2; c++) if (!dead4(hp_[c])) return false; return true; }
  double curve(double x) const {
    const double thr = p.thr, ratio = p.ratio, knee = p.knee, s = 1 - 1 / ratio, o = x - thr;
    if (knee > 0 && std::fabs(o) <= knee / 2) return -s * (o + knee / 2) * (o + knee / 2) / (2 * knee);
    return o > 0 ? -s * o : 0;
  }
  void process(float* L, float* R, int n) {
    const double sr = sr_, ca = js_exp(-1 / (sr * std::max(0.0001, p.atk / 1000)));
    const double mk = p.automk ? -curve(0) * 0.5 + p.makeup : p.makeup, mkLin = dbToLin(mk);
    for (int i = 0; i < n; i++) {
      const double l = L[i], r = R[i];
      const double dl = hpOn_ ? bqRun(hc_, hp_[0], l) : l, dr = hpOn_ ? bqRun(hc_, hp_[1], r) : r;
      const double lv = linToDb(std::max(std::fabs(dl), std::fabs(dr)));
      if (lv > detMax) detMax = lv;
      const double target = curve(lv);
      if (target < gr) gr = target + (gr - target) * ca;
      else {
        const double relMs = p.autoRel ? p.rel * (0.5 + 2.5 * load) : p.rel;
        const double cr = js_exp(-1 / (sr * std::max(0.001, relMs / 1000)));
        gr = target + (gr - target) * cr;
      }
      load += ((gr < -1 ? 1.0 : 0.0) - load) * 0.00002;
      const double g = dbToLin(gr) * mkLin, m = p.mix;
      L[i] = f32(l * (1 - m) + l * g * m); R[i] = f32(r * (1 - m) + r * g * m);
    }
  }
 private:
  double sr_; Biq hp_[2]; BiqC hc_; bool hpOn_ = false;
};

// ---- Limiter -----------------------------------------------------------------------------------------------------------------------
class Limiter {
 public:
  struct P { double drive = 0, ceil = -1, rel = 120, look = 3; bool tp = true; } p;
  double env = 1, grMin = 1; int L = 1;
  Limiter(double sr, double maxLookMs) : sr_(sr), cap_(std::max(1, (int)js_round(sr * maxLookMs / 1000))),
      dl_((size_t)cap_), dr_((size_t)cap_), qv_((size_t)cap_ + 4), qi_((size_t)cap_ + 4), box_((size_t)cap_) { alloc(); }
  void set(const P& np) { const double old = p.look; p = np; if (p.look != old) alloc(); }
  void reset() { alloc(); env = 1; for (auto& c : h_) for (float& v : c) v = 0; }   // review (beta #910): switched back on, no replay of the audio from when it went off (JS Limiter.reset(): alloc + env 1 + the history)
  void alloc() {
    L = (int)std::min((double)cap_, std::max(1.0, js_round(sr_ * p.look / 1000)));   // (a look-ahead longer than the storage is cut to it)
    std::fill(dl_.begin(), dl_.end(), 0.0f); std::fill(dr_.begin(), dr_.end(), 0.0f); di_ = 0;
    std::fill(qv_.begin(), qv_.end(), 0.0f); std::fill(qi_.begin(), qi_.end(), (int64_t)0); qh_ = qt_ = 0; t_ = 0;
    std::fill(box_.begin(), box_.end(), 1.0f); bs_ = L; bi_ = 0;
  }
  int latency() const { return L; }
  static double tpPeak(const float* h) {
    double m = std::max(std::fabs((double)h[1]), std::fabs((double)h[2]));
    const double h0 = h[0], h1 = h[1], h2 = h[2], h3 = h[3];
    for (int q = 1; q < 4; q++) {
      const double t = q * .25, t2 = t * t, t3 = t2 * t;
      const double v = 0.5 * ((2 * h1) + (-h0 + h2) * t + (2 * h0 - 5 * h1 + 4 * h2 - h3) * t2 + (-h0 + 3 * h1 - 3 * h2 + h3) * t3);
      if (std::fabs(v) > m) m = std::fabs(v);
    }
    return m;
  }
  void process(float* Lc, float* Rc, int n) {
    const double ceil_ = dbToLin(p.ceil), drive = dbToLin(p.drive); const int Lk = L; const int64_t cap = (int64_t)Lk + 4;
    const double cr = js_exp(-1 / (sr_ * std::max(0.001, p.rel / 1000)));
    double gmin = 1;
    for (int i = 0; i < n; i++) {
      const double l = (double)Lc[i] * drive, r = (double)Rc[i] * drive;
      double pk = std::max(std::fabs(l), std::fabs(r));
      if (p.tp) {
        float* a = h_[0]; float* b = h_[1];
        a[0] = a[1]; a[1] = a[2]; a[2] = a[3]; a[3] = f32(l); b[0] = b[1]; b[1] = b[2]; b[2] = b[3]; b[3] = f32(r);
        pk = std::max(pk, std::max(tpPeak(a), tpPeak(b)));   // (Math.max(pk, x, y))
      }
      const double need = pk > ceil_ ? ceil_ / pk : 1;
      const int64_t t = t_++;
      while (qt_ > qh_ && (double)qv_[(size_t)((qt_ - 1) % cap)] >= need) qt_--;
      qv_[(size_t)(qt_ % cap)] = f32(need); qi_[(size_t)(qt_ % cap)] = t; qt_++;
      while (qi_[(size_t)(qh_ % cap)] <= t - (Lk + 2)) qh_++;
      const double hmin = qv_[(size_t)(qh_ % cap)];
      bs_ += hmin - (double)box_[(size_t)bi_]; box_[(size_t)bi_] = f32(hmin); bi_ = (bi_ + 1) % Lk;
      const double G = std::min(1.0, bs_ / Lk);
      env = G < env ? G : G + (env - G) * cr;
      const double ol = dl_[(size_t)di_], orr = dr_[(size_t)di_]; dl_[(size_t)di_] = f32(l); dr_[(size_t)di_] = f32(r); di_ = (di_ + 1) % Lk;
      double yl = ol * env, yr = orr * env;
      if (yl > ceil_) yl = ceil_; else if (yl < -ceil_) yl = -ceil_;
      if (yr > ceil_) yr = ceil_; else if (yr < -ceil_) yr = -ceil_;
      Lc[i] = f32(yl); Rc[i] = f32(yr);
      if (env < gmin) gmin = env;
    }
    grMin = std::min(grMin, gmin);
  }
 private:
  double sr_; int cap_;
  std::vector<float> dl_, dr_, qv_; std::vector<int64_t> qi_; std::vector<float> box_;
  int di_ = 0, bi_ = 0; int64_t qh_ = 0, qt_ = 0, t_ = 0; double bs_ = 1;
  float h_[2][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}};
};

// ---- Loudness (ITU-R BS.1770 K-weighting, short-term 3 s) ---------------------------------------------------------------------------
class Loudness {
 public:
  explicit Loudness(double sr) {
    const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    const double K = std::tan(3.141592653589793 * f0 / sr), Vh = js_pow(10, G / 20), Vb = js_pow(Vh, 0.4996667741545416), a0 = 1 + K / Q + K * K;
    s1_.b0 = (Vh + Vb * K / Q + K * K) / a0; s1_.b1 = 2 * (K * K - Vh) / a0; s1_.b2 = (Vh - Vb * K / Q + K * K) / a0; s1_.a1 = 2 * (K * K - 1) / a0; s1_.a2 = (1 - K / Q + K * K) / a0;
    const double f1 = 38.13547087602444, Q1 = 0.5003270373238773, K1 = std::tan(3.141592653589793 * f1 / sr), a01 = 1 + K1 / Q1 + K1 * K1;
    s2_.b0 = 1; s2_.b1 = -2; s2_.b2 = 1; s2_.a1 = 2 * (K1 * K1 - 1) / a01; s2_.a2 = (1 - K1 / Q1 + K1 * K1) / a01;
    blk_ = (int)js_round(sr * 0.1);
  }
  void process(const float* L, const float* R, int n) {
    for (int i = 0; i < n; i++) {
      const double l = bqRun(s2_, st_[0][1], bqRun(s1_, st_[0][0], L[i]));
      const double r = bqRun(s2_, st_[1][1], bqRun(s1_, st_[1][0], R[i]));
      acc_ += l * l + r * r;
      if (++cnt_ >= blk_) block();
    }
  }
  bool quiet() const { for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) if (!dead4(st_[c][k])) return false; return true; }
  void reset() { for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) st_[c][k] = Biq{}; cnt_ = 0; hi_ = 0; filled_ = 0; acc_ = 0; for (double& h : hist_) h = 0; }   // scalars and fixed arrays only (audio thread)
  void skip(int n) { while (n > 0) { const int t = std::min(n, blk_ - cnt_); cnt_ += t; n -= t; if (cnt_ >= blk_) block(); } }
  double shortTerm() const {
    if (!filled_) return -INFINITY;
    double s = 0; for (int i = 0; i < filled_; i++) s += hist_[i];
    const double ms = s / filled_; return ms > 0 ? -0.691 + 10 * std::log10(ms) : -INFINITY;
  }
 private:
  void block() { hist_[hi_] = acc_ / cnt_; hi_ = (hi_ + 1) % 30; filled_ = std::min(30, filled_ + 1); acc_ = 0; cnt_ = 0; }
  BiqC s1_, s2_; Biq st_[2][2]; int blk_ = 1, cnt_ = 0, hi_ = 0, filled_ = 0; double acc_ = 0, hist_[30] = {};
};

// ---- MasterProcessor -----------------------------------------------------------------------------------------------------------------
MasterSet master_safe_limiter_set() {
  MasterSet s; s.hasLim = true; s.lim.on = true; s.lim.drive = 0; s.lim.ceil = -1; s.lim.rel = 120; s.lim.look = 3; s.lim.tp = true; return s;
}

MasterProcessor::MasterProcessor(double sampleRate, bool meters, double maxLookMs)
    : sr_(sampleRate), meters_(meters), sup_(new Suppressor(sampleRate)), comp_(new Compressor(sampleRate)), lim_(new Limiter(sampleRate, maxLookMs)),
      inLu_(new Loudness(sampleRate)), outLu_(new Loudness(sampleRate)) {}
MasterProcessor::~MasterProcessor() = default;

void MasterProcessor::set(const MasterSet& s) {
  if (s.hasSup) {
    const bool wasSup = on_sup_; on_sup_ = s.sup.on; if (on_sup_ && !wasSup) sup_->reset(); Suppressor::P q = sup_->p; const SupSet& u = s.sup;
    auto take = [](MOpt v, double& d) { if (v && finite(*v)) d = *v; };
    take(u.depth, q.depth); take(u.sharp, q.sharp); take(u.sel, q.sel); take(u.atk, q.atk); take(u.rel, q.rel); take(u.mix, q.mix);
    if (u.lo && finite(*u.lo) && *u.lo > 0) q.lo = *u.lo;   // lo / hi go through log2: zero or less is kept out
    if (u.hi && finite(*u.hi) && *u.hi > 0) q.hi = *u.hi;
    if (u.delta) q.delta = *u.delta;
    sup_->set(q);
  }
  if (s.hasComp) {
    on_comp_ = s.comp.on; Compressor::P q = comp_->p; const CompSet& u = s.comp;
    auto take = [](MOpt v, double& d) { if (v && finite(*v)) d = *v; };
    take(u.thr, q.thr); take(u.atk, q.atk); take(u.rel, q.rel); take(u.knee, q.knee); take(u.makeup, q.makeup); take(u.mix, q.mix); take(u.hpf, q.hpf);
    if (u.ratio && finite(*u.ratio) && *u.ratio > 0) q.ratio = *u.ratio;
    if (u.autoRel) q.autoRel = *u.autoRel;
    if (u.autoMakeup) q.automk = *u.autoMakeup;
    comp_->set(q);
  }
  if (s.hasLim) {
    const bool was = on_lim_; on_lim_ = s.lim.on; Limiter::P q = lim_->p; const LimSet& u = s.lim;
    auto take = [](MOpt v, double& d) { if (v && finite(*v)) d = *v; };
    take(u.drive, q.drive); take(u.ceil, q.ceil); take(u.rel, q.rel); take(u.look, q.look);
    if (u.tp) q.tp = *u.tp;
    lim_->set(q);
    if (on_lim_ && !was) { zr_ = 0; lim_->reset(); }
  }
}

void MasterProcessor::setSleep(bool on) { sup_->setSleep(on); }
bool MasterProcessor::sleeping() const { return on_sup_ ? sup_->sleeping() : false; }
uint32_t MasterProcessor::supLightHops() const { return sup_->lightHops(); }
uint32_t MasterProcessor::supSleptCalls() const { return sup_->sleptCalls(); }

int MasterProcessor::latencySup() const { return on_sup_ ? Suppressor::N + Suppressor::D : 0; }
int MasterProcessor::latencyLim() const { return on_lim_ ? lim_->latency() : 0; }
int MasterProcessor::latency() const { return latencySup() + latencyLim(); }

bool MasterProcessor::popMeter(MasterMeter* out) {
  if (qn_ == 0) return false;
  *out = q_[qh_]; qh_ = (qh_ + 1) % kMeterQueue; qn_--; return true;
}

void MasterProcessor::setMeters(bool on) {
  if (on == meters_) return;
  meters_ = on;
  qh_ = 0; qn_ = 0; inPk_ = 0; outPk_ = 0; tpMax_ = 0; compGr_ = 0; nq_ = 0; lim_->grMin = 1; comp_->detMax = -200;   // (an edge either way: nothing of the other state stays to be read)
  if (on) { inLu_->reset(); outLu_->reset(); }   // lead's read (M2 Q1): the loudness window starts empty at `on` (it was not run while off: no 3 s of an older part of the song). Only the meters and the silence shortcut's quiet() read it; the audio does not
}

bool MasterProcessor::process(float* L, float* R, int frames) {
  if (dead_) { std::memset(L, 0, sizeof(float) * (size_t)std::max(frames, 0)); std::memset(R, 0, sizeof(float) * (size_t)std::max(frames, 0)); return false; }
  for (int o = 0; o < frames; o += kQuantum) quantum(L + o, R + o, std::min(kQuantum, frames - o));
  return true;
}

bool MasterProcessor::quantum(float* L, float* R, int n) {
  using clock = std::chrono::steady_clock;
  const auto t0 = clock::now();
  if (flo_ > 0) {   // SLEEP: a block that is nothing but the anti-denormal dither is silence (see setSilenceFloor); a NaN fails the test and goes the normal way
    bool low = true; for (int i = 0; i < n; i++) if (!(std::fabs((double)L[i]) <= flo_ && std::fabs((double)R[i]) <= flo_)) { low = false; break; }
    if (low) { std::memset(L, 0, sizeof(float) * (size_t)n); std::memset(R, 0, sizeof(float) * (size_t)n); }
  }
  bool sil = false;
  if (zr_ >= lim_->L + 8 && !on_sup_ && (!on_lim_ || lim_->env > 1 - 1e-9) && (!on_comp_ || comp_->quiet()) && (!meters_ || (inLu_->quiet() && outLu_->quiet()))) {
    sil = true; for (int i = 0; i < n; i++) if (L[i] != 0 || R[i] != 0) { sil = false; break; }
  }
  double ip = 0, op = 0;
  if (sil) {
    sk_++; std::memset(L, 0, sizeof(float) * (size_t)n); std::memset(R, 0, sizeof(float) * (size_t)n); zr_ += n;
    if (on_comp_) comp_->load *= js_pow(1 - 0.00002, n);
    if (meters_) { inLu_->skip(n); outLu_->skip(n); }
  } else {
    for (int i = 0; i < n; i++) {
      double x = L[i], y = R[i];
      if (!(x > -64 && x < 64)) { L[i] = 0; x = 0; }
      if (!(y > -64 && y < 64)) { R[i] = 0; y = 0; }
      const double v = std::max(std::fabs(x), std::fabs(y)); if (v > ip) ip = v;
    }
    if (meters_) inLu_->process(L, R, n);
    if (on_sup_) sup_->process(L, R, n);
    if (on_comp_) comp_->process(L, R, n);
    if (on_lim_) lim_->process(L, R, n);
    for (int i = 0; i < n; i++) { const double v = std::max(std::fabs((double)L[i]), std::fabs((double)R[i])); if (v > op) op = v; }
    zr_ = ip == 0 ? zr_ + n : 0;
  }
  ms_ += std::chrono::duration<double, std::milli>(clock::now() - t0).count(); fr_ += n;
  if (fr_ >= sr_ / 2) { load_ = ms_ / (fr_ / sr_ * 1000); ms_ = 0; fr_ = 0; }
  if (meters_) {
    if (!sil) outLu_->process(L, R, n);
    inPk_ = std::max(inPk_, ip); outPk_ = std::max(outPk_, op); tpMax_ = std::max(tpMax_, op);
    compGr_ = std::min(compGr_, on_comp_ ? comp_->gr : 0.0);
    nq_ += n / 128.0;
    if (nq_ >= js_round(sr_ / 128 / 20)) {
      nq_ = 0;
      MasterMeter m; m.inPk = inPk_; m.outPk = outPk_; m.tp = tpMax_; m.inLu = inLu_->shortTerm(); m.outLu = outLu_->shortTerm(); m.load = load_;
      m.comp = compGr_; m.compIn = on_comp_ ? comp_->detMax : -200; m.lim = on_lim_ ? linToDb(lim_->grMin) : 0;
      m.hasSup = on_sup_; if (on_sup_) sup_->bands(kSupBands, m.sup);
      if (qn_ == kMeterQueue) { qh_ = (qh_ + 1) % kMeterQueue; qn_--; mdrop_++; }
      q_[(qh_ + qn_) % kMeterQueue] = m; qn_++;
      inPk_ = 0; outPk_ = 0; compGr_ = 0; lim_->grMin = 1; comp_->detMax = -200;
    }
  }
  return true;
}

}  // namespace thunder
