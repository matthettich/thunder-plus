// THE LIVE HOST (U37 P0: the declaration only; P2 to P5 write the bodies, docs/port/U37-DESIGN-DRAFT.md section 9). One class that assembles what exists but nothing assembles: the sequencer's
// session and snapshots, the runner, the pads snapshot, the players, the mixer, the effects, the master chain, the meters and the MIDI scheduler, into the block loop of a real-time host.
// The C API (include/thunder/live.h) is a thin shell around it: every function of live.h is one method here, and live.h's comments are the contract these comments explain.
//
// TWO ROLES. CONTROL: one thread at a time (a shell's control thread; the web's message handlers). AUDIO: process() only. In the web both are the one rendering thread, never at once.
// REAL-TIME RULES: process() and everything it calls allocate nothing, take no lock, free nothing, do no I/O, throw nothing. A CONTROL method NEVER aborts on a failed allocation: it uses new (std::nothrow) and
// returns an error code (the places a build without exceptions cannot catch are listed in docs/port/U37-P0-NOTES.md, question 4). Everything the audio side must not free travels back to the control side through a
// ring and is freed by collect().
//
// MEMBERS BY OWNERSHIP (the section "STATE" below): each member says who writes it and who reads it, and for the shared ones the memory order. A member with no order named is touched by ONE role only.
#ifndef THUNDER_LIVE_LIVE_HOST_H
#define THUNDER_LIVE_LIVE_HOST_H
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "thunder/live.h"
#include "thunder/midi.h"

#include "chains/chost.h"
#include "fx/fxbank.h"
#include "master/chain.h"
#include "meter/meter.h"
#include "midi/midi_host.h"
#include "mix/mix.h"
#include "mix/pdc.h"
#include "render/pads_snap.h"   // PR #276 (n1/u37-p1-pads): PadsHost, PadsSnap, PadBuf, PadVarIn
#include "render/players.h"
#include "render/render_snap.h"   // n1/native-render: LiveRenderSnap
#include "live/metro_click.h"
#include "rt/json.h"
#include "rt/snap.h"
#include "rt/spsc.h"
#include "live/clock_follow.h"
#include "live/link_follow.h"
#include "live/dry_bus.h"
#include "seq/runner.h"
#include "seq/seq.h"
#include "seq/session.h"
#include "sf/sf.h"
#include "song/song.h"
#include "waves/waves.h"

namespace thunder {

// ---- the command ring ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// A command is one fixed-size record (no allocation to queue it, none to apply it). Control produces, audio consumes: Spsc<LiveCmd, kLiveCmdRing> (rt/spsc.h: release on push, acquire on pop; a full ring is E_BUSY).
// Applied in ring order at step 1 of a quantum, once due (see `at`); the waiting list keeps the timed ones.
enum class LiveCmdType : uint8_t {
  SongAck,      // an IDLE song_publish: post the SONG record for `a` (the rev) at the next quantum. i64a = rev
  Play,         // p = PlayPlan* (ownership goes to the audio side, comes back through playBack_); i64a = t0 frame (< 0: none); i0 = spp; i1 = pdc mode
  Stop,         // at = when
  Hold,         // at
  Loop,         // i0 = has, i1 = y0, i2 = y1
  Bpm,          // x = bpm
  Lead,         // x = seconds
  Perf,         // i0 = what (THUNDER_LIVE_PERF_*), i1 = index, x = v
  StopTrack,    // i0 = track; at = when (also the time of the voices' release)
  MixSet,       // i0 = track, i1 = key (MixKey as int), i2 = Send's index (always 0), x = value, y = ramp frames; at = when
  FxCommit,     // i0 = track; p = FxPlan* (ownership to the audio side; the plan comes back through fxBack_ after the commit)
  Meters,       // x = rate Hz (0: off)
  /* M1 */ MetersSet,    // x = METERS rate Hz (0: off), y = chains_hz (0: 16), i1 = chains_tracks (M3, bit t 0..31), i0 = kinds (THUNDER_LIVE_MK_*), i64a = fx_tracks (bit t, 32 = master): the whole metering subscription, a replacement state
  /* NC */ Metro,        // i0 = mode (0 off, 1 on), x = level 0..1, i1 = accent_every: the click setting, a replacement state
  ChainsCommit, // p = ChainsPlan* (ownership goes to the audio side; the plan comes back through chBack_ after the commit); at = NOW always: it never waits in pend_
  /* ML */ FxHold,       // i0 = track, i1 = slot, i2 = pump type | kind << 8, x = a, y = b, i64a = float bits of c (low 32) and d (high 32); at = NOW always (docs/port/MASTER-LEARN-NATIVE.md)
  /* ML */ FxTel,        // i0 = track, i1 = slot, i2 = subscription index, i64a = gen << 32 | ring_mask << 16 | (pump type + 1) (0: off), x = back; at = NOW always
  /* ML-3d */ FxStateAsk, // i0 = track, i1 = slot, i2 = pump type, i64a = request number; at = NOW. The audio side answers with the instance's handle and whether the engine is stopped and silent (stAsk*_)
  ClockCfg,     // CLOCK FOLLOW: i0 = 1 on / 0 off (the audio side starts from nothing either way); at = NOW always
  ClockSlave,   // CLOCK FOLLOW: i0 = slave (1 / 0), x = inOff (beats): sent by clockService() right after the Play it made, so it is applied after that play
  NoteOn,       // n1/note-on (HAND-PLAYED): i0 = track, i1 = pad, i2 = flags (bit 0 poly, bit 1 reverse, bits 8..11 column + 1 (0: none), bits 16..24 pan + 1 (0: centre 128)), x = note (the pattern's note number, 48 = the pad as recorded), y = velocity 0..1; at = when (sample-exact); nx = the shape (n1/note-on-chop; nx.has 0: none)
  NoteOff,      // n1/note-on: i0 = track, i2 = column mask (0: the track's every voice; bit k: the voices started with column k); at = when
  TrackScopeSet, // n1/track-analysers: i0 = slot, i1 = frames, i2 = track (-1: the slot goes free), x = windows a second; at = NOW always
  ScopeSet,     // n1/spectrum-tap: i0 = on (1 / 0), i1 = window frames, x = windows a second; at = NOW always (a replacement state)
  ChainsTel,    // n1/chains-readouts: i0 = track (-1: every node), x = frames per second, i64a = the watching's generation (0: off); at = NOW always. The audio side watches the chains nodes (ChainsHost::telWatch) and makes a frame at that rate
  LinkCfg,      // n1/link-engine: i0 = 1 on / 0 off (the audio side starts from nothing either way); at = NOW always
  DryOn,        // N1 (DRY NOTES): i0 = voice, i1 = pad, i2 = flags | (pan + 1) << 16, x = note, y = velocity, nx = the shape and the dry members; at = when. Never waits in pend_: played after step 2, booked in the bus's own voices
  DryOff,       // N1: i64a = the voices (bit v), i1 = cut; at = when
  PlayerClipSet, // N4 (dry_player.h): i0 = the clip's slot, p = PlayerClip* or null (LiveHost owns it all along: the audio side hands it back when nothing plays it); with DryOn / DryOff in the dry commands' order
  PlayerOn,     // N4: i0 = voice, i1 = clip, i2 = flags, x = rate, y = gain, i64a = the start position (frames), nx.ofsSec / nx.durSec = from / to (FRAMES here, whole numbers), nx.dryFrom .. unused, nx.has = the caller's tag; at = when
  PlayerOff,    // N4: i64a = the voices (bit v), x = the fade in seconds; at = when
  Lxp,          // i0 = semitones (-128 .. 127); at = NOW always: it never waits in pend_, so no STOP / PLAY clears it. The audio side keeps it in lxA_ and gives it to every Seq it runs (Seq::setLx)
};
// n1/note-on-chop (live.h thunder_live_note_on_x): a hand-played note's shape, carried IN the NoteOn command (so a timed note waiting in pend_ keeps it, and a stop that clears pend_ drops it with the note: no
// side ring, no slot to give back). `has`: THUNDER_LIVE_NX_* bits; 0 for every other command. Members as thunder_live_note_x, checked by LiveHost::noteOnX.
struct LiveNoteX {
  uint32_t has = 0;
  uint8_t stMode = 0, stGrain = 0, stSx = 0, stRp = 0, stX = 0; int8_t stPt = 0;
  double ofs = 0, ofsSec = 0, durSec = 0, rel = 0, stBpm = 0, stBeats = 0, stGs = 0;
  float dryFrom = -1, dryGlide = 0, dryRel = 0, dryRsv = 0;   // DryOn only: glide from this note (< 0: none), its seconds, the pad's release in seconds (0: a drum pad)
};
struct LiveCmd {
  LiveCmdType type = LiveCmdType::Stop;
  uint8_t reserved[3] = {0, 0, 0};
  int32_t i0 = 0;
  int64_t at = -1;        // a frame on the host's timeline; -1 (THUNDER_LIVE_NOW): next quantum
  int64_t i64a = 0;
  int32_t i1 = 0, i2 = 0;
  double x = 0, y = 0;
  void* p = nullptr;
  LiveNoteX nx;           // NoteOn only (n1/note-on-chop): 72 bytes; the command grew from 56 to 128 bytes (the ring of 256: 14 KB -> 32 KB; pend_ 64: 3.5 KB -> 8 KB)
};
static_assert(sizeof(void*) != 8 || sizeof(LiveCmd) == 144, "LiveCmd is 144 bytes on a 64-bit host (56 before n1/note-on-chop's LiveNoteX, 128 before N1's dry members; 256 of them are the ring)");
constexpr uint32_t kLiveCmdRing = THUNDER_LIVE_CMD_RING;       // 256: Spsc needs a power of two
constexpr int kLiveCmdWait = THUNDER_LIVE_CMD_WAIT;            // 64: timed commands waiting (audio only), kept in RING order (not sorted by `at`): the due ones are applied in the order sent
constexpr uint32_t kLiveFxParamRing = THUNDER_LIVE_FXPARAM_RING;   // 64
constexpr int kLiveQuantum = kRenderQuantum;                   // 128
constexpr double kDefaultLead = 0.25;                          // the runner's default look-ahead in seconds (thunder_live_lead sets it, 0.05 .. 2)

// fx_param does not fit a LiveCmd (12 doubles): its own ring, drained in step 1 in the same pass as the commands (a param with `at` goes into FxHost::psetAt, which keeps its own 256-entry queue by time).
struct LiveFxParam { int32_t track = 0, slot = 0; int64_t at = -1; double p[12] = {0}; };
/* PP: thunder_live_fx_values. One fixed-size record (copied, ~1.2 KB: a pump slot's value list is up to 280 floats): the pump values as float32 (what the plugin takes), the modular ones as doubles (what FxEntry::mp holds). */
constexpr uint32_t kLiveFxValuesRing = THUNDER_LIVE_FXVALUES_RING;   // 16
struct LiveFxValues { int32_t track = 0, slot = 0, kind = 0, n = 0; int64_t at = -1; float pv[kPumpMaxParams] = {0}; double mp[kModMaxParams] = {0}; };

/* ML (docs/port/MASTER-LEARN-NATIVE.md): one pump-window subscription. Made with the host (F_EFFECTS), never reallocated. Three sides:
   AUDIO writes the triple buffer's back frame and the feeds' FIFOs (step 9), CONSUMER (fx_tel_poll's thread) takes the middle frame and reads the FIFOs, CONTROL publishes `gen` (0: off). Wait-free both ways. */
constexpr int kFxTelSubs = THUNDER_LIVE_FXTEL_SUBS, kFxTelRings = THUNDER_LIVE_FXTEL_RINGS, kFxTelMax = THUNDER_LIVE_FXTEL_MAX;
constexpr uint32_t kFxTelFifo = 8192;   // samples per feed (a power of two): more than 5 reports at 48 kHz, 2.6 at 96 kHz
struct FxTelFrame { uint32_t gen = 0, seq = 0; int32_t track = 0, slot = 0, pt = 0, len = 0, lat = 0, nRings = 0; uint32_t ringPos[kFxTelRings] = {0}, ringW[kFxTelRings] = {0}, ringFrom[kFxTelRings] = {0}; uint32_t lost = 0; float t[kFxTelMax]; };
struct FxTelSub {
  std::atomic<uint32_t> gen{0};                        // CONTROL writes (release): the watching in force, 0 = none; CONSUMER reads (acquire): a frame of another gen is never handed out
  FxTelFrame buf[3];                                    // the triple buffer
  std::atomic<uint32_t> mid{1};                         // the middle frame's index | 4 when it holds a frame the consumer has not taken
  float fifo[kFxTelRings][kFxTelFifo];                  // the sample feeds
  std::atomic<uint32_t> fw[kFxTelRings], fr[kFxTelRings];   // write (audio) / read (consumer) counts of each feed, wrapping
  // AUDIO ONLY
  bool on = false, first = true; int track = 0, slot = 0, pt = 0, back = 0; uint32_t mask = 0, agen = 0, seq = 0, lost = 0, bk = 0; int64_t due = 0; uint32_t rp[kFxTelRings] = {0}, from[kFxTelRings] = {0};
  // CONSUMER ONLY
  uint32_t front = 2, cgen = 0;
  FxTelSub() { for (int k = 0; k < kFxTelRings; k++) { fw[k].store(0); fr[k].store(0); } }
};
/* n1/chains-readouts: the chains telemetry frames (live.h section 11). Made with the host (F_CHAINS), never reallocated. AUDIO writes the triple buffer's back frame at the asked rate (postChainsTel), CONSUMER (chains_tel_poll's thread)
   takes the middle frame, CONTROL publishes `gen` (0: off). Wait-free both ways, as FxTelSub. bufGen[i] is the generation frame i was made for: a frame of an earlier watching is never handed out. */
struct ChainsTelBank {
  std::atomic<uint32_t> gen{0};
  thunder_live_chtel_frame buf[3]; uint32_t bufGen[3] = {0, 0, 0};
  std::atomic<uint32_t> mid{1};                        // the middle frame's index | 4 when it holds a frame the consumer has not taken
  chains::TelMerge merge;                              // AUDIO: the merge's scratch
  bool on = false; int track = -1; double hz = 16; uint32_t agen = 0, seq = 0, bk = 0; int64_t due = 0;   // AUDIO ONLY
  uint32_t front = 2;                                  // CONSUMER ONLY
};
struct FxHoldWait { int track, slot, pt, kind; float a, b, c, d; int tries; };   // ML: a hold that met the pump gate closed (AUDIO ONLY)

// The chains host's parameter edits (C2 R8): one record per `param` op, in its own ring, drained at step 1 AFTER the commands (a param sent after a commit meets the new patch). id / name are NUL-terminated and fit
// (the control side judges: an id or a name that does not fit is not representable). Every node gets every record (ChainsHost::param).
struct LiveChainParam { char id[48]; char name[32]; double v; uint32_t gen; };   // gen: the control side's count of WHOLE-PATCH plans handed over when the record was pushed (V3a)
constexpr uint32_t kLiveChainRing = THUNDER_LIVE_CHAIN_RING;   // 256

// Everything a PLAY needs that is made on the control side. Heap object, created by play(), handed to the audio side in LiveCmd::p, returned through playBack_ and deleted by collect().
struct PlayPlan {
  std::shared_ptr<const Song> song;                  // mixer.load(*song) at the play (audio, at once); the Seq itself travels in the SongSnap published by the same call
  MasterChainConfig master;                          // master_chain_from_song(song.mst, song.limiter); used when F_MASTER
  FxPlan* fx[kSongNT + 1] = {nullptr};               // the song's track and master effects (FxHost::planFromSong); null: the track keeps what it has; committed at the play (audio), then returned
  bool hasMaster = false;
  bool lowLat = false;                               // LOW LATENCY: the master chain's safety limiter at its short look-ahead (MasterChain::setLowLatency), applied with `master` at the play
  ChainsPlan* chains = nullptr; ChainsHost* chainsHost = nullptr;   // C2: the play's chains plan (null: none needed), committed at the play (audio) or at its drop, returned with the PlayPlan; ~PlayPlan settles and deletes it (control; chainsHost outlives every plan)
  PdcPlan pdc; PdcMode pdcMode = PdcMode::Auto;      // pdc_plan(bus, slots of `fx` as planned, sr, mode)
  std::vector<SeqEvent> chase;                       // CHASE: the effect / mixer / chains / engine commands of the rows above a middle start row (seq_chase_fx), made on the control side, only READ by the audio side (tryStartPlay); freed with the plan on the control side
  int64_t t0 = -1; int spp = 0;
  bool chased = false;                               // S4: a song play from a row below the top (the page's `chs`): the chased ticks go to the chains' transport at the start
  uint64_t ord = 0;                                  // the play snapshot's ordinal: a track move published before it is committed before its plans, one published after it, after
  int link = 0; double linkBeat = 0;                 // n1/link-engine: 0 a play as before; 1 a play made while Link follow is on (tryStartPlay books it on Link's grid when Link is live); 2 a peer's start (linkService): the song's first beat on Link beat linkBeat
  int countIn = 0;                                   // REC-NATIVE: count-in beats (0 .. 8, checked by play()): the song starts this many beats after t0, which gets the first count-in click (tryStartPlay)
  uint64_t cfgOrd = 0;                               // P3: the control side's ordinal of this play's master / PDC configuration; a pdc_set / master_config published later has a higher one and wins (one counter, `cfgOrd_`)
  const SeqSession* sess = nullptr;                  // P2: identity of the PLAY's session: applyPlay starts the runner only on a snapshot of THIS session (an adopt stalled by a full return ring leaves the old Seq current)
  ~PlayPlan();                                       // control: deletes any plan the audio side did not take; a chains plan is settled first (committed or abandoned: ChainsHost::settle) and deleted
};

// A PDC plan or a master configuration published beside the song: one slot each (rt/snap.h SnapSlot<T>, plain adopt()), adopted at step 2.
struct LivePdcMsg { PdcPlan plan; PdcMode mode = PdcMode::Auto; uint64_t ord = 0; };   // ord: see PlayPlan::cfgOrd
struct LiveBusMsg { BusPlan plan; };                 // built from the song's chain patch by song_publish; published with it
struct LiveMasterMsg { MasterChainConfig cfg; uint64_t ord = 0; };

// An event record waiting for poll(): fixed slots so that the audio side writes one without allocating. `bytes` of `data` are valid (thunder_live_ev_* of live.h).
struct LiveEvSlot { uint16_t bytes = 0; alignas(8) uint8_t data[THUNDER_LIVE_EV_MAX] = {0}; };   // (the record is 8-aligned in the slot)
constexpr uint32_t kLiveEvRing = 1024;               // 330 KB; a full ring refuses the NEWEST record (stats.evt_dropped); the critical ring is 64 records

// One step of the test dump (F_DUMP_STEPS): the head says how many raw events follow in the event ring. Raw SeqEvent copies (456 B each); the control side turns them into JSON in dumpStep().
struct LiveDumpHead { int64_t frame = 0; double t = 0, bpm0 = 0; int32_t tks = 0, n = 0; uint64_t validMask = 0 /* P2: the index of the step's first event in the circular event array */; double cTime = 0, cBase = 0, cBt = 0, cBtT = 0, cBpm = 0; /* P2: the Seq's clock after the step (the live-clock goldens hash it) */ };

// A font handed in with font_add: the bytes (sf::parse keeps a VIEW of them) and the parsed tables in one object, so that a shared_ptr<const sf::Font> that aliases `font` keeps the bytes alive too.
// N5: a font from thunder_live_font_make has no bytes (freed after the decode) but `pcm`, its one preset decoded: every pad on it shares that. held counts the tables and the PCM, once.
struct LiveFont { std::vector<uint8_t> bytes; sf::Font font; size_t held = 0; uint64_t used = 0, workUsed = 0; std::shared_ptr<const sf::PresetPcm> pcm; };

class LiveHost {
 public:
  // ======================================================================================================================================================================================================
  // CONTROL: life
  // ======================================================================================================================================================================================================
  // create(): thunder_live_create. Makes Players(&emptyPads, sr, maxVoices) (players.h:32) FIRST, setDropLate(true) (players.h:41, ruling D-4), then PadsHost::create(*players_) (pads_snap.h; it binds to that Players' voice pools and publishes an EMPTY snapshot, nullptr when the pools exceed kBoardMax), Mixer(sr, 128) (mix.h:94), the SongSnap slot,
  // the rings, the event buffers (SeqEvent[kRenderEvents], SeqStep), and by flag: thunder_midi_create(sr, err, errCap) (midi.h:79), FxBank(sr) + attach(mix, true) (fxbank.h:27), MasterChain(sr, 128) (chain.h:42) + Mixer::setMasterFx (mix.h:113,
  // chain.h:57), MeterBank(sr) (meter.h:40). LivePool::setIdleSkip stays on (live_pool.h:116). pe_prepare() (engine/layer_pe.h:20) is the audio thread's duty (process() does it on its first call).
  // nullptr, with `err`, on a bad option or no memory (nothing left allocated).
  static LiveHost* create(const thunder_live_opts& o, char* err, size_t errCap);
  // ~LiveHost(): the audio thread has stopped. No quantum is run (P4: the stop a shell owes is thunder_live_stop + one more process + a drain BEFORE destroy; a quantum here could not be seen). Frees everything: PadsHost's
  // destructor frees every buffer whatever the voices say (pads_snap.h), the SnapSlots free their snapshots (rt/snap.h:22), thunder_midi_free (midi.h).
  ~LiveHost();
  LiveHost(const LiveHost&) = delete;
  LiveHost& operator=(const LiveHost&) = delete;

