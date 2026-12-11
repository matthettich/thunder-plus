// N2 H1a: fills the live host's pads WITHOUT the page, from a .thunder file's kit, with the core's own C++ pad renderers (engine/engine.h, engine/xeng.h). Docs: docs/port/N2-PLAN.md section 3.
// What it is: the page's ensure(i) (index.html:8856-8862: renderVoice(v, padSR(), st, isSyn(i) ? v.len : 0)) done in the shell. What it is NOT: the page's pad effects other than the four
// the core has (Degrade, Reson, Pitch delay, Pitch reverb: engine.h EngFx::Kind::Other is a no-op), wasm-backed engines (SoundFont voices are not rendered: they play live, applySfPads), sample layers' decoding, MUT / GEN variations, chop data.
// Pure compute plus thunder_live_alloc: it may run on ANY thread (the JNI caller's), NOT the audio thread. No Android header: a Linux test runs it.
#ifndef TPA_PAD_FILLER_H
#define TPA_PAD_FILLER_H

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rt/json.h"
#include "thunder/live.h"

namespace tpa {

// The raw text of the top-level member `key` of a JSON object text (a string-aware scan, no allocation of a tree), e.g. "song" of a .thunder file. Empty when absent or the text is malformed.
std::string_view extractMember(std::string_view json, std::string_view key);

struct RenderedPad {
  int slot = 0;
  float* block = nullptr;     // from thunder_live_alloc, `frames` mono floats; ownership moves to the host by thunder_live_pad_take, else PadSet frees it
  int64_t frames = 0;
  int choke = 0; bool syn = false; double rel = 0;   // the kit entry (coreKitV)
  bool kitDone = false;       // thunder_live_pad_kit succeeded (set by the publishing lambda: an E_BUSY retry repeats the lambda, and a pad whose take worked but whose kit did not still needs its kit)
};

// A kit slot whose voice is a live engine the live host builds (bass, vox, acid, mach): the voice object's JSON for thunder_live_pad_live. Its rendered twin is ALSO in `pads` (the sound while it has no node).
struct LivePad { int slot = 0; int kind = 0; std::string json; };

// n1/live-soundfont: a kit slot whose voice is a SoundFont preset (engine "sf"): what thunder_live_pad_sf needs, read as the page's coreSf reads it (index.html: xParams(v) = normX('sf', v.sf) with the
// defaults bank 0, prog 0, trans 0, velo 0.7, atk 1, rel 1; level = v.level || 0, len = v.len || 0; bank / prog rounded as the page's sfPreset(font, Math.round(P.bank), Math.round(P.prog))). No twin is rendered for
// it: the live host plays it note by note from the font (applySfPads). `builtIn`: the voice's font is the page's General MIDI font (v.sfFont empty or "gm-fluidr3", index.html GM_FONT), the one font a shell
// has (sounds/FluidR3Mono_GM.sf3 among the app's files); any other font lives in the page's IndexedDB, which a shell cannot read: such a pad is refused (SongFit `font`).
struct SfPadSpec { int slot = 0; std::string font; bool builtIn = false; int bank = 0, prog = 0; thunder_render_sf_params P{}; int choke = 0; bool syn = false; double rel = 0; };   // choke / syn / rel: the kit entry (coreKitV), as a RenderedPad's
constexpr const char* kGmFontId = "gm-fluidr3";                    // index.html GM_FONT.id
constexpr const char* kGmFontPath = "sounds/FluidR3Mono_GM.sf3";   // index.html GM_FONT.url, relative to the app's web files (the APK's assets, the desktop bundle)
// The per-ENGINE SoundFont state of a shell (one per thunder_live handle: kept in LiveEngine). gmId: the handle's font id of the GM font (-1: not added). slot[]: the slots this state has set up with pad_sf.
// refused[]: SoundFont slots that could not be set up (a font the shell does not have, the budget, a bad font), read by SongFit from another thread (atomics). Control thread writes (inside LiveEngine::call).
struct SfHostState {
  const void* owner = nullptr;                      // the handle gmId / slot[] belong to (a different handle: both are reset)
  std::atomic<int> gmId{-1};
  bool slot[THUNDER_LIVE_PADS] = {};
  std::atomic<uint64_t> refused[THUNDER_LIVE_PADS / 64] = {};
  bool isRefused(int s) const { return s >= 0 && s < THUNDER_LIVE_PADS && ((refused[s >> 6].load(std::memory_order_relaxed) >> (s & 63)) & 1u) != 0; }
};

struct PadSet {
  std::vector<RenderedPad> pads;
  std::vector<LivePad> live;        // n1/live-engines-host: the slots that play a live engine (applyLivePads)
  std::vector<SfPadSpec> sf;        // n1/live-soundfont: the slots that play a SoundFont preset (applySfPads)
  std::vector<std::string> notes;   // one line per pad the core could not render or rendered without something
  int dry = 0;                      // pads rendered WITHOUT a pad effect the core does not have
  int skipped = 0;                  // pads left empty (engine not rendered by the core, a refusal, no voice)
  double ms = 0;                    // time spent rendering
  PadSet() = default;
  PadSet(const PadSet&) = delete;
  PadSet& operator=(const PadSet&) = delete;
  ~PadSet();                        // frees every block not taken (block == nullptr after a take)
};

// Renders every voice of kit `kitJson` (the `kit` member of a .thunder file) at `sr` Hz. bpm / lpb: the song's (songBpm(), songLpb()). Returns false only for an unreadable kit.
bool renderPads(std::string_view kitJson, double bpm, double lpb, double sr, PadSet* out);

// PER-PAD LIVE UPDATE (pad.set): renders ONLY voice `slot` of kit `kitJson` (the whole kit is the context: held / voice count decide `syn`), the same as renderPads gives that slot. At most one pad in
// out->pads and one entry in out->live (a live engine); a voice the core cannot render is counted in out->skipped. Returns false for an unreadable kit or a slot that is not a voice object. Same thread rules as renderPads.
bool renderOnePad(std::string_view kitJson, size_t slot, double bpm, double lpb, double sr, PadSet* out);
// The kit text with voice `slot` replaced by `voiceJson` (a JSON object), every other member written back unchanged (JSON.stringify's compact form). false: unreadable kit / voice, or the slot is not an
// existing voice object (the voice LIST changes go by kit.load).
bool kitWithVoice(std::string_view kitJson, size_t slot, std::string_view voiceJson, std::string* out);
// n1/waves-live-edits: the kit text with its waves patch (kit.waves) after one edit of the waves screen, so a later pad.set / renderOnePad builds the …waves live voices and twins with the EDITED patch. `edJson` / `docJson` are
// thunder_live_waves_edit's arguments: a `param` / `params` edit (no `lab`) is written into the kit's patch (the core's live_waves_set_params: the page's wvLiveMod setP), any other edit takes `docJson` (the whole patch
// after it) as the kit's patch. false (the caller keeps its kit text): no kit, no `waves` object in it, an unreadable edit, a structural edit without a doc object.
bool kitWithWavesEdit(std::string_view kitJson, std::string_view edJson, std::string_view docJson, std::string* out);
// Inside an engine call (control thread), for a PadSet made by renderOnePad(slot): pad_take + pad_kit of that slot's render (or pad_set with no frames when it has none, so a failed render removes the slot), pads_publish,
// then pad_live for that slot when it is a live engine, else pad_live_clear for THAT slot only. Idempotent (an E_BUSY retry of the caller's lambda repeats it). Returns the first error, 0 when published.
int publishOnePad(thunder_live* L, PadSet& ps, int slot, double sr, SfHostState* sf = nullptr, const std::vector<uint8_t>* gmFont = nullptr);

// n1/live-soundfont: inside an engine call (control thread), BEFORE thunder_live_pads_publish: every slot of `ps.sf` (onlySlot >= 0: that slot only) gets the GM font (thunder_live_font_add of `gmFont` the first
// time the handle needs it; gmFont may be null when st.gmId is already set), thunder_live_pad_sf (whole preset: the page decodes the whole preset too) and the SF route; every slot `st` had set up and `ps.sf` no
// longer names gets pad_sf_clear and the SAMPLER route; when no SoundFont slot is left the font is removed (its 25 MB go back to the budget). Idempotent (the same preset again is not decoded again: live_host.cpp
// padSf), so an E_BUSY retry may repeat it. A slot that cannot be set up is NOT an error of the load: it is silent, marked in st.refused (SongFit then says `font`), and listed in *refusedOut if given.
// Returns the number of SoundFont pads in place.
int applySfPads(thunder_live* L, const PadSet& ps, SfHostState& st, const std::vector<uint8_t>* gmFont, std::vector<int>* refusedOut = nullptr, int onlySlot = -1);
// Whether a load of `ps` needs the GM font's bytes (a built-in SoundFont slot, and the font is not in the handle yet): the shell reads the file only then (24 MB), outside the engine call.
bool sfNeedsGmFont(const PadSet& ps, const SfHostState& st, int onlySlot = -1);
// A voice's SoundFont spec (false: not an `sf` voice). Exposed for the JVM-free test.
bool sfSpecOf(thunder::Json voice, int slot, SfPadSpec* out);

// n1/live-engines-host: inside an engine call (control thread): every slot of `ps.live` gets thunder_live_pad_live, every other slot thunder_live_pad_live_clear (a no-op where it had none), so a reload or
// an edited kit leaves exactly the live pads it names. Idempotent (an unchanged voice is not rebuilt), so an E_BUSY retry of the caller's lambda may repeat it. A refusal (budget, a voice the parse refuses) is NOT an
// error of the load: that pad keeps playing its rendered twin and its slot is added to *refused (if given). Returns the number of live pads in place.
int applyLivePads(thunder_live* L, const PadSet& ps, std::vector<int>* refused);
// The live-engine kind (THUNDER_RENDER_LIVE_x) of an `engine` string, 0 when it is not one the live host builds.
int liveKindOf(std::string_view engine);

// The kit entry of slot i as the page's coreKitV makes it (index.html:23537): choke, syn (isSyn, index.html:4924: kit.held[i] when the project has no voice-per-track, else i >= 8), rel (relOf, seconds, 0 unless syn).
// false for a slot with no voice. `kit` is the kit object (voices array, optional held).
bool kitEntryOf(thunder::Json kit, size_t slot, int* choke, bool* syn, double* rel);

// The page's engFx rule (index.html:4967, applied in renderVoice index.html:4981-4983): pad effects run on Layers, Blip and every X engine that is not `live`; Bass, Voice, Acid, Machine (and the waves live
// engine) play live in the song, so their pads are DRY on the page too. `engine` is the voice's `engine` string ("" = layers). The core's own twin is anyFxOn in xeng_voice.cpp.
bool padFxApplies(std::string_view engine);

// The page's relOf(V) (index.html:4930), in seconds, for the kit entry's `rel` (an approximation: the engine-specific `rel` of the pump synths is not read).
// Declared here so the JVM-free test can check it.
double relOfVoice(thunder::Json voice);

}  // namespace tpa
#endif
