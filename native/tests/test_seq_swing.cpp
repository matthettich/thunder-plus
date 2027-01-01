// ONE SWING RULE FOR A SONG, A CHAIN AND A PHRASE (web audit S2 + S11, 28 Dec). H by SWING NOTE (1..7): 8ths 2 (29 Dec: a true 8th-note swing), 16ths 1, Triplet, Dotted-8th 2, Half, Wide-6 3, Wide-7 4. H steps of 2 x SWING, H steps of 2 x (1 - SWING), over and over from the top of the song
// row (or phrase); steps at its end that don't fill a pair of H's are straight, so a row keeps its length. (The song counted each step twice, and rows added by HLD turned the swing round after the wrap.)
// The cases and values of the web's tests/swing-steps.test.js; random songs against the page's own sequencer: ctest `seq_extra`, x-swing-*.
#include "seq_mini.h"
#include <array>
#include <cstdlib>
#include <map>
#include <tuple>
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
// 8THS FOLLOW THE LPB (web tests/swing-steps.test.js, beta #1095, owner 29 Dec: "Follow LPB"): each step's length in BEATS (120 BPM: 2 beats a second). lpb: the song's; plpb: each phrase's own (0: the song's).
// tracks: each a chain of phrase lengths and the commands on its first phrase (step, command name, value)
struct B8Trk { std::vector<int> lens; std::vector<std::tuple<int, const char*, int>> cmds; };
static std::vector<std::vector<double>> beats(int swing, int lpb, const std::vector<B8Trk>& tracks, SeqMode m, int n, const std::vector<int>& plpb = {}, int y0 = -1, int y1 = -1) {
  std::vector<Blk> bl; for (size_t t = 0; t < tracks.size(); t++) { Blk b{(int)t, 0, {}}; for (size_t j = 0; j < tracks[t].lens.size(); j++) { std::vector<Row> r = rows(tracks[t].lens[j], 48);
      if (!j) for (const auto& c : tracks[t].cmds) if (std::get<0>(c) < (int)r.size()) r[(size_t)std::get<0>(c)].fx.push_back(Fx{std::get<1>(c), std::get<2>(c)}); b.phrases.push_back(r); } bl.push_back(b); }
  Cfg g; g.lpb = lpb; g.swing = swing; g.swingB = 1; g.dlen = 16;
  if (!plpb.empty()) { std::string a; int np = 0; for (const auto& t : tracks) np += (int)t.lens.size(); for (int i = 0; i < np; i++) a += (i ? "," : "") + std::to_string(i < (int)plpb.size() ? plpb[(size_t)i] : 0); g.extra = ",\"plpb\":[" + a + "]"; }
  SeqOpts o = opts(true); if (y0 >= 0) o = loop(o, y0, y1);
  const Run r = play(*songOf(bl, g), m, o, 64 * n + 64); std::vector<std::vector<double>> out;
  for (size_t t = 0; t < tracks.size(); t++) { const std::vector<double>& s = r.start[t]; std::vector<double> a; for (int i = 0; i < n && (size_t)i + 1 < s.size(); i++) a.push_back((s[(size_t)i + 1] - s[(size_t)i]) * 2); out.push_back(a); }
  return out; }
static void near8(const std::vector<double>& a, const std::vector<double>& b, const std::string& m) { bool ok = a.size() == b.size(); for (size_t i = 0; ok && i < a.size(); i++) if (!(std::fabs(a[i] - b[i]) < 1e-6)) ok = false; check(ok, m + ": got " + str(a) + ", want " + str(b)); }
static double tot(const std::vector<double>& a, size_t n = (size_t)-1) { double s = 0; for (size_t i = 0; i < a.size() && i < n; i++) s += a[i]; return s; }
static std::vector<double> pat8(int l, double sw) { static const std::map<int, std::string> P = {{1, "-"}, {2, "LS"}, {3, "L-S"}, {4, "LLSS"}, {5, "LL-SS"}, {6, "LLLSSS"}, {7, "LLL-SSS"}, {8, "LLLLSSSS"}, {12, "LLLLLLSSSSSS"}, {16, "LLLLLLLLSSSSSSSS"}};
  std::vector<double> r; for (char c : P.at(l)) r.push_back((c == 'L' ? 2 * sw : c == 'S' ? 2 * (1 - sw) : 1) / l); return r; }
