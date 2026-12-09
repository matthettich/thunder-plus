// One guarded thread entry for the shell's worker threads (NAT-005/006/015/016/018/033). A C++ exception that leaves a std::thread's entry function calls std::terminate and takes the whole process
// down (the desktop app, or the Android app mid-song). guardedRun() wraps a thread body: it catches std::exception and anything else, logs where and what, and records the FIRST failure in a ThreadFault the
// owning object can read (failed() / where() / what() / count()), instead of dying or going silent. The owner decides the policy (end the thread, or retry the next pass) and stays able to join it.
//
// Header only, plain C++17, no JNI: the desktop shell compiles the same Android files in place (this folder is on its include path). Nothing here allocates or locks on the success path (a try block is
// free until something throws), so it is safe to wrap an audio-adjacent loop such as the renderer; the failure path only formats into fixed buffers.
#ifndef TPA_THREAD_GUARD_H
#define TPA_THREAD_GUARD_H

#include <atomic>
#include <cstdio>
#include <exception>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace tpa {

// The first failure of the threads that share it. record() is callable from any thread; the text is written once (first failure wins) and published with a release store, so a reader that sees failed()
// sees the whole text. count() counts every failure, including later ones that did not change the text. clear() is for the owner, while none of its threads runs (a restart).
class ThreadFault {
 public:
  bool failed() const { return st_.load(std::memory_order_acquire) == 2; }
  int count() const { return n_.load(std::memory_order_relaxed); }
  const char* where() const { return failed() ? where_ : ""; }
  const char* what() const { return failed() ? what_ : ""; }
  void record(const char* where, const char* what) noexcept {
    n_.fetch_add(1, std::memory_order_relaxed);
    int e = 0;
    if (!st_.compare_exchange_strong(e, 1, std::memory_order_acq_rel)) return;
    std::snprintf(where_, sizeof where_, "%s", where ? where : "");
    std::snprintf(what_, sizeof what_, "%s", what ? what : "");
    st_.store(2, std::memory_order_release);
  }
  void clear() noexcept { st_.store(0, std::memory_order_release); n_.store(0, std::memory_order_relaxed); }

 private:
  std::atomic<int> st_{0};   // 0 none, 1 being written, 2 set
  std::atomic<int> n_{0};
  char where_[48] = {0};
  char what_[160] = {0};
};

inline void threadGuardLog(const char* where, const char* what) noexcept {
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_ERROR, "ThunderPlus", "thread '%s' failed: %s", where, what);
#else
  std::fprintf(stderr, "thunder: thread '%s' failed: %s\n", where, what);
#endif
}

// Runs `body` (a callable taking no arguments). Returns true when it returned normally, false when it threw (logged, and recorded in `fault` when given). Never throws.
template <class F>
inline bool guardedRun(const char* where, ThreadFault* fault, F&& body) noexcept {
  const char* msg;
  try { body(); return true; }
  catch (const std::exception& e) { msg = e.what(); if (!msg) msg = "std::exception"; threadGuardLog(where, msg); if (fault) fault->record(where, msg); }
  catch (...) { msg = "non-standard exception"; threadGuardLog(where, msg); if (fault) fault->record(where, msg); }
  return false;
}

}  // namespace tpa
#endif