  // collect(): thunder_live_collect. songSlot_.collect() (snap.h:24), padsHost_->collect() (pads_snap.h), pops playBack_ / fxBack_ and deletes them, empties the retired-song list of the midi handle through its own control
  // calls (a later thunder_midi_* control call does that: midi_api.cpp reap()). Returns the objects freed.
  int collect();
  int fxOutstanding() const { return fxOut_; }     // CONTROL (tests): effect plans handed to the audio side and not yet collected

  // ======================================================================================================================================================================================================
  // CONTROL: song
  // ======================================================================================================================================================================================================
  // songPublish(): thunder_live_song_publish. collect(); Song::load(text, len, &err, /*pageS*/ true) (song.h:92) into a new Song (new (std::nothrow)); vars via Json parse + SeqVars::load (seq.h:53) into varsCur_;
  // bus_plan(song.chainPatch, song.chainOn) (mix.h:70) into a LiveBusMsg. When F_MIDI: thunder_midi_set_song(midi_, text, len) (midi.h:84). Then by control state:
  //   idle:    songCur_ / varsCur_ replaced; a SongAck command queued (E_BUSY if the ring is full: the publish itself is kept).
  //   playing: SeqSession::publish(songSlot_, songCur_, varsCur_) (session.h:51): false = ring full -> E_BUSY, songCur_ unchanged; then busSlot_.publish(). sess_->sessionFull() (session.h:63) sets the stats flag and the
  //            one-time SESSION_FULL record request (audio posts it: a control-side flag in `noteSessionFull_`, read by the audio side with relaxed order).
  int songPublish(const uint8_t* song, size_t n, const uint8_t* vars, size_t varsN, int64_t rev, char* err, size_t errCap);

