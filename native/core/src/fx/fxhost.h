// FxHost (U14): the C++ of the `ThunderFx` worklet (index.html TFX_SRC, `thunder-tfx`) for the 34 effects tfx.wasm holds (ids 0..33):
// one host per track and one for the master. It owns the slots (up to 8, FXSLOTS), runs them in order on a stereo pair, and does what the
// worklet does around them: ON / OFF with a 5 ms crossfade (a slot's own switch, or an FXO command holding it), the node's sleep (silence
// in, the tails gone: it outputs silence), a slot's nap (30 s of nothing in and out), a muted track's rest ({rest}), the 1e-18 anti-denormal
// dither, the clip / zero of samples past +-8 / +-64, the REVERB MIX blend of the three reverbs, per-slot level telemetry (FX BAR) and the
// dynamics levels (FX DYNAMICS), FXV (`pset`, the core's queue: a slot's new parameters at a time) and k-rate FXO / FLX / GAT / RTG lanes.
// THE JS IS THE SPECIFICATION, quirks included (list in docs of the unit; progress/u14.md).
//
// U15: the tempo-locked JS effects are slot kinds here too: Retrigger 93, Step gate 94, Flex 95 (fx/clkcores.h). They read the beat clock block `bp` that
// process() is handed (Mixer::beat(track), what the node's `bp` AudioParam carries) and the FLX / GAT / RTG lanes, run whether the slot is on or off (Flex
// is fed while off), and decide, with the node's sleep, when the host may sleep (`ck` of the worklet's p1).
//
// U16: Beat grains 100, Beat scramble 101, Glitch sequencer 102 and the Vintage sampler 103 (fx/idmcores.h) too. The first three are tempo-locked like Flex but keep
// running while the clock is stopped (the worklet's `ck` 3) and have no feed; the Vintage sampler ignores the clock, is never napped and asks nothing of the sleep.
//
// U17: Pitch reverb 96, Pitch delay 97, Resonator 98 and Degrade 99 (fx/u17cores.h): no clock; Degrade always runs, the other three nap like a wasm effect (slotNap).
//
// U18: the 26 pump effects are slot kinds here too, ids 200 + the pump type (kPumpT0): the worklet keeps them in the same chain, with the same sleep, FXO switches
// and levels, and the same node clock, so they are slots of this host and not a sibling (fxpump.cpp, pumpfx.h; the page's `pt`, `pv`, `bi`, `sck`, `cr`, `clk`
// of a tfxChain entry are FxEntry's pump fields). They call the `pump_*` entry points of pump.wasm directly (library thunder_pump).
//
// Slot kinds the JS has that are not here yet: shared MODFX modules (U19 to U21). A chain entry of those kinds is
// left out of the host as the JS leaves out a slot whose engine is missing: the sound passes. `Slot` has the places they will use.
//
// REAL-TIME RULES. process(), psetAt(), lane(), reset(), setRest(), setLevels(), setTelemetry(), commit() allocate nothing and take no lock
// (the audio thread, between blocks). plan() / the song reader / delete plan run on the control thread: effect objects are made there
// (Fx::operator new is malloc) and handed over by commit(); what a commit retires is deleted with its FxPlan, on the control thread.
// EXCEPTION (U18, see fxpump.cpp): a pump slot that wakes from its rest, or whose plugin put out garbage, gets a FRESH plugin instance in the audio thread, as the
// JS does (pump_new allocates); audioRemakes() counts them. Nothing else of pump allocates in process(); pump's tables are shared by every host of the process.
#ifndef THUNDER_FX_FXHOST_H
#define THUNDER_FX_FXHOST_H
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

#include "fx/clkcores.h"
#include "fx/idmcores.h"
#include "fx/stemcore.h"
#include "fx/u17cores.h"
#include "rt/auto.h"
#include "rt/json.h"

struct Fx;   // dsp/tfx/tfx.h

namespace thunder { namespace modfx { class Seeds; struct SongIR; } }

