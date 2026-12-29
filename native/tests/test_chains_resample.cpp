// C4 (Resample), ctest `chains_resample`: the …chains Resample module's TAKES against chains/chains-worklet.js, bit for bit.
//  golden/chains_resample.json (tools/chains-resample-dump.mjs: the real worklet run in Node, its ctx.engine.onResample captured) describes each case completely: the patch, the engine's rate and starting transport, the
//  block sizes (cycled), the events before given blocks (a `param`, a `transport`), the input formula, and what the JS gave: every take (the block it fired in, id, length, sr, bars, tempo, pad, slices, FNV-1a 32 of
//  its Left and Right float32 bytes) and the FNV-1a 32 of the pass-through (bus 1 L then R, the first `frames` of each block).
//  This test replays each case through chains::ChainsEngine (offline: inline service, one thread) and compares every field: the doubles (sr, tempo) exactly, the take's block and length exactly, the hashes as text.
//  The audio rows of tools/chains-dump.mjs (mod/resample/*) gate the pass-through of the module in a patch of its own; these rows gate the take, which those rows never see.
//  ctest `chains_resample_current` (where CI has Node) checks the committed golden is still what the worklet gives.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "chains/chains.h"
#include "rt/json.h"

using namespace thunder;
using namespace thunder::chains;

static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static bool readFile(const std::string& path, std::string* out) { std::ifstream f(path, std::ios::binary); if (!f) return false; std::stringstream ss; ss << f.rdbuf(); *out = ss.str(); return true; }
// tests/helpers.js hashFloats: FNV-1a 32 over the float32 bytes (little-endian: every target of the port), arrays one after the other
static uint32_t fnv(uint32_t h, const float* a, size_t n) { const unsigned char* u = reinterpret_cast<const unsigned char*>(a); for (size_t i = 0; i < n * 4; i++) { h ^= u[i]; h *= 0x01000193u; } return h; }
static std::string hex(uint32_t h) { char b[12]; std::snprintf(b, sizeof b, "%08x", h); return b; }
// the tool's signal(): xorshift32, Math.fround(((s >>> 8) / 16777216 - 0.5) * amp), exact in both (see the tool's THE INPUT)
static std::vector<float> signal(size_t n, uint32_t seed, double amp) {
  std::vector<float> o(n); uint32_t s = seed ? seed : 1;
  for (size_t i = 0; i < n; i++) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; o[i] = (float)(((double)(s >> 8) / 16777216.0 - 0.5) * amp); }
  return o;
}

struct Got { int block; std::string id; int n; double sr; int bars; double tempo; int pad; int slices; std::string hL, hR; };

