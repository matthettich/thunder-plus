// F4d (docs/port/SCREENOFF-NOTES.md): an Android Dynamic Performance Framework (APerformanceHint, API 33+) session for the live
// audio callback's thread. WHY: on the desktop the engine has no fixed per-callback cost (tests/prof_live_callback: ELECTRO at
// 96-frame callbacks 17-19% load, at 4800 frames 18-23%, with real-time sleeps and cache eviction between calls), yet the Fold
// measured ~1.9 ms "fixed" per callback. A short burst of work every 2 ms on a big.LITTLE phone runs on a slow core at a low clock
// (the governor sees an almost idle thread); one 22 ms burst every 100 ms gets the clock raised. ADPF tells the governor the
// work's target (the callback period) and its actual time, every callback: Oboe does the same (AdpfWrapper).
//
// Threads:
//   init()         the control thread, before the stream starts (resolves the NDK functions; nothing else)
//   onCallback()   THE AUDIO THREAD, once per callback after the work: two relaxed / acquire loads, one store when the thread
//                  changed, one report call (APerformanceHint_reportActualWorkDuration: documented for the work's own thread,
//                  Oboe calls it from the callback). No allocation, no lock.
//   tick()         the poller (nativeStatus, under g_dev): creates the session for the thread the callback last reported (a binder
//                  call: never on the audio thread), updates its target when the callback size changed.
//   reset()        under g_dev AFTER the stream has stopped (teardown, reopen): closes every session it made.
// A session is never closed while a stream runs: a re-route (miniaudio's own, a new callback thread) makes a new one and the
// old waits in the list for reset(); at most kMax are made per stream, then no more (the line says so).
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

namespace tpa {

struct AdpfFns {   // the NDK's APerformanceHint_* (android/performance_hint.h), resolved with dlsym; a test passes fakes
  void* (*getManager)() = nullptr;
  void* (*create)(void* manager, const int32_t* tids, size_t n, int64_t targetNs) = nullptr;
  int (*update)(void* session, int64_t targetNs) = nullptr;
  int (*report)(void* session, int64_t actualNs) = nullptr;
  void (*close)(void* session) = nullptr;
  bool ok() const { return getManager && create && update && report && close; }
};

class Adpf {
 public:
  static constexpr int kMax = 4;
  void init(const AdpfFns& f) { f_ = f; mgr_ = f_.ok() ? f_.getManager() : nullptr; }
  bool available() const { return mgr_ != nullptr; }

  // AUDIO THREAD
  void onCallback(int32_t tid, int64_t workNs) {
    if (tid != tid_.load(std::memory_order_relaxed)) tid_.store(tid, std::memory_order_relaxed);
    const Sess* s = live_.load(std::memory_order_acquire);
    if (s && s->tid == tid && workNs > 0) { if (f_.report(s->h, workNs) != 0) fails_.fetch_add(1, std::memory_order_relaxed); else reports_.fetch_add(1, std::memory_order_relaxed); }
  }

  // POLLER (one caller at a time: under g_dev)
  void tick(int64_t periodNs) {
    if (!mgr_ || periodNs <= 0) return;
    const int32_t tid = tid_.load(std::memory_order_relaxed);
    if (tid <= 0) return;
    const Sess* cur = live_.load(std::memory_order_relaxed);
    if (!cur || cur->tid != tid) {
      if (n_ >= kMax) { full_ = true; return; }
      void* h = f_.create(mgr_, &tid, 1, periodNs);
      if (!h) { createFails_++; return; }
      s_[n_].h = h; s_[n_].tid = tid; target_ = periodNs;
      live_.store(&s_[n_], std::memory_order_release); n_++;
      return;
    }
    if (periodNs != target_ && f_.update(cur->h, periodNs) == 0) target_ = periodNs;
  }

  // After the stream stopped (no callback can be running)
  void reset() {
    live_.store(nullptr, std::memory_order_release);
    for (int i = 0; i < n_; i++) if (s_[i].h) { f_.close(s_[i].h); s_[i].h = nullptr; }
    n_ = 0; full_ = false; target_ = 0; tid_.store(0, std::memory_order_relaxed);
  }

  std::string line() const {
    char b[160];
    if (!mgr_) return "adpf off (API < 33 or no hint manager)";
    const Sess* s = live_.load(std::memory_order_relaxed);
    std::snprintf(b, sizeof b, "adpf %s target %.2f ms  reports %llu  fails %llu%s%s", s ? "on" : "waiting", (double)target_.load() * 1e-6, (unsigned long long)reports_.load(std::memory_order_relaxed),
                  (unsigned long long)fails_.load(std::memory_order_relaxed), createFails_.load() ? "  (create failed)" : "", full_.load() ? "  (session cap reached)" : "");
    return b;
  }
  int sessions() const { return n_; }

 private:
  struct Sess { void* h = nullptr; int32_t tid = 0; };
  AdpfFns f_; void* mgr_ = nullptr;
  Sess s_[kMax]; int n_ = 0;   // the poller's (tick / reset under g_dev)
  std::atomic<bool> full_{false}; std::atomic<int> createFails_{0}; std::atomic<int64_t> target_{0};   // also read by line() from the panel's thread
  std::atomic<const Sess*> live_{nullptr};
  std::atomic<int32_t> tid_{0};
  std::atomic<uint64_t> reports_{0}, fails_{0};
};

}  // namespace tpa
