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
// ---- any phrase rows (test_seq_tpo_beat, test_seq_jmp_cond, test_seq_hld_hop, test_seq_tic_groove, test_seq_chase_state: the web's tests/tpo-beat-clock, jmp-end-conditions, hld-hop,
// tic-groove-tracks and chase-state.test.js). A row: its note (-1 none), its instrument (-1 none) and up to three commands, left to right; a block: a track's chain on a song row.
inline int fxc(const char* name) {
  static const char* const N[] = {"ARP","ARC","CHA","DEL","GRV","GGR","HOP","INS","KIL","OFF","NTH","RET","REP","RND","RNL","PSL","PBN","PVB","SED","TPO","TSP","VOL","PIT","FIN","PLY","STA","PAN","TIC","WOB","FXO","FLX","GAT","RTG",
    "CCA","CCB","CCC","CCD","PGM","BYP","CSL","DIR","MUT","GEN","PRB","FXS","FXV","SCA","SCG","CUT","RES","DEC","FDI","TRM","APN","TVL","TPN","STP","LPB","PDL","ONE","MPB","MAT","CND","NUD","RTV","SLC","XFD","MAC",
    "LK1","LK2","LK3","LK4","PRT","END","JMP","FLY","ATK","REL","TCH","SKP","CHD","KN1","KN2","KN3","KN4","KN5","KN6","KN7","KN8","FLZ","RST","RUP","RDN","MUL","SWP","GTO","SPK","PUL","HLD","RLF"};
  for (int i = 0; i < (int)(sizeof N / sizeof N[0]); i++) if (std::string(N[i]) == name) return i;
  check(false, std::string("no command ") + name); return -1; }
struct Fx { const char* c; int v; };
struct Row { int note = -1, inst = -1; std::vector<Fx> fx; int vel = -1; };
struct Blk { int t, y; std::vector<std::vector<Row>> phrases; };
struct Cfg { int bpm = 120, lpb = 4, ticks = 6, ntr = 8, swing = 50, swingB = 2, dlen = 4; std::string extra; };   // extra: more members of the song object, each led by a comma
inline std::vector<Row> rows(int n, int note = -1) { std::vector<Row> r((size_t)n); for (Row& x : r) x.note = note; return r; }
inline std::shared_ptr<const Song> songOf(const std::vector<Blk>& blocks, const Cfg& g = Cfg()) {
  std::map<std::pair<int, int>, int> cell; std::string phrases, chains, plen; int nrows = 1, np = 0, nc = 0;
  for (const Blk& b : blocks) { cell[{b.y, b.t}] = nc; if (b.y + 1 > nrows) nrows = b.y + 1; std::string ch;
    for (size_t j = 0; j < b.phrases.size(); j++) { std::string ph; const std::vector<Row>& P = b.phrases[j];
      for (size_t i = 0; i < P.size(); i++) { int r[12]; for (int& v : r) v = -1; r[0] = P[i].note; r[4] = P[i].vel; r[5] = P[i].inst;
        for (size_t k = 0; k < P[i].fx.size() && k < 3; k++) { r[6 + 2 * k] = fxc(P[i].fx[k].c); r[7 + 2 * k] = P[i].fx[k].v; }
        ph += i ? ",[" : "["; for (int k = 0; k < 12; k++) ph += (k ? "," : "") + std::to_string(r[k]); ph += "]"; }
      phrases += std::string(np ? "," : "") + "[" + ph + "]"; plen += std::string(np ? "," : "") + std::to_string(P.size()); ch += std::string(j ? "," : "") + "[" + std::to_string(np) + ",0]"; np++; }
    chains += std::string(nc ? "," : "") + "[" + ch + "]"; nc++; }
  std::string sg; for (int y = 0; y < nrows; y++) { sg += y ? ",[" : "["; for (int t = 0; t <= MTC; t++) { const auto it = cell.find({y, t}); sg += std::string(t ? "," : "") + std::to_string(it == cell.end() ? -1 : it->second); } sg += "]"; }
  const std::string js = "{\"v\":6,\"bpm\":" + std::to_string(g.bpm) + ",\"lpb\":" + std::to_string(g.lpb) + ",\"ticks\":" + std::to_string(g.ticks) + ",\"ntr\":" + std::to_string(g.ntr) + ",\"swing\":" + std::to_string(g.swing) +
    ",\"swingB\":" + std::to_string(g.swingB) + ",\"dlen\":" + std::to_string(g.dlen) + ",\"song\":[" + sg + "],\"chains\":[" + chains + "],\"plen\":[" + plen + "],\"phrases\":[" + phrases + "]" + g.extra + "}";
  auto s = std::make_shared<Song>(); JsonError e; if (!s->load(js.data(), js.size(), &e)) { check(false, std::string("the song does not load: ") + (e.msg ? e.msg : "?")); }
  return s;
}
// every step a Seq plays (at most n): its time, events and positions. pre(i): called before step i (a tempo nudge, a hand-over)
struct StepOut { double t = 0; std::vector<SeqEvent> evs; SeqPos pos[kSeqTracks]; };
template <class F> inline std::vector<StepOut> stepAll(Seq& sq, int n, F pre) {
  std::vector<StepOut> out; std::vector<SeqEvent> evs((size_t)kSeqStepEvents); auto st = std::make_unique<SeqStep>();
  for (int i = 0; i < n && sq.alive(); i++) { pre(i); const int k = sq.step(evs.data(), kSeqStepEvents, st.get()); StepOut o; o.t = st->t; o.evs.assign(evs.begin(), evs.begin() + k); for (int t = 0; t < kSeqTracks; t++) o.pos[t] = st->pos[t]; out.push_back(std::move(o)); }
  return out; }
inline std::vector<StepOut> stepAll(Seq& sq, int n) { return stepAll(sq, n, [](int) {}); }
inline std::vector<double> evVals(const std::vector<StepOut>& s, uint8_t type, int track = -1, bool times = false) {   // the v (or t) of every event of a type, in order
  std::vector<double> r; for (const StepOut& o : s) for (const SeqEvent& e : o.evs) if (e.type == type && (track < 0 || e.track == track)) r.push_back(times ? e.t : e.v); return r; }

inline int done() { if (fails()) { std::printf("FAILED (%d)\n", fails()); return 1; } std::printf("PASS\n"); return 0; }
}  // namespace seqmini
#endif
