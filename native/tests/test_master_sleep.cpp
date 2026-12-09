// N1 master sleep: the master processor's sleep on silence is INAUDIBLE, i.e. bit for bit the same as a run that never sleeps.
//   test_master_sleep [seconds-of-silence]
// Two processors get the same input and the same settings; B has the sleep switched off (MasterProcessor::setSleep(false)). The input is sound, a long
// silence (long enough for the suppressor's analysis to settle, ~45 s: its power average has a 60 ms time constant and runs to zero), sound that starts in the
// middle of a block, a short silence (only the FFT skip), sound again, a long silence in which the suppressor setting changes (a wake), sound. Every output
// block of A is compared bit for bit with B's, and every meter message (all fields but `load`, the wall clock). Run with the suppressor ON and OFF, meters ON
// and OFF, three sample rates, 128-frame blocks and odd block sizes. A second check: A actually sleeps (the counters) after the tail, B never does, and A wakes
// on the first non-silent sample. Denormals are flushed as the live engine does (rt/ftz.h): the decaying states then reach exact zero.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "master/master.h"
#include "rt/ftz.h"

using namespace thunder;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

#define MS_SANITIZED 0
#if defined(__SANITIZE_ADDRESS__)
#undef MS_SANITIZED
#define MS_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#undef MS_SANITIZED
#define MS_SANITIZED 1
#endif
#endif

struct Gen {   // the same sound for both processors: noise bursts and chords, loud enough to work the compressor and the limiter
  uint64_t s = 0x9e3779b97f4a7c15ull; double ph[4] = {0, 0, 0, 0};
  double rnd() { s = s * 6364136223846793005ull + 1442695040888963407ull; return (double)(s >> 11) / 9007199254740992.0 * 2 - 1; }
  void next(double sr, double* l, double* r) {
    const double f[4] = {110, 331, 1250, 5100};
    double x = 0; for (int i = 0; i < 4; i++) { ph[i] += 6.283185307179586 * f[i] / sr; if (ph[i] > 6.283185307179586) ph[i] -= 6.283185307179586; x += std::sin(ph[i]) * (i == 0 ? 0.5 : 0.2); }
    const double n = rnd(); *l = x * 1.0 + n * 0.25; *r = x * 0.9 - n * 0.25 + 0.05 * std::sin(ph[1] * 3);
  }
};

struct Seg { double sec; bool sound; int act; };   // act: 0 none, 1 change the suppressor setting at the start of this segment

static bool sameMeter(const MasterMeter& a, const MasterMeter& b) {
  auto eq = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
  if (!(eq(a.inPk, b.inPk) && eq(a.outPk, b.outPk) && eq(a.tp, b.tp) && eq(a.inLu, b.inLu) && eq(a.outLu, b.outLu) && eq(a.comp, b.comp) && eq(a.compIn, b.compIn) && eq(a.lim, b.lim) && a.hasSup == b.hasSup)) return false;   // (load: wall clock)
  return !a.hasSup || std::memcmp(a.sup, b.sup, sizeof a.sup) == 0;
}

static MasterSet baseSet(bool sup, bool comp, bool lim) {
  MasterSet s; s.hasSup = s.hasComp = s.hasLim = true;
  s.sup.on = sup; s.sup.depth = 0.4; s.sup.sharp = 0.5; s.sup.sel = 4; s.sup.atk = 8; s.sup.rel = 90; s.sup.lo = 150; s.sup.hi = 12000; s.sup.mix = 1; s.sup.delta = false;
  s.comp.on = comp; s.comp.thr = -13.5; s.comp.ratio = 2; s.comp.atk = 10; s.comp.rel = 150; s.comp.autoRel = true; s.comp.knee = 6; s.comp.makeup = 1.5; s.comp.autoMakeup = true; s.comp.mix = 1; s.comp.hpf = 80;
  s.lim.on = lim; s.lim.drive = 3; s.lim.ceil = -1; s.lim.rel = 120; s.lim.look = 3; s.lim.tp = true;
  return s;
}

struct Result { uint32_t slept = 0, light = 0, meters = 0; double firstSleepSec = -1, usA = 0, usB = 0; long blocks = 0; };

