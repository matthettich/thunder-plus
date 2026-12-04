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

static void estimator() {
  tpa::OutLatEstimator e; const int sr = 48000; const int64_t now = 10000000000LL;
  CHECK(e.update(false, 0, 0, 0, now, sr, 576) == 576, "no timestamp: the buffer size");
  // frame 1000 presented 5 ms ago; the next written frame is 1000 + 3840 (80 ms of audio in the pipe): 80 - 5 = 75 ms ahead
  const int64_t pos = 1000, ns = now - 5000000LL, written = pos + 3840;
  CHECK(e.update(true, pos, ns, written, now, sr, 576) == 3600, "first sample taken whole: %d", e.update(true, pos, ns, written, now, sr, 576));
  tpa::OutLatEstimator f; f.update(true, pos, ns, written, now, sr, 576);
  const int v = f.update(true, pos, ns, written + 960, now, sr, 576);   // the target rises by 960: a quarter of it
  CHECK(v == 3600 + 240, "smoothed a quarter of the way: %d", v);
  CHECK(f.update(false, 0, 0, 0, now, sr, 576) == v, "a failed read keeps the estimate");
  tpa::OutLatEstimator g; CHECK(g.update(true, pos, ns, pos + 100, now, sr, 576) == 576, "below the buffer size: the floor (%d)", g.update(true, pos, ns, pos + 100, now, sr, 576));
  tpa::OutLatEstimator h; CHECK(h.update(true, pos, now + 900000000LL, written, now, sr, 576) == 576, "a timestamp from the future is ignored");
  tpa::OutLatEstimator k; CHECK(k.update(true, pos, now - 3000000000LL, written, now, sr, 576) == 576, "a stale timestamp is ignored");
  f.reset(); CHECK(f.update(false, 0, 0, 0, now, sr, 960) == 960, "reset: back to the buffer size");
}

int main() {
  estimator();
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
