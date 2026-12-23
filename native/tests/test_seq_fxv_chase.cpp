// ctest `seq_fxv_chase`: a song started below the top carries over what the FXS / FXV commands of the rows above left (22 Dec; the page's chaseEvs + makeSeq o.fx0 / fxIn / fxOut,
// tests/fxv-chase.test.js). The silent run from the top hands its sequencer's FXS selections and last FXV values (seq_chase_fx's SeqFx0) to the Seq that starts at the row: that Seq starts
// with the selection and the sweep starts, and its first step sends each value (SEV_FXP) ahead of its own events. The yardstick: from row N on, what every moved effect setting is set to
// is what a play from the top has there. Hand-built songs: one 4-step phrase a song row and track, 120 bpm / 4 lpb (a step 0.125 s, a row 0.5 s); FXS is command 44, FXV 45, SWP 94, NTH 10, JMP 74.
// (The same against the page's own sequencer, with random commands: ctest `seq_extra`, the x-fxv cases.)
//   A. FXS 23 + FXV 80 on row 0, FXV 40 on row 1, FXV C0 alone on row 3: from row 2 the first step sends slot 2 setting 3 = 40, and row 3's FXV moves the same setting (not slot 1 setting 1);
//   B. two tracks and the master column, several slots: the yardstick from every row; the first step's values come by track, slot, setting;
//   C. SWP: the first FXV after the start glides from the carried-over value; an FXV with SWP on the start row itself is not counted by the chase (it glides too);
//   D. a row NTH skips is not carried over; from the top (JMP included) and for a song with no FXS / FXV nothing is handed over and no event changes with or without it;
//   E. fxIn is ignored from the top; a session's successor made before the first step still sends the values (takeOver), one made after does not send them again.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include "seq/seq.h"
#include "seq/session.h"
#include "song/song.h"
using namespace thunder;

