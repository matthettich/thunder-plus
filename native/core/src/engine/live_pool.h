// THE LIVE POOL (LIVE-ROUTE step 1): the live engines (bass, acid, mach; vox and the rest in later stages) as note players of a song render. A pad is declared live with addPad (control thread: the nodes
// are made there, none at a note); the pool holds one node per (track the pad may play on, pad). A node is a LiveShell (the U26 rule: a note event at its exact sample, control blocks counted from the last
// note event) plus the pool's bookkeeping: a TIMELINE of booked note events (cancelFrom: a note takes back what is booked at or after it, as the page's AudioParam cancel does), the RATE lane as an
// automation list in seconds (folded like the sampler's, never a dropped event: P5), and the level and pan the page's GainNode / StereoPanner give a node.
//
// L4 (RUN AHEAD): the shell's clock runs lat() samples ahead of the mixer's: in quantum [q0, q0 + 128) the shell is given the events of [q0 + lat, q0 + lat + 128) and returns the engine's samples for
// [q0, q0 + 128), so a note sounds on its own sample. A node's first call has lat() samples of pre-roll. An event for a time already inside the look-ahead is applied at the shell's clock and counted (liveLate).
// L5 (a note-off always wins): the timeline holds kTimeline events a node; when it is full a NoteOn / Bpm / Wob event is dropped (liveQueueDropped); a NoteOff discards what is booked at or after it (liveForcedOff) and is kept; LiveShell::enqueue follows the same rule.
//
// L2 AS BUILT (verify-265 F6): one node per masked track (vox: five), all made in addPad, none at a note, no bind / re-bind: memory per pad per track is bass 57 KB, acid 38 KB, mach 38 KB, vox 235 KB. There is no idle skip yet (it comes with `eng`).
// STEP C (the pump synths' live twins, LiveKind::Psyn; docs/port/PUMP-SYNTHS-LIVE-NOTES.md): the JS's psNode is ONE node per (track, pad) with four note LANES (r/g/t/l/v + j) on one plugin instance. Here: four Nodes per
// masked track, one per lane (each its own timeline, rate lane and voice state, as the core's lanes have their own `cur`), the lane-0 node the LEAD: it holds the engine (PsynEng: one pump instance, made in addPad on
// the control thread, freed with the pool), the gain / pan lanes all four lanes write (the JS's ov.g / ov.pn are the node's), the engine-target lanes, and runs the instance once a quantum with the four lanes'
// events merged. A mono note plays lane 0 and takes the track over; a poly note takes a lane (polyPs: the same column, else a free one, else the oldest) and takes nothing over.
// INSTANCES: the JS makes a node (an instance) per track the pad first plays on; made in advance for all 33 tracks that is up to 33 x 5 MB (COIL), so the pad has kPsynInsts instances (made in addPad) and a track's
// lead binds a free one when a note reaches it and gives it back when its voices have ended and the instance sleeps (a second of silence, no note held). A fifth track sounding at once gets none: silent, counted noNode.
// N1/WAVES-LIVE (LiveKind::Waves; docs/port/WAVES-LIVE-NOTES.md): …waves live (`wavesl`, the page's WavesLiveProc) is a pump-synth-like kind: the page's core gives it lk.ps (index.html coreKitV), so its notes go the polyPs /
// mono-lane-0 way, with the VOL column as velocity, and the node is four lanes on one engine. Here the lead holds a WavesEng whose engine is one of the pad's kWavesInsts waves::WavesLive runners (the U30 live runner:
// sample-exact events, latency kLiveLatency), bound at a NOTE (not at a tempo / knob event) and given back when no note is held and it has been quiet for two seconds (the worklet's own sleep rule).
// REAL-TIME RULES: addPad allocates; note() and render() allocate nothing.
#ifndef THUNDER_ENGINE_LIVE_POOL_H
#define THUNDER_ENGINE_LIVE_POOL_H
#include "engine/eng_targets.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/live_shell.h"
#include "engine/pumpsynth.h"
#include "rt/auto.h"
#include "rt/sampletime.h"
#include "seq/seq.h"
#include "voice/voice.h"

