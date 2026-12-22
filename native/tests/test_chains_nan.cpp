// Audit wave 5 W-3, native half (chains-worklet.js _scrub, _state, scrubOut): a module whose output goes non-finite is zeroed, counted
// and gets a fresh state before it runs again, so it recovers without a reload: offline at once (as the JS), live once the control
// thread's serviceSpares has made the new object (silent until then; no allocation on the audio thread). scrubOut guards the node output.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "chains/chains.h"
#include "rt/json.h"
using namespace thunder; using namespace thunder::chains;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); fails++; } } while (0)
int main() {
  EngineOptions o; o.focus = 0; ChainsEngine E(48000, o);
  JsonDoc d; d.parse("{\"modules\":[{\"id\":\"a\",\"type\":\"trackIn\",\"params\":{\"track\":1}},{\"id\":\"s\",\"type\":\"slew\",\"params\":{\"up\":0.001,\"dn\":0.001}},"
                     "{\"id\":\"c\",\"type\":\"chainOut\",\"params\":{\"track\":1,\"level\":1}}],\"cables\":[{\"from\":[\"a\",\"out\"],\"to\":[\"s\",\"in\"]},{\"from\":[\"s\",\"out\"],\"to\":[\"c\",\"in\"]}]}");
  if (!E.loadPatch(d.root())) { std::printf("patch refused\n"); return 2; }
  std::vector<float> L((size_t)kChannels * kBlock), R((size_t)kChannels * kBlock);
  auto run = [&](float v) { for (int i = 0; i < kBlock; i++) { L[(size_t)i] = v; R[(size_t)i] = v; } E.setTrackInputs(L.data(), R.data(), kChannels); E.process(kBlock); return E.bus(1); };
  for (int i = 0; i < 40; i++) run(.5f);
  const double ok = run(.5f)[kBlock - 1]; CHECK(ok > .4 && ok <= .5, "passes sound: %g", ok);
  CHECK(E.stats().nanScrubs == 0, "nothing scrubbed in normal running (%llu)", (unsigned long long)E.stats().nanScrubs);
  const float* b = run(NAN); for (int i = 0; i < kBlock; i++) CHECK(std::isfinite(b[i]), "offline: bus sample %d finite after NaN in", i);
  CHECK(E.stats().nanScrubs >= 1, "offline: counted");
  for (int i = 0; i < 40; i++) run(.5f);
  { const double after = run(.5f)[kBlock - 1]; CHECK(after > .4 && after <= .5, "offline: recovered, not silent until reload: %g", after); CHECK(E.nanRemakes() >= 1, "offline: remade"); }
  b = run(INFINITY); for (int i = 0; i < kBlock; i++) CHECK(std::isfinite(b[i]), "offline: finite after Inf in");
  // live: the control thread makes the fresh object
  { EngineOptions o2; o2.focus = 0; ChainsEngine L2(48000, o2);
    if (!L2.loadPatch(d.root())) { std::printf("patch refused (live)\n"); return 2; }
    L2.setInlineService(false);
    auto run2 = [&](float v) { for (int i = 0; i < kBlock; i++) { L[(size_t)i] = v; R[(size_t)i] = v; } L2.setTrackInputs(L.data(), R.data(), kChannels); L2.process(kBlock); return L2.bus(1); };
    for (int i = 0; i < 40; i++) run2(.5f);
    const float* c = run2(NAN); for (int i = 0; i < kBlock; i++) CHECK(std::isfinite(c[i]), "live: finite after NaN in");
    for (int i = 0; i < 5; i++) { c = run2(.5f); for (int k = 0; k < kBlock; k++) CHECK(std::isfinite(c[k]), "live: finite while waiting"); }
    CHECK(L2.nanRemakes() == 0, "live: nothing remade on the audio thread before the service");
    L2.serviceSpares();   // makes the fresh object
    for (int i = 0; i < 40; i++) run2(.5f);
    const double after = run2(.5f)[kBlock - 1]; CHECK(after > .4 && after <= .5, "live: recovered after the service: %g", after); CHECK(L2.nanRemakes() == 1, "live: swapped once");
    L2.serviceSpares();   // frees the old object
  }
  // live, NaN every time it runs: it rests a second after four bad RUNS (as offline and on the web), although each remake takes a block or more in between; not remade for as long as it plays
  { EngineOptions o3; o3.focus = 0; ChainsEngine L3(48000, o3);
    if (!L3.loadPatch(d.root())) { std::printf("patch refused (live rest)\n"); return 2; }
    L3.setInlineService(false);
    auto run3 = [&](float v) { for (int i = 0; i < kBlock; i++) { L[(size_t)i] = v; R[(size_t)i] = v; } L3.setTrackInputs(L.data(), R.data(), kChannels); L3.process(kBlock); return L3.bus(1); };
    for (int i = 0; i < 40; i++) run3(.5f);
    for (int i = 0; i < 2000; i++) { const float* c = run3(NAN); bool fin = true; for (int k = 0; k < kBlock; k++) fin = fin && std::isfinite(c[k]); CHECK(fin, "live rest: block %d finite", i); L3.serviceSpares(); }
    CHECK(L3.nanRemakes() >= 16 && L3.nanRemakes() <= 28, "live: a module that is always NaN is remade about 4 times a rested second (2000 blocks = 5.3 s): %llu remakes", (unsigned long long)L3.nanRemakes());
  }
  // live, one bad block now and then (good runs in between): never a streak, so never a rest: sound again within a few blocks of each
  { EngineOptions o4; o4.focus = 0; ChainsEngine L4(48000, o4);
    if (!L4.loadPatch(d.root())) { std::printf("patch refused (live single)\n"); return 2; }
    L4.setInlineService(false);
    auto run4 = [&](float v) { for (int i = 0; i < kBlock; i++) { L[(size_t)i] = v; R[(size_t)i] = v; } L4.setTrackInputs(L.data(), R.data(), kChannels); L4.process(kBlock); L4.serviceSpares(); return L4.bus(1); };
    for (int i = 0; i < 40; i++) run4(.5f);
    for (int n = 0; n < 12; n++) { run4(NAN); double v = 0; for (int i = 0; i < 6; i++) v = run4(.5f)[kBlock - 1]; CHECK(v > .4 && v <= .5, "live: single bad block %d: back at once, no rest: %g", n, v); }
    CHECK(L4.nanRemakes() == 12, "live: one remake for each single bad block: %llu", (unsigned long long)L4.nanRemakes());
  }
  float l[4] = {.25f, NAN, -3, INFINITY}, r[4] = {NAN, -.5f, 7, 1}; const uint64_t n0 = E.stats().nanScrubs;
  E.scrubOut(l, r, 4); CHECK(l[0] == .25f && l[1] == 0 && l[2] == -3 && l[3] == 0, "scrubOut L"); CHECK(r[0] == 0 && r[1] == -.5f && r[2] == 7 && r[3] == 1, "scrubOut R");
  CHECK(E.stats().nanScrubs - n0 == 3, "scrubOut counts 3");
  std::printf(fails ? "chains_nan: %d failures\n" : "chains_nan: ok\n", fails); return fails ? 1 : 0;
}
