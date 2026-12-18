// N1 master EQ sleep: MasterEq sleeps (returns a block of +0 untouched) when its input is all +0 and every filter state is +0, and the sleep is INAUDIBLE: bit for bit the same as the chain with the
// sleep switched off (MasterChain::setSleep(false)), at the same silence floor.
//   test_master_eq_sleep
// Two MasterChains (EQ -> mastering -> safety limiter) get the same input and the same settings; B never sleeps. The input is sound, silence that carries the hosts' +-1e-18 dither (the floor turns it
// into exact zeros before the EQ), sound that starts mid-block, a short silence (the filters still ring: awake), silence long enough for the states to reach +0 (asleep), a band change DURING the sleep,
// sound, a held DC level under the floor's reach (must stay awake), and odd block sizes. Every output block is compared bit for bit. The EQ's own sleep is also checked directly on MasterEq: a state
// that has not decayed keeps it awake, a -0 sample or a non-zero one wakes it in that call, and a NaN coefficient never sleeps.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "master/chain.h"
#include "rt/ftz.h"

using namespace thunder;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Gen {
  uint64_t s = 0x9e3779b97f4a7c15ull; double ph[3] = {0, 0, 0};
  double rnd() { s = s * 6364136223846793005ull + 1442695040888963407ull; return (double)(s >> 11) / 9007199254740992.0 * 2 - 1; }
  void next(double sr, double* l, double* r) {
    const double f[3] = {55, 440, 6100}; double x = 0;
    for (int i = 0; i < 3; i++) { ph[i] += 6.283185307179586 * f[i] / sr; if (ph[i] > 6.283185307179586) ph[i] -= 6.283185307179586; x += std::sin(ph[i]) * (i == 0 ? 0.5 : 0.2); }
    const double n = rnd(); *l = x + n * 0.2; *r = x * 0.9 - n * 0.2;
  }
};

static MasterChainConfig cfg(int variant) {
  MasterChainConfig c = master_chain_fresh(true); c.mstOn = true; c.eqOn = true; c.nBands = 0;
  EqBand b;
  b.type = EqType::LowCut; b.f = 30; b.slope = 24; c.bands[c.nBands++] = b;
  b = EqBand(); b.type = EqType::Bell; b.f = variant ? 2500 : 1000; b.g = variant ? -4 : 3; b.q = 1.2; c.bands[c.nBands++] = b;
  b = EqBand(); b.type = EqType::HighShelf; b.f = 8000; b.g = -2; c.bands[c.nBands++] = b;
  b = EqBand(); b.type = EqType::HighCut; b.f = 18000; b.slope = 12; c.bands[c.nBands++] = b;
  return c;
}

enum Kind { SOUND, SILENT, DITHER, DC };
struct Seg { double sec; Kind k; int act; };   // act 1: new band settings at the start (a parameter change)

static void runCase(double sr, int blk, bool floorOn, const char* tag) {
  ScopedFtz ftz;
  MasterChain A(sr, 128), B(sr, 128); B.setSleep(false);
  if (floorOn) { A.setSilenceFloor(1e-15); B.setSilenceFloor(1e-15); }
  A.configure(cfg(0)); B.configure(cfg(0));
  Gen g; std::vector<float> aL((size_t)blk), aR((size_t)blk), bL((size_t)blk), bR((size_t)blk);
  const Seg segs[] = {{1.0, SOUND, 0}, {0.01, DITHER, 0}, {2.0, SOUND, 0}, {6.0, DITHER, 0}, {1.0, SOUND, 0}, {8.0, SILENT, 0}, {1.0, SOUND, 1}, {8.0, DITHER, 0},
                      {3.0, DITHER, 1}, {0.5, SOUND, 0}, {2.0, DC, 0}, {6.0, DITHER, 0}, {0.5, SOUND, 0}, {4.0, SILENT, 0}};
  long pos = 0, blocks = 0, asleepA = 0, asleepB = 0, diff = 0, firstSleepEdge = 0; bool lastSound = false, wasAsleep = false, woke = false, sleptInDc = false, sleptRinging = false;
  for (const Seg& sg : segs) {
    if (sg.act == 1) { A.configure(cfg(1)); B.configure(cfg(1)); }
    const long end = pos + (long)(sg.sec * sr) + 37;   // an odd offset: sound starts mid-block
    long segStart = pos; const bool prevSound = lastSound; lastSound = sg.k == SOUND;
    while (pos < end) {
      const int n = (int)std::min<long>(blk, end - pos);
      for (int i = 0; i < n; i++) {
        double l = 0, r = 0;
        if (sg.k == SOUND) g.next(sr, &l, &r);
        else if (sg.k == DITHER) { l = (i & 1) ? -1e-18 : 1e-18; r = l; }
        else if (sg.k == DC) { l = r = 1e-6; }
        aL[(size_t)i] = bL[(size_t)i] = (float)l; aR[(size_t)i] = bR[(size_t)i] = (float)r;
      }
      A.process(aL.data(), aR.data(), n); B.process(bL.data(), bR.data(), n);
      blocks++;
      if (std::memcmp(aL.data(), bL.data(), (size_t)n * 4) || std::memcmp(aR.data(), bR.data(), (size_t)n * 4)) { if (!diff) std::printf("    %s: first difference at frame %ld\n", tag, pos); diff++; }
      const bool asleep = A.eq().sleeping();
      if (asleep) { asleepA++; if (firstSleepEdge == 0) firstSleepEdge = pos; if (sg.k == DC) sleptInDc = true; if (prevSound && pos - segStart < (long)(0.0005 * sr)) sleptRinging = true; }
      if (B.eq().sleeping()) asleepB++;
      if (wasAsleep && sg.k == SOUND && !asleep) woke = true;
      wasAsleep = asleep; pos += n;
    }
  }
  CHECK(diff == 0, "%s: %ld blocks differ from the never-sleeping chain", tag, diff);
  CHECK(asleepB == 0, "%s: the switched-off chain slept", tag);
  if (floorOn) { CHECK(asleepA > 0, "%s: the EQ never slept", tag); CHECK(woke, "%s: no wake exercised", tag); }
  CHECK(!sleptInDc, "%s: the EQ slept on a held DC level", tag);
  CHECK(!sleptRinging, "%s: the EQ slept while its filters rang", tag);
  std::printf("%-30s %s  blocks %6ld, EQ asleep %6ld (%.0f%%)\n", tag, diff == 0 ? "bit-exact" : "DIFFERS  ", blocks, asleepA, 100.0 * (double)asleepA / (double)blocks);
}

