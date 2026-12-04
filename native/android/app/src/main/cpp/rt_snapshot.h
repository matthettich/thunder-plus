// Review package 3 (P2-1): the live host's nativeRtSnapshot text and the output latency it reports. No Android, no lock: a host test (test_android_rt_snapshot.cpp) runs it.
// The latency is the output buffer size nativeStatus (the poller, under g_dev + rerouteLock) last read: it stores the frames here, the snapshot call only reads. Never touched by the audio callback.
#ifndef TPA_RT_SNAPSHOT_H
#define TPA_RT_SNAPSHOT_H
#include <atomic>
#include <cstdint>
#include <cstdio>

#include "thunder/rtlog.h"

namespace tpa {
class OutLatency {
 public:
  void set(int frames, int sampleRate) { sr_.store(sampleRate, std::memory_order_relaxed); frames_.store(frames, std::memory_order_relaxed); }   // nativeStatus: the buffer size it just read
  void clear() { frames_.store(0, std::memory_order_relaxed); }   // engine off / torn down / a new start: "not measured" is 0
  double ms() const { const int f = frames_.load(std::memory_order_relaxed), sr = sr_.load(std::memory_order_relaxed); return f > 0 && sr > 0 ? f * 1000.0 / sr : 0.0; }
 private:
  std::atomic<int> frames_{0}, sr_{0};
};

// 3 Dec: the output latency from AAudio's timestamp, replacing the buffer-size guess. AAudioStream_getTimestamp gives (pos, ns): frame `pos` was presented (reached the DAC) at CLOCK_MONOTONIC time ns.
// `written` = AAudioStream_getFramesWritten: the next frame the callback will fill. That frame is presented at ns + (written - pos)/sr, so a frame written at `nowNs` sounds (that - nowNs) later: the HAL and DAC
// delay on top of the buffer. Smoothed (a quarter of the way per poll, the first sample taken whole), never below the buffer size, capped at 2 s; a failed read (no timestamp yet) gives the buffer size.
// No allocation, no lock, no Android header: the poller (nativeStatus, not the audio thread) calls it.
class OutLatEstimator {
 public:
  void reset() { have_ = false; est_ = 0.0; raw_ = -1.0; }
  double raw() const { return raw_; }   // the last unsmoothed figure in frames (-1: no usable timestamp yet)
  // bufFrames: the stream's buffer size (the floor and the fallback). tsOk: getTimestamp returned 0. Returns the latency in frames.
  int update(bool tsOk, int64_t pos, int64_t ns, int64_t written, int64_t nowNs, int sr, int bufFrames) {
    const int floorF = bufFrames > 0 ? bufFrames : 0;
    if (!tsOk || sr <= 0 || ns <= 0 || nowNs <= 0 || ns > nowNs + 200000000LL || nowNs - ns > 2000000000LL) return have_ ? clampF(est_, floorF, sr) : floorF;   // no timestamp, or a stale / future one: keep what we had
    const double ahead = (double)(written - pos) / sr - (double)(nowNs - ns) * 1e-9;   // seconds from now until the next-written frame sounds
    const double fr = ahead * sr; raw_ = fr;
    if (!have_ || fr < 0 || fr > 2.0 * sr) { if (fr >= 0 && fr <= 2.0 * sr) { est_ = fr; have_ = true; } return have_ ? clampF(est_, floorF, sr) : floorF; }
    est_ += 0.25 * (fr - est_);
    return clampF(est_, floorF, sr);
  }
 private:
  static int clampF(double v, int floorF, int sr) { const int hi = 2 * (sr > 0 ? sr : 48000); int x = (int)(v + 0.5); if (x < floorF) x = floorF; if (x > hi) x = hi; return x; }
  bool have_ = false; double est_ = 0.0, raw_ = -1.0;
};

// The N0 field set (jni.cpp nativeRtSnapshot), with the output latency in ms (%.2f, as N0). Returns snprintf's result.
inline int formatRtSnapshot(char* out, size_t cap, int sr, const rtlog_snapshot& sn, double outLatMs) {
  return std::snprintf(out, cap,
    "{\"pending\":0,\"sr\":%d,\"frames\":%lld,\"calls\":%lld,\"late\":%lld,\"under\":%lld,\"audioS\":%.6f,\"wallS\":%.6f,\"ratioPpm\":%.2f,\"maxGapMs\":%.3f,\"maxWorkMs\":%.3f,\"pass\":%d,\"outLatMs\":%.2f}",
    sr, (long long)sn.frames, (long long)sn.calls, (long long)sn.late, (long long)sn.underruns, sn.audio_s, sn.wall_s, sn.ratio_ppm, sn.max_gap_ms, sn.max_work_ms, sn.pass, outLatMs);
}
}  // namespace tpa
#endif
