// ctest `live_release`: when a HELD live-engine note is let go at the song's end, in the offline render (thunder_render) and in the live host.
//   The song: 97 BPM, SWING 66, one phrase of 8 rows, one note on row 6 with no OFF. Rows come in pairs of 2 lines split 66 / 34, so the last row (7) starts at 7.32 lines and the
//   page's end (walkSong: that row's start plus its line) is 8.32 lines, not the 8 of the grid.
//   (1) default: released at the end of the last step (8.32 lines), the same samples as that frame asked for and not as the start of the last step; a struct that does not reach
//       the field (garbage past its size) and 0 are the same samples;
//   (2) live_release_frame = F: the note rings until F, in OUTPUT frames (with the master chain's latency trimmed too), at any read size; the render is never shorter than F; max_frames cuts;
//   (3) negative: E_ARG;
//   (4) the live host, playing once, is bit for bit the default render, at any call size; the state records and their times are as before (ENDED at the start of the last step,
//       STOPPED 0.3 s later), also when a line is longer than 0.3 s and the release comes after IDLE; a stop before the release still silences the note;
//   (5) the release is booked on the voice sounding at the song's end (a note-off on its node's timeline), so what starts before that time is not let go by it: a new play's note,
//       a hand-played note (on the same node: the off is taken back; another track: another node). A song published in that window leaves the booked release as it is.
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

// one held note at row 0 of track `track` (0 or 1), 40 BPM / LPB 1
std::string early(int track) {
  std::string s = std::string("{\"v\":6,\"bpm\":40,\"lpb\":1,\"ntr\":8,\"song\":[[") + (track ? "-1,0" : "0") + "]],\"chains\":[[[0,0]]],\"plen\":[8],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[";
  for (int r = 0; r < 8; r++) s += std::string(r ? "," : "") + (r == 0 ? "[52,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]" : "[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]");
  return s + "]]}";
}

enum After { kNothing, kPlay0, kPlay1, kHand0, kHand1, kSameSong, kOtherSong };
// The slow song played once; `what` is done 1 s into its last line (ENDED and IDLE are past, the release is 0.5 s ahead). The peak of the half second that starts 2 s after the release.
double afterRelease(After what, std::vector<float>* all = nullptr) {
  const double ln = 1.5; const int64_t start = (int64_t)std::llround(7.32 * ln * SR), end = (int64_t)std::llround(8.32 * ln * SR);
  Host H(opts(THUNDER_LIVE_F_DUMP_STEPS, 4096)); if (!H.h) return -1;
  CHECK(H.song(held(40, 1)) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0, "song, live pad");
  thunder_live_play_opts po = playOpts(0); po.test_once = 1; CHECK(H->play(po) == 0, "play");
  std::vector<float> l, r; int64_t frame = 0; H.run(l, r, (start + 48000) / 128 * 128, 128, frame); H.poll(); H->collect();
  CHECK(frame < end, "still before the release");
  if (what == kPlay0 || what == kPlay1) { thunder_live_play_opts p2 = playOpts(THUNDER_LIVE_NOW); p2.test_once = 1; CHECK(H.song(early(what == kPlay1), 2) == 0 && H->play(p2) == 0, "a new play"); }
  if (what == kHand0 || what == kHand1) CHECK(H->noteOn(what == kHand1, 0, 52, 0.8, -1, -1, 0, THUNDER_LIVE_NOW) == 0, "a hand-played note");
  if (what == kSameSong) CHECK(H.song(held(40, 1), 2) == 0, "the song published again");
  if (what == kOtherSong) CHECK(H.song(early(0), 2) == 0, "another song published, not played");
  H.run(l, r, end + 96000 + 24000 - frame, 128, frame);
  double pk = 0; for (size_t i = (size_t)(end + 96000); i < l.size(); i++) pk = std::max(pk, (double)std::fabs(l[i]));
  if (all) *all = l;
  return pk;
}

}  // namespace