static Result run(double sr, bool sup, bool comp, bool lim, bool meters, int blk, double longSil, bool delta, bool dither, const char* tag) {
  // dither: the silent stretches carry the effects hosts' anti-denormal dither (+-1e-18, alternating per frame, as FxHost adds it) and A / B run with the silence floor; C is the
  // unfloored, never-sleeping run, which A must stay within a hair of (the floor is the one approximation)
  Result R; ScopedFtz ftz;
  MasterProcessor A(sr, meters), B(sr, meters), C(sr, meters); B.setSleep(false); C.setSleep(false);
  if (dither) { A.setSilenceFloor(1e-15); B.setSilenceFloor(1e-15); }
  std::vector<float> cL((size_t)blk), cR((size_t)blk); double cMax = 0; long cDiff = 0;
  MasterSet s = baseSet(sup, comp, lim); s.sup.delta = delta; A.set(s); B.set(s); C.set(s);
  Gen gen; std::vector<float> aL((size_t)blk), aR((size_t)blk), bL((size_t)blk), bR((size_t)blk);
  const Seg segs[] = {{1.0, true, 0}, {longSil, false, 0}, {0.7, true, 0}, {2.0, false, 0}, {0.3, true, 0}, {longSil, false, 1}, {0.5, true, 0}, {1.5, false, 0}};
  long pos = 0; bool wasAsleep = false; bool woke = false; int firstBad = -1; bool bitOk = true, metOk = true;
  using clk = std::chrono::steady_clock; double tA = 0, tB = 0;
  for (const Seg& sg : segs) {
    // a segment starts at an odd frame offset, so a block is part silence, part sound
    const long end = pos + (long)(sg.sec * sr) + 37;
    if (sg.act == 1) { MasterSet t = baseSet(sup, comp, lim); t.sup.delta = delta; t.sup.depth = 0.7; t.sup.sel = 2.5; A.set(t); B.set(t); C.set(t); CHECK(!A.sleeping() || !sup, "%s: a changed suppressor setting must wake it", tag); }
    while (pos < end) {
      const int n = (int)std::min<long>(blk, end - pos);
      for (int i = 0; i < n; i++) { double l = 0, r = 0; if (sg.sound) gen.next(sr, &l, &r); else if (dither) { l = (i & 1) ? -1e-18 : 1e-18; r = l; } aL[(size_t)i] = bL[(size_t)i] = cL[(size_t)i] = (float)l; aR[(size_t)i] = bR[(size_t)i] = cR[(size_t)i] = (float)r; }
      const auto t0 = clk::now(); A.process(aL.data(), aR.data(), n); const auto t1 = clk::now(); B.process(bL.data(), bR.data(), n); const auto t2 = clk::now();
      if (dither) { C.process(cL.data(), cR.data(), n); for (int i = 0; i < n; i++) { const double d1 = std::fabs((double)aL[(size_t)i] - cL[(size_t)i]), d2 = std::fabs((double)aR[(size_t)i] - cR[(size_t)i]); cMax = std::max(cMax, std::max(d1, d2)); if (d1 != 0 || d2 != 0) cDiff++; } }
      tA += std::chrono::duration<double, std::micro>(t1 - t0).count(); tB += std::chrono::duration<double, std::micro>(t2 - t1).count(); R.blocks++;
      if (std::memcmp(aL.data(), bL.data(), (size_t)n * 4) != 0 || std::memcmp(aR.data(), bR.data(), (size_t)n * 4) != 0) { if (bitOk) firstBad = (int)pos; bitOk = false; }
      MasterMeter ma, mb; bool pa, pb;
      do { pa = A.popMeter(&ma); pb = B.popMeter(&mb); if (pa != pb || (pa && !sameMeter(ma, mb))) metOk = false; if (pa) R.meters++; } while (pa || pb);
      pos += n;
      const bool asleep = A.sleeping();
      if (asleep && R.firstSleepSec < 0) R.firstSleepSec = (double)pos / sr;
      if (wasAsleep && sg.sound && !asleep) woke = true;
      wasAsleep = asleep;
      CHECK(!B.sleeping() && B.supSleptCalls() == 0 && B.supLightHops() == 0, "%s: the switched-off processor slept", tag);
    }
  }
  R.slept = A.supSleptCalls(); R.light = A.supLightHops(); R.usA = tA / (double)R.blocks; R.usB = tB / (double)R.blocks;
  CHECK(bitOk, "%s: output differs from the never-sleeping run (first bad block at frame %d)", tag, firstBad);
  CHECK(metOk, "%s: meter messages differ", tag);
  if (dither) CHECK(cMax <= 1e-6, "%s: the floored run is %g from the unfloored one", tag, cMax);
  if (sup) {
    CHECK(R.slept > 0, "%s: the suppressor never slept (light hops %u)", tag, R.light);
    CHECK(R.light > 0, "%s: no all-zero window was skipped", tag);
    CHECK(woke, "%s: it did not wake on the sound after the long silence", tag);
  } else CHECK(R.slept == 0 && R.light == 0 && !A.sleeping(), "%s: suppressor off but it counted a sleep", tag);
  if (dither) std::printf("    floor vs none: max abs diff %.3g, %ld samples differ\n", cMax, cDiff);
  std::printf("%-34s %s  slept %6u quanta, light hops %5u, first asleep at %5.1f s, meters %4u, per block A %.1f us B %.1f us\n", tag, bitOk && metOk ? "bit-exact" : "DIFFERS  ", R.slept, R.light, R.firstSleepSec, R.meters, R.usA, R.usB);
  return R;
}