  // ======================================================================================================================================================================================================
  // CONTROL: pads (all of them stage into padsHost_; publish() is the only one the audio side sees)
  // ======================================================================================================================================================================================================
  // padSet(): PadsHost::setPad(pad, l, r, (int)frames, rate, nullptr, 0) (pads_snap.h). The budget is checked FIRST: heldBytes() + frames * (r ? 8 : 4) > budget_ -> E_LIMIT (before any allocation).
  int padSet(int pad, const float* l, const float* r, int64_t frames, double rate);
  // padTake(): NEEDS PadsHost::setPadTake(pad, float* mem, stereo, frames, rate) (NEW in P2, about 30 lines: PadBuf::mem is `new float[]` and freed with delete[] (pads_snap.cpp freeBuf), so a block from
  // thunder_live_alloc (= new (std::nothrow) float[]) is adopted as `mem` as it is; the finite check runs in place; no identical-data shortcut). Without it: E_UNSUPPORTED (THUNDER_LIVE_CAP_TAKE off).
  int padTake(int pad, float* block, bool stereo, int64_t frames, double rate);
  // LAYERED PADS (THUNDER_LIVE_CAP2_LAYERS; voice/layers.h). padLayers: thunder_live_pad_layers_set / _take, staged like a pad. padLayer: one layer's controls, written into the staged pad (atomics).
  int padLayers(int pad, const thunder_live_layers* d, void (*release)(void*), void* user, bool take);
  int padLayer(int pad, int layer, double gain, double lowCut, double highCut, double rampMs);
  // padKit(): PadsHost::setKit (pads_snap.h); padRoute(): setRoute (pads_snap.h). No allocation.
  int padKit(int pad, int choke, int syn, double rel);
  int padRoute(int pad, int route);
  // varSet(): a MUT / GEN variation. PadsHost has no standalone variation call: its variations travel with setPad (pads_snap.h, PadVarIn). LiveHost keeps, per pad, the pad's CURRENT samples (read from
  // padsHost_->padBuf(pad)->L() / R(), pads_snap.h) and the list of its variations (their data stays in the PadBuf; only the list of PadVarIn is rebuilt), and calls setPad again with the full list: one pad copy per
  // call until P1's open question 3 (variations as their own refcounted object) is done. 4096 variations at most.
  int varSet(int ii, int kind, int num, int pad, const float* l, int64_t frames, double rate);
  // padChop() / padHits(): padsHost_->chop().setLoop(pad, secs) / setHits(pad, n, pts, count) (seq/chop.h:21; pads_snap.h).
  int padChop(int pad, double loopSecs);
  int padHits(int pad, int nSlices, const double* pts, int count);
  // SOUNDFONT PADS (n1/live-soundfont; NEEDS THE AUDIO LEAD'S REVIEW). Everything here is CONTROL: the parse, the decode, the tables, the budget. The audio side sees a SoundFont pad only as the
  // `sf` entry of an adopted pads snapshot (PadsSnap::pads.sf[pad]: font, preset, PCM, params, epoch), exactly as the offline renderer's RenderPads::sf, and plays it with the SAME Players / SfPool code
  // (players.cpp dispatch -> sf::SfPool::note / render). The PadsHost mechanism of the sampler pads carries it: the preset is a PadBuf (pads_snap.h, cur_[1][pad]) that holds a shared_ptr to the
  // font and to the decoded PCM, so a replaced or cleared preset is RETIRED, not freed, until no voice slot of the SoundFont pool names its epoch (the board covers the SfPool's 32 slots too).
  // fontAdd(): LiveFont (bytes copied), sf::parse(bytes, n, font, false) (render_api.cpp thunder_render_add_font is the model). Budget: n + font.bytesUsed(), judged BEFORE the copy (n) and again after the
  //   parse (the tables). Returns the id (0 .. THUNDER_LIVE_MAX_FONTS - 1).
  // fontRemove(): E_ARG for an unknown id or while a pad's CURRENT preset comes from it. Its table entry goes at once; when a retired preset (a PadBuf a voice may still read) still holds the font, the font
  //   waits in fontZombies_ (its bytes still counted) and collect() frees it once nothing refers to it (shared_ptr use_count() == 1: every copy lives on the control thread).
  // padSf(): sf_pad_params (render/live_cfg.h, shared with the renderer), sf::sf_preset(font, bank, prog), sf::prepare_preset(font, pr, DecodeOpts (the renderer's defaults), pcm, keys) with presetBytes
  //   limited to the room the budget leaves (the old preset of the pad still counted: the new one is built beside it, so a failure changes nothing), then PadsHost::setSf(pad, shared_ptr<const sf::Font>
  //   aliasing the LiveFont, pr, shared_ptr<const sf::PresetPcm>, P, pcm->bytes + pcm->tableBytes). The route is NOT changed (live.h: set THUNDER_RENDER_ROUTE_SF too).
  // padSfClear(): PadsHost::clearSf (the preset retires as above); 0 when the pad had none.
  int fontAdd(const uint8_t* bytes, size_t n);
  // N5 (live.h A FONT MADE READY OFF THE CONTROL THREAD). fontMake: any thread, touches no host. fontTake: `f` is moved from only on success.
  static int fontMake(const uint8_t* bytes, size_t n, uint64_t room, std::shared_ptr<LiveFont>* out);
  int fontTake(std::shared_ptr<LiveFont>& f);
  int fontRemove(int fontId);
  int padSf(int pad, int fontId, int bank, int prog, const thunder_render_sf_params* params, const uint8_t* keys, size_t nkeys);
  int padSfClear(int pad);
  // padLive() (n1/live-engines-host; NEEDS THE AUDIO LEAD'S REVIEW): the pad plays its live engine (kinds 1..5: bass, vox, acid, mach, and since step C the pump synths' live twins) instead of the pad's buffer (the rendered twin stays the sampler's sound
  // for a pad with no node). The voice JSON is read by live_pad_config (render/live_cfg.h, the parse thunder_render_set_pad_live uses). The control side keeps the WANTED live pads (liveWant_); every change
  // REBUILDS a whole LivePool here (all wanted pads' nodes made on this thread) and offers it through livePend_ (an unadopted older offer is freed here). The audio side adopts it at the start of a quantum
  // whatever the state, also while a song plays (n1/live-swap, CAP_LIVE_SWAP), unless a play is stalled or an earlier swap's TAIL still sounds (adoptLivePool; Players::swapLive): the replaced pool keeps rendering as the tail until its
  // sounding notes end, new notes play the new pool; the replaced / retired pool comes back through liveBack_ and collect() frees it. A parameter-only change is not a rebuild (applyLiveParams). An unchanged voice (same kind, mask, JSON bytes): nothing done.
  // Budget: the nodes' estimated bytes (live_pad_bytes_estimate) of every wanted pad, with the pads' buffers, against max_pad_bytes (E_LIMIT, the want unchanged). padLiveClear: the want removed, rebuilt.
  int padLive(int pad, int kind, const uint8_t* json, size_t n, const thunder_render_live_params* params);
  int padLiveClear(int pad);
  // padLiveMasks() (n1/live-pad-masks): the wanted live pads' track masks (render.h track_mask rules, NO_TRACKS: no node) in ONE rebuild; unchanged: nothing offered. E_ARG (a bad entry), E_LIMIT, E_MEMORY: nothing changed.
  int padLiveMasks(const uint64_t* masks, int n);
  // padsPublish(): collect(); PadsHost::publish() (pads_snap.h): kFull -> E_BUSY, kNoMem -> E_MEMORY.
  // n1/native-render (live.h OFFLINE RENDER FROM THE LIVE HOST; render/render_snap.h): CONTROL. A copy of what a render needs (song and vars text, pads, variations, chop, SoundFont presets, live wants). 0 / E_STATE (no song) / E_MEMORY.
  int renderSnap(std::shared_ptr<LiveRenderSnap>* out);
  int padsPublish();

  // ======================================================================================================================================================================================================
  // CONTROL: transport
  // ======================================================================================================================================================================================================
  // play(): needs songCur_ (else E_STATE) and no uncommitted staged fx plan. collect(). sess_ = SeqSession::create(mode, SeqOpts{row, loop, once = false, live = false, wake = true, sim = false, only, track, sect, phrase, seed,
  // randomSeed, chop = nullptr (beginQuantum sets it each quantum)}) (session.h:37); sess_->publish(songSlot_, songCur_, varsCur_) (session.h:51; the first snapshot of a session is the starting Seq); spp = o.spp >= 0 ? o.spp :
  // midi_spp_for(*song, vars, row) (midi_spp.h:11: STEPS A SEQ, allocates); PlayPlan: master_chain_from_song(song.mst, song.limiter) (chain.h:36); per track FxHost::planFromSong(song.tfx[t] / song.mfx, bpm, 0) (fxhost.h:130, with
  // F_EFFECTS); pdc_plan(bus_plan(...), PdcSlot[] built from the FxPlan entries (FxPlan::entry(i): lat, bi >= 0, on; NOT FxBank::pdcSlots, which reads the audio thread's chain_), sr, mode) (pdc.h:39). Queues LiveCmd::Play.
  // controlPlaying_ = true. E_BUSY after the session was made: sess_ is dropped, the snapshot deleted by publish's rule (session.h:51), nothing else changed.
  int play(const thunder_live_play_opts& o);
  void testSetEvSeq(uint32_t v) { evSeq_ = v; }                 // TEST ONLY (no audio thread running): starts the record numbering at `v` (the 2^32 wrap)
  void setTestSeam(void (*f)(void*), void* user) { testSeam_ = f; testSeamUser_ = user; }   // TEST ONLY: `f` runs inside play(), between the push of the Play command and the publish of its snapshot (verify-283 F9)
  void setTestFxSeam(void (*f)(void*), void* user) { testFxSeam_ = f; testFxSeamUser_ = user; }   // TEST ONLY (single thread; P3b): `f` runs on the audio side between a quantum's command loop and the drain of fxParams_ (the window where the control side pushes fx_plan + fx_commit and then fx_param)
  void setTestCommandSeam(void (*f)(void*), void* user) { testCmdSeam_ = f; testCmdSeamUser_ = user; }   // TEST ONLY (single thread): `f` runs on the audio side between a quantum's command loop and its parameter drain (C2 L1: the window where the control side pushes a commit and then records)
  void setTestAudioSeam(void (*f)(void*), void* user) { testAudioSeam_ = f; testAudioSeamUser_ = user; }   // TEST ONLY (single thread): `f` runs on the audio side right after a started play was given back to the control side (R1: the window between giveBack and the state's store)
  void setTestTap(void (*f)(void*, Mixer&, int64_t), void* user) { testTap_ = f; testTapUser_ = user; }   // TEST ONLY (single thread): `f` runs in step 8 right after the voices were rendered into the mixer's inputs, with the ENGINE frame of the quantum (SongRenderer::setInputTap's place): the chains goldens' input signals
  size_t chEditedForTest() const { return chEdited_.size(); }   // TEST ONLY (control thread): the (id, name) pairs chain_edit remembers
  ChainsHost* chainsHostForTest() { return chains_.get(); }   // TEST ONLY: the chains host (events are injected, nodes inspected, only while no audio thread runs)
  uint64_t handNotesForTest() const { return handNotes_; }   // TEST ONLY (no audio thread running)
  uint64_t handShapedForTest() const { return handShaped_; }   // TEST ONLY: n1/note-on-chop, hand-played notes that carried a shape
  const Mixer& mixerForTest() const { return *mix_; }   // TEST ONLY: the mixer (its bus plan is the commit's alone with a chains host; read only while no audio thread runs)
  // freeBeats(): MOD PHASE FREE's persistent clock in beats (test and diagnostics: read it only while no process() runs)
  double freeBeats() const { return freeBt_; }
  // stop(): queues LiveCmd::Stop; controlPlaying_ = false (a later songPublish no longer reaches the sequencer).
  int stop(int64_t at);
  int hold(int64_t at);                              // LiveCmd::Hold
  int loop(bool has, int y0, int y1, int64_t at);    // LiveCmd::Loop: Seq::setLoop (seq.h:146)
  int bpm(double bpm, int64_t at);                   // LiveCmd::Bpm: Seq::setBpm (seq.h:159)
  int lead(double seconds, int64_t at);              // LiveCmd::Lead: lead_ = seconds (the runner's `lead` argument; render.h:173 `lead`)
  int perf(int what, int index, double v, int64_t at);   // LiveCmd::Perf: Seq::setXf / setMac / setFill (seq.h:170-172)
  // noteOn() / noteOff() (n1/note-on, THUNDER_LIVE_CAP_NOTE_ON): a HAND-PLAYED note. LiveCmd::NoteOn builds a SeqEvent on the audio side and gives it to Players::handNote (the song's own note() path: the pad's route, the track's mono
  // takeover and choke, the cap of four, the track's mixer strip, effects, chains and meters). No Seq is needed (idle or playing). Nothing allocates: a LiveCmd on the ring; it waits in pend_ if `at` is in the future.
  int noteOnDry(const thunder_live_dry_note* n);                        // N1 (live.h DRY NOTES)
  int noteOffDry(uint32_t voices, int cut, int64_t at);
  // N3 (live.h DRY NOTES, "live engines"; dry_live.h). CONTROL.
  int dryPadLive(int pad, int kind, const uint8_t* json, size_t n, double bpm);
  int dryPadLiveSet(int pad, int kind, const uint8_t* json, size_t n, double bpm);
  int dryPadClear(int pad);
  int dryPads(int32_t* pads, int cap) const;
  // N4 (live.h BUFFER PLAYER; dry_player.h). CONTROL.
  int playerOpen(int clip, int ch, int64_t frames, double rate);
  int playerData(int clip, int64_t off, const void* l, const void* r, int64_t n);
  int playerClose(int clip);
  int playerPlay(const thunder_live_player_note* n);
  int playerStop(uint32_t voices, double fade, int64_t at);
  std::vector<std::unique_ptr<PlayerClip>>& playerClipsForTest() { return plClips_; }
  size_t playerBytesForTest() const { size_t b = 0; for (const auto& c : plClips_) b += c->bytes; return b; }
  DryBus& dryForTestMut() { return *dry_; }
  const DryBus& dryForTest() const { return *dry_; }                     // TEST ONLY (no audio thread running)
  int noteOn(int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at);
  // noteOnX() (n1/note-on-chop, THUNDER_LIVE_CAP2_NOTE_CHOP): noteOn with a shape (live.h thunder_live_note_on_x): checked here, copied into LiveCmd::nx; the audio side sets the SeqEvent's ofs / SH_CHOP + SH_CUT /
  // SH_ST / SH_REL members, as the Seq's applyChop does for a song's note, before Players::handNote. x null or has 0: noteOn.
  int noteOnX(int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at, const thunder_live_note_x* x);
  int noteOff(int track, int colMask, int64_t at);
  // liveReady() (n1/live-pad-note-on, THUNDER_LIVE_CAP2_LIVE_PAD; live.h thunder_live_live_ready): the track masks of the live pads in the pool the audio side holds (liveHeldMask_), gen liveReadyGen_. Control thread;
  // no allocation; reads the offer slot once (an empty slot: the last offer was adopted).
  int liveReady(uint64_t* masks, int n, uint32_t* gen);
  int stopTrack(int track, int64_t at);              // LiveCmd::StopTrack: Players::stopTrack (players.h:47)
  // CLOCK FOLLOW (live.h section 10; clock_follow.h; docs/port/CLOCK-FOLLOW-NOTES.md)
  /* n1/spectrum-tap */ int scopeSet(const thunder_live_scope_spec& sp);   // CONTROL: LiveCmd::ScopeSet (validates, queues; applied at the top of the next quantum)
  /* n1/spectrum-tap */ int scopePoll(thunder_live_scope* out, float* mono, int cap);
  /* n1/track-analysers */ int trackScopeSet(const thunder_live_tscope_spec& sp);   // CONTROL (live.h section 11b): picks the slot (E_LIMIT when none), queues
  /* n1/track-analysers */ int trackScopePoll(thunder_live_tscope* out, float* mono, int cap);   // CONSUMER (one thread)   // CONSUMER (one thread): the newest window when a new one is ready (live.h section 11)
  int clockEnable(bool on);                          // CONTROL: LiveCmd::ClockCfg; the ring of clockIn() opens / closes at once
  int clockPlan(const thunder_live_play_opts* o, const thunder_live_clock_row* rows, int n);   // CONTROL
  int clockIn(uint64_t src, const uint8_t* bytes, int n, int64_t ns, int64_t hostFrame);       // CLOCK-IN thread (one at a time): wait-free, no allocation
  int clockStatus(thunder_live_clock_status* out) const;   // ANY thread
  // ABLETON LINK FOLLOW (live.h section 13; link_follow.h; docs/port/LINK-FOLLOW-NOTES.md)
  int linkEnable(bool on);                           // CONTROL: LiveCmd::LinkCfg
  int linkAudio(const thunder_live_link_tl& tl);     // AUDIO (between process calls): one sample of the session
  int linkTake(thunder_live_link_req* out);          // AUDIO (after process): the oldest request for the shell's session
  int linkStatus(thunder_live_link_status* out) const;   // ANY thread
  int lxp(int semitones);                            // LiveCmd::Lxp (at NOW): lxA_ = semitones and the running Seq's setLx (seq.h); live.h thunder_live_lxp