namespace thunder {

constexpr int kFxSlots = 8;          // FXSLOTS
constexpr int kFxBlock = 128;        // the worklet's quantum (the wasm io buffers)
constexpr int kFxMaxCall = 4096;     // a call longer than this fails soft: silence (tcChunks)
constexpr int kFxQueue = 256;        // FXV messages waiting (the core's __q)
constexpr int kFxKey = 24;           // "slot:type"
inline bool fx_is_clocked(int id) { return id >= 93 && id <= 95; }   // Retrigger, Step gate, Flex (the tempo-locked JS cores)
inline bool fx_is_idm(int id) { return id >= 100 && id <= 103; }    // U16: Beat grains, Beat scramble, Glitch sequencer, Vintage sampler (the other JS cores; 100..102 are tempo-locked, 103 is not)
inline bool fx_is_u17(int id) { return id >= 96 && id <= 99; }      // U17: Pitch reverb 96, Pitch delay 97, Resonator 98, Degrade 99 (JS cores that never read the clock)
constexpr int kStemType = 104;                                      // STEM (fx/stemcore.h): level and cuts shared by a group; no clock, never napped
inline bool fx_is_core(int id) { return fx_is_clocked(id) || fx_is_idm(id) || fx_is_u17(id) || id == kStemType; }   // a slot kind that is a JS core run by the host itself (a ClkFx), not a tfx effect
// U18: pump effects. Kind = kPumpT0 + the pump type (pump_wasm.cpp's order: EQ 0, COMP, LIMIT, CALM, TONE, BAND, WIDE, HEAT, METER, TUBE, SNAP, GATE, ECHO, SPRING, VERB,
// GRAIN, VOX, TUNE, CRUSH, SWIRL, STUTTER, CHOP, TWANG, MASTER, STRIP 24). The page's own slot id for them is none (it keys them by `pt`).
constexpr int kPumpT0 = 200, kPumpTypes = 27;
constexpr int kPumpMaxParams = 280;   // EQ has 277 (pump-meta); pump_stage holds 512, so the JS would stage more: a slot with more values than this is refused
inline bool fx_is_pump(int id) { return id >= kPumpT0 && id < kPumpT0 + kPumpTypes; }
// FX1: the MODFX (shared chains / waves module) effects as track and master slots: kind = kModT0 + the index in fx/modfxtable.inc (generated by tools/modfx-track-table.mjs).
// The page keeps them in the same slot list, with `mod:` and `mp:` in the tfxChain entry (the controls converted by the table's rule); they run through the module itself (fx/fxsong.cpp).
constexpr int kModT0 = 300, kModMax = 64, kModMaxParams = 16;
inline bool fx_is_mod(int id) { return id >= kModT0 && id < kModT0 + kModMax; }
int fx_mod_index(std::string_view key);              // the page's effect key ("plate", "gdelay", ...) -> the slot kind kModT0 + i, else -1
const char* fx_mod_key(int id);                      // kind -> key (nullptr for a kind the table has not)
int fx_mod_param_count(int id);
bool fx_mod_bounds(int id, int pi, int* bmin, int* bmax);   // control pi's byte range (FXV's q.min / q.max)
void fx_mod_map(int id, const double* bytes, double* mp);   // TFX[k].map(f): the controls' bytes into the module's values, in the table's order
const char* fx_pump_param_name(int pt, int i);       // FX1: pump parameter i's symbol (fx/pumpparams.inc), nullptr past the end
/* PP: the pump parameters thunder_live_fx_values does NOT change live (a change at that index is E_ARG; the planned value is accepted): they ride in the song (fx_plan + fx_commit). Today: EQ `phase` and `lin_quality` (and, locked: the whole EQ slot while it is planned in linear phase)
   (switching to / re-sizing the linear-phase engine allocates in pump_commit: measured by live_fxvalues_alloc). THE ONE TABLE: fxsong.cpp. */
bool fx_pump_live_fixed(int pt, int i);
bool fx_pump_live_locked(int pt, const float* pv, int n);   // PP: the whole slot rides in the song: EQ planned in LINEAR PHASE (`phase` != 0): every change there re-makes the filter's impulse response (allocates, measured for every lin_quality)
// Why a slot of the song was left out of a host (counted, never silent): FxHost::refused(why).
enum FxRefusal { kRefSidechain = 0, kRefNotesFrom, kRefNoEngine, kRefUnknown, kRefN };
/* FX SIDECHAIN SOURCES (n1/fx-sidechain-sources). fx_slot_sidechain: true when one slot object of the song (S.tfx[t][k] / S.mfx[k]) is an effect whose Source / SC FROM is
   not Self / none, by the reader's own rule (fxsong.cpp: a pump COMP / VOX whose int(sck) > 0; a MODFX slot whose `sck` control, clamped as normTfx clamps it, is > 0): the slot
   the host would key from a track's own sound (9 + t) or a chains send (1..8). SongFit asks it (reason `fx-sidechain` where the build lacks THUNDER_LIVE_CAP_FX_SC);
   CONTROL THREAD (reads JSON). An empty slot, a plain tfx effect, a type this build does not know: false. */
bool fx_slot_sidechain(Json slotObj);
/* fx_slot_notesfrom: true when one slot object is a pump effect with a NOTES FROM (nin > 0: vox / tune / twang / stutter / chop). fx_entry_pump leaves it out (kRefNotesFrom); SongFit gives `notes-from` for it. */
bool fx_slot_notesfrom(Json slotObj);
struct FxEntry;
int fx_entry_sck(const FxEntry& e);   // the entry's Source as the worklet's slot holds it: a pump entry's `sck`, a MODFX entry's `sck` control byte; 0 for every other kind
// pump state texts of one slot (MASTER's learned analysis, TUNE's notes): made by the song reader, read by plan() (control thread) and then not needed
struct FxSlotText { std::string key[2], val[2]; int n = 0; };
const char* fx_pump_key(int pt);       // the page's type name ("eq", "comp", ..., "strip", "bounce"); the chain key is slot + ":p" + this
// LOW LATENCY: the pump type id of MASTER (kPumpT0 + its pt), and whether an entry's own values have MASTER's RESONANCE on (`resonance_on` >= 0.5; a value not given is pump's default, off)
bool fx_pump_is_master(int t);
struct FxEntry;
bool fx_pump_master_res(const FxEntry& e);
int fx_pump_bypass(int pt);            // the parameter index of the plugin's own bypass (the page's pumpIdx[...].bypass), -1: METER has none
bool fx_pump_creative(int pt);         // the entry's `cr`: transport + notes (the creative effects and MASTER)
bool fx_pump_clocked(int pt);          // the entry's `clk`: GATE, STUTTER, CHOP keep running on the clock while silent

// PFX: the effect object of tfx id 0..33 (the page's tfx_new), made on the control thread; nullptr without the library or for another id. The caller deletes it.
Fx* fx_make_tfx(int id, float sr);

// ---- the effect table (fxtable.inc, generated from TFX: ids 0..33 and 93..95) and the parameter mapping ------------------------------------------------------
int fx_type_of(std::string_view key);                 // the page's effect key ("eq", "reverb", "flex", ...) -> id 0..33 or 93..95, else -1
const char* fx_key_of(int id);                        // id -> key (nullptr for an id the table has not)
int fx_param_count(int id);
int fx_param_min(int id, int i); int fx_param_max(int id, int i); int fx_param_default(int id, int i);
// map(): the page's TFX[type].map(f, sr, bpm) (f: the controls in the table's order, as normTfx leaves them) into the 12 parameters; fxRestartN is tgate's 7th.
void fx_map(int id, const double* f, double sr, double bpm, double restartN, double* p12);
// normTfx's number rule for one control: int(v, d) clamped to min..max (v: the song's JSON value, Missing = the default)
double fx_norm_value(Json v, int id, int i);
const char* kFxKeyOf(int id, int i);                  // control i's key
// One chain entry as tfxChain makes it for a wasm effect.
struct FxEntry {
  char key[kFxKey] = {0};
  int t = -1, slot = -1;
  bool on = true;
  double p[12] = {0};          // the mapped parameters (doubles, as the JS has them; stored to float32 when set)
  double vals[12] = {0};       // the controls (for FXV)
  int nvals = 0;
  // pump effects (kind kPumpT0 + pt; p / vals are not used): the page's tfxChain entry {pt, pv, bi, sck, cr, clk}. Filled by the caller except `lat`.
  float pv[kPumpMaxParams];    // every parameter value in the plugin's own order (the page's f.pump[p.s] ?? p.def); only the first npv are meaningful
  int npv = 0;                 // pv.length (0: the instance keeps pump's defaults)
  int bi = -1;                 // the parameter index of the plugin's own bypass (-1: none, METER)
  int sck = 0;                 // COMP's External sidechain source: 0 none, 1..8 send n, 9 + t track t
  bool cr = false, clk = false;   // creative (gets the transport and its notes), keeps running on the clock
  const FxSlotText* pst = nullptr;   // pump: the texts to give the plugin at creation (valid during plan() only: plan() does not keep it)
  uint64_t stH = 0;            // pump: a hash of the state texts the entry was planned with (set by plan(); an instance is reused only for the same hash, so a song with another (or no) learned analysis gets a fresh one)
  // MODFX slots (kind kModT0 + i): the controls' bytes as the slot holds them (mb, FXV moves them) and the module's values made from them (mp, the table's order); bpm: the entry's `bpm`
  double mb[kModMaxParams] = {0}, mp[kModMaxParams] = {0}; int nmp = 0; double bpm = 0;
  double lat = 0;              // the latency LATENCY COMP counts (pumpLatencyOf), samples: set by plan(), read by slotLatency()
  // LOW LATENCY (live only; set by plan() on a host with setLowLatency(true), never by a caller): a pump MASTER made with pump's low-latency mode (1 ms limiter lookahead, no RESONANCE STFT unless
  // llRes: RESONANCE latched into the path). plan() reuses an instance only when both match, so the instance's latency is always the entry's `lat`.
  bool ll = false, llRes = false;
  FxEntry() { std::memset(pv, 0, sizeof pv); }
};

class FxHost;
// A new chain, made on the control thread (what `set(chain)` of the worklet is, with the effect objects made ahead).
class FxPlan {
 public:
  FxPlan() = default;
  FxPlan(const FxPlan&) = delete; FxPlan& operator=(const FxPlan&) = delete;
  ~FxPlan();
  int size() const { return n_; }
  const FxEntry& entry(int i) const { return e_[i]; }
  // FX SIDECHAIN SOURCES: bit t = track t is the Source of a slot of this plan (sckTrack(sck) of the slots the page counts in keyTrackList, index.html:22014-22029: a MODFX
  // slot or a pump slot with SC FROM, whose sck > 8: track sck - 9, t < NT; on or off alike). Set by plan() from its entries; FxBank ORs the committed plans' masks into the mixer's taps.
  uint32_t keyTracks() const { return keys_; }
 private:
  friend class FxHost;
  int n_ = 0;
  uint32_t keys_ = 0;
  FxEntry e_[kFxSlots];
  Fx* fx_[kFxSlots] = {nullptr};      // new objects (null: reuse the live slot of the same key)
  bool reuse_[kFxSlots] = {false};
  Fx* retired_[kFxSlots] = {nullptr}; // filled by commit(): what the live chain no longer holds
  int nRetired_ = 0;
  bool committed_ = false;
  // P3b: this plan's own copy of the statics of the effect sources (wasi rand(), stmlib::Random, DaisySP myrand()): plan() runs the effects' constructors on it (control
  // thread, the only one that touches it), commit() copies it into the host's audio-side state when the plan made an effect of that kind (rsUsed_). The audio thread never reads a
  // field the control thread writes: the plan is handed over by a ring, and not touched by the control thread again.
  struct Rs { uint64_t rand; uint32_t stm, daisy; };
  Rs rs_ = {0, 0x21, 1}; bool rsUsed_ = false;
};

struct FxDyn { int slot; char key[kFxKey]; float v[3]; };   // [reduction dB, level in dB, peak out dB]
struct PumpTelOut { int slot; char key[kFxKey]; int type; int n; float t[32]; };   // the {pump} post for METER and LIMIT while {tel} is on: the plugin's snapshot (pump_tel)
struct PumpLat { int slot; char key[kFxKey]; int lat; };                          // the {plat} post: one pump slot's latency in samples
struct PumpMidi { int slot; double at; int status, d1, d2; };                      // the {pmidi} message: [slot, at (s), status, d1, d2]
constexpr int kPumpMidi = 1024, kPumpQueue = 32;
struct PumpSlot;   // pumpfx.h

class FxHost {
 public:
  explicit FxHost(double sr);
  ~FxHost();
  FxHost(const FxHost&) = delete; FxHost& operator=(const FxHost&) = delete;