namespace thunder {
namespace waves { class WavesLive; class WavesLiveList; }

enum class LiveKind : uint8_t { None = 0, Bass = 1, Vox = 2, Acid = 3, Mach = 4, Psyn = 5, Waves = 6 };
constexpr int kPsynInsts = 4;   // step C: a pump synth pad's instances (at most; one per masked track if fewer), shared by its tracks' lead nodes: bound at a note, given back when the node sleeps   // Psyn (step C): a …pump synth's live twin (pmonol ... pbreakl), any of the 21 types (LivePadConfig::psyn.type)
constexpr int kLivePads = 256;
constexpr int kWavesInsts = 4;   // n1/waves-live: a …waves live pad's engine instances (at most; one per masked track if fewer), shared by its tracks' lead nodes as kPsynInsts
constexpr int kWavesVoices = 8;  // the worklet's maxVoices (WavesLiveProc: new WavesEngine(sampleRate, {maxVoices:8, ...}))

// n1/waves-live: a …waves live pad's own values (xParams(V): V.wavesl's bus and vel, the voice's tune / level / drive; NaN-free, defaults as normX: bus 1, vel 100)
struct WavesPad { double bus = 1, vel = 100, tune = 0, level = 0, drive = 0; };
// The bytes one runner of a patch holds, for the budget (live_pad_config's probe works it out once per patch, at 48 kHz): the runner itself (its event queues and ring, the engine's buses) and, per module object
// (a poly module: one a voice), kWavesObjBytes (its port buffers and state) plus its type's own buffers (waves_module_extra_bytes: a delay line, a reverb, Clouds ...). The type table is MEASURED (n1/waves-live:
// glibc's allocator around loadPatch of a one-module patch, 48 kHz, +10 %); test_live_waves checks the estimate is not below a runner's measured bytes for its patches. At another rate the extras scale with it.
constexpr size_t kWavesObjBytes = 16 * 1024;
size_t waves_module_extra_bytes(const char* type, size_t n);

struct LivePadConfig {
  LiveKind kind = LiveKind::None;
  BassP bass; VoxP vox; AcidP acid; MachP mach;
  // Psyn (step C): the pad's values (PsynPad: the plugin's parameters by index, NaN = none; tune / drive / level the VOICE's, vel the pad's Velocity = the worklet's `hit`), the File sources (FREEZE's, ZIP's, PRISM's A, BREAK's; psynFileB PRISM's B; empty: none)
  PsynPad psyn; std::vector<float> psynFile; double psynFileSr = 0; std::vector<float> psynFileB; double psynFileBSr = 0;
  // Waves (n1/waves-live): the pad's values, the song's waves patch as JSON text (the kit's `waves`; every instance loads it on the control thread), and the module objects one instance of it holds (live_pad_config's probe: the budget)
  WavesPad wl; std::string wavesDoc; size_t wavesBytes = 0; uint64_t wavesHash = 0; std::vector<std::string> wavesIds, wavesTypes;   // (wavesBytes: one runner of the patch at 48 kHz, the probe's estimate)   // (wavesHash: FNV-1a of wavesDoc, so the audio side tells two patches apart without a string compare)   // (wavesIds / wavesTypes: the probe's module list in index order, n1/waves-live-edits: a `param` edit is resolved against it on the control thread)
  uint64_t trackMask = 0;   // bit t: the pad may play on track t (0 .. 32); 0 = all 33
};

// A decision trace for tests (LIVE-ROUTE L10(f)): what the pool books on a node, in the order it books it. Off by default (no cost, no allocation); a test gives it a vector with room.
struct LiveTraceRec { int track = 0, pad = 0, j = 0; char what = 0; double t = 0, v = 0; int64_t T = 0; bool leg = false, acc = false, same = false; };   // what: 'n' note-on (v = syllable), 'o' note-off, 'c' cancelFrom

struct LiveTEv { int64_t T = 0; LiveEvType type = LiveEvType::NoteOn; bool leg = false, acc = false, same = false; double v = 0; uint8_t knob = 0; };   // one booked event of a node's timeline (the events not yet handed to the shell)
// A read-only view of a node, for tests (the decision-log gate, LIVE-ROUTE L10(f)).
struct LiveDebugNode { const Auto* eng[12] = {}; bool engBound = false, engOn = false; const LiveTEv* tl = nullptr; int ntl = 0; const Auto* rate = nullptr; const Auto* g = nullptr; const Auto* pn = nullptr; double sylN = 0, lastOn = -1; bool inT = false, curLive = false, curStop = false; double stopAt = 0; int curCol = 0; };

// BUILT-IN SEQUENCERS (web build 788, pump-synth-worklet.js sq / sqAt): the song's transport as ACID live's and BREAK live's own step sequencers see it. on: the song plays (from its first beat); at: the time of that
// beat (seconds, engine time: the worklet's sqAt); gen: counts the starts (a PsynEng that has not seen this one restarts its pattern). Written by LivePool::render from what seqGo booked; read by the Psyn engines.
struct PsSeqClk { bool on = false; double at = 0; uint32_t gen = 0; };

struct LiveStats { uint32_t played = 0, noNode = 0, late = 0, queueDropped = 0, forcedOff = 0, failed = 0, refused = 0; };   // queueDropped / forcedOff include the nodes' shells' own queues (L5)

// n1/waves-live-edits (parity row 88): one `param` edit of the waves screen, resolved on the control thread against the patch's module list (WavesEngine::moduleList; LivePadConfig::wavesIds): the module's index and
// id (checked on the audio side) and the parameter's index in the type's table.
struct WavesParamOp { int mod = -1, par = -1; double v = 0; std::string id; };
constexpr double kWavesSwapFadeS = 0.005;   // n1/waves-live-edits: a structural edit's crossfade, old runner -> new (fxhost's kSwapFadeS)

class LiveEng {   // one engine as the pool uses it (a LiveShell of one of the four cores behind a small interface)
 public:
  virtual ~LiveEng() = default;
  virtual void process(float* L, float* R, uint32_t n, const LiveEvent* ev, uint32_t nev) = 0;
  virtual void seek(uint64_t clock) = 0;
  virtual uint64_t clock() const = 0;
  virtual uint32_t latency() const = 0;
  virtual bool failed() const = 0;
  virtual void setRateFeed(const Auto* a, double sr, const double* before1) = 0;
  virtual void setEngFeed(const EngFeed* f) = 0;
  virtual size_t bytes() const = 0;
  virtual uint32_t shellDropped() const = 0;   // events the shell's own queue dropped or refused (LiveShell::dropped / rejected)
  virtual uint32_t shellForced() const = 0;    // note-offs the shell's queue kept by discarding later events
  virtual bool idle() const = 0;               // LiveShell::idle (the idle skip)
  virtual void fastForward(uint64_t H) = 0;    // LiveShell::fastForward
  virtual void setParams(const LivePadConfig& c) = 0;   // n1/live-params: the core's parameters from c (its kind's member; vox: setFields, the lyrics untouched). Allocation-free: audio thread, between quanta
  virtual void setLaneRate(int, const Auto*, const double*) {}   // step C (PsynEng): note lane j's rate lane (setRateFeed is lane 0's); the shells have one lane
};

class LivePool {
 public:
  static constexpr int kTimeline = 256, kAutoRate = 128, kAutoGP = 32, kAutoEng = 10, kQuantum = 128;
  // serviced: a live host's list of …waves runners (waves.h WavesLiveList): addPad puts its runners on it, so the host's collect() makes their fresh module states and frees their retired patches. Null: nobody does that
  // (a renderer: setWavesInline).
  explicit LivePool(double sampleRate, waves::WavesLiveList* serviced = nullptr);
  ~LivePool();
  LivePool(const LivePool&) = delete;
  LivePool& operator=(const LivePool&) = delete;

