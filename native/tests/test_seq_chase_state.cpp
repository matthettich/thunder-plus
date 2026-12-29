// CHASE OF THE RUNNING STATE (web audit S4, 28 Dec). A song started below the top (PLAY from a row, a render from a row, RESUME's positions) lost the tempo (TPO), ticks (TIC), LPB, groove
// (GGR, GRV) and each track's last instrument that the rows above had set. seq_chase_fx's silent run now hands them on (SeqFx0::st: makeSeq's st0, stOut as the reaching step begins) and the
// Seq takes them (stIn). The yardstick, as the web's tests/chase-state.test.js: from row N on, the notes are those of a play from the top. JS against C++ on random songs: ctest `seq_extra`
// (the chaseFx cases, which hand st0 on in both); the renderer: (d) below.
#include "seq_mini.h"
#include "render/render.h"
using namespace seqmini;
using Cmds = std::map<int, std::map<int, std::map<int, std::vector<seqmini::Fx>>>>;   // {track: {songRow: {line: [[cmd, v]]}}}
static const char* INSTS = ",\"insts\":[{\"pad\":0,\"pan\":128},{\"pad\":1,\"pan\":30}]";
// 6 song rows, a 4-line phrase per track and row, a note on lines 0 to 3. Only row 0 names an instrument (track 1: 01)
static std::shared_ptr<const Song> mkSong(const Cmds& cmds, std::vector<int> tracks = {1, 2}) {
  if (cmds.count(MTC)) tracks.push_back(MTC);
  std::vector<Blk> b;
  for (int t : tracks) for (int y = 0; y < 6; y++) { std::vector<Row> p(4);
    for (int i = 0; i < 4; i++) { p[(size_t)i].note = t == MTC ? -1 : 48; p[(size_t)i].vel = 0; p[(size_t)i].inst = y == 0 && i == 0 && t == 1 ? 1 : -1;
      const auto a = cmds.find(t); if (a == cmds.end()) continue; const auto c = a->second.find(y); if (c == a->second.end()) continue; const auto d = c->second.find(i); if (d != c->second.end()) p[(size_t)i].fx = d->second; }
    b.push_back(Blk{t, y, {p}}); }
  Cfg g; g.extra = INSTS; return songOf(b, g); }
struct N { long t; int track; double pad; bool operator==(const N& o) const { return t == o.t && track == o.track && pad == o.pad; } };
struct St { double t; int row; std::vector<SeqEvent> notes; };
static std::vector<St> run(const Song& S, SeqOpts o) { o.once = true; o.sim = true; SeqVars vars; Seq sq(S, vars, SeqMode::Song, o); std::vector<St> out;
  for (const StepOut& s : stepAll(sq, 400)) { St x; x.t = s.t; x.row = 1 << 30; for (int t = 0; t < kSeqTracks; t++) if (s.pos[t].valid && s.pos[t].row >= 0) x.row = std::min(x.row, s.pos[t].row);
    for (const SeqEvent& e : s.evs) if (e.type == SEV_NOTE) x.notes.push_back(e);
    out.push_back(std::move(x)); }
  return out; }
static std::vector<N> notes(const std::vector<St>& s, size_t from, double t0) { std::vector<N> r; for (size_t i = from; i < s.size(); i++) for (const SeqEvent& e : s[i].notes) r.push_back(N{std::lround((e.t - t0) * 1e6), e.track, e.pad}); return r; }
static std::shared_ptr<SeqFx0> chase(const Song& S, int row) { SeqVars vars; auto fx = std::make_shared<SeqFx0>(); std::vector<SeqEvent> ch; SeqOpts b; seq_chase_fx(S, vars, row, 0.0, ch, &b, fx.get()); return fx; }
static SeqOpts midOpts(const Song& S, int row, std::shared_ptr<SeqFx0>* got = nullptr) { SeqOpts o; o.row = row; auto fx = chase(S, row); if (fx->carries()) o.fx0 = fx; if (got) *got = fx; return o; }
static void sameAsFromTheTop(const Song& S, int row, const std::string& what, std::shared_ptr<SeqFx0>* got = nullptr) {
  const std::vector<St> top = run(S, SeqOpts()); size_t i0 = 0; while (i0 < top.size() && top[i0].row < row) i0++;
  const std::vector<St> m = run(S, midOpts(S, row, got)); const std::vector<N> a = notes(m, 0, 0), b = i0 < top.size() ? notes(top, i0, top[i0].t) : std::vector<N>();
  bool ok = a.size() == b.size() && !a.empty(); for (size_t i = 0; ok && i < a.size(); i++) ok = a[i] == b[i];
  check(ok, what + ": the notes from row " + std::to_string(row) + " are those of a play from the top (" + std::to_string(a.size()) + " / " + std::to_string(b.size()) + ")"); }
