// REC-NATIVE (ctest `live_countin`): the COUNT-IN of thunder_live_play_opts.count_in (docs/port/REC-NATIVE.md 2 (a)).
//  (1) the API: the capability bit; count_in 0 is the play as before (bit-identical). (The ABI rule for a short struct, and E_ARG for -1 / 9 / reserved1, are in test_live_c.c test_play_args: Host calls LiveHost directly.)
//  (2) the song starts count_in beats later: every step of the dump is exactly n x 60 / bpm later than without the count-in.
//  (3) the clicks: with the metronome OFF, output(level 1) - output(level 0) is exactly n clicks, the first at the play's start frame (the next quantum + 0.08 s, or the given t0), one beat apart, accent on
//      beats 0 and 4, the waveform the metronome's (an independent reference); nothing else differs (the song is not touched).
//  (4) with the metronome ON the count-in and the song's beat clicks are one even grid: click n (the song's beat 0) is one beat after the last count-in click, and accented.
//  (5) a stop during the count-in: no click starts after it.
#include <cstddef>
#include <cmath>

#include "live_common.h"
#include "rt/json.h"
using namespace lt;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t FL = THUNDER_LIVE_F_DUMP_STEPS;
constexpr int64_t CH = 4096;
thunder_live_opts mkOpts() { thunder_live_opts o = opts(FL, 4096); o.dump_steps = 4096; return o; }
thunder_live_metro_spec ms(uint32_t mode, float lvl) { thunder_live_metro_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.mode = mode; s.level = lvl; s.accent_every = 4; return s; }

struct StepEv { double t; };
struct Run { std::vector<float> L, R; std::vector<double> steps; double firstBeatT = -1; };
template <class F> void play(Host& H, const thunder_live_play_opts& po, double secs, Run& r, F at) {
  PadSet ps; H.song(electro(), 1); H.loadPads(ps); CHECK(H->play(po) == 0, "play accepted");
  std::vector<float> a(CH), b(CH); std::vector<char> buf(1 << 20); int64_t fr = 0;
  for (int64_t i = 0; i * CH < (int64_t)(secs * SR); i++) {
    at((int)i);
    H->process(a.data(), b.data(), (int)CH, fr, 0); fr += CH;
    r.L.insert(r.L.end(), a.begin(), a.end()); r.R.insert(r.R.end(), b.begin(), b.end());
    for (;;) {
      int n = H->dumpStep(buf.data(), (int)buf.size()); if (n < 0) { buf.resize((size_t)-n + 16); continue; } if (n == 0) break;
      JsonDoc d; if (!d.parse(buf.data(), (size_t)n)) { CHECK(false, "dump parses"); continue; }
      r.steps.push_back(d.root().num("t"));
      const Json ev = d.root().arr("evs");
      for (size_t k = 0; k < ev.size(); k++) { const Json e = ev.at(k); if (r.firstBeatT < 0 && e.str("type") == "beat" && std::fabs(e.num("b")) < 1e-9) r.firstBeatT = e.num("t"); }
    }
  }
}
void play(Host& H, const thunder_live_play_opts& po, double secs, Run& r) { play(H, po, secs, r, [](int) {}); }
thunder_live_play_opts ci(int n, int64_t t0 = THUNDER_LIVE_NOW) { thunder_live_play_opts p = playOpts(t0); p.count_in = n; return p; }