  // Control thread. Makes (or replaces) the pad's nodes. false: the kind is not built yet or an allocation failed (std::bad_alloc propagates where exceptions are on).
  bool addPad(int pad, const LivePadConfig& cfg);
  void setWavesInline(bool on) { wavesInline_ = on; }   // OFFLINE ONLY (one thread renders, nobody collects), before addPad: a …waves runner makes the fresh state of a module that went NaN in place, as the page's offline render does (WavesEngine::setInlineService)
  void removePad(int pad);
  // n1/live-params (audio thread, between quanta; allocation-free): every node of `pad` takes the parameters of cfg (same kind as the pad, else nothing; vox: not the lyrics). false: no such pad / other kind.
  bool setParams(int pad, const LivePadConfig& cfg);
  // n1/waves-live-edits (parity row 88; docs/port/WAVES-LIVE-NOTES.md "Live edits"). AUDIO THREAD, between quanta, allocation-free, lock-free.
  // wavesParams: the waves screen's parameter edits on every runner of `pad` (bound or free), in place (WavesEngine::setParamAt: no reset, held notes go on), heard from the runner's next block; `hash` is the edited
  // patch's (setParams compares it). false: no such waves pad.
  bool wavesParams(int pad, const WavesParamOp* ops, size_t n, uint64_t hash);
  // wavesSwap: a STRUCTURAL edit (module added / removed, a cable, a text, a SEND / RECEIVE label): `set` holds n runners made and loaded with the edited patch on the control thread (n must be the pad's runner count).
  // Each is swapped by pointer with the pad's runner i, so set[i] holds the OLD runner afterwards (the caller frees it on the control thread, and NOT before wavesFading(pad) is false: a bound lead runs it for its
  // crossfade, `fade` samples). A bound lead re-sounds its held lanes on the new runner (WavesEng::swapTo). false (nothing swapped): no such waves pad, another runner count, a crossfade of this pad still running.
  bool wavesSwap(int pad, std::unique_ptr<waves::WavesLive>* set, size_t n, uint64_t hash, int fade);
  bool wavesFading(int pad) const;
  size_t wavesRunners(int pad) const { return pad >= 0 && pad < kLivePads && pads_[pad].kind == LiveKind::Waves ? pads_[pad].wli.size() : 0; }
  waves::WavesLive* debugWavesRunner(int pad, size_t i) const { return pad >= 0 && pad < kLivePads && i < pads_[pad].wli.size() ? pads_[pad].wli[i].get() : nullptr; }   // tests
  uint32_t tag = 0;   // the live host's build count for this pool (0: the players' own); written before the pool is offered, read by the audio side that holds it
  // n1/live-swap (audio thread, between quanta, allocation-free: array copies): a pool that replaces `o` DURING a play takes over the state a note of a later node would have read had the pool always been there: the quantum clock (qEnd_,
  // for the idle skip's wake), the per-track engine targets (engSt_) and the built-in sequencers' clock and bookings. Nodes are not copied: they start fresh at their first note.
  void inheritState(const LivePool& o) { now_ = o.now_; qEnd_ = o.qEnd_; lastQ0_ = o.lastQ0_; for (int i = 0; i < kVoiceTracks; i++) engSt_[i] = o.engSt_[i]; sclk_ = o.sclk_; nsq_ = o.nsq_; for (int i = 0; i < 8; i++) sq_[i] = o.sq_[i]; }
  void setTrace(std::vector<LiveTraceRec>* v) { trace_ = v; }
  bool has(int pad) const { return pad >= 0 && pad < kLivePads && pads_[pad].kind != LiveKind::None; }
  size_t padBytes(int pad) const { return pad >= 0 && pad < kLivePads ? pads_[pad].bytes : 0; }