  // ---- control thread ----
  // From entries (the JS `set(chain)`): objects are made for keys the chain after the previous plan does not hold. nullptr if there is no effects library.
  // LOW LATENCY (control thread; live hosts only: a render never calls it, so it stays off there). From the next plan() on, a pump MASTER entry is made in pump's low-latency mode
  // (FxEntry::ll). RESONANCE's place in the path (FxEntry::llRes) is chosen from the entry's own values only by the FIRST plan() after this call (LiveHost::play calls it just before planning a
  // song); a later plan() (a mid-play edit) keeps the path of the instance it reuses, so a RESONANCE switch never changes the latency while a song plays: it is taken at the next PLAY.
  void setLowLatency(bool on) { ll_ = on; llRelatch_ = true; }
  bool lowLatency() const { return ll_; }
  FxPlan* plan(const FxEntry* entries, int n, modfx::Seeds* seeds = nullptr);   // seeds: the module seed counter shared by the hosts of one render (the JS has one per audio thread); nullptr: a fresh one
  // From a song's slot list (S.tfx[t] / S.mfx: up to 8 objects or null): normTfx + tfxChain for the wasm effects; others are left out.
  FxPlan* planFromSong(Json slots, double bpm, double restartN, modfx::Seeds* seeds = nullptr);
  // false: not a hosted effect (why, when given, says which reason: FxRefusal, -1 for an empty slot). FX1: tfx, JS cores, pump and MODFX slots. txt: where a pump slot's state texts go (needed for MASTER / TUNE).
  static bool entryFromSlot(Json slotObj, int slot, double sr, double bpm, double restartN, FxEntry* out, FxSlotText* txt = nullptr, int* why = nullptr);
  uint32_t refused(int why) const { return why >= 0 && why < kRefN ? refused_[why] : 0; }   // slots left out of this host's plans, by reason (control thread)
  uint32_t modRemakes() const { return modRemakes_; }   // MODFX modules whose output went bad: swapped for their spare (the JS makes a fresh state)
  uint32_t modDead() const { return modDead_; }         // ... and a second time, or a module that failed: the slot passes the sound from then on

