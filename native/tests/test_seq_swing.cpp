// ONE SWING RULE FOR A SONG, A CHAIN AND A PHRASE (web audit S2 + S11, 28 Dec). H by SWING NOTE (1..7): 8ths 2 (29 Dec: a true 8th-note swing), 16ths 1, Triplet, Dotted-8th 2, Half, Wide-6 3, Wide-7 4. H steps of 2 x SWING, H steps of 2 x (1 - SWING), over and over from the top of the song
// row (or phrase); steps at its end that don't fill a pair of H's are straight, so a row keeps its length. (The song counted each step twice, and rows added by HLD turned the swing round after the wrap.)
// The cases and values of the web's tests/swing-steps.test.js; random songs against the page's own sequencer: ctest `seq_extra`, x-swing-*.
#include "seq_mini.h"
using namespace seqmini;
struct Trk { std::vector<int> lens; std::vector<Cmd> cmds; };
// n steps of `track`: each one's length in lines
static std::vector<double> steps(int swing, int b, const std::vector<Trk>& tracks, SeqMode m, int n, int track = 0, int y0 = -1, int y1 = -1) {
  std::vector<Block> bl; for (size_t t = 0; t < tracks.size(); t++) bl.push_back(Block{(int)t, 0, tracks[t].lens, tracks[t].cmds, true});
  SeqOpts o = opts(true); if (y0 >= 0) o = loop(o, y0, y1);
  const Run r = play(*song(bl, swing, b, 16), m, o, 4 * n + 8); const std::vector<double>& s = r.start[track]; std::vector<double> out;
  for (int i = 0; i < n && (size_t)i + 1 < s.size(); i++) out.push_back((s[(size_t)i + 1] - s[(size_t)i]) / 0.125);
  return out;
}
static std::vector<double> rep(const std::vector<double>& a, int n) { std::vector<double> r; for (int i = 0; i < n; i++) r.push_back(a[(size_t)i % a.size()]); return r; }
static double sum(const std::vector<double>& a) { double s = 0; for (double v : a) s += v; return s; }
static void lasts(const std::vector<double>& a, int n, const std::string& what) { check((int)a.size() == n && std::fabs(sum(a) - n) < 1e-9, what + ": " + std::to_string(a.size()) + " steps last " + std::to_string(sum(a)) + " lines, want " + std::to_string(n)); }
int main() {
  const SeqMode MODES[3] = {SeqMode::Song, SeqMode::Phrase, SeqMode::Sect}; const char* NAME[3] = {"song ", "phrase ", "chain "};
  for (int b = 1; b <= 7; b++) { const int h = std::vector<int>{2, 1, 2, 2, 3, 3, 4}[(size_t)b - 1], full = 16 - 16 % (2 * h); std::vector<double> want; for (int i = 0; i < 32; i++) want.push_back(i % 16 >= full ? 1 : i % 16 % (2 * h) < h ? 1.32 : 0.68);
    for (int k = 0; k < 3; k++) { const std::string w = NAME[k] + std::to_string(b);
      same(steps(50, b, {{{16}, {}}}, MODES[k], 16), rep({1}, 16), "SWING 50, " + w);
      const auto a = steps(66, b, {{{16}, {}}}, MODES[k], 32); same(a, want, "SWING 66, " + w); lasts(a, 32, "SWING 66, " + w); } }
  for (int b = 1; b <= 7; b++) { const std::vector<std::vector<int>> LENS = {{1}, {3}, {5}, {12}, {15}, {32}, {2, 2}, {5, 5}, {3, 16, 1}};
    for (const auto& lens : LENS) { int n = 0; for (int v : lens) n += v; const std::string w = std::to_string(b) + " of " + std::to_string(lens.size()) + " phrases, " + std::to_string(n) + " steps";
      lasts(steps(75, b, {{lens, {}}}, SeqMode::Song, n), n, "song " + w); lasts(steps(75, b, {{lens, {}}}, SeqMode::Sect, n), n, "chain " + w);
      if (lens.size() == 1) lasts(steps(75, b, {{lens, {}}}, SeqMode::Phrase, n), n, "phrase " + w); } }
  same(steps(66, 2, {{{5, 5}, {}}}, SeqMode::Song, 10), rep({1.32, 0.68}, 10), "the pairs run on through the chain");
  // 8ths: two steps long, two short; a chain of phrases swings like one long phrase; steps left at the end that don't fill a group of four are straight
  const std::vector<double> LLSS = {1.32, 1.32, 0.68, 0.68};
  for (int k = 0; k < 3; k++) { same(steps(66, 1, {{{16}, {}}}, MODES[k], 32), rep(LLSS, 32), std::string(NAME[k]) + "8ths"); same(steps(66, 1, {{{6}, {}}}, MODES[k], 12), rep({1.32, 1.32, 0.68, 0.68, 1, 1}, 12), std::string(NAME[k]) + "8ths, 6 steps");
    same(steps(66, 1, {{{8}, {{0, DIR, 1}}}}, MODES[k], 24), rep(LLSS, 24), std::string(NAME[k]) + "8ths, DIR 01"); same(steps(66, 1, {{{8}, {{2, GTO, 5}}}}, MODES[k], 24), rep(LLSS, 24), std::string(NAME[k]) + "8ths, GTO 05"); }
  for (const auto& lens : std::vector<std::vector<int>>{{16, 16}, {6, 10, 16}, {5, 7, 4, 16}}) for (const SeqMode m : {SeqMode::Song, SeqMode::Sect}) same(steps(66, 1, {{lens, {}}}, m, 32), rep(LLSS, 32), "8ths through a chain of " + std::to_string(lens.size()));
  // a LOOP inside a phrase or a chain: its steps swing as they do without it, and each pass lasts its number of steps
  const std::vector<Trk> P16 = {{{16}, {}}}; const auto lp = [&](int b, int y0, int y1, int n) { return steps(66, b, P16, SeqMode::Phrase, n, 0, y0, y1); };
  same(lp(2, 4, 7, 8), rep({1.32, 0.68}, 8), "LOOP 4-7"); same(lp(2, 5, 8, 8), rep({0.68, 1.32}, 8), "LOOP 5-8: a short one first, as in the phrase"); same(lp(2, 4, 6, 6), rep({1.32, 0.68, 1}, 6), "LOOP 4-6: the odd one is straight");
  same(lp(1, 4, 7, 8), rep(LLSS, 8), "8ths, LOOP 4-7"); same(lp(1, 6, 9, 8), rep({0.68, 0.68, 1.32, 1.32}, 8), "8ths, LOOP 6-9: from a short pair"); same(lp(1, 4, 9, 12), rep({1.32, 1.32, 0.68, 0.68, 1, 1}, 12), "8ths, LOOP 4-9: the last two straight");
  for (int b = 1; b <= 7; b++) { for (int y0 = 0; y0 < 4; y0++) for (int n = 1; n <= 12; n++) lasts(lp(b, y0, y0 + n - 1, 2 * n), 2 * n, "LOOP from " + std::to_string(y0) + ", SWING NOTE " + std::to_string(b));
    lasts(steps(66, b, {{{5, 3, 8, 4}, {}}}, SeqMode::Sect, 22, 0, 1, 2), 22, "a LOOP in a chain, " + std::to_string(b)); }
  check(!lp(2, 5, 4, 3).empty(), "a LOOP whose end is above its start (no page makes one) does not divide by its length, 0");
  for (int k = 0; k < 3; k++) {
    same(steps(66, 2, {{{8}, {{0, DIR, 1}}}}, MODES[k], 24), rep({1.32, 0.68}, 24), std::string(NAME[k]) + "DIR 01"); same(steps(66, 2, {{{8}, {{2, GTO, 5}}}}, MODES[k], 24), rep({1.32, 0.68}, 24), std::string(NAME[k]) + "GTO 05");
    same(steps(66, 2, {{{8}, {{2, HLD, 2}}}}, MODES[k], 27), rep(rep({1.32, 0.68}, 9), 27), std::string(NAME[k]) + "HLD 02: 9 steps a pass, each pass from a long one"); }
  // S11: HLD on track 0, track 1 plain. The song waits for the longer one, then both start again with a long step; inside a pass the held track stays in step with the other
  const std::vector<Trk> two = {{{8}, {{2, HLD, 2}}}, {{8}, {}}}; same(steps(66, 2, two, SeqMode::Song, 18), rep(rep({1.32, 0.68}, 9), 18), "HLD over the song's wrap: the held track");
  { const auto a = steps(66, 2, two, SeqMode::Song, 7, 1); same(a, rep({1.32, 0.68}, 7), "HLD over the song's wrap: the other track"); }
  same(steps(66, 2, {{{8, 8}, {{2, HLD, 2}}}, {{8, 8}, {}}}, SeqMode::Song, 16), rep({1.32, 0.68}, 16), "the phrase after HLD swings with the other track");
  return done();
}
