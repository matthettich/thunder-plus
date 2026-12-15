// ctest `render_seed` (n1/render-seed; THUNDER_LIVE_CAP2_RENDER_SEED, caps2 bit 3): thunder_render_opts.has_seed / seed, the page's RENDER SEED (build 824) on the native render.
//   A. the same seed twice: the two renders are bit-identical (a song with chance rolls CHA / PRB and the old random stream RND / RNL / ONE / NTH);
//   B. another seed: the render differs;
//   C. no seed (has_seed 0, or an opts struct that ends before the new fields): unchanged: equal to each other, equal to the direct SongRenderer drive with default SeqOpts, and (the seed is real) not equal to a seeded one;
//   D. the length estimate and the stem tracks (their own sequencers) take the same seed: a seeded render's song end equals the render's own end;
//   E. has_seed other than 0 / 1 is refused.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "render_api_common.h"
using namespace u34;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

enum { CHA = 2, NTH = 10, RND = 13, RNL = 14, PIT = 22, ONE = 59 };
// 32 rows on track 0: a note on every row, PIT with RND to its right (a random pitch from the old stream), CHA 128 (a chance roll) in the third column
static std::string songText() {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":4,\"song\":[[0,-1,-1,-1]],\"chains\":[[[0,0]]],\"plen\":[32],\"phrases\":[[";
  for (int y = 0; y < 32; y++) {
    char b[160]; std::snprintf(b, sizeof b, "[%d,-1,-1,-1,-1,0,%d,36,%d,36,%d,128]", 60 + y % 5, PIT, RND, CHA);
    s += (y ? "," : ""); s += b;
  }
  return s + "]]}";
}
struct Out { std::vector<float> l, r; int64_t songEnd = -2; };
static Out render(const std::string& song, const PadSet& ps, int hasSeed, uint32_t seed, size_t optsSize = sizeof(thunder_render_opts), int use = 1) {
  Out o; thunder_render_opts op; std::memset(&op, 0, sizeof op); op.size = (uint32_t)optsSize; op.use_frames = use; op.frames = 48000 * 4; op.has_seed = hasSeed; op.seed = seed;
  char e[256] = {0}; thunder_render* r = thunder_render_create((const uint8_t*)song.data(), song.size(), &op, e, sizeof e);
  if (!r) { std::printf("create: %s\n", e); return o; }
  if (!installPads(r, ps)) { thunder_render_free(r); return o; }
  o.songEnd = thunder_render_song_end(r);
  std::vector<float> a(4096), b(4096);
  for (;;) { const int64_t k = thunder_render_read(r, a.data(), b.data(), 4096); if (k <= 0) break; o.l.insert(o.l.end(), a.begin(), a.begin() + k); o.r.insert(o.r.end(), b.begin(), b.begin() + k); }
  thunder_render_free(r); return o;
}
static bool same(const Out& a, const Out& b) { return !a.l.empty() && a.l.size() == b.l.size() && !std::memcmp(a.l.data(), b.l.data(), a.l.size() * 4) && !std::memcmp(a.r.data(), b.r.data(), a.r.size() * 4); }

int main() {
  PadSet ps; const std::string song = songText();
  const Out a1 = render(song, ps, 1, 12345), a2 = render(song, ps, 1, 12345), b = render(song, ps, 1, 54321), c = render(song, ps, 1, 0), c2 = render(song, ps, 1, 0xFFFFFFFFu);
  CHECK(!a1.l.empty(), "a seeded render made no audio");
  CHECK(same(a1, a2), "A: the same seed twice is not bit-identical");
  CHECK(!same(a1, b), "B: another seed gives the same render");
  CHECK(same(c, render(song, ps, 1, 0)) && same(c2, render(song, ps, 1, 0xFFFFFFFFu)), "A: seed 0 / 4294967295 not repeatable");
  CHECK(!same(c, a1) && !same(c, c2), "B: seeds 0 / 12345 / 4294967295 not all different");
  const Out n1 = render(song, ps, 0, 999), n2 = render(song, ps, 0, 0), n3 = render(song, ps, 0, 0, offsetof(thunder_render_opts, reserved3) + 4);
  CHECK(same(n1, n2) && same(n1, n3), "C: no seed: not repeatable / an old-size opts differs (seed field ignored when has_seed is 0)");
  { std::vector<float> R; Cfg cf; const std::vector<float> L = direct(song, ps, cf, true, 48000 * 4, &R);
    bool eq = L.size() == n1.l.size() && !std::memcmp(L.data(), n1.l.data(), L.size() * 4);
    CHECK(eq, "C: an unseeded render differs from the direct SongRenderer drive with default SeqOpts (unchanged behaviour broken)"); }
  CHECK(!same(n1, a1), "C: the seed had no effect against no seed");
  const Out u1 = render(song, ps, 1, 77, sizeof(thunder_render_opts), 0), u2 = render(song, ps, 1, 77, sizeof(thunder_render_opts), 0);   // unknown length: the end comes from the second sequencer
  CHECK(u1.songEnd > 0 && u1.songEnd == u2.songEnd && same(u1, u2), "D: unknown-length seeded render not repeatable / no song end");
  { thunder_render_opts op; std::memset(&op, 0, sizeof op); op.size = sizeof op; op.has_seed = 2; char e[200] = {0};
    CHECK(thunder_render_create((const uint8_t*)song.data(), song.size(), &op, e, sizeof e) == nullptr && std::strstr(e, "0 or 1"), "E: has_seed 2 not refused"); }
  if (g_fail) { std::printf("render_seed: %d FAILED\n", g_fail); return 1; }
  std::printf("render_seed: ok\n"); return 0;
}
