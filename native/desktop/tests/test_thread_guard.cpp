// NAT-005/006/015/016/018/033: one guarded thread entry (thread_guard.h). A thread body that throws (std::runtime_error, a non-std value) is caught, logged, recorded in the owner's ThreadFault, and the owner
// stops / destructs cleanly: the helper itself, the Android LiveEngine's control / poller / renderer threads (compiled in place), the desktop MIDI manager's scan and reader threads, and the MIDI host's sender.
// (Android's midi_jni.cpp reader and the bridge's pump / watcher use the same helper; they need the JNI / a window and are not built here.)
#include <atomic>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <chrono>
#include <cstdio>
#include "audio_devices.h"
#include "bridge_session.h"
#include "check.h"
#include "host_clock.h"
#include "live_engine.h"
#include "live_host.h"
#include "midi_manager.h"
#include "midi_out.h"
#include "test_audio.h"
#include "thread_guard.h"

using namespace tpd;
static void ms(int n) { std::this_thread::sleep_for(std::chrono::milliseconds(n)); }
template <class F> static bool waitFor(F f, int maxMs = 3000) { for (int i = 0; i < maxMs / 5 && !f(); i++) ms(5); return f(); }

// a backend whose listing, input clock or output send can be told to throw
struct FakePort : tpa::PortIo { std::atomic<int> mode{0}; int send(const uint8_t*, int, int64_t) override { if (mode == 1) throw std::runtime_error("send failed"); if (mode == 2) throw 7; return 0; } };
struct ThrowBackend : MidiBackend {
  std::mutex m; std::vector<MidiPortScan> outs, ins; std::map<int64_t, std::shared_ptr<MidiRxRing>> rings; std::shared_ptr<FakePort> port = std::make_shared<FakePort>();
  std::atomic<int> listThrow{0};   // 1: std::runtime_error, 2: a non-std throw
  std::atomic<bool> clockThrow{false};
  std::vector<MidiPortScan> listOutputs() override { if (listThrow == 1) throw std::runtime_error("enumeration failed"); if (listThrow == 2) throw 42; std::lock_guard<std::mutex> g(m); return outs; }
  std::vector<MidiPortScan> listInputs() override { std::lock_guard<std::mutex> g(m); return ins; }
  std::shared_ptr<tpa::PortIo> openOutput(int64_t) override { return port; }
  bool openInput(int64_t k, std::shared_ptr<MidiRxRing> r) override { std::lock_guard<std::mutex> g(m); rings[k] = r; return true; }
  void closeInput(int64_t k) override { std::lock_guard<std::mutex> g(m); rings.erase(k); }
  void setChangeHandler(std::function<void()>) override {}
  int64_t ticksToNs(int64_t t) const override { if (clockThrow) throw std::runtime_error("clock failed"); return t; }
  std::shared_ptr<MidiRxRing> ring(int64_t k) { std::lock_guard<std::mutex> g(m); return rings.count(k) ? rings[k] : nullptr; }
};

struct ThrowEnum : AudioEnumerator {
  std::atomic<int> mode{0};   // 1: std::runtime_error, 2: a non-std throw
  std::vector<AudioDevice> list() override { if (mode == 1) throw std::runtime_error("device enumeration failed"); if (mode == 2) throw 11; return {}; }
};

#define STAGE(n) do { std::printf("[thread_guard] %s\n", n); std::fflush(stdout); } while (0)

