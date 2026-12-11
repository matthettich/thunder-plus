// n1/link-engine: the desktop wiring of "Ableton Link drives the native engine" (live.h section 13) with a fake Link backend: LinkClockFilter (frames -> Link's clock), the hello cap `linkFollow`, `link.follow {on}`
// turning the core's follow on and the audio callback's feed, the callback's samples reaching the core, the core's start request reaching the backend's audio side at a Link time that is a bar line (peers),
// our STOP reaching it, `link.follow {on:false}` and setLinkSession(nullptr). The real SDK's audio calls (link_backend.cpp) build only with THUNDER_WITH_LINK and are exercised on the Mac / Windows runners
// by test_link_session (the session) and by the owner's punch list (a real Live peer).
#include <atomic>
#include <cmath>
#include <thread>
#include "bridge_session.h"
#include "check.h"
#include "link_session.h"
#include "rt/json.h"
#include "test_audio.h"
#include "text_util.h"
#include "thunder/live.h"
#include <fstream>
#include <sstream>
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

// A Link session with no network: the app side as test_link_session's fake, plus an audio side on a clock the device thread sets (Link us = 1e9 + frames ticked * 1e6 / 48000: one clock, no drift)
struct FakeLink : tpd::ILinkBackend {
  std::mutex m; double tempo = 120, b0 = 1.3, u0 = 1e9; bool playing = false, sync = false; double playBeat = 0; int peers = 1;
  std::atomic<double> clock{1e9}; std::atomic<int> captures{0}, starts{0}, stops{0}, alones{0}, plays{0}; std::atomic<double> startAt{0}, stopAt{0};
  double beatAt(double us) { return b0 + (us - u0) * tempo / 60e6; }
  void enable(bool) override {}
  void startStopSync(bool on) override { std::lock_guard<std::mutex> g(m); sync = on; }
  double nowUs() override { return clock.load(); }
  tpd::LinkSnap snapshot(double q) override { std::lock_guard<std::mutex> g(m); tpd::LinkSnap s; s.enabled = true; s.sync = sync; s.peers = peers; s.tempo = tempo; s.nowUs = clock.load(); s.beat = beatAt(s.nowUs); s.phase = std::fmod(s.beat, q); s.playing = playing; return s; }
  bool setTempo(double bpm) override { std::lock_guard<std::mutex> g(m); const double c = clock.load(); b0 = beatAt(c); u0 = c; tempo = bpm; return true; }
  void start(double, double, bool) override {}
  void stop() override {}
  double audioNowUs() override { return clock.load(); }
  bool audioCapture(double at, double, double* t, double* b, bool* p, double* pb) override { std::lock_guard<std::mutex> g(m); captures++; *t = tempo; *b = beatAt(at); *p = playing; *pb = playBeat; return true; }
  void audioStart(double at, double, bool alone, bool play) override { std::lock_guard<std::mutex> g(m); starts++; startAt = at; if (alone) { alones++; b0 -= beatAt(at); } if (play) { plays++; playing = true; playBeat = beatAt(at); } }
  void audioStop(double at) override { std::lock_guard<std::mutex> g(m); stops++; stopAt = at; playing = false; }
};

static thunder_live_link_status status(tpd::LiveHost& host) { thunder_live_link_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; host.call([&](thunder_live* L) { return thunder_live_link_status_get(L, &st); }); return st; }

