// TPO on a NORMAL track through the live host (the path the Android app drives; owner, 15 Dec 2026: "TPO does nothing on a normal track").
// A song of one track, 32 rows, a note on every row, TPO 240 on row 7 (FXC index 19) at 120 BPM / 4 LPB: a line lasts 125 ms until row 7 and 62.5 ms after it.
// The step times are read from the ROWS records (f = the step's frame). Also: the same TPO in the master column, a TPO in the second track, and the POS record's bpm10.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "live_common.h"
using namespace lt;

namespace {
// `tpoRow` on track `tpoTrack` (0 or 1: 2 tracks, both with notes) or in the master column (tpoTrack = 32)
std::string songJson(int tpoRow, int tpoVal, int tpoTrack) {
  const int rows = 32;
  auto phrase = [&](bool withTpo, bool master) { std::string s = "[";
    for (int y = 0; y < rows; y++) { s += y ? "," : ""; const bool t = withTpo && y == tpoRow;
      s += std::string("[") + (master ? "-1" : "48") + ",-1,-1,-1,-1,0," + (t ? "19," + std::to_string(tpoVal) : std::string("-1,-1")) + ",-1,-1,-1,-1]"; }
    return s + "]"; };
  const bool onMaster = tpoTrack == 32;
  std::string row = "[0,1"; for (int i = 2; i < 32; i++) row += ",-1"; row += onMaster ? ",2]" : ",-1]";
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[" + row + "],\"chains\":[[[0,0]],[[1,0]],[[2,0]]],\"plen\":[32,32,32],\"insts\":[{\"pad\":0}],\"phrases\":[" +
    phrase(tpoTrack == 0, false) + "," + phrase(tpoTrack == 1, false) + "," + phrase(onMaster, true) + "]}";
  return s;
}
struct Step { int row; double t; };
// run the song; returns the ROWS steps of `track` (bit in `valid`) with their time in seconds
std::vector<Step> steps(const std::string& song, int track, double secs, int cs = 128, double* lastBpm = nullptr, int mode = 0, double republishAt = 0) {
  std::vector<Step> out; Host H(opts()); if (!H.h) std::exit(1);
  PadSet ps; if (H.song(song) != 0 || H.loadPads(ps) != 0) { std::printf("load failed\n"); std::exit(1); }
  int64_t fr = 0; H.run(512, cs, fr);
  thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); po.mode = mode; po.sect = mode == THUNDER_LIVE_MODE_SECT ? 0 : -1; po.phrase = mode == THUNDER_LIVE_MODE_PHRASE ? 0 : -1; po.track = track;
  if (H->play(po) != 0) { std::printf("play failed\n"); std::exit(1); }
  for (int64_t done = 0; done < (int64_t)(secs * SR); done += cs) {
    H.run(cs, cs, fr); H->collect();
    if (republishAt > 0 && done <= (int64_t)(republishAt * SR) && done + cs > (int64_t)(republishAt * SR) && H.song(song, 2) != 0) { std::printf("republish failed\n"); std::exit(1); }
    for (auto& r : H.poll()) {
      if (evType(r) == THUNDER_LIVE_EV_ROWS) { const auto e = evAs<thunder_live_ev_rows>(r); if (!((e.valid >> track) & 1)) continue;
        int idx = 0; for (int t = 0; t < track; t++) if ((e.valid >> t) & 1) idx++;
        thunder_live_ev_rowent ent; std::memcpy(&ent, r.data() + sizeof(thunder_live_ev_rows) + 8 * (size_t)idx, 8);
        out.push_back({ent.step, (double)evF(r) / SR}); }
      else if (evType(r) == THUNDER_LIVE_EV_POS && lastBpm) { *lastBpm = evAs<thunder_live_ev_pos>(r).bpm10 / 10.0; } } }
  H->stop(THUNDER_LIVE_NOW); H.run(1024, cs, fr);
  return out;
}
bool check(const char* what, const std::vector<Step>& st, int tpoRow) {
  if ((int)st.size() < 16) { CHECK(false, "%s: only %zu steps", what, st.size()); return false; }
  bool ok = true;
  for (size_t i = 1; i < st.size() && st[i].row <= 20 && st[i].row > st[i - 1].row; i++) {   // (the TPO row itself lasts its old line: the tempo is taken at the end of the step, as the web's seq-core)
    const double dt = st[i].t - st[i - 1].t, want = (st[i - 1].row > tpoRow ? 60.0 / 240 : 60.0 / 120) / 4;
    if (std::fabs(dt - want) > 0.002) { CHECK(false, "%s: row %d -> %d lasts %.4f s, want %.4f", what, st[i - 1].row, st[i].row, dt, want); ok = false; }
  }
  return ok;
}
}  // namespace

int main() {
  const int cases[][2] = {{0, 7}, {1, 7}, {32, 7}};
  const char* names[] = {"track 0", "track 1 (track 0 has no TPO)", "master column"};
  for (int mode = 0; mode < 3; mode++) for (int c = 0; c < 3; c++) for (int cs : {128, 512, 64}) {
    if (mode && c != 0) continue;   // (section and phrase mode play one phrase of one track: only that track's own TPO is in it)
    char w[96]; std::snprintf(w, sizeof w, "mode %d, TPO on %s, callback %d", mode, names[c], cs);
    double bpm = 0; const auto st = steps(songJson(7, 240, cases[c][0]), 0, 3.0, cs, &bpm, mode);
    check(w, st, 7);
    CHECK(std::fabs(bpm - 240) < 0.2 || c == 99, "%s: the POS record's bpm is %.1f, want 240", w, bpm);
  }
  {   // a song edit while the tempo is 240 (the successor Seq is adopted): the tempo goes on, the steps keep their 62.5 ms
    char w[96]; std::snprintf(w, sizeof w, "TPO on track 0, the song republished at 1.0 s"); double bpm = 0;
    const auto st = steps(songJson(7, 240, 0), 0, 3.0, 128, &bpm, 0, 1.0);
    check(w, st, 7); CHECK(std::fabs(bpm - 240) < 0.2, "%s: bpm %.1f", w, bpm);
  }
  std::printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