static int g_checks = 0, g_fail = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr int FXS = 44, FXV = 45, SWP = 94, NTH = 10, JMP = 74, MTC = 32;
struct Cmd { int track, row, line, c1, v1, c2, v2; };   // up to two commands on one phrase line
// `rows` song rows; each track of `tracks` (32: the master column) has its own 4-step phrase on every row, a note on its first step
static std::string songText(int rows, const std::vector<int>& tracks, const std::vector<Cmd>& cmds, const std::vector<std::pair<int, int>>& gaps = {}, const std::vector<std::pair<int, int>>& mutes = {}) {   // gaps / mutes: (track, row)
  std::string song = "[", chains = "[", phrases = "[", plen = "["; int id = 0;
  std::vector<std::vector<int>> cell((size_t)rows, std::vector<int>(33, -1));
  for (int t : tracks) for (int y = 0; y < rows; y++) {
    cell[(size_t)y][(size_t)t] = id; phrases += id ? ",[" : "[";
    for (int i = 0; i < 4; i++) { int f[6] = {-1, -1, -1, -1, -1, -1};
      for (const Cmd& c : cmds) if (c.track == t && c.row == y && c.line == i) { f[0] = c.c1; f[1] = c.v1; f[2] = c.c2; f[3] = c.v2; }
      phrases += std::string(i ? "," : "") + "[" + (i == 0 && t != MTC ? "60" : "-1") + ",-1,-1,-1,-1,0";
      for (int k = 0; k < 6; k++) phrases += "," + std::to_string(f[k]);
      phrases += "]"; }
    phrases += "]"; chains += std::string(id ? "," : "") + "[[" + std::to_string(id) + ",0]]"; plen += std::string(id ? "," : "") + "4"; id++; }
  for (const auto& g : gaps) cell[(size_t)g.second][(size_t)g.first] = -1;
  std::vector<int> mu((size_t)rows, 0); for (const auto& m : mutes) mu[(size_t)m.second] |= 1 << m.first;
  std::string smute = "["; for (int y = 0; y < rows; y++) smute += (y ? "," : "") + std::to_string(mu[(size_t)y]);
  for (int y = 0; y < rows; y++) { song += y ? ",[" : "["; for (int t = 0; t < 33; t++) song += (t ? "," : "") + std::to_string(cell[(size_t)y][(size_t)t]); song += "]"; }
  return "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":" + song + "],\"chains\":" + chains + "],\"plen\":" + plen + "],\"smute\":" + smute + "],\"phrases\":" + phrases + "]}";
}
static std::shared_ptr<const Song> load(const std::string& text) {
  auto s = std::make_shared<Song>(); JsonError je; if (!s->load(text.data(), text.size(), &je)) { std::printf("FAIL: the song does not load: %s\n", je.msg ? je.msg : "?"); g_fail++; return nullptr; }
  return s;
}
struct Ev { double t; int track, slot, pi; double v; };
struct Run { std::vector<double> stepT; std::vector<int> stepRow; std::vector<Ev> fxp; std::vector<std::string> all; uint64_t dropped = 0; };
static int minRow(const SeqStep& st) { int mn = -1; for (int t = 0; t < kSeqTracks; t++) if (st.pos[t].valid && st.pos[t].row >= 0) mn = mn < 0 ? st.pos[t].row : std::min(mn, st.pos[t].row); return mn; }
static Run drive(Seq& sq, int maxSteps = 400) {
  Run r; std::vector<SeqEvent> evs(4096); auto st = std::make_unique<SeqStep>();
  for (int n = 0; sq.alive() && n < maxSteps; n++) { const int k = sq.step(evs.data(), 4096, st.get()); r.stepT.push_back(st->t); r.stepRow.push_back(minRow(*st));
    for (int i = 0; i < k; i++) { const SeqEvent& e = evs[(size_t)i]; char b[160]; std::snprintf(b, sizeof b, "%d %.9f %d %d %d %.6f", (int)e.type, e.t, e.track, e.slot, e.pi, e.v); r.all.push_back(b);
      if (e.type == SEV_FXP) r.fxp.push_back(Ev{e.t, e.track, e.slot, e.pi, e.v}); } }
  r.dropped = sq.dropped(); return r;
}
static SeqOpts opts(int row, bool once = true) { SeqOpts o; o.row = row; o.once = once; o.sim = true; return o; }
// a start at `row` as the hosts make it: the chase first, then the Seq with what it found
static Run mid(const Song& S, int row, std::shared_ptr<SeqFx0>* fxOut = nullptr, std::vector<SeqEvent>* chase = nullptr) {
  SeqVars vars; auto fx = std::make_shared<SeqFx0>(); std::vector<SeqEvent> ch; seq_chase_fx(S, vars, row, 0.0, ch, nullptr, fx.get());
  SeqOpts o = opts(row); if (fx->any) o.fx0 = fx;
  if (fxOut) *fxOut = fx; if (chase) *chase = ch;
  Seq sq(S, vars, SeqMode::Song, o); return drive(sq);
}
typedef std::map<std::tuple<int, int, int>, double> State;
static State stateAt(const std::vector<Ev>& evs, double T) { State m; for (const Ev& e : evs) if (e.t <= T + 1e-9) m[std::make_tuple(e.track, e.slot, e.pi)] = e.v; return m; }
static void yardstick(const Song& S, int row, const char* what) {
  SeqVars vars; Seq top(S, vars, SeqMode::Song, opts(0)); const Run A = drive(top), B = mid(S, row);
  size_t i0 = 0; while (i0 < A.stepRow.size() && A.stepRow[i0] < row) i0++;
  CHECK(!B.stepT.empty() && A.stepT.size() - i0 == B.stepT.size(), "%s, row %d: the same steps from the row on (%zu, %zu)", what, row, A.stepT.size() - i0, B.stepT.size());
  if (i0 >= A.stepT.size()) return;
  const double t0 = A.stepT[i0]; int bad = 0;
  for (size_t i = 0; i < B.stepT.size(); i++) for (double d : {0.0, 0.03, 0.06, 0.1}) if (stateAt(B.fxp, B.stepT[i] + d) != stateAt(A.fxp, t0 + B.stepT[i] + d)) bad++;
  CHECK(bad == 0, "%s, row %d: the effect settings are where a play from the top has them (%d probes differ)", what, row, bad);
  CHECK(A.dropped == 0 && B.dropped == 0, "%s: no event dropped", what);
}

