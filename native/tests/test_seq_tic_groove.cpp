// TIC UNDER A GROOVE, ON EVERY TRACK (web audit F4, 29 Dec). TIC was read inside the track loop, so under a groove (counted in ticks) the tracks read before the one with TIC sized
// their row with the old ticks and ran offset from the rest until the song wrapped. It is read for all the rows due now before any track is sized, and before GGR (whose 0 nibble
// is the ticks). The cases and values of the web's tests/tic-groove-tracks.test.js; random songs against the page's own sequencer: ctest `seq_extra`, x-tic-*.
#include "seq_mini.h"
using namespace seqmini;
struct C4 { int t, y; const char* c; int v; };
// tracks 0-3 (and the master column) with one 8-step phrase each, a note on every step. 120 BPM, LPB 4, 6 ticks: a tick is 1/48 s
static std::vector<std::vector<double>> times(const std::vector<C4>& cmds) {
  std::vector<Blk> b; for (int t : {0, 1, 2, 3, MTC}) { std::vector<Row> p = rows(8, t < MTC ? 48 : -1); for (const C4& q : cmds) if (q.t == t) p[(size_t)q.y].fx.push_back(Fx{q.c, q.v}); b.push_back(Blk{t, 0, {p}}); }
  Cfg g; g.dlen = 8; auto S = songOf(b, g); SeqVars vars; SeqOpts o; o.sim = true; o.once = true; Seq sq(*S, vars, SeqMode::Song, o); const auto out = stepAll(sq, 1000);
  std::vector<std::vector<double>> r(4); for (int t = 0; t < 4; t++) for (double v : evVals(out, SEV_NOTE, t, true)) r[(size_t)t].push_back(std::round(v * 1e5) / 1e5);
  return r; }
static std::vector<double> at(const std::vector<int>& durs) { std::vector<double> a = {0}; double s = 0; for (int d : durs) { s += d; a.push_back(s); } for (double& v : a) v = std::round(v / 48 * 1e5) / 1e5; return a; }
int main() {
  for (int t : {0, 3, MTC}) {   // TIC 0C on step 2 under a groove 8 / 4: from step 2 a line holds 12 ticks, so the same ticks last half as long; every track has the same step times
    const auto out = times({{0, 0, "GGR", 0x84}, {t, 2, "TIC", 12}}); const std::string w = "TIC 0C on step 2 of " + (t == MTC ? std::string("the master column") : "track " + std::to_string(t));
    for (int u = 0; u < 4; u++) same(out[(size_t)u], at({8, 4, 4, 2, 4, 2, 4}), w + ", track " + std::to_string(u)); }
  { const auto out = times({{0, 2, "GGR", 0x80}, {3, 2, "TIC", 12}});   // a GGR with a 0 nibble on the TIC's own step takes the new ticks, on every track: steps 0-1 straight, then 8 and 12 of 12 a line
    for (int u = 0; u < 4; u++) same(out[(size_t)u], at({6, 6, 4, 6, 4, 6, 4}), "GGR 80 and TIC 0C on step 2, track " + std::to_string(u)); }
  { const auto out = times({{0, 0, "GGR", 0x84}, {1, 2, "TIC", 12}, {3, 2, "TIC", 3}});   // two TICs on one step: the last track's counts, for all (values: the web's makeSeq)
    for (int u = 0; u < 4; u++) same(out[(size_t)u], at({8, 4, 16, 8, 16, 8, 16}), "TIC 0C and TIC 03 on step 2, track " + std::to_string(u)); }
  return done();
}
