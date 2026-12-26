// C1: THE CHAINS HOST (offline): the song's chains (one chains::ChainsNode per CHN track that is heard, the bus tracks included) plugged into the mixer.
// The engine (chains.h, U31) is the page's `thunder-chains` worklet; this is what the page does AROUND it (index.html routeTrack / chainsNode / busSync / pass()):
// which tracks get a node, the node's bus map, the song's transport, the events that reach a node. docs/port/CHAINS-HOST-DESIGN-DRAFT.md (sections 4 and 9, the lead's rulings) is the design,
// docs/port/C1G-NOTES.md and native/tools/chains-song-dump.mjs the golden it must equal bit for bit (ctest chains_song).
//
// ZERO LATENCY (ruling D1): ChainsNode::process runs per 128-frame quantum inside the mixer's strip (TRIM -> node -> [track effects] -> fader -> pan); nothing is reported to the PDC (the page counts none).
//
// THREAD RULES. plan(), settle() and the destructors run on the control thread and do everything that allocates or frees (the nodes, the prepared patches, the bus plan, the first call of every lazily made table).
// commit(), beginBlock(), event() and hook() run on the audio thread, between blocks, and allocate nothing, take no lock and free nothing: commit stores pointers and copies fixed-size maps, swaps a prepared patch
// in, then sets the mixer's hooks and, LAST, its bus plan; what it replaces (old patches, retired nodes) is left in the plan for the control thread to free by deleting it. commit() must run in the audio callback
// (or before the first block), never concurrently with Mixer::render.
//
// OWNERSHIP PROTOCOL (one plan in flight):
//   1. p = plan(...): reads the control view (`ctlNode_`: the nodes of the last SETTLED plan), changes nothing of it, makes fresh nodes / prepared patches that only the plan owns. A second plan() while one is
//      in flight (not yet settled) returns null and counts (busyRefused). Out of memory: null, and everything it made is freed (the view was never touched).
//   2. commit(p, mixer): audio side. The nodes the plan made are now the host's, what it replaced is in the plan (retiredPatches() / retiredNodes()). A second commit of the same plan does nothing. A plan that is
//      refused as a whole (noop(): the patch was refused or the memory budget would be passed) commits as nothing.
//   3. settle(p): control side, ONCE when the plan's fate is known, committed or not: a committed plan's nodes become the control view; an abandoned one leaves it as it was. Then delete p (frees what it still
//      owns: nodes / patches it never gave away, and what commit retired). A plan must be settled before the next plan() (noop plans need no settle). Deleting a plan WITHOUT settle() leaves inFlight_ set (no plan
//      can be made again): ~ChainsPlan asserts against it.
//   THREADED HOST (C2): the plan must come BACK from the audio side through a ring (release on push, acquire on pop) before the control side reads committed_ / the nodes in settle() or deletes the plan;
//      until then the audio thread owns it.
//
// LIVE (C2b, docs/port/C2-DESIGN.md R4, R10, R12): a host made with `live` = true makes its nodes with inlineService off (a spare pump instance is never built on the audio thread; C4: the control thread makes them in serviceSpares(), which
// LiveHost::collect calls). plan(..., keepPatch = true) leaves the nodes that already exist with the patch they run (no preparePatch, no swap: commit only sets their bus map): for a song whose chain differs from the playing one in the bus plan
// alone. param() is the page's `param` op, posted to every node. play() / stop() are the page's chainsTempo with `playing` true / false (index.html:23075; the page calls it at the end of tStart, in tStop and on a tempo edit):
// the host's transport carries `playing_` (default TRUE: an offline render is playing from sample 0, so its goldens are untouched), applyTransport sends it, and both calls clear the event queue (look-ahead events of a Seq that is
// gone must not be applied). A tempo edit needs no call of its own: the Seq's SEV_TEMPO reaches event().
// THE TWO THREADS' COUNTERS are two sets of fields of one struct: audioStats() copies the fields only the audio thread writes (blocks, failedBlocks, droppedEvents, badEvents, eventsApplied, feedMismatch, chcNoNode), ctlStats()
// the ones only the control thread writes (refused, overBudget, busyRefused). stats() copies all of them and is for ONE-thread hosts (the offline renderer, tests): a threaded host must never call it.
//
// EVENTS (SongRenderer::dispatch -> event()): `chc` (the tracker's BYP b1..b15) and `tempo`. A tempo event moves the host's transport at once when no node exists; otherwise it and every chc wait in a fixed time-sorted
// array (kChainsHostEvents, sized for the worst real tracker row; a full array drops the newest and counts it). Each event stores the FRAME it is due at, and beginBlock(frame) (called once per block BEFORE the
// mixer renders it, by whoever owns the block clock: SongRenderer passes its own frame counter, a live host its own) applies every event due at or before that frame to the nodes, before any node of the block runs.
// TWO RULES (the page's), not one:
//   tempo: k = ceil(t / q) with q = 128.0 / sr, in double (index.html:23229 `Math.ceil(ev.t / q) * q`, ac.suspend(at)); due at frame k * 128 (for some quantum starts this is k + 1: case f/byp-fuzz-quantum-start).
//   chc:   f = ceil(t * sr), t * sr in double; due at ceil(f / 128) * 128: what real Chrome does for a k-rate AudioParam (measured: docs/port/C1G-NOTES.md, "Chrome k-rate check"). NOT the tempo rule.
// The 128 grid is the page's ABSOLUTE grid of the render: both rules are exact for a host whose blocks start on multiples of 128; a host with another block size or phase gets "the first block that starts at or
// after the due frame" (one block of lateness at most), never an early event.
// The song's transport (tempo, lpb, ticks, playing) is applied to a fresh node after its patch is loaded and RE-APPLIED after every patch swap: a saved patch's own transport must not win (case j). A plan made for
// a song whose transport differs from the previous plan's (the plan says so: newSong) replaces the host's; otherwise the host's (moved by tempo events) stays.
// MEMORY (ruling D7): one TOTAL budget per host. plan() adds up, BEFORE building anything, the bytes the engine says each node's patch needs (chains_module_bytes: cmem.inc) over the nodes the plan would have, counting
// the second set that exists during a swap, and refuses the whole plan over the budget (noop, overBudget()).
// SIDECHAIN (C3, the web rule with its line refs). A chains module with a Source (`sck`: Sidechain In / Comp, the
// shared Compressor, Noise gate, Bus Comp, Glue Comp, Envelope filter) hears ctx.key(sck) (chains-worklet.js:18-23, 6195-6199): 0 Self; 1..8 Send n: what every
// Sidechain Out of every node sent to n; 9.. Track (sck - 9): that track's own sound. The page wires them around the nodes (index.html makePlayer, beta d4ce0aa):
//   TAPS  (24125-24156): tapNode() merges `buses[t].inp` (TRIM out) of the tracks keyTrackList() picks (22026: sorted, t < NT, at most 32) into ONE ChannelMerger, one
//         channel each, connected to input 2 of every node while chnTaps(patch) (22047: a SCK_TYPES module whose saved params.sck picks a track). The node's tapMap is
//         that list. A DAG: the node hears the tap of the SAME quantum. HERE: Mixer::setTaps (mix.h) makes the down-mix before any track runs; the hook hands the node
//         one pointer per track (index = track, no tapMap: the engine's channel k is track k), null for a track the page does not merge (the engine reads zeros).
//   SENDS (24157-24169): every node's output 1 (8 channels: its Sidechain Outs) -> sendBus (a GainNode: the sum) -> a DelayNode of 128 / sr -> input 3 of every node,
//         while chnSends(patch) (22049: a Sidechain Out, or a SCK_TYPES module whose saved params.sck is 1..8). One block late, whatever order the nodes run in.
//         HERE: each node writes its sends into a buffer of its own track; at the start of the next Mixer::render (the block hook) the buffers of the nodes that
//         wrote are summed (ascending track: the first copied, the others added, float32) into the one buffer every node reads in that block. A node removed or
//         replaced by a commit still has its last block heard once (the page's delay line still holds it).
//   The tap mask and whether sends are wired are worked out on the CONTROL thread by plan() (sidechainOf), carried by the plan, and set by commit(). The hook and the
//   block hook allocate nothing, lock nothing, free nothing; the send buffers are made with the host. A chains node never sleeps (no silence skip in the engine
//   or the hook), so a keyed node always runs while its key sounds; a tapped track that is silent (or has no voice at all) gives a tap of zeros.
//   NOT CHROME: Chrome's DelayNode reads float32(128 / sr) x sr = 127.9999986 frames, so its output blends 1.4e-6 of the next sample in; and in a cycle Chrome's pull
//   order decides which nodes' sends are one block old. Here: exactly one quantum, the JS comment's rule (chains-worklet.js:527-531). The host's blocks must be the
//   128-frame quantum (SongRenderer, LiveHost); a hook call longer than 128 frames passes no sends (counted: sendLong).
// THE CHN SWITCH RAMP (n1/chn-ramp; the page's chnIn / chnOut, index.html:24794-24824: XF = 0.02, `ramp` = cancelScheduledValues, setValueAtTime(now value), linearRampToValueAtTime(to, now + XF)). A commit made
//   with `ramp` true (LiveHost: a ChainsCommit, i.e. a song_publish while PLAYING; never a play's plan, never an offline render) on a LIVE host crossfades a track whose node comes or goes, as the page does, instead of the hard
//   switch: per track three linear gains read per sample, out = dry x in + wet x node(in) + old x oldNode(in), each ramped from its value NOW to its target over round(0.02 x sr) frames.
//     a node comes (CHN on):  wet 0 -> 1 (the fresh node), dry (now) -> 0.
//     a node goes (CHN off):  the node keeps running as the OLD node (no feeds, no sends: the bus plan no longer has it), old (= wet now) -> 0, dry (now) -> 1, wet = 0. The mixer keeps the track's hook until the old ramp ends;
//                             then beginBlock() hands the node to the control thread through a fixed ring (grave_, no allocation) and drops the hook; serviceSpares() (control) drains its takes and deletes it.
//   A node that goes while an older one is still fading cuts that older one at once (it goes back in the plan; the page would keep both: a switch twice within 20 ms). A commit WITHOUT `ramp` (a play, an offline render,
//   a node replaced in place) is the hard switch as before and ends every ramp (an old node goes back in its plan). Once a ramp has ended the hook is exactly the old one (the steady state is bit-identical). A hook call
//   longer than kBlock frames while ramping ends the ramps at once (cannot happen in LiveHost). No allocation, no lock: the ramp state is fixed arrays, the scratch pairs are made with the host.
#ifndef THUNDER_CHAINS_CHOST_H
#define THUNDER_CHAINS_CHOST_H
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "chains/chains.h"
#include "mix/mix.h"
#include "rt/json.h"
#include "rt/spsc.h"
#include "seq/seq.h"