  // The quantum's start (seconds): `now` in the JS (currentTime). Call before this quantum's events.
  void setTime(double t0) { now_ = t0; }
  // A note event on a live pad (the JS's liveNote / liveStart, the mono branch). true: a node took it; false: none for the track (counted noNode).
  // `bpm`: the sequencer's tempo now (P4: a bass node's bpm lane is kept current from it at each note); `arp`: Seq::arp(e), valid only for this call.
  // `choke`: the pad's kit choke group (the voice keeps it). `*poly` (if given) is set when the note went the polyVox way: such a note takes nothing over and chokes nothing (the JS's polyVox branch has no takeover); every other live note is the MONO branch
  // (it takes the track over, whatever ev.poly says: P2) and the caller gives the track's sampler / SoundFont voices the same takeover.
  bool note(const SeqEvent& e, int pad, double bpm, const double* arp, int choke = 0, bool* poly = nullptr);
  // The track's ONE voice list (L6), the live part of it: the JS's take() for a note another player plays or none (sweep the voices that have let go, kill all of the track's live voices for a non-poly note, the choke group of the other tracks),
  // and the poly cap's view of it (P3: a live voice is in T, so a later sampler / SoundFont poly note can shift it out; a live note has no cap loop of its own).
  void take(const SeqEvent& e, int choke);
  int liveOnTrack(int track, double t) const;                 // the track's live voices still in T at t (core's live1)
  bool oldestOnTrack(int track, uint64_t& serial) const;      // the oldest of them (by serial)
  void releaseOldest(int track, double t);                    // T.shift(): its gate goes low at t, it leaves T
  void stamp(uint64_t serial) { nextSerial_ = serial; }       // the serial the next live note's voice gets (one counter for all pools)
  int active() const;                                         // C4: live voices sounding: from the note-on until the gate is off and the node has been quiet (< 1e-5) for 4096 samples, or 4 s since the off
  // AUDIO, only for a pool that is replaced and has no active() voice left (Players::swapLive, retireTail): may it be dropped now? true at once when every voice ended quiet. A voice that C4's 4 s limit ended while it
  // was still audible first fades out: the first call starts a linear fade of the whole pool's output (20 ms, from the next render on), true once that has been rendered (and the fade is cleared). Never called for a pool in normal play.
  bool tailEnded();
  void tailFadeStart(double sec) { if (fadeN_ <= 0) fadeN_ = fadeLeft_ = std::max(1, (int)(sec * sr_)); }   // N3 (live/dry_live.h): the whole pool fades to silence from the next render on, whatever sounds; tailEnded() is true after it
  // N3 (AUDIO, between quanta). asleep: every node is in the idle skip, or never had anything booked: a render adds nothing. heldRate: the rate now of the mono node's note on `col` of track 0 while its gate is high (false: none).
  bool asleep() const { for (const Node* n : active_) { if (n->lead != n || n->skip) continue; if (n->started) return false; if (n->ntl) return false; for (const Node* l : n->grp) if (l && l->ntl) return false; } return true; }
  bool heldRate(int col, double t, double* r) const { for (const Node* n : byTrack_[0]) if (n->j == 0 && n->inT && n->curLive && !n->curStop && n->curCol == col) { *r = n->rate.at(t); return true; } return false; }
  bool gateOpen(double t) const { for (const Node* n : active_) if (n->curLive && !(n->curStop && n->stopAt <= t)) return true; return false; }   // a voice whose gate is high at t, or that is booked
  LiveKind kindOf(int pad) const { return pad >= 0 && pad < kLivePads ? pads_[pad].kind : LiveKind::None; }
  bool tailFading() const { return fadeN_ > 0; }
  void tailFadeClear() { fadeN_ = fadeLeft_ = 0; }            // the pool is live (again): no fade of an earlier tail stays on it
  void releaseHeld(double at);                                // C4: the song is over: every live voice still held lets go at `at`
  // The events that reach a track's live voices (the JS's off / mod / stp handlers of ev(), the live branch of kill / modVoice): `off` (all of the track's voices, or the columns of e.cols), `mod`, `stp` (e.flag: every track),
  // SEV_TEMPO (every bass node's bpm), and stopAll(at) (every node's gate low at `at`, booked notes taken back, syllable counters and voxG reset: for a live host).
  void off(const SeqEvent& e);
  void mod(const SeqEvent& e, const double* arp);
  void stp(const SeqEvent& e);
  void stopTrack(int track, double t);   // reset track (the core message 'stp'): held live voices of the track let go at max(now, t); a note booked at or after it is taken back
  void tempo(double t, double bpm);
  void stopAll(double at);
  // BUILT-IN SEQUENCERS (web build 788; the page's sqGo / sqGoAll): the song started (its first beat, at `at`) or stopped (at `at`). Taken at the first quantum that starts at or after `at` (the worklet's k-rate sq);
  // ACID live / BREAK live with their Sequencer On run the plugin's FREE mode from then (restarted at a start, caught up when a pad's instance is bound later), and Off at the stop. Audio thread, allocation-free.
  void seqGo(bool on, double at);
  const PsSeqClk& seqClock() const { return sclk_; }
  // ENGINE TARGETS (the sequencer's `eng` event: change-only, up to 4 points a step): the track's state is kept here (the JS's engSt) so a node started later takes it at its note; every started node of the track gets the twelve lanes (engPut).
  void eng(const SeqEvent& e);
  // PATCH KNOBS on …waves live (n1/waves-live; core-processor.js knPut on the track's __wl nodes, knSt for a node met later): knob k (1..8) of the track's waves live nodes is v (0..1, -1 the Knob module's own Value) from t.
  // Booked on the track's waves leads (bound or not: the lead keeps the values and gives them to an instance it binds later). Audio thread / the sequencer's dispatch, allocation-free.
  void knob(int track, int k, double v, double t);
  // For tests: the value of a node's rate lane at time t (seconds); NaN when there is no such node.
  double debugRateAt(int track, int pad, int j, double t) const;
  bool debugNode(int track, int pad, int j, LiveDebugNode* out) const;
  bool debugVoxG(int track, int pad, double* sylN, double* lastT, double* lastK) const;
  // Adds the nodes' samples for [frame0, frame0 + frames) into the mixer inputs; frames <= kQuantum (one quantum).
  void render(float* const* inL, float* const* inR, int frames, int64_t frame0);

