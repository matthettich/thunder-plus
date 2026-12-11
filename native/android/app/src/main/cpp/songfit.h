// N2 H1b: SongFit, the fallback decision. "A song the new engine cannot play goes to the old engine (the page's own Web Audio in the WebView), with a short message" (PICKUP.md 21 Nov 18:18,
// the owner's rule; the lead's ruling of 24 Nov: an unported pad effect is a SONG-level reason too). Pure: no Android header, no allocation on any audio path; a Linux test runs it.
//
// THE REASONS IT CAN RETURN (each a short English line the shell shows; `code` is the stable key the page can switch on):
//   no-effects      caps lack THUNDER_LIVE_CAP_EFFECTS: this build has no effects library (live.h CAP_EFFECTS).
//   no-chains       the song has a chain on (song.chainOn) and the chain patch has modules, and caps lack THUNDER_LIVE_CAP_CHAINS (the host was built or created without F_CHAINS).
//   sidechain       the chain patch has a Sidechain In / Out module (type scin / scout): "silent in this version" (live.h CHAINS paragraph: sidechain taps and sends are C3).
//   fx-sidechain    a track / master effect slot whose Source / SC FROM is a track or a chains send (fx/fxhost.h fx_slot_sidechain), and caps lack THUNDER_LIVE_CAP_FX_SC (n1/fx-sidechain-sources: every build that has the bit feeds them, fxbank.h FX SIDECHAIN SOURCES).
//   stretch         an instrument with sync 2 or 3, or with sx set, and the engine lacks THUNDER_LIVE_CAP_STRETCH (n1/live-stretch: every build has it).
//   font            a voice whose engine is `sf` that the live host cannot play (n1/live-soundfont): caps lack THUNDER_LIVE_CAP_SF; or its font is not the page's General MIDI font (v.sfFont set and not
//                   "gm-fluidr3": user fonts live in the page's IndexedDB, which the shell cannot read); or the shell has no GM font file (FitContext::sfGmFont false); or the shell tried and the slot was refused
//                   (FitContext::sf->isRefused: the budget, e.g. the whole-keyboard piano, 191 MB, in a phone's 128 MiB).
//   engine          a voice whose engine or layer type the core's pad renderer does not render (EngRender bound 0 / not ported: the wasm-backed engines; `wavesl` only without THUNDER_LIVE_CAP_WAVESL or with no kit.waves patch, n1/waves-live).
//   pad-effect      a voice with a pad effect the core does not host (engine.h EngFx::Kind::Other, switched on): the pad would sound dry. One reason per pad, at most 8 listed.
//   no-lxr          a voice of the optional drum engines (lxdrum, lxsnare, lxcym, lxhat) while the module is not registered (a closed build): the pad would be empty.
//   too-big         the song text is over the host's limit (opts.max_song_bytes, 16 MiB by default).
//   resample        the chain patch has a Resample module (type "resample") AND the core lacks THUNDER_LIVE_CAP_RESAMPLE (C4: the takes are built, live.h 6c; every build of this core sets it).
//   pump-in-chain   the chain patch has a pump module (ptube psnap pgate pecho pspring pverb pgrain pvox ptune pcrush pswirl pstutter ptwang) while kPumpInChainServiced is false. Since C4 (LiveHost::collect services the spares,
//                   ChainsHost::serviceSpares) it is true and this reason is never given; the code is kept for a build that turns it off. A build WITHOUT the pump library (pump::available() false: the closed MSVC build,
//                   THUNDER_WITH_PUMP=OFF) is not refused either: its pump modules pass the sound unchanged (PumpMod::process, as the worklet does before pump.wasm arrives), so the song plays and gets a WARNING
//                   ("N chain pump modules pass the sound dry in this build") in `warns`.
//   module          the chain patch has a module type this build does not know (chains::cdef is null).
//   lxp             the page has a live transpose on (FitContext::lxpActive), the song has a KEY FOLLOW instrument (kf) and caps lack THUNDER_LIVE_CAP_LXP (n1/live-lxp: thunder_live_lxp; every build sets it, so the reason is kept only for a build without it).
//   notes-from      a track / master pump effect (vox, tune, twang, stutter, chop) with NOTES FROM set (nin > 0): the core refuses it (fxsong.cpp kRefNotesFrom) and would leave it out. No cap gate: no build hosts it.
//   clock-follow    the page follows an external MIDI clock (FitContext::clockIn: midi.cfg): given only by a core WITHOUT THUNDER_LIVE_CAP_CLOCK_FOLLOW (n1/clock-follow built the follow: live.h section 10; N2-PAGE-CLIENT 4.6).
//   no-kit          NOT a verdict: no kit.load has reached the shell yet, so the voices cannot be judged. `pending` is true, `ok` false; the verdict follows in the `fit` event after kit.load (verify-n2 F6).
// WHAT IT DOES NOT CHECK (GUESS, listed so nobody believes it does): pump slots in a track's effects (FX1 hosts them), MIDI-only features (the page keeps them), tracker commands the sequencer ignores (the
// sequencer is the golden-tested port of the page's), the page-only conditions of N2-PAGE-CLIENT 4.6 other than lxp and clock follow (recording, count-in, Link: the page's own can()). A song that passes can still be
// refused by thunder_live_song_publish / thunder_live_play (E_SONG, E_LIMIT, E_MEMORY, E_UNSUPPORTED): the shell then falls back with the error text, as it does for these reasons.
#ifndef TPA_SONGFIT_H
#define TPA_SONGFIT_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tpa {

