// H6: window.thunderDesktop.* (desktop_api.h): the 31 channels, each answered; the file rules; the close and open-path hand-offs.
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include "check.h"
#include "desktop_api.h"
#include "rt/json.h"
#include "text_util.h"
namespace fs = std::filesystem;
using namespace tpd;

struct FakePlat : IPlatform {
  std::string openAnswer, saveAnswer, lastDir, lastName; int reloads = 0, closes = 0, shown = 0; bool playing = false, closedQuit = false, nat = true;
  std::string pickOpenFile(const std::string&) override { return openAnswer; }
  std::string pickSaveFile(const std::string& dir, const std::string& name, const std::string&, const std::string&) override { lastDir = dir; lastName = name; return saveAnswer; }
  void showInFolder(const std::string&) override { shown++; }
  void reloadPage() override { reloads++; }
  void setPlaying(bool on) override { playing = on; }
  bool naturalScroll() override { return nat; }
  void closeWindow(bool q) override { closes++; closedQuit = q; }
  std::string knownDir(const std::string& w) override { return "/home/" + w; }
};
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

int main() {
  // the table: 31 unique channels of the right kinds
  { std::set<std::string> names; int h = 0, s = 0, ss = 0, p = 0;
    for (int i = 0; i < kChannelCount; i++) { names.insert(kChannels[i].name); switch (kChannels[i].kind) { case Channel::Handle: h++; break; case Channel::Send: s++; break; case Channel::SendSync: ss++; break; case Channel::Push: p++; break; } }
    CHECK(names.size() == 31 && h == 19 && s == 5 && ss == 1 && p == 6, "31 channels: 19 handle, 5 send, 1 sendSync, 6 push (got %zu / %d %d %d %d)", names.size(), h, s, ss, p); }
  FakePlat plat; std::vector<std::string> out; int64_t now = 1000;
  DesktopApi::Config cfg; cfg.version = "9.9.9"; cfg.nowMs = [&] { return now; };
  DesktopApi api(&plat, [&](const std::string& j) { out.push_back(j); }, cfg);
  auto lastReply = [&](thunder::JsonDoc& d) { CHECK(!out.empty(), "a reply was sent"); if (out.empty()) return thunder::Json(); d.parse(out.back()); return d.root(); };

  // every Handle channel answers a dreply with the id it was given (the gate: "every channel answers")
  for (int i = 0; i < kChannelCount; i++) {
    if (kChannels[i].kind != Channel::Handle) continue;
    out.clear();
    const std::string msg = std::string("{\"ch\":\"") + kChannels[i].name + "\",\"id\":" + std::to_string(100 + i) + ",\"a\":[]}";
    CHECK(api.handle(msg), "%s is known", kChannels[i].name);
    thunder::JsonDoc d; thunder::Json r = lastReply(d);
    CHECK(out.size() == 1 && r.str("t") == "dreply" && (int)r.num("id") == 100 + i && !r.get("v").missing(), "%s answers with a dreply (%s)", kChannels[i].name, out.empty() ? "nothing" : out.back().c_str());
  }
  // every Send channel is accepted and sends nothing back
  for (int i = 0; i < kChannelCount; i++) { if (kChannels[i].kind != Channel::Send) continue; out.clear(); CHECK(api.handle(std::string("{\"ch\":\"") + kChannels[i].name + "\",\"a\":[false]}") && out.size() <= 1, "%s accepted", kChannels[i].name); }
  // not channels: Push and SendSync names, and unknown ones, are refused with an err reply
  { out.clear(); CHECK(!api.handle("{\"ch\":\"thunder:nope\",\"id\":1,\"a\":[]}") && out.size() == 1 && out[0].find("\"err\"") != std::string::npos, "unknown channel answers an error"); }
  CHECK(!api.handle("not json"), "not JSON");

  // the stubs say so plainly
  { out.clear(); api.handle("{\"ch\":\"thunder:io-start\",\"id\":1,\"a\":[]}"); CHECK(out[0].find("\"ok\":false") != std::string::npos && out[0].find("H7") != std::string::npos, "io-start: not yet (H7)");
    out.clear(); api.handle("{\"ch\":\"thunder:upd-state\",\"id\":2,\"a\":[]}"); CHECK(out[0].find("9.9.9") != std::string::npos && out[0].find("\"notifyOnly\":true") != std::string::npos, "upd-state carries the version");
    out.clear(); api.handle("{\"ch\":\"thunder:natural-scroll\",\"id\":3,\"a\":[]}"); CHECK(out[0].find("true") != std::string::npos, "natural-scroll asks the platform");
    CHECK(api.initJson().find("\"available\":false") != std::string::npos && api.initJson().find("Link") != std::string::npos, "initJson: link not available, with a reason"); }

  // N4: only a sweep run (--sweep-dir / --cdp-port) tells the bridge to set thunderDesktop.sweep; a default api never does
  { CHECK(api.initJson().find("sweep") == std::string::npos, "N4: the default initJson has no sweep flag");
    DesktopApi::Config sc; sc.version = "9.9.9"; sc.sweep = true; DesktopApi sw(&plat, [](const std::string&) {}, sc);
    CHECK(sw.initJson().find("\"sweep\":true") != std::string::npos, "N4: the sweep config says so in initJson"); }

  // files
  const fs::path dir = fs::temp_directory_path() / "tpd_desktop_api_test"; fs::remove_all(dir); fs::create_directories(dir);
  const std::string song = (dir / "a b.thunder").u8string();
  api.allowPath(song);   // (as if picked in a dialog; the S-1 tests below check what is refused)
  api.allowPath((dir / "nodir2/x.thunder").u8string());
  { out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":5,\"a\":[" + jsonQuote(song) + ",\"{\\\"x\\\":1}\"]}"); thunder::JsonDoc d; auto r = lastReply(d);
    CHECK(r.get("v").boolean("ok") && slurp(dir / "a b.thunder") == "{\"x\":1}" && !fs::exists(song + ".saving"), "file-save writes the file and leaves no .saving");
    out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":6,\"a\":[" + jsonQuote(song) + "]}"); thunder::JsonDoc d2; auto r2 = lastReply(d2);
    CHECK(r2.get("v").str("text") == "{\"x\":1}" && r2.get("v").str("name") == "a b.thunder", "file-read returns path, name, text");
    out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":7,\"a\":[" + jsonQuote((dir / "x.txt").u8string()) + "]}"); thunder::JsonDoc d3; auto r3 = lastReply(d3);
    CHECK(!r3.get("v").str("error").empty(), "file-read refuses other extensions");
    out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":8,\"a\":[" + jsonQuote((dir / "gone.thunder").u8string()) + "]}"); thunder::JsonDoc d4; auto r4 = lastReply(d4);
    CHECK(!r4.get("v").str("error").empty(), "file-read of a missing file: an error text"); }
  { fs::create_directories(dir / "nodir"); out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":9,\"a\":[" + jsonQuote((dir / "nodir2/x.thunder").u8string()) + ",\"{}\"]}"); thunder::JsonDoc d; CHECK(!lastReply(d).get("v").str("error").empty(), "file-save into a missing folder: error"); }
  { plat.openAnswer = song; out.clear(); api.handle("{\"ch\":\"thunder:file-open\",\"id\":10,\"a\":[]}"); thunder::JsonDoc d; CHECK(lastReply(d).get("v").str("text") == "{\"x\":1}", "file-open reads the picked file");
    plat.openAnswer = ""; out.clear(); api.handle("{\"ch\":\"thunder:file-open\",\"id\":11,\"a\":[]}"); thunder::JsonDoc d2; CHECK(lastReply(d2).get("v").isNull(), "file-open cancelled: null"); }
  { plat.saveAnswer = (dir / "new").u8string(); out.clear(); api.handle("{\"ch\":\"thunder:file-saveas\",\"id\":12,\"a\":[\"My/Song\",\"{}\"," + jsonQuote(song) + "]}"); thunder::JsonDoc d; auto r = lastReply(d);
    CHECK(r.get("v").boolean("ok") && fs::exists(dir / "new.thunder") && plat.lastName == "My_Song" && plat.lastDir == dir.u8string(), "file-saveas: name cleaned, dialog starts near the open file, .thunder added");
    plat.saveAnswer = ""; out.clear(); api.handle("{\"ch\":\"thunder:file-saveas\",\"id\":13,\"a\":[\"\",\"{}\",\"\"]}"); thunder::JsonDoc d2; CHECK(lastReply(d2).get("v").isNull() && plat.lastDir == "/home/documents" && plat.lastName == "Song.thunder", "file-saveas cancelled: null; default folder Documents"); }
  { plat.saveAnswer = (dir / "r").u8string(); out.clear(); api.handle("{\"ch\":\"thunder:out-pick\",\"id\":14,\"a\":[\"Mix.wav\",\"\"]}"); thunder::JsonDoc d; CHECK(lastReply(d).get("v").asStr() == (dir / "r.wav").u8string() && plat.lastDir == "/home/music", "out-pick adds the extension; starts in Music");
    out.clear(); api.handle("{\"ch\":\"thunder:out-pick\",\"id\":15,\"a\":[\"Mix2.wav\",\"\"]}"); CHECK(plat.lastDir == dir.u8string(), "out-pick remembers the last folder");
    out.clear(); api.handle("{\"ch\":\"thunder:out-pick\",\"id\":16,\"a\":[\"x.exe\",\"\"]}"); thunder::JsonDoc d2; CHECK(lastReply(d2).get("v").isNull(), "out-pick refuses an .exe"); }
  { const std::string p = (dir / "r.wav").u8string(); const std::string b = base64Encode((const uint8_t*)"RIFFxxxx", 8);
    out.clear(); api.handle("{\"ch\":\"thunder:out-write\",\"id\":17,\"a\":[" + jsonQuote(p) + ",{\"b64\":\"" + b + "\"}]}"); thunder::JsonDoc d; CHECK(lastReply(d).get("v").boolean("ok") && slurp(dir / "r.wav") == "RIFFxxxx", "out-write writes the bytes");
    out.clear(); api.handle("{\"ch\":\"thunder:out-write\",\"id\":18,\"a\":[" + jsonQuote((dir / "r.exe").u8string()) + ",{\"b64\":\"" + b + "\"}]}"); thunder::JsonDoc d2; CHECK(!lastReply(d2).get("v").str("error").empty() && !fs::exists(dir / "r.exe"), "out-write refuses other extensions");
    out.clear(); api.handle("{\"ch\":\"thunder:out-show\",\"id\":19,\"a\":[" + jsonQuote(p) + "]}"); CHECK(plat.shown == 1, "out-show asks the platform"); api.handle("{\"ch\":\"thunder:out-show\",\"id\":20,\"a\":[\"/nonexistent\"]}"); CHECK(plat.shown == 1, "out-show of a missing file does nothing"); }
  CHECK(DesktopApi::isProj("A.THUNDER") && DesktopApi::isProj("x.json") && !DesktopApi::isProj("x.txt") && !DesktopApi::isProj("thunder"), "isProj");

  // send channels reach the platform
  plat.reloads = 0; api.handle("{\"ch\":\"thunder:reload\",\"a\":[]}"); api.handle("{\"ch\":\"thunder:playing\",\"a\":[true]}"); CHECK(plat.reloads == 1 && plat.playing, "reload, playing");
  api.handle("{\"ch\":\"thunder:playing\",\"a\":[false]}"); CHECK(!plat.playing, "playing off");

  // open-path: held until the page is ready
  api.onLoadStart(); out.clear(); api.openPath("/x/y.thunder"); CHECK(out.empty(), "open-path waits for page-ready");
  api.handle("{\"ch\":\"thunder:page-ready\",\"a\":[]}"); CHECK(out.size() == 1 && out[0].find("thunder:open-path") != std::string::npos && out[0].find("/x/y.thunder") != std::string::npos, "page-ready flushes the pending path");
  out.clear(); api.openPath("/z.thunder"); CHECK(out.size() == 1, "once ready it goes at once");
  // N4: a second open request while one is pending (before page-ready): one slot, the newest wins, delivered once; a reload (load start) makes the page not ready again, and the slot starts empty
  api.onLoadStart(); out.clear(); api.openPath("/first.thunder"); api.openPath("/second.thunder"); CHECK(out.empty(), "two open requests before page-ready: nothing is pushed");
  api.handle("{\"ch\":\"thunder:page-ready\",\"a\":[]}"); CHECK(out.size() == 1 && out[0].find("thunder:open-path") != std::string::npos && out[0].find("/second.thunder") != std::string::npos && out[0].find("/first.thunder") == std::string::npos, "the newest request wins, once (%zu pushes)", out.size());
  out.clear(); api.handle("{\"ch\":\"thunder:page-ready\",\"a\":[]}"); { int n = 0; for (auto& o : out) if (o.find("thunder:open-path") != std::string::npos) n++; CHECK(n == 0, "a second page-ready does not deliver the path again"); }

  // the close hand-off
  { FakePlat p2; int64_t t = 0; std::vector<std::string> o2; DesktopApi::Config c2; c2.nowMs = [&] { return t; };
    DesktopApi a2(&p2, [&](const std::string& j) { o2.push_back(j); }, c2);
    CHECK(a2.requestClose(false), "a page that is not ready does not stop the window closing");
    a2.handle("{\"ch\":\"thunder:page-ready\",\"a\":[]}");
    CHECK(!a2.requestClose(false) && o2.size() == 1 && o2[0].find("thunder:close-ask") != std::string::npos, "close: the page is asked, the window stays");
    t = 2900; a2.tick(); CHECK(p2.closes == 0, "before 3 s nothing happens");
    a2.handle("{\"ch\":\"thunder:close-ack\",\"a\":[]}"); t = 9000; a2.tick(); CHECK(p2.closes == 0, "an ack cancels the 3 s timer");
    a2.handle("{\"ch\":\"thunder:close-reply\",\"a\":[false]}"); CHECK(p2.closes == 0, "close-reply false: stay");
    CHECK(!a2.requestClose(true), "asked again (quitting)"); a2.handle("{\"ch\":\"thunder:close-reply\",\"a\":[true]}"); CHECK(p2.closes == 1 && p2.closedQuit, "close-reply true: the platform closes (and quits)");
    CHECK(a2.requestClose(false), "the close that follows is allowed");
    a2.onLoadStart(); CHECK(a2.requestClose(false), "a reloading page is not asked");
    a2.handle("{\"ch\":\"thunder:page-ready\",\"a\":[]}"); t = 10000; a2.requestClose(false); t = 13001; a2.tick(); CHECK(p2.closes == 2, "a page that does not answer in 3 s does not stop the window closing"); }
  // S-1: only paths the person picked (or the app handed over) are read or written
  { const std::string other = (dir / "other.thunder").u8string(), json = (dir / "settings.json").u8string(), wav = (dir / "sneaky.wav").u8string();
    { std::ofstream(dir / "other.thunder") << "{\"secret\":1}"; }
    out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":30,\"a\":[" + jsonQuote(other) + "]}"); thunder::JsonDoc d; auto r = lastReply(d);
    CHECK(r.get("v").str("error").find("not allowed") != std::string::npos && r.get("v").str("text").empty(), "file-read of a path nobody picked is refused");
    out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":31,\"a\":[" + jsonQuote(json) + ",\"{}\"]}"); thunder::JsonDoc d2; CHECK(lastReply(d2).get("v").str("error").find("not allowed") != std::string::npos && !fs::exists(json), "file-save to a path nobody picked is refused, nothing written");
    out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":32,\"a\":[" + jsonQuote(other) + ",\"{}\"]}"); thunder::JsonDoc d3; CHECK(lastReply(d3).get("v").str("error").find("not allowed") != std::string::npos && slurp(dir / "other.thunder") == "{\"secret\":1}", "file-save cannot overwrite a file nobody picked");
    out.clear(); api.handle("{\"ch\":\"thunder:out-write\",\"id\":33,\"a\":[" + jsonQuote(wav) + ",{\"b64\":\"UklGRg==\"}]}"); thunder::JsonDoc d4; CHECK(lastReply(d4).get("v").str("error").find("not allowed") != std::string::npos && !fs::exists(wav), "out-write to a path out-pick never returned is refused");
    out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":34,\"a\":[" + jsonQuote((dir / "x/../other.thunder").u8string()) + "]}"); thunder::JsonDoc d5; CHECK(lastReply(d5).get("v").str("text").empty(), "a picked path is compared normalised: a different spelling of an unpicked file is still refused");
    api.openPath(other); out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":35,\"a\":[" + jsonQuote(other) + "]}"); thunder::JsonDoc d6; CHECK(lastReply(d6).get("v").str("text") == "{\"secret\":1}", "a path handed over with openPath is allowed");
    plat.openAnswer = json; { std::ofstream(dir / "settings.json") << "{}"; } out.clear(); api.handle("{\"ch\":\"thunder:file-open\",\"id\":36,\"a\":[]}"); out.clear();
    api.handle("{\"ch\":\"thunder:file-save\",\"id\":37,\"a\":[" + jsonQuote(json) + ",\"{\\\"y\\\":2}\"]}"); thunder::JsonDoc d7; CHECK(lastReply(d7).get("v").boolean("ok"), "a file picked in the Open dialog may be saved to"); }
  // a folder allowed by the app itself (allowDirs); the list kept between runs (allowFile)
  { FakePlat p3; std::vector<std::string> o3; DesktopApi::Config c3; c3.allowDirs = {(dir / "songs").u8string()}; c3.allowFile = (dir / "state" / "allowed.txt").u8string();
    fs::create_directories(dir / "songs"); { std::ofstream(dir / "songs" / "s.thunder") << "{}"; }
    { DesktopApi a3(&p3, [&](const std::string& j) { o3.push_back(j); }, c3);
      a3.handle("{\"ch\":\"thunder:file-read\",\"id\":1,\"a\":[" + jsonQuote((dir / "songs" / "s.thunder").u8string()) + "]}"); CHECK(o3.back().find("\"text\"") != std::string::npos, "a file in an allowed folder is read");
      CHECK(!a3.pathAllowed((dir / "songs-evil" / "s.thunder").u8string()), "a folder that only starts with the allowed name is not allowed");
      a3.allowPath((dir / "other.thunder").u8string()); a3.waitIdle(); }
    { DesktopApi a4(&p3, [&](const std::string&) {}, c3); CHECK(a4.pathAllowed((dir / "other.thunder").u8string()), "a path picked in an earlier run is still allowed (Open recent)"); } }
  // T-1: with asyncIo the work runs on a worker and the reply is emitted from there; R-1: the caps
  { FakePlat p5; std::mutex m; std::vector<std::string> o5; DesktopApi::Config c5; c5.asyncIo = true; int saves = 0; c5.onSaved = [&] { saves++; };
    DesktopApi a5(&p5, [&](const std::string& j) { std::lock_guard<std::mutex> g(m); o5.push_back(j); }, c5);
    const std::string f = (dir / "async.thunder").u8string(); a5.allowPath(f);
    a5.handle("{\"ch\":\"thunder:file-save\",\"id\":1,\"a\":[" + jsonQuote(f) + ",\"{}\"]}"); a5.handle("{\"ch\":\"thunder:file-read\",\"id\":2,\"a\":[" + jsonQuote(f) + "]}"); a5.waitIdle();
    std::lock_guard<std::mutex> g(m); CHECK(o5.size() == 2 && o5[0].find("\"id\":1") != std::string::npos && o5[1].find("\"id\":2") != std::string::npos && o5[1].find("\"text\":\"{}\"") != std::string::npos && saves == 1, "async: saved then read, in order, replies from the worker, onSaved called"); }
  CHECK(DesktopApi::writeProj((dir / "big.thunder").u8string(), std::string(kMaxProjBytes + 1, 'x')).find("too large") != std::string::npos && !fs::exists(dir / "big.thunder"), "R-1: a project over the cap is refused");
  CHECK(DesktopApi::readProj((dir / "no\xff.thunder").u8string()).find("error") != std::string::npos, "R-2: a path that is not UTF-8 is an error reply, not an exception");

  // overnight 1 Dec: the page's JSON / text exports (kit, presets, chains, the playback report, a Share that falls back to a save) go through out-pick / out-write too; they used to answer "cancelled" with no dialog
  { const char* names[] = {"Kit.json", "Song presets.json", "thunder-playback-report.txt", "Song.thunder"};
    for (const char* nm : names) {
      const std::string ext = std::string(nm).substr(std::string(nm).find_last_of('.') + 1);
      plat.saveAnswer = (dir / ("exp-" + ext)).u8string(); out.clear();
      api.handle(std::string("{\"ch\":\"thunder:out-pick\",\"id\":40,\"a\":[") + jsonQuote(nm) + ",\"\"]}"); thunder::JsonDoc d; thunder::Json v = lastReply(d).get("v");
      const std::string want = (dir / ("exp-" + ext + "." + ext)).u8string();
      CHECK(v.isStr() && std::string(v.asStr()) == want && plat.lastName == nm, "out-pick %s: the Save dialog opens and its path comes back (%s)", nm, out.empty() ? "" : out.back().c_str());
      out.clear(); api.handle("{\"ch\":\"thunder:out-write\",\"id\":41,\"a\":[" + jsonQuote(want) + ",{\"b64\":\"" + base64Encode((const uint8_t*)"{\"a\":1}", 7) + "\"}]}"); thunder::JsonDoc d2;
      CHECK(lastReply(d2).get("v").boolean("ok") && slurp(want) == "{\"a\":1}", "out-write %s writes the file", nm);
    }
    plat.saveAnswer = (dir / "x").u8string(); out.clear(); api.handle("{\"ch\":\"thunder:out-pick\",\"id\":42,\"a\":[\"x.html\",\"\"]}"); thunder::JsonDoc d3; CHECK(lastReply(d3).get("v").isNull(), "out-pick still refuses other extensions (.html)"); }

  // SAME FILES ON EVERY BUILD: the text the page gets is what the web app's File.text() gives (WHATWG UTF-8 decode)
  { const std::string R = "\xEF\xBF\xBD";
    struct Case { std::string in, want; const char* what; };
    const Case cs[] = {
      {"{\"a\":1}", "{\"a\":1}", "plain ASCII unchanged"},
      {"\xEF\xBB\xBF{\"a\":1}", "{\"a\":1}", "a leading BOM is dropped"},
      {"{\"n\":\"caf\xC3\xA9 \xF0\x9F\xA5\x81 \xE2\x80\xA8\"}", "{\"n\":\"caf\xC3\xA9 \xF0\x9F\xA5\x81 \xE2\x80\xA8\"}", "valid UTF-8 (2, 3, 4 bytes, U+2028) unchanged"},
      {"a\x80" "b", "a" + R + "b", "a lone continuation byte"},
      {"a\xC3", "a" + R, "a sequence cut by the end"},
      {"\xE0\x80" "x", R + R + "x", "an overlong E0 80 (two errors)"},
      {"\xED\xA0\x80", R + R + R, "an encoded surrogate (three errors)"},
      {"\xF0\x9F\x98" "x", R + "x", "a 4-byte sequence missing its last byte (one error)"},
      {"\xFF\xFE", R + R, "FF FE"},
      {"\xEF\xBB\xBF\xEF\xBB\xBF", "\xEF\xBB\xBF", "only the first BOM is dropped"}};
    for (auto& c : cs) CHECK(textAsWebReads(c.in) == c.want, "textAsWebReads: %s", c.what);
    CHECK(utf8AsWebWrites("x\xED\xA0\x80y\xED\xBF\xBF") == "x" + R + "y" + R && utf8AsWebWrites("\xED\x9F\xBF") == "\xED\x9F\xBF", "utf8AsWebWrites: lone surrogates become U+FFFD, U+D7FF stays");
    // through the channels: a BOM file opens as the page would read it; a lone surrogate from the page is saved as U+FFFD
    const std::string bom = (dir / "bom.thunder").u8string(); { std::ofstream f(fs::u8path(bom), std::ios::binary); f << "\xEF\xBB\xBF{\"song\":{}}"; } api.allowPath(bom);
    out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":43,\"a\":[" + jsonQuote(bom) + "]}"); thunder::JsonDoc d; CHECK(lastReply(d).get("v").str("text") == "{\"song\":{}}", "file-read of a file with a BOM: the page gets the JSON without it");
    out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":44,\"a\":[" + jsonQuote(bom) + ",\"{\\\"n\\\":\\\"a\\ud800b\\ud83e\\udd41\\\"}\"]}"); thunder::JsonDoc d2;
    CHECK(lastReply(d2).get("v").boolean("ok") && slurp(fs::u8path(bom)) == "{\"n\":\"a" + R + "b\xF0\x9F\xA5\x81\"}", "file-save: a lone \\ud800 is written as U+FFFD, a surrogate pair as its 4-byte character (got %s)", slurp(fs::u8path(bom)).c_str()); }

  // THE SONG-FILE ROUND TRIP over the corpus (the owner's gate, PICKUP 30 Nov): every bundled song in sounds/ (ELECTRO, BETA-TESTING-ELECTRO, any added later) and a few hard texts go page -> Save as -> disk -> Open -> page
  // through the channels exactly as the page sends them (the text as a JSON string) and must come back byte for byte; then a plain Save over the same file, and again.
  { std::vector<std::pair<std::string, std::string>> corpus;   // (name, text)
    for (auto& e : fs::directory_iterator(fs::u8path(std::string(TPD_REPO) + "/sounds"))) if (e.path().extension() == ".thunder") corpus.push_back({e.path().filename().u8string(), slurp(e.path())});
    std::string ctl; for (int c = 1; c < 0x20; c++) ctl += (char)c;
    corpus.push_back({"hard-text.thunder", "{\"app\":\"thunder-project\",\"v\":1,\"build\":714,\"song\":{\"app\":\"thunder-song\",\"v\":6,\"name\":\"\xC3\x9C" "ber \xE6\x9D\xB1\xE4\xBA\xAC \xF0\x9F\xA5\x81 \\\\ \\\" \\u0000 \\ud83e\\udd41\",\"notes\":\"line1\\r\\nline2\\ttab \xE2\x80\xA8 \xE2\x80\xA9\",\"x\":[1e-7,-0,123456789012345680000]}}\r\n"});
    corpus.push_back({"control-bytes.thunder", "{\"raw\":\"" + ctl + "\"}"});
    int n = 0, songs = 0;
    for (auto& c : corpus) {
      if (c.first.find("ELECTRO") != std::string::npos) songs++;
      const std::string p = (dir / ("rt-" + c.first)).u8string();
      plat.saveAnswer = p; out.clear();
      api.handle("{\"ch\":\"thunder:file-saveas\",\"id\":50,\"a\":[" + jsonQuote(c.first) + "," + jsonQuote(c.second) + ",\"\"]}");
      thunder::JsonDoc d; bool ok = lastReply(d).get("v").boolean("ok") && slurp(fs::u8path(p)) == c.second;
      out.clear(); api.handle("{\"ch\":\"thunder:file-read\",\"id\":51,\"a\":[" + jsonQuote(p) + "]}"); thunder::JsonDoc d2; thunder::Json v2 = lastReply(d2).get("v");
      ok = ok && v2.str("text") == c.second && v2.str("name") == "rt-" + c.first;
      out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":52,\"a\":[" + jsonQuote(p) + "," + jsonQuote(std::string(v2.str("text"))) + "]}"); thunder::JsonDoc d3;
      ok = ok && lastReply(d3).get("v").boolean("ok") && slurp(fs::u8path(p)) == c.second;
      CHECK(ok, "round trip of %s (%zu bytes): Save as, Open, Save gave the same bytes", c.first.c_str(), c.second.size());
      n += ok;
    }
    CHECK(songs >= 2, "the corpus holds ELECTRO and BETA-TESTING-ELECTRO (%d songs found in sounds/)", songs);
    std::printf("song-file round trip: %d of %zu files byte-identical\n", n, corpus.size()); }

  // overnight 1 Dec: dropped project files. Only existing .thunder / .json paths are allowed and pushed (thunder:dropped), so pathOf in the page can make Save write back to them
  { const fs::path dp = dir / "dropped song.thunder"; { std::ofstream f(dp, std::ios::binary); f << "{}"; } const fs::path wav = dir / "x.wav"; { std::ofstream f(wav, std::ios::binary); f << "RIFF"; }
    CHECK(!api.pathAllowed(dp.u8string()), "a dropped file is not allowed before the drop");
    out.clear(); const int n = api.droppedPaths({dp.u8string(), wav.u8string(), (dir / "gone.thunder").u8string(), ""});
    CHECK(n == 1 && out.size() == 1 && out[0].find("\"ch\":\"thunder:dropped\"") != std::string::npos && out[0].find("dropped song.thunder") != std::string::npos && out[0].find("x.wav") == std::string::npos,
          "droppedPaths: only the existing project file is sent (%d, %s)", n, out.empty() ? "" : out[0].c_str());
    CHECK(api.pathAllowed(dp.u8string()) && !api.pathAllowed(wav.u8string()), "the dropped project may now be saved; the wav may not");
    out.clear(); api.handle("{\"ch\":\"thunder:file-save\",\"id\":60,\"a\":[" + jsonQuote(dp.u8string()) + ",\"{\\\"saved\\\":1}\"]}"); thunder::JsonDoc d; CHECK(lastReply(d).get("v").boolean("ok") && slurp(dp) == "{\"saved\":1}", "Save writes back to the dropped file");
    out.clear(); CHECK(api.droppedPaths({wav.u8string()}) == 0 && out.empty(), "nothing openable: no push"); }
  fs::remove_all(dir);
  DONE("test_desktop_api");
}