static void direct() {
  ScopedFtz ftz;
  EqBand b[2]; b[0].type = EqType::LowCut; b[0].f = 40; b[0].slope = 24; b[1].type = EqType::Bell; b[1].f = 1000; b[1].g = 6; b[1].q = 1;
  MasterEq E; E.configure(48000, true, b, 2);
  float L[128], R[128];
  auto zero = [&](float v) { for (int i = 0; i < 128; i++) L[i] = R[i] = v; };
  zero(0.f); E.process(L, R, 128); CHECK(E.sleeping() && E.atRest(), "a fresh EQ on +0 must sleep");
  for (int i = 0; i < 128; i++) { L[i] = R[i] = (i == 5) ? 0.5f : 0.f; } E.process(L, R, 128); CHECK(!E.sleeping(), "an impulse must run");
  zero(0.f); E.process(L, R, 128); CHECK(!E.sleeping() && !E.atRest(), "state still ringing: must stay awake");
  int n = 0; while (!E.atRest() && n < 2000000) { zero(0.f); E.process(L, R, 128); n++; }
  CHECK(E.atRest(), "the filters never reached +0"); zero(0.f); E.process(L, R, 128); CHECK(E.sleeping(), "at rest on +0: must sleep");
  zero(0.f); L[17] = -0.f; E.process(L, R, 128); CHECK(!E.sleeping(), "a -0 sample must run the block");
  zero(0.f); E.process(L, R, 128); CHECK(E.sleeping(), "+0 again: asleep");
  zero(0.f); R[127] = 1e-30f; E.process(L, R, 128); CHECK(!E.sleeping(), "a tiny non-zero sample must wake it in that call");
  EqBand nanb; nanb.type = EqType::Bell; nanb.f = 1000; nanb.g = 0; nanb.q = 1; MasterEq F; F.configure(48000, true, &nanb, 1); F.setSleep(false); zero(0.f); F.process(L, R, 128); CHECK(!F.sleeping(), "sleep off: never");
  std::printf("direct MasterEq checks done (%d blocks to decay)\n", n);
}

// One NaN / Inf sample must not poison the EQ's biquad state: later sound still comes out (the guard after the EQ would otherwise silence the master until a reconfigure).
static void nanRecovers() {
  ScopedFtz ftz; MasterChain C(48000, 128); C.configure(cfg(0)); Gen g; float L[128], R[128];
  auto block = [&](bool bad) { for (int i = 0; i < 128; i++) { double l, r; g.next(48000, &l, &r); L[i] = (float)l; R[i] = (float)r; } if (bad) { L[7] = NAN; R[9] = INFINITY; } C.process(L, R, 128); };
  for (int b = 0; b < 8; b++) block(false);
  block(true);
  for (int b = 0; b < 400; b++) block(false);   // (the chain's own latency has to flush what was in it before the NaN)
  double e = 0; bool fin = true; for (int b = 0; b < 8; b++) { block(false); for (int i = 0; i < 128; i++) { fin = fin && std::isfinite(L[i]) && std::isfinite(R[i]); e += std::fabs(L[i]) + std::fabs(R[i]); } }
  CHECK(fin && e > 1.0, "after a NaN / Inf block the master EQ still passes sound (finite %d, energy %g)", (int)fin, e);
}

int main() {
  std::printf("N1 master EQ sleep: sleep on (A) vs off (B), bit for bit\n");
  runCase(48000, 128, true, "48k, 128, floor");
  runCase(44100, 100, true, "44.1k, 100, floor");
  runCase(96000, 128, true, "96k, 128, floor");
  runCase(48000, 128, false, "48k, 128, no floor");
  direct();
  nanRecovers();
  std::printf("%s (%d failure(s))\n", fails ? "FAILED" : "PASSED", fails);
  return fails ? 1 : 0;
}