  // For tests (gate L10 b): called with each node's engine output of a quantum BEFORE the pan / gain stage (samples [q0, q0 + frames) of the mixer's index), for every node, from the node's first call on.
  void bookEnd(int64_t T);   // For tests (gate L10 b): every node's stream ends at sample T (the last control block ends there, as seqRender's does)
  using Tap = void (*)(void* user, int track, int pad, int j, const float* L, const float* R, int frames, int64_t q0);
  void setTap(Tap f, void* user) { tap_ = f; tapUser_ = user; }

  // LIVE ROUTE 1b: the idle skip (on by default; off: every node is processed every quantum, as before). Nodes in the skip now (for tests / the host's meter).
  void setIdleSkip(bool on);
  uint32_t idleNodes() const;
  LiveStats stats() const;   // the pool's counters plus the nodes' shells' queue counters
  uint32_t failedNodes() const;

 private:
  using TEv = LiveTEv;
  struct Node {
    int pad = 0, track = 0; LiveKind kind = LiveKind::None;
    std::unique_ptr<LiveEng> eng;
    TEv tl[kTimeline]; int ntl = 0;
    AutoN<kAutoRate> rate{0}; AutoN<kAutoGP> g{1}, pn{0};
    double rateT0 = 1e300;              // the time of the rate lane's first event ever (before it the page's AudioParam reads its default, 1)
    int j = 0;                          // 0: the mono node; 1 .. 4: a polyVox node
    double lastOn = -1; bool curLive = false, curStop = false; double stopAt = 0; int curCol = 0;
    double sylN = 0;                    // the mono node's syllable counter (the JS's L.sylN)
    double base = 1, vrate = 1;         // the note's rate and the rate a `mul` / bend left (v.base, v.rate)
    bool inT = false;                   // the voice is in its track's voice list (off / stp take it out; mod reaches it only there)
    bool used = false;                  // a note was ever booked on this node (stopAll acts on used nodes)
    double lastBpm = -1;                // the bass node's bpm lane as last set (Psyn: the lead's)
    Node* lead = this;                  // step C: a pump synth lane's lead node (lane 0: itself); every other node: itself
    Node* grp[kVoicePoly] = {};         // step C: the lead's four lanes (lane 0 first); null elsewhere
    bool started = false;
    bool skip = false;   // the idle skip: the node is not processed (its voice has ended and its output is silent, or it never ran)
    struct EngLanes { AutoN<kAutoEng> a[12]; EngLanes() { for (int i = 0; i < 12; i++) a[i].reset(i < 5 ? -1 : 0); } };   // the twelve engine targets (seconds): c* default -1, o* default 0
    std::unique_ptr<EngLanes> engL; EngFeed feed;   // (allocated with the node; the lanes exist from the first put on: feed.on)
    bool engOn = false, bound = false;               // the JS's L.engOn; the node exists in the JS (a note was started on it: it is in the track's engine list)
    uint64_t serial = 0;                // the voice's age in the track's list (the poly cap)
    int choke = 0;                      // the voice's choke group (the kit's, at its note-on)
    int64_t stopT = 0;                  // the sample the gate went low at (C4)
    int64_t quiet = 0; bool done = false;   // C4: samples of output under 1e-5 since the off; the voice has ended (counts no more)
    Node() = default;
  };
  struct VoxG { double sylN = 0, lastT = -9, lastK = 0; };   // polyVox's syllable counter of a (track, pad): notes within 4 ms share one syllable
  struct PadSlot {
    LiveKind kind = LiveKind::None; std::vector<std::unique_ptr<Node>> nodes; Node* byTrack[kVoiceTracks] = {}; size_t bytes = 0;
    std::vector<Node*> poly;            // vox: kVoicePoly nodes a track (index track * kVoicePoly + j - 1), null where the mask has none
    std::vector<VoxG> vg;               // vox: per track
    int psynType = -1; double hit = 100;   // Psyn: the instrument, the pad's Velocity (a note without a VOL column plays it)
    std::vector<std::unique_ptr<PsynLiveInst>> psi; std::vector<Node*> psiOwner;   // Psyn: the pad's instances (made in addPad) and the lead node each is bound to (audio thread: runPsyn binds at a note, gives back when idle)
    uint64_t wavesHash = 0;   // Waves: the patch the instances were made with (another patch: the rebuild path)
    std::vector<std::unique_ptr<waves::WavesLive>> wli; std::vector<Node*> wliOwner;   // Waves: the pad's instances (made in addPad) and the lead each is bound to (runWaves binds at a note, gives back when asleep)
    PadSlot(); ~PadSlot(); PadSlot(PadSlot&&) noexcept; PadSlot& operator=(PadSlot&&) noexcept;   // (out of line: waves::WavesLive is complete only in live_pool.cpp)
  };