int main(int argc, char** argv) {
  const double longSil = argc > 1 ? std::atof(argv[1]) : (MS_SANITIZED ? 55.0 : 60.0);
  char tag[96];
  struct C { double sr; bool sup, comp, lim, meters; int blk; bool delta, dither; };
  std::vector<C> cs = {
    {48000, true, true, true, false, 128, false, false},    // ELECTRO's chain
    {44100, true, true, true, true, 128, false, false},     // meters on (the LiveHost's MASTERM watch)
    {96000, true, true, true, false, 128, false, false},
    {48000, false, true, true, false, 128, false, false},   // suppressor off: nothing to sleep, must stay identical
    {48000, true, false, false, false, 100, false, false},  // the suppressor alone, blocks that are not 128
    {44100, true, true, true, true, 480, true, false},      // delta (the suppressor's difference out), 480-frame blocks
    {48000, true, true, true, false, 128, false, true},     // the live engine: dither in the silences, silence floor on
    {44100, true, true, true, true, 256, false, true},
  };
  if (MS_SANITIZED) cs.erase(cs.begin() + 3, cs.end() - 3);
  for (const C& c : cs) {
    std::snprintf(tag, sizeof tag, "%.0f Hz sup%d comp%d lim%d met%d blk%d dl%d", c.sr, c.sup, c.comp, c.lim, c.meters, c.blk, c.delta);
    run(c.sr, c.sup, c.comp, c.lim, c.meters, c.blk, longSil, c.delta, c.dither, tag);
  }
  // the counter: after the tail the suppressor sleeps for (almost) every quantum of the rest of the silence, and wakes on the sound
  {
    ScopedFtz ftz; const double sr = 48000; MasterProcessor P(sr, false); P.set(baseSet(true, true, true));
    Gen g; std::vector<float> L(128), R(128);
    for (int b = 0; b < (int)(1.0 * sr / 128); b++) { for (int i = 0; i < 128; i++) { double l, r; g.next(sr, &l, &r); L[(size_t)i] = (float)l; R[(size_t)i] = (float)r; } P.process(L.data(), R.data(), 128); }
    CHECK(!P.sleeping(), "sleeping while the sound plays");
    long q = 0; while (!P.sleeping() && q < (long)(120 * sr / 128)) { std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); P.process(L.data(), R.data(), 128); q++; }
    const double t = (double)q * 128 / sr; CHECK(P.sleeping(), "never slept in 120 s of silence"); CHECK(t > 1.0, "slept after only %.2f s: the analysis tail was cut", t);
    const uint32_t s0 = P.supSleptCalls(); for (int b = 0; b < 1000; b++) { std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); P.process(L.data(), R.data(), 128); }
    CHECK(P.supSleptCalls() - s0 >= 990, "slept only %u of 1000 quanta", P.supSleptCalls() - s0);
    L[5] = 0.25f; P.process(L.data(), R.data(), 128); CHECK(!P.sleeping(), "still asleep after a non-zero sample"); CHECK(L[5] == 0.f, "the sample went in at once?");
    std::printf("counter: first asleep after %.1f s of silence, then %u quanta slept\n", t, P.supSleptCalls() - s0);
  }
  std::printf(fails ? "master_sleep: %d FAILED\n" : "master_sleep: ok\n", fails);
  return fails ? 1 : 0;
}
