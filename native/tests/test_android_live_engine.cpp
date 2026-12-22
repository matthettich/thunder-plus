// N2 H1a: the Android shell's side of the live host with no Android in it (native/android/app/src/main/cpp/live_engine.{h,cpp}, pad_filler.{h,cpp}).
//   1. extractMember: the raw text of a top-level member, string-aware (braces and escaped quotes inside strings, the last of equal keys, absent, malformed).
//   2. renderPads on the bundled sounds/ELECTRO.thunder: the core's own renderers fill the pads without the page; the dry pads (spring, crush) are counted.
//   3. LiveEngine: create, threads, song_publish + pad_take + pads_publish + play through the control thread (E_BUSY retried while no callback runs), a fake audio callback calling render()
//      in blocks of 480 frames, the poller sees PLAYING, the audio is finite and not silent, nothing dropped, stop, destroy.
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "live_engine.h"
#include "live_events.h"
#include "pad_filler.h"
#include "songfit.h"
#include "fx/pumpfx.h"
#include "rt/json.h"
#ifdef THUNDER_HAVE_LXR
#include "thunder/lxr_module.h"
#endif

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string readFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }

static int64_t nowNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int main() {
  using namespace tpa;
  // 1. extractMember
  {
    const std::string j = R"( {"a": 1, "song": {"x": "}{\"", "y": [1, {"z": "]"}]}, "kit": [1,2], "n": -1.5e3, "song2": 3, "s": "a\\" , "song": {"last": true} } )";
    CHECK(extractMember(j, "kit") == "[1,2]", "kit: '%.*s'", (int)extractMember(j, "kit").size(), extractMember(j, "kit").data());
    CHECK(extractMember(j, "n") == "-1.5e3", "n");
    CHECK(extractMember(j, "song") == R"({"last": true})", "the last of equal keys");
    CHECK(extractMember(j, "song2") == "3", "song2");
    CHECK(extractMember(j, "s") == R"("a\\")", "s: '%.*s'", (int)extractMember(j, "s").size(), extractMember(j, "s").data());
    CHECK(extractMember(j, "nope").empty(), "absent");
    CHECK(extractMember("[1,2]", "a").empty(), "not an object");
    CHECK(extractMember(R"({"a": {"b": )", "a").empty(), "malformed");
    CHECK(extractMember("", "a").empty(), "empty");
  }
  // padFxApplies against the PAGE (verify-n2 F14): the table is kept by hand, so read index.html and the pump engine file and fail on drift
  {
    const std::string page = readFile(std::string(THUNDER_ROOT) + "/index.html"), pump = readFile(std::string(THUNDER_ROOT) + "/pump/synth/pump-synth-engine.js");
    CHECK(page.find("const engFx = V => isBlipV(V) || (isXEngV(V) && !(XENG[V.engine] && XENG[V.engine].live));") != std::string::npos, "the page's engFx rule changed: re-read it and update padFxApplies (pad_filler.cpp)");
    CHECK(page.find("if (isBassV(V)) return renderBass(V, sr, hold);\n  if (isVoxV(V)) return renderVox(V, sr);") != std::string::npos, "renderVoice no longer returns for Bass and Voice before padFx: padFxApplies(bass / vox) must be re-checked");
    CHECK(!padFxApplies("bass") && !padFxApplies("vox") && padFxApplies("layers") && padFxApplies("blip"), "bass / vox dry, layers / blip wet");
    int n = 0, bad = 0;
    const size_t a = page.find("const XENG = {"), b = page.find("const isXEngV", a);
    CHECK(a != std::string::npos && b != std::string::npos, "XENG table not found");
    size_t at = a;
    while ((at = page.find("\n  ", at)) != std::string::npos && at < b) {   // lines `  name:{live:true|false, ...`
      at += 3; size_t e = at; while (e < b && (std::isalnum((unsigned char)page[e]) || page[e] == '_')) e++;
      if (e > at && page.compare(e, 7, ":{live:") == 0) {
        const bool live = page.compare(e + 7, 4, "true") == 0; const std::string name = page.substr(at, e - at);
        n++; if (padFxApplies(name) == live) { bad++; std::printf("  padFxApplies(%s) = %d but the page has live:%d\n", name.c_str(), (int)padFxApplies(name), (int)live); }
      }
    }
    CHECK(n >= 24 && bad == 0, "XENG entries read: %d, disagreeing: %d", n, bad);
    int tw = 0, twBad = 0;
    const size_t pa = pump.find("const LIVE = {"), pb = pump.find("\n};", pa);
    CHECK(pa != std::string::npos && pb != std::string::npos, "pump LIVE table not found");
    for (size_t q = pa; (q = pump.find("\n  ", q)) != std::string::npos && q < pb;) {
      q += 3; size_t e = q; while (e < pb && std::isalnum((unsigned char)pump[e])) e++;
      if (e > q && pump.compare(e, 7, ":{twin:") == 0) { tw++; if (padFxApplies(pump.substr(q, e - q))) { twBad++; std::printf("  pump live twin %s takes pad effects\n", pump.substr(q, e - q).c_str()); } }
    }
    CHECK(tw >= 13 && twBad == 0, "pump live twins read: %d, wet: %d", tw, twBad);
  }
  // relOf
  {
    thunder::JsonDoc d; d.parse(std::string(R"({"engine":"bass","bass":{"rel":250}})"));
    CHECK(std::fabs(relOfVoice(d.root()) - 0.25) < 1e-12, "bass rel");
    thunder::JsonDoc e; e.parse(std::string(R"({"layers":[{"on":true,"level":1,"mode":"ADSR","rel":400},{"on":false,"level":1,"mode":"ADSR","rel":900}]})"));
    CHECK(std::fabs(relOfVoice(e.root()) - 0.4) < 1e-12, "layers rel");
    thunder::JsonDoc f; f.parse(std::string(R"({"layers":[]})"));
    CHECK(std::fabs(relOfVoice(f.root()) - 0.03) < 1e-12, "default 30 ms");
  }
