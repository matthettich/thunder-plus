// n1/note-on-bridge: the session's `note.on` / `note.off` messages reach thunder_live_note_on / note_off (docs/port/NOTE-ON-BRIDGE.md): hello caps.noteOn, a hand-played note on an IDLE engine counts in
// the core's stats, a refusal (a bad field, no engine) is an `err` event and never a reply to the page, and note.off is accepted. No audio is checked here (tests/test_live_noteon.cpp does that in the core),
// except for the dry note (N1, track -1): a put pad, committed and played back to back on an idle engine, is heard at once, note.off cut silences it, the dry.lvl event arrives.
#include <atomic>
#include <cmath>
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
  std::atomic<float> peak{0.f};   // the loudest output sample since the last exchange
  std::thread dev([&] { while (run) { ManualOut* m = mo; if (m && host.active()) { for (float v : m->tick(480)) { const float a = v < 0 ? -v : v; if (a > peak.load()) peak.store(a); } } std::this_thread::sleep_for(std::chrono::milliseconds(5)); } });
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
  // N1: DRY NOTES (track -1, hello caps.noteDry)
  CHECK(count("\"noteDry\":true") >= 1, "hello caps say noteDry");
  { auto quiet = [&] { for (int i = 0; i < 100; i++) { peak.store(0.f); std::this_thread::sleep_for(std::chrono::milliseconds(100)); if (peak.load() < 1e-4f) return true; } return false; };
    CHECK(quiet(), "silence before the dry note");
    const int errs1 = count("\"t\":\"err\"");
    std::vector<float> x(48000 * 4); for (size_t i = 0; i < x.size(); i++) x[i] = 0.5f * std::sin((float)i * 0.05f);   // four seconds, so only the cut can end it in the test's time
    const std::string nf = std::to_string(x.size());
    // as the page sends them after an edit: put, buf.use, pads.commit, note.on with nothing in between
    s.post("{\"t\":\"put.header\",\"pid\":1,\"id\":0,\"c\":0,\"o\":0,\"n\":" + nf + ",\"last\":true,\"sr\":48000,\"ch\":1,\"frames\":" + nf + "}");
    s.post("B:" + tpd::base64Encode((const uint8_t*)x.data(), x.size() * 4));
    s.post("{\"t\":\"buf.use\",\"id\":0,\"pad\":200,\"layer\":0,\"kind\":\"pad\"}");
    s.post("{\"t\":\"pads.commit\",\"n\":1}");
    s.post("{\"t\":\"note.on\",\"track\":-1,\"pad\":200,\"voice\":5}"); s.drain();
    for (int i = 0; i < 200 && !(peak.load() > 0.1f); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(peak.load() > 0.1f, "an idle engine plays a put pad as a dry note at once (peak %g)", peak.load());
    for (int i = 0; i < 200 && count("\"t\":\"dry.lvl\"", "\"notes\":1,\"noPad\":0") < 1; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(count("\"t\":\"dry.lvl\"", "\"notes\":1,\"noPad\":0") >= 1, "the dry.lvl event arrives (1 note, none without a pad)");
    s.post("{\"t\":\"note.off\",\"track\":-1,\"voices\":32,\"cut\":true}"); s.drain();
    CHECK(quiet(), "note.off cut silences the dry note");
    CHECK(count("\"t\":\"err\"") == errs1, "no err event from the dry put, note.on and note.off");
    const int en1 = count("\"t\":\"err\"", "note.on");
    s.post("{\"t\":\"note.on\",\"track\":-1,\"pad\":200}"); s.drain();
    CHECK(count("\"t\":\"err\"", "note.on") == en1 + 1, "a dry note.on without a voice is refused");
    // N3: LIVE ENGINES ON THE DRY PATH (hello caps.dryLive): pad 210 has no buffer, so only a live engine can sound there. dry.live, then note.on at once.
    CHECK(count("\"dryLive\":true") >= 1, "hello caps say dryLive");
    CHECK(quiet(), "silence before the live dry note");
    const int errs2 = count("\"t\":\"err\""), lv = count("\"t\":\"dry.lvl\"");
    peak.store(0.f);
    s.post("{\"t\":\"dry.live\",\"pad\":210,\"voice\":{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":600}}}");
    s.post("{\"t\":\"note.on\",\"track\":-1,\"pad\":210,\"voice\":3,\"note\":36,\"flags\":1}"); s.drain();
    CHECK(count("\"t\":\"dry.live\",\"pad\":210,\"rc\":0,\"pads\":[210]}") == 1, "the dry.live event: rc 0, pads [210]");
    for (int i = 0; i < 200 && !(peak.load() > 0.01f && count("\"t\":\"dry.lvl\"") > lv); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(peak.load() > 0.01f && count("\"t\":\"dry.lvl\"") > lv, "the live bass sounds on the dry path (peak %g), dry.lvl shows it", peak.load());
    s.post("{\"t\":\"dry.live\",\"pad\":211,\"voice\":{\"engine\":\"nothing\"}}"); s.drain();
    CHECK(count("\"t\":\"dry.live\",\"pad\":211,\"rc\":-1,\"pads\":[210]}") == 1, "an unknown engine: rc -1");
    s.post("{\"t\":\"dry.live\",\"pad\":-1}"); s.drain();
    CHECK(count("\"t\":\"dry.live\",\"pad\":-1,\"rc\":0,\"pads\":[]}") == 1, "dry.live pad -1: no pad is live");
    CHECK(quiet(), "the cleared engine's note ends");
    CHECK(count("\"t\":\"err\"") == errs2, "dry.live gives no err event"); }
  // N4: THE BUFFER PLAYER (hello caps.player): open, data in two chunks (header, then the "B:" bytes), play; what is refused is still answered
  CHECK(count("\"player\":true") >= 1, "hello caps say player");
  { auto quiet = [&] { for (int i = 0; i < 100; i++) { peak.store(0.f); std::this_thread::sleep_for(std::chrono::milliseconds(100)); if (peak.load() < 1e-4f) return true; } return false; };
    auto wait = [&](const char* a, const char* b, int n) { for (int i = 0; i < 300 && count(a, b) < n; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10)); return count(a, b) >= n; };
    std::vector<float> x(20000 * 2); for (size_t i = 0; i < 20000; i++) { x[i] = 0.5f * std::sin((float)i * 0.05f); x[20000 + i] = x[i]; }   // L then R
    auto chunk = [&](size_t off, size_t n) { std::vector<float> c(x.begin() + (long)off, x.begin() + (long)(off + n)); c.insert(c.end(), x.begin() + (long)(20000 + off), x.begin() + (long)(20000 + off + n)); return "B:" + tpd::base64Encode((const uint8_t*)c.data(), c.size() * 4); };
    auto data = [&](int key, int off, int n) { s.post("{\"t\":\"player.data\",\"clip\":2,\"key\":" + std::to_string(key) + ",\"o\":" + std::to_string(off) + ",\"n\":" + std::to_string(n) + "}"); };
    auto play = [&](int tag, const char* extra = "") { s.post("{\"t\":\"player.play\",\"voice\":1,\"clip\":2,\"tag\":" + std::to_string(tag) + ",\"from\":0,\"to\":20000,\"pos\":0" + extra + "}"); };
    CHECK(quiet(), "silence before the player");
    const int errs = count("\"t\":\"err\"");
    s.post("{\"t\":\"player.open\",\"clip\":2,\"key\":77,\"ch\":2,\"frames\":20000,\"sr\":48000}"); s.drain();
    CHECK(count("{\"t\":\"player.clip\",\"clip\":2,\"key\":77,\"rc\":0}") == 1, "player.open answered rc 0");
    data(77, 0, 16384); s.post(chunk(0, 16384)); data(77, 16384, 3616); s.post(chunk(16384, 3616)); s.drain();
    CHECK(count("\"rc\":0,\"o\":0,\"n\":16384}") == 1 && count("\"rc\":0,\"o\":16384,\"n\":3616}") == 1, "both chunks answered rc 0");
    peak.store(0.f); play(901); s.drain();
    for (int i = 0; i < 200 && !(peak.load() > 0.1f); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(peak.load() > 0.1f, "the clip sounds (peak %g)", peak.load());
    CHECK(wait("\"t\":\"player.pos\",\"voice\":1,\"tag\":901,\"st\":1,", "\"inc\":1}", 1), "a playing player.pos");
    CHECK(wait("\"tag\":901,\"st\":0,", "\"t\":\"player.pos\"", 1), "the ended player.pos");
    play(902, ",\"flags\":1"); s.drain(); CHECK(wait("\"tag\":902,\"st\":1,", "", 1), "a looping play");
    s.post("{\"t\":\"player.stop\",\"voices\":2}"); s.drain(); CHECK(wait("\"tag\":902,\"st\":0,", "", 1) && quiet(), "player.stop ends it");
    CHECK(count("\"t\":\"err\"") == errs, "no err event from a good open, data, play and stop");
    // refusals, each answered
    data(78, 0, 16384); s.post(chunk(0, 16384)); s.drain();
    CHECK(count("\"key\":78,\"rc\":-1,\"o\":0,\"n\":16384}") == 1, "another key: rc -1");
    data(77, 0, 16384); s.post(chunk(0, 3616)); s.drain();
    CHECK(count("\"key\":77,\"rc\":-1,\"o\":0,\"n\":16384}") == 1, "the wrong number of bytes: rc -1");
    data(77, 100, 16384); s.post(chunk(0, 16384)); s.drain();
    CHECK(count("\"key\":77,\"rc\":-1,\"o\":100,\"n\":16384}") == 1, "an offset off the block: rc -1");
    s.post("{\"t\":\"player.open\",\"clip\":9,\"key\":5,\"ch\":1,\"frames\":10,\"sr\":48000}"); s.drain();
    CHECK(count("{\"t\":\"player.clip\",\"clip\":9,\"key\":5,\"rc\":-1}") == 1, "a bad open: rc -1");
    s.post("{\"t\":\"player.play\",\"voice\":1,\"clip\":2,\"tag\":903,\"from\":0,\"to\":10,\"pos\":10}"); s.drain();
    CHECK(count("{\"t\":\"player.pos\",\"voice\":1,\"tag\":903,\"st\":-1,\"rc\":-1}") == 1, "a bad range: one player.pos st -1");
    s.post("{\"t\":\"player.play\",\"voice\":1,\"clip\":5,\"tag\":904,\"from\":0,\"to\":10,\"pos\":0}"); s.drain();
    CHECK(count("\"tag\":904,\"st\":-1,\"rc\":-1}") == 1, "a clip that is not open: refused by the core");
    CHECK(count("\"t\":\"err\"") == errs, "open / data / play refusals are their own events, not err");
    s.post("{\"t\":\"player.stop\",\"voices\":70000}"); s.drain(); CHECK(count("\"t\":\"err\"", "player.stop") == 1, "a bad stop: an err event");
    // a binary message belongs to the LAST header: player.data's replaces a put.header and the other way round
    const std::string put = "{\"t\":\"put.header\",\"pid\":9,\"id\":1,\"c\":0,\"o\":0,\"n\":16384,\"last\":true,\"sr\":48000,\"ch\":1,\"frames\":16384}";
    const std::string mono = "B:" + tpd::base64Encode((const uint8_t*)x.data(), 16384 * 4);
    data(77, 0, 16384); s.post(chunk(0, 16384)); s.post(put); s.post(mono); s.drain();
    CHECK(count("\"t\":\"put.done\",\"pid\":9,\"ok\":true") == 1, "put still works after a player.data");
    const int ok0 = count("\"rc\":0,\"o\":0,\"n\":16384}");
    data(77, 0, 16384); s.post(put); s.post(mono); s.drain();
    CHECK(count("\"t\":\"put.done\",\"pid\":9,\"ok\":true") == 2 && count("\"key\":77,\"rc\":-1,\"o\":0,\"n\":16384}") == 2, "put.header replaces a waiting player.data, which is answered rc -1");
    s.post(put); data(77, 0, 16384); s.post(chunk(0, 16384)); s.drain();
    CHECK(count("\"rc\":0,\"o\":0,\"n\":16384}") == ok0 + 1 && count("\"t\":\"err\"", "put header is dropped") == 1, "player.data replaces an armed put.header");
    s.post("{\"t\":\"player.close\",\"clip\":-1}"); data(77, 0, 16384); s.post(chunk(0, 16384)); s.drain();
    CHECK(count("\"key\":77,\"rc\":-1,\"o\":0,\"n\":16384}") == 3, "data after close: rc -1");
    // engine down
    host.shutdown();
    s.post("{\"t\":\"player.open\",\"clip\":0,\"key\":6,\"ch\":1,\"frames\":10,\"sr\":48000}");
    s.post("{\"t\":\"player.data\",\"clip\":0,\"key\":6,\"o\":0,\"n\":10}"); s.post("B:" + tpd::base64Encode((const uint8_t*)x.data(), 40));
    s.post("{\"t\":\"player.play\",\"voice\":0,\"clip\":0,\"tag\":905,\"from\":0,\"to\":10,\"pos\":0}"); s.drain();
    CHECK(count("{\"t\":\"player.clip\",\"clip\":0,\"key\":6,\"rc\":-2}") == 1 && count("\"key\":6,\"rc\":-2,\"o\":0,\"n\":10}") == 1 && count("\"tag\":905,\"st\":-1,\"rc\":-2}") == 1, "engine down: open, data and play each answered rc -2"); }
  run = false; dev.join(); s.shutdown(); host.shutdown();
  std::printf("note_on_session: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
