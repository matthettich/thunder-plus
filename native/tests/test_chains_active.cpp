// Web audit M2, ctest `chains_active`: WHICH MODULES RUN in a track's …chains node (ChainsEngine::prepareDerived) against the real worklet's _active(), set for set.
//  golden/chains_active.json (tools/chains-active-dump.mjs has the format and why it exists): named patches (a Sidechain Out fed through Send / Receive, the drawn answer that stands, a Resample as a side tap) and random
//  ones, for the nodes of tracks 1 to 4, without and with telemetry, at the load and after each edit of a `track` / `lab`.
//  Each patch is also loaded the live way (preparePatch: control thread; swapPatch: audio thread), and the edits that the audio thread makes (`track`) allocate nothing (glibc, no sanitizer).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && !defined(THUNDER_SANITIZE_BUILD)
#define ALLOC_COUNT 1
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); } void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); } void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0;
#endif
#include "chains/chains.h"
#include "rt/json.h"
using namespace thunder; using namespace thunder::chains;

static int fails = 0, checks = 0;
static uint32_t maskOf(const ChainsEngine& e, Json mods) { uint32_t m = 0; for (size_t i = 0; i < mods.size(); i++) if (e.isActive(mods.at(i).str("id"))) m |= 1u << i; return m; }
static void compare(ChainsEngine& e, Json mods, Json want, const std::string& what) {
  for (int k = 0; k < 8; k++) {
    e.setTelemetry(k >= 4); e.setFocus(k & 3); const uint32_t got = maskOf(e, mods), js = (uint32_t)want.at((size_t)k).asNum(); checks++;
    if (got != js) { if (fails++ < 40) std::printf("FAIL %s: track %d%s: %x runs, the JS %x\n", what.c_str(), (k & 3) + 1, k >= 4 ? " with telemetry" : "", got, js); }
  }
}
int main(int argc, char** argv) {
  if (argc < 2) { std::printf("usage: test_chains_active golden/chains_active.json\n"); return 2; }
  std::ifstream f(argv[1], std::ios::binary); std::stringstream ss; ss << f.rdbuf(); JsonDoc d; if (!d.parse(ss.str())) { std::printf("FAIL: cannot read %s\n", argv[1]); return 1; }
  const Json cs = d.root().arr("cases"); if (cs.size() < 500) { std::printf("FAIL: %zu cases\n", cs.size()); return 1; }
  for (size_t i = 0; i < cs.size(); i++) {
    const Json c = cs.at(i), mods = c.obj("patch").arr("modules"), runs = c.arr("runs"), ed = c.arr("edits"); const std::string name(c.str("name"));
    EngineOptions o; o.focus = 0; waves::Host host; ChainsEngine e(8000, o, &host);   // (8 kHz: a Resample's buffers are its rate's; the run list has no rate in it)
    checks++; if (!e.loadPatch(c.get("patch"))) { fails++; std::printf("FAIL %s: refused: %s\n", name.c_str(), e.lastError().c_str()); continue; }
    compare(e, mods, runs.at(0), name);
    { ChainsEngine l(8000, o, &host); waves::PatchImpl* p = l.preparePatch(c.get("patch")); checks++; if (!p) { fails++; std::printf("FAIL %s: preparePatch\n", name.c_str()); } else { chains_free_patch(l.swapPatch(p)); l.setTelemetry(false);   // the live way: the run list that came with the patch
      const uint32_t got = maskOf(l, mods), js = (uint32_t)runs.at(0).at(0).asNum(); checks++; if (got != js) { fails++; std::printf("FAIL %s: prepared off the audio thread: %x, the JS %x\n", name.c_str(), got, js); } } }
    for (size_t k = 0; k < ed.size(); k++) {
      const Json x = ed.at(k); const std::string id(x.at(0).asStr()), par(x.at(1).asStr()); const double v = x.at(2).asNum();
      g_cnt = 0; g_on = par == "track"; e.setParam(id, par, v); e.setFocus(0); g_on = 0; checks++;   // (`lab` recompiles: never on the audio thread)
      if (g_cnt) { fails++; std::printf("FAIL %s: setParam(track) made %lu allocator calls\n", name.c_str(), g_cnt); }
      compare(e, mods, runs.at(k + 1), name + " after " + id + "." + par);
    }
  }
  std::printf("chains_active: %zu patches, %d checks, %d failed\n", cs.size(), checks, fails); return fails ? 1 : 0;
}