namespace thunder {

constexpr int kChainsHostEvents = 4096;   // events waiting for their block: 32 tracks x 30 (BYP 0Y: 15 switches and their 15 restores) = 960 a row, a few rows inside the sequencer's look-ahead
constexpr size_t kChainsHostDefaultBudget = (size_t)1536 << 20;   // 1.5 GiB for all the nodes of a host (D7); a phone host passes less
constexpr size_t kChainsNodeOverhead = 300 << 10;                 // what a node holds besides its patch: 128 tracks of input and bus buffers, the sends (about 280 KB), rounded up

// C4 (RESAMPLE TAKES, live). A Resample module in a node records Bars bars of what reaches it and hands the take to its engine's queue (audio thread: two buffer pairs made with the module, nothing allocated;
// chains.h). The page's worklet posts the same take to the page ({op:'resample', value:{id, L, R, sr, bars, tempo, pad, slices, track}}), which loads it into a pad (index.html resampleIn / resampleApply).
// Here the CONTROL thread takes the takes out of the nodes' queues (drainTakes: in serviceSpares, the steady path, and in settle(), before a plan that swapped a patch out or removed a node is deleted: a queued take
// points into the patch it was recorded by, chains.h THE LIFETIME RULE) and COPIES each into a ChainsTake the host keeps until popTake(). The module's buffers go back to it at once.
// ONE MODULE, MANY NODES: every node holds the whole patch, so one Resample module records on every node that runs it, and the page keeps the LOUDEST take of a module id (resampleIn: peak = max |x| over every 7th sample of
// L and R; a later take replaces the kept one only if its peak is strictly greater; the others are dropped). The host applies the same rule to the takes of one id still waiting here, so it never keeps two of the same id
// (the page's choice is unchanged: it would have dropped the quieter one; and the memory and the bridge carry one take, not one per node). At most kChainsHostTakes distinct takes wait; a new one beyond that, or one whose copy
// cannot be allocated, is dropped and counted (takesDropped()). An offline host (live = false) keeps nothing: the takes are released unread.
constexpr int kChainsHostTakes = 8;
struct ChainsTake {
  int track = -1;                // the node (track 0..31) whose take this is (the page's value.track)
  char id[48] = {};              // the module id (value.id)
  int n = 0;                     // frames (value.L.length)
  double sr = 0, tempo = 0;      // value.sr, value.tempo
  int bars = 0, pad = 0, slices = 0;   // value.bars (1, 2, 4, 8), value.pad (io.p.pad | 0), value.slices (0, 4, 8, 16, 32)
  float peak = 0;                // the page's peak (above)
  std::unique_ptr<float[]> L, R; // n floats each (float32, as the worklet's Float32Array)
};

// The song's transport the nodes get (tempo, lpb, ticks); `playing` is true from sample 0 in an offline render (index.html:25862).
struct ChainsSongTransport { double tempo = 120, lpb = 4, ticks = 6; bool operator==(const ChainsSongTransport& o) const { return tempo == o.tempo && lpb == o.lpb && ticks == o.ticks; } };

struct ChainsHostStats {
  uint64_t blocks = 0;            // node blocks run by the hook
  uint64_t failedBlocks = 0;      // blocks in which the engine failed: the track's output is silence (the buses are cleared, as the worklet's catch does)
  uint64_t droppedEvents = 0;     // events that found the array full
  uint64_t badEvents = 0;         // events with a track / switch / time / value that cannot be applied (dropped)
  uint64_t eventsApplied = 0;
  uint64_t feedMismatch = 0;      // a feed the mixer handed over whose track is not the bus map's j-th (cannot happen with a plan from bus_plan)
  uint64_t chcNoNode = 0;         // chc events for a track that has no node (the page: no node, nothing): dropped when they arrive
  uint64_t refused = 0;           // plans refused whole (the patch, or no memory)   (control side)
  uint64_t overBudget = 0;        // plans refused for the memory budget              (control side)
  uint64_t busyRefused = 0;       // plan() calls refused because a plan was in flight (control side)
  uint64_t sendLong = 0;          // C3: hook calls longer than one 128-frame quantum: no sends passed (cannot happen in SongRenderer / LiveHost)
};

// What plan() makes and commit() adopts. See the ownership protocol above.
class ChainsPlan {
 public:
  ChainsPlan() = default;
  ChainsPlan(const ChainsPlan&) = delete; ChainsPlan& operator=(const ChainsPlan&) = delete;
  ~ChainsPlan();
  uint32_t nodeMask() const { return nodeMask_; }       // the tracks that have a node after this plan (for a no-op plan: before it)
  int refused() const { return refused_; }               // 1 when the engine refused the patch. The patch is ONE document for every node, so one refusal refuses the whole plan: it is a no-op
  bool overBudget() const { return overBudget_; }        // the plan would pass the host's memory budget: refused whole, a no-op
  bool noop() const { return noop_; }                    // commit() changes nothing
  bool committed() const { return committed_; }
  size_t bytes() const { return bytes_; }                // what the nodes of the plan need in all (during a swap: the second patch included)
  size_t patchBytes() const { return patchBytes_; }      // what one node's patch needs (cmem.inc)
  const BusPlan& bus() const { return bus_; }
  uint32_t taps() const { return taps_; }                // C3: the tracks the page merges into the nodes' input 2 (0: the patch picks no track, or nothing is connected)
  bool sends() const { return sends_; }                  // C3: the nodes' sends are wired (chnSends)
  bool full() const { return full_; }                    // a WHOLE-PATCH plan (not keep-patch): the nodes' patches are swapped / replaced (the audio side counts them: records older than the latest one are stale)
  int retiredPatches() const { return nOldPatch_; }      // after commit(): the patches it swapped out (the control thread frees them with the plan)
  int retiredNodes() const { return nOldNode_; }         // after commit(): the nodes it replaced or removed
  int nodes() const { int n = 0; for (uint32_t m = nodeMask_; m; m &= m - 1) n++; return n; }
  std::vector<int> busMap(int t) const { std::vector<int> v; for (int i = 0; i < nTrk_; i++) if (trk_[i].track == t && !trk_[i].remove) for (int j = 0; j < trk_[i].nBus; j++) v.push_back(trk_[i].busMap[j]); return v; }   // the bus map of a track this plan keeps (control side, tests)
 private:
  friend class ChainsHost;
  struct Trk { int track = 0; chains::ChainsNode* node = nullptr; /* the node after this plan (not owned) */ chains::ChainsNode* fresh = nullptr; /* owned until commit */ waves::PatchImpl* patch = nullptr; bool remove = false; int nBus = 0; uint8_t busMap[kMixFeedMax] = {}; };
  Trk trk_[kSongNT]; int nTrk_ = 0;
  BusPlan bus_; uint32_t nodeMask_ = 0; int refused_ = 0; bool overBudget_ = false, noop_ = false, committed_ = false, settled_ = false, newSong_ = false, full_ = true, sends_ = false; uint32_t taps_ = 0; size_t bytes_ = 0, patchBytes_ = 0; ChainsSongTransport song_;
  chains::ChainsNode* oldNode_[2 * kSongNT] = {}; int nOldNode_ = 0;   // filled by commit() (two a track at most: the node replaced / removed, and a CHN-ramp old node cut short)
  waves::PatchImpl* oldPatch_[kSongNT] = {}; int nOldPatch_ = 0;
};

class ChainsHost {
 public:
  explicit ChainsHost(double sampleRate, size_t budgetBytes = kChainsHostDefaultBudget, bool live = false);   // control thread. live: the nodes are made with inlineService off (see LIVE)
  ~ChainsHost();                             // deletes the nodes it adopted (nothing may be running)
  bool valid() const { return ev_ != nullptr && sendBuf_ != nullptr && xfBuf_ != nullptr; }   // false: the event array (or C3's send buffers) could not be allocated; plan() then returns null (counted refused) and event() drops (counted)
  ChainsHost(const ChainsHost&) = delete; ChainsHost& operator=(const ChainsHost&) = delete;
  void serviceNan();   // CONTROL THREAD (audit W-3): every settled node's modules that went non-finite get their fresh object made here, and the old ones freed (ChainsEngine::serviceNanRemakes). Call it from the control loop.
  // CONTROL THREAD (C4, the pump service() driver): serviceNan's work AND the pump modules' spare instances (ChainsEngine::serviceSparesOf on every settled node's current patch): the dead instances the audio side handed back are
  // freed here and the next spare is made here (PumpMod::service, inside the pump gate), so the audio thread only ever swaps a ready spare in. Same thread discipline as serviceNan: the settled nodes only (ctlNode_), each node's
  // currentPatch() (the patch its audio side runs now; a patch swapped out by a commit not yet settled is freed by this same thread, with its plan, so it is never serviced while freed). One control thread; call it from the
  // control loop (LiveHost::collect) after the settles. Supersedes serviceNan (it runs the W-3 remakes too).
  void serviceSpares();
  // C4 (RESAMPLE TAKES, above). CONTROL THREAD. serviceSpares() and settle() collect the takes; popTake() hands out the oldest waiting one (false: none). takesDropped(): takes dropped (store full, or no memory for the copy).
  bool popTake(ChainsTake* out);
  uint64_t takesDropped() const { return takesDropped_; }
  int takesWaiting() const { return (int)takes_.size(); }

