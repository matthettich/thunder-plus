// F4d: the output buffer tuner's arithmetic (android/app/src/main/cpp/buf_tune.h) with the Fold's own numbers of 29 Nov.
#include <cstdio>
#include "buf_tune.h"
using namespace tpa;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  // the Fold: 48 kHz, burst 96, capacity 1536: AAudio keeps one burst back, so 1440 is the ceiling (the old code aimed at 1536 for ever)
  CHECK(tuneCeil(96, 1536, 48000, 0.080) == 1440);
  CHECK(tuneCeil(96, 0, 48000, 0.080) == 3840);        // no capacity known: the time cap
  CHECK(tuneCeil(96, 9600, 48000, 0.080) == 3840);     // a deep buffer: the time cap
  CHECK(tuneCeil(960, 1920, 48000, 0.080) == 1920);    // capacity of two bursts: taken whole, and never under two bursts
  CHECK(tuneCeil(960, 960, 48000, 0.080) == 1920);
  // the floor: 12 ms in whole bursts with burst-sized callbacks
  CHECK(tuneFloor(96, 0, 48000, 0.012, 1440) == 576);
  CHECK(tuneFloor(96, 96, 48000, 0.012, 1440) == 576);
  CHECK(tuneFloor(96, 480, 48000, 0.012, 1440) == 960);   // callbacks of 480: two of them
  CHECK(tuneFloor(96, 100, 48000, 0.001, 1440) == 288);   // 200 frames in whole bursts
  CHECK(tuneFloor(96, 1536, 48000, 0.012, 1440) == 1440);  // the 29 Nov case: two callbacks cannot fit, the ceiling is all there is ...
  CHECK(!tuneHoldsTwo(1440, 1536));                        // ... and the line must say so
  CHECK(tuneHoldsTwo(1440, 96) && tuneHoldsTwo(576, 0) && tuneHoldsTwo(192, 96) && !tuneHoldsTwo(191, 96));
  // growth: +25 % in whole bursts, at least a burst, stops at the ceiling
  CHECK(tuneGrow(576, 96, 1440) == 768);
  CHECK(tuneGrow(96, 96, 1440) == 192);
  CHECK(tuneGrow(1344, 96, 1440) == 1440);
  CHECK(tuneGrow(1440, 96, 1440) == 1440);
  int b = 576, rounds = 0; while (b < 1440 && rounds < 50) { b = tuneGrow(b, 96, 1440); rounds++; }
  CHECK(b == 1440 && rounds <= 5);
  CHECK(tuneRoundUp(1, 96) == 96 && tuneRoundUp(96, 96) == 96 && tuneRoundUp(97, 96) == 192 && tuneRoundUp(5, 0) == 5);
  std::printf(fails ? "buf_tune: %d FAILED\n" : "buf_tune: ok\n", fails);
  return fails ? 1 : 0;
}
