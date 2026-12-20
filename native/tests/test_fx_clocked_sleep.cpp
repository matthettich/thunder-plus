// N1 clocked sleep: a track host whose only `ck` 3 slots are Retrigger (93), Beat scramble (101) and Glitch (102) sleeps once the transport is stopped, its input has been exactly zero for 14 s and each
// core is at rest (RetrigCore / ScrambleCore / GlitchCore::atRest), and the sleep is INAUDIBLE: bit for bit the same as a host that never sleeps (FxHost::setClockedSleep(false), the worklet's rule: `ck` 3
// never sleeps).
//   test_fx_clocked_sleep
// Two hosts get the same chain, the same input, the same clock, lanes and parameter changes; B has the clocked sleep switched off. The script: sound with the transport running, the transport stopped, sound
// for a while, a long silence (A must fall asleep, after the 14 s rule; B never does), sound that starts on a block edge (A must wake in that same block), silence again, the transport STARTING while the
// host sleeps (a silent block of the running clock: awake, and then sound), silence, a PARAMETER CHANGE during the sleep (psetAt) and sound, silence and the RTG lane engaging the Retrigger during the sleep
// and sound. Every output block of A is compared with B's bit for bit after the dither floor: a block whose every sample is at or under 1e-15 (the anti-denormal dither of an awake host, +-1e-18) is
// zero, as MasterProcessor::setSilenceFloor treats it (the live engine runs with that floor; the unfloored difference is the 1e-18 dither itself and is checked to be that small).
// The cases that must STAY AWAKE are checked the same way: a Retrigger that is on and frozen on a loop (it plays forever with no input), Beat grains (it free-runs), a running clock with silence.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "fx/fxhost.h"
#include "rt/ftz.h"

using namespace thunder;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static constexpr double kSr = 48000.0;
static int kBlk = 128;   // (127 in the odd-block runs: the dither's sign then no longer follows the ring position)

struct Gen {   // the same sound for both hosts: a chord and noise that is never exactly zero
  uint64_t s = 0x9e3779b97f4a7c15ull; double ph[3] = {1.5707963267948966, 0, 0};
  double rnd() { s = s * 6364136223846793005ull + 1442695040888963407ull; return (double)(s >> 11) / 9007199254740992.0 * 2 - 1; }
  void next(double* l, double* r) {
    const double f[3] = {110, 331, 1250}; double x = 0;
    for (int i = 0; i < 3; i++) { x += std::sin(ph[i]) * (i == 0 ? 0.4 : 0.15); ph[i] += 6.283185307179586 * f[i] / kSr; if (ph[i] > 6.283185307179586) ph[i] -= 6.283185307179586; }
    const double n = rnd(); *l = x + n * 0.2 + 0.05; *r = x * 0.9 - n * 0.2 - 0.05;
  }
};

struct Entry { int t; double p[12]; };
// Retrigger {mode, div, decay, pitch, gate, mix}; Scramble {div, chance, rev, keep, vary, seed, xf, mix}; Glitch {div, chance, stut, rev, pitch, tape, crush, gate, vary, seed, mix}
static Entry retrig(double mode = 0, double mix = 1) { Entry e{93, {}}; const double p[6] = {mode, 2, 0.1, 0, 0.8, mix}; for (int i = 0; i < 6; i++) e.p[i] = p[i]; return e; }
static Entry scramble(double mix = 1) { Entry e{101, {}}; const double p[8] = {1, 0.7, 0.3, 0, 0, 3, 5, mix}; for (int i = 0; i < 8; i++) e.p[i] = p[i]; return e; }
static Entry glitch(double mix = 1) { Entry e{102, {}}; const double p[11] = {1, 0.8, 0.5, 0.3, 0.3, 0.3, 0.3, 0.3, 0, 7, mix}; for (int i = 0; i < 11; i++) e.p[i] = p[i]; return e; }
// Pitch delay (97) {kind, mode, time ms, fb, pitch, pitch2, tone, size, wow, mix}: a slot that is NOT a clocked core, with a tail and a nap of its own (slotNap)
static Entry pdelay(double fb) { Entry e{97, {}}; const double p[10] = {0, 0, 400, fb, 0, -12, 0.5, 0.6, 0, 0.5}; for (int i = 0; i < 10; i++) e.p[i] = p[i]; return e; }
static Entry grains(double freeze = 0) { Entry e{100, {}}; const double p[12] = {1, 0.5, 0.4, 0.2, 0.1, 0, 0, 0.1, 0.3, 0.3, freeze, 1}; for (int i = 0; i < 12; i++) e.p[i] = p[i]; return e; }

