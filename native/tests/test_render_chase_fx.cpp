// ctest `render_chase_fx`: RENDER FROM a middle song row chases the effect commands of the rows above it (index.html:26889 `chaseEvs(S.renderFrom, seq.time)`), as native PLAY does (live_chase_fx).
// The expected output is built by hand, as the page's chase defines it: "the commands above the start row are in force at the start", i.e. a render from row 2 of a song whose FLX sits on
// row 0 (or 1) is the render from row 2 of the same song with that FLX written on row 2's first step. One Flex effect on track 0; 16-step phrases at 120 bpm / 4 lpb (2 s a row); FLX is command 30.
//   A. FLX 05 on row 0: the render from row 2 equals the one with FLX 05 on row 2 itself, and differs from one with no FLX at all (the effect is audible, the chase is not a no-op);
//   B. FLX 05 on row 0, FLX 09 on row 1: from row 2 the later command wins (equals "FLX 09 on row 2"); from row 1 row 1's own command applies (equals "FLX 09 on row 1");
//   C. a render from row 0 is unchanged (its own commands only);
//   F. (22 Dec) FXS 12 + FXV 20 (the Flex slot's second setting) on row 0, FLX 05 on row 2: the render from row 2 equals the one with the FXS + FXV written on row 2's first step, and differs from one without them;
//   E. the C API (thunder_render_create / read, effects on) equals the direct drive for a render from a middle row with a command above it.
#include <cstdio>
#include <string>
#include <vector>
#include <cmath>
#include <cstring>
#define private public
#define protected public
#include "render/render.h"
#include "fx/fxbank.h"
#undef private
#undef protected
#include "render_api_common.h"
using namespace u34;

static int g_checks = 0, g_fail = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr int FLX = 30;
static std::string phrase(int cmd, int val) {   // 16 steps, a note every 4th; step 0 carries the command (cmd < 0: none)
  std::string s = "[";
  for (int y = 0; y < 16; y++) {
    s += y ? "," : "";
    const int note = y % 4 == 0 ? 60 + y / 4 : -1;
    if (y == 0 && cmd >= 0) s += "[" + std::to_string(note) + ",-1,-1,-1,-1,0," + std::to_string(cmd) + "," + std::to_string(val) + ",-1,-1,-1,-1]";
    else s += "[" + std::to_string(note) + ",-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
  }
  return s + "]";
}
// rows 0..3 play phrases a0..a3 (each 16 steps); `from` is RENDER FROM. v[i]: FLX value on row i's first step (< 0: none)
static std::string songText(int v0, int v1, int v2, int from) {
  const int v[3] = {v0, v1, v2};
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":2,\"renderFrom\":" + std::to_string(from) + ",\"song\":[[0,-1],[1,-1],[2,-1]],\"chains\":[[[0,0]],[[1,0]],[[2,0]]],\"plen\":[16,16,16],\"tfx\":[[{\"type\":\"flex\",\"on\":true}]],\"phrases\":[";
  for (int i = 0; i < 3; i++) s += (i ? "," : "") + phrase(v[i] >= 0 ? FLX : -1, v[i]);
  return s + "]}";
}
static double maxDiff(const std::vector<float>& a, const std::vector<float>& b) {
  if (a.size() != b.size()) return 1e9;
  double m = 0; for (size_t i = 0; i < a.size(); i++) m = std::max(m, (double)std::fabs(a[i] - b[i])); return m;
}
static std::vector<float> rend(const std::string& text, const PadSet& ps, int64_t N) {
  std::vector<float> R; Cfg c; c.fx = true; return direct(text, ps, c, true, N, &R);
}