  // The heard set of an offline mix (pass(): index.html:25909-25913 keepT = audible tracks that have notes, busStemPlan adds the buses a kept track feeds, busClosure (:25823) the audible sources of every kept bus).
  // audible: Mixer::audibleMask(); noteTracks: bit t = the song plays a note on track t. (A stem's heard set is the stem's own: SongRenderer::setStem.)
  static uint32_t keepMask(const BusPlan& plan, uint32_t audible, uint32_t noteTracks);

  // CONTROL THREAD. chainOn: kSongNT flags; heard: bit t = the track is heard (keepMask(), or a stem's heardMask(): pass() makes chains for `keep` only). A track gets a node when it is heard, its CHN flag is on
  // and the patch has a Chain Out for it (chains_feed). A track that has a node keeps it and gets the new patch prepared for a swap. Null: a plan is in flight (busyRefused), or memory ran out.
  // keepPatch (R4): a track that has a node keeps it AND the patch it runs: nothing is prepared for it (its Trk.patch stays null, so commit only sets its bus map and its module state survives), and the memory budget counts one
  // patch for it, not two (no second set exists). A node made fresh by the same plan loads `chainPatch` as ever. The caller promises that the patch the nodes run is the one it would have prepared (a diff that is Same or Params only).
  ChainsPlan* plan(Json chainPatch, const bool* chainOn, uint32_t heard, const ChainsSongTransport& song, bool keepPatch = false);
  void settle(ChainsPlan* p);                // CONTROL THREAD: the plan's fate is known (see the protocol)

