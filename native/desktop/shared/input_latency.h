// REC (c): the input latency in frames from an OS capture timestamp (Android: AAudioStream_getTimestamp). PURE and header-only: tests/test_input_latency.cpp drives it on Linux. CONTROL SIDE ONLY:
// InputCapture's drain thread calls it about once a second; nothing here runs on the capture callback.
// The model is the one onCapture() already keeps: the stream's frame 0 is at `startNs` in HOST time, stamped as if each frame were delivered the moment it was captured plus the pipeline's delay (the callback's own
// buffering is taken out by the lower envelope, so it is not part of the latency here, as the take's hostNs0 rule wants: hostNs0 = start + frame / rate - latency = the time the frame entered the ADC).
// The OS says: device frame `framePos` entered the ADC at `timeNs` (same clock as host_clock.h: CLOCK_MONOTONIC). The same device frame reaches us at startNs + framePos / deviceRate. The latency is the difference,
// converted to the frames the page counts (the stream's rate, which may differ from the device's when the stream converts): no sample needs to be tied to a particular callback, so the capture thread records nothing new.
#ifndef TPD_INPUT_LATENCY_H
#define TPD_INPUT_LATENCY_H

#include <algorithm>
#include <cstdint>

namespace tpd {

// Frames of input latency, or -1 when the figures cannot be trusted (no timestamp yet, a timestamp from the future, a stream younger than 100 ms, a result outside 0 .. 1 s). `nowNs`: host time of the call.
inline int inputLatencyFrames(int64_t startNs, int64_t nowNs, int64_t framePos, int64_t timeNs, double deviceRate, double streamRate) {
  if (startNs <= 0 || deviceRate <= 0 || streamRate <= 0 || framePos <= 0 || timeNs <= 0) return -1;
  if (timeNs > nowNs + 1000000LL) return -1;                 // a timestamp from the future: not this clock
  if (nowNs - timeNs > 5000000000LL) return -1;              // older than 5 s: the OS stopped updating it
  if ((double)framePos < deviceRate * 0.1) return -1;        // AAudio's first timestamps of a stream are rough
  const double ns = (double)startNs + (double)framePos * 1e9 / deviceRate - (double)timeNs;
  if (ns < 0.0 || ns > 1e9) return -1;
  return (int)(ns * streamRate / 1e9 + 0.5);
}

// A stable value from the last few polls: the median of up to 5 (a single odd timestamp never moves it; it follows a real change within 3 polls). Control side, no allocation.
class LatencySmoother {
 public:
  void push(int v) { if (v < 0) return; v_[n_ % 5] = v; n_++; }
  void reset() { n_ = 0; }
  int count() const { return (int)std::min<unsigned>(n_, 5u); }
  int value() const {   // -1 until the first good figure
    const int k = count(); if (k == 0) return -1;
    int a[5]; for (int i = 0; i < k; i++) a[i] = v_[i];
    std::sort(a, a + k);
    return a[k / 2];
  }
 private:
  int v_[5] = {0, 0, 0, 0, 0}; unsigned n_ = 0;
};

}  // namespace tpd
#endif