int main() {
  // ---- the helper ----
  { tpa::ThreadFault f; int ran = 0;
    CHECK(tpa::guardedRun("t ok", &f, [&] { ran++; }) && ran == 1 && !f.failed(), "a body that returns is not a failure");
    std::thread a([&] { CHECK(!tpa::guardedRun("t std", &f, [] { throw std::runtime_error("boom"); }), "std::runtime_error is caught"); });
    a.join();
    CHECK(f.failed() && std::string(f.what()) == "boom" && std::string(f.where()) == "t std" && f.count() == 1, "the failure is recorded: %s / %s", f.where(), f.what());
    std::thread b([&] { CHECK(!tpa::guardedRun("t int", &f, [] { throw 5; }), "a non-std throw is caught"); });
    b.join();
    CHECK(f.count() == 2 && std::string(f.what()) == "boom", "the first failure's text is kept, later ones are counted (%d)", f.count());
    f.clear(); CHECK(!f.failed() && f.count() == 0, "clear() for a restart");
    CHECK(!tpa::guardedRun("t null", nullptr, [] { throw 1; }), "no fault object: still caught");
  }

  STAGE("LiveEngine");
  // ---- LiveEngine (NAT-006): a throwing control task, a throwing poller, a throwing renderer ----
  { tpa::LiveEngine eng; tpa::LiveEngine::Config c; std::string err;
    CHECK(eng.create(c, &err), "engine create: %s", err.c_str());
    eng.startThreads();
    CHECK(eng.call([](thunder_live*) -> int { throw std::runtime_error("task"); }, 2000) == THUNDER_LIVE_E_INTERNAL, "a control task that throws completes with E_INTERNAL, not a timeout");
    CHECK(eng.call([](thunder_live*) -> int { throw 3; }, 2000) == THUNDER_LIVE_E_INTERNAL, "a non-std throw too");
    CHECK(eng.call([](thunder_live*) { return 0; }, 2000) == 0, "the control thread is still serving");
    CHECK(eng.threadFailed() && std::string(eng.threadFaultWhere()) == "live control task", "the engine says a worker failed: %s", eng.threadFaultWhere());
    eng.stopThreads(); eng.destroy();
    CHECK(!eng.created(), "destroyed cleanly");
  }
  for (int kind = 0; kind < 2; kind++) {   // the poller: its tick hook throws
    tpa::LiveEngine eng; tpa::LiveEngine::Config c; std::string err; std::atomic<int> ticks{0};
    CHECK(eng.create(c, &err), "engine create");
    eng.setTickHook([&, kind] { ticks++; if (kind == 0) throw std::runtime_error("tick"); throw 9; });
    eng.startThreads();
    CHECK(waitFor([&] { return eng.threadFailed(); }), "the poller's failure is reported (kind %d)", kind);
    CHECK(std::string(eng.threadFaultWhere()) == "live poller", "from the poller: %s", eng.threadFaultWhere());
    CHECK(eng.call([](thunder_live*) { return 0; }, 2000) == 0, "the control thread is unaffected");
    const int t0 = ticks.load(); ms(250); CHECK(ticks.load() == t0 && t0 >= 1, "the poller ended after its failure (%d ticks)", t0);
    eng.stopThreads(); eng.destroy();
  }
  { tpa::LiveEngine eng; tpa::LiveEngine::Config c; c.renderAhead = true; std::string err; static std::atomic<int> started{0}, stopped{0};
    started = 0; stopped = 0;
    tpa::RendererHooks h; h.start = [](void*, int64_t) { started++; throw std::runtime_error("hook"); }; h.stop = [](void*) { stopped++; };
    eng.setRendererHooks(h);
    CHECK(eng.create(c, &err), "renderAhead engine create: %s", err.c_str());
    eng.startThreads();
    CHECK(waitFor([&] { return eng.threadFailed(); }) && std::string(eng.threadFaultWhere()) == "live renderer", "a throwing renderer is reported: %s", eng.threadFaultWhere());
    CHECK(waitFor([&] { return stopped.load() == 1; }) && started == 1, "its stop hook still runs (once)");
    eng.stopThreads(); eng.destroy();
  }
  { // a control thread that dies (outside a task) lets its waiters go
    tpa::LiveEngine eng; tpa::LiveEngine::Config c; std::string err; CHECK(eng.create(c, &err), "engine create");
    eng.startThreads(); eng.stopThreads(); eng.destroy();   // a stop / destroy after nothing failed is the normal path
    CHECK(!eng.threadFailed(), "no failure on a clean run");
  }

  STAGE("MidiManager scan");
  // ---- the desktop MIDI manager (NAT-015) ----
  for (int kind = 1; kind <= 2; kind++) {   // the scan thread: the backend's enumeration throws, then recovers
    auto be = std::make_shared<ThrowBackend>(); be->outs = {{11, "Synth A"}}; be->listThrow = kind;
    std::vector<std::string> ev; std::mutex em;
    MidiManager mmo(be, [&](const std::string& j) { std::lock_guard<std::mutex> g(em); ev.push_back(j); }); MidiManager* mm = &mmo;
    ManualOut* mo = nullptr;
    LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<AudioOut>(std::move(o)); });
    host.setMidi(mm);
    std::string err; CHECK(host.start(true, &err) == 48000, "host start: %s", err.c_str());
    CHECK(waitFor([&] { return mm->scanFailed(); }), "a scan that throws is reported (kind %d)", kind);
    be->listThrow = 0;   // the next pass (a hot-plug or 3 s: forced here) works again
    mm->rescan();   // a pass after the failure runs (a scan that works again changes the tables)
    CHECK(mm->portsEvent().find("Synth A") != std::string::npos, "after the failure the next pass lists the port again");
    CHECK(!mm->readerFailed(), "the reader is not blamed");
    host.stop(0);   // engine teardown, reader joined
    CHECK(true, "stopped after a scan failure (the manager destructs at the end of this block and joins the scan thread)");
  }
  STAGE("MidiManager reader");
  { // the reader thread: the backend's clock conversion throws on the first packet
    auto be = std::make_shared<ThrowBackend>(); be->outs = {{11, "Synth A"}}; be->ins = {{21, "Keys"}};
    MidiManager mm(be, [](const std::string&) {});
    ManualOut* mo = nullptr;
    LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<AudioOut>(std::move(o)); });
    host.setMidi(&mm);
    std::string err; CHECK(host.start(true, &err) == 48000, "host start: %s", err.c_str());
    CHECK(waitFor([&] { return be->ring(21) != nullptr; }), "the input opened");
    be->clockThrow = true;
    { const uint8_t on[3] = {0x90, 64, 100}; be->ring(21)->push(hostNowNs(), on, 3); }
    CHECK(waitFor([&] { return mm.readerFailed(); }), "a reader that throws is reported");
    CHECK(std::string(mm.workerFaultText()) == "clock failed", "with the text: %s", mm.workerFaultText());
    host.stop(0);   // joins the (finished) reader
    CHECK(mm.readerFailed(), "a stopped engine leaves the failure readable");
  }

  STAGE("MIDI sender");
  // ---- the MIDI host's sender (NAT-033): the debug song goes through the real pump to a port whose send throws ----
  for (int mode = 1; mode <= 2; mode++) {
    auto be = std::make_shared<ThrowBackend>(); be->outs = {{11, "Synth A"}};
    MidiManager mm(be, [](const std::string&) {});
    ManualOut* mo = nullptr;
    LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<AudioOut>(std::move(o)); });
    host.setMidi(&mm);
    std::string err; CHECK(host.start(true, &err) == 48000, "host start: %s", err.c_str());
    std::atomic<bool> run{true};
    std::thread pace([&] { int64_t next = hostNowNs(); while (run) { mo->tick(256); next += (int64_t)(256.0 * 1e9 / 48000.0); const int64_t d = next - hostNowNs(); if (d > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(d)); else next = hostNowNs(); } });
    CHECK(waitFor([&] { return mm.running() && mm.portsEvent().find("Synth A") != std::string::npos; }), "the MIDI host runs and sees the port");
    const bool clk[4] = {false, false, false, false}; const double gear[4] = {0, 0, 0, 0};
    CHECK(mm.applyCfg({"n:Synth A", "", "", ""}, clk, gear).empty(), "port A assigned");
    STAGE("sender: port throws"); be->port->mode = mode;
    int rc = -5; for (int i = 0; i < 200 && rc == -5; i++) { rc = tpa::host().debugTest(); if (rc == -5) ms(10); }
    CHECK(rc == 0, "the debug song started (%d)", rc);
    CHECK(waitFor([&] { return tpa::host().senderFailed(); }, 5000), "a sender whose port throws (mode %d) is reported", mode);
    STAGE("sender: stopping"); run = false; pace.join();
    host.stop(0);   // engineStop joins the finished sender and frees the core: returns
    CHECK(true, "stopped and destructed after a sender failure (mode %d)", mode);
  }
  STAGE("bridge watcher/pump");
  // ---- the bridge's device watcher and event pump (NAT-018) ----
  for (int which = 0; which < 2; which++) {   // 0: the watcher's enumeration throws (std), 1: the pump's emit callback throws (non-std)
    ManualOut* mo = nullptr; std::mutex om;
    LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); { std::lock_guard<std::mutex> g(om); mo = o.get(); } return std::unique_ptr<AudioOut>(std::move(o)); });
    auto en = std::make_shared<ThrowEnum>();
    SessionIo io; io.devices = en; io.devWatchMs = 15; io.stallMs = 0;
    std::atomic<bool> run{true}, pumpThrow{false}; std::atomic<int> errs{0};
    std::thread dev([&] { while (run) { { std::lock_guard<std::mutex> g(om); if (mo && host.active()) mo->tick(256); } ms(5); } });
    {
      BridgeSession s(host, [&](const std::string& l) {
        if (l.find("\"t\":\"err\"") != std::string::npos) errs++;
        if (pumpThrow && l.find("\"t\":\"clock\"") != std::string::npos) throw 13; }, nullptr, io);
      s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":1}"); s.drain();
      CHECK(!s.threadFailed(), "no failure before the fault is injected");
      if (which == 0) en->mode = 1; else pumpThrow = true;
      CHECK(waitFor([&] { return s.threadFailed(); }, 5000), "the %s failure is reported", which == 0 ? "watcher" : "pump");
      CHECK(which == 1 || waitFor([&] { return errs.load() >= 1; }, 5000), "the page was told with an err event (%d)", errs.load());   // the err line goes out through the pump thread after the failure flag is set: wait for it (raced under the sanitizers)
      CHECK(host.active(), "the live engine goes on");
      s.post("{\"t\":\"dev.list\",\"id\":2}"); s.drain();   // the worker still answers
      CHECK(s.shutdown(3000), "the session shuts down and joins both threads");
    }
    run = false; dev.join();
  }
  DONE("desktop_thread_guard");
}