  void rebuildActive();
  void sanitize(SeqEvent& e, const double* arp);   // F4: refuse non-finite fields, clamp magnitudes (counted)
  void startNote(Node& n, const SeqEvent& e, double bpm, const double* arp, double fk = -1, bool hasFk = false);
  void pitchMods(Node& n, double t, double base, const SeqEvent& e, const double* arp);
  void modVoice(Node& n, const SeqEvent& e, const double* arp);
  void bookCtl(Node& n, LiveEvType type, double t, double v);   // a Bpm / Wob event at the sample of time t
  bool polyVox(const SeqEvent& e, PadSlot& ps, double bpm, const double* arp);
  bool polyPs(const SeqEvent& e, PadSlot& ps, double bpm, const double* arp);   // step C: core-processor.js liveNote's `ev.poly && lk.ps` branch
  void runPsyn(Node& n, int64_t q0, int frames, float* const* inL, float* const* inR);   // step C: a pump synth's lead node (the four lanes' events into one instance)
  void runWaves(Node& n, int64_t q0, int frames, float* const* inL, float* const* inR);  // n1/waves-live: a waves live lead node (the four lanes' events into one bound WavesLive, latency kLiveLatency)
  void mixOut(Node& n, int64_t q0, int frames, const float* sL, const float* sR, float* const* inL, float* const* inR);   // the lead's gain / pan into the track's input (runPsyn's and runWaves' tail)
  std::unique_ptr<LiveEvent[]> evs_;   // step C: the merged events of a pump synth's four lanes (kVoicePoly * (kTimeline + 1)), made with the pool
  void kill(Node& n, double at);
  void engPut(Node& n, const double c[5], const double o[7], double at, bool ramp);
  struct EngSt { bool has = false; double c[5] = {-1, -1, -1, -1, -1}, o[7] = {0, 0, 0, 0, 0, 0, 0}; };
  EngSt engSt_[kVoiceTracks];
  void chokeKill(int track, int ck, double t);
  int curChoke_ = 0;                 // the choke group of the note being started
  void cancelFrom(Node& n, int64_t T);
  void book(Node& n, const TEv& e);
  void runNode(Node& n, int64_t q0, int frames, float* const* inL, float* const* inR);
  void wake(Node& n);   // the idle skip ends: the node is brought to where processing it would have left it (before anything is booked on it)
  void pruneLanes(Node& n, int64_t q0);
  int fadeN_ = 0, fadeLeft_ = 0;     // tailEnded: the fade's length in samples (0: none) and what is left of it
  void tailFade(float* L, float* R, int frames) const;   // the fade on a node's output (one ramp for every node of the quantum; render() moves it on)
  bool idleSkip_ = true; int64_t qEnd_ = 0, lastQ0_ = 0; uint32_t skipped_ = 0;
  void deliver(Node& n, uint32_t count, LiveEvent* out, uint32_t* nout);

