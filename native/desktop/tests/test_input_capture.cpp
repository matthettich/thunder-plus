// H7: the audio input (input_capture.h) with a fake capture device: 28 channels (the Cranborne 500R8's count), the ring, arm / start / stop, the takes (data, time stamp, gaps), the meters, a lost device, and the
// capture-thread rule (a ring push and nothing else) under a producer thread at the real callback rate.
#include <atomic>
#include <chrono>
#include <cmath>
#include <new>
#include <thread>
#include "check.h"
#include "input_capture.h"
#include "rt/json.h"

using namespace tpd;
static bool g_closed = false;   // the capture owns (and frees) the input on close, so the test cannot look at the object afterwards
struct FakeIn : AudioIn {
  Callback cb = nullptr; void* user = nullptr; int ch = 28; double sr = 48000; int lat = 96; bool openOk = true; std::atomic<bool> lostFlag{false}; AudioInConfig seen;
  bool open(const AudioInConfig& c, Callback f, void* u, AudioInInfo* info, std::string* err) override {
    seen = c; if (!openOk) { if (err) *err = "no such input"; return false; }
    cb = f; user = u; info->channels = ch; info->sampleRate = sr; info->latencyFrames = lat; info->periodFrames = 128; info->name = "Fake 28"; info->id = c.inId; return true; }
  bool start(std::string*) override { return true; }
  void close() override { g_closed = true; }
  bool lost() const override { return lostFlag.load(); }
  // one callback: sample (frame i, channel c) = c + (i % 1000) / 1000 / 10  (channel in the integer part so every channel is told apart)
  void feed(int frames, int64_t first) { std::vector<float> b((size_t)frames * (size_t)ch); for (int i = 0; i < frames; i++) for (int c = 0; c < ch; c++) b[(size_t)i * ch + c] = (float)c + (float)((first + i) % 1000) / 10000.f; cb(user, b.data(), frames, ch, 1000 + (int64_t)((double)(first + frames) * 1e9 / 48000.0)); }   // an on-time callback: its frames END at its time, frame 0 at 1000 ns
};
static void waitFor(InputCapture& ic, uint32_t zero) { for (int i = 0; i < 500 && ic.availableFrames() > zero; i++) std::this_thread::sleep_for(std::chrono::milliseconds(2)); }