  // AUDIO THREAD (or the control thread before the first block). Nodes and maps first, the mixer's hooks, the bus plan last. The plan keeps what was replaced. A second commit of a plan does nothing.
  // ramp (n1/chn-ramp, THE CHN SWITCH RAMP above): a live host crossfades the tracks whose node comes or goes over 20 ms; false: the hard switch (a play, an offline render).
  void commit(ChainsPlan* p, Mixer& mix, bool ramp = false);
  bool ramping(int t) const { return t >= 0 && t < kSongNT && (xf_[t].oldNode || xf_[t].dry.moving() || xf_[t].wet.moving()); }   // AUDIO THREAD (tests): track t's CHN switch ramp is running
  bool fadingNode(int t) const { return t >= 0 && t < kSongNT && xf_[t].oldNode != nullptr; }                                   // AUDIO THREAD (tests): a node that went is still fading out

  // AUDIO THREAD: a SEV_CHC / SEV_TEMPO event (anything else is refused). true: kept (or, a tempo with no node, applied to the host's transport).
  bool event(const SeqEvent& e);
  // AUDIO THREAD: the block that starts at `frame` is about to render: apply every event due at or before it (see EVENTS).
  void beginBlock(int64_t frame);
  // AUDIO THREAD (R10, R8; see LIVE). play: the song starts: the transport's tempo is `tempo`, the event queue is cleared, playing, applied to every node (startN + 1 as it starts playing; a host that was already playing goes
  // through not playing first, as the page's tStart does with tStop(true)). stop: the queue is cleared, not playing, applied to every node. param: the page's `param` op to every node (every node holds the whole patch).
  // None of them allocates, locks or frees (ChainsEngine::setParam / setTransport allocate nothing: chains.h).
  void play(double tempo, double lpb, double ticks);   // the page's chainsTempo at the end of tStart: the WHOLE song transport {tempo, lpb, ticks} (V4), playing true
  void stop();
  void param(std::string_view id, std::string_view name, double v);

