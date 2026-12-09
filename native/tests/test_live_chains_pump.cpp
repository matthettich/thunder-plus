// C4 (ctest `live_chains_pump`): the …chains pump modules LIVE through LiveHost: thunder_live_collect is the pump service() driver (LiveHost::collect -> ChainsHost::serviceSpares -> PumpMod::service).
//  1. A song whose chain is Osc -> ptube -> Chain Out plays with the pump module running: the output is finite and audible, no block went bad, none was dry.
//  2. The same chain with the tube driven past +-8 (every parameter at its maximum, auto gain off): every block goes bad. The audio side (process(), malloc / calloc / realloc / free / operator new COUNTED where the platform
//     allows: glibc without a sanitizer) only swaps a ready spare in; collect() (outside the count) frees the dead instances and makes the next spare. Without the driver a module takes over ONE spare and is then dry for good
//     (test_chains_live testPumpNoService); here the spares keep coming: many swaps, no overflow of the dead-handle places, and no allocation on the audio path.
//  3. A structural publish (a new patch, swapped in on the audio side) in the middle of 2: collect() settles the plan and frees the old patch BEFORE it services the nodes, and the new patch's module is serviced from then on
//     (a sanitizer build catches a service of a freed patch).
// A build without the pump library (closed MSVC, THUNDER_WITH_PUMP=OFF): the module passes the sound; 1 checks that, 2 and 3 are skipped.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0;
#endif

#include "chains/chains.h"
#include "fx/pumpfx.h"
#include "live_common.h"
using namespace lt;

