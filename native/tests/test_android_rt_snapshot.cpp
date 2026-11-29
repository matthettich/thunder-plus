// Review package 3 (P2-1): the live host's nativeRtSnapshot reports the output latency nativeStatus read (it printed a literal 0). Tests the extracted formatter and the cache (rt_snapshot.h);
// live_jni.cpp itself needs a phone / the NDK, so the wiring (set in nativeStatus, clear on start / teardown) is covered by CI's compile only.
#include <cstdio>
#include <cstring>
#include <string>

#include "rt_snapshot.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string snap(const tpa::OutLatency& l) {
  rtlog lg; rtlog_reset(&lg, 48000);
  char b[600]; const int n = tpa::formatRtSnapshot(b, sizeof b, 48000, rtlog_read(&lg), l.ms());
  CHECK(n > 0 && n < (int)sizeof b, "fits the buffer: %d", n);
  return b;
}

int main() {
  tpa::OutLatency l;
  CHECK(l.ms() == 0.0, "never measured: 0");
  CHECK(snap(l).find("\"outLatMs\":0.00}") != std::string::npos, "engine off prints 0: %s", snap(l).c_str());
  l.set(576, 48000);   // 12 ms
  CHECK(l.ms() > 11.99 && l.ms() < 12.01, "576 fr at 48 kHz = 12 ms: %f", l.ms());
  const std::string s = snap(l);
  CHECK(s.find("\"outLatMs\":12.00}") != std::string::npos, "a running stream prints its latency: %s", s.c_str());
  CHECK(s.find("{\"pending\":0,\"sr\":48000,") == 0 && s.back() == '}', "the N0 field order is kept: %s", s.c_str());
  l.set(0, 48000);   // a failed AAudio read gives 0 frames
  CHECK(l.ms() == 0.0, "0 frames: 0");
  l.set(960, 44100); CHECK(l.ms() > 21.7 && l.ms() < 21.8, "44.1 kHz: %f", l.ms());
  l.clear();
  CHECK(l.ms() == 0.0 && snap(l).find("\"outLatMs\":0.00}") != std::string::npos, "clear (teardown / new start) returns to 0");
  l.set(480, 0); CHECK(l.ms() == 0.0, "no sample rate: 0, no divide by zero");
  if (g_fail) { std::printf("%d FAILED\n", g_fail); return 1; }
  std::printf("rt snapshot: all pass\n");
  return 0;
}
