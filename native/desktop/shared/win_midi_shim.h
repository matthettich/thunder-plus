// H7 (Windows): force-included (/FI) into the Android shell's midi_out.cpp when it is compiled for MSVC (with win_compat/sched.h on its include path). That file is POSIX: clock_gettime, clock_nanosleep(TIMER_ABSTIME),
// nanosleep and sched_yield. The file is not edited; this is the shim, as apple_shim.h is for macOS and posix_shim.h for live_engine.cpp.
//   CLOCK     the times midi_out.cpp passes to clock_nanosleep are the MidiHost clock, which MidiManager sets to hostNowNs() (steady_clock = QueryPerformanceCounter), so the shim sleeps on THAT clock whatever
//             clock id is named (as apple_shim.h does). clock_gettime (monoNs) comes from posix_shim.h (also QPC).
//   SLEEP     >= 1 ms left: a high-resolution waitable timer (CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, Windows 10 1803+; one per thread, made on first use). Without it: Sleep(ms) (accurate to the timeBeginPeriod(1)
//             the WinMM backend asks for). < 1 ms left: SwitchToThread() spin to the deadline (the sender only sleeps like this when a message is due within a millisecond, so the spin is short).
//   NOT REAL-TIME: only the MIDI sender thread (never the audio thread) sleeps through these.
#ifndef TPD_WIN_MIDI_SHIM_H
#define TPD_WIN_MIDI_SHIM_H
#ifdef _MSC_VER
#include "posix_shim.h"   // <windows.h> (NOMINMAX, WIN32_LEAN_AND_MEAN), <time.h>, CLOCK_MONOTONIC, clock_gettime
#include "host_clock.h"

#ifndef TIMER_ABSTIME
#define TIMER_ABSTIME 1
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace tpd_win_shim {
struct HiResTimer {
  HANDLE h;
  HiResTimer() : h(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE)) {}   // null on Windows before 10 1803
  ~HiResTimer() { if (h) CloseHandle(h); }
  HiResTimer(const HiResTimer&) = delete;
  HiResTimer& operator=(const HiResTimer&) = delete;
};
// Sleep until the host clock reaches `target` (ns).
inline void sleepUntilNs(long long target) {
  for (;;) {
    const long long d = target - tpd::hostNowNs();
    if (d <= 0) return;
    if (d >= 1000000LL) {
      thread_local HiResTimer t;
      if (t.h) {
        LARGE_INTEGER due; due.QuadPart = -(d / 100);   // negative = relative, in 100 ns
        if (SetWaitableTimer(t.h, &due, 0, nullptr, nullptr, FALSE)) { WaitForSingleObject(t.h, INFINITE); continue; }
      }
      Sleep((DWORD)(d / 1000000LL));
      continue;
    }
    SwitchToThread();   // under a millisecond to go: yield-spin to the deadline
  }
}
}  // namespace tpd_win_shim

static inline int clock_nanosleep(int, int flags, const struct timespec* req, struct timespec*) {
  long long target = (long long)req->tv_sec * 1000000000LL + (long long)req->tv_nsec;
  if (!(flags & TIMER_ABSTIME)) target += tpd::hostNowNs();
  tpd_win_shim::sleepUntilNs(target);
  return 0;
}
static inline int nanosleep(const struct timespec* req, struct timespec*) {
  tpd_win_shim::sleepUntilNs(tpd::hostNowNs() + (long long)req->tv_sec * 1000000000LL + (long long)req->tv_nsec);
  return 0;
}
static inline int sched_yield() { SwitchToThread(); return 0; }
#endif
#endif
