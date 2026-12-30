// THE SEQUENCER (N1, unit U07): index.html's makeSeq (core/seq-core.js is the copy this was ported from, build 616), statement
// for statement, quirks included. It reads an immutable Song (song/song.h), walks every track on its own clock and gives one
// step's events at a time: the notes, the commands turned into automation for the player, the PERFORM scenes / macros / LFOs /
// parts, the engine targets. The goldens tests/golden/seq-electro*.json (made by the JS) are met exactly: ctest `seq`.
//
// REAL-TIME RULES. The constructor allocates and parses (control thread). step() allocates nothing, takes no lock and does no
// I/O: all per-track and per-song state lives in storage sized at construction. Where the JS grows without bound:
//   - the step's event list: the caller's buffer (cap events); more are counted in `dropped` (and the step's `dropped`);
//   - an arpeggio's [time, rate] pairs (at most 96 a row, as the JS): a pool of kSeqTracks x 96 owned by the sequencer,
//     valid until the next step();
//   - the chance rolls' "how often has this track rolled here" map (rvs): one counter per place a roll can happen
//     (every song cell with a chain x 16 chain rows x 32 steps; in sect / phrase mode 33 x 16 x 32);
//   - NTH's and CND 1ST's "passes through this row" maps: one counter per track for every phrase row that holds an NTH, CND
//     or REP command (the only rows that can count).
//   None of these can overflow for a song that fits the format; a place that has no counter is counted in `dropped` too.
//
// RANDOM NUMBERS. The JS draws from Math.random() until a SED command seeds the stream. Here there is no unseeded source:
// SeqOpts::randomSeed seeds a Mulberry32 that stands for Math.random (the golden tool's coreSeeded uses 0x2545F491).
#ifndef THUNDER_SEQ_SEQ_H
#define THUNDER_SEQ_SEQ_H
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "rt/json.h"
#include "rt/rng.h"
#include "seq/chop.h"
#include "render/stretch.h"
#include "song/song.h"