int main() {
  const std::string song = held(97, 4);
  const double line = 60.0 / 97 / 4;
  const int64_t lastRow = (int64_t)std::llround(7.32 * line * SR);   // where the sequencer ends: the start of the last row
  const int64_t songEnd = (int64_t)std::ceil(8.32 * line * SR - 1e-6);

  const Out def = render(song, at(0));
  CHECK(def.len > 0 && std::llabs(def.songEnd - lastRow) <= 1, "length %lld, the sequencer's end %lld (%lld)", (long long)def.len, (long long)def.songEnd, (long long)lastRow);

  // (1) the default
  CHECK(same(render(song, at(songEnd)), def), "the default releases at frame %lld, the last step's start plus its line", (long long)songEnd);
  { const Out x = render(song, at(lastRow)); const int64_t d = firstDiff(def, x); CHECK(d >= lastRow - 64 && d < lastRow + 256, "not at the start of the last step (%lld): first difference %lld", (long long)lastRow, (long long)d); }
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

  // (4) the live host. 97 / 4: a line of 0.155 s. 40 / 1: a line of 1.5 s, so the 0.3 s timer runs out before the release.
  for (int slow = 0; slow < 2; slow++) {
    const std::string s = slow ? held(40, 1) : song; const double ln = slow ? 60.0 / 40 : line;
    const int64_t start = (int64_t)std::llround(7.32 * ln * SR), N = (int64_t)std::llround((8.32 * ln + 1.0) * SR) / 128 * 128;
    thunder_render_opts o = at(0); o.use_frames = 1; o.frames = N; const Out ref = render(s, o);
    for (int cs : {128, 333, 4096}) {
      Host H(opts(THUNDER_LIVE_F_DUMP_STEPS, 4096)); if (!H.h) return 1;   // (the flag test_once needs)
      CHECK(H.song(s) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0, "song, live pad");
      thunder_live_play_opts po = playOpts(0); po.test_once = 1; po.random_seed = 0x2545F491u;
      CHECK(H->play(po) == 0, "play");
      std::vector<float> l, r; int64_t frame = 0, ended = -1, stopped = -1; int rc = 0;
      while (frame < N && !rc) {
        rc = H.run(l, r, std::min<int64_t>(cs, N - frame), cs, frame);
        for (const auto& ev : H.poll()) if (evType(ev) == THUNDER_LIVE_EV_STATE) { const auto e = evAs<thunder_live_ev_state>(ev); if (e.state == THUNDER_LIVE_ST_ENDED) ended = evF(ev); if (e.state == THUNDER_LIVE_ST_STOPPED && e.arg == 1) stopped = evF(ev); }
      }
      size_t bad = 0; for (int64_t i = 0; i < N && i < (int64_t)l.size() && i < (int64_t)ref.l.size(); i++) if (l[(size_t)i] != ref.l[(size_t)i] || r[(size_t)i] != ref.r[(size_t)i]) bad++;
      CHECK(!rc && (int64_t)ref.l.size() == N && (int64_t)l.size() >= N && bad == 0, "line %g s, call size %d: the live host equals the render (%zu differ)", ln, cs, bad);
      CHECK(std::llabs(ended - start) <= 1, "ENDED at the start of the last step (%lld, %lld)", (long long)ended, (long long)start);
      CHECK(stopped - ended >= 14400 - 128 && stopped - ended <= 14400 + 256 && stats(H.h).state == THUNDER_LIVE_STATE_IDLE, "STOPPED 0.3 s later (%lld)", (long long)(stopped - ended));
    }
    // a manual stop between the start of the last step and its end silences the note at once
    Host H(opts(THUNDER_LIVE_F_DUMP_STEPS, 4096)); H.song(s); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr);
    thunder_live_play_opts po = playOpts(0); po.test_once = 1; H->play(po);
    std::vector<float> l, r; int64_t frame = 0; H.run(l, r, (start + 1024) / 128 * 128, 128, frame);
    CHECK(H->stop(THUNDER_LIVE_NOW) == 0, "stop"); H.run(48000, 128, frame); l.clear(); r.clear(); H.run(l, r, 48000, 128, frame);
    double pk = 0; for (float x : l) pk = std::max(pk, (double)std::fabs(x));
    CHECK(pk < 1e-4, "silent a second after the stop (%g)", pk);
  }

  // (5) what happens between the song's end being found and the release
  { std::vector<float> plain, x;
    CHECK(afterRelease(kNothing, &plain) < 1e-4, "the control: the held note is let go and silent");
    for (After what : {kPlay0, kPlay1, kHand0, kHand1}) { const double pk = afterRelease(what); CHECK(pk > 0.01, "case %d: the note started before the release still rings 2 s after it (%g)", (int)what, pk); }
    for (After what : {kSameSong, kOtherSong}) { afterRelease(what, &x); CHECK(x == plain, "case %d: a song published in the window leaves the release as it is", (int)what); }
  }

  std::printf("live_release: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