  // ======================================================================================================================================================================================================
  // CONTROL: mixer, effects, master
  // ======================================================================================================================================================================================================
  // mixSet(): LiveCmd::MixSet -> Mixer::set(MixSet{tr, key, i, v, ramp, at / sr}) (mix.h:132).
  int mixSet(int track, int key, double value, double ramp, int64_t at);
  // pdcSet(): pdc_plan(busCur_, slots from the staged / committed plans' entries, sr, mode) (pdc.h:39) into a LivePdcMsg, published on pdcSlot_; the audio side applies it with pdc_apply(mix_, plan, PdcApply{mode, live = true,
  // playing, now}) (pdc.h:48) at step 2.
  int pdcSet(int mode);
  // LOW LATENCY (thunder_live_low_latency): the control side's wish, taken by the next play() (FxHost::setLowLatency on the master's host before it is planned, PlayPlan::lowLat for the master chain).
  int lowLatency(int on);
  // FADE OUT WHEN IDLE (thunder_live_idle_fade): control side stores the wish and counts the input; the audio side (idleBegin / idleApply, in quantum / render) does the fade and the rest.
  int idleFade(int seconds);
  void idleTouch() { act_.fetch_add(1, std::memory_order_relaxed); }   // ANY thread: the user did something (a note, a play, the page's ping)
  double idleGainForTest() const { return idleG_; }   // TEST ONLY (audio side's value, read with no audio thread running)
  bool idleRestForTest() const { return idleRest_; }
  bool lowLatencyWanted() const { return lowLat_; }
  // fxPlan(): FxBank::host(t).planFromSong(Json slots, bpm, 0) (fxhost.h:130) with the slots JSON parsed into a JsonDoc kept until the commit; the FxPlan is staged in stagedFx_[t]. fxCommit(): LiveCmd::FxCommit with the plan.
  // NO C++ SUPPORT FOR THE WHOLE PATH: FxBank::load (fxbank.h:25) commits "now" (offline); the live path calls host(t).plan / commit directly (both public through FxBank::host, fxbank.h:21). FxHost::plan reuses objects of the
  // previous plan (fxhost.h:128), so every plan is committed in order (the E_STATE rule of live.h).
  int fxPlan(int track, const uint8_t* json, size_t n, double bpm);
  int fxCommit(int track, int64_t at);
  // fxParam(): pushes a LiveFxParam on fxParams_; the audio side calls FxHost::psetAt(at / sr, slot, p12) (fxhost.h:135).
  int fxParam(int track, int slot, const double* p12, int64_t at);
  // PP: fxValues(): judged against ppKind_ (the last planned chain), pushed on fxValues_; the audio side calls FxHost::psetPumpRt / psetModRt (fxhost.h) at the top of the quantum, after the commands (docs/port/PP-NOTES.md).
  int fxValues(int track, int slot, int kind, const double* v, int n, int64_t at);
  /* ML: the pump windows (thunder_live_fx_hold / fx_tel_on / fx_tel_off: CONTROL; fx_tel_poll: CONSUMER). Holds and subscriptions ride cmds_; the frames come back through telSubs_ (docs/port/MASTER-LEARN-NATIVE.md). */
  int fxHold(int track, int slot, const char* type, int kind, double a, double b, double c, double d);
  int fxTelOn(int track, int slot, const char* type, int back, uint32_t mask);
  int fxTelOff(int track, int slot);
  int fxTelPoll(thunder_live_fx_tel* out, float* t, int tcap, float* rings, int rcap);
  /* n1/chains-readouts: chains_tel (CONTROL) and chains_tel_poll (CONSUMER), live.h section 11 */
  int chainsTel(int on, int track, double rate_hz);
  int chainsTelPoll(thunder_live_chtel_frame* out);
  /* ML-3d: what MASTER learned (docs/port/MASTER-LEARN-NATIVE.md 3(d)). learnNote: fxHold's bookkeeping (CONTROL); serviceLearn: called by collect() (CONTROL; may hold the pump gate for a few quanta while stopped); fxStatePoll: ANY thread. */
  void learnNote(int track, int slot, int pt, int kind, double a);
  int serviceLearn();   // per armed LEARN (stopped): stAsk WITHOUT the pump gate; only when it says stopped, silent and the instance exists is the gate taken (the ask repeated inside it, then pump::tel / state_get). No answer (-1): retried after 0.5 s, 1 s, 2 s, then every 4 s (noAns).
  int fxStatePoll(thunder_live_fx_state* out, char* text, int cap);
  int resamplePoll(thunder_live_resample* out, float* left, float* right, int cap);   // C4 (live.h 6c): ANY thread (rsMu_; never the audio thread)
  const uint32_t* learnReads() const { return learnR_; }   // ML-3d (tests, CONTROL): the reads by outcome: [0] got the text, [1] no answer, [2] not stopped / silent, [3] no MASTER, [4] still listening
  // masterConfig(): master_chain_from_song(Json mst, limiter) (chain.h:36) into a LiveMasterMsg on masterSlot_; the audio side calls MasterChain::configure (chain.h:44) at step 2. NOT BUILT: configure is "allocation-free, states kept"
  // but SongRenderer only calls it before the first block (render.h:128), a latency change has no PDC / output-delay path, and the quantum buffer's latency report would jump. Returns E_UNSUPPORTED until P3 builds it.
  int masterConfig(const uint8_t* mst, size_t n, bool safety);

  // ======================================================================================================================================================================================================
  // CONTROL: chains (C2; F_CHAINS)
  // ======================================================================================================================================================================================================
  // chainEdit(): thunder_live_chain_edit: the page's chnDiff `param` ops as records into chainParams_ (all or nothing); the audio side calls ChainsHost::param for each at step 1 (after the commands). chainsSong_ does NOT move.
  int chainEdit(const uint8_t* ops, size_t n, int64_t at);
  // n1/waves-live-edits (parity row 88; NEEDS FABLE REVIEW): thunder_live_waves_edit: one edit of the waves screen ({op:'param' | 'params' | 'text' | 'add' | 'remove' | 'connect' | 'disconnect' | 'rename' | 'batch', ...}, the page's
  // wvLiveMod / WavesLiveProc {ed}) on every waves live pad, heard while playing. `doc`: the patch after the edit (the page's WV.live), needed for a structural op. live.h has the contract.
  int wavesEditSong(const uint8_t* ed, size_t n, const uint8_t* doc, size_t dn);
  int wavesEdit(const uint8_t* ed, size_t n, const uint8_t* doc, size_t dn);

  // ======================================================================================================================================================================================================
  // CONTROL: MIDI, events, test
  // ======================================================================================================================================================================================================
  thunder_midi* midi() { return midi_; }             // owned; valid until ~LiveHost
  int midiLead(double seconds);                      // thunder_midi_set_lead (0.005 .. 1.2: the cap went from 0.5 s to 1.2 s in P4, ruling D6); E_STATE without F_MIDI, E_ARG out of range, E_BUSY when the midi command ring is full
  int64_t midiDrain(thunder_midi_msg* out, int64_t cap);   // thunder_live_midi_drain: thunder_midi_drain (CONSUMER, one thread); E_STATE without F_MIDI
  int meters(double rateHz);                         // LiveCmd::Meters: MeterBank::setRate (meter.h:44)
  /* NC */ int metro(const thunder_live_metro_spec& sp);   // LiveCmd::Metro (CONTROL): validates (E_ARG), queues; applied at the top of the next quantum
  /* M1 */ int metersSet(const thunder_live_meters_spec& sp);   // LiveCmd::MetersSet (CONTROL): validates (E_STATE without F_METERS, E_ARG), queues; applied at the top of the next quantum
  void hostStats(int outLatencyFrames, int underruns) { outLat_.store(outLatencyFrames, std::memory_order_relaxed); under_.store(underruns, std::memory_order_relaxed); }   // ANY thread
  int poll(void* buf, int cap);                      // CONSUMER: pops evRing_ and copies whole records
  int dumpStep(char* json, int cap);                 // TEST: pops dumpHeads_ / dumpEvs_, writes the golden's JSON (tests/golden/seq-*.json format)
  int64_t engineOffset() const { return offPub_.load(std::memory_order_relaxed); }   // ANY: hostFrame - engineFrame, ONE 64-bit atomic written by process() when it changes (first anchor, re-anchor); thunder_live_engine_offset
  bool statsGet(thunder_live_stats* out) const;      // ANY: relaxed loads of pub_[] + the control side's own counters + padsHost_->buffers() / retired() (pads_snap.h) + bytes held

  // ======================================================================================================================================================================================================
  // AUDIO
  // ======================================================================================================================================================================================================
  // process(): thunder_live_process. Validates; re-anchors if frame0 != expected (counts it); then like SongRenderer::block (render.cpp:83): while frames remain, render a quantum into q_ when qRead_ is at the end
  // (quantum()), copy what the call needs. Frames > 128 are cut into quanta; the samples do not depend on the call size.
  int process(float* l, float* r, int frames, int64_t frame0, int64_t wallNs);

 private:
  LiveHost() = default;

