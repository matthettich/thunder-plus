// FADE OUT WHEN IDLE (ctest `live_idle_fade`; 19 Dec, owner: an effect "kept making a slight noise for a long time" after the song stopped): thunder_live_idle_fade on the live host.
//   1. the API: 0 .. 3600 accepted, anything else E_ARG; the default is off (nothing fades, nothing rests).
//   2. stopped, no voice, no input for the idle time: the output gain goes to 0 over 2 s (linear), the output is then EXACTLY zero and every effect host rests.
//   3. a hand-played note brings it all back AT ONCE: the first quantum of the note already sounds (before it is voiced), the gain is 1 and the hosts are awake.
//   4. never while a play runs (the song keeps its full level for longer than the idle time); never with seconds 0; calling it again (the page's input ping) restarts the count.
//   5. a note pushed just after the quantum looked for input (the seam) and popped in that same quantum is heard from its first sample: not a muted quantum, then a step.
//   6. the same for a note sent long before, with a time: it comes due after the fade.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "live_common.h"
using namespace lt;

static Host* g_seamHost = nullptr;   // set: the next quantum's seam plays a note on it, once
extern void (*thunder_test_idle_seam)();   // live_host.cpp: called just after idleBegin
static void idleSeam() { if (Host* h = g_seamHost) { g_seamHost = nullptr; (*h)->noteOn(0, 0, 60, 1, 128, 0, 0, -1); } }

static double peakOf(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }

int main() {
  thunder_test_idle_seam = idleSeam;
  PadSet ps;
  Host H(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER, 4096)); if (!H.h) return 1;
  CHECK(H.song(electro()) == 0 && H.loadPads(ps) == 0, "a song and pads");
  int64_t frame = 0; std::vector<float> l, r;
  H.run(l, r, 4096, 512, frame);   // the pads are adopted a quantum later
  CHECK(H->idleFade(-1) == THUNDER_LIVE_E_ARG && H->idleFade(3601) == THUNDER_LIVE_E_ARG, "seconds out of range: E_ARG");
  // default off: a note, a long silence, nothing fades
  CHECK(H->noteOn(0, 0, 60, 1, 128, 0, 0, -1) == 0, "a note");
  l.clear(); r.clear(); H.run(l, r, 48000 * 6, 512, frame);
  CHECK(H->idleGainForTest() == 1.0 && !H->idleRestForTest(), "off by default: no fade after 6 s");
  // 2 s idle time
  CHECK(H->idleFade(2) == 0, "idle time 2 s");
  l.clear(); r.clear(); H.run(l, r, 91200, 512, frame);
  CHECK(H->idleGainForTest() == 1.0, "1.9 s after the input ping: still at full level (the count restarts at the ping)");
  l.clear(); r.clear(); H.run(l, r, 52800, 512, frame);   // 1 s into the 2 s fade
  const double g1 = H->idleGainForTest(); CHECK(g1 < 1.0 && g1 > 0.0, "fading: gain %g", g1);
  l.clear(); r.clear(); H.run(l, r, 48000 * 3, 512, frame);
  CHECK(H->idleGainForTest() == 0.0 && H->idleRestForTest(), "faded to 0 and the effect hosts rest");
  l.clear(); r.clear(); H.run(l, r, 4800, 512, frame);
  CHECK(peakOf(l, 0, l.size()) == 0.0 && peakOf(r, 0, r.size()) == 0.0, "the output is exactly silent");
  // a note: back at once, in its own first quantum
  CHECK(H->noteOn(0, 0, 60, 1, 128, 0, 0, -1) == 0, "a note while faded");
  l.clear(); r.clear(); H.run(l, r, 256, 128, frame);
  CHECK(H->idleGainForTest() == 1.0 && !H->idleRestForTest(), "gain 1 and the hosts awake");
  const double pk = peakOf(l, 0, 256); CHECK(pk > 0.02, "the note sounds in the first two quanta: peak %g", pk);
  // the page's ping restarts the count
  l.clear(); r.clear(); H.run(l, r, 48000 * 2 + 4800, 512, frame);   // 0.5 s of voice, then idle: nearly at the time
  for (int i = 0; i < 4; i++) { H->idleFade(2); l.clear(); r.clear(); H.run(l, r, 48000, 512, frame); }
  CHECK(H->idleGainForTest() == 1.0, "a ping each second keeps it at full level");
  // never while playing
  H->idleFade(1); thunder_live_play_opts po = playOpts(0); CHECK(H->play(po) == 0, "play");
  l.clear(); r.clear(); H.run(l, r, 48000 * 4, 512, frame);
  CHECK(H->idleGainForTest() == 1.0 && !H->idleRestForTest(), "never while a play runs (4 s on a 1 s idle time)");
  // seconds 0: off again
  CHECK(H->stop(-1) == 0, "stop"); H->idleFade(0);
  l.clear(); r.clear(); H.run(l, r, 48000 * 8, 512, frame);
  CHECK(H->idleGainForTest() == 1.0 && !H->idleRestForTest(), "seconds 0: never");
  // 5. a note that arrives inside the quantum: the same first quanta as a note that arrived before it
  {
    std::vector<float> out[2];
    for (int late = 0; late < 2; late++) {
      Host K(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER, 4096)); if (!K.h) return 1;
      int64_t f = 0; std::vector<float> a, b; K.song(electro()); K.loadPads(ps); K.run(a, b, 4096, 512, f); K->idleFade(1); K.run(a, b, 48000 * 4, 512, f);
      CHECK(K->idleGainForTest() == 0.0 && K->idleRestForTest(), "late %d: faded and resting", late);
      if (late) g_seamHost = &K; else K->noteOn(0, 0, 60, 1, 128, 0, 0, -1);
      b.clear(); K.run(out[late], b, 128, 128, f);
      CHECK(K->idleGainForTest() == 1.0 && !K->idleRestForTest(), "late %d: awake in the note's own quantum", late);
      K.run(out[late], b, 896, 128, f);
    }
    CHECK(g_seamHost == nullptr && peakOf(out[0], 0, 128) > 1e-3, "the seam ran; the note sounds in its first quantum (peak %g)", peakOf(out[0], 0, 128));
    CHECK(out[0] == out[1], "a note pushed just after idleBegin sounds like one pushed before the quantum (first quantum peak %g, expected %g)", peakOf(out[1], 0, 128), peakOf(out[0], 0, 128));
  }
  // 6. a note with a time, due after the output has faded: as if a ping had woken the output a quantum before
  {
    std::vector<float> out[2];
    for (int ping = 0; ping < 2; ping++) {
      Host K(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER, 4096)); if (!K.h) return 1;
      int64_t f = 0; std::vector<float> a, b; K.song(electro()); K.loadPads(ps); K.run(a, b, 4096, 512, f); K->idleFade(1);
      const int64_t due = 4096 + 128 * 1500;   // 4 s on
      CHECK(K->noteOn(0, 0, 60, 1, 128, 0, 0, due) == 0, "a note with a time");
      K.run(a, b, due - 128 - f, 128, f); CHECK(K->idleGainForTest() == 0.0 && K->idleRestForTest(), "faded and resting before it is due");
      if (ping) K->idleFade(1);
      K.run(a, b, 128, 128, f); K.run(out[ping], b, 128, 128, f);
      CHECK(K->idleGainForTest() == 1.0 && !K->idleRestForTest(), "ping %d: awake in the quantum it is due", ping);
      K.run(out[ping], b, 128 * 200, 128, f);
    }
    CHECK(out[0] == out[1] && peakOf(out[0], 0, out[0].size()) > 1e-3, "heard from its first sample (first quantum peak %g, expected %g)", peakOf(out[0], 0, 128), peakOf(out[1], 0, 128));
  }
  std::printf(g_fail ? "FAILED: %d of %d\n" : "all %d ok\n", g_fail ? g_fail : g_checks, g_checks);
  return g_fail ? 1 : 0;
}