  // C3 (SIDECHAIN above): the page's keyTrackList / chnTaps / chnSends over the patch alone. taps: bit t = track t (t < NT) is picked by a module's saved params.sck
  // (Math.round(+sck) > 8: track round - 9), and only when chnTaps holds (any pick, a track past NT included); sends: chnSends. CONTROL THREAD (reads JSON).
  static void sidechainOf(Json chainPatch, uint32_t* taps, bool* sends);
  // The song's impulse responses (ChainsEngine::setIrs) for the nodes there are NOW: for an offline render, whose nodes are all made before the first block. Not while audio runs.
  void setIrs(const modfx::SongIR* const* irs) { for (int t = 0; t < kSongNT; t++) if (ctlNode_[t]) ctlNode_[t]->engine().setIrs(irs); }
  // C3: SongRenderer::setChains(false): the mixer's chain hooks, block hook and taps off, the bus plan left to the caller. AUDIO THREAD (or before the first block).
  void detach(Mixer& mix);
  uint32_t tapMask() const { return tapMask_; }   // AUDIO THREAD (tests)
  bool sendsOn() const { return sendOn_; }        // AUDIO THREAD (tests)
  const float* sendIn(int k) const { return k >= 0 && k < chains::kSends ? sendBuf_.get() + (size_t)k * chains::kBlock : nullptr; }   // AUDIO THREAD (tests): what every node hears on send k this block