struct FitReason { std::string code; std::string text; };
// What only the page / shell knows (not in the song text): passed by the bridge from the messages it has seen.
struct SfHostState;   // pad_filler.h
struct FitContext { bool lxpActive = false; bool clockIn = false;
  bool sfGmFont = false;              // n1/live-soundfont: the shell can read the GM font (sounds/FluidR3Mono_GM.sf3 among its files)
  const SfHostState* sf = nullptr;    // the engine's SoundFont state (refused slots); null: none known
};
// A pump module in a live chain is serviced (its spare instances made and freed on the control thread) since C4: LiveHost::collect calls ChainsHost::serviceSpares. False would bring back the `pump-in-chain` refusal.
constexpr bool kPumpInChainServiced = true;

struct FitResult {
  bool ok = true;
  bool pending = false;             // no kit yet: not a verdict (ok is false); the next `fit` event after kit.load is
  std::vector<FitReason> reasons;
  std::vector<std::string> warns;   // non-fatal facts the page shows ("3 pads play their rendered twin": a live-engine pad whose engine the build lacks: the pump synths' live twins, and bass / vox / acid / mach without live.h CAP_ENGINES)
  std::string json(int64_t rev) const;   // {"t":"fit","rev":N,"ok":..,"reasons":[{"code","text"}],"reasonTexts":[..],"warn":[..]}: the bridge's `fit` event (reasonTexts and warn are the flat lists of the song.load reply, CORE-BRIDGE 7 G14)
};

// songJson: the song object (a .thunder file's `song`, or the page's S). kitJson: the kit object (`kit`; empty: voices are not checked, the page will `put` its own pads).
// caps: thunder_live_caps() of this build (THUNDER_LIVE_CAP_*) OR'ed with the host's own: pass THUNDER_LIVE_CAP_CHAINS only when the host was created with F_CHAINS.
// maxSongBytes: opts.max_song_bytes (0: 16 MiB). lxrRegistered: thunder_lxr_api() != null.
// kitJson EMPTY: the song-level checks run, but there is NO verdict (pending, ok false): the voices of an unseen kit cannot be judged, and "ok" for them would be a guess.
FitResult songFit(std::string_view songJson, std::string_view kitJson, uint32_t caps, uint64_t maxSongBytes, bool lxrRegistered, const FitContext& ctx = FitContext());

}  // namespace tpa
#endif
