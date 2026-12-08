// NAT-040 family: a test seam for "std::thread could not be created". Every startup path that creates a worker thread calls tpa::threadFaultPoint() immediately before the std::thread
// constructor, inside its try block. Production: one relaxed atomic load that reads 0 (no allocation, no lock; never on an audio thread: only start paths call it). A test arms it with
// tpa::threadFaultArm(n): the n-th call from then on throws std::system_error (EAGAIN), exactly what a failed std::thread constructor throws; the counter then returns to 0 (disarmed).
#ifndef THUNDER_THREAD_FAULT_H
#define THUNDER_THREAD_FAULT_H

#include <atomic>
#include <cerrno>
#include <system_error>

namespace tpa {

inline std::atomic<int>& threadFaultCounter() { static std::atomic<int> c{0}; return c; }
inline void threadFaultArm(int n) { threadFaultCounter().store(n, std::memory_order_relaxed); }
inline bool threadFaultArmed() { return threadFaultCounter().load(std::memory_order_relaxed) > 0; }
inline void threadFaultPoint() {
  std::atomic<int>& c = threadFaultCounter();
  if (c.load(std::memory_order_relaxed) <= 0) return;
  if (c.fetch_sub(1, std::memory_order_relaxed) == 1) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again), "thread creation (test fault)");
}

}  // namespace tpa

#endif