int main() {
  FakeIn* fi = nullptr; bool fail = false;
  std::mutex em; std::vector<std::string> events;
  InputCapture ic([&] { auto p = std::unique_ptr<FakeIn>(new FakeIn()); fi = p.get(); p->openOk = !fail; return std::unique_ptr<AudioIn>(std::move(p)); }, [&](const std::string& j) { std::lock_guard<std::mutex> g(em); events.push_back(j); });
  std::string e;
  CHECK(!ic.arm({0}, &e) && e.find("no input") != std::string::npos, "arm without an input: refused with a reason");
  fail = true; CHECK(!ic.open({"in:x", 48000, 0}, &e) && e.find("no such input") != std::string::npos && !ic.isOpen(), "a failed open says why");
  fail = false; CHECK(ic.open({"in:500r8", 48000, 0}, &e) && ic.isOpen() && ic.info().channels == 28 && ic.info().latencyFrames == 96 && fi->seen.inId == "in:500r8", "open: all 28 channels");
  CHECK(!ic.arm({}, &e) && !ic.arm({28}, &e) && e.find("28 channels") != std::string::npos && !ic.arm({-1}, &e), "arm refuses no channels and channels the device lacks");
  CHECK(ic.arm({0, 17, 27}, &e) && ic.armed(), "arm three of 28");
  CHECK(ic.start(&e), "start"); CHECK(ic.recording() && !ic.arm({1}, &e), "no re-arm while recording");
  // readPeaks() reads AND resets, and the drain thread's periodic meter event resets the peaks too: one read after stop can land just after such a reset and see zeros (W-TFX, M2). So the
  // peaks are polled over the whole window and the per-channel maximum is kept; what the check below requires is unchanged.
  std::vector<float> peak; auto poll = [&] { auto q = ic.readPeaks(); if (peak.size() < q.size()) peak.resize(q.size(), 0.f); for (size_t i = 0; i < q.size(); i++) peak[i] = std::fmax(peak[i], q[i]); };
  int64_t f = 0; for (int k = 0; k < 40; k++) { fi->feed(128, f); f += 128; std::this_thread::sleep_for(std::chrono::milliseconds(1)); poll(); }
  for (int i = 0; i < 500 && ic.availableFrames() > 0; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); poll(); }
  const int id = ic.stop(&e); CHECK(id == 1 && !ic.recording(), "stop gives take 1");
  auto t = ic.take(id);
  CHECK(t && t->channels == 3 && t->frames == 5120 && t->sr == 48000 && t->data.size() == 3 && t->latencyFrames == 96 && t->gaps == 0, "the take: 3 channels, 5120 frames: %lld", t ? (long long)t->frames : -1);
  bool right = t != nullptr;
  if (t) for (int i = 0; i < 5120 && right; i++) { right = std::fabs(t->data[0][i] - (0.f + (float)(i % 1000) / 10000.f)) < 1e-6 && std::fabs(t->data[1][i] - (17.f + (float)(i % 1000) / 10000.f)) < 1e-6 && std::fabs(t->data[2][i] - (27.f + (float)(i % 1000) / 10000.f)) < 1e-6; }
  CHECK(right, "every sample of channels 0, 17 and 27 is the right one (no channel mix-up, no shift)");
  // the host time of the take's first frame: the stream's frame 0 (1000 ns: each fake callback comes at the END of its frames, so a start taken from the first callback would be 128 frames late) + frame / rate - the latency (96 frames = 2 ms)
  CHECK(t && std::llabs(t->hostNs0 - (1000 - (int64_t)(96.0 * 1e9 / 48000.0))) < 1000, "hostNs0 = start - input latency: %lld", t ? (long long)t->hostNs0 : 0);
  poll(); auto pk = peak; CHECK(pk.size() == 3 && pk[0] > 0.f && pk[2] > 26.9f, "meters: one peak per armed channel");
  CHECK(ic.stop(&e) < 0 && e.find("no take") != std::string::npos, "stop without a take");
  { std::lock_guard<std::mutex> g(em); bool any = false; for (auto& l : events) if (l.find("\"t\":\"rec\"") != std::string::npos && l.find("\"pk\":[") != std::string::npos) any = true; CHECK(any, "the rec meter event is emitted while armed"); }

  // a gap: callbacks the ring could not take leave a hole in the device frame numbers; the take is filled with silence in place and counts it
  CHECK(ic.start(&e), "second take");
  fi->feed(128, 0); waitFor(ic, 0); std::this_thread::sleep_for(std::chrono::milliseconds(30));
  // (the capture callback numbers frames itself: a dropped callback = ring full. Overfill the ring to force it.)
  for (int k = 0; k < 600; k++) fi->feed(128, 0);   // 76800 frames into a 48000-frame ring while the drain keeps up: some may drop, the take must stay aligned either way
  waitFor(ic, 0); std::this_thread::sleep_for(std::chrono::milliseconds(30));
  const int id2 = ic.stop(&e); auto t2 = ic.take(id2);
  CHECK(id2 == 2 && t2 && t2->frames <= 76928 && (uint64_t)t2->frames + ic.dropped() >= 76928, "a gap is filled with silence in place: take frames <= delivered <= take frames + dropped (%lld + %llu)", t2 ? (long long)t2->frames : -1, (unsigned long long)ic.dropped());
  ic.freeTake(id2); CHECK(ic.take(id2) == nullptr && ic.take(id) != nullptr, "freeTake releases one take");

  // the take cap: at the cap the take stops growing, says `full`, and counts what it could not keep (frames kept + lost = frames delivered); a gap after that does not grow it either
  ic.setMaxTakeBytes(12 * 1000);   // 3 armed channels * 4 bytes: 1000 frames
  { const uint64_t dr0 = ic.dropped();
    CHECK(ic.start(&e), "capped take");
    for (int k = 0; k < 15; k++) { fi->feed(128, 0); waitFor(ic, 0); }   // 1920 frames, one callback at a time so the ring never drops
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const int idc = ic.stop(&e); auto tc = ic.take(idc);
    CHECK(tc && tc->full && tc->frames > 0 && tc->frames * 12 <= 12 * 1000 && tc->lost > 0 && tc->frames + tc->lost + (int64_t)(ic.dropped() - dr0) == 1920 && (int64_t)tc->data[0].size() == tc->frames,
          "at the cap the take is full, stops growing and counts the rest: kept %lld lost %lld", tc ? (long long)tc->frames : -1, tc ? (long long)tc->lost : -1);
    ic.setMaxTakeBytes(kMaxTakeBytes);
    CHECK(ic.start(&e), "a new take starts clean"); const int idn = ic.stop(&e); auto tn = ic.take(idn); CHECK(tn && !tn->full && tn->lost == 0, "a take under the cap is not full"); }

  // NAT-001: a gap that crosses the take cap is NOT filled with silence. The drain is held (inside the hook, with the ring's owner lock) while the capture side overfills the 1 s ring, so a known gap of
  // roughly 180000 frames follows; the cap leaves room for the queued ring (~75000 frames) but not for the gap. The take must stay under the cap, say full, and count the gap.
  { ic.setMaxTakeBytes(12 * 100000);   // 3 armed channels: 100000 frames
    std::atomic<bool> block{false}, inHook{false}, release{false};
    ic.setDrainFaultForTest([&] { if (block.load()) { inHook = true; while (!release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1)); } });
    const uint64_t dr0 = ic.dropped();
    CHECK(ic.start(&e), "NAT-001: take");
    fi->feed(128, 0); waitFor(ic, 0); std::this_thread::sleep_for(std::chrono::milliseconds(20));
    block = true; fi->feed(128, 0);
    for (int i = 0; i < 2000 && !inHook.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(inHook.load(), "NAT-001: the drain is held");
    for (int k = 0; k < 2000; k++) fi->feed(128, 0);   // 256000 frames into a ring (about 75000 frames) the drain cannot empty
    const uint64_t dropped = ic.dropped() - dr0;
    block = false; release = true;
    waitFor(ic, 0); std::this_thread::sleep_for(std::chrono::milliseconds(30));
    fi->feed(128, 0); waitFor(ic, 0); std::this_thread::sleep_for(std::chrono::milliseconds(30));   // the first frames after the gap
    const int idg = ic.stop(&e); auto tg = ic.take(idg);
    CHECK(dropped > 100000, "NAT-001: a known gap was made (%llu dropped)", (unsigned long long)dropped);
    CHECK(tg && tg->full && tg->gaps == 1 && tg->frames * 12 <= 12 * 100000 && (int64_t)tg->data[0].size() == tg->frames && (int64_t)tg->data[2].size() == tg->frames && !tg->failed,
          "NAT-001: the gap is not filled past the cap: frames %lld gaps %lld full %d", tg ? (long long)tg->frames : -1, tg ? (long long)tg->gaps : -1, tg ? (int)tg->full : -1);
    ic.setDrainFaultForTest(nullptr); ic.setMaxTakeBytes(kMaxTakeBytes); }

  // NAT-004: frames queued when stop() comes are part of the take. The capture side feeds one callback and stop follows at once, while the drain thread is (almost always) asleep between its 4 ms polls.
  { int bad = 0;
    for (int k = 0; k < 20; k++) {
      CHECK(ic.start(&e), "NAT-004: take"); fi->feed(128, 0);
      const int idq = ic.stop(&e); auto tq = ic.take(idq);
      if (!(tq && tq->frames == 128 && tq->data[0].size() == 128 && tq->data[0][0] == 0.f)) bad++;
      std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    CHECK(bad == 0, "NAT-004: stop keeps the frames still queued in the ring (%d of 20 takes short)", bad); }

  // NAT-005: an exception in the drain (a failed allocation) does not end the process: the take is marked failed, stays stoppable with what it holds, the error is recorded.
  { ic.setDrainFaultForTest([] { throw std::bad_alloc(); });
    CHECK(ic.start(&e), "NAT-005: take"); fi->feed(128, 0);
    for (int i = 0; i < 500 && !ic.drainFailed(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(ic.drainFailed() && !ic.drainError().empty() && ic.isOpen(), "NAT-005: the drain failure is recorded (%s)", ic.drainError().c_str());
    const int idf = ic.stop(&e); auto tf = ic.take(idf);
    CHECK(idf > 0 && tf && tf->failed && tf->full && !tf->error.empty() && tf->frames == 0, "NAT-005: the take stops cleanly, marked failed");
    ic.close(); CHECK(ic.open({"in:500r8", 48000, 0}, &e) && ic.arm({0, 17, 27}, &e), "NAT-005: reopen clears the failure"); CHECK(!ic.drainFailed(), "NAT-005: failure state reset");
    ic.setDrainFaultForTest([] { throw 7; });   // a non-std exception too
    CHECK(ic.start(&e), "NAT-005: second take"); fi->feed(128, 0);
    for (int i = 0; i < 500 && !ic.drainFailed(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const int idf2 = ic.stop(&e); auto tf2 = ic.take(idf2);
    CHECK(idf2 > 0 && tf2 && tf2->failed, "NAT-005: a non-std exception is caught too");
    ic.setDrainFaultForTest(nullptr); }

  fi->lostFlag = true; CHECK(ic.lost(), "a device that stops by itself is reported lost");
  fi->lostFlag = false;
  g_closed = false; ic.close(); CHECK(!ic.isOpen() && g_closed, "close stops the device"); ic.close();   // twice is fine

  // the capture thread at the real callback rate: 28 channels, 128-frame callbacks every 2.67 ms for two seconds, nothing dropped, the take whole
  CHECK(ic.open({"", 48000, 0}, &e) && ic.arm({0, 1}, &e) && ic.start(&e), "reopen");
  std::atomic<bool> go{true}; std::atomic<int64_t> fed{0};
  std::thread cap([&] { auto next = std::chrono::steady_clock::now(); while (go) { fi->feed(128, fed); fed += 128; next += std::chrono::microseconds(2667); std::this_thread::sleep_until(next); } });
  std::this_thread::sleep_for(std::chrono::seconds(2)); go = false; cap.join(); waitFor(ic, 0); std::this_thread::sleep_for(std::chrono::milliseconds(20));
  const int id3 = ic.stop(&e); auto t3 = ic.take(id3);
  CHECK(t3 && t3->frames == fed.load() && ic.dropped() == 0 && t3->gaps == 0, "a 2-second take at the callback rate is whole: %lld of %lld frames, dropped %llu", t3 ? (long long)t3->frames : -1, (long long)fed.load(), (unsigned long long)ic.dropped());
  ic.close();
  DONE("input_capture");
}