#ifdef THUNDER_HAVE_LXR
  thunder_lxr_module_register(); const int expectSkipped = 0;
#else
  const int expectSkipped = 2;
#endif
  // 2. the pads of ELECTRO
  const std::string root = THUNDER_ROOT;
  const std::string proj = readFile(root + "/sounds/ELECTRO.thunder");
  CHECK(!proj.empty(), "sounds/ELECTRO.thunder not found");
  const std::string_view songT = extractMember(proj, "song"), kitT = extractMember(proj, "kit");
  CHECK(songT.size() > 100000 && kitT.size() > 10000, "song %zu bytes, kit %zu bytes", songT.size(), kitT.size());
  double bpm = 131, lpb = 4;
  { thunder::JsonDoc sd; CHECK(sd.parse(songT), "song parses"); bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); }
  PadSet ps;
  CHECK(renderPads(kitT, bpm, lpb, 48000, &ps), "renderPads");
  std::printf("pads: %zu rendered, %d skipped, %d dry, %.0f ms\n", ps.pads.size(), ps.skipped, ps.dry, ps.ms);
  for (auto& n : ps.notes) std::printf("  %s\n", n.c_str());
  CHECK(ps.pads.size() >= 36, "ELECTRO has 40 voices, all of engines the core has: %zu rendered", ps.pads.size());
  CHECK(ps.skipped == expectSkipped, "the two lxsnare voices render with the optional drum module and are left empty without it (thunder_lxr_api() is null): %d skipped, expected %d", ps.skipped, expectSkipped);
  // ELECTRO's voice 10 (mach + spring) is DRY on the page too (engFx is false for a live engine): never a note or a reason. C2b (#311) ported the pad effects: voice 17 (layers + crush) renders with its effect now.
  CHECK(ps.dry == 0, "C2b (#311) ported the pad effects (spring, crush included): ELECTRO renders with none missing, got %d dry", ps.dry);   // was 2 before the merge of origin/native (step 0)
  for (auto& n : ps.notes) CHECK(n.find("pad 10 ") == std::string::npos, "pad 10 (mach + spring) must not be reported: %s", n.c_str());
  { size_t loud = 0; for (auto& p : ps.pads) { float pk = 0; for (int64_t i = 0; i < p.frames; i++) pk = std::fmax(pk, std::fabs(p.block[i])); if (pk > 0.001f) loud++; } CHECK(loud >= 30, "pads with sound: %zu", loud); }

  // 2b. SongFit (songfit.h). ELECTRO: two voices have a pad effect the core does not host, so by the lead's ruling the SONG is not natively playable.
  {
    const uint32_t full = THUNDER_LIVE_CAP_EFFECTS | 0x200u;
    FitResult f = songFit(songT, kitT, full, 0, expectSkipped == 0);
    int pe = 0, other = 0; for (auto& r : f.reasons) { if (r.code == "pad-effect") pe++; else other++; }
    CHECK(pe <= 1 && other == 0 && f.ok == (pe == 0), "ELECTRO fit: ok %d, %d pad-effect, %d other (one until #314: crush on pad 17; none after)", (int)f.ok, pe, other);
    for (auto& r : f.reasons) CHECK(r.text.find("pad 10 ") == std::string::npos, "voice 10 (mach + spring) is dry on the page: no reason: %s", r.text.c_str());
    CHECK(f.warns.size() == 1 && f.warns[0].find("4 pads play its rendered twin") != std::string::npos, "ELECTRO warn: %zu entries, first '%s'", f.warns.size(), f.warns.empty() ? "" : f.warns[0].c_str());
    { const std::string fj = f.json(3); CHECK(fj.find("\"ok\":true,\"reasons\":[],\"reasonTexts\":[]") != std::string::npos && fj.find("\"warn\":[\"4 pads") != std::string::npos, "fit json (C2b ported spring / crush: no reason left, the four twins stay a warning): %s", fj.c_str()); }
    { FitResult e = songFit(songT, kitT, full | THUNDER_LIVE_CAP_ENGINES, 0, expectSkipped == 0); CHECK(e.warns.empty(), "with CAP_ENGINES ELECTRO's four live pads are not twins: %zu warns, first '%s'", e.warns.size(), e.warns.empty() ? "" : e.warns[0].c_str()); }
    FitResult g = songFit(songT, kitT, THUNDER_LIVE_CAP_EFFECTS, 0, expectSkipped == 0);   // no chains in the host: ELECTRO has chainOn
    bool nc = false; for (auto& r : g.reasons) if (r.code == "no-chains") nc = true;
    CHECK(nc, "ELECTRO without CAP_CHAINS must say no-chains");
    FitResult n = songFit(songT, kitT, 0, 0, true);
    bool ne = false; for (auto& r : n.reasons) if (r.code == "no-effects") ne = true; CHECK(ne, "no-effects");
    const std::string synthSong = R"({"insts":[{"sync":0},{"sync":2}],"chainOn":[true],"chainPatch":{"modules":[{"type":"trackIn"},{"type":"scin"}]}})";
    const std::string synthKit = R"({"voices":[{"engine":"sf"},{"name":"lx","engine":"lxsnare"},{"layers":[{"type":"sine","on":true,"level":1}]}]})";
    FitResult h = songFit(synthSong, synthKit, THUNDER_LIVE_CAP_EFFECTS | 0x200u, 0, false);
    std::string codes; for (auto& r : h.reasons) codes += r.code + " ";
    CHECK(codes.find("stretch") != std::string::npos && codes.find("sidechain") != std::string::npos && codes.find("font") != std::string::npos && codes.find("no-lxr") != std::string::npos && codes.find("no-chains") == std::string::npos, "synthetic fit codes: %s", codes.c_str());
    { FitResult hs = songFit(synthSong, synthKit, THUNDER_LIVE_CAP_EFFECTS | 0x200u | THUNDER_LIVE_CAP_STRETCH, 0, false); bool st = false; for (auto& r : hs.reasons) if (r.code == "stretch") st = true;
      CHECK(!st, "with THUNDER_LIVE_CAP_STRETCH (n1/live-stretch) a sync 2 instrument is no reason to fall back"); }
    { bool st = false; for (auto& r : songFit(synthSong, synthKit, thunder_live_caps(), 0, false).reasons) if (r.code == "stretch") st = true; CHECK(!st, "this build's caps carry STRETCH: no `stretch` reason"); }
    { FitResult hs = songFit(synthSong, synthKit, THUNDER_LIVE_CAP_EFFECTS | 0x200u | THUNDER_LIVE_CAP_CHAINS_SC, 0, false); std::string c2; for (auto& r : hs.reasons) c2 += r.code + " ";   // C3: a build with the chains sidechain plays scin / scout
      CHECK(c2.find("sidechain") == std::string::npos, "with CAP_CHAINS_SC no sidechain reason: %s", c2.c_str()); }
    CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_CHAINS_SC) != 0, "C3: every build reports CAP_CHAINS_SC");
    const std::string emptyKit = R"({"voices":[]})";
    CHECK(songFit(R"({"insts":[],"chainOn":[]})", emptyKit, THUNDER_LIVE_CAP_EFFECTS, 0, true).ok, "an empty song fits");
