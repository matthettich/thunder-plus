// 30 Nov (signed build 1010, the Fold: "a small click switching apps" on ELECTRO, 5 short reads): a short read of the render-ahead ring is CONCEALED instead of cut.
// The callback fills what the ring did not have with zeros; a hard step from the last real sample to zero is the click. This fades the real audio out over `len` frames
// (2.5 ms) before the gap and back in over `len` frames when the ring has audio again:
//   - a gap seen in THIS callback (n real frames, then zeros): the gain falls at 1/len per frame so that it reaches 0 at the last real frame where there is room; where there
//     is not (fewer than `len` real frames left, or none: the previous callback was the last full one), the LAST OUTPUT SAMPLE is held and ramped to zero over the rest of
//     the fade (the tail), so no frame-to-frame step is larger than the signal's own plus |x| / len;
//   - after the gap: the ring's audio comes back at gain 0 and rises at 1/len per frame (a tail still running is added to it).
// A full read with the fade idle (gain 1, no tail) does not touch a sample: bit-identical to the old path. The counters (short reads / frames) are the caller's and unchanged.
// AUDIO thread only (the callback's own state, like the duck): no allocation, no lock, no syscall. No Android: test_android_render_ahead.cpp runs it.
#ifndef TPA_SHORT_READ_FADE_H
#define TPA_SHORT_READ_FADE_H

#include <cmath>

namespace tpa {

class ShortReadFade {
 public:
  // CONTROL (before the stream runs): the fade's length in ms at the stream's rate (at least 8 frames).
  void init(double sampleRate, double ms = 2.5) {
    long n = std::lround(sampleRate * ms * 1e-3); if (n < 8) n = 8;
    len_ = (int)n; step_ = 1.f / (float)len_;
    reset();
  }
  void reset() { ga_ = 1.f; tl_ = tr_ = dl_ = dr_ = 0.f; tn_ = 0; lastL_ = lastR_ = 0.f; }
  int length() const { return len_; }
  bool idle() const { return ga_ >= 1.f && tn_ == 0; }

  // AUDIO. `out` interleaved stereo, `frames` frames, the first `n` from the ring, the rest already zeroed by the caller.
  void apply(float* out, int frames, int n) {
    if (frames <= 0) return;
    if (n >= frames && idle()) { lastL_ = out[2 * (frames - 1)]; lastR_ = out[2 * (frames - 1) + 1]; return; }   // the common case: untouched
    const bool gap = n < frames;
    for (int i = 0; i < frames; i++) {
      float* const o = out + 2 * i;
      if (i < n) {
        float g = ga_ + step_; if (g > 1.f) g = 1.f;   // rising (after a gap) or holding at 1
        if (gap) {   // the ring runs dry at frame n: be at 0 by frame n - 1 where the slew allows it
          const float cap = (float)(n - 1 - i) * step_;
          if (g > cap) g = cap;
          const float lo = ga_ - step_; if (g < lo) g = lo;
          if (g < 0.f) g = 0.f;
        }
        ga_ = g;
        if (g != 1.f) { o[0] *= g; o[1] *= g; }
      } else if (i == n && ga_ > 0.f) {
        // the first missing frame with the gain not yet at 0: hand the rest of the fade to the tail, from the last output sample (a tail already running is in it), over
        // as many frames as the gain still needed (or the old tail still had, if longer)
        int L = (int)std::ceil(ga_ * (float)len_); if (L < tn_) L = tn_; if (L < 1) L = 1;
        tl_ = lastL_; tr_ = lastR_; dl_ = tl_ / (float)L; dr_ = tr_ / (float)L; tn_ = L; ga_ = 0.f;
      }
      if (tn_ > 0) {
        if (--tn_ == 0) { tl_ = tr_ = 0.f; } else { tl_ -= dl_; tr_ -= dr_; }
        o[0] += tl_; o[1] += tr_;
      }
      lastL_ = o[0]; lastR_ = o[1];
    }
  }

 private:
  int len_ = 120;
  float step_ = 1.f / 120.f;
  float ga_ = 1.f;             // the gain on the ring's audio
  float tl_ = 0.f, tr_ = 0.f;  // the tail: the held last sample, ramping to 0
  float dl_ = 0.f, dr_ = 0.f;  // its decrement per frame
  int tn_ = 0;                 // tail frames left
  float lastL_ = 0.f, lastR_ = 0.f;   // the last sample this produced (before the duck)
};

}  // namespace tpa
#endif