  // ---- audio thread (between blocks) ----
  void commit(FxPlan* p);                       // set(chain): slots in the plan's order, objects of equal key kept, idle = 0
  void psetAt(double at, int slot, const double* p12, bool fxv = false);   // fxv: from an FXV command (dropFxv removes these)
  void psetMod(double at, int slot, const double* mp, int n, bool fxv = false);   // FXV for a MODFX slot: its new module values (the table's order)   // the core's tcAt(proc, at, {pset:{slot, p}}): applied by the first block starting within 64 samples of `at`
  void lane(int k, double v, double at);        // k 0..7 sw0..sw7, 8 flx, 9 gat, 10 rtg: setValueAtTime (read once a block, at its start)
  void reset(double at);                        // fxreset: every lane cancelled from `at` and -1 there
  // The sequencer's STOP (FxBank::reset). dropFxv: every queued FXV change goes, due or booked ahead; the knobs' changes stay. restore: a non-pump slot takes these values NOW (not through the queue, which a
  // commit does not clear: queued values would land on the next chain's slot). Both: no allocation, no lock.
  void dropFxv();
  void restore(int slot, const double* p, int n);
  void setRest(bool on, double now);            // {rest}: from now + 0.1 s the node hears silence
  void setLevels(bool on) { lvl_ = on; lvlN_ = 0; std::memset(lvlP_, 0, sizeof lvlP_); }   // {lvl}
  void setTelemetry(bool on) { tel_ = on; }     // {tel}
  // PS (control thread): setSpares(true) once, before the host runs (the live host does; an offline render never does: its wakes make the instance as before). serviceSpares(): ONE control thread at a time (a second call returns 0 at once);
  // makes what the slots asked for (pump_prepare, milliseconds and megabytes) and discards what came back. Returns the number of instances made. The live host calls it from collect() (through FxBank).
  // PS (2 Dec): `maxMake` caps the instances made by ONE call (default: no limit, as the tests call it). Hand-backs are always freed in full; a request that would need a prepare beyond the cap stays queued (not consumed), requests that
  // need none (dead, old gen, woken, same hash already there) are consumed and do not count; maxMake 0 prepares nothing.
  void setSpares(bool on);
  int serviceSpares(int maxMake = 0x7fffffff, int* prepared = nullptr);   // `prepared` (optional): the prepares run, which can exceed the return value by an instance dropped at once (the slot woke meanwhile)
  /* SWAP FADE (owner, native Android beta 1271: a track slot changed from a reverb to pump BOUNCE while playing clicked). commit() used to drop a retired slot's output and start a new slot at full level in one
     block. With setSwapFade(true) (control thread, before the audio thread runs: the LIVE host does; an offline render never does, so renders and every golden stay bit-identical), a commit made while the host is
     sounding (not asleep, last block not silent) keeps each slot it retires as a GHOST that still runs, at its old place in the chain, on the same input as its successor, its weight ramped 1 -> 0 over
     kSwapFadeS, while each slot the commit made fresh ramps 0 -> 1 (a fresh pump slot and its ghost hold their weights for the new slot's latency first: its output is silence until then): a sample-accurate crossfade at the slot (a slot only added fades in from its dry input, one only removed fades out to it). The dry path is
     never cut. The new objects were made by plan() (control thread); the ghost's object stays alive in the host (a fixed table of kGhosts cells, no allocation, no lock: an atomic state per cell) and is
     deleted by reapGhosts() on the control thread (the live host's collect()) once its fade is over. No free cell: the old hard swap (the object retired with the plan). */
  void setSwapFade(bool on) { swapFade_ = on; }
  int reapGhosts();                             // control thread: deletes the ghosts whose fade is over; returns how many
  bool running() const { return nSlots_ > 0 || nGhost_ > 0; }   // AUDIO thread: the host has slots or ghosts still fading (its mixer hook must stay on)
  int ghostsFading() const { return nGhost_; }  // audio thread / tests
  // STEM (phase 5 S4; offline renders only, before the first block): bit g-1 = every STEM slot of group g puts out silence (the slot still runs; off or fading, it follows its switch as always)
  void setStemSilence(uint32_t mask) { stemSil_ = mask; }
  void kill();                                  // the `null` message: dead, the objects are retired by the next commit (or the destructor)
  // ---- pump effects (U18; audio thread, between blocks) ----
  void psetPump(double at, int slot, const float* pv, int n);   // FXV for a pump slot, the core's `{pset:{slot, pv}}` at a time (the slot's whole value list)
  /* PP (docs/port/PP-NOTES.md): the LIVE host's knobs (thunder_live_fx_values). Queued like psetAt / psetMod / psetPump (same queues, same `at` rule: applied by the first block that starts within 64 samples of `at`), but
     applied by applyPumpRt / applyModRt: only the one slot, and only if it is still a pump / a MODFX slot at that time (a slot of another kind is left alone: nothing is written); a pump slot that is RESTING
     (rs 1: OFF by its own setting, the sound is its delay line) takes the values into its stored list without waking (no fresh plugin instance, so no allocation: the values are in force when it is next switched on). */
  void psetPumpRt(double at, int slot, const float* pv, int n);
  void psetModRt(double at, int slot, const double* mp, int n);
  void pmidi(int slot, double at, int status, int d1, int d2);  // {pmidi}: a note for a creative effect (NOTES FROM), `at` in seconds on the block clock; kept in time order
  void hold(const char* key, int kind, double a, double b, double c, double d);   // {phold}: pump_hold on the slot with this chain key (listen / audition / MASTER LEARN)
  /* ML (docs/port/MASTER-LEARN-NATIVE.md): the LIVE host's pump windows. AUDIO thread only. pumpHandle: the pump instance (pump's handle) of the slot with this slot NUMBER when its type is `pt`, else -1 (no such slot,
     another type since a plan swap). It does not depend on the last block's gate. The caller enters a PumpGate (or holds the control gate) before using it. setTelWatch: a window is fed from this slot: it never rests while the bit is set (the worklet's
     `!this.ptel.has(s.key)` in pumpRest); kept by slot number, so it survives a plan swap. Nothing else changes: with no bit set the output is bit-identical. */
  int pumpHandle(int slot, int pt) const;
  void setTelWatch(int slot, bool on) { if (slot >= 0 && slot < 8) { if (on) telWatch_ |= (uint8_t)(1u << slot); else telWatch_ &= (uint8_t)~(1u << slot); } }
  // SOURCE (COMP's External sidechain, `sck`): this block's inputs 1 and 2 of the node, as pointers valid for the next process() call: taps[c] the sound of the
  // c-th tapped track (`setTapMap`), sends[i] send i + 1; each at least as long as the block. nullptr / 0: nothing connected (sck then hears silence).
  // The song's impulse responses for MODFX slots (Convolve's Song IR 1 to 4): four entries (modfx.h SongIR) the caller keeps alive; nullptr (the default): none
  void setIrs(const modfx::SongIR* const* irs) { irs_ = irs; }
  void setSources(const float* const* taps, int nTaps, const float* const* sends, int nSends) { taps_ = nTaps > 0 ? taps : nullptr; nTaps_ = nTaps; sends_ = nSends > 0 ? sends : nullptr; nSends_ = nSends; }
  void setTapMap(const int* tracks, int n);     // {tapmap}: tracks[i] is the track heard on tap channel i

