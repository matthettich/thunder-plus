// N2 H1a: see pad_filler.h.
#include "pad_filler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>

#include "engine/engine.h"
#include "engine/engine_json.h"
#include "engine/sample_b64.h"
#include "engine/xeng.h"
#include "render/live_cfg.h"   // n1/waves-live-edits: live_waves_set_params
#include "rt/json.h"
#include "song/song.h"   // n1/live-pad-masks: livePadTracks reads the song as the core does
#include "waves/waves.h"

namespace tpa {

std::string_view extractMember(std::string_view s, std::string_view key) {
  size_t i = 0; const size_t n = s.size();
  auto ws = [&] { while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++; };
  // skips one JSON string starting at s[i] == '"'; returns its raw content range
  auto str = [&](size_t* b, size_t* e) -> bool {
    if (i >= n || s[i] != '"') return false;
    *b = ++i;
    while (i < n && s[i] != '"') { if (s[i] == '\\') i++; i++; }
    if (i >= n) return false;
    *e = i++; return true;
  };
  // skips one value (string, object, array or scalar) starting at s[i]; returns its range
  auto value = [&](size_t* b, size_t* e) -> bool {
    ws(); *b = i;
    if (i >= n) return false;
    if (s[i] == '"') { size_t x, y; if (!str(&x, &y)) return false; *e = i; return true; }
    if (s[i] == '{' || s[i] == '[') {
      int depth = 0;
      while (i < n) {
        const char c = s[i];
        if (c == '"') { size_t x, y; if (!str(&x, &y)) return false; continue; }
        if (c == '{' || c == '[') depth++;
        else if (c == '}' || c == ']') { depth--; if (depth == 0) { i++; *e = i; return true; } }
        i++;
      }
      return false;
    }
    while (i < n && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n' && s[i] != '\r' && s[i] != '\t') i++;
    *e = i; return *e > *b;
  };
  ws();
  if (i >= n || s[i] != '{') return {};
  i++;
  std::string_view found;
  for (;;) {
    ws();
    if (i < n && s[i] == '}') break;
    size_t kb, ke; if (!str(&kb, &ke)) return {};
    ws(); if (i >= n || s[i] != ':') return {}; i++;
    size_t vb, ve; if (!value(&vb, &ve)) return {};
    if (s.substr(kb, ke - kb) == key) found = s.substr(vb, ve - vb);   // the last of equal keys, as the core's Json::get
    ws();
    if (i < n && s[i] == ',') { i++; continue; }
    break;
  }
  return found;
}

PadSet::~PadSet() { for (auto& p : pads) if (p.block) { thunder_live_free(p.block); p.block = nullptr; } }

double relOfVoice(thunder::Json V) {
  if (!V.isObj()) return 0.03;
  const std::string_view eng = V.str("engine");
  const bool layersV = eng.empty() || eng == "layers";
  const bool bass = eng == "bass", vox = eng == "vox", blip = eng == "blip", xeng = !layersV && !bass && !vox && !blip;
  thunder::Json own;
  if (bass) own = V.obj("bass"); else if (vox) own = V.obj("vox"); else if (xeng && eng != "sf") own = V.obj(eng);
  if (own.isObj() && own.get("rel").isNum()) {
    const double rel = own.num("rel");
    return eng == "chip" ? std::fmax(1, rel * 1000 / 60) / 1000 : std::fmax(1, rel) / 1000;
  }
  double r = 0;
  const thunder::Json L = V.arr("layers");
  for (size_t i = 0; i < L.size(); i++) { const thunder::Json l = L.at(i); if (l.boolean("on", false) && l.num("level") > 0 && l.str("mode") == "ADSR") r = std::fmax(r, l.num("rel")); }
  if (blip || xeng) return std::fmax(30, r) / 1000;
  if (V.boolean("gAmpOn") && V.str("gMode") == "ADSR") { const double g = V.num("gRel"); return std::fmax(1, g != 0 ? g : 1) / 1000; }
  return (r > 0 ? std::fmax(1, r) : 30) / 1000;
}

namespace {
bool slotsPerTrack(TrackSlots ts, size_t voices) { return ts == TrackSlots::Guess ? voices > 16 : ts == TrackSlots::On; }   // GUESS: index.html:20438 sets vtrk for a loaded project with more than 16 voices
}

bool kitEntryOf(thunder::Json kit, size_t slot, int* choke, bool* syn, double* rel, TrackSlots ts) {
  const thunder::Json voices = kit.arr("voices");
  const thunder::Json v = voices.at(slot);
  if (!v.isObj()) return false;
  const bool vtrk = slotsPerTrack(ts, voices.size());
  const thunder::Json held = kit.arr("held");
  const bool s = (!vtrk && held.isArr() && held.at(slot).isBool()) ? held.at(slot).asBool() : slot >= 8;
  *choke = (int)v.num("choke"); *syn = s; *rel = s ? std::fmin(60.0, relOfVoice(v)) : 0;
  return true;
}

// The page's rule (index.html: engFx, "Pad effects run on Layers and on every engine that always plays its render"): dry are Bass and Voice (renderVoice returns before padFx) and every engine of the XENG table with
// live:true (acid, mach, wavesl) AND the pump synths' live twins (pump/synth/pump-synth-engine.js: LIVE, which PsynCore.xeng() enters with live:true). A TABLE, kept by hand: test_android_live_engine.cpp reads index.html
// and the pump file and fails when they drift (verify-n2 F14). (Step C: the twins now PLAY live (liveKindOf); they stay here because the page gives a live engine no pad effects, whether it plays live or its render.)
bool padFxApplies(std::string_view e) {
  static const char* const dry[] = {"bass", "vox", "acid", "mach", "wavesl", "pmonol", "ppolyl", "pcoill", "porbitl", "pfoldl", "pglossl", "ptractl", "pstrikel", "pboingl", "pfreezel", "pwobl", "plifel", "px0xl", "pacidl", "pkitl", "pmodall", "pphasel", "pprisml", "pvectorl", "pzipl", "pbreakl"};
  for (const char* d : dry) if (e == d) return false;
  return true;
}

namespace {

int dryFx(thunder::Json fx) {   // pad effects the core does not host (Kind::Other) that are switched on
  int n = 0;
  for (size_t i = 0; i < fx.size(); i++) { thunder::EngFx f; thunder::eng_fx_from_json(f, fx.at(i)); if (f.kind == thunder::EngFx::Kind::Other && f.on) n++; }
  return n;
}

}  // namespace

int liveKindOf(std::string_view e) {
  if (e == "bass") return THUNDER_RENDER_LIVE_BASS;
  if (e == "vox") return THUNDER_RENDER_LIVE_VOX;
  if (e == "acid") return THUNDER_RENDER_LIVE_ACID;
  if (e == "mach") return THUNDER_RENDER_LIVE_MACH;
  if (e == "wavesl") return THUNDER_RENDER_LIVE_WAVES;   // n1/waves-live: played live when the kit has a waves patch (renderSlot adds it to the voice; without one there is nothing to play)
  bool live = false;   // step C: the pump synths' live twins (pmonol ... pbreakl; the rendered keys pmono ... are not live engines). Refused where the build has no pump library: the pad keeps its twin
  if (thunder::psyn_kind_of_key(e.data(), e.size(), &live) && live) return THUNDER_RENDER_LIVE_PSYN;
  return 0;
}

int liveVoiceText(thunder::Json voice, thunder::Json waves, std::string* out) {
  out->clear();
  const int lk = liveKindOf(voice.str("engine"));
  if (!lk || (lk == THUNDER_RENDER_LIVE_WAVES && !waves.isObj())) return 0;
  thunder::json_write(voice, *out);
  if (lk == THUNDER_RENDER_LIVE_WAVES && !out->empty() && out->back() == '}') { out->pop_back(); if (out->size() > 1) *out += ','; *out += "\"waves\":"; thunder::json_write(waves, *out); *out += '}'; }   // (a "waves" the voice had itself comes first: the last of equal keys wins)
  return lk;
}

int dryLiveVoice(const std::string& voiceJson, const std::string& wavesJson, std::string* out) {
  out->clear();
  thunder::JsonDoc vd, wd; thunder::Json waves;
  if (!vd.parse(voiceJson) || !vd.root().isObj()) return 0;
  if (!wavesJson.empty() && wd.parse(wavesJson)) waves = wd.root();
  return liveVoiceText(vd.root(), waves, out);
}

int dryLiveApply(thunder_live* L, int pad, bool hadVoice, int kind, const std::string& voice, double bpm, DryLiveRes* res) {
  int rc = kind ? thunder_live_dry_pad_live(L, pad, kind, (const uint8_t*)voice.data(), voice.size(), bpm) : thunder_live_dry_pad_clear(L, pad);
  if (!kind && hadVoice && rc != THUNDER_LIVE_E_BUSY) rc = -1;   // (busy: the caller asks again, the old engine is still there)
  const int n = thunder_live_dry_pads(L, res->pads, THUNDER_LIVE_DRY_LIVE_PADS);
  res->n = n < 0 ? 0 : n > THUNDER_LIVE_DRY_LIVE_PADS ? THUNDER_LIVE_DRY_LIVE_PADS : n;
  return rc;
}

std::string dryLiveEvent(int pad, int rc, const DryLiveRes& res) {
  std::string s = "{\"t\":\"dry.live\",\"pad\":" + std::to_string(pad) + ",\"rc\":" + std::to_string(rc) + ",\"pads\":[";
  for (int i = 0; i < res.n; i++) { if (i) s += ','; s += std::to_string(res.pads[i]); }
  return s + "]}";
}

// ---- n1/live-pad-masks (see pad_filler.h; NEEDS FABLE REVIEW) ---------------------------------------------------------------------------------------------------------------------------------------------------
bool livePadTracks(std::string_view songJson, const LivePlayCtx& play, bool vtrk, uint64_t out[THUNDER_LIVE_PADS]) {
  using namespace thunder;
  for (int p = 0; p < THUNDER_LIVE_PADS; p++) out[p] = 0;
  std::unique_ptr<Song> S(new (std::nothrow) Song());
  if (!S) return false;
  try {
    JsonError je;
    if (!S->load(songJson.data(), songJson.size(), &je, /*pageS: as LiveHost::songPublish*/ true)) return false;
    constexpr int kIns = 7, kIc = 5, kNpad = 8, kW = THUNDER_LIVE_PADS / 64;   // seq.cpp: FXC index of INS, the instrument column, NPAD (vtrk: track t plays pad 8 + t)
    const int nis = std::min(kNI, std::max(16, S->ni ? S->ni : 16));   // seq.cpp NIs_ (an INS value is clamped into it)
    // pads[i]: the pads instrument i can sound (Seq::instOf: a part's insts[i] || its insts[0] || S.insts[i] || S.insts[0], for no part and for every part)
    std::vector<uint64_t> pads((size_t)kNI * kW, 0);
    auto addPad = [&](int i, double pd) { if (pd == pd && pd >= 0 && pd < THUNDER_LIVE_PADS && pd == (double)(int)pd) { const int q = (int)pd; pads[(size_t)i * kW + (size_t)(q >> 6)] |= (uint64_t)1 << (q & 63); } };
    auto present = [](Json I) { return I.isObj(); };   // (a part's instrument is truthy: the page's makeSeq; anything a song holds there is an object or null)
    auto padOf = [](Json I) { const Json v = I.get("pad"); return v.missing() ? std::nan("") : song_js_plus(v); };
    for (int i = 0; i < kNI; i++) {
      addPad(i, S->instMissing[i] ? S->insts[0].pad : S->insts[i].pad);
      const Json P = S->parts;
      for (size_t k = 0; k < P.size(); k++) {
        const Json part = P.at(k); if (!part.isObj()) continue;
        const Json in = part.get("insts");
        if ((size_t)i < in.size() && present(in.at((size_t)i))) addPad(i, padOf(in.at((size_t)i)));
        else if (in.size() > 0 && present(in.at(0))) addPad(i, padOf(in.at(0)));
      }
    }
    // One phrase: the instruments its note rows can play (inst[]); *note: it has a note; *bare: a note row with neither an instrument nor an INS (it plays the track's running instrument, T.inst).
    auto scanPhrase = [&](int pid, bool* inst, bool* note, bool* bare) {
      const int16_t* ph = S->phrase(pid); if (!ph) return;
      for (int y = 0; y < kPhraseRows; y++) {   // every stored row (a superset of plen: GTO / HOP stay inside the phrase)
        const int16_t* r = ph + (size_t)y * kRW;
        bool n = false; for (int c = 0; c < 4; c++) if (r[c] >= 0 && r[c] < 120) n = true;
        bool own = false;
        if (r[kIc] >= 0) { inst[std::min((int)r[kIc], kNI - 1)] = true; own = true; }
        for (int k = kFX0; k + 1 < kRW; k += 2) if (r[k] == kIns) { inst[std::min(std::max(0, (int)r[k + 1]), nis - 1)] = true; own = true; }
        if (n) { *note = true; if (!own) *bare = true; }
      }
    };
    auto scanChain = [&](int cid, bool* inst, bool* note, bool* bare) { const int16_t* ch = S->chain(cid); if (!ch) return; for (int cr = 0; cr < kChainRows; cr++) scanPhrase(ch[cr * 2], inst, note, bare); };
    for (int t = 0; t < kSongNT; t++) {
      bool inst[kNI] = {}; bool note = false, bare = false;
      int last = -1; for (int y = 0; y < kSongRows; y++) { const int c = S->cell(y, t); if (c >= 0 && c != last) scanChain(c, inst, &note, &bare); last = c; }   // the track's column (song mode, and the next song-mode play)
      if (play.mode != THUNDER_LIVE_MODE_SONG && play.track == t) {   // a section / phrase play steps only its own track
        if (play.mode == THUNDER_LIVE_MODE_SECT) scanChain(play.sect, inst, &note, &bare);
        else if (play.mode == THUNDER_LIVE_MODE_PHRASE) scanPhrase(play.phrase, inst, &note, &bare);
      }
      if (!note) continue;
      if (vtrk) { if (kNpad + t < THUNDER_LIVE_PADS) out[kNpad + t] |= (uint64_t)1 << t; continue; }   // voice per track: every note of t plays pad 8 + t (seq.cpp ev.pad)
      if (bare) inst[0] = true;   // T.inst starts at instrument 0 (and otherwise holds one of the instruments above)
      for (int i = 0; i < kNI; i++) if (inst[i]) for (int w = 0; w < kW; w++) { uint64_t m = pads[(size_t)i * kW + (size_t)w]; while (m) { int b = 0; while (!((m >> b) & 1u)) b++;   /* trailing zeros, portable: MSVC has no __builtin_ctzll */ m &= m - 1; out[w * 64 + b] |= (uint64_t)1 << t; } }
    }
    return true;
  } catch (...) { for (int p = 0; p < THUNDER_LIVE_PADS; p++) out[p] = 0; return false; }
}

bool liveVarsVtrk(std::string_view vars) {
  if (vars.empty()) return false;   // (no vars: SeqVars' default, vtrk off)
  thunder::JsonDoc d; if (!d.parse(vars) || !d.root().isObj()) return true;   // (unreadable: the core refuses the publish; the safe side meanwhile)
  const thunder::Json v = d.root().get("vtrk");
  if (v.missing()) return false;
  return v.isBool() ? v.asBool() : v.isNum() ? (v.asNum() != 0 && v.asNum() == v.asNum()) : v.isStr() ? !v.asStr().empty() : v.isObj() || v.isArr();   // the JS's truthiness (seq.cpp SeqVars::load)
}

uint64_t liveMaskFor(const LiveMaskState& st, int slot, bool playing) {
  if (slot < 0 || slot >= THUNDER_LIVE_PADS || !st.known) return 0;   // no song yet: all 33 tracks (as before)
  uint64_t m = st.need[slot] & kLiveAllTracks;
  if (playing && st.live[slot]) { const uint64_t c = st.cur[slot]; if (c == 0) return 0; if (c != THUNDER_RENDER_LIVE_NO_TRACKS) m |= c; }   // while playing: never narrower
  return m ? m : THUNDER_RENDER_LIVE_NO_TRACKS;
}

namespace {
bool livePlaying(thunder_live* L) { thunder_live_stats s; std::memset(&s, 0, sizeof s); s.size = (uint32_t)sizeof s; if (thunder_live_stats_get(L, &s) != 0) return true; return s.state != THUNDER_LIVE_STATE_IDLE; }   // (unknown: as playing, the safe side)
void maskOwner(thunder_live* L, LiveMaskState& st) {
  if (st.owner == (const void*)L) return;
  st.owner = L; st.known = false; st.song.reset(); st.play = LivePlayCtx();
  for (int p = 0; p < THUNDER_LIVE_PADS; p++) { st.need[p] = 0; st.live[p] = false; st.cur[p] = 0; }
}
// Hands the state's masks to the core in one call. While playing a refused widen is tried once more with the song's own tracks only (dropping what an earlier widen kept).
int applyMasks(thunder_live* L, LiveMaskState& st) {
  if (!st.known) return 0;
  const bool playing = livePlaying(L);
  uint64_t m[THUNDER_LIVE_PADS]; bool change = false;
  for (int p = 0; p < THUNDER_LIVE_PADS; p++) { m[p] = st.live[p] ? liveMaskFor(st, p, playing) : 0; if (st.live[p] && m[p] != st.cur[p]) change = true; }
  if (!change) return 0;
  int r = thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS);
  if (r == THUNDER_LIVE_E_LIMIT && playing) {
    st.refused.fetch_add(1, std::memory_order_relaxed);
    for (int p = 0; p < THUNDER_LIVE_PADS; p++) m[p] = st.live[p] ? liveMaskFor(st, p, false) : 0;
    r = thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS);
  }
  if (r == 0) { for (int p = 0; p < THUNDER_LIVE_PADS; p++) if (st.live[p]) st.cur[p] = m[p]; st.widens.fetch_add(1, std::memory_order_relaxed); }
  else if (r == THUNDER_LIVE_E_LIMIT) st.refused.fetch_add(1, std::memory_order_relaxed);
  return r;
}
int padLiveMasked(thunder_live* L, const LivePad& p, LiveMaskState* st) {
  if (!st) return thunder_live_pad_live(L, p.slot, p.kind, (const uint8_t*)p.json.data(), p.json.size(), nullptr);
  maskOwner(L, *st);
  thunder_render_live_params prm; std::memset(&prm, 0, sizeof prm); prm.size = (uint32_t)sizeof prm;
  prm.track_mask = liveMaskFor(*st, p.slot, livePlaying(L));
  const int r = thunder_live_pad_live(L, p.slot, p.kind, (const uint8_t*)p.json.data(), p.json.size(), &prm);
  if (r == 0) { st->live[p.slot] = true; st->cur[p.slot] = prm.track_mask; }
  return r;
}
void liveGone(LiveMaskState* st, int slot) { if (st) { st->live[slot] = false; st->cur[slot] = 0; } }
}  // namespace