#ifdef THUNDER_HAVE_PUMP
    {   // U33: a pump synth pad (owner's report, build 600: "pad 8 (pmono) is an instrument the new engine cannot render") fits; its live twin fits with the twins warning
      const std::string song0 = R"({"insts":[],"chainOn":[]})";
      auto kitOf = [](const char* eng, int n) { std::string k = "{\"voices\":["; for (int i = 0; i < n; i++) k += std::string(i ? "," : "") + "{\"engine\":\"" + eng + "\",\"name\":\"p\",\"len\":0.3,\"fx\":[],\"layers\":[],\"" + eng + "\":{}}"; return k + "]}"; };
      for (const char* e : {"pmono", "ppoly", "pcoil", "porbit", "pfold", "pgloss", "ptract", "pstrike", "pboing", "px0x", "plife", "pfreeze", "pwob", "pacid", "pkit", "pmodal", "pphase", "pprism", "pvector", "pzip", "pbreak"}) {
        FitResult p = songFit(song0, kitOf(e, 1), THUNDER_LIVE_CAP_EFFECTS, 0, true);
        CHECK(p.ok && p.reasons.empty() && p.warns.empty(), "a %s pad fits with no reason and no warning: ok %d, %zu reasons, %zu warns", e, (int)p.ok, p.reasons.size(), p.warns.size());
        std::string lv = std::string(e) + "l"; FitResult q = songFit(song0, kitOf(lv.c_str(), 2), THUNDER_LIVE_CAP_EFFECTS, 0, true);
        CHECK(q.ok && q.reasons.empty() && q.warns.size() == 1 && q.warns[0].find("2 pads play its rendered twin") != std::string::npos, "two %s pads fit with the twins warning: ok %d, %zu reasons, warn '%s'", lv.c_str(), (int)q.ok, q.reasons.size(), q.warns.empty() ? "" : q.warns[0].c_str());
        FitResult q2 = songFit(song0, kitOf(lv.c_str(), 2), THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_PSYN, 0, true);   // step C: they play live where the build has CAP_PSYN
        CHECK(q2.ok && q2.reasons.empty() && q2.warns.empty(), "two %s pads with CAP_PSYN: no warning: ok %d, %zu reasons, %zu warns", lv.c_str(), (int)q2.ok, q2.reasons.size(), q2.warns.size());
        CHECK(liveKindOf(lv) == THUNDER_RENDER_LIVE_PSYN && liveKindOf(e) == 0, "liveKindOf: %s is kind 5, %s (rendered) is not live", lv.c_str(), e);
      }
      CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_PSYN) != 0, "a build with the pump library reports CAP_PSYN");
      FitResult m = songFit(song0, R"({"voices":[{"engine":"pmono","len":0.3,"pmono":{}},{"engine":"bass","bass":{}},{"engine":"pmonol","pmonol":{}}]})", THUNDER_LIVE_CAP_EFFECTS, 0, true);
      CHECK(m.ok && m.warns.size() == 1 && m.warns[0].find("2 pads play its rendered twin") != std::string::npos, "pmono + bass + pmonol: the twins warning counts bass and pmonol, not pmono: '%s'", m.warns.empty() ? "" : m.warns[0].c_str());
      FitResult m2 = songFit(song0, R"({"voices":[{"engine":"pmono","len":0.3,"pmono":{}},{"engine":"bass","bass":{}},{"engine":"pmonol","pmonol":{}}]})", THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_ENGINES, 0, true);
      CHECK(m2.ok && m2.warns.size() == 1 && m2.warns[0].find("1 pad plays its rendered twin") != std::string::npos, "with CAP_ENGINES only pmonol is a twin: '%s'", m2.warns.empty() ? "" : m2.warns[0].c_str());
    }
