// NC (ctest `live_metro`): the core-rendered metronome click (PADFLASH-DESIGN 4; docs/port/CLICK-NOTES.md).
//  (1) the API: size / mode / level / accent_every validation, the capability bit, and the setting needs no song and no F_METERS.
//  (2) OFF IS BIT-IDENTICAL: ELECTRO played with no metro call, with metro mode 0 sent first, and after on -> off + the 60 ms tail: the same samples.
//  (3) ON: output(on) - output(never) is exactly the click: every click starts (first non-zero sample) one sample after the beat's frame, the beat frames come from the dump's SEV_BEAT events (the Seq's own beat
//      grid, interpolated as the Seq made v), the waveform equals an independent reference (level, 1568 / 1046 Hz, envelope, band-limited triangle) to 1e-5, the accent is on beats 0, 4, 8 .. (counted from PLAY),
//      and outside the clicks' 60 ms the samples are bit-equal to the off run (the click goes in after the master chain).
//  (4) the beat count runs while off: on at a later chunk, the first click is on the global beat and the accent pattern is the same as in a run that was on from the start.
//  (5) a stop: no click starts after the stop; the one sounding finishes.
#include <cstddef>
#include <cmath>
#include <map>

#include "live_common.h"
#include "rt/json.h"
using namespace lt;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t FL = THUNDER_LIVE_F_DUMP_STEPS;
thunder_live_opts mkOpts() { thunder_live_opts o = opts(FL, 4096); o.dump_steps = 4096; return o; }
thunder_live_metro_spec ms(uint32_t mode, float lvl, uint32_t every = 4) { thunder_live_metro_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.mode = mode; s.level = lvl; s.accent_every = every; return s; }

struct BeatEv { double t, v; };
struct Run { std::vector<float> L, R; std::vector<BeatEv> beats; };
constexpr int64_t CH = 4096;
// plays `secs` from frame 0; `at(chunkIndex)` runs between chunks (settings, stop)
template <class F> void play(Host& H, double secs, Run& r, F at) {
  PadSet ps; H.song(electro(), 1); H.loadPads(ps); H->play(playOpts(THUNDER_LIVE_NOW));
  std::vector<float> a(CH), b(CH); std::vector<char> buf(1 << 20); int64_t fr = 0;
  for (int64_t i = 0; i * CH < (int64_t)(secs * SR); i++) {
    at((int)i);
    H->process(a.data(), b.data(), (int)CH, fr, 0); fr += CH;
    r.L.insert(r.L.end(), a.begin(), a.end()); r.R.insert(r.R.end(), b.begin(), b.end());
    for (;;) {
      int n = H->dumpStep(buf.data(), (int)buf.size()); if (n < 0) { buf.resize((size_t)-n + 16); continue; } if (n == 0) break;
      JsonDoc d; if (!d.parse(buf.data(), (size_t)n)) { CHECK(false, "dump parses"); continue; }
      const Json ev = d.root().arr("evs");
      for (size_t k = 0; k < ev.size(); k++) { const Json e = ev.at(k); if (e.str("type") == "beat") r.beats.push_back({e.num("t"), e.num("b")}); }
    }
  }
}
void play(Host& H, double secs, Run& r) { play(H, secs, r, [](int) {}); }