int main() {
  // ---- the clock filter: a jittered (frame, us) stream gives back the line ----
  { tpd::LinkClockFilter f; uint64_t r = 7; double worst = 0;
    for (int k = 0; k < 2000; k++) { const int64_t fr = 1000000 + (int64_t)k * 256; r = r * 6364136223846793005ull + 1442695040888963407ull; const double jit = ((double)(r >> 40) / 16777216.0) * 800;   // the callback wakes 0 .. 800 us late
      f.add(fr, 5e9 + (double)(fr - 1000000) * 1e6 / 48000 + jit);
      if (k > 200) { const double e = f.usAt(fr) - (5e9 + (double)(fr - 1000000) * 1e6 / 48000 + 400); if (std::fabs(e) > worst) worst = std::fabs(e); } }
    CHECK(worst < 200, "the filter takes the callback's jitter (0 .. 800 us) out to within 200 us of the mean line (worst %.1f us)", worst);
    CHECK(std::fabs(f.slope() - 1e6 / 48000) < 0.05, "slope %.4f us / frame", f.slope());
    f.add(10, 1.0); CHECK(f.usAt(10) == 1.0, "a frame that goes back starts again"); }

  FakeLink* fake = new FakeLink();
  tpd::LinkSession ls(std::unique_ptr<tpd::ILinkBackend>(fake), [](const char*, const std::string&) {}, 0);
  std::atomic<ManualOut*> mo{nullptr};
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  host.setLinkSession(&ls);
  CHECK(host.hasLink(), "the host has the session");
  std::atomic<bool> run{true}; std::atomic<int64_t> ticked{0};
  std::thread dev([&] { while (run) { ManualOut* m = mo; if (m && host.active()) { fake->clock = 1e9 + (double)ticked.load() * 1e6 / 48000; m->tick(480); ticked += 480; } std::this_thread::sleep_for(std::chrono::milliseconds(2)); } });
  std::mutex lm; std::vector<std::string> lines;
  tpd::SessionIo io; io.devWatchMs = 0;
  tpd::BridgeSession s(host, [&](const std::string& l) { std::lock_guard<std::mutex> g(lm); lines.push_back(l); }, nullptr, io);
  auto count = [&](const char* a) { std::lock_guard<std::mutex> g(lm); int n = 0; for (auto& l : lines) if (l.find(a) != std::string::npos) n++; return n; };
  auto waitFor = [&](std::function<bool()> f, int ms) { for (int i = 0; i < ms / 5; i++) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(5)); } return f(); };
  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":1}"); s.drain();
  CHECK(host.active(), "engine up");
  CHECK(count("\"linkFollow\":true") >= 1, "hello caps say linkFollow (the cap and a Link session)");
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  const std::string S(tpa::extractMember(file, "song")), K(tpa::extractMember(file, "kit"));
  s.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":1}"); s.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + S + ",\"vars\":null,\"rev\":7,\"id\":3}"); s.drain();
  // the page's Link on (thunder:link-enable, link-sync), but no link.follow yet: the core does not follow, the callback feeds nothing
  ls.enable(true, 120); ls.sync(true); ls.tick();
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(status(host).on == 0 && status(host).samples == 0 && fake->captures == 0, "Link on alone: the native engine does not follow (on %d, samples %llu)", status(host).on, (unsigned long long)status(host).samples);
  // link.follow on
  s.post("{\"t\":\"link.follow\",\"on\":true}"); s.drain();
  CHECK(waitFor([&] { const auto st = status(host); return st.on == 1 && st.live == 1 && st.samples > 5; }, 3000), "link.follow on: the core follows, samples arrive (on %d, live %d, samples %llu)", status(host).on, status(host).live, (unsigned long long)status(host).samples);
  CHECK(std::fabs(status(host).tempo - 120) < 1e-9 && status(host).peers == 1, "the sample carries the tempo and the peers (%.3f, %d)", status(host).tempo, status(host).peers);
  // PLAY: the core books it on the next bar; its request reaches the backend's audio side at a Link time that is a bar line
  CHECK(host.play(0, 0, 0, -1, -1, 0, 0, 0, -1, 0, 0, 1, 0, 0) == 0, "play");
  CHECK(waitFor([&] { return fake->starts.load() >= 1; }, 3000), "the start request reached the backend (%d)", fake->starts.load());
  { const double b = [&] { std::lock_guard<std::mutex> g(fake->m); return fake->beatAt(fake->startAt.load()); }();
    CHECK(std::fabs(b - 4 * std::floor(b / 4 + 0.5)) < 1e-3, "the start is at a bar line of Link's timeline (beat %.6f)", b);
    CHECK(fake->alones == 0 && fake->plays == 1, "with a peer the timeline is not moved; start/stop sync: isPlaying (alone %d, play %d)", fake->alones.load(), fake->plays.load()); }
  CHECK(waitFor([&] { return status(host).seq_beat > 1; }, 5000), "the song plays (seq beat %.3f)", status(host).seq_beat);
  { const auto st = status(host); CHECK(st.starts == 1 && std::fabs(st.seq_bpm - 120) < 120 * 0.005, "on Link's tempo (%.4f)", st.seq_bpm); }
  // a tempo change in the session reaches the Seq
  fake->setTempo(133); ls.tick();
  CHECK(waitFor([&] { return std::fabs(status(host).seq_bpm - 133) < 133 * 0.04 && status(host).tempo_follows >= 1; }, 3000), "Link's new tempo is followed (%.3f)", status(host).seq_bpm);
  // our STOP stops the session
  CHECK(host.stop(-1) == 0, "stop");
  CHECK(waitFor([&] { return fake->stops.load() >= 1; }, 3000), "the stop request reached the backend (%d)", fake->stops.load());
  // link.follow off: the core stops following, the callback stops capturing
  s.post("{\"t\":\"link.follow\",\"on\":false}"); s.drain();
  CHECK(waitFor([&] { return status(host).on == 0; }, 3000), "link.follow off");
  { const int c0 = fake->captures; std::this_thread::sleep_for(std::chrono::milliseconds(50)); CHECK(fake->captures == c0, "no capture after link.follow off (%d -> %d)", c0, fake->captures.load()); }
  // a rebuilt engine gets the setting again at the next hello
  s.post("{\"t\":\"link.follow\",\"on\":true}"); s.drain();
  s.post("{\"t\":\"engine.reset\"}"); s.drain();
  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":9}"); s.drain();
  CHECK(waitFor([&] { return status(host).on == 1 && status(host).live == 1; }, 3000), "a new hello gives the rebuilt engine link.follow again (on %d, live %d)", status(host).on, status(host).live);
  // detach: returns with no callback inside the session; the callback then feeds nothing
  host.setLinkSession(nullptr);
  CHECK(!host.hasLink(), "detached");
  { const int c0 = fake->captures; std::this_thread::sleep_for(std::chrono::milliseconds(50)); CHECK(fake->captures == c0, "no capture after the detach"); }
  run = false; dev.join(); s.shutdown(); host.shutdown();
  std::printf("link_follow_session: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