// ... and the very events after the hand-over's own (review of #980: the value sent and the sweep start are carried apart)
static void events(const Song& S, int row, const char* what) {
  yardstick(S, row, what); SeqVars vars; Seq top(S, vars, SeqMode::Song, opts(0)); std::shared_ptr<SeqFx0> fx; const Run A = drive(top), B = mid(S, row, &fx);
  size_t i0 = 0; while (i0 < A.stepRow.size() && A.stepRow[i0] < row) i0++; if (i0 >= A.stepT.size()) return; const double t0 = A.stepT[i0]; size_t nc = 0;
  if (fx->any) for (int t = 0; t < kSeqTracks; t++) for (int s = 0; s < 16; s++) for (int p = 0; p < 16; p++) nc += fx->fxvv[t][s][p] >= 0;
  std::vector<Ev> want, got; for (const Ev& e : A.fxp) if (e.t >= t0 - 1e-9) want.push_back(e); for (size_t i = nc; i < B.fxp.size(); i++) got.push_back(B.fxp[i]);
  bool eq = want.size() == got.size(); for (size_t i = 0; eq && i < got.size(); i++) eq = std::fabs(want[i].t - t0 - got[i].t) < 1e-9 && want[i].track == got[i].track && want[i].slot == got[i].slot && want[i].pi == got[i].pi && want[i].v == got[i].v;
  CHECK(eq, "%s, row %d: the FXV events after the hand-over are those of a play from the top (%zu, %zu)", what, row, got.size(), want.size());
}