int main() {
  PadSet ps; const int64_t N = 48000 * 3;   // 3 s: a row and a half of the start row
  double peak = 0;
  // A
  { const auto chased = rend(songText(5, -1, -1, 2), ps, N), own = rend(songText(-1, -1, 5, 2), ps, N), none = rend(songText(-1, -1, -1, 2), ps, N);
    for (float x : chased) peak = std::max(peak, (double)std::fabs(x));
    CHECK(peak > 0.01, "A: the render is not silent (peak %g)", peak);
    CHECK(maxDiff(chased, own) == 0, "A: FLX 05 on row 0, render from row 2, equals FLX 05 on row 2 itself (max diff %g)", maxDiff(chased, own));
    CHECK(maxDiff(chased, none) > 1e-4, "A: and differs from a render with no FLX (the chase is not a no-op; max diff %g)", maxDiff(chased, none)); }
  // B
  { const auto c2 = rend(songText(5, 9, -1, 2), ps, N), o2 = rend(songText(-1, -1, 9, 2), ps, N), o5 = rend(songText(-1, -1, 5, 2), ps, N);
    CHECK(maxDiff(c2, o2) == 0, "B: from row 2 the later FLX 09 wins (max diff %g)", maxDiff(c2, o2));
    CHECK(maxDiff(o2, o5) > 1e-4, "B: 05 and 09 sound different, so the check above can tell them apart (%g)", maxDiff(o2, o5));
    const auto c1 = rend(songText(5, 9, -1, 1), ps, N), o1 = rend(songText(-1, 9, -1, 1), ps, N);
    CHECK(maxDiff(c1, o1) == 0, "B: from row 1 row 1's own FLX 09 applies (max diff %g)", maxDiff(c1, o1)); }
  // C
  { const auto a = rend(songText(5, -1, -1, 0), ps, N), b = rend(songText(5, -1, -1, 0), ps, N);
    CHECK(maxDiff(a, b) == 0, "C: a render from row 0 is repeatable");
    const auto n0 = rend(songText(-1, 9, -1, 0), ps, N);
    CHECK(maxDiff(a, n0) > 1e-4, "C: from row 0 only its own commands play (FLX 05 at the start, not row 1's 09)"); }
  // F: FXS (44) + FXV (45) above the start row
  { auto with = [&](int row) { std::string t = songText(-1, -1, 5, 2); const std::string cmd = ",-1,-1,-1,-1,0,", fv = "44,18,45,32";
      size_t at = 0; const size_t ph = t.find("\"phrases\":["); for (int i = 0; i <= row; i++) at = t.find("[[60" + cmd, i ? at + 1 : ph);   // the first step of phrase `row`
      if (row < 0 || at == std::string::npos) return t;
      const size_t c = at + 4 + cmd.size(), e = t.find(']', c);   // its six command cells
      t.replace(c, e - c, row == 2 ? "30,5," + fv : fv + ",-1,-1"); return t; };
    const auto chased = rend(with(0), ps, N), own = rend(with(2), ps, N), none = rend(with(-1), ps, N);
    CHECK(maxDiff(chased, own) == 0, "F: FXS + FXV on row 0, render from row 2, equals FXS + FXV on row 2 itself (max diff %g)", maxDiff(chased, own));
    CHECK(maxDiff(chased, none) > 1e-4, "F: and differs from a render without them (max diff %g)", maxDiff(chased, none)); }
  // E: the API (create -> read) matches the direct drive for a render from a middle row with a command above it
  { const std::string text = songText(5, -1, -1, 2); Cfg c; c.fx = true;
    thunder_render* r = makeApi(text, ps, c, true, N);
    CHECK(r != nullptr, "E: thunder_render_create");
    if (r) { std::vector<float> l((size_t)N), rr((size_t)N);
      int64_t got = thunder_render_read(r, l.data(), rr.data(), N); CHECK(got == N, "E: read %lld", (long long)got);
      thunder_render_free(r);
      CHECK(maxDiff(l, rend(text, ps, N)) == 0, "E: the C API render equals the direct drive (max diff %g)", maxDiff(l, rend(text, ps, N))); } }
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
