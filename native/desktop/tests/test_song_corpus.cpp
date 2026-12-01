// THE SONG-FILE GATE, native-engine half (the owner, 30 Nov: "It's very important that all versions of Thunder Plus can open the same song files"; PICKUP.md, the plan's item 2).
// Every song in the corpus goes through the desktop live host the way the page sends it (song.load with the file's `song`, kit.load with its `kit`) and must:
//   1. load (song publish rc 0, the kit's pads rendered, none skipped),
//   2. FIT: tpa::songFit says ok with no reason, so the shell plays it on the native engine and does NOT fall back to the page's engine (warnings, such as the rendered-twin note, are printed, not failed),
//   3. play: 4 s of audio, finite and not silent.
// The corpus: every *.thunder in sounds/ (ELECTRO, BETA-TESTING-ELECTRO and any song bundled later) and in native/tests/corpus/ (a folder for the owner's own songs, if he adds some; absent today).
// A song that fails here is a finding for the engine (a reason songFit gives, or a load error), not a test to relax: the message names the reasons.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>
#include "check.h"
#include "live_host.h"
#include "pad_filler.h"
#include "songfit.h"
#include "test_audio.h"
namespace fs = std::filesystem;
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

int main() {
  std::vector<fs::path> corpus;
  for (const char* d : {"/sounds", "/native/tests/corpus"}) {
    std::error_code ec; const fs::path dir = fs::u8path(std::string(TPD_REPO) + d);
    if (!fs::is_directory(dir, ec)) continue;
    for (auto& e : fs::directory_iterator(dir, ec)) if (e.path().extension() == ".thunder") corpus.push_back(e.path());
  }
  std::sort(corpus.begin(), corpus.end());
  int electros = 0; for (auto& p : corpus) if (p.filename().u8string().find("ELECTRO") != std::string::npos) electros++;
  CHECK(electros >= 2, "the corpus holds ELECTRO and BETA-TESTING-ELECTRO (%d found)", electros);

  int fits = 0, n = 0;
  for (auto& path : corpus) {
    const std::string name = path.filename().u8string(), file = slurp(path);
    n++;
    ManualOut* mo = nullptr;
    tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
    std::string err; CHECK(host.start(true, &err) == 48000, "%s: the engine starts (%s)", name.c_str(), err.c_str());
    const std::string_view S = tpa::extractMember(file, "song"), K = tpa::extractMember(file, "kit");
    if (S.empty() || K.empty()) { CHECK(false, "%s: the file has a song and a kit (song %zu bytes, kit %zu bytes)", name.c_str(), S.size(), K.size()); continue; }
    auto r = host.songLoad("{\"t\":\"song.load\",\"title\":\"corpus\",\"S\":" + std::string(S) + ",\"vars\":null,\"rev\":1,\"id\":1}");
    CHECK(r.ok, "%s: song.load rc %d %s", name.c_str(), r.rc, r.err.c_str());
    auto k = host.kitLoad("{\"t\":\"kit.load\",\"kit\":" + std::string(K) + ",\"rev\":1}");
    tpa::FitResult fr; std::string fj;
    const bool got = host.fit(1, 0, &fr, &fj);
    std::string reasons; for (auto& x : fr.reasons) reasons += "[" + x.code + "] " + x.text + "; ";
    std::string warns; for (auto& w : fr.warns) warns += w + "; ";
    // KNOWN GAP, Windows (overnight 1 Dec): the optional LXR drum module is GNU C and is not built on MSVC (native/CMakeLists.txt), so a song with lxdrum / lxsnare / lxcym / lxhat pads (ELECTRO has two) falls back
    // to the page's engine there. On a build without the module, `no-lxr` reasons and the matching skipped pads are printed as the known gap, not failed; every other reason still fails. The fix (build the module
    // with clang-cl as the effects are, W-TFX) is a separate task: when it lands this branch is never taken on Windows.
    int noLxr = 0, other = 0; for (auto& x : fr.reasons) { if (x.code == "no-lxr") noLxr++; else other++; }
#ifdef THUNDER_HAVE_LXR
    const bool lxrGapOk = false;
#else
    const bool lxrGapOk = noLxr > 0 && other == 0 && k.skipped == noLxr;
    if (lxrGapOk) std::printf("KNOWN GAP %s: this build has no LXR drum module, so the whole song falls back to the page engine (%d pads use the module: %s)\n", name.c_str(), noLxr, reasons.c_str());
#endif
    // A library-test build with no effects library (the Core (Windows x64, MSVC) job: cl.exe builds neither the effects nor pump; the shipped Windows shell links the clang-cl ones) cannot play these songs
    // natively by design: the fit gate is for builds that have the effects (every shell, the Linux / Mac core jobs). Such a build still loads and plays the corpus.
    const bool libOnly = (host.liveCaps() & THUNDER_LIVE_CAP_EFFECTS) == 0;
    if (libOnly) std::printf("NOT GATED %s: this build has no effects library (a library-test build, not a shell): reasons %s\n", name.c_str(), reasons.c_str());
    CHECK(k.ok && k.pads > 0 && (k.skipped == 0 || lxrGapOk || libOnly), "%s: kit.load rc %d, %d pads rendered, %d skipped", name.c_str(), k.rc, k.pads, k.skipped);
    const bool ok = got && !fr.pending && (fr.ok && fr.reasons.empty());
    CHECK(ok || libOnly || (got && !fr.pending && lxrGapOk), "%s: songFit says the native engine plays it (no fallback): ok %d, pending %d, reasons: %s", name.c_str(), (int)fr.ok, (int)fr.pending, reasons.empty() ? "none" : reasons.c_str());
    fits += ok;
    double peak = 0; bool finite = true;
    if (r.ok && k.ok && host.play(0, 0, 0, -1, -1, 0, 0, 0, -1, 0, 0, 1, 0, 0) == 0) {
      for (int i = 0; i < 400; i++) {   // 400 x 480 frames = 4 s at 48 kHz, a little faster than real time
        auto b = mo->tick(480);
        for (float f : b) { if (!std::isfinite(f)) finite = false; peak = std::fmax(peak, std::fabs(f)); }
        if (i % 20 == 19) { std::this_thread::sleep_for(std::chrono::milliseconds(15)); host.drainEvents(); }
      }
      host.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); });
    } else CHECK(false, "%s: play", name.c_str());
    CHECK(finite && peak > 0.001, "%s: 4 s of audio, finite and not silent (peak %.4f)", name.c_str(), peak);
    std::printf("corpus %-32s %8zu bytes  fit %s  pads %d  peak %.3f%s%s\n", name.c_str(), file.size(), ok ? "ok  " : libOnly ? "n/a " : lxrGapOk ? "GAP " : "FAIL", k.pads, peak, warns.empty() ? "" : "  warn: ", warns.c_str());
    host.shutdown();
  }
  std::printf("song corpus: %d of %d songs play on the native engine with no fallback\n", fits, n);
  DONE("test_song_corpus");
}
