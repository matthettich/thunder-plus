// 2 Dec: which CPUs the render thread may use, as one pure function (live_jni.cpp applies it with sched_setaffinity; native/tests/test_android_render_ahead.cpp section 10 checks it). No Android.
// The Fold's report (2 Dec, ELECTRO, screen off): 28 % of the renderer's hidden samples ran on cpu0 / cpu1 (GUESS: the two little cores of a Snapdragon 8 Gen 3), where a quantum that costs ~54 % of real time on a
// middle core can cost over 100 %. The system's own mask was 0xff, so the renderer confines ITSELF: every allowed CPU except those of the LOWEST capacity class.
//   cap[i]   the capacity (cpu_capacity, else a max frequency: ONE unit for all CPUs) of CPU i, or < 0 when it could not be read; n CPUs (at most 64)
//   allowed  the thread's current allowed mask (bit i = CPU i)
// Returns the mask to ask for. It is `allowed` itself (no change) when: any capacity is unreadable, all CPUs are one class, the lowest class is not in `allowed`, or taking it out would leave nothing.
// The lowest class is judged over ALL CPUs, not over `allowed`: a mask already restricted to middle and prime cores must not lose its middle ones.
#ifndef TPA_CORE_MASK_H
#define TPA_CORE_MASK_H
#include <cstdint>
namespace tpa {
inline uint64_t coresToUse(const int64_t* cap, int n, uint64_t allowed) {
  if (!cap || n <= 0 || n > 64) return allowed;
  int64_t lo = -1, hi = -1;
  for (int i = 0; i < n; i++) { if (cap[i] < 0) return allowed; if (lo < 0 || cap[i] < lo) lo = cap[i]; if (cap[i] > hi) hi = cap[i]; }
  if (lo == hi) return allowed;
  uint64_t lowest = 0; for (int i = 0; i < n; i++) if (cap[i] == lo) lowest |= 1ull << i;
  const uint64_t r = allowed & ~lowest;
  return r ? r : allowed;
}
}  // namespace tpa
#endif
