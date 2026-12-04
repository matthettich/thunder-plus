// Audit wave 5 W-3, native half, OUTPUT GUARDS ONLY (chains-worklet.js scrubOut): a non-finite sample becomes 0 (counted) before it
// leaves a track's …chains node; normal running scrubs nothing. NOT ported yet: the JS's per-module _scrub + state reset (a module
// that latched NaN, e.g. Slew fed NaN, keeps its bus NaN here until the patch reloads). See HANDOVER, 4 Dec "native NaN guard".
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
  float l[4] = {.25f, NAN, -3, INFINITY}, r[4] = {NAN, -.5f, 7, 1}; const uint64_t n0 = E.stats().nanScrubs;
  E.scrubOut(l, r, 4); CHECK(l[0] == .25f && l[1] == 0 && l[2] == -3 && l[3] == 0, "scrubOut L"); CHECK(r[0] == 0 && r[1] == -.5f && r[2] == 7 && r[3] == 1, "scrubOut R");
  CHECK(E.stats().nanScrubs - n0 == 3, "scrubOut counts 3");
  std::printf(fails ? "chains_nan: %d failures\n" : "chains_nan: ok\n", fails); return fails ? 1 : 0;
}
