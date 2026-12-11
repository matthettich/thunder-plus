// n1/link-engine (ctest `link_follow_alloc`): the audio path allocates nothing while Link is followed. A host plays ELECTRO with Link follow on; after a warm-up, link_audio + process() + link_take run about 30 s with
// malloc / calloc / realloc / free / operator new counted ONLY inside those three: our start on the bar (the request to the session), tempo changes, drift nudges with Link's clock off the sound card's, our STOP (a request),
// a peer's START (latched for the control side) and a peer's STOP (applied on the audio thread). The control calls (play, stop, collect: it makes the play of a peer's start) allocate and are not counted. Linux (glibc), not under
// a sanitizer: elsewhere skipped (exit 77).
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
  std::printf("link_follow_alloc: skipped (needs glibc without a sanitizer)\n"); return 77;
#else
  Host H(opts(0, 4096)); if (!H.h) return 1;
  PadSet ps; if (H.song(electro(), 1) != 0 || H.loadPads(ps) != 0) { std::printf("song failed\n"); return 1; }
  if (H->linkEnable(true) != 0) return 1;
  static float L[128], R[128]; int64_t fr = 0; int cnt = 0;
  double f0 = 0, b0 = 5.5, tempo = 120, rate = 1.0002, playBeat = 0; int peers = 1; bool playing = false;
  auto beatAt = [&](double f) { return b0 + (f - f0) / SR * tempo / 60.0 * rate; };
  auto quanta = [&](int n) { for (int i = 0; i < n; i++) {
      thunder_live_link_tl t; std::memset(&t, 0, sizeof t); t.size = sizeof t; t.frame = fr; t.beat = beatAt((double)fr); t.tempo = tempo; t.quantum = 4; t.play_beat = playBeat; t.peers = peers; t.sync = 1; t.playing = playing ? 1 : 0;
      g_on = cnt;
      if (H->linkAudio(t) != 0) { g_on = 0; std::printf("linkAudio failed\n"); std::exit(1); }
      if (H->process(L, R, 128, fr, 0)) { g_on = 0; std::printf("process failed\n"); std::exit(1); }
      thunder_live_link_req q; std::memset(&q, 0, sizeof q); q.size = sizeof q;
      while (H->linkTake(&q) == 1) { if (q.kind == 1 && q.play) { playing = true; playBeat = beatAt((double)q.frame); } if (q.kind == 2) playing = false; std::memset(&q, 0, sizeof q); q.size = sizeof q; }
      g_on = 0; fr += 128; H->collect(); } };
  quanta(50);
  H->play(playOpts(-1)); quanta(400); for (auto& r : H.poll()) (void)r;
  g_cnt = 0; cnt = 1;
  quanta(3000);                                                       // following, nudges once a second
  b0 = beatAt((double)fr); f0 = (double)fr; tempo = 133; quanta(1500);   // a tempo change
  H->stop(-1); quanta(50);                                            // our STOP: a request
  playBeat = beatAt((double)fr); playing = true; quanta(1500);        // a peer's start: latched, played by collect()
  playing = false; quanta(50);                                        // a peer's stop: applied on the audio thread
  for (auto& r : H.poll()) (void)r;
  cnt = 0;
  const unsigned long n = g_cnt;
  thunder_live_link_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; H->linkStatus(&st);
  std::printf("link_follow_alloc: %lu allocator calls on the audio path (%llu starts, %llu peer starts, %llu peer stops, %llu stop requests, %llu tempo follows, %llu drift steps)\n", n, (unsigned long long)st.starts, (unsigned long long)st.peer_starts, (unsigned long long)st.peer_stops, (unsigned long long)st.stop_reqs, (unsigned long long)st.tempo_follows, (unsigned long long)st.drift_steps);
  if (n) { std::printf("FAIL: allocation on the audio path; first: %s\n", g_first); return 1; }
  if (st.starts < 2 || st.peer_starts < 1 || st.peer_stops < 1 || st.stop_reqs < 1 || st.tempo_follows < 1 || st.drift_steps < 10) { std::printf("FAIL: the run did not exercise Link follow\n"); return 1; }
  return 0;
#endif
}
