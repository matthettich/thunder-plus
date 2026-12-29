// H6: the thunderCore bridge end to end on the host (bridge_session.h): the page's messages in, replies and events out, with the live engine behind a hand-driven output.
// The same sequence the page client sends: hello (ask), song.load (ask), kit.load, a put + buf.use + pads.commit, play, mix.set, stop; the refusals; engine.reset.
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include "bridge_session.h"
#include "pad_filler.h"
#include "check.h"
#include "rt/json.h"
#include "test_audio.h"
#include "text_util.h"
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

struct Sink {
  std::mutex m; std::vector<std::string> lines;
  void add(const std::string& block) { std::lock_guard<std::mutex> g(m); size_t i = 0; while (i < block.size()) { size_t j = block.find('\n', i); if (j == std::string::npos) j = block.size(); if (j > i) lines.push_back(block.substr(i, j - i)); i = j + 1; } }
  std::vector<std::string> all() { std::lock_guard<std::mutex> g(m); return lines; }
  // the first line containing every part, from index `from`
  std::string find(std::initializer_list<const char*> parts, size_t from = 0) { auto v = all(); for (size_t i = from; i < v.size(); i++) { bool ok = true; for (auto p : parts) if (v[i].find(p) == std::string::npos) ok = false; if (ok) return v[i]; } return ""; }
  int count(const char* part) { int n = 0; for (auto& l : all()) if (l.find(part) != std::string::npos) n++; return n; }
};

// n1/chains-readouts: a song whose chains patch is Track In 1 -> Utility (gain -10, modulated by a Const of 0.1) -> Meter -> Limiter -> Utility (bypassed by its own _byp) -> Chain Out 1, CHN on for track 1 (as native/tests/chtel_common.h)
static std::string chtelSong() {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ticks\":6,\"master\":255,\"mout\":255,\"ntr\":8,\"song\":[[-1,-1";
  for (int t = 2; t < 32; t++) s += ",-1";
  s += "]],\"chains\":[[[0,0]]],\"plen\":[8],\"phrases\":[[";
  for (int i = 0; i < 8; i++) s += std::string(i ? "," : "") + "[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]";
  s += "]],\"mix\":[";
  for (int t = 0; t < 32; t++) s += std::string(t ? "," : "") + "{\"vol\":224,\"trim\":128,\"pan\":128,\"mute\":false,\"solo\":false}";
  s += "],\"chainOn\":[true";
  for (int t = 1; t < 32; t++) s += ",false";
  const char* mods = "{\"id\":\"i1\",\"type\":\"trackIn\",\"params\":{\"track\":1,\"pre\":0}},{\"id\":\"c1\",\"type\":\"const\",\"params\":{\"value\":0.1}},{\"id\":\"u1\",\"type\":\"utility\",\"params\":{\"gain\":-10}},{\"id\":\"m1\",\"type\":\"meter\",\"params\":{\"trim\":0}},"
                     "{\"id\":\"l1\",\"type\":\"limiter\",\"params\":{}},{\"id\":\"b1\",\"type\":\"utility\",\"params\":{\"gain\":0,\"_byp\":1}},{\"id\":\"o1\",\"type\":\"chainOut\",\"params\":{\"track\":1,\"level\":1}}";
  std::string c = "{\"from\":[\"c1\",\"out\"],\"to\":[\"u1\",\"p:gain\"]}";
  const char* ch[] = {"i1", "u1", "m1", "l1", "b1", "o1"};
  for (int k = 0; k + 1 < 6; k++) c += std::string(",{\"from\":[\"") + ch[k] + "\",\"out\"],\"to\":[\"" + ch[k + 1] + "\",\"in\"]},{\"from\":[\"" + ch[k] + "\",\"outR\"],\"to\":[\"" + ch[k + 1] + "\",\"inR\"]}";
  return s + "],\"chainPatch\":{\"format\":\"chains.patch\",\"version\":1,\"modules\":[" + mods + "],\"cables\":[" + c + "]}}";
}

