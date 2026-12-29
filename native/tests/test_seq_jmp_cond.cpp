// JMP / END AND CONDITIONS (web audit S7, 28 Dec). A row's PRB, CND, NTH and CHA decide its JMP / END as they decide its note, with the same seeded rolls (a jump always fired). NTH and
// CND 1ST count the passes through a JMP / END row apart from the track's own counts (the jump starts the track afresh); RST clears them; a PUL / HLD repeat never decides again; a row
// that doesn't jump is read as usual (its roll and counts as if never asked). The cases and values of the web's tests/jmp-end-conditions.test.js, and more from the web's makeSeq
// (marked "makeSeq"); random songs against the page's own sequencer: ctest `seq_extra`, x-jmp-cond-*.
#include "seq_mini.h"
#include "seq/session.h"
using namespace seqmini;
using Cmds = std::map<int, std::vector<Fx>>;
// song rows 0 and 1 on track 0, 4-step phrases with a note on step 0 (48 in row 0, 60 in row 1); cmds on row 0's steps; note: a note on the command rows too
static std::shared_ptr<const Song> js(const Cmds& cmds, bool note = false) {
  std::vector<Row> p0 = rows(4), p1 = rows(4); p0[0].note = 48; p1[0].note = 60;
  for (const auto& q : cmds) { p0[(size_t)q.first].fx = q.second; if (note) p0[(size_t)q.first].note = 50; }
  return songOf({Blk{0, 0, {p0}}, Blk{0, 1, {p1}}}); }
struct Out { std::string rows; int steps = 0, cmdNotes = 0; bool alive = false; };
// the song row of each pass (a step on a phrase's first row), the steps played, the notes played on the command row (row 0, step 2)
static Out playOn(Seq& sq, int steps, Seq* (*next)(Seq&) = nullptr) {
  Out o; Seq* s = &sq; std::vector<SeqEvent> evs((size_t)kSeqStepEvents); auto st = std::make_unique<SeqStep>();
  for (; o.steps < steps && s->alive(); o.steps++) { const int k = s->step(evs.data(), kSeqStepEvents, st.get()); const SeqPos& p = st->pos[0];
    if (p.valid && p.step == 0) o.rows += std::to_string(p.row);
    for (int i = 0; i < k; i++) if (evs[(size_t)i].type == SEV_NOTE && p.valid && p.row == 0 && p.step == 2) o.cmdNotes++;
    if (next) s = next(*s); }
  o.alive = s->alive(); return o; }
