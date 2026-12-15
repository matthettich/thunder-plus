// LOOP SELECTION AND A SPARSE TRACK (owner, 14 Dec, Windows desktop, native engine): a track with a phrase only every 3rd song row played it on EVERY pass of a loop, because settle()
// searched for the track's own next block. Under a loop every track follows the same rows: a row where it has no block is silent for it (wr + wake()). Same cases as
// tests/loop-sparse-track.test.js (JS). Song: track 0 has a 16-line phrase on rows 0..8, track 1 on rows 0, 3, 6 only (golden/loop_sparse_song.json, made by that test's song()).
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "rt/json.h"
#include "seq/seq.h"
#include "seq/session.h"
#include "song/song.h"

using namespace thunder;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); fails++; } } while (0)

static std::vector<std::vector<int>> run(const std::shared_ptr<const Song>& song, int y0, int y1, int startRow, int steps) {
  SeqOpts o; o.sim = true; o.once = false; o.live = true; o.hasLoop = true; o.loopY0 = y0; o.loopY1 = y1; o.row = startRow;
  SeqVars vars;
  std::shared_ptr<SeqSession> sess = SeqSession::create(SeqMode::Song, o); SnapSlot<SongSnap> slot; SeqRunner runner;   // built the way a PLAY does (the session owns the Song and the Seq)
  if (!sess->publish(slot, song, vars)) { std::printf("FAIL: publish\n"); fails++; return {}; }
  seq_adopt(slot, runner); runner.start(slot.get()->seq.get()); Seq& sq = *runner.seq();
  std::vector<SeqEvent> evs(kSeqStepEvents); SeqStep st;
  std::vector<std::vector<int>> rows(2);   // per track: the song rows in which a note sounded, in order, each row once per visit
  for (int i = 0; i < steps && sq.alive(); i++) {
    const int n = sq.step(evs.data(), kSeqStepEvents, &st);
    for (int k = 0; k < n; k++) if (evs[k].type == SEV_NOTE && evs[k].track < 2) { const int u = evs[k].track, y = st.pos[u].row; if (rows[(size_t)u].empty() || rows[(size_t)u].back() != y || st.pos[u].step == 0) { if (rows[(size_t)u].empty() || rows[(size_t)u].back() != y) rows[(size_t)u].push_back(y); } }
  }
  return rows;
}
int main() {
  std::ifstream f(std::string(THUNDER_ROOT) + "/native/tests/golden/loop_sparse_song.json", std::ios::binary); std::stringstream ss; ss << f.rdbuf(); const std::string js = ss.str();
  if (js.empty()) { std::printf("FAIL: golden/loop_sparse_song.json not found\n"); return 1; }
  std::shared_ptr<Song> song = std::make_shared<Song>(); JsonError je; if (!song->load(js.data(), js.size(), &je, true)) { std::printf("FAIL: song does not load\n"); return 1; }
  { auto r = run(song, 0, 8, 0, 9 * 16 * 3);
    std::vector<int> full, sparse; for (int p = 0; p < 3; p++) for (int y = 0; y < 9; y++) full.push_back(y); for (int p = 0; p < 3; p++) for (int y : {0, 3, 6}) sparse.push_back(y);
    CHECK(r[0] == full, "full track: every row of every pass (%zu visits)", r[0].size());
    CHECK(r[1] == sparse, "sparse track: only rows 0, 3, 6 of each pass (%zu visits)", r[1].size()); }
  { auto r = run(song, 1, 2, 1, 2 * 16 * 3); CHECK(r[1].empty(), "a loop over rows 1-2 holds none of the sparse track's blocks: silent (%zu visits)", r[1].size()); CHECK(r[0].size() >= 4, "the full track loops rows 1-2"); }
  { auto r = run(song, 2, 4, 2, 3 * 16 * 3); bool ok = !r[1].empty(); for (int y : r[1]) if (y != 3) ok = false; CHECK(ok, "loop 2-4: the sparse track plays on row 3 only"); }
  if (fails) { std::printf("%d FAILED\n", fails); return 1; }
  std::printf("ok\n"); return 0;
}