static void runCase(Json c) {
  const std::string name(c.str("name"));
  const double sr = c.num("sr"); const Json blocks = c.arr("blocks"); const int nb = (int)c.num("nb"); const Json evs = c.arr("events"); const Json inp = c.obj("input");
  EngineOptions o; o.transport.tempo = c.num("tempo"); o.transport.lpb = 4; o.transport.ticks = 6; o.transport.playing = c.boolean("playing"); o.focus = (int)c.num("focus", 0);   // (M2's tap/ cases: the node's track)
  const int bus = (int)c.num("bus", 1);
  Host host; ChainsEngine e(sr, o, &host);
  if (!e.loadPatch(c.get("patch"))) { CHECK(false, "%s: the patch was refused: %s", name.c_str(), e.lastError().c_str()); return; }
  size_t total = 0; for (int b = 0; b < nb; b++) total += (size_t)blocks.at((size_t)b % blocks.size()).asNum();
  const std::vector<float> inL = signal(total, (uint32_t)inp.num("seedL"), inp.num("ampL")), inR = signal(total, (uint32_t)inp.num("seedR"), inp.num("ampR"));
  uint32_t hOut = 0x811c9dc5u; std::vector<float> outL(total), outR(total); std::vector<Got> got; size_t f = 0;
  for (int b = 0; b < nb; b++) {
    for (size_t k = 0; k < evs.size(); k++) {   // the events of this block, in the golden's order, before it renders
      const Json ev = evs.at(k); if ((int)ev.num("b", -1) != b) continue;
      const Json p = ev.arr("param"); if (p.size() == 3) e.setParam(p.at(0).asStr(), p.at(1).asStr(), p.at(2).asNum());
      const Json t = ev.obj("transport");
      if (t.isObj()) { Transport tr = e.transport(); if (t.get("playing").isBool()) tr.playing = t.boolean("playing"); if (t.get("tempo").isNum()) tr.tempo = t.num("tempo"); e.setTransport(tr); }
    }
    const int n = (int)blocks.at((size_t)b % blocks.size()).asNum();
    e.setTrackInputs(&inL[f], &inR[f], 1); CHECK(e.process(n), "%s: block %d failed", name.c_str(), b);
    std::memcpy(&outL[f], e.bus(bus), sizeof(float) * (size_t)n); std::memcpy(&outR[f], e.busR(bus), sizeof(float) * (size_t)n);
    ResampleTake t;
    while (e.popTake(&t)) { got.push_back({b, t.id, t.n, t.sr, t.bars, t.tempo, t.pad, t.slices, hex(fnv(0x811c9dc5u, t.L, (size_t)t.n)), hex(fnv(0x811c9dc5u, t.R, (size_t)t.n))}); e.releaseTake(t); }
    f += (size_t)n;
  }
  hOut = fnv(hOut, outL.data(), total); hOut = fnv(hOut, outR.data(), total);
  CHECK(hex(hOut) == std::string(c.str("out")), "%s: the pass-through differs (%s, the JS %s)", name.c_str(), hex(hOut).c_str(), std::string(c.str("out")).c_str());
  const Json want = c.arr("takes");
  CHECK(got.size() == want.size(), "%s: %zu takes, the JS %zu", name.c_str(), got.size(), want.size());
  for (size_t i = 0; i < got.size() && i < want.size(); i++) {
    const Json w = want.at(i); const Got& g = got[i];
    CHECK(g.block == (int)w.num("block"), "%s take %zu: in block %d, the JS %d", name.c_str(), i, g.block, (int)w.num("block"));
    CHECK(g.id == std::string(w.str("id")), "%s take %zu: id '%s', the JS '%s'", name.c_str(), i, g.id.c_str(), std::string(w.str("id")).c_str());
    CHECK(g.n == (int)w.num("n"), "%s take %zu: %d samples, the JS %d", name.c_str(), i, g.n, (int)w.num("n"));
    CHECK(g.sr == w.num("sr") && g.tempo == w.num("tempo"), "%s take %zu: sr %.17g tempo %.17g, the JS %.17g %.17g", name.c_str(), i, g.sr, g.tempo, w.num("sr"), w.num("tempo"));
    CHECK(g.bars == (int)w.num("bars") && g.pad == (int)w.num("pad") && g.slices == (int)w.num("slices"), "%s take %zu: bars %d pad %d slices %d, the JS %d %d %d", name.c_str(), i, g.bars, g.pad, g.slices,
          (int)w.num("bars"), (int)w.num("pad"), (int)w.num("slices"));
    CHECK(g.hL == std::string(w.str("hashL")) && g.hR == std::string(w.str("hashR")), "%s take %zu: audio %s / %s, the JS %s / %s", name.c_str(), i, g.hL.c_str(), g.hR.c_str(), std::string(w.str("hashL")).c_str(),
          std::string(w.str("hashR")).c_str());
  }
  std::printf("  %-28s %zu take(s), pass-through %s\n", name.c_str(), got.size(), hex(hOut).c_str());
}

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("usage: test_chains_resample golden/chains_resample.json\n"); return 2; }
  std::string txt; if (!readFile(argv[1], &txt)) { std::printf("FAIL: cannot read %s\n", argv[1]); return 1; }
  JsonDoc d; if (!d.parse(txt)) { std::printf("FAIL: %s is not JSON\n", argv[1]); return 1; }
  const Json cs = d.root().arr("cases"); CHECK(cs.size() >= 19, "the golden has %zu cases", cs.size());
  for (size_t i = 0; i < cs.size(); i++) runCase(cs.at(i));
  std::printf("chains_resample: %zu cases, %d checks, %d failed\n", cs.size(), checks, fails);
  return fails ? 1 : 0;
}
