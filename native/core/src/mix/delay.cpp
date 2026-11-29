// U10: see delay.h.
#include "mix/delay.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace thunder {

void DelayRing::init(int capSamples, int maxBlock, int channels) {
  cap_ = capSamples; R_ = capSamples + maxBlock + 4; n_ = 0; nch_ = channels == 1 ? 1 : 2; zrun_ = R_;   // (the buffer below is made of zeros)
  b_.reset(new float[(size_t)R_ * (size_t)nch_]()); }

// F4d (idle cost): a block of all-zero BITS into a ring that already holds nothing but zeros changes no sample: only the count moves. 33 tracks' rings (12 MB together) were written every
// quantum of a stopped or sparse song, most of them zeros over zeros. Bit-exact for every reader: a -0.0f is not a zero here (its bits are not), so it is stored as before.
static inline bool allZeroBits(const float* p, int N) { uint32_t acc = 0; for (int i = 0; i < N; i++) { uint32_t u; std::memcpy(&u, p + i, sizeof u); acc |= u; } return acc == 0; }

void DelayRing::push(const float* L, const float* R, int N) {
  const bool z = allZeroBits(L, N) && (nch_ == 1 || allZeroBits(R, N));
  if (z && zrun_ >= R_) { n_ += N; return; }
  zrun_ = z ? zrun_ + N : 0;   // (only whole zero blocks count: a block with any other bit starts the count again)
  float* bl = b_.get(); float* br = bl + R_; const int64_t i0 = n_ % R_;
  const int first = (int)std::min<int64_t>(N, R_ - i0);   // up to the ring's end, then from its start (N <= maxBlock < R_)
  std::memcpy(bl + i0, L, sizeof(float) * (size_t)first); if (N > first) std::memcpy(bl, L + first, sizeof(float) * (size_t)(N - first));
  if (nch_ == 2) { std::memcpy(br + i0, R, sizeof(float) * (size_t)first); if (N > first) std::memcpy(br, R + first, sizeof(float) * (size_t)(N - first)); }
  n_ += N;
}

void DelayRing::read(double D, float* oL, float* oR, int N) const {
  if (!(D > 0)) D = 0;
  if (D > cap_) D = cap_;
  double fl = std::floor(D); double f = D - fl;
  if (f < 1e-9) f = 0; else if (f > 1 - 1e-9) { fl += 1; f = 0; }
  const int64_t k = (int64_t)fl, a0 = n_ - N;
  if (f == 0) { for (int i = 0; i < N; i++) { const int64_t a = a0 + i - k; oL[i] = a < 0 ? 0.f : at(0, a); if (nch_ == 2) oR[i] = a < 0 ? 0.f : at(1, a); } return; }
  for (int i = 0; i < N; i++) {   // between x[a - k - 1] (weight f) and x[a - k]
    const int64_t a = a0 + i - k, b = a - 1;
    const double xl = a < 0 ? 0.0 : at(0, a), yl = b < 0 ? 0.0 : at(0, b);
    oL[i] = (float)(xl * (1 - f) + yl * f);
    if (nch_ == 2) { const double xr = a < 0 ? 0.0 : at(1, a), yr = b < 0 ? 0.0 : at(1, b); oR[i] = (float)(xr * (1 - f) + yr * f); } }
}

void DelayRing::readVar(const double* D, float* oL, float* oR, int N) const {
  const int64_t a0 = n_ - N;
  for (int i = 0; i < N; i++) {
    double d = D[i]; if (!(d > 0)) d = 0;
    if (d > cap_) d = cap_;
    double fl = std::floor(d), f = d - fl; if (f < 1e-9) f = 0; else if (f > 1 - 1e-9) { fl += 1; f = 0; }
    const int64_t a = a0 + i - (int64_t)fl, b = a - 1;
    if (f == 0) { oL[i] = a < 0 ? 0.f : at(0, a); if (nch_ == 2) oR[i] = a < 0 ? 0.f : at(1, a); continue; }
    const double xl = a < 0 ? 0.0 : at(0, a), yl = b < 0 ? 0.0 : at(0, b);
    oL[i] = (float)(xl * (1 - f) + yl * f);
    if (nch_ == 2) { const double xr = a < 0 ? 0.0 : at(1, a), yr = b < 0 ? 0.0 : at(1, b); oR[i] = (float)(xr * (1 - f) + yr * f); }
  }
}

bool DelayParam::set(double v, double now, bool glide, double ramp, bool idle, double capSec) {
  if (idle) v = 0; else if (!(v > 0)) v = 0;
  const double lim = capSec < kPdcMaxSec ? capSec : kPdcMaxSec;   // the JS's 0.99 s, or the ring's size when that is shorter
  if (v > lim) { v = lim; clamped++; }
  if (pv == v) return false;
  pv = v;
  if (!glide) { lane.reset(v); return true; }   // cancelScheduledValues(0); value = v
  lane.prune(now); lane.hold(now); lane.lin(v, now + ramp);      // cancel(at); setValueAtTime(value, at); linearRampToValueAtTime(v, at + ramp)
  return true;
}

}  // namespace thunder
