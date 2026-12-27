// N2 H1b: SongFit. See songfit.h.
#include "songfit.h"

#include <cstdio>

#include "chains/chains.h"
#include "engine/engine.h"
#include "engine/engine_json.h"
#include "engine/xeng.h"
#include "fx/fxhost.h"
#include "fx/pumpfx.h"
#include "pad_filler.h"
#include "rt/json.h"
#include "song/song.h"
#include "thunder/live.h"
#ifndef THUNDER_LIVE_CAP_WAVESL
#define THUNDER_LIVE_CAP_WAVESL 0x10000000u   /* live.h (n1/waves-live); a header without it never reports the bit, so a wavesl pad keeps its `engine` reason */
#endif
#ifndef THUNDER_LIVE_CAP_PSYN
#define THUNDER_LIVE_CAP_PSYN 0x20000u   /* live.h (step C); a header without it never reports the bit, so the twins keep their warning */
#endif
#ifndef THUNDER_LIVE_CAP_CHAINS_SC
#define THUNDER_LIVE_CAP_CHAINS_SC 0x200000u   /* live.h (C3, n1/chains-sidechain); a header without it never reports the bit, so a sidechain song keeps falling back */
#endif
#ifndef THUNDER_LIVE_CAP_FX_SC
#define THUNDER_LIVE_CAP_FX_SC 0x400000u   /* live.h (n1/fx-sidechain-sources); a header without it never reports the bit, so a song whose track / master effect has a Source keeps falling back */
#endif
#ifndef THUNDER_LIVE_CAP_CHAINS
#define THUNDER_LIVE_CAP_CHAINS 0x200u   /* live.h of n1/c2-live (#311); a header without it never reports the bit, so a chains song falls back until #311 is merged */
#endif

#ifndef THUNDER_LIVE_CAP_STRETCH
#define THUNDER_LIVE_CAP_STRETCH 0x1000000u   /* live.h (n1/live-stretch); a header without it never reports the bit, so a stretched song keeps falling back */
#endif

#ifndef THUNDER_LIVE_CAP_CLOCK_FOLLOW
#define THUNDER_LIVE_CAP_CLOCK_FOLLOW 0x4000000u   /* live.h (n1/clock-follow); a header without it never reports the bit, so a song with clock follow on keeps falling back */
#endif

namespace tpa {

namespace {
void add(FitResult& r, const char* code, std::string text) { r.ok = false; r.reasons.push_back({code, std::move(text)}); }
std::string esc(const std::string& s) { std::string o; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 0x20) o += ' '; else o += c; } return o; }
bool truthy(thunder::Json j) { return j.isBool() ? j.asBool() : j.isNum() ? j.asNum() != 0 : false; }
bool isPumpModule(std::string_view t) { static const char* const k[] = {"ptube", "psnap", "pgate", "pecho", "pspring", "pverb", "pgrain", "pvox", "ptune", "pcrush", "pswirl", "pstutter", "ptwang"}; for (const char* n : k) if (t == n) return true; return false; }
bool isLxrEngine(std::string_view e) { return e == "lxdrum" || e == "lxsnare" || e == "lxcym" || e == "lxhat"; }
}  // namespace

std::string FitResult::json(int64_t rev) const {
  std::string s = "{\"t\":\"fit\",\"rev\":" + std::to_string((long long)rev) + ",\"ok\":" + (ok ? "true" : "false") + (pending ? ",\"pending\":true" : "") + ",\"reasons\":[";
  for (size_t i = 0; i < reasons.size(); i++) { if (i) s += ","; s += "{\"code\":\"" + esc(reasons[i].code) + "\",\"text\":\"" + esc(reasons[i].text) + "\"}"; }
  s += "],\"reasonTexts\":[";
  for (size_t i = 0; i < reasons.size(); i++) { if (i) s += ","; s += "\"" + esc(reasons[i].text) + "\""; }
  s += "],\"warn\":[";
  for (size_t i = 0; i < warns.size(); i++) { if (i) s += ","; s += "\"" + esc(warns[i]) + "\""; }
  return s + "]}";
}