  // ---- the quantum (audio): the nine steps of live.h, in order (P2: the bodies are in live_host.cpp; the signatures below are the ones the bodies needed, the contract text is the comment of each) -----------------------
  void quantum();                                    // template: SongRenderer::quantum (render.cpp:93-120)
  void applyCommands(int64_t qStart, int64_t qEnd);  // step 1: pop cmds_ into the waiting list / apply what is due, in ring order (see applyOne)
  void applyOne(const LiveCmd& c, int64_t qStart);   // the switch: Play -> applyPlay; Stop -> runner stop, players_->stopAll(at), mix_->songLanesReset(), clockStop(at), state IDLE, STATE record; Hold -> runner_.hold();
                                                     // Loop / Bpm / Perf -> the running Seq's setters; Lead -> lead_; StopTrack -> players_->stopTrack; MixSet -> mix_->set; SongAck -> a SONG record. (P3: FxCommit, Meters)
  void applyPlay(PlayPlan* p, int64_t qStart);       // adopt the play's snapshot (tryStartPlay), runner_.start, setTime(t0), mix_->load, tempo seed, STATE PLAYING; a play whose snapshot cannot be adopted yet is kept (stalledPlay_)
  bool tryStartPlay(PlayPlan* p, int64_t qStart);
  void resetFxLanes(double at);                       // AUDIO THREAD: every effect host's command lanes back to rest (Stop, and the start of a play)
  void retryStalledPlay(int64_t qStart);
  void noteSongAdopted(int64_t qStart);              // ONE SONG record for the newest rev adopted (none for the snapshot an IDLE publish already acknowledged)
  void adopt(int64_t qStart);                        // step 2: seq_adopt; seqGone() if the Seq was dropped; padsHost_->beginQuantum(*players_, runner_.seq()) every quantum; busSlot_; PADS record
  void dispatch(const SeqEvent& e, const Seq& seq, const Song& song);   // SongRenderer::dispatch (render.cpp:28) without the effects bank
  SeqPump stepLoop(double t0, int64_t qStart);       // step 5: runner_.pump(t0, lead_, evs_, kRenderEvents, step_, onStep); onStep: dump copy, ROWS bookkeeping, then dispatch() each event
  void notePos(const SeqStep& st);                   // a played step: the ROWS record and the POS bookkeeping
  void notesPost(const SeqEvent* evs, int k, const SeqStep& st, const Song& song);   // N1, only when notesOn_: the step's notes as up to 3 NOTES records (stack buffer, post())
  void heldRecord(double heldT, int64_t qStart);     // EXACT STOP: the HELD record
  void dumpCopy(const SeqEvent* evs, int k, const SeqStep& st, const Seq& sq, int64_t qStart);   // F_DUMP_STEPS
  void songEnded(double t0, int64_t qStart, const SeqPump& pr);   // step 7: Players::songOver once, STATE ENDED, the 0.3 s timer -> IDLE, STOPPED arg 1
  void render(double t0, int64_t qStart);            // step 8: players_->render into the mixer's inputs, mix_->render
  void post(void* rec, int bytes);                   // step 9: stamp `bytes` and `seq`, push into evCrit_ (STATE, HELD, SONG, PADS, ERROR) or evRing_; a full ring refuses the newest and counts it
  void postState(int64_t f, int state, int arg);
  void postSong(int64_t rev, int64_t f);
  void afterBlock(int64_t qStart);                   // step 9: CLOCK (10/s), POS (30/s), LATE (4/s), publish pub_[], state_ (P3: METERS)
  void publish();                                    // pub_[] <- the audio side's counters (relaxed stores)
  void reanchor(int64_t frame0);                     // process(): the host timeline moves (off_ only: nothing in the engine does), count, ERROR record (live.h TIME)
  void dropSeq();                                    // the runner lets go of its Seq (stop, ENDED timeout, a new play); seqGone() follows in the next adopt()
  void giveBack(PlayPlan* p);                        // a PlayPlan back to the control side (playBack_)
  // ---- P3: effects, master chain, PDC, meters (audio) ----
  void commitFxLive(int track, FxPlan* pl, int64_t qStart);   // FxBank::commitLive + the master hook rule; the plan stays with its owner (PlayPlan / the FxCommit command, which returns it)
  void commitPlayFx(PlayPlan* p, int64_t qStart);             // every plan of a play, master first then the tracks (the order FxBank::load commits in); null entries are left alone
  void bookChase(const PlayPlan* p, const SongSnap& sn);       // CHASE: the commands above a middle start row, dispatched at the play (audio thread; PlayPlan::chase is read only)
  void commitWaitingFx(int64_t qStart, int track = -1);       // the FxCommits waiting in pend_ (all tracks or one) are committed in list order and returned; marked done (p = nullptr), not removed
  void dropPlay(PlayPlan* p, int64_t qStart);                 // a play that never started: its plans are committed anyway (the control side planned them against each other: FxHost::plan's rule), then it goes back
  void setMasterHook();                                       // Mixer::setMasterFx: the hook is on while the master chain exists or the master effects host has slots (SongRenderer::setEffects / setMasterChain)
  static void masterHook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds);   // SongRenderer::masterHook
  void applyPdc(int64_t qStart, bool nowGlide);               // pdc_apply(mix, pdcCur_, ...) at the mixer's time
  /* ML */ void applyFxHold(const LiveCmd& c); void applyFxTel(const LiveCmd& c); bool holdNow(int track, int slot, int pt, int kind, float a, float b, float c, float d); void retryHolds(); void copyFxTel();   // AUDIO
  void applyFxValues(int64_t qStart, uint32_t n);                        // PP: step 1, right after applyFxParams: drain fxValues_ (at most the n records of the pre-loop snapshot) into FxHost::psetPumpRt / psetModRt
  void applyFxParams(int64_t qStart, uint32_t n);                        // step 1: drain fxParams_ into FxHost::psetAt (after the commands, so a param sent after a commit meets the new chain)
  void clearWaiting(int64_t qStart);                          // a stop / a started play: the waiting list is cleared; an FxCommit in it is committed first (its plan must not be lost)
  int64_t latencyFrames() const;                              // the output's lateness behind the song: master chain + PDC trim + master pump effects (SongRenderer::latencyFrames)
  void postMeters();                                          // step 9: the bank's events as METERS records
  /* M1 */ void applyMetersSet(const LiveCmd& c);                // AUDIO, step 1: setLevels / setTelemetry on the hosts whose watching changed; METERS rate as `meters`
  /* M3 */ void postChainsMeters(int64_t qEnd);                  // AUDIO, step 9 after postFxMeters: CHLVL for the watched tracks that have a chains node (ChainsHost::popPeaks); nothing for the others
  /* n1/chains-readouts */ void applyChainsTel(const LiveCmd& c); void postChainsTel(int64_t qEnd);   // AUDIO: step 1 (the command), step 9 after postChainsMeters (the frame)
  /* M2 */ void postMasterMeters(int64_t qEnd);                  // AUDIO, step 9 after postChainsMeters: MASTERM for each message the mastering processor made (MasterProcessor::popMeter); nothing while unwatched
  /* M1 */ void postFxMeters(int64_t qEnd);                       // AUDIO, step 9 after postMeters: FXLVL / FXDYN for the watched hosts only (a copy of FxHost's own post; no pop for an unwatched host)
  // ---- C2: the chains host (audio) ----
  void commitChains(ChainsPlan* p, bool ramp = false);                 // AUDIO: ChainsHost::commit + the whole-patch count (V3a); ramp: the 20 ms CHN switch crossfade (n1/chn-ramp: a ChainsCommit)
  void applyChainParams(uint32_t n);                                    // step 1, after the commands (and after a stalled play has started): drain chainParams_ into ChainsHost::param
  // ---- P4: MIDI (audio) ----
  void midiOp(bool start, int spp);                           // step 1: queue a MIDI Start (play) or Stop (stop command) for step 4, in the order the commands were applied
  void midiBegin(double t0, int64_t qStart);                                  // step 4: the ENDED timer's stop, midi_begin, then the queued Starts / Stops DIRECTLY on the scheduler (same `now`, same figures, before the step loop)
  void midiEnd(double t0);                                    // step 6: midi_end(t0, the last Seq's time and tempo, alive)
  // ---- control helpers ----
  int push(const LiveCmd& c);                        // cmds_.push; E_BUSY + cmd_busy when full
  void refreshCtl();                                 // the control-side numbers statsGet reads
  void dropStagedVars(int pad);
  void noteFxPlanned(int track, const FxPlan* p);    // P3: the pump slots of the track's newest plan, for pdc_plan (control side)
  // C2 (control): what a play / a publish has to do for the chains, decided against chainsSong_ (R3) and made (R4..R6). chainsDecide() makes the plan (and the param records), changes NOTHING of the host's own state; chainsFinish()
  // moves chainsSong_ / chainsBus_ / chainsFeed_ forward and pushes the param records, only once the call can no longer fail; chainsAbandon() settles and deletes a plan that was not handed over.
  struct ChainsWork { ChainsPlan* plan = nullptr; bool hasPlan = false; uint32_t nodeMask = 0; std::vector<LiveChainParam> params; bool move = false; uint32_t feed = 0; BusPlan bus; std::shared_ptr<const Song> song; bool full = false; };
  int chainsDecide(const std::shared_ptr<const Song>& S, ChainsWork& w);   // 0, E_BUSY (a plan is in flight, or the edit ring has no room: counted), E_MEMORY; on an error `w` owns nothing
  void chainsAbandon(ChainsWork& w);
  void chainsFinish(ChainsWork& w, bool asCommand);   // asCommand: push the plan as a ChainsCommit (a publish); a play's plan rides in its PlayPlan

  // ============================================================================================================================================================================================
  // STATE
  // ============================================================================================================================================================================================
  // ---- THE FIRST MEMBER (destroyed last): the …waves runners' list, CONTROL ONLY. Whatever holds a runner (players_, dry_, the live pools and edit messages in flight) is gone before it: a runner leaves the list in its destructor.
  waves::WavesLiveList wavesLives_;                  // web audit M4: every runner this host made and has not freed; collect() serves them (WavesLive::collectRetired)
  // ---- constants (written in create(), read by both: no order needed) ----
  double sr_ = 48000; int maxBlock_ = 128; uint32_t flags_ = 0; uint64_t budget_ = 0, maxSongBytes_ = 0;

