// THE LIVE HOST (U37 P2): see live_host.h (the declaration, one comment per method) and include/thunder/live.h (the contract). This file is the core of it: life, song, pads, transport, the quantum, the events and the
// step dump, and (P3) the track and master effects, the master chain, PDC and the meters. NOT here (later units): MIDI (P4), the C API functions (P5). SoundFont pads: n1/live-soundfont (fontAdd .. padSfClear, below).
//
// BUILT WITH EXCEPTIONS (core/CMakeLists.txt, like render.cpp and pads_snap.cpp): the CONTROL side calls Song::load, Seq / SeqSession construction and std::vector code that throw std::bad_alloc, which is caught
// here and returned as E_MEMORY (live.h, OUT OF MEMORY). The AUDIO side (process() and everything it calls) throws nothing, allocates nothing, takes no lock, frees nothing and does no I/O.
//
// WHO TOUCHES WHAT. Every member is either CONTROL ONLY, AUDIO ONLY, or crosses through a named Spsc / SnapSlot / atomic with its memory order stated at the member (live_host.h, STATE). The audio side never frees what
// the control side allocated: song snapshots, pads snapshots, play plans and buffers travel back through rings and are freed by collect().
#include "live/live_host.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <thread>

#include "chains/cdiff.h"
#include "fx/pumpfx.h"   // ML: pump::hold / tel / rings and PumpGate (the pump windows)
#include "engine/layer_pe.h"
#include "live/dump_plain.h"
#include "midi/midi_spp.h"
#include "modfx/modfx.h"
#include "render/render.h"
#include "render/live_cfg.h"
#include "rt/num.h"
#include "waves/waves.h"   // n1/waves-live-edits: the runner sets an edit message carries are made and freed here

void (*thunder_test_idle_seam)() = nullptr;   // TEST ONLY (test_live_idle_fade sets it): called just after idleBegin in quantum(). Null in the apps: one pointer test a quantum.
namespace thunder {

static_assert(sizeof(thunder_live_ev_head) == 16 && sizeof(thunder_live_ev_clock) == 56 && sizeof(thunder_live_ev_pos) == 32 && sizeof(thunder_live_ev_rows) == 24 && sizeof(thunder_live_ev_rowent) == 8
              && sizeof(thunder_live_ev_state) == 24 && sizeof(thunder_live_ev_song) == 24 && sizeof(thunder_live_ev_pads) == 24 && sizeof(thunder_live_ev_error) == 32 && sizeof(thunder_live_ev_late) == 40
              && sizeof(thunder_live_ev_meters) == 304, "the record layouts of live.h (the same on wasm32 and 64-bit)");
/* M3 */ static_assert(sizeof(thunder_live_ev_chlvl) == 40 && sizeof(thunder_live_ev_chlvl) % 8 == 0, "the M3 record layout of live.h");
/* M2 */ static_assert(sizeof(thunder_live_ev_masterm) == 248 && sizeof(thunder_live_ev_masterm) % 8 == 0 && sizeof(thunder_live_ev_masterm) <= THUNDER_LIVE_EV_MAX, "the M2 record layout of live.h (METERS-DESIGN 4.1)");
/* M1 */ static_assert(sizeof(thunder_live_ev_fxlvl) == 56 && sizeof(thunder_live_ev_fxdyn_ent) == 16 && sizeof(thunder_live_ev_fxdyn) == 152 && sizeof(thunder_live_ev_fxdyn) <= THUNDER_LIVE_EV_MAX && sizeof(thunder_live_ev_fxlvl) % 8 == 0 && sizeof(thunder_live_ev_fxdyn) % 8 == 0, "the M1 record layouts of live.h (METERS-DESIGN 4.1)");

namespace {
// stats.* of the audio side, in pub_[]: the audio thread stores each once a quantum (relaxed), any thread loads (relaxed)
enum Pub { P_FRAMES, P_ORIGIN, P_QUANTA, P_CALLS, P_STEPS, P_EVENTS, P_SEQDROP, P_SKIPS, P_CMDS, P_DUMPDROP, P_VOICES, P_PEAKV, P_NOTES, P_NPLAYED, P_NLATE, P_NNOPAD, P_NLIVE, P_NSF, P_NVARMISS,
  P_NSTRETCH, P_EVIGN, P_CMDLATE, P_EVTDROP, P_EVTCRIT, P_REANCH, P_PREP, P_LIVEFAIL, P_LIVELATE, P_SONGADOPT, P_CLEARED, P_NOSEQ, P_LATENCY, P_FXREMAKE, P_FXFAIL, P_FXADOPT, P_FXSPDROP, P_MIDIFAIL, P_MIDIHANG,
  P_CHBLOCKS, P_CHFAILED, P_CHEVENTS, P_CHDROPPED, P_CHBAD, P_CHNONODE, P_CHMISMATCH, P_CHNODES, P_CHSTALE, P_NSTEXACT, P_NSTSTALE, P_STASKDROP, P_NLIVEPLAYED, P_COUNT };   // C2: the chains host's audio-side counters
constexpr double kEndStopSec = 0.3;          // the web's frame() rule: the MIDI stop 0.3 s after the song's end (live.h, THE STATE MACHINE)
constexpr int64_t kMaxHostFrame = (int64_t)1 << 62;   // frame0, t0 and `at` above this are E_ARG: engine + offset arithmetic cannot overflow
constexpr double kPlayDelaySec = 0.08;       // t0 < 0: the next quantum's start + 0.08 s (live.h, thunder_live_play_opts::t0)
constexpr int kBudgetErr = THUNDER_LIVE_E_LIMIT;
inline bool finite(double x) { return std::isfinite(x); }
inline int64_t toFrame(double sec, double sr) { return (int64_t)std::llround(sec * sr); }
}  // namespace

PlayPlan::~PlayPlan() {
  for (int t = 0; t <= kSongNT; t++) { delete fx[t]; fx[t] = nullptr; }
  if (chains) { if (chainsHost) chainsHost->settle(chains); delete chains; chains = nullptr; }   // C2: settled first (committed: its nodes become the control view; never committed: abandoned, the view stays), then deleted (what commit retired goes with it)
}

// =========================================================================================================================================================================================================
// CONTROL: life
// =========================================================================================================================================================================================================
LiveHost* LiveHost::create(const thunder_live_opts& o, char* err, size_t errCap) {
  auto fail = [&](const char* m) -> LiveHost* { if (err && errCap) std::snprintf(err, errCap, "%s", m); return nullptr; };
  if (err && errCap) err[0] = 0;
  if (o.reserved0 || o.reserved1 || o.reserved2) return fail("reserved option field is not zero");
  const double sr = o.sample_rate == 0 ? 48000.0 : o.sample_rate;
  if (!(sr >= 8000 && sr <= 384000)) return fail("sample_rate outside 8000 .. 384000");
  if (o.max_pad_bytes > ((uint64_t)1 << 31)) return fail("max_pad_bytes above 2^31");
  if (o.max_song_bytes > (uint64_t)THUNDER_LIVE_MAX_SONG_BYTES) return fail("max_song_bytes above 16 MiB");
  const int maxBlock = o.max_block == 0 ? kLiveQuantum : o.max_block;
  if (maxBlock < 1 || maxBlock > 1048576) return fail("max_block outside 1 .. 1048576");
  const int maxVoices = o.max_voices == 0 ? 64 : o.max_voices;
  if (maxVoices < 1 || maxVoices > 256) return fail("max_voices outside 1 .. 256");
  const int dumpSteps = o.dump_steps == 0 ? 256 : o.dump_steps;
  if (dumpSteps < 1 || dumpSteps > 4096) return fail("dump_steps outside 1 .. 4096");
  constexpr uint32_t kBuilt = THUNDER_LIVE_F_METERS | THUNDER_LIVE_F_DUMP_STEPS | THUNDER_LIVE_F_PAGE_TIMING | THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_MIDI | THUNDER_LIVE_F_CHAINS;
  if (o.flags & ~kBuilt) return fail("unknown flag");

  std::unique_ptr<LiveHost> h(new (std::nothrow) LiveHost());
  if (!h) return fail("out of memory");
  try {
    h->sr_ = sr; h->maxBlock_ = maxBlock; h->flags_ = o.flags;
    h->budget_ = o.max_pad_bytes ? o.max_pad_bytes : THUNDER_LIVE_DEFAULT_PAD_BYTES;
    h->maxSongBytes_ = o.max_song_bytes ? o.max_song_bytes : (uint64_t)THUNDER_LIVE_MAX_SONG_BYTES;
    h->players_.reset(new Players(nullptr, sr, maxVoices));        // no pads until the first snapshot: PadsHost::create publishes an EMPTY one, the first quantum adopts it
    h->dry_.reset(new DryBus(sr, kLiveQuantum)); h->players_->setExtraPool(&h->dry_->pool(), &h->dry_->fonts());   // N1: before the pads host, which sizes its board from the Players
    h->dryQ_.reset(new LiveCmd[kLiveCmdRing]);
    h->players_->setLiveOverridesRoute(true);                      // live engines (padLive): a pad the live pool has plays its engine; its buffer (the rendered twin) is the sampler route's sound otherwise
    h->handSong_.reset(new (std::nothrow) Song); if (!h->handSong_) return fail("out of memory");   // n1/note-on
    h->players_->setDropLate(true);                                // ruling D-4: a note more than 0.15 s late is not played (stats.notes_late)
    h->players_->setStretchAsk(&h->stAsk_);                        // STRETCH: a note whose stretched buffer is missing asks the control side for it (collect)
    if (o.flags & THUNDER_LIVE_F_PAGE_TIMING) h->players_->pool().setPageTiming(true);
    // (set below, once the mixer exists: FX1: page timing also means the page player's beat clock, as render_api.cpp sets it)
    h->padsHost_ = PadsHost::create(*h->players_);                 // after Players: the board covers exactly its pools
    if (!h->padsHost_) return fail("out of memory (pads)");
    h->mix_.reset(new Mixer(sr, kLiveQuantum));
    if (o.flags & THUNDER_LIVE_F_PAGE_TIMING) h->mix_->setPageClock(true);
    if (o.flags & THUNDER_LIVE_F_CHAINS) {   // C2 R1: the chains host, live (its nodes never build a spare on the audio thread); a host that cannot be made fails the create. It starts NOT playing (R10).
      const uint64_t cb = o.chains_bytes > (uint64_t)SIZE_MAX ? (uint64_t)SIZE_MAX : o.chains_bytes;   // (0: the host's default 1.5 GiB)
      h->chains_.reset(new (std::nothrow) ChainsHost(sr, (size_t)cb, true));
      if (!h->chains_ || !h->chains_->valid()) return fail("out of memory (chains)");
      h->chains_->stop();
      h->chTel_.reset(new (std::nothrow) ChainsTelBank()); if (!h->chTel_) return fail("out of memory (chains telemetry)");   // n1/chains-readouts
    }
    if (o.flags & THUNDER_LIVE_F_EFFECTS) { h->fxBank_.reset(new FxBank(sr)); h->fxBank_->setSpares(true); h->fxBank_->setSwapFade(true); }
    if (h->fxBank_ && h->chains_) { const float* s[chains::kSends]; for (int k = 0; k < chains::kSends; k++) s[k] = h->chains_->sendIn(k); h->fxBank_->setSends(s, chains::kSends); }   // FX SIDECHAIN SOURCES: the effects hear the chains sends (both live as long as the host)
    if (o.flags & THUNDER_LIVE_F_EFFECTS) h->telSubs_.reset(new FxTelSub[kFxTelSubs]);   // ML: the pump windows' feeds (~570 KB), made here, before the audio thread exists  // PS: pump slots keep a spare instance made here, on the control side, while they rest (collect() makes them)          // (33 hosts; their hooks are set by the commits)
    if (o.flags & THUNDER_LIVE_F_MASTER) { h->mchain_.reset(new MasterChain(sr, kLiveQuantum)); h->mchain_->setSilenceFloor(1e-15); h->setMasterHook(); }   // master sleep: the silence floor is ON (owner, 9 Dec: "floor on"; master.h THE DITHER FLOOR). Set before the hook, so the audio thread never sees it change
      // SongRenderer::setMasterChain: the hook is on from the start, the chain configured by the first play
    if (o.flags & THUNDER_LIVE_F_METERS) h->meterBank_.reset(new MeterBank(sr));
    if (o.flags & THUNDER_LIVE_F_MIDI) { char me[128] = {0}; h->midi_ = thunder_midi_create(sr, me, sizeof me); if (!h->midi_) return fail(me[0] ? me : "out of memory (midi)"); }   // the host OWNS it (live.h MIDI): freed in ~LiveHost
    h->click_.setRate(sr);   // NC
    h->scopeBuf_.reset(new (std::nothrow) std::atomic<float>[THUNDER_LIVE_SCOPE_RING]);   // n1/spectrum-tap: made here, before the audio thread exists
    if (h->scopeBuf_) for (int i = 0; i < THUNDER_LIVE_SCOPE_RING; i++) h->scopeBuf_[i].store(0.f, std::memory_order_relaxed);
    h->tsBuf_.reset(new (std::nothrow) std::atomic<float>[(size_t)THUNDER_LIVE_TSCOPE_SLOTS * THUNDER_LIVE_TSCOPE_RING]);   // n1/track-analysers: made here, before the audio thread exists
    if (h->tsBuf_) for (size_t i = 0; i < (size_t)THUNDER_LIVE_TSCOPE_SLOTS * THUNDER_LIVE_TSCOPE_RING; i++) h->tsBuf_[i].store(0.f, std::memory_order_relaxed);
    h->evs_.reset(new (std::nothrow) SeqEvent[kRenderEvents]);
    h->step_.reset(new (std::nothrow) SeqStep());
    h->q_.reset(new (std::nothrow) float[(size_t)kLiveQuantum * 2]());
    h->padVars_.reset(new (std::nothrow) PadVars[kRenderPads]);
    if (!h->evs_ || !h->step_ || !h->q_ || !h->padVars_) return fail("out of memory");
    if (o.flags & THUNDER_LIVE_F_DUMP_STEPS) {
      h->dumpEvCap_ = (uint32_t)kRenderEvents + (uint32_t)dumpSteps * 64u;   // room for one worst-case step and `dumpSteps` ordinary ones
      h->dumpEvs_.reset(new (std::nothrow) SeqEvent[h->dumpEvCap_]);
      h->dumpHeads_.reset(new (std::nothrow) Spsc<LiveDumpHead, 1024>());
      if (!h->dumpEvs_ || !h->dumpHeads_) return fail("out of memory (step dump)");
    }
    for (int i = 0; i < 64; i++) h->pub_[i].store(0, std::memory_order_relaxed);
    for (int p = 0; p < kRenderPads; p++) h->sfFont_[p] = -1;   // n1/live-soundfont: no pad has a preset
    h->refreshCtl();
  } catch (...) { return fail("out of memory"); }
  return h.release();
}

LiveHost::~LiveHost() {
  // The audio thread has stopped (live.h, thunder_live_destroy). No MIDI quantum is run here: nothing could deliver its records (the handle is freed below, and the shell has freed its thunder_midiout first). The duty of a shell
  // that must not leave a hung note is thunder_live_stop, one more process call and a drain BEFORE destroy (verify-p4 finding 4: an earlier version ran one here, which nobody could ever see).
  // R14 (C2): every chains plan, wherever it is, is settled and deleted HERE, while chains_ lives (it is destroyed after this body, after the mixer: the mixer's hooks point into it). A plan in a queued / stalled / returned PlayPlan goes
  // with the PlayPlan (~PlayPlan settles it: never committed = abandoned; committed and returned = its nodes become the control view, and then the host frees them); one in a ChainsCommit command or in chBack_ is settled and deleted below.
  auto dropChains = [&](ChainsPlan* cp) { if (!cp) return; if (chains_) chains_->settle(cp); delete cp; };
  LiveCmd c; while (cmds_.pop(c)) { if (c.type == LiveCmdType::Play) delete static_cast<PlayPlan*>(c.p); else if (c.type == LiveCmdType::FxCommit) delete static_cast<FxPlan*>(c.p); else if (c.type == LiveCmdType::ChainsCommit) dropChains(static_cast<ChainsPlan*>(c.p)); }
  for (int i = 0; i < nPend_; i++) if (pend_[i].type == LiveCmdType::FxCommit) delete static_cast<FxPlan*>(pend_[i].p);
  delete stalledPlay_; stalledPlay_ = nullptr;
  for (int t = 0; t <= kSongNT; t++) { delete stagedFx_[t]; stagedFx_[t] = nullptr; }
  { FxPlan* fp; while (fxBack_.pop(fp)) delete fp; }
  dropMove(moveHeld_); dropMove(moveBox_.exchange(nullptr)); moveHeld_ = nullptr;
  { TrackMove* m; while (moveBack_.pop(m)) dropMove(m); }
  PlayPlan* pp; while (playBack_.pop(pp)) delete pp;
  { ChainsPlan* cp; while (chBack_.pop(cp)) dropChains(cp); }
  delete padsHost_; padsHost_ = nullptr;   // frees every buffer, whatever the voices say; Players is destroyed after this body and does not dereference its pads
  delete livePend_.exchange(nullptr); delete liveBack_.exchange(nullptr);   // live engines: an offered pool never adopted, one handed back and not collected
  { LiveParamMsg* m; while (liveParams_.pop(m)) delete m; while (liveParamsBack_.pop(m)) delete m; delete liveParamHeld_; liveParamHeld_ = nullptr; }   // n1/live-params
  // (n1/waves-live-edits: wavesFadeHeld_'s old runners may be read by a lead of the pool in use: freed after that pool, below)
  if (players_) { delete players_->takeTailForce(); delete players_->adoptLive(nullptr); }                        // the pool in use (nullptr when it is the players' own)
  delete wavesFadeHeld_; wavesFadeHeld_ = nullptr;                          // n1/waves-live-edits: the old runners of a swap still fading (no lead refers to them now)
  if (midi_) { thunder_midi_free(midi_); midi_ = nullptr; }
}

void LiveHost::refreshCtl() {
  ctlPadHeld_.store((uint64_t)padsHost_->bytesHeld() + stagedVarBytes_ + fontBytes_, std::memory_order_relaxed);   // (fonts: n1/live-soundfont; the live nodes are not in this figure, as before)
  ctlPadRetired_.store((uint64_t)padsHost_->bytesRetired(), std::memory_order_relaxed);
  ctlLiveBytes_.store((uint64_t)liveBytesTotal_, std::memory_order_relaxed);   // n1/live-pad-masks: stats.live_bytes
  ctlPadBuffers_.store((int32_t)padsHost_->buffers(), std::memory_order_relaxed);
  ctlPadRetiredN_.store((int32_t)padsHost_->retired(), std::memory_order_relaxed);
  stBuffers_.store((uint32_t)padsHost_->stretchCount(), std::memory_order_relaxed);
  ctlSessionBytes_.store(sess_ ? (uint64_t)sess_->bytes() : 0, std::memory_order_relaxed);
  if (chains_) { const ChainsHostStats cs = chains_->ctlStats(); chRefused_.store((uint32_t)cs.refused, std::memory_order_relaxed); chOver_.store((uint32_t)cs.overBudget, std::memory_order_relaxed); chBusy_.store((uint32_t)cs.busyRefused, std::memory_order_relaxed); }   // (the host's own control-thread fields: ChainsHost::stats() is never called here)
}

int LiveHost::collect() {
  int n = 0;
  n += (int)songSlot_.collect(); n += (int)busSlot_.collect(); n += (int)pdcSlot_.collect(); n += (int)masterSlot_.collect();
  n += (int)padsHost_->collect();
  reapFonts();   // n1/live-soundfont: a removed font whose last retired preset was just freed
  if (LivePool* lp = liveBack_.exchange(nullptr, std::memory_order_acq_rel)) { delete lp; n++; }   // live engines: the pool the audio side replaced (its nodes are freed HERE, never on the audio thread)
  { DryLiveMsg* m; while (dry_->live().takeBack(m)) { delete m; dryMsgs_--; } LivePool* p; while (dry_->live().takePool(p)) { delete p; dryPools_--; n++; } }   // N3
  { PlayerClip* c; while (dry_->player().takeBack(c)) { for (size_t i = 0; i < plClips_.size(); i++) if (plClips_[i].get() == c) { plClips_.erase(plClips_.begin() + (long)i); n++; break; } } }   // N4: freed here
  dryRenew();
  { LiveParamMsg* m; while (liveParamsBack_.pop(m)) { wavesInflight_ -= std::min(wavesInflight_, m->wbytes); delete m; n++; } }   // n1/live-params: applied parameter updates, freed here (n1/waves-live-edits: and the old runner sets of structural edits)
  PlayPlan* p; while (playBack_.pop(p)) { delete p; n++; playOut_--; }
  { TrackMove* m; while (moveBack_.pop(m)) dropMove(m); }
  { FxPlan* fp; while (fxBack_.pop(fp)) { delete fp; n++; fxOut_--; } }   // a committed plan: the effects it retired go with it, freed HERE (never on the audio thread)
  { ChainsPlan* cp; while (chBack_.pop(cp)) { if (chains_) chains_->settle(cp); delete cp; n++; } }   // C2 R7: settled only AFTER the pop (release on push, acquire on pop: the happens-before for committed_ and the retired nodes), then deleted: the swapped-out patches and removed nodes are freed here
  wavesLives_.collect();   // web audit M4: every …waves live runner of this host, wherever it is (the pool in use, one offered or fading, an edit's set, the dry path's): a module that went NaN gets its fresh state made HERE, the state it replaced and any retired patch are freed HERE (WavesLive::collectRetired)
  if (chains_) chains_->serviceSpares();   // audit W-3: a …chains module that went NaN gets its fresh state made here (the audio side keeps it silent until then). C4: and the …chains pump modules' spares: the dead instances the audio side handed back are freed HERE and the next spare is made HERE (PumpMod::service; at most one make per pump module per collect, and only after a block of that module went bad)
  if (chains_) {   // C4 (live.h 6c): the Resample takes serviceSpares / the settles above collected, to the poll queue (at most 8: the oldest goes, counted). Copies made and moved on the control thread only.
    ChainsTake tk; std::lock_guard<std::mutex> g(rsMu_);
    while (chains_->popTake(&tk)) { if (rsOut_.size() >= 8) { rsOut_.pop_front(); rsDropped_++; } rsOut_.push_back(std::move(tk)); n++; }
    rsHostDropped_ = (uint32_t)chains_->takesDropped();   // (the host's own count, copied under the lock: the poll may run on another thread)
  }
  if (fxBank_) fxBank_->reapGhosts();   // SWAP FADE: the slots that faded out after a swap are freed HERE (never on the audio thread)
  if (fxBank_) fxBank_->serviceSpares();   // PS (1 Dec): the pump spares: instances for resting pump slots are made HERE (control thread), the ones the audio side replaced are freed HERE. PS (2 Dec): AT MOST ONE prepare per collect() (FxBank::serviceSpares), so a task queued meanwhile waits for one prepare, not the burst of a stopping song; the rest follow in the next collects
  n += serviceLearn();   // ML-3d: what pump MASTER learned, read while stopped and silent
  clockService();        // CLOCK FOLLOW: the Start / Continue / Stop the audio side latched
  linkService();         // n1/link-engine: a Link peer's start
  stretchServe();        // STRETCH: the stretched pads notes asked for (rendered here, never on the audio thread)
  refreshCtl();
  return n;
}

// =========================================================================================================================================================================================================
// CONTROL: song
// =========================================================================================================================================================================================================
int LiveHost::songPublish(const uint8_t* song, size_t n, const uint8_t* vars, size_t varsN, int64_t rev, char* err, size_t errCap) {
  if (err && errCap) err[0] = 0;
  auto say = [&](const char* m, size_t off) { if (err && errCap) std::snprintf(err, errCap, "%s (byte %zu)", m ? m : "bad song", off); };
  if (!song || n == 0 || (varsN > 0 && !vars)) return THUNDER_LIVE_E_ARG;
  if (n > maxSongBytes_ || varsN > (size_t)THUNDER_LIVE_MAX_VARS_BYTES) return THUNDER_LIVE_E_LIMIT;   // judged BEFORE any parse allocates
  collect();
  std::shared_ptr<const Song> sp; SeqVars sv; std::shared_ptr<const std::string> songTextNew, varsTextNew;
  try {
    Song* s = new (std::nothrow) Song();
    if (!s) return THUNDER_LIVE_E_MEMORY;
    std::unique_ptr<Song> own(s);
    JsonError je;
    if (!s->load(reinterpret_cast<const char*>(song), n, &je, /*pageS*/ true)) { say(je.msg, je.offset); return THUNDER_LIVE_E_SONG; }
    if (varsN > 0) {
      JsonDoc vd; JsonError ve;
      if (!vd.parse(reinterpret_cast<const char*>(vars), varsN, &ve) || !vd.root().isObj()) { say(ve.msg ? ve.msg : "vars is not an object", ve.offset); return THUNDER_LIVE_E_SONG; }
      sv.load(vd.root());
    }
    sp = std::shared_ptr<const Song>(own.release());
    // n1/native-render: the texts, kept for a render of this song (renderSnap). Made here, before anything is committed: a failed allocation changes nothing.
    songTextNew = std::make_shared<const std::string>(reinterpret_cast<const char*>(song), n);
    varsTextNew = std::make_shared<const std::string>(varsN > 0 ? std::string(reinterpret_cast<const char*>(vars), varsN) : std::string());
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  // P4: the scheduler's own copy of the song (its MIDI instruments: port, channel, CCs, echo, LFO), parsed there and adopted at the top of the next quantum's midi_begin. ORDER (verify-p4 finding 1): the post is the LAST thing that
  // can fail. Every host-side failure point (allocations, the command ring's room, the snapshot slot's room) is passed BEFORE it; what follows it (the pushes whose room was just checked, and this thread is their only producer)
  // cannot fail. A refusal by the scheduler (E_BUSY: six songs in flight or its ring full; E_MEMORY; E_SONG) undoes what the host made and returns with NOTHING changed on either side; a refusal by the host
  // never reaches the scheduler. So after a returned error the scheduler and the host hold the same song.
  auto postMidi = [&]() -> int {
    if (!midi_) return THUNDER_LIVE_OK;
    const int mr = thunder_midi_set_song(midi_, song, n);
    if (mr == THUNDER_MIDI_OK) return THUNDER_LIVE_OK;
    if (mr == THUNDER_MIDI_E_BUSY) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
    if (mr == THUNDER_MIDI_E_MEMORY) return THUNDER_LIVE_E_MEMORY;
    if (mr == THUNDER_MIDI_E_SONG) { say("the MIDI scheduler refused the song", 0); return THUNDER_LIVE_E_SONG; }
    return THUNDER_LIVE_E_INTERNAL;
  };

  // control's view of PLAYING follows the audio side (F6): a play not yet started / not yet collected (playOut_ > 0), or the published state PLAYING; HELD, ENDED and the timer's IDLE take the IDLE path (the song is kept for the next play)
  if (controlPlaying_ && sess_ && (playOut_ > 0 || state_.load(std::memory_order_acquire) == THUNDER_LIVE_STATE_PLAYING)) {
    // PLAYING: a SUCCESSOR snapshot of the play's session (SeqSession::publish, written out here only to set `rev` / `ord` between make() and the slot's publish). Rolled back when the ring is full.
    std::unique_ptr<SongSnap> snap;
    try { snap = sess_->make(sp, sv); } catch (...) { sess_->rollback(); return THUNDER_LIVE_E_MEMORY; }
    if (!snap) return THUNDER_LIVE_E_MEMORY;
    snap->rev = rev; snap->ord = songOrd_ + 1;
    LiveBusMsg* bm = new (std::nothrow) LiveBusMsg();
    if (!bm) { sess_->rollback(); return THUNDER_LIVE_E_MEMORY; }
    try { bm->plan = bus_plan(sp->chainPatch, sp->chainOn); } catch (...) { delete bm; sess_->rollback(); return THUNDER_LIVE_E_MEMORY; }
    if (songSlot_.room() == 0) { sess_->rollback(); delete bm; cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }   // the 17th waiting publish: nothing changed
    // C2 R3 / R6: THE CHAINS. The order of failure points: everything that allocates (above), then the chains plan (a plan in flight is E_BUSY: nothing changed), then the rings' room (the ChainsCommit's slot in cmds_; the edit ring's room was
    // checked with the decision), then postMidi(), then the pushes that cannot fail. Any failure after the plan was made ABANDONS it (settle uncommitted: the control view stays; delete frees what it made).
    ChainsWork cw;
    if (chains_) {
      const int cr = chainsDecide(sp, cw);
      if (cr != THUNDER_LIVE_OK) { sess_->rollback(); delete bm; refreshCtl(); return cr; }
      if (cw.plan && cmds_.space() == 0) { chainsAbandon(cw); sess_->rollback(); delete bm; cmdBusy_.fetch_add(1, std::memory_order_relaxed); refreshCtl(); return THUNDER_LIVE_E_BUSY; }
    }
    // TRACKS MOVED (web 884): the effect hosts go with their tracks. Only a host whose chain is not the one its track had is planned again (a renumbered sidechain key, an edit in the same change), so quick repeats cost few plans. Room for
    // them is checked here, before the last failure point.
    bool moved = false; if (songCur_) for (int t = 0; t < kSongNT; t++) if (sp->tidAt(t) != songCur_->tidAt(t)) moved = true;
    std::unique_ptr<TrackMove> mv;
    bool replan[kSongNT + 1] = {false};
    if (moved && (flags_ & THUNDER_LIVE_F_EFFECTS) && fxBank_) {
      mv.reset(new (std::nothrow) TrackMove());
      int need = 0; bool mem = !mv;
      if (mv) {
        for (int t = 0; t <= kSongNT; t++) { mv->from[t] = t; if (t < kSongNT) for (int u = 0; u < kSongNT; u++) if (songCur_->tidAt(u) == sp->tidAt(t)) { mv->from[t] = u; break; } }
        try {
          for (int t = 0; t <= kSongNT; t++) {
            const int u = mv->from[t];
            if (stagedFx_[u]) continue;   // (the staged plan goes with its host: the caller's commit sends it)
            replan[t] = fxDirty_[u] || sp->bpm != songCur_->bpm || json_write(t < kSongNT ? sp->tfx.at((size_t)t) : sp->mfx) != json_write(t < kSongNT ? songCur_->tfx.at((size_t)u) : songCur_->mfx);
            if (replan[t]) need++;
          }
        } catch (...) { mem = true; }
      }
      if (mem || fxOut_ + need > 64) { chainsAbandon(cw); sess_->rollback(); delete bm; refreshCtl(); if (mem) return THUNDER_LIVE_E_MEMORY; cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
    }
    { const int mr = postMidi(); if (mr != THUNDER_LIVE_OK) { chainsAbandon(cw); sess_->rollback(); delete bm; refreshCtl(); return mr; } }   // the last thing that can fail
    if (mv) {
      mv->ord = songOrd_ + 1;
      moveCtlTables(mv->from);
      mv->prev = moveBox_.exchange(nullptr, std::memory_order_acq_rel);
      // an older move the audio side has not taken, holding no plans and no play between the two: the two become one (no chain grows while nothing renders)
      if (TrackMove* p = mv->prev) {
        bool plans = false; for (FxPlan* pl : p->fx) if (pl) plans = true;
        if (!plans && p->ord > lastPlayOrd_) { for (int t = 0; t <= kSongNT; t++) mv->from[t] = p->from[mv->from[t]]; mv->prev = p->prev; delete p; }
      }
      for (int t = 0; t <= kSongNT; t++) {
        if (!replan[t]) continue;
        try { mv->fx[t] = fxBank_->ctlHost(t).planFromSong(t < kSongNT ? sp->tfx.at((size_t)t) : sp->mfx, sp->bpm, 0, nullptr); } catch (...) { mv->fx[t] = nullptr; }
        if (mv->fx[t]) { noteFxPlanned(t, mv->fx[t]); fxOut_++; }
      }
      TrackMove* none = moveBox_.exchange(mv.release(), std::memory_order_acq_rel); assert(!none); (void)none;
    }
    for (bool& d : fxDirty_) d = false;
    { const bool pub = songSlot_.publish(snap.get()); assert(pub); (void)pub; }   // (room checked above; this thread is the only producer)
    snap.release(); sess_->commit(); songOrd_++; songPublished_.store(songOrd_, std::memory_order_release);
    if (chains_) chainsFinish(cw, true);   // R7: the ChainsCommit goes right AFTER the snapshot (at = NOW: it never waits); then the param records; chainsSong_ / chainsBus_ / chainsFeed_ move forward (the call is OK from here)
    if (!busSlot_.publish(bm)) delete bm;   // (the plan only gives solo its chains-aware mask in this build: a full bus ring keeps the last plan)
    songCur_ = sp; varsCur_ = sv; songRev_ = rev; songText_ = std::move(songTextNew); varsText_ = std::move(varsTextNew);
    if (stretchPlan()) stretchPublish();   // STRETCH: the stretched pads of the new song (tempo, sync settings) before its notes come
    if (sess_->sessionFull() && !sessionFullSeen_) { sessionFullSeen_ = true; sessionFullFlag_.store(1, std::memory_order_relaxed); noteSessionFull_.store(true, std::memory_order_release); }
    refreshCtl();
    return THUNDER_LIVE_OK;
  }
  // IDLE: keep the Song for the next play; nothing is built for the audio side. The SONG record is posted at the next quantum (a SongAck command). The ack is queued FIRST: on E_BUSY nothing has changed (F5).
  LiveCmd c; c.type = LiveCmdType::SongAck; c.i64a = rev;
  if (cmds_.space() == 0) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  { const int mr = postMidi(); if (mr != THUNDER_LIVE_OK) return mr; }   // the last thing that can fail
  { const bool ok = cmds_.push(c); assert(ok); (void)ok; }
  songCur_ = sp; varsCur_ = sv; songRev_ = rev; songText_ = std::move(songTextNew); varsText_ = std::move(varsTextNew);
  if (stretchPlan()) stretchPublish();   // STRETCH: ready before PLAY
  return THUNDER_LIVE_OK;
}

// =========================================================================================================================================================================================================
// CONTROL: pads
// =========================================================================================================================================================================================================
// Error mapping of PadsHost's codes.
static int padErr(int rc) { return rc == PadsHost::kOk ? THUNDER_LIVE_OK : rc == PadsHost::kNoMem ? THUNDER_LIVE_E_MEMORY : rc == PadsHost::kFull ? THUNDER_LIVE_E_BUSY : THUNDER_LIVE_E_ARG; }

// The same samples, rate and channel count as the pad has now and no variations: PadsHost::setPad would change nothing (and allocate nothing), so the budget must not refuse it.
static bool samePad(const PadsHost& h, int pad, const float* l, const float* r, int frames, double rate) {
  const PadBuf* c = h.padBuf(pad);
  return c && !c->lay && c->frames == frames && c->rate == rate && c->stereo == (r != nullptr) && c->nVars == 0 && std::memcmp(c->L(), l, (size_t)frames * sizeof(float)) == 0 && (!r || std::memcmp(c->R(), r, (size_t)frames * sizeof(float)) == 0);
}

void LiveHost::dropStagedVars(int pad) {
  PadVars& pv = padVars_[(size_t)pad];
  for (const VarStage& v : pv.v) stagedVarBytes_ -= v.own.size() * sizeof(float);
  pv.v.clear(); pv.active = false;
}

int LiveHost::padSet(int pad, const float* l, const float* r, int64_t frames, double rate) {
  if (pad < 0 || pad >= kRenderPads || frames < 0) return THUNDER_LIVE_E_ARG;
  if (frames == 0) { dropStagedVars(pad); padsHost_->setPad(pad, nullptr, nullptr, 0, 1); padsDirty_ = true; refreshCtl(); return THUNDER_LIVE_OK; }   // removes the pad (its notes are silent)
  if (!l || !finite(rate) || rate < 1 || rate > 1e6) return THUNDER_LIVE_E_ARG;
  if (frames > THUNDER_LIVE_MAX_PAD_FRAMES) return THUNDER_LIVE_E_LIMIT;
  collect();
  const bool same = samePad(*padsHost_, pad, l, r, (int)frames, rate) && !padVars_[(size_t)pad].active;
  if (!same) {
    // THE BUDGET, judged before anything is allocated: what is held (current, in snapshots, retired and not yet freed, staged variations) plus what this call would add.
    const uint64_t add = (uint64_t)frames * (r ? 8u : 4u);
    if (budgetHeld() + add > budget_) return kBudgetErr;
  }
  int rc = padsHost_->setPad(pad, l, r, (int)frames, rate, nullptr, 0);
  if (rc == PadsHost::kOk && !same) { dropStagedVars(pad); padsDirty_ = true; }   // a pad whose audio changes loses its variations (staged ones too)
  refreshCtl();
  return padErr(rc);
}

int LiveHost::padTake(int pad, float* block, bool stereo, int64_t frames, double rate) {
  if (pad < 0 || pad >= kRenderPads || !block || frames < 1 || !finite(rate) || rate < 1 || rate > 1e6) return THUNDER_LIVE_E_ARG;
  if (frames > THUNDER_LIVE_MAX_PAD_FRAMES) return THUNDER_LIVE_E_LIMIT;
  collect();
  const uint64_t add = (uint64_t)frames * (stereo ? 8u : 4u);
  if (budgetHeld() + add > budget_) return kBudgetErr;   // before the pad is touched: the block stays the caller's
  const int rc = padsHost_->setPadTake(pad, block, stereo, (int)frames, rate);   // on any error the block is still the caller's
  if (rc == PadsHost::kOk) { dropStagedVars(pad); padsDirty_ = true; }
  refreshCtl();
  return padErr(rc);
}

int LiveHost::padLayers(int pad, const thunder_live_layers* d, void (*release)(void*), void* user, bool take) {
  if (pad < 0 || pad >= kRenderPads || !d || d->size < sizeof(thunder_live_layers) || (take && !release)) return THUNDER_LIVE_E_ARG;
  for (size_t i = sizeof(thunder_live_layers); i < d->size; i++) if (reinterpret_cast<const unsigned char*>(d)[i] != 0) return THUNDER_LIVE_E_ARG;
  if (d->reserved0 != 0 || d->frames < 0) return THUNDER_LIVE_E_ARG;
  if (!take && d->frames == 0) return padSet(pad, nullptr, nullptr, 0, 1);   // removes the pad, as pad_set
  if (d->n_layers < 1 || d->n_layers > THUNDER_LIVE_MAX_LAYERS || d->frames < 1) return THUNDER_LIVE_E_ARG;
  if (d->frames > THUNDER_LIVE_MAX_PAD_FRAMES) return THUNDER_LIVE_E_LIMIT;
  collect();
  const uint64_t add = (uint64_t)d->frames * 4u * (uint64_t)d->n_layers;
  if (add > THUNDER_RENDER_MAX_PAD_BYTES || budgetHeld() + add > budget_) return kBudgetErr;
  const int rc = padsHost_->setPadLayers(pad, d->n_layers, d->l, d->r, d->scale, (int)d->frames, d->rate, take ? release : nullptr, take ? user : nullptr);
  if (rc == PadsHost::kOk) { dropStagedVars(pad); padsDirty_ = true; }
  refreshCtl();
  return padErr(rc);
}
int LiveHost::padLayer(int pad, int layer, double gain, double lowCut, double highCut, double rampMs) {
  if (!finite(gain) || gain < 0 || gain > 4 || !finite(lowCut) || lowCut < 0 || lowCut > 1e6 || !finite(highCut) || highCut < 0 || highCut > 1e6 || !finite(rampMs) || rampMs < 0 || rampMs > 60000) return THUNDER_LIVE_E_ARG;
  LayerPad* L = padsHost_->layers(pad);
  if (!L || layer < 0 || layer >= L->n) return THUNDER_LIVE_E_ARG;
  LayerCtl& c = L->ctl[layer];
  c.gain.store((float)gain, std::memory_order_relaxed); c.lc.store((float)lowCut, std::memory_order_relaxed); c.hc.store((float)highCut, std::memory_order_relaxed); c.rampMs.store((float)rampMs, std::memory_order_relaxed);
  c.seq.fetch_add(1, std::memory_order_release);
  return THUNDER_LIVE_OK;
}

int LiveHost::padKit(int pad, int choke, int syn, double rel) {
  if (pad < 0 || pad >= kRenderPads || choke < 0 || choke > 255 || (syn != 0 && syn != 1) || !finite(rel) || rel < 0 || rel > 60) return THUNDER_LIVE_E_ARG;
  VoiceKit k; k.choke = choke; k.syn = syn != 0; k.rel = rel;
  const int rc = padsHost_->setKit(pad, k); padsDirty_ = true; return padErr(rc);
}
int LiveHost::padRoute(int pad, int route) {
  if (pad < 0 || pad >= kRenderPads || route < 0 || route > 2) return THUNDER_LIVE_E_ARG;
  const int rc = padsHost_->setRoute(pad, static_cast<PadRoute>(route)); padsDirty_ = true; return padErr(rc);
}

int LiveHost::varSet(int ii, int kind, int num, int pad, const float* l, int64_t frames, double rate) {
  if (ii < 0 || ii > 63 || (kind != 'g' && kind != 'm') || num < 0 || num > 255 || pad < 0 || pad >= kRenderPads || frames < 0) return THUNDER_LIVE_E_ARG;
  const PadBuf* pb = padsHost_->padBuf(pad);
  if (!pb) return THUNDER_LIVE_E_ARG;                                   // the pad has no audio staged
  if (pb->lay) return THUNDER_LIVE_E_UNSUPPORTED;                       // a layered pad has no variations
  PadVars& pv = padVars_[(size_t)pad];
  try {
    if (!pv.active) {                                                   // seed the stage with the variations the pad has now (borrowed: the PadBuf stays alive until publish replaces it)
      pv.v.clear();
      for (int i = 0; i < pb->nVars; i++) { VarStage s; s.ii = pb->vars[i].ii; s.kind = pb->vars[i].kind; s.num = pb->vars[i].num; s.frames = pb->vars[i].frames; s.sr = pb->vars[i].sr; s.data = pb->vars[i].data; pv.v.push_back(std::move(s)); }
      pv.active = true;
    }
    size_t at = pv.v.size();
    for (size_t i = 0; i < pv.v.size(); i++) if (pv.v[i].ii == ii && pv.v[i].kind == kind && pv.v[i].num == num) { at = i; break; }
    if (frames == 0) {                                                  // removes
      if (at < pv.v.size()) { stagedVarBytes_ -= pv.v[at].own.size() * sizeof(float); pv.v.erase(pv.v.begin() + (std::ptrdiff_t)at); padsDirty_ = true; }
      refreshCtl(); return THUNDER_LIVE_OK;
    }
    if (!l || !finite(rate) || rate < 1 || rate > 1e6) return THUNDER_LIVE_E_ARG;
    if (frames > THUNDER_LIVE_MAX_PAD_FRAMES) return THUNDER_LIVE_E_LIMIT;
    size_t total = (size_t)pb->frames * (pb->stereo ? 2 : 1) * sizeof(float);
    for (size_t i = 0; i < pv.v.size(); i++) if (i != at) total += (size_t)pv.v[i].frames * sizeof(float);
    total += (size_t)frames * sizeof(float);
    if (total > (size_t)THUNDER_RENDER_MAX_PAD_BYTES || (pv.v.size() + (at == pv.v.size() ? 1 : 0)) > (size_t)THUNDER_RENDER_MAX_VARIATIONS) return THUNDER_LIVE_E_LIMIT;
    const size_t replaced = at < pv.v.size() ? pv.v[at].own.size() * sizeof(float) : 0;
    if (budgetHeld() - replaced + (uint64_t)frames * 4u > budget_) return kBudgetErr;   // the staged copy counts at once
    for (int64_t i = 0; i < frames; i++) if (!finite(l[i])) return THUNDER_LIVE_E_ARG;
    VarStage s; s.ii = ii; s.kind = (char)kind; s.num = num; s.frames = (int)frames; s.sr = rate; s.own.assign(l, l + frames); s.data = s.own.data();
    stagedVarBytes_ = stagedVarBytes_ - replaced + (size_t)frames * sizeof(float);
    if (at < pv.v.size()) pv.v[at] = std::move(s); else pv.v.push_back(std::move(s));
    for (VarStage& x : pv.v) if (!x.own.empty()) x.data = x.own.data();   // (a push_back may have moved the vectors' owners: the data pointers of moved vectors stay valid, refreshed anyway)
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  padsDirty_ = true; refreshCtl();
  return THUNDER_LIVE_OK;
}

int LiveHost::padChop(int pad, double loopSecs) {
  if (pad < 0 || pad >= kRenderPads || !finite(loopSecs) || loopSecs < 0 || loopSecs > kSeqChopMaxSecs) return THUNDER_LIVE_E_ARG;
  if (!padsHost_->chop().setLoop(pad, loopSecs)) return THUNDER_LIVE_E_ARG;
  padsDirty_ = true; return THUNDER_LIVE_OK;
}
int LiveHost::padHits(int pad, int nSlices, const double* pts, int count) {
  if (pad < 0 || pad >= kRenderPads || nSlices < 2 || nSlices > kSeqChopMaxSlices || count < 0 || count > nSlices || (count > 0 && !pts)) return THUNDER_LIVE_E_ARG;
  for (int i = 0; i < count; i++) if (!finite(pts[i]) || pts[i] < 0 || pts[i] > kSeqChopMaxSecs) return THUNDER_LIVE_E_ARG;
  try { if (!padsHost_->chop().setHits(pad, nSlices, pts, count)) return THUNDER_LIVE_E_ARG; } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  padsDirty_ = true; return THUNDER_LIVE_OK;
}

// =========================================================================================================================================================================================================
// CONTROL: SOUNDFONT PADS (n1/live-soundfont; NEEDS THE AUDIO LEAD'S REVIEW). live_host.h has the design paragraph. NOTHING IN THIS BLOCK RUNS ON THE AUDIO THREAD: the parse, the decode, the tables and the
// budget are all here; the audio side only ever sees a finished PadBuf through the next pads snapshot (padsPublish -> PadsHost::publish -> beginQuantum adopts it), the same road the sampler pads take.
// The model is the offline renderer's C API (render_api.cpp, thunder_render_add_font / set_pad_sf / clear_pad_sf / remove_font): the same parse, the same decoder options (sf::DecodeOpts defaults: no resample,
// no page tail), the same parameter check (sf_pad_params), so a pad prepared here holds the very PCM the renderer would hold and the shared SfPool plays it to the same bits.
// =========================================================================================================================================================================================================
uint64_t LiveHost::budgetHeld() const { return (uint64_t)padsHost_->bytesHeld() + stagedVarBytes_ + liveBytesTotal_ + fontBytes_ + wavesInflight_; }   // (wavesInflight_: n1/waves-live-edits, old runner sets not freed yet)

void LiveHost::reapFonts() {
  // A removed font waits here while a retired preset (a PadBuf in PadsHost's retired list, which a voice may still read) holds an aliasing shared_ptr to it. Every copy of those shared_ptrs is made and
  // dropped on THIS thread (PadsHost::setSf, freeBuf in collect / the destructor), so use_count() is exact here. erase() does not allocate.
  // n1/native-render (Fable review, 11 Dec): a render snapshot (renderSnap) holds copies too, MADE on this thread but dropped on the render job's: off this thread the count only falls, so a 1 read here still
  // means nobody else holds it (a 2 read late only waits for the next collect). The font's bytes stay counted (fontBytes_) until then.
  for (size_t i = 0; i < fontZombies_.size();) {
    if (fontZombies_[i].use_count() == 1) { fontBytes_ -= std::min<size_t>(fontBytes_, fontZombies_[i]->held); fontZombies_.erase(fontZombies_.begin() + (std::ptrdiff_t)i); }
    else i++;
  }
}

int LiveHost::fontAdd(const uint8_t* bytes, size_t n) {
  if (!bytes || n == 0) return THUNDER_LIVE_E_ARG;
  collect();
  int id = -1; for (int i = 0; i < THUNDER_LIVE_MAX_FONTS; i++) if (!fonts_[i]) { id = i; break; }
  if (id < 0) return THUNDER_LIVE_E_LIMIT;                                        // THUNDER_LIVE_MAX_FONTS
  if ((uint64_t)n > budget_ || budgetHeld() + n > budget_) return kBudgetErr;   // the copy, judged before it is made
  try {
    std::shared_ptr<LiveFont> f = std::make_shared<LiveFont>();
    f->bytes.assign(bytes, bytes + n);
    const sf::ParseStatus st = sf::parse(f->bytes.data(), f->bytes.size(), f->font, false);   // `font` keeps a VIEW of f->bytes: one object holds both (live_host.h LiveFont)
    if (st == sf::kParseTooBig) return THUNDER_LIVE_E_LIMIT;
    if (st != sf::kParseOk) return THUNDER_LIVE_E_FONT;
    f->held = n + (size_t)f->font.bytesUsed();                                   // the copy + the parse tables (what thunder_render_add_font counts)
    if (budgetHeld() + f->held > budget_) return kBudgetErr;                    // (the tables are known only now: freed on return, nothing changed)
    fontBytes_ += f->held; fonts_[id] = std::move(f);
  } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; }
  refreshCtl();
  return id;
}

// N5. ANY THREAD: nothing of a host is read or written. The font's samples are decoded here, once, and the file's bytes are not kept: what plays (SfPool) reads the tables and the PCM only.
int LiveHost::fontMake(const uint8_t* bytes, size_t n, uint64_t room, std::shared_ptr<LiveFont>* out) {
  out->reset();
  if (!bytes || n == 0) return THUNDER_LIVE_E_ARG;
  try {
    std::shared_ptr<LiveFont> f = std::make_shared<LiveFont>();
    const sf::ParseStatus st = sf::parse(bytes, n, f->font, false);
    if (st == sf::kParseTooBig) return THUNDER_LIVE_E_LIMIT;
    if (st != sf::kParseOk || f->font.presets.empty()) return THUNDER_LIVE_E_FONT;
    const uint64_t tables = (uint64_t)f->font.bytesUsed();
    if (tables > room) return kBudgetErr;
    std::shared_ptr<sf::PresetPcm> pcm = std::make_shared<sf::PresetPcm>();
    sf::DecodeOpts o; o.presetBytes = room - tables; o.fontBytes = room;            // the caller's room is the limit (a computer's is more than the decoder's own 256 MiB)
    const sf::PrepareStatus ps = sf::prepare_preset(f->font, &f->font.presets[0], o, *pcm, nullptr);
    if (ps != sf::kPrepOk) return ps == sf::kPrepNoPreset ? THUNDER_LIVE_E_FONT : THUNDER_LIVE_E_LIMIT;
    f->held = (size_t)(tables + pcm->bytes + pcm->tableBytes);
    if (f->held > room) return kBudgetErr;
    f->font.smpl = nullptr; f->font.smplN = 0;                                      // the view of `bytes`: the caller frees them
    f->pcm = std::move(pcm); *out = std::move(f);
  } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; }
  return THUNDER_LIVE_OK;
}

int LiveHost::fontTake(std::shared_ptr<LiveFont>& f) {
  if (!f || !f->pcm || f->font.presets.empty()) return THUNDER_LIVE_E_ARG;
  collect();
  int id = -1; for (int i = 0; i < THUNDER_LIVE_MAX_FONTS; i++) if (!fonts_[i]) { id = i; break; }
  if (id < 0) return THUNDER_LIVE_E_LIMIT;
  if (budgetHeld() + f->held > budget_) return kBudgetErr;
  fontBytes_ += f->held; fonts_[id] = std::move(f);
  refreshCtl();
  return id;
}

int LiveHost::fontRemove(int fontId) {
  if (fontId < 0 || fontId >= THUNDER_LIVE_MAX_FONTS || !fonts_[fontId]) return THUNDER_LIVE_E_ARG;
  for (int p = 0; p < kRenderPads; p++) if (sfFont_[p] == fontId) return THUNDER_LIVE_E_ARG;   // a pad's current preset comes from it (clear the pad first)
  collect();   // frees what can be freed first, so a font whose retired presets are already gone is freed at once
  try { fontZombies_.reserve(fontZombies_.size() + 1); } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; }   // the push_back below cannot fail after this
  std::shared_ptr<LiveFont> f = std::move(fonts_[fontId]);
  if (f.use_count() > 1) fontZombies_.push_back(std::move(f));                  // a retired preset still holds it: freed by a later collect(), its bytes counted until then
  else { fontBytes_ -= std::min<size_t>(fontBytes_, f->held); f.reset(); }
  refreshCtl();
  return THUNDER_LIVE_OK;
}

// Gives the per-font decode counters back for pad `pad`'s current preset (render_api.cpp dropPadSf does the same). The PCM itself stays alive in its PadBuf until PadsHost frees it; its bytes stay in
// PadsHost::bytesHeld() until then. Allocates nothing.
void LiveHost::sfForget(int pad) {
  const int fi = sfFont_[pad];
  if (sfPcm_[pad] && fi >= 0 && fonts_[fi]) { LiveFont& f = *fonts_[fi]; f.used -= std::min<uint64_t>(f.used, sfPcm_[pad]->bytes); f.workUsed -= std::min<uint64_t>(f.workUsed, sfPcm_[pad]->work); }
  sfPcm_[pad].reset(); sfFont_[pad] = -1; sfKeysAll_[pad] = false; std::memset(sfKeys_[pad], 0, sizeof sfKeys_[pad]);
}

int LiveHost::padSf(int pad, int fontId, int bank, int prog, const thunder_render_sf_params* params, const uint8_t* keys, size_t nkeys) {
  if (pad < 0 || pad >= kRenderPads || fontId < 0 || fontId >= THUNDER_LIVE_MAX_FONTS || !fonts_[fontId]) return THUNDER_LIVE_E_ARG;
  if ((!keys && nkeys) || (keys && (nkeys == 0 || nkeys > THUNDER_RENDER_MAX_SF_KEYS))) return THUNDER_LIVE_E_ARG;
  sf::PadParams P;
  if (!sf_pad_params(params, bank, prog, &P)) return THUNDER_LIVE_E_ARG;       // (render/live_cfg.h: the renderer's own check)
  uint8_t flags[128]; std::memset(flags, 0, sizeof flags);
  if (keys) for (size_t i = 0; i < nkeys; i++) { if (keys[i] > 127) return THUNDER_LIVE_E_ARG; flags[keys[i]] = 1; }
  collect();
  LiveFont& f = *fonts_[fontId];
  if (f.pcm) { keys = nullptr; std::memset(flags, 0, sizeof flags); }          // N5: a font of one preset, decoded whole
  const sf::Preset* pr = f.pcm ? &f.font.presets[0] : sf::sf_preset(f.font, bank, prog);
  if (!pr) return THUNDER_LIVE_E_ARG;   // a font with no preset at all (sf_preset falls back to the font's first preset otherwise, as the JS's sfPreset)
  // THE SAME PRESET AGAIN (a kit.load re-sends every pad): same font, same preset, same key list. Only the parameters are staged (PadsHost::setSfParams: no new buffer, no decode); new notes read them from
  // the next snapshot, sounding voices keep what they started with (SfPool reads P at note()).
  const PadBuf* cur = padsHost_->padBuf(pad, 1);
  if (cur && sfFont_[pad] == fontId && cur->pr == pr && sfKeysAll_[pad] == (keys == nullptr) && std::memcmp(sfKeys_[pad], flags, sizeof flags) == 0) {
    const int rc = padsHost_->setSfParams(pad, P); padsDirty_ = true; return padErr(rc);
  }
  if (f.pcm) {   // N5: the samples are the font's (counted there, once): nothing to decode, nothing more to count. The PadBuf's shared_ptr to the font keeps them, as it keeps an added font's bytes
    std::shared_ptr<const sf::Font> fp(fonts_[fontId], &f.font);
    const int rc = padsHost_->setSf(pad, std::move(fp), pr, f.pcm, P, 0);
    if (rc != PadsHost::kOk) return padErr(rc);
    sfForget(pad); sfFont_[pad] = fontId; sfKeysAll_[pad] = true;               // (sfPcm_ stays null: the font's decode counters are not used)
    padsDirty_ = true; refreshCtl();
    return THUNDER_LIVE_OK;
  }
  try {
    // Built first, beside the pad's old preset (still counted): a refusal or a failure changes nothing. The room is what the budget leaves now.
    std::shared_ptr<sf::PresetPcm> pcm = std::make_shared<sf::PresetPcm>();
    sf::DecodeOpts o; const uint64_t held = budgetHeld(); const uint64_t room = budget_ > held ? budget_ - held : 0;
    o.presetBytes = std::min<uint64_t>(o.presetBytes, room);
    uint64_t used = f.used, wused = f.workUsed; o.fontUsed = &used; o.fontWorkUsed = &wused;   // the font's decode counters (a pad that already holds a preset of this font still has its share counted)
    const sf::PrepareStatus st = sf::prepare_preset(f.font, pr, o, *pcm, keys ? flags : nullptr);
    if (st == sf::kPrepNoPreset) return THUNDER_LIVE_E_ARG;
    if (st != sf::kPrepOk) return THUNDER_LIVE_E_LIMIT;                       // over the room the budget leaves, or the decoder's own budgets (sf.h DecodeOpts)
    const size_t newBytes = (size_t)pcm->bytes + (size_t)pcm->tableBytes;      // the PCM and the per-sample-header table (verify-242 F2): what the pad costs besides the font
    if (budgetHeld() + newBytes > budget_) return kBudgetErr;                  // (cannot happen: presetBytes was bounded by the room; kept as the renderer keeps it)
    std::shared_ptr<const sf::Font> fp(fonts_[fontId], &fonts_[fontId]->font);   // aliasing: keeps the LiveFont (bytes + tables) alive as long as any PadBuf names it
    std::shared_ptr<const sf::PresetPcm> keep = pcm;
    const int rc = padsHost_->setSf(pad, std::move(fp), pr, pcm, P, newBytes);   // the old preset's PadBuf is released (retired, not freed: pads_snap.h THE FREE RULE)
    if (rc != PadsHost::kOk) return padErr(rc);                                 // kNoMem: nothing changed
    // committed: nothing below allocates or fails
    sfForget(pad);
    f.used += keep->bytes; f.workUsed += keep->work;
    sfPcm_[pad] = std::move(keep); sfFont_[pad] = fontId; sfKeysAll_[pad] = keys == nullptr; std::memcpy(sfKeys_[pad], flags, sizeof flags);
  } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; }
  padsDirty_ = true; refreshCtl();
  return THUNDER_LIVE_OK;
}

int LiveHost::padSfClear(int pad) {
  if (pad < 0 || pad >= kRenderPads) return THUNDER_LIVE_E_ARG;
  if (!padsHost_->padBuf(pad, 1)) return THUNDER_LIVE_OK;   // (nothing to clear: nothing staged, no publish needed)
  padsHost_->clearSf(pad);                                  // retires the PadBuf (freed by collect once no voice reads it)
  sfForget(pad);
  padsDirty_ = true; refreshCtl();
  return THUNDER_LIVE_OK;
}

// LIVE ENGINES (n1/live-engines-host; NEEDS THE AUDIO LEAD'S REVIEW: live_host.h padLive). Control thread.
int LiveHost::padLive(int pad, int kind, const uint8_t* json, size_t n, const thunder_render_live_params* params) {
  static_assert(kRenderPads <= kLivePads, "a render pad must fit the live pool");
  if (pad < 0 || pad >= kRenderPads || !json || n == 0) return THUNDER_LIVE_E_ARG;
  if (n > (size_t)THUNDER_LIVE_MAX_VARS_BYTES) return THUNDER_LIVE_E_LIMIT;
  collect();
  try {
    LivePadConfig cfg;
    const LiveCfgErr ce = live_pad_config(kind, json, n, params, &cfg);
    if (ce == LiveCfgErr::Memory) return THUNDER_LIVE_E_MEMORY;
    if (ce != LiveCfgErr::Ok) return THUNDER_LIVE_E_ARG;
    const LiveWant* w = liveWant_[pad].get();
    if (w && !w->edited && w->kind == kind && w->mask == cfg.trackMask && w->json.size() == n && std::memcmp(w->json.data(), json, n) == 0) return THUNDER_LIVE_OK;   // unchanged: no rebuild (a kit.load re-sends every pad)
    // n1/live-params: same kind and mask (vox: same lyrics) = a parameter update of the running nodes, heard at once (no rebuild).
    // Not while a node of the pool in use has FAILED (its core hit a bad value and latched): the setter does not clear that, a rebuild makes fresh nodes (review, 5 Dec).
    // Step C (pump synths): same instrument and the same File sources (FREEZE, ZIP, PRISM A / B, BREAK), else the rebuild path. PRISM / ZIP / BREAK: the sources the new values play are finished HERE, before the message is published (the audio side's
    // commit then finds them made; never pump's lazy warm on the audio thread); the bound reached: E_MEMORY, nothing changed.
    const bool psynSame = kind != THUNDER_RENDER_LIVE_PSYN || (w && w->cfg.psyn.type == cfg.psyn.type && w->cfg.psynFile == cfg.psynFile && w->cfg.psynFileSr == cfg.psynFileSr && w->cfg.psynFileB == cfg.psynFileB && w->cfg.psynFileBSr == cfg.psynFileBSr);
    const bool wavesSame = kind != THUNDER_RENDER_LIVE_WAVES || (w && w->cfg.wavesDoc == cfg.wavesDoc);   // n1/waves-live: another patch is a rebuild (the runners load it on this thread); Bus / Level / Drive / Tune / Velocity are parameters
    if (w && w->kind == kind && w->mask == cfg.trackMask && psynSame && wavesSame && (kind != THUNDER_RENDER_LIVE_VOX || w->cfg.vox.txt == cfg.vox.txt) && pub_[P_LIVEFAIL].load(std::memory_order_relaxed) == 0) {
      if (kind == THUNDER_RENDER_LIVE_PSYN && !psyn_warm_for(cfg.psyn.type, sr_, cfg.psyn.v, psyn_param_count(cfg.psyn.type))) return THUNDER_LIVE_E_MEMORY;
      // Review (5 Dec). Everything that can fail happens BEFORE the message is published, so an error changes nothing:
      const bool pend = livePend_.load(std::memory_order_acquire) != nullptr;   // read before the push: read after it, the audio side could take the message into the old pool, adopt the offer built with the old values, and this would see no offer
      std::unique_ptr<LiveParamMsg> m(new LiveParamMsg()); m->pad = pad; m->cfg = cfg;
      std::vector<uint8_t> nj(json, json + n); LivePadConfig nc = cfg;
      if (liveParams_.space() == 0) return THUNDER_LIVE_E_BUSY;   // 64 updates queued and not yet taken by the audio side: the caller tries again (nothing changed). This thread is the only producer, so room now is room at the push below
      LiveWant* ww = liveWant_[pad].get(); ww->json.swap(nj); std::swap(ww->cfg, nc); const bool was = ww->edited; ww->edited = false;   // a later rebuild uses the new values (swaps: cannot fail; nj / nc now hold the old ones)
      if (pend) {   // an offered pool not adopted yet was built with the old values: offer one with the new ones first
        int r; try { r = rebuildLive(); } catch (...) { r = THUNDER_LIVE_E_MEMORY; }
        if (r != THUNDER_LIVE_OK) { ww->json.swap(nj); std::swap(ww->cfg, nc); ww->edited = was; return r; }   // nothing changed
      }
      m->seq = liveSeq_;   // the newest pool this message is newer than: the audio side skips a message older than the pool it holds (that pool was built with these values, or with later ones)
      liveParams_.push(m.release());
      return THUNDER_LIVE_OK;
    }
    std::unique_ptr<LiveWant> nw(new LiveWant());
    nw->kind = kind; nw->mask = cfg.trackMask; nw->json.assign(json, json + n); nw->cfg = cfg;
    std::unique_ptr<LiveWant> keep = std::move(liveWant_[pad]);
    liveWant_[pad] = std::move(nw);
    const int r = rebuildLive();
    if (r != THUNDER_LIVE_OK) liveWant_[pad] = std::move(keep);   // refused: the want (and the offered pool) as before
    return r;
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
}

// n1/waves-live-edits (parity row 88; NEEDS FABLE REVIEW). Control thread. The waves screen's edit ({ed}: the page's WavesLiveProc applies it IN PLACE, waves-worklet.js "LIVE EDITS") on every waves live pad:
//   param / params (no SEND / RECEIVE label): resolved here against the pad's module list (LivePadConfig::wavesIds, the probe's order = every runner's), one message a pad through liveParams_; the audio side sets
//     the values on each runner in place (WavesEngine::setParamAt): no reset, a held note goes on, heard from the runner's next block. The wanted patch text is edited here too (live_waves_set_params), so a rebuild
//     and the Level / Bus updates (the hash) carry it.
//   text / add / remove / connect / disconnect / rename (and a `lab` edit): STRUCTURAL. `doc` (the page's WV.live: the patch after the edit) is probed and loaded HERE into a new runner set a pad (min(tracks, 4) runners), sent
//     through the same ring; the audio side swaps the sets by pointer at the top of a quantum and a bound lead crossfades from its old runner to the new one over kWavesSwapFadeS, its held lanes re-sounded on
//     the new one (a fresh patch: its voices start again, as the page's own node restarts what it adds). The old set comes back and is freed in collect(). The budget counts it until then (wavesInflight_).
//   batch (macros M1): only param / params entries: a parameter edit, as those values in one `params`; else ONE structural edit for the whole list (live_waves_edit_read, live_cfg.h).
// All or nothing: every message is made before any is sent. A pool built and offered but not adopted yet (a rebuild while playing) is built again from the edited patch, as padLive does.
// Resolved against the module list (a module not there, a name its type does not have: no edit, as setParam)
static void wavesOps(const LivePadConfig& c, const std::vector<WavesDocParam>& ps, std::vector<WavesParamOp>* out) {
  for (const WavesDocParam& q : ps) {
    int mi = -1; for (size_t i = 0; i < c.wavesIds.size(); i++) if (c.wavesIds[i] == q.id) mi = (int)i;   // (the last: addNode replaces an earlier module of the same id)
    if (mi < 0) continue;
    const waves::WInfo* wi = waves::winfo(c.wavesTypes[(size_t)mi]); if (!wi) continue;
    const int k = waves::wparam(*wi, q.name); if (k < 0) continue;
    WavesParamOp o; o.mod = mi; o.par = k; o.v = q.v; o.id = q.id; out->push_back(std::move(o));
  }
}
int LiveHost::wavesEditSong(const uint8_t* ed, size_t n, const uint8_t* doc, size_t dn) {
  if (!ed || n == 0 || (dn && !doc)) return THUNDER_LIVE_E_ARG;
  if (n > (size_t)THUNDER_LIVE_MAX_VARS_BYTES || dn > (size_t)THUNDER_LIVE_MAX_VARS_BYTES) return THUNDER_LIVE_E_LIMIT;
  collect();
  try {
    JsonDoc ej; JsonError je;
    if (!ej.parse((const char*)ed, n, &je)) return je.msg && !std::strcmp(je.msg, "out of memory") ? THUNDER_LIVE_E_MEMORY : THUNDER_LIVE_E_ARG;
    const Json E = ej.root(); if (!E.isObj()) return THUNDER_LIVE_E_ARG;
    std::vector<WavesDocParam> ps; bool structural = false;
    if (!live_waves_edit_read(E, (size_t)THUNDER_LIVE_WAVES_EDIT_OPS, &ps, &structural)) return THUNDER_LIVE_E_ARG;   // (not a patch edit: the page's wvLiveMod sends nothing for it)
    if (ps.size() > (size_t)THUNDER_LIVE_WAVES_EDIT_OPS) return THUNDER_LIVE_E_LIMIT;
    std::vector<int> pads; for (int i = 0; i < kRenderPads; i++) if (liveWant_[i] && liveWant_[i]->kind == THUNDER_RENDER_LIVE_WAVES) pads.push_back(i);
    if (pads.empty()) return THUNDER_LIVE_OK;   // no waves live pad: nothing to edit (the pads that take the patch later get it from the shell's pad_live)
    if (!structural && ps.empty()) return THUNDER_LIVE_OK;   // (a `params` with no usable entry)
    if (pads.size() > liveParams_.space()) return THUNDER_LIVE_E_BUSY;   // (this thread is the only producer: room now is room at the pushes below)
    const double srs = std::max(1.0, sr_ / 48000);
    auto tracksOf = [](uint64_t mask) { int t = 0; for (int k = 0; k < kVoiceTracks; k++) if (!mask || (mask >> k & 1)) t++; return t; };
    std::vector<std::unique_ptr<LiveParamMsg>> msgs; std::vector<LivePadConfig> cfgs;   // per pad (the order of `pads`)
    uint64_t oldSets = 0;
    if (!structural) {
      for (int p : pads) {
        LiveWant& w = *liveWant_[p]; LivePadConfig c = w.cfg;
        if (!live_waves_set_params(w.cfg.wavesDoc, ps, &c.wavesDoc)) return THUNDER_LIVE_E_ARG;
        c.wavesHash = live_waves_hash(c.wavesDoc);
        std::unique_ptr<LiveParamMsg> m(new LiveParamMsg()); m->pad = p; m->wk = 1; m->whash = c.wavesHash;
        wavesOps(c, ps, &m->wops);
        msgs.push_back(std::move(m)); cfgs.push_back(std::move(c));
      }
    } else {
      if (!doc || dn == 0) return THUNDER_LIVE_E_ARG;   // a structural edit needs the patch after it
      JsonDoc dj; if (!dj.parse((const char*)doc, dn, &je)) return je.msg && !std::strcmp(je.msg, "out of memory") ? THUNDER_LIVE_E_MEMORY : THUNDER_LIVE_E_ARG;
      if (!dj.root().isObj()) return THUNDER_LIVE_E_ARG;
      LivePadConfig probe; const LiveCfgErr pe = live_waves_patch(dj.root(), &probe);   // probed ONCE (every pad takes the same patch)
      if (pe == LiveCfgErr::Memory) return THUNDER_LIVE_E_MEMORY;
      if (pe != LiveCfgErr::Ok) return THUNDER_LIVE_E_ARG;   // refused by the engine: nothing changed, the pads play what they had
      // the budget: the pads' nodes with the new patch, and every old set until it comes back (wavesInflight_ and these)
      uint64_t est = 0;
      for (int i = 0; i < kRenderPads; i++) if (liveWant_[i]) {
        const LiveWant& w = *liveWant_[i]; const bool wv = w.kind == THUNDER_RENDER_LIVE_WAVES;
        est += live_pad_bytes_estimate(w.kind, w.mask, w.cfg.psyn.type, sr_, wv ? probe.wavesBytes : w.cfg.wavesBytes);
        if (wv) oldSets += (uint64_t)std::min(tracksOf(w.mask), kWavesInsts) * (uint64_t)((double)w.cfg.wavesBytes * srs);
      }
      if ((uint64_t)padsHost_->bytesHeld() + stagedVarBytes_ + fontBytes_ + wavesInflight_ + est + oldSets > budget_) return THUNDER_LIVE_E_LIMIT;
      for (int p : pads) {
        LiveWant& w = *liveWant_[p]; LivePadConfig c = w.cfg;
        c.wavesDoc = probe.wavesDoc; c.wavesHash = probe.wavesHash; c.wavesBytes = probe.wavesBytes; c.wavesIds = probe.wavesIds; c.wavesTypes = probe.wavesTypes;
        std::unique_ptr<LiveParamMsg> m(new LiveParamMsg()); m->pad = p; m->wk = 2; m->whash = c.wavesHash;
        m->wbytes = (uint64_t)std::min(tracksOf(w.mask), kWavesInsts) * (uint64_t)((double)w.cfg.wavesBytes * srs);
        const int k = std::min(tracksOf(w.mask), kWavesInsts);   // (LivePool::addPad's count)
        for (int i = 0; i < k; i++) {
          std::unique_ptr<waves::WavesLive> r(new waves::WavesLive(sr_, kWavesVoices));
          if (!r->valid() || !r->engine().loadPatch(dj.root())) return THUNDER_LIVE_E_MEMORY;   // (the probe loaded the same patch: a refusal here is out of memory)
          r->join(&wavesLives_);
          m->wset.push_back(std::move(r));
        }
        msgs.push_back(std::move(m)); cfgs.push_back(std::move(c));
      }
    }
    // everything that can fail is done; now the wants move (swaps: cannot fail) and the messages go
    const bool pend = livePend_.load(std::memory_order_acquire) != nullptr;   // (read before the pushes, as padLive)
    std::vector<LivePadConfig> olds(pads.size()); std::vector<char> oldE(pads.size());
    for (size_t i = 0; i < pads.size(); i++) { LiveWant& w = *liveWant_[pads[i]]; std::swap(w.cfg, cfgs[i]); olds[i] = std::move(cfgs[i]); oldE[i] = w.edited; w.edited = true; }   // (edited: the voice bytes hold the old patch, so the next pad_live is compared by its patch, never taken as unchanged, and renderSnap writes the new one in)
    const uint32_t seq = liveSeq_;   // the pool in use and any older; a pool rebuilt below is built from the edited patch and skips these
    if (pend) {
      int r; try { r = rebuildLive(); } catch (...) { r = THUNDER_LIVE_E_MEMORY; }
      if (r != THUNDER_LIVE_OK) { for (size_t i = 0; i < pads.size(); i++) { LiveWant& w = *liveWant_[pads[i]]; w.cfg = std::move(olds[i]); w.edited = oldE[i] != 0; } return r; }   // nothing changed
    } else {
      for (size_t i = 0; i < pads.size(); i++) {   // the pool's runner bytes (LivePool::addPad's count) now those of the edited patch
        const int p = pads[i]; const LiveWant& w = *liveWant_[p]; const uint64_t k = (uint64_t)std::min(tracksOf(w.mask), kWavesInsts);
        const size_t was = (size_t)(k * (uint64_t)((double)olds[i].wavesBytes * srs)), now = (size_t)(k * (uint64_t)((double)w.cfg.wavesBytes * srs));
        const size_t nb = liveBytes_[p] - std::min(liveBytes_[p], was) + now; liveBytesTotal_ = liveBytesTotal_ - std::min(liveBytesTotal_, liveBytes_[p]) + nb; liveBytes_[p] = nb; ctlLiveBytes_.store((uint64_t)liveBytesTotal_, std::memory_order_relaxed);
      }
    }
    for (auto& m : msgs) { m->seq = seq; if (m->wk == 2) wavesInflight_ += m->wbytes; liveParams_.push(m.release()); }
    return THUNDER_LIVE_OK;
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
}

// n1/live-pad-masks (parity "pad memory"; NEEDS FABLE REVIEW). Control thread. The track masks of the wanted live pads, ALL in ONE rebuild (padLive per pad would rebuild, and offer, once a pad: while a song plays
// an offer adopted between two of them would make the later ones wait for its tail). masks[p] as render.h's track_mask (0 all 33 tracks, THUNDER_RENDER_LIVE_NO_TRACKS none, else bits 0 .. 32); every entry is
// checked first (E_ARG: nothing changed); a pad with no want ignores its entry. Nothing changed: 0 and no offer. Otherwise the wants take the new masks and rebuildLive() judges the budget with them (E_LIMIT /
// E_MEMORY: every mask as before, nothing offered). The offer is adopted as padLive's (CAP_LIVE_SWAP: also while a song plays; new notes play the new pool, sounding ones ring out on the old one).
int LiveHost::padLiveMasks(const uint64_t* masks, int n) {
  if (n < 0 || n > kRenderPads || (n > 0 && !masks)) return THUNDER_LIVE_E_ARG;
  for (int p = 0; p < n; p++) if ((masks[p] >> 33) != 0 && masks[p] != THUNDER_RENDER_LIVE_NO_TRACKS) return THUNDER_LIVE_E_ARG;
  collect();
  uint64_t old[kRenderPads]; bool any = false;
  for (int p = 0; p < n; p++) if (liveWant_[p] && liveWant_[p]->mask != masks[p]) any = true;
  if (!any) return THUNDER_LIVE_OK;
  for (int p = 0; p < kRenderPads; p++) old[p] = liveWant_[p] ? liveWant_[p]->mask : 0;
  for (int p = 0; p < n; p++) if (liveWant_[p]) { liveWant_[p]->mask = masks[p]; liveWant_[p]->cfg.trackMask = masks[p]; }
  int r;
  try { r = rebuildLive(); } catch (...) { r = THUNDER_LIVE_E_MEMORY; }
  if (r != THUNDER_LIVE_OK) for (int p = 0; p < kRenderPads; p++) if (liveWant_[p]) { liveWant_[p]->mask = old[p]; liveWant_[p]->cfg.trackMask = old[p]; }   // refused: every want as before (the offered pool, if any, is the older one)
  return r;
}

int LiveHost::padLiveClear(int pad) {
  if (pad < 0 || pad >= kRenderPads) return THUNDER_LIVE_E_ARG;
  if (!liveWant_[pad]) return THUNDER_LIVE_OK;   // (no node can exist)
  collect();
  std::unique_ptr<LiveWant> keep = std::move(liveWant_[pad]);
  int r;
  try { r = rebuildLive(); } catch (...) { r = THUNDER_LIVE_E_MEMORY; }
  if (r != THUNDER_LIVE_OK) liveWant_[pad] = std::move(keep);
  return r;
}

static constexpr uint64_t kAllTracks33 = ((uint64_t)1 << kVoiceTracks) - 1;   // n1/live-pad-note-on: tracks 0 .. 32 (render.h track_mask)
static_assert(kVoiceTracks == 33, "render.h track_mask names tracks 0 .. 32");
int LiveHost::rebuildLive() {
  uint64_t est = 0;
  for (int i = 0; i < kRenderPads; i++) if (liveWant_[i]) est += live_pad_bytes_estimate(liveWant_[i]->kind, liveWant_[i]->mask, liveWant_[i]->cfg.psyn.type, sr_, liveWant_[i]->cfg.wavesBytes);
  if ((uint64_t)padsHost_->bytesHeld() + stagedVarBytes_ + fontBytes_ + wavesInflight_ + est > budget_) return THUNDER_LIVE_E_LIMIT;   // judged before a node is made (the pool being replaced is freed when it comes back)
  std::unique_ptr<LivePool> p(new (std::nothrow) LivePool(sr_, &wavesLives_));
  if (!p) return THUNDER_LIVE_E_MEMORY;
  size_t tot = 0, each[kRenderPads] = {};
  for (int i = 0; i < kRenderPads; i++) {
    if (!liveWant_[i]) continue;
    if (!p->addPad(i, liveWant_[i]->cfg)) return THUNDER_LIVE_E_MEMORY;   // (a kind the pool does not build cannot get here: live_pad_config refused it)
    each[i] = p->padBytes(i); tot += each[i];
  }
  std::memcpy(liveBytes_, each, sizeof each); liveBytesTotal_ = tot;
  // n1/live-pad-note-on: the tracks each pad of THIS pool has a node on (LivePadConfig::trackMask: 0 = all 33, NO_TRACKS alone = none), for liveReady once the audio side holds it
  uint64_t nm[kRenderPads];
  for (int i = 0; i < kRenderPads; i++) { const uint64_t m = liveWant_[i] ? liveWant_[i]->mask : 0; nm[i] = !liveWant_[i] ? 0 : m == 0 ? kAllTracks33 : (m & kAllTracks33); }
  const uint32_t prevSeq = liveSeq_;
  p->tag = ++liveSeq_;   // n1/live-params: parameter messages made before this pool are not for it
  LivePool* old = livePend_.exchange(p.release(), std::memory_order_acq_rel);
  if (old) delete old;                                                  // an older offer the audio side never took: freed here
  else if (prevSeq != 0 && liveHeldSeq_ != prevSeq) liveHeldTake(liveOffMask_, prevSeq);   // the slot was empty: the audio side took the previous offer (only it empties the slot)
  std::memcpy(liveOffMask_, nm, sizeof nm);
  refreshCtl();
  return THUNDER_LIVE_OK;
}

// n1/live-pad-note-on (live.h thunder_live_live_ready). Control thread. Nothing allocates.
void LiveHost::liveHeldTake(const uint64_t* m, uint32_t seq) {
  if (std::memcmp(liveHeldMask_, m, sizeof liveHeldMask_) != 0) { std::memcpy(liveHeldMask_, m, sizeof liveHeldMask_); liveReadyGen_++; }
  liveHeldSeq_ = seq;
}
int LiveHost::liveReady(uint64_t* masks, int n, uint32_t* gen) {
  if (n < 0 || n > kRenderPads || (!masks && n > 0)) return THUNDER_LIVE_E_ARG;
  if (liveSeq_ != 0 && liveHeldSeq_ != liveSeq_ && livePend_.load(std::memory_order_acquire) == nullptr) liveHeldTake(liveOffMask_, liveSeq_);   // the last offer was adopted
  if (masks) std::memcpy(masks, liveHeldMask_, sizeof(uint64_t) * (size_t)n);
  if (gen) *gen = liveReadyGen_;
  int c = 0; for (int i = 0; i < kRenderPads; i++) if (liveHeldMask_[i]) c++;
  return c;
}

// Audio thread, step 1 (before the commands, so a Play queued after the offer starts on the new pool). Allocation-free, lock-free: one relaxed load and one pointer test when nothing is offered and no tail exists.
// n1/live-swap (CAP_LIVE_SWAP): the offer is adopted at any state, also while a song plays. The pool it replaces either has nothing sounding (it goes back at once) or becomes the TAIL: it keeps
// rendering and its sounding notes ring out on their old parameters until released (Players::swapLive); every new note plays the new pool. While a tail still sounds, or the hand-back slot is full
// (the control side's collect() has not run), the offer waits (a newer offer replaces it on the control side). A silent tail is handed back here, never freed here.
void LiveHost::adoptLivePool() {
  if (players_->hasTail() && liveBack_.load(std::memory_order_acquire) == nullptr) {
    LivePool* r = nullptr;
    if (players_->retireTail(&r)) liveBack_.store(r, std::memory_order_release);   // (nullptr when the tail was the players' own pool: nothing to free)
  }
  if (livePend_.load(std::memory_order_relaxed) == nullptr || !players_->hasTail()) { tailWaitF_ = 0; tailRelDone_ = false; }   // F2 (Fable review 14 Dec): the wait clock runs only while an offer waits on a tail
  if (livePend_.load(std::memory_order_relaxed) == nullptr) return;
  // F2, Fable review 14 Dec. Owner-visible symptom: a note still HELD in the tail (a long release, or just held) kept every later rebuild waiting, so an edit seemed "not to take" while a note was held.
  // Once an offer has waited about one second (audio frames counted here, kLiveQuantum per quantum: no clock), the tail's held voices are released ONCE (their normal release; the tail is not cut), the tail
  // ends as usual and the code below adopts the offer. Nothing is freed here; with no offer waiting, or under a second, nothing changes.
  if (players_->hasTail() && !stalledPlay_) {
    tailWaitF_ += kLiveQuantum;
    if (!tailRelDone_ && (double)tailWaitF_ >= sr_) { tailRelDone_ = true; players_->releaseTailHeld((double)qFrame_ / sr_); }
  }
  if (stalledPlay_ || players_->hasTail()) return;
  if (liveBack_.load(std::memory_order_acquire) != nullptr) return;   // the control side has not taken the last one back yet: try again next quantum
  LivePool* p = livePend_.exchange(nullptr, std::memory_order_acq_rel);
  if (!p) return;
  LivePool* r = nullptr;
  players_->swapLive(p, &r);                                          // (cannot refuse: no tail, p not null)
  liveBack_.store(r, std::memory_order_release);
  liveAdopted_.fetch_add(1, std::memory_order_release);
  tailWaitF_ = 0; tailRelDone_ = false;
}

// n1/live-params. Audio thread, step 1, right after adoptLivePool (a pool adopted this quantum is the one that gets the update). Allocation-free, lock-free: the ring pops, LivePool::setParams (each node's core
// set(): array arithmetic, no allocation; vox: setFields), the hand-back push. A message whose hand-back finds the return ring full is held and handed back first next quantum (never freed here).
// n1/waves-live-edits: the waves screen's edits come through the same ring, in order with the parameter updates: wk 1 LivePool::wavesParams (in place), wk 2 LivePool::wavesSwap (the new runner set by pointer; the
// message then holds the old set, kept in wavesFadeHeld_ while a lead crossfades out of it, and nothing after it is applied until it is handed back: kWavesSwapFadeS, a quantum or three).
void LiveHost::applyLiveParams() {
  if (liveParamHeld_) { if (!liveParamsBack_.push(liveParamHeld_)) return; liveParamHeld_ = nullptr; }
  if (wavesFadeHeld_) {
    if (players_->wavesFading(wavesFadeHeld_->pad)) return;   // (F4, 14 Dec: also while the pool that was swapped is the tail: a pool adopted during the fade must not release the old runners under it)
    LiveParamMsg* h = wavesFadeHeld_; wavesFadeHeld_ = nullptr;
    if (!liveParamsBack_.push(h)) { liveParamHeld_ = h; return; }
  }
  LiveParamMsg* m;
  for (int k = 0; k < kLiveParamsPerQuantum && liveParams_.pop(m); k++) {   // review (5 Dec): bounded per quantum (a Bass set() redoes 64 partials on each of the pad's nodes, up to 33 tracks); the rest wait one quantum, in order
    bool hold = false;
    { LivePool& lp = players_->live();
      if (m->seq >= lp.tag) {   // a message older than the pool in use is superseded (review, 5 Dec): the pool was built from the wanted values after it
        if (m->wk == 0) { lp.setParams(m->pad, m->cfg); liveParamsApplied_.fetch_add(1, std::memory_order_release); }
        else if (m->wk == 1) { if (lp.wavesParams(m->pad, m->wops.data(), m->wops.size(), m->whash)) wavesEditsApplied_.fetch_add(1, std::memory_order_release); }
        else if (m->wk == 2) {
          if (lp.wavesSwap(m->pad, m->wset.data(), m->wset.size(), m->whash, (int)std::ceil(kWavesSwapFadeS * sr_))) { wavesEditsApplied_.fetch_add(1, std::memory_order_release); hold = lp.wavesFading(m->pad); }
        }
      } }
    if (hold) { wavesFadeHeld_ = m; return; }   // (its old runners are read by the leads until their crossfade ends)
    if (!liveParamsBack_.push(m)) { liveParamHeld_ = m; return; }
  }
}

// n1/native-render (render/render_snap.h, live.h OFFLINE RENDER FROM THE LIVE HOST). CONTROL. Copies what an offline render of the current song needs; reads only control-side state (the builder's PadBufs,
// the staged meta, the wants), never the audio side's. The PadBufs read here are the builder's current ones: they are immutable and cannot be freed while this call runs (only this thread frees them).
int LiveHost::renderSnap(std::shared_ptr<LiveRenderSnap>* out) {
  if (!out) return THUNDER_LIVE_E_ARG;
  out->reset();
  if (!songText_ || !songCur_) return THUNDER_LIVE_E_STATE;   // no song published yet
  collect();
  for (int p = 0; p < kRenderPads; p++) if (padsHost_->layers(p)) return THUNDER_LIVE_E_UNSUPPORTED;   // the offline renderer has no layered pads: refused, never rendered without them
  try {
    std::shared_ptr<LiveRenderSnap> s = std::make_shared<LiveRenderSnap>();
    s->song = songText_; s->vars = varsText_; s->sr = sr_; s->flags = flags_;
    s->meta = padsHost_->staged();
    s->meta.var.clear(); s->meta.nSt = 0;
    for (int p = 0; p < kRenderPads; p++) { s->meta.buf[p] = VoiceBuf(); s->meta.sf[p] = sf::SfPad(); s->meta.sf[p].P = padsHost_->staged().sf[p].P; }
    s->pads.resize((size_t)kRenderPads);
    size_t bytes = songText_->size() + (varsText_ ? varsText_->size() : 0);
    for (int p = 0; p < kRenderPads; p++) {
      const PadBuf* b = padsHost_->padBuf(p, 0);
      if (b && b->mem && b->frames > 0) {
        LiveRenderSnap::Pad& d = s->pads[(size_t)p];
        const size_t n = (size_t)b->frames * (b->stereo ? 2u : 1u);
        d.mem.assign(b->mem, b->mem + n); d.frames = b->frames; d.rate = b->rate; d.stereo = b->stereo;
        bytes += n * sizeof(float);
        size_t vn = 0; for (int k = 0; k < b->nVars; k++) if (b->vars[k].data && b->vars[k].frames > 0) vn += (size_t)b->vars[k].frames;
        d.varMem.reserve(vn);
        for (int k = 0; k < b->nVars; k++) {
          const PadBuf::Var& v = b->vars[k];
          if (!v.data || v.frames <= 0) continue;
          LiveRenderSnap::Var sv2; sv2.ii = v.ii; sv2.kind = v.kind; sv2.num = v.num; sv2.frames = v.frames; sv2.sr = v.sr; sv2.off = d.varMem.size();
          d.varMem.insert(d.varMem.end(), v.data, v.data + v.frames); d.vars.push_back(sv2);
        }
        bytes += vn * sizeof(float);
      }
      const PadBuf* f = padsHost_->padBuf(p, 1);
      if (f && f->font && f->pcm && f->pr) {
        s->sfFont[p] = f->font; s->sfPcm[p] = f->pcm;
        sf::SfPad& sp = s->meta.sf[p]; sp.font = f->font.get(); sp.pr = f->pr; sp.pcm = f->pcm.get(); sp.epoch = 0;
      }
      if (const LiveWant* w = liveWant_[p].get()) {
        LiveRenderSnap::Live lv; lv.pad = p; lv.kind = w->kind; lv.mask = w->mask;
        if (!w->edited) lv.json = w->json; else if (!live_voice_set_waves(w->json.data(), w->json.size(), w->cfg.wavesDoc, &lv.json)) return THUNDER_LIVE_E_MEMORY;   // (both texts were parsed before: a refusal is out of memory)
        bytes += lv.json.size(); s->live.push_back(std::move(lv));
      }
    }
    s->bytes = bytes;
    *out = std::move(s);
    return THUNDER_LIVE_OK;
  } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; }
}

int LiveHost::padsPublish() {
  collect();
  if (!padsDirty_) return THUNDER_LIVE_OK;   // nothing staged: nothing published
  // Variations (ruling 6): one setPad per pad that has a staged list, from the pad's current samples and the staged variations.
  for (int p = 0; p < kRenderPads; p++) {
    PadVars& pv = padVars_[(size_t)p];
    if (!pv.active) continue;
    const PadBuf* pb = padsHost_->padBuf(p);
    if (!pb) { dropStagedVars(p); continue; }
    try {
      std::vector<PadVarIn> in; in.reserve(pv.v.size());
      for (const VarStage& s : pv.v) { PadVarIn x; x.ii = s.ii; x.kind = s.kind; x.num = s.num; x.mono = s.data; x.frames = s.frames; x.sr = s.sr; in.push_back(x); }
      const int rc = padsHost_->setPad(p, pb->L(), pb->R(), pb->frames, pb->rate, in.empty() ? nullptr : in.data(), (int)in.size());   // copies before it releases the old buffer
      if (rc == PadsHost::kNoMem) return THUNDER_LIVE_E_MEMORY;       // the staging is kept: retry
      dropStagedVars(p);
      if (rc != PadsHost::kOk) return THUNDER_LIVE_E_ARG;
    } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  }
  stretchPlan();   // STRETCH: the new pads' stretched buffers go out with them (an entry whose pad changed is dropped by publish())
  const int rc = padsHost_->publish();
  if (rc == PadsHost::kOk) { padsDirty_ = false; stUnpublished_ = false; }
  refreshCtl();
  return padErr(rc);   // kFull -> E_BUSY (collect and retry), kNoMem -> E_MEMORY (nothing published, the staging is kept)
}

// =========================================================================================================================================================================================================
// CONTROL: the stretched pads (n1/live-stretch; render/stretch.h). Nothing here runs on the audio thread.
// =========================================================================================================================================================================================================
// One stretched pad into the table, within the budget: max_pad_bytes less everything already held (pads, variations, retired buffers, live nodes). Over it, the least recently used
// entry not wanted by this plan (used before `pin`) is dropped to make room for a LATER call (its bytes are only freed once no snapshot names it and no voice plays it), and this one is
// refused, counted. A key already in the table only gets marked used.
int LiveHost::stretchAdd(int pad, const StKey& k, uint64_t pin) {
  if (padsHost_->hasStretch(pad, k)) { padsHost_->addStretch(pad, k, 0, pin); return 0; }
  const uint64_t used = budgetHeld();   // (review: the fonts of n1/live-soundfont count too)
  const size_t room = used < budget_ ? (size_t)(budget_ - used) : 0;
  const int rc = padsHost_->addStretch(pad, k, room, pin);
  if (rc == PadsHost::kOk) { stRenders_.fetch_add(1, std::memory_order_relaxed); stUnpublished_ = true; return 1; }
  if (rc == PadsHost::kOver) padsHost_->dropOldestStretch(pin);
  stRefused_.fetch_add(1, std::memory_order_relaxed);
  return -1;
}

// The plan: every stretched instrument of the current song, at the tempos it can reach by itself (the last bpm() tempo first, then S.bpm and the literal TPO tempos in phrase order),
// at most 3/4 of the table (the rest is left to what notes ask for). Pads with no samples or no chop loop staged are skipped (applyChop skips their notes too: no loop).
bool LiveHost::stretchPlan() {
  if (!songCur_) return false;
  try {
    std::vector<double> bpms; if (stTempo_ > 0) bpms.push_back(stTempo_);
    { std::vector<double> t; Seq::songTempos(*songCur_, t); for (double b : t) if (std::find(bpms.begin(), bpms.end(), b) == bpms.end()) bpms.push_back(b); }
    std::vector<std::pair<int, StKey>> keys; Seq::stretchKeys(*songCur_, bpms.data(), (int)bpms.size(), keys);
    const uint64_t pin = padsHost_->stretchClock(); bool added = false; int n = 0;
    for (const auto& e : keys) {
      if (n >= kRenderStretch * 3 / 4) break;
      if (!padsHost_->padBuf(e.first) || padsHost_->layers(e.first) || !padsHost_->chop().has(e.first)) continue;
      n++; if (stretchAdd(e.first, e.second, pin) > 0) added = true;
    }
    return added;
  } catch (...) { stRefused_.fetch_add(1, std::memory_order_relaxed); return false; }   // (the vectors: out of memory; nothing rendered is lost, the table is as it was)
}

// collect(): the keys notes asked for (a ring of 64; the same key asked by many notes is rendered once), then a publish if anything is waiting.
void LiveHost::stretchServe() {
  StretchAsk a; const uint64_t pin = padsHost_->stretchClock(); int n = 0;
  while (stAsk_.pop(a)) {
    if (n >= 8) continue;   // at most 8 renders per collect (each is O(its length)); the rest of the ring is drained and those notes ask again
    if (a.pad < 0 || a.pad >= kRenderPads || !padsHost_->padBuf(a.pad) || padsHost_->layers(a.pad) || !padsHost_->chop().has(a.pad) || padsHost_->hasStretch(a.pad, a.key)) continue;
    n++; stretchAdd(a.pad, a.key, pin);
  }
  if (stUnpublished_) stretchPublish();
}

void LiveHost::stretchPublish() {
  if (padsDirty_) return;   // staged pad changes are the page's to publish: the buffers go out with them (padsPublish)
  if (padsHost_->publish() == PadsHost::kOk) stUnpublished_ = false;   // kFull / kNoMem: collect() tries again
}

// =========================================================================================================================================================================================================
// CONTROL: transport
// =========================================================================================================================================================================================================
int LiveHost::push(const LiveCmd& c) {
  if (c.type != LiveCmdType::Play && c.type != LiveCmdType::SongAck && c.at > kMaxHostFrame) return THUNDER_LIVE_E_ARG;   // live.h TIME: frames above 2^62
  switch (c.type) { case LiveCmdType::NoteOn: case LiveCmdType::NoteOff: case LiveCmdType::StopTrack: case LiveCmdType::Play: case LiveCmdType::Stop: idleTouch(); break; default: break; }   // FADE OUT WHEN IDLE: input, counted BEFORE the push: the audio side reads the count at the start of a quantum and again after it has popped the commands (idleInput), so whoever pops the command also sees the input
  if (!cmds_.push(c)) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }   // changed nothing, lost nothing: the caller owns the retry
  return THUNDER_LIVE_OK;
}

int LiveHost::play(const thunder_live_play_opts& o) {
  if (o.reserved0 != 0 || o.mode < THUNDER_LIVE_MODE_SONG || o.mode > THUNDER_LIVE_MODE_PHRASE || o.row < 0 || o.row > 255 || o.track < 0 || o.track >= THUNDER_LIVE_TRACKS || o.sect < -1 || o.phrase < -1
      || (o.has_loop && (o.loop_y0 < 0 || o.loop_y1 < o.loop_y0)) || o.spp < -1 || o.spp > 16383 || o.pdc_mode < 0 || o.pdc_mode > 2
      || o.count_in < 0 || o.count_in > 8 || o.reserved1 != 0) return THUNDER_LIVE_E_ARG;   // REC-NATIVE: count_in 0 .. 8 beats
  if (o.t0 > kMaxHostFrame) return THUNDER_LIVE_E_ARG;
  const bool fromClock = clkViaService_;   // CLOCK FOLLOW: a play made for a Start is not the page's "last play"
  // R2 (verify-283): test_once / test_sim are the goldens' options and belong to a test host: without F_DUMP_STEPS they are refused, so that a product can never loop-less play by a stray field
  if ((o.test_once != 0 || o.test_sim != 0) && !(flags_ & THUNDER_LIVE_F_DUMP_STEPS)) return THUNDER_LIVE_E_ARG;
  if (!songCur_) return THUNDER_LIVE_E_STATE;                       // no song published
  for (int t = 0; t <= kSongNT; t++) if (stagedFx_[t]) return THUNDER_LIVE_E_STATE;   // an effects plan staged by fx_plan and not committed (live.h: FxHost::plan reuses the objects of the previous plan, so plans commit in order)
  collect();
  const bool fx = (flags_ & THUNDER_LIVE_F_EFFECTS) != 0 && fxBank_;
  // (the play's 33 effects plans may have to be sent as plain commits if planning fails part way: room for them, and for their return, is checked BEFORE anything is made)
  if (cmds_.space() == 0 || (fx && (cmds_.space() < (uint32_t)kSongNT + 3 || fxOut_ + kSongNT + 1 > 64)) || playOut_ >= 8 || songSlot_.room() == 0) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }   // checked BEFORE anything is built: the session of a refused play is never made
  // P4: the MIDI Start's Song Position Pointer: the caller's, or (spp = -1) the one for `row` (midi_spp_for: it STEPS A SEQ, so it allocates: here, on the control side, before anything is made; 0 from the top, as the shells' sppFor)
  int spp = o.spp < 0 ? 0 : o.spp;
  if (midi_ && o.spp < 0 && o.row > 0) {
    int v = -1;
    try { v = midi_spp_for(*songCur_, varsCur_, o.row); } catch (...) { v = -1; }
    if (v < 0) return THUNDER_LIVE_E_MEMORY;
    spp = v;
  }
  std::vector<SeqEvent> chase;   // CHASE (the page's chaseFx): the commands of the rows above a middle start row of a song play, found by a silent run, control side, before anything is made; their time is set at the play
  SeqOpts so; so.hasSeed = o.has_seed != 0; so.seed = o.seed; so.randomSeed = o.random_seed ? o.random_seed : 0x2545F491u;   // (the seed first: the chase rolls a seeded play's chances as a play from the top with that seed does)
  std::shared_ptr<SeqFx0> fx0;   // (FXS / FXV, 22 Dec: what they left above the row goes to the session's Seqs in the opts; the first step sends the values: the page's o.fx0)
  if (o.mode == THUNDER_LIVE_MODE_SONG && o.row > 0) { try { fx0 = std::make_shared<SeqFx0>(); seq_chase_fx(*songCur_, varsCur_, o.row, 0.0, chase, &so, fx0.get()); } catch (...) { return THUNDER_LIVE_E_MEMORY; } }
  if (fx0 && fx0->carries()) so.fx0 = std::move(fx0);   // (S4: also when only the running state, fx0->st, came: tempo, ticks, LPB, grooves, instruments)
  so.row = o.row; so.hasLoop = o.has_loop != 0; so.loopY0 = o.loop_y0; so.loopY1 = o.loop_y1;
  so.once = o.test_once != 0; so.live = false; so.wake = true; so.sim = o.test_sim != 0;   // live.h: the page's play loops the song (test_once / test_sim: TEST ONLY, the goldens' options)
  so.hasOnly = o.has_only != 0; so.only = o.only; so.track = o.track; so.sect = o.sect; so.phrase = o.phrase;
  so.chop = nullptr;                                                // PadsHost::beginQuantum sets the table every quantum (pads_snap.h, precondition 3)
  const SeqMode mode = o.mode == THUNDER_LIVE_MODE_SECT ? SeqMode::Sect : o.mode == THUNDER_LIVE_MODE_PHRASE ? SeqMode::Phrase : SeqMode::Song;
  std::shared_ptr<SeqSession> sess; std::unique_ptr<SongSnap> snap; PlayPlan* plan = nullptr; LiveBusMsg* bm = nullptr;
  try {
    sess = SeqSession::create(mode, so);
    if (!sess) return THUNDER_LIVE_E_MEMORY;
    snap = sess->make(songCur_, varsCur_);                          // the first snapshot of a session is the starting Seq
    if (!snap) return THUNDER_LIVE_E_MEMORY;
    plan = new (std::nothrow) PlayPlan(); bm = new (std::nothrow) LiveBusMsg();
    if (!plan || !bm) { sess->rollback(); delete plan; delete bm; return THUNDER_LIVE_E_MEMORY; }
    bm->plan = bus_plan(songCur_->chainPatch, songCur_->chainOn);
  } catch (...) { if (sess) sess->rollback(); delete plan; delete bm; return THUNDER_LIVE_E_MEMORY; }
  plan->link = linkViaService_ ? 2 : linkOnCtl_ ? 1 : 0; plan->linkBeat = linkViaBeat_;   // n1/link-engine
  plan->chase = std::move(chase); plan->chased = o.mode == THUNDER_LIVE_MODE_SONG && o.row > 0; plan->song = songCur_; plan->t0 = o.t0; plan->countIn = o.count_in; plan->spp = spp; plan->pdcMode = o.pdc_mode == 0 ? PdcMode::Off : o.pdc_mode == 2 ? PdcMode::On : PdcMode::Auto; plan->sess = sess.get();
  snap->rev = songRev_; snap->ord = songOrd_ + 1;
  plan->ord = snap->ord;
  if (mchain_) {   // (can throw bad_alloc: plan / bm are raw, the session is made: give them back, as the try above does)
    try { plan->master = master_chain_from_song(songCur_->mst, songCur_->limiter); } catch (...) { sess->rollback(); delete plan; delete bm; return THUNDER_LIVE_E_MEMORY; }
    plan->hasMaster = true; plan->lowLat = lowLat_; }   // the song's own master chain (SongRenderer's caller: master_chain_from_song(song.mst, song.limiter))
  plan->cfgOrd = ++cfgOrd_;
  auto unwindFx = [&]() { for (int t = 0; t <= kSongNT; t++) if (plan->fx[t]) { LiveCmd fc; fc.type = LiveCmdType::FxCommit; fc.i0 = t; fc.p = plan->fx[t]; if (cmds_.push(fc)) { plan->fx[t] = nullptr; fxOut_++; } } };   // plans already made must reach their hosts (FxHost::plan's rule): sent as plain commits
  // C2 R3 / R6 / L2: THE CHAINS DECISION comes BEFORE the effects plans: a refusal here (E_BUSY: a plan in flight or no room in the edit ring; E_MEMORY) returns with nothing sent and nothing changed, while the effects plans, once made, MUST reach
  // their hosts (FxHost::plan's rule: unwindFx). A chains plan CAN be abandoned, so a failure of the effects planning below abandons it (chainsAbandon) beside unwindFx.
  ChainsWork cw;
  if (chains_) {
    const int cr = chainsDecide(songCur_, cw);
    if (cr != THUNDER_LIVE_OK) { sess->rollback(); delete plan; delete bm; refreshCtl(); return cr; }
  }
  // THE SONG'S EFFECTS, planned LAST (every plan made must be committed, in order: FxHost::plan's rule), master first and then the tracks 0..31 (FxBank::load's order: the MODFX modules draw their seeds from ONE counter).
  // A failure part way sends the plans already made as plain commits (they must reach their hosts), then the play is given up.
  if (fx) {
    bool bad = false;
    try {
      modfx::SeedCounter seeds;
      fxBank_->ctlHost(kSongNT).setLowLatency(lowLat_);   // LOW LATENCY: the master's pump MASTER slots, and RESONANCE's place in their path, are chosen by this plan (FxHost::setLowLatency)
      plan->fx[kSongNT] = fxBank_->ctlHost(kSongNT).planFromSong(songCur_->mfx, songCur_->bpm, 0, &seeds);
      ppNote(kSongNT, plan->fx[kSongNT]);   // PP
      for (int t = 0; t < kSongNT && !bad; t++) { plan->fx[t] = fxBank_->ctlHost(t).planFromSong(songCur_->tfx.at((size_t)t), songCur_->bpm, 0, &seeds); noteFxPlanned(t, plan->fx[t]); }
    } catch (...) { bad = true; }
    if (bad) { unwindFx(); chainsAbandon(cw); sess->rollback(); delete plan; delete bm; return THUNDER_LIVE_E_MEMORY; }
    try {   // PDC: from the plans just made (FxPlan::entry), not from the audio thread's chains
      PdcSlot all[kSongNT * kFxSlots]; int n = 0;
      for (int t = 0; t < kSongNT; t++) for (int i = 0; i < ctlPdcN_[t]; i++) all[n++] = ctlPdc_[t][i];
      plan->pdc = pdc_plan(chains_ && !cw.move ? chainsBus_ : bm->plan, all, n, sr_, plan->pdcMode);   // V-PDC: the bus plan the mixer WILL have: with a chains host it is the last commit's; a refused / over-budget plan (nothing moves) leaves it, so the PDC plan is made from that one
    } catch (...) { unwindFx(); chainsAbandon(cw); sess->rollback(); delete plan; delete bm; return THUNDER_LIVE_E_MEMORY; }   // (the plans are made: they go as commits, as above)
  }
  // C2 L2: the chains plan rides in the PlayPlan, attached only now (right before the Play command is pushed): the PlayPlan owns it from here (its destructor settles and deletes it on every path). The edit ring's room was checked with the decision; the Play command's slot at the top.
  if (chains_) { plan->chains = cw.plan; plan->chainsHost = chains_.get(); cw.plan = nullptr; }
  // ORDER (verify-283 F9): the Play command goes into the ring FIRST, the snapshot is published SECOND. A quantum that runs between the two finds a Play whose snapshot is not there yet and keeps it stalled
  // (tryStartPlay); the audio side adopts nothing else while a play is stalled (adopt()), so the running runner is never re-pointed at the unstarted Seq of a session whose Play has not been applied.
  // Room in both rings was checked above and only this thread fills them, so neither push can fail.
  LiveCmd c; c.type = LiveCmdType::Play; c.p = plan; c.i64a = o.t0; c.i0 = spp; c.i1 = o.pdc_mode;
  const bool pushed = cmds_.push(c); assert(pushed); (void)pushed;
  if (chains_) chainsFinish(cw, false);                              // C2: the param records, and chainsSong_ / chainsBus_ / chainsFeed_ forward: nothing below can fail
  std::unique_ptr<LiveBusMsg> bmOwn(bm);                            // owned until published: an exception between here and the publish (only the test seam can raise one) must not leak it (the PlayPlan is the ring's: ~LiveHost deletes un-popped commands)
  if (testSeam_) testSeam_(testSeamUser_);                         // TEST ONLY: a quantum can run here
  const bool published = songSlot_.publish(snap.get()); assert(published); (void)published;
  snap.release(); sess->commit(); songOrd_++; songPublished_.store(songOrd_, std::memory_order_release);
  lastPlayOrd_ = songOrd_; for (bool& d : fxDirty_) d = false;
  if (busSlot_.publish(bmOwn.get())) bmOwn.release();   // (a full bus ring: bmOwn deletes it)
  playOut_++;
  if (!fromClock && !linkViaService_) { clkLast_ = o; clkHasLast_ = true; }
  sess_ = sess; controlPlaying_ = true; sessionFullSeen_ = false; sessionFullFlag_.store(0, std::memory_order_relaxed);
  refreshCtl();
  return THUNDER_LIVE_OK;
}

int LiveHost::stop(int64_t at) { LiveCmd c; c.type = LiveCmdType::Stop; c.at = at; const int rc = push(c); if (rc == 0) controlPlaying_ = false; return rc; }   // a later songPublish no longer reaches the sequencer
int LiveHost::hold(int64_t at) { LiveCmd c; c.type = LiveCmdType::Hold; c.at = at; return push(c); }
int LiveHost::loop(bool has, int y0, int y1, int64_t at) {
  if (y0 < 0 || y1 < 0 || y0 > y1) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::Loop; c.at = at; c.i0 = has ? 1 : 0; c.i1 = y0; c.i2 = y1; return push(c);
}
int LiveHost::bpm(double v, int64_t at) {
  if (!finite(v) || !(v > 0)) return THUNDER_LIVE_E_ARG;
  // STRETCH: the page's tempo (TEMPO dragged, TAP, Link): the stretched pads at the new tempo are rendered and published BEFORE the command is queued, so the notes the Seq makes at that
  // tempo find them (the audio side adopts the pads at the top of a quantum, before it applies the commands). The page renders them at the note (rtBuf; OLDSCHOOL waits for a settled tempo).
  stTempo_ = v;
  if (stretchPlan()) stretchPublish();
  LiveCmd c; c.type = LiveCmdType::Bpm; c.at = at; c.x = v; return push(c);
}
int LiveHost::lead(double seconds, int64_t at) {
  if (!finite(seconds) || seconds < 0.05 || seconds > 2) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::Lead; c.at = at; c.x = seconds; return push(c);
}
int LiveHost::perf(int what, int index, double v, int64_t at) {
  if (what < THUNDER_LIVE_PERF_XF || what > THUNDER_LIVE_PERF_FILL || !finite(v)) return THUNDER_LIVE_E_ARG;
  if (what == THUNDER_LIVE_PERF_MACRO && (index < 0 || index >= kSeqMacros)) return THUNDER_LIVE_E_ARG;
  if (what == THUNDER_LIVE_PERF_FILL && v != 0 && v != 1) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::Perf; c.at = at; c.i0 = what; c.i1 = index; c.x = v; return push(c);
}
// LIVE TRANSPOSE (live.h thunder_live_lxp). Control side: bounds only; the value travels in the command ring like every other call. at = NOW (-1) always: the page's {op:'lxp'} has no
// time, its worklet takes it when the message arrives; here that is the top of the next quantum. A command at NOW is applied in the ring loop (applyCommands (b)) and never enters pend_.
int LiveHost::lxp(int semitones) {
  if (semitones < -128 || semitones > 127) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::Lxp; c.at = -1; c.i0 = semitones; return push(c);
}
int LiveHost::noteOn(int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at) {
  if (track < 0 || track >= THUNDER_LIVE_TRACKS || pad < 0 || pad >= kRenderPads || !finite(note) || note < 0 || note > 127 || !finite(vel) || vel < 0 || vel > 1
      || pan < -1 || pan > 255 || col < -1 || col > 7 || (flags & ~3) != 0) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::NoteOn; c.at = at; c.i0 = track; c.i1 = pad; c.x = note; c.y = vel;
  c.i2 = (flags & 3) | ((col + 1) << 8) | ((pan + 1) << 16);
  return push(c);
}
// n1/note-on-chop: the shape's checks (live.h thunder_live_note_on_x). A value the page could not have sent (not finite, out of its range, an unknown bit, NX_ST without NX_CHOP) refuses the whole note.
int LiveHost::checkNoteX(const thunder_live_note_x* x, LiveNoteX* out) {
  const uint32_t h = x->has;
  if (h & ~(uint32_t)(THUNDER_LIVE_NX_OFS | THUNDER_LIVE_NX_CHOP | THUNDER_LIVE_NX_ST | THUNDER_LIVE_NX_REL)) return THUNDER_LIVE_E_ARG;
  const auto in = [](double v, double lo, double hi) { return finite(v) && v >= lo && v <= hi; };
  LiveNoteX& nx = *out; nx.has = h;
  if (h & THUNDER_LIVE_NX_OFS) { if (!in(x->ofs, 0, 255)) return THUNDER_LIVE_E_ARG; nx.ofs = x->ofs; }
  if (h & THUNDER_LIVE_NX_CHOP) { if (!in(x->ofs_sec, 0, 1e6) || !in(x->dur_sec, 0, 1e6) || !(x->dur_sec > 0)) return THUNDER_LIVE_E_ARG; nx.ofsSec = x->ofs_sec; nx.durSec = x->dur_sec; }
  if (h & THUNDER_LIVE_NX_REL) { if (!in(x->rel, 0, 1e6) || !(x->rel > 0)) return THUNDER_LIVE_E_ARG; nx.rel = x->rel; }
  if (h & THUNDER_LIVE_NX_ST) {
    if (!(h & THUNDER_LIVE_NX_CHOP) || (x->st_mode != 2 && x->st_mode != 3) || !in(x->st_bpm, 0, 1e4) || !(x->st_bpm > 0) || !in(x->st_beats, 0, 1e6) || !(x->st_beats > 0)
        || x->st_grain < 0 || x->st_grain > 255 || (x->st_sx != 0 && x->st_sx != 1)) return THUNDER_LIVE_E_ARG;
    nx.stMode = (uint8_t)x->st_mode; nx.stBpm = x->st_bpm; nx.stBeats = x->st_beats; nx.stGrain = (uint8_t)x->st_grain; nx.stSx = (uint8_t)x->st_sx;
    if (x->st_sx == 1) {
      if (!in(x->st_gs, 0, 1e3) || x->st_rp < 0 || x->st_rp > 255 || x->st_x < 0 || x->st_x > 255 || x->st_pt < -128 || x->st_pt > 127) return THUNDER_LIVE_E_ARG;
      nx.stGs = x->st_gs; nx.stRp = (uint8_t)x->st_rp; nx.stX = (uint8_t)x->st_x; nx.stPt = (int8_t)x->st_pt;
    }
  }
  return THUNDER_LIVE_OK;
}
int LiveHost::noteOnX(int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at, const thunder_live_note_x* x) {
  if (!x || x->has == 0) return noteOn(track, pad, note, vel, pan, col, flags, at);
  LiveNoteX nx; if (const int rc = checkNoteX(x, &nx)) return rc;
  if (track < 0 || track >= THUNDER_LIVE_TRACKS || pad < 0 || pad >= kRenderPads || !finite(note) || note < 0 || note > 127 || !finite(vel) || vel < 0 || vel > 1
      || pan < -1 || pan > 255 || col < -1 || col > 7 || (flags & ~3) != 0) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::NoteOn; c.at = at; c.i0 = track; c.i1 = pad; c.x = note; c.y = vel;
  c.i2 = (flags & 3) | ((col + 1) << 8) | ((pan + 1) << 16);
  c.nx = nx;
  return push(c);
}
int LiveHost::noteOff(int track, int colMask, int64_t at) {
  if (track < 0 || track >= THUNDER_LIVE_TRACKS || colMask < 0 || colMask > 255) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::NoteOff; c.at = at; c.i0 = track; c.i2 = colMask; return push(c);
}
// N1, DRY NOTES (live.h). Control side: bounds only; which voice is whose is the caller's.
int LiveHost::noteOnDry(const thunder_live_dry_note* n) {
  if (!n || n->size < sizeof(thunder_live_dry_note)) return THUNDER_LIVE_E_ARG;
  const auto in = [](double v, double lo, double hi) { return finite(v) && v >= lo && v <= hi; };
  if (n->voice < 0 || n->voice >= kDryVoices || n->pad < 0 || n->pad >= kRenderPads || !in(n->note, 0, 127) || !in(n->vel, 0, 1) || n->pan < -1 || n->pan > 255
      || (n->flags & ~(THUNDER_LIVE_DRY_POLY | THUNDER_LIVE_DRY_REV | THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_TIE | THUNDER_LIVE_DRY_FONT)) != 0 || !in(n->glide, 0, 60) || !in(n->release, 0, 600)
      || !(n->from == -1 || in(n->from, 0, 127))) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::DryOn; c.at = n->at; c.i0 = n->voice; c.i1 = n->pad; c.x = n->note; c.y = n->vel;
  if (n->x && n->x->has) { if (n->flags & THUNDER_LIVE_DRY_TIE) return THUNDER_LIVE_E_ARG; if (const int rc = checkNoteX(n->x, &c.nx)) return rc; }
  c.i2 = (int32_t)n->flags | (lowLat_ ? 0x100 : 0) | ((n->pan + 1) << 16);
  c.nx.dryFrom = (float)n->from; c.nx.dryGlide = (float)n->glide; c.nx.dryRel = (float)n->release;
  return push(c);
}
// N3, LIVE ENGINES ON THE DRY PATH (live.h; dry_live.h). CONTROL. Every pool is made and freed here. Nothing the audio side holds changes until the message is sent, and everything that can fail is done before that.
static_assert(kDryLiveSlots == THUNDER_LIVE_DRY_LIVE_PADS && kDryVoices == DryLive::kVoices, "live.h");
static constexpr size_t kDryLiveBudget = (size_t)64 << 20;   // the pads live here together (the estimate): a budget of its own, so a preview can never cost the song a pad
int LiveHost::dryPadLive(int pad, int kind, const uint8_t* json, size_t n, double bpm) {
  const int r = dryPadLiveSet(pad, kind, json, n, bpm);
  if (r != THUNDER_LIVE_OK && r != THUNDER_LIVE_E_BUSY && pad >= 0 && pad < kRenderPads) (void)dryPadClear(pad);   // refused: never left playing the values before
  return r;
}
int LiveHost::dryPadLiveSet(int pad, int kind, const uint8_t* json, size_t n, double bpm) {
  if (pad < 0 || pad >= kRenderPads || !json || n == 0 || !(bpm >= 10 && bpm <= 999)) return THUNDER_LIVE_E_ARG;
  if (n > (size_t)THUNDER_LIVE_MAX_VARS_BYTES) return THUNDER_LIVE_E_LIMIT;
  collect();
  try {
    DryLive& D = dry_->live();
    int at = -1; for (int i = 0; i < kDryLiveSlots; i++) if (dryWant_[i] && dryWant_[i]->pad == pad) at = i;
    DryWant* W = at >= 0 ? dryWant_[at].get() : nullptr;
    const bool ok = W && !W->stale;
    if (ok && !W->w.edited && W->w.kind == kind && W->bpm == bpm && W->w.json.size() == n && std::memcmp(W->w.json.data(), json, n) == 0) { W->used = ++dryUse_; return THUNDER_LIVE_OK; }
    thunder_render_live_params prm; std::memset(&prm, 0, sizeof prm); prm.size = (uint32_t)sizeof prm; prm.track_mask = 1;
    std::unique_ptr<DryWant> nw(new DryWant()); LivePadConfig& cfg = nw->w.cfg;
    const LiveCfgErr ce = live_pad_config(kind, json, n, &prm, &cfg);
    if (ce == LiveCfgErr::Memory) return THUNDER_LIVE_E_MEMORY;
    if (ce != LiveCfgErr::Ok) return THUNDER_LIVE_E_ARG;
    cfg.psyn.seqon = 0;   // (ACID / BREAK live's own sequencer follows a song's PLAY: none here, and an armed one never sleeps)
    nw->pad = pad; nw->w.kind = kind; nw->w.mask = 1; nw->w.json.assign(json, json + n); nw->bpm = bpm;
    if (dryMsgs_ + kDryLiveSlots + 1 > kDryLiveMsgs / 2) return THUNDER_LIVE_E_BUSY;   // (the audio side takes them every quantum: it is not running)
    std::unique_ptr<DryLiveMsg> m(new DryLiveMsg()); m->pad = pad; m->bpm = bpm;
    // the same engine with other values: heard at once, by the running node (padLive's rule)
    if (ok && W->w.kind == kind) {
      const LivePadConfig& c = W->w.cfg;
      const bool same = kind == THUNDER_RENDER_LIVE_PSYN ? c.psyn.type == cfg.psyn.type && c.psynFile == cfg.psynFile && c.psynFileSr == cfg.psynFileSr && c.psynFileB == cfg.psynFileB && c.psynFileBSr == cfg.psynFileBSr
          : kind == THUNDER_RENDER_LIVE_WAVES ? c.wavesDoc == cfg.wavesDoc : kind == THUNDER_RENDER_LIVE_VOX ? c.vox.txt == cfg.vox.txt : true;
      if (same) {
        if (kind == THUNDER_RENDER_LIVE_PSYN && !psyn_warm_for(cfg.psyn.type, sr_, cfg.psyn.v, psyn_param_count(cfg.psyn.type))) return THUNDER_LIVE_E_MEMORY;   // (PRISM / ZIP / BREAK: the sources are finished here, never on the audio thread)
        m->op = DryLiveMsg::Params; m->slot = at; m->cfg = cfg; nw->bytes = W->bytes; nw->used = ++dryUse_; nw->renewed = W->renewed;
        dryWant_[at] = std::move(nw); D.send(m.release()); dryMsgs_++;
        return THUNDER_LIVE_OK;
      }
    }
    if (dryPools_ >= kDryLiveMsgs / 2) return THUNDER_LIVE_E_BUSY;
    nw->bytes = live_pad_bytes_estimate(kind, 1, cfg.psyn.type, sr_, cfg.wavesBytes) + sizeof(LivePool);
    if (nw->bytes > kDryLiveBudget) return THUNDER_LIVE_E_LIMIT;
    m->pool.reset(new LivePool(sr_, &wavesLives_));
    if (!m->pool->addPad(pad, cfg)) return THUNDER_LIVE_E_MEMORY;
    // its slot: the pad's own, a free one, else the one asked for longest ago; then the budget: the others go, oldest first
    auto oldest = [&](int but) { int o = -1; for (int i = 0; i < kDryLiveSlots; i++) if (i != but && dryWant_[i] && (o < 0 || dryWant_[i]->used < dryWant_[o]->used)) o = i; return o; };
    if (at < 0) for (int i = 0; i < kDryLiveSlots && at < 0; i++) if (!dryWant_[i]) at = i;
    if (at < 0) at = oldest(-1);
    std::unique_ptr<DryLiveMsg> clr[kDryLiveSlots]; size_t sum = nw->bytes; for (int i = 0; i < kDryLiveSlots; i++) if (i != at && dryWant_[i]) sum += dryWant_[i]->bytes;
    for (int i = 0; i < kDryLiveSlots; i++) clr[i].reset(new DryLiveMsg());   // (made before anything is changed)
    for (int o; sum > kDryLiveBudget && (o = oldest(at)) >= 0;) { sum -= dryWant_[o]->bytes; dryWant_[o].reset(); clr[o]->op = DryLiveMsg::Clear; clr[o]->slot = o; D.send(clr[o].release()); dryMsgs_++; }
    m->op = DryLiveMsg::Set; m->slot = at; nw->used = ++dryUse_; nw->renewed = D.spent(at);   /* (the audio side still means the pool this one replaces) */ dryWant_[at] = std::move(nw);
    D.send(m.release()); dryMsgs_++; dryPools_++;
    return THUNDER_LIVE_OK;
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
}
// A slot whose pool failed, was cut while it goes on sounding, or sounds long after its last note: the same pad on a fresh pool. Once for each time the audio side says so; no memory or no room: it stays as it is, asked again later.
void LiveHost::dryRenew() {
  for (int i = 0; i < kDryLiveSlots; i++) {
    DryWant* W = dryWant_[i].get(); if (!W) continue;
    if (!dry_->live().spent(i)) { W->renewed = false; continue; }
    if (W->renewed || W->stale || dryMsgs_ >= kDryLiveMsgs / 2 || dryPools_ >= kDryLiveMsgs / 2) continue;
    try {
      std::unique_ptr<DryLiveMsg> m(new DryLiveMsg()); m->op = DryLiveMsg::Set; m->slot = i; m->pad = W->pad; m->bpm = W->bpm; m->pool.reset(new LivePool(sr_, &wavesLives_));
      W->renewed = true; if (!m->pool->addPad(W->pad, W->w.cfg)) continue;
      dry_->live().send(m.release()); dryMsgs_++; dryPools_++;
    } catch (...) { W->renewed = true; }
  }
}
int LiveHost::dryPadClear(int pad) {
  if (pad < -1 || pad >= kRenderPads) return THUNDER_LIVE_E_ARG;
  collect();
  for (int i = 0; i < kDryLiveSlots; i++) {
    if (!dryWant_[i] || (pad >= 0 && dryWant_[i]->pad != pad)) continue;
    if (dryMsgs_ >= kDryLiveMsgs / 2) return THUNDER_LIVE_E_BUSY;
    DryLiveMsg* m = new (std::nothrow) DryLiveMsg(); if (!m) return THUNDER_LIVE_E_MEMORY;
    m->op = DryLiveMsg::Clear; m->slot = i; dryWant_[i].reset(); dry_->live().send(m); dryMsgs_++;
  }
  return THUNDER_LIVE_OK;
}
int LiveHost::dryPads(int32_t* pads, int cap) const {
  if (cap < 0 || (!pads && cap > 0)) return THUNDER_LIVE_E_ARG;
  int k = 0; for (const auto& w : dryWant_) if (w && !w->stale) { if (k < cap) pads[k] = w->pad; k++; }
  return k;
}
// The waves screen's edit on the waves pads live here, after the song's (wavesEditSong). A parameter: in place, a held note goes on. Anything else: the pad is stale, the page's next dry_pad_live brings the new patch and makes a
// new pool (what sounds rings out on the old one). Never an error: a pad that cannot take the edit is stale.
void LiveHost::dryWavesEdit(const uint8_t* ed, size_t n) {
  for (int s = 0; s < kDryLiveSlots; s++) {
    DryWant* W = dryWant_[s].get(); if (!W || W->stale || W->w.kind != THUNDER_RENDER_LIVE_WAVES) continue;
    try {
      JsonDoc ej; std::vector<WavesDocParam> ps; bool structural = false;
      if (!ej.parse((const char*)ed, n) || !live_waves_edit_read(ej.root(), (size_t)THUNDER_LIVE_WAVES_EDIT_OPS, &ps, &structural)) return;
      if (!structural && ps.empty()) return;
      if (structural || dryMsgs_ >= kDryLiveMsgs / 2) { W->stale = true; continue; }
      const LivePadConfig& c = W->w.cfg; std::string doc; if (!live_waves_set_params(c.wavesDoc, ps, &doc)) { W->stale = true; continue; }
      std::unique_ptr<DryLiveMsg> m(new DryLiveMsg()); m->op = DryLiveMsg::Waves; m->slot = s; m->pad = W->pad; m->whash = live_waves_hash(doc); wavesOps(c, ps, &m->wops);
      W->w.cfg.wavesDoc.swap(doc); W->w.cfg.wavesHash = m->whash; W->w.edited = true;
      dry_->live().send(m.release()); dryMsgs_++;
    } catch (...) { W->stale = true; }
  }
}
int LiveHost::wavesEdit(const uint8_t* ed, size_t n, const uint8_t* doc, size_t dn) {
  const int r = wavesEditSong(ed, n, doc, dn);
  if (r == THUNDER_LIVE_OK) dryWavesEdit(ed, n);
  return r;
}
// N4, THE BUFFER PLAYER (live.h; dry_player.h). CONTROL. Every clip is made, filled and freed here.
static_assert(kPlayerClips == THUNDER_LIVE_PLAYER_CLIPS && kPlayerVoices == THUNDER_LIVE_PLAYER_VOICES && kPlayerBlock == THUNDER_LIVE_PLAYER_BLOCK, "live.h");
int LiveHost::playerOpen(int clip, int ch, int64_t frames, double rate) {
  if (clip < 0 || clip >= kPlayerClips || ch < 1 || ch > 2 || frames < 1 || !(rate >= 1000 && rate <= 768000)) return THUNDER_LIVE_E_ARG;
  if (frames > (int64_t)(THUNDER_LIVE_PLAYER_BYTES / sizeof(float)) / ch) return THUNDER_LIVE_E_LIMIT;
  size_t sum = (size_t)frames * (size_t)ch * sizeof(float); for (int i = 0; i < kPlayerClips; i++) if (i != clip && plOpen_[i]) sum += plOpen_[i]->bytes;
  if (sum > THUNDER_LIVE_PLAYER_BYTES) return THUNDER_LIVE_E_LIMIT;   // (a replaced clip fades for 5 ms more: not counted; the new one's memory is only touched as its data comes)
  if (plClips_.size() >= (size_t)kPlayerOut) return THUNDER_LIVE_E_BUSY;   // (the audio side gives them back: it is not running)
  size_t all = (size_t)frames * (size_t)ch * sizeof(float); for (const auto& c : plClips_) all += c->bytes; if (all > 2 * THUNDER_LIVE_PLAYER_BYTES) return THUNDER_LIVE_E_BUSY;   // (the same, by size)
  try { plClips_.reserve((size_t)kPlayerOut); } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; }
  std::unique_ptr<PlayerClip> c(PlayerClip::make(ch, frames, rate)); if (!c) return THUNDER_LIVE_E_MEMORY;
  LiveCmd m; m.type = LiveCmdType::PlayerClipSet; m.i0 = clip; m.p = c.get();
  if (const int rc = push(m)) return rc;
  plOpen_[clip] = c.get(); plClips_.push_back(std::move(c));
  return THUNDER_LIVE_OK;
}
int LiveHost::playerData(int clip, int64_t off, const void* l, const void* r, int64_t n) {
  if (clip < 0 || clip >= kPlayerClips || !plOpen_[clip] || !l || n < 1 || off < 0) return THUNDER_LIVE_E_ARG;
  PlayerClip& c = *plOpen_[clip];
  if ((c.ch > 1 && !r) || off % kPlayerBlock != 0 || off >= c.frames || n > c.frames - off || (n % kPlayerBlock != 0 && off + n != c.frames)) return THUNDER_LIVE_E_ARG;
  c.put(off, static_cast<const uint8_t*>(l), static_cast<const uint8_t*>(r), n);
  return THUNDER_LIVE_OK;
}
int LiveHost::playerClose(int clip) {
  if (clip < -1 || clip >= kPlayerClips) return THUNDER_LIVE_E_ARG;
  for (int i = 0; i < kPlayerClips; i++) if ((clip < 0 || clip == i) && plOpen_[i]) { LiveCmd m; m.type = LiveCmdType::PlayerClipSet; m.i0 = i; if (const int rc = push(m)) return rc; plOpen_[i] = nullptr; }
  return THUNDER_LIVE_OK;
}
int LiveHost::playerPlay(const thunder_live_player_note* n) {
  if (!n || n->size < sizeof(thunder_live_player_note)) return THUNDER_LIVE_E_ARG;
  if (n->voice < 0 || n->voice >= kPlayerVoices || n->clip < 0 || n->clip >= kPlayerClips || !plOpen_[n->clip] || (n->flags & ~(THUNDER_LIVE_PLAYER_LOOP | THUNDER_LIVE_PLAYER_NOLIM)) != 0) return THUNDER_LIVE_E_ARG;
  if (n->from < 0 || n->to <= n->from || n->to > plOpen_[n->clip]->frames || n->pos < n->from || n->pos >= n->to || !(n->rate >= 0.001 && n->rate <= 256) || !(n->gain >= 0 && n->gain <= 4)) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::PlayerOn; c.at = n->at; c.i0 = n->voice; c.i1 = n->clip; c.i2 = (int32_t)n->flags | (lowLat_ ? 0x100 : 0); c.x = n->rate; c.y = n->gain; c.i64a = n->pos;
  c.nx.ofsSec = (double)n->from; c.nx.durSec = (double)n->to; c.nx.has = n->tag;
  return push(c);
}
int LiveHost::playerStop(uint32_t voices, double fade, int64_t at) {
  if (!(fade >= 0 && fade <= 10)) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::PlayerOff; c.at = at; c.i64a = voices; c.x = fade; return push(c);
}
int LiveHost::noteOffDry(uint32_t voices, int cut, int64_t at) {
  if (cut != 0 && cut != 1) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::DryOff; c.at = at; c.i1 = cut; c.i64a = voices; return push(c);
}
int LiveHost::stopTrack(int track, int64_t at) {
  if (track < 0 || track >= THUNDER_LIVE_TRACKS) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::StopTrack; c.at = at; c.i0 = track; return push(c);
}
int LiveHost::mixSet(int track, int key, double value, double ramp, int64_t at) {
  if (track < 0 || track > THUNDER_LIVE_MASTER || !finite(value) || value < 0 || value > 255 || !finite(ramp)) return THUNDER_LIVE_E_ARG;
  switch (key) {
    case THUNDER_LIVE_MIX_VOL: case THUNDER_LIVE_MIX_TRIM: case THUNDER_LIVE_MIX_PAN: break;
    case THUNDER_LIVE_MIX_MUTE: case THUNDER_LIVE_MIX_SOLO: if (track == THUNDER_LIVE_MASTER || (value != 0 && value != 1)) return THUNDER_LIVE_E_ARG; break;
    case THUNDER_LIVE_MIX_OUT: if (track != THUNDER_LIVE_MASTER) return THUNDER_LIVE_E_ARG; break;
    default: return THUNDER_LIVE_E_ARG;   // 5 (Send) is not a thing this mixer has
  }
  if (track == THUNDER_LIVE_MASTER && (key == THUNDER_LIVE_MIX_TRIM || key == THUNDER_LIVE_MIX_PAN)) return THUNDER_LIVE_E_ARG;   // the master has VOL and OUT only (Mixer::set refuses the rest)
  LiveCmd c; c.type = LiveCmdType::MixSet; c.at = at; c.i0 = track; c.i1 = key; c.x = value; c.y = ramp; return push(c);
}

// P3: effects, master chain, PDC, meters (control side). The plans are made here (objects are made on the control thread: Fx::operator new is malloc), committed by the audio side at a quantum's top and come back through fxBack_.
void LiveHost::noteFxPlanned(int track, const FxPlan* p) {
  ppNote(track, p);   // PP (the master too: the next line leaves it out)
  if (track < 0 || track >= kSongNT) return;
  int n = 0;
  if (p) for (int i = 0; i < p->size(); i++) { const FxEntry& e = p->entry(i); const bool pump = fx_is_pump(e.t); ctlPdc_[track][n++] = PdcSlot{track, e.slot, e.on, pump && e.bi >= 0, pump ? e.lat : 0.0}; }   // FxHost::slotBypass / slotLatency, read from the entry
  ctlPdcN_[track] = n;
}
int LiveHost::lowLatency(int on) {
  if (on != 0 && on != 1) return THUNDER_LIVE_E_ARG;
  lowLat_ = on != 0;   // taken by the next play(): nothing is sent now (the latency must not move mid-song)
  return THUNDER_LIVE_OK;
}
int LiveHost::idleFade(int seconds) {
  if (seconds < 0 || seconds > 3600) return THUNDER_LIVE_E_ARG;
  idleSec_.store(seconds, std::memory_order_relaxed);
  idleTouch();
  return THUNDER_LIVE_OK;
}
// FADE OUT WHEN IDLE, audio side. busy = anything that is not "stopped, silent and left alone": a play (also held / ended), a voice, input since the last quantum, or the wish off. Busy puts everything back at once (the
// quantum that voices the note starts here, or in idleInput for a command that came in just after); otherwise the idle time counts, and past it the gain goes down over 2 s; at zero the effect hosts rest (their nodes hear silence).
void LiveHost::idleBegin(double t0) {
  const uint32_t a = act_.load(std::memory_order_relaxed);
  const int sec = idleSec_.load(std::memory_order_relaxed);
  const bool busy = a != actSeen_ || stateA_ != THUNDER_LIVE_STATE_IDLE || players_->voices() > 0 || sec <= 0;
  actSeen_ = a;
  if (busy) {
    idleQ_ = 0; idleG_ = idleG0_ = 1;
    if (idleRest_) { idleRest(false, t0); idleRest_ = false; }
    return;
  }
  idleQ_ += kLiveQuantum; idleG0_ = idleG_;
  if (idleQ_ >= (int64_t)((double)sec * sr_)) {
    idleG_ = std::max(0.0, idleG_ - (double)kLiveQuantum / (2.0 * sr_));
    if (idleG_ <= 0 && !idleRest_) { idleRest(true, t0); idleRest_ = true; }
  }
}
// AUDIO, after the commands and before the sound: input counted since idleBegin (its command may have been popped in this very quantum) puts everything back now, not a quantum late.
// So does a note sent long before with a time (`at`), which starts in this quantum: a voice while the output is down.
void LiveHost::idleInput(double t0) {
  const uint32_t a = act_.load(std::memory_order_relaxed);
  if (a == actSeen_ && (idleG_ >= 1 || players_->voices() == 0)) return;
  actSeen_ = a; idleQ_ = 0; idleG_ = idleG0_ = 1;
  if (idleRest_) { idleRest(false, t0); idleRest_ = false; }
}
void LiveHost::idleRest(bool on, double t0) {
  if (!fxBank_) return;
  for (int t = 0; t <= kSongNT; t++) fxBank_->host(t).setRest(on, t0);
}
void LiveHost::idleApply(float* l, float* r, int n) {
  if (idleG_ >= 1 && idleG0_ >= 1) return;
  if (idleG_ <= 0 && idleG0_ <= 0) { std::memset(l, 0, sizeof(float) * (size_t)n); std::memset(r, 0, sizeof(float) * (size_t)n); return; }
  for (int i = 0; i < n; i++) { const float g = (float)(idleG0_ + (idleG_ - idleG0_) * (double)(i + 1) / (double)n); l[i] *= g; r[i] *= g; }
}
int LiveHost::pdcSet(int mode) {
  if (mode < 0 || mode > 2) return THUNDER_LIVE_E_ARG;
  if (!songCur_) return THUNDER_LIVE_E_STATE;
  collect();
  const PdcMode m = mode == 0 ? PdcMode::Off : mode == 2 ? PdcMode::On : PdcMode::Auto;
  LivePdcMsg* msg = new (std::nothrow) LivePdcMsg(); if (!msg) return THUNDER_LIVE_E_MEMORY;
  try {
    PdcSlot all[kSongNT * kFxSlots]; int n = 0;
    for (int t = 0; t < kSongNT; t++) for (int i = 0; i < ctlPdcN_[t]; i++) all[n++] = ctlPdc_[t][i];
    msg->plan = pdc_plan(bus_plan(songCur_->chainPatch, songCur_->chainOn), all, n, sr_, m);
  } catch (...) { delete msg; return THUNDER_LIVE_E_MEMORY; }
  msg->mode = m; msg->ord = ++cfgOrd_;
  if (!pdcSlot_.publish(msg)) { delete msg; cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  return THUNDER_LIVE_OK;
}
int LiveHost::fxPlan(int track, const uint8_t* json, size_t n, double bpm) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER || !json || n == 0 || !finite(bpm) || bpm <= 0) return THUNDER_LIVE_E_ARG;
  if (stagedFx_[track]) return THUNDER_LIVE_E_STATE;   // at most one staged plan per track
  collect();
  FxPlan* pl = nullptr;
  try {
    JsonDoc doc; JsonError je;
    if (!doc.parse(reinterpret_cast<const char*>(json), n, &je) || !doc.root().isArr()) return THUNDER_LIVE_E_ARG;
    pl = fxBank_->ctlHost(track).planFromSong(doc.root(), bpm, 0, nullptr);   // (the entries are copied: the document is not needed after)
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  if (!pl) return THUNDER_LIVE_E_UNSUPPORTED;          // no effects library in this build
  stagedFx_[track] = pl; noteFxPlanned(track, pl);
  return THUNDER_LIVE_OK;
}
int LiveHost::fxCommit(int track, int64_t at) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER) return THUNDER_LIVE_E_ARG;
  if (!stagedFx_[track]) return THUNDER_LIVE_E_STATE;
  collect();
  if (fxOut_ >= 64) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }   // the return ring holds 64: the plan stays staged
  LiveCmd c; c.type = LiveCmdType::FxCommit; c.at = at; c.i0 = track; c.p = stagedFx_[track];
  const int rc = push(c); if (rc) return rc;           // E_BUSY / E_ARG: the plan stays staged
  stagedFx_[track] = nullptr; fxOut_++; fxDirty_[track] = true;
  return THUNDER_LIVE_OK;
}
int LiveHost::fxParam(int track, int slot, const double* p12, int64_t at) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER || slot < 0 || slot >= kFxSlots || !p12 || at > kMaxHostFrame) return THUNDER_LIVE_E_ARG;
  LiveFxParam fp; fp.track = track; fp.slot = slot; fp.at = at;
  for (int i = 0; i < 12; i++) { if (!finite(p12[i])) return THUNDER_LIVE_E_ARG; fp.p[i] = p12[i]; }
  if (!fxParams_.push(fp)) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  fxDirty_[track] = true;
  return THUNDER_LIVE_OK;
}
// PP: thunder_live_fx_values (control side).
// CONTROL: everything kept per track number on this side goes with the effect hosts.
void LiveHost::moveCtlTables(const int* from) {
  fxBank_->moveCtl(from);
  PpSlot pp[kSongNT][kFxSlots]; PdcSlot pdc[kSongNT][kFxSlots]; int n[kSongNT]; FxPlan* st[kSongNT]; bool d[kSongNT];
  std::memcpy(pp, ppKind_, sizeof pp); std::memcpy(pdc, ctlPdc_, sizeof pdc); std::memcpy(n, ctlPdcN_, sizeof n); std::memcpy(st, stagedFx_, sizeof st); std::memcpy(d, fxDirty_, sizeof d);
  for (int t = 0; t < kSongNT; t++) {
    const int u = from[t];
    std::memcpy(ppKind_[t], pp[u], sizeof pp[u]); std::memcpy(ctlPdc_[t], pdc[u], sizeof pdc[u]); ctlPdcN_[t] = n[u]; stagedFx_[t] = st[u]; fxDirty_[t] = d[u];
    for (int i = 0; i < ctlPdcN_[t]; i++) ctlPdc_[t][i].track = t;
  }
}
void LiveHost::ppNote(int track, const FxPlan* p) {
  if (track < 0 || track > kSongNT) return;
  for (int i = 0; i < kFxSlots; i++) ppKind_[track][i] = PpSlot();
  if (p) for (int i = 0; i < p->size(); i++) {
    const FxEntry& e = p->entry(i); if (e.slot < 0 || e.slot >= kFxSlots) continue;
    if (fx_is_pump(e.t)) { ppKind_[track][e.slot].kind = THUNDER_LIVE_FXV_PUMP; ppKind_[track][e.slot].n = (int16_t)e.npv;
      PpSlot& s = ppKind_[track][e.slot]; s.locked = fx_pump_live_locked(e.t - kPumpT0, e.pv, e.npv);
      for (int j = 0; j < e.npv && s.nfix < 4; j++) if (fx_pump_live_fixed(e.t - kPumpT0, j)) { s.fixI[s.nfix] = (int16_t)j; s.fixV[s.nfix] = e.pv[j]; s.nfix++; } }
    else if (fx_is_mod(e.t)) { ppKind_[track][e.slot].kind = THUNDER_LIVE_FXV_MOD; ppKind_[track][e.slot].n = (int16_t)e.nmp; }
  }
}
int LiveHost::fxValues(int track, int slot, int kind, const double* v, int n, int64_t at) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER || slot < 0 || slot >= kFxSlots || !v || at > kMaxHostFrame) return THUNDER_LIVE_E_ARG;
  if (kind != THUNDER_LIVE_FXV_PUMP && kind != THUNDER_LIVE_FXV_MOD) return THUNDER_LIVE_E_ARG;
  const PpSlot& k = ppKind_[track][slot];
  if (k.kind != kind || n <= 0 || n != k.n) return THUNDER_LIVE_E_ARG;   // not a hosted slot of that kind in the last planned chain, or not the planned count
  if (k.locked) return THUNDER_LIVE_E_ARG;   // rides in the song (fx_pump_live_locked)
  for (int j = 0; j < k.nfix; j++) if ((float)v[k.fixI[j]] != k.fixV[j]) return THUNDER_LIVE_E_ARG;   // a value that rides in the song, changed (fx_pump_live_fixed)
  LiveFxValues r; r.track = track; r.slot = slot; r.kind = kind; r.n = n; r.at = at;
  for (int i = 0; i < n; i++) {
    if (!finite(v[i])) return THUNDER_LIVE_E_ARG;
    if (kind == THUNDER_LIVE_FXV_PUMP) { const float f = (float)v[i]; if (!std::isfinite(f)) return THUNDER_LIVE_E_ARG; r.pv[i] = f; } else r.mp[i] = v[i];
  }
  if (!fxValues_.push(r)) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  return THUNDER_LIVE_OK;
}
// ML (docs/port/MASTER-LEARN-NATIVE.md): the pump windows, control side. The page's slot type string ("p" + the pump name) to the pump type, -1 when it is not one.
static int pumpTypeOfName(const char* type) {
  if (!type || type[0] != 'p') return -1;
  for (int pt = 0; pt < kPumpTypes; pt++) { const char* k = fx_pump_key(pt); if (k && std::strcmp(type + 1, k) == 0) return pt; }
  return -1;
}
static int masterPt() { static const int pt = [] { for (int i = 0; i < kPumpTypes; i++) { const char* k = fx_pump_key(i); if (k && std::strcmp(k, "master") == 0) return i; } return -1; }(); return pt; }
int LiveHost::fxHold(int track, int slot, const char* type, int kind, double a, double b, double c, double d) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER || slot < 0 || slot >= kFxSlots || kind < 0 || kind > 3) return THUNDER_LIVE_E_ARG;
  const int pt = pumpTypeOfName(type); if (pt < 0) return THUNDER_LIVE_E_ARG;
  const double v[4] = {a, b, c, d};
  for (double x : v) if (!finite(x) || !std::isfinite((float)x)) return THUNDER_LIVE_E_ARG;
  if (kind == 3 && pt == masterPt() && a != 1 && a != 2 && a != 3) return THUNDER_LIVE_E_ARG;   // pump MASTER's commands the page may send: 1 LEARN, 2 FINISH, 3 CANCEL. Command 4 (LOW LATENCY) is the host's own (PumpSlot::giveLowLat), never the page's
  LiveCmd cm; cm.type = LiveCmdType::FxHold; cm.at = -1; cm.i0 = track; cm.i1 = slot; cm.i2 = pt | (kind << 8); cm.x = a; cm.y = b;
  const float fc = (float)c, fd = (float)d; uint32_t uc, ud; std::memcpy(&uc, &fc, 4); std::memcpy(&ud, &fd, 4);
  cm.i64a = (int64_t)(((uint64_t)ud << 32) | (uint64_t)uc);
  const int rc = push(cm); if (rc) return rc;
  learnNote(track, slot, pt, kind, a);   // ML-3d
  return THUNDER_LIVE_OK;
}
int LiveHost::fxTelOn(int track, int slot, const char* type, int back, uint32_t mask) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_ || !telSubs_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER || slot < 0 || slot >= kFxSlots || back < 0 || back > 32768 || mask > 0xFu) return THUNDER_LIVE_E_ARG;
  const int pt = pumpTypeOfName(type); if (pt < 0) return THUNDER_LIVE_E_ARG;
  int idx = -1;
  for (int i = 0; i < kFxTelSubs && idx < 0; i++) if (telCtl_[i].track == track && telCtl_[i].slot == slot) idx = i;
  for (int i = 0; i < kFxTelSubs && idx < 0; i++) if (telCtl_[i].track < 0) idx = i;
  if (idx < 0) return THUNDER_LIVE_E_BUSY;
  uint32_t g = ++telGenNext_; if (!g) g = ++telGenNext_;
  LiveCmd cm; cm.type = LiveCmdType::FxTel; cm.at = -1; cm.i0 = track; cm.i1 = slot; cm.i2 = idx; cm.x = back;
  cm.i64a = (int64_t)(((uint64_t)g << 32) | ((uint64_t)mask << 16) | (uint64_t)(pt + 1));
  FxTelSub& S = telSubs_[idx]; const uint32_t old = S.gen.load(std::memory_order_relaxed);
  S.gen.store(g, std::memory_order_release);   // before the command: the first report of this watching is already welcome
  const int rc = push(cm); if (rc) { S.gen.store(old, std::memory_order_release); return rc; }
  telCtl_[idx].track = track; telCtl_[idx].slot = slot;
  return THUNDER_LIVE_OK;
}
int LiveHost::fxTelOff(int track, int slot) {
  if (!(flags_ & THUNDER_LIVE_F_EFFECTS) || !fxBank_ || !telSubs_) return THUNDER_LIVE_E_STATE;
  if (track < 0 || track > THUNDER_LIVE_MASTER || slot < 0 || slot >= kFxSlots) return THUNDER_LIVE_E_ARG;
  int idx = -1; for (int i = 0; i < kFxTelSubs; i++) if (telCtl_[i].track == track && telCtl_[i].slot == slot) idx = i;
  if (idx < 0) return THUNDER_LIVE_OK;
  LiveCmd cm; cm.type = LiveCmdType::FxTel; cm.at = -1; cm.i0 = track; cm.i1 = slot; cm.i2 = idx; cm.i64a = 0;
  FxTelSub& S = telSubs_[idx]; const uint32_t old = S.gen.load(std::memory_order_relaxed);
  S.gen.store(0, std::memory_order_release);
  const int rc = push(cm); if (rc) { S.gen.store(old, std::memory_order_release); return rc; }
  telCtl_[idx].track = -1; telCtl_[idx].slot = -1;
  return THUNDER_LIVE_OK;
}
// ML-3d (docs/port/MASTER-LEARN-NATIVE.md 3(d)), CONTROL. The LEARNs started on pump MASTER, and their result read back when the transport is stopped and silent.
static int64_t monoNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void LiveHost::learnNote(int track, int slot, int pt, int kind, double a) {
  if (kind != 3 || pt != masterPt()) return;
  LearnEnt* e = nullptr; for (LearnEnt& x : learn_) if (x.track == track && x.slot == slot) e = &x;
  if (a == 3) { if (e) *e = LearnEnt(); return; }   // CANCEL: the plugin keeps what it had; nothing to read
  if (!e) for (LearnEnt& x : learn_) if (x.track < 0) { e = &x; break; }
  if (!e) return;   // (eight LEARNs at once: the ninth is not read back)
  if (a == 1) { const bool play = state_.load(std::memory_order_acquire) != THUNDER_LIVE_STATE_IDLE; *e = LearnEnt(); e->track = track; e->slot = slot; e->pt = pt; e->sawPlay = play; return; }
  if (a == 2 && e->track >= 0) { e->armed = true; e->retries = 12; e->nextNs = monoNs() + 100000000LL; }   // FINISH: read once the transport is stopped (the plugin needs a block or two to finish)
}
// ML-3d, CONTROL: asks the audio side about the slot's MASTER (FxStateAsk, a fresh id, 100 ms at most). 0 with the handle in h; -1 no answer (push failed / no audio callback running); -2 not stopped and silent; -3 the slot holds no MASTER now.
int LiveHost::stAsk(const LearnEnt& e, int& h) {
  const uint32_t id = ++stAskNext_ ? stAskNext_ : ++stAskNext_;
  LiveCmd cm; cm.type = LiveCmdType::FxStateAsk; cm.at = -1; cm.i0 = e.track; cm.i1 = e.slot; cm.i2 = e.pt; cm.i64a = (int64_t)id;
  if (push(cm)) return -1;
  const int64_t until = monoNs() + 100000000LL;   // one quantum's answer; 100 ms at most (no audio callback running: asked again later)
  while (stAskId_.load(std::memory_order_acquire) != id) { if (monoNs() > until) return -1; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
  h = stAskH_.load(std::memory_order_relaxed);
  if (!stAskReady_.load(std::memory_order_relaxed)) return -2;   // playing or sounding after all
  if (h < 0) return -3;
  return 0;
}
int LiveHost::serviceLearn() {
  if (!fxBank_) return 0;
  bool any = false; for (const LearnEnt& e : learn_) if (e.track >= 0) any = true;
  if (!any) return 0;
  const int st = state_.load(std::memory_order_acquire); const int64_t now = monoNs(); int got = 0;
  bool noAudio = false;   // one entry got no answer in this pass (no audio callback running): the others are not asked now, or collect() would wait 100 ms for each of up to 8 on the caller's thread
  for (LearnEnt& e : learn_) {
    if (e.track < 0) continue;
    if (st != THUNDER_LIVE_STATE_IDLE) { e.sawPlay = true; continue; }
    if (e.sawPlay) { e.sawPlay = false; e.armed = true; e.retries = 12; e.nextNs = now + 100000000LL; }   // the song stopped after playing: the plugin finished its LEARN by itself (it runs on for a moment after the stop)
    if (!e.armed || now < e.nextNs) continue;
    // One read. First ask the audio side WITHOUT the pump gate (it is stopped and silent, and the instance exists?); the gate (which parks the audio thread) is taken only when that answer is yes, and the ask is repeated inside it: the handle is read, and readiness re-checked, with the gate held. Then the plugin's own LEARN flag (pump_tel t[5]) and its analysis text (pump_state_get).
    struct X { LiveHost* H; const LearnEnt* e; int r; std::string text; } x{this, &e, 0, std::string()};
    if (noAudio) continue;   // asked again at the next collect()
    int h0 = -1; x.r = stAsk(e, h0); if (x.r == -1) noAudio = true;
    if (x.r == 0) pump_ctl_gated([](void* u) {
      X& x = *static_cast<X*>(u); LiveHost& H = *x.H;
      int h = -1; const int r = H.stAsk(*x.e, h); if (r) { x.r = r; return; }
      const float* t = pump::tel(h); const int len = pump::tel_len(x.e->pt);
      if (t && len > 5 && t[5] >= 0.5f) { x.r = -4; return; }                    // still listening (a LEARN started while stopped waits for PLAY)
      x.r = pump::state_get(h, "analysis", &x.text) ? 1 : -3;
    }, &x);
    learnR_[x.r == 1 ? 0 : -x.r]++;
    if (x.r != -1) e.noAns = 0;   // any answer ends the back-off
    if (x.r == 1) { { std::lock_guard<std::mutex> g(stMu_); if (stOut_.size() >= 16) stOut_.pop_front(); stOut_.push_back(StateRec{e.track, e.slot, e.pt, std::move(x.text)}); } e = LearnEnt(); got++; continue; }
    if (x.r == -3) { e = LearnEnt(); continue; }
    if (x.r == -1) { e.nextNs = now + std::min<int64_t>(500000000LL << std::min(e.noAns, 3), 4000000000LL); if (e.noAns < 30) e.noAns++; continue; }   // no answer: the audio side is not running; keep trying, 0.5 s, 1 s, 2 s, then every 4 s
    if (--e.retries <= 0) e.armed = false; else e.nextNs = now + 250000000LL;   // still listening / not silent: again a little later; after 12 tries, at the next stop
  }
  return got;
}
int LiveHost::fxStatePoll(thunder_live_fx_state* out, char* text, int cap) {   // ANY thread (the mutex is the control side's; the audio thread never takes it)
  if (!out || cap < 0 || (cap > 0 && !text)) return THUNDER_LIVE_E_ARG;
  uint32_t sz = 0; std::memcpy(&sz, out, sizeof sz); if (sz < 8) return THUNDER_LIVE_E_ARG;
  std::lock_guard<std::mutex> g(stMu_);
  if (stOut_.empty()) return 0;
  const StateRec& r = stOut_.front();
  thunder_live_fx_state o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o; o.track = r.track; o.slot = r.slot; o.pump_type = r.pt; std::snprintf(o.key, sizeof o.key, "%s", "analysis"); o.len = (int32_t)r.text.size();
  const int rc = cap > o.len ? 1 : THUNDER_LIVE_E_LIMIT;
  if (rc == 1) { std::memcpy(text, r.text.data(), r.text.size()); text[r.text.size()] = 0; stOut_.pop_front(); }
  std::memcpy(out, &o, sz < sizeof o ? sz : sizeof o); std::memcpy(out, &o.size, 4);
  return rc;
}

int LiveHost::resamplePoll(thunder_live_resample* out, float* left, float* right, int cap) {   // C4: ANY thread (the mutex is the control side's; the audio thread never takes it)
  if (!out || cap < 0 || (cap > 0 && (!left || !right))) return THUNDER_LIVE_E_ARG;
  uint32_t sz = 0; std::memcpy(&sz, out, sizeof sz); if (sz < 8) return THUNDER_LIVE_E_ARG;
  std::lock_guard<std::mutex> g(rsMu_);
  if (rsOut_.empty()) return 0;
  const ChainsTake& r = rsOut_.front();
  thunder_live_resample o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o; o.track = r.track; std::snprintf(o.id, sizeof o.id, "%s", r.id); o.frames = r.n; o.bars = r.bars; o.pad = r.pad; o.slices = r.slices;
  o.sr = r.sr; o.tempo = r.tempo; o.dropped = rsDropped_ + rsHostDropped_;
  const int rc = cap >= r.n ? 1 : THUNDER_LIVE_E_LIMIT;
  if (rc == 1) { std::memcpy(left, r.L.get(), sizeof(float) * (size_t)r.n); std::memcpy(right, r.R.get(), sizeof(float) * (size_t)r.n); rsOut_.pop_front(); }
  std::memcpy(out, &o, sz < sizeof o ? sz : sizeof o); std::memcpy(out, &o.size, 4);
  return rc;
}

// =========================================================================================================================================================================================================
// n1/spectrum-tap: SCOPE / SPECTRUM SAMPLE TAP (live.h section 11; docs/port/SCOPE-TAP.md)
// =========================================================================================================================================================================================================
/* CONTROL. A replacement state: validated here, applied by the audio side at the top of the next quantum. */
int LiveHost::scopeSet(const thunder_live_scope_spec& sp) {
  if (!scopeBuf_) return THUNDER_LIVE_E_STATE;
  if (sp.on != 0 && sp.on != 1) return THUNDER_LIVE_E_ARG;
  if (!finite(sp.hz) || sp.hz < 0 || sp.hz > 30 || sp.reserved != 0) return THUNDER_LIVE_E_ARG;
  if (sp.frames != 0 && (sp.frames < THUNDER_LIVE_SCOPE_MIN_FRAMES || sp.frames > THUNDER_LIVE_SCOPE_MAX_FRAMES)) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::ScopeSet; c.i0 = sp.on; c.i1 = sp.frames == 0 ? 2048 : sp.frames;
  c.x = sp.hz == 0 ? 20.0 : (sp.hz < 1 ? 1.0 : sp.hz) /* never a rate so small that sr / hz overflows llround on the audio thread */;
  return push(c);
}
/* AUDIO, step 1. On: the ring is zeroed (a window never holds an earlier watching's samples: 64 KiB of stores, once) and the next quantum posts a window. Off: the tap stops writing. */
void LiveHost::applyScopeSet(const LiveCmd& c) {
  if (!scopeBuf_) return;
  if (c.i0 != 0) {
    if (!scopeOn_ || c.i1 != scopeN_.load(std::memory_order_relaxed)) for (int i = 0; i < THUNDER_LIVE_SCOPE_RING; i++) scopeBuf_[i].store(0.f, std::memory_order_relaxed);
    scopeN_.store(c.i1, std::memory_order_relaxed); scopeHz_ = c.x;
    if (!scopeOn_) nextScopeAt_ = 0;
    scopeOn_ = true;
  } else scopeOn_ = false;
}
/* AUDIO, the end of step 8, only while on. The quantum's mono samples (L + R) / 2 (an AnalyserNode's downmix) go into the ring; once per 1 / hz seconds (whole quanta, against the engine frame) the ready counter moves. */
void LiveHost::scopeTap(const float* l, const float* r, int64_t qStart) {
  const uint64_t mask = THUNDER_LIVE_SCOPE_RING - 1; uint64_t w = scopeWa_;
  for (int i = 0; i < kLiveQuantum; i++) { float m = 0.5f * (l[i] + r[i]); if (!(m > -1e6f && m < 1e6f)) m = 0.f; scopeBuf_[(w + (uint64_t)i) & mask].store(m, std::memory_order_relaxed); }
  w += (uint64_t)kLiveQuantum; scopeWa_ = w;
  const int64_t qEnd = qStart + kLiveQuantum;
  scopeBase_.store(qEnd - (int64_t)w, std::memory_order_relaxed);
  scopeW_.store(w, std::memory_order_release);
  if (qEnd >= nextScopeAt_) { nextScopeAt_ = qEnd + (int64_t)std::llround(sr_ / scopeHz_); scopeSeq_.fetch_add(1, std::memory_order_release); }
}
/* CONSUMER (one thread). The newest `n` samples, when the ready counter moved. A writer that laps the ring while it is read (the reader stalled for about 170 ms of audio) is noticed by the write count and the read is
   made again from the newest window (`lapped` counts it); no lock, no allocation. */
int LiveHost::scopePoll(thunder_live_scope* out, float* mono, int cap) {
  if (!out || cap < 0 || (cap > 0 && !mono)) return THUNDER_LIVE_E_ARG;
  uint32_t sz = 0; std::memcpy(&sz, out, sizeof sz); if (sz < 8) return THUNDER_LIVE_E_ARG;
  if (!scopeBuf_) return 0;
  const uint32_t sq = scopeSeq_.load(std::memory_order_acquire);
  if (sq == scopeTaken_) return 0;
  const int n = scopeN_.load(std::memory_order_relaxed);
  if (n < 1 || n > THUNDER_LIVE_SCOPE_MAX_FRAMES) return 0;
  thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o; o.sr = (int32_t)std::lround(sr_);
  int rc = 0;
  if (cap < n) { o.frames = n; rc = THUNDER_LIVE_E_LIMIT; }
  else {
    const uint64_t mask = THUNDER_LIVE_SCOPE_RING - 1;
    for (int attempt = 0; attempt < 3 && rc == 0; attempt++) {
      const uint64_t w1 = scopeW_.load(std::memory_order_acquire);
      const int64_t base = scopeBase_.load(std::memory_order_relaxed);
      const uint64_t start = w1 - (uint64_t)n;   // (w1 < n: wraps to the zeroed tail of the ring: the engine has not run that long)
      for (int i = 0; i < n; i++) mono[i] = scopeBuf_[(start + (uint64_t)i) & mask].load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      const uint64_t w2 = scopeW_.load(std::memory_order_relaxed);
      if (w2 - w1 + (uint64_t)n + (uint64_t)kLiveQuantum <= (uint64_t)THUNDER_LIVE_SCOPE_RING) {   // the oldest sample read was not yet overwritten (F1, 14 Dec: one quantum of room: the writer may already be storing the quantum after w2, which is not in the count yet)
        o.frames = n; o.f = base + (int64_t)w1 + offPub_.load(std::memory_order_relaxed); rc = 1;
      } else scopeLapped_++;
    }
    if (rc == 1) { scopeTaken_ = sq; o.seq = ++scopeDelivered_; }
  }
  o.lapped = scopeLapped_;
  std::memcpy(out, &o, sz < sizeof o ? sz : sizeof o); std::memcpy(out, &o.size, 4);
  return rc;
}

// =========================================================================================================================================================================================================
// n1/track-analysers: PER-TRACK SCOPE TAPS (live.h section 11b; docs/port/SCOPE-TAP.md)
// =========================================================================================================================================================================================================
/* CONTROL. The slot is chosen here (the slot table is the control side's), so E_LIMIT is answered at once; the audio side only obeys the command. */
int LiveHost::trackScopeSet(const thunder_live_tscope_spec& sp) {
  if (!tsBuf_) return THUNDER_LIVE_E_STATE;
  if (sp.on != 0 && sp.on != 1) return THUNDER_LIVE_E_ARG;
  if (sp.track < 0 || sp.track >= THUNDER_LIVE_TRACKS) return THUNDER_LIVE_E_ARG;
  if (!finite(sp.hz) || sp.hz < 0 || sp.hz > 30 || sp.reserved != 0) return THUNDER_LIVE_E_ARG;
  if (sp.frames != 0 && (sp.frames < THUNDER_LIVE_SCOPE_MIN_FRAMES || sp.frames > THUNDER_LIVE_TSCOPE_MAX_FRAMES)) return THUNDER_LIVE_E_ARG;
  std::lock_guard<std::mutex> lk(tsMu_);
  int slot = -1, freeSlot = -1;
  for (int i = 0; i < THUNDER_LIVE_TSCOPE_SLOTS; i++) { if (tsTrack_[i] == sp.track) slot = i; else if (tsTrack_[i] < 0 && freeSlot < 0) freeSlot = i; }
  if (sp.on == 0 && slot < 0) return THUNDER_LIVE_OK;   // not watched: nothing to end
  if (sp.on != 0 && slot < 0) { if (freeSlot < 0) return THUNDER_LIVE_E_LIMIT; slot = freeSlot; }
  LiveCmd c; c.type = LiveCmdType::TrackScopeSet; c.i0 = slot; c.i1 = sp.frames == 0 ? 512 : sp.frames; c.i2 = sp.on ? sp.track : -1;
  c.x = sp.hz == 0 ? 20.0 : (sp.hz < 1 ? 1.0 : sp.hz);
  const int rc = push(c);
  if (rc == THUNDER_LIVE_OK) tsTrack_[slot] = sp.on ? sp.track : -1;
  return rc;
}
/* AUDIO, step 1. A slot that comes on, changes track or changes length starts from a zeroed ring (8192 stores, once). */
void LiveHost::applyTrackScopeSet(const LiveCmd& c) {
  if (!tsBuf_ || c.i0 < 0 || c.i0 >= THUNDER_LIVE_TSCOPE_SLOTS) return;
  TScope& s = ts_[c.i0];
  if (c.i2 >= 0 && c.i2 < THUNDER_LIVE_TRACKS) {
    std::atomic<float>* ring = tsBuf_.get() + (size_t)c.i0 * THUNDER_LIVE_TSCOPE_RING;
    if (!s.on || s.track != c.i2 || c.i1 != s.n.load(std::memory_order_relaxed)) {
      s.trk.store(-1, std::memory_order_relaxed);   // the consumer drops a window it reads while the ring is remade
      for (int i = 0; i < THUNDER_LIVE_TSCOPE_RING; i++) ring[i].store(0.f, std::memory_order_relaxed);
      s.nextAt = 0;
    }
    s.n.store(c.i1, std::memory_order_relaxed); s.hz = c.x; s.track = c.i2; s.on = true; s.trk.store(c.i2, std::memory_order_release);
  } else { s.on = false; s.track = -1; s.trk.store(-1, std::memory_order_release); }
  bool any = false; for (int i = 0; i < THUNDER_LIVE_TSCOPE_SLOTS; i++) any = any || ts_[i].on;
  tsActive_ = any;
}
/* AUDIO, the end of step 8, only while a slot is on. Mixer::postL / postR of the track (what meters_feed reads), (L + R) * 0.5 as the meters' downmix. */
void LiveHost::trackScopeTaps(int64_t qStart) {
  const uint64_t mask = THUNDER_LIVE_TSCOPE_RING - 1; const int64_t qEnd = qStart + kLiveQuantum;
  for (int k = 0; k < THUNDER_LIVE_TSCOPE_SLOTS; k++) {
    TScope& s = ts_[k]; if (!s.on) continue;
    const float* l = mix_->postL(s.track); const float* r = mix_->postR(s.track);
    std::atomic<float>* ring = tsBuf_.get() + (size_t)k * THUNDER_LIVE_TSCOPE_RING; uint64_t w = s.wa;
    for (int i = 0; i < kLiveQuantum; i++) { float m = (l[i] + r[i]) * 0.5f; if (!(m > -1e6f && m < 1e6f)) m = 0.f; ring[(w + (uint64_t)i) & mask].store(m, std::memory_order_relaxed); }
    w += (uint64_t)kLiveQuantum; s.wa = w;
    s.base.store(qEnd - (int64_t)w, std::memory_order_relaxed);
    s.w.store(w, std::memory_order_release);
    if (qEnd >= s.nextAt) { s.nextAt = qEnd + (int64_t)std::llround(sr_ / s.hz); s.seq.fetch_add(1, std::memory_order_release); }
  }
}
/* CONSUMER (one thread). The next slot, in turn, with a window ready. Same lapped check as scopePoll, plus: a slot whose track changed while it was read gives nothing. */
int LiveHost::trackScopePoll(thunder_live_tscope* out, float* mono, int cap) {
  if (!out || cap < 0 || (cap > 0 && !mono)) return THUNDER_LIVE_E_ARG;
  uint32_t sz = 0; std::memcpy(&sz, out, sizeof sz); if (sz < 8) return THUNDER_LIVE_E_ARG;
  if (!tsBuf_) return 0;
  for (int j = 0; j < THUNDER_LIVE_TSCOPE_SLOTS; j++) {
    const int k = (tsRr_ + j) % THUNDER_LIVE_TSCOPE_SLOTS; TScope& s = ts_[k];
    const int tr = s.trk.load(std::memory_order_acquire); if (tr < 0) continue;
    const uint32_t sq = s.seq.load(std::memory_order_acquire); if (sq == s.taken) continue;
    const int n = s.n.load(std::memory_order_relaxed); if (n < 1 || n > THUNDER_LIVE_TSCOPE_MAX_FRAMES) continue;
    thunder_live_tscope o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o; o.sr = (int32_t)std::lround(sr_); o.track = tr;
    int rc = 0;
    if (cap < n) { o.frames = n; rc = THUNDER_LIVE_E_LIMIT; }
    else {
      const uint64_t mask = THUNDER_LIVE_TSCOPE_RING - 1; const std::atomic<float>* ring = tsBuf_.get() + (size_t)k * THUNDER_LIVE_TSCOPE_RING;
      for (int attempt = 0; attempt < 3 && rc == 0; attempt++) {
        const uint64_t w1 = s.w.load(std::memory_order_acquire); const int64_t base = s.base.load(std::memory_order_relaxed);
        const uint64_t start = w1 - (uint64_t)n;
        for (int i = 0; i < n; i++) mono[i] = ring[(start + (uint64_t)i) & mask].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint64_t w2 = s.w.load(std::memory_order_relaxed);
        if (s.trk.load(std::memory_order_relaxed) != tr) break;   // re-made under us: drop it
        if (w2 - w1 + (uint64_t)n + (uint64_t)kLiveQuantum <= (uint64_t)THUNDER_LIVE_TSCOPE_RING) { /* F1, 14 Dec: one quantum of room, as scopePoll */ o.frames = n; o.f = base + (int64_t)w1 + offPub_.load(std::memory_order_relaxed); rc = 1; }
        else s.lapped++;
      }
      if (rc == 1) { s.taken = sq; o.seq = ++s.delivered; }
      else if (s.trk.load(std::memory_order_relaxed) != tr) continue;
    }
    o.lapped = s.lapped; tsRr_ = (k + 1) % THUNDER_LIVE_TSCOPE_SLOTS;
    std::memcpy(out, &o, sz < sizeof o ? sz : sizeof o); std::memcpy(out, &o.size, 4);
    return rc;   // (a window of 3 failed attempts: rc 0, the next call tries the next slot)
  }
  return 0;
}

// ML, CONSUMER (one thread). Takes the middle frame of the next subscription that has one; hands it out only if it belongs to the watching in force. The first frame of a watching moves the feeds' read counts to where it began.
int LiveHost::fxTelPoll(thunder_live_fx_tel* out, float* t, int tcap, float* rings, int rcap) {
  if (!out || tcap < 0 || rcap < 0 || (tcap > 0 && !t) || (rcap > 0 && !rings)) return THUNDER_LIVE_E_ARG;
  uint32_t sz = 0; std::memcpy(&sz, out, sizeof sz); if (sz < 8) return THUNDER_LIVE_E_ARG;
  if (!telSubs_) return THUNDER_LIVE_E_STATE;
  for (int j = 0; j < kFxTelSubs; j++) {
    const int i = (int)((telCursor_ + (uint32_t)j) % (uint32_t)kFxTelSubs); FxTelSub& S = telSubs_[i];
    const uint32_t g = S.gen.load(std::memory_order_acquire); if (!g) continue;
    if (!(S.mid.load(std::memory_order_acquire) & 4u)) continue;
    S.front = S.mid.exchange(S.front, std::memory_order_acq_rel) & 3u;
    const FxTelFrame& F = S.buf[S.front];
    if (F.gen != g) continue;   // made for an earlier watching of this subscription
    if (S.cgen != g) { S.cgen = g; for (int k = 0; k < kFxTelRings; k++) S.fr[k].store(F.ringFrom[k], std::memory_order_release); }
    thunder_live_fx_tel o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o;
    o.track = F.track; o.slot = F.slot; o.pump_type = F.pt; o.seq = F.seq; o.lat = F.lat; o.n_rings = F.nRings; o.ring_lost = F.lost; o.sr = sr_;
    o.n_t = F.len < tcap ? F.len : tcap; if (o.n_t > 0) std::memcpy(t, F.t, sizeof(float) * (size_t)o.n_t);
    int used = 0;
    for (int k = 0; k < kFxTelRings; k++) {
      o.ring_pos[k] = F.ringPos[k];
      const uint32_t r = S.fr[k].load(std::memory_order_relaxed), w = F.ringW[k];
      uint32_t n = w - r; if (n > kFxTelFifo) n = 0;   // (never: the writer keeps w - r within the FIFO)
      uint32_t take = n; if (take > (uint32_t)(rcap - used)) take = (uint32_t)(rcap - used);
      for (uint32_t q = 0; q < take; q++) rings[used + (int)q] = S.fifo[k][(w - take + q) & (kFxTelFifo - 1)];
      used += (int)take; o.ring_n[k] = (int32_t)take;
      if (n) S.fr[k].store(w, std::memory_order_release);
    }
    if (S.gen.load(std::memory_order_acquire) != g) continue;   // re-watched while the rings were copied: the new watching's first report may have overwritten those samples (its first frame resets the read counts anyway); drop this one (only t / rings scratch was written)
    std::memcpy(out, &o, sz < sizeof o ? sz : sizeof o); if (sz >= 4) std::memcpy(out, &o.size, 4);
    telCursor_ = (uint32_t)(i + 1);
    return 1;
  }
  return 0;
}
// n1/chains-readouts, CONTROL (live.h section 11). A re-sent identical request changes nothing; any change is a new watching (a new generation: the consumer never gets a frame of the old one). The generation is published
// before the command, as fx_tel_on does, so the first frame of the new watching is already welcome; a refused push puts the old one back.
int LiveHost::chainsTel(int on, int track, double rate_hz) {
  if (!(flags_ & THUNDER_LIVE_F_CHAINS) || !chains_ || !chTel_) return THUNDER_LIVE_E_STATE;
  if ((on != 0 && on != 1) || track < -1 || track > 31 || !finite(rate_hz) || rate_hz < 0 || rate_hz > 30) return THUNDER_LIVE_E_ARG;
  const double hz = rate_hz == 0 ? 16.0 : rate_hz < 1 ? 1.0 : rate_hz;   // (never a rate so small that sr / hz overflows llround on the audio thread)
  if (!on) {
    if (!chTelCtlOn_) return THUNDER_LIVE_OK;
    LiveCmd cm; cm.type = LiveCmdType::ChainsTel; cm.at = -1; cm.i0 = -1; cm.x = 16; cm.i64a = 0;
    const uint32_t old = chTel_->gen.load(std::memory_order_relaxed); chTel_->gen.store(0, std::memory_order_release);
    const int rc = push(cm); if (rc) { chTel_->gen.store(old, std::memory_order_release); return rc; }
    chTelCtlOn_ = false; return THUNDER_LIVE_OK;
  }
  if (chTelCtlOn_ && chTelCtlTrack_ == track && chTelCtlHz_ == hz) return THUNDER_LIVE_OK;
  uint32_t g = ++chTelGenNext_; if (!g) g = ++chTelGenNext_;
  LiveCmd cm; cm.type = LiveCmdType::ChainsTel; cm.at = -1; cm.i0 = track; cm.x = hz; cm.i64a = (int64_t)g;
  const uint32_t old = chTel_->gen.load(std::memory_order_relaxed); chTel_->gen.store(g, std::memory_order_release);
  const int rc = push(cm); if (rc) { chTel_->gen.store(old, std::memory_order_release); return rc; }
  chTelCtlOn_ = true; chTelCtlTrack_ = track; chTelCtlHz_ = hz; return THUNDER_LIVE_OK;
}
// CONSUMER (one thread). The newest unread frame of the watching in force, copied (the used part of each array).
int LiveHost::chainsTelPoll(thunder_live_chtel_frame* out) {
  if (!out) return THUNDER_LIVE_E_ARG;
  uint32_t sz = 0; std::memcpy(&sz, out, sizeof sz); if (sz != (uint32_t)sizeof(thunder_live_chtel_frame)) return THUNDER_LIVE_E_ARG;
  if (!chTel_) return THUNDER_LIVE_E_STATE;
  ChainsTelBank& B = *chTel_;
  const uint32_t g = B.gen.load(std::memory_order_acquire); if (!g) return 0;
  if (!(B.mid.load(std::memory_order_acquire) & 4u)) return 0;
  B.front = B.mid.exchange(B.front, std::memory_order_acq_rel) & 3u;
  const thunder_live_chtel_frame& F = B.buf[B.front];
  if (B.bufGen[B.front] != g) return 0;   // made for an earlier watching
  std::memcpy(out, &F, offsetof(thunder_live_chtel_frame, mods));
  if (F.n_mods > 0) std::memcpy(out->mods, F.mods, sizeof(F.mods[0]) * (size_t)F.n_mods);
  if (F.n_pars > 0) std::memcpy(out->pars, F.pars, sizeof(F.pars[0]) * (size_t)F.n_pars);
  if (F.n_shows > 0) std::memcpy(out->shows, F.shows, sizeof(F.shows[0]) * (size_t)F.n_shows);
  if (F.n_jacks > 0) std::memcpy(out->jacks, F.jacks, sizeof(F.jacks[0]) * (size_t)F.n_jacks);
  out->n_scopes = F.n_scopes; out->scopes_pad = 0; if (F.n_scopes > 0) std::memcpy(out->scopes, F.scopes, sizeof(F.scopes[0]) * (size_t)F.n_scopes);   // n1/chains-scope
  out->size = sz;
  if (B.gen.load(std::memory_order_acquire) != g) return 0;   // re-watched meanwhile: drop this one
  return 1;
}
int LiveHost::masterConfig(const uint8_t* mst, size_t n, bool safety) {
  if (!(flags_ & THUNDER_LIVE_F_MASTER) || !mchain_) return THUNDER_LIVE_E_STATE;
  collect();
  LiveMasterMsg* m = new (std::nothrow) LiveMasterMsg(); if (!m) return THUNDER_LIVE_E_MEMORY;
  try {
    if (!mst || n == 0) m->cfg = master_chain_fresh(safety);
    else { JsonDoc doc; JsonError je; if (!doc.parse(reinterpret_cast<const char*>(mst), n, &je)) { delete m; return THUNDER_LIVE_E_ARG; } m->cfg = master_chain_from_song(doc.root(), safety); }   // (a document that is not an object gives freshMst, as the page's normMst)
  } catch (...) { delete m; return THUNDER_LIVE_E_MEMORY; }
  m->ord = ++cfgOrd_;
  if (!masterSlot_.publish(m)) { delete m; cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  return THUNDER_LIVE_OK;
}
// =========================================================================================================================================================================================================
// CONTROL: chains (C2)
// =========================================================================================================================================================================================================
// R3: what a play / a publish has to do, against chainsSong_ (the song whose patch and CHN flags the audio side has, or will have once what is in flight lands), chainsBus_ and chainsFeed_:
//   (a) no nodes ever planned, chains_feed(S) == 0, busSame ....... nothing            (b) Same, busSame ....... nothing
//   (c) Params, busSame ............................................. the param records (no plan)
//   (d) Same / Params, !busSame ..................................... a KEEP-PATCH plan (the nodes keep their patch and state; fresh ones load S's) + the param records
//   (e) Structural (or the first plan) ................................ a full plan (existing nodes: preparePatch + swap)
// busSame = bus_plan(S) equals chainsBus_ && chains_feed(S) == chainsFeed_ && the CHN flags equal. This call changes NOTHING of the host's own state: chainsFinish() moves chainsSong_ and the rest forward once the call can no longer fail.
// A param record that does not fit its fixed fields (id 47 / name 31 bytes + NUL), or a diff of more records than the ring holds, is a Structural change (a full plan carries every value).
// A plan the host refuses whole (the engine refused the patch, over budget) comes back noop: NOT an error: the call succeeds, nothing moves, nothing is sent (the song plays with the chains it had; the next call tries again).
// ONE plan in flight (R5): plan() returns null with busyRefused moved: E_BUSY, cmd_busy + 1, nothing changed. Null otherwise: E_MEMORY. On any non-zero return `w` owns nothing.
int LiveHost::chainsDecide(const std::shared_ptr<const Song>& S, ChainsWork& w) {
  try {
    const Song& s = *S;
    w.song = S; w.bus = bus_plan(s.chainPatch, s.chainOn); w.feed = chains_feed(s.chainPatch, s.chainOn);
    bool onSame = true; if (chainsPlanned_) for (int t = 0; t < kSongNT; t++) if ((chainsSong_ ? chainsSong_->chainOn[t] : false) != s.chainOn[t]) { onSame = false; break; }   // (no node was ever planned: the CHN flags matter only through chains_feed / the bus plan, compared below; so a song with no chains never makes a plan, L4b)
    // V4: a song whose bpm / lpb / ticks differ from the one the nodes were planned for is NOT "same" while nodes exist: a (keep-patch) plan carries the transport (newSong_), as the page's chainsTempo does on a tempo / TICKS / LPB edit
    const bool trSame = !chainsPlanned_ || (chainsSong_ && chainsSong_->bpm == s.bpm && chainsSong_->lpb == s.lpb && chainsSong_->ticks == s.ticks);
    const bool busSame = onSame && trSame && w.feed == chainsFeed_ && bus_plan_equal(w.bus, chainsBus_);
    ChainsDiff d = chains_diff(chainsSong_ ? chainsSong_->chainPatch : Json(), s.chainPatch);
    if (d.kind != ChainsDiffKind::Structural && chEditAll_) d.kind = ChainsDiffKind::Structural;   // V2: more than 256 distinct edited params since the last move: a full plan carries every value
    std::vector<LiveChainParam> recs;
    if (d.kind != ChainsDiffKind::Structural) {
      // V2: every (id, name) chain_edit sent since chainsSong_ last moved is put back to the NEW song's value unless the diff already holds it (the shell may publish a song that does not carry the edit: the audio side must end up with the song's values)
      if (!chEdited_.empty()) {
        const Json mods = s.chainPatch.arr("modules");
        for (const auto& pr : chEdited_) {
          bool have = false; for (const ChainsParamOp& op : d.params) if (op.id == pr.first && op.name == pr.second) { have = true; break; }
          if (have) continue;
          for (size_t k = 0; k < mods.size(); k++) {
            const Json m = mods.at(k); if (!m.isObj() || m.str("id") != pr.first) continue;
            const Json v = m.get("params").get(pr.second);
            if (v.isNum() && std::isfinite(v.asNum())) { ChainsParamOp op; op.id = pr.first; op.name = pr.second; op.v = v.asNum(); d.params.push_back(std::move(op)); }
            break;
          }
        }
        if (!d.params.empty()) d.kind = ChainsDiffKind::Params;
      }
      if (d.kind == ChainsDiffKind::Params) {
        if (d.params.size() > kLiveChainRing) d.kind = ChainsDiffKind::Structural;
        else for (const ChainsParamOp& op : d.params) {
          if (op.id.size() >= sizeof(LiveChainParam::id) || op.name.size() >= sizeof(LiveChainParam::name) || !std::isfinite(op.v)) { d.kind = ChainsDiffKind::Structural; break; }
          LiveChainParam r; std::memset(&r, 0, sizeof r); std::memcpy(r.id, op.id.data(), op.id.size()); std::memcpy(r.name, op.name.data(), op.name.size()); r.v = op.v; recs.push_back(r);
        }
      }
    }
    if (d.kind == ChainsDiffKind::Structural) recs.clear();
    w.move = true;
    if ((!chainsPlanned_ && w.feed == 0 && busSame) || (d.kind == ChainsDiffKind::Same && busSame)) return THUNDER_LIVE_OK;                        // (a), (b)
    if (recs.size() > chainParams_.space()) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); w.move = false; return THUNDER_LIVE_E_BUSY; }   // the edit ring has no room (nothing made yet)
    if (d.kind == ChainsDiffKind::Params && busSame) { w.params = std::move(recs); return THUNDER_LIVE_OK; }                                      // (c)
    ChainsSongTransport tp; tp.tempo = s.bpm; tp.lpb = s.lpb ? s.lpb : 4; tp.ticks = s.ticks ? s.ticks : 6;   // pass(): S.bpm, S.lpb || 4, S.ticks || 6
    const uint64_t busy0 = chains_->ctlStats().busyRefused;
    ChainsPlan* p = chains_->plan(s.chainPatch, s.chainOn, 0xFFFFFFFFu, tp, d.kind != ChainsDiffKind::Structural);   // (d) keep-patch / (e) full; every track is heard (R2)
    w.move = false;
    if (!p) {
      if (chains_->ctlStats().busyRefused != busy0) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }   // a plan is still in flight: the shell retries after the next callback
      return THUNDER_LIVE_E_MEMORY;
    }
    if (p->noop()) { delete p; return THUNDER_LIVE_OK; }   // refused whole (counted by the host): the call succeeds, nothing moves; a noop plan needs no settle
    w.plan = p; w.hasPlan = true; w.full = p->full(); w.nodeMask = p->nodeMask(); w.params = std::move(recs); w.move = true;
    return THUNDER_LIVE_OK;
  } catch (...) { chainsAbandon(w); return THUNDER_LIVE_E_MEMORY; }
}
void LiveHost::chainsAbandon(ChainsWork& w) {
  if (w.plan) { chains_->settle(w.plan); delete w.plan; w.plan = nullptr; }   // uncommitted: the control view stays; deleting frees what the plan made
  w.hasPlan = false; w.params.clear(); w.move = false;
}
// Cannot fail: the command ring's slot and the edit ring's room were checked, and this thread is the only producer of both.
void LiveHost::chainsFinish(ChainsWork& w, bool asCommand) {
  if (w.plan && asCommand) { LiveCmd c; c.type = LiveCmdType::ChainsCommit; c.at = THUNDER_LIVE_NOW; c.p = w.plan; const bool ok = cmds_.push(c); assert(ok); (void)ok; w.plan = nullptr; }
  if (w.hasPlan) { chPlans_.fetch_add(1, std::memory_order_relaxed); if (w.nodeMask) chainsPlanned_ = true; if (w.full) chFullSeq_++; }   // V3a: counted BEFORE the records below are stamped
  for (LiveChainParam r : w.params) { r.gen = chFullSeq_; const bool ok = chainParams_.push(r); assert(ok); (void)ok; }
  if (w.move) { chainsSong_ = w.song; chainsBus_ = w.bus; chainsFeed_ = w.feed; chEdited_.clear(); chEditAll_ = false; }   // V2: the edits are now part of what the song says (resent by the decision that moved)
  w.params.clear(); refreshCtl();
}

int LiveHost::chainEdit(const uint8_t* ops, size_t n, int64_t at) {
  if (!chains_ || !chainsSong_) return THUNDER_LIVE_E_STATE;
  if (at != THUNDER_LIVE_NOW) return THUNDER_LIVE_E_ARG;
  if (n > (size_t)1 << 20) return THUNDER_LIVE_E_LIMIT;
  if (!ops) return THUNDER_LIVE_E_ARG;   // (n == 0 is not a JSON array either)
  std::vector<LiveChainParam> recs;
  try {
    JsonDoc doc; JsonError je;
    if (!doc.parse(reinterpret_cast<const char*>(ops), n, &je) || !doc.root().isArr()) return THUNDER_LIVE_E_ARG;
    const Json arr = doc.root(), mods = chainsSong_->chainPatch.arr("modules");
    for (size_t i = 0; i < arr.size(); i++) {
      const Json op = arr.at(i);
      if (!op.isObj() || op.str("op") != "param" || !op.get("id").isStr() || !op.get("name").isStr() || !op.get("value").isNum() || !std::isfinite(op.get("value").asNum())) return THUNDER_LIVE_E_ARG;
      const std::string_view id = op.str("id"), name = op.str("name");
      if (id.size() >= sizeof(LiveChainParam::id) || name.size() >= sizeof(LiveChainParam::name)) return THUNDER_LIVE_E_LIMIT;   // not representable in a record
      bool found = false;   // the id must be a module of the playing patch, and not one whose parameters move the bus plan or the sources
      for (size_t k = 0; k < mods.size() && !found; k++) {
        const Json m = mods.at(k); if (!m.isObj() || m.str("id") != id) continue;
        const std::string_view ty = m.str("type");
        if (ty == "trackIn" || ty == "chainOut" || ty == "scin" || ty == "scout") return THUNDER_LIVE_E_ARG;
        if ((ty == "send" || ty == "recv") && name == "lab") return THUNDER_LIVE_E_ARG;   // a label is another cable set: structural (cdiff.cpp, ChainsLive::apply); the shell publishes the patch, never compiled on the audio thread
        found = true;
      }
      if (!found) return THUNDER_LIVE_E_ARG;
      LiveChainParam r; std::memset(&r, 0, sizeof r); std::memcpy(r.id, id.data(), id.size()); std::memcpy(r.name, name.data(), name.size()); r.v = op.get("value").asNum(); recs.push_back(r);
    }
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  if (recs.size() > kLiveChainRing) return THUNDER_LIVE_E_LIMIT;   // more than the ring can ever hold
  if (recs.size() > chainParams_.space()) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  try {   // V2: remembered (the room for the vector is made BEFORE anything is pushed: a failure here changes nothing)
    std::vector<std::pair<std::string, std::string>> add;
    for (const LiveChainParam& r : recs) {
      bool have = false; for (const auto& pr : chEdited_) if (pr.first == r.id && pr.second == r.name) { have = true; break; }
      for (const auto& pr : add) if (pr.first == r.id && pr.second == r.name) { have = true; break; }
      if (!have) add.emplace_back(std::string(r.id), std::string(r.name));
    }
    if (!chEditAll_ && chEdited_.size() + add.size() > 256) chEditAll_ = true;
    else if (!chEditAll_) { chEdited_.reserve(chEdited_.size() + add.size()); for (auto& pr : add) chEdited_.push_back(std::move(pr)); }
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  for (LiveChainParam r : recs) { r.gen = chFullSeq_; const bool ok = chainParams_.push(r); assert(ok); (void)ok; }
  return THUNDER_LIVE_OK;
}
int LiveHost::midiLead(double seconds) {
  if (!midi_) return THUNDER_LIVE_E_STATE;
  if (!finite(seconds) || seconds < 0.005 || seconds > 1.2) return THUNDER_LIVE_E_ARG;   // (the scheduler's own range, midi.h: judged here too so that the answer is the live one)
  const int r = thunder_midi_set_lead(midi_, seconds);
  if (r == THUNDER_MIDI_E_BUSY) { cmdBusy_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  return r == THUNDER_MIDI_OK ? THUNDER_LIVE_OK : r == THUNDER_MIDI_E_ARG ? THUNDER_LIVE_E_ARG : THUNDER_LIVE_E_INTERNAL;
}
int64_t LiveHost::midiDrain(thunder_midi_msg* out, int64_t cap) {
  if (!midi_) return THUNDER_LIVE_E_STATE;
  const int64_t r = thunder_midi_drain(midi_, out, cap);
  return r >= 0 ? r : r == THUNDER_MIDI_E_ARG ? THUNDER_LIVE_E_ARG : THUNDER_LIVE_E_INTERNAL;
}
int LiveHost::meters(double rateHz) {
  if (!(flags_ & THUNDER_LIVE_F_METERS) || !meterBank_) return THUNDER_LIVE_E_STATE;
  if (!finite(rateHz) || rateHz < 0 || rateHz > 30) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::Meters; c.x = rateHz; return push(c);   // applied at the top of the next quantum
}
/* NC */ int LiveHost::metro(const thunder_live_metro_spec& sp) {   // CONTROL
  if (sp.mode > 1 || !finite(sp.level) || sp.level < 0.f || sp.level > 1.f || sp.accent_every > 64) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::Metro; c.i0 = (int32_t)sp.mode; c.x = (double)sp.level; c.i1 = (int32_t)sp.accent_every;
  return push(c);   // applied at the top of the next quantum; a full ring is E_BUSY and nothing changed
}
/* M1 */ int LiveHost::metersSet(const thunder_live_meters_spec& sp) {   // CONTROL
  if (!(flags_ & THUNDER_LIVE_F_METERS) || !meterBank_) return THUNDER_LIVE_E_STATE;
  if (sp.chains_tracks >> 32) return THUNDER_LIVE_E_ARG;   // M3: bit t 0..31
  const uint32_t known = THUNDER_LIVE_MK_FXLVL | THUNDER_LIVE_MK_FXDYN | THUNDER_LIVE_MK_CHLVL | THUNDER_LIVE_MK_MASTERM | THUNDER_LIVE_MK_NOTES;
  if ((sp.kinds & ~known) != 0 || (sp.fx_tracks >> (THUNDER_LIVE_MASTER + 1)) != 0) return THUNDER_LIVE_E_ARG;
  if (!finite(sp.rate_hz) || sp.rate_hz < 0 || sp.rate_hz > 30 || !finite(sp.chains_hz) || sp.chains_hz < 0 || sp.chains_hz > 30) return THUNDER_LIVE_E_ARG;
  LiveCmd c; c.type = LiveCmdType::MetersSet; c.x = sp.rate_hz; c.y = (sp.chains_hz > 0 && sp.chains_hz < 1) ? 1.0 : sp.chains_hz /* lead's read: never a rate so small that sr / hz overflows llround on the audio thread */; c.i0 = (int32_t)sp.kinds; c.i64a = (int64_t)sp.fx_tracks; c.i1 = (int32_t)(uint32_t)sp.chains_tracks;
  return push(c);   // applied at the top of the next quantum; a full ring is E_BUSY and nothing changed
}

// =========================================================================================================================================================================================================
// CONTROL: events, stats, test
// =========================================================================================================================================================================================================
// poll(): the next whole records of the two rings in `seq` order (live.h, EVENTS). One consumer thread.
int LiveHost::poll(void* buf, int cap) {
  if (!buf || cap < 0) return THUNDER_LIVE_E_ARG;
  uint8_t* out = static_cast<uint8_t*>(buf); int w = 0;
  for (;;) {
    // STRICTLY in seq order (verify-283 F2). The two ring heads are not one atomic view, so: load the critical head, the ordinary head, the critical head again, and accept the view only when the critical head did not
    // move. Any record posted before one we saw is then in the view: a critical record older than an ordinary one seen was published before it, so the second critical load (after the ordinary acquire) has it
    // (and equals the first, or we retry); an ordinary record older than a critical one seen was published before it, and the ordinary load came after the first critical acquire.
    uint32_t ch = 0, rh = 0; const uint32_t ct = evCrit_.tail.load(std::memory_order_relaxed), rt = evRing_.tail.load(std::memory_order_relaxed);
    for (int tries = 0; tries < 16; tries++) {
      ch = evCrit_.head.load(std::memory_order_acquire); rh = evRing_.head.load(std::memory_order_acquire);
      if (evCrit_.head.load(std::memory_order_acquire) == ch) break;
    }
    const bool hc = ct != ch, hr = rt != rh;
    if (!hc && !hr) break;
    const LiveEvSlot* sc = hc ? &evCrit_.buf[ct & 63u] : nullptr;
    const LiveEvSlot* sr = hr ? &evRing_.buf[rt & (kLiveEvRing - 1)] : nullptr;
    uint32_t qc = 0, qr = 0;
    if (sc) std::memcpy(&qc, sc->data + offsetof(thunder_live_ev_head, seq), 4);
    if (sr) std::memcpy(&qr, sr->data + offsetof(thunder_live_ev_head, seq), 4);
    const bool takeCrit = sc && (!sr || (int32_t)(qc - qr) < 0);   // (a wrap-safe compare of two seq numbers)
    const LiveEvSlot* s = takeCrit ? sc : sr;
    if (w + (int)s->bytes > cap) { if (w == 0) return THUNDER_LIVE_E_ARG; break; }   // too small for the next record: it stays queued
    std::memcpy(out + w, s->data, s->bytes); w += s->bytes;
    if (takeCrit) { LiveEvSlot tmp; evCrit_.pop(tmp); } else { LiveEvSlot tmp; evRing_.pop(tmp); }
  }
  return w;
}

int LiveHost::dumpStep(char* json, int cap) {
  if (!dumpHeads_ || !json || cap < 0) return THUNDER_LIVE_E_STATE;
  Spsc<LiveDumpHead, 1024>& R = *dumpHeads_;
  const uint32_t t = R.tail.load(std::memory_order_relaxed);
  if (t == R.head.load(std::memory_order_acquire)) return 0;
  const LiveDumpHead& h = R.buf[t & 1023u];
  std::string o;
  try {
    o = "{\"t\":"; liveplain::num(o, h.t); o += ",\"bpm0\":"; liveplain::num(o, h.bpm0); o += ",\"tks\":"; liveplain::num(o, h.tks); o += ",\"evs\":[";
    const uint64_t start = h.validMask;   // (the head's `validMask` field carries the first event's index in the circular event array)
    for (int i = 0; i < h.n; i++) { if (i) o += ','; liveplain::event(o, dumpEvs_[(size_t)((start + (uint64_t)i) % dumpEvCap_)]); }
    // P2 addition to the line live.h describes: the Seq's clock after the step, as the live-clock goldens hash it (tools/seq-golden.mjs "clk"); a reader that does not know it ignores the member
    o += "],\"clk\":{\"time\":"; liveplain::num(o, h.cTime); o += ",\"base\":"; liveplain::num(o, h.cBase); o += ",\"bt\":"; liveplain::num(o, h.cBt); o += ",\"btT\":"; liveplain::num(o, h.cBtT); o += ",\"bpm\":"; liveplain::num(o, h.cBpm); o += "}}";
  } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  if ((int)o.size() + 1 > cap) return -((int)o.size() + 1);   // the step stays
  std::memcpy(json, o.data(), o.size()); json[o.size()] = 0;
  const int len = (int)o.size();
  dumpTail_.store(h.validMask + (uint64_t)h.n, std::memory_order_release);   // the events are the audio side's to overwrite again
  LiveDumpHead tmp; R.pop(tmp);
  return len;
}

bool LiveHost::statsGet(thunder_live_stats* out) const {
  if (!out || out->size < sizeof(uint32_t)) return false;
  auto P = [&](int i) { return pub_[i].load(std::memory_order_relaxed); };
  thunder_live_stats s; std::memset(&s, 0, sizeof s);
  s.size = (uint32_t)sizeof s;
  s.state = state_.load(std::memory_order_acquire);
  s.frames = (int64_t)P(P_FRAMES); s.frame_origin = (int64_t)P(P_ORIGIN); s.quanta = P(P_QUANTA); s.calls = P(P_CALLS); s.steps = P(P_STEPS); s.events = P(P_EVENTS);
  s.seq_dropped = P(P_SEQDROP); s.runner_skips = P(P_SKIPS); s.cmds_applied = P(P_CMDS);
  s.pad_bytes_held = ctlPadHeld_.load(std::memory_order_relaxed); s.pad_bytes_retired = ctlPadRetired_.load(std::memory_order_relaxed); s.pad_budget = budget_;
  s.session_bytes = ctlSessionBytes_.load(std::memory_order_relaxed); s.dump_dropped = P(P_DUMPDROP);
  s.latency_frames = (int32_t)(int64_t)P(P_LATENCY); s.midi_begin_failed = (uint32_t)P(P_MIDIFAIL); s.midi_may_hang = (uint32_t)P(P_MIDIHANG); s.fx_remakes = (uint32_t)P(P_FXREMAKE); s.fx_failed_blocks = (uint32_t)P(P_FXFAIL);
  s.voices = (int32_t)P(P_VOICES); s.peak_voices = (int32_t)P(P_PEAKV);
  s.notes = (int32_t)P(P_NOTES); s.notes_played = (int32_t)P(P_NPLAYED); s.notes_late = (int32_t)P(P_NLATE); s.notes_no_pad = (int32_t)P(P_NNOPAD); s.notes_live = (int32_t)P(P_NLIVE); s.notes_sf = (int32_t)P(P_NSF);
  s.notes_var_missing = (int32_t)P(P_NVARMISS); s.notes_stretched = (int32_t)P(P_NSTRETCH); s.events_ignored = (int32_t)P(P_EVIGN);
  s.pad_buffers = ctlPadBuffers_.load(std::memory_order_relaxed); s.pad_retired = ctlPadRetiredN_.load(std::memory_order_relaxed);
  s.cmd_busy = cmdBusy_.load(std::memory_order_relaxed); s.cmd_late = (uint32_t)P(P_CMDLATE); s.evt_dropped = (uint32_t)P(P_EVTDROP); s.reanchors = (uint32_t)P(P_REANCH);
  { const uint64_t pub = songPublished_.load(std::memory_order_acquire), ad = P(P_SONGADOPT); s.song_pending = pub > ad ? (uint32_t)(pub - ad) : 0; }
  s.session_full = sessionFullFlag_.load(std::memory_order_relaxed);
  s.live_failed = (uint32_t)P(P_LIVEFAIL); s.live_late = (uint32_t)P(P_LIVELATE); s.thread_prepares = (uint32_t)P(P_PREP); s.evt_crit_dropped = (uint32_t)P(P_EVTCRIT); s.cmds_cleared = (uint32_t)P(P_CLEARED); s.cmds_no_seq = (uint32_t)P(P_NOSEQ);
  s.chains_blocks = P(P_CHBLOCKS); s.chains_failed_blocks = P(P_CHFAILED); s.chains_events = P(P_CHEVENTS); s.chains_events_dropped = P(P_CHDROPPED); s.chains_events_bad = P(P_CHBAD); s.chains_chc_no_node = P(P_CHNONODE); s.chains_feed_mismatch = P(P_CHMISMATCH);
  s.chains_nodes = (uint32_t)P(P_CHNODES); s.chains_plans = chPlans_.load(std::memory_order_relaxed); s.chains_refused = chRefused_.load(std::memory_order_relaxed); s.chains_over_budget = chOver_.load(std::memory_order_relaxed); s.chains_busy = chBusy_.load(std::memory_order_relaxed); s.chains_params_stale = (uint32_t)P(P_CHSTALE);
  s.fx_spare_adopts = (uint32_t)P(P_FXADOPT); s.fx_spare_dropped = (uint32_t)P(P_FXSPDROP);   // PS: appended (the size rule)
  s.notes_stretch_exact = (int32_t)P(P_NSTEXACT); s.notes_stretch_stale = (int32_t)P(P_NSTSTALE); s.stretch_ask_dropped = (uint32_t)P(P_STASKDROP);   // STRETCH: appended (the size rule)
  s.stretch_renders = stRenders_.load(std::memory_order_relaxed); s.stretch_refused = stRefused_.load(std::memory_order_relaxed); s.stretch_buffers = stBuffers_.load(std::memory_order_relaxed);
  s.notes_live_played = (int32_t)P(P_NLIVEPLAYED); s.live_bytes = ctlLiveBytes_.load(std::memory_order_relaxed);   // n1/live-pad-masks: appended (the size rule)
  const uint32_t n = std::min<uint32_t>(out->size, (uint32_t)sizeof s);
  const uint32_t keep = out->size; std::memcpy(out, &s, n); out->size = keep;
  return true;
}

// =========================================================================================================================================================================================================
// AUDIO: process and the quantum
// =========================================================================================================================================================================================================
int LiveHost::process(float* l, float* r, int frames, int64_t frame0, int64_t wallNs) {
  // validation: the outputs are ALWAYS written (zeros on an error)
  auto zero = [&]() { if (frames > 0 && frames <= maxBlock_) { if (l) std::memset(l, 0, (size_t)frames * sizeof(float)); if (r && r != l) std::memset(r, 0, (size_t)frames * sizeof(float)); } };
  if (!l || !r || frames < 0 || frames > maxBlock_ || frame0 < 0 || frame0 > kMaxHostFrame || (frames > 0 && l < r + frames && r < l + frames)) { zero(); return THUNDER_LIVE_E_ARG; }
  if (!pe_thread_ready()) { pe_prepare(); thread_prepares_++; }   // the one call that may allocate: this thread's Plaits / Elements workspace (live.h, create)
  calls_++; wallNs_ = wallNs;
  if (frames == 0) { publish(); return THUNDER_LIVE_OK; }        // the web's first handler: prepare only; no anchor, no quantum
  if (!anchored_) { anchored_ = true; off_ = origin_ = frame0; offPub_.store(off_, std::memory_order_relaxed); qFrame_ = 0; qRead_ = kLiveQuantum; nextClockAt_ = nextPosAt_ = nextLateAt_ = 0; }   // engine frame 0 is the first call's frame0
  else if (frame0 != nextFrame_) reanchor(frame0);               // a call that does not continue the last one (live.h, TIME)
  nextFrame_ = frame0 + frames;
  int done = 0;
  while (done < frames) {
    if (qRead_ >= kLiveQuantum) { quantum(); qRead_ = 0; }
    const int n = std::min(frames - done, kLiveQuantum - qRead_);
    std::memcpy(l + done, q_.get() + qRead_, (size_t)n * sizeof(float));
    std::memcpy(r + done, q_.get() + kLiveQuantum + qRead_, (size_t)n * sizeof(float));
    done += n; qRead_ += n;
  }
  return THUNDER_LIVE_OK;
}

// A call that does not continue the last one (forward gap, backward jump, a restarted counter): NOTHING inside the engine moves. The engine frame of the next sample to be handed out is
// qFrame_ - (samples still buffered); the host's frame0 now names it (off_), so the song continues sample for sample with no step skipped or repeated, no silence, no burst.
void LiveHost::reanchor(int64_t frame0) {
  const int64_t skipped = frame0 - nextFrame_;
  const int64_t eNext = qFrame_ - (kLiveQuantum - qRead_);   // (qRead_ == kLiveQuantum: nothing buffered: the next quantum's start)
  off_ = frame0 - eNext; origin_ = frame0;
  offPub_.store(off_, std::memory_order_relaxed);
  reanchors_++;
  thunder_live_ev_error e; std::memset(&e, 0, sizeof e);
  e.h.type = THUNDER_LIVE_EV_ERROR; e.h.f = eNext; e.where = THUNDER_LIVE_WHERE_REANCHOR; e.code = 0; e.fatal = 0;   // (post() adds off_: the record's f is frame0)
  e.value = (int32_t)std::max<int64_t>(INT32_MIN, std::min<int64_t>(INT32_MAX, skipped));
  if (reanchorRecAt_ != (int64_t)quanta_) { reanchorRecAt_ = (int64_t)quanta_; post(&e, sizeof e); }   // at most one record a quantum (a jittery counter re-anchors on every call); every one is counted
}

#ifdef THUNDER_LIVE_PROF
// F4d: a MEASURING build only (never defined in a product: configure with -DCMAKE_CXX_FLAGS=-DTHUNDER_LIVE_PROF for tests/prof_live_callback). Time per stage of the quantum, summed and the worst.
namespace { enum { PF_CMD, PF_SEQ, PF_PLAYERS, PF_MIX, PF_METERS, PF_AFTER, PF_N };
  const char* const kPfName[PF_N] = {"commands+adopt", "midi+steps", "chains begin+players", "mixer (fx, chains, master)", "meter bank", "after block"};
  double g_pfSum[PF_N], g_pfMax[PF_N]; uint64_t g_pfN;
  inline double pfNow() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
  struct PfMark { double t = pfNow(); void go() { t = pfNow(); } void lap(int i) { const double n = pfNow(), d = n - t; t = n; g_pfSum[i] += d; if (d > g_pfMax[i]) g_pfMax[i] = d; } }; }
extern "C" void thunder_live_prof_reset(void) { for (int i = 0; i < PF_N; i++) g_pfSum[i] = g_pfMax[i] = 0; g_pfN = 0; }
extern "C" void thunder_live_prof_dump(void) { if (!g_pfN) return; double tot = 0; for (int i = 0; i < PF_N; i++) tot += g_pfSum[i];
  std::printf("   per quantum (%llu quanta, mean %.1f us):\n", (unsigned long long)g_pfN, tot / (double)g_pfN);
  for (int i = 0; i < PF_N; i++) std::printf("     %-28s mean %7.1f us  max %7.1f us  %4.1f %%\n", kPfName[i], g_pfSum[i] / (double)g_pfN, g_pfMax[i], tot > 0 ? 100 * g_pfSum[i] / tot : 0.0); }
#define PF_MARK PfMark pf_
#define PF_LAP(i) pf_.lap(i)
#define PF_GO pf_.go()
#else
#define PF_MARK
#define PF_LAP(i)
#define PF_GO
#endif

void LiveHost::quantum() {
  PF_MARK;
  const int64_t qStart = qFrame_;
  const double t0 = (double)qStart / sr_;
  idleBegin(t0);   // FADE OUT WHEN IDLE: before the commands, so that a note's own quantum already has the output back
  if (thunder_test_idle_seam) thunder_test_idle_seam();   // TEST ONLY: null in the apps
  // 1. APPLY COMMANDS
  const uint32_t nChainParams = chainParams_.avail();   // C2 L1: the snapshot of the edit ring BEFORE the command loop
  const uint32_t nFxValues = fxValues_.avail();         // PP: the same snapshot for thunder_live_fx_values
  const uint32_t nFxParams = fxParams_.avail();         // P3b: the same snapshot for the effects parameters (a record pushed after a commit that the loop did not see waits for the next quantum)
  adoptLivePool();                                     // live engines: an offered pool, only while IDLE and silent (before the commands: a Play queued after it plays it)
  applyLiveParams();                                   // n1/live-params: parameter updates of live pads, heard at once
  retryStalledPlay(qStart);
  if (clearPend_) { clearPend_ = false; clearWaiting(qStart); }   // (a stalled play that started now)
  if (nHoldWait_) retryHolds();                         // ML: holds that met the pump gate closed, before the new commands (their order is kept)
  applyCommands(qStart, qStart + kLiveQuantum);
  idleInput(t0);   // FADE OUT WHEN IDLE: a command that came in after idleBegin
  if (testFxSeam_) testFxSeam_(testFxSeamUser_);   // TEST ONLY (null in a product): between the command loop and the effects drain
  applyFxParams(qStart, nFxParams);
  applyFxValues(qStart, nFxValues);                      // PP
  if (testCmdSeam_) testCmdSeam_(testCmdSeamUser_);   // TEST ONLY (null in a product)
  clockBlock(qStart);   // CLOCK FOLLOW (step 1b): the shell's clock records; tempo / stop applied here, Start / Continue latched for collect()
  linkBlock(qStart);    // n1/link-engine (step 1c, after the clock: a MIDI clock that plays us comes first): Link's tempo, a peer's start / stop, the drift nudge
  if (!stalledPlay_) applyChainParams(nChainParams);   // after the commands: a param sent after a commit meets the new patch. NOT while a play waits for its snapshot: its plan is not committed yet (a param applied now would be lost under the swap)
  // 2. ADOPT: seq_adopt, then seqGone() if the Seq was dropped, then PadsHost::beginQuantum(players, runner's Seq) every quantum
  adopt(qStart);
  dry_->live().begin(t0, runner_.seq() ? runner_.seq()->bpm() : 0);   // N3: the live pads offered before the notes just taken
  if (nDryQ_) applyDry(qStart);   // N1
  PF_LAP(PF_CMD);
  // 3. CLOCKS
  players_->setTime(t0, qStart); mix_->setTime(t0);
  // 4. MIDI BEGIN: midi_begin(t0 ...), then the Starts and Stops queued by step 1 and the ENDED timer, DIRECTLY on the scheduler (before the step loop: the Start never comes after the first step of the Seq).
  midiBegin(t0, qStart);
  // 5. STEP
  const SeqPump pr = stepLoop(t0, qStart);
  // 6. MIDI END: book the outbox, the clock, the LFOs. Engine frames only: the shell maps them to its clock with the CLOCK records.
  midiEnd(t0);
  // 7. SONG OVER, and the ENDED timer
  songEnded(t0, qStart, pr);
  PF_LAP(PF_SEQ);
  // 8. SOUND. HOOK POINT for the next units (U37 P3 effects bank, C2 chains host, the master chain): call them from render() right after players_->render and before/around mix_->render, with the ENGINE frame
  //    qStart (time t0 = qStart / sr_), never a host frame: the engine's timeline is gapless (a re-anchor changes off_ only), which is what the chains host and the effects bank rely on.
  render(t0, qStart);
  // 9. AFTER THE BLOCK (the counters first: stats.frames is the frame the NEXT quantum starts at)
  qFrame_ += kLiveQuantum; quanta_++;
  PF_GO;   // (the render laps are taken inside render())
  afterBlock(qStart);
  PF_LAP(PF_AFTER);
#ifdef THUNDER_LIVE_PROF
  g_pfN++;
#endif
}

// Step 1. Pop the ring into the waiting list (ring order); apply, in ring order, what is due in this quantum [qStart, qEnd): `at` < 0, in the past, or inside the quantum. A waiting command waits for the quantum
// that CONTAINS its `at`. A 65th waiting command (list full) is applied at once instead and counted (stats.cmd_late). live_host.h says the list is "ordered by at"; it is kept in RING order instead, which is what
// live.h's step 1 says commands are applied in (a stop at 3000 sent before a mix_set at 2950 must not be reordered): notes, departure 2.
void LiveHost::applyCommands(int64_t qStart, int64_t qEnd) {
  bool lateErr = false;
  // (a) the commands that were waiting (sent before everything in the ring now): apply the due ones in order, keep the rest in order. A stop or a play that starts CLEARS what is still waiting (clearPend_).
  int w = 0;
  for (int i = 0; i < nPend_; i++) {
    const LiveCmd p = pend_[i];
    if (p.type == LiveCmdType::FxCommit && !p.p) continue;   // already committed (and returned) by commitWaitingFx: done, not kept, not counted
    if (p.at < 0 || p.at < qEnd + off_) {
      if (p.type == LiveCmdType::FxCommit) pend_[i].p = nullptr;   // this one is being applied (from the copy `p`): commitWaitingFx, called by applyOne, must not take it a second time
      applyOne(p, qStart);
      if (clearPend_) { clearPend_ = false; for (int k = i + 1; k < nPend_; k++) pend_[w++] = pend_[k]; nPend_ = w; clearWaiting(qStart); w = 0; break; }   // what was kept and what was not yet looked at: cleared (an FxCommit among them is committed first)
    } else { if (w != i && p.type == LiveCmdType::FxCommit) pend_[i].p = nullptr; pend_[w++] = p; }   // moved down: the old slot must not stay a second live copy (commitWaitingFx walks the whole list while this loop runs)
  }
  nPend_ = w;
  // (b) the ring, in ring order: due now: applied; not due: waits; the list is full (64): applied at once instead and counted
  LiveCmd c;
  while (nDryQ_ < (int)kLiveCmdRing && cmds_.pop(c)) {   // (N1: a quantum takes at most a ring's worth of dry commands; the rest waits for the next)
    if (c.type == LiveCmdType::DryOn || c.type == LiveCmdType::DryOff || c.type == LiveCmdType::PlayerClipSet || c.type == LiveCmdType::PlayerOn || c.type == LiveCmdType::PlayerOff) {   // N1: after step 2, so a note finds the pads published before it was sent; a timed one is booked in its voice, not in pend_ (a stop leaves it)
      dryQ_[nDryQ_++] = c; continue;
    }
    if (c.at < 0 || c.at < qEnd + off_) {   // `at` is a HOST frame, judged against the mapping in force now (a re-anchor in between: a gap's commands are due)
      applyOne(c, qStart);
      if (clearPend_) { clearPend_ = false; clearWaiting(qStart); }
      continue;
    }
    if (nPend_ < kLiveCmdWait) { pend_[nPend_++] = c; continue; }
    cmdLate_++; if (!lateErr) { lateErr = true; thunder_live_ev_error e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_ERROR; e.h.f = qStart; e.where = THUNDER_LIVE_WHERE_CMD; post(&e, sizeof e); }   // at most one record a quantum
    applyOne(c, qStart);
    if (clearPend_) { clearPend_ = false; clearWaiting(qStart); }
  }
  if (ackPend_) { ackPend_ = false; postSong(ackPendRev_, qStart); ackValid_ = true; ackRev_ = ackPendRev_; }
}

// MOD PHASE FREE: the free clock at engine time `at` is the running Seq's base + the beat it has reached (bt at its last step, plus the time since it, at the tempo); never less than its base. (index.html tStop: tp.fb0 + the heard beat.)
void LiveHost::accrueFree(double at) {
  const Seq* s = runner_.seq(); if (!s || !s->hasBtT()) return;
  double b = s->bt() + (at - s->btT()) * s->bpm() / 60; if (!(b >= 0)) b = 0;
  const double f = s->freeBt0() + b; if (std::isfinite(f) && f > freeBt_) freeBt_ = f;
}
void LiveHost::dropSeq() {
  if (runner_.seq()) seqDropBase_ += runner_.seq()->dropped();
  runner_.stop();
}

// A hand-played note's shape onto its event (n1/note-on-chop; also N1's dry notes)
static void shapeNote(const LiveNoteX& nx, SeqEvent& e) {
  const uint32_t nh = nx.has;
  if (nh & THUNDER_LIVE_NX_OFS) e.ofs = nx.ofs;
  if (nh & THUNDER_LIVE_NX_CHOP) { e.has |= SH_CHOP | SH_CUT; e.ofsSec = nx.ofsSec; e.durSec = nx.durSec; e.cut = e.t + nx.durSec / e.rate; }   // applyChop: end = ev.t + durSec / rate
  if (nh & THUNDER_LIVE_NX_ST) { e.has |= SH_ST; e.stMode = nx.stMode; e.stBpm = nx.stBpm; e.stBeats = nx.stBeats; e.stGrain = nx.stGrain;
    e.stSx = nx.stSx; e.stGs = nx.stGs; e.stRp = nx.stRp; e.stX = nx.stX; e.stPt = nx.stPt; }
  if (nh & THUNDER_LIVE_NX_REL) { e.has |= SH_REL; e.rel = e.t + nx.rel; }
}
// N1, DRY NOTES (dry_bus.h). AUDIO THREAD, after step 2. The event is a hand-played NoteOn's (applyOne) with the voice for its track; nothing allocates.
void LiveHost::applyDry(int64_t qStart) {
  dry_->setTime((double)qStart / sr_, qStart);
  const double bpm = runner_.seq() ? runner_.seq()->bpm() : 120.0;
  for (int i = 0; i < nDryQ_; i++) {
    const LiveCmd& c = dryQ_[i]; cmdsApplied_++;
    const int64_t atF = c.at < 0 || c.at - off_ < qStart ? qStart : c.at - off_;
    if (c.type == LiveCmdType::DryOff) { dry_->off((uint32_t)c.i64a, c.i1 != 0, (double)atF / sr_); continue; }
    if (c.type == LiveCmdType::PlayerClipSet) { dry_->player().clip(c.i0, static_cast<PlayerClip*>(c.p)); continue; }   // N4
    if (c.type == LiveCmdType::PlayerOff) { dry_->player().stop((uint32_t)c.i64a, atF, c.x); continue; }
    if (c.type == LiveCmdType::PlayerOn) {
      PlayerPlay p; p.voice = c.i0; p.clip = c.i1; p.tag = c.nx.has; p.loop = (c.i2 & THUNDER_LIVE_PLAYER_LOOP) != 0; p.from = (int64_t)c.nx.ofsSec; p.to = (int64_t)c.nx.durSec; p.pos = (double)c.i64a; p.rate = c.x; p.gain = (float)c.y; p.start = atF;
      dry_->play(p, !(c.i2 & THUNDER_LIVE_PLAYER_NOLIM), (c.i2 & 0x100) != 0); continue;
    }
    SeqEvent e; e.type = SEV_NOTE; e.t = ((double)atF - 0.01) / sr_; e.track = c.i0; e.pad = (double)c.i1; e.ii = -1;   // (0.01: as NoteOn)
    e.rate = std::pow(2.0, (c.x - 48) / 12); e.mn = c.x + 12; e.vel = c.y; e.gain = c.y; e.vc = -1; e.poly = false; e.col = -1;
    e.rev = (c.i2 & THUNDER_LIVE_DRY_REV) != 0; const int pn = (c.i2 >> 16) & 511; e.pan = pn ? pn - 1 : 128;
    if (c.nx.has) shapeNote(c.nx, e);
    if (c.nx.dryFrom >= 0 && c.nx.dryGlide > 0) { e.has |= SH_SLIDE; e.slideFrom = std::pow(2.0, ((double)c.nx.dryFrom - 48) / 12); e.slideDur = c.nx.dryGlide; }
    DryNote n; n.poly = (c.i2 & THUNDER_LIVE_DRY_POLY) != 0; n.tie = (c.i2 & THUNDER_LIVE_DRY_TIE) != 0; n.font = (c.i2 & THUNDER_LIVE_DRY_FONT) != 0; n.limiter = !(c.i2 & THUNDER_LIVE_DRY_NOLIM); n.lowLat = (c.i2 & 0x100) != 0; n.release = c.nx.dryRel; n.glide = c.nx.dryGlide; n.pad = c.i1;
    const int k = dry_->note(e, n, bpm, players_->pads(), &stAsk_); if (k > 0) dryNotes_++; else if (k == 0) dryNoPad_++;
  }
  nDryQ_ = 0;
}
// N4: what the player's voices did in this quantum. The frame is the one the sound LEAVES at: behind the dry bus's limiter.
void LiveHost::playerReports(int64_t) {
  DryPlayer& P = dry_->player(); const PlayerReport* r = P.reports();
  for (int i = 0; i < P.nReports(); i++) {
    thunder_live_ev_player e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_PLAYER; e.h.f = r[i].f + dry_->latency(); e.voice = r[i].voice; e.tag = r[i].tag; e.state = r[i].state; e.pos = r[i].pos; e.inc = r[i].inc;
    post(&e, sizeof e);
  }
  P.clearReports();
}
void LiveHost::dryLevel(float pk, int64_t qEnd) {
  dryPk_ = std::max(dryPk_, pk);
  if (qEnd < nextDryAt_) return;
  if (dryPk_ > 0 || dryLit_) {   // about 30 a second while it sounds, then one 0
    thunder_live_ev_drylvl e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_DRYLVL; e.h.f = qEnd; e.pk = dryPk_; e.voices = dry_->voices(); e.notes = (uint32_t)dryNotes_; e.no_pad = (uint32_t)dryNoPad_;
    post(&e, sizeof e);
  }
  dryLit_ = dryPk_ > 0; dryPk_ = 0; nextDryAt_ = qEnd + (int64_t)std::llround(sr_ / 30);
}

void LiveHost::giveBack(PlayPlan* p) { const bool ok = playBack_.push(p); assert(ok); (void)ok; }   // room is guaranteed: play() allows 8 plans outstanding and the ring holds 8

void LiveHost::applyOne(const LiveCmd& c, int64_t qStart) {
  cmdsApplied_++;
  const int64_t atF = c.at < 0 || c.at - off_ < qStart ? qStart : c.at - off_;   // host -> ENGINE frame; never before this quantum's start
  const double at = (double)atF / sr_;
  switch (c.type) {
    case LiveCmdType::SongAck: ackPend_ = true; ackPendRev_ = c.i64a; break;   // one SONG record for the newest of the quantum's acks (applyCommands)
    case LiveCmdType::Play: applyPlay(static_cast<PlayPlan*>(c.p), qStart); break;
    case LiveCmdType::Stop: {
      if (stalledPlay_) { dropPlay(stalledPlay_, qStart); stalledPlay_ = nullptr; }   // a play that never started is cancelled too
      const int prev = stateA_;
      if (prev != THUNDER_LIVE_STATE_IDLE && la_.tl.sync && !la_.peerStop && linkLive()) { linkPush(2, at, false); lkStopReqs_.fetch_add(1, std::memory_order_relaxed); }   // n1/link-engine: our STOP stops the session (start/stop sync; the page's lkStopped), not a peer's
      if (prev == THUNDER_LIVE_STATE_PLAYING) accrueFree(at);   // (an ENDED song was counted at its end)
      ca_.slave = false; clkSlave_.store(0, std::memory_order_relaxed);   // CLOCK FOLLOW: any stop ends the following (the page's tStop clears mx.slave)
      dropSeq(); click_.reset();                                              // NC: what waits for a beat is dropped (a click already sounding finishes its 60 ms)
      players_->stopAll(at); mix_->songLanesReset(); mix_->clockStop(at); players_->seqGo(false, at);   // (the page's stop: sqGoAll(false, at))
      resetFxLanes(at);                                                        // the page's resetSeq (index.html: "only STOP puts the switches back"): FLX / FLY / FLZ, GAT, RTG and the FXO switches go back to each slot's own setting (owner, 3 Dec: a late FLX survived Stop and applied from the top of the next play)
      if (chains_) chains_->stop();                                            // the page's tStop: chainsTempo with playing false; the events waiting for their quantum go
      midiOp(false, 0);                                                        // the MIDI stop, from every state (from IDLE it is repeated, harmless): done right after midi_begin of this quantum
      endStopAt_ = -1; stateA_ = THUNDER_LIVE_STATE_IDLE; clearPend_ = true;   // a stop clears the waiting list (live.h TIME)
      if (prev != THUNDER_LIVE_STATE_IDLE) applyPdc(qStart, true);             // LATENCY COMP AUTO is in force only while a song plays: the delays glide back to 0 (the mode On keeps them)
      if (prev != THUNDER_LIVE_STATE_IDLE) postState(qStart, THUNDER_LIVE_ST_STOPPED, 0);   // from IDLE: no record
      break; }
    case LiveCmdType::Hold: runner_.hold(); break;   // arms the flag only, whatever the state (also with no Seq)
    case LiveCmdType::Loop: if (runner_.seq()) runner_.seq()->setLoop(c.i0 != 0, c.i1, c.i2); else cmdsNoSeq_++; break;
    case LiveCmdType::Bpm: if (runner_.seq()) runner_.seq()->setBpm(c.x); else cmdsNoSeq_++; break;
    case LiveCmdType::Lead: lead_ = c.x; break;
    case LiveCmdType::ClockCfg: ca_ = ClockAudio(); ca_.on = c.i0 != 0; clkRun_.store(0, std::memory_order_relaxed); clkSlave_.store(0, std::memory_order_relaxed); clkExt_.store(0, std::memory_order_relaxed); break;   // CLOCK FOLLOW: starts from nothing
    case LiveCmdType::LinkCfg: { const LinkDrift keep = la_.d; la_ = LinkAudio(); la_.d.i = keep.i; la_.on = c.i0 != 0; lkOn_.store(la_.on ? 1 : 0, std::memory_order_relaxed); lkLive_.store(0, std::memory_order_relaxed); break; }   // n1/link-engine: from nothing (the learnt rate kept: the clocks have not changed)
    case LiveCmdType::ClockSlave: if (ca_.on) { ca_.slave = c.i0 != 0; ca_.inOff = c.x; clkSlave_.store(ca_.slave ? 1 : 0, std::memory_order_relaxed); } break;
    case LiveCmdType::Perf:
      if (runner_.seq()) { Seq* s = runner_.seq(); if (c.i0 == THUNDER_LIVE_PERF_XF) s->setXf(c.x); else if (c.i0 == THUNDER_LIVE_PERF_MACRO) s->setMac(c.i1, c.x); else s->setFill(c.x != 0); } else cmdsNoSeq_++;
      break;
    case LiveCmdType::StopTrack: players_->stopTrack(c.i0, at); break;
    case LiveCmdType::NoteOn: {   // n1/note-on. The page's coreTake happens inside Players::note (mono: the track's voices give way at `at`, the choke group too), then the voice starts on its sample
      // sample-exact: the voice starts at the first sample whose time is >= e.t, and `at` = atF / sr in doubles can land a hair above the exact frame time (tb0 + i * dt), which started the note one sample late.
      // 0.01 of a sample earlier is the same frame in every case and immune to that rounding.
      SeqEvent e; e.type = SEV_NOTE; e.t = ((double)atF - 0.01) / sr_; e.track = c.i0; e.pad = (double)c.i1; e.ii = -1;
      const double rel = c.x - 48;                                  // seq.cpp ROOT = 48: the pad as recorded
      e.rate = std::pow(2.0, rel / 12); e.mn = c.x + 12; e.vel = c.y; e.gain = c.y; e.vc = -1;   // vc: no VOL column (0 is a column at 0: a pump synth or …waves live pad would play it silent)
      e.poly = (c.i2 & 1) != 0; e.rev = (c.i2 & 2) != 0; e.col = ((c.i2 >> 8) & 15) - 1; e.acc = c.y >= 0.75;
      const int pn = (c.i2 >> 16) & 511; e.pan = pn ? pn - 1 : 128;
      const double bpm = runner_.seq() ? runner_.seq()->bpm() : 120.0;
      if (e.rev) { e.has |= SH_RVD; e.rvd = 4 * 15.0 / bpm; }   // a live engine's reversed note lasts four lines (PLY X1 default)
      // n1/note-on-chop: the shape (checked by noteOnX), set as the Seq's applyChop sets a song note's (seq.cpp Seq::applyChop): the voice then reads them on the song note's own path (voice.cpp startNote: ofs,
      // ofsSec / durSec, the cut, the release; players.cpp: SH_ST finds the pad's stretched buffer). Plain stores on the stack event: nothing allocates.
      if (c.nx.has) { shapeNote(c.nx, e); handShaped_++; }
      if (players_->handNote(e, bpm, *handSong_)) handNotes_++;
      break; }
    case LiveCmdType::PlayerClipSet: case LiveCmdType::PlayerOn: case LiveCmdType::PlayerOff:   // N4
    case LiveCmdType::DryOn: case LiveCmdType::DryOff: break;   // N1: never here (applyCommands keeps them for applyDry)
    case LiveCmdType::NoteOff: {
      SeqEvent e; e.type = SEV_OFF; e.t = at; e.track = c.i0;
      if (c.i2 != 0) { e.has |= SH_COLS; e.cols = (uint8_t)c.i2; }
      players_->handOff(e); handOffs_++;
      break; }
    case LiveCmdType::MixSet: {
      MixSet m; m.tr = c.i0; m.k = static_cast<MixKey>(c.i1); m.i = c.i2; m.v = c.x; m.ramp = c.y; m.at = at;   // sample-accurate from `at` (a time before this quantum is its start)
      mix_->set(m);
      break; }
    case LiveCmdType::FxCommit: {   // the plan comes back through fxBack_ (its room is guaranteed: fxCommit() allows 64 outstanding and the ring holds 64)
      commitWaitingFx(qStart, c.i0);   // an FxCommit of this track that still waits in pend_ was planned BEFORE this one (FxHost::plan reuses the previous plan's objects): it is committed first
      FxPlan* pl = static_cast<FxPlan*>(c.p);
      commitFxLive(c.i0, pl, qStart);
      const bool ok = fxBack_.push(pl); assert(ok); (void)ok;
      break; }
    case LiveCmdType::ChainsCommit: {   // R7: commit at the top of the quantum; the plan comes back through chBack_ (ONE plan is in flight: room is guaranteed)
      ChainsPlan* cp = static_cast<ChainsPlan*>(c.p);
      commitChains(cp, true);   // n1/chn-ramp: a publish while playing: a track whose node comes or goes crossfades over 20 ms (chost.h THE CHN SWITCH RAMP); a play's plan stays the hard switch
      const bool ok = chBack_.push(cp); assert(ok); (void)ok;
      break; }
    case LiveCmdType::Meters:
      if (meterBank_) { if (c.x > 0) { meterBank_->setRate(c.x); metersOn_ = true; } else metersOn_ = false; }
      break;
    case LiveCmdType::MetersSet: applyMetersSet(c); break;   // M1
    case LiveCmdType::ScopeSet: applyScopeSet(c); break;   // n1/spectrum-tap
    case LiveCmdType::TrackScopeSet: applyTrackScopeSet(c); break;   // n1/track-analysers
    case LiveCmdType::FxHold: applyFxHold(c); break;   // ML
    case LiveCmdType::FxTel: applyFxTel(c); break;     // ML
    case LiveCmdType::FxStateAsk: {   // ML-3d: the instance's handle, and whether the engine is stopped and silent (adoptLivePool's rule). Three atomic stores; nothing else
      const int h = fxBank_ && c.i0 >= 0 && c.i0 <= kSongNT ? fxBank_->host(c.i0).pumpHandle(c.i1, c.i2) : -1;
      const bool ready = stateA_ == THUNDER_LIVE_STATE_IDLE && !stalledPlay_ && players_->liveSounding() == 0;
      stAskH_.store(h, std::memory_order_relaxed); stAskReady_.store(ready ? 1 : 0, std::memory_order_relaxed); stAskId_.store((uint32_t)c.i64a, std::memory_order_release);
      break; }
    case LiveCmdType::Metro: click_.set(c.i0 == 1, (float)c.x, c.i1); break;   // NC: the setting only (no allocation)
    // LXP: two int stores (no allocation, no lock). With no Seq it is NOT dropped (not counted in cmdsNoSeq_): it is the host's state, and tryStartPlay / adopt give it to the next Seq.
    case LiveCmdType::ChainsTel: applyChainsTel(c); break;   // n1/chains-readouts
    case LiveCmdType::Lxp: lxA_ = c.i0; if (runner_.seq()) runner_.seq()->setLx(lxA_); break;
  }
}

// PLAY (live.h, thunder_live_play): adopt the play's snapshot (the runner starts on ITS Seq), setTime(t0), the mixer from the song at once (no ramp), the tempo seed, state PLAYING.
// AUDIO THREAD. Every effect host's 11 command lanes (sw0-7, flx, gat, rtg) are cancelled from `at` and set to -1, and the first-play events still waiting for a node are dropped: FxBank::reset, fixed-size lanes, no allocation.
void LiveHost::resetFxLanes(double at) { if (fxBank_) for (int t = 0; t <= kSongNT; t++) fxBank_->reset(t, at, at); }

void LiveHost::applyPlay(PlayPlan* p, int64_t qStart) {
  if (stalledPlay_) { dropPlay(stalledPlay_, qStart); stalledPlay_ = nullptr; }   // a newer play replaces one that never started
  if (!tryStartPlay(p, qStart)) stalledPlay_ = p;
}
void LiveHost::retryStalledPlay(int64_t qStart) { if (stalledPlay_ && tryStartPlay(stalledPlay_, qStart)) stalledPlay_ = nullptr; }

bool LiveHost::tryStartPlay(PlayPlan* p, int64_t qStart) {
  const uint64_t oldDropped = runner_.seq() ? runner_.seq()->dropped() : 0;   // read BEFORE the adopt rebinds the runner (F11)
  const bool freeWas = runner_.seq() && stateA_ != THUNDER_LIVE_STATE_IDLE; const double freeAt = (double)qStart / sr_;
  const double freeOld = freeBt_; if (freeWas) accrueFree(freeAt);   // PLAY on PLAY: the run before ends here (undone below if the adopt is held back)
  if (seq_adopt(songSlot_, runner_)) noteSongAdopted(qStart);
  const SongSnap* sn = songSlot_.get();
  if (!sn || sn->sess.get() != p->sess) { freeBt_ = freeOld; return false; }   // the adopt was held back (the return ring is full: the control side has not collected): try again next quantum; the old Seq is never started
  seqDropBase_ += oldDropped; runner_.stop();           // the Seq that was running is dropped (its voices are NOT cut); its dropped events stay counted
  runner_.start(sn->seq.get()); click_.reset();   // NC: the beat count starts at the play (the page's met.next = 0)
  runner_.seq()->setLx(lxA_);   // LXP: the play's Seq was built on the control side with lx 0 (play() does not read lxA_, an audio-side member); the transpose in force now is the one its first step books with
  double t0 = p->t0 >= 0 ? (double)(p->t0 - off_) / sr_ : (double)(qStart + (int64_t)std::llround(kPlayDelaySec * sr_)) / sr_;
  if (p->link) linkStart(p, qStart, freeWas, &t0);   // n1/link-engine: on Link's grid at Link's tempo (sets the Seq's bpm first; t0 = the first count-in click as below), or as before when Link is not followed now
  // REC-NATIVE COUNT-IN: t0 is the first count-in click; the song's first step comes p->countIn beats later, at the Seq's start tempo (the page: countIn(t0start - ci, cnt, seq.bpm)). 0: exactly as before.
  const double sbpm = runner_.seq()->bpm(), ciBeat = (p->countIn > 0) ? ((std::isfinite(sbpm) && sbpm > 0) ? 60.0 / sbpm : 0.5) : 0.0;
  runner_.seq()->setTime(t0 + (double)p->countIn * ciBeat); runner_.seq()->setFreeBt(freeBt_);   // MOD PHASE FREE: this play's Seq carries on from the free clock
  if (busSlot_.adopt() && !chains_) mix_->setPlan(busSlot_.get()->plan);   // WITH a chains host the bus plan is set by ChainsHost::commit alone (R7: a plan newer than the nodes' bus maps would hand a node the wrong feeds); the message is adopted so that it is freed
  commitChains(p->chains);                                                 // R7: the play's chains plan (null: none needed), BEFORE mix_->load (load's audible mask reads the plan)
  mix_->load(*sn->song); mix_->songLanesReset(); mix_->clockStop((double)qStart / sr_); players_->seqGo(false, (double)qStart / sr_);   // (the built-in sequencers start again at this play's first beat)
  resetFxLanes((double)qStart / sr_);   // a play starts from the switches at rest, also with no Stop before it (PLAY on PLAY, a song swapped while stopped) and BEFORE commitPlayFx, whose flush books this play's own first events. A start from a middle row chases the commands above it (the page's chaseFx): bookChase, right after commitPlayFx.
  players_->live().tempo((double)qStart / sr_, runner_.seq()->bpm());   // the tempo consumers are seeded: SEV_TEMPO is emitted only on a change (seq.cpp:995)
  // S4 (tStart): a play from a middle row tells the player the tempo and ticks the rows above left (the Seq has them: SeqFx0::st), unless Link sets the tempo; the tempo is seeded above, the ticks go to the chains here
  const int tkS = p->song->ticks ? p->song->ticks : 6; const bool stTk = p->chased && !p->link && (runner_.seq()->bpm() != p->song->bpm || runner_.seq()->tks() != std::min(32, std::max(1, tkS)));
  if (chains_) chains_->play(runner_.seq()->bpm(), p->song->lpb ? p->song->lpb : 4, stTk ? runner_.seq()->tks() : tkS);                     // the page's chainsTempo at the end of tStart: {tempo, playing true}; the queue of the Seq that is gone is cleared
  const bool fromIdle = stateA_ == THUNDER_LIVE_STATE_IDLE;
  playQ_ = qStart;
  midiOp(true, p->spp);                                 // the MIDI Start: done right after midi_begin of this quantum, before the first step (D-1)
  endStopAt_ = -1; songOverDone_ = false; stateA_ = THUNDER_LIVE_STATE_PLAYING; clearPend_ = true;   // a play that starts clears the waiting list
  postState(qStart, THUNDER_LIVE_ST_PLAYING, 0);
  // P3: the song's effects, the master chain and the PDC plan (SongRenderer's setEffects / setMasterChain / setPlan, in the order a render calls them). The tempo the effects were mapped for is the song's (FxBank::load(S, S.bpm)).
  takeMove(); commitMoves(p->ord, qStart);   // tracks moved by a publish before this play: first. After it: after the play's plans (below)
  if (fxBank_) { fxBank_->setBpm(p->song->bpm); commitWaitingFx(qStart); commitPlayFx(p, qStart); }
  commitMoves(pub_[P_SONGADOPT].load(std::memory_order_relaxed), qStart);   // a waiting FxCommit was planned before the play's own plans: it goes first
  bookChase(p, *sn);   // CHASE: after the plans are in (an FXC with no node yet waits for the track's commit), before the runner's first step
  if (mchain_ && p->hasMaster) mchain_->setLowLatency(p->lowLat);   // LOW LATENCY: taken at a play only (whatever the ordinals say: a master_config never carries it)
  if (mchain_ && p->hasMaster && p->cfgOrd >= masterOrd_) { mchain_->configure(p->master); masterOrd_ = p->cfgOrd; }
  if ((flags_ & THUNDER_LIVE_F_EFFECTS) && p->cfgOrd >= pdcOrd_) { pdcCur_ = p->pdc; pdcMode_ = p->pdcMode; pdcHave_ = true; pdcOrd_ = p->cfgOrd; applyPdc(qStart, !fromIdle); }   // from IDLE the delays are set AT ONCE as a render sets them (nothing of this play sounds yet: the first note is >= 80 ms away); over a running song they glide 10 ms
  // R1 (verify-283): the published state is stored BEFORE the play goes back. The control side decides "playing" from `playOut_ > 0 || state_ == PLAYING`, and a collect() that pops this plan lowers playOut_ at once:
  // with the store after the quantum (afterBlock) a song_publish between the two took the IDLE path and the running song missed its edit.
  // REC-NATIVE COUNT-IN: the clicks, cued after the PDC / master chain are in (the beat clicks' latency offset, as stepLoop's clickLat), accent on beats 0, 4. Fixed array, no allocation (MetroClick::cue).
  if (p->countIn > 0) { const double ciLat = (double)std::max<int64_t>(0, latencyFrames()) / sr_; for (int k = 0; k < p->countIn; k++) click_.cue(t0 + (double)k * ciBeat + ciLat, (k % 4) == 0, qStart); }
  state_.store(THUNDER_LIVE_STATE_PLAYING, std::memory_order_release);
  giveBack(p);
  if (testAudioSeam_) testAudioSeam_(testAudioSeamUser_);   // TEST ONLY: where the window was
  return true;
}

// P3 ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// The master hook is on while the master chain exists or the master effects host has slots (SongRenderer::setMasterChain / setEffects); it runs the master effects, then the chain (SongRenderer::masterHook).
void LiveHost::masterHook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds) {
  LiveHost* h = static_cast<LiveHost*>(user);   // MASTER VOL -> master effects -> [mastering -> safety limiter] -> OUT
  // The master node hears the beat clock like a track node (page: setMfx calls clockTo(mfx)); without it master Flex / Step gate / Retrigger see a stopped clock.
  if (h->fxBank_ && h->fxBank_->host(kSongNT).running()) h->fxBank_->sources(kSongNT, frames);   // FX SIDECHAIN SOURCES (fxbank.h): the master's Sources hear this quantum's taps and the chains sends
  if (h->fxBank_ && h->fxBank_->host(kSongNT).running()) h->fxBank_->host(kSongNT).process(L, R, frames, t0, h->mix_->beat(kSongNT), frames);
  if (h->mchain_) MasterChain::hook(h->mchain_.get(), track, L, R, frames, t0, feeds, nFeeds);
}
void LiveHost::setMasterHook() { mix_->setMasterFx((mchain_ || (fxBank_ && fxBank_->host(kSongNT).running())) ? &LiveHost::masterHook : nullptr, this); }
void LiveHost::commitFxLive(int track, FxPlan* pl, int64_t qStart) {
  if (!fxBank_ || !pl || track < 0 || track > kSongNT) return;
  fxBank_->commitLive(track, pl, *mix_, (double)qStart / sr_);
  if (track == kSongNT) setMasterHook();
}
void LiveHost::commitPlayFx(PlayPlan* p, int64_t qStart) {
  if (p->fx[kSongNT]) commitFxLive(kSongNT, p->fx[kSongNT], qStart);   // the master first, then the tracks 0..31 (FxBank::load)
  for (int t = 0; t < kSongNT; t++) if (p->fx[t]) commitFxLive(t, p->fx[t], qStart);
}
// CHASE (index.html chaseFx: `for (const e of chaseEvs(row, at)) rt.pl.play(e)`). AUDIO THREAD. The commands were found on the control side (PlayPlan::chase, immutable here); each is dispatched as the Seq's own event would be, at the play's first step
// time (the page's seq.time), after resetFxLanes and the plans' commit, so the lanes of a middle start hold what the rows above left. No allocation, no lock: a loop over a vector that is only read.
void LiveHost::bookChase(const PlayPlan* p, const SongSnap& sn) {
  Seq* sq = runner_.seq();
  if (p->chase.empty() || !sq) return;
  const double t = sq->time();
  SeqEvent e;   // (one copy on the stack: 456 B)
  for (size_t i = 0; i < p->chase.size(); i++) { e = p->chase[i]; e.t = t; dispatch(e, *sq, *sn.song); }
}
void LiveHost::dropPlay(PlayPlan* p, int64_t qStart) { takeMove(); commitMoves(p->ord, qStart); commitWaitingFx(qStart); commitPlayFx(p, qStart); commitChains(p->chains); giveBack(p); }   // C2 R7: every plan handed to the audio side is committed (the control side's chainsSong_ is what the audio side ends with)
// Commits, in list order, the FxCommits that wait in pend_ (all tracks, or only `track`) and returns their plans through fxBack_. COMMITTED IN PLANNING ORDER: FxHost::plan (control) reuses the objects of the previous plan of the track,
// so a later plan must never be committed before an earlier one. Entries are marked done (p = nullptr, type kept) and NOT removed: applyCommands iterates pend_ by index while calling applyOne (which may land here), and a
// compaction here would corrupt its `w` / `i` loop; that loop and clearWaiting skip an FxCommit with a null p, and the loop drops it at its next compaction.
void LiveHost::commitWaitingFx(int64_t qStart, int track) {
  for (int i = 0; i < nPend_; i++) {
    if (pend_[i].type != LiveCmdType::FxCommit || !pend_[i].p || (track >= 0 && pend_[i].i0 != track)) continue;
    FxPlan* pl = static_cast<FxPlan*>(pend_[i].p); pend_[i].p = nullptr;
    commitFxLive(pend_[i].i0, pl, qStart);
    const bool ok = fxBack_.push(pl); assert(ok); (void)ok;
  }
}
void LiveHost::applyPdc(int64_t qStart, bool glide) {
  if (!pdcHave_) return;
  mix_->setTime((double)qStart / sr_);   // SongRenderer::setPlan: the delays are set at the block's start
  PdcApply a; a.mode = pdcMode_; a.live = glide; a.playing = stateA_ != THUNDER_LIVE_STATE_IDLE; a.now = glide && stateA_ == THUNDER_LIVE_STATE_PLAYING && qStart == playQ_;
  pdc_apply(*mix_, pdcCur_, a);
}
// At most `n` records: the ones that were in the ring BEFORE this quantum's command loop began (C2 L1). The producer pushes a ChainsCommit (or a Play with a plan) BEFORE the records that follow it, so every record seen by the snapshot
// has its commit already visible to the command loop that runs after the snapshot; a record pushed later (with a commit the loop did not see) waits for the next quantum, where it meets the new patch.
void LiveHost::commitChains(ChainsPlan* p, bool ramp) { if (!chains_) return; if (p && !p->noop() && p->full()) chFullApplied_++; chains_->commit(p, *mix_, ramp); }
void LiveHost::applyChainParams(uint32_t n) {
  LiveChainParam r;
  while (n-- && chainParams_.pop(r)) {
    if (r.gen < chFullApplied_) { chStale_++; continue; }   // V3a: pushed before a whole-patch plan that has been committed since: the swap carries every value of the song, an older record would override the newer patch
    assert(r.gen == chFullApplied_ || stalledPlay_);        // (a record of a plan not yet committed cannot be here outside a stalled play: L1's snapshot; in a release build it is applied)
    if (chains_) chains_->param(r.id, r.name, r.v);
  }   // (NUL-terminated by the control side; every node gets it: ChainsHost::param)
}
void LiveHost::applyFxParams(int64_t qStart, uint32_t n) {   // at most the `n` records that were in the ring before the command loop (P3b, as applyChainParams)
  LiveFxParam fp;
  while (n-- && fxParams_.pop(fp)) {
    if (!fxBank_) continue;
    const double now = (double)qStart / sr_, at = fp.at < 0 || fp.at - off_ < qStart ? now : (double)(fp.at - off_) / sr_;
    fxBank_->host(fp.track).psetAt(at, fp.slot, fp.p);   // FXV's queue (FxHost::psetAt): applied by the first block that starts within 64 samples of `at`
  }
}
void LiveHost::applyFxValues(int64_t qStart, uint32_t n) {   // PP: at most the `n` records that were in the ring before the command loop (as applyFxParams)
  LiveFxValues& r = fxvScratch_;
  while (n-- && fxValues_.pop(r)) {
    if (!fxBank_ || r.track < 0 || r.track > kSongNT) continue;
    const double now = (double)qStart / sr_, at = r.at < 0 || r.at - off_ < qStart ? now : (double)(r.at - off_) / sr_;
    FxHost& H = fxBank_->host(r.track);
    if (r.kind == THUNDER_LIVE_FXV_PUMP) H.psetPumpRt(at, r.slot, r.pv, r.n); else H.psetModRt(at, r.slot, r.mp, r.n);   // the host's queues; applied by the first block that starts within 64 samples of `at`
  }
}
// ML, AUDIO (docs/port/MASTER-LEARN-NATIVE.md). A hold: pump_hold on the slot's instance inside an audio PumpGate (an atomic store in pump MASTER). true: done, or dropped because the slot is gone / of another type now;
// false: the gate was closed (the control thread is making a pump instance): the caller keeps it for the next quantum. No allocation, no lock, no log.
bool LiveHost::holdNow(int track, int slot, int pt, int kind, float a, float b, float c, float d) {
  if (!fxBank_ || track < 0 || track > kSongNT) return true;
  const int h = fxBank_->host(track).pumpHandle(slot, pt); if (h < 0) { fxHoldMiss_++; return true; }
  PumpGate g(true); if (!g.ok) return false;
  pump::hold(h, kind, a, b, c, d);
  return true;
}
void LiveHost::applyFxHold(const LiveCmd& c) {
  const uint64_t u = (uint64_t)c.i64a; const uint32_t uc = (uint32_t)u, ud = (uint32_t)(u >> 32); float fc, fd; std::memcpy(&fc, &uc, 4); std::memcpy(&fd, &ud, 4);
  const FxHoldWait w{c.i0, c.i1, c.i2 & 0xFF, (c.i2 >> 8) & 0xFF, (float)c.x, (float)c.y, fc, fd, 0};
  if (nHoldWait_ == 0 && holdNow(w.track, w.slot, w.pt, w.kind, w.a, w.b, w.c, w.d)) return;   // (one waiting already: this one waits behind it, the order is kept)
  if (nHoldWait_ < 8) holdWait_[nHoldWait_++] = w; else fxHoldDrop_++;
}
void LiveHost::retryHolds() {
  int k = 0;
  for (int i = 0; i < nHoldWait_; i++) {
    FxHoldWait w = holdWait_[i];
    if (k == 0 && holdNow(w.track, w.slot, w.pt, w.kind, w.a, w.b, w.c, w.d)) continue;   // (a hold behind one that still waits waits too)
    if (++w.tries >= 64) { fxHoldDrop_++; continue; }
    holdWait_[k++] = w;
  }
  nHoldWait_ = k;
}
void LiveHost::applyFxTel(const LiveCmd& c) {
  if (!telSubs_ || !fxBank_ || c.i2 < 0 || c.i2 >= kFxTelSubs) return;
  FxTelSub& S = telSubs_[c.i2];
  if (S.on) { fxBank_->host(S.track).setTelWatch(S.slot, false); S.on = false; }
  const uint64_t u = (uint64_t)c.i64a; const int ptp1 = (int)(u & 0xFFFFu);
  if (!ptp1 || c.i0 < 0 || c.i0 > kSongNT) return;   // off
  S.on = true; S.first = true; S.track = c.i0; S.slot = c.i1; S.pt = ptp1 - 1; S.mask = (uint32_t)((u >> 16) & 0xFu); S.agen = (uint32_t)(u >> 32);
  S.back = (int)c.x; S.seq = 0; S.lost = 0; S.due = 0;
  fxBank_->host(S.track).setTelWatch(S.slot, true);
}
// ML, AUDIO, step 9: each watched slot's report every 1536 frames at 48 kHz (the worklet's 12 blocks of 128; scaled with the rate). Inside an audio PumpGate (closed: tried again at the next quantum). The snapshot is pump_tel
// copied (it exchanges the plugin's max-since-last-read meters, as the worklet's one read per report); each feed in the mask appends its new samples to its FIFO (the first report reaches `back` samples back; a full FIFO
// keeps the oldest unread samples and loses the newest, counted); then the frame is published (triple buffer). Fixed-size copies only: no allocation, no lock, no log.
void LiveHost::copyFxTel() {
  if (!telSubs_ || !fxBank_) return;
  for (int i = 0; i < kFxTelSubs; i++) {
    FxTelSub& S = telSubs_[i];
    if (!S.on || qFrame_ < S.due) continue;
    const int h = fxBank_->host(S.track).pumpHandle(S.slot, S.pt); if (h < 0) continue;
    PumpGate g(true); if (!g.ok) continue;
    const int64_t period = std::max<int64_t>(kLiveQuantum, std::llround(sr_ * 1536.0 / 48000.0));
    S.due = qFrame_ + period;
    FxTelFrame& F = S.buf[S.bk];
    int len = pump::tel_len(S.pt); if (len > kFxTelMax) len = kFxTelMax; if (len < 0) len = 0;
    const float* src = pump::tel(h); if (!src) len = 0; else if (len) std::memcpy(F.t, src, sizeof(float) * (size_t)len);
    F.gen = S.agen; F.seq = ++S.seq; F.track = S.track; F.slot = S.slot; F.pt = S.pt; F.len = len; F.lat = pump::latency(h);
    int nr = pump::rings(h); if (nr < 0) nr = 0; if (nr > kFxTelRings) nr = kFxTelRings; F.nRings = nr;
    for (int k = 0; k < kFxTelRings; k++) {
      uint32_t w = S.fw[k].load(std::memory_order_relaxed);
      if (S.first) S.from[k] = w;
      if (k >= nr) { F.ringPos[k] = 0; F.ringW[k] = w; F.ringFrom[k] = S.from[k]; continue; }
      const uint32_t pos = pump::ring_pos(h, k); const int cap = pump::ring_cap(h, k);
      if (S.first) { uint32_t b = (uint32_t)S.back; if (cap > 0 && b > (uint32_t)(cap - 1)) b = (uint32_t)(cap - 1); if (b > pos) b = pos; S.rp[k] = pos - b; }
      if ((S.mask >> k) & 1u) {
        uint32_t cnt = pos - S.rp[k]; if (cap <= 0) cnt = 0; else if (cnt > (uint32_t)(cap - 1)) cnt = (uint32_t)(cap - 1);
        uint32_t r = S.fr[k].load(std::memory_order_acquire); if ((int32_t)(S.from[k] - r) > 0) r = S.from[k];   // what lies before `from` is an earlier watching's: the reader skips it (fx_tel_poll), so it is room
        const uint32_t room = kFxTelFifo - (w - r);
        uint32_t n = cnt; if (n > room) { S.lost += n - room; n = room; }
        if (n) { const float* d = pump::ring_read(h, k, pos - cnt, (int)n); if (d) { for (uint32_t q = 0; q < n; q++) S.fifo[k][(w + q) & (kFxTelFifo - 1)] = d[q]; w += n; } }
        S.fw[k].store(w, std::memory_order_release);
      }
      S.rp[k] = pos; F.ringPos[k] = pos; F.ringW[k] = w; F.ringFrom[k] = S.from[k];
    }
    S.first = false; F.lost = S.lost;
    S.bk = S.mid.exchange(S.bk | 4u, std::memory_order_acq_rel) & 3u;
  }
}
void LiveHost::clearWaiting(int64_t qStart) {
  for (int i = 0; i < nPend_; i++) {
    if (pend_[i].type == LiveCmdType::FxCommit && !pend_[i].p) continue;   // done (commitWaitingFx)
    if (pend_[i].type == LiveCmdType::FxCommit) { FxPlan* pl = static_cast<FxPlan*>(pend_[i].p); commitFxLive(pend_[i].i0, pl, qStart); const bool ok = fxBack_.push(pl); assert(ok); (void)ok; }   // the plan was made against the chain before it: it is committed, not dropped
    else cmdsCleared_++;
  }
  nPend_ = 0;
}
int64_t LiveHost::latencyFrames() const {   // SongRenderer::latencyFrames: the master chain, the PDC's T (in force: the mode On, or Auto while a song plays), the master's pump effects
  const bool inForce = pdcHave_ && (pdcMode_ == PdcMode::On || (pdcMode_ == PdcMode::Auto && stateA_ != THUNDER_LIVE_STATE_IDLE));
  return (mchain_ ? mchain_->latency() : 0) + (inForce ? pdc_trim_frames(pdcCur_, sr_) : 0) + (fxBank_ ? fxBank_->masterPumpLatency() : 0);
}
void LiveHost::postMeters() {
  MeterEvent me;
  while (meterBank_ && meterBank_->pop(&me)) {
    thunder_live_ev_meters e; std::memset(&e, 0, sizeof e);
    e.h.type = THUNDER_LIVE_EV_METERS; e.h.f = toFrame(me.at, sr_);   // the frame at the end of the window (post() maps it to the host's)
    std::memcpy(e.a, me.a, sizeof e.a);
    std::memcpy(&e.reserved[0], &me.seq, 4);                           // the bank's own count (the head's seq is the ring's order: poll merges by it)
    post(&e, sizeof e);
  }
}

/* M1: AUDIO, step 1 (the top of a quantum). The replacement state of a MetersSet command. METERS: as LiveCmd::Meters. The watched effects hosts get setLevels / setTelemetry true and every other host false, but a host whose
   state does not change is left alone (setLevels restarts the 12-block window). A host that becomes watched has the post it held from an earlier watching dropped, so the first record is a fresh one. No allocation, no lock. */
void LiveHost::applyMetersSet(const LiveCmd& c) {
  if (meterBank_) { if (c.x > 0) { meterBank_->setRate(c.x); metersOn_ = true; } else metersOn_ = false; }
  const uint32_t kinds = (uint32_t)c.i0; const uint64_t tr = (uint64_t)c.i64a;
  { const bool wn = (kinds & THUNDER_LIVE_MK_NOTES) != 0; if (wn && !notesOn_) notesDropped_ = 0; notesOn_ = wn; }   // N1: on an EDGE the counter restarts (an identical re-send changes nothing)
  const uint64_t wl = fxBank_ && (kinds & THUNDER_LIVE_MK_FXLVL) ? tr : 0, wd = fxBank_ && (kinds & THUNDER_LIVE_MK_FXDYN) ? tr : 0;
  if (fxBank_) {
    for (int t = 0; t <= kSongNT; t++) {
      const uint64_t b = (uint64_t)1 << t; FxHost& h = fxBank_->host(t);
      if ((wl & b) != (fxLvlWatch_ & b)) { h.setLevels((wl & b) != 0); if (wl & b) { float drop[8]; h.popLevels(drop); } }
      if ((wd & b) != (fxDynWatch_ & b)) { h.setTelemetry((wd & b) != 0); if (wd & b) { FxDyn drop[kFxSlots]; h.popDyn(drop, kFxSlots); } }
    }
  }
  fxLvlWatch_ = wl; fxDynWatch_ = wd;
  /* M3: the chains peaks. Watched = the CHLVL kind AND the host has a chains host. setPeakWatch zeroes the running peaks of a track whose watching changes (an identical re-send changes nothing, so the pacing and
     the running peaks go on); a changed set restarts the pacing, so the first record comes at the next quantum. chains_hz 0 = 16 a second. */
  if (chains_) {
    const uint32_t wc = (kinds & THUNDER_LIVE_MK_CHLVL) ? (uint32_t)c.i1 : 0u;
    if (wc != chWatch_) { chains_->setPeakWatch(wc); nextChAt_ = 0; }
    chWatch_ = wc;
  }
  chHz_ = c.y > 0 ? c.y : 16.0;
  /* M2: the master's meters. The mastering processor's meter state is built with it; this only flips its flag (on an EDGE: an identical re-send leaves the running meters alone). Nothing allocates or resets a filter. */
  if (mchain_) {
    const bool wm = (kinds & THUNDER_LIVE_MK_MASTERM) != 0;
    if (wm != mstWatch_) mchain_->mastering().setMeters(wm);
    mstWatch_ = wm;
  }
}

/* M1: AUDIO, step 9 after postMeters. For each WATCHED host (and only those: nothing is popped, nothing computed, for the others) FxHost::popLevels / popDyn hand over what process() posted this quantum (every 12th
   block); a record is built on the stack from the copy and posted on the big ring. No new maths. A full ring drops the newest record and counts it (post). qEnd: the engine frame at the end of the quantum. */
void LiveHost::postFxMeters(int64_t qEnd) {
  if (!fxBank_ || (fxLvlWatch_ | fxDynWatch_) == 0) return;
  for (int t = 0; t <= kSongNT; t++) {
    const uint64_t b = (uint64_t)1 << t;
    if (!((fxLvlWatch_ | fxDynWatch_) & b)) continue;
    FxHost& h = fxBank_->host(t);
    if (fxLvlWatch_ & b) {
      float lv[8];
      if (h.popLevels(lv)) {
        thunder_live_ev_fxlvl e; std::memset(&e, 0, sizeof e);
        e.h.type = THUNDER_LIVE_EV_FXLVL; e.h.f = qEnd; e.track = t;
        for (int i = 0, n = h.chainSize(); i < n; i++) { const FxEntry* en = h.chainEntry(i); if (en && en->slot >= 0 && en->slot < 8) e.slots |= 1u << en->slot; }
        for (int k = 0; k < 8; k++) e.lvl[k] = (e.slots >> k) & 1u ? lv[k] : 0.f;
        post(&e, sizeof e);
      }
    }
    if (fxDynWatch_ & b) {
      FxDyn d[kFxSlots];
      const int n = h.popDyn(d, kFxSlots);
      if (n > 0) {
        thunder_live_ev_fxdyn e; std::memset(&e, 0, sizeof e);
        e.h.type = THUNDER_LIVE_EV_FXDYN; e.h.f = qEnd; e.track = (int16_t)t; e.n = (int16_t)n;
        for (int i = 0; i < n; i++) {
          int type = -1; for (int k = 0, m = h.chainSize(); k < m; k++) { const FxEntry* en = h.chainEntry(k); if (en && en->slot == d[i].slot) { type = en->t; break; } }
          thunder_live_ev_fxdyn_ent& x = e.ent[i]; x.slot = (int16_t)d[i].slot; x.type = (int16_t)type; x.red_db = d[i].v[0]; x.in_db = d[i].v[1]; x.out_db = d[i].v[2];
        }
        post(&e, sizeof e);
      }
    }
  }
}

/* M3: AUDIO, step 9 after postFxMeters. Only while a track is watched (chWatch_ != 0): at most once per 1 / chains_hz seconds (paced in whole quanta against the engine frame), for each watched track that HAS a chains node
   the running peaks the hook kept (ChainsHost::popPeaks, which also resets them) go into a 40-byte record built on the stack and posted on the big ring. A watched track with no node posts nothing; nothing is popped,
   nothing is computed (the hook's scan is on only for the watched bits) for the others. A full ring drops the newest and counts it (post). qEnd: the engine frame at the end of the quantum. */
void LiveHost::postChainsMeters(int64_t qEnd) {
  if (!chains_ || chWatch_ == 0 || qEnd < nextChAt_) return;
  nextChAt_ = qEnd + (int64_t)std::llround(sr_ / chHz_);
  for (int t = 0; t < kSongNT; t++) {
    if (!((chWatch_ >> t) & 1u)) continue;
    float pk[4];
    if (!chains_->popPeaks(t, pk)) continue;
    thunder_live_ev_chlvl e; std::memset(&e, 0, sizeof e);
    e.h.type = THUNDER_LIVE_EV_CHLVL; e.h.f = qEnd; e.track = t;
    e.in[0] = pk[0]; e.in[1] = pk[1]; e.out[0] = pk[2]; e.out[1] = pk[3];
    post(&e, sizeof e);
  }
}

// n1/chains-readouts, AUDIO. Step 1: the watching. A watching starts the pacing over (the first frame comes at the next quantum) and the nodes count their jack peaks from silence (ChainsEngine::setTelRt); off stops all of it.
void LiveHost::applyChainsTel(const LiveCmd& c) {
  if (!chTel_ || !chains_) return;
  ChainsTelBank& B = *chTel_; const uint32_t g = (uint32_t)c.i64a;
  if (g == 0) { if (B.on) chains_->telWatch(false, -1); B.on = false; return; }
  B.on = true; B.track = c.i0; B.hz = c.x > 0 ? c.x : 16.0; B.agen = g; B.seq = 0; B.due = 0;
  chains_->telWatch(true, B.track);
}
// Step 9, after postChainsMeters: while watched, at most once per 1 / hz seconds (paced in whole quanta against the engine frame) the watched nodes' readings go into the back frame (ChainsHost::telCollect: fixed copies, the
// modules' own show() reads, no allocation, no lock, no log) and the frame is published (triple buffer). No node, no frame. qEnd: the engine frame at the end of the quantum.
void LiveHost::postChainsTel(int64_t qEnd) {
  if (!chTel_ || !chTel_->on || !chains_ || qEnd < chTel_->due) return;
  ChainsTelBank& B = *chTel_;
  B.due = qEnd + (int64_t)std::llround(sr_ / B.hz);
  thunder_live_chtel_frame& F = B.buf[B.bk];
  B.merge.gen = B.agen; B.merge.fseq = B.seq + 1;   // n1/chains-scope: when a Scope picture is sent again
  chains::telBegin(B.merge, &F, sr_, B.track);
  const int n = chains_->telCollect(B.merge);
  chains::telEnd(B.merge);
  if (n == 0) return;
  F.seq = ++B.seq; B.bufGen[B.bk] = B.agen;
  B.bk = B.mid.exchange(B.bk | 4u, std::memory_order_acq_rel) & 3u;
}

/* M2: AUDIO, step 9 after postChainsMeters. Only while MASTERM is watched (mstWatch_): every message the mastering processor queued (MasterProcessor::popMeter, about 20 a second; at most one per quantum is made, the loop is bounded by the
   queue's depth) becomes a 248-byte record built on the stack and posted on the big ring. The values are the processor's own; only a non-finite number is replaced so that the JSON never needs an infinity (loudness -180, compIn -200,
   the rest 0). Unwatched: one bool test. A full ring drops the newest and counts it (post). qEnd: the engine frame at the end of the quantum. */
void LiveHost::postMasterMeters(int64_t qEnd) {
  if (!mstWatch_ || !mchain_) return;
  MasterMeter m;
  for (int n = 0; n < MasterProcessor::kMeterQueue && mchain_->mastering().popMeter(&m); n++) {
    auto fin = [](double x, float dflt) { const float f = (float)x; return std::isfinite(f) ? f : dflt; };
    auto lu = [&](double x) { const float v = fin(x, -180.f); return v < -180.f ? -180.f : v; };
    thunder_live_ev_masterm e; std::memset(&e, 0, sizeof e);
    e.h.type = THUNDER_LIVE_EV_MASTERM; e.h.f = qEnd;
    e.in_pk = fin(m.inPk, 0.f); e.out_pk = fin(m.outPk, 0.f); e.tp = fin(m.tp, 0.f); e.in_lu = lu(m.inLu); e.out_lu = lu(m.outLu);
    e.comp = fin(m.comp, 0.f); e.comp_in = fin(m.compIn, -200.f); e.lim = fin(m.lim, 0.f); e.load = fin(m.load, 0.f);
    if (m.hasSup) { e.flags = 1u; for (int i = 0; i < kSupBands; i++) e.sup[i] = fin((double)m.sup[i], 0.f); }
    post(&e, sizeof e);
  }
}

// ONE SONG record for the newest rev adopted in a quantum (live.h, song_publish); a play that adopts the snapshot an IDLE publish already acknowledged posts none.
void LiveHost::noteSongAdopted(int64_t qStart) {
  const SongSnap* sn = songSlot_.get();
  pub_[P_SONGADOPT].store(sn->ord, std::memory_order_relaxed);
  ackPend_ = false;   // an ack of this quantum (an IDLE publish before the play) and the play's adoption are one record: the adoption's
  if (ackValid_ && ackRev_ == sn->rev) { ackValid_ = false; return; }
  ackValid_ = false; postSong(sn->rev, qStart);
}

// Step 2.
void LiveHost::tracksMoved(const uint8_t* was, int64_t qStart) {
  const Song& S = runner_.seq()->song();
  int from[kVoiceTracks]; uint32_t moved = 0;   // (the master's column, 32, stays)
  for (int t = 0; t < kVoiceTracks; t++) { from[t] = t; if (t < kSongNT) for (int u = 0; u < kSongNT; u++) if (was[u] == S.tidAt(t)) { from[t] = u; break; } if (t < kSongNT && from[t] != t) moved |= 1u << t; }
  if (!moved) return;
  const double at = (double)qStart / sr_;
  mix_->moveLanes(from);
  players_->moveTracks(from, at);   // what is sounding (or booked a step ahead) follows its track, so it keeps that track's effects and level
  for (int t = 0; t < kSongNT; t++) if (moved >> t & 1u) {
    const SongMix& m = S.mix[t];
    const struct { MixKey k; double v; } set[] = {{static_cast<MixKey>(THUNDER_LIVE_MIX_VOL), (double)m.vol}, {static_cast<MixKey>(THUNDER_LIVE_MIX_TRIM), (double)m.trim}, {static_cast<MixKey>(THUNDER_LIVE_MIX_PAN), (double)m.pan},
                                                  {static_cast<MixKey>(THUNDER_LIVE_MIX_MUTE), m.mute ? 1.0 : 0.0}, {static_cast<MixKey>(THUNDER_LIVE_MIX_SOLO), m.solo ? 1.0 : 0.0}};
    for (const auto& e : set) { MixSet x; x.tr = t; x.k = e.k; x.i = 0; x.v = e.v; x.ramp = 0; x.at = at; mix_->set(x); }   // AT ONCE: the audio moves to this strip in the same frame, so its level and pan are continuous
  }
}
void LiveHost::commitMove(TrackMove* m, int64_t qStart) {
  fxBank_->moveAudio(m->from, *mix_);
  for (int t = 0; t <= kSongNT; t++) if (m->fx[t]) { commitWaitingFx(qStart, t); commitFxLive(t, m->fx[t], qStart); const bool ok = fxBack_.push(m->fx[t]); assert(ok); (void)ok; m->fx[t] = nullptr; }
  const bool ok = moveBack_.push(m); assert(ok); (void)ok;
}
void LiveHost::commitMoves(uint64_t upto, int64_t qStart) {
  while (moveHeld_) {   // oldest first: the end of the `prev` chain (bounded: see moveBack_)
    TrackMove* first = moveHeld_; TrackMove* after = nullptr; while (first->prev) { after = first; first = first->prev; }
    if (first->ord > upto) return;
    if (after) after->prev = nullptr; else moveHeld_ = nullptr;
    commitMove(first, qStart);
  }
}
void LiveHost::takeMove() {
  if (TrackMove* m = moveBox_.exchange(nullptr, std::memory_order_acq_rel)) { TrackMove* tail = m; while (tail->prev) tail = tail->prev; tail->prev = moveHeld_; moveHeld_ = m; }
}
void LiveHost::dropMove(TrackMove* m) { while (m) { TrackMove* p = m->prev; for (FxPlan* pl : m->fx) delete pl; delete m; m = p; } }

void LiveHost::adopt(int64_t qStart) {
  uint8_t was[kSongNT]; const Seq* had = runner_.seq(); if (had) for (int t = 0; t < kSongNT; t++) was[t] = (uint8_t)had->song().tidAt(t);
  if (!stalledPlay_ && seq_adopt(songSlot_, runner_)) noteSongAdopted(qStart);   // the newest snapshot; the Seq that was running hands its state to it (takeOver). Not while a play is stalled: only tryStartPlay adopts then (F9)
  // TRACKS MOVED: the sequencer moved its own state in takeOver (above); here the voices, mixer and effects, in the same quantum, before anything is stepped or rendered.
  if (had && runner_.seq() && runner_.seq() != had) tracksMoved(was, qStart);
  takeMove();
  commitMoves(pub_[P_SONGADOPT].load(std::memory_order_relaxed), qStart);
  if (runner_.seq()) runner_.seq()->setLx(lxA_);   // LXP: a song_publish's successor Seq (takeOver copies lx_ too; this makes it not depend on that). One int store a quantum
  // seqGone() BEFORE beginQuantum when the Seq was dropped (stop, held, song ended and timed out): then a pads snapshot may be adopted with a null Seq (pads_snap.h)
  if (hadSeq_ && !runner_.seq()) { padsHost_->seqGone(); hadSeq_ = false; }
  const bool padsNew = padsHost_->beginQuantum(*players_, runner_.seq());   // EVERY quantum: the scan of the voices' epochs, the adopt, the chop table
  if (runner_.seq()) hadSeq_ = true;
  if (padsNew) { thunder_live_ev_pads e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_PADS; e.h.f = qStart; e.id = (int64_t)padsHost_->current()->id; post(&e, sizeof e); }
  if (busSlot_.adopt() && !chains_) mix_->setPlan(busSlot_.get()->plan);   // never earlier than the song (it was published after it). With a chains host: adopted (freed) and NOT applied: ChainsHost::commit sets the plan (R7)
  if (pdcSlot_.adopt()) { const LivePdcMsg* m = pdcSlot_.get(); if (m->ord > pdcOrd_) { pdcCur_ = m->plan; pdcMode_ = m->mode; pdcHave_ = true; pdcOrd_ = m->ord; applyPdc(qStart, true); } }   // a pdc_set: the delays glide 50 ms (a play's own plan, of a later ordinal, wins)
  if (masterSlot_.adopt()) { const LiveMasterMsg* m = masterSlot_.get(); if (mchain_ && m->ord > masterOrd_) { mchain_->configure(m->cfg); masterOrd_ = m->ord; } }   // a master_config: the processors keep their states
  if (noteSessionFull_.load(std::memory_order_acquire) && noteSessionFull_.exchange(false, std::memory_order_acq_rel)) {
    thunder_live_ev_error e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_ERROR; e.h.f = qStart; e.where = THUNDER_LIVE_WHERE_SESSION; post(&e, sizeof e);   // informational, once
  }
}

// SeqEvent routing: SongRenderer::dispatch (render.cpp:28) without chains: the mixer's events, the beat clock, the effects bank's, then the Players.
void LiveHost::dispatch(const SeqEvent& e, const Seq& seq, const Song& song) {
  events_++;
  switch (e.type) {
    case SEV_TVL: case SEV_TVA: case SEV_TPN: case SEV_MVOL: case SEV_MOUT: mix_->event(e); return;
    case SEV_BEAT: { const bool was = mix_->clock().on(); mix_->event(e); if (!was && mix_->clock().on()) players_->seqGo(true, std::max(e.t, mix_->now())); return; }   // BUILT-IN SEQUENCERS (web 788: the page's first 'beat', sqGoAll(true, at))
    case SEV_FXC: case SEV_FXP: if (fxBank_) fxBank_->event(e, mix_->now(), *mix_); return;   // FXO / FLX / GAT / RTG lanes and FXV (SongRenderer::dispatch)
    case SEV_CHC:
      if (e.p > kSeqKnobBase && e.p <= kSeqKnobBase + 8) players_->live().knob(e.track, e.p - kSeqKnobBase, e.v, e.t);   // n1/waves-live: KN1-KN8 also reach the track's …waves live nodes (core-processor.js knPut on __wl)
      if (chains_) { chains_->event(e); return; } break;   // the tracker's BYP: with no chains host it is counted as ignored below, as before
    case SEV_TEMPO: if (chains_) chains_->event(e); break;               // the chains' transport; the Players still see it (the live bass nodes follow the tempo)
    default: break;
  }
  if (!players_->dispatch(e, seq, song)) st_.eventsIgnored++;   // chc, eng, tempo, the MIDI events: no route (counted)
}

// Step 5: the runner (the catch-up skip, EXACT STOP, at most 3 steps), per step the dump copy, the ROWS / POS bookkeeping and then every event (render.cpp:106-108's order).
SeqPump LiveHost::stepLoop(double t0, int64_t qStart) {
  Seq* sq = runner_.seq();
  if (!sq) return SeqPump();
  const Song& song = *songSlot_.get()->song;
  const double clickLat = (double)std::max<int64_t>(0, latencyFrames()) / sr_;   // NC (CLICK-NOTES 2): the click is heard with the song, i.e. after the master chain / PDC / master pump latency
  SeqPump r = runner_.pump(t0, lead_, evs_.get(), kRenderEvents, step_.get(), [&](const SeqEvent* evs, int k, const SeqStep& st) {
    steps_++;
    if (dumpEvs_) dumpCopy(evs, k, st, *sq, qStart);
    notePos(st);
    if (notesOn_) notesPost(evs, k, st, song);   // N1: ROWS, then NOTES, then the step's events
    if (midiOk_) midi_sched(midi_).onStep(evs, k, st, *sq, t0);   // the WHOLE step first, then its events are dispatched (render.cpp quantum(): the order midi_drive.h pins)
    for (int i = 0; i < k; i++) { if (evs[i].type == SEV_BEAT) click_.beat(evs[i].t + clickLat, evs[i].v, qStart); dispatch(evs[i], *sq, song); players_->samplePeak(); }   // NC: the click sees the beat grid first
  });
  midiSeqT_ = sq->time(); midiBpm_ = sq->bpm();   // midi_end's figures (step 6); kept for the quanta in which the runner has no Seq (HELD, IDLE)
  if (r.held) {   // EXACT STOP: the runner dropped the Seq at a pattern edge
    seqDropBase_ += sq->dropped();
    stateA_ = THUNDER_LIVE_STATE_HELD; click_.cutFrom(toFrame(r.heldT + clickLat, sr_));   // NC: no click after the edge
    heldRecord(r.heldT, qStart);
  }
  return r;
}

// the played step's place for the ROWS record (every step) and the POS record (30 a second): row / step = the highest of the valid tracks (what SeqRunner::pump computes), cr that track's chain row
void LiveHost::notePos(const SeqStep& st) {
  alignas(8) uint8_t buf[sizeof(thunder_live_ev_rows) + 8 * kSeqTracks];
  thunder_live_ev_rows* rows = reinterpret_cast<thunder_live_ev_rows*>(buf);
  std::memset(rows, 0, sizeof *rows);
  int n = 0, row = -1, sp = -1, cr = 0;
  for (int t = 0; t < kSeqTracks; t++) {
    const SeqPos& p = st.pos[t]; if (!p.valid) continue;
    rows->valid |= (uint64_t)1 << t;
    thunder_live_ev_rowent ent; ent.row = (int16_t)p.row; ent.cr = (int16_t)p.cr; ent.step = (int16_t)p.step; ent.phrase = (int16_t)p.phrase;
    std::memcpy(buf + sizeof(thunder_live_ev_rows) + 8 * (size_t)n, &ent, 8); n++;
    if (p.row > row) { row = p.row; cr = p.cr; }
    if (p.step > sp) sp = p.step;
  }
  if (n == 0) return;
  rows->h.type = THUNDER_LIVE_EV_ROWS; rows->h.f = toFrame(st.t, sr_);
  post(rows, (int)(sizeof(thunder_live_ev_rows) + 8 * (size_t)n));
  posDirty_ = true; posRow_ = row; posStep_ = sp; posCr_ = cr; posF_ = rows->h.f;
}

// N1 (PADFLASH-DESIGN 2.1): AUDIO. The step's SEV_NOTE events (track >= 0) as NOTES records, in event order, 12 entries a record, at most 3 records; the rest is counted in notesDropped_. A stack buffer, post(), nothing else:
// no allocation, no lock, no log, nothing read from the Players. A record the full ring refused (post counts evtDropped_) counts its notes as dropped, too.
void LiveHost::notesPost(const SeqEvent* evs, int k, const SeqStep& st, const Song& song) {
  alignas(8) uint8_t buf[sizeof(thunder_live_ev_notes) + sizeof(thunder_live_notent) * THUNDER_LIVE_NOTES_MAX];
  thunder_live_ev_notes* rec = reinterpret_cast<thunder_live_ev_notes*>(buf);
  const int64_t sf = toFrame(st.t, sr_);
  auto fin = [](double x) { return std::isfinite(x) ? (float)x : 0.f; };
  int n = 0, recs = 0;
  auto flush = [&]() {
    if (n == 0) return;
    rec->h.type = THUNDER_LIVE_EV_NOTES; rec->h.f = sf; rec->n = (uint16_t)n; rec->rsv = 0; rec->dropped = notesDropped_;
    const uint32_t d0 = evtDropped_;
    post(rec, (int)(sizeof(thunder_live_ev_notes) + sizeof(thunder_live_notent) * (size_t)n));
    if (evtDropped_ != d0) notesDropped_ += (uint32_t)n;   // the ring refused the record: the next one's `dropped` says so
    n = 0; recs++;
  };
  for (int i = 0; i < k; i++) {
    const SeqEvent& e = evs[i];
    if (e.type != SEV_NOTE || e.track < 0) continue;
    if (n == THUNDER_LIVE_NOTES_MAX) flush();
    if (recs == THUNDER_LIVE_NOTES_RECS) { notesDropped_++; continue; }
    thunder_live_notent* en = reinterpret_cast<thunder_live_notent*>(buf + sizeof(thunder_live_ev_notes)) + n;
    const int ii = (e.ii == e.ii && e.ii >= 0 && e.ii < kNI && e.ii == (double)(int)e.ii) ? (int)e.ii : -1;
    const bool chop = (e.has & SH_CHOP) != 0 && std::isfinite(e.ofsSec) && std::isfinite(e.durSec);   // voice.cpp's own test
    const double g = e.gain * 255.0;
    en->df = (int32_t)std::max<int64_t>(INT32_MIN, std::min<int64_t>(INT32_MAX, toFrame(e.t, sr_) - sf));
    en->track = (int16_t)e.track;
    en->pad = (e.pad == e.pad && e.pad >= -1 && e.pad < 32767 && e.pad == (double)(int)e.pad) ? (int16_t)(int)e.pad : (int16_t)-1;
    en->ii = (int16_t)ii;
    en->flags = (uint8_t)((e.rev ? THUNDER_LIVE_NF_REV : 0) | (e.poly ? THUNDER_LIVE_NF_POLY : 0) | (e.acc ? THUNDER_LIVE_NF_ACC : 0) | (ii >= 0 && song.insts[ii].mo == 1 ? THUNDER_LIVE_NF_MIDI : 0) | (chop ? THUNDER_LIVE_NF_CHOP : 0));
    en->vel = (uint8_t)(g == g ? (g < 0 ? 0 : g > 255 ? 255 : (int)g) : 0);
    en->rate = fin(e.rate);
    en->ofs = chop ? fin(e.ofsSec) : fin(e.ofs);
    en->dur = chop ? fin(e.durSec) : 0.f;
    n++;
  }
  flush();
}

void LiveHost::heldRecord(double heldT, int64_t) {
  alignas(8) uint8_t buf[sizeof(thunder_live_ev_rows) + 8 * kSeqTracks];
  thunder_live_ev_rows* rows = reinterpret_cast<thunder_live_ev_rows*>(buf);
  std::memset(rows, 0, sizeof *rows);
  const SeqPos* hp = runner_.heldPos(); int n = 0;
  for (int t = 0; t < kSeqTracks; t++) {
    const SeqPos& p = hp[t]; if (!p.valid) continue;
    rows->valid |= (uint64_t)1 << t;
    thunder_live_ev_rowent ent; ent.row = (int16_t)p.row; ent.cr = (int16_t)p.cr; ent.step = (int16_t)p.step; ent.phrase = (int16_t)p.phrase;
    std::memcpy(buf + sizeof(thunder_live_ev_rows) + 8 * (size_t)n, &ent, 8); n++;
  }
  rows->h.type = THUNDER_LIVE_EV_HELD; rows->h.f = toFrame(heldT, sr_);
  post(rows, (int)(sizeof(thunder_live_ev_rows) + 8 * (size_t)n));
}

// F_DUMP_STEPS: the events of the step into the circular event array (no allocation), its head into the head ring. A step that does not fit is refused and counted.
void LiveHost::dumpCopy(const SeqEvent* evs, int k, const SeqStep& st, const Seq& sq, int64_t qStart) {
  const uint64_t tail = dumpTail_.load(std::memory_order_acquire);
  if (dumpWr_ + (uint64_t)k - tail > dumpEvCap_ || dumpHeads_->head.load(std::memory_order_relaxed) - dumpHeads_->tail.load(std::memory_order_acquire) >= 1024u) { dumpDropped_++; return; }
  for (int i = 0; i < k; i++) dumpEvs_[(size_t)((dumpWr_ + (uint64_t)i) % dumpEvCap_)] = evs[i];
  LiveDumpHead h; h.frame = qStart; h.t = st.t; h.bpm0 = st.bpm0; h.tks = st.tks; h.n = k; h.validMask = dumpWr_;   // validMask: the index of the first event
  h.cTime = sq.time(); h.cBase = sq.base(); h.cBt = sq.bt(); h.cBtT = sq.btT(); h.cBpm = sq.bpm();
  const bool ok = dumpHeads_->push(h); assert(ok); (void)ok;
  dumpWr_ += (uint64_t)k;
}

// ---- P4: MIDI -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// The scheduler's transport is driven DIRECTLY from the audio side (live.h MIDI; docs/port/U37-P4-NOTES.md): the Start / Stop queued by step 1 (play, stop) and the ENDED timer's Stop are issued right after midi_begin
// returns, before the step loop, with the quantum's `now`: the point at which a posted thunder_midi_start / _stop would have run (midi_api.cpp blockBegin), in the order the commands were applied.
void LiveHost::midiOp(bool start, int spp) {
  if (!midi_) return;
  if (nMidiOps_ == kMidiOps) { std::memmove(midiOps_, midiOps_ + 1, sizeof(MidiOp) * (size_t)(kMidiOps - 1)); nMidiOps_--; }
  midiOps_[nMidiOps_].start = start; midiOps_[nMidiOps_].spp = spp; nMidiOps_++;
}
void LiveHost::midiBegin(double t0, int64_t qStart) {
  midiOk_ = false;
  if (!midi_) return;
  // the web's frame() rule: the MIDI stop 0.3 s after the song's end (the state machine of live.h: STATE ENDED -> IDLE is posted by songEnded, step 7, from the same test)
  if (stateA_ == THUNDER_LIVE_STATE_ENDED && endStopAt_ >= 0 && t0 >= endStopAt_) midiOp(false, 0);
  const int rc = midi_begin(midi_, t0, std::min(1.0, (double)kLiveQuantum / sr_), std::min(2.0, std::max(0.0, (double)latencyFrames() / sr_)), mix_->audibleMask());
  if (rc < 0) {   // cannot happen with finite arguments (midi_host.h): counted; the first one panics the gear (the scheduler's own PANIC, not the control-ring call: this is the audio thread) and says so once
    nMidiOps_ = 0; midiBeginFailed_++;
    if (!midiBeginFailedOnce_) {
      midiBeginFailedOnce_ = true; midi_panic_now(midi_, t0);
      thunder_live_ev_error e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_ERROR; e.h.f = qStart; e.where = THUNDER_LIVE_WHERE_MIDI; e.code = rc; e.fatal = 0;
      post(&e, sizeof e);
    }
    assert(false && "midi_begin failed");
    return;
  }
  midiOk_ = true;
  MidiSched& ms = midi_sched(midi_);
  for (int i = 0; i < nMidiOps_; i++) { if (midiOps_[i].start) { ms.start(midiOps_[i].spp, t0); } else { midi_stop_now(midi_, t0); } }
  nMidiOps_ = 0;
}
void LiveHost::midiEnd(double t0) {
  if (!midi_ || !midiOk_) return;
  const Seq* sq = runner_.seq();
  if (!midi_end(midi_, t0, midiSeqT_, midiBpm_, sq != nullptr && sq->alive())) midiBeginFailed_++;
}

// Step 7: the sequencer ran out (once per play): Players::songOver, state ENDED, the 0.3 s timer; and the timer's end: IDLE, STOPPED arg 1.
void LiveHost::songEnded(double t0, int64_t qStart, const SeqPump& pr) {
  if (pr.ended && !songOverDone_ && runner_.seq()) {
    songOverDone_ = true;
    const double endT = runner_.seq()->time(); accrueFree(endT);   // MOD PHASE FREE: the song's end counts
    players_->songOver(runner_.seq()->endTime());  // C4: live voices still held let go at the end of the last step (endT is its start): booked at that sample, as the export
    stateA_ = THUNDER_LIVE_STATE_ENDED; endStopAt_ = std::max(t0, endT) + kEndStopSec;   // from the SONG's end (engine time), not from the quantum that found it
    thunder_live_ev_state e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_STATE; e.h.f = toFrame(endT, sr_); e.state = THUNDER_LIVE_ST_ENDED; e.arg = 0;
    post(&e, sizeof e);
    return;                                        // (the timer is judged from the next quantum on)
  }
  if (stateA_ == THUNDER_LIVE_STATE_ENDED && endStopAt_ >= 0 && t0 >= endStopAt_) {
    dropSeq();                                     // no sequencer exists in IDLE (seqGone() follows at the next quantum's adopt)
    endStopAt_ = -1; stateA_ = THUNDER_LIVE_STATE_IDLE;
    players_->seqGo(false, t0);               // the page's tStop 0.3 s after the end: sqGoAll(false) (the built-in sequencers stop)
    if (chains_) chains_->stop();                    // the page's frame() calls tStop 0.3 s after the song's end: chainsTempo with playing false (HELD keeps playing until the stop command, as the page's tp.on does)
    applyPdc(qStart, true);                          // the song is over: LATENCY COMP AUTO lets go (as a stop)
    postState(qStart, THUNDER_LIVE_ST_STOPPED, 1);   // (the MIDI stop was issued at step 4 of this quantum, midiBegin: the same test)
  }
}

// Step 8: the voices into the tracks' inputs, then the mixer and the meters (render.cpp:112-117 without the tap and the chains).
void LiveHost::render(double t0, int64_t qStart) {
  PF_MARK;
  if (chains_) chains_->beginBlock(qStart);   // C2 R11, FIRST: the ENGINE frame (a multiple of 128: both due rules are exact): the chc / tempo events due at or before this quantum reach the nodes before any node runs
  players_->render(mix_->inputsL(), mix_->inputsR(), kLiveQuantum, t0, qStart);
  PF_LAP(PF_PLAYERS);
  if (testTap_) testTap_(testTapUser_, *mix_, qStart);   // TEST ONLY (null in a product: one pointer test a quantum)
  float* const qL = q_.get(); float* const qR = q_.get() + kLiveQuantum;
  mix_->render(qL, qR, kLiveQuantum, t0);   // (the track effects, the master effects and the master chain run inside, through the hooks)
  PF_LAP(PF_MIX);
  if (metersOn_ && meterBank_) { meters_feed(*meterBank_, *mix_, qL, qR, kLiveQuantum); meterBank_->advance(kLiveQuantum, t0 + (double)kLiveQuantum / sr_); }   // render.cpp: after the mixer
  PF_LAP(PF_METERS);
  idleApply(qL, qR, kLiveQuantum);   // FADE OUT WHEN IDLE: the gain (1: nothing is touched)
  if (!dry_->busy()) dry_->idle(kLiveQuantum, qStart); else { dryLevel(dry_->render(qL, qR, kLiveQuantum, t0, qStart), qStart + kLiveQuantum); if (dry_->player().nReports()) playerReports(qStart); }   // N1: the dry bus, past the song's master and its idle fade; quiet: not called (bit-identical)
  if (click_.busy()) click_.render(qL, qR, kLiveQuantum, qStart);   // NC: after the master chain, the safety limiter and the meters; off and quiet: not called (bit-identical)
  if (tsActive_) trackScopeTaps(qStart);   // n1/track-analysers: the watched tracks' post-pan strips (off: this one branch)
  if (scopeOn_) scopeTap(qL, qR, qStart);   // n1/spectrum-tap: the last thing before the quantum is handed out: what a page master's analyser would hear (off: this one branch)
}

// Step 9: CLOCK (10 a second), POS (30 a second, while playing, when a step was played), LATE (4 a second, when a counter changed), the published numbers, the state.
void LiveHost::afterBlock(int64_t qStart) {
  if (qStart >= nextClockAt_) {
    thunder_live_ev_clock e; std::memset(&e, 0, sizeof e);
    e.h.type = THUNDER_LIVE_EV_CLOCK; e.h.f = qStart; e.wall_ns = wallNs_; e.sr = (int32_t)std::lround(sr_);
    e.out_lat = outLat_.load(std::memory_order_relaxed); e.under = (uint32_t)under_.load(std::memory_order_relaxed); e.evt_dropped = evtDropped_; e.late_cmds = cmdLate_; e.voices = players_->voices();
    { const int64_t lf = latencyFrames(); e.fx_lat = (int32_t)(lf < 0 ? 0 : lf > 0x7fffffff ? 0x7fffffff : lf); }   // the same figure stats.latency_frames publishes (P_LATENCY), read here on the audio thread: no lock, no allocation
    post(&e, sizeof e); nextClockAt_ = qStart + (int64_t)std::llround(sr_ / 10);
  }
  if (posDirty_ && stateA_ == THUNDER_LIVE_STATE_PLAYING && qStart >= nextPosAt_) {
    thunder_live_ev_pos e; std::memset(&e, 0, sizeof e);
    e.h.type = THUNDER_LIVE_EV_POS; e.h.f = posF_; e.row = posRow_; e.step = posStep_; e.cr = posCr_; e.bpm10 = runner_.seq() ? (int32_t)std::lround(runner_.seq()->bpm() * 10) : 0;
    post(&e, sizeof e); nextPosAt_ = qStart + (int64_t)std::llround(sr_ / 30); posDirty_ = false;
  }
  const PlayerStats& ps = players_->stats();
  uint32_t mLate[3] = {0, 0, 0};
  if (midi_) { const MidiStats& ms = midi_sched(midi_).stats(); mLate[0] = (uint32_t)ms.lateNotes; mLate[1] = (uint32_t)ms.lateTicks; mLate[2] = (uint32_t)ms.mayHang; }
  const bool mChanged = mLate[0] != midiLateLast_[0] || mLate[1] != midiLateLast_[1] || mLate[2] != midiLateLast_[2];
  if (qStart >= nextLateAt_ && (lateLast_[0] != (uint32_t)ps.notesLate || lateLast_[1] != (uint32_t)runner_.skips() || mChanged)) {
    thunder_live_ev_late e; std::memset(&e, 0, sizeof e);
    e.h.type = THUNDER_LIVE_EV_LATE; e.h.f = qStart; e.notes_late = (uint32_t)ps.notesLate; e.runner_skips = (uint32_t)runner_.skips();
    e.midi_late_notes = mLate[0]; e.midi_late_ticks = mLate[1]; e.midi_may_hang = mLate[2];
    post(&e, sizeof e); lateLast_[0] = (uint32_t)ps.notesLate; lateLast_[1] = (uint32_t)runner_.skips(); nextLateAt_ = qStart + (int64_t)std::llround(sr_ / 4);
    midiLateLast_[0] = mLate[0]; midiLateLast_[1] = mLate[1]; midiLateLast_[2] = mLate[2];
  }
  postMeters();
  postFxMeters(qStart + kLiveQuantum);   // M1
  postChainsMeters(qStart + kLiveQuantum);   // M3
  postChainsTel(qStart + kLiveQuantum);   // n1/chains-readouts (nothing when no one watches: one flag test)
  postMasterMeters(qStart + kLiveQuantum);   // M2
  copyFxTel();   // ML: the pump windows' reports (nothing when none is watched)
  publish();
  state_.store(stateA_, std::memory_order_release);
}

void LiveHost::publish() {
  const PlayerStats& ps = players_->stats();
  auto S = [&](int i, uint64_t v) { pub_[i].store(v, std::memory_order_relaxed); };
  S(P_FRAMES, (uint64_t)(qFrame_ + off_)); S(P_ORIGIN, (uint64_t)origin_); S(P_QUANTA, quanta_); S(P_CALLS, calls_); S(P_STEPS, steps_); S(P_EVENTS, events_);
  S(P_SEQDROP, std::max<uint64_t>(pub_[P_SEQDROP].load(std::memory_order_relaxed), seqDropBase_ + (runner_.seq() ? runner_.seq()->dropped() : 0)));
  S(P_SKIPS, runner_.skips()); S(P_CMDS, cmdsApplied_); S(P_DUMPDROP, dumpDropped_);
  S(P_VOICES, (uint64_t)players_->voices()); S(P_PEAKV, (uint64_t)ps.peakAll);
  S(P_NOTES, (uint64_t)ps.notes); S(P_NPLAYED, (uint64_t)ps.notesPlayed); S(P_NLATE, (uint64_t)ps.notesLate); S(P_NNOPAD, (uint64_t)ps.notesNoPad); S(P_NLIVE, (uint64_t)ps.notesLive); S(P_NSF, (uint64_t)ps.notesSf);
  S(P_NVARMISS, (uint64_t)ps.notesVarMissing); S(P_NSTRETCH, (uint64_t)ps.notesStretched); S(P_EVIGN, (uint64_t)st_.eventsIgnored);
  S(P_NLIVEPLAYED, (uint64_t)ps.notesLivePlayed); S(P_NSTEXACT, (uint64_t)ps.notesStretchExact); S(P_NSTSTALE, (uint64_t)ps.notesStretchStale); S(P_STASKDROP, (uint64_t)ps.stretchAskDropped);
  S(P_CMDLATE, cmdLate_); S(P_CLEARED, cmdsCleared_); S(P_NOSEQ, cmdsNoSeq_); S(P_EVTDROP, evtDropped_); S(P_EVTCRIT, evtCritDropped_); S(P_REANCH, reanchors_); S(P_PREP, (uint64_t)thread_prepares_);
  S(P_LATENCY, (uint64_t)(int64_t)latencyFrames());
  S(P_MIDIFAIL, midiBeginFailed_); S(P_MIDIHANG, midi_ ? midi_sched(midi_).stats().mayHang : 0);
  if (fxBank_) { uint64_t rm = 0, fb = 0; for (int t = 0; t <= kSongNT; t++) { rm += fxBank_->host(t).audioRemakes(); fb += fxBank_->host(t).failedBlock(); } S(P_FXREMAKE, rm); S(P_FXFAIL, fb); S(P_FXADOPT, fxBank_->spareAdopts()); S(P_FXSPDROP, fxBank_->spareDropped()); }
  if (chains_) { const ChainsHostStats cs = chains_->audioStats(); S(P_CHSTALE, chStale_); S(P_CHBLOCKS, cs.blocks); S(P_CHFAILED, cs.failedBlocks); S(P_CHEVENTS, cs.eventsApplied); S(P_CHDROPPED, cs.droppedEvents); S(P_CHBAD, cs.badEvents); S(P_CHNONODE, cs.chcNoNode); S(P_CHMISMATCH, cs.feedMismatch); S(P_CHNODES, (uint64_t)chains_->audioNodes()); }   // (the audio side's own fields: stats() is never called here)
  const LiveStats ls = players_->live().stats(); S(P_LIVEFAIL, players_->live().failedNodes()); S(P_LIVELATE, ls.late);
}

// ---- records ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// post(): `rec` starts with a thunder_live_ev_head with `type` and `f` set; this fills `bytes` and `seq` (counted over ALL records, dropped ones too: a gap shows a loss) and pushes into the critical ring (STATE, HELD,
// SONG, PADS, ERROR) or the ordinary one. A full ring refuses the NEWEST record and counts it (live.h, EVENTS). Audio thread: a stack copy and a release store, nothing else.
void LiveHost::post(void* rec, int bytes) {
  thunder_live_ev_head* h = static_cast<thunder_live_ev_head*>(rec);
  h->bytes = (uint16_t)bytes; h->seq = ++evSeq_; h->f += off_;   // the one place an ENGINE frame becomes a HOST frame
  const bool crit = h->type == THUNDER_LIVE_EV_STATE || h->type == THUNDER_LIVE_EV_HELD || h->type == THUNDER_LIVE_EV_SONG || h->type == THUNDER_LIVE_EV_PADS
                    || (h->type == THUNDER_LIVE_EV_PLAYER && static_cast<const thunder_live_ev_player*>(rec)->state <= THUNDER_LIVE_PLAYER_ENDED)   // N4: an end the page never hears of leaves its Play button lit
                    || (h->type == THUNDER_LIVE_EV_ERROR && static_cast<const thunder_live_ev_error*>(rec)->fatal != 0);   // non-fatal ERRORs share the ordinary ring (F3)
  LiveEvSlot s; s.bytes = (uint16_t)bytes; std::memcpy(s.data, rec, (size_t)bytes);
  const bool ok = crit ? evCrit_.push(s) : evRing_.push(s);
  if (!ok) { evtDropped_++; if (crit) evtCritDropped_++; }
}
void LiveHost::postState(int64_t f, int state, int arg) {
  thunder_live_ev_state e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_STATE; e.h.f = f; e.state = state; e.arg = arg; post(&e, sizeof e);
}
void LiveHost::postSong(int64_t rev, int64_t f) {
  thunder_live_ev_song e; std::memset(&e, 0, sizeof e); e.h.type = THUNDER_LIVE_EV_SONG; e.h.f = f; e.rev = rev; post(&e, sizeof e);
}

// =========================================================================================================================================================================================================
// MIDI CLOCK FOLLOW (n1/clock-follow; live.h section 10; clock_follow.h; docs/port/CLOCK-FOLLOW-NOTES.md)
// =========================================================================================================================================================================================================
int LiveHost::clockEnable(bool on) {
  LiveCmd c; c.type = LiveCmdType::ClockCfg; c.i0 = on ? 1 : 0;
  const int rc = push(c);
  if (rc != THUNDER_LIVE_OK) return rc;
  clkOn_.store(on, std::memory_order_release);   // the reader thread's ring opens (or closes) now; what was queued before is judged by the audio side (ca_.on), which starts from nothing at the command
  if (!on) { clkPend_.kind = 0; clkPendTries_ = 0; }
  return THUNDER_LIVE_OK;
}

int LiveHost::clockPlan(const thunder_live_play_opts* o, const thunder_live_clock_row* rows, int n) {
  if (n < 0 || n > THUNDER_LIVE_CLOCK_ROWS_MAX || (n > 0 && !rows)) return THUNDER_LIVE_E_ARG;
  if (o) {
    if (o->reserved0 != 0 || o->mode < THUNDER_LIVE_MODE_SONG || o->mode > THUNDER_LIVE_MODE_PHRASE || o->row < 0 || o->row > 255 || o->track < 0 || o->track >= THUNDER_LIVE_TRACKS || o->sect < -1 || o->phrase < -1
        || (o->has_loop && (o->loop_y0 < 0 || o->loop_y1 < o->loop_y0)) || o->spp < -1 || o->spp > 16383 || o->pdc_mode < 0 || o->pdc_mode > 2 || o->count_in < 0 || o->count_in > 8 || o->reserved1 != 0
        || ((o->test_once != 0 || o->test_sim != 0) && !(flags_ & THUNDER_LIVE_F_DUMP_STEPS))) return THUNDER_LIVE_E_ARG;
  }
  for (int i = 0; i < n; i++) if (rows[i].reserved != 0 || rows[i].row < 0 || rows[i].row > 255 || !std::isfinite(rows[i].beat) || rows[i].beat < 0) return THUNDER_LIVE_E_ARG;
  std::vector<ClockRow> v((size_t)n);   // may throw bad_alloc: ctl() answers E_MEMORY, nothing changed
  for (int i = 0; i < n; i++) { v[(size_t)i].row = rows[i].row; v[(size_t)i].reserved = 0; v[(size_t)i].beat = rows[i].beat; }
  clkRows_.swap(v);
  if (o) { clkPlan_ = *o; clkHasPlan_ = true; } else clkHasPlan_ = false;
  return THUNDER_LIVE_OK;
}

// CLOCK-IN thread. One record into the ring; nothing else.
int LiveHost::clockIn(uint64_t src, const uint8_t* b, int n, int64_t ns, int64_t hostFrame) {
  if (!b || n < 1 || n > 3 || ns < 0 || hostFrame < -1) return THUNDER_LIVE_E_ARG;
  const uint8_t st = b[0];
  const bool real = st == 0xF8 || st == 0xFA || st == 0xFB || st == 0xFC;
  if (!real && !(st == 0xF2 && n == 3)) return THUNDER_LIVE_OK;   // anything else: not ours (the page ignores it too)
  if (!clkOn_.load(std::memory_order_acquire)) return THUNDER_LIVE_E_STATE;
  ClockRec r; r.ns = ns; r.hostFrame = hostFrame; r.src = src; r.st = st; r.d1 = n > 1 ? (uint8_t)(b[1] & 127) : 0; r.d2 = n > 2 ? (uint8_t)(b[2] & 127) : 0; r.pad = 0;
  if (!clk_.push(r)) { clkDropped_.fetch_add(1, std::memory_order_relaxed); return THUNDER_LIVE_E_BUSY; }
  return THUNDER_LIVE_OK;
}

int LiveHost::clockStatus(thunder_live_clock_status* out) const {
  thunder_live_clock_status s; std::memset(&s, 0, sizeof s);
  s.size = (uint32_t)sizeof s; s.on = clkOn_.load(std::memory_order_relaxed) ? 1 : 0; s.running = clkRun_.load(std::memory_order_relaxed); s.slave = clkSlave_.load(std::memory_order_relaxed); s.ext_bpm = clkExt_.load(std::memory_order_relaxed);
  s.ticks = clkTicks_.load(std::memory_order_relaxed); s.dropped = clkDropped_.load(std::memory_order_relaxed); s.ignored = clkIgnored_.load(std::memory_order_relaxed);
  s.starts = clkStarts_.load(std::memory_order_relaxed); s.continues = clkConts_.load(std::memory_order_relaxed); s.stops = clkStops_.load(std::memory_order_relaxed);
  s.no_plan = clkNoPlan_.load(std::memory_order_relaxed); s.play_errors = clkPlayErr_.load(std::memory_order_relaxed); s.req_dropped = clkReqDrop_.load(std::memory_order_relaxed);
  uint32_t want = 0; std::memcpy(&want, out, sizeof want);
  const size_t n = want < sizeof s ? (size_t)want : sizeof s;
  if (n < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  std::memcpy(out, &s, n); std::memcpy(out, &want, sizeof want);   // `size` stays the caller's
  return THUNDER_LIVE_OK;
}

// AUDIO THREAD, step 1b of the quantum. Fixed arrays, no allocation, no lock, no log.
void LiveHost::clockBlock(int64_t qStart) {
  ClockRec r;
  while (clk_.pop(r)) {
    if (!ca_.on) continue;   // follow is off (or the ClockCfg that turned it on has not been applied yet): the record is dropped
    clockTick(r, qStart);
  }
}

void LiveHost::clockPost(int kind, double P) {
  ClockReq q; q.kind = kind; q.pad = 0; q.P = P;
  if (!clkReq_.push(q)) clkReqDrop_.fetch_add(1, std::memory_order_relaxed);
}

void LiveHost::clockTick(const ClockRec& r, int64_t qStart) {
  const double ms = (double)r.ns / 1e6;
  if (!ca_.src.from(r.src, ms)) { clkIgnored_.fetch_add(1, std::memory_order_relaxed); return; }
  if (r.st == 0xF2) { ca_.inSpp = (int)r.d1 | ((int)r.d2 << 7); return; }   // latched; Continue uses it once
  Seq* sq = runner_.seq();
  const bool playing = sq && stateA_ == THUNDER_LIVE_STATE_PLAYING;
  if (r.st == 0xFA || r.st == 0xFB) {
    ca_.inK = 0; ca_.run = true; ca_.inOff = 0;
    const double P = r.st == 0xFB ? ca_.inSpp / 4.0 : 0.0; ca_.inSpp = 0;
    ca_.slave = true;
    clkRun_.store(1, std::memory_order_relaxed); clkSlave_.store(1, std::memory_order_relaxed);
    if (r.st == 0xFB) clkConts_.fetch_add(1, std::memory_order_relaxed); else clkStarts_.fetch_add(1, std::memory_order_relaxed);
    clockPost(r.st == 0xFB ? 2 : 1, P);
    return;
  }
  if (r.st == 0xFC) {
    ca_.run = false; clkRun_.store(0, std::memory_order_relaxed);
    clkStops_.fetch_add(1, std::memory_order_relaxed);
    if (ca_.slave) {
      if (playing) { LiveCmd c; c.type = LiveCmdType::Stop; c.at = -1; applyOne(c, qStart); if (clearPend_) { clearPend_ = false; clearWaiting(qStart); } }   // the STOP command's own code
      else clockPost(3, 0);   // a play may still be on its way (the request is with the control side): cancel it there
    }
    ca_.slave = false; clkSlave_.store(0, std::memory_order_relaxed);
    return;
  }
  if (r.st != 0xF8) return;   // FD (undefined) and the rest: the page returns here too
  clkTicks_.fetch_add(1, std::memory_order_relaxed);
  double bpm = 0;
  const bool ok = ca_.est.push(ms, &bpm);
  if (ca_.run) ca_.inK++;
  if (!ok) return;
  ca_.ext = bpm; clkExt_.store(bpm, std::memory_order_relaxed);
  if (ca_.inK % 6) return;   // act every sixteenth
  double target = bpm;
  if (playing && ca_.slave && ca_.run && sq->hasBtT() && r.hostFrame >= 0) {
    const double ta = (double)(r.hostFrame - (int64_t)outLat_.load(std::memory_order_relaxed) - off_) / sr_;   // the frame RENDERED at the tick's time, less the output latency: the beat that is HEARD with the tick
    const double ours = sq->bt() + (ta - sq->btT()) * sq->bpm() / 60.0;
    double err = (double)(ca_.inK - 1) / 24.0 + ca_.inOff - ours;
    if (std::fabs(err) < 1e-9) err = 0;   // NOT the page's: below a billionth of a beat the compare is float noise (125.00000000000003 for 125); a steady clock then runs the song at exactly the clock's tempo
    target = clock_phase(bpm, err);
  }
  if (playing) sq->setBpm(target);   // the page's setTempoLive: the Seq runs the exact value
}

// CONTROL (collect). A latched Start / Continue becomes a normal play(); a Stop cancels what is on its way.
void LiveHost::clockService() {
  if (clkInService_ || linkInService_) return;   // play() calls collect(): not again (n1/link-engine: nor inside a Link peer's start)
  clkInService_ = true;
  struct Guard { bool& f; ~Guard() { f = false; } } guard{clkInService_};
  for (;;) {
    if (clkPend_.kind == 0) { if (!clkReq_.pop(clkPend_)) return; clkPendTries_ = 0; }
    const ClockReq q = clkPend_;
    if (q.kind == 3) { if (controlPlaying_) stop(-1); clkPend_.kind = 0; continue; }
    // Start / Continue
    thunder_live_play_opts o; std::memset(&o, 0, sizeof o);
    if (clkHasPlan_) o = clkPlan_; else if (clkHasLast_) o = clkLast_; else { o.size = sizeof o; o.mode = THUNDER_LIVE_MODE_SONG; o.spp = -1; o.pdc_mode = 1; }
    if (!clkHasPlan_ && !clkHasLast_) clkNoPlan_.fetch_add(1, std::memory_order_relaxed);
    o.t0 = THUNDER_LIVE_NOW; o.count_in = 0; o.spp = -1; o.test_once = 0; o.test_sim = 0;
    double inOff = 0;
    if (q.kind == 2 && q.P > 0) {
      const int k = clock_row_at(clkRows_.data(), (int)clkRows_.size(), q.P);
      if (k >= 0) { o.mode = THUNDER_LIVE_MODE_SONG; o.row = clkRows_[(size_t)k].row; inOff = q.P - clkRows_[(size_t)k].beat; }
    }
    if (controlPlaying_) { const int sr = stop(-1); if (sr == THUNDER_LIVE_E_BUSY && clkPendTries_++ < 400) return; }   // (the page's tStop(true) first); try again at the next collect
    clkViaService_ = true;
    const int rc = play(o);
    clkViaService_ = false;
    if (rc == THUNDER_LIVE_E_BUSY && clkPendTries_++ < 400) return;   // a ring is full: the request waits for the next collect
    clkPend_.kind = 0;
    if (rc != THUNDER_LIVE_OK) { clkPlayErr_.fetch_add(1, std::memory_order_relaxed); continue; }
    const double ext = clkExt_.load(std::memory_order_relaxed);
    if (ext > 0) bpm(ext, -1);   // the page: `if (mx.ext) setTempoLive(mx.ext)`; behind the Play in the ring
    LiveCmd c; c.type = LiveCmdType::ClockSlave; c.i0 = 1; c.x = inOff; push(c);
  }
}


// =========================================================================================================================================================================================================
// ABLETON LINK FOLLOW (n1/link-engine; live.h section 13; link_follow.h; docs/port/LINK-FOLLOW-NOTES.md). The page's "ABLETON LINK" block, on the audio thread, from the samples the shell's audio callback captures.
// =========================================================================================================================================================================================================
int LiveHost::linkEnable(bool on) {
  LiveCmd c; c.type = LiveCmdType::LinkCfg; c.i0 = on ? 1 : 0;
  const int rc = push(c);
  if (rc != THUNDER_LIVE_OK) return rc;
  linkOnCtl_ = on;
  if (!on) { linkPend_.kind = 0; linkPendTries_ = 0; }
  return THUNDER_LIVE_OK;
}

// AUDIO, between process calls (the same thread): the newest sample. Plain stores: the quantum reads them on this thread.
int LiveHost::linkAudio(const thunder_live_link_tl& in) {
  const double q = in.quantum == 0 ? 4.0 : in.quantum;
  if (in.frame < 0 || in.frame > kMaxHostFrame || !std::isfinite(in.beat) || !std::isfinite(in.play_beat) || !(in.tempo >= 20 && in.tempo <= 999) || !(q >= 1 && q <= 16)
      || in.playing < 0 || in.playing > 1 || in.sync < 0 || in.sync > 1 || in.peers < 0) return THUNDER_LIVE_E_ARG;
  LinkTimeline& t = la_.tl;
  t.frame = in.frame; t.beat = in.beat; t.tempo = in.tempo; t.q = q; t.playBeat = in.play_beat; t.peers = in.peers; t.playing = in.playing != 0; t.sync = in.sync != 0;
  la_.have = true; la_.fresh = true; la_.tlQ = quanta_;
  lkSamples_.fetch_add(1, std::memory_order_relaxed);
  return THUNDER_LIVE_OK;
}

int LiveHost::linkTake(thunder_live_link_req* out) {
  if (la_.nRq == 0) return 0;
  thunder_live_link_req r = la_.rq[0];
  for (int i = 1; i < la_.nRq; i++) la_.rq[i - 1] = la_.rq[i];
  la_.nRq--;
  uint32_t want = 0; std::memcpy(&want, out, sizeof want);
  const size_t n = want < sizeof r ? (size_t)want : sizeof r;
  r.size = want; std::memcpy(out, &r, n);
  return 1;
}

int LiveHost::linkStatus(thunder_live_link_status* out) const {
  thunder_live_link_status s; std::memset(&s, 0, sizeof s);
  s.size = (uint32_t)sizeof s; s.on = lkOn_.load(std::memory_order_relaxed); s.live = lkLive_.load(std::memory_order_relaxed); s.peers = lkPeers_.load(std::memory_order_relaxed);
  s.tempo = lkTempo_.load(std::memory_order_relaxed); s.seq_bpm = lkSeqBpm_.load(std::memory_order_relaxed); s.nudge = lkNudge_.load(std::memory_order_relaxed); s.err_ms = lkErr_.load(std::memory_order_relaxed);
  s.seq_beat = lkSeqBeat_.load(std::memory_order_relaxed); s.seq_beat_frame = lkSeqBeatF_.load(std::memory_order_relaxed); s.start_frame = lkStartF_.load(std::memory_order_relaxed); s.start_beat = lkStartBeat_.load(std::memory_order_relaxed);
  s.samples = lkSamples_.load(std::memory_order_relaxed); s.starts = lkStarts_.load(std::memory_order_relaxed); s.peer_starts = lkPeerStarts_.load(std::memory_order_relaxed); s.peer_stops = lkPeerStops_.load(std::memory_order_relaxed);
  s.stop_reqs = lkStopReqs_.load(std::memory_order_relaxed); s.tempo_follows = lkTempoF_.load(std::memory_order_relaxed); s.drift_steps = lkDrifts_.load(std::memory_order_relaxed);
  s.req_dropped = lkReqDrop_.load(std::memory_order_relaxed); s.play_errors = lkPlayErr_.load(std::memory_order_relaxed);
  uint32_t want = 0; std::memcpy(&want, out, sizeof want);
  const size_t n = want < sizeof s ? (size_t)want : sizeof s;
  if (n < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  std::memcpy(out, &s, n); std::memcpy(out, &want, sizeof want);
  return THUNDER_LIVE_OK;
}

bool LiveHost::linkLive() const {
  return la_.on && la_.have && !ca_.slave && (double)(quanta_ - la_.tlQ) * kLiveQuantum <= kLinkStaleS * sr_;
}

void LiveHost::linkPush(int kind, double engineT, bool play) {
  if (la_.nRq >= 8) { lkReqDrop_.fetch_add(1, std::memory_order_relaxed); return; }
  thunder_live_link_req& r = la_.rq[la_.nRq++];
  std::memset(&r, 0, sizeof r); r.size = sizeof r; r.kind = kind; r.play = play ? 1 : 0;
  r.frame = (int64_t)std::llround(engineT * sr_) + off_;
}

// AUDIO, step 1c of the quantum. No allocation, no lock, no log.
void LiveHost::linkBlock(int64_t qStart) {
  if (!la_.on) return;
  const bool live = linkLive();
  lkLive_.store(live ? 1 : 0, std::memory_order_relaxed);
  if (!live) { la_.fresh = false; return; }   // (a MIDI clock plays us, or no fresh sample: the page's lkLive; transitions seen meanwhile are not acted on, as the page's lkState returns while mx.slave)
  Seq* sq = runner_.seq();
  const bool playing = sq && stateA_ == THUNDER_LIVE_STATE_PLAYING;
  const LinkTimeline& tl = la_.tl;
  const double tF = linkTFrame(), now = (double)qStart / sr_;
  if (la_.fresh) {
    la_.fresh = false;
    lkTempo_.store(tl.tempo, std::memory_order_relaxed); lkPeers_.store(tl.peers, std::memory_order_relaxed);
    // TEMPO (the page's lkState: a change in the session, by a peer or the first sample after joining, is ours too)
    if (!la_.haveLt || std::fabs(tl.tempo - la_.lt) > 1e-4) {
      la_.lt = tl.tempo; la_.haveLt = true; la_.d.r = 0;
      if (playing) { sq->setBpm(tl.tempo); lkTempoF_.fetch_add(1, std::memory_order_relaxed); if (sq->hasBtT()) { la_.catchEnd = sq->btT() + kLinkCatchBeats * 60.0 / tl.tempo; la_.catchBt = -1; } }   // CATCH-UP (not the page's: see below)
    }
    // START / STOP SYNC (the page's lkState, from the second sample on)
    if (tl.sync && la_.havePlay) {
      if (tl.playing && !la_.wasPlaying && stateA_ == THUNDER_LIVE_STATE_IDLE) {
        double b = link_next_bar(tl.playBeat, tl.q);
        if (link_time_of(tl, tF, b) < now + kLinkLateS) b = link_next_bar(link_beat_at(tl, tF, now + kLinkStartLeadS), tl.q);   // that bar has passed (or is too close to book): the next one
        LinkReq r; r.kind = 1; r.pad = 0; r.beat = b;
        if (!linkReq_.push(r)) lkReqDrop_.fetch_add(1, std::memory_order_relaxed); else lkPeerStarts_.fetch_add(1, std::memory_order_relaxed);
      } else if (!tl.playing && la_.wasPlaying && stateA_ != THUNDER_LIVE_STATE_IDLE) {
        la_.peerStop = true;
        LiveCmd c; c.type = LiveCmdType::Stop; c.at = -1; applyOne(c, qStart); if (clearPend_) { clearPend_ = false; clearWaiting(qStart); }   // the STOP command's own code (no request back: the page's lk.peerStop)
        la_.peerStop = false;
        lkPeerStops_.fetch_add(1, std::memory_order_relaxed);
        sq = nullptr;
      }
    }
    la_.wasPlaying = tl.playing; la_.havePlay = true;
  }
  if (!sq || stateA_ != THUNDER_LIVE_STATE_PLAYING) { lkSeqBpm_.store(0, std::memory_order_relaxed); return; }
  lkSeqBpm_.store(sq->bpm(), std::memory_order_relaxed);
  if (!sq->hasBtT()) return;
  lkSeqBeat_.store(sq->bt(), std::memory_order_relaxed); lkSeqBeatF_.store(sq->btT() * sr_ + (double)off_, std::memory_order_relaxed);
  // CATCH-UP after a tempo change (NOT the page's: there the steps already booked at the old tempo, up to the 0.25 s look-ahead, leave an error of ~30 ms that the 0.5 % nudge takes seconds to close). At every newly
  // booked step until the error is under 0.5 ms: the rate that closes it by catchEnd (3 beats after the change; never less than 0.3 s ahead), at most +-4 % (the page's gross catch-up limit). The learnt rate
  // (d.i) is kept; the once-a-second PI resumes after.
  if (la_.catchEnd > 0) {
    if (sq->bt() != la_.catchBt) {
      la_.catchBt = sq->bt();
      const double lt = tl.tempo, ms = link_wrap(link_beat_at(tl, tF, sq->btT()) - sq->bt(), tl.q) * 60000.0 / lt;
      lkErr_.store(ms, std::memory_order_relaxed);
      if (std::fabs(ms) < 0.5 || sq->btT() > la_.catchEnd + 2.0) { la_.catchEnd = 0; la_.d.r = la_.d.i; la_.nextDriftQ = quanta_ + (uint64_t)std::ceil(kLinkDriftPeriodS * sr_ / kLiveQuantum); }
      else la_.d.r = link_clamp(ms / 1000.0 / std::max(la_.catchEnd - sq->btT(), kLinkCatchMinS), -0.04, 0.04);
      sq->setBpm(lt * (1 + la_.d.r)); lkNudge_.store(la_.d.r, std::memory_order_relaxed);
    }
    return;
  }
  // DRIFT (the page's lkDrift, once a second): Link's beat at our newest booked beat, less that beat, in the bar
  if (quanta_ < la_.nextDriftQ) return;
  la_.nextDriftQ = quanta_ + (uint64_t)std::ceil(kLinkDriftPeriodS * sr_ / kLiveQuantum);
  const double lt = tl.tempo, spb = 60000.0 / lt;
  const double err = link_wrap(link_beat_at(tl, tF, sq->btT()) - sq->bt(), tl.q), ms = err * spb;
  la_.d.step(ms, spb);
  sq->setBpm(lt * (1 + la_.d.r));   // not a tempo change: the effects' times stay (the page: tp.seq.bpm, not setTempoLive)
  lkErr_.store(ms, std::memory_order_relaxed); lkNudge_.store(la_.d.r, std::memory_order_relaxed); lkDrifts_.fetch_add(1, std::memory_order_relaxed);
}

// AUDIO (tryStartPlay, after the runner started on the play's Seq). The page's lkPlan + lkStarted. *t0 = the engine time of the first count-in click (the song's first beat when there is none).
bool LiveHost::linkStart(PlayPlan* p, int64_t qStart, bool wasOn, double* t0) {
  Seq* sq = runner_.seq();
  if (!sq || !linkLive()) return false;
  const LinkTimeline& tl = la_.tl;
  const double tF = linkTFrame(), now = (double)qStart / sr_;
  sq->setBpm(tl.tempo); la_.lt = tl.tempo; la_.haveLt = true; la_.d.r = 0; la_.catchEnd = 0;   // Link's exact tempo (the page's lkStarted)
  const double ci = (double)p->countIn * 60.0 / tl.tempo;
  double first;   // the song's first beat, engine time
  if (p->link == 2) {
    first = link_time_of(tl, tF, p->linkBeat);
    if (first < now + ci + 0.01) first = link_time_of(tl, tF, link_next_bar(link_beat_at(tl, tF, now + kLinkStartLeadS + ci), tl.q));   // the control side came late: the next bar
  } else {
    double soon = now + kLinkStartLeadS;
    if (p->t0 >= 0) soon = std::max(soon, (double)(p->t0 - off_) / sr_);
    soon += ci;
    first = tl.peers > 0 ? link_time_of(tl, tF, link_next_bar(link_beat_at(tl, tF, soon), tl.q)) : soon;
    linkPush(1, first, tl.sync && !wasOn);   // ours: alone, Link's bar moves to our start; start/stop sync tells the peers
  }
  *t0 = first - ci;
  la_.nextDriftQ = quanta_ + (uint64_t)std::ceil(kLinkDriftPeriodS * sr_ / kLiveQuantum);
  lkStartF_.store(first * sr_ + (double)off_, std::memory_order_relaxed); lkStartBeat_.store(link_beat_at(tl, tF, first), std::memory_order_relaxed);
  lkStarts_.fetch_add(1, std::memory_order_relaxed);
  return true;
}

// CONTROL (collect). A peer's start becomes a normal play() whose first beat the audio side puts on Link beat `beat`.
void LiveHost::linkService() {
  if (linkInService_ || clkInService_) return;   // play() calls collect(): not again, nor inside a clock Start's play
  linkInService_ = true;
  struct Guard { bool& f; ~Guard() { f = false; } } guard{linkInService_};
  for (;;) {
    if (linkPend_.kind == 0) { if (!linkReq_.pop(linkPend_)) return; linkPendTries_ = 0; }
    const LinkReq q = linkPend_;
    if (!linkOnCtl_ || playOut_ > 0 || state_.load(std::memory_order_acquire) != THUNDER_LIVE_STATE_IDLE) { linkPend_.kind = 0; continue; }   // off since, or a play is on its way / running: the page's `!tp.on` (not controlPlaying_: a peer's STOP on the audio side leaves it set)
    thunder_live_play_opts o; std::memset(&o, 0, sizeof o);
    if (clkHasPlan_) o = clkPlan_; else if (clkHasLast_) o = clkLast_; else { o.size = sizeof o; o.mode = THUNDER_LIVE_MODE_SONG; o.spp = -1; o.pdc_mode = 1; }
    o.t0 = THUNDER_LIVE_NOW; o.count_in = 0; o.spp = -1; o.test_once = 0; o.test_sim = 0;
    linkViaService_ = true; linkViaBeat_ = q.beat;
    const int rc = play(o);
    linkViaService_ = false; linkViaBeat_ = 0;
    if (rc == THUNDER_LIVE_E_BUSY && linkPendTries_++ < 400) return;   // a ring is full: the request waits for the next collect
    linkPend_.kind = 0;
    if (rc != THUNDER_LIVE_OK) lkPlayErr_.fetch_add(1, std::memory_order_relaxed);
  }
}

}  // namespace thunder
