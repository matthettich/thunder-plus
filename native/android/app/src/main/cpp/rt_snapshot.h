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

// The N0 field set (jni.cpp nativeRtSnapshot), with the output latency in ms (%.2f, as N0). Returns snprintf's result.
inline int formatRtSnapshot(char* out, size_t cap, int sr, const rtlog_snapshot& sn, double outLatMs) {
  return std::snprintf(out, cap,
    "{\"pending\":0,\"sr\":%d,\"frames\":%lld,\"calls\":%lld,\"late\":%lld,\"under\":%lld,\"audioS\":%.6f,\"wallS\":%.6f,\"ratioPpm\":%.2f,\"maxGapMs\":%.3f,\"maxWorkMs\":%.3f,\"pass\":%d,\"outLatMs\":%.2f}",
    sr, (long long)sn.frames, (long long)sn.calls, (long long)sn.late, (long long)sn.underruns, sn.audio_s, sn.wall_s, sn.ratio_ppm, sn.max_gap_ms, sn.max_work_ms, sn.pass, outLatMs);
}
}  // namespace tpa
#endif