static SeqOpts liveOpts(int seed = -1, bool once = false) { SeqOpts o; o.sim = true; o.live = true; o.once = once; if (seed >= 0) { o.hasSeed = true; o.seed = (uint32_t)seed; } return o; }
static Out play(const Cmds& cmds, int steps = 64, int seed = -1, bool note = false, bool once = false) { auto S = js(cmds, note); SeqVars vars; Seq sq(*S, vars, SeqMode::Song, liveOpts(seed, once)); return playOn(sq, steps); }
static bool starts(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
static void eq(const std::string& got, const std::string& want, const std::string& what) { check(got == want, what + ": got '" + got + "', want '" + want + "'"); }
// a hand-over (takeOver) before every step, as an edit while playing makes: the jump counts live in the session and go on
static std::shared_ptr<SeqSession> gSess; static std::shared_ptr<const Song> gSong; static std::vector<std::unique_ptr<SongSnap>> gSnaps;
static Seq* handOver(Seq& cur) { SeqVars vars; std::unique_ptr<SongSnap> n = gSess->make(gSong, vars); gSess->commit(); check(n && n->seq->takeOver(cur), "takeOver"); gSnaps.push_back(std::move(n)); return gSnaps.back()->seq.get(); }
int main() {
  const std::vector<std::pair<std::string, std::vector<Fx>>> CONDS = {{"PRB 00", {{"PRB", 0}}}, {"CHA 00", {{"CHA", 0}}}, {"NTH 22 (second pass only)", {{"NTH", 0x22}}}, {"CND FILL, not held", {{"CND", 0}}}};
  for (const auto& c : CONDS) {
    std::vector<Fx> j = {{"JMP", 0}}, e = {{"END", 0}}; for (const Fx& f : c.second) { j.push_back(f); e.push_back(f); }
    { const Out o = play({{2, j}}); check(starts(o.rows, "01"), "JMP 00 with " + c.first + " does not jump on the first pass: " + o.rows); }
    { const Out o = play({{2, e}}, 8); check(starts(o.rows, "01"), "END with " + c.first + " does not end on the first pass: " + o.rows); } }
  // PRB FF, CHA FF and SPK 01 (note only: the commands always run) still jump; a PRB after another command leaves the jump alone
  for (const std::vector<Fx>& L : std::vector<std::vector<Fx>>{{{"JMP", 0}, {"PRB", 255}}, {{"JMP", 0}, {"CHA", 255}}, {{"JMP", 0}, {"CHA", 0}, {"SPK", 1}}, {{"VOL", 64}, {"PRB", 0}, {"JMP", 0}}, {{"JMP", 0}}}) {
    const Out o = play({{2, L}}); check(starts(o.rows, "0000"), std::string("jumps every pass with ") + L[0].c + " " + L.back().c + ": " + o.rows); }
  // NTH 33 on JMP 00: the passes are counted across the jumps, so it jumps back every third pass
  check(starts(play({{2, {{"JMP", 0}, {"NTH", 0x33}}}}).rows, "010100101001"), "NTH 33 on JMP 00: every third pass");
  eq(play({{2, {{"JMP", 0}, {"NTH", 0x33}}}}).rows, "010100101001010010", "NTH 33 on JMP 00, 64 steps (makeSeq)");
  // "back twice, then on": JMP 00 with NTH 33 and CND 08 (NOT)
  check(starts(play({{2, {{"JMP", 0}, {"NTH", 0x33}, {"CND", 8}}}}).rows, "00010001"), "NTH 33 + CND 08 on JMP 00: back twice, then on");
  // CHA 80 on JMP: the seeded rolls decide, the same every time, and the jump goes with the row's note (when the roll passes the jump goes and the row doesn't play; when it fails, neither)
  { const Out a = play({{2, {{"JMP", 0}, {"CHA", 128}}}}, 200, 7, true), b = play({{2, {{"JMP", 0}, {"CHA", 128}}}}, 200, 7, true);
    check(a.rows == b.rows, "CHA 80, seed 7: the same every time"); check(a.cmdNotes == 0, "CHA 80: the command row's note never plays (" + std::to_string(a.cmdNotes) + ")");
    check(a.rows.find("01") != std::string::npos && a.rows.find("00") != std::string::npos, "CHA 80: it jumps on some passes and not on others");
    eq(a.rows, "0100001000001010100100010000100010101010100000000101000100000101", "CHA 80, seed 7: the passes (makeSeq)"); }
  // more, with the web's makeSeq's values
  eq(play({{0, {{"RST", 0}}}, {2, {{"JMP", 0}, {"NTH", 0x33}}}}).rows, "0101010101010101", "RST on the phrase's first row clears the jump's pass count: NTH 33 never comes round");
  eq(play({{2, {{"JMP", 0}, {"PUL", 3}, {"NTH", 0x22}}}}).rows, "0100100100100100100", "PUL 03 + NTH 22 on JMP 00: the repeats never decide again");
  { const Out o = play({{2, {{"END", 0}, {"NTH", 0x22}}}}); eq(o.rows, "010", "END + NTH 22: ends on the second pass"); check(o.steps == 11 && !o.alive, "END + NTH 22: 11 steps, then over"); }
  eq(play({{2, {{"JMP", 0}, {"CND", 6}}}}).rows, "00101010101010101", "CND 06 (1ST) on JMP 00: only the first pass since PLAY jumps");
  eq(play({{2, {{"JMP", 0}, {"PRB", 128}}}}, 200, 11).rows, "00010000010100101010010001010010010010001010100101010001010", "PRB 80 on JMP 00, seed 11");
  eq(play({{1, {{"SED", 5}}}, {2, {{"JMP", 0}, {"PRB", 100}, {"CND", 3}}}}, 200).rows, "01010001000100101010100101000101010000100010010010101000010", "SED 05 on the row before, PRB 64 + CND 03 (!PRE)");
  { const Out o = play({{2, {{"JMP", 0}, {"CHA", 128}}}}, 200, 7, true, true); eq(o.rows, "01", "CHA 80, seed 7, a render (once): a JMP back ends it"); check(o.steps == 8 && !o.alive, "... after 8 steps"); }
  // (native) a hand-over before every step: the counts of the JMP row live in the session (Cnt::JNth), so NTH 33 still comes round every third pass
  { gSong = js({{2, {{"JMP", 0}, {"NTH", 0x33}}}}); gSess = SeqSession::create(SeqMode::Song, liveOpts()); SeqVars vars; gSnaps.push_back(gSess->make(gSong, vars)); gSess->commit();
    eq(playOn(*gSnaps.back()->seq, 64, handOver).rows, "010100101001010010", "NTH 33 on JMP 00 with a takeOver before every step"); gSnaps.clear(); gSess.reset(); }
  return done();
}