  // L, R in place; n frames starting at t0 seconds. n <= 128 is one quantum; a longer call is cut into 128s (tcChunks; lanes read once at t0);
  // above kFxMaxCall the output is silence and failedBlock() counts. Returns false when dead.
  // bp: the beat clock the node hears (params.bp: the song position in beats, -1 stopped), n floats, or bpn = 1 when the param is constant over the block;
  // nullptr: the param at its default, a constant 0. Cut with the block (tcChunks hands each chunk its own part of an a-rate param).
  bool process(float* L, float* R, int n, double t0, const float* bp = nullptr, int bpn = 0);

  // ---- reading back ----
  bool popLevels(float out[8]);                 // the {lvl} post (every 12th live block): true once per post
  int popDyn(FxDyn* out, int max);              // the {dyn} post: entries (0 when none was posted since)
  int popPumpTel(PumpTelOut* out, int max);     // the {pump} post (METER, LIMIT: the loudness readouts), 0 when none was posted since
  int popLatencies(PumpLat* out, int max);      // the {plat} post (the pump slots' latencies, when they changed; every half second at most): count, 0 when none
  // PS (1 Dec, the pump spare; fxpump.cpp): a pump slot that rests asks the control side for a ready instance and wakes by ADOPTING it (no pump_new, no pump_free, no allocation in the audio thread) when it holds exactly what the
  // wake would have made; otherwise the wake is as before. audioRemakes() counts only the instances really made in the audio thread; spareAdopts() the wakes that took a spare.
  uint32_t spareAdopts() const { return adopts_; }
  uint32_t spareDropped() const { return spareDropped_; }   // requests the ring had no room for (asked again at the next block)
  uint32_t audioRemakes() const { return remakes_; }   // fresh plugin instances made in the audio thread (rest wake, runaway output): the one allocation of pump's slots
  uint32_t pumpGated() const { return gated_; }        // blocks in which the pump slots were left alone because the control thread was making an instance
  uint32_t failedBlock() const { return failedBlock_; }
  uint32_t queueDropped() const { return qDropped_; }
  uint32_t laneDropped() const;
  int slotCount() const { return nSlots_; }
  const char* slotKey(int i) const { return slots_[i].key; }
  int slotType(int i) const { return slots_[i].t; }
  int slotNumber(int i) const { return slots_[i].slot; }
  bool slotOn(int i) const { return slots_[i].on; }
  double slotLatency(int i) const { return fx_is_pump(slots_[i].t) ? chain_[i].lat : 0; }   // samples (PdcSlot::latency): pumpLatencyOf, taken when the plan was made
  bool slotBypass(int i) const { return fx_is_pump(slots_[i].t) && chain_[i].bi >= 0; }       // PdcSlot::bypass: the effect has a bypass of its own (every pump effect but METER)
  bool asleep() const { return asleep_; }       // the last block was the node's sleep (silence out)
  // CLOCKED SLEEP (native only, exact): a host whose only `ck` 3 slots are Retrigger, Beat scramble or Glitch may sleep while the clock is stopped, the input has been EXACTLY +-0 for 14 s, each such
  // core says atRest() (a repeat that is on, a frozen loop, a running crossfade never does; Beat grains and the pump clocked effects never do) and every OTHER slot is off or in its own nap
  // (clkChainRest: the sleep stops the whole chain, so a slot with a tail still running, or one that never naps, keeps the host awake). The sleep is silence out, as the node's sleep always was;
  // a block with a sound, a running clock, or a parameter / lane / plan change that makes a core not at rest runs in full. setClockedSleep(false) is the switch the tests compare against
  // (default on; -DTHUNDER_FX_NO_CLOCKED_SLEEP builds it off): that run is then the worklet's rule, `ck` 3 never sleeps. Audio thread safe: a flag read.
  void setClockedSleep(bool on) { csleep_ = on; }
  bool clockedSleep() const { return csleep_; }
  int idleFrames() const { return idle_; }
  bool slotNapping(int i) const { return slots_[i].zz; }
  double sampleRate() const { return sr_; }
  void audioRandState(uint64_t* r, uint32_t* stm, uint32_t* daisy) const { *r = rand_; *stm = stmRng_; *daisy = daisySeed_; }   // P3b, tests: the audio side's copy of the effect sources' statics (read from the thread that owns it, or while none runs)
  const FxEntry* chainEntry(int i) const { return i >= 0 && i < nChain_ ? &chain_[i] : nullptr; }
  int chainSize() const { return nChain_; }

