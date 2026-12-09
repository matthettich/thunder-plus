// ctest `live_chains_lab_alloc`: a Send / Receive `lab` edit through chain_edit never compiles on the audio thread. A chains patch (Osc -> Send "A", Receive "B" -> Chain Out) plays; a chain_edit of the Receive's `lab`
// (2 -> 1, so that it would hear the Send) is made, then thunder process runs with malloc / calloc / realloc / free / operator new counted. The label is structural, as in the page's diff (cdiff.cpp) and ChainsLive::apply: chain_edit
// refuses it (E_ARG, like trackIn / chainOut / scin / scout params) and the shell publishes the patch, which the audio side swaps in; after that the Receive hears the Send. Linux (glibc), not under a sanitizer: skipped (exit 77).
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
#include "rt/json.h"
using namespace thunder;
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0; static thread_local char g_first[2048]; static thread_local bool g_have = false;
static void note(const char* w) { g_cnt++; if (!g_have) { g_have = true; void* bt[14]; int n = backtrace(bt, 14); char** sy = backtrace_symbols(bt, n); std::snprintf(g_first, sizeof g_first, "%s", w); for (int i = 2; i < n && std::strlen(g_first) < 1700; i++) { std::strcat(g_first, " <- "); std::strncat(g_first, sy[i], 110); } std::free(sy); } }
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) { g_on = 0; note("malloc"); g_on = 1; } return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) { g_on = 0; note("calloc"); g_on = 1; } return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) { g_on = 0; note("realloc"); g_on = 1; } return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) { g_on = 0; note("free"); g_on = 1; } __libc_free(p); }
// The aligned family (verifier D7): posix_memalign, aligned_alloc, memalign (and with them libstdc++'s aligned and nothrow operator new, which end in these or in malloc). The real ones are found with dlsym once.
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) note("posix_memalign"); g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) note("aligned_alloc"); g_on = on; return f(a, n); }
void* memalign(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("memalign"); if (on) note("memalign"); g_on = on; return f(a, n); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0; static char g_first[1]; static bool g_have = false;
#endif

#include "live_common.h"
using namespace lt;
static std::string patchOf(int sendLab, int recvLab) {
  const std::string m = "{\"id\":\"i1\",\"type\":\"trackIn\",\"params\":{\"track\":1,\"pre\":0}},{\"id\":\"osc1\",\"type\":\"osc\",\"params\":{\"wave\":1,\"freq\":330,\"fm\":0,\"level\":0.5}},"
    "{\"id\":\"s1\",\"type\":\"send\",\"params\":{\"lab\":" + std::to_string(sendLab) + "}},{\"id\":\"r1\",\"type\":\"recv\",\"params\":{\"lab\":" + std::to_string(recvLab) + "}},{\"id\":\"o2\",\"type\":\"chainOut\",\"params\":{\"track\":2,\"level\":1}}";
  const std::string c = "{\"from\":[\"osc1\",\"out\"],\"to\":[\"s1\",\"in\"]},{\"from\":[\"osc1\",\"out\"],\"to\":[\"s1\",\"inR\"]},{\"from\":[\"r1\",\"out\"],\"to\":[\"o2\",\"in\"]},{\"from\":[\"r1\",\"outR\"],\"to\":[\"o2\",\"inR\"]}";
  return "{\"format\":\"chains.patch\",\"version\":1,\"modules\":[" + m + "],\"cables\":[" + c + "]}";
}
static std::string songOf(const std::string& patch) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ticks\":6,\"master\":255,\"mout\":255,\"ntr\":8,\"song\":[[-1,0";
  for (int t = 2; t < kSongNT; t++) s += ",-1";
  s += "]],\"chains\":[[[0,0]]],\"plen\":[8],\"phrases\":[[[60,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
  for (int i = 1; i < 8; i++) s += ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]";
  s += "]],\"mix\":[";
  for (int t = 0; t < kSongNT; t++) s += std::string(t ? "," : "") + "{\"vol\":224,\"trim\":128,\"pan\":128,\"mute\":false,\"solo\":false}";
  s += "],\"chainOn\":[true,true";
  for (int t = 2; t < kSongNT; t++) s += ",false";
  s += "],\"chainPatch\":" + patch + "}";
  return s;
}
int main() {
#ifndef ALLOC_AUDIT
  std::printf("live_chains_lab_alloc: skipped (needs glibc without a sanitizer)\n"); return 77;
#else
  Host H(opts(THUNDER_LIVE_F_CHAINS, 4096)); if (!H.h) return 1;
  if (H.song(songOf(patchOf(1, 2)), 1) != 0) { std::printf("song failed\n"); return 1; }
  if (H->play(playOpts(THUNDER_LIVE_NOW)) != 0) { std::printf("play failed\n"); return 1; }
  static float L[128], R[128]; int64_t fr = 0; double pk = 0;
  auto quanta = [&](int n) { pk = 0; for (int i = 0; i < n; i++) { if (H->process(L, R, 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); } fr += 128; for (int k = 0; k < 128; k++) pk = std::fmax(pk, std::fabs((double)L[k])); } };
  quanta(300);
  CHECK(pk == 0, "Send A, Receive B: the Receive hears nothing (peak %g)", pk);
  // 1. the edit: the Receive's label 2 -> 1 through chain_edit
  const char* e = "[{\"op\":\"param\",\"id\":\"r1\",\"name\":\"lab\",\"value\":1}]";
  const int rc = H->chainEdit((const uint8_t*)e, std::strlen(e), THUNDER_LIVE_NOW);
  g_cnt = 0; g_on = 1; quanta(100); g_on = 0;
  const unsigned long n1 = g_cnt; const double pk1 = pk; const std::string first1 = g_first;
  std::printf("live_chains_lab_alloc: chain_edit(recv lab) returned %d; %lu allocator calls on the audio path in the next 100 quanta (peak %g)\n", rc, n1, pk1);
  CHECK(rc == THUNDER_LIVE_E_ARG, "chain_edit of a Send / Receive label is refused like the other structural parameters (got %d)", rc);
  CHECK(n1 == 0, "the audio path allocated %lu times after the label edit; first: %s", n1, first1.c_str());
  CHECK(pk1 == 0, "a refused edit changes nothing: the Receive still hears nothing (peak %g)", pk1);
  // 2. what the page does with the refusal: it publishes the patch with the new label (a structural diff); the audio side swaps it in and the Receive then hears the Send
  CHECK(H.song(songOf(patchOf(1, 1)), 2) == 0, "publish of the patch with the new label");
  quanta(300);
  CHECK(pk > 0.1, "after the publish the Receive (label A) hears the Send (peak %g)", pk);
  // 3. the same edit the other way (a label that stops matching) after the swap: still no allocation, nothing changes
  g_cnt = 0; g_on = 1; quanta(100); g_on = 0;
  CHECK(g_cnt == 0, "steady state after the swap allocates nothing (%lu)", (unsigned long)g_cnt);
  std::printf("live_chains_lab_alloc: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
#endif
}
