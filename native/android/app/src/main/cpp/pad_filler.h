// N2 H1a: fills the live host's pads WITHOUT the page, from a .thunder file's kit, with the core's own C++ pad renderers (engine/engine.h, engine/xeng.h). Docs: docs/port/N2-PLAN.md section 3.
// What it is: the page's ensure(i) (index.html:8856-8862: renderVoice(v, padSR(), st, isSyn(i) ? v.len : 0)) done in the shell. What it is NOT: the page's pad effects other than the four
// the core has (Degrade, Reson, Pitch delay, Pitch reverb: engine.h EngFx::Kind::Other is a no-op), wasm-backed engines (SoundFont voices are not rendered: they play live, applySfPads), MUT / GEN variations, chop data.
// Pure compute plus thunder_live_alloc: it may run on ANY thread (the JNI caller's), NOT the audio thread. No Android header: a Linux test runs it.
#ifndef TPA_PAD_FILLER_H
#define TPA_PAD_FILLER_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "rt/json.h"
#include "thunder/live.h"

namespace tpa {

struct LiveMaskState;   // n1/live-pad-masks (below)

// The raw text of the top-level member `key` of a JSON object text (a string-aware scan, no allocation of a tree), e.g. "song" of a .thunder file. Empty when absent or the text is malformed.
std::string_view extractMember(std::string_view json, std::string_view key);

struct RenderedPad {
  int slot = 0;
  float* block = nullptr;     // from thunder_live_alloc, `frames` mono floats; ownership moves to the host by thunder_live_pad_take, else PadSet frees it
  int64_t frames = 0;
  int stereo = 0;             // 1: the block holds 2 * frames floats, all of L then all of R (a stereo pump synth render; thunder_live_pad_take's `stereo`)
  int choke = 0; bool syn = false; double rel = 0;   // the kit entry (coreKitV)
  bool kitDone = false;       // thunder_live_pad_kit succeeded (set by the publishing lambda: an E_BUSY retry repeats the lambda, and a pad whose take worked but whose kit did not still needs its kit)
};

// A kit slot whose voice is a live engine the live host builds (bass, vox, acid, mach): the voice object's JSON for thunder_live_pad_live. Its rendered twin is ALSO in `pads` (the sound while it has no node).
struct LivePad { int slot = 0; int kind = 0; std::string json; };

// n1/live-soundfont: a kit slot whose voice is a SoundFont preset (engine "sf"): what thunder_live_pad_sf needs, read as the page's coreSf reads it (index.html: xParams(v) = normX('sf', v.sf) with the
// defaults bank 0, prog 0, trans 0, velo 0.7, atk 1, rel 1; level = v.level || 0, len = v.len || 0; bank / prog rounded as the page's sfPreset(font, Math.round(P.bank), Math.round(P.prog))). No twin is rendered for
// it: the live host plays it note by note from the font (applySfPads). `builtIn`: the voice's font is the page's General MIDI font (v.sfFont empty or "gm-fluidr3", index.html GM_FONT), the one font a shell
// has (sounds/FluidR3Mono_GM.sf3 among the app's files); any other font lives in the page's IndexedDB: the page sends the preset (N5, own_fonts.h), and until it is here the pad is refused (SongFit `font`).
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
  // N5, THE OWNER'S OWN FONTS (own_fonts.h; control thread). own: the fonts the page sent, each ONE preset; name: ownFontName of the voices it is for. closing: the page (or a newer copy) gave it up: removed once no pad's preset comes from it.
  // cur: the kit's SoundFont pads as last applied, so that a font which arrives later finds its pads. A pad whose own font is not here is `refused` (SongFit `font`) and plays the page's render of it meanwhile.
  struct Own { std::string name; int64_t key = -1; int id = -1; bool closing = false; };
  std::vector<Own> own;
  std::vector<SfPadSpec> cur;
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

// "A kit slot per track" (index.html vtrk): On: which slots are held goes by position (slot 8 and up). Off: by kit.held where it says. Guess: On for a kit of more than 16 voices (no song to ask).
enum class TrackSlots { Guess, On, Off };

// Renders every voice of kit `kitJson` (the `kit` member of a .thunder file) at `sr` Hz. bpm / lpb: the song's (songBpm(), songLpb()). Returns false only for an unreadable kit.
bool renderPads(std::string_view kitJson, double bpm, double lpb, double sr, PadSet* out, TrackSlots ts = TrackSlots::Guess);

// PER-PAD LIVE UPDATE (pad.set): renders ONLY voice `slot` of kit `kitJson` (the whole kit is the context: held / voice count decide `syn`), the same as renderPads gives that slot. At most one pad in
// out->pads and one entry in out->live (a live engine); a voice the core cannot render is counted in out->skipped. Returns false for an unreadable kit or a slot that is not a voice object. Same thread rules as renderPads.
bool renderOnePad(std::string_view kitJson, size_t slot, double bpm, double lpb, double sr, PadSet* out, TrackSlots ts = TrackSlots::Guess);
// The kit text with voice `slot` replaced by `voiceJson` (a JSON object), every other member written back unchanged (JSON.stringify's compact form). false: unreadable kit / voice, or the slot is not an
// existing voice object (the voice LIST changes go by kit.load).
bool kitWithVoice(std::string_view kitJson, size_t slot, std::string_view voiceJson, std::string* out);
// n1/waves-live-edits: the kit text with its waves patch (kit.waves) after one edit of the waves screen, so a later pad.set / renderOnePad builds the …waves live voices and twins with the EDITED patch. `edJson` / `docJson` are
// thunder_live_waves_edit's arguments: a `param` / `params` edit, or a `batch` of only those (no `lab`), is written into the kit's patch (the core's live_waves_set_params: the page's wvLiveMod setP), any other edit takes `docJson` (the whole patch
// after it) as the kit's patch. false (the caller keeps its kit text): no kit, no `waves` object in it, an unreadable edit, a structural edit without a doc object.
bool kitWithWavesEdit(std::string_view kitJson, std::string_view edJson, std::string_view docJson, std::string* out);
// Inside an engine call (control thread), for a PadSet made by renderOnePad(slot): pad_take + pad_kit of that slot's render (or pad_set with no frames when it has none, so a failed render removes the slot), pads_publish,
// then pad_live for that slot when it is a live engine, else pad_live_clear for THAT slot only. Idempotent (an E_BUSY retry of the caller's lambda repeats it). Returns the first error, 0 when published.
int publishOnePad(thunder_live* L, PadSet& ps, int slot, double sr, SfHostState* sf = nullptr, const std::vector<uint8_t>* gmFont = nullptr, LiveMaskState* masks = nullptr);   // masks: n1/live-pad-masks, as applyLivePads

// n1/live-soundfont: inside an engine call (control thread), BEFORE thunder_live_pads_publish: every slot of `ps.sf` (onlySlot >= 0: that slot only) gets the GM font (thunder_live_font_add of `gmFont` the first
// time the handle needs it; gmFont may be null when st.gmId is already set), thunder_live_pad_sf (whole preset: the page decodes the whole preset too) and the SF route; every slot `st` had set up and `ps.sf` no
// longer names gets pad_sf_clear and the SAMPLER route; when no SoundFont slot is left the font is removed (its 25 MB go back to the budget). Idempotent (the same preset again is not decoded again: live_host.cpp
// padSf), so an E_BUSY retry may repeat it. A slot that cannot be set up is NOT an error of the load: it is silent, marked in st.refused (SongFit then says `font`), and listed in *refusedOut if given.
// Returns the number of SoundFont pads in place.
int applySfPads(thunder_live* L, const PadSet& ps, SfHostState& st, const std::vector<uint8_t>* gmFont, std::vector<int>* refusedOut = nullptr, int onlySlot = -1);
// Whether a load of `ps` needs the GM font's bytes (a built-in SoundFont slot, and the font is not in the handle yet): the shell reads the file only then (24 MB), outside the engine call.
bool sfNeedsGmFont(const PadSet& ps, const SfHostState& st, int onlySlot = -1);
// N5: what the page calls the font a voice of its own font plays: "<font id>|<bank>|<prog>", the numbers as the voice has them (the page resolves a preset the font lacks before it cuts it out).
std::string ownFontName(const SfPadSpec& sp);
// N5, control thread. Ready: font `id` is in the handle for `name`; every pad of the kit that names it gets it (staged: publish after). Close: the font the page knows as `key` goes, from the pads that play it too (published here); -1 (a new page): every one, as soon as no pad uses it.
void ownFontReady(thunder_live* L, SfHostState& st, const std::string& name, int64_t key, int id);
void ownFontClose(thunder_live* L, SfHostState& st, int64_t key);
// N5: a page that was loaded again sends its own copy of a preset an earlier page left (closing, still on its pads), and both do not fit: the old one goes now. true: something went (the room comes when its voices have ended: ask again).
bool ownFontMakeRoom(thunder_live* L, SfHostState& st, const std::string& name);
// A voice's SoundFont spec (false: not an `sf` voice). Exposed for the JVM-free test.
bool sfSpecOf(thunder::Json voice, int slot, SfPadSpec* out);

// ---- n1/live-pad-masks (parity "pad memory"; NEEDS FABLE REVIEW) -------------------------------------------------------------------------------------------------------------------------------------------------
// TRACK MASKS FOR LIVE PADS. A live-engine pad (bass, vox, acid, mach, the pump synths' live twins, waves live) used to get nodes on all 33 tracks (a vox pad 10.9 MB), so a kit of a dozen live pads passed a phone's
// 128 MiB budget and the song fell back ("pad memory"). The shells now give each live pad only the tracks the SONG can play it on (livePadTracks) through render.h's track_mask; a pad no track plays gets
// THUNDER_RENDER_LIVE_NO_TRACKS (no node). A note for a track outside the mask is silent and counted by the core (stats notes_live - notes_live_played), never an allocation.
// WHO PLAYS A PAD (livePadTracks, a superset of what the sequencer can do, seq.cpp makeSeq): track t (0 .. 31) plays pad p when one of these instruments of t is on p: an instrument in the instrument column or an
// INS command of any phrase of t's chains (song mode: every chain in t's column; a SECTION play: the played chain on the played track; a PHRASE play: the played phrase there), and instrument 0 when t has a
// note row with neither (a track starts on instrument 0, T.inst). "On p": S.insts[i].pad (instrument 0's when i is missing) and every PERFORM part's insts[i] (or its insts[0]) .pad. A voice-per-track
// song (the publish's vars.vtrk: every note of track t plays pad 8 + t whatever its instrument) gives pad 8 + t the tracks t with a note, and nothing else. Hand-played notes (note.on) go to "the first track that plays the instrument" (the page's instTracks,
// index.html: tracks with the instrument in a column or an INS), which is in the mask by the rule above; the page sends no note.on for a live pad today (ncHandNote: isLivePad stays on the page).
// EDITS AND PLAYS (LiveMaskState): every song.load and project load (liveMasksSong) and every PLAY (liveMasksPlay) recomputes the masks and hands the changes to the core in ONE thunder_live_pad_live_masks call
// (one rebuild, offered and adopted at a quantum boundary like any live pad change, also while playing: CAP_LIVE_SWAP). While a song plays a mask only WIDENS (a track's running instrument may come from a phrase
// the edit removed); it narrows at the next load while stopped. An edit that adds a track user is heard from the quantum that adopts the rebuilt pool (the control thread builds it right after the publish: a few
// ms for bass / acid / mach, more for vox and the pump synths); a note stepped before that is silent (counted). Over the budget: the widen is refused and the old masks stay (the new track's notes silent).
constexpr uint64_t kLiveAllTracks = ((uint64_t)1 << 33) - 1;   // bits 0 .. 32 (the 33 tracks of render.h's track_mask)
struct LivePlayCtx { int mode = THUNDER_LIVE_MODE_SONG; int track = -1, sect = -1, phrase = -1; bool operator==(const LivePlayCtx& o) const { return mode == o.mode && track == o.track && sect == o.sect && phrase == o.phrase; } };
// out[p]: bit t = track t may play pad p (bits 0 .. 31). vtrk: the publish's vars.vtrk (liveVarsVtrk). false (out all 0): the song could not be read (the caller keeps its masks).
bool livePadTracks(std::string_view songJson, const LivePlayCtx& play, bool vtrk, uint64_t out[THUNDER_LIVE_PADS]);
// vars.vtrk of a song.load's vars text as SeqVars::load reads it (empty / absent: false; unreadable: true, the side that keeps pads 8 + t).
bool liveVarsVtrk(std::string_view vars);
// The per-ENGINE mask state (kept in LiveEngine next to SfHostState). CONTROL THREAD ONLY (inside LiveEngine::call), except the counters.
struct LiveMaskState {
  const void* owner = nullptr;                    // the handle the state belongs to (another handle: reset, as SfHostState)
  std::shared_ptr<const std::string> song;        // the last song text published (a PLAY recomputes from it)
  bool known = false;                             // need[] is from a song (before any: every live pad gets all 33 tracks, as before this change)
  bool vtrk = false;                              // the last publish's vars.vtrk
  uint64_t need[THUNDER_LIVE_PADS] = {};          // livePadTracks of the last song and the last PLAY's section / phrase
  LivePlayCtx play;                               // the last PLAY's mode
  bool live[THUNDER_LIVE_PADS] = {};              // the slot has a live engine in the host (pad_live succeeded)
  uint64_t cur[THUNDER_LIVE_PADS] = {};           // the track_mask it was last given (0: all 33)
  std::atomic<uint32_t> widens{0}, refused{0};    // mask changes handed to the core / refused by its budget (diagnostics; any thread reads)
};
// The track_mask the state wants for `slot` now (0 all, THUNDER_RENDER_LIVE_NO_TRACKS none). playing: never narrower than the slot's current mask.
uint64_t liveMaskFor(const LiveMaskState& st, int slot, bool playing);
// Inside an engine call (control thread): the song just published (thunder_live_song_publish returned 0) -> the masks, one pad_live_masks call. Returns its result (0 when nothing changed or no song could be read).
// songNeed (may be null): livePadTracks(song, LivePlayCtx()) made by the CALLER before the engine call (it parses the whole song: off the control thread); used while the last PLAY is a song-mode one, else
// (or when null) the masks are computed here.
// apply false: only the state takes the song (a project load: its applyLivePads that follows gives the new pads their masks; the old pads are about to be replaced).
// vtrk: liveVarsVtrk of the publish's vars (a project load has none: false).
int liveMasksSong(thunder_live* L, LiveMaskState& st, std::shared_ptr<const std::string> songJson, const uint64_t* songNeed = nullptr, bool vtrk = false, bool apply = true);
// The caller's half of liveMasksSong: livePadTracks of `song` in song mode into a new array (null: unreadable). Any thread but the audio one; parses the whole song.
std::shared_ptr<std::vector<uint64_t>> liveSongNeed(std::string_view song, bool vtrk);
// Inside an engine call, BEFORE thunder_live_play: the PLAY's mode (a section / phrase play adds the played track), one pad_live_masks call.
int liveMasksPlay(thunder_live* L, LiveMaskState& st, int mode, int track, int sect, int phrase);

// ---- a change of "a kit slot per track" (the shells: the setting arrives with each song, vars.vtrk) ----------------------------------------------------------------------------------------------------------------------------
// The shells' per-ENGINE state (kept in LiveEngine). CONTROL THREAD ONLY (inside LiveEngine::call), so a page's pad and a setting change are ordered as the engine sees them.
struct KitSlotState {
  bool vtrk = false;                         // the last published song's vars.vtrk (off before the first one)
  bool page[THUNDER_LIVE_PADS] = {};         // the page has sent or removed this slot's pad since the shell last filled it: its audio is the page's, never overwritten
};
// The slots whose kind differs between On and Off (kit.held says other than the position), and their renders under `vtrk`: the only pads a change of the setting touches. Any thread but the audio one.
struct KindChange { std::vector<int> slots; PadSet ps; };
void renderKindChange(std::string_view kitJson, double bpm, double lpb, double sr, bool vtrk, KindChange* out);
// Inside an engine call (control thread): takes the new renders of the slots the shell filled, gives every slot of `kc` its kit entry under st.vtrk, and publishes. No slots: nothing. A pad over the budget keeps its
// old audio. May be repeated (an E_BUSY retry). Returns the publish's result.
int applyKindChange(thunder_live* L, thunder::Json kit, KindChange& kc, const KitSlotState& st, double sr);

// n1/live-engines-host: inside an engine call (control thread): every slot of `ps.live` gets thunder_live_pad_live, every other slot thunder_live_pad_live_clear (a no-op where it had none), so a reload or
// an edited kit leaves exactly the live pads it names. Idempotent (an unchanged voice is not rebuilt), so an E_BUSY retry of the caller's lambda may repeat it. A refusal (budget, a voice the parse refuses) is NOT an
// error of the load: that pad keeps playing its rendered twin and its slot is added to *refused (if given). Returns the number of live pads in place.
// n1/live-pad-masks: with `masks`, each pad_live gets liveMaskFor(slot) as its track_mask and the state records it (without: all 33 tracks, as before).
int applyLivePads(thunder_live* L, const PadSet& ps, std::vector<int>* refused, LiveMaskState* masks = nullptr);
// The live-engine kind (THUNDER_RENDER_LIVE_x) of an `engine` string, 0 when it is not one the live host builds.
int liveKindOf(std::string_view engine);
// The text a live engine is built from, for a kit voice: returns its kind and sets *out to the voice's JSON (THUNDER_RENDER_LIVE_WAVES: with the patch `waves` appended as its member "waves"). 0 and an empty *out: no live
// engine for this voice (also a …waves live voice with no patch object). Used by the kit's live pads and by N3 `dry.live`.
int liveVoiceText(thunder::Json voice, thunder::Json waves, std::string* out);

// N3 `dry.live` (live.h "LIVE ENGINES ON THE DRY PATH"), shared by both shells.
struct DryLiveRes { int32_t pads[THUNDER_LIVE_DRY_LIVE_PADS] = {0}; int n = 0; };   // the pads live on the dry path after the call
// Parses the voice (and the patch, "" = none) and builds the engine's text as liveVoiceText. Outside every engine lock. 0: no live engine.
int dryLiveVoice(const std::string& voiceJson, const std::string& wavesJson, std::string* out);
// Inside an engine call (control thread). kind != 0: dry_pad_live. kind 0: dry_pad_clear; `hadVoice` (a voice with no live engine) then answers -1, so the page keeps its own preview. Fills *res. An E_BUSY may be retried.
int dryLiveApply(thunder_live* L, int pad, bool hadVoice, int kind, const std::string& voice, double bpm, DryLiveRes* res);
// The one answer of `dry.live`: {"t":"dry.live","pad":P,"rc":RC,"pads":[...]}
std::string dryLiveEvent(int pad, int rc, const DryLiveRes& res);

// The kit entry of slot i as the page's coreKitV makes it (index.html:23537): choke, syn (isSyn, index.html:4924: kit.held[i] when the project has no voice-per-track, else i >= 8), rel (relOf, seconds, 0 unless syn).
// false for a slot with no voice. `kit` is the kit object (voices array, optional held).
bool kitEntryOf(thunder::Json kit, size_t slot, int* choke, bool* syn, double* rel, TrackSlots ts = TrackSlots::Guess);

// The page's engFx rule (index.html:4967, applied in renderVoice index.html:4981-4983): pad effects run on Layers, Blip and every X engine that is not `live`; Bass, Voice, Acid, Machine (and the waves live
// engine) play live in the song, so their pads are DRY on the page too. `engine` is the voice's `engine` string ("" = layers). The core's own twin is anyFxOn in xeng_voice.cpp.
bool padFxApplies(std::string_view engine);

// The page's relOf(V) (index.html:4930), in seconds, for the kit entry's `rel` (an approximation: the engine-specific `rel` of the pump synths is not read).
// Declared here so the JVM-free test can check it.
double relOfVoice(thunder::Json voice);

}  // namespace tpa
#endif