  struct SqT { int64_t T = 0; double at = 0; bool on = false; };
  SqT sq_[8]; int nsq_ = 0; PsSeqClk sclk_;   // seqGo's bookings (by sample) and the clock they made (render applies the due ones before the nodes run)
  void sqApply(const SqT& x) { if (x.on) { sclk_.on = true; sclk_.at = x.at; if (++sclk_.gen == 0) sclk_.gen = 1; } else sclk_.on = false; }
  Tap tap_ = nullptr; void* tapUser_ = nullptr;
  double sr_; waves::WavesLiveList* wavesList_ = nullptr; bool wavesInline_ = false; double now_ = 0; uint64_t nextSerial_ = 0;
  PadSlot pads_[kLivePads];
  std::vector<Node*> active_;
  std::vector<Node*> byTrack_[kVoiceTracks];   // every node of a track, pad order (the track's live voices)
  std::unique_ptr<float[]> scr_;     // two scratch blocks of kQuantum
  LiveStats st_; std::vector<LiveTraceRec>* trace_ = nullptr;
  void rec(const Node& n, char what, double t, double v, int64_t T, bool leg = false, bool acc = false, bool same = false) { if (trace_) { LiveTraceRec r; r.track = n.track; r.pad = n.pad; r.j = n.j; r.what = what; r.t = t; r.v = v; r.T = T; r.leg = leg; r.acc = acc; r.same = same; trace_->push_back(r); } }
};

}  // namespace thunder
#endif
