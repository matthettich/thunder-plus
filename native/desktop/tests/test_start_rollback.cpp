// NAT-040 / 014 / 045 / 046 / 030: startup that cannot create a thread must roll back. thread_fault.h makes the n-th std::thread creation from now on throw std::system_error. For each start path:
// the object is back in its stopped state (no worker, no open device, no MIDI attach), reports the failure, can start again, and destructs cleanly.
#include <atomic>
#include <cstdio>
#include <chrono>
#include <mutex>
#include <thread>
#include "check.h"
#include "audio_out.h"
#include "input_capture.h"
#include "live_host.h"
#include "midi_manager.h"
#include "test_audio.h"
#include "thread_fault.h"

using namespace tpd;
static void ms(int n) { std::this_thread::sleep_for(std::chrono::milliseconds(n)); }


// ---- NAT-046: the null output
static void nullOut() {
  auto o = makeNullAudioOut(48000, 128); double sr = 0; std::string er; std::atomic<int> calls{0};
  CHECK(o->open([](void* u, float*, int, int64_t) { ((std::atomic<int>*)u)->fetch_add(1); }, &calls, &sr, &er), "null open");
  tpa::threadFaultArm(1);
  CHECK(!o->start(&er) && !er.empty(), "NAT-046: start reports the failed worker: '%s'", er.c_str());
  CHECK(o->state() == 0 && !tpa::threadFaultArmed(), "NAT-046: state is stopped (%d)", o->state());
  CHECK(o->start(&er), "NAT-046: a later start works"); ms(60);
  CHECK(calls.load() > 0 && o->state() == 3, "NAT-046: the callback runs after the retry (%d)", calls.load());
  o->close();
  tpa::threadFaultArm(1); CHECK(!o->open([](void*, float*, int, int64_t) {}, nullptr, &sr, &er) || !o->start(&er), "second object start fails");
  tpa::threadFaultArm(0);   // (open may refuse first, leaving the fault armed for a later, unrelated thread)
  o.reset();   // destructs cleanly after a failed start
}

// ---- NAT-030: the capture's drain worker
static bool g_inClosed = false; static int g_inOpens = 0;
struct FakeIn : AudioIn {
  bool open(const AudioInConfig& c, Callback, void*, AudioInInfo* info, std::string*) override { g_inOpens++; g_inClosed = false; info->channels = 2; info->sampleRate = 48000; info->latencyFrames = 96; info->periodFrames = 128; info->name = "Fake"; info->id = c.inId; return true; }
  bool start(std::string*) override { return true; }
  void close() override { g_inClosed = true; }
  bool lost() const override { return false; }
};
static void capture() {
  InputCapture ic([] { return std::unique_ptr<AudioIn>(new FakeIn()); }, [](const std::string&) {});
  AudioInConfig cfg; std::string er;
  tpa::threadFaultArm(1);
  CHECK(!ic.open(cfg, &er) && !er.empty(), "NAT-030: open reports the failed drain worker: '%s'", er.c_str());
  CHECK(!ic.isOpen() && g_inClosed && ic.availableFrames() == 0, "NAT-030: the stream is closed again and the capture is not open");
  CHECK(ic.open(cfg, &er) && ic.isOpen(), "NAT-030: a later open works: %s", er.c_str());
  ic.close();
  CHECK(!ic.isOpen(), "closed");
}

// ---- NAT-045: the engine's worker threads, each creation point
static void engineThreads() {
  for (int n = 1; n <= 2; n++) {
    tpa::LiveEngine e; tpa::LiveEngine::Config c; c.sampleRate = 48000; c.maxBlock = 512; std::string er;
    CHECK(e.create(c, &er), "create: %s", er.c_str());
    tpa::threadFaultArm(n);
    CHECK(!e.startThreads(), "NAT-045: startThreads reports failure at thread %d", n);
    CHECK(!e.running(), "NAT-045: nothing runs after a failure at thread %d", n);
    CHECK(e.startThreads() && e.running(), "NAT-045: a later start works (fault at %d)", n);
    CHECK(e.call([](thunder_live*) { return 7; }, 1000) == 7, "NAT-045: the control thread answers after the retry");
    e.stopThreads(); e.destroy();
  }
}

