// n1/clock-follow (ctest `clock_follow_alloc`): the audio path allocates nothing while a clock arrives. A host plays ELECTRO with clock follow on; 400 quanta of warm-up, then process() runs 3000 quanta (about 8 s) with
// malloc / calloc / realloc / free / operator new counted ONLY inside process(): a steady clock with jitter, Start, tempo nudges, Continue with a Song Position Pointer, Stop (applied on the audio thread), a second source, a
// flood that fills the ring. The control calls (collect(), which makes the play for a Start) allocate and are not counted. Linux (glibc), not under a sanitizer: elsewhere skipped (exit 77).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#include <execinfo.h>
#include <dlfcn.h>
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0; static thread_local char g_first[256]; static thread_local bool g_have = false;
static void note(const char* w) { g_cnt++; if (!g_have) { g_have = true; std::snprintf(g_first, sizeof g_first, "%s", w); } }
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) { g_on = 0; note("malloc"); g_on = 1; } return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) { g_on = 0; note("calloc"); g_on = 1; } return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) { g_on = 0; note("realloc"); g_on = 1; } return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) { g_on = 0; note("free"); g_on = 1; } __libc_free(p); }
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) note("posix_memalign"); g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) note("aligned_alloc"); g_on = on; return f(a, n); }
void* memalign(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("memalign"); if (on) note("memalign"); g_on = on; return f(a, n); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0; static char g_first[1]; static bool g_have = false;
#endif

#include "live_common.h"
using namespace lt;

int main() {
#ifndef ALLOC_AUDIT
  std::printf("clock_follow_alloc: skipped (needs glibc without a sanitizer)\n"); return 77;
#else
  Host H(opts(0, 4096)); if (!H.h) return 1;
  PadSet ps; if (H.song(electro(), 1) != 0 || H.loadPads(ps) != 0) { std::printf("song failed\n"); return 1; }
  if (H->clockEnable(true) != 0) return 1;
  { thunder_live_clock_row rows[4] = {{0, 0, 0}, {1, 0, 4}, {2, 0, 8}, {3, 0, 12}}; thunder_live_play_opts po = playOpts(-1); if (H->clockPlan(&po, rows, 4) != 0) return 1; }
  static float L[128], R[128]; int64_t fr = 0; int cnt = 0; double next = 0; const double iv = SR * 60.0 / (124.0 * 24.0); unsigned long rng = 12345;
  auto tick = [&](uint64_t src, uint8_t st, int64_t f, uint8_t d1 = 0, uint8_t d2 = 0) { const uint8_t b[3] = {st, d1, d2}; return H->clockIn(src, b, st == 0xF2 ? 3 : 1, (int64_t)((double)f / SR * 1e9), f); };
  auto quanta = [&](int n, bool clock) { for (int i = 0; i < n; i++) {
      if (clock) while (next < (double)fr + 128) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; tick(1, 0xF8, (int64_t)next + (int64_t)((rng >> 40) % 40)); next += iv; }   // jittered by up to 40 frames
      g_on = cnt; if (H->process(L, R, 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); } fr += 128; g_on = 0; H->collect(); } };   // collect() (CONTROL: makes the play for a Start) is not counted
  quanta(50, true);
  tick(1, 0xFA, fr); quanta(400, true); for (auto& r : H.poll()) (void)r;
  g_cnt = 0; cnt = 1;
  quanta(1000, true);                                   // following: nudges every sixteenth
  tick(2, 0xF8, fr); tick(2, 0xFC, fr); quanta(20, true);   // another source: ignored
  tick(1, 0xF2, fr, 40, 0); tick(1, 0xFC, fr); quanta(30, true); tick(1, 0xFB, fr); quanta(400, true);   // Stop on the audio thread, Continue with a pointer
  tick(1, 0xFC, fr); quanta(30, true); tick(1, 0xFA, fr); quanta(300, true);
  { const uint8_t f8 = 0xF8; for (int i = 0; i < 1500; i++) H->clockIn(1, &f8, 1, 5000 + i, fr); quanta(40, false); }   // a flood: the ring fills, the audio side drains it
  tick(1, 0xFC, fr); quanta(200, true);
  cnt = 0;
  const unsigned long n = g_cnt;
  thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; H->clockStatus(&st);
  std::printf("clock_follow_alloc: %lu allocator calls on the audio path (%llu ticks, %llu starts, %llu continues, %llu stops, %llu dropped)\n", n, (unsigned long long)st.ticks, (unsigned long long)st.starts, (unsigned long long)st.continues, (unsigned long long)st.stops, (unsigned long long)st.dropped);
  if (n) { std::printf("FAIL: allocation on the audio path; first: %s\n", g_first); return 1; }
  if (st.starts < 2 || st.stops < 3 || st.continues < 1 || st.ticks < 1000) { std::printf("FAIL: the run did not exercise the clock (starts %llu, stops %llu, continues %llu, ticks %llu)\n", (unsigned long long)st.starts, (unsigned long long)st.stops, (unsigned long long)st.continues, (unsigned long long)st.ticks); return 1; }
  return 0;
#endif
}