static void lpb8Cases() {
  const SeqMode MODES[3] = {SeqMode::Song, SeqMode::Phrase, SeqMode::Sect}; const char* NAME[3] = {"song", "phrase", "chain"}; const int LS[] = {1, 2, 3, 4, 5, 6, 7, 8, 12, 16};
  for (int l : LS) for (int k = 0; k < 3; k++) { const int n = 2 * l; const std::string id = std::string(NAME[k]) + " 8ths LPB " + std::to_string(l);
    const auto a = beats(66, l, {{{n}, {}}}, MODES[k], 2 * n)[0]; near8(a, rep(pat8(l, 0.66), 2 * n), id);
    for (int b = 0; b <= 4; b++) check(std::fabs(tot(a, (size_t)(b * l)) - b) < 1e-6, id + ", beat " + std::to_string(b)); if (l % 2 == 0) check(std::fabs(tot(a, (size_t)l / 2) - 0.66) < 1e-6, id + ", off-beat");
    near8(beats(66, 4, {{{n}, {}}}, MODES[k], n, {l})[0], rep(pat8(l, 0.66), n), id + " (the phrase's own)");
    for (int left = 1; left < l; left++) { std::vector<double> w = pat8(l, 0.66); for (int i = 0; i < left; i++) w.push_back(1.0 / l); near8(beats(66, l, {{{l + left}, {}}}, MODES[k], 2 * (l + left))[0], rep(w, 2 * (l + left)), id + " + " + std::to_string(left) + " straight"); } }
  for (int l : {1, 2, 4, 8}) { auto a = beats(66, 4, {{{32}, {{7, "LPB", l}}}}, SeqMode::Phrase, 32)[0]; a.erase(a.begin(), a.begin() + std::min<size_t>(8, a.size())); near8(a, rep(pat8(l, 0.66), 24), "LPB " + std::to_string(l) + " from row 8, on a beat"); }
  // Under the sanitizers (CI sets TP_TEST_LIGHT=1) the two exhaustive loops take every third LPB: the same rule, a third of the time (owner, 31 Dec: the sanitizer job kept hitting its limit).
  const int LSTEP = std::getenv("TP_TEST_LIGHT") ? 3 : 1;
  for (int l = 1; l <= 16; l += LSTEP) for (const auto& lens : std::vector<std::vector<int>>{{1}, {5}, {12}, {16}, {32}, {3, 16, 1}, {5, 7}}) for (const auto& pl : std::vector<std::vector<int>>{{}, {3, 8, 5}, {0, 16, 7}}) { int n = 0; for (int v : lens) n += v;
    for (const SeqMode m : {SeqMode::Song, SeqMode::Sect}) check(std::fabs(tot(beats(75, l, {{lens, {}}}, m, n, pl)[0]) - tot(beats(50, l, {{lens, {}}}, m, n, pl)[0])) < 1e-6, "8ths row length, LPB " + std::to_string(l) + ", " + str(std::vector<double>(lens.begin(), lens.end())) + " plpb " + str(std::vector<double>(pl.begin(), pl.end()))); }
  for (int l = 1; l <= 16; l++) for (int y0 = 0; y0 < 6; y0++) for (int n : {1, 3, 4, 7, 10}) check(std::fabs(tot(beats(75, l, {{{16}, {}}}, SeqMode::Phrase, 2 * n, {}, y0, y0 + n - 1)[0]) - 2.0 * n / l) < 1e-6, "8ths loop " + std::to_string(l) + " " + std::to_string(y0) + " " + std::to_string(n));
  { std::vector<double> w = rep(pat8(4, 0.66), 8), b8 = rep(pat8(8, 0.66), 16), b3 = rep(pat8(3, 0.66), 6); w.insert(w.end(), b8.begin(), b8.end()); w.insert(w.end(), b3.begin(), b3.end());
    near8(beats(66, 4, {{{8, 16, 6}, {}}}, SeqMode::Song, 30, {4, 8, 3})[0], w, "8ths, a chain with phrase LPBs 4, 8, 3"); }
  { std::vector<double> w = {1.32 / 4}; for (double v : {1.0, 1.32, 1.32, 0.68, 0.68, 0.68, 0.68}) w.push_back(v / 8); for (double v : pat8(8, 0.66)) w.push_back(v);
    near8(beats(66, 4, {{{16}, {{0, "LPB", 8}}}}, SeqMode::Phrase, 16)[0], w, "8ths, LPB 08 on row 0: row 1 gives back the long part already played"); }
  const int FT[] = {1, 2, 3, 4, 5, 6, 8, 12, 16};
  for (int fi = 0; fi < 9; fi += LSTEP) for (int ti = (fi % LSTEP); ti < 9; ti += LSTEP) for (int y = 0; y < 8; y++) { const int from = FT[fi], to = FT[ti]; for (int k = 0; k < 3; k++) { const std::vector<B8Trk> kk = {{{32}, {{y, "LPB", to}}}}; const auto a = beats(75, from, kk, MODES[k], 32)[0], b = beats(50, from, kk, MODES[k], 32)[0];
    const std::string id = std::string("8ths LPB change ") + NAME[k] + " " + std::to_string(from) + " to " + std::to_string(to) + " on row " + std::to_string(y);
    check(a.size() == b.size() && std::fabs(tot(a) - tot(b)) < 1e-6, id + ": the row keeps its length"); for (size_t i = 0; i < a.size() && i < b.size(); i++) check(a[i] >= 0.5 * b[i] - 1e-9 && a[i] <= 1.5 * b[i] + 1e-9, id + ", step " + std::to_string(i)); } }
  for (const auto& c : std::vector<std::array<int, 3>>{{4, 16, 13}, {2, 16, 14}, {4, 12, 14}, {3, 16, 14}}) { const std::vector<B8Trk> kk = {{{16}, {{0, "LPB", c[0]}, {c[2], "LPB", c[1]}}}}; const auto a = beats(75, c[0], kk, SeqMode::Phrase, 320)[0], b = beats(50, c[0], kk, SeqMode::Phrase, 320)[0];
    for (int p = 1; p <= 20; p++) check(std::fabs(tot(a, (size_t)p * 16) - tot(b, (size_t)p * 16)) <= 0.25 + 1e-6, "8ths, an LPB change near the end, no drift: " + std::to_string(c[0]) + " " + std::to_string(c[1]) + " " + std::to_string(c[2]) + " pass " + std::to_string(p)); }
  { const auto a = beats(75, 4, {{{32}, {{1, "LPB", 8}}}, {{8, 24}, {}}}, SeqMode::Song, 32), b = beats(50, 4, {{{32}, {{1, "LPB", 8}}}, {{8, 24}, {}}}, SeqMode::Song, 32);
    for (int t : {0, 1}) check(std::fabs(tot(a[(size_t)t]) - tot(b[(size_t)t])) < 1e-6, "8ths, LPB on one track: track " + std::to_string(t) + " keeps its length"); near8(a[0], a[1], "8ths, LPB on one track: the two tracks on the same beats"); }
}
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
  lpb8Cases();
  return done();
}