// ---- a fake MIDI backend
struct FakeBackend : MidiBackend {
  std::vector<MidiPortScan> listOutputs() override { return {{11, "Synth A"}}; }
  std::vector<MidiPortScan> listInputs() override { return {{21, "Keys"}}; }
  std::shared_ptr<tpa::PortIo> openOutput(int64_t) override { return nullptr; }
  bool openInput(int64_t, std::shared_ptr<MidiRxRing>) override { return false; }
  void closeInput(int64_t) override {}
  void setChangeHandler(std::function<void()>) override {}
};

// ---- NAT-014 / NAT-045 / NAT-046 / NAT-040 through the desktop host
static void host() {
  // MIDI on. Creation order in LiveHost::start: MIDI sender (1), engine control (2), poller (3), MIDI reader (4), MIDI scan (5), then the output's worker (6, null output only).
  for (int n = 1; n <= 6; n++) {
    auto be = std::make_shared<FakeBackend>();
    MidiManager mm(be, [](const std::string&) {});
    LiveHost h([] { return makeNullAudioOut(48000, 256); });
    h.setMidi(&mm);
    std::string er;
    tpa::threadFaultArm(n);
    const int rc = h.start(true, &er);
    tpa::threadFaultArm(0);
    if (n == 1) {   // NAT-040: no sender = MIDI stays off for this engine (documented), the host itself runs
      CHECK(rc == 48000 && h.active() && !mm.running(), "NAT-040 via host: sender failure leaves MIDI off, host runs (rc %d, %s)", rc, er.c_str());
      h.shutdown(); CHECK(!h.active(), "shutdown");
    } else {
      CHECK(rc < 0 && !er.empty(), "fault at thread %d: start reports it (rc %d '%s')", n, rc, er.c_str());
      CHECK(!h.active() && h.sampleRate() == 0 && !mm.running(), "fault at thread %d: host stopped, MIDI detached (active %d, midi %d)", n, (int)h.active(), (int)mm.running());
    }
    const int rc2 = h.start(true, &er);
    CHECK(rc2 == 48000 && h.active() && mm.running(), "fault at thread %d: a later start works with MIDI on (rc %d %s)", n, rc2, er.c_str());
    ms(30);
    h.shutdown();
    CHECK(!h.active() && !mm.running(), "fault at thread %d: shutdown after the retry", n);
    // h and mm destruct here: a clean destruct is the check (sanitizers / hangs)
  }
  // MIDI off: control (1), poller (2), the null output's worker (3)
  for (int n = 1; n <= 3; n++) {
    LiveHost h([] { return makeNullAudioOut(48000, 256); });
    std::string er; tpa::threadFaultArm(n);
    const int rc = h.start(true, &er); tpa::threadFaultArm(0);
    CHECK(rc < 0 && !h.active(), "no MIDI, fault at thread %d: start fails and the host is stopped (rc %d)", n, rc);
    CHECK(h.start(true, &er) == 48000 && h.active(), "no MIDI, fault at thread %d: a later start works: %s", n, er.c_str());
    h.shutdown();
  }
}

static void probe() {   // PROBE (temporary): where does the throw get lost on macOS?
  std::printf("probe 1: plain throw in the test\n");
  try { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again), "p1"); } catch (const std::exception& e) { std::printf("  caught: %s\n", e.what()); }
  std::printf("probe 2: threadFaultPoint in the test\n");
  tpa::threadFaultArm(1);
  try { tpa::threadFaultPoint(); std::printf("  no throw\n"); } catch (const std::exception& e) { std::printf("  caught: %s\n", e.what()); }
  tpa::threadFaultArm(0);
  std::printf("probe 3: NullOut start, outer catch(...)\n");
  auto o = makeNullAudioOut(48000, 128); double sr = 0; std::string er;
  o->open([](void*, float*, int, int64_t) {}, nullptr, &sr, &er);
  tpa::threadFaultArm(1);
  try { const bool ok = o->start(&er); std::printf("  start returned %d: %s\n", (int)ok, er.c_str()); } catch (...) { std::printf("  ESCAPED start()\n"); }
  tpa::threadFaultArm(0); o.reset();
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);   // (each section is named before it runs: an abort on one platform says where)
  probe();
  std::printf("section: null output\n"); nullOut();
  std::printf("section: capture\n"); capture();
  std::printf("section: engine threads\n"); engineThreads();
  std::printf("section: host\n"); host();
  std::printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
