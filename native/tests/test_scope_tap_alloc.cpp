// n1/spectrum-tap (ctest `scope_tap_alloc`): the audio path allocates nothing with the sample tap on. A host plays ELECTRO; after a warm-up process() runs with the tap off, on at 30 Hz / 4096, re-sent at 10 Hz / 512,
// off again and on again, while a consumer polls windows. malloc / calloc / realloc / free / operator new are counted ONLY inside process() (the control calls and the poll are not on the audio path). Linux (glibc), not under a sanitizer: elsewhere skipped (exit 77).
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
  std::printf("scope_tap_alloc: skipped (needs glibc without a sanitizer)\n"); return 77;
#else
  Host H(opts(0, 4096)); if (!H.h) return 1;
  PadSet ps; if (H.song(electro(), 1) != 0 || H.loadPads(ps) != 0) { std::printf("song failed\n"); return 1; }
  thunder_live_play_opts po = playOpts(-1); if (H->play(po) != 0) return 1;
  static float L[128], R[128], m[8192]; int64_t fr = 0; int cnt = 0; unsigned long wins = 0;
  auto spec = [&](int on, double hz, int frames) { thunder_live_scope_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.on = on; s.hz = hz; s.frames = frames; return H->scopeSet(s); };
  auto quanta = [&](int n) { for (int i = 0; i < n; i++) {
      g_on = cnt; if (H->process(L, R, 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); } fr += 128; g_on = 0; H->collect();
      thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; if (H->scopePoll(&o, m, 8192) == 1) wins++; } };
  quanta(400); for (auto& r : H.poll()) (void)r;
  g_cnt = 0; cnt = 1;
  quanta(500);                                            // off
  if (spec(1, 30, 4096)) return 1; quanta(1000);          // on (the command, the ring's zeroing and the writes are all on the audio side)
  if (spec(1, 10, 512)) return 1; quanta(600);            // re-sent: another window, another rate
  if (spec(0, 0, 0)) return 1; quanta(200);               // off again
  if (spec(1, 0, 0)) return 1; quanta(600);               // on with the defaults
  {   // n1/track-analysers: the same for the per-track taps (4 slots on, re-sent, one ended, all off), polled
    auto ts = [&](int t, int on, double hz, int frames) { thunder_live_tscope_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.track = t; s.on = on; s.hz = hz; s.frames = frames; return H->trackScopeSet(s); };
    auto tq = [&](int n) { for (int i = 0; i < n; i++) { quanta(1); thunder_live_tscope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; while (H->trackScopePoll(&o, m, 8192) == 1) wins++; } };
    if (spec(0, 0, 0)) return 1;
    for (int t = 0; t < 4; t++) if (ts(t, 1, 30, 512 << (t & 1))) return 1;
    tq(600); if (ts(2, 1, 10, 4096)) return 1; if (ts(1, 0, 0, 0)) return 1; tq(400);
    for (int t = 0; t < 4; t++) (void)ts(t, 0, 0, 0);
    tq(200);
  }
  cnt = 0;
  const unsigned long n = g_cnt;
  std::printf("scope_tap_alloc: %lu allocator calls on the audio path (%lu windows polled)\n", n, wins);
  if (wins < 50) { std::printf("FAIL: too few windows\n"); return 1; }
  if (n != 0) { std::printf("FAIL: the audio path allocated (first: %s)\n", g_first); return 1; }
  return 0;
#endif
}