 private:
  struct Slot {
    char key[kFxKey] = {0};
    Fx* fx = nullptr;
    PumpSlot* pu = nullptr;               // U18: the pump instance and its state when t is a pump kind (owned by `fx`, a PumpHold)
    uint8_t grp = 0;                      // STEM: its group, 1 .. 8 (else 0)
    int t = -1, slot = -1, wi = -1;       // wi: the REVERB MIX parameter index (8: 4, 20: 7, 24: 3), else -1
    bool on = true, gset = false, zz = false, nn = false;
    double g = 0, zq = 0, rvDry = 1, rvWet = 0;
    double gq = 0, gm = 1; bool gz = false;   // IDLE GATE (19 Dec): silent-input samples counted, the fade-out gain, resting (see FxHost::gateIn)
    float gp = 0; int nh = 0; bool tpl = false;             // IDLE GATE (21 Dec): the slot's own output peak over the last 5 s of the wait; the notes of NOTES FROM it holds
    double xg = 1;                        // SWAP FADE: the slot's weight against its dry input (0 -> 1 after a commit made it fresh while sounding)
    int xw = 0;                           // SWAP FADE: samples the ramp waits first: a fresh pump slot's latency (its output is silence until its own delay line has filled)
    float lip = 0, lop = 0;
  };
  // SWAP FADE: a retired slot still fading out. st: 0 free (control may not touch s), 1 the audio thread's (fading), 2 over (control deletes s.fx, then 0)
  static constexpr int kGhosts = 16;
  static constexpr double kSwapFadeS = 0.005;
  struct Ghost { Slot s; double w = 0; int wait = 0; std::atomic<int> st{0}; };   // wait: samples it stays at w first (its successor's latency)
  Ghost gh_[kGhosts];
  int nGhost_ = 0, nGhostPump_ = 0;               // audio thread: cells in state 1, and how many of those are pump slots (they need the gate)
  bool swapFade_ = false, ran_ = false;           // ran_: a block was processed (audio thread)
  void runSlot(Slot& s, int n, bool pqOn, bool meter);   // one slot's part of p1 (the worklet's loop body), on Lb_ / Rb_ in place
  void mixRun(Slot* s, Ghost** g, int ng, int n, bool pqOn);   // SWAP FADE: s (fading in, may be null) and ghosts on the same input, weighted
  void ghostDone(Ghost& g);
  struct Q { double at; int slot; int n; double p[kModMaxParams]; bool rt, fxv; };   // rt (PP): from psetModRt; fxv: booked by an FXV command
  void seedPlan(FxPlan* pl);                      // P3b (control thread)
  void applyEntry(Slot& s, const FxEntry& c, bool fresh = false);   // fresh: a slot made by this commit (the JS's new slot: not `dirty`)
  void applyPset(int slot, const double* p, int n);
  void applyPumpPset(int slot, const float* pv, int n);
  void applyPumpRt(int slot, const float* pv, int n);   // PP
  void applyModRt(int slot, const double* mp, int n);   // PP
  // U18 (fxpump.cpp): the worklet's pumpRun, pumpRest, restDelay and the latency bookkeeping (`s.up`, {plat})
  void pumpRun(Slot& s, int n);
  bool pumpRest(Slot& s, int n, bool tg, bool pqOn);
  void restDelay(PumpSlot& u, int n);
  void pumpReport();                               // the half-second report: s.up again, {plat}
  void pumpUp();                                   // s.up of every pump slot (set()'s accumulation of the latencies before it)
  void pumpTelSlot(Slot& s, int* nDyn);            // one pump slot's part of the {tel} post
  void pumpClock(const float* bp, int bpn, int n); // the node's transport (T.playing, T.tempo, this.ppq) from the beat clock
  const float* srcKey(int sck) const;              // mctx.key(sck): the sound a pump slot's External sidechain listens to (nullptr: none asked)
  bool p1(float* L, float* R, int n, double t0, const float* bp, int bpn);
  void slotRun(Slot& s, int n);
  void modRun(Slot& s, int n);                     // FX1 (fxsong.cpp): the worklet's modRun for a MODFX slot
  void runClk(Slot& s, bool feed, int n);        // a tempo-locked core: process() (or feed()) on Lb_ / Rb_ with tr_
  int clockedNeed(bool crest, bool* needZ) const;   // the worklet's `ck`: what the tempo-locked slots ask of the node's sleep (0..3). crest: the whole chain is at rest (clkChainRest) and this block's input is exact zeros; needZ: a ck 3 slot was let down to 2 (the sleep then needs a long exact-zero run)
  bool clkRest(const Slot& s, const ClkTr& pr) const;   // CLOCKED SLEEP: a live Retrigger / Beat scramble / Glitch slot whose core is at rest (and whose switch has no fade pending)
  bool clkChainRest(const ClkTr& pr) const;       // CLOCKED SLEEP: every slot is off, a clocked core at rest, or napping: a block of zeros run in full would only write the cores' rings
  void clkSleepBlock(const float* bp, int bpn, int n);   // CLOCKED SLEEP: a slept block of such a chain: the rings written and the stopped clock taken, as the run would
  void slotNap(Slot& s, int n);
  int gateIn(Slot& s, int n);            // IDLE GATE (the worklet's gateIn): 0 run, 1 run and fade out, 2 rest (zeros), 3 run, then gateLv
  int gateOff(Slot& s);
  void gateRamp(Slot& s, int n);
  void gateLv(Slot& s, int n);           // the output peak of the watched seconds
  float pk(int n) const;
  void finalizeTel();

