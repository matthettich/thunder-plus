// F4d: DelayRing's zero-over-zero skip (mix/delay.cpp) against a plain ring that writes every sample: every read, whole and fractional, constant and per-sample, must be bit-identical
// through long zero runs, wraps of the ring, a -0.0f (not a zero: its bits are kept) and a ring that goes quiet again.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "mix/delay.h"
using namespace thunder;
namespace {
struct Ref {   // the history as a plain vector
  std::vector<float> l, r; int cap;
  float at(const std::vector<float>& v, int64_t a) const { return a < 0 ? 0.f : v[(size_t)a]; }
  void read(double D, float* oL, float* oR, int N, bool var, const double* Dv) const {
    const int64_t a0 = (int64_t)l.size() - N;
    for (int i = 0; i < N; i++) {
      double d = var ? Dv[i] : D; if (!(d > 0)) d = 0; if (d > cap) d = cap;
      double fl = std::floor(d), f = d - fl; if (f < 1e-9) f = 0; else if (f > 1 - 1e-9) { fl += 1; f = 0; }
      const int64_t a = a0 + i - (int64_t)fl, b = a - 1;
      if (f == 0) { oL[i] = at(l, a); oR[i] = at(r, a); continue; }
      oL[i] = (float)((double)at(l, a) * (1 - f) + (double)at(l, b) * f); oR[i] = (float)((double)at(r, a) * (1 - f) + (double)at(r, b) * f);
    }
  }
};
uint32_t rng = 12345; uint32_t rnd() { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
bool same(const float* a, const float* b, int n) { return std::memcmp(a, b, sizeof(float) * (size_t)n) == 0; }
}
int main() {
  int fails = 0;
  for (int stereo = 1; stereo >= 0; stereo--) {
    const int cap = 300, mb = 128; DelayRing ring; ring.init(cap, mb, stereo ? 2 : 1);
    Ref ref; ref.cap = cap;
    std::vector<float> L(mb), R(mb), oL(mb), oR(mb), xL(mb), xR(mb); std::vector<double> dv(mb);
    int mode = 0, left = 0;
    for (int blk = 0; blk < 6000 && fails < 5; blk++) {
      if (left-- <= 0) { mode = (int)(rnd() % 5); left = (int)(rnd() % 12); }   // 0, 1: zeros (long runs past the ring's size happen); 2: noise; 3: zeros with one -0.0f; 4: zeros with one sample
      const int N = 1 + (int)(rnd() % mb);
      for (int i = 0; i < N; i++) { L[i] = mode == 2 ? (float)((int)(rnd() % 2001) - 1000) / 1000.f : 0.f; R[i] = mode == 2 ? (float)((int)(rnd() % 2001) - 1000) / 1000.f : 0.f; }
      if (mode == 3) (rnd() & 1 ? L : R)[rnd() % N] = -0.0f;
      if (mode == 4) (rnd() & 1 ? L : R)[rnd() % N] = 1e-30f;
      if (!stereo) for (int i = 0; i < N; i++) R[i] = 0.f;
      ring.push(L.data(), stereo ? R.data() : nullptr, N);
      ref.l.insert(ref.l.end(), L.begin(), L.begin() + N); ref.r.insert(ref.r.end(), R.begin(), R.begin() + N);
      const double D = (double)(rnd() % (cap * 4 + 1)) / 4.0;
      std::fill(oR.begin(), oR.end(), 0.f); std::fill(xR.begin(), xR.end(), 0.f);
      ring.read(D, oL.data(), stereo ? oR.data() : nullptr, N); ref.read(D, xL.data(), xR.data(), N, false, nullptr);
      if (!same(oL.data(), xL.data(), N) || (stereo && !same(oR.data(), xR.data(), N))) { std::printf("FAIL read: stereo %d block %d D %.2f\n", stereo, blk, D); fails++; }
      for (int i = 0; i < N; i++) dv[i] = (double)(rnd() % (cap * 8 + 1)) / 8.0;
      ring.readVar(dv.data(), oL.data(), stereo ? oR.data() : nullptr, N); ref.read(0, xL.data(), xR.data(), N, true, dv.data());
      if (!same(oL.data(), xL.data(), N) || (stereo && !same(oR.data(), xR.data(), N))) { std::printf("FAIL readVar: stereo %d block %d\n", stereo, blk); fails++; }
    }
  }
  std::printf(fails ? "delay_zero: FAILED\n" : "delay_zero: ok\n");
  return fails ? 1 : 0;
}