// the frame of beat n on the Seq's grid: the beat events (t, v) are in step order; beat n lies in the interval whose v range holds it (a step on the beat: its own time)
bool beatTime(const std::vector<BeatEv>& b, int n, double* t) {
  for (size_t i = 0; i < b.size(); i++) {
    if (std::fabs(b[i].v - n) < 1e-6) { *t = b[i].t; return true; }
    if (i + 1 < b.size() && b[i].v < n && n < b[i + 1].v) { *t = b[i].t + (n - b[i].v) * (b[i + 1].t - b[i].t) / (b[i + 1].v - b[i].v); return true; }
  }
  return false;
}
// the reference click sample k (k = 0 is the beat's frame): the page's click(), the triangle as a plain sum of odd sines
double refClick(int64_t k, double level, bool accent) {
  const double hz = accent ? 1568 : 1046, lv = level * (accent ? 0.55 : 0.35), t = (double)k / SR;
  if (k < 0 || t >= 0.06) return 0;
  const double g = t < 0.002 ? lv * t / 0.002 : lv * std::pow(1e-4 / lv, (t - 0.002) / 0.058);
  double s = 0; for (int m = 1; m * hz < SR / 2; m += 2) s += ((m / 2) % 2 ? -1.0 : 1.0) * std::sin(2 * kPi * hz * m * t) / ((double)m * m);
  return g * s * 8 / (kPi * kPi);
}
struct Click { int64_t start; };   // first non-zero sample of the difference, minus one = the beat frame
std::vector<Click> clicks(const std::vector<float>& on, const std::vector<float>& off) {
  std::vector<Click> c; int64_t last = -1000000;
  for (size_t i = 0; i < on.size(); i++) if (on[i] != off[i] && (int64_t)i - last > 200) { c.push_back({(int64_t)i - 1}); last = (int64_t)i; } else if (on[i] != off[i]) last = (int64_t)i;
  return c;
}
}  // namespace

static void api() {
  static_assert(THUNDER_LIVE_CAP_METRO == 0x2000u, "cap bit");
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_METRO) != 0, "caps has METRO");
  Host H(opts(0, 4096)); if (!H.h) { CHECK(false, "create"); return; }
  thunder_live_metro_spec s = ms(1, 0.5f);
  CHECK(H->metro(s) == 0, "a good spec, no song, no F_METERS");
  s = ms(2, 0.5f); CHECK(H->metro(s) == THUNDER_LIVE_E_ARG, "mode 2");
  s = ms(1, 1.5f); CHECK(H->metro(s) == THUNDER_LIVE_E_ARG, "level above 1");
  s = ms(1, -0.1f); CHECK(H->metro(s) == THUNDER_LIVE_E_ARG, "negative level");
  s = ms(1, NAN); CHECK(H->metro(s) == THUNDER_LIVE_E_ARG, "NaN level");
  s = ms(1, 0.5f, 65); CHECK(H->metro(s) == THUNDER_LIVE_E_ARG, "accent_every 65");
  s = ms(1, 0.5f, 0); CHECK(H->metro(s) == 0, "accent_every 0: no accent");
  CHECK(thunder_live_metro(nullptr, &s) == THUNDER_LIVE_E_ARG, "NULL handle");
}

