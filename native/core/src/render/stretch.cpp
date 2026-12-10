// See stretch.h. Every function below is the JS of index.html (beta) with the same statements in the same order; the JS line is quoted above each block.
// CONTROL thread only (it is O(output length)); nothing here allocates.
#include "render/stretch.h"

#include <algorithm>
#include <cmath>

#include "rt/jsmath.h"
#include "seq/seq.h"

namespace thunder {

namespace {
// const GRAIN_BEATS = [1 / 64, 1 / 32, 1 / 16, 1 / 8, 1 / 4]
constexpr double kGrainBeats[5] = {1.0 / 64, 1.0 / 32, 1.0 / 16, 1.0 / 8, 1.0 / 4};
constexpr double kPI = 3.141592653589793;   // Math.PI

// const OS_RAMP_FN = [u => u, u => 1 - u, u => u < 0.5 ? 2 * u : 2 - 2 * u, u => u * u * (3 - 2 * u)]   (OS_RAMP_FN[rp | 0] || OS_RAMP_FN[0])
double osRamp(int rp, double u) {
  switch (rp) {
    case 1: return 1 - u;
    case 2: return u < 0.5 ? 2 * u : 2 - 2 * u;
    case 3: return u * u * (3 - 2 * u);
    default: return u;
  }
}

// o[n] += v: a Float32Array element read (float32 -> double), added in double, stored rounded to float32
inline void addF(float* o, int64_t n, double v) { o[n] = (float)((double)o[n] + v); }

// OLDSCHOOL's sizes, shared by oldschoolData and stretch_scratch:
//   const L = Math.min(d.length, Math.round(loop * sr)), T = Math.max(64, Math.round(st.beats * 60 / st.bpm * sr)), ...
//   const r = Math.pow(2, (st.pt || 0) / 12), g = Math.min(T, Math.max(8, Math.round(st.gs * sr))), xf = Math.round(Math.min(50, Math.max(0, st.x || 0)) / 100 * g)
double osG(const StKey& st, double sr, int64_t T) { return std::min((double)T, std::max(8.0, js_round(st.gs * sr))); }
}  // namespace

StKey st_key_of(const SeqEvent& e) {
  StKey k; k.mode = e.stMode; k.grain = e.stGrain; k.bpm = e.stBpm; k.beats = e.stBeats; k.sx = e.stSx;
  if (k.sx == 1) { k.gs = e.stGs; k.rp = e.stRp; k.x = e.stX; k.pt = e.stPt; }
  return k;
}

int64_t stretch_frames(const StKey& st, double sr, int64_t maxFrames) {
  // outN = Math.max(64, Math.round(st.beats * 60 / st.bpm * sr))   (stretchData; oldschoolData's T is the same expression)
  if (!(st.bpm > 0) || !(st.beats > 0) || !(sr > 0) || !std::isfinite(st.bpm) || !std::isfinite(st.beats) || !std::isfinite(sr)) return 0;
  const double n = std::max(64.0, js_round(st.beats * 60 / st.bpm * sr));
  if (!(n <= (double)maxFrames)) return 0;
  return (int64_t)n;
}

int64_t stretch_scratch(const StKey& st, double sr, int64_t outN) {
  if (st.sx != 1 || outN <= 0) return 0;
  if (!(st.gs > 0) || !std::isfinite(st.gs)) return 0;
  const double g = osG(st, sr, outN);
  return (int64_t)std::ceil((double)outN / g);   // n = Math.ceil(T / g)
}

bool stretch_render(const float* d, int dLen, double sr, double loop, const StKey& st, float* o, int64_t outN, int32_t* scratch) {
  if (!d || dLen < 1 || !o || outN < 64 || !(sr > 0) || !std::isfinite(sr) || !(loop > 0) || !std::isfinite(loop)) return false;

  if (st.sx == 1) {
    // ---- function oldschoolData(d, sr, loop, st) ----
    //   const L = Math.min(d.length, Math.round(loop * sr)), T = Math.max(64, Math.round(st.beats * 60 / st.bpm * sr)), o = new Float32Array(T);
    const int64_t L = (int64_t)std::min((double)dLen, js_round(loop * sr)), T = outN;
    //   const r = Math.pow(2, (st.pt || 0) / 12), g = Math.min(T, Math.max(8, Math.round(st.gs * sr))), xf = Math.round(Math.min(50, Math.max(0, st.x || 0)) / 100 * g), P = osStarts(L, T, g, r, st.rp);
    const double r = js_pow(2, (double)st.pt / 12);
    if (!(st.gs > 0) || !std::isfinite(st.gs) || !scratch) return false;
    const int64_t g = (int64_t)osG(st, sr, T);
    const int64_t xf = (int64_t)js_round(std::min(50.0, std::max(0.0, (double)st.x)) / 100 * (double)g);
    int32_t* P = scratch;
    {
      // ---- function osStarts(L, T, g, r, rp) ----
      //   const f = OS_RAMP_FN[rp | 0] || OS_RAMP_FN[0], n = Math.ceil(T / g), P = new Int32Array(n);
      //   for (let k = 0; k < n; k++){ const len = Math.min(g, T - k * g), top = Math.max(0, L - 1 - Math.floor((len - 1) * r)), u = n > 1 ? k / (n - 1) : 0;
      //     P[k] = Math.min(top, Math.max(0, Math.round(top * f(u)))); }
      const int64_t n = (int64_t)std::ceil((double)T / (double)g);
      for (int64_t k = 0; k < n; k++) {
        const double len = (double)std::min(g, T - k * g), top = std::max(0.0, (double)(L - 1) - std::floor((len - 1) * r)), u = n > 1 ? (double)k / (double)(n - 1) : 0;
        P[k] = (int32_t)std::min(top, std::max(0.0, js_round(top * osRamp(st.rp, u))));   // (the Int32Array store: an integer within 0 .. L - 1)
      }
    }
    //   for (let k = 0, s0 = 0; s0 < T; k++, s0 += g){
    //     const p = P[k], last = s0 + g >= T;
    //     for (let i = k ? -xf : 0; i < g + xf; i++){
    //       const n = s0 + i; if (n >= T) break; if (n < 0) continue;
    //       const w = !xf || (i >= xf && i < g - xf) ? 1 : i < xf ? (k ? (i + xf) / (2 * xf) : 1) : last ? 1 : (g + xf - i) / (2 * xf);
    //       let v;
    //       if (r === 1){ let j = p + i; if (xf) j = j < 0 ? 0 : j >= L ? L - 1 : j; v = j >= 0 && j < L ? d[j] : 0; }
    //       else { let pos = p + i * r; if (xf) pos = pos < 0 ? 0 : pos > L - 1 ? L - 1 : pos; const j = Math.floor(pos), f = pos - j, a = j >= 0 && j < L ? d[j] : 0, b = j + 1 >= 0 && j + 1 < L ? d[j + 1] : 0; v = a + (b - a) * f; }
    //       o[n] += v * w;
    for (int64_t k = 0, s0 = 0; s0 < T; k++, s0 += g) {
      const int64_t p = P[k]; const bool last = s0 + g >= T;
      for (int64_t i = k ? -xf : 0; i < g + xf; i++) {
        const int64_t n = s0 + i; if (n >= T) break; if (n < 0) continue;
        const double w = !xf || (i >= xf && i < g - xf) ? 1 : i < xf ? (k ? (double)(i + xf) / (double)(2 * xf) : 1) : last ? 1 : (double)(g + xf - i) / (double)(2 * xf);
        double v;
        if (r == 1) { int64_t j = p + i; if (xf) j = j < 0 ? 0 : j >= L ? L - 1 : j; v = j >= 0 && j < L ? (double)d[j] : 0; }
        else {
          double pos = (double)p + (double)i * r; if (xf) pos = pos < 0 ? 0 : pos > (double)(L - 1) ? (double)(L - 1) : pos;
          const double jd = std::floor(pos), f = pos - jd; const int64_t j = (int64_t)jd;
          const double a = j >= 0 && j < L ? (double)d[j] : 0, b = j + 1 >= 0 && j + 1 < L ? (double)d[j + 1] : 0;
          v = a + (b - a) * f;
        }
        addF(o, n, v * w);
      }
    }
    return true;
  }

  // ---- function stretchData(d, sr, loop, st) (the classic modes) ----
  //   const inN = Math.min(d.length, Math.round(loop * sr)), outN = Math.max(64, Math.round(st.beats * 60 / st.bpm * sr)), o = new Float32Array(outN);
  //   const W = Math.max(64, Math.round(GRAIN_BEATS[st.grain | 0] * 60 / st.bpm * sr)), k = inN / outN;
  if (st.grain > 4) return false;   // (GRAIN_BEATS[5..] is undefined: W would be NaN and the JS would never finish; the loaders keep grain in 0..4)
  const int64_t inN = (int64_t)std::min((double)dLen, js_round(loop * sr));
  const int64_t W = (int64_t)std::max(64.0, js_round(kGrainBeats[st.grain] * 60 / st.bpm * sr));
  const double k = (double)inN / (double)outN;
  if (st.mode == 3) {
    //   LOOP: back-to-back grains, each a hard loop of W samples, with 1.5 ms crossfades
    //   const xf = Math.min(Math.round(sr * 0.0015), W >> 2);
    //   for (let s0 = 0; s0 < outN; s0 += W){
    //     const src = Math.min(inN - 1, Math.round(s0 * k));
    //     for (let i = -xf; i < W + xf; i++){ const n = s0 + i; if (n < 0 || n >= outN) continue;
    //       const g = i < xf ? (i + xf) / (2 * xf) : i >= W - xf ? (W + xf - i) / (2 * xf) : 1;
    //       const j = src + ((i % W) + W) % W; o[n] += (j < inN ? d[j] : 0) * Math.min(1, Math.max(0, g)); }
    const int64_t xf = (int64_t)std::min(js_round(sr * 0.0015), (double)(W >> 2));
    for (int64_t s0 = 0; s0 < outN; s0 += W) {
      const int64_t src = (int64_t)std::min((double)(inN - 1), js_round((double)s0 * k));
      for (int64_t i = -xf; i < W + xf; i++) {
        const int64_t n = s0 + i; if (n < 0 || n >= outN) continue;
        const double g = i < xf ? (double)(i + xf) / (double)(2 * xf) : i >= W - xf ? (double)(W + xf - i) / (double)(2 * xf) : 1;
        const int64_t j = src + ((i % W) + W) % W;
        addF(o, n, (j < inN ? (double)d[j] : 0) * std::min(1.0, std::max(0.0, g)));
      }
    }
  } else {
    //   STRETCH: Hann grains at 50% overlap (they sum to one)
    //   const hop = W >> 1;
    //   for (let s0 = -hop; s0 < outN; s0 += hop){
    //     const src = Math.round(Math.max(0, s0) * k);
    //     for (let i = 0; i < W; i++){ const n = s0 + i; if (n < 0 || n >= outN) continue; const j = src + i;
    //       if (j < inN) o[n] += d[j] * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / W)); }
    const int64_t hop = W >> 1;
    for (int64_t s0 = -hop; s0 < outN; s0 += hop) {
      const int64_t src = (int64_t)js_round((double)std::max<int64_t>(0, s0) * k);
      for (int64_t i = 0; i < W; i++) {
        const int64_t n = s0 + i; if (n < 0 || n >= outN) continue; const int64_t j = src + i;
        if (j < inN) addF(o, n, (double)d[j] * (0.5 - 0.5 * js_cos(2 * kPI * (double)i / (double)W)));
      }
    }
  }
  return true;
}

}  // namespace thunder