std::shared_ptr<std::vector<uint64_t>> liveSongNeed(std::string_view song, bool vtrk) {
  auto v = std::make_shared<std::vector<uint64_t>>((size_t)THUNDER_LIVE_PADS, 0);
  if (!livePadTracks(song, LivePlayCtx(), vtrk, v->data())) return nullptr;
  return v;
}

int liveMasksSong(thunder_live* L, LiveMaskState& st, std::shared_ptr<const std::string> songJson, const uint64_t* songNeed, bool vtrk, bool apply) {
  maskOwner(L, st);
  if (!songJson) return 0;
  uint64_t need[THUNDER_LIVE_PADS];
  if (songNeed && st.play == LivePlayCtx()) std::memcpy(need, songNeed, sizeof need);
  else if (!livePadTracks(*songJson, st.play, vtrk, need)) return 0;   // (unreadable: the core refused it too; the masks stay)
  st.song = std::move(songJson); st.vtrk = vtrk; std::memcpy(st.need, need, sizeof need); st.known = true;
  return apply ? applyMasks(L, st) : 0;
}

int liveMasksPlay(thunder_live* L, LiveMaskState& st, int mode, int track, int sect, int phrase) {
  maskOwner(L, st);
  LivePlayCtx c; c.mode = mode; c.track = track; c.sect = sect; c.phrase = phrase;
  if (mode == THUNDER_LIVE_MODE_SONG) c = LivePlayCtx();
  if (c == st.play) return 0;
  st.play = c;
  if (!st.song) return 0;
  uint64_t need[THUNDER_LIVE_PADS];
  if (!livePadTracks(*st.song, st.play, st.vtrk, need)) return 0;
  std::memcpy(st.need, need, sizeof need); st.known = true;
  return applyMasks(L, st);
}