  // ---- CONTROL ONLY ----
  std::shared_ptr<const Song> songCur_;              // the last published Song; play() and songPublish read it
  JsonDoc varsDoc_; SeqVars varsCur_;                // the last published vars (SongSnap holds its own copy of SeqVars)
  std::shared_ptr<const std::string> songText_, varsText_;   // n1/native-render: the last published song / vars TEXT (immutable; renderSnap hands them to a render). CONTROL
  BusPlan busCur_;                                   // bus_plan of songCur_ (pdcSet and play use it)
  std::shared_ptr<SeqSession> sess_;                 // THIS play's session; null while idle
  void (*testSeam_)(void*) = nullptr; void* testSeamUser_ = nullptr;   // TEST ONLY: called in play() between the two statements of F9
  bool lowLat_ = false;                              // LOW LATENCY (control thread): lowLatency()
  std::atomic<uint32_t> act_{0};                     // FADE OUT WHEN IDLE: input counter (any thread, relaxed); the audio side compares it with actSeen_ at the start of each quantum
  std::atomic<int> idleSec_{0};                      // FADE OUT WHEN IDLE: the wish, seconds (0 off: the default until a shell says)
  uint32_t actSeen_ = 0; int64_t idleQ_ = 0; double idleG_ = 1, idleG0_ = 1; bool idleRest_ = false;   // AUDIO side: input seen, idle frames, the fade's gain (end / start of this quantum), the hosts at rest
  void idleBegin(double t0);                         // AUDIO, start of quantum()
  void idleInput(double t0);                         // AUDIO, after the command loop: input since idleBegin
  void idleApply(float* l, float* r, int n);         // AUDIO, in render(): the fade's gain on the quantum
  void idleRest(bool on, double t0);                 // AUDIO: every effect host's rest on / off
  bool controlPlaying_ = false;                      // control's view: a play was issued and no stop
  std::shared_ptr<const Song> chainsSong_;           // C2 CONTROL: the song whose chain patch and CHN flags the audio side has, or will have once what is in flight lands (moves forward only when a call returns OK)
  BusPlan chainsBus_; uint32_t chainsFeed_ = 0;      // C2 CONTROL: bus_plan(chainsSong_) and chains_feed(chainsSong_); a host that never planned: the default plan, 0
  uint32_t chFullSeq_ = 0;                           // C2 CONTROL (V3a): whole-patch plans handed over so far; every record is stamped with it AFTER a plan of the same call counted
  std::vector<std::pair<std::string, std::string>> chEdited_;   // C2 CONTROL (V2): the (module id, param name) pairs chain_edit sent since chainsSong_ last moved (at most 256; a 257th sets chEditAll_)
  bool chEditAll_ = false;
  bool chainsPlanned_ = false;                       // C2 CONTROL: a plan that makes nodes was ever handed over (R3 (a))
  FxPlan* stagedFx_[kSongNT + 1] = {nullptr};        // fxPlan() staged, fxCommit() moved to the ring
  int fxOut_ = 0;                                    // P3: FxCommit commands issued and their plans not yet collected (fxBack_ holds 64)
  /* PP CONTROL: the kind and value count of each slot of each track's (and the master's) LAST PLANNED chain, by the slot number: 0 none / tfx / core, THUNDER_LIVE_FXV_PUMP, THUNDER_LIVE_FXV_MOD. Written by ppNote (fxPlan, play), read by fxValues. */
  struct PpSlot { int16_t kind = 0, n = 0; bool locked = false; uint8_t nfix = 0; int16_t fixI[4] = {0}; float fixV[4] = {0}; };   // locked: the slot rides in the song (fx_pump_live_locked); fix*: the planned values of the indices that do (fx_pump_live_fixed)
  PpSlot ppKind_[kSongNT + 1][kFxSlots];
  void ppNote(int track, const FxPlan* p);
  void moveCtlTables(const int* from);               // CONTROL: the tracks moved (from[t] = the old number of the track at t)
  LiveFxValues fxvScratch_;                          // PP AUDIO: the record being applied (a member: 1.2 KB stays off the audio stack)
  PdcSlot ctlPdc_[kSongNT][kFxSlots]; int ctlPdcN_[kSongNT] = {0};   // P3: the pump slots of each track's LAST PLANNED chain (what pdc_plan reads; FxPlan::entry, not the audio thread's chain_)
  void (*testCmdSeam_)(void*) = nullptr; void* testCmdSeamUser_ = nullptr;
  void (*testFxSeam_)(void*) = nullptr; void* testFxSeamUser_ = nullptr;   // TEST ONLY (P3b)
  void (*testAudioSeam_)(void*) = nullptr; void* testAudioSeamUser_ = nullptr;
  void (*testTap_)(void*, Mixer&, int64_t) = nullptr; void* testTapUser_ = nullptr;   // TEST ONLY: setTestTap
  // SOUNDFONTS (CONTROL ONLY; n1/live-soundfont). fonts_: the table font_add fills (shared: a pad's PadBuf holds an aliasing shared_ptr to the font inside). fontZombies_: removed fonts a retired PadBuf still holds.
  // sfFont_[pad]: the font id of the pad's CURRENT preset (-1 none: set in create()); sfPcm_[pad]: its PresetPcm (for the per-font decode counters LiveFont::used / workUsed, given back when the preset is replaced or cleared).
  // fontBytes_: LiveFont::held of every font in fonts_ AND fontZombies_ (a budget term next to PadsHost::bytesHeld(), which counts the presets' PCM through PadBuf::held).
  std::shared_ptr<LiveFont> fonts_[THUNDER_LIVE_MAX_FONTS];
  std::vector<std::shared_ptr<LiveFont>> fontZombies_;
  int sfFont_[kRenderPads]; std::shared_ptr<const sf::PresetPcm> sfPcm_[kRenderPads];
  uint64_t budgetHeld() const;                       // everything the budget counts: PadsHost's buffers (sampler audio, variations, SoundFont PCM, retired ones too) + staged variations + live nodes + fonts
  void reapFonts();                                  // collect(): frees the zombies nothing refers to
  void sfForget(int pad);                            // the pad's current preset is dropped from the bookkeeping (decode counters given back, sfFont_ -1); allocation-free
  uint8_t sfKeys_[kRenderPads][128] = {}; bool sfKeysAll_[kRenderPads] = {};   // the key list of each pad's current preset (all: NULL was passed): the same preset again with the same keys is not decoded again
  size_t liveBytes_[kRenderPads] = {};               // LivePool::padBytes (live_pool.h:75) of each live pad (of the pool last built)
  size_t fontBytes_ = 0, liveBytesTotal_ = 0;        // the rest of the budget besides PadsHost's buffers (liveBytesTotal_: the nodes of the pool last built)
  // LIVE ENGINES (padLive): the control side's wanted live pads; the rebuilt pool goes to the audio side through livePend_ (exchange both sides: each pointer has ONE owner at any time), the pool it
  // replaced comes back through liveBack_ (audio stores only when it is empty; collect() exchanges it out and frees it). liveAdopted_: pools adopted (stats / tests).
  struct LiveWant { int kind = 0; uint64_t mask = 0; std::vector<uint8_t> json; LivePadConfig cfg; bool edited = false; };   // edited: wavesEdit changed cfg.wavesDoc since pad_live gave `json` (whose "waves" is the patch before)
  std::unique_ptr<LiveWant> liveWant_[kRenderPads];
  std::atomic<LivePool*> livePend_{nullptr}, liveBack_{nullptr};
  std::atomic<uint32_t> liveAdopted_{0};
  int64_t tailWaitF_ = 0; bool tailRelDone_ = false;   // AUDIO ONLY (F2): frames an offer has waited on a tail; whether the tail's held voices were released for it
  int rebuildLive();                                 // control: a new pool of every wanted pad, offered (E_LIMIT / E_MEMORY: nothing offered)
  // n1/live-pad-note-on (liveReady): CONTROL only. liveOffMask_: per pad, the tracks the pool offered last (seq liveSeq_) has a node on (live.h bits 0 .. 32; 0 none); liveHeldMask_: the same for the pool the audio
  // side is known to hold (seq liveHeldSeq_); liveReadyGen_ moves when liveHeldMask_ changes. liveHeldTake: the held pool is now the one offered as `seq` with masks `m`.
  uint64_t liveOffMask_[kRenderPads] = {}, liveHeldMask_[kRenderPads] = {};
  uint32_t liveHeldSeq_ = 0, liveReadyGen_ = 0;
  void liveHeldTake(const uint64_t* m, uint32_t seq);
  // n1/live-params: a voice change that keeps the pad's kind and track mask (and, for vox, the lyrics) is a PARAMETER update, heard at once while playing: the control side sends a LiveParamMsg
  // (made here, owned by whoever holds the pointer) through liveParams_; the audio side applies it to the pool in use (LivePool::setParams) at the top of the next quantum and hands it back
  // through liveParamsBack_; collect() frees it. Anything else (a new pad, a kind / mask / lyrics change, a clear) is the rebuild path above, heard after STOP.
  // n1/waves-live-edits (parity row 88): the same ring carries the waves screen's edits (so a Level update and an edit keep their order): wk 1 = parameter edits (wops, on every runner of the pad in place), wk 2 = a
  // STRUCTURAL edit (wset: the pad's new runner set, made and loaded HERE; after LivePool::wavesSwap it holds the OLD set, which the audio side keeps in wavesFadeHeld_ until the crossfade is over, then hands back:
  // freed in collect()). whash: the edited patch's hash. wbytes: what the old set holds (counted in wavesInflight_ until freed).
  struct LiveParamMsg { int pad = 0; uint32_t seq = 0; LivePadConfig cfg; int wk = 0; std::vector<WavesParamOp> wops; std::vector<std::unique_ptr<waves::WavesLive>> wset; uint64_t whash = 0; uint64_t wbytes = 0; };
  uint32_t liveSeq_ = 0;                             // control: counts the pools offered (LivePool::tag); a message carries the count at its push
  Spsc<LiveParamMsg*, 64> liveParams_, liveParamsBack_;
  static constexpr int kLiveParamsPerQuantum = 2;    // audio: updates applied per quantum (750 a second at 48 kHz; bounds the work a burst can put in one quantum)
  LiveParamMsg* liveParamHeld_ = nullptr;            // audio: a message applied whose hand-back found the return ring full (handed back first next quantum)
  LiveParamMsg* wavesFadeHeld_ = nullptr;            // audio: n1/waves-live-edits: a structural edit whose old runners are still fading out (handed back when LivePool::wavesFading is false; nothing after it is applied until then)
  std::atomic<uint32_t> wavesEditsApplied_{0};       // n1/waves-live-edits: edit messages the audio side applied (tests)
  uint64_t wavesInflight_ = 0;                       // control: n1/waves-live-edits: bytes of old runner sets not yet back (counted in budgetHeld)
  std::atomic<uint32_t> liveParamsApplied_{0};
  void applyLiveParams();                            // audio, step 1 (after adoptLivePool): allocation-free, lock-free
  void adoptLivePool();                              // audio, step 1: the offered pool when IDLE and silent (allocation-free)
 public:
  uint32_t liveAdoptedForTest() const { return liveAdopted_.load(std::memory_order_acquire); }   // TEST ONLY (any thread): pools the audio side has adopted
  bool livePendingForTest() const { return livePend_.load(std::memory_order_acquire) != nullptr; }   // TEST ONLY: a pool is offered and not adopted yet
  uint32_t liveParamsAppliedForTest() const { return liveParamsApplied_.load(std::memory_order_acquire); }   // TEST ONLY: parameter updates the audio side applied
  uint32_t wavesEditsAppliedForTest() const { return wavesEditsApplied_.load(std::memory_order_acquire); }   // TEST ONLY: waves edit messages the audio side applied (n1/waves-live-edits)
  uint64_t wavesInflightForTest() const { return wavesInflight_; }   // TEST ONLY (control thread)
  const waves::WavesLiveList& wavesLivesForTest() const { return wavesLives_; }   // TEST ONLY (control thread): the …waves runners collect() serves
 private:
  // P2: the control side's numbers that statsGet (ANY thread) reads: atomics, relaxed (each a valid value, the set not one instant)
  std::atomic<uint32_t> cmdBusy_{0};                 // stats.cmd_busy
  std::atomic<uint64_t> ctlPadHeld_{0}, ctlPadRetired_{0}, ctlSessionBytes_{0}, songPublished_{0}, ctlLiveBytes_{0};   // ctlLiveBytes_: n1/live-pad-masks (stats.live_bytes)
  std::atomic<int32_t> ctlPadBuffers_{0}, ctlPadRetiredN_{0};
  std::atomic<uint32_t> sessionFullFlag_{0};
  std::atomic<uint32_t> chPlans_{0}, chRefused_{0}, chOver_{0}, chBusy_{0};   // C2: stats.chains_plans / _refused / _over_budget / _busy (control writes, any thread reads)
  uint64_t songOrd_ = 0;                             // the ordinal of the last snapshot published (SongSnap::ord)
  bool sessionFullSeen_ = false;                     // control: the ERROR SESSION_FULL request was made for this play
  // P2: staged pad changes (control only). `padsDirty_`: something was staged since the last publish. Variations are staged here (ruling 6) and handed to PadsHost::setPad once per pad at padsPublish().
  uint64_t cfgOrd_ = 0;                              // P3: the ordinal of the last PDC / master configuration issued (play, pdc_set, master_config)
  bool padsDirty_ = false;
  struct VarStage { int ii = 0; char kind = 0; int num = 0, frames = 0; double sr = 0; std::vector<float> own; const float* data = nullptr; };   // `data` borrows the pad's current PadBuf (seeded) or points at `own`
  struct PadVars { bool active = false; std::vector<VarStage> v; };
  std::unique_ptr<PadVars[]> padVars_;               // kRenderPads
  size_t stagedVarBytes_ = 0;                        // bytes of the `own` copies: counted against the budget at once
  // STRETCH (n1/live-stretch; render/stretch.h, PadsHost::addStretch). The stretched pads are rendered HERE, on the control thread, and published with the pads; the audio thread only
  // looks them up (Players::note). Which ones: stretchPlan() (every stretched instrument of songCur_ at the tempos it can reach by itself: S.bpm, the literal TPO tempos, and the last
  // thunder_live_bpm tempo), run by songPublish, padsPublish and bpm(); and every key a note asked for through stAsk_ (a tempo nobody foresaw), served by collect().
  // A render publishes the pads at once ONLY when nothing is staged (padsDirty_ false): a staged pad change is the page's to publish (pads_publish), and the new buffers go with it.
  StretchAskRing stAsk_;                             // audio pushes (Players::setStretchAsk), control pops (collect)
  double stTempo_ = 0;                               // control: the last bpm() tempo (0: none yet)
  bool stUnpublished_ = false;                       // control: buffers were rendered and not published yet (a publish was not allowed or the ring was full): collect() tries again
  std::atomic<uint32_t> stRenders_{0}, stRefused_{0}, stBuffers_{0};   // stats.stretch_renders / stretch_refused / stretch_buffers (control writes, any thread reads)
  bool stretchPlan();                                // control: true when it rendered something
  int stretchAdd(int pad, const StKey& k, uint64_t pin);   // control: 1 rendered, 0 there already, < 0 refused (budget / table / memory: counted)
  void stretchServe();                               // control (collect): the asks, then the publish they need
  void stretchPublish();                             // control: publish the pads now if nothing is staged, else leave it to the page's pads_publish
  int64_t songRev_ = 0;                              // the rev of songCur_
  int playOut_ = 0;                                  // PlayPlans issued and not yet collected (play() allows 8: the ring that brings them back holds 8)
  std::atomic<bool> noteSessionFull_{false};         // control writes (relaxed), audio reads once a quantum: post the SESSION_FULL record

