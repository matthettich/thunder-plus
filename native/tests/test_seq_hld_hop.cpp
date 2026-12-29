// HOP / GTO ON AN HLD ROW (web audit S8, 28 Dec). An HLD row is read once, so its HOP and GTO were read on the first step of the hold and then forgotten: the hold ended and the track
// went on as if they were not there (PUL, which reads the row again, did jump). The jump is kept from that read and happens when the hold ends. The cases and values of the web's
// tests/hld-hop.test.js; random songs against the page's own sequencer: ctest `seq_extra`, x-hld-*.
#include "seq_mini.h"
using namespace seqmini;
// track 0: two song rows, 4-step phrases; cmds on step 1 of row 0 -> the "row.step" of each step
static std::string steps(const std::vector<Fx>& cmds, int n) {
  std::vector<Row> p0 = rows(4); p0[1].fx = cmds; auto S = songOf({Blk{0, 0, {p0}}, Blk{0, 1, {rows(4)}}});
  SeqVars vars; SeqOpts o; o.sim = true; o.live = true; Seq sq(*S, vars, SeqMode::Song, o); std::string out;
  for (const StepOut& s : stepAll(sq, n)) out += (out.empty() ? "" : " ") + std::to_string(s.pos[0].row) + "." + std::to_string(s.pos[0].step);
  return out; }
static void eq(const std::string& got, const std::string& want, const std::string& what) { check(got == want, what + ": got '" + got + "', want '" + want + "'"); }
int main() {
  // HOP with HLD: the row is held, then the next phrase starts at the HOP row, as with PUL
  const std::string hop = "0.0 0.1 0.1 0.1 1.2 1.3";
  eq(steps({{"HOP", 2}, {"PUL", 3}}, 6), hop, "HOP 02, PUL 03"); eq(steps({{"HOP", 2}, {"HLD", 3}}, 6), hop, "HOP 02, HLD 03"); eq(steps({{"HLD", 3}, {"HOP", 2}}, 6), hop, "HLD 03, HOP 02");
  // GTO with HLD: the row is held, then the track goes on from the GTO row
  const std::string gto = "0.0 0.1 0.1 0.3";
  eq(steps({{"GTO", 3}, {"PUL", 2}}, 4), gto, "GTO 03, PUL 02"); eq(steps({{"GTO", 3}, {"HLD", 2}}, 4), gto, "GTO 03, HLD 02");
  // the jump is not left over for later passes: HOP + HLD with PRB 00 on the HOP, and a plain HLD
  eq(steps({{"HOP", 2}, {"PRB", 0}, {"HLD", 2}}, 6), "0.0 0.1 0.1 0.2 0.3 1.0", "HOP 02 PRB 00, HLD 02"); eq(steps({{"HLD", 2}}, 6), "0.0 0.1 0.1 0.2 0.3 1.0", "HLD 02");
  // a second HLD later in the song does not take the first one's jump: HLD + HOP on row 0, a plain HLD on the step of row 1 it hops to
  { std::vector<Row> p0 = rows(4), p1 = rows(4); p0[1].fx = {{"HLD", 2}, {"HOP", 2}}; p1[2].fx = {{"HLD", 2}}; auto S = songOf({Blk{0, 0, {p0}}, Blk{0, 1, {p1}}});
    SeqVars vars; SeqOpts o; o.sim = true; o.live = true; Seq sq(*S, vars, SeqMode::Song, o); std::string out;
    for (const StepOut& s : stepAll(sq, 9)) out += (out.empty() ? "" : " ") + std::to_string(s.pos[0].row) + "." + std::to_string(s.pos[0].step);
    eq(out, "0.0 0.1 0.1 1.2 1.2 1.3 0.0 0.1 0.1", "HLD + HOP, then a plain HLD where it hops to (values: the web's makeSeq)"); }
  return done();
}