static void setChain(FxHost& H, const std::vector<Entry>& es) {
  std::vector<FxEntry> v;
  for (size_t i = 0; i < es.size(); i++) { FxEntry e; std::snprintf(e.key, kFxKey, "%d:clk%d", (int)i, es[i].t); e.t = es[i].t; e.slot = (int)i; e.on = true; for (int k = 0; k < 12; k++) e.p[k] = es[i].p[k]; v.push_back(e); }
  FxPlan* p = H.plan(v.data(), (int)v.size()); H.commit(p); delete p;
}

struct Seg { double sec; bool sound; bool run; int act; };   // run: the transport runs; act: 1 psetAt a new mix on slot 0 at the start, 2 RTG lane to 1 (Retrigger engages), 3 RTG lane back to -1
struct Verdict { long blocks = 0, asleepA = 0, asleepB = 0, diffBlocks = 0, loudAsleep = 0; double firstSleepAfterSilence = -1, maxRaw = 0, energyDuringLast = 0; bool woke = false; };

static inline float flo(float x, bool low) { return low ? 0.f : x; }

// plays `segs` through two hosts; wakeMust: after the first sound segment that follows a sleep, A must have been awake in the block that carries the first sound sample
static Verdict play(const std::vector<Entry>& chain, const std::vector<Seg>& segs, const char* tag, bool wantSleep) {
  Verdict V; ScopedFtz ftz;
  FxHost A(kSr), B(kSr); B.setClockedSleep(false); setChain(A, chain); setChain(B, chain);
  Gen gen; std::vector<float> aL((size_t)kBlk), aR((size_t)kBlk), bL((size_t)kBlk), bR((size_t)kBlk), bp((size_t)kBlk);
  long pos = 0; double beat = 0; double silSince = -1; bool wasAsleep = false;
  for (const Seg& sg : segs) {
    const double t0 = (double)pos / kSr;
    if (sg.act == 1) { Entry e = chain[0]; e.p[e.t == 93 ? 5 : e.t == 101 ? 7 : e.t == 102 ? 10 : 11] = 0.6; A.psetAt(t0, 0, e.p); B.psetAt(t0, 0, e.p); }
    if (sg.act == 2) { A.lane(10, 1, t0); B.lane(10, 1, t0); }
    if (sg.act == 3) { A.lane(10, -1, t0); B.lane(10, -1, t0); }
    const long end = pos + (long)(sg.sec * kSr);
    while (pos < end) {
      const double t = (double)pos / kSr;
      for (int i = 0; i < kBlk; i++) { double l = 0, r = 0; if (sg.sound) gen.next(&l, &r); aL[(size_t)i] = bL[(size_t)i] = (float)l; aR[(size_t)i] = bR[(size_t)i] = (float)r; bp[(size_t)i] = sg.run ? (float)(beat + 2.0 * i / kSr) : -1.f; }
      if (sg.run) beat = std::fmod(beat + 2.0 * kBlk / kSr, 16.0);
      if (sg.sound) silSince = -1; else if (silSince < 0) silSince = t;
      A.process(aL.data(), aR.data(), kBlk, t, bp.data(), kBlk); B.process(bL.data(), bR.data(), kBlk, t, bp.data(), kBlk);
      V.blocks++; if (A.asleep()) V.asleepA++; if (B.asleep()) V.asleepB++;
      if (A.asleep() && V.firstSleepAfterSilence < 0 && silSince >= 0) V.firstSleepAfterSilence = t - silSince;
      if (wasAsleep && sg.sound) { V.woke = true; CHECK(!A.asleep(), "%s: A did not wake in the block that carries the sound (t = %.3f)", tag, t); }
      wasAsleep = A.asleep();
      float ma = 0, mb = 0; for (int i = 0; i < kBlk; i++) { ma = std::fmax(ma, std::fmax(std::fabs(aL[(size_t)i]), std::fabs(aR[(size_t)i]))); mb = std::fmax(mb, std::fmax(std::fabs(bL[(size_t)i]), std::fabs(bR[(size_t)i]))); }
      const bool lowA = ma <= 1e-15f, lowB = mb <= 1e-15f;   // the silence floor, per block
      if (A.asleep() && !lowB) { V.loudAsleep++; }   // A slept through a block whose never-sleeping twin is audible: that must not happen
      if (sg.sound == false && !lowB) V.energyDuringLast += mb;
      V.maxRaw = std::fmax(V.maxRaw, std::fabs((double)ma - (double)mb));
      bool same = true;
      for (int i = 0; i < kBlk && same; i++) { const float x = flo(aL[(size_t)i], lowA), y = flo(bL[(size_t)i], lowB), u = flo(aR[(size_t)i], lowA), v = flo(bR[(size_t)i], lowB); if (std::memcmp(&x, &y, 4) || std::memcmp(&u, &v, 4)) same = false; }
      if (!same && V.diffBlocks == 0) { for (int i = 0; i < kBlk; i++) if (std::memcmp(&aL[(size_t)i], &bL[(size_t)i], 4)) { std::printf("    sample %d: A %.9g B %.9g (max %g %g)\n", i, aL[(size_t)i], bL[(size_t)i], ma, mb); break; } }
      if (!same) { if (V.diffBlocks == 0) std::printf("    %s: first differing block at t = %.4f s (asleep A %d)\n", tag, t, (int)A.asleep()); V.diffBlocks++; }
      pos += kBlk;
    }
  }
  CHECK(V.diffBlocks == 0, "%s: %ld blocks differ from the never-sleeping run", tag, V.diffBlocks);
  CHECK(V.asleepB == 0, "%s: the switched-off host slept", tag);
  CHECK(V.loudAsleep == 0, "%s: slept through %ld audible blocks", tag, V.loudAsleep);
  if (wantSleep) {
    CHECK(V.asleepA > 0, "%s: never slept", tag);
    CHECK(V.firstSleepAfterSilence >= 14.0, "%s: slept after only %.2f s of silence (the rings need 14 s)", tag, V.firstSleepAfterSilence);
    CHECK(V.woke, "%s: no wake was exercised", tag);
  } else CHECK(V.asleepA == 0, "%s: slept %ld blocks and must stay awake", tag, V.asleepA);
  std::printf("%-44s %s  blocks %6ld, A asleep %6ld (%.0f%%), first asleep after %5.1f s of silence\n", tag, V.diffBlocks == 0 ? "bit-exact" : "DIFFERS  ", V.blocks, V.asleepA, 100.0 * (double)V.asleepA / (double)V.blocks, V.firstSleepAfterSilence);
  return V;
}

