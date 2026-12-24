// ctest `render_ir`: thunder_render_set_ir, the song's own impulse responses in the offline render (the page's song.irs; the Convolution reverb's "Song IR 1" to "4").
// The Convolve module itself is pinned to the page's JS with Song IRs by ctest `modfx`; here the plumbing is checked:
//   A. a track effect slot (Type Song IR 1, fully wet): the render is what that module, given the same IR, makes of the render without the effect;
//   B. with no IR, with the IR at another index, or after removing it, the reverb passes the dry sound, as before set_ir existed;
//   C. stereo differs from mono, a replaced IR is heard, read block sizes do not matter; D. the same reverb in a chains patch; E. bad arguments and late calls are refused.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include "thunder/render.h"
#include "modfx/modfx.h"

using namespace thunder;
static int g_checks = 0, g_fail = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr int64_t N = 48000;
struct Stereo { std::vector<float> L, R; bool operator==(const Stereo& o) const { return L == o.L && R == o.R; } };
static double maxDiff(const Stereo& a, const Stereo& b) { double d = 0; for (size_t i = 0; i < a.L.size(); i++) d = std::max(d, (double)std::max(std::fabs(a.L[i] - b.L[i]), std::fabs(a.R[i] - b.R[i]))); return d; }

// one row of 16 steps at 120 bpm, a note on step 0
static std::string song(const std::string& extra) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":2,\"song\":[[0,-1]],\"chains\":[[[0,0]]],\"plen\":[16],\"phrases\":[[";
  for (int y = 0; y < 16; y++) s += std::string(y ? "," : "") + "[" + (y == 0 ? "60" : "-1") + ",-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
  return s + "]]" + extra + "}";
}
// bytes: size 100%, decay 10 s, no pre-delay, tone and early 100%, width 100% (170 of 0..150 %), mix fully wet
static const std::string kSlot = ",\"tfx\":[[{\"type\":\"convolve\",\"on\":true,\"type_\":10,\"size\":255,\"decay\":255,\"pre\":0,\"tone\":255,\"early\":255,\"width\":170,\"mix\":255}]]";
static const std::string kChain = ",\"chainOn\":[true],\"chainPatch\":{\"format\":\"chains.patch\",\"modules\":[{\"id\":\"ti\",\"type\":\"trackIn\",\"params\":{\"track\":1}},"
  "{\"id\":\"cv\",\"type\":\"convolve\",\"params\":{\"type\":10,\"mix\":1}},{\"id\":\"co\",\"type\":\"chainOut\",\"params\":{\"track\":1}}],"
  "\"cables\":[{\"from\":[\"ti\",\"out\"],\"to\":[\"cv\",\"in\"]},{\"from\":[\"cv\",\"out\"],\"to\":[\"co\",\"in\"]}]}";

static std::vector<float> noise(int n, uint32_t seed) {
  std::vector<float> v((size_t)n); uint32_t r = seed;
  for (int i = 0; i < n; i++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; v[(size_t)i] = (float)(((double)r / 4294967296.0 - .5) * (1.0 - (double)i / n)); }
  return v;
}
static thunder_render* make(const std::string& js, bool chains) {
  thunder_render_opts o; std::memset(&o, 0, sizeof o); o.size = sizeof o; o.effects = 1; o.chains = chains; o.use_frames = 1; o.frames = N;
  char err[200] = {0};
  thunder_render* r = thunder_render_create((const uint8_t*)js.data(), js.size(), &o, err, sizeof err);
  CHECK(r != nullptr, "create: %s", err);
  if (r) { const std::vector<float> pad = noise(6000, 99); CHECK(thunder_render_set_pad(r, 0, pad.data(), nullptr, 6000, 48000) == 0, "set_pad"); }
  return r;
}
static Stereo readAll(thunder_render* r, int64_t block = N) {
  Stereo s; s.L.assign((size_t)N, 0); s.R.assign((size_t)N, 0);
  for (int64_t at = 0; r && at < N;) { const int64_t k = thunder_render_read(r, s.L.data() + at, s.R.data() + at, std::min(block, N - at)); CHECK(k > 0, "read %lld", (long long)k); if (k <= 0) break; at += k; }
  thunder_render_free(r);
  return s;
}
struct Ir { std::vector<float> L, R; int at = 0; };
static Stereo withIr(const std::string& js, const Ir* ir, bool chains = false, int64_t block = N) {
  thunder_render* r = make(js, chains);
  if (r && ir) CHECK(thunder_render_set_ir(r, ir->at, ir->L.data(), ir->R.empty() ? nullptr : ir->R.data(), (int64_t)ir->L.size(), 48000) == 0, "set_ir");
  return readAll(r, block);
}

// the module of the page's effect, fed the dry render
static Stereo expected(const Stereo& dry, const Ir& ir) {
  modfx::SeedCounter seeds(1); const modfx::Def* def = modfx::find("convolve"); std::unique_ptr<modfx::Module> m = def->make(48000, seeds);
  modfx::SongIR s; s.L = ir.L.data(); s.nL = (int)ir.L.size(); if (!ir.R.empty()) { s.R = ir.R.data(); s.nR = (int)ir.R.size(); } s.sr = 48000; s.id = 1;
  const modfx::SongIR* four[4] = {&s, nullptr, nullptr, nullptr};
  const double p[8] = {10, 1, 10, 0, 1, 1, 1, 1};
  float in[2][128], out[2][128];
  modfx::IO io; io.in[0] = in[0]; io.in[1] = in[1]; io.linked[1] = true; io.out[0] = out[0]; io.out[1] = out[1]; io.p = p;
  modfx::Ctx c; c.sr = 48000; c.tempo = 120; c.irs = four;
  Stereo o = dry;
  for (size_t at = 0; at + 128 <= dry.L.size(); at += 128) {
    std::memcpy(in[0], &dry.L[at], sizeof in[0]); std::memcpy(in[1], &dry.R[at], sizeof in[1]);
    m->run(io, c);
    std::memcpy(&o.L[at], out[0], sizeof out[0]); std::memcpy(&o.R[at], out[1], sizeof out[1]);
  }
  return o;
}