int main() {
  const std::vector<std::tuple<std::string, Cmds, std::vector<int>>> CASES = {
    {"TPO", {{1, {{0, {{0, {{"TPO", 240}}}}}}}}, {1, 2}},
    {"LPB", {{1, {{0, {{0, {{"LPB", 8}}}}}}}}, {1}},   // (LPB and TIC on one track of several leave the tracks read before it a line out for the rest of the song, so those two are one track here)
    {"GRV (a track)", {{2, {{0, {{0, {{"GRV", 0x84}}}}}}}}, {1, 2}},
    {"GGR with TIC (the song)", {{1, {{0, {{0, {{"GGR", 0x93}, {"TIC", 12}}}}}}}}, {1}},
    {"the last instrument", {}, {1, 2}},
    {"TPO in the master column", {{MTC, {{1, {{2, {{"TPO", 90}}}}}}}}, {1, 2}}};
  for (const auto& c : CASES) for (int row : {1, 2, 4}) sameAsFromTheTop(*mkSong(std::get<1>(c), std::get<2>(c)), row, "a start below the top keeps " + std::get<0>(c));
  { // what a row sets on the start row or later is not read early, and a song that sets nothing hands nothing over
    std::vector<Blk> b; const auto S0 = mkSong({{1, {{3, {{0, {{"TPO", 240}}}}}}}}, {1, 2});
    // (as mkSong, without the instrument of row 0)
    for (int t : {1, 2}) for (int y = 0; y < 6; y++) { std::vector<Row> p(4); for (int i = 0; i < 4; i++) { p[(size_t)i].note = 48; p[(size_t)i].vel = 0; } if (t == 1 && y == 3) p[0].fx = {{"TPO", 240}}; b.push_back(Blk{t, y, {p}}); }
    Cfg g; g.extra = INSTS; const auto S = songOf(b, g); std::shared_ptr<SeqFx0> fx; sameAsFromTheTop(*S, 2, "TPO later", &fx); check(fx && !fx->st, "TPO later: nothing handed over"); }
  { // the state itself (stOut as the step that reaches the row begins), and stIn only for a song below the top
    const auto S = mkSong({{1, {{0, {{0, {{"TPO", 240}, {"LPB", 8}}}}}}}, {2, {{1, {{1, {{"GRV", 0x84}}}}}}}}, {1, 2}); const auto fx = chase(*S, 3);
    check(fx->st && fx->hasBpm && fx->bpm == 240 && fx->lpb == 8 && !fx->hasTks && !fx->hasGrv, "the tempo and LPB of row 0");
    check(fx->trHas[1] && fx->trInst[1] == 1 && !fx->trHasGrv[1] && fx->trHas[2] && fx->trInst[2] == 0 && fx->trHasGrv[2] && fx->trGrv[2][0] == 8 && fx->trGrv[2][1] == 4 && !fx->trHas[0], "track 1's instrument, track 2's groove");
    SeqVars vars; SeqOpts top; top.fx0 = fx; Seq a(*S, vars, SeqMode::Song, top); check(a.bpm() == 120, "from the top a handed-over state is ignored");
    SeqOpts o = midOpts(*S, 3); Seq m(*S, vars, SeqMode::Song, o); check(m.bpm() == 240, "from row 3: the tempo is the chased one"); }
  { // RESUME's own positions (o.at) keep the chased state too
    const auto S = mkSong({{2, {{0, {{0, {{"GRV", 0x84}}}}}}}}); SeqOpts o = midOpts(*S, 2); o.hasAt = true; o.atRef = 1;
    o.at[1] = SeqAt{true, 2, 0, S->chain(S->cell(2, 1))[0], 0}; o.at[2] = SeqAt{true, 3, 0, S->chain(S->cell(3, 2))[0], 0};
    const std::vector<St> m = run(*S, o); bool pad1 = false; for (const SeqEvent& e : m[0].notes) if (e.track == 1) pad1 = e.pad == 1; check(pad1, "RESUME: the instrument of track 1");
    std::vector<double> two; for (const St& s : m) { for (const SeqEvent& e : s.notes) if (e.track == 2) { two.push_back(s.t); break; } if (two.size() == 3) break; }
    check(two.size() == 3 && std::fabs((two[1] - two[0]) - (two[2] - two[1])) > 0.01, "RESUME: track 2, on its own row, keeps its groove"); }
  { // (d) RENDER FROM a row: the renderer's Seq takes the state (renderPipe: w.seq.stIn): rows 2-5, 16 lines at TPO 240 (a line 1/16 s), the last one starting at 15 / 16 s
    const auto S = mkSong({{1, {{0, {{0, {{"TPO", 240}}}}}}}}, {1}); RenderPads pads; SeqVars vars; SeqOpts o; o.row = 2; o.once = true;
    SongRenderer r(*S, vars, pads, 48000, 512, o); std::vector<float> L(512), R(512); for (int i = 0; i < 4000 && !r.songOver(); i++) r.block(L.data(), R.data(), 512);
    check(r.songOver() && std::fabs(r.seqTime() - 15.0 / 16) < 1e-9, "the renderer from row 2 plays at the chased tempo: the last step at " + std::to_string(r.seqTime()) + " s, want 0.9375"); }
  return done();
}
