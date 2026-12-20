// IDLE GATE (19 Dec; the worklet's gateIn, tests/idle-gate.test.js): a track host whose slot keeps making sound on silent input (Vintage sampler hiss and hum, Degrade's noise floor, Lo-fi's DC offset)
// fades that slot out over 1 s and rests it once its INPUT has been under 1e-6 for 20 s with the clock stopped; input or the running clock wakes it at once; a playing song is untouched.
//   test_fx_idle_gate
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "fx/fxhost.h"
#include "rt/ftz.h"

using namespace thunder;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } else { std::printf("ok: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static constexpr double kSr = 48000.0;
static constexpr int kBlk = 128;

struct Kind { const char* name; int t; double p[12]; double noisy; };
static const Kind kKinds[] = {
  {"Vintage sampler (hiss and hum)", 103, {0, 128, 120, 1, 1, 1}, 1e-4},
  {"Degrade (noise floor, Follow 0)", 99, {8, 48000, 0.5, 0.2, 0, 0, 1}, 1e-3},
  {"Lo-fi (DeRez2: a DC offset on silence)", 21, {0.5, 0.5, 0.5, 1}, 1e-3},
};

struct Node {
  FxHost H{kSr}; long blk = 0; bool present = true; std::vector<float> L, R, bp;
  explicit Node(const Kind& k) : L(kBlk), R(kBlk), bp(kBlk) {
    FxEntry e; std::snprintf(e.key, kFxKey, "0:x%d", k.t); e.t = k.t; e.slot = 0; e.on = true; for (int i = 0; i < 12; i++) e.p[i] = k.p[i];
    FxPlan* p = H.plan(&e, 1); H.commit(p); delete p;
    present = H.chainSize() > 0;   // a build without the wasm effects (the MSVC core job) has no Lo-fi: the slot is left out and the sound passes
  }
  // one block: tone or silence; play: the beat clock runs. Returns the block's peak
  double step(bool tone, bool play) {
    for (int k = 0; k < kBlk; k++) { const float v = tone ? (float)(0.3 * std::sin((double)(blk * kBlk + k) * 0.05)) : 0.f; L[k] = v; R[k] = v; bp[k] = play ? (float)((double)blk * kBlk / kSr) : -1.f; }
    H.process(L.data(), R.data(), kBlk, (double)blk * kBlk / kSr, bp.data(), kBlk); blk++;
    double pk = 0; for (int k = 0; k < kBlk; k++) pk = std::fmax(pk, std::fmax(std::fabs(L[k]), std::fabs(R[k]))); return pk;
  }
  double run(double sec, bool tone, bool play) { double pk = 0; const long n = (long)std::ceil(sec * kSr / kBlk); for (long b = 0; b < n; b++) pk = std::fmax(pk, step(tone, play)); return pk; }
};

int main() {
  ScopedFtz ftz;
  for (const Kind& k : kKinds) {
    std::printf("-- %s\n", k.name);
    { Node N0(k); if (!N0.present) { std::printf("skipped: this build has no such effect\n"); continue; } }
    { Node N(k); N.run(1, true, false);
      const double early = N.run(10, false, false); CHECK(early > k.noisy, "still making sound 1-11 s after the input stopped: %g", early);
      const double mid = N.run(8, false, false); CHECK(mid > k.noisy, "and at 19 s: %g", mid);
      N.run(3.4, false, false);
      const double late = N.run(3, false, false); CHECK(late == 0.0, "exactly silent once faded and resting: %g", late);
      const double back = N.run(0.2, true, false); CHECK(back > 0.05, "input wakes it at once: %g", back);
      const double again = N.run(5, false, false); CHECK(again > k.noisy, "and the noise is back with it (the slot runs again): %g", again); }
    { Node N(k); N.run(1, true, true); N.run(30, false, true);
      const double pk = N.run(1, false, true); CHECK(pk > k.noisy, "a playing song is untouched, 30 s of silence on the track: %g", pk); }
  }
  std::printf(fails ? "FAILED: %d\n" : "all ok\n", fails);
  return fails ? 1 : 0;
}