  // The mixer's hook (Mixer::setChain): the bus's feeds -> NodeIn.feeds in bus-map order, ChainsNode::process in place on the track's pair.
  static void hook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds);

  // M3 (METERS-DESIGN CHLVL): THE LEVEL TAP of a watched track. AUDIO THREAD for all three. setPeakWatch(mask): bit t = the hook of track t keeps the running peak of its IN (the pair as the hook got it: after TRIM)
  // and OUT (the pair after the node) since the last popPeaks; a track that is watched with no change keeps its running peak, a track that becomes watched starts from 0, one that stops is zeroed. A mask of 0 (the
  // default, and every offline host): the hook does not touch a sample for the tap (one branch). popPeaks(t, pk): pk = {inL, inR, outL, outR} linear, then the running peak is reset; false (and pk untouched) when the
  // track has no node now. No allocation, no lock: fixed arrays, written and read by the audio thread alone.
  void setPeakWatch(uint32_t mask);
  bool popPeaks(int t, float pk[4]);
  bool hasNode(int t) const { return t >= 0 && t < kSongNT && node_[t] != nullptr; }   // AUDIO THREAD
  // n1/chains-readouts (CHAINS TELEMETRY; chains.h TELEMETRY, live.h section 11). AUDIO THREAD for all three. telWatch(on, track): the nodes watched are every node (track -1) or that track's; a watched node counts its jack peaks and runs the
  // page's telemetry run list (ChainsEngine::setTelRt); the choice is kept, so a node a later commit() brings in is watched too. telCollect(M): the watched nodes' readings into M's frame (telBegin first, telEnd after), in track order;
  // returns the nodes read (0: no watched track has a node). With nothing watched nothing is counted or read (one flag test per module per block in the engine).
  void telWatch(bool on, int track);
  int telCollect(chains::TelMerge& M);
  bool telWatching() const { return telOn_; }
  ChainsHostStats stats() const { return st_; }              // ONE-thread hosts only (a copy of fields both threads write): see LIVE
  ChainsHostStats audioStats() const;                         // AUDIO THREAD: the audio side's fields (the control side's are zero)
  ChainsHostStats ctlStats() const;                           // CONTROL THREAD: the control side's fields (the audio side's are zero)
  int audioNodes() const { return nNodes_; }                  // AUDIO THREAD: nodes the audio side has now
  bool playing() const { return playing_; }                   // AUDIO THREAD (tests)
  const ChainsSongTransport& transport() const { return tp_; }
  chains::ChainsNode* node(int t) { return t >= 0 && t < kSongNT ? node_[t] : nullptr; }   // (tests)
  int pendingEvents() const { return nEv_; }
  size_t budget() const { return budget_; }
  // the frame an event of each kind falls due at (public so the tests can pin the two rules)
  int64_t tempoDue(double t) const;
  int64_t chcDue(double t) const;