int main() {
  SeqVars vars;
  { // A
    auto S = load(songText(6, {1}, {{1, 0, 0, FXS, 0x23, FXV, 0x80}, {1, 1, 2, FXV, 0x40, -1, -1}, {1, 3, 1, FXV, 0xC0, -1, -1}})); if (!S) return 1;
    std::shared_ptr<SeqFx0> fx; std::vector<SeqEvent> ch; const Run B = mid(*S, 2, &fx, &ch);
    CHECK(fx->any && fx->hasFxs[1] && fx->fxsS[1] == 1 && fx->fxsP[1] == 2 && fx->fxvv[1][1][2] == 0x40, "A: the chase hands over the selection (slot 2, setting 3) and the value 40");
    bool chFxp = false; for (const SeqEvent& e : ch) if (e.type == SEV_FXP) chFxp = true;
    CHECK(!chFxp, "A: the chase list has no FXP: the Seq sends them");
    CHECK(B.fxp.size() == 2 && B.fxp[0].t == B.stepT[0] && B.fxp[0].track == 1 && B.fxp[0].slot == 1 && B.fxp[0].pi == 2 && B.fxp[0].v == 0x40, "A: the first step sends the value in force (%zu fxp)", B.fxp.size());
    CHECK(B.fxp.size() == 2 && B.fxp[1].slot == 1 && B.fxp[1].pi == 2 && B.fxp[1].v == 0xC0, "A: row 3's FXV moves slot 2 setting 3");
    Seq plain(*S, vars, SeqMode::Song, opts(2)); const Run P = drive(plain);
    CHECK(P.fxp.size() == 1 && P.fxp[0].slot == 0 && P.fxp[0].pi == 0, "A: (without the hand-over: slot 1 setting 1, the bug)");
    for (int row = 1; row <= 4; row++) yardstick(*S, row, "A");
    auto S2 = load(songText(4, {1}, {{1, 0, 0, FXV, 0x11, -1, -1}, {1, 2, 0, FXV, 0x99, -1, -1}})); const Run B2 = mid(*S2, 2);
    CHECK(B2.fxp.size() == 2 && B2.fxp[0].v == 0x11 && B2.fxp[1].v == 0x99 && B2.fxp[0].t == B2.fxp[1].t, "A: an FXV on the start row's first line comes after the carried-over one"); yardstick(*S2, 2, "A2"); }
  { // B
    auto S = load(songText(6, {1, 2, MTC}, {{1, 0, 0, FXS, 0x22, FXV, 0x20}, {1, 0, 2, FXS, 0x11, FXV, 0x10}, {1, 1, 0, FXS, 0x22, FXV, 0x21}, {1, 4, 0, FXV, 0x22, -1, -1},
      {2, 1, 3, FXS, 0x13, FXV, 0x77}, {2, 3, 0, FXV, 0x78, -1, -1}, {MTC, 0, 1, FXS, 0x12, FXV, 0x55}, {MTC, 2, 0, FXV, 0x56, -1, -1}, {MTC, 5, 0, FXV, 0x57, -1, -1}})); if (!S) return 1;
    for (int row = 1; row < 6; row++) yardstick(*S, row, "B");
    const Run B = mid(*S, 3); std::vector<Ev> first; for (const Ev& e : B.fxp) if (e.t == B.stepT[0]) first.push_back(e);
    CHECK(first.size() == 5 && first[0].track == 1 && first[0].slot == 0 && first[0].pi == 0 && first[0].v == 0x10 && first[1].track == 1 && first[1].slot == 1 && first[1].pi == 1 && first[1].v == 0x21
      && first[2].track == 2 && first[2].slot == 0 && first[2].pi == 2 && first[2].v == 0x77 && first[3].track == MTC && first[3].slot == 0 && first[3].pi == 1 && first[3].v == 0x56 && first[4].track == 2 && first[4].v == 0x78 /* row 3's own FXV, after them */,
      "B: by track, slot, setting; the master column too (%zu at the start)", first.size()); }
  { // C
    auto S = load(songText(5, {1}, {{1, 0, 0, FXS, 0x12, FXV, 0x20}, {1, 2, 0, SWP, 0x00, FXV, 0xA0}, {1, 3, 2, SWP, 0x04, FXV, 0x30}})); if (!S) return 1;
    yardstick(*S, 2, "C"); yardstick(*S, 3, "C");
    std::shared_ptr<SeqFx0> fx; const Run B = mid(*S, 2, &fx); int early = 0; for (const Ev& e : B.fxp) if (e.t < B.stepT[0] + 0.125) early++;
    CHECK(early > 3, "C: a glide from the carried-over value on the start row, not a jump (%d points)", early);
    CHECK(fx->fxvv[1][0][1] == 0x20, "C: the start row's own FXV is not counted by the chase (%d)", fx->fxvv[1][0][1]); }
  { // D
    auto S = load(songText(4, {1}, {{1, 0, 0, FXV, 0x10, -1, -1}, {1, 1, 0, NTH, 0x22, FXV, 0xEE}})); if (!S) return 1;
    std::shared_ptr<SeqFx0> fx; mid(*S, 2, &fx); CHECK(fx->fxvv[1][0][0] == 0x10, "D: a row NTH skipped is not carried over (%d)", fx->fxvv[1][0][0]); yardstick(*S, 2, "D");
    auto N = load(songText(5, {1, 2, MTC}, {{1, 0, 0, 54 /*TVL*/, 0x80, -1, -1}, {MTC, 1, 0, 21 /*VOL*/, 0x90, -1, -1}})); if (!N) return 1;
    std::shared_ptr<SeqFx0> nf; std::vector<SeqEvent> nch, och; const Run M = mid(*N, 3, &nf, &nch); Seq plain(*N, vars, SeqMode::Song, opts(3)); const Run P = drive(plain); seq_chase_fx(*N, vars, 3, 0.0, och);
    CHECK(!nf->any && M.all == P.all && nch.size() == och.size() && M.fxp.empty(), "D: a song with no FXS / FXV: nothing handed over, the same events");
    auto J = load(songText(5, {1, MTC}, {{1, 0, 0, FXS, 0x22, FXV, 0x10}, {1, 2, 1, SWP, 0x02, FXV, 0x90}, {1, 4, 0, FXV, 0x40, -1, -1}, {MTC, 3, 3, JMP, 0x01, -1, -1}})); if (!J) return 1;
    auto full = std::make_shared<SeqFx0>(); full->any = true; full->hasFxs[1] = true; full->fxsS[1] = 3; full->fxvv[1][3][3] = 7;
    for (bool once : {true, false}) { SeqOpts a = opts(0, once), b = opts(0, once); b.fx0 = full; Seq x(*J, vars, SeqMode::Song, a), y(*J, vars, SeqMode::Song, b); const Run X = drive(x, 120), Y = drive(y, 120);
      CHECK(X.all == Y.all && !X.fxp.empty(), "D: from the top (JMP, once %d) a hand-over is ignored: the same events", (int)once); } }
  { // E
    auto S = load(songText(6, {1}, {{1, 0, 0, FXS, 0x23, FXV, 0x80}, {1, 3, 1, FXV, 0xC0, -1, -1}})); if (!S) return 1;
    auto fx = std::make_shared<SeqFx0>(); std::vector<SeqEvent> ch; seq_chase_fx(*S, vars, 2, 0.0, ch, nullptr, fx.get());
    { Seq sq(*S, vars, SeqMode::Song, opts(2)); sq.fxIn(fx); SeqFx0 out; CHECK(sq.fxOut(out) && out.hasFxs[1] && out.fxvv[1][1][2] == 0x80, "E: fxIn after construction (the renderer's way)"); const Run R = drive(sq);
      CHECK(R.fxp.size() == 2 && R.fxp[0].v == 0x80 && R.fxp[1].slot == 1 && R.fxp[1].pi == 2, "E: ... sends and selects the same"); }
    SeqOpts o = opts(2); o.fx0 = fx; std::shared_ptr<SeqSession> sess = SeqSession::create(SeqMode::Song, o);
    std::unique_ptr<SongSnap> a = sess->make(S, vars); sess->commit(); std::unique_ptr<SongSnap> b = sess->make(S, vars); sess->commit(); std::unique_ptr<SongSnap> c = sess->make(S, vars); sess->commit();
    CHECK(a && b && c && b->seq->takeOver(*a->seq), "E: takeOver before the first step");
    std::vector<SeqEvent> evs(4096); auto st = std::make_unique<SeqStep>(); int k = b->seq->step(evs.data(), 4096, st.get()), n = 0; for (int i = 0; i < k; i++) if (evs[(size_t)i].type == SEV_FXP) n++;
    CHECK(n == 1 && evs[0].type == SEV_FXP && evs[0].v == 0x80, "E: the successor sends the carried-over value with its first step (%d)", n);
    CHECK(c->seq->takeOver(*b->seq), "E: takeOver after it"); k = c->seq->step(evs.data(), 4096, st.get()); n = 0; for (int i = 0; i < k; i++) if (evs[(size_t)i].type == SEV_FXP) n++;
    CHECK(n == 0, "E: ... and it is not sent twice (%d)", n);
    const Run rest = drive(*c->seq); CHECK(rest.fxp.size() == 1 && rest.fxp[0].slot == 1 && rest.fxp[0].pi == 2 && rest.fxp[0].v == 0xC0, "E: the selection went on through both"); }
  { // F: a muted block's FXV is not sent, so it is not carried over as a value; it moves the sweep start. A track that woke after a gap, and a JMP, have no sweep start; the value stays
    const Cmd c0 = {1, 0, 0, FXV, 0x20, -1, -1}, c1 = {1, 1, 0, FXV, 0xE0, -1, -1}, sw2 = {1, 2, 0, SWP, 0, FXV, 0xA0}, sw3 = {1, 3, 0, SWP, 0, FXV, 0xA0}, n2 = {1, 2, 1, FXV, 0x60, -1, -1}, jmp = {MTC, 1, 1, JMP, 3, -1, -1};
    struct Case { const char* what; std::vector<int> tracks; std::vector<Cmd> cmds; std::vector<std::pair<int, int>> gaps, mutes; int row; };
    const std::vector<Case> cs = {{"F muted", {1}, {c0, c1}, {}, {{1, 1}}, 2}, {"F muted, a sweep on the start row", {1}, {c0, c1, sw2}, {}, {{1, 1}}, 2}, {"F only a muted FXV", {1}, {c1, sw3}, {}, {{1, 1}}, 2},
      {"F wakes on the start row", {1, 2}, {c0, sw2}, {{1, 1}}, {}, 2}, {"F woke on a row with no command", {1, 2}, {c0, sw3}, {{1, 1}}, {}, 3}, {"F wakes on the start row, sweeps later", {1, 2}, {c0, sw3}, {{1, 1}}, {}, 2},
      {"F silent on the start row", {1, 2}, {c0, sw3}, {{1, 1}, {1, 2}}, {}, 2}, {"F a new sweep start after it woke", {1, 2}, {c0, n2, sw3}, {{1, 1}}, {}, 3}, {"F a JMP to the start row", {1, 2, MTC}, {c0, sw3, jmp}, {}, {}, 3}};
    for (const Case& c : cs) { auto S = load(songText(6, c.tracks, c.cmds, c.gaps, c.mutes)); if (!S) return 1; events(*S, c.row, c.what); }
    auto M = load(songText(6, {1}, {c0, c1}, {}, {{1, 1}})); if (!M) return 1; std::shared_ptr<SeqFx0> fx; mid(*M, 2, &fx);
    CHECK(fx->fxvv[1][0][0] == 0x20 && fx->fxsw[1][0][0] == 0xE0, "F: the value sent 20, the sweep start E0 (%d, %d)", fx->fxvv[1][0][0], fx->fxsw[1][0][0]); }
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
