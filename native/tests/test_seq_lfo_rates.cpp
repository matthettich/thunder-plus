// Build 782: the MOD LFO synced-rate table (index.html PLFO_RATES, stored as `rt`) has 29 entries (indices 9-28 appended). The table, the bound and lfoBpc.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#define private public   // lfoBpc / Lfo / PLFO_RATES_ are private: the test reads them directly
#include "seq/seq.h"
#undef private
using namespace thunder;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); fails++; } } while (0)
int main() {
  // the web's list, in beats (1 bar = 4), as printed by `grep -o "PLFO_RATES = \[[^]]*\]" index.html` on build 782
  const double web[29] = {1.0 / 8, 1.0 / 4, 1.0 / 2, 1, 2, 4, 8, 16, 32, 1.0 / 12, 1.0 / 6, 1.0 / 3, 2.0 / 3, 4.0 / 3, 8.0 / 3, 3.0 / 16, 3.0 / 8, 3.0 / 4, 3.0 / 2, 3, 6, 12, 20, 24, 28, 48, 64, 96, 128};
  Seq::Lfo M{}; M.rm = false;
  for (int i = 0; i < 29; i++) { M.rt = i; CHECK(Seq::lfoBpc(M, 4) == web[i], "rt %d: lfoBpc %.17g, web %.17g", i, Seq::lfoBpc(M, 4), web[i]); CHECK(Seq::PLFO_RATES_[i] == web[i], "PLFO_RATES_[%d]", i); }
  M.rt = 28; CHECK(Seq::lfoBpc(M, 4) == 128, "rt 28 (32 bars) is 128 beats");
  M.rt = 28; CHECK(Seq::lfoBpc(M, 8) == 128, "a synced rate does not follow the LPB");
  for (double bad : {-1.0, 29.0, 3.5, 1e9}) { M.rt = bad; CHECK(Seq::lfoBpc(M, 4) == 1, "rt %g is out of range: 1 beat", bad); }
  M.rt = NAN; CHECK(Seq::lfoBpc(M, 4) == 1, "rt NaN: 1 beat");
  M.rm = true; M.ln = 16; M.rt = 28; CHECK(Seq::lfoBpc(M, 4) == 4, "RATE LINES ignores rt");
  std::printf(fails ? "FAILED (%d)\n" : "PASS\n", fails);
  return fails ? 1 : 0;
}