  double sr_;
  Slot slots_[kFxSlots]; int nSlots_ = 0;
  FxEntry chain_[kFxSlots]; int nChain_ = 0;       // `this.chain`
  FxEntry ctl_[kFxSlots]; int nCtl_ = 0;           // the chain after the last plan() (control thread's view, for object reuse)
  Fx* ctlFx_[kFxSlots] = {nullptr};
  FxPlan* lastPlan_ = nullptr;
  Fx* dead_[kFxSlots * 2] = {nullptr}; int nDead_ = 0;
  AutoN<96>* lanes_[11];
  Q q_[kFxQueue]; int nq_ = 0; uint32_t qDropped_ = 0;
  float xL_[kFxBlock + 2], xR_[kFxBlock + 2], aL_[kFxBlock + 2], aR_[kFxBlock + 2];   // SWAP FADE: the input of a crossfaded slot and the sum
  float Lb_[kFxBlock + 2], Rb_[kFxBlock + 2], cL_[kFxBlock + 2], cR_[kFxBlock + 2], dL_[kFxBlock + 2], dR_[kFxBlock + 2], rL_[kFxBlock + 2], rR_[kFxBlock + 2];
  double restAt_ = -1;
  int idle_ = 0; bool dead_flag_ = false, asleep_ = false;
#ifdef THUNDER_FX_NO_CLOCKED_SLEEP
  bool csleep_ = false;
#else
  bool csleep_ = true;
#endif
  int zrun_ = 0;   // frames of input in a row that were exactly zero (not counting a block that was slept through)
  ClkTr tr_;                                      // the worklet's `tr` (bp, flx, gat, rtg; sw per slot)
  float swv_[11] = {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
  bool lvl_ = false, tel_ = false; int lvlN_ = 0, telN_ = 0; float lvlP_[8] = {0};
  bool lvlReady_ = false; float lvlOut_[8] = {0};
  int nDynOut_ = 0; FxDyn dynOut_[kFxSlots];
  bool ll_ = false, llRelatch_ = false;   // LOW LATENCY (control thread only): setLowLatency
  uint32_t planSeq_ = 0;   // P3b (control thread only): plans so far that made an effect with statics; the first starts from the fresh-instance values, the k-th from a hash of k
  // audio thread only from here (until the next line's comment): written by process() and by commit()
  uint64_t rand_ = 0;   // wasi-libc's rand() state of this host's "module" (see dsp/wasi_rand.cpp)
  // the other statics of this host's "module" (dsp/host_fx_state.h): stmlib::Random's state (Beads, Clouds) and DaisySP myrand()'s seed
  // (PitchShifter), with the values a fresh wasm instance starts from
  uint32_t stmRng_ = 0x21, daisySeed_ = 1;
  uint32_t failedBlock_ = 0;
  bool bsFail_ = false;
  // ---- pump (U18): the node-level state the worklet keeps beside the slots ----
  ClkSpb node_;                              // `this` as clkSpb's object: spb, cn, cu, cl, sm, ps, ca of the node's own clock slope (the modules' / pump's transport)
  bool wasOn_ = false, playing_ = false, pumpSeen_ = false, pumpOk_ = false; int nPump_ = 0;   // pumpSeen_: a pump slot was ever in this host (the worklet's `globalThis.__pumpX` exists)
  double tempo_ = 120, ppq_ = 0, fr_ = 0, t0_ = 0;   // T.tempo, this.ppq, this.fr (frames since the last half-second report), currentTime of this call
  PumpMidi pq_[kPumpMidi]; int pqn_ = 0; uint32_t pqDropped_ = 0;   // this.pq
  struct Qp { double at; int slot; int n; float pv[kPumpMaxParams]; bool rt; };   // rt (PP): from psetPumpRt
  Qp qp_[kPumpQueue]; int nqp_ = 0; uint32_t qpDropped_ = 0;       // FXV for pump slots (the core's queue, as q_)
  const modfx::SongIR* const* irs_ = nullptr;
  const float* const* taps_ = nullptr; const float* const* sends_ = nullptr; int nTaps_ = 0, nSends_ = 0, srcOff_ = 0;
  short tapIdx_[128]; float zero_[kFxBlock + 2];                    // this.tapIdx, this.zero
  PumpLat latLast_[kFxSlots]; int nLatLast_ = -1; bool latReady_ = false;   // this.platS (the last list posted), the {plat} post
  PumpTelOut ptelOut_[kFxSlots], ptelTmp_[kFxSlots]; int nPtelOut_ = 0, nPtelTmp_ = 0;
  uint32_t remakes_ = 0, gated_ = 0;
  uint8_t telWatch_ = 0;                          // ML: bit = slot number fed to a window (setTelWatch)
  struct SpareCtl; std::unique_ptr<SpareCtl> sp_;   // PS: null = spares off (offline); set by setSpares before the audio thread runs
  uint32_t adopts_ = 0, spareDropped_ = 0;
  bool spareAsk(PumpSlot& u);                     // audio, in the gate: post a request for a spare with u's values (false: no room; u.spareDue says it is owed)
  bool spareAdopt(PumpSlot& u);                   // audio, in the gate, at a wake: take the spare if it matches and swap it in (false: nothing changed but a refused spare, handed back)
  // ---- FX1 ----
  double bpm_ = 120; int startN_ = 0;            // this.bpm (a MODFX entry's `bpm`: the tempo when the clock is stopped), the transport's startN
  uint32_t stemSil_ = 0;                          // setStemSilence
  uint32_t refused_[kRefN] = {0}, modRemakes_ = 0, modDead_ = 0;
};

}  // namespace thunder
#endif
