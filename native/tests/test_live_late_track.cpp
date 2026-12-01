// ctest `live_late_track`: a track that is empty at the top of the song and first has a block on a later song row plays from that row in the LIVE host's PLAY
// (the owner's Electro131: tracks 10 and 11 were silent on Android). The page's live play wakes such tracks (core/seq-core.js:394 wakeOk = song && (once || o.live));
// the live host's Seq runs with live = false, so before SeqOpts::wake it never woke them.
//   2 tracks, 16-line phrases at 120 bpm / 4 lpb (2 s per song row). Late song: track 1 empty on song rows 0 and 1, plays chain 0 from row 2 (4.0 s = frame 192000).
//   1. the live host's output equals the offline renderer's (once, which always woke tracks) bit for bit over 6 s;
//   2. it differs from the control (track 1 never plays) from frame 192000 on and not before, i.e. the late track fires at its row;
//   3. a PLAY started from row 2 gives the same notes from its first frame (the control that always worked).
#include "live_common.h"

#include "render/render.h"

using namespace lt;

static std::string songText(const char* rows) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":2,\"song\":[";
  s += rows; s += "],\"chains\":[[[0,0]]],\"plen\":[16],\"phrases\":[[";
  for (int y = 0; y < 32; y++) { s += y ? "," : ""; s += y % 4 == 0 && y < 16 ? "[60,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]" : "[-1,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]"; }
  s += "]]}"; return s;
}

int main() {
  const std::string late = songText("[0,-1],[0,-1],[0,0],[0,0]"), ctrl = songText("[0,-1],[0,-1],[0,-1],[0,-1]");
  PadSet ps; static RenderPads rp; fillRenderPads(rp, ps);
  const int64_t N = (int64_t)(SR * 6), LATE = (int64_t)(SR * 4);

  auto live = [&](const std::string& text, int row, std::vector<float>& l, std::vector<float>& r, int* played) {
    Host H(opts(0, 4096)); if (!H.h) { g_fail++; return; }
    CHECK(H.song(text) == 0, "song_publish"); CHECK(H.loadPads(ps) == 0, "pads");
    thunder_live_play_opts po = playOpts(0); po.row = row; CHECK(H->play(po) == 0, "play");
    int64_t frame = 0; CHECK(H.run(l, r, N, 480, frame) == 0, "process"); if (played) *played = stats(H.h).notes_played;
  };
  auto render = [&](const std::string& text, std::vector<float>& l, std::vector<float>& r) {
    Song song; JsonError je; if (!song.load(text.data(), text.size(), &je, true)) { std::printf("FAIL: song does not load\n"); g_fail++; return; }
    SeqVars vars; SeqOpts so; so.once = true; so.wake = false; so.randomSeed = 0x2545F491u;
    SongRenderer R(song, vars, rp, SR, 512, so, 64); l.assign((size_t)N, 0); r.assign((size_t)N, 0); R.block(l.data(), r.data(), (int)N);
  };
  std::vector<float> aL, aR, cL, cR, rL, rR; int aN = 0, cN = 0;
  live(late, 0, aL, aR, &aN); live(ctrl, 0, cL, cR, &cN); render(late, rL, rR);
  CHECK(aL.size() == (size_t)N && cL.size() == (size_t)N, "ran the whole length");
  size_t bad = 0; for (int64_t i = 0; i < N; i++) if (std::memcmp(&aL[(size_t)i], &rL[(size_t)i], 4) || std::memcmp(&aR[(size_t)i], &rR[(size_t)i], 4)) bad++;
  CHECK(bad == 0, "the live host's late-track song equals the offline render bit for bit (%zu samples differ)", bad);
  int64_t firstDiff = -1; for (int64_t i = 0; i < N; i++) if (aL[(size_t)i] != cL[(size_t)i] || aR[(size_t)i] != cR[(size_t)i]) { firstDiff = i; break; }
  CHECK(firstDiff >= LATE && firstDiff < LATE + 64, "the late track first sounds at frame %lld (row 2 starts at %lld)", (long long)firstDiff, (long long)LATE);
  CHECK(aN > cN, "notes played: late song %d, control (track 1 silent) %d", aN, cN);
  // a PLAY from row 2: both tracks at once (never needed the wake)
  std::vector<float> bL, bR; int bN = 0; live(late, 2, bL, bR, &bN);
  double pk = 0; for (int64_t i = 0; i < 4800; i++) pk = std::max(pk, (double)std::fabs(bL[(size_t)i]));
  CHECK(pk > 0.01, "PLAY from row 2 sounds at once (peak %g)", pk);
  std::printf("late-track: first diff frame %lld, notes %d vs control %d, from row 2: %d notes, %d checks\n", (long long)firstDiff, aN, cN, bN, g_checks);
  std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail); return g_fail ? 1 : 0;
}
