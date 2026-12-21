// The chip layers (core/src/engine/layer_chips.cpp: nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm, web builds 846-851) against the real ENGINE block of the web app running its own chip WebAssembly modules
// (tools/engine-chip-dump.mjs --golden --web <webRoot> made the committed cases and hashes: engine_chip_cases.json, engine_chip_golden.inc).
//  1. THE GATE: every case rendered natively (renderVoice(v, sr, null, hold), the Nuked cores as shared libraries, ymfm static) gives the SAME SHA-256 of the float32 bytes and the same length as the committed hash of the
//     JS render: BIT-EXACT, no tolerance, on every platform (the Math functions are fdlibm's, the chips are integer machines, the resampler is the wasm's float code in the same order).
//  2. Every chip type of the family is in the cases (the list below), and the layer types are known to the loader.
//   test_engine_chip <engine_chip_cases.json> [name-substring] [--first] [--ref <dir with <name>.f32 from engine-chip-dump.mjs --ref --samples>]
// Reads files only (no writes, no git).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "engine/engine.h"
#include "engine/engine_json.h"
#include "rt/json.h"
#include "sha256.h"
#include "golden/engine_chip_golden.inc"

using namespace thunder;

static bool readFile(const std::string& path, std::string* out) { std::ifstream f(path, std::ios::binary); if (!f) return false; std::stringstream ss; ss << f.rdbuf(); *out = ss.str(); return true; }
static uint32_t bits32(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("FAIL: usage: test_engine_chip <engine_chip_cases.json> [name-substring] [--first] [--ref dir]\n"); return 1; }
  std::string casesPath = argv[1], filter, refDir; bool firstOnly = false;
  for (int i = 2; i < argc; i++) { if (!std::strcmp(argv[i], "--first")) firstOnly = true; else if (!std::strcmp(argv[i], "--ref") && i + 1 < argc) refDir = argv[++i]; else filter = argv[i]; }
  std::string cj; if (!readFile(casesPath, &cj)) { std::printf("FAIL: the cases file is missing: %s\n", casesPath.c_str()); return 1; }
  JsonDoc doc; if (!doc.parse(cj)) { std::printf("FAIL: the cases file does not parse\n"); return 1; }
  eng_init();
  std::map<std::string, std::pair<std::string, long>> gold;
  for (int i = 0; i < kEngineChipGoldenN; i++) gold[kEngineChipGolden[i].name] = {kEngineChipGolden[i].sha256, kEngineChipGolden[i].len};
  Json C = doc.root().arr("cases"); int fails = 0, ran = 0, exact = 0;
  if (!(C.size() == (size_t)kEngineChipGoldenN && C.size() > 0)) { std::printf("FAIL: %zu cases, %d golden rows\n", C.size(), kEngineChipGoldenN); fails++; }
  std::set<std::string> types;   // the layer types the cases cover
  for (size_t ci = 0; ci < C.size(); ci++) {
    Json c = C.at(ci); const std::string name(c.str("name")); if (!filter.empty() && name.find(filter) == std::string::npos) continue;
    Json L = c.arr("L"); for (size_t k = 0; k < L.size(); k++) types.insert(std::string(L.at(k).str("type")));
    const auto g = gold.find(name); ran++;
    EngVoice V; if (!eng_voice_from_json(V, c.obj("v"), L, c.arr("fx"))) { std::printf("%s: loader refused  FAIL\n", name.c_str()); fails++; continue; }
    EngRenderOpts o; o.libFx = false; o.sr = c.num("sr"); o.hold = c.num("hold"); o.bpm = c.num("bpm", 120);
    const size_t bound = eng_render_bound(V, o); std::vector<float> buf(bound + 8, 12345.0f); size_t n = 0;
    const int st = eng_render_voice(V, o, buf.data(), bound, &n);
    if (st != kEngOk || g == gold.end()) { std::printf("%s: status %d, golden %s  FAIL\n", name.c_str(), st, g != gold.end() ? "there" : "missing"); fails++; continue; }
    if (buf[bound] != 12345.0f || buf[bound + 7] != 12345.0f) { std::printf("%s: wrote past the bound  FAIL\n", name.c_str()); fails++; }
    Sha256 h; h.add((const char*)buf.data(), n * 4); const std::string hex = h.hex();
    if (hex == g->second.first && (long)n == g->second.second) { exact++; continue; }
    fails++; std::printf("%-40s DIFFERS from the JS render (len %zu, want %ld)\n", name.c_str(), n, g->second.second);
    std::string f; if (!refDir.empty() && readFile(refDir + "/" + name + ".f32", &f)) { const float* w = (const float*)f.data(); const size_t nw = f.size() / 4; size_t d = 0, first = (size_t)-1;
      for (size_t i = 0; i < (n < nw ? n : nw); i++) if (bits32(buf[i]) != bits32(w[i])) { if (first == (size_t)-1) first = i; d++; }
      if (first != (size_t)-1) std::printf("    %zu of %zu samples differ; first at %zu: got %.9g want %.9g\n", d, nw, first, (double)buf[first], (double)w[first]); }
    if (firstOnly) break;
  }
  if (filter.empty()) {
    static const char* const all[] = {"nkopl", "nkopn2", "nkopm", "ymopl", "ymopll", "ymopn", "ymopm"};
    for (const char* t : all) {
      if (!types.count(t)) { std::printf("FAIL: no case of the layer type %s\n", t); fails++; }
      if (!eng_type_supported(eng_layer_type(t, std::strlen(t)))) { std::printf("FAIL: %s is not a supported layer type\n", t); fails++; }
    }
  }
  //  3. a pitch that is not finite (the JSON reader gives infinity for 1e999; +inf and -inf add up to NaN) plays the lowest pitch: finite output, inside every table (a sanitizer build sees the rest)
  if (filter.empty()) {
    static const char* const all[] = {"nkopl", "nkopn2", "nkopm", "ymopl", "ymopll", "ymopn", "ymopm"};
    static const char* const bad[] = {"\"tune\":1e999", "\"tune\":-1e999", "\"tune\":1e999,\"fine\":-1e999"};
    for (const char* t : all) for (const char* b : bad) {
      const std::string js = std::string("{\"v\":{\"gate\":60,\"len\":0.1},\"L\":[{\"on\":true,\"type\":\"") + t + "\",\"level\":1,\"mode\":\"ADSR\",\"dec\":100,\"sus\":1,\"rel\":50," + b + "}],\"fx\":[]}";
      JsonDoc d; EngVoice V; if (!d.parse(js) || !eng_voice_from_json(V, d.root().obj("v"), d.root().arr("L"), d.root().arr("fx"))) { std::printf("FAIL: %s {%s}: not loaded\n", t, b); fails++; continue; }
      EngRenderOpts o; o.libFx = false; o.sr = 48000; o.hold = 0.05; o.bpm = 120;
      const size_t bound = eng_render_bound(V, o); std::vector<float> buf(bound + 8, 0.0f); size_t n = 0; const int st = eng_render_voice(V, o, buf.data(), bound, &n);
      bool fin = true; for (size_t i = 0; i < n; i++) if (!std::isfinite(buf[i])) fin = false;
      if (st != kEngOk || !n || !fin) { std::printf("FAIL: %s {%s}: status %d, %zu samples, finite %d\n", t, b, st, n, (int)fin); fails++; }
    }
  }
  std::printf("engine chip: %d of %d cases bit-exact against the JS render (the web app's chip wasm modules); %d failed\n", exact, ran, fails);
  if (exact != ran) fails++;
  if (!fails) std::printf("PASS test_engine_chip\n");
  return fails ? 1 : 0;
}