int main() {
  // the script of the task: silence -> sound -> silence -> transport start; a parameter change during sleep
  const std::vector<Seg> script = {
    {2.0, true, true, 0},     // sound, transport running
    {1.0, true, false, 0},    // transport stopped, sound
    {20.0, false, false, 0},  // silence, stopped: sleeps after 14 s
    {1.5, true, false, 0},    // sound onset on a block edge while asleep: wakes in that block
    {20.0, false, false, 0},  // sleeps again
    {1.0, false, true, 0},    // the transport STARTS (silent): awake while the clock runs
    {1.0, true, true, 0},     // sound with the clock running
    {1.0, true, false, 0},    // stopped again, sound
    {20.0, false, false, 0},  // sleeps
    {1.5, true, false, 1},    // PARAMETER CHANGE (mix) at the start of the sound
    {20.0, false, false, 0},  // sleeps
    {1.0, false, false, 1},   // a parameter change while silent (and asleep): never differs
    {16.0, false, false, 0},
    {0.5, true, false, 0},
    {20.0, false, false, 0},
  };
  // transport start into sound straight out of a sleep (the cores read their rings with the clock running)
  const std::vector<Seg> startFromSleep = {
    {2.0, true, true, 0}, {1.0, true, false, 0}, {20.0, false, false, 0},
    {3.0, true, true, 0},     // the clock starts WITH sound while asleep
    {1.0, true, false, 0}, {20.0, false, false, 0}, {1.0, false, true, 0}, {2.0, true, true, 0},
  };
  std::printf("N1 clocked sleep: sleep on (A) vs the never-sleeping host (B), bit for bit after the 1e-15 floor\n");
  const struct { const char* name; std::vector<Entry> chain; } cases[] = {
    {"Retrigger (off between hits)", {retrig()}},
    {"Beat scramble", {scramble()}},
    {"Glitch sequencer", {glitch()}},
    {"Retrigger + scramble + glitch", {retrig(), scramble(), glitch()}},
  };
  for (const auto& c : cases) {
    char tag[96];
    std::snprintf(tag, sizeof tag, "%s", c.name); play(c.chain, script, tag, true);
    std::snprintf(tag, sizeof tag, "%s, start from sleep", c.name); play(c.chain, startFromSleep, tag, true);
  }
  // MUST STAY AWAKE
  { // a Retrigger that is on (mode 1) and has captured sound plays its loop for ever with no input and the transport stopped
    const std::vector<Seg> hold = {{2.0, true, true, 0}, {1.0, true, false, 0}, {20.0, false, false, 0}};
    Verdict v = play({retrig(1)}, hold, "Retrigger ON (mode 1): frozen loop", false);
    CHECK(v.energyDuringLast > 0, "the frozen loop made no sound while silent: the test does not hold anything");
    const std::vector<Seg> lane = {{2.0, true, true, 0}, {1.0, true, false, 2}, {20.0, false, false, 0}};   // engaged by the RTG lane
    v = play({retrig()}, lane, "Retrigger engaged by the RTG lane", false);
    CHECK(v.energyDuringLast > 0, "the lane-engaged loop made no sound while silent");
  }
  { // Beat grains free-runs: never at rest, even with freeze held, even silent and stopped
    const std::vector<Seg> g = {{2.0, true, true, 0}, {1.0, true, false, 0}, {20.0, false, false, 0}};
    play({grains(0)}, g, "Beat grains", false);
    play({grains(1)}, g, "Beat grains, frozen buffer", false);
    play({retrig(), grains(0)}, g, "Retrigger + grains", false);
  }
  { // the clock running with silence: awake
    const std::vector<Seg> r = {{2.0, true, true, 0}, {20.0, false, true, 0}};
    play({scramble()}, r, "Beat scramble, clock running", false);
    play({glitch()}, r, "Glitch, clock running", false);
  }
  { // ANOTHER EFFECT IN THE HOST (Fable review, 9 Dec): the clocked sleep stops every slot, so it is only taken when every other slot is off or in its own nap (FxHost::clkChainRest).
    // A pitch delay in front of (and behind) a Glitch: its tail is under the host's 1e-6 for 14 s while it is still running (the delay naps only 30 s after it is under 1e-9). Sleeping then
    // would cut the tail (the never-sleeping run still has about 1e-12 there) and freeze the delay line, which comes back under the next sound (measured on the first version: 3000 blocks
    // differ in the silence, and the sound after it by an ulp). So the host sleeps only once the delay naps: later than 14 s, and bit for bit.
    const std::vector<Seg> tail = {{2.0, true, true, 0}, {1.0, true, false, 0}, {100.0, false, false, 0}, {1.5, true, false, 0}, {3.0, true, true, 0}};
    Verdict v = play({pdelay(0.9), glitch()}, tail, "Pitch delay (long tail) + glitch", true);
    CHECK(v.firstSleepAfterSilence >= 21.0, "slept %.1f s into the silence: before the idle gate has rested the pitch delay (20 s of silent input + its 1 s fade; its own nap is 30 s)", v.firstSleepAfterSilence);
    v = play({glitch(), pdelay(0.9)}, tail, "Glitch + pitch delay (long tail)", true);
    CHECK(v.firstSleepAfterSilence >= 21.0, "slept %.1f s into the silence: before the idle gate has rested the pitch delay (20 s of silent input + its 1 s fade; its own nap is 30 s)", v.firstSleepAfterSilence);
    // a short tail; sound, a clock start and a parameter change out of that sleep
    const std::vector<Seg> nap = {{2.0, true, true, 0}, {1.0, true, false, 0}, {60.0, false, false, 0}, {1.5, true, false, 0}, {60.0, false, false, 0}, {3.0, true, true, 0}, {1.0, true, false, 0}, {60.0, false, false, 0}, {1.5, true, false, 1}};
    play({pdelay(0.3), glitch()}, nap, "Pitch delay (napping) + glitch", true);
    play({scramble(), pdelay(0.3), retrig()}, nap, "Scramble + pitch delay (napping) + retrigger", true);
  }
  { // ODD BLOCKS (Fable review): the dither's sign goes by the index in the block, so with 127-frame blocks what a run writes into a ring is not what was there a lap before: a slept block
    // must write the ring, not step over it (the cores' skip()). Start from sleep reads the ring a bar back.
    kBlk = 127;
    play({scramble()}, startFromSleep, "Beat scramble, 127-frame blocks", true);
    play({glitch()}, startFromSleep, "Glitch, 127-frame blocks", true);
    play({retrig(), scramble(), glitch()}, script, "Retrigger + scramble + glitch, 127-frame blocks", true);
    kBlk = 128;
  }
  { // a Retrigger that was engaged and then released sleeps once its repeat has faded out
    const std::vector<Seg> rel = {{2.0, true, true, 0}, {1.0, true, false, 2}, {1.0, true, false, 3}, {20.0, false, false, 0}, {1.0, true, false, 0}, {20.0, false, false, 0}};
    play({retrig()}, rel, "Retrigger engaged, released", true);
  }
  std::printf("%s (%d failure(s))\n", fails ? "FAILED" : "PASSED", fails);
  return fails ? 1 : 0;
}