namespace thunder {

class SeqSession;

constexpr int kSeqMT = kSongNT;              // the master column's track number (MT)
constexpr int kSeqTracks = kSongNT + 1;      // tracks 0..31 and the master column
constexpr int kSeqArpMax = 96;               // [time, rate] pairs of one arpeggio (the JS's own limit)
constexpr double kSeqBpmMin = 1e-3, kSeqBpmMax = 1e6;   // setBpm's clamp (see there)
constexpr int kSeqMacros = 8;                // PERF_MACROS
// the session's counter memory (session.h): a roll page is 16 chain rows x 32 steps; NTH / CND / REP counters live in chunks of 256 slots
constexpr int kSeqPageU32 = 512, kSeqChunkSlots = 256, kSeqMaxChunks = 512 /* 4096 phrases x 32 rows / 256 */, kSeqMaxIds = 4096;

enum class SeqMode { Song, Sect, Phrase };

// ---- the page's vars (index.html coreVars(): {vtrk, NSLOT, TFX: coreTfx()}) ------------------------------------------
struct SeqTfxParam { std::string k; double min = 0, max = 0; bool lfo = false; bool hasPi = false; int pi = 0; bool hasPb = false; std::vector<double> pb; };
struct SeqPumpParam { std::string s; double min = 0, max = 0, def = 0, skew = 0; int scale = 0 /* 0 linear, 1 'log', 2 'pow' */; int flags = 0; };
struct SeqTfxType { std::string type; bool pump = false; std::vector<SeqTfxParam> ps; bool hasPd = false; std::vector<SeqPumpParam> pd; };
struct SeqVars {
  bool vtrk = false;                         // a voice per track (pads follow the track, not the instrument)
  int nslot = 16;                            // NSLOT
  std::vector<SeqTfxType> tfx;               // TFX, as coreTfx() gives it
  void load(Json vars);                      // from {"vtrk":..,"NSLOT":..,"TFX":{..}} (control thread); missing members keep their values
  const SeqTfxType* type(std::string_view name) const;
};

// ---- makeSeq's options `o` --------------------------------------------------------------------------------------------
struct SeqAt { bool valid = false; int row = 0, cr = -1, phrase = -1, step = 0; };
// CHASE of FXS / FXV (22 Dec; makeSeq's o.fx0 / fxIn / fxOut): what the FXS and FXV commands of the rows above a start row left, read from the silent run's sequencer (seq_chase_fx) and
// handed to the Seq that starts at the row: each track's FXS selection, the last FXV value SENT for each slot and setting (fxvv) and the sweep starts (fxsw; -1: none). The two differ: a muted block's FXV is not
// sent but moves the sweep start; a wake after a gap and a JMP forget the sweep starts, while the effect stays where it was last sent. Plain data; control thread.
// CHASE of the running state (web audit S4, 28 Dec; makeSeq's o.st0 / stIn / stOut), carried in the same object: what the rows above set for the sequencer itself, as the step that reaches
// the row begins. st: any of it (stOut not null); the tempo (TPO, when not the song's), the ticks (TIC, when not the song's), LPB (0 none), the song's groove (GGR) and, for each track
// that plays then, its last instrument and its groove (GRV). A song started below the top lost them; Seq::stIn (or SeqOpts::fx0 with st) puts them back.
struct SeqFx0 {
  bool any = false; bool hasFxs[kSeqTracks]; uint8_t fxsS[kSeqTracks], fxsP[kSeqTracks]; int16_t fxvv[kSeqTracks][16][16], fxsw[kSeqTracks][16][16];
  bool st = false, hasBpm = false, hasTks = false, hasGrv = false; double bpm = 0; int tks = 0, lpb = 0, grv[2] = {0, 0};
  bool trHas[kSeqTracks], trHasGrv[kSeqTracks]; int trInst[kSeqTracks], trGrv[kSeqTracks][2];
  SeqFx0() { std::memset(hasFxs, 0, sizeof hasFxs); std::memset(fxsS, 0, sizeof fxsS); std::memset(fxsP, 0, sizeof fxsP); std::memset(fxvv, 0xff, sizeof fxvv); std::memset(fxsw, 0xff, sizeof fxsw);
    std::memset(trHas, 0, sizeof trHas); std::memset(trHasGrv, 0, sizeof trHasGrv); std::memset(trInst, 0, sizeof trInst); std::memset(trGrv, 0, sizeof trGrv); }
  bool carries() const { return any || st; }   // worth handing on (FXS / FXV or the running state)
};
struct SeqOpts {
  // Out of line (seq.cpp), so that fx0's reference count is only ever released by the core's own code. Inline, every file that holds a SeqOpts got its own copy of shared_ptr's release; the linker
  // may keep a copy built WITH rtti for the -fno-rtti core too, and UBSan's vptr check then reports control blocks the core made ("invalid vptr", a false positive, in 28 tests at once).
  SeqOpts(); SeqOpts(const SeqOpts&); SeqOpts& operator=(const SeqOpts&); ~SeqOpts();
  int row = 0;                               // song: the row PLAY starts on (below the top: CHASE)
  bool hasLoop = false; int loopY0 = 0, loopY1 = 0;   // loop {y0, y1}: song rows, chain rows (sect) or steps (phrase)
  bool once = false;                         // a render: stops at the end instead of wrapping
  bool live = false, sim = false;            // live play (wake, live transpose); sim: no audio (the golden runs)
  bool wake = false;                         // the native live host's PLAY: wake() as the page's live play does (late-starting tracks), without the rest of `live` (perf state, live transpose, chop)
  bool hasOnly = false; uint64_t only = 0;   // BUS PLAY: bit t = track t plays
  int track = 0, sect = -1, phrase = -1;     // sect / phrase mode
  bool hasSeed = false; uint32_t seed = 0;   // o.seed: this PLAY's chance seed (else drawn from the random stream)
  uint32_t randomSeed = 0x2545F491u;         // stands for Math.random (see above)
  bool seedRand = false;                     // RENDER SEED (build 824 / n1/render-seed): with hasSeed, `seed` also seeds the old stream rnd() (rbase_), as the JS makeSeq's `rbase` from o.seed. false: unchanged (Mulberry32 mrand_ stands for Math.random)
  int lx = 0;                                // lxp.st: the live transpose (used when live or wake); the Seq's starting lx_ (setLx changes it later: the live host's thunder_live_lxp)
  bool hasAt = false; int atRef = 0; SeqAt at[kSeqTracks];   // o.at / o.atRef: each track where it was (a hand-over)
  double freeBt = 0;                         // MOD PHASE FREE (build 736): the free clock's beats at bt 0 (o.freeBt: the live host's persistent clock; 0 for every render and sim run; junk is 0)
  const SeqChop* chop = nullptr;             // the pads' loop lengths and slice points (chop.h); borrowed, must outlive every Seq built from these opts. null: no pad has chop data
  std::shared_ptr<const SeqFx0> fx0;         // o.fx0 (and o.st0, when fx0->st: S4): what FXS / FXV and the running state left above `row` (song mode, row > 0; else ignored). A session's Seqs share it; never freed on the audio thread (the Seqs and the session are not)
};

// N1 review B4: the most events one step() can write, so that no step drops one (a dropped OFF / STP hangs a live note). Worst case the
// song format allows, per track (33: the 32 tracks and the master column):
//   notes     4 columns x 64 hits (RET: the first and at most 63 more)                      = 256
//   one row   OFF / SKP 1, TVL TPN STP 3, FXV 1, PGM MPB MAT + 4 CC 7, CHC 15 x 2 = 30,
//             ENG 4, FXC 16 (FXSLOTS 8, a switch and a parameter each)                       =  62   (the master column has fewer)
//   per track 256 + 62 = 318; x 33 tracks = 10494; + BEAT 1 = 10495.
// The PERFORM events (PRT part snapshot, scenes, macros, locks, LFOs) are bounded by the song, not by the format (review C6): the
// rest of the 12288 is theirs (1793). Past that the events are still counted (Seq::dropped, RenderStats::seqDropped), never silent.
// 12288 x sizeof(SeqEvent) (456 B since the chop members, was 416) = 5.6 MB, allocated once with the renderer.
constexpr int kSeqStepEvents = 12288;
// CHC events: p 1-15 is the BYP switch b1..b15, p 16-23 (kSeqKnobBase + N) the patch knob k1..k8 of KN1-KN8 (v 0..1; -1 the patch's own). A row may add 8 more (KN1-KN8, one each, no end event): 33 x 8 = 264 within the 1793 spare.
constexpr int kSeqKnobBase = 15;

// ---- events ----------------------------------------------------------------------------------------------------------
enum SeqEvType : uint8_t { SEV_BEAT = 0, SEV_TVA, SEV_TPN, SEV_MOUT, SEV_TVL, SEV_FXP, SEV_STP, SEV_FXC, SEV_CHC, SEV_MVOL, SEV_ENG, SEV_MPG, SEV_MPB,
  SEV_MAT, SEV_MCC, SEV_OFF, SEV_NOTE, SEV_MOD, SEV_TEMPO, SEV_COUNT };
const char* seq_ev_name(uint8_t type);      // the JS's `type` string

// which optional members an event carries (the JS's "key present and not null")
enum : uint32_t { SH_CUT = 1u << 0, SH_REL = 1u << 1, SH_SLIDE = 1u << 2, SH_TW = 1u << 3, SH_TWCUT = 1u << 4, SH_TWDEC = 1u << 5, SH_RLO = 1u << 6,
  SH_SLC = 1u << 7, SH_WOB = 1u << 8, SH_ARP = 1u << 9, SH_BEND = 1u << 10, SH_VIB = 1u << 11, SH_COLS = 1u << 12, SH_BAND = 1u << 13,
  SH_GAIN = 1u << 14, SH_PAN = 1u << 15, SH_MUL = 1u << 16, SH_VK = 1u << 17,
  SH_CHOP = 1u << 18 /* ofsSec, durSec (applyChop) */, SH_ST = 1u << 19 /* stMode, stBpm, stBeats, stGrain: the JS's ev.st (sync 2 / 3) */,
  SH_RVD = 1u << 20 /* rvd: a reversed note's length for a live engine's swell (build 703, PLY) */ };

// One event, flat. Which members mean something depends on `type` (the JS event's keys, in brackets):
//   beat   t, v [b]                               tempo  t, v [bpm], tks
//   tva / tpn / mout / tvl   t, track, v          mvol   t, v
//   fxp    t, track, slot, pi, v, band [b] (SH_BAND)
//   stp    t, track, flag [all]                   fxc    t, track, p (0-7: sw0-sw7, 8 flx, 9 gat, 10 rtg), v
//   chc    t, track, p (1-15: b1-b15; 16-23: knob k1-k8, v 0..1 or -1), v          eng    t, track, engC[5] [c: cut res dec atk rel], engO[7] [o: cut res env atk dec sus rel]
//   mpg / mpb / mat   t, track, ii, v             mcc    t, track, ii, k, v, ramp
//   off    t, track, cols (SH_COLS: bit c = note column c)
//   note   every member from `poly` down          mod    t, track and gain / pan / wob / mul / arp / bend / vib / cut / rel when their SH_ bit is set
struct SeqEvent {
  uint8_t type = 0; bool flag = false, poly = false, rev = false, acc = false; uint8_t cols = 0; char vkKind = 0 /* 'g' GEN, 'm' MUT */;
  uint32_t has = 0;
  int32_t track = -1, slot = 0, pi = 0, p = 0, k = 0, tks = 0, col = 0, vkNum = 0, arpOff = 0, arpN = 0;
  double t = 0, v = 0, band = 0, ramp = 0, ii = 0;
  double pad = 0, rate = 0, gain = 0, pan = 0, ofs = 0, cut = 0, rel = 0, slideFrom = 0, slideDur = 0, twCut = 0, twRes = 0, twDec = 0, rlo = 0, slc = 0,
    fdi = 0, trm = 0, apn = 0, wob = 0, bendMul = 0, bendT1 = 0, vibSpd = 0, vibDep = 0, vibT1 = 0, mn = 0, vel = 0, tick = 0, vc = 0, mul = 0, rvd = 0;
  double engC[5] = {0, 0, 0, 0, 0}, engO[7] = {0, 0, 0, 0, 0, 0, 0};
  // applyChop (CHOP-NOTES.md): ofsSec / durSec with SH_CHOP; stBpm / stBeats / stMode / stGrain with SH_ST
  double ofsSec = 0, durSec = 0, stBpm = 0, stBeats = 0;
  uint8_t stMode = 0, stGrain = 0;
  // WEB-FOLLOW: OLDSCHOOL (sync 3 + sx 1) adds sx / gs / rp / x / pt to the JS's ev.st (applyChop, index.html:23777); carried for a stretch port, nothing plays them yet. stSx 0 = the key is absent
  double stGs = 0; uint8_t stSx = 0, stRp = 0, stX = 0; int8_t stPt = 0;
};

// Where a track was on this step (the JS's `pos`: the playhead, the piano's sounding notes).
struct SeqPos { bool valid = false; int row = 0, cr = 0, step = 0, sect = -1, phrase = -1; bool off = false; uint8_t offc = 0; int nsc = 0; int8_t scCol[4] = {0, 0, 0, 0}; double scNote[4] = {0, 0, 0, 0};
  bool hasPd = false; double pd = 0; };
struct SeqStep { double bpm0 = 0; /* the tempo in force when the step STARTED: the bpm_ that timed its rows and the interval to the next step, before the step's own TPO (FU N1) */ double t = 0; int n = 0; int tks = 0; double line = 0; uint32_t dropped = 0; SeqPos pos[kSeqTracks]; };

struct SeqCountChunk { uint32_t nth[kSeqTracks * kSeqChunkSlots]; uint32_t gen[kSeqTracks * kSeqChunkSlots]; uint32_t c1[kSeqTracks * kSeqChunkSlots];
  uint32_t ramp[kSeqTracks * kSeqChunkSlots];   // RUP / RDN plays (build 704): reset with nth (fresh, RST)
  uint32_t c1gen[kSeqTracks * kSeqChunkSlots];   // c1's generation: RST only (fresh keeps c1, as the JS's T.c1)
  // S7 (makeSeq's jumpC): NTH's and CND 1ST's passes through a JMP / END row, kept apart from the track's (a jump starts the track afresh: fresh() does not clear them, RST does)
  uint32_t jnth[kSeqTracks * kSeqChunkSlots], jc1[kSeqTracks * kSeqChunkSlots], jgen[kSeqTracks * kSeqChunkSlots]; };

class Seq {
 public:
  const Song& song() const { return S_; }
  // Control thread. The Song and the vars must outlive the sequencer and must not change while it lives.
  // This constructor makes a private one-Seq session (the Seq owns it): the renderer, the goldens and the tests use it as before.
  Seq(const Song& song, const SeqVars& vars, SeqMode mode, const SeqOpts& opts);
  // Built by SeqSession::make (session.h): mode and opts are the session's, the counters live in its pages. successor: no start-up (no track is
  // switched on, nothing settled): takeOver() writes the run state. The session must outlive the Seq (SongSnap guarantees it).
  Seq(SeqSession& session, const Song& song, const SeqVars& vars, bool successor);
  ~Seq();
  // AUDIO THREAD. The run state of `old` (any earlier Seq of the SAME session): the 33 tracks, clocks, random streams, loop, PERFORM live state and sent
  // table, busT / hearT / NIs, the counters' generations. Song-derived tables stay the ones this Seq built from its own song. No allocation, no lock,
  // bounded (the tracks 41 KB, the sent arrays, the tables). false, nothing copied: `old` is of another session or knows more target ids than this one.
  bool takeOver(const Seq& old);
  // CHASE of FXS / FXV (makeSeq's api.fxIn / api.fxOut). CONTROL THREAD, fxIn before the first step(): the tracks start with the FXS selections and the sweep starts of `f`, and the first
  // step() sends each FXV value (SEV_FXP at the step's time, by track, slot, setting) ahead of its own events. Ignored unless a song started below the top. A session's Seqs take it
  // from the opts instead (SeqOpts::fx0: a successor has the same). fxOut: this Seq's state now, false (and f.any false) when no track has any. fxTap: from now on `f` holds the state the last
  // step() started from (after a wake or a JMP, before its own commands): makeSeq's api.fxTap; written only when it changed. null: off (every Seq but the chase's).
  void fxIn(std::shared_ptr<const SeqFx0> f);
  bool fxOut(SeqFx0& f) const;
  void fxTap(SeqFx0* f) { fxTap_ = f; }
  // CHASE of the running state (S4; makeSeq's api.stIn / api.stOut). stIn, CONTROL THREAD, before the first step (the constructor does it from SeqOpts::fx0; the renderer after construction): the tempo,
  // ticks, LPB, groove and the tracks' instruments and grooves of `f` (only a song started below the top; nothing when f.st is false). stOut: this Seq's now into f's st members (f.st false: none differ
  // from the start). stTap: from now on `f` gets stOut as every step() begins (the chase's silent run; makeSeq's fxTap calls stOut); null: off.
  void stIn(const SeqFx0& f);
  void stOut(SeqFx0& f) const;
  void stTap(SeqFx0* f) { stTap_ = f; }
  Seq(const Seq&) = delete;
  Seq& operator=(const Seq&) = delete;

