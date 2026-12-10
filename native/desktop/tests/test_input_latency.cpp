// REC (c): input_latency.h (the latency in frames from an OS capture timestamp) and its use by InputCapture (a fake input that gives timestamps): the figure, the refusals, the smoothing, the take's hostNs0.
#include <atomic>
#include <chrono>
#include <thread>
#include "check.h"
#include "host_clock.h"
#include "input_capture.h"
#include "input_latency.h"

using namespace tpd;

struct TsIn : AudioIn {
  Callback cb = nullptr; void* user = nullptr; double sr = 48000;
  std::atomic<bool> haveTs{true}; std::atomic<int64_t> pos{0}, tns{0}; std::atomic<int> calls{0};
  bool open(const AudioInConfig&, Callback f, void* u, AudioInInfo* info, std::string*) override { cb = f; user = u; info->channels = 2; info->sampleRate = sr; info->deviceRate = sr; info->latencyFrames = 0; info->periodFrames = 128; info->name = "ts"; return true; }
  bool start(std::string*) override { return true; }
  void close() override {}
  bool captureTimestamp(int64_t* p, int64_t* t) override { calls++; if (!haveTs) return false; *p = pos; *t = tns; return true; }
};

int main() {
  // the pure function: stream frame 0 at 10 s host time; device frame 96000 (2 s in) entered the ADC at 11.99 s: it reaches us at 12 s, so 10 ms = 480 frames at 48 kHz
  const int64_t S = 10000000000LL, now = 13000000000LL;
  CHECK(inputLatencyFrames(S, now, 96000, 11990000000LL, 48000, 48000) == 480, "10 ms at 48 kHz is 480 frames: %d", inputLatencyFrames(S, now, 96000, 11990000000LL, 48000, 48000));
  CHECK(inputLatencyFrames(S, now, 96000, 11990000000LL, 48000, 96000) == 960, "the same 10 ms in a 96 kHz stream: 960 frames");
  CHECK(inputLatencyFrames(S, now, 96000, 12010000000LL, 48000, 48000) == -1, "a capture time AFTER the frame reached us (negative latency): refused");
  CHECK(inputLatencyFrames(S, now, 96000, 14500000000LL, 48000, 48000) == -1, "a timestamp from the future: refused");
  CHECK(inputLatencyFrames(S, now, 96000, 7000000000LL, 48000, 48000) == -1, "a timestamp over 5 s old: refused");
  CHECK(inputLatencyFrames(S, now, 0, 11990000000LL, 48000, 48000) == -1 && inputLatencyFrames(S, now, 2400, 10040000000LL, 48000, 48000) == -1, "a stream under 100 ms old: refused");
  CHECK(inputLatencyFrames(0, now, 96000, 11990000000LL, 48000, 48000) == -1 && inputLatencyFrames(S, now, 96000, 11990000000LL, 0, 48000) == -1, "no start time / no rate: refused");
  CHECK(inputLatencyFrames(S, now, 96000, 10000000000LL, 48000, 48000) == -1, "over 1 s of latency: refused");
  { LatencySmoother s; CHECK(s.value() == -1, "smoother: nothing yet"); s.push(-1); CHECK(s.value() == -1, "smoother: a refusal is not a value");
    s.push(480); CHECK(s.value() == 480, "one value"); s.push(480); s.push(900); CHECK(s.value() == 480, "one odd figure does not move the median");
    s.push(900); s.push(900); CHECK(s.value() == 900, "a real change wins within three polls"); for (int i = 0; i < 20; i++) s.push(100); CHECK(s.value() == 100 && s.count() == 5, "keeps the last five"); s.reset(); CHECK(s.value() == -1, "reset"); }

  // InputCapture with a fake input: the latency is polled on the drain thread, reaches info() and the next take
  TsIn* fi = nullptr;
  InputCapture ic([&] { auto p = std::unique_ptr<TsIn>(new TsIn()); fi = p.get(); return std::unique_ptr<AudioIn>(std::move(p)); });
  std::string e;
  CHECK(ic.open({"", 48000, 0}, &e), "open");
  // feed on-time callbacks stamped with the real host clock so startNs_ is a real time; frame 0 = now0
  const int64_t now0 = hostNowNs() - 2000000000LL;   // two seconds ago: every timestamp below is in the past
  int64_t fr = 0; std::vector<float> buf(128 * 2, 0.f);
  auto feed = [&](int n) { for (int k = 0; k < n; k++) { fr += 128; fi->cb(fi->user, buf.data(), 128, 2, now0 + (int64_t)((double)fr * 1e9 / 48000.0)); } };
  feed(200);   // 25600 frames
  // a timestamp 5 ms (240 frames) of latency: frame P entered the ADC at start + P/48000 - 5 ms; P = 9600 (200 ms in)
  fi->pos = 9600; fi->tns = now0 + 200000000LL - 5000000LL + 0;
  fi->haveTs = false; CHECK(ic.info().latencyFrames == 0, "no timestamps: the latency stays 0");
  fi->haveTs = true;
  CHECK(ic.arm({0}, &e), "arm");
  CHECK(ic.start(&e), "start polls the latency at once");
  int lat = ic.info().latencyFrames;
  // startNs_ = now0 + (frame0 time) as onCapture stamps it: now0 + (128*48000-.. ) -> now0 + 0; the estimate's error is only the creep (100 ppm), well under a frame
  CHECK(std::abs(lat - 240) <= 2, "latency from the timestamp: %d frames (expected 240)", lat);
  fi->haveTs = false; std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(std::abs(ic.info().latencyFrames - 240) <= 2, "a poll without a timestamp keeps the last value");
  feed(10); const int id = ic.stop(&e); auto t = ic.take(id);
  CHECK(id > 0 && t && t->latencyFrames == lat, "the take carries the latency it started with: %d", t ? t->latencyFrames : -1);
  ic.close();
  DONE("input_latency");
}
