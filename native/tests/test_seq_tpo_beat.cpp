// THE BEAT CLOCK ACROSS A TPO (web audit S5, 28 Dec). bt (tempo-locked effects, LFO phase, the MIDI clock) counted the time since the last step at the tempo that step's TPO had just set, so
// it jumped at every tempo change. Each stretch now counts at the tempo its step was timed with (btBpm_), and a hand-over (takeOver) carries it. The cases and values of the web's
// tests/tpo-beat-clock.test.js; random songs against the page's own sequencer: ctest `seq_extra`, x-tpo-*.
#include "seq_mini.h"
#include "seq/session.h"
using namespace seqmini;
static const std::vector<double> EIGHT = {0, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75};
static const char* LFO = ",\"perf\":{\"sc\":[],\"mac\":[],\"lk\":{},\"xa\":0,\"xb\":1,\"xf\":0,\"lfo\":{\"0\":[{\"id\":\"vol:0\",\"sh\":2,\"rt\":3,\"dp\":128}]}}";
// one 8-step phrase on track 0 (LPB 4: a step is a quarter of a beat); tpo: {step, bpm}
static std::shared_ptr<const Song> tpoSong(const std::vector<std::pair<int, int>>& tpo, bool lfo) {
  std::vector<Row> p = rows(8); for (const auto& q : tpo) p[(size_t)q.first].fx.push_back(Fx{"TPO", q.second});
  Cfg g; g.dlen = 8; if (lfo) g.extra = LFO; return songOf({Blk{0, 0, {p}}}, g); }
static SeqOpts once() { SeqOpts o; o.sim = true; o.once = true; return o; }
int main() {
  SeqVars vars;
  { // TPO 120 -> 240 -> 60: the beat at each step is the sum of each step's time x the tempo it was timed with
    auto S = tpoSong({{1, 240}, {4, 60}}, false); Seq sq(*S, vars, SeqMode::Song, once()); std::vector<double> bpm;
    const auto out = stepAll(sq, 100, [&](int) { bpm.push_back(sq.bpm()); });
    const std::vector<double> b = evVals(out, SEV_BEAT); same(b, EIGHT, "TPO 240 then 60: the beats");
    double sum = 0; for (size_t i = 1; i < out.size(); i++) { sum += (out[i].t - out[i - 1].t) * bpm[i - 1] / 60; check(std::fabs(b[i] - sum) < 1e-9, "step " + std::to_string(i) + ": the beat is the sum"); }
    check(sq.btBpm() == 60 && sq.bpm() == 60, "btBpm: the tempo the last step was timed with"); }
  { // a tempo nudge between two steps (clock in, Link: setBpm) counts from the next step on
    auto S = tpoSong({}, false); Seq sq(*S, vars, SeqMode::Song, once());
    same(evVals(stepAll(sq, 100, [&](int i) { if (i == 3) sq.setBpm(180); }), SEV_BEAT), EIGHT, "setBpm 180 before step 3: the beats"); }
  { // an LFO keeps its phase across a TPO: it moves by the same amount every step
    auto A = tpoSong({}, true), B = tpoSong({{1, 240}, {4, 60}}, true); Seq a(*A, vars, SeqMode::Song, once()), b(*B, vars, SeqMode::Song, once());
    const auto la = stepAll(a, 100), lb = stepAll(b, 100); std::vector<double> va = evVals(la, SEV_TVA), vb = evVals(lb, SEV_TVA);
    for (double v : evVals(la, SEV_TVL)) va.push_back(v);
    for (double v : evVals(lb, SEV_TVL)) vb.push_back(v);
    check(!va.empty(), "the LFO sends the level"); same(vb, va, "the LFO's levels with TPO 240 / 60 are the ones without"); }
  { // a hand-over (an edit while playing) after the TPO step: the successor goes on counting at the tempo the step was timed with
    auto S = tpoSong({{1, 240}, {4, 60}}, false); std::shared_ptr<SeqSession> sess = SeqSession::create(SeqMode::Song, once());
    std::unique_ptr<SongSnap> a = sess->make(S, vars); sess->commit(); std::unique_ptr<SongSnap> b = sess->make(S, vars); sess->commit();
    std::vector<double> got; for (const StepOut& o : stepAll(*a->seq, 3)) for (const SeqEvent& e : o.evs) if (e.type == SEV_BEAT) got.push_back(e.v);
    check(b->seq->takeOver(*a->seq), "takeOver"); for (double v : evVals(stepAll(*b->seq, 100), SEV_BEAT)) got.push_back(v);
    same(got, EIGHT, "TPO, then a hand-over after step 2 (timed at 240): the beats"); }
  return done();
}