  // api.step(): plays the next line of every track that is due, writes its events to evs[0..cap) and returns how many
  // (also out->n). Audio thread: no allocation, no lock, no I/O.
  int step(SeqEvent* evs, int cap, SeqStep* out);
  bool alive() const;                         // api.alive()
  void setLoop(bool has, int y0, int y1);   // api.setLoop; the rows are clamped to the mode's range (N1 review C2)
  int loopMax() const { return mode_ == SeqMode::Song ? 255 : mode_ == SeqMode::Sect ? 15 : 31; }   // the last row / chain row / step a loop can name
  double time() const { return time_; }      // api.time: when the next step is due
  // The end of the last step played: its start plus its line, the latest of all (the page's walkSong: `w.end`). Once the song is over, time() is that last step's START and this is its end.
  double endTime() const { return end_ > time_ ? end_ : time_; }
  double bpm() const { return bpm_; }
  // ---- the clock, as the JS api's writable members (SEQ-LIVE-DESIGN A1). Audio thread; no allocation, no lock. ----------------
  // setTime: `seq.time = t0` (core-processor play, :422). Before the first step() the base is unset and step() takes it from time_.
  //   A t that is not finite is ignored and counted (the JS would take it; every later time would be NaN): deliberate difference.
  // setBpm: `seq.bpm = v` (:354); heard from the next step(). A v that is not finite or not > 0 is ignored and counted (deliberate
  //   difference); one that is finite and positive is clamped to [kSeqBpmMin, kSeqBpmMax] so a step's times stay finite (counted too).
  // shift: `base += d; time += d; if (btT != null) btT += d` (:421, :778). With no base yet (never stepped) it moves time_ only.
  //   A d that is not finite, or whose result would not be finite, is ignored and counted.
  // (After the first step setTime moves only time_, when the next step is due, not the steps' times (base_ + rel); as the JS. Never call it on a running Seq: use shift.)
  void setTime(double t);
  void setBpm(double v);
  void shift(double d);
  bool hasBase() const { return hasBase_; }  // the `rows` message's base / btT (:792): null before the first step
  double base() const { return base_; }
  bool hasBtT() const { return hasBtT_; }
  double btT() const { return btT_; }
  double freeBt0() const { return fb0_; }    // api.fb0: the FREE clock's beats at bt 0
  void setFreeBt(double v) { fb0_ = v > 0 && std::isfinite(v) ? v : 0; }   // the live host sets it when the play starts (audio thread: no allocation)
  double bt() const { return bt_; }          // api.bt: the song position in beats at the last step
  double btBpm() const { return btBpm_; }    // api.btBpm (S5): the tempo the last step's rows were timed with, so the beat between btT() and the next step runs at it (bpm() is already the next step's, after a TPO)
  uint64_t badSets() const { return badSets_; }   // setter calls ignored or clamped (setTime, setBpm, shift), ever
  int tks() const { return tks_; }
  const double* arp(const SeqEvent& e) const { return arpPool_.get() + 2 * (size_t)e.arpOff; }   // e.arpN pairs [time, rate multiplier]
  // PERFORM's live state (the panel's): the crossfader, a macro, the FILL switch. Heard from the next perfDiff / condition.
  void setXf(double v) { pfXf_ = v; }
  void setMac(int i, double v) { if (i >= 0 && i < (int)pfMac_.size()) { pfMac_[(size_t)i] = v; pfMacSet_[(size_t)i] = 1; } }
  void setFill(bool on) { pfFill_ = on; }
  // LIVE TRANSPOSE (LXP; the page's `lxp.st`, set by its worklet's {op:'lxp', st}: `lxp.st = d.st | 0`, core-processor.js:358). Semitones added to every note of a KEY FOLLOW
  // instrument (I.kf) before the scale snap, in a live play only (o_.live or o_.wake; seq.cpp, the note's nOf). Heard from the next step(): notes already stepped keep theirs.
  // AUDIO THREAD (the live host's command loop and adopt): one int store; no allocation, no lock. Any int is taken as the JS takes it (the host's API bounds it first).
  // Starts as o_.lx; takeOver copies it.
  void setLx(int st) { lx_ = st; }
  int lx() const { return lx_; }
  // U37 P1 (prewire F3). Re-points the chop table the notes are cut with. AUDIO THREAD, between steps (the host's adopt, before the quantum's steps); a pointer store: no allocation, no lock. The table
  // must stay valid until the next setChop (a PadsSnap's, kept by the snapshot slot until the one after it is adopted). The Seq derives NOTHING from the table at construction or takeOver: applyChop reads
  // `o_.chop` afresh on every chopped note (and the only other place that names it is the opts copy), so no cache has to be refreshed. What is NOT redone: events the Seq already stepped (up to `lead`
  // ahead) were cut with the old table. A Seq made by SeqSession::make starts with the session's opts.chop: the host calls setChop on it at adopt, before its first step (never step it before).
  void setChop(const SeqChop* c) { o_.chop = c; }
  // STRETCH (n1/live-stretch): the (pad, ev.st key) pairs every stretched instrument of song S (the song's and the PERFORM parts') gives at each tempo of bpms[0 .. nBpm), with the
  // song's LPB: exactly the keys applyChop will put on their notes at those tempos (it uses the same stKeyOf). Appended to `out`, without duplicates. Control thread (allocates).
  static void stretchKeys(const Song& S, const double* bpms, int nBpm, std::vector<std::pair<int, StKey>>& out);
  // STRETCH: S.bpm and every literal TPO tempo (>= 40) in S's phrases, each once (the tempos stretchKeys should be asked for before a play). Control thread (allocates).
  static void songTempos(const Song& S, std::vector<double>& out);