// Track In 1 and an oscillator -> ptube -> Chain Out 2 (track 1 carries the chain and plays a note, as test_live_chains_lab_alloc's song). hot: every ptube parameter at its maximum (out_gain +24 dB, drive 36), auto gain off.
static std::string patchOf(bool hot, double freq, bool extra = false) {
  std::string ps;
  if (hot) { const chains::WInfo* wi = chains::cinfo("ptube"); for (int k = 0; wi && k < wi->np; k++) { char b[200]; const bool ag = std::strcmp(wi->params[k].name, "auto_gain") == 0; std::snprintf(b, sizeof b, "%s\"%s\":%.17g", k ? "," : "", wi->params[k].name, ag ? 0.0 : wi->params[k].mx); ps += b; } }
  const std::string m = "{\"id\":\"i1\",\"type\":\"trackIn\",\"params\":{\"track\":1,\"pre\":0}},{\"id\":\"osc1\",\"type\":\"osc\",\"params\":{\"wave\":1,\"freq\":" + std::to_string(freq) + ",\"fm\":0,\"level\":0.5}},"
    "{\"id\":\"pt\",\"type\":\"ptube\",\"params\":{" + ps + "}},{\"id\":\"o2\",\"type\":\"chainOut\",\"params\":{\"track\":2,\"level\":1}}" + std::string(extra ? ",{\"id\":\"z1\",\"type\":\"vca\",\"params\":{\"gain\":1}}" : "");
  const std::string c = "{\"from\":[\"osc1\",\"out\"],\"to\":[\"pt\",\"in\"]},{\"from\":[\"osc1\",\"out\"],\"to\":[\"pt\",\"inR\"]},{\"from\":[\"pt\",\"out\"],\"to\":[\"o2\",\"in\"]},{\"from\":[\"pt\",\"outR\"],\"to\":[\"o2\",\"inR\"]}";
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
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  static float L[128], R[128]; double pk = 0; bool finite = true;
  auto quanta = [&](Host& H, int64_t& fr, int n) { for (int i = 0; i < n; i++) { if (H->process(L, R, 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); } fr += 128; for (int k = 0; k < 128; k++) { if (!std::isfinite(L[k]) || !std::isfinite(R[k])) finite = false; pk = std::fmax(pk, std::fabs((double)L[k])); } } };

  // 1. a quiet chain: the pump module runs (or, with no pump library, passes the sound) and is heard
  {
    Host H(opts(THUNDER_LIVE_F_CHAINS, 4096)); if (!H.h) return 1;
    CHECK(H.song(songOf(patchOf(false, 330)), 1) == 0, "song");
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play");
    const uint64_t b0 = thunder::chains::chains_pump_bad(), d0 = thunder::chains::chains_pump_dry(); int64_t fr = 0; pk = 0; finite = true;
    for (int r = 0; r < 40; r++) { quanta(H, fr, 8); H->collect(); }
    CHECK(finite, "a quiet pump chain: the output is finite");
    CHECK(pk > 0.05, "a quiet pump chain is heard (peak %g)", pk);
    CHECK(thunder::chains::chains_pump_bad() == b0 && thunder::chains::chains_pump_dry() == d0, "a quiet pump chain: no block went bad (%d), none was dry (%d)", (int)(thunder::chains::chains_pump_bad() - b0), (int)(thunder::chains::chains_pump_dry() - d0));
    CHECK(stats(H.h).chains_nodes >= 1 && stats(H.h).chains_failed_blocks == 0, "the chain node runs (nodes %u, failed %llu)", stats(H.h).chains_nodes, (unsigned long long)stats(H.h).chains_failed_blocks);
    std::printf("live_chains_pump 1: quiet ptube chain, peak %g (pump library: %s)\n", pk, thunder::pump::available() ? "yes" : "no");
  }
  if (!thunder::pump::available()) { std::printf("live_chains_pump: no pump library in this build: 2 and 3 skipped; %d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0; }

  // 2. + 3. a hot chain: every block goes bad; collect() keeps the spares coming; a structural publish halfway
  {
    Host H(opts(THUNDER_LIVE_F_CHAINS, 4096)); if (!H.h) return 1;
    CHECK(H.song(songOf(patchOf(true, 330)), 1) == 0, "hot song");
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play");
    int64_t fr = 0; quanta(H, fr, 16); H->collect();   // the plan is committed and settled (the warm-up is outside the count)
    const uint64_t b0 = thunder::chains::chains_pump_bad(), s0 = thunder::chains::chains_pump_swaps(), d0 = thunder::chains::chains_pump_dry(), o0 = thunder::chains::chains_pump_overflow();
    const int rounds = 120; unsigned long allocs = 0; finite = true; uint64_t sHalf = 0, bHalf = 0; bool published = false;
    for (int r = 0; r < rounds; r++) {
      g_cnt = 0; g_on = 1; quanta(H, fr, 4); g_on = 0; allocs += g_cnt;
      H->collect();   // CONTROL: settle, free, then ChainsHost::serviceSpares (C4)
      if (r == rounds / 2) { sHalf = thunder::chains::chains_pump_swaps(); bHalf = thunder::chains::chains_pump_bad(); published = H.song(songOf(patchOf(true, 220, true)), 2) == 0; }   // 3: a structural publish (one more module: a whole-patch swap; the new patch's ptube is a fresh module with its own spare)
    }
    const uint64_t bad = thunder::chains::chains_pump_bad() - b0, sw = thunder::chains::chains_pump_swaps() - s0, dry = thunder::chains::chains_pump_dry() - d0, ov = thunder::chains::chains_pump_overflow() - o0;
    std::printf("live_chains_pump 2: %d rounds of 4 quanta + collect: %llu bad blocks, %llu spares swapped in, %llu dry blocks, overflow %llu, %lu allocator calls on the audio path%s\n", rounds, (unsigned long long)bad, (unsigned long long)sw,
      (unsigned long long)dry, (unsigned long long)ov, allocs,
#ifdef ALLOC_AUDIT
      ""
#else
      " (not counted on this platform)"
#endif
    );
    CHECK(finite, "the output stays finite");
    CHECK(bad >= (uint64_t)rounds, "the hot tube goes bad (%llu bad blocks)", (unsigned long long)bad);
    CHECK(sw >= (uint64_t)rounds / 2, "collect() keeps the spares coming: %llu swaps in %d rounds (without the driver: at most 1)", (unsigned long long)sw, rounds);
    CHECK(ov == 0, "no dead handle overflowed its places (%llu)", (unsigned long long)ov);
    CHECK(allocs == 0, "the audio path allocated %lu times (the spares are made by collect(), never by process())", allocs);
    CHECK(published, "3: the structural publish was accepted");
    CHECK(thunder::chains::chains_pump_swaps() - sHalf >= (uint64_t)rounds / 4 && thunder::chains::chains_pump_bad() > bHalf, "3: after the swap the new patch's module is serviced too (%llu swaps since)", (unsigned long long)(thunder::chains::chains_pump_swaps() - sHalf));
    CHECK(stats(H.h).chains_plans >= 2 && stats(H.h).chains_failed_blocks == 0, "two plans (%u), no failed engine block (%llu)", stats(H.h).chains_plans, (unsigned long long)stats(H.h).chains_failed_blocks);
    CHECK(H->stop(THUNDER_LIVE_NOW) == 0, "stop");
    quanta(H, fr, 8); H->collect();
  }
  std::printf("live_chains_pump: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
