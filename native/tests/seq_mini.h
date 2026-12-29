// Hand-built songs for the sequencer rule tests (test_seq_song_rows, test_seq_lpb_track, test_seq_swing): 120 BPM, 4 lines a beat (a line lasts 0.125 s), one chain per block. The same songs as the web's
// tests/song-row-relay.test.js, lpb-track.test.js and swing-steps.test.js, whose expected values (made with the web's makeSeq) these tests hold.
#ifndef THUNDER_TESTS_SEQ_MINI_H
#define THUNDER_TESTS_SEQ_MINI_H
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "rt/json.h"
#include "seq/seq.h"
#include "song/song.h"

namespace seqmini {
using namespace thunder;
constexpr int LPB = 57, END = 73, DIR = 40, GTO = 95, HLD = 98, MTC = 32;   // command numbers (FXC); the master column
struct Cmd { int step, c, v; };
struct Block { int t, y; std::vector<int> lens; std::vector<Cmd> cmds; bool every; };   // track, song row, the lengths of its chain's phrases, commands on the first of them; a note on every step or on step 0 only

inline int& fails() { static int n = 0; return n; }
inline void check(bool ok, const std::string& what) { if (!ok) { std::printf("FAIL: %s\n", what.c_str()); fails()++; } }
inline std::string str(const std::vector<double>& a) { std::string s = "["; for (double v : a) { char b[40]; std::snprintf(b, sizeof b, "%s%.6g", s.size() > 1 ? "," : "", v); s += b; } return s + "]"; }
inline void same(const std::vector<double>& got, const std::vector<double>& want, const std::string& what) {
  bool ok = got.size() == want.size(); for (size_t i = 0; ok && i < got.size(); i++) if (!(std::fabs(got[i] - want[i]) < 1e-9)) ok = false;
  check(ok, what + ": got " + str(got) + ", want " + str(want)); }

inline std::shared_ptr<const Song> song(const std::vector<Block>& blocks, int swing = 50, int swingB = 2, int dlen = 4) {
  std::map<std::pair<int, int>, int> cell; std::string phrases, chains, plen; int rows = 1, np = 0, nc = 0;
  for (const Block& b : blocks) { cell[{b.y, b.t}] = nc; if (b.y + 1 > rows) rows = b.y + 1; std::string ch;
    for (size_t j = 0; j < b.lens.size(); j++) { std::string ph;
      for (int i = 0; i < b.lens[j]; i++) { int c = -1, v = -1; if (!j) for (const Cmd& q : b.cmds) if (q.step == i) { c = q.c; v = q.v; }
        ph += std::string(i ? "," : "") + "[" + (b.t < MTC && (b.every || !i) ? "48" : "-1") + ",-1,-1,-1,-1,-1," + std::to_string(c) + "," + std::to_string(v) + ",-1,-1,-1,-1]"; }
      phrases += std::string(np ? "," : "") + "[" + ph + "]"; plen += std::string(np ? "," : "") + std::to_string(b.lens[j]); ch += std::string(j ? "," : "") + "[" + std::to_string(np) + ",0]"; np++; }
    chains += std::string(nc ? "," : "") + "[" + ch + "]"; nc++; }
  std::string sg; for (int y = 0; y < rows; y++) { sg += y ? ",[" : "["; for (int t = 0; t <= MTC; t++) { const auto it = cell.find({y, t}); sg += std::string(t ? "," : "") + std::to_string(it == cell.end() ? -1 : it->second); } sg += "]"; }
  const std::string js = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ticks\":6,\"ntr\":8,\"swing\":" + std::to_string(swing) + ",\"swingB\":" + std::to_string(swingB) + ",\"dlen\":" + std::to_string(dlen) +
    ",\"song\":[" + sg + "],\"chains\":[" + chains + "],\"plen\":[" + plen + "],\"phrases\":[" + phrases + "]}";
  auto s = std::make_shared<Song>(); JsonError e; if (!s->load(js.data(), js.size(), &e)) { check(false, std::string("the song does not load: ") + (e.msg ? e.msg : "?")); }
  return s;
}
inline SeqOpts opts(bool live, int row = 0) { SeqOpts o; o.sim = true; o.live = live; o.once = !live; o.row = row; o.track = 0; o.sect = 0; o.phrase = 0; return o; }
inline SeqOpts loop(SeqOpts o, int y0, int y1) { o.once = false; o.hasLoop = true; o.loopY0 = y0; o.loopY1 = y1; return o; }

struct Run { int n = 0; bool alive = false; std::vector<double> note[kSeqTracks], start[kSeqTracks]; };   // steps played, still going, each track's note times and the times its steps begin (s)
inline Run play(const Song& s, SeqMode mode, const SeqOpts& o, int steps) {
  Run r; SeqVars vars; Seq sq(s, vars, mode, o); std::vector<SeqEvent> evs((size_t)kSeqStepEvents); auto st = std::make_unique<SeqStep>();
  for (; r.n < steps && sq.alive(); r.n++) { const int k = sq.step(evs.data(), kSeqStepEvents, st.get());
    for (int t = 0; t < kSeqTracks; t++) if (st->pos[t].valid) r.start[t].push_back(st->t);
    for (int i = 0; i < k; i++) if (evs[(size_t)i].type == SEV_NOTE) r.note[evs[(size_t)i].track].push_back(evs[(size_t)i].t); }
  r.alive = sq.alive(); return r;
}
inline int done() { if (fails()) { std::printf("FAILED (%d)\n", fails()); return 1; } std::printf("PASS\n"); return 0; }
}  // namespace seqmini
#endif