  // applyChop counters (ever): chopped = notes chopped; chopSkipped = slc > 1 || sync held but the pad had no handed-in loop (the note is left unchopped);
  // chopNoHits = SMODE on and no hits handed in for (pad, slc): the grid was used; chopStretched = notes with ev.st (sync 2 / 3)
  uint64_t chopped() const { return chopped_; }
  uint64_t chopSkipped() const { return chopSkipped_; }
  uint64_t chopNoHits() const { return chopNoHits_; }
  uint64_t chopStretched() const { return chopStretched_; }
  uint64_t dropped() const { return dropped_; }   // events (or counters) that did not fit, ever: the tests assert 0
  // the largest counts seen (for choosing capacities from a measurement)
  int maxEventsPerStep() const { return maxEvs_; }
  int maxArpPairsPerStep() const { return maxArp_; }
  size_t rollPlaces() const { return rvN_; }   // roll counters this Seq can address (pages x 512)
  size_t countRows() const { return (size_t)nthK_; }
  size_t targetIds() const { return ids_.size(); }

 private:
  struct Tr;
  struct Cmd { int c; int v; };
  struct Fx;
  struct Ctx;
  struct TgtId { std::string s; int kind = -1; double t = 0, sl = -1, p = -1; bool hasB = false; double b = 0; bool ok = false, tch4 = false, fxOk = false; double own = 0; };
  struct SceneEnt { int id; bool inA, inB; double a, b; };
  struct MacTg { int id; double lo, hi; };
  struct Macro { double v; bool hasV; std::vector<MacTg> tg; };
  struct Lfo { bool present; int id; bool ok; double sh, rt, dp; bool rm; double ln; bool md = false; int tm = 0; bool tf = false, ph = false; bool hasLs = false; double ls = 0; int lsIdx = -1; };   // md one-shot, tm 1 Note / 2 Command, tf Note only when FINISHED, ph FREE (MOD build 2: index.html lfoVal)   // hasLs / ls: the drawn shape's id the LFO names (index.html normPerf: a whole number >= 0, else none); lsIdx: its index in lfShapes_ (-1: no shape with that id = Sine), resolved once in buildPerf (MOD build 3)   // rm: RATE = LINES (a cycle every ln lines, following the LPB); ln NaN when missing (16 where read). 8 LFOs a track: no cap here (build 734)
  struct PEv { uint8_t type; int track, slot, pi; double v; };
  struct PInst { bool present = false; double pad = 0, tsp = 0, vol = 0, pan = 0, ofs = 0; int hut = 0, huv = 0; bool kf = false, rev = false;
    int slc = 0; bool smode = false, sync = false; int sy = 0, grain = 1; double beats = 4;   // applyChop: I.slc|0, I.smode, I.sync (truthy) and I.sync|0, I.grain, I.beats || 4
    double linesRaw = 0;   // the value the division uses: a part's instrument is raw (index.html:23793 `I.lines / (S.lpb || 4)`); a song instrument's is its (integer) lines
    int lines = 0;   // I.lines | 0 (SYNC TO LINES: > 0 = the length in lines of the SONG's lpb; instBeats)
    int sx = 0, ou = 0, orp = 0, ox = 0, opt = 0; double og = 12; };   // I.sx | 0 (1 with sync 3 = OLDSCHOOL), I.ou, I.orp, I.ox, I.opt, I.og (osGrainSecs)
  struct Part { bool present = false; std::vector<PEv> evs; std::vector<PInst> insts; };
  struct Chase { uint32_t seed; int16_t tch; uint8_t hasSeed, skp, chd; };

