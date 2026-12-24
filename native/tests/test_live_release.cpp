// ctest `live_release`: when a HELD live-engine note is let go at the song's end, in the offline render (thunder_render) and in the live host.
//   The song: 97 BPM, SWING 66, one phrase of 8 rows, one note on row 6 with no OFF. Rows come in pairs of 2 lines split 66 / 34, so the last row (7) starts at 7.32 lines and the
//   page's end (walkSong: that row's start plus its line) is 8.32 lines, not the 8 of the grid.
//   (1) default: unchanged by the new field (a struct that does not reach it, garbage past its size, and 0 are the same samples);
//   (2) live_release_frame = F: the note rings until F, in OUTPUT frames (with the master chain's latency trimmed too), at any read size; the render is never shorter than F; max_frames cuts;
//   (3) negative: E_ARG.
#include "live_common.h"

#include <algorithm>

#include "thunder/render.h"

using namespace lt;

namespace {

const char* kBass = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":900}}";

std::string held(int bpm, int lpb) {
  char h[160]; std::snprintf(h, sizeof h, "{\"v\":6,\"bpm\":%d,\"lpb\":%d,\"swing\":66,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[8],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[", bpm, lpb);
  std::string s = h;
  for (int r = 0; r < 8; r++) s += std::string(r ? "," : "") + (r == 6 ? "[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]" : "[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]");
  return s + "]]}";
}

struct Out { std::vector<float> l, r; int64_t len = -1, songEnd = -1; int latency = 0, hit = 0; };

Out render(const std::string& song, thunder_render_opts o, int block = 4096) {
  Out out; char e[256];
  if (!o.size) o.size = (uint32_t)sizeof o;
  thunder_render* r = thunder_render_create((const uint8_t*)song.data(), song.size(), &o, e, sizeof e);
  if (!r) { std::printf("create: %s\n", e); return out; }
  CHECK(thunder_render_set_pad_route(r, 0, THUNDER_RENDER_ROUTE_LIVE) == 0 && thunder_render_set_pad_live(r, 0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0, "live pad");
  out.latency = thunder_render_latency(r); out.songEnd = thunder_render_length_estimate(r);
  std::vector<float> a((size_t)block), b((size_t)block);
  for (;;) { const int64_t k = thunder_render_read(r, a.data(), b.data(), block); if (k <= 0) break; out.l.insert(out.l.end(), a.begin(), a.begin() + k); out.r.insert(out.r.end(), b.begin(), b.begin() + k); }
  thunder_render_stats s; std::memset(&s, 0, sizeof s); s.size = sizeof s; thunder_render_stats_get(r, &s); out.hit = s.hit_limit;
  CHECK(s.notes_live_played == 1, "the live note sounded (%d)", s.notes_live_played);
  out.len = thunder_render_length(r); thunder_render_free(r); return out;
}

thunder_render_opts at(int64_t release) { thunder_render_opts o; std::memset(&o, 0, sizeof o); o.live_release_frame = release; return o; }
bool same(const Out& a, const Out& b) { return a.len == b.len && a.l.size() == b.l.size() && !std::memcmp(a.l.data(), b.l.data(), a.l.size() * 4) && !std::memcmp(a.r.data(), b.r.data(), a.r.size() * 4); }
int64_t firstDiff(const Out& a, const Out& b) { const size_t n = std::min(a.l.size(), b.l.size()); for (size_t i = 0; i < n; i++) if (a.l[i] != b.l[i] || a.r[i] != b.r[i]) return (int64_t)i; return -1; }

}  // namespace

int main() {
  const std::string song = held(97, 4);
  const double line = 60.0 / 97 / 4;
  const int64_t lastRow = (int64_t)std::llround(7.32 * line * SR);   // where the sequencer ends: the start of the last row

  const Out def = render(song, at(0));
  CHECK(def.len > 0 && std::llabs(def.songEnd - lastRow) <= 1, "length %lld, the sequencer's end %lld (%lld)", (long long)def.len, (long long)def.songEnd, (long long)lastRow);

  // (1) the default
  { thunder_render_opts o = at(12345); o.size = (uint32_t)offsetof(thunder_render_opts, live_release_frame);
    CHECK(same(render(song, o), def), "a struct that does not reach the field: the default, whatever lies past it"); }

  // (2) an explicit frame
  const int64_t F = 70000, far = 100000;
  const Out a = render(song, at(F)), b = render(song, at(far));
  const int64_t d = firstDiff(a, b);
  CHECK(d >= F - 64 && d < F + 256, "released at frame %lld: first difference from a later release at %lld", (long long)F, (long long)d);
  CHECK(a.len >= F && b.len >= far && b.len > a.len, "never shorter than the frame (%lld, %lld)", (long long)a.len, (long long)b.len);
  for (int block : {1, 333}) CHECK(same(render(song, at(F), block), a), "read size %d: the same samples", block);
  { thunder_render_opts o = at(F); o.master_chain = 1; thunder_render_opts p = at(far); p.master_chain = 1;
    const Out x = render(song, o), y = render(song, p); const int64_t dx = firstDiff(x, y);
    CHECK(x.latency > 0, "the master chain has a latency (%d)", x.latency);
    CHECK(dx >= F - 64 && dx < F + 256, "with a latency of %d trimmed, still output frame %lld (%lld)", x.latency, (long long)F, (long long)dx); }
  { thunder_render_opts o = at((int64_t)1 << 30); o.max_frames = 60000; const Out c = render(song, o);
    CHECK(c.len == 60000 && c.hit == 1, "max_frames still cuts (%lld, %d)", (long long)c.len, c.hit); }

  // (3) arguments
  { thunder_render_opts o = at(-1); o.size = (uint32_t)sizeof o; char e[256]; CHECK(!thunder_render_create((const uint8_t*)song.data(), song.size(), &o, e, sizeof e) && std::strstr(e, "live_release_frame"), "negative: refused (%s)", e); }

  std::printf("live_release: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