 private:
  struct Ev { int64_t due; uint8_t type; int8_t track; int8_t p; double v, tks; };
  ChainsPlan* planImpl(Json chainPatch, const bool* chainOn, uint32_t heard, const ChainsSongTransport& song, bool keepPatch);
  bool put(const Ev& e);
  void applyTransport(chains::ChainsNode& n);
  void resetSwitches();                            // resetSeq: every BYP b1..b15 and KN1..KN8 back to -1 (the patch's own / the Knob's Value), audio side
  void applyAll();                                 // applyTransport to every node (audio side)
  double sr_, q_;                                  // q_ = 128.0 / sr in double, as the page's `q`
  size_t budget_;
  chains::ChainsNode* node_[kSongNT] = {};         // audio side's view
  chains::ChainsNode* ctlNode_[kSongNT] = {};      // control side's view: the nodes of the last settled plan
  ChainsSongTransport tp_; bool tpSet_ = false;    // the song's transport as it is now (tempo events move it)
  bool playing_ = true;                            // audio side: the `playing` the nodes are sent (true: an offline render plays from sample 0; a live host calls stop() once when it is made)
  bool live_ = false;                              // constants: made with `live` (see LIVE)
  ChainsSongTransport lastSong_; bool haveLast_ = false;   // control side: the song transport of the last settled plan
  int nNodes_ = 0;                                 // audio side: nodes now
  bool inFlight_ = false;                          // control side
  std::unique_ptr<Ev[]> ev_; int nEv_ = 0;   // on the heap (made with the host, control side): a host on a 1 MB stack (MSVC) must not hold 160 KB of events
  bool telOn_ = false; int telTrack_ = -1;   // n1/chains-readouts: AUDIO, the telemetry watching in force
  uint32_t pkWatch_ = 0; float pk_[kSongNT][4] = {};   // M3, AUDIO: the tapped tracks and their running peaks {inL, inR, outL, outR}
  ChainsHostStats st_;
  // C4: the takes collected from the nodes (CONTROL THREAD only: filled by drainNode's sink, emptied by popTake)
  static void takeSink(void* user, int focus, const chains::ResampleTake& t);
  void drainNode(chains::ChainsNode* n) { if (n) n->engine().drainTakes(); }
  std::vector<ChainsTake> takes_; uint64_t takesDropped_ = 0;
  // C3 (SIDECHAIN above), AUDIO side. sendBuf_: (1 + kSongNT) x kSends x kBlock floats, made with the host: [0] the sum every node hears this block, [1 + t] what node t
  // sent this block. sendW_: bit t = node t wrote its sends this block (summed by the next block hook); inZero_: the sum is all zeros (nothing to clear again).
  static void blockHook(void* user, int frames, double t0);
  Mixer* mix_ = nullptr; uint32_t tapMask_ = 0; bool sendOn_ = false;
  std::unique_ptr<float[]> sendBuf_; uint32_t sendW_ = 0; bool inZero_ = true;
  // n1/chn-ramp (THE CHN SWITCH RAMP above), AUDIO side. Lin: a linear ramp from `from` to `to` over n frames, k of them gone (k >= n: at `to`).
  struct Lin {
    float from = 0, to = 0; int k = 0, n = 0;
    bool moving() const { return k < n; }
    float cur() const { return k < n ? (float)((double)from + ((double)to - (double)from) * (double)k / (double)n) : to; }
    float at(int i) const { const int j = k + i; return j < n ? (float)((double)from + ((double)to - (double)from) * (double)j / (double)n) : to; }
    void go(float target, int frames) { from = cur(); to = target; k = 0; n = frames; }
    void snap(float v) { from = to = v; k = n = 0; }
    void step(int frames) { if (k < n) { k += frames; if (k >= n) { k = n = 0; from = to; } } }
  };
  struct Xf { Lin dry, wet, old; chains::ChainsNode* oldNode = nullptr; Xf() { dry.snap(1); } };
  Xf xf_[kSongNT];
  int xfN_ = 960;                                  // round(0.02 x sr): the page's XF
  std::unique_ptr<float[]> xfBuf_;                 // 4 x kBlock: the dry pair and the old node's pair
  Spsc<chains::ChainsNode*, 64> grave_;            // old nodes whose fade ended: audio pushes (beginBlock), control pops and deletes (serviceSpares)
  void runNode(chains::ChainsNode* nd, int track, float* L, float* R, int frames, const MixFeed* feeds, int nFeeds, bool primary);
};

}  // namespace thunder
#endif