  Seq(std::shared_ptr<SeqSession> own, const Song& song, const SeqVars& vars);   // the private-session constructor's target
  // construction (control thread)
  int intern(Json id);
  void parseId(TgtId& g) const;
  void buildPerf();
  void buildParts();
  void buildBus();
  void buildCounters();
  void loadIds();
  int internStr(std::string_view s, TgtId&& g);
  void buildChase();
  double tgtOwnOf(const TgtId& g, bool* fxOk) const;
  void partEvsOf(Json mix, Json fx, bool own, std::vector<PEv>& out) const;

  // helpers of makeSeq
  void fresh(Tr& T);
  int sectId(const Tr& T, int t) const;
  int songCell(int row, int t) const { return row >= 0 && row < kSongRows ? S_.cell(row, t) : -1; }
  int chainPhrase(int cid, int cr) const { const int16_t* c = S_.chain(cid); return c && cr >= 0 && cr < kChainRows ? c[cr * 2] : -1; }
  bool chainRow(int cid, int cr, int* ph, int* tsp) const { const int16_t* c = S_.chain(cid); if (!c || cr < 0 || cr >= kChainRows) return false; *ph = c[cr * 2]; *tsp = c[cr * 2 + 1]; return true; }
  int lenOf(int id) const;
  int emptyLen() const;
  int plpbOf(int id) const;
  double swingLines(const Tr& T, int t, int n, double sw, int h) const;
  double swing8(Tr& T, int t, int n, double sw, int l) const;   // SWING NOTE 8ths: updates T.s8l / s8o / s8d
  void settle(Tr& T, int t);
  void wake(double rel);
  void chaseChance(int row);
  bool mutedAt(int t, int y) const;
  const int16_t* rowOf(const Tr& T, int t, int pid) const;
  double rnd();
  double mathRandom() { return mrand_.next(); }
  int rint(int dn, int up);
  double roll(Tr& T, int t, int salt);
  int arpOf(int v, const Tr& T, double at, double end, double tick, int* off);
  int dirNext(Tr& T, int y, int L);
  bool isPolyT(int t) const { return t >= polyFrom_ && t < kSongNT; }
  SeqEvent* push(Ctx& c);
  void tgtEvs(Ctx& c, int id, bool own, double v, double at);
  void perfDiff(Ctx& c, double at);
  void fxEvs(Ctx& c, int t, const Fx& fx, double at, double line);
  void slotWake(Ctx& c, int t, int need, bool on, double sw, double at2);
  void engEmit(Ctx& c, int u, double t0, double dur, int ne, const double (*pts)[4], unsigned ptsHas);
  void lfoEvs(Ctx& c, int t, double t0, double dur);
  // MOD build 2: each LFO's trigger / depth state (index.html lfoVal). Fixed storage, sized at construction: kLfN LFOs a track (the page keeps 8), kLfQ pending events each (the oldest is applied when full).
  struct LfEv { double b; int k; double v; };
  struct LfSt { bool hasTb = false, hasDp = false, hasOs = false; double tb = 0, dp = 0, os = 0; int qn = 0; LfEv q[12]; };
  static constexpr int kLfN = 16;
  LfSt* lfSt(int t, int i) { return i >= 0 && i < kLfN ? &lfS_[(size_t)t * kLfN + (size_t)i] : &lfDummy_; }
  double lfoVal(const Lfo& M, const LfSt& st, double b, double lpbL, double f) const;
  // MOD build 3: the song's drawn LFO shapes (index.html normLfs / lfShape). Fixed storage filled in buildPerf (control thread) from S_.lfs; the audio thread only reads it.
  // An LFO's `ls` is resolved to an index into it when the Seq is built; a song edit builds a new Seq (takeOver copies the run state, not these).
  static constexpr int kLfsMax = 64, kLfsSt = 64;
  struct LfShapes { int n = 0; double id[kLfsMax]; uint8_t sp[kLfsMax]; int len[kLfsMax]; uint8_t st[kLfsMax * kLfsSt]; };
  LfShapes lfShapes_;
  void buildLfs();
  int lfShIdx(double id) const { for (int k = 0; k < lfShapes_.n; k++) if (lfShapes_.id[k] == id) return k; return -1; }   // MOD build 4: lfShape(A, id) for an LSn command (the first entry with that id; <= 64, no allocation)
  void lfoFold(LfSt& st, double b);
  void lfoPut(LfSt& st, double b, int k, double v);
  static double lfoBpc(const Lfo& M, double lpbL) { return M.rm ? (M.ln >= 1 ? M.ln : 16.0) / (lpbL >= 1 ? lpbL : 4.0) : M.rt >= 0 && M.rt <= 28 && M.rt == std::floor(M.rt) ? PLFO_RATES_[(int)M.rt] : 1; }
  static constexpr double PLFO_RATES_[29] = {1.0 / 8, 1.0 / 4, 1.0 / 2, 1, 2, 4, 8, 16, 32, 1.0 / 12, 1.0 / 6, 1.0 / 3, 2.0 / 3, 4.0 / 3, 8.0 / 3, 3.0 / 16, 3.0 / 8, 3.0 / 4, 3.0 / 2, 3, 6, 12, 20, 24, 28, 48, 64, 96, 128};   // build 782
  void lfNote(int t, double at, double t0, double lpbL);
  void lfCmd(int t, const Fx& fx, double at, double t0);
  const PInst& instOf(int ii) const;
  bool sentHas(int id) const { return id >= 0 && sentHas_[(size_t)id]; }
  void sentSet(int id, double v);
  void sentDel(int id);
  enum class Cnt { Nth, C1, Ramp, JNth, JC1 };   // JNth / JC1: a JMP / END row's (S7, makeSeq's jumpC)
  uint32_t* nthSlot(int t, int pid, int step, Cnt k);
  uint32_t* cntRaw(int t, int pid, int step, Cnt k);   // nthSlot without counting a missing slot in dropped_
  uint32_t* rollCnt(const Tr& T, int t) const;          // the rvs counter roll() reads for T's place (null: none)
  // S7 (JMP / END and conditions): makeSeq's judge (a row's NTH, chance and CND; jc: its pass counts are the JMP / END row's, jumpC), hasNote, mstSeeds and jumpOf
  bool judge(Tr& T, int t, const int16_t* r, const Fx& fx, int pid, bool hasN, bool jc, bool* keepC, bool* hasKeep);
  bool hasNote(int t, const int16_t* r) const;
  void mstSeeds(double rel0);
  int jumpOf(Tr& T, int t, int pid, const int16_t* r, double rel0, int* v);   // 0 no jump, 1 END, 2 JMP (*v: its value)

