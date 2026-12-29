// LPB IN A TRACK COLUMN (web audit S6, 28 Dec). The command changed the lines per beat in the middle of the step, so the tracks after it sized that row with the new value and those before it with the old one.
// It counts from the end of the step for every track, as TPO does. The cases and values of the web's tests/lpb-track.test.js; random songs against the page's own sequencer: ctest `seq_extra`, x-relay-lpb.
#include "seq_mini.h"
using namespace seqmini;
using At = std::map<int, std::vector<Cmd>>;   // track: its LPB commands
static void run(const At& at, const std::vector<double>& want, const std::string& what) {
  std::vector<Block> b; for (int t : {0, 1, 2, 3, MTC}) { const auto it = at.find(t); b.push_back(Block{t, 0, {8}, it == at.end() ? std::vector<Cmd>() : it->second, true}); }
  const Run r = play(*song(b, 50, 2, 8), SeqMode::Song, opts(false), 1000);
  for (int t = 0; t < 4; t++) same(r.note[t], want, what + ": track " + std::to_string(t));
}
int main() {
  const std::vector<double> want = {0, 0.125, 0.25, 0.375, 0.4375, 0.5, 0.5625, 0.625};   // LPB 08 on step 2: that step keeps its length, the ones after it are half
  for (int t : {0, 1, 3, MTC}) run({{t, {{2, LPB, 8}}}}, want, "LPB 08 on step 2 of column " + std::to_string(t));
  run({{1, {{2, LPB, 8}}}, {2, {{5, LPB, 0}}}}, {0, 0.125, 0.25, 0.375, 0.4375, 0.5, 0.5625, 0.6875}, "LPB 00 later on another track");
  run({{0, {{2, LPB, 16}}}, {2, {{2, LPB, 8}}}}, want, "two on one step: the last track's counts, for all");
  return done();
}