double refClick(int64_t k, double level, bool accent) {   // the page's click(): see test_live_metro.cpp
  const double hz = accent ? 1568 : 1046, lv = level * (accent ? 0.55 : 0.35), t = (double)k / SR;
  if (k < 0 || t >= 0.06) return 0;
  const double g = t < 0.002 ? lv * t / 0.002 : lv * std::pow(1e-4 / lv, (t - 0.002) / 0.058);
  double s = 0; for (int m = 1; m * hz < SR / 2; m += 2) s += ((m / 2) % 2 ? -1.0 : 1.0) * std::sin(2 * kPi * hz * m * t) / ((double)m * m);
  return g * s * 8 / (kPi * kPi);
}
std::vector<int64_t> clicks(const std::vector<float>& on, const std::vector<float>& off) {   // first non-zero sample of each burst of difference, minus one
  std::vector<int64_t> c; int64_t last = -1000000;
  for (size_t i = 0; i < on.size(); i++) if (on[i] != off[i]) { if ((int64_t)i - last > 200) c.push_back((int64_t)i - 1); last = (int64_t)i; }
  return c;
}
// the clicks' waveforms against the reference (k = 0 .. 60 ms from each start), and nothing outside them
void checkWave(const char* what, const Run& on, const Run& off, const std::vector<int64_t>& cl, const std::vector<bool>& acc, double lvl) {
  int bad = 0; std::vector<char> in(on.L.size(), 0);
  for (size_t c = 0; c < cl.size() && c < acc.size(); c++) {
    for (int64_t k = 0; k < 2882 && (size_t)(cl[c] + k) < on.L.size(); k++) {
      const size_t i = (size_t)(cl[c] + k); in[i] = 1;
      const double d = (double)on.L[i] - (double)off.L[i], dr = (double)on.R[i] - (double)off.R[i], ref = refClick(k, lvl, acc[c]);
      if (std::fabs(d - ref) > 2e-5 || std::fabs(dr - ref) > 2e-5) { if (bad++ < 3) std::printf("%s click %zu k %lld: got %g want %g\n", what, c, (long long)k, d, ref); break; }
    }
  }
  size_t out = 0; for (size_t i = 0; i < on.L.size(); i++) if (!in[i] && (on.L[i] != off.L[i] || on.R[i] != off.R[i])) out++;
  CHECK(bad == 0, "%s: the waveforms equal the metronome's (accents as expected)", what);
  CHECK(out == 0, "%s: %zu samples differ outside the clicks", what, out);
}
}  // namespace

