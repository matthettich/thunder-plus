// n1/android-devices: the output choice's arithmetic (android/app/src/main/cpp/out_select.h).
#include <cstdio>
#include "out_select.h"
using namespace tpa;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  CHECK(outBufClamp(0) == 0 && outBufClamp(16) == 16 && outBufClamp(8192) == 8192 && outBufClamp(15) == 0 && outBufClamp(8193) == 0 && outBufClamp(-4) == 0);
  int32_t ids[2] = {-1, -1};
  CHECK(outTries(0, ids) == 1 && ids[0] == 0);          // the default: one try
  CHECK(outTries(37, ids) == 2 && ids[0] == 37 && ids[1] == 0);   // a named device, then the default
  OutPeriod p = outPeriod(0);
  CHECK(!p.forced && p.frames == 0 && p.periods == 0);
  p = outPeriod(256);
  CHECK(p.forced && p.frames == 256 && p.periods == 3);
  p = outPeriod(9000);
  CHECK(!p.forced);                                         // out of range: AAudio's own size
  if (fails) { std::printf("%d failed\n", fails); return 1; }
  std::printf("out_select ok\n");
  return 0;
}
