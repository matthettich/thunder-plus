// n1/desktop-link: Ableton Link in the desktop shells: the session's messages (link_session.h) against a fake backend, the thunderDesktop link-* channels in DesktopApi, and the real SDK
// (alone for sure; with a second in-process peer when this machine lets Link find it: it needs a multicast-capable interface, so that part is skipped, not failed, where there is none).
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>
#include "check.h"
#include "desktop_api.h"
#include "link_session.h"
using namespace tpd;

struct Fake : ILinkBackend {   // a Link with no network: the tests set its state
  LinkSnap s; bool en = false, ss = false; double clock = 5e9; std::vector<std::string> calls; bool refuseTempo = false;
  void enable(bool on) override { en = on; s.enabled = on; calls.push_back(on ? "enable" : "disable"); }
  void startStopSync(bool on) override { ss = on; s.sync = on; calls.push_back(on ? "sync1" : "sync0"); }
  double nowUs() override { return clock; }
  LinkSnap snapshot(double q) override { LinkSnap o = s; o.nowUs = clock; o.beat = 8.25; o.phase = 0.25 * q / 4; return o; }
  bool setTempo(double bpm) override { calls.push_back("tempo"); if (refuseTempo || !(bpm >= 20 && bpm <= 999)) return false; s.tempo = bpm; return true; }
  void start(double at, double q, bool play) override { calls.push_back("start@" + std::to_string((long long)at) + (play ? "+play" : "")); (void)q; if (play) { s.playing = true; s.playAtUs = at; } }
  void stop() override { calls.push_back("stop"); s.playing = false; s.playAtUs = clock; }
};

struct Out {
  std::mutex m; std::vector<std::pair<std::string, std::string>> v;
  void add(const char* c, const std::string& j) { std::lock_guard<std::mutex> g(m); v.push_back({c, j}); }
  int count(const char* c) { std::lock_guard<std::mutex> g(m); int n = 0; for (auto& p : v) if (p.first == c) n++; return n; }
  std::string last(const char* c) { std::lock_guard<std::mutex> g(m); for (size_t i = v.size(); i-- > 0;) if (v[i].first == c) return v[i].second; return ""; }
  void clear() { std::lock_guard<std::mutex> g(m); v.clear(); }
};
static double tempoOf(const std::string& j) { const size_t i = j.find("\"tempo\":"); return i == std::string::npos ? -1 : std::strtod(j.c_str() + i + 8, nullptr); }   // Link keeps the tempo as whole us per beat: compare within 0.01
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

struct FakePlat : IPlatform {
  std::string pickOpenFile(const std::string&) override { return ""; }
  std::string pickSaveFile(const std::string&, const std::string&, const std::string&, const std::string&) override { return ""; }
  void showInFolder(const std::string&) override {}
  void reloadPage() override {}
  void setPlaying(bool) override {}
  bool naturalScroll() override { return true; }
  void closeWindow(bool) override {}
  std::string knownDir(const std::string&) override { return "/tmp"; }
};