FitResult songFit(std::string_view songJson, std::string_view kitJson, uint32_t caps, uint64_t maxSongBytes, bool lxrRegistered, const FitContext& ctx) {
  using namespace thunder;
  FitResult r;
  const uint64_t lim = maxSongBytes ? maxSongBytes : (uint64_t)THUNDER_LIVE_MAX_SONG_BYTES;
  if (songJson.size() > lim) add(r, "too-big", "the song is larger than the new engine's limit");
  if (!(caps & THUNDER_LIVE_CAP_EFFECTS)) add(r, "no-effects", "this build of the new engine has no effects");
  JsonDoc sd;
  if (!sd.parse(songJson) || !sd.root().isObj()) { add(r, "unreadable", "the song could not be read"); return r; }
  const Json S = sd.root();
  // chains: a chain switched on for some track, and a patch with modules
  const Json mods = S.obj("chainPatch").arr("modules");
  bool chainOn = false; { const Json co = S.arr("chainOn"); for (size_t i = 0; i < co.size(); i++) if (truthy(co.at(i))) chainOn = true; }
  if (chainOn && mods.size() > 0 && !(caps & THUNDER_LIVE_CAP_CHAINS)) add(r, "no-chains", "the song uses chains and this engine has none");
  { bool sc = false, rs = false, pm = false; int pumpN = 0; std::string unknown;
    for (size_t i = 0; i < mods.size(); i++) {
      const std::string_view t = mods.at(i).str("type");
      if (t == "scin" || t == "scout") sc = true;
      else if (t == "resample") rs = true;
      else if (isPumpModule(t)) { pm = !kPumpInChainServiced || pm; pumpN++; }
      else if (unknown.empty() && !t.empty() && !chains::cdef(t)) unknown = std::string(t);
    }
    if (sc && !(caps & THUNDER_LIVE_CAP_CHAINS_SC)) add(r, "sidechain", "the song uses a sidechain in its chains");   // C3: built where the caps say so (chost.h SIDECHAIN)
    if (rs && !(caps & THUNDER_LIVE_CAP_RESAMPLE)) add(r, "resample", "the song's chains use a Resample module");   // C4: built (live.h 6c); still a reason for a core without the takes
    if (pm) add(r, "pump-in-chain", "the song's chains use a pump effect module, which the new engine's chains cannot run yet");
    if (!pm && pumpN > 0 && chainOn && !thunder::pump::available()) r.warns.push_back(std::to_string(pumpN) + (pumpN == 1 ? " chain pump module passes" : " chain pump modules pass") + " the sound dry in this build (no pump library)");   // C4: not a refusal (songfit.h)
    if (!unknown.empty()) add(r, "module", "the song's chains use a module this build does not have (" + unknown + ")");
  }
  // FX SIDECHAIN SOURCES (n1/fx-sidechain-sources): a track or master effect slot whose Source / SC FROM is a track's own sound or a chains send (fxhost.h
  // fx_slot_sidechain: a pump COMP / VOX, a MODFX Compressor / Sidechain Comp / gate ...). Where the build lacks THUNDER_LIVE_CAP_FX_SC the host cannot feed that key,
  // so the song falls back rather than play the effect keyed by nothing. One reason for the song, naming the first slot found (tracks 0..NT-1, then the master).
  if (!(caps & THUNDER_LIVE_CAP_FX_SC)) {
    std::string where; int n = 0;
    auto scan = [&](Json A, const std::string& who) { for (size_t k = 0; k < A.size(); k++) if (fx_slot_sidechain(A.at(k))) { if (!n++) where = who + " effect " + std::to_string(k + 1); } };
    const Json tfx = S.arr("tfx");
    for (size_t t = 0; t < tfx.size() && t < (size_t)kSongNT; t++) scan(tfx.at(t).isArr() ? tfx.at(t) : Json(), "track " + std::to_string(t + 1));
    scan(S.arr("mfx"), "master");
    if (n) add(r, "fx-sidechain", "an effect is keyed by another track or a send (" + where + (n > 1 ? " and " + std::to_string(n - 1) + " more" : "") + "), which this build of the new engine cannot feed");
  }
  // instruments: stretch; KEY FOLLOW with a live transpose on
  { const Json ins = S.arr("insts"); bool stretch = false, kf = false;
    for (size_t i = 0; i < ins.size(); i++) { const Json v = ins.at(i); const int sy = (int)v.num("sync"); if (!stretch && !(caps & THUNDER_LIVE_CAP_STRETCH) && (sy == 2 || sy == 3 || truthy(v.get("sx")))) { add(r, "stretch", "an instrument uses time-stretch (instrument " + std::to_string(i) + ")"); stretch = true; } if (truthy(v.get("kf"))) kf = true; }
    if (ctx.lxpActive && kf && !(caps & THUNDER_LIVE_CAP_LXP)) add(r, "lxp", "live transpose (LXP) is on and the song has key-follow instruments"); }
  // NOTES FROM (nin > 0 on a pump vox / tune / twang / stutter / chop): fx_entry_pump refuses it (kRefNotesFrom), so the slot would be left out and the song play without it. No cap: no build hosts it.
  { std::string where; int n = 0;
    auto scan = [&](Json A, const std::string& who) { for (size_t k = 0; k < A.size(); k++) if (fx_slot_notesfrom(A.at(k))) { if (!n++) where = who + " effect " + std::to_string(k + 1); } };
    const Json tfx = S.arr("tfx");
    for (size_t t = 0; t < tfx.size() && t < (size_t)kSongNT; t++) scan(tfx.at(t).isArr() ? tfx.at(t) : Json(), "track " + std::to_string(t + 1));
    scan(S.arr("mfx"), "master");
    if (n) add(r, "notes-from", "a pump effect takes its notes from a track (" + where + (n > 1 ? " and " + std::to_string(n - 1) + " more" : "") + "), which the new engine does not host"); }
  if (ctx.clockIn && !(caps & THUNDER_LIVE_CAP_CLOCK_FOLLOW)) add(r, "clock-follow", "the page follows an external MIDI clock, which this engine does not");   // n1/clock-follow: the core follows the clock (live.h section 10) where the caps say so
  // kit voices. No kit: no verdict (pending) however clean the song looks (verify-n2 F6); the shell asks again after kit.load.
  if (kitJson.empty()) { r.pending = true; r.ok = false; r.reasons.push_back({"no-kit", "the kit has not been loaded yet, so the pads cannot be judged"}); return r; }
  {
    JsonDoc kd;
    if (kd.parse(kitJson)) {
      const Json voices = kd.root().arr("voices");
      eng_init();
      auto xv = std::make_unique<XengVoice>(); auto ev = std::make_unique<EngVoice>();
      int dryPads = 0, twins = 0;
      for (size_t i = 0; i < voices.size() && i < (size_t)THUNDER_LIVE_PADS; i++) {
        const Json v = voices.at(i);
        if (!v.isObj()) continue;
        const std::string_view eng = v.str("engine");
        char tag[80]; std::snprintf(tag, sizeof tag, "pad %zu", i);
        if (eng == "sf") {   // n1/live-soundfont: the live host plays it (applySfPads) when all of these hold
          SfPadSpec sp; sfSpecOf(v, (int)i, &sp);
          if (!(caps & THUNDER_LIVE_CAP_SF)) add(r, "font", std::string(tag) + " uses a SoundFont");
          else if (!sp.builtIn) { if (!ctx.sf || ctx.sf->isRefused((int)i)) add(r, "font", std::string(tag) + " uses a SoundFont file of your own, which is not in the new engine"); }   // N5: the page sends it (own_fonts.h)
          else if (!ctx.sfGmFont) add(r, "font", std::string(tag) + " uses a SoundFont and this app has no General MIDI font file");
          else if (ctx.sf && ctx.sf->isRefused((int)i)) add(r, "font", std::string(tag) + "'s SoundFont preset does not fit the new engine's memory");
          continue;
        }
        if (eng == "wavesl") {   // n1/waves-live: …waves live plays live (LivePool kind 6) where the caps say so and the kit has the patch it plays; else the whole song goes to the old engine, as before
          if (!(caps & THUNDER_LIVE_CAP_WAVESL)) add(r, "engine", std::string(tag) + " (wavesl) is an instrument the new engine cannot render");
          else if (!kd.root().obj("waves").isObj()) add(r, "engine", std::string(tag) + " (wavesl) plays the waves patch and the kit has none");
          continue;   // (no pad effects: the page gives a live engine none, padFxApplies)
        }
        if (isLxrEngine(eng) && !lxrRegistered) { add(r, "no-lxr", std::string(tag) + " uses the drum module, which this build does not have"); continue; }
        EngRenderOpts o;
        *xv = XengVoice();
        bool renders = false;
        if (xeng_voice_from_json(*xv, v, v.arr("fx"))) renders = xeng_render_bound(*xv, o) > 0;
        else if (xv->kind == XKind::None) { *ev = EngVoice(); renders = eng_voice_from_json(*ev, v, v.arr("layers"), v.arr("fx")) && eng_render_bound(*ev, o) > 0; }
        if (!renders) { add(r, "engine", std::string(tag) + " (" + std::string(eng.empty() ? "layers" : eng) + ") is an instrument the new engine cannot render"); continue; }
        bool psLive = false; psyn_kind_of_key(eng.data(), eng.size(), &psLive);   // U33: the pump synths' live twins (pmonol ...; the rendered ones, pmono ..., are the engine itself)
        const int lk = eng == "bass" ? 1 : eng == "vox" ? 2 : eng == "acid" ? 3 : eng == "mach" ? 4 : 0;   // THUNDER_RENDER_LIVE_x
        if ((psLive && !(caps & THUNDER_LIVE_CAP_PSYN)) || (lk && !(caps & (1u << (4 + lk))))) twins++;   // bass / vox / acid / mach play live where the build has them (CAP_ENGINES bit 4 + kind); the pump synths' live twins where it has CAP_PSYN (step C: the pump library)
        // a pad effect counts only where the page applies it (engFx: padFxApplies) and only when the core build does not host it (Kind::Other: today every type the library does not have; after the pad-effects unit, #314,
        // its types are Kind::Lib and only a type nobody knows stays Other): the check needs no change when #314 lands.
        const Json fx = padFxApplies(eng) ? v.arr("fx") : Json();
        for (size_t k = 0; k < fx.size(); k++) { EngFx f; eng_fx_from_json(f, fx.at(k)); if (f.kind == EngFx::Kind::Other && f.on) { dryPads++; if (dryPads <= 8) add(r, "pad-effect", std::string(tag) + " has a pad effect the new engine does not have"); else r.ok = false; break; } }
      }
      if (twins > 0) r.warns.push_back(std::to_string(twins) + (twins == 1 ? " pad plays" : " pads play") + " its rendered twin (that live engine is not in the new engine yet)");
    } else add(r, "unreadable", "the kit could not be read");
  }
  return r;
}

}  // namespace tpa
