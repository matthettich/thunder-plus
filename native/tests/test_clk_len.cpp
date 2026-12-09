// NAT-011: the tempo-locked cores honour the beat clock's PUBLISHED length (ClkTr::bpn). The MODFX BeatClock keeps a zero-padded kBlock array whose length is its first block's (as the JS's `new Float32Array(ctx.block)`);
// when a later block is longer, the JS reads `undefined` past that length (every comparison false) and the native cores must not read the padding as beat 0.
#include <cmath>
#include <cstdio>
#include <vector>

#include "fx/clkcores.h"

using namespace thunder;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
  // clk_spb: a clock published 4 long, the block 128 long, first beat 10: the zero padding at [127] used to look like a wrap (b < a - 8) and add 16 to `cu` for good.
  { std::vector<float> bp(128, 0.f); for (int i = 0; i < 4; i++) bp[(size_t)i] = 10.f + 0.001f * (float)i;
    ClkSpb o(48000.0); const double spb0 = o.spb;
    const double r = clk_spb(o, bp.data(), 4, 128);
    CHECK(o.cu == 0, "clk_spb: the wrap counter must not move on a missing endpoint (cu = %g)", o.cu);
    CHECK(o.cn == 0 && r == spb0 && o.spb == spb0, "clk_spb: no slope from a missing endpoint (cn %g, spb %g)", o.cn, r);
    // a full-length clock still measures a slope
    std::vector<float> f(128); for (int i = 0; i < 128; i++) f[(size_t)i] = (float)(1.0 + 0.00005 * i);
    ClkSpb p(48000.0); clk_spb(p, f.data(), 128, 128);
    CHECK(p.sm && std::fabs(p.spb - 1.0 / 0.00005) < 1.0, "clk_spb: a full clock sets the tempo (spb %g)", p.spb); }
  // Step gate: pattern 3 has step 0 closed. The clock is 2 long (beat 0), the block 64: from sample 2 the clock is `undefined`, the gate opens; with the padding read as beat 0 it stayed shut.
  { std::vector<float> bp(64, 0.f); bp[1] = 0.0001f;
    StepGateCore c(48000.0); SgDp dp; dp.pat = 3; dp.div = 1; dp.len = 1; dp.depth = 1; dp.smooth = 0.3; ClkTr tr; tr.bp = bp.data(); tr.bpn = 2;
    std::vector<float> L(64, 1.f), R(64, 1.f); c.process(L.data(), R.data(), 64, dp, tr);
    CHECK(L[0] < 0.99f, "step gate: the published clock samples still gate (L[0] %g)", L[0]);
    CHECK(L[63] > 0.9f && R[63] > 0.9f, "step gate: past the clock's length the gate stays open (L[63] %g)", L[63]);
    StepGateCore d(48000.0); tr.bpn = 64; std::vector<float> L2(64, 1.f), R2(64, 1.f); d.process(L2.data(), R2.data(), 64, dp, tr);
    CHECK(L2[63] < 0.1f, "step gate: with the full length the same clock holds the gate shut (L[63] %g)", L2[63]); }
  if (fails) { std::printf("test_clk_len: %d failures\n", fails); return 1; }
  std::printf("test_clk_len: ok\n"); return 0;
}
