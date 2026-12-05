// The load figures the page's CPU meter shows (5 Dec 2026): ONE update for the desktop callback, the Android callback and the Android renderer, so the three agree.
//   peak: the old figure. Work over period of one block; a slower block jumps it up at once, then it decays (0.95 / 0.05 per block). One slow block can read over 100 %.
//   avg:  an exponential average with a time constant of kLoadTauSec (about 1 s), whatever the block size: alpha = period / tau. A short spike moves it a little; only sustained load moves it far.
// Audio thread: relaxed atomics and arithmetic only (no allocation, lock, log or system call). Single writer per pair.
#pragma once
#include <atomic>

namespace tpa {

constexpr double kLoadTauSec = 1.0;

inline void loadMeterUpdate(std::atomic<double>& peak, std::atomic<double>& avg, double now, double periodSec) {
  const double p = peak.load(std::memory_order_relaxed);
  peak.store(now > p ? now : p * 0.95 + now * 0.05, std::memory_order_relaxed);
  double a = periodSec / kLoadTauSec; if (a > 1.0) a = 1.0; if (!(a > 0.0)) a = 0.0;
  const double v = avg.load(std::memory_order_relaxed);
  avg.store(v + (now - v) * a, std::memory_order_relaxed);
}

}  // namespace tpa