#endif
    {   // n1/waves-live: a wavesl pad fits (no `engine` reason) where the caps have WAVESL and the kit has its patch; renderPads gives it a live entry carrying the patch and its rendered twin
      const std::string song0 = R"({"insts":[],"chainOn":[]})";
      const std::string patchW = R"({"modules":[{"id":"h","type":"hostIn"},{"id":"v","type":"vco","params":{"wave":1}},{"id":"e","type":"adsr","params":{}},{"id":"g","type":"vca","params":{}},{"id":"o","type":"out","params":{}}],"cables":[{"from":["h","pitch"],"to":["v","pitch"]},{"from":["h","gate"],"to":["e","gate"]},{"from":["v","out"],"to":["g","in"]},{"from":["e","out"],"to":["g","cv"]},{"from":["g","out"],"to":["o","in"]}]})";
      const std::string voice = R"({"engine":"wavesl","name":"w","len":0.4,"fx":[],"layers":[],"level":-3,"wavesl":{"bus":1,"vel":90}})";
      const std::string kitW = "{\"voices\":[" + voice + "],\"waves\":" + patchW + "}", kitNo = "{\"voices\":[" + voice + "]}";
      auto hasEngine = [](const FitResult& f) { for (auto& r : f.reasons) if (r.code == "engine") return true; return false; };
      FitResult a = songFit(song0, kitW, THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_WAVESL, 0, true);
      CHECK(a.ok && a.reasons.empty() && a.warns.empty(), "a wavesl pad with the kit's patch and CAP_WAVESL fits: ok %d, %zu reasons, %zu warns", (int)a.ok, a.reasons.size(), a.warns.size());
      CHECK(hasEngine(songFit(song0, kitW, THUNDER_LIVE_CAP_EFFECTS, 0, true)), "without CAP_WAVESL: the `engine` reason, as before");
      CHECK(hasEngine(songFit(song0, kitNo, THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_WAVESL, 0, true)), "no waves patch in the kit: the `engine` reason");
      CHECK(songFit(song0, kitW, thunder_live_caps(), 0, true).reasons.empty(), "this build's caps: no reason for a wavesl pad");
      CHECK(liveKindOf("wavesl") == THUNDER_RENDER_LIVE_WAVES, "liveKindOf: wavesl is kind 6");
      PadSet pw; CHECK(renderPads(kitW, 120, 4, 48000, &pw), "renderPads with a wavesl pad");
      CHECK(pw.live.size() == 1 && pw.live[0].kind == THUNDER_RENDER_LIVE_WAVES && pw.live[0].json.find("\"waves\":{\"modules\"") != std::string::npos, "its live entry carries the kit's patch (%zu entries)", pw.live.size());
      CHECK(pw.pads.size() == 1 && pw.pads[0].frames > 4800 && pw.skipped == 0, "and its rendered twin (%zu pads, %lld frames)", pw.pads.size(), pw.pads.empty() ? 0LL : (long long)pw.pads[0].frames);
      PadSet pn; renderPads(kitNo, 120, 4, 48000, &pn);
      CHECK(pn.live.empty() && pn.pads.empty() && pn.skipped == 1, "no patch: no live entry, no twin, the slot left empty (as before)");
      // n1/waves-live-edits: the stored kit's patch kept in step with thunder_live_waves_edit (a param written in; a structural edit takes the doc; refusals keep the kit)
      std::string k1, k2, k3;
      CHECK(kitWithWavesEdit(kitW, R"({"op":"param","id":"g","name":"gain","value":0.5})", "", &k1) && k1.find("\"id\":\"g\",\"type\":\"vca\",\"params\":{\"gain\":0.5}") != std::string::npos && k1.find("\"voices\":[") != std::string::npos, "kitWithWavesEdit: a param written into kit.waves");
      const std::string patch2 = R"({"modules":[{"id":"h","type":"hostIn"}],"cables":[]})";
      CHECK(kitWithWavesEdit(kitW, R"({"op":"remove","id":"v"})", patch2, &k2) && k2.find("\"waves\":" + patch2) != std::string::npos, "kitWithWavesEdit: a structural edit takes the doc");
      CHECK(!kitWithWavesEdit(kitW, R"({"op":"remove","id":"v"})", "", &k3) && !kitWithWavesEdit(kitNo, R"({"op":"param","id":"g","name":"gain","value":0.5})", "", &k3), "kitWithWavesEdit: no doc for a structural edit, no waves in the kit: false");
      // macros M1: a batch is read as the core reads it (live_waves_edit_params): parameter entries only = written in (the doc not taken: the core keeps its own text the same way), else the doc; a rename takes the doc
      std::string k4, k5, k6, k7;
      CHECK(kitWithWavesEdit(kitW, R"({"op":"batch","list":[{"op":"param","id":"g","name":"gain","value":0.1},{"op":"params","list":[["g","gain",0.5]]}]})", patch2, &k4) && k4 == k1, "kitWithWavesEdit: a parameter batch is written in, the same text as the param edit");
      CHECK(kitWithWavesEdit(kitW, R"({"op":"batch","list":[{"op":"param","id":"g","name":"gain","value":0.1},{"op":"remove","id":"v"}]})", patch2, &k5) && k5 == k2 && kitWithWavesEdit(kitW, R"({"op":"rename","from":"g","to":"xA/c0"})", patch2, &k6) && k6 == k2, "kitWithWavesEdit: a structural batch and a rename take the doc");
      CHECK(!kitWithWavesEdit(kitW, R"({"op":"batch"})", patch2, &k7) && !kitWithWavesEdit(kitW, R"({"op":"batch","list":[{"op":"remove","id":"v"}]})", "", &k7), "kitWithWavesEdit: a batch without a list, a structural batch without a doc: false");
      PadSet pe; CHECK(renderPads(k1, 120, 4, 48000, &pe) && pe.live.size() == 1 && pe.live[0].json.find("\"gain\":0.5") != std::string::npos, "renderPads of the edited kit: the live entry carries the edited patch");
    }
    CHECK(!songFit("not json", emptyKit, THUNDER_LIVE_CAP_EFFECTS, 0, true).ok, "garbage does not fit");
    CHECK(!songFit(R"({"insts":[]})", emptyKit, THUNDER_LIVE_CAP_EFFECTS, 10, true).ok, "too big");
    // verify-n2 F6: NO kit, NO verdict (pending, never ok); an unreadable kit is a reason
    { FitResult np = songFit(R"({"insts":[],"chainOn":[]})", "", THUNDER_LIVE_CAP_EFFECTS, 0, true);
      CHECK(!np.ok && np.pending && np.reasons.size() == 1 && np.reasons[0].code == "no-kit", "no kit: pending, not ok");
      CHECK(np.json(1).find("\"pending\":true") != std::string::npos, "pending in the json: %s", np.json(1).c_str());
      CHECK(!songFit(R"({"insts":[]})", "{broken", THUNDER_LIVE_CAP_EFFECTS, 0, true).ok, "an unreadable kit does not fit"); }
    // the song-level reasons the verifier found missing: Resample, a pump module in a chain, an unknown module, lxp with key follow, MIDI clock follow
    { const uint32_t caps = THUNDER_LIVE_CAP_EFFECTS | 0x200u;
      auto codesOf = [&](const std::string& song, FitContext ctx = FitContext()) { std::string c; for (auto& r : songFit(song, emptyKit, caps, 0, true, ctx).reasons) c += r.code + " "; return c; };
      CHECK(codesOf(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"trackIn"},{"type":"resample"}]}})").find("resample") != std::string::npos, "resample (a core without THUNDER_LIVE_CAP_RESAMPLE)");
      { std::string c; for (auto& r : songFit(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"trackIn"},{"type":"resample"}]}})", emptyKit, caps | THUNDER_LIVE_CAP_RESAMPLE, 0, true).reasons) c += r.code + " ";
        CHECK(c.find("resample") == std::string::npos && (thunder_live_caps() & THUNDER_LIVE_CAP_RESAMPLE), "C4: with the takes built (this core's caps) a Resample module is no reason: '%s'", c.c_str()); }
      // C4: a pump module in a chain is serviced (LiveHost::collect -> ChainsHost::serviceSpares): no longer a reason; without the pump library it plays dry, with a warning (songfit.h)
      CHECK(kPumpInChainServiced, "C4: chain pump modules are serviced");
      CHECK(codesOf(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"pecho"}]}})").find("pump-in-chain") == std::string::npos, "a pump module in a chain is no reason: '%s'", codesOf(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"pecho"}]}})").c_str());
      { const FitResult pf = songFit(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"trackIn"},{"type":"pverb"},{"type":"pgrain"},{"type":"chainOut"}]}})", emptyKit, caps, 0, true);
        bool dryWarn = false; for (auto& w : pf.warns) if (w.find("2 chain pump modules pass the sound dry") != std::string::npos) dryWarn = true;
        CHECK(pf.ok, "pverb + pgrain in a chain fit");
        CHECK(dryWarn == !thunder::pump::available(), "the dry warning comes exactly when the build has no pump library (warned %d, pump %d)", (int)dryWarn, (int)thunder::pump::available()); }
      CHECK(codesOf(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"nosuchmodule"}]}})").find("module") != std::string::npos, "unknown module");
      CHECK(codesOf(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"trackIn"},{"type":"vcf"},{"type":"chainOut"}]}})").empty(), "known modules fit: '%s'", codesOf(R"({"insts":[],"chainOn":[true],"chainPatch":{"modules":[{"type":"trackIn"},{"type":"vcf"},{"type":"chainOut"}]}})").c_str());
      FitContext lx; lx.lxpActive = true; FitContext ck; ck.clockIn = true;
      CHECK(codesOf(R"({"insts":[{"kf":true}]})", lx).find("lxp") != std::string::npos, "lxp with a key-follow instrument");
      CHECK(codesOf(R"({"insts":[{"kf":false}]})", lx).empty() && codesOf(R"({"insts":[{"kf":true}]})").empty(), "lxp alone, or kf alone, is no reason");
      { std::string c; for (auto& r : songFit(R"({"insts":[{"kf":true}]})", emptyKit, caps | THUNDER_LIVE_CAP_LXP, 0, true, lx).reasons) c += r.code + " ";   // n1/live-lxp: the engine transposes (thunder_live_lxp)
        CHECK(c.find("lxp") == std::string::npos, "lxp with key follow is no reason with THUNDER_LIVE_CAP_LXP: '%s'", c.c_str());
        CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_LXP) != 0, "every build sets THUNDER_LIVE_CAP_LXP"); }
      { auto nf = [&](const char* tfx, const char* mfx) { return codesOf(std::string(R"({"insts":[],"tfx":[[)") + tfx + R"(]],"mfx":[)" + mfx + "]}").find("notes-from") != std::string::npos; };
        CHECK(nf(R"({"type":"ptune","nin":2})", ""), "notes-from: a track pump tune with nin 2");
        CHECK(nf("", R"({"type":"pvox","nin":1})"), "notes-from: a master pump vox with nin 1");
        CHECK(!nf(R"({"type":"ptune","nin":0})", R"({"type":"pvox"})"), "nin 0 / absent is no reason");
        CHECK(!nf(R"({"type":"pcomp","nin":3})", ""), "a pump effect without a NOTES FROM is no reason, whatever nin says"); }
      CHECK(codesOf(R"({"insts":[]})", ck).find("clock-follow") != std::string::npos, "clock follow (a core without THUNDER_LIVE_CAP_CLOCK_FOLLOW)");
      { std::string c; for (auto& r : songFit(R"({"insts":[]})", emptyKit, caps | THUNDER_LIVE_CAP_CLOCK_FOLLOW, 0, true, ck).reasons) c += r.code + " ";   // n1/clock-follow: the core follows the clock
        CHECK(c.find("clock-follow") == std::string::npos, "clock follow is no reason with THUNDER_LIVE_CAP_CLOCK_FOLLOW: '%s'", c.c_str());
        CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_CLOCK_FOLLOW) == 0x4000000u, "every build sets THUNDER_LIVE_CAP_CLOCK_FOLLOW (bit 26)"); } }
    const std::string js = h.json(7);
    CHECK(js.find("\"t\":\"fit\"") != std::string::npos && js.find("\"rev\":7") != std::string::npos && js.find("\"ok\":false") != std::string::npos, "fit json: %s", js.c_str());
  }
  // 2c. the event formatter on synthetic records
  {
    std::string o;
    thunder_live_ev_pos p; std::memset(&p, 0, sizeof p); p.h.type = THUNDER_LIVE_EV_POS; p.h.bytes = sizeof p; p.h.f = 12345; p.row = 7; p.step = 3; p.cr = 2; p.bpm10 = 1310;
    CHECK(eventToJson((const unsigned char*)&p, sizeof p, &o) && o == "{\"t\":\"pos\",\"f\":12345,\"row\":7,\"step\":3,\"cr\":2,\"bpm\":131.0}", "pos json: %s", o.c_str());
    unsigned char rb[sizeof(thunder_live_ev_rows) + 16]; std::memset(rb, 0, sizeof rb);
    thunder_live_ev_rows w; std::memset(&w, 0, sizeof w); w.h.type = THUNDER_LIVE_EV_ROWS; w.h.bytes = sizeof rb; w.h.f = 9; w.valid = (1ull << 1) | (1ull << 32);
    std::memcpy(rb, &w, sizeof w); thunder_live_ev_rowent e1 = {4, 5, 6, 7}, e2 = {-1, 0, 0, -1}; std::memcpy(rb + sizeof w, &e1, 8); std::memcpy(rb + sizeof w + 8, &e2, 8);
    CHECK(eventToJson(rb, sizeof rb, &o) && o.find("{\"tr\":1,\"row\":4,\"cr\":5,\"step\":6,\"phrase\":7}") != std::string::npos && o.find("\"tr\":32") != std::string::npos, "rows json: %s", o.c_str());
    thunder_live_ev_state st; std::memset(&st, 0, sizeof st); st.h.type = THUNDER_LIVE_EV_STATE; st.h.bytes = sizeof st; st.state = THUNDER_LIVE_ST_STOPPED; st.arg = 1;
    CHECK(eventToJson((const unsigned char*)&st, sizeof st, &o) && o.find("\"state\":\"stopped\"") != std::string::npos, "state json");
    thunder_live_ev_head bad; std::memset(&bad, 0, sizeof bad); bad.type = 99; bad.bytes = sizeof bad;
    CHECK(!eventToJson((const unsigned char*)&bad, sizeof bad, &o), "an unknown type is not forwarded");
    CHECK(!eventToJson((const unsigned char*)&p, 8, &o), "a short record is refused");
    EventQueue q(3);
    q.push("1", false); q.push("2", true); q.push("3", false); q.push("4", true);   // full: the oldest non-critical (1) goes
    CHECK(q.drain() == "2\n3\n4" && q.dropped() == 1 && q.drain().empty(), "queue drop rule");
    EventQueue q2(2); q2.push("a", true); q2.push("b", true); q2.push("c", true);
    CHECK(q2.drain() == "a\nb" && q2.dropped() == 1, "a queue of critical records refuses the newest");
  }
  // 3. the engine
  LiveEngine E; LiveEngine::Config cfg; cfg.sampleRate = 48000; cfg.maxBlock = 1024;
  std::string err;
  CHECK(E.create(cfg, &err), "create: %s", err.c_str());
  E.startThreads();
  // the engine's first publishes with NO audio callback running: the song ring holds 16, the scheduler's six; a seventh publish is E_BUSY and the control thread retries it once the callback runs
  std::atomic<int> rcs{0}, bad{0};
  std::thread caller([&] {
    for (int k = 0; k < 9; k++) {
      char e[200] = {0};
      const int rc = E.call([&](thunder_live* L) { return thunder_live_song_publish(L, (const uint8_t*)songT.data(), songT.size(), nullptr, 0, 100 + k, e, sizeof e); }, 20000);
      if (rc != 0) bad++;
      rcs++;
    }
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  std::atomic<bool> stop{false}; std::atomic<int> nonfinite{0}; std::atomic<int64_t> frames{0}; std::atomic<float> peak{0}; std::atomic<double> sq{0};
  std::thread audio([&] {   // the fake device callback: 480-frame blocks, a little faster than real time
    std::vector<float> o(2 * 480); int64_t wall = 1000000000LL;
    while (!stop.load()) {
      E.render(o.data(), 480, wall); wall += 10000000LL;
      float pk = 0; for (float v : o) { if (!std::isfinite(v)) nonfinite++; else pk = std::fmax(pk, std::fabs(v)); }
      float cur = peak.load(); if (pk > cur) peak.store(pk);
      { double s = 0; for (float v : o) if (std::isfinite(v)) s += (double)v * v; sq.store(sq.load() + s); }
      frames += 480;
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
  });
  caller.join();
  CHECK(rcs.load() == 9 && bad.load() == 0, "9 publishes: %d done, %d failed", rcs.load(), bad.load());
  int rc = E.call([&](thunder_live* L) {
    for (auto& p : ps.pads) {
      int r = thunder_live_pad_take(L, p.slot, p.block, 0, p.frames, 48000.0); if (r) return r; p.block = nullptr;
      r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r;
    }
    const int pr = thunder_live_pads_publish(L); if (pr) return pr;
    std::vector<int> refused; const int nl = applyLivePads(L, ps, &refused);   // n1/live-engines-host: ELECTRO's bass / vox / acid / mach pads play live (the pool is adopted by the threaded fake callback while IDLE)
    return nl == (int)ps.live.size() && refused.empty() ? 0 : -77;
  });
  CHECK(rc == 0, "pads (and %zu live pads): %d", ps.live.size(), rc);
  CHECK(ps.live.size() == 4, "ELECTRO has four live-engine pads (the four twins of the fit warning): %zu", ps.live.size());
  rc = E.call([&](thunder_live* L) { thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = THUNDER_LIVE_NOW; po.pdc_mode = 1; po.random_seed = 0x2545F491u; return thunder_live_play(L, &po); });
  CHECK(rc == 0, "play: %d", rc);
  E.call([&](thunder_live* L) { return thunder_live_meters_want(L, 10.0); });
  bool playing = false;
  for (int i = 0; i < 400 && !playing; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); playing = E.statusJson().find("\"state\":1") != std::string::npos; }
  CHECK(playing, "the poller never saw PLAYING: %s", E.statusJson().c_str());
  float stPk = 0;   // F4d: the status JSON's pkL is the OUTPUT peak of the callbacks (it must not need a meters command: the panel read 0.00 over audible sound)
  while (frames.load() < 48000 * 6) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); const std::string j = E.statusJson(); const size_t k = j.find("\"pkL\":"); if (k != std::string::npos) stPk = std::max(stPk, (float)std::atof(j.c_str() + k + 6)); }
  CHECK(stPk > 0.02f && stPk <= peak.load() + 1e-3f, "the status peak must follow the output: status %.4f, output %.4f", (double)stPk, (double)peak.load());
  const std::string st = E.statusJson(), ss = E.statsJson();
  std::printf("status %s\nstats  %s\npeak %.3f\n", st.c_str(), ss.c_str(), (double)peak.load());
  CHECK(nonfinite.load() == 0, "non-finite samples: %d", nonfinite.load());
  CHECK(peak.load() > 0.02f, "the song is silent: peak %.4f", (double)peak.load());
  CHECK(ss.find("\"seqDropped\":0") != std::string::npos, "sequencer dropped events");
  { const size_t k = ss.find("\"notesLive\":"); const int nl = k == std::string::npos ? -1 : std::atoi(ss.c_str() + k + 12); CHECK(nl > 0, "ELECTRO's live pads played through the live engines: notesLive %d", nl); }