int applyLivePads(thunder_live* L, const PadSet& ps, std::vector<int>* refused, LiveMaskState* masks) {
  bool want[THUNDER_LIVE_PADS] = {}; int n = 0;
  for (const LivePad& p : ps.live) {
    if (p.slot < 0 || p.slot >= THUNDER_LIVE_PADS) continue;
    const int r = padLiveMasked(L, p, masks);
    if (r == 0) { want[p.slot] = true; n++; } else if (refused) refused->push_back(p.slot);
  }
  for (int s = 0; s < THUNDER_LIVE_PADS; s++) if (!want[s]) { thunder_live_pad_live_clear(L, s); liveGone(masks, s); }   // (0 where the slot had no live pad: nothing rebuilt)
  return n;
}

namespace {

// What one pass over a kit's voices shares: the kit's own members and the (large, heap) engine objects, reused from voice to voice.
struct RenderCtx {
  thunder::Json voices, held, waves; bool vtrk = false;   // waves (n1/waves-live): the kit's waves patch (kit.waves), the song's one patch every …waves live pad plays
  double bpm = 120, lpb = 4, sr = 0;
  std::unique_ptr<thunder::XengVoice> xv = std::make_unique<thunder::XengVoice>();
  std::unique_ptr<thunder::EngVoice> ev = std::make_unique<thunder::EngVoice>();
  std::vector<float> buf, bufR;
  bool isSyn(size_t i) const { if (!vtrk && held.isArr() && held.at(i).isBool()) return held.at(i).asBool(); return i >= 8; }   // index.html:4924, NPAD = 8
};

bool openKit(thunder::JsonDoc& doc, std::string_view kitJson, RenderCtx* c, double bpm, double lpb, double sr, TrackSlots ts) {
  if (!doc.parse(kitJson)) return false;
  const thunder::Json kit = doc.root(); c->voices = kit.arr("voices");
  if (!kit.isObj() || !c->voices.isArr()) return false;
  c->vtrk = slotsPerTrack(ts, c->voices.size());
  c->held = kit.arr("held"); c->waves = kit.obj("waves");
  c->bpm = bpm; c->lpb = lpb; c->sr = sr;
  thunder::eng_init();
  return true;
}

// SAMPLE LAYERS (sample, grains, pwm): the sound saved in the kit, decoded and attached as the page's smpFromJSON gives it to renderVoice. The layers point into `smp`, which must outlive the render.
// A sample that is refused, or is only a reference, leaves its layer without one (silent; pwm: the built-in cymbal) and a note. -> true: some sounding layer is stereo (renderVoice's test for .r).
bool attachSamples(thunder::EngVoice& V, thunder::Json layers, std::vector<thunder::SavedSample>& smp, const char* tag, PadSet* out) {
  using namespace thunder;
  bool stereo = false; size_t total = 0;
  smp.resize(layers.size());   // (at most kEngLayers: eng_voice_from_json has refused more)
  for (size_t i = 0; i < layers.size(); i++) {
    EngLayer& L = V.layers[i];
    if (!(L.on && L.level > 0 && (L.type == LType::Sample || L.type == LType::Grains || L.type == LType::Pwm))) continue;
    const Json sm = layers.at(i).get("sample");
    SavedSample& s = smp[i];
    const char* e = saved_sample_read(sm, s);
    // one pad holds at most one longest stereo sample's worth, however many layers carry it
    if (!e && (total += s.l.size() + s.r.size()) > 2 * kMaxSampleFrames) { s = SavedSample(); e = "too long"; }
    if (!e && s.l.empty() && sm.isObj() && !sm.str("ref").empty()) e = "kept by reference only, not in the file";
    if (e) { out->notes.push_back(std::string(tag) + ": layer " + std::to_string(i + 1) + " sample refused (" + e + ")"); continue; }
    if (s.l.empty()) continue;
    L.u23.smp = s.l.data(); L.u23.smpLen = s.l.size(); L.u23.smpSr = s.sr;
    if (!s.r.empty()) stereo = true;
  }
  return stereo;
}

// Voice i of the kit: its live-engine entry (out->live) and its rendered twin (out->pads), or a note and a count in out->skipped.
void renderSlot(RenderCtx& c, size_t i, PadSet* out) {
  using namespace thunder;
  const Json v = c.voices.at(i);
  if (!v.isObj()) return;
  char tag[64]; std::snprintf(tag, sizeof tag, "pad %zu (%.*s)", i, (int)v.str("name").size(), v.str("name").data());
  const bool syn = c.isSyn(i);
  { SfPadSpec sp; if (sfSpecOf(v, (int)i, &sp)) { sp.choke = (int)v.num("choke"); sp.syn = syn; sp.rel = syn ? std::fmin(60.0, relOfVoice(v)) : 0; out->sf.push_back(std::move(sp)); return; } }   // n1/live-soundfont: played live from the font (applySfPads), no twin
  const int lk = liveKindOf(v.str("engine"));
  if (lk == THUNDER_RENDER_LIVE_WAVES) {   // n1/waves-live: the voice with the kit's patch as its member "waves" (render.h THUNDER_RENDER_LIVE_WAVES), and its twin: the page's wavesLiveRender (one note held for `len`, or half a second)
    if (!c.waves.isObj()) { out->skipped++; out->notes.push_back(std::string(tag) + ": waves live with no waves patch in the kit, left empty"); return; }
    LivePad lp; lp.slot = (int)i; lp.kind = lk; liveVoiceText(v, c.waves, &lp.json);
    out->live.push_back(std::move(lp));
    const Json P = v.obj("wavesl"); auto num = [](Json o, const char* k, double d) { const double x = o.num(k, d); return std::isfinite(x) ? x : d; };
    waves::WavesLiveRenderArgs a; a.bus = (int)num(P, "bus", 1); a.vel = num(P, "vel", 100); a.tune = num(v, "tune", 0); a.level = num(v, "level", 0); a.drive = num(v, "drive", 0);
    a.hold = syn ? num(v, "len", 0) : 0; a.bpm = c.bpm > 0 ? c.bpm : 120; a.sr = c.sr;
    const std::vector<float> w = waves::waves_live_render(c.waves, a);
    float* b = w.size() > 1 ? thunder_live_alloc((int64_t)w.size()) : nullptr;
    if (!b) { out->skipped++; out->notes.push_back(std::string(tag) + (w.size() > 1 ? ": out of memory" : ": the waves patch did not render")); return; }
    std::memcpy(b, w.data(), sizeof(float) * w.size());
    RenderedPad p; p.slot = (int)i; p.block = b; p.frames = (int64_t)w.size(); p.choke = (int)v.num("choke"); p.syn = syn; p.rel = syn ? std::fmin(60.0, relOfVoice(v)) : 0;
    out->pads.push_back(p);
    return;
  }
  // N5: `noFile` (the page's mark, ncPadApi): the voice plays a File sound of its own (Freeze, Zip, Prism, Break) which is not in this text. Its live engine would sound without it, so the pad has none: the page's render of it, which has the sound, plays.
  if (lk && v.num("noFile") == 0) { LivePad lp; lp.slot = (int)i; lp.kind = lk; liveVoiceText(v, c.waves, &lp.json); out->live.push_back(std::move(lp)); }   // the live engine (applyLivePads); the twin is still rendered below
  EngRenderOpts o; o.sr = c.sr; o.bpm = c.bpm > 0 ? c.bpm : 120; o.hold = syn ? v.num("len") : 0;
  size_t n = 0; int st = kEngUnsupported; bool stereo = false;
  std::vector<float>& buf = c.buf;
  *c.xv = XengVoice();
  const bool isXeng = xeng_voice_from_json(*c.xv, v, v.arr("fx"));
  if (c.xv->psynFileErr) out->notes.push_back(std::string(tag) + ": File sound refused (" + c.xv->psynFileErr + ")");
  if (isXeng) {
    const size_t bound = xeng_render_bound(*c.xv, o);
    if (bound) {
      buf.assign(bound, 0.f);
      if (c.xv->kind == XKind::Psyn || c.xv->kind == XKind::Bass) { c.bufR.assign(bound, 0.f); st = xeng_render_voice_st(*c.xv, o, buf.data(), c.bufR.data(), buf.size(), &n, &stereo); }   // web build 834: a pump synth keeps its stereo image
      else st = xeng_render_voice(*c.xv, o, buf.data(), buf.size(), &n);
    }
  } else if (c.xv->kind == XKind::None) {
    *c.ev = EngVoice();
    if (eng_voice_from_json(*c.ev, v, v.arr("layers"), v.arr("fx"))) {
      double hold = o.hold; eng_env_lines_fit(*c.ev, &hold, o.bpm, c.lpb > 0 ? c.lpb : 4); o.hold = hold;
      std::vector<SavedSample> smp;
      const bool two = attachSamples(*c.ev, v.arr("layers"), smp, tag, out);
      const size_t bound = eng_render_bound(*c.ev, o);
      if (bound) { buf.assign(bound, 0.f); st = eng_render_voice(*c.ev, o, buf.data(), buf.size(), &n); }
      if (two && st == kEngOk && n <= buf.size()) {   // STEREO SAMPLES (index.html renderVoice): the voice again with each right channel in place of the left; the shorter side is zero-padded
        for (size_t k = 0; k < smp.size(); k++) if (!smp[k].r.empty()) { c.ev->layers[k].u23.smp = smp[k].r.data(); c.ev->layers[k].u23.smpLen = smp[k].r.size(); }
        const size_t boundR = eng_render_bound(*c.ev, o); size_t nR = 0;
        c.bufR.assign(boundR, 0.f); st = boundR ? eng_render_voice(*c.ev, o, c.bufR.data(), c.bufR.size(), &nR) : kEngUnsupported;
        if (st == kEngOk && nR <= c.bufR.size()) {
          const size_t m = n > nR ? n : nR;
          buf.resize(n); buf.resize(m, 0.f); c.bufR.resize(nR); c.bufR.resize(m, 0.f);
          n = m; stereo = true;
        } else if (st == kEngOk) st = kEngUnsupported;
      }
    }
  }
  if (st != kEngOk || n == 0 || n > buf.size()) { out->skipped++; out->notes.push_back(std::string(tag) + ": not rendered by the core (status " + std::to_string(st) + ")"); return; }
  bool finite = true; for (size_t k = 0; k < n; k++) if (!std::isfinite(buf[k]) || (stereo && !std::isfinite(c.bufR[k]))) { finite = false; break; }
  if (!finite) { out->skipped++; out->notes.push_back(std::string(tag) + ": render has a non-finite sample, left empty"); return; }
  float* b = thunder_live_alloc((int64_t)n * (stereo ? 2 : 1));
  if (!b) { out->skipped++; out->notes.push_back(std::string(tag) + ": out of memory"); return; }
  std::memcpy(b, buf.data(), sizeof(float) * n);
  if (stereo) std::memcpy(b + n, c.bufR.data(), sizeof(float) * n);   // all of L, then all of R (thunder_live_pad_take stereo = 1)
  RenderedPad p; p.slot = (int)i; p.block = b; p.stereo = stereo ? 1 : 0; p.frames = (int64_t)n; p.choke = (int)v.num("choke"); p.syn = syn; p.rel = syn ? std::fmin(60.0, relOfVoice(v)) : 0;
  out->pads.push_back(p);
  if (padFxApplies(v.str("engine")) && dryFx(v.arr("fx")) > 0) { out->dry++; out->notes.push_back(std::string(tag) + ": rendered without a pad effect the core does not have"); }
}

void jsonKey(std::string_view k, std::string& out) {
  out += '"';
  for (const char ch : k) {
    if (ch == '"' || ch == '\\') { out += '\\'; out += ch; }
    else if ((unsigned char)ch < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", (unsigned)(unsigned char)ch); out += b; }
    else out += ch;
  }
  out += '"';
}

}  // namespace

bool renderPads(std::string_view kitJson, double bpm, double lpb, double sr, PadSet* out, TrackSlots ts) {
  const auto t0 = std::chrono::steady_clock::now();
  thunder::JsonDoc doc; RenderCtx c;
  if (!openKit(doc, kitJson, &c, bpm, lpb, sr, ts)) return false;
  const size_t cnt = c.voices.size() < (size_t)THUNDER_LIVE_PADS ? c.voices.size() : (size_t)THUNDER_LIVE_PADS;
  for (size_t i = 0; i < cnt; i++) renderSlot(c, i, out);
  out->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return true;
}

bool renderOnePad(std::string_view kitJson, size_t slot, double bpm, double lpb, double sr, PadSet* out, TrackSlots ts) {
  const auto t0 = std::chrono::steady_clock::now();
  thunder::JsonDoc doc; RenderCtx c;
  if (!openKit(doc, kitJson, &c, bpm, lpb, sr, ts)) return false;
  if (slot >= (size_t)THUNDER_LIVE_PADS || slot >= c.voices.size() || !c.voices.at(slot).isObj()) return false;
  renderSlot(c, slot, out);
  out->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return true;
}

void renderKindChange(std::string_view kitJson, double bpm, double lpb, double sr, bool vtrk, KindChange* out) {
  thunder::JsonDoc doc; RenderCtx c;
  if (!openKit(doc, kitJson, &c, bpm, lpb, sr, vtrk ? TrackSlots::On : TrackSlots::Off)) return;
  for (size_t i = 0; i < c.voices.size() && i < (size_t)THUNDER_LIVE_PADS; i++) {
    if (!c.voices.at(i).isObj() || !c.held.isArr() || !c.held.at(i).isBool() || c.held.at(i).asBool() == (i >= 8)) continue;
    out->slots.push_back((int)i);
    renderSlot(c, i, &out->ps);
  }
}

int applyKindChange(thunder_live* L, thunder::Json kit, KindChange& kc, const KitSlotState& st, double sr) {
  if (kc.slots.empty()) return 0;
  for (auto& p : kc.ps.pads) {
    if (!p.block || st.page[p.slot]) continue;
    const int r = thunder_live_pad_take(L, p.slot, p.block, p.stereo, p.frames, sr);
    if (r == 0) p.block = nullptr; else if (r == THUNDER_LIVE_E_BUSY) return r;
  }
  for (int s : kc.slots) {
    int choke = 0; bool syn = false; double rel = 0;
    if (!kitEntryOf(kit, (size_t)s, &choke, &syn, &rel, st.vtrk ? TrackSlots::On : TrackSlots::Off)) continue;
    const int r = thunder_live_pad_kit(L, s, choke, syn ? 1 : 0, rel); if (r) return r;
  }
  return thunder_live_pads_publish(L);
}

bool kitWithVoice(std::string_view kitJson, size_t slot, std::string_view voiceJson, std::string* out) {
  thunder::JsonDoc kd, vd;
  if (!kd.parse(kitJson) || !vd.parse(voiceJson)) return false;
  const thunder::Json kit = kd.root(), voices = kit.arr("voices");
  if (!kit.isObj() || !voices.isArr() || slot >= voices.size() || !voices.at(slot).isObj() || !vd.root().isObj()) return false;
  std::string s; s.reserve(kitJson.size() + voiceJson.size());
  s += '{';
  for (size_t m = 0; m < kit.size(); m++) {
    if (m) s += ',';
    jsonKey(kit.keyAt(m), s); s += ':';
    const thunder::Json val = kit.valAt(m);
    if (val == voices && kit.keyAt(m) == "voices") {   // (the last of duplicate keys is the one get() answers with; a kit from JSON.stringify has none)
      s += '[';
      for (size_t i = 0; i < voices.size(); i++) { if (i) s += ','; if (i == slot) s.append(voiceJson); else thunder::json_write(voices.at(i), s); }
      s += ']';
    } else thunder::json_write(val, s);
  }
  s += '}';
  *out = std::move(s);
  return true;
}

// ---- n1/waves-live-edits ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
bool kitWithWavesEdit(std::string_view kitJson, std::string_view edJson, std::string_view docJson, std::string* out) {
  thunder::JsonDoc kd, ed;
  if (!kd.parse(kitJson) || !ed.parse(edJson)) return false;
  const thunder::Json kit = kd.root(), W = kit.obj("waves"), E = ed.root();
  if (!kit.isObj() || !W.isObj() || !E.isObj()) return false;
  std::vector<thunder::WavesDocParam> ps; bool structural = false;
  if (!thunder::live_waves_edit_read(E, (size_t)THUNDER_LIVE_WAVES_EDIT_OPS, &ps, &structural)) return false;   // (the core's own reading of the edit)
  std::string nw;
  if (structural) { thunder::JsonDoc dd; if (!dd.parse(docJson) || !dd.root().isObj()) return false; thunder::json_write(dd.root(), nw); }
  else if (!thunder::live_waves_set_params(thunder::json_write(W), ps, &nw)) return false;
  std::string s; s.reserve(kitJson.size() + nw.size());
  s += '{';
  for (size_t m = 0; m < kit.size(); m++) {
    if (m) s += ',';
    jsonKey(kit.keyAt(m), s); s += ':';
    const thunder::Json val = kit.valAt(m);
    if (val == W && kit.keyAt(m) == "waves") s += nw; else thunder::json_write(val, s);   // (the last of duplicate keys is the one obj() answers with)
  }
  s += '}';
  *out = std::move(s);
  return true;
}

// ---- n1/live-soundfont ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
bool sfSpecOf(thunder::Json v, int slot, SfPadSpec* out) {
  if (!v.isObj() || v.str("engine") != "sf") return false;
  // normX('sf', v.sf): a finite number, else the row's default (index.html XENG.sf.rows: bank 0, prog 0, trans 0, velo 0.7, atk 1, rel 1)
  const thunder::Json o = v.obj("sf");
  auto num = [&](const char* k, double d) { const thunder::Json x = o.get(k); return x.isNum() && std::isfinite(x.asNum()) ? x.asNum() : d; };
  auto jsRound = [](double x) { return std::floor(x + 0.5); };   // Math.round
  auto clampD = [](double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; };
  SfPadSpec sp; sp.slot = slot;
  const std::string_view fid = v.str("sfFont");
  sp.font = fid.empty() ? std::string(kGmFontId) : std::string(fid);
  sp.builtIn = sp.font == kGmFontId;
  // (the API's ranges: render.h SOUNDFONT PADS; the page's own rows are narrower: bank 0..128, prog 0..127, trans +-36, atk / rel 0.01..10. A value outside the API's range is clamped, never refused.)
  sp.bank = (int)clampD(jsRound(num("bank", 0)), 0, 16383); sp.prog = (int)clampD(jsRound(num("prog", 0)), 0, 127);
  std::memset(&sp.P, 0, sizeof sp.P); sp.P.size = (uint32_t)sizeof sp.P;
  sp.P.trans = clampD(num("trans", 0), -128, 128); sp.P.velo = clampD(num("velo", 0.7), 0, 1); sp.P.atk = clampD(num("atk", 1), 0, 100); sp.P.rel = clampD(num("rel", 1), 0, 100);
  const thunder::Json lv = v.get("level"), ln = v.get("len");   // PP.level = P.level || 0 (xParams: V.level || 0), PP.len = v.len || 0
  sp.P.level = lv.isNum() && std::isfinite(lv.asNum()) ? clampD(lv.asNum(), -200, 200) : 0;
  sp.P.len = ln.isNum() && std::isfinite(ln.asNum()) ? clampD(ln.asNum(), 0, 3600) : 0;
  *out = std::move(sp);
  return true;
}

bool sfNeedsGmFont(const PadSet& ps, const SfHostState& st, int onlySlot) {
  if (st.gmId.load(std::memory_order_relaxed) >= 0) return false;
  for (const SfPadSpec& sp : ps.sf) if (sp.builtIn && (onlySlot < 0 || sp.slot == onlySlot)) return true;
  return false;
}

namespace {
void setRefused(SfHostState& st, int s, bool on) {
  const uint64_t bit = (uint64_t)1 << (s & 63);
  if (on) st.refused[s >> 6].fetch_or(bit, std::memory_order_relaxed); else st.refused[s >> 6].fetch_and(~bit, std::memory_order_relaxed);
}
}  // namespace

std::string ownFontName(const SfPadSpec& sp) { return sp.font + "|" + std::to_string(sp.bank) + "|" + std::to_string(sp.prog); }

static void sfOwner(thunder_live* L, SfHostState& st) {
  if (st.owner == (const void*)L) return;   // a new handle: nothing of the old state is in it
  st.owner = L; st.gmId.store(-1, std::memory_order_relaxed);
  for (bool& b : st.slot) b = false;
  for (auto& r : st.refused) r.store(0, std::memory_order_relaxed);
  st.own.clear(); st.cur.clear();
}
static void sfUnset(thunder_live* L, SfHostState& st, int s) { if (st.slot[s]) { thunder_live_pad_sf_clear(L, s); thunder_live_pad_route(L, s, THUNDER_RENDER_ROUTE_SAMPLER); st.slot[s] = false; } }
// The slot's route and kit entry, once pad_sf gave it a preset.
static bool sfRoute(thunder_live* L, SfHostState& st, const SfPadSpec& sp) {
  if (thunder_live_pad_route(L, sp.slot, THUNDER_RENDER_ROUTE_SF) != 0 || thunder_live_pad_kit(L, sp.slot, sp.choke, sp.syn ? 1 : 0, sp.rel) != 0) return false;
  st.slot[sp.slot] = true; setRefused(st, sp.slot, false); return true;
}
// N5: the slot plays the owner's own font, when it is here.
static bool sfOwnSlot(thunder_live* L, SfHostState& st, const SfPadSpec& sp) {
  const std::string name = ownFontName(sp);
  for (size_t i = st.own.size(); i-- > 0;) if (st.own[i].name == name) return thunder_live_pad_sf(L, sp.slot, st.own[i].id, sp.bank, sp.prog, &sp.P, nullptr, 0) == 0 && sfRoute(L, st, sp);   // (the newest of that name)
  return false;
}
static void sfReapOwn(thunder_live* L, SfHostState& st) {
  for (size_t i = 0; i < st.own.size();) if (st.own[i].closing && thunder_live_font_remove(L, st.own[i].id) == 0) st.own.erase(st.own.begin() + (std::ptrdiff_t)i); else i++;   // (E_ARG: a pad still plays it: at the next change)
}

void ownFontReady(thunder_live* L, SfHostState& st, const std::string& name, int64_t key, int id) {
  sfOwner(L, st);
  for (auto& o : st.own) if (o.name == name) o.closing = true;
  SfHostState::Own o; o.name = name; o.key = key; o.id = id; st.own.push_back(std::move(o));
  for (const SfPadSpec& sp : st.cur) if (!sp.builtIn && ownFontName(sp) == name && !sfOwnSlot(L, st, sp)) { sfUnset(L, st, sp.slot); setRefused(st, sp.slot, true); }
  sfReapOwn(L, st);
}
void ownFontClose(thunder_live* L, SfHostState& st, int64_t key) {
  sfOwner(L, st);
  bool gone = false;
  for (auto& o : st.own) {
    if (key >= 0 && o.key != key) continue;
    o.closing = true; if (key < 0) { o.key = -1; continue; }   // (the new page counts its keys from 1 again)
    bool newer = false; for (auto& q : st.own) newer = newer || (&q != &o && q.name == o.name && !q.closing);
    if (!newer) for (const SfPadSpec& sp : st.cur) if (!sp.builtIn && st.slot[sp.slot] && ownFontName(sp) == o.name) { sfUnset(L, st, sp.slot); setRefused(st, sp.slot, true); gone = true; }   // the page took it away under a pad (the owner removed the font): the pad has it no more
    o.name.clear();
  }
  if (gone) (void)thunder_live_pads_publish(L);   // (busy: with the next publish)
  sfReapOwn(L, st);
}

bool ownFontMakeRoom(thunder_live* L, SfHostState& st, const std::string& name) {
  sfOwner(L, st);
  bool any = false; for (auto& o : st.own) if (o.closing && o.name == name) { any = true; o.name.clear(); }
  if (!any) return false;
  for (const SfPadSpec& sp : st.cur) if (!sp.builtIn && ownFontName(sp) == name) { sfUnset(L, st, sp.slot); setRefused(st, sp.slot, true); }
  (void)thunder_live_pads_publish(L); sfReapOwn(L, st); return true;
}

int applySfPads(thunder_live* L, const PadSet& ps, SfHostState& st, const std::vector<uint8_t>* gmFont, std::vector<int>* refusedOut, int onlySlot) {
  sfOwner(L, st);
  bool want[THUNDER_LIVE_PADS] = {}; int n = 0;
  if (onlySlot < 0) st.cur.clear(); else for (size_t i = 0; i < st.cur.size();) if (st.cur[i].slot == onlySlot) st.cur.erase(st.cur.begin() + (std::ptrdiff_t)i); else i++;
  auto refuse = [&](int s) { setRefused(st, s, true); if (refusedOut) refusedOut->push_back(s); sfUnset(L, st, s); };
  for (const SfPadSpec& sp : ps.sf) {
    const int s = sp.slot;
    if (s < 0 || s >= THUNDER_LIVE_PADS || (onlySlot >= 0 && s != onlySlot)) continue;
    want[s] = true; st.cur.push_back(sp);
    if (!sp.builtIn) { if (sfOwnSlot(L, st, sp)) n++; else refuse(s); continue; }   // N5: the owner's own font: here when the page has sent it
    int r = THUNDER_LIVE_E_ARG;
    for (int attempt = 0; attempt < 2 && r == THUNDER_LIVE_E_ARG; attempt++) {
      if (st.gmId.load(std::memory_order_relaxed) < 0) {
        if (!gmFont || gmFont->empty()) { r = THUNDER_LIVE_E_UNSUPPORTED; break; }   // the shell could not read sounds/FluidR3Mono_GM.sf3
        const int id = thunder_live_font_add(L, gmFont->data(), gmFont->size());
        if (id < 0) { r = id; break; }
        st.gmId.store(id, std::memory_order_relaxed);
      }
      r = thunder_live_pad_sf(L, s, st.gmId.load(std::memory_order_relaxed), sp.bank, sp.prog, &sp.P, nullptr, 0);
      if (r == THUNDER_LIVE_E_ARG && attempt == 0) st.gmId.store(-1, std::memory_order_relaxed);   // an id this handle does not know (never expected: the owner check above): add the font again, once
    }
    if (r != 0 || !sfRoute(L, st, sp)) { refuse(s); continue; }
    n++;
  }
  for (int s = 0; s < THUNDER_LIVE_PADS; s++) {   // slots this state set up that are no SoundFont any more: cleared, back to the sampler route
    if (onlySlot >= 0 && s != onlySlot) continue;
    if (!want[s]) { setRefused(st, s, false); sfUnset(L, st, s); }
  }
  bool gm = false; for (const SfPadSpec& sp : st.cur) gm = gm || (sp.builtIn && sp.slot >= 0 && sp.slot < THUNDER_LIVE_PADS && st.slot[sp.slot]);
  if (!gm && st.gmId.load(std::memory_order_relaxed) >= 0) { if (thunder_live_font_remove(L, st.gmId.load(std::memory_order_relaxed)) == 0) st.gmId.store(-1, std::memory_order_relaxed); }   // (the presets retired by the clears hold it until their voices end: live_host.cpp fontRemove)
  sfReapOwn(L, st);
  return n;
}

int publishOnePad(thunder_live* L, PadSet& ps, int slot, double sr, SfHostState* sf, const std::vector<uint8_t>* gmFont, LiveMaskState* masks) {
  int r;
  RenderedPad* rp = nullptr; for (auto& p : ps.pads) if (p.slot == slot) rp = &p;
  if (!rp) { r = thunder_live_pad_set(L, slot, nullptr, nullptr, 0, sr); if (r) return r; }   // no render: the slot's old pad goes (its notes are silent; the page may put its own)
  else if (!rp->kitDone) {
    if (rp->block) { r = thunder_live_pad_take(L, slot, rp->block, rp->stereo, rp->frames, sr); if (r) return r; rp->block = nullptr; }   // an E_BUSY retry repeats the call: a taken block is never taken again
    r = thunder_live_pad_kit(L, slot, rp->choke, rp->syn ? 1 : 0, rp->rel); if (r) return r;
    rp->kitDone = true;
  }
  if (sf) applySfPads(L, ps, *sf, gmFont, nullptr, slot);   // n1/live-soundfont: that slot's preset (or its clear), before the publish
  r = thunder_live_pads_publish(L); if (r) return r;
  bool live = false;
  for (const LivePad& lp : ps.live) if (lp.slot == slot) {
    live = padLiveMasked(L, lp, masks) == 0;   // a refusal keeps the rendered twin (n1/live-pad-masks: the slot's track mask, when the shell keeps one)
  }
  if (!live) { thunder_live_pad_live_clear(L, slot); if (slot >= 0 && slot < THUNDER_LIVE_PADS) liveGone(masks, slot); }   // (0 where the slot had no live pad: nothing rebuilt)
  return 0;
}

}  // namespace tpa