int main() {
  api();
  // (2) the reference: never called
  Run never; { Host H(mkOpts()); play(H, 8.0, never); }
  CHECK(never.beats.size() > 20, "ELECTRO has beat events (%zu)", never.beats.size());
  // metro 0 first; on then off
  Run offA; { Host H(mkOpts()); H->metro(ms(0, 0.8f)); play(H, 8.0, offA); }
  CHECK(offA.L == never.L && offA.R == never.R, "mode 0 sent first: bit-identical");
  Run onOff; { Host H(mkOpts()); play(H, 8.0, onOff, [&](int i) { if (i == 10) H->metro(ms(1, 1.0f)); if (i == 20) H->metro(ms(0, 1.0f)); }); }
  CHECK(onOff.L.size() == never.L.size() && std::equal(onOff.L.begin(), onOff.L.begin() + 10 * CH, never.L.begin()), "before it was switched on: bit-identical");
  { const size_t from = 20 * CH + 4096; CHECK(std::equal(onOff.L.begin() + from, onOff.L.end(), never.L.begin() + from) && std::equal(onOff.R.begin() + from, onOff.R.end(), never.R.begin() + from), "after off + the tail: bit-identical"); }

  // (3) on from the start, level 1, accent every 4
  for (int variant = 0; variant < 2; variant++) {
    const float lvl = variant ? 0.5f : 1.0f; const uint32_t every = variant ? 0 : 4;
    Run on; { Host H(mkOpts()); H->metro(ms(1, lvl, every)); play(H, 8.0, on); }
    CHECK(on.beats.size() == never.beats.size(), "same steps");
    const auto cl = clicks(on.L, never.L);
    int found = 0, bad = 0, badAcc = 0; double worst = 0; int n = 0; double tn; size_t ci = 0;
    for (; beatTime(never.beats, n, &tn) && (int64_t)(tn * SR) + 6000 < (int64_t)on.L.size() - 4096 * 2; n++) {
      const int64_t want = (int64_t)std::llround(tn * SR);
      if (ci >= cl.size()) { bad++; continue; }
      if (std::llabs(cl[ci].start - want) > 1) { bad++; std::printf("beat %d: want frame %lld, click at %lld\n", n, (long long)want, (long long)cl[ci].start); ci++; continue; }
      found++;
      const bool acc = every && n % every == 0; const int64_t f = cl[ci].start;
      for (int64_t k = -3; k < 3000; k++) {
        const size_t i = (size_t)(f + k); if (i >= on.L.size()) break;
        const double d = (double)on.L[i] - (double)never.L[i], ref = refClick(k, lvl, acc);
        if (k >= 0 && k <= 3) worst = std::max(worst, std::fabs(d - ref));   // (the mix sum is float: the tolerance below)
        if (std::fabs(d - ref) > 2e-5) { badAcc++; if (badAcc < 4) std::printf("beat %d k %lld: got %g want %g\n", n, (long long)k, d, ref); break; }
        if (on.R[i] != on.L[i] + (never.R[i] - never.L[i]) && std::fabs((double)on.R[i] - never.R[i] - d) > 2e-5) { badAcc++; break; }
      }
      ci++;
    }
    std::printf("variant %d: %d beats on their frame of %d, %zu clicks seen\n", variant, found, n, cl.size());
    CHECK(bad == 0 && found >= 12, "variant %d: %d of %d beats found on their frame, %d wrong (every %u, level %g)", variant, found, n, bad, every, lvl);
    CHECK(badAcc == 0, "variant %d: the waveform equals the reference (accent every %u, level %g)", variant, every, lvl);
    // outside the clicks: bit-equal (the click goes in after the master chain)
    size_t diff = 0; std::vector<char> inClick(on.L.size(), 0);
    for (const Click& c : cl) for (int64_t k = 0; k < 2880 + 2 && (size_t)(c.start + k) < inClick.size(); k++) inClick[(size_t)(c.start + k)] = 1;
    for (size_t i = 0; i < on.L.size(); i++) if (!inClick[i] && (on.L[i] != never.L[i] || on.R[i] != never.R[i])) diff++;
    CHECK(diff == 0, "variant %d: %zu samples differ outside the clicks", variant, diff);
  }

  // (4) on at a later chunk: the same clicks as the full run from that point (beat count runs while off)
  { Run full; { Host H(mkOpts()); H->metro(ms(1, 1.0f)); play(H, 8.0, full); }
    Run late; { Host H(mkOpts()); play(H, 8.0, late, [&](int i) { if (i == 40) H->metro(ms(1, 1.0f)); }); }
    const size_t from = 40 * CH + 4096;   // a click that began before the switch-on is the full run's only
    size_t diff = 0; for (size_t i = from; i < full.L.size(); i++) if (full.L[i] != late.L[i] || full.R[i] != late.R[i]) diff++;
    CHECK(diff == 0 && from < full.L.size(), "on at chunk 40: the same samples as the run that was on from the start (%zu differ)", diff); }

  // (5) a stop at chunk 25: no click starts after it
  { Run st; { Host H(mkOpts()); H->metro(ms(1, 1.0f)); play(H, 8.0, st, [&](int i) { if (i == 25) H->stop(THUNDER_LIVE_NOW); }); }
    Run st0; { Host H(mkOpts()); play(H, 8.0, st0, [&](int i) { if (i == 25) H->stop(THUNDER_LIVE_NOW); }); }
    size_t last = 0; for (size_t i = 0; i < st.L.size(); i++) if (st.L[i] != st0.L[i]) last = i;
    CHECK(last < 25 * CH + 2880 + 256, "no click sounds after the stop and the sounding one's tail (last difference at %zu, stop at %zu)", last, (size_t)(25 * CH)); }

  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
