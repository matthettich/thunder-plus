// n1/clock-follow: the session's `clock.follow {on}` message. `midi.cfg clockIn` (the page's midi.clkIn) alone must leave the clock bytes going to the PAGE and the core's follow off; only
// `clock.follow {on:true}` turns the core's follow on (and the reader's routing); it is given again at every hello and every engine rebuild; SongFit keeps `clock-follow` until then.
#include <atomic>
#include <thread>
#include "bridge_session.h"
#include "check.h"
#include "rt/json.h"
#include "test_audio.h"
#include "thunder/live.h"
#include "text_util.h"
#include <fstream>
#include <sstream>
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

struct FakeMidi : tpd::MidiControl {
  std::atomic<int> clockIn{0}, calls{0};
  std::string applyCfg(const std::vector<std::string>&, const bool[4], const double[4]) override { return ""; }
  void publish() override {}
  bool running() const override { return true; }
  void setClockIn(bool on) override { clockIn = on ? 1 : 0; calls++; }
};

int main() {
  std::atomic<ManualOut*> mo{nullptr};
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  std::atomic<bool> run{true};   // a device thread ticks the hand-driven output (as test_session)
  std::thread dev([&] { while (run) { ManualOut* m = mo; if (m && host.active()) m->tick(480); std::this_thread::sleep_for(std::chrono::milliseconds(5)); } });
  FakeMidi fm; std::mutex m; std::vector<std::string> lines;
  tpd::SessionIo io; io.midi = &fm; io.devWatchMs = 0;
  tpd::BridgeSession s(host, [&](const std::string& l) { std::lock_guard<std::mutex> g(m); lines.push_back(l); }, nullptr, io);
  auto count = [&](const char* a, const char* b = "") { std::lock_guard<std::mutex> g(m); int n = 0; for (auto& l : lines) if (l.find(a) != std::string::npos && l.find(b) != std::string::npos) n++; return n; };
  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":1}"); s.drain();
  CHECK(host.active(), "engine up");
  CHECK(count("\"clockFollow\":true") >= 1, "hello caps say clockFollow");
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  const std::string S(tpa::extractMember(file, "song")), K(tpa::extractMember(file, "kit"));
  s.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":1}"); s.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + S + ",\"vars\":null,\"rev\":7,\"id\":3}"); s.drain();
  // the page's Clock In setting alone
  s.post("{\"t\":\"midi.cfg\",\"outs\":[\"\",\"\",\"\",\"\"],\"clockOut\":[false,false,false,false],\"gearDelay\":[0,0,0,0],\"clockIn\":true}"); s.drain();
  CHECK(fm.clockIn == 0, "midi.cfg clockIn alone: the reader still sends the bytes to the page (setClockIn %d)", (int)fm.clockIn);
  { thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; int rc = host.call([&](thunder_live* L) { return thunder_live_clock_status_get(L, &st); });
    CHECK(rc == 0 && st.on == 0, "midi.cfg clockIn alone: the core's follow is off (on %d)", st.on); }
  CHECK(count("\"t\":\"fit\"", "clock-follow") >= 1, "SongFit still gives clock-follow while the core does not follow");
  const int fits = count("\"t\":\"fit\"");
  // clock.follow on
  s.post("{\"t\":\"clock.follow\",\"on\":true}"); s.drain();
  CHECK(fm.clockIn == 1, "clock.follow on: the reader sends the clock bytes to the core");
  { thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; int rc = host.call([&](thunder_live* L) { return thunder_live_clock_status_get(L, &st); });
    CHECK(rc == 0 && st.on == 1, "clock.follow on: the core's follow is on (on %d)", st.on); }
  { std::string last; { std::lock_guard<std::mutex> g(m); for (auto& l : lines) if (l.find("\"t\":\"fit\"") != std::string::npos) last = l; } CHECK(count("\"t\":\"fit\"") > fits && last.find("clock-follow") == std::string::npos, "the new fit event has no clock-follow reason: %s", last.substr(0, 200).c_str()); }
  // off again, and a hello re-applies the state it holds
  s.post("{\"t\":\"clock.follow\",\"on\":false}"); s.drain();
  CHECK(fm.clockIn == 0, "clock.follow off");
  s.post("{\"t\":\"clock.follow\",\"on\":true}"); s.drain();
  s.post("{\"t\":\"engine.reset\"}"); s.drain();
  // N2: the rebuilt engine has the follow state at once: the page sends `clock.follow {on:true}` again after `engine up`, which the shell takes as no change
  s.post("{\"t\":\"clock.follow\",\"on\":true}"); s.drain();
  { thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; int rc = host.call([&](thunder_live* L) { return thunder_live_clock_status_get(L, &st); });
    CHECK(rc == 0 && st.on == 1 && fm.clockIn == 1, "engine.reset: the rebuilt engine follows the clock again (on %d)", st.on); }
  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":9}"); s.drain();
  { thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; int rc = host.call([&](thunder_live* L) { return thunder_live_clock_status_get(L, &st); });
    CHECK(rc == 0 && st.on == 1 && fm.clockIn == 1, "a new hello gives the rebuilt engine the follow state again (on %d)", st.on); }
  run = false; dev.join(); s.shutdown(); host.shutdown();
  std::printf("clock_follow_session: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