  // ---- CONTROL -> AUDIO (single producer, single consumer; Spsc / SnapSlot orders: release on publish, acquire on adopt) ----
  Spsc<LiveCmd, kLiveCmdRing> cmds_;                 // control pushes, audio pops
  Spsc<LiveFxParam, kLiveFxParamRing> fxParams_;     // control pushes, audio pops
  Spsc<LiveFxValues, kLiveFxValuesRing> fxValues_;    // PP: control pushes, audio pops
  /* ML */ std::unique_ptr<FxTelSub[]> telSubs_;       // F_EFFECTS: kFxTelSubs, made by create() (see FxTelSub for who touches what)
  /* ML */ struct TelCtl { int track = -1, slot = -1; } telCtl_[kFxTelSubs]; uint32_t telGenNext_ = 0;   // CONTROL ONLY: which slot each subscription watches
  /* ML */ FxHoldWait holdWait_[8]; int nHoldWait_ = 0; uint32_t fxHoldMiss_ = 0, fxHoldDrop_ = 0;   // AUDIO ONLY
  /* ML */ uint32_t telCursor_ = 0;
  /* n1/chains-readouts */ std::unique_ptr<ChainsTelBank> chTel_;   // F_CHAINS: made by create() (~250 KB)
  /* n1/chains-readouts */ bool chTelCtlOn_ = false; int chTelCtlTrack_ = -1; double chTelCtlHz_ = 0; uint32_t chTelGenNext_ = 0;   // CONTROL ONLY: the watching asked for last
  /* ML-3d */ struct LearnEnt { int track = -1, slot = -1, pt = -1; bool armed = false, sawPlay = false; int retries = 0, noAns = 0; int64_t nextNs = 0; };   // noAns: consecutive asks the audio side did not answer (back-off)
  /* ML-3d */ int stAsk(const LearnEnt& e, int& h);   // CONTROL: FxStateAsk round trip, no gate
  /* ML-3d */ LearnEnt learn_[8];                                  // CONTROL ONLY: the LEARNs started (fx_hold kind 3 a 1) whose result is not read yet
  /* ML-3d */ uint32_t stAskNext_ = 0, learnR_[5] = {0, 0, 0, 0, 0};                             // CONTROL ONLY: request numbers
  /* ML-3d */ std::atomic<uint32_t> stAskId_{0}; std::atomic<int32_t> stAskH_{-1}; std::atomic<int32_t> stAskReady_{0};   // AUDIO writes (H and READY relaxed, then ID release), CONTROL reads (ID acquire)
  /* ML-3d */ struct StateRec { int track, slot, pt; std::string text; };
  /* ML-3d */ std::mutex stMu_; std::deque<StateRec> stOut_;     // CONTROL pushes, any thread pops (fxStatePoll); never the audio thread
  /* C4 */ std::mutex rsMu_; std::deque<ChainsTake> rsOut_; uint32_t rsDropped_ = 0, rsHostDropped_ = 0;   // Resample takes: collect() (CONTROL) moves them here from ChainsHost::popTake, resamplePoll (any thread) hands them out; never the audio thread
                     // CONSUMER ONLY: fx_tel_poll's round robin
  SnapSlot<SongSnap> songSlot_;                      // control: SeqSession::publish; audio: seq_adopt; control: collect()
  SnapSlot<LiveBusMsg> busSlot_;                     // plain adopt()
  SnapSlot<LivePdcMsg> pdcSlot_;
  SnapSlot<LiveMasterMsg> masterSlot_;
  Spsc<LiveChainParam, kLiveChainRing> chainParams_; // control pushes, audio pops (applyChainParams)
  uint32_t chFullApplied_ = 0;                       // C2 AUDIO (V3a): whole-patch plans committed so far (ChainsCommit, tryStartPlay, dropPlay); a record with gen below it is stale
  uint64_t chStale_ = 0;                             // C2 AUDIO: stale records dropped
  PlayPlan* stalledPlay_ = nullptr;                  // AUDIO ONLY: a play whose snapshot could not be adopted yet (return ring full): retried at every quantum top
  PadsHost* padsHost_ = nullptr;                     // PadsHost::publish / collect: control; beginQuantum: audio (pads_snap.h): its own atomics (board_) and SnapSlot
  // ---- AUDIO -> CONTROL ----
  Spsc<PlayPlan*, 8> playBack_;                      // spent PlayPlans (audio pushes, control pops in collect)
  // TRACKS MOVED (web 884): a song publish whose MONO / POLY counts changed also moves the effect hosts (FxBank::moveAudio) and may renumber sidechain keys (fresh plans, which reuse the effects). Offered BEFORE
  // the snapshot (so it is visible whenever the snapshot is), taken by the audio side and done in the quantum that adopts that snapshot. Plans return one by one through fxBack_; the box through moveBack_.
  struct TrackMove { uint64_t ord = 0; TrackMove* prev = nullptr; int from[kSongNT + 1] = {0}; FxPlan* fx[kSongNT + 1] = {nullptr}; };   // prev: an older move the audio side never took (done first)
  static void dropMove(TrackMove* m);                 // CONTROL / teardown: frees a box and what it holds
  std::atomic<TrackMove*> moveBox_{nullptr}; TrackMove* moveHeld_ = nullptr;   // moveHeld_: AUDIO ONLY, taken but its snapshot not adopted yet
  Spsc<TrackMove*, 128> moveBack_;                    // (a chain is bounded by fxOut_ <= 64: only a move that holds plans is kept beside a newer one)
  bool fxDirty_[kSongNT + 1] = {false};              // CONTROL: the track's effects were sent by message since the last song publish / play (a move replans it even if the two songs agree)
  uint64_t lastPlayOrd_ = 0;                         // CONTROL: PlayPlan::ord of the last play
  void commitMoves(uint64_t upto, int64_t qStart);   // AUDIO: the held moves with ord <= upto, oldest first
  void commitMove(TrackMove* m, int64_t qStart);      // AUDIO: one box
  void takeMove();                                    // AUDIO: the offered box in front of the held chain
  void tracksMoved(const uint8_t* was, int64_t qStart);   // AUDIO: the adopted song has other tracks at these numbers than `was`
  Spsc<FxPlan*, 64> fxBack_;                         // committed FxPlans (their `retired_` objects go with them)
  Spsc<ChainsPlan*, 4> chBack_;                      // committed ChainsPlans of a ChainsCommit command (a play's plan comes back inside its PlayPlan): ONE plan is in flight, so room is guaranteed. Pushed after the commit (release), popped by collect() before the settle (acquire)
  // ---- AUDIO -> CONSUMER ----
  Spsc<LiveEvSlot, kLiveEvRing> evRing_;             // audio pushes records, the consumer thread pops (poll)
  Spsc<LiveEvSlot, 64> evCrit_;                      // the CRITICAL records (STATE, HELD, ERROR, SONG, PADS) only: own ring, so a flood of POS / METERS cannot drop one; poll merges the two rings by `seq`
  std::unique_ptr<SeqEvent[]> dumpEvs_; uint32_t dumpEvCap_ = 0;   // F_DUMP_STEPS: raw events, written by audio, read by control after it pops the matching head (the Spsc release / acquire orders them)
  std::unique_ptr<Spsc<LiveDumpHead, 1024>> dumpHeads_;
  uint64_t dumpWr_ = 0; std::atomic<uint64_t> dumpTail_{0};   // F_DUMP_STEPS: events written (audio) / consumed (control, release): the event ring is circular
  // ---- published numbers (audio writes with relaxed stores once a quantum; any thread reads: each value valid, the set not one instant) ----
  std::atomic<uint64_t> pub_[64];                    // stats.* of the audio side, in thunder_live_stats order
  std::atomic<int32_t> state_{THUNDER_LIVE_STATE_IDLE};   // audio writes (release), control reads (acquire): the state after the last quantum
  std::atomic<int32_t> outLat_{0}, under_{0};        // hostStats() writes, the audio side reads relaxed (CLOCK records)