int main() {
  // (1)
  static_assert(THUNDER_LIVE_CAP_COUNT_IN == 0x4000u, "cap bit");
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_COUNT_IN) != 0, "caps has COUNT_IN");
  Run never; { Host H(mkOpts()); play(H, playOpts(THUNDER_LIVE_NOW), 6.0, never); }
  Run zero; { Host H(mkOpts()); play(H, ci(0), 6.0, zero); }
  CHECK(zero.L == never.L && zero.R == never.R && zero.steps == never.steps, "count_in 0: bit-identical to the play without it");
  CHECK(never.steps.size() > 20 && never.firstBeatT > 0, "ELECTRO steps and a beat 0 (%zu steps)", never.steps.size());
  const double beat = 60.0 / 131.0;   // ELECTRO's tempo

  // (2) + (3): 4 beats, metronome off; level 1 against level 0 (the same song, the same timing)
  Run c1, c0;
  { Host H(mkOpts()); H->metro(ms(0, 1.0f)); play(H, ci(4), 6.0, c1); }
  { Host H(mkOpts()); H->metro(ms(0, 0.0f)); play(H, ci(4), 6.0, c0); }
  { bool same = c1.steps.size() > 10; size_t m = std::min(c1.steps.size(), never.steps.size()); double worst = 0;
    for (size_t i = 0; i + 12 < m; i++) worst = std::max(worst, std::fabs(c1.steps[i] - never.steps[i] - 4 * beat));
    CHECK(same && worst < 2e-6, "count_in 4: every step is 4 beats later (worst error %g s)", worst);
    CHECK(c1.steps == c0.steps, "the level changes nothing in the song"); }
  const int64_t start = (int64_t)std::llround(0.08 * SR);   // the first quantum is frame 0: the play starts at 0 + 0.08 s
  { const auto cl = clicks(c1.L, c0.L);
    CHECK(cl.size() == 4, "metronome off: exactly 4 count-in clicks (%zu)", cl.size());
    int off = 0; for (size_t k = 0; k < cl.size(); k++) { const int64_t want = (int64_t)std::llround((0.08 + (double)k * beat) * SR); if (std::llabs(cl[k] - want) > 1) { off++; std::printf("click %zu at %lld, want %lld\n", k, (long long)cl[k], (long long)want); } }
    CHECK(off == 0 && !cl.empty() && std::llabs(cl[0] - start) <= 1, "the clicks are on t0 + k beats");
    checkWave("count_in 4", c1, c0, cl, {true, false, false, false}, 1.0);
    // the song's beat 0 is one beat after the last click
    CHECK(c1.firstBeatT > 0 && std::fabs(c1.firstBeatT - (0.08 + 4 * beat)) < 2e-6, "the song's beat 0 is at t0 + 4 beats (%g)", c1.firstBeatT); }

  // a given t0 (frame 24000): the first click there; 8 beats: accents on 0 and 4
  { Run a, b; { Host H(mkOpts()); H->metro(ms(0, 0.5f)); play(H, ci(8, 24000), 6.0, a); } { Host H(mkOpts()); H->metro(ms(0, 0.0f)); play(H, ci(8, 24000), 6.0, b); }
    const auto cl = clicks(a.L, b.L);
    CHECK(cl.size() == 8 && std::llabs(cl[0] - 24000) <= 1, "t0 24000, 8 beats: 8 clicks from frame 24000 (%zu, first %lld)", cl.size(), cl.empty() ? -1LL : (long long)cl[0]);
    checkWave("count_in 8 at t0", a, b, cl, {true, false, false, false, true, false, false, false}, 0.5); }

  // (4) metronome on: one even grid from the count-in into the song
  { Run on, base; { Host H(mkOpts()); H->metro(ms(1, 1.0f)); play(H, ci(4), 6.0, on); } { Host H(mkOpts()); H->metro(ms(1, 0.0f)); play(H, ci(4), 6.0, base); }
    const auto cl = clicks(on.L, base.L);
    int off = 0; for (size_t k = 0; k < cl.size() && k < 9; k++) { const int64_t want = (int64_t)std::llround((0.08 + (double)k * beat) * SR); if (std::llabs(cl[k] - want) > 1) off++; }
    CHECK(cl.size() >= 9 && off == 0, "metronome on: count-in clicks and the song's clicks on one grid (%zu clicks, %d off)", cl.size(), off);
    std::vector<bool> acc; for (size_t k = 0; k < 9; k++) acc.push_back(k == 0 || k == 4 || k == 8);   // the count-in's 0; the song's beats 0 (k 4) and 4 (k 8)
    std::vector<int64_t> first9(cl.begin(), cl.begin() + std::min<size_t>(9, cl.size()));
    int bad = 0; for (size_t c = 0; c < first9.size(); c++) for (int64_t k = 0; k < 400; k++) { const size_t i = (size_t)(first9[c] + k); if (std::fabs((double)on.L[i] - base.L[i] - refClick(k, 1.0, acc[c])) > 2e-5) { bad++; break; } }
    CHECK(bad == 0, "accents: count-in beat 0, then the song's beats 0 and 4 (%d wrong)", bad); }

  // (5) stop at chunk 6 (0.51 s: click 0 and 1 have started at 0.08 / 0.54 s? 0.54 > 0.51: click 1 has not): no click after the stop + one tail
  { Run a, b; { Host H(mkOpts()); H->metro(ms(0, 1.0f)); play(H, ci(8), 3.0, a, [&](int i) { if (i == 6) H->stop(THUNDER_LIVE_NOW); }); }
    { Host H(mkOpts()); H->metro(ms(0, 0.0f)); play(H, ci(8), 3.0, b, [&](int i) { if (i == 6) H->stop(THUNDER_LIVE_NOW); }); }
    const auto cl = clicks(a.L, b.L);
    CHECK(cl.size() == 1 && std::llabs(cl[0] - start) <= 1, "a stop during the count-in: only the click that had started (%zu)", cl.size()); }

  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
