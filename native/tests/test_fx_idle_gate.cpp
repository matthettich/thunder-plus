// IDLE GATE (19 Dec; the worklet's gateIn, tests/idle-gate.test.js): a track host whose slot keeps making sound on silent input (Vintage sampler hiss and hum, Degrade's noise floor, Lo-fi's DC offset)
// fades that slot out over 1 s and rests it once its INPUT has been under 1e-6 for 20 s with the clock stopped; input or the running clock wakes it at once; a playing song is untouched.
// (21 Dec) Only a QUIET slot is gated: one still loud (a frozen grain, a delay in self-oscillation) is left alone; and a note of NOTES FROM is input: it wakes the slot and holds it awake until its note-off.
//   test_fx_idle_gate
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "fx/fxhost.h"
#include "fx/fxmod.h"
#include "rt/ftz.h"
#include "rt/json.h"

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
  FxHost H{kSr}; long blk = 0; bool present = true; float amp = 0.3f; std::vector<float> L, R, bp;
  explicit Node(const Kind& k) : L(kBlk), R(kBlk), bp(kBlk) {
    FxEntry e; std::snprintf(e.key, kFxKey, "0:x%d", k.t); e.t = k.t; e.slot = 0; e.on = true; for (int i = 0; i < 12; i++) e.p[i] = k.p[i];
    FxPlan* p = H.plan(&e, 1); H.commit(p); delete p;
    present = H.chainSize() > 0;   // a build without the wasm effects (the MSVC core job) has no Lo-fi: the slot is left out and the sound passes
  }
  // pump GRAIN: `lvl` of tone recorded for 2 s, then frozen (the slot sounds for ever at a level that follows lvl)
  explicit Node(float lvl) : amp(lvl), L(kBlk), R(kBlk), bp(kBlk) { grain(false); if (!present) return; run(2, true, false); grain(true); }
  void grain(bool freeze) {
    JsonDoc d; d.parse(freeze ? "{\"type\":\"pgrain\",\"on\":true,\"pump\":{\"mix\":100,\"freeze\":1}}" : "{\"type\":\"pgrain\",\"on\":true,\"pump\":{\"mix\":100}}");
    int pt = -1; for (int i = 0; i < kPumpTypes; i++) if (fx_pump_key(i) && !std::strcmp(fx_pump_key(i), "grain")) pt = i;
    FxEntry e; if (pt < 0 || !fx_entry_pump(d.root(), 0, pt, &e, nullptr, nullptr)) { present = false; return; }
    FxPlan* p = H.plan(&e, 1); H.commit(p); delete p; present = H.chainSize() > 0;
  }
  void note(int status, int d1, int d2) { H.pmidi(0, (double)blk * kBlk / kSr, status, d1, d2); }
  // one block: tone or silence; play: the beat clock runs. Returns the block's peak
  double step(bool tone, bool play) {
    for (int k = 0; k < kBlk; k++) { const float v = tone ? (float)((double)amp * std::sin((double)(blk * kBlk + k) * 0.05)) : 0.f; L[k] = v; R[k] = v; bp[k] = play ? (float)((double)blk * kBlk / kSr) : -1.f; }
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
  { std::printf("-- pump GRAIN, frozen\n");
    Node N(0.3f);
    if (!N.present) std::printf("skipped: this build has no pump effects\n");
    else {
      N.run(25, false, false); const double held = N.run(1, false, false); CHECK(held > 0.1, "loud and held on purpose: still sounding after 25 s: %g", held);
      N.note(0x90, 60, 100); N.run(0.1, false, false); const double nt = N.run(1.9, false, false); CHECK(nt > 0.1, "a note, 0.1 to 2 s after it: %g", nt);
      N.note(0x80, 60, 0); N.run(60, false, false); const double min1 = N.run(1, false, false); CHECK(min1 > 0.1, "and a minute later: %g", min1);
    }
  }
  { std::printf("-- pump GRAIN, frozen and quiet, played by NOTES FROM\n");
    Node N(0.003f);
    if (N.present) {
      N.run(15, false, false); const double q = N.run(4, false, false); CHECK(q > 1e-4 && q < 0.02, "a quiet sound held at 15-19 s: %g", q);
      N.run(2.5, false, false); const double rest = N.run(3, false, false); CHECK(rest == 0.0, "rested by 21.5 s: %g", rest);
      N.note(0x90, 60, 100); N.run(0.1, false, false); const double nt = N.run(1.9, false, false); CHECK(nt > 0.2 * q, "a note wakes it, and it sounds on 0.1 to 2 s after: %g", nt);
      N.run(30, false, false); const double hold = N.run(1, false, false); CHECK(hold > 0.2 * q, "held for 32 s: not gated: %g", hold);
      N.note(0x90, 60, 0); N.run(21.5, false, false); const double off = N.run(1, false, false); CHECK(off == 0.0, "let go (note-on velocity 0): rested 21.5 s later: %g", off);
      N.note(0x90, 60, 100); N.note(0x90, 64, 100); N.run(1, false, false); N.note(0xB0, 123, 0); N.run(21.5, false, false); const double an = N.run(1, false, false); CHECK(an == 0.0, "all notes off lets go of every note: %g", an);
    }
  }
  { const Kind osc = {"Cross mod with its own oscillator (loud on silence)", 19, {0, 0.5, 0.5, 0.5, 1, 48, 1}, 0.02}; std::printf("-- %s\n", osc.name);
    Node N(osc); if (!N.present) std::printf("skipped: this build has no such effect\n");
    else { N.run(1, true, false); N.run(60, false, false); const double a = N.run(2, false, false); CHECK(a > osc.noisy, "a loud slot still sounds after 60 s of silent input: %g", a); } }
  std::printf(fails ? "FAILED: %d\n" : "all ok\n", fails);
  return fails ? 1 : 0;
}