int main() {
  std::atomic<ManualOut*> mo{nullptr};   // written by the session worker (the factory), read by the device thread
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  Sink sink;
  tpd::BridgeSession s(host, [&](const std::string& l) { sink.add(l); });
  // a device thread: ticks the output while the test runs
  std::atomic<bool> run{true}; std::atomic<double> peak{0};
  std::thread dev([&] { while (run) { ManualOut* m = mo; if (m && host.active()) { auto b = m->tick(480); double p = 0; for (float f : b) p = std::fmax(p, std::fabs(f)); if (p > peak) peak = p; } std::this_thread::sleep_for(std::chrono::milliseconds(5)); } });

  // before hello: nothing is on, a command is answered with an error, never a crash
  s.post("{\"t\":\"bpm\",\"v\":100}"); s.drain();
  CHECK(sink.count("\"t\":\"err\"") == 1 && sink.find({"engine is down"}) != "", "a command before hello: err event");
  s.post("{\"t\":\"hello\",\"v\":1,\"app\":\"x\",\"id\":1}"); s.drain();
  { auto l = sink.find({"\"t\":\"reply\"", "\"id\":1"}); CHECK(l.find("\"nativeAudio\":false") != std::string::npos && !host.active(), "hello without live: answered, nothing started (%s)", l.c_str()); }
  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":2}"); s.drain();
  { auto l = sink.find({"\"t\":\"reply\"", "\"id\":2"}); thunder::JsonDoc d; CHECK(d.parse(l), "hello reply is JSON: %s", l.c_str());
    thunder::Json r = d.root(); thunder::Json caps = r.obj("caps");
    CHECK(host.active() && r.num("v") == 1 && r.num("sr") == 48000 && r.str("host") == "desktop" && caps.boolean("nativeAudio") && !caps.boolean("midi") && caps.arr("engines").size() >= 26 && r.boolean("live"), "hello live: v, sr, host, caps (%s)", l.substr(0, 200).c_str()); }
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  const std::string S(tpa::extractMember(file, "song")), K(tpa::extractMember(file, "kit"));
  s.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + S + ",\"vars\":null,\"rev\":7,\"id\":3}"); s.drain();
  { auto l = sink.find({"\"t\":\"reply\"", "\"id\":3"}); thunder::JsonDoc d; d.parse(l); CHECK(d.root().get("pending").asBool() && !d.root().get("ok").asBool() && (int)d.root().num("rev") == 7, "song.load before a kit: pending, rev 7 (%s)", l.substr(0, 200).c_str());
    CHECK(sink.find({"\"t\":\"fit\""}) != "", "a fit event follows"); }
  s.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":1}"); s.drain();
  { auto l = sink.find({"\"t\":\"kit\"", "\"ok\":true"}); CHECK(l != "" && l.find("\"pads\":") != std::string::npos && l.find("\"empty\":[") != std::string::npos, "kit event with pads and empty: %s", l.substr(0, 160).c_str());
    CHECK(sink.count("\"t\":\"fit\"") == 2, "a second fit event follows the kit"); }
  // a put and its use: a mono pad of 4800 frames into slot 200 (an empty slot of the kit), in two chunks
  { std::vector<float> x(4800); for (size_t i = 0; i < x.size(); i++) x[i] = 0.5f * std::sin((float)i * 0.05f);
    for (int part = 0; part < 2; part++) {
      s.post("{\"t\":\"put.header\",\"pid\":1,\"id\":0,\"c\":0,\"o\":" + std::to_string(part * 2400) + ",\"n\":4800,\"last\":" + (part ? "true" : "false") + ",\"sr\":48000,\"ch\":1,\"frames\":4800}");
      s.post("B:" + tpd::base64Encode((const uint8_t*)x.data() + part * 2400 * 4, 2400 * 4));
    }
    s.drain();
    CHECK(sink.find({"\"t\":\"put.done\"", "\"ok\":true"}) != "", "put.done ok");
    s.post("{\"t\":\"buf.use\",\"id\":0,\"pad\":200,\"layer\":0,\"kind\":\"pad\"}"); s.post("{\"t\":\"buf.free\",\"id\":0}"); s.post("{\"t\":\"pads.commit\",\"n\":1}"); s.drain();
    CHECK(sink.find({"\"where\":\"buf.use\""}) == "" && sink.find({"\"where\":\"pads.commit\""}) == "", "buf.use and pads.commit raised no error: %s", sink.find({"\"t\":\"err\""}, 1).c_str());
    s.post("{\"t\":\"buf.use\",\"id\":9,\"pad\":201,\"layer\":0,\"kind\":\"pad\"}"); s.drain(); CHECK(sink.find({"no put with id 9"}) != "", "buf.use without a put: err");
    // a broken put: bytes with no header, and an incomplete transfer
    s.post("B:AAAA"); s.drain(); CHECK(sink.find({"without a put.header"}) != "", "bytes without a header: err");
  }
  s.post("{\"t\":\"mix.set\",\"tr\":0,\"k\":\"vol\",\"v\":0.8,\"ramp\":480}"); s.post("{\"t\":\"meters.want\",\"rate\":30}"); s.post("{\"t\":\"bpm\",\"v\":120}"); s.drain();
  s.post("{\"t\":\"play\",\"mode\":\"song\",\"row\":0}"); s.drain();
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  CHECK(sink.count("\"t\":\"clock\"") > 0 && sink.find({"\"t\":\"clock\"", "\"load\":"}) != "", "clock events carry the load figure");
  CHECK(sink.find({"\"t\":\"clock\"", "\"load\":", "\"loadAvg\":"}) != "", "clock events carry loadAvg (the ~1 s average) beside load (the peak hold)");
  CHECK(sink.count("\"t\":\"meters\"") > 0, "meters events arrive (%d)", sink.count("\"t\":\"meters\""));
  CHECK(sink.find({"\"t\":\"state\""}) != "" || sink.find({"\"t\":\"pos\""}) != "", "state / pos events");
  CHECK(peak > 0.001, "the song made sound (peak %.4f)", (double)peak);
  CHECK(sink.find({"\"where\":\"play\""}) == "", "play raised no error");
  // refusals: an ask carries an error reply
  s.post("{\"t\":\"render.start\",\"id\":40}");   /* n1/native-render: a render.start without rid / path is refused */ s.post("{\"t\":\"song.patch\",\"id\":41}"); s.post("{\"t\":\"mix.set\",\"tr\":1,\"k\":\"send\",\"v\":1}"); s.post("{\"t\":\"midi.cfg\",\"outs\":[\"\",\"\",\"\",\"\"],\"clockOut\":[false,false,false,false],\"gearDelay\":[0,0,0,0]}"); s.drain();
  CHECK(sink.find({"\"t\":\"reply\"", "\"id\":40", "\"err\":"}) != "" && sink.find({"\"t\":\"reply\"", "\"id\":41", "\"err\":"}) != "", "refused asks get an error reply");
  CHECK(sink.find({"\"where\":\"midi.cfg\"", "no MIDI"}) != "", "midi.cfg: err naming the missing MIDI");
  s.post("{\"t\":\"stop\"}"); s.drain();
  // engine.reset: down, up, and the page's state is gone
  const int ups = sink.count("\"up\":true");
  s.post("{\"t\":\"engine.reset\"}"); s.drain();
  CHECK(sink.count("\"up\":false") == 1 && sink.count("\"up\":true") == ups + 1 && host.active(), "engine.reset: engine up:false then up:true");
  s.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + S + ",\"vars\":null,\"rev\":8,\"id\":50}"); s.drain();
  CHECK(sink.find({"\"t\":\"reply\"", "\"id\":50", "\"pending\":true"}) != "", "after a reset the kit is gone: the song is pending again");
  // M4 parity: the caps, the meters lists, fx.values as an ask
  CHECK(sink.find({"\"id\":2", "\"meters2\":true", "\"notes\":true", "\"metro\":true", "\"countIn\":true", "\"lowLat\":true", "\"fxValues\":true", "\"trackMove\":true", "\"recoveryPut\":false"}) != "", "hello caps: meters2, notes and fxValues true, recoveryPut false without a recovery folder: %s", sink.find({"\"id\":2"}).c_str());
  s.post("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[0,\"m\"],\"dyn\":[0]}"); s.post("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[],\"dyn\":[]}"); s.post("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[99]}"); s.drain();
  CHECK(sink.find({"\"where\":\"meters.want\"", "bad track"}) != "" && sink.count("\"where\":\"meters.want\"") == 1, "meters.want with lists reaches the core; a bad track is refused (%d errs)", sink.count("\"where\":\"meters.want\""));
  s.post("{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"pump\",\"v\":[0.5,0.25],\"id\":60}"); s.post("{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"pump\",\"v\":[],\"id\":61}"); s.post("{\"t\":\"fx.values\",\"tr\":0,\"slot\":9,\"kind\":\"mod\",\"v\":[1],\"id\":62}"); s.drain();
  CHECK(sink.find({"\"t\":\"reply\"", "\"id\":60", "\"ok\":false", "\"error\":\"rc "}) != "", "fx.values on an empty slot: the core refuses, the ask gets {ok:false, error}: %s", sink.find({"\"id\":60"}).c_str());
  CHECK(sink.find({"\"id\":61", "\"ok\":false", "1..512"}) != "" && sink.find({"\"id\":62", "\"ok\":false", "slot must be 0..7"}) != "", "fx.values refusals carry ok:false and error");
  // n1/spectrum-tap: scope.want switches the master sample tap; the windows arrive as `scope` events (docs/port/SCOPE-TAP.md); a bad argument is refused with an err and nothing changes
  CHECK(sink.find({"\"id\":2", "\"scope\":true"}) != "", "hello caps: scope true");
  CHECK(sink.count("\"t\":\"scope\"") == 0, "no scope event before scope.want");
  s.post("{\"t\":\"scope.want\",\"on\":true,\"hz\":30,\"frames\":512}"); s.post("{\"t\":\"scope.want\",\"on\":true,\"frames\":64}"); s.post("{\"t\":\"scope.want\",\"hz\":10}"); s.drain();
  CHECK(sink.count("\"where\":\"scope.want\"") == 2, "scope.want: frames 64 and a missing `on` are refused (%d errs)", sink.count("\"where\":\"scope.want\""));
  std::this_thread::sleep_for(std::chrono::milliseconds(700)); s.drain();
  { const std::string ln = sink.find({"\"t\":\"scope\"", "\"n\":512", "\"sr\":48000"});
    CHECK(!ln.empty() && sink.count("\"t\":\"scope\"") >= 4, "scope events arrive (%d)", sink.count("\"t\":\"scope\""));
    CHECK(ln.find("\"seq\":") != std::string::npos && ln.find("\"f\":") != std::string::npos && ln.find("\"lapped\":") != std::string::npos, "a scope event has seq, f and lapped");
    const size_t b = ln.find("\"b\":\""); const size_t e = b == std::string::npos ? b : ln.find('"', b + 5);
    CHECK(b != std::string::npos && e != std::string::npos && e - (b + 5) == 2732, "512 floats are 2732 base64 characters (%zu)", e == std::string::npos ? (size_t)0 : e - (b + 5)); }
  s.post("{\"t\":\"scope.want\",\"on\":false}"); s.drain(); std::this_thread::sleep_for(std::chrono::milliseconds(300)); s.drain();
  { const int n0 = sink.count("\"t\":\"scope\""); std::this_thread::sleep_for(std::chrono::milliseconds(400)); s.drain(); CHECK(sink.count("\"t\":\"scope\"") == n0, "scope.want off: no more events"); }
  // n1/track-analysers: scope.want {tr} watches a track (hello caps scopeTracks 4); the event is the scope event with `tr`; a fifth track is refused (E_LIMIT as an err); off stops it
  CHECK(sink.find({"\"id\":2", "\"scopeTracks\":4"}) != "", "hello caps: scopeTracks 4");
  for (int t = 3; t < 7; t++) s.post("{\"t\":\"scope.want\",\"on\":true,\"tr\":" + std::to_string(t) + ",\"hz\":30,\"frames\":512}");
  s.post("{\"t\":\"scope.want\",\"on\":true,\"tr\":7,\"frames\":512}"); s.post("{\"t\":\"scope.want\",\"on\":true,\"tr\":40}"); s.drain();
  { const int errs0 = sink.count("\"where\":\"scope.want\""); CHECK(errs0 >= 2 + 2, "a fifth track and tr 40 are refused (%d errs in all)", errs0); }
  std::this_thread::sleep_for(std::chrono::milliseconds(700)); s.drain();
  { const std::string ln = sink.find({"\"t\":\"scope\"", "\"tr\":3,", "\"n\":512", "\"sr\":48000"});
    CHECK(!ln.empty(), "a track scope event arrives with tr");
    CHECK(ln.find("\"seq\":") != std::string::npos && ln.find("\"f\":") != std::string::npos && ln.find("\"lapped\":") != std::string::npos, "it has seq, f and lapped");
    CHECK(sink.find({"\"t\":\"scope\"", "\"tr\":6,"}) != "" && sink.find({"\"t\":\"scope\"", "\"tr\":7,"}) == "", "tracks 3..6 are watched, 7 is not"); }
  for (int t = 3; t < 7; t++) s.post("{\"t\":\"scope.want\",\"on\":false,\"tr\":" + std::to_string(t) + "}");
  s.drain(); std::this_thread::sleep_for(std::chrono::milliseconds(300)); s.drain();
  { const int n0 = sink.count("\"t\":\"scope\""); std::this_thread::sleep_for(std::chrono::milliseconds(400)); s.drain(); CHECK(sink.count("\"t\":\"scope\"") == n0, "track scopes off: no more events"); }
  // ML: the pump windows' ops reach the core (caps.fxHold; a type the core does not know is its E_ARG as an err; a hold for a slot with nothing in it is accepted: the audio side drops it)
  CHECK(sink.find({"\"id\":2", "\"fxHold\":true", "\"fxState\":true"}) != "", "hello caps: fxHold and fxState true");
  s.post("{\"t\":\"fx.hold\",\"tr\":\"m\",\"slot\":0,\"type\":\"pmaster\",\"kind\":3,\"a\":1}"); s.post("{\"t\":\"fx.telOn\",\"tr\":\"m\",\"slot\":0,\"type\":\"pnope\"}"); s.post("{\"t\":\"fx.telOn\",\"tr\":\"m\",\"slot\":0,\"type\":\"pmaster\",\"mask\":2}"); s.post("{\"t\":\"fx.telOff\",\"tr\":\"m\",\"slot\":0}"); s.drain();
  CHECK(sink.count("\"where\":\"fx.hold\"") == 0 && sink.count("\"where\":\"fx.telOff\"") == 0 && sink.count("\"where\":\"fx.telOn\"") == 1 && sink.find({"\"where\":\"fx.telOn\"", "rc -1"}) != "", "fx.hold / fx.telOn / fx.telOff reach the core; an unknown pump type is refused there (%d errs)", sink.count("\"where\":\"fx.telOn\""));
  // n1/chains-readouts (docs/port/CHAINS-TELEMETRY.md): chains.tel reaches the core, the frames come back as chains.tel events (the worklet's mods / shows / jacks / byp), off stops them
  CHECK(sink.find({"\"id\":2", "\"chainsTel\":true"}) != "", "hello caps: chainsTel true");
  // n1/caps2 (live.h CAPS2): the second caps word reaches the hello as `liveCaps2` (no bit built yet: 0), beside `liveCaps`
  { const std::string c2 = "\"liveCaps2\":" + std::to_string(thunder_live_caps2()) + "}";
    CHECK(sink.find({"\"id\":2", "\"liveCaps\":", c2.c_str()}) != "", "hello caps: liveCaps2 is thunder_live_caps2() (%u)", thunder_live_caps2()); }
  CHECK(thunder_live_caps2() == (THUNDER_LIVE_CAP2_NOTE_CHOP | THUNDER_LIVE_CAP2_LIVE_PAD | THUNDER_LIVE_CAP2_RENDER | THUNDER_LIVE_CAP2_RENDER_SEED | THUNDER_LIVE_CAP2_LAYERS | THUNDER_LIVE_CAP2_STEM | THUNDER_LIVE_CAP2_DRY | THUNDER_LIVE_CAP2_DRY_LIVE | THUNDER_LIVE_CAP2_PLAYER | THUNDER_LIVE_CAP2_FONT_MAKE | THUNDER_LIVE_CAP2_DRY_SF), "caps2: bit 0 NOTE_CHOP (n1/note-on-chop), bit 1 LIVE_PAD (n1/live-pad-note-on), bit 2 RENDER (n1/native-render), bit 3 RENDER_SEED (n1/render-seed), bit 4 LAYERS, bit 5 STEM, bit 6 DRY (N1), bit 7 DRY_LIVE (N3), bit 8 PLAYER (N4)");
  CHECK(THUNDER_LIVE_CAP2_DRY == 64u && sink.find({"\"id\":2", "\"noteDry\":true"}) != "", "caps2 bit 6 DRY (N1): hello caps.noteDry true");
  CHECK(THUNDER_LIVE_CAP2_RENDER_SEED == 8u && sink.find({"\"id\":2", "\"renderSeed\":true"}) != "", "caps2 bit 3 RENDER_SEED (n1/render-seed): hello caps.renderSeed true");
  CHECK(sink.find({"\"id\":2", "\"stem\":true"}) != "", "caps2 bit 5 STEM: hello caps.stem");
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_RENDER) != 0 && sink.find({"\"id\":2", "\"nativeRender\":true"}) != "", "caps2 bit 2 RENDER (n1/native-render): hello caps.nativeRender true");
  CHECK(sink.find({"\"id\":2", "\"noteChop\":true"}) != "", "hello caps: noteChop true (caps2 bit 0)");
  CHECK(sink.find({"\"id\":2", "\"livePad\":true"}) != "", "hello caps: livePad true (caps2 bit 1)");
  s.post("{\"t\":\"chains.tel\",\"on\":1}"); s.post("{\"t\":\"chains.tel\",\"on\":true,\"track\":32}"); s.drain();
  CHECK(sink.count("\"where\":\"chains.tel\"") == 2, "chains.tel: a bad on and a bad track are refused (%d errs)", sink.count("\"where\":\"chains.tel\""));
  if (thunder_live_caps() & THUNDER_LIVE_CAP_EFFECTS) {   // the chains song needs the effects library (not in the MSVC library-test job)
  s.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":2}"); s.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + chtelSong() + ",\"vars\":null,\"rev\":9,\"id\":80}"); s.drain();
  CHECK(sink.find({"\"t\":\"reply\"", "\"id\":80", "\"ok\":true"}) != "", "the chains song loads: %s", sink.find({"\"id\":80"}).substr(0, 200).c_str());
  s.post("{\"t\":\"chains.tel\",\"on\":true,\"rate\":30}"); s.post("{\"t\":\"play\",\"mode\":\"song\",\"row\":0}"); s.drain();
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  { const std::string l = sink.find({"\"t\":\"chains.tel\""});
    CHECK(l != "" && sink.count("\"t\":\"chains.tel\"") >= 5, "chains.tel events arrive (%d)", sink.count("\"t\":\"chains.tel\""));
    const std::string last = [&] { std::string r; for (auto& x : sink.all()) if (x.find("\"t\":\"chains.tel\"") != std::string::npos) r = x; return r; }();
    thunder::JsonDoc d; CHECK(d.parse(last), "a chains.tel event is JSON: %s", last.substr(0, 160).c_str());
    CHECK(last.find("\"mods\":[[\"u1\",\"gain\",-1.59999") != std::string::npos, "the modulated Utility gain, -1.6 dB: %s", last.substr(0, 200).c_str());
    CHECK(last.find("[\"m1\",[") != std::string::npos && last.find("[\"l1\",[") != std::string::npos, "the Meter's and the Limiter's displays");
    CHECK(last.find("\"byp\":[\"b1\"]") != std::string::npos, "the bypassed module: %s", last.substr(last.find("\"byp\"")).c_str()); }
  s.post("{\"t\":\"chains.tel\",\"on\":false}"); s.drain(); std::this_thread::sleep_for(std::chrono::milliseconds(200));
  { const int n0 = sink.count("\"t\":\"chains.tel\""); std::this_thread::sleep_for(std::chrono::milliseconds(400)); CHECK(sink.count("\"t\":\"chains.tel\"") == n0, "off: no more chains.tel events"); }
  s.post("{\"t\":\"stop\"}"); s.drain();
  } else std::printf("chains.tel frames: skipped (this build has no effects library: the Core (Windows x64, MSVC) library-test job)\n");
  // R-1: the limits, refused at once with an error reply for an ask
  CHECK(!s.post("{\"t\":\"song.load\",\"S\":\"" + std::string(tpd::kMaxSongBytes, 'x') + "\",\"id\":70}"), "a song.load over 16 MiB is refused by post()");
  CHECK(sink.find({"\"id\":70", "\"ok\":false", "16 MiB"}) != "" && sink.find({"\"where\":\"song.load\"", "refused"}) != "", "... with an err and an error reply");
  CHECK(!s.post("B:" + std::string(tpd::kMaxPutChars + 1, 'A')) && sink.find({"\"where\":\"put\"", "24 M"}) != "", "a put chunk over 24 M chars is refused");
  CHECK(s.post("{\"t\":\"bpm\",\"v\":120}"), "a normal message is accepted"); s.drain();
  // M4 recovery.* (a folder of its own): put, announce after hello, get, drop
  { namespace fs = std::filesystem; const fs::path rd = fs::temp_directory_path() / "tpd_session_recovery"; fs::remove_all(rd);
    tpd::RecoveryStore rs(rd.u8string()); Sink s2; tpd::BridgeSession b2(host, [&](const std::string& l) { s2.add(l); }, &rs);
    b2.post("{\"t\":\"recovery.get\",\"id\":1}"); b2.drain(); CHECK(s2.find({"\"id\":1", "\"ok\":false"}) != "", "no copy yet: recovery.get says so");
    b2.post("{\"t\":\"recovery.put\",\"project\":\"{\\\"app\\\":\\\"thunder-project\\\",\\\"v\\\":1,\\\"song\\\":{}}\"}"); b2.post("{\"t\":\"recovery.put\",\"project\":\"\"}"); b2.post("{\"t\":\"recovery.put\",\"project\":5}"); b2.drain();
    CHECK(rs.has() && fs::exists(rd / "recovery.put.thunder") && !fs::exists(rd / "recovery.put.thunder.tmp"), "recovery.put stored atomically; an empty or non-string project is ignored (the copy stays)");
    b2.post("{\"t\":\"hello\",\"v\":1,\"id\":2}"); b2.drain(); CHECK(s2.find({"\"t\":\"recovery\"", "\"time\":"}) != "", "the copy is announced after hello");
    b2.post("{\"t\":\"recovery.get\",\"id\":3}"); b2.drain(); CHECK(s2.find({"\"id\":3", "\"ok\":true", "\"source\":\"put\"", "thunder-project"}) != "", "recovery.get returns the put: %s", s2.find({"\"id\":3"}).c_str());
    // D-02: a lone surrogate in the page text (WTF-8 ED A0 BD) is stored as U+FFFD, so the reply is valid UTF-8
    b2.post("{\"t\":\"recovery.put\",\"project\":\"x\\ud83dy\"}"); b2.post("{\"t\":\"recovery.get\",\"id\":6}"); b2.drain();
    { const std::string r6 = s2.find({"\"id\":6", "\"ok\":true"}); CHECK(r6 != "" && r6.find("\xED\xA0\xBD") == std::string::npos && r6.find("\xEF\xBF\xBD") != std::string::npos, "recovery.put: a lone surrogate comes back as U+FFFD: %s", r6.c_str()); }
    b2.post("{\"t\":\"recovery.drop\",\"id\":4}"); b2.post("{\"t\":\"recovery.get\",\"id\":5}"); b2.drain(); CHECK(!rs.has() && s2.find({"\"id\":4", "\"ok\":true"}) != "" && s2.find({"\"id\":5", "\"ok\":false"}) != "", "recovery.drop deletes it");
    b2.shutdown(); fs::remove_all(rd); }
  // C-2: a restart that fails says so definitely: engine up:false with the error, and a fatal err
  { struct FailOut : tpd::AudioOut { bool open(Callback, void*, double*, std::string* e) override { if (e) *e = "device busy"; return false; } bool start(std::string*) override { return false; } void close() override {} };
    int made = 0; tpd::LiveHost h3([&]() -> std::unique_ptr<tpd::AudioOut> { if (made++ == 0) return std::unique_ptr<tpd::AudioOut>(new ManualOut(48000)); return std::unique_ptr<tpd::AudioOut>(new FailOut()); });
    Sink s3; tpd::BridgeSession b3(h3, [&](const std::string& l) { s3.add(l); });
    b3.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"id\":1}"); b3.drain(); b3.post("{\"t\":\"engine.reset\"}"); b3.drain();
    CHECK(s3.find({"\"t\":\"engine\"", "\"up\":false", "\"error\":\"the live engine did not restart"}) != "" && s3.find({"\"t\":\"err\"", "\"where\":\"engine.reset\"", "\"fatal\":true"}) != "" && s3.count("\"up\":true") == 0 && !h3.active(), "a failed engine.reset: engine up:false + error, a fatal err, never up:true");
    b3.shutdown(); h3.shutdown(); }
  // N3: a hello on an engine that is playing (the page reloaded, or its web process died) stops the transport: the new page shows "stopped"
  { std::atomic<ManualOut*> m5{nullptr}; tpd::LiveHost h5([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); m5 = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
    Sink s5; tpd::BridgeSession b5(h5, [&](const std::string& l) { s5.add(l); });
    std::atomic<bool> run5{true}; std::thread dev5([&] { while (run5) { ManualOut* m = m5; if (m && h5.active()) m->tick(480); std::this_thread::sleep_for(std::chrono::milliseconds(5)); } });
    auto waitState = [&](const char* want) { for (int i = 0; i < 600; i++) { if (h5.statusJson().find(want) != std::string::npos) return true; std::this_thread::sleep_for(std::chrono::milliseconds(5)); } return false; };
    b5.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"id\":1}"); b5.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":1}"); b5.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + S + ",\"vars\":null,\"rev\":7,\"id\":3}");
    b5.post("{\"t\":\"play\",\"mode\":\"song\",\"row\":0}"); b5.drain();
    CHECK(waitState("\"state\":1,"), "the song plays: %s", h5.statusJson().c_str());
    b5.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"id\":2}"); b5.drain();
    CHECK(waitState("\"state\":0,"), "a second hello stops the transport: %s", h5.statusJson().c_str());
    run5 = false; dev5.join(); b5.shutdown(); h5.shutdown(); }
  // N4: the queue at capacity (kMaxQueueMsgs). The worker is held inside an emit (only on its own thread), so nothing is taken from the queue; every song.load before hello is an ask that gets an error reply, in order.
  { tpd::LiveHost h4([] { return std::unique_ptr<tpd::AudioOut>(new ManualOut(48000)); });
    std::mutex gm; std::condition_variable gcv; bool gate = false; std::atomic<bool> held{false}; std::thread::id wid; std::atomic<bool> wset{false};
    Sink s4;
    tpd::BridgeSession b4(h4, [&](const std::string& l) {
      if (!wset) { wid = std::this_thread::get_id(); wset = true; }   // the first emit comes from the worker (the err of the first message)
      s4.add(l);
      if (std::this_thread::get_id() == wid) { held = true; std::unique_lock<std::mutex> lk(gm); gcv.wait(lk, [&] { return gate; }); } });
    CHECK(b4.post("{\"t\":\"bpm\",\"v\":1}"), "the first message is queued");
    for (int i = 0; i < 2000 && !held; i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(held, "the worker is held inside its first emit");
    const int cap = (int)tpd::kMaxQueueMsgs; int accepted = 0, refused = 0;
    for (int i = 1; i <= cap + 5; i++) { if (b4.post("{\"t\":\"song.load\",\"S\":{},\"id\":" + std::to_string(i) + "}")) accepted++; else refused++; }
    CHECK(accepted == cap && refused == 5, "the queue holds exactly kMaxQueueMsgs: %d accepted, %d refused", accepted, refused);
    CHECK(s4.count("refused: the shell's message queue is full") >= 10, "each refusal is told at once: an err and an error reply (%d lines)", s4.count("refused: the shell's message queue is full"));   // 5 x (err + reply)
    { std::lock_guard<std::mutex> g(gm); gate = true; } gcv.notify_all(); b4.drain();
    // the refused ones (ids cap+1..cap+5) were answered at once, before the held worker went on; the accepted ones were answered in the order posted
    int last = 0; bool ordered = true, all = true;
    for (auto& l : s4.all()) { if (l.find("\"t\":\"reply\"") == std::string::npos || l.find("the live engine is down") == std::string::npos) continue; const size_t k = l.find("\"id\":"); const int id = atoi(l.c_str() + k + 5); if (id <= cap) { if (id != last + 1) ordered = false; last = id; } }
    all = last == cap;
    CHECK(ordered && all, "the accepted messages are all handled, in the order posted (last id %d)", last);
    for (int i = cap + 1; i <= cap + 5; i++) { const std::string idp = "\"id\":" + std::to_string(i) + ","; CHECK(s4.find({"\"t\":\"reply\"", idp.c_str(), "refused: the shell's message queue is full"}) != "", "refused id %d: an error reply", i); }
    CHECK(b4.post("{\"t\":\"bpm\",\"v\":2}"), "after the queue drained, posting works again");
    b4.drain(); b4.shutdown(); }
  run = false; dev.join();
  s.shutdown(); host.shutdown();
  DONE("test_desktop_session");
}
