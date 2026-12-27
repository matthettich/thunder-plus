// H6: the PURE translation of the page's CORE-BRIDGE v1 messages (docs/port/CORE-BRIDGE.md sections 3 and 7) into calls on the live host. A C++ port of the Android shell's
// BridgeTranslator.kt (native/android/.../BridgeTranslator.kt), whose header comment is the shell's reading of the contract; the desktop shell follows it message for message so that both shells
// behave alike. DUPLICATION, noted in docs/port/H6-NOTES.md: ~150 lines of rules in Kotlin and here; when one changes the other follows (tests/test_translator.cpp mirrors LiveBridgeTest).
// No platform type, no thread, no I/O. Differences from the Android translator, all on purpose: dev.list / dev.open, rec.arm / rec.start / rec.stop, take / take.free and rt.reset / rt.snapshot are real here (H7); the Android shell has none of them.
#ifndef TPD_BRIDGE_TRANSLATOR_H
#define TPD_BRIDGE_TRANSLATOR_H

#include <cstdint>
#include <string>
#include <vector>

namespace tpd {

constexpr int kFxvMax = 512;       // the most values one fx.values may carry (the Android shell's FXV_MAX)
constexpr size_t kRecoveryMaxChars = 24000000;   // the page's RCV_MAX
constexpr int64_t kNow = -1;   // THUNDER_LIVE_NOW as the translator uses it: absent or null `at`

enum class Op {
  SongLoad, KitLoad, PadSet, Play, Stop, Hold, Bpm, Loop, Lead, Perf, MixSet, FxPlan, FxCommit, FxParam, MasterConfig, ChainEdit, MetersWant, PadsCommit, PadChop, PdcSet, LowLat, IdleFade, Metro, EngineReset,
  BufUse, BufFree, Hello, MidiCfg, ClockFollow, LinkFollow, Lxp, MetersSet, FxValues, RecoveryPut, RecoveryGet, RecoveryDrop, FxHold, FxTelOn, FxTelOff, WavesEdit, ChainsTel,   // LinkFollow: n1/link-engine; WavesEdit: n1/waves-live-edits; ChainsTel: n1/chains-readouts. ML: FxHold / FxTelOn / FxTelOff (docs/port/MASTER-LEARN-NATIVE.md)
  DevList, DevOpen, RecArm, RecStart, RecStop, Take, TakeFree, RtReset, RtSnapshot,   // H7
  NoteOn, NoteOff,   // n1/note-on-bridge
  DryLive,   // N3: `dry.live {pad, voice?, waves?, bpm?}`: a live engine for a pad's dry notes (hello caps.dryLive)
  NoteOnDry, NoteOffDry,   // N1: note.on / note.off with track -1 (no track; hello caps.noteDry; NOTE-ON-BRIDGE.md "Dry notes")
  LiveReady,   // n1/live-pad-note-on: `live.ready {}`: the shell sends the `live.ready` event (the live-engine pads a note.on plays, per track) at once, even if nothing changed (LiveEngine::resendReady)
  PlayerOpen, PlayerData, PlayerClose, PlayerPlay, PlayerStop,   // N4: the buffer player on the dry bus (hello caps.player; NOTE-ON-BRIDGE.md "The buffer player")
  FontOpen, FontData, FontClose,   // N5: the owner's own fonts (hello caps.fonts; docs/port/OWN-FONTS.md): pl.key, pl.n (bytes), pl.off, pl.frames (FontOpen: the decoded bytes, 0 not known), raw = the name
  Fit,         // N5: `fit {}`: the verdict again, as a `fit` event (a font arrived)
  RenderStart, RenderCancel,   // n1/native-render
  ScopeWant   // n1/spectrum-tap: scope.want {on, hz?, frames?, tr?}: hz, frames, st (1 on / 0 off), scopeTr (n1/track-analysers: -1 the master, 0..31 a track's tap) (docs/port/SCOPE-TAP.md)
};

// One flat record for every call: only the fields of its `op` are meaningful.
struct Call {
  Op op = Op::Hello;
  std::string raw;               // SongLoad / KitLoad: the whole message text; FxPlan: the slots JSON; MasterConfig: the mst JSON; ChainEdit: the ops JSON; WavesEdit: the ed JSON
  std::string raw2;              // WavesEdit: the doc JSON (the patch after the edit; empty: none); DryLive: see below
  int64_t at = kNow;             // every timed command (Play: t0)
  int64_t rid = -1;              // n1/native-render: RenderStart / RenderCancel (-1: any)
  int id = -1;                   // Hello: the ask's id
  bool live = false;             // Hello
  // Play
  int mode = 0, row = 0, track = 0, sect = -1, phrase = -1, hasLoop = 0, y0 = 0, y1 = 0, hasSeed = 0, seed = 0, pdc = 1, hasOnly = 0, countIn = 0; uint64_t onlyBits = 0;   // countIn: play's `ci` (REC-NATIVE)
  // Bpm / Lead / Perf / MixSet value, MixSet ramp, Perf what / index, MixSet key, FxParam slot, FxPlan bpm, MetersWant hz, PadChop loopSecs
  double v = 0, ramp = -1, bpm = 120, hz = 0, loopSecs = 0;
  int key = 0, what = -1, index = 0, slot = -1, safety = 1, n = 0;   // MasterConfig safety, PadChop / PadsCommit n
  double p[12] = {0};            // FxParam
  std::vector<double> pts;       // PadChop slice points in frames
  // BufUse / BufFree / PadChop: id, pad, layer, kind ("pad" | "var"), ii, vk letter ('g' | 'm'), vk number, frames (-1 = a normal take)
  int bufId = -1, pad = 0, layer = 0, ii = 0, vk = 'g', vkNum = 0, frames = -1; std::string kind;
  // MidiCfg
  std::vector<std::string> outs; bool clockOut[4] = {false, false, false, false}; double gear[4] = {0, 0, 0, 0}; bool clockIn = false;
  // Lxp: the page's live transpose in semitones (lxp.st; 0 off): thunder_live_lxp, and the SongFit flag
  int st = 0; int scopeTr = -1;   // scopeTr: ScopeWant's `tr` (n1/track-analysers): -1 = the master tap, 0..31 = that track's tap
  // NoteOn: track, pad, v = note, vel, n = pan (0..255, -1 already 128), index = col (-1 none), mode = flags; NoteOff: track, n = column mask (0 = all)
  double vel = 1;
  // NoteOnDry (N1, live.h "DRY NOTES"): voice, pad, v = note, vel, n = pan (as NoteOn), mode = flags (2 reverse, 4 no limiter, 8 tie), from (-1 none), glide, release, nx; NoteOffDry: voices (bit = voice), cut
  int voice = 0; double from = -1, glide = 0, release = 0; uint32_t voices = 0; bool cut = false;
  // Player* (N4): only the fields of the op. `bad` (Open / Data / Play): a field was missing or out of range; the session still answers with the message's own event (rc -1), echoing what could be read
  struct Player { int clip = -1, voice = -1, ch = 0; int64_t key = -1, frames = 0, off = 0, n = 0, from = 0, to = 0, pos = 0; uint32_t tag = 0, flags = 0, voices = 0; double sr = 0, rate = 1, gain = 1, fade = 0.005; bool bad = false; } pl;
  // DryLive (N3): pad (-1: every pad, only with no voice), raw = the voice's JSON ("" = clear), raw2 = the waves patch's JSON ("" = none), bpm
  // NoteOn's shape (n1/note-on-chop, live.h thunder_live_note_on_x): nx.has 0 = none (thunder_live_note_on, as before); the bits and members are live.h's THUNDER_LIVE_NX_* / thunder_live_note_x
  struct NoteX { uint32_t has = 0; double ofs = 0, ofsSec = 0, durSec = 0, rel = 0, stBpm = 0, stBeats = 0, stGs = 0; int stMode = 0, stGrain = 0, stSx = 0, stRp = 0, stX = 0, stPt = 0; } nx;
  // H7: DevOpen (out "" = the system default, in "" with hasIn = close the input, sr / buf 0 = leave as is), RecArm (0-based input channels), Take / TakeFree use bufId as the take id
  std::string devOut, devIn; bool hasIn = false, devExclusive = false; int devSr = 0, devBuf = 0; std::vector<int> ins; int takeCh = -1; int64_t takeOff = -1, takeN = -1;
  // MetersSet (M4): kinds = THUNDER_LIVE_MK_* bits, fxTracks = bit t (0..31) a track's effects, bit 32 the master's. FxValues: track, slot, kind (1 pump, 2 mod), vals, id (an ask when >= 0). RecoveryPut: raw = the project text.
  // ML: FxHold: track, slot, kind (the page's slot type, "pmaster"), n (the hold kind 0..3), vals (a, b, c, d); FxTelOn: track, slot, kind, frames (back 0..32768), kinds (the feeds' mask 0..15); FxTelOff: track, slot.
  int kinds = 0; uint64_t fxTracks = 0, chainsTracks = 0; int fxKind = 1; std::vector<double> vals;   // chainsTracks (M3): bit t (0..31) a track's chains node
};

struct Translation {
  enum Kind { kCall, kRefused, kIgnored } kind = kIgnored;
  Call call;                     // kCall
  std::string where, msg;        // kRefused: the `err {where, msg, fatal:false}` event; replyId >= 0: it was an ask, so an error reply carries it too
  int replyId = -1;
  std::string type;              // kIgnored
};

// The message's type without parsing the whole text (a song.load is a megabyte): the "t" member near the front, which JSON.stringify of {t: ..} writes first. "" when absent.
std::string typeOf(const std::string& raw);
// song.load / kit.load: the id and rev the page puts at the TAIL (key order matters: the shell never parses the song).
int idOfTail(const std::string& raw);
int64_t revOfTail(const std::string& raw);
// The engines the core's pad renderer has, for `hello` caps (the same list as the Android shell; LXR ones only when the module is registered).
std::vector<std::string> engineList(bool hasLxr);

Translation translate(const std::string& raw);

}  // namespace tpd
#endif