#ifdef THUNDER_LIVE_F_CHAINS
  { // C2b: with F_CHAINS the host runs ELECTRO's chain: a node exists, nothing was refused and no block failed
    CHECK(E.chainsOn(), "the host was created with F_CHAINS");
    const size_t k = ss.find("\"chainsNodes\":"); const int nodes = k == std::string::npos ? -1 : std::atoi(ss.c_str() + k + 14);
    std::printf("chains: nodes %d  %s\n", nodes, k == std::string::npos ? "" : ss.c_str() + k);
    CHECK(nodes > 0, "ELECTRO's chain has a node: chainsNodes %d", nodes);
    CHECK(ss.find("\"chainsRefused\":0") != std::string::npos && ss.find("\"chainsFailed\":0") != std::string::npos, "a chain plan was refused or a block failed"); }
#endif
  CHECK(st.find("\"fatal\":0") != std::string::npos, "a fatal error record");
  { const std::string ev = E.drainEvents(); std::printf("events: %zu bytes, dropped %zu\n", ev.size(), E.eventsDropped());
    for (const char* t : {"clock", "pos", "meters", "state", "song"}) CHECK(ev.find(std::string("\"t\":\"") + t + "\"") != std::string::npos, "no %s event in the drained queue", t);
    { const size_t c = ev.find("\"t\":\"clock\""); const size_t e = c == std::string::npos ? c : ev.find('\n', c); const std::string line = c == std::string::npos ? "" : ev.substr(c, e == std::string::npos ? std::string::npos : e - c);
      CHECK(line.find("\"fxLat\":") != std::string::npos && line.find("\"nowNs\":") != std::string::npos && line.back() == '}', "the clock event carries fxLat and nowNs: %s", line.c_str()); }
    CHECK(ev.size() > 2 && ev[0] == '{' && ev.back() == '}' && ev.find("}\n{") != std::string::npos, "events are JSON objects, one per line"); }
  { // H1c: the shell's ducking gain (audio focus): energy over two seconds at unity, then at 0.25 (after its 150 ms ramp), then back
    auto window = [&] { const double a = sq.load(); const int64_t f0 = frames.load(); while (frames.load() < f0 + 96000) std::this_thread::sleep_for(std::chrono::milliseconds(20)); return std::sqrt((sq.load() - a) / (double)(frames.load() - f0)); };
    const double unity = window();
    E.setDuck(0.25f); std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const double ducked = window();
    E.setDuck(1.f); std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const double back = window();
    std::printf("duck: rms unity %.4f, ducked %.4f (x%.3f), back %.4f\n", unity, ducked, unity > 0 ? ducked / unity : 0.0, back);
    CHECK(unity > 1e-4 && ducked < unity * 0.5 && ducked > unity * 0.08 && back > unity * 0.5, "ducking gain: %.4f -> %.4f -> %.4f", unity, ducked, back);
    CHECK(E.duck() == 1.f, "duck target back at unity"); }
  rc = E.call([&](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); });
  CHECK(rc == 0, "stop: %d", rc);
  { bool idle = false;   // verify-n2 F3: a user Stop shows as IDLE (0), not as "ended" (2)
    for (int i = 0; i < 200 && !idle; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); idle = E.statusJson().find("\"state\":0") != std::string::npos; }
    CHECK(idle, "after Stop the state must read 0 (IDLE): %s", E.statusJson().c_str()); }
  CHECK(stateOfRecord(THUNDER_LIVE_ST_PLAYING) == 1 && stateOfRecord(THUNDER_LIVE_ST_STOPPED) == 0 && stateOfRecord(THUNDER_LIVE_ST_ENDED) == 2, "stateOfRecord");
  // verify B4 (25 Nov): stopThreads completes the queued tasks (-1000) BEFORE it joins the poller. A tick hook (the poller thread) waits in call() on a task queued behind a slow one that the control thread never pops
  // once it leaves its loop; before the fix stopThreads joined the poller first and waited out the hook's timeout (3.5 s here).
  { LiveEngine E2; LiveEngine::Config c2; c2.sampleRate = 48000; c2.maxBlock = 256; std::string e2;
    CHECK(E2.create(c2, &e2), "create E2: %s", e2.c_str());
    std::atomic<bool> hookOn{false}, hookQueued{false}; std::atomic<int> hookRc{12345};
    E2.setTickHook([&] { if (hookOn.load() && !hookQueued.exchange(true)) hookRc = E2.call([](thunder_live*) { return 0; }, 3000); });
    E2.startThreads();
    std::thread slowT([&] { E2.call([](thunder_live*) { std::this_thread::sleep_for(std::chrono::milliseconds(700)); return 0; }, 5000); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    hookOn = true;
    for (int i = 0; i < 100 && !hookQueued.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));   // the hook's task is queued behind the slow one
    CHECK(hookQueued.load() && hookRc.load() == 12345, "the hook is waiting in call()");
    const auto t0 = std::chrono::steady_clock::now();
    E2.stopThreads();
    const long long ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    slowT.join();
    std::printf("B4: stopThreads with a hook waiting in call(): %lld ms, the hook got %d\n", ms, hookRc.load());
    CHECK(ms < 1500, "stopThreads waited %lld ms: the queue must be drained before the poller join", ms);
    CHECK(hookRc.load() == -1000, "the hook's task completes with -1000, got %d", hookRc.load());
    E2.destroy(); }
  // fix B (lead's read 25 Nov): LiveEngine::call distinguishes a timeout BEFORE the task started (-1000: dropped, fn never runs) from one while it RUNS (-1001: unknown, it may still apply)
  { std::atomic<bool> ranSlow{false}, ranQueued{false};
    std::thread slow([&] { int r = E.call([&](thunder_live*) { std::this_thread::sleep_for(std::chrono::milliseconds(1200)); ranSlow = true; return 0; }, 100); CHECK(r == -1001, "timeout while RUNNING must be -1001, got %d", r); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // the slow task is on the control thread now
    int r2 = E.call([&](thunder_live*) { ranQueued = true; return 0; }, 50);   // queued behind it: waits 550 ms, never started
    CHECK(r2 == -1000, "timeout before START must be -1000, got %d", r2);
    slow.join();
    std::this_thread::sleep_for(std::chrono::milliseconds(700));   // the slow fn ends at 1200 ms
    CHECK(ranSlow.load(), "the -1001 task still ran to the end (that is what -1001 warns about)");
    CHECK(!ranQueued.load(), "the -1000 task was dropped: its fn must never run");
    CHECK(E.call([](thunder_live*) { return 7; }) == 7, "the control thread is alive after both"); }
  stop = true; audio.join();   // the device is stopped before the host is destroyed, as nativeShutdown does it
  // ANR fix (25 Nov): a call that sits in the control thread's E_BUSY retry loop (20 s) must not hold destroy() up: stopThreads clears run_, the loop sees it and the call returns -1000 at once
  { std::atomic<int> busyRc{12345}; std::atomic<bool> entered{false}; std::atomic<int> tries{0};
    int64_t t0 = 0, t1 = 0;
    std::thread loadLike([&] { busyRc = E.call([&](thunder_live*) { entered = true; tries++; return (int)THUNDER_LIVE_E_BUSY; }, 20000); t1 = nowNs(); });
    for (int i = 0; i < 100 && !entered.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));   // inside the retry loop now (no callback runs: it waits in 20 ms rounds)
    CHECK(entered.load() && busyRc.load() == 12345, "the E_BUSY call is still waiting before destroy");
    t0 = nowNs();
    E.destroy();
    const int64_t dms = (nowNs() - t0) / 1000000;
    loadLike.join();
    const int64_t cms = (t1 - t0) / 1000000;
    std::printf("destroy during an E_BUSY retry loop: %lld ms; the call came back %d after %lld ms (%d tries)\n", (long long)dms, busyRc.load(), (long long)cms, tries.load());
    CHECK(dms < 200, "destroy waited %lld ms behind a call in its E_BUSY loop", (long long)dms);
    CHECK(busyRc.load() == -1000 && cms < 200, "the call must return -1000 fast, got %d after %lld ms", busyRc.load(), (long long)cms);
    CHECK(tries.load() >= 2, "the task did retry"); }
  // verify A5 (25 Nov): LiveEngine::call checks run_ again under qm_ when it enqueues, so a task pushed after stopThreads drained q_ is refused (-1000) at once instead of waiting timeout + 500 ms.
  // Two callers hammer an engine (timeout 100 ms: a stranded task would show as ~600 ms) while the main thread stops and restarts its threads 150 times.
  { LiveEngine E3; LiveEngine::Config c3; c3.sampleRate = 48000; c3.maxBlock = 256; std::string e3;
    CHECK(E3.create(c3, &e3), "create E3: %s", e3.c_str());
    E3.startThreads();
    std::atomic<bool> go{true}; std::atomic<long long> worstMs{0}; std::atomic<long> n{0}, refused{0};
    auto hammer = [&] { while (go.load()) {
      const auto a = std::chrono::steady_clock::now();
      const int r = E3.call([](thunder_live*) { return 0; }, 100);
      const long long ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - a).count();
      long long w = worstMs.load(); while (ms > w && !worstMs.compare_exchange_weak(w, ms)) {}
      n++; if (r == -1000) refused++;
      std::this_thread::yield(); } };
    std::thread h1(hammer), h2(hammer);
    for (int i = 0; i < 150; i++) { E3.stopThreads(); E3.startThreads(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    go = false; h1.join(); h2.join();
    std::printf("A5: %ld calls, %ld refused, worst %lld ms\n", n.load(), refused.load(), worstMs.load());
    CHECK(worstMs.load() < 300, "a call waited %lld ms: a task was enqueued after stopThreads drained the queue", worstMs.load());
    E3.destroy(); }
  E.destroy();
  CHECK(!E.created(), "destroyed");
  // a destroyed engine renders silence and refuses calls
  { std::vector<float> o(960, 1.f); E.render(o.data(), 480, 0); float s = 0; for (float v : o) s += std::fabs(v); CHECK(s == 0.f, "silence after destroy"); CHECK(E.call([](thunder_live*) { return 0; }) == -1000, "call after destroy"); }
  std::printf(g_fail ? "FAILED: %d\n" : "OK\n", g_fail);
  return g_fail ? 1 : 0;
}
