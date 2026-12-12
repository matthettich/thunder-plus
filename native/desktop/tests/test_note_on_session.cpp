// n1/note-on-bridge: the session's `note.on` / `note.off` messages reach thunder_live_note_on / note_off (docs/port/NOTE-ON-BRIDGE.md): hello caps.noteOn, a hand-played note on an IDLE engine counts in
// the core's stats, a refusal (a bad field, no engine) is an `err` event and never a reply to the page, and note.off is accepted. No audio is checked here (tests/test_live_noteon.cpp does that in the core).
#include <atomic>
#include <cstring>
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

int main() {
  std::atomic<ManualOut*> mo{nullptr};
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  std::atomic<bool> run{true};
  std::thread dev([&] { while (run) { ManualOut* m = mo; if (m && host.active()) m->tick(480); std::this_thread::sleep_for(std::chrono::milliseconds(5)); } });
  std::mutex m; std::vector<std::string> lines;
  tpd::SessionIo io; io.devWatchMs = 0;
  tpd::BridgeSession s(host, [&](const std::string& l) { std::lock_guard<std::mutex> g(m); lines.push_back(l); }, nullptr, io);
  auto count = [&](const char* a, const char* b = "") { std::lock_guard<std::mutex> g(m); int n = 0; for (auto& l : lines) if (l.find(a) != std::string::npos && l.find(b) != std::string::npos) n++; return n; };
  auto notes = [&] { thunder_live_stats st; std::memset(&st, 0, sizeof st); st.size = sizeof st; host.call([&](thunder_live* L) { return thunder_live_stats_get(L, &st); }); return (int)st.notes_played; };
  s.post("{\"t\":\"note.on\",\"track\":0,\"pad\":0}"); s.drain();
  CHECK(count("\"t\":\"err\"", "note.on") == 1, "note.on before any engine: an err event");
  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":1}"); s.drain();
  CHECK(host.active(), "engine up");
  CHECK(count("\"noteOn\":true") >= 1, "hello caps say noteOn");
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  const std::string K(tpa::extractMember(file, "kit"));
  s.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":1}"); s.drain();
  std::this_thread::sleep_for(std::chrono::milliseconds(100));   // the pads are adopted at the top of the next quantum
  const int errs0 = count("\"t\":\"err\"");
  const int n0 = notes();
  s.post("{\"t\":\"note.on\",\"track\":2,\"pad\":0,\"note\":48,\"vel\":1,\"col\":1,\"flags\":1}"); s.drain();
  for (int i = 0; i < 100 && notes() <= n0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CHECK(notes() > n0, "an idle engine plays a note.on (notes_played %d -> %d)", n0, notes());
  // n1/note-on-chop: a note.on with a shape (caps.noteChop) reaches thunder_live_note_on_x and plays
  CHECK(count("\"noteChop\":true") >= 1, "hello caps say noteChop");
  { const int n1 = notes();
    s.post("{\"t\":\"note.on\",\"track\":3,\"pad\":0,\"note\":48,\"ofs\":32,\"ofsSec\":0.01,\"durSec\":0.05,\"rel\":0.45}"); s.drain();
    for (int i = 0; i < 100 && notes() <= n1; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(notes() > n1, "an idle engine plays a shaped note.on (notes_played %d -> %d)", n1, notes()); }
  // n1/live-pad-note-on: hello caps.livePad; the shell's `live.ready` event lists ELECTRO's live-engine pads (13 is a bass) on tracks 0..31 (no song yet: every track), sent by itself once the kit's pool is
  // adopted and again on `live.ready {}`; a note.on for that pad then plays its ENGINE (notes_live_played)
  CHECK(count("\"livePad\":true") >= 1, "hello caps say livePad");
  { auto readyN = [&] { return count("\"t\":\"live.ready\"", "[13,4294967295]"); };
    for (int i = 0; i < 200 && readyN() < 1; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const int r0 = readyN(); CHECK(r0 >= 1, "a live.ready event lists the bass pad 13 on tracks 0..31 after kit.load (%d)", r0);
    s.post("{\"t\":\"live.ready\"}"); s.drain();
    for (int i = 0; i < 200 && readyN() <= r0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(readyN() > r0, "live.ready {}: the event again though nothing changed");
    auto livePlayed = [&] { thunder_live_stats st; std::memset(&st, 0, sizeof st); st.size = sizeof st; host.call([&](thunder_live* L) { return thunder_live_stats_get(L, &st); }); return (int)st.notes_live_played; };
    const int lp0 = livePlayed();
    s.post("{\"t\":\"note.on\",\"track\":5,\"pad\":13,\"note\":40,\"vel\":1}"); s.drain();
    for (int i = 0; i < 100 && livePlayed() <= lp0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(livePlayed() > lp0, "a note.on for a ready live pad plays its engine (notes_live_played %d -> %d)", lp0, livePlayed());
    s.post("{\"t\":\"note.off\",\"track\":5}"); s.drain(); }
  s.post("{\"t\":\"note.off\",\"track\":2,\"cols\":2}"); s.post("{\"t\":\"note.off\",\"track\":2}"); s.drain();
  CHECK(count("\"t\":\"err\"") == errs0, "a good note.on and note.off give no err event");
  const int en = count("\"t\":\"err\"", "note.on");
  s.post("{\"t\":\"note.on\",\"track\":2,\"pad\":0,\"vel\":2,\"id\":44}"); s.drain();
  CHECK(count("\"t\":\"err\"", "note.on") == en + 1 && count("\"t\":\"reply\"", "\"id\":44") == 1, "a refused note.on: an err event and an error reply for its id");
  s.post("{\"t\":\"note.on\",\"track\":2,\"pad\":0,\"ofsSec\":0.1}"); s.drain();
  CHECK(count("\"t\":\"err\"", "note.on") == en + 2 && count("ofsSec must be") == 1, "a shape with ofsSec and no durSec is refused by the shell");
  s.post("{\"t\":\"note.off\",\"track\":99}"); s.drain();
  CHECK(count("\"t\":\"err\"", "note.off") == 1, "a bad note.off: an err event");
  run = false; dev.join(); s.shutdown(); host.shutdown();
  std::printf("note_on_session: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