int main() {
  const Ir mono{noise(4000, 1), {}, 0}, stereo{noise(4000, 1), noise(4000, 2), 0}, other{noise(3000, 7), {}, 0};
  Ir second = mono; second.at = 1;
  const std::string fx = song(kSlot);
  const Stereo dry = withIr(song(""), nullptr), none = withIr(fx, nullptr), wet = withIr(fx, &mono), wet2 = withIr(fx, &stereo);
  double peak = 0; for (float v : dry.L) peak = std::max(peak, (double)std::fabs(v));
  CHECK(peak > 0.01, "audible (%g)", peak);
  // A
  CHECK(maxDiff(wet, dry) > 1e-3, "A: the IR is heard (max diff %g)", maxDiff(wet, dry));
  const double e1 = maxDiff(wet, expected(dry, mono)), e2 = maxDiff(wet2, expected(dry, stereo));
  CHECK(e1 <= 2e-6, "A: mono, render vs the module over the dry render: %g", e1);
  CHECK(e2 <= 2e-6, "A: stereo: %g", e2);
  // B
  CHECK(maxDiff(none, dry) <= 1e-9, "B: no IR: the dry sound at full level (max diff %g)", maxDiff(none, dry));
  CHECK(withIr(fx, &second) == none, "B: an IR at another index is not this slot's");
  { thunder_render* r = make(fx, false); CHECK(thunder_render_set_ir(r, 0, mono.L.data(), nullptr, 4000, 48000) == 0 && thunder_render_set_ir(r, 0, nullptr, nullptr, 0, 0) == 0, "set, remove"); CHECK(readAll(r) == none, "B: removed: as never set"); }
  CHECK(withIr(song(""), &mono) == dry, "B: an IR no effect uses changes nothing");
  // C
  CHECK(maxDiff(wet, wet2) > 1e-4, "C: stereo differs from mono (%g)", maxDiff(wet, wet2));
  { thunder_render* r = make(fx, false); CHECK(thunder_render_set_ir(r, 0, other.L.data(), nullptr, 3000, 48000) == 0 && thunder_render_set_ir(r, 0, mono.L.data(), nullptr, 4000, 48000) == 0, "set twice"); CHECK(readAll(r) == wet, "C: the second one is heard"); }
  CHECK(withIr(fx, &mono, false, 333) == wet, "C: read block size");
  // D
  const std::string ch = song(kChain);
  const Stereo cNone = withIr(ch, nullptr, true), cWet = withIr(ch, &mono, true);
  CHECK(maxDiff(cNone, cWet) > 1e-3, "D: chains: the IR is heard (max diff %g)", maxDiff(cNone, cWet));
  CHECK(withIr(ch, &second, true) == cNone, "D: chains: another index is not this module's");
  // E
  { thunder_render* r = make(fx, false); const float* l = mono.L.data(); std::vector<float> bad(8, 0.f); bad[3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(thunder_render_set_ir(nullptr, 0, l, nullptr, 8, 48000) == THUNDER_RENDER_E_ARG, "E: null handle");
    for (int i : {-1, 4}) CHECK(thunder_render_set_ir(r, i, l, nullptr, 8, 48000) == THUNDER_RENDER_E_ARG, "E: index %d", i);
    for (double sr : {0.0, 7999.0, 192001.0, std::nan("")}) CHECK(thunder_render_set_ir(r, 0, l, nullptr, 8, sr) == THUNDER_RENDER_E_ARG, "E: rate %g", sr);
    CHECK(thunder_render_set_ir(r, 0, nullptr, nullptr, 8, 48000) == THUNDER_RENDER_E_ARG, "E: null L");
    CHECK(thunder_render_set_ir(r, 0, l, nullptr, -1, 48000) == THUNDER_RENDER_E_ARG, "E: negative frames");
    CHECK(thunder_render_set_ir(r, 0, l, nullptr, THUNDER_RENDER_MAX_PAD_FRAMES + 1, 48000) == THUNDER_RENDER_E_LIMIT, "E: too long");
    CHECK(thunder_render_set_ir(r, 0, bad.data(), nullptr, 8, 48000) == THUNDER_RENDER_E_ARG, "E: NaN in L");
    CHECK(thunder_render_set_ir(r, 0, l, bad.data(), 8, 48000) == THUNDER_RENDER_E_ARG, "E: NaN in R");
    float a[128], b[128]; CHECK(thunder_render_read(r, a, b, 128) == 128, "read");
    CHECK(thunder_render_set_ir(r, 0, l, nullptr, 8, 48000) == THUNDER_RENDER_E_STATE, "E: after a read");
    thunder_render_free(r); }
  // replaced and freed with the handle (ASan sees it)
  { thunder_render* r = make(fx, false); CHECK(thunder_render_set_ir(r, 3, mono.L.data(), mono.L.data(), 4000, 8000) == 0 && thunder_render_set_ir(r, 3, mono.L.data(), nullptr, 1, 192000) == 0, "extremes"); readAll(r); }
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