  // ---- AUDIO ONLY (never touched by control after create(); create() builds them before the audio thread exists) ----
  std::unique_ptr<Players> players_;                 // players.h:30
  static int checkNoteX(const thunder_live_note_x* x, LiveNoteX* nx);    // CONTROL: the shape's bounds (0 or E_ARG)
  void applyDry(int64_t qStart);                      // AUDIO: the quantum's dry commands, in order, after the pads were adopted
  void dryLevel(float pk, int64_t qEnd);              // AUDIO: the DRYLVL records
  std::unique_ptr<DryBus> dry_;                       // N1: made by create(), before the pads host (its voices are on the epoch board)
  // N3, control: what each live slot of the dry bus was last asked to be; how many messages and pools are out (made, not freed yet); the order the pads were asked for in
  struct DryWant { int pad = -1; LiveWant w; double bpm = 120; size_t bytes = 0; uint64_t used = 0; bool stale = false, renewed = false; };
  std::unique_ptr<DryWant> dryWant_[kDryLiveSlots]; int dryMsgs_ = 0, dryPools_ = 0; uint64_t dryUse_ = 0;
  // N4, control: every clip made and not freed (the open ones and those still fading), and which is open under each name
  std::vector<std::unique_ptr<PlayerClip>> plClips_; PlayerClip* plOpen_[kPlayerClips] = {};
  void playerReports(int64_t qStart);   // AUDIO: the PLAYER records
  void dryRenew();   // from collect(): a fresh pool for a slot whose pool is spent
  void dryWavesEdit(const uint8_t* ed, size_t n);
  std::unique_ptr<LiveCmd[]> dryQ_; int nDryQ_ = 0;   // AUDIO: the dry commands popped this quantum (kLiveCmdRing)
  uint64_t dryNotes_ = 0, dryNoPad_ = 0;               // AUDIO: notes the bus took / found no pad (or a note the sampler refuses)
  float dryPk_ = 0; bool dryLit_ = false; int64_t nextDryAt_ = 0;   // AUDIO: the level's window
  std::unique_ptr<Song> handSong_;                   // n1/note-on: an empty Song for Players::handNote (a hand-played note names no instrument: ii = -1), made by create(); AUDIO reads it
  std::unique_ptr<ChainsHost> chains_;               // F_CHAINS: made by create() (control, before the audio thread); AUDIO: commit / beginBlock / event / param / play / stop / hook; CONTROL: plan / settle / ctlStats. DECLARED BEFORE mix_: destroyed after the mixer, whose hooks point into it (R14); every plan is settled and deleted in ~LiveHost's body, before either goes
  std::unique_ptr<Mixer> mix_;                       // mix.h:94 (made in create() with the rate and 128)
  std::unique_ptr<FxBank> fxBank_;                   // F_EFFECTS (fxbank.h:21)
  std::unique_ptr<MasterChain> mchain_;              // F_MASTER (chain.h)
  std::unique_ptr<MeterBank> meterBank_;             // F_METERS (meter.h)
  bool metersOn_ = false;                            // AUDIO: thunder_live_meters_want switched the bank on (it is fed and advanced only then)
  /* n1/spectrum-tap (live.h section 11). AUDIO: scopeOn_ / scopeWa_ / nextScopeAt_ are plain members of the audio thread. The ring (atomic floats: relaxed stores, so a reader that races a writer is defined; made zeroed by create)
     and the counters are what the CONSUMER reads: scopeW_ (frames written, release), scopeBase_ (engine frame at the end of the newest quantum minus scopeW_: constant while on), scopeSeq_ (windows made ready), scopeN_ (the window length). */
  std::unique_ptr<std::atomic<float>[]> scopeBuf_;
  bool scopeOn_ = false; uint64_t scopeWa_ = 0; int64_t nextScopeAt_ = 0; double scopeHz_ = 20;
  std::atomic<uint64_t> scopeW_{0}; std::atomic<int64_t> scopeBase_{0}; std::atomic<uint32_t> scopeSeq_{0}; std::atomic<int32_t> scopeN_{0};
  uint32_t scopeTaken_ = 0, scopeDelivered_ = 0, scopeLapped_ = 0;   // CONSUMER only
  void applyScopeSet(const LiveCmd& c);                       // AUDIO, step 1
  void scopeTap(const float* l, const float* r, int64_t qStart);   // AUDIO, end of step 8: writes the quantum's mono samples and paces the ready counter (called only while scopeOn_)
  /* n1/track-analysers (live.h section 11b). CONTROL: tsMu_ guards tsTrack_ (the slot table: the track each slot watches, -1 free); the audio thread never touches it. AUDIO: TScope's plain members. CONSUMER: the atomics and
     its own counters. One fixed ring per slot (made with the host, zeroed). */
  struct TScope {
    bool on = false; int track = -1; uint64_t wa = 0; int64_t nextAt = 0; double hz = 20;   // AUDIO
    std::atomic<uint64_t> w{0}; std::atomic<int64_t> base{0}; std::atomic<uint32_t> seq{0}; std::atomic<int32_t> n{0}, trk{-1};   // read by the CONSUMER
    uint32_t taken = 0, delivered = 0, lapped = 0;   // CONSUMER only
  };
  std::unique_ptr<std::atomic<float>[]> tsBuf_;   // THUNDER_LIVE_TSCOPE_SLOTS rings of THUNDER_LIVE_TSCOPE_RING
  TScope ts_[THUNDER_LIVE_TSCOPE_SLOTS];
  bool tsActive_ = false;   // AUDIO: any slot on (the one branch a quantum)
  std::mutex tsMu_; int tsTrack_[THUNDER_LIVE_TSCOPE_SLOTS] = {-1, -1, -1, -1}; int tsRr_ = 0;   // tsRr_: CONSUMER, the slot to look at first
  void applyTrackScopeSet(const LiveCmd& c);       // AUDIO, step 1
  void trackScopeTaps(int64_t qStart);             // AUDIO, end of step 8, only while tsActive_
  /* NC */ MetroClick click_;                           // AUDIO: the metronome click (live/metro_click.h): beat count, pending clicks, 2 voices; plain members, the audio thread only
  /* N1 */ bool notesOn_ = false; uint32_t notesDropped_ = 0;   // AUDIO: the NOTES kind is on (MetersSet); notes not reported since it went on (cumulative; carried in each NOTES record). Plain members: the audio thread only
  /* M2 */ bool mstWatch_ = false;                                // AUDIO: the MASTERM kind is on (MasterProcessor::setMeters(true) on the mastering processor); popped in step 9
  /* M3 */ uint32_t chWatch_ = 0; double chHz_ = 16; int64_t nextChAt_ = 0;   // AUDIO: tracks whose chains peaks are tapped (ChainsHost::setPeakWatch) and posted in step 9 at chHz_ (paced in whole quanta); nextChAt_ = the engine frame the next post is due at
  /* M1 */ uint64_t fxLvlWatch_ = 0, fxDynWatch_ = 0;           // AUDIO: bit t (32 = master) set by the last MetersSet: the hosts that have setLevels / setTelemetry on and are popped in step 9
  PdcPlan pdcCur_; PdcMode pdcMode_ = PdcMode::Auto; bool pdcHave_ = false;   // AUDIO: the PDC plan in force (the play's or pdc_set's); re-applied with playing = false at a stop
  int64_t playQ_ = -1;                               // AUDIO: the engine frame of the quantum a play started in (applyPdc: the 10 ms glide applies in that quantum only)
  uint64_t pdcOrd_ = 0, masterOrd_ = 0;              // AUDIO: the ordinals of the PDC / master configuration in force (a published message older than a play's own is ignored)
  thunder_midi* midi_ = nullptr;                     // F_MIDI: made by create(), a raw non-atomic pointer the audio side reads; it outlives every call (it is NEVER swapped: duty D-8 (e))
  SeqRunner runner_;                                 // runner.h
  std::unique_ptr<SeqEvent[]> evs_;                  // kRenderEvents (12288 x 456 B = 5.6 MB), allocated once
  std::unique_ptr<SeqStep> step_;
  std::unique_ptr<float[]> q_;                       // the last quantum: left then right (2 x 128)
  int qRead_ = kLiveQuantum;                         // how much of q_ the host has had (128: empty)
  // THE ENGINE'S OWN TIMELINE (U37 P2 round 2): qFrame_ counts ENGINE frames from 0 (the frames the engine has rendered, gapless); every time the engine sees (Seq, players, mixer, bookings, timers) is engine frame / sr.
  // The HOST's frame of an engine frame is engine + off_ (set at the first call, CHANGED by a re-anchor: nothing inside the engine moves). Conversions: process() (off_), applyCommands / applyOne / tryStartPlay (`at`, t0:
  // host -> engine), post() (every record's `f`: engine -> host), publish() (stats.frames).
  int64_t qFrame_ = 0;                               // the ENGINE frame the next quantum starts at
  int64_t off_ = 0;                                  // hostFrame = engineFrame + off_
  std::atomic<int64_t> offPub_{0};                   // AUDIO writes (relaxed, only when off_ changes), any thread reads (relaxed): off_ as ONE value (a torn read of two counters is what stats.frames - 128 * stats.quanta gave)
  int64_t nextFrame_ = 0, origin_ = 0;               // HOST frames: where the next process call must start; the frame0 of the first call / last re-anchor (stats.frame_origin)
  bool anchored_ = false, peReady_ = false;
  int64_t wallNs_ = 0;                               // process()'s wall_ns, copied into the next CLOCK record
  LiveCmd pend_[kLiveCmdWait]; int nPend_ = 0;       // timed commands waiting for their frame, in RING order (live.h TIME: commands apply in the order sent; `at` is a HOST frame); a stop or a started play clears the list (clearPend_); a 65th is applied at once and counted (cmdLate_)
  double lead_ = kDefaultLead;                       // the runner's look-ahead (render.h:173); the page sends its own (0.25 for the first 1.5 s of a play, then 0.10, 1.2 hidden)
  int stateA_ = THUNDER_LIVE_STATE_IDLE;             // the audio side's own copy of state_
  // CLOCK FOLLOW, AUDIO side (clockBlock): only the audio thread touches these
  struct ClockAudio { ClockEstimator est; ClockSource src; bool on = false, run = false, slave = false; uint32_t inK = 0; double inOff = 0; int inSpp = 0; double ext = 0; } ca_;
  void clockBlock(int64_t qStart);                   // step 1b: drain clk_ (the shell's records), apply the tempo / the stop at this block boundary, latch Start / Continue for the control side
  void clockTick(const ClockRec& r, int64_t qStart);
  void clockPost(int kind, double P);
  void clockService();                               // CONTROL (collect): the latched Start / Continue / Stop requests become play() / stop()
  Spsc<ClockRec, 1024> clk_;                         // the shell's reader thread pushes, audio pops
  Spsc<ClockReq, 16> clkReq_;                        // audio pushes, control pops
  std::atomic<bool> clkOn_{false};                   // control writes, the reader thread reads (the ring is closed while off)
  std::atomic<uint64_t> clkTicks_{0}, clkDropped_{0}, clkStarts_{0}, clkConts_{0}, clkStops_{0}, clkReqDrop_{0}, clkNoPlan_{0}, clkPlayErr_{0}, clkIgnored_{0};
  std::atomic<double> clkExt_{0};                    // the estimate (audio writes, any thread reads)
  std::atomic<int> clkRun_{0}, clkSlave_{0};
  // CONTROL only: what a Start plays, and the page's block table
  bool clkHasPlan_ = false, clkHasLast_ = false, clkInService_ = false, clkViaService_ = false; thunder_live_play_opts clkPlan_{}, clkLast_{}; std::vector<ClockRow> clkRows_; ClockReq clkPend_{0, 0, 0}; int clkPendTries_ = 0;
  // ABLETON LINK FOLLOW, AUDIO side (linkAudio / linkBlock / tryStartPlay / the STOP command): only the audio thread touches these
  struct LinkAudio {
    bool on = false, have = false, fresh = false, havePlay = false, wasPlaying = false, haveLt = false, peerStop = false;
    LinkTimeline tl; uint64_t tlQ = 0;               // the newest sample and the quantum count when it came
    double lt = 0;                                   // the session tempo last applied (the page's lk.lt)
    LinkDrift d; uint64_t nextDriftQ = 0;
    double catchEnd = 0, catchBt = -1;              // CATCH-UP after a tempo change: until engine time catchEnd (0: none); the booked beat last measured
    thunder_live_link_req rq[8]; int nRq = 0;        // requests for the shell (linkTake), oldest first
  } la_;
  bool linkLive() const;                             // AUDIO: on, a fresh sample, not a MIDI clock's slave
  double linkTFrame() const { return (double)(la_.tl.frame - off_) / sr_; }   // AUDIO: the engine time of the sample's frame
  void linkBlock(int64_t qStart);                    // step 1c: tempo, peer start / stop, drift
  void linkPush(int kind, double engineT, bool play);   // AUDIO: a request for the shell (engine time -> host frame)
  bool linkStart(PlayPlan* p, int64_t qStart, bool wasOn, double* t0);   // AUDIO (tryStartPlay): the start on Link's grid; false: not followed now (the play as before)
  void linkService();                                // CONTROL (collect): a peer's start becomes play()
  Spsc<LinkReq, 16> linkReq_;                        // audio pushes, control pops
  std::atomic<int> lkOn_{0}, lkLive_{0}, lkPeers_{0};
  std::atomic<double> lkTempo_{0}, lkSeqBpm_{0}, lkNudge_{0}, lkErr_{0}, lkSeqBeat_{0}, lkSeqBeatF_{0}, lkStartF_{0}, lkStartBeat_{0};
  std::atomic<uint64_t> lkSamples_{0}, lkStarts_{0}, lkPeerStarts_{0}, lkPeerStops_{0}, lkStopReqs_{0}, lkTempoF_{0}, lkDrifts_{0}, lkReqDrop_{0}, lkPlayErr_{0};
  // CONTROL only
  bool linkOnCtl_ = false, linkViaService_ = false, linkInService_ = false; double linkViaBeat_ = 0; LinkReq linkPend_{0, 0, 0}; int linkPendTries_ = 0;
  int lxA_ = 0;                                       // AUDIO: LIVE TRANSPOSE (the page's lxp.st) as the last LiveCmd::Lxp left it; a host state (kept over stop / play), given to every Seq the runner starts or adopts
  bool clearPend_ = false; uint32_t cmdsCleared_ = 0, cmdsNoSeq_ = 0; int64_t reanchorRecAt_ = -1;   // AUDIO: a stop / a started play asks applyCommands to clear pend_; counters; the quantum of the last REANCHOR record
  // MOD PHASE FREE (build 736): the free clock, in beats, kept across plays (AUDIO THREAD only): it advances only while a song plays; a stop, a song's end and a new PLAY add the beats played, the next play's Seq starts from it (setFreeBt). Renders never see it (0).
  double freeBt_ = 0;
  void accrueFree(double at);   // AUDIO THREAD: adds the running Seq's beats played at engine time `at` to freeBt_
  bool songOverDone_ = false; double endStopAt_ = -1;   // C4's songOver once; the MIDI stop 0.3 s later
  bool hadSeq_ = false;                              // AUDIO: a Seq was passed to beginQuantum and none has been reported gone since (-> seqGone() when the runner drops it)
  bool ackPend_ = false; int64_t ackPendRev_ = 0;     // AUDIO: SongAcks of this quantum: one SONG record, the newest rev
  bool ackValid_ = false; int64_t ackRev_ = 0;       // AUDIO: a SongAck posted this rev; a play that adopts the snapshot of that rev does not post a second SONG
  bool posDirty_ = false; int32_t posRow_ = 0, posStep_ = 0, posCr_ = 0; int64_t posF_ = 0;   // AUDIO: the last played step's place, for the POS record
  uint32_t lateLast_[4] = {0, 0, 0, 0};              // AUDIO: the counters of the last LATE record
  uint64_t seqDropBase_ = 0, adoptedOrd_ = 0;        // AUDIO
  // P4 (AUDIO ONLY): the MIDI scheduler's transport. step 1 queues, step 4 (midiBegin) applies right after midi_begin returns, before the step loop.
  struct MidiOp { bool start; int spp; };
  static constexpr int kMidiOps = 16;
  MidiOp midiOps_[kMidiOps]; int nMidiOps_ = 0;       // in the order the commands were applied; a 17th pushes the oldest out (counted nowhere: 16 plays and stops in ONE quantum cannot come from a real shell)
  bool midiOk_ = false;                               // midi_begin of THIS quantum succeeded (midiEnd and onStep run only then)
  bool midiBeginFailedOnce_ = false; uint32_t midiBeginFailed_ = 0;
  double midiSeqT_ = 0, midiBpm_ = 120;               // the last Seq's next step time and tempo (midi_end's arguments once the runner has no Seq: IDLE, HELD)
  uint32_t midiLateLast_[3] = {0, 0, 0};              // the counters of the last LATE record (late notes, late ticks, may_hang)
  int thread_prepares_ = 0;                          // process(): pe_prepare() on this thread's first call; stats.thread_prepares
  PlayerStats lastPlayerStats_;                      // for the LATE record (changed since last post)
  int64_t nextClockAt_ = 0, nextPosAt_ = 0, nextLateAt_ = 0;   // ENGINE frames: the next CLOCK / POS / LATE record is due at or after
  uint32_t evSeq_ = 0, evtDropped_ = 0, evtCritDropped_ = 0, cmdLate_ = 0, reanchors_ = 0;
  uint64_t handNotes_ = 0, handOffs_ = 0, handShaped_ = 0;       // n1/note-on: hand-played notes given to the players / offs (AUDIO writes; tests read them only while no process() runs)
  uint64_t cmdsApplied_ = 0, quanta_ = 0, calls_ = 0, steps_ = 0, events_ = 0, dumpDropped_ = 0;
  uint64_t lastPadsId_ = 0;
  RenderStats st_;                                   // the part of RenderStats the live host keeps (eventsIgnored)
};

}  // namespace thunder
#endif