  const Song& S_;
  const SeqVars& V_;
  SeqMode mode_;
  SeqOpts o_;
  SeqSession* sess_ = nullptr; std::shared_ptr<SeqSession> ownSess_; bool successor_ = false;
  bool once_ = false, hasLoop_ = false; int loopY0_ = 0, loopY1_ = 0;
  bool wakeOk_ = false, PL_ = false;
  int ntr_ = 16, polyFrom_ = 8, NIs_ = 16;
  bool flxOld_ = false, hasSmuteM_ = false;
  std::vector<uint8_t> smuteM_;
  uint8_t need_[kSeqTracks][8];              // FX_NEEDS per effect slot: 1 flex, 2 sgate, 3 retrig
  bool busT_[kSongNT];
  bool hasHear_ = false; bool hearT_[kSeqTracks];

  std::unique_ptr<Tr[]> tr_;
  // api
  double fb0_ = 0;
  int lx_ = 0;                               // LXP: the live transpose in semitones (setLx); read only by step()'s nOf
  double time_ = 0, bpm_ = 120, base_ = 0, bt_ = 0, btT_ = 0, btBpm_ = 120; bool hasBase_ = false, hasBtT_ = false;   // btBpm_: the tempo the last step was timed with (S5: bt_ counts from btT_ at it)
  double end_ = 0;   // endTime(): the latest step start plus its line so far
  int tks_ = 6; bool hasGrv_ = false; int grv_[2] = {0, 0}; bool hasLpb_ = false; int lpb_ = 0;
  // random
  Mulberry32 mrand_, seeded_, rbase_; bool isSeeded_ = false, hasRbase_ = false;   // rbase_: the render seed's stream (JS rbase), where no SED is in force
  bool hasSseed_ = false, hasPseed_ = false; uint32_t sseed_ = 0, pseed_ = 0; int mtch_ = 255;
  bool hasGscl_ = false; int gsclScale_ = 0, gsclRoot_ = 0;
  // PERFORM
  std::vector<TgtId> ids_;
  std::vector<SceneEnt> scene_;
  std::vector<Macro> macros_;
  int lk_[kSeqTracks][4];
  std::vector<Lfo> lfo_[kSeqTracks]; bool lfoIsArr_[kSeqTracks];
  std::unique_ptr<LfSt[]> lfS_; LfSt lfDummy_;
  int canon_[7][kSongNT];
  double pfXf_ = 0; std::vector<double> pfMac_; std::vector<uint8_t> pfMacSet_; bool pfFill_ = false; int pfPart_ = -1; bool perfFirst_ = true;
  bool pnoHas_[kSeqTracks][4]; double pno_[kSeqTracks][4];
  std::vector<uint8_t> sentHas_, wantHas_; std::vector<double> sentVal_, wantVal_; std::vector<int> sentOrd_, wantOrd_; int sentN_ = 0, wantN_ = 0;
  std::vector<Part> parts_; Part own_;
  std::vector<PInst> sInsts_;
  // counters
  std::unique_ptr<uint32_t*[]> pages_; size_t pageN_ = 0, rvN_ = 0;   // this Seq's copy of the session's page table (song mode: row * 33 + track; else track)
  std::vector<int32_t> rowSlot_; int nthK_ = 0; std::unique_ptr<SeqCountChunk*[]> chunks_; uint32_t trGen_[kSeqTracks], trC1Gen_[kSeqTracks], trJGen_[kSeqTracks];   // rowSlot_: per stored phrase row, the session's slot (-1: no counter)
  std::vector<Chase> chase_; std::vector<uint8_t> chaseHasS_; std::vector<uint32_t> chaseS_; std::vector<int16_t> chaseM_;
  std::unique_ptr<double[]> arpPool_; int arpUsed_ = 0;
  uint64_t badSets_ = 0;
  uint64_t chopped_ = 0, chopSkipped_ = 0, chopNoHits_ = 0, chopStretched_ = 0;
  void applyChop(SeqEvent& ev, const PInst& I, int n, double semis, double bpm);
  static PInst partInst(Json I);                       // a PERFORM part's instrument as buildParts reads it
  static PInst songInst(const Song& S, int i);         // a song instrument as buildParts reads it
  static StKey stKeyOf(const PInst& I, double bpm, double beatsI, int lpbS);   // ev.st of applyChop (n1/live-stretch: shared with stretchKeys)
  double instBeats(const PInst& I) const;   // index.html:23793 instBeats: lines > 0 ? lines / (S.lpb || 4) : (I.beats || 4)
  uint64_t dropped_ = 0; int maxEvs_ = 0, maxArp_ = 0;
  std::shared_ptr<const SeqFx0> fx0_; bool fx0Pending_ = false; uint32_t fxGen_ = 0, tapGen_ = 0; uint64_t tapOn_ = 0; SeqFx0* fxTap_ = nullptr; SeqFx0* stTap_ = nullptr;   // CHASE of FXS / FXV: what the first step still has to send (fxIn); fxGen_: moves when an FXS / FXV ran or a track started afresh; tapGen_ / tapOn_: what fxTap_ was last written for
};

// CHASE of the effect commands (index.html chaseEvs / CHASE_T, 31 Oct): playing the song from a row past the top, the commands of the rows before it still
// count. A silent run of a sequencer (once, sim) from the top finds them: the steps whose lowest valid track row is below `row` are read, the LAST fxc / chc /
// mvol / tvl / tpn / eng event of each (type, track, p) is kept, in first-seen order of its key, and every one gets t = `at`. CONTROL THREAD (steps a Seq,
// allocates; midi_spp_for's kind). out is replaced. The chance rolls of that run draw from the random stream of `base` (a render passes its own SeqOpts, so the
// silent run and the render start from the same seed: the chase never draws from the render's Seq, and the page's chase draws from Math.random, a stream of its own too); null: SeqOpts' default.
// fx (22 Dec): when given, what FXS / FXV left above the row (the silent run's own state as the step that reaches the row begins: that step's commands are not counted, a wake or a JMP onto the row is), for SeqOpts::fx0 / Seq::fxIn;
// and (S4) the running state then (fx->st: tempo, ticks, LPB, grooves, instruments), for SeqOpts::fx0 / Seq::stIn. Hand it on when fx->carries().
void seq_chase_fx(const Song& song, const SeqVars& vars, int row, double at, std::vector<SeqEvent>& out, const SeqOpts* base = nullptr, SeqFx0* fx = nullptr);

}  // namespace thunder
#endif