int main() {
  // ---- the session against a fake (no poll thread: tick() by hand) ----
  {
    Out out; Fake* f = new Fake(); f->s.tempo = 120; f->s.peers = 0;
    LinkSession ls(std::unique_ptr<ILinkBackend>(f), [&](const char* c, const std::string& j) { out.add(c, j); }, 0, [] { return 1.7e12; });
    CHECK(!ls.enabled() && out.v.empty(), "off at the start: nothing sent");
    ls.tick(); CHECK(out.v.empty(), "a tick while off sends nothing");
    // enable: our tempo goes in first, then the session joins; the first state and time messages follow at once
    CHECK(ls.enable(true, 133), "enable(true) answers true");
    CHECK(f->calls.size() >= 2 && f->calls[0] == "tempo" && f->calls[1] == "enable", "tempo first, then enable");
    CHECK(out.count("thunder:link-state") == 1 && out.count("thunder:link-time") == 1, "enable: one state and one time message");
    { const std::string st = out.last("thunder:link-state");
      CHECK(has(st, "\"available\":true") && has(st, "\"enabled\":true") && has(st, "\"peers\":0") && has(st, "\"tempo\":133") && has(st, "\"playing\":false") && has(st, "\"playAt\":0") && has(st, "\"sync\":false"), "state fields: %s", st.c_str());
      const std::string tm = out.last("thunder:link-time");
      CHECK(has(tm, "\"beat\":8.25") && has(tm, "\"phase\":0.25") && has(tm, "\"tempo\":133") && has(tm, "\"at\":5000000000") && has(tm, "\"hostNow\":1700000000000"), "time fields: %s", tm.c_str()); }
    // a tick with nothing changed: the time message only
    out.clear(); ls.tick(); CHECK(out.count("thunder:link-time") == 1 && out.count("thunder:link-state") == 0, "unchanged: time only");
    // a peer arrives and changes the tempo: a state message
    f->s.peers = 2; f->s.tempo = 140.5; out.clear(); ls.tick();
    CHECK(out.count("thunder:link-state") == 1 && has(out.last("thunder:link-state"), "\"peers\":2") && has(out.last("thunder:link-state"), "\"tempo\":140.5"), "peer + tempo change reported: %s", out.last("thunder:link-state").c_str());
    f->s.tempo = 140.5 + 1e-8; out.clear(); ls.tick(); CHECK(out.count("thunder:link-state") == 0, "a tempo change under 1e-6 is not one");
    // start/stop sync, start, stop
    out.clear(); CHECK(ls.sync(true) && f->ss, "sync on"); CHECK(out.count("thunder:link-state") == 1 && has(out.last("thunder:link-state"), "\"sync\":true"), "sync change reported");
    out.clear(); const double t = ls.start(5.5e9, true);
    CHECK(t == 5.5e9 && f->calls.back() == "start@5500000000+play", "start passes the bar time and sync: %s", f->calls.back().c_str());
    CHECK(has(out.last("thunder:link-state"), "\"playing\":true") && has(out.last("thunder:link-state"), "\"playAt\":5500000000"), "start reported playing at that time: %s", out.last("thunder:link-state").c_str());
    CHECK(ls.start(0, false) == 5e9 + 100000 && f->calls.back() == "start@5000100000", "start with no time: 100 ms from now, no play when sync is off");
    CHECK(ls.start(-3, false) == 5e9 + 100000, "start with a negative time: 100 ms from now");
    CHECK(ls.start(1e300, false) == 9e15 && f->calls.back() == "start@9000000000000000", "D-07: a finite but huge start time is clamped before the float->int cast");
    out.clear(); CHECK(ls.stop() && f->calls.back() == "stop" && has(out.last("thunder:link-state"), "\"playing\":false"), "stop");
    CHECK(ls.now() == 5e9, "now() is Link's clock");
    CHECK(ls.setTempo(150) && f->s.tempo == 150, "setTempo reaches Link"); CHECK(!ls.setTempo(5) && !ls.setTempo(1000), "tempo outside 20..999 refused"); CHECK(!ls.setTempo(NAN), "NaN tempo refused");
    // enable with no usable bpm leaves the session's tempo alone; disabling reports the empty state
    out.clear(); f->calls.clear(); ls.enable(true, 0); CHECK(f->calls.size() == 1 && f->calls[0] == "enable", "bpm 0: no tempo call");
    out.clear(); CHECK(!ls.enable(false, 0) && !ls.enabled(), "disable"); CHECK(out.count("thunder:link-state") == 1 && has(out.last("thunder:link-state"), "\"enabled\":false") && has(out.last("thunder:link-state"), "\"peers\":0") && out.count("thunder:link-time") == 0, "disabled state, no time");
    out.clear(); ls.tick(); CHECK(out.v.empty(), "off again: nothing sent");
    // off() (a page reload) leaves the session; and does nothing when it was already off
    ls.enable(true, 120); out.clear(); ls.off(); CHECK(!ls.enabled() && has(out.last("thunder:link-state"), "\"enabled\":false"), "off() leaves the session");
    out.clear(); ls.off(); CHECK(out.v.empty(), "off() when off: silent");
    ls.enable(true, 120);   // the destructor disables
  }
  // the poll thread sends the timing message on its own while enabled
  { Out out; Fake* f = new Fake(); f->s.tempo = 120; LinkSession ls(std::unique_ptr<ILinkBackend>(f), [&](const char* c, const std::string& j) { out.add(c, j); }, 5);
    std::this_thread::sleep_for(std::chrono::milliseconds(60)); CHECK(out.v.empty(), "poll thread: silent while off");
    ls.enable(true, 120); int nt = 0; for (int w = 0; w < 200 && (nt = out.count("thunder:link-time")) < 5; w++) std::this_thread::sleep_for(std::chrono::milliseconds(10));   // a slow CI runner: wait up to 2 s for 5 polls
    CHECK(nt >= 5, "poll thread: time messages while on (%d)", nt);
    ls.enable(false, 0); out.clear(); std::this_thread::sleep_for(std::chrono::milliseconds(40)); CHECK(out.count("thunder:link-time") == 0, "poll thread: silent after disable"); }

  // ---- DesktopApi: the channels the page calls ----
  {
    FakePlat plat; Out out; std::mutex pm; std::vector<std::string> raw;
    Fake* f = new Fake(); f->s.tempo = 120;
    DesktopApi::Config c; c.version = "9.9.9"; c.linkBackend = [f] { return std::unique_ptr<ILinkBackend>(f); };
    DesktopApi api(&plat, [&](const std::string& j) { std::lock_guard<std::mutex> g(pm); raw.push_back(j); }, c);
    auto call = [&](const std::string& body) { { std::lock_guard<std::mutex> g(pm); raw.clear(); } api.handle(body); std::lock_guard<std::mutex> g(pm); std::string r; for (auto& x : raw) if (x.find("\"dreply\"") != std::string::npos) r = x; return r; };
    auto pushes = [&](const char* ch) { std::lock_guard<std::mutex> g(pm); int n = 0; for (auto& x : raw) if (x.find("\"dpush\"") != std::string::npos && x.find(std::string("\"ch\":\"") + ch + "\"") != std::string::npos) n++; return n; };
    CHECK(has(api.initJson(), "\"link\":{\"available\":true"), "initJson: link available: %s", api.initJson().c_str());
    CHECK(has(call("{\"ch\":\"thunder:link-enable\",\"id\":1,\"a\":[true,128]}"), "\"v\":true"), "link-enable true");
    CHECK(f->s.tempo == 128 && f->en, "link-enable passes the bpm in first"); CHECK(pushes("thunder:link-state") == 1 && pushes("thunder:link-time") == 1, "enable pushes state + time as dpush");
    CHECK(has(call("{\"ch\":\"thunder:link-sync\",\"id\":2,\"a\":[true]}"), "\"v\":true") && f->ss, "link-sync");
    CHECK(has(call("{\"ch\":\"thunder:link-tempo\",\"id\":3,\"a\":[141]}"), "\"v\":true") && f->s.tempo == 141, "link-tempo");
    CHECK(has(call("{\"ch\":\"thunder:link-tempo\",\"id\":4,\"a\":[\"x\"]}"), "\"v\":false"), "link-tempo with a non-number: false");
    CHECK(has(call("{\"ch\":\"thunder:link-tempo\",\"id\":5,\"a\":[3]}"), "\"v\":false"), "link-tempo out of range: false");
    CHECK(has(call("{\"ch\":\"thunder:link-start\",\"id\":6,\"a\":[6000000000,true]}"), "\"v\":6000000000"), "link-start answers the Link time used");
    CHECK(f->calls.back() == "start@6000000000+play", "link-start passes at + sync: %s", f->calls.back().c_str());
    CHECK(has(call("{\"ch\":\"thunder:link-now\",\"id\":7,\"a\":[]}"), "\"v\":5000000000"), "link-now answers Link's clock");
    CHECK(has(call("{\"ch\":\"thunder:link-stop\",\"id\":8,\"a\":[]}"), "\"v\":true") && f->calls.back() == "stop", "link-stop");
    // a page reload leaves the session
    api.onLoadStart(); CHECK(!f->en, "onLoadStart: Link left");
    CHECK(has(call("{\"ch\":\"thunder:link-enable\",\"id\":9,\"a\":[false,0]}"), "\"v\":false"), "link-enable false answers false");
  }
  { // no backend (a build without the SDK, --selftest, --null-audio): the NOT-YET answers
    FakePlat plat; std::vector<std::string> raw; DesktopApi::Config c; c.version = "9.9.9"; DesktopApi api(&plat, [&](const std::string& j) { raw.push_back(j); }, c);
    CHECK(has(api.initJson(), "\"link\":{\"available\":false"), "no backend: link unavailable");
    api.handle("{\"ch\":\"thunder:link-enable\",\"id\":1,\"a\":[true,120]}"); CHECK(has(raw.back(), "\"v\":false"), "no backend: enable false");
    api.handle("{\"ch\":\"thunder:link-start\",\"id\":2,\"a\":[1,true]}"); CHECK(has(raw.back(), "\"v\":0"), "no backend: start 0");
    api.handle("{\"ch\":\"thunder:link-now\",\"id\":3,\"a\":[]}"); CHECK(has(raw.back(), "\"v\":0"), "no backend: now 0");
    api.handle("{\"ch\":\"thunder:link-stop\",\"id\":4,\"a\":[]}"); CHECK(has(raw.back(), "\"v\":false"), "no backend: stop false");
    DesktopApi::Config c2; c2.linkBackend = [] { return std::unique_ptr<ILinkBackend>(); };   // a factory that makes none
    DesktopApi api2(&plat, [&](const std::string&) {}, c2); CHECK(has(api2.initJson(), "\"available\":false"), "a factory with no backend: unavailable");
  }

  // ---- n1/link-tempo-reapply: a just-enabled Link that puts the first session's tempo back is corrected once, alone and inside the first second ----
  {
    Out out; Fake* f = new Fake(); f->s.tempo = 120;
    LinkSession ls(std::unique_ptr<ILinkBackend>(f), [&](const char* c, const std::string& j) { out.add(c, j); }, 0, [] { return 1.7e12; });
    ls.enable(true, 111); f->s.tempo = 97.5;   // Link's startup puts the old tempo back
    f->clock += 50000; ls.tick();
    CHECK(f->s.tempo == 111 && tempoOf(out.last("thunder:link-state")) == 111, "reapply: tempo put back to 111 after the first tick: %s", out.last("thunder:link-state").c_str());
    int n = 0; for (auto& c : f->calls) if (c == "tempo") n++;
    CHECK(n == 2, "reapply: setTempo called twice (enable + one re-apply): %d", n);
    f->s.tempo = 90; f->clock += 50000; ls.tick(); n = 0; for (auto& c : f->calls) if (c == "tempo") n++;
    CHECK(f->s.tempo == 90 && n == 2, "reapply: only once");
    ls.enable(false, 0);
    Out o2; Fake* g = new Fake(); g->s.tempo = 120;
    LinkSession l2(std::unique_ptr<ILinkBackend>(g), [&](const char* c, const std::string& j) { o2.add(c, j); }, 0, [] { return 1.7e12; });
    l2.enable(true, 111); g->s.tempo = 97.5; g->s.peers = 1; g->clock += 50000; l2.tick();
    CHECK(g->s.tempo == 97.5, "reapply: with peers the session's tempo wins");
    g->s.peers = 0; g->clock += 50000; l2.tick(); CHECK(g->s.tempo == 97.5, "reapply: dropped once peers were seen");
    Out o3; Fake* h = new Fake(); h->s.tempo = 120;
    LinkSession l3(std::unique_ptr<ILinkBackend>(h), [&](const char* c, const std::string& j) { o3.add(c, j); }, 0, [] { return 1.7e12; });
    l3.enable(true, 111); h->s.tempo = 97.5; h->clock += 2e6; l3.tick();
    CHECK(h->s.tempo == 97.5, "reapply: not after the first second");
    Out o4; Fake* k = new Fake(); k->s.tempo = 120;
    LinkSession l4(std::unique_ptr<ILinkBackend>(k), [&](const char* c, const std::string& j) { o4.add(c, j); }, 0, [] { return 1.7e12; });
    l4.enable(true, 111); l4.setTempo(140); k->s.tempo = 97.5; k->clock += 50000; l4.tick();
    CHECK(k->s.tempo == 140, "reapply: the app's latest tempo (setTempo) is the one put back: %g", k->s.tempo);
  }

  // ---- the real SDK ----
  const bool expect = std::getenv("THUNDER_EXPECT_LINK") != nullptr;
  if (!linkBuiltIn()) { CHECK(!expect, "THUNDER_EXPECT_LINK is set but this build has no Link"); CHECK(defaultLinkBackend() == nullptr, "no SDK: no default backend"); std::printf("real Link: not built in (skipped)\n"); }
  else {
    CHECK(defaultLinkBackend() != nullptr, "default backend");
    Out out;
    LinkSession a(defaultLinkBackend(), [&](const char* c, const std::string& j) { out.add(c, j); }, 0);
    const double n0 = a.now(), n1 = a.now(); CHECK(n0 > 0 && n1 >= n0, "Link's clock runs");
    CHECK(a.enable(true, 97.5), "real: enable");
    LinkSession* sa = &a; (void)sa;
    CHECK(has(out.last("thunder:link-state"), "\"enabled\":true") && has(out.last("thunder:link-state"), "\"tempo\":97.5"), "real: our tempo went in first: %s", out.last("thunder:link-state").c_str());
    // n1/link-tempo-reapply: after enable the tempo sticks through the first second (alone; with another Link session on the runner the value is not asserted)
    { std::string st; for (int i = 0; i < 44; i++) { a.tick(); std::this_thread::sleep_for(std::chrono::milliseconds(25)); } a.tick(); st = out.last("thunder:link-state");
      if (has(st, "\"peers\":0")) CHECK(std::fabs(tempoOf(st) - 97.5) < 0.01, "real: tempo sticks after enable: %s", st.c_str()); else std::printf("real: peers present, tempo-sticks value not asserted\n"); }
    CHECK(a.setTempo(111) && !a.setTempo(2000), "real: setTempo (range checked)");
    { bool got = false; for (int i = 0; i < 40 && !got; i++) { a.tick(); got = has(out.last("thunder:link-state"), "\"tempo\":111"); if (!got) { std::this_thread::sleep_for(std::chrono::milliseconds(25)); if (i == 20) a.setTempo(111); } }   // macOS CI: Link just enabled can still put its first session's tempo back for a moment (see the PR / For Fable)
      CHECK(got, "real: tempo change reported: %s", out.last("thunder:link-state").c_str()); }
    a.sync(true); const double at = a.now() + 200000; CHECK(a.start(at, true) == at, "real: start");
    a.tick(); CHECK(has(out.last("thunder:link-state"), "\"playing\":true"), "real: playing after start: %s", out.last("thunder:link-state").c_str());
    a.tick(); const std::string tm = out.last("thunder:link-time"), st = out.last("thunder:link-state");
    // the time message and the state come from one snapshot: they must agree on the tempo (a CI runner can hold another Link session that this one merges with, so the value itself is not asserted here; the two-peer part below checks tempo flow)
    CHECK(has(tm, "\"beat\":") && has(tm, "\"phase\":") && std::fabs(tempoOf(tm) - tempoOf(st)) < 0.01, "real: time message: %s (state %s)", tm.c_str(), st.c_str());
    std::this_thread::sleep_for(std::chrono::milliseconds(260));   // past the start's time: Link keeps the start / stop state with the later timestamp, so a stop stamped before a scheduled start can lose to it (seen on Windows CI)
    a.stop(); bool stopped = false; for (int i = 0; i < 40 && !stopped; i++) { a.tick(); stopped = has(out.last("thunder:link-state"), "\"playing\":false"); if (!stopped) std::this_thread::sleep_for(std::chrono::milliseconds(25)); }
    CHECK(stopped, "real: stopped: %s", out.last("thunder:link-state").c_str());
    // two peers in one process (Link finds the other over the loopback / a local multicast interface when the machine has one)
    Out outB; LinkSession b(defaultLinkBackend(), [&](const char* c, const std::string& j) { outB.add(c, j); }, 0);
    a.setTempo(111); b.enable(true, 0); a.sync(true); b.sync(true);
    bool met = false; for (int i = 0; i < 100 && !met; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); a.tick(); b.tick(); met = has(out.last("thunder:link-state"), "\"peers\":1") && has(outB.last("thunder:link-state"), "\"peers\":1"); }
    if (!met) std::printf("real Link, two peers: SKIPPED (no peer found in 5 s: no multicast interface on this machine)\n");
    else {
      std::printf("real Link, two peers: found each other\n");
      // sessions merge on their own rule (the older session's tempo wins), so what is asserted is that both agree, and that a change by one reaches the other
      bool agree = false; for (int i = 0; i < 60 && !agree; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); a.tick(); b.tick(); agree = std::fabs(tempoOf(out.last("thunder:link-state")) - tempoOf(outB.last("thunder:link-state"))) < 0.01; }
      CHECK(agree, "two peers: both on one tempo: %s / %s", out.last("thunder:link-state").c_str(), outB.last("thunder:link-state").c_str());
      a.setTempo(133); bool got = false; for (int i = 0; i < 60 && !got; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); a.tick(); b.tick(); got = std::fabs(tempoOf(outB.last("thunder:link-state")) - 133) < 0.01; }
      CHECK(got, "two peers: a tempo change reaches the other: %s", outB.last("thunder:link-state").c_str());
      b.start(b.now() + 300000, true); bool play = false; for (int i = 0; i < 60 && !play; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); a.tick(); play = has(out.last("thunder:link-state"), "\"playing\":true"); }
      CHECK(play, "two peers: start/stop sync reaches the other: %s", out.last("thunder:link-state").c_str());
    }
    a.enable(false, 0); b.enable(false, 0);
  }
  DONE("link_session");
}
