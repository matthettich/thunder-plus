// A tiny test frame for the H6 host tests (the repo's other native tests do the same: a CHECK macro and a fail count).
#ifndef TPD_CHECK_H
#define TPD_CHECK_H
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>
static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
#define DONE(name) do { std::printf("%s: %d checks, %d failed\n", name, g_checks, g_fail); return g_fail ? 1 : 0; } while (0)
// How late this machine wakes a sleeping thread right now: 5 ms sleeps, the 90th-percentile overshoot in ms (an idle box ~0.1-1, a starved CI runner tens to hundreds). Timing tests scale their tolerances from it
// (floors stay at the old values, so a quiet runner is judged as before) and print it so a failure log shows how loaded the runner was.
static double runnerJitterMs() {
  using clk = std::chrono::steady_clock; double o[120];
  for (int i = 0; i < 120; i++) { const auto t = clk::now(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); o[i] = std::chrono::duration<double, std::milli>(clk::now() - t).count() - 5.0; }
  std::sort(o, o + 120); const double j = o[107] > 0 ? o[107] : 0; std::printf("runner scheduling jitter (p90 sleep overshoot): %.2f ms\n", j); return j;
}
#endif
