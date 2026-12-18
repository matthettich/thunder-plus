// C1: see chost.h.
#include "chains/chost.h"
#include "rt/jsmath.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>

namespace thunder {

using chains::ChainsNode;

ChainsPlan::~ChainsPlan() {
  assert(settled_ || noop_);   // a plan destroyed while in flight leaves the host's inFlight_ set (chost.h, protocol 3)
  for (int i = 0; i < nTrk_; i++) { delete trk_[i].fresh; if (trk_[i].patch) chains::chains_free_patch(trk_[i].patch); }
  for (int i = 0; i < nOldNode_; i++) delete oldNode_[i];
  for (int i = 0; i < nOldPatch_; i++) if (oldPatch_[i]) chains::chains_free_patch(oldPatch_[i]);
}

ChainsHost::ChainsHost(double sampleRate, size_t budgetBytes, bool live) : sr_(sampleRate), q_(128.0 / sampleRate), budget_(budgetBytes ? budgetBytes : kChainsHostDefaultBudget), live_(live), ev_(new (std::nothrow) Ev[kChainsHostEvents]),
      sendBuf_(new (std::nothrow) float[(size_t)(1 + kSongNT) * chains::kSends * chains::kBlock]()),   // C3: the sends (about 135 KB), zeroed
      xfBuf_(new (std::nothrow) float[(size_t)4 * chains::kBlock]()) {   // n1/chn-ramp: the dry pair and the old node's pair
  if (live_) takes_.reserve(kChainsHostTakes);   // C4 (control thread, before any audio)
  { const long n = std::lround(0.02 * sampleRate); xfN_ = n > 0 ? (int)n : 1; }   // the page's XF = 0.02 s
}   // (on the heap: a 1 MB stack (MSVC) must not hold 160 KB per host)
void ChainsHost::serviceNan() { for (int t = 0; t < kSongNT; t++) if (ctlNode_[t]) ctlNode_[t]->engine().serviceNanRemakes(); }
void ChainsHost::serviceSpares() {
  { chains::ChainsNode* g; while (grave_.pop(g)) { drainNode(g); delete g; } }   // n1/chn-ramp: the old nodes whose fade ended (their takes first, as settle() does for a removed node)
  for (int t = 0; t < kSongNT; t++) if (ctlNode_[t]) { chains::ChainsEngine& e = ctlNode_[t]->engine(); e.drainTakes(); e.serviceSparesOf(e.currentPatch()); } }   // C4 (chost.h); the Resample takes first (RESAMPLE TAKES)

// ---- C4: Resample takes (control thread; chost.h RESAMPLE TAKES) ----------------------------------------------------------------------------------------------
// index.html resampleIn: peak = a => { let p = 0; for (let i = 0; i < a.length; i += 7){ const x = Math.abs(a[i]); if (x > p) p = x; } return p; }, v.peak = Math.max(peak(v.L), peak(v.R))
static float pagePeak(const float* a, int n) { float p = 0; for (int i = 0; i < n; i += 7) { const float x = std::fabs(a[i]); if (x > p) p = x; } return p; }
void ChainsHost::takeSink(void* user, int focus, const chains::ResampleTake& t) {
  ChainsHost& H = *static_cast<ChainsHost*>(user);
  if (!H.live_ || t.n <= 0 || !t.L || !t.R) return;   // offline: released unread (chost.h)
  const float pk = std::max(pagePeak(t.L, t.n), pagePeak(t.R, t.n));
  ChainsTake* into = nullptr;
  for (ChainsTake& k : H.takes_) if (std::strncmp(k.id, t.id, sizeof k.id) == 0) { if (!(pk > k.peak)) return; into = &k; break; }   // the page's rule: only a strictly louder take of the same id replaces the kept one
  if (!into && (int)H.takes_.size() >= kChainsHostTakes) { H.takesDropped_++; return; }
  std::unique_ptr<float[]> L(new (std::nothrow) float[(size_t)t.n]), R(new (std::nothrow) float[(size_t)t.n]);
  if (!L || !R) { H.takesDropped_++; return; }
  std::memcpy(L.get(), t.L, sizeof(float) * (size_t)t.n); std::memcpy(R.get(), t.R, sizeof(float) * (size_t)t.n);
  if (!into) { H.takes_.emplace_back(); into = &H.takes_.back(); }   // (the vector's room was reserved when the host was made: no reallocation below kChainsHostTakes)
  into->track = focus; std::snprintf(into->id, sizeof into->id, "%s", t.id); into->n = t.n; into->sr = t.sr; into->tempo = t.tempo; into->bars = t.bars; into->pad = t.pad; into->slices = t.slices; into->peak = pk;
  into->L = std::move(L); into->R = std::move(R);
}
bool ChainsHost::popTake(ChainsTake* out) {
  if (takes_.empty() || !out) return false;
  *out = std::move(takes_.front()); takes_.erase(takes_.begin());
  return true;
}
ChainsHost::~ChainsHost() {
  for (int t = 0; t < kSongNT; t++) { delete node_[t]; delete xf_[t].oldNode; }   // n1/chn-ramp: a node still fading out, and those waiting in the ring
  chains::ChainsNode* g; while (grave_.pop(g)) delete g;
}

// pass() (index.html:25909-25913, busStemPlan :25816-25820, busClosure :25823-25827)
uint32_t ChainsHost::keepMask(const BusPlan& plan, uint32_t audible, uint32_t noteTracks) {
  uint32_t keep = audible & noteTracks;
  for (bool more = true; more;) { more = false; for (int b = 0; b < kSongNT; b++) if (!(keep >> b & 1u) && (audible >> b & 1u) && (plan.feedMask[b] & keep)) { keep |= 1u << b; more = true; } }   // busStemPlan
  uint32_t k2 = keep;
  for (bool more = true; more;) { more = false; for (int b = 0; b < kSongNT; b++) if ((k2 >> b & 1u) && (plan.feedMask[b] & audible & ~k2)) { k2 |= plan.feedMask[b] & audible; more = true; } }   // busClosure
  return k2;
}

// the bytes of one node's patch from the document alone (the engine's own figures, cmem.inc, per module): what the engine would hold once the patch is built
static double docBytes(Json patch, double sr) {
  Json mj = patch.get("modules"); double b = 0; if (!mj.isArr()) return 0;
  for (size_t i = 0; i < mj.size(); i++) { Json m = mj.at(i); if (!m.isObj()) continue; Json t = m.get("type"); if (t.isStr() && chains::cinfo(t.asStr())) b += chains::chains_module_bytes(t.asStr(), sr); }
  return b;
}

// ---- control thread --------------------------------------------------------------------------------------------------------------------
// C3: index.html:22011-22049 (beta d4ce0aa), the patch's half of it:
//   SCK_TYPES = scin sccomp compressor ngate buscomp glue envfilt;  patchScks(d) = d.modules.filter(m => m && SCK_TYPES.has(m.type) && m.params).map(m => +m.params.sck || 0)
//   sckTrack(v) = (v = Math.round(+v) || 0) > 8 ? v - 9 : -1;  chnTaps = patchScks.some(v => sckTrack(v) >= 0);  chnSends = some module m.type === 'scout' || patchScks.some(v => v >= 1 && v <= 8)
//   keyTrackList() = the tracks sckTrack gives, t < NT, sorted, the first 32 (NT is 32: all of them).
// keyTrackList also takes the tracks the track / master EFFECT slots pick; those only widen the merger, and a chains module can hear one of them only through an
// sck the engine converted from an old patch (sckFrom) that the saved params do not show. Thunder Plus converts songs on load, so the patch alone decides here.
// `+v` of a saved value: a number is itself; anything else (a patch saves numbers) counts 0 here (the JS's Number() of a string is not ported).
void ChainsHost::sidechainOf(Json patch, uint32_t* taps, bool* sends) {
  uint32_t tk = 0; bool anyTrack = false, snd = false;
  Json mods = patch.isObj() ? patch.get("modules") : Json();
  if (mods.isArr()) for (size_t i = 0; i < mods.size(); i++) {
    Json m = mods.at(i); if (!m.isObj()) continue;
    const std::string_view ty = m.str("type");
    if (ty == "scout") snd = true;
    if (!(ty == "scin" || ty == "sccomp" || ty == "compressor" || ty == "ngate" || ty == "buscomp" || ty == "glue" || ty == "envfilt")) continue;
    Json p = m.get("params"); if (!p.isObj() && !p.isArr()) continue;   // `m.params` truthy: an object (an array is truthy too; its .sck is undefined: 0)
    Json sj = p.isObj() ? p.get("sck") : Json(); double v = sj.isNum() ? sj.asNum() : 0; if (v != v) v = 0;   // +m.params.sck || 0
    if (v >= 1 && v <= 8) snd = true;                                                                         // sckHasSend: the RAW value
    double r = js_round(v); if (r != r) r = 0;
    if (r > 8) { anyTrack = true; const double t = r - 9; if (t < kSongNT) tk |= 1u << (int)t; }              // sckTrack, then keyTrackList's t < NT
  }
  *taps = anyTrack ? tk : 0; *sends = snd;
}

ChainsPlan* ChainsHost::plan(Json chainPatch, const bool* chainOn, uint32_t heard, const ChainsSongTransport& song, bool keepPatch) {
#if defined(__cpp_exceptions)
  try { return planImpl(chainPatch, chainOn, heard, song, keepPatch); } catch (const std::bad_alloc&) { return nullptr; }   // everything planImpl made is freed by its unique_ptr; the control view and inFlight_ are touched only at its very end
#else
  return planImpl(chainPatch, chainOn, heard, song, keepPatch);
#endif
}
ChainsPlan* ChainsHost::planImpl(Json chainPatch, const bool* chainOn, uint32_t heard, const ChainsSongTransport& song, bool keepPatch) {
  if (!valid()) { st_.refused++; return nullptr; }
  if (inFlight_) { st_.busyRefused++; return nullptr; }
  // the first call of the module tables makes static data (cdef / cinfo / the registry): do it here, so the audio thread never meets a first call
  (void)chains::cinfo_count(); (void)chains::chainsTable(); (void)chains::cdef("trackIn"); (void)chains::cdef("chainOut"); (void)chains::cdef("smixer");
  std::unique_ptr<ChainsPlan> pl(new (std::nothrow) ChainsPlan); if (!pl) return nullptr;
  ChainsPlan& P = *pl; P.song_ = song; P.full_ = !keepPatch; P.newSong_ = haveLast_ && !(song == lastSong_);
  P.bus_ = bus_plan(chainPatch, chainOn);
  sidechainOf(chainPatch, &P.taps_, &P.sends_);   // C3: what commit() wires (the page's tapsSync / sendSync for this patch)
  const uint32_t feedMask = chains_feed(chainPatch, chainOn);
  const bool okPatch = chainPatch.isObj() && chainPatch.str("format") == "chains.patch";   // routeTrack: wantChn = chainsFeed(t) && patch format
  uint32_t want = 0; for (int t = 0; t < kSongNT; t++) if (okPatch && (feedMask >> t & 1u) && (heard >> t & 1u)) want |= 1u << t;
  for (int t = 0; t < kSongNT; t++) if (ctlNode_[t]) P.nodeMask_ |= 1u << t;   // (a no-op plan leaves this)
  // D7: the memory budget, before anything is built (a node that keeps its patch has no second set: one pb, not two)
  const double pb = docBytes(chainPatch, sr_); P.patchBytes_ = (size_t)pb;
  { double total = 0; for (int t = 0; t < kSongNT; t++) if (want >> t & 1u) total += (ctlNode_[t] ? (keepPatch ? 1 : 2) * pb : pb) + (double)kChainsNodeOverhead; P.bytes_ = (size_t)total;
    if (total > (double)budget_) { P.overBudget_ = P.noop_ = true; st_.overBudget++; st_.refused++; return pl.release(); } }
  bool refused = false;
  {
    for (int t = 0; t < kSongNT && !refused; t++) {
      ChainsPlan::Trk* k = nullptr;
      if (want >> t & 1u) {
        if (ctlNode_[t]) {
          k = &P.trk_[P.nTrk_++]; k->track = t; k->node = ctlNode_[t];
          if (!keepPatch) {   // (keepPatch: the node runs what it runs; commit sets its bus map and nothing else)
            k->patch = ctlNode_[t]->engine().preparePatch(chainPatch);   // refused (null): the whole plan is
            if (!k->patch) refused = true;
          }
        } else {
          chains::EngineOptions o; o.transport.tempo = song.tempo; o.transport.lpb = song.lpb; o.transport.ticks = song.ticks; o.transport.playing = false; o.songTempo = true;   // processorOptions.transport (index.html:21137); songTempo (F4): as the ThunderChains constructor, so no path can leave a patch's saved tempo in force (commit's applyTransport sets the song's after a load / swap anyway)
          std::unique_ptr<ChainsNode> n(new ChainsNode(sr_, t, o));
          n->engine().setTakeSink(this, &ChainsHost::takeSink);   // C4: where this node's Resample takes go when the control thread drains them (RESAMPLE TAKES)
          if (live_) n->engine().setInlineService(false);   // a spare pump instance is never built on the audio thread (R12): the control thread makes them (serviceSpares, C4: LiveHost::collect)
          if (!n->engine().valid() || !n->engine().loadPatch(chainPatch)) { refused = true; break; }
          k = &P.trk_[P.nTrk_++]; k->track = t; k->node = n.get(); k->fresh = n.release();
        }
        if (k && P.bus_.nFeeds[t] > 0) { k->nBus = P.bus_.nFeeds[t] < kMixFeedMax ? P.bus_.nFeeds[t] : kMixFeedMax; for (int j = 0; j < k->nBus; j++) k->busMap[j] = P.bus_.feeds[t][j]; }
      } else if (ctlNode_[t]) { k = &P.trk_[P.nTrk_++]; k->track = t; k->remove = true; }
    }
  }
  if (!refused) P.nodeMask_ = want;
  if (refused) {   // one document, refused: nothing of this plan is used (the destructor frees what it made)
    for (int i = 0; i < P.nTrk_; i++) { delete P.trk_[i].fresh; P.trk_[i].fresh = nullptr; if (P.trk_[i].patch) chains::chains_free_patch(P.trk_[i].patch); P.trk_[i].patch = nullptr; }
    P.nTrk_ = 0; P.noop_ = true; P.refused_ = 1; st_.refused++; P.nodeMask_ = 0; for (int t = 0; t < kSongNT; t++) if (ctlNode_[t]) P.nodeMask_ |= 1u << t;
    return pl.release();
  }
  inFlight_ = true;
  return pl.release();
}
void ChainsHost::settle(ChainsPlan* p) {
  if (!p || p->noop_ || p->settled_) return;
  p->settled_ = true; inFlight_ = false;
  if (!p->committed_) return;   // abandoned: the control view stays what it was
  // C4: the takes first. The plan is about to be deleted, and with it the patches commit() swapped out and the nodes it removed: a take one of them recorded is still in a queue (a swapped node's own queue, or the
  // removed node's) and points into it. Everything the audio side pushed before the commit is visible here (the plan came back through a release / acquire ring before settle), so draining now leaves nothing behind.
  for (int i = 0; i < p->nTrk_; i++) drainNode(p->trk_[i].node);
  for (int i = 0; i < p->nOldNode_; i++) drainNode(p->oldNode_[i]);
  for (int i = 0; i < p->nTrk_; i++) { const ChainsPlan::Trk& k = p->trk_[i]; ctlNode_[k.track] = k.remove ? nullptr : k.node; }
  lastSong_ = p->song_; haveLast_ = true;
}

// ---- audio thread ----------------------------------------------------------------------------------------------------------------------
void ChainsHost::applyTransport(ChainsNode& n) {   // the page's {tempo, lpb, ticks, playing: true} message: Object.assign over the engine's transport (startN + 1 when it starts playing)
  chains::ChainsEngine& e = n.engine(); waves::Transport t = e.transport();
  t.tempo = tp_.tempo; t.lpb = tp_.lpb; t.ticks = tp_.ticks; t.playing = playing_;
  e.setTransport(t);
}
void ChainsHost::commit(ChainsPlan* p, Mixer& mix, bool ramp) {
  if (!p || p->noop_ || p->committed_) return;
  p->committed_ = true; p->nOldNode_ = 0; p->nOldPatch_ = 0;
  ramp = ramp && live_;   // n1/chn-ramp: only a live host crossfades (an offline render is the page's render: routing set before it starts)
  const bool moved = !tpSet_ || p->newSong_;
  if (moved) { tp_ = p->song_; tpSet_ = true; }
  for (int i = 0; i < p->nTrk_; i++) {
    ChainsPlan::Trk& k = p->trk_[i]; const int t = k.track;
    Xf& x = xf_[t];
    if (k.remove) {
      if (ramp && node_[t]) {   // n1/chn-ramp, chnOut: the node keeps running as the old one, its return fading out, the dry path fading back in
        if (x.oldNode) p->oldNode_[p->nOldNode_++] = x.oldNode;   // an older one still fading: cut (see chost.h)
        x.oldNode = node_[t]; x.old.snap(x.wet.cur()); x.old.go(0.f, xfN_); x.wet.snap(0.f); x.dry.go(1.f, xfN_);
      } else if (node_[t]) p->oldNode_[p->nOldNode_++] = node_[t];
      node_[t] = nullptr; continue;
    }
    if (k.fresh) {
      const bool fadeIn = ramp && !node_[t];   // n1/chn-ramp, chnIn: the fresh node's return fades in from 0, the dry path out
      if (node_[t]) p->oldNode_[p->nOldNode_++] = node_[t]; node_[t] = k.fresh; k.fresh = nullptr; applyTransport(*node_[t]);
      if (fadeIn) { x.wet.snap(0.f); x.wet.go(1.f, xfN_); x.dry.go(0.f, xfN_); }
    }
    else if (k.patch && node_[t]) { p->oldPatch_[p->nOldPatch_++] = node_[t]->engine().swapPatch(k.patch); k.patch = nullptr; applyTransport(*node_[t]); }   // swapPatch applied the SAVED transport: the song's goes over it again
    if (node_[t]) { int bm[kMixFeedMax]; for (int j = 0; j < k.nBus; j++) bm[j] = k.busMap[j]; node_[t]->engine().setBusMap(bm, k.nBus); }
  }
  nNodes_ = 0; for (int t = 0; t < kSongNT; t++) if (node_[t]) { nNodes_++; if (moved) applyTransport(*node_[t]); }
  // n1/chn-ramp: a hard commit ends every ramp (an old node goes back in this plan); a ramped one leaves the tracks it did not touch as they were. A track keeps its hook while its old node fades.
  if (!ramp) for (int t = 0; t < kSongNT; t++) { Xf& x = xf_[t]; if (x.oldNode) { p->oldNode_[p->nOldNode_++] = x.oldNode; x.oldNode = nullptr; } x.old.snap(0.f); x.wet.snap(node_[t] ? 1.f : 0.f); x.dry.snap(node_[t] ? 0.f : 1.f); }
  for (int t = 0; t < kSongNT; t++) { const bool on = node_[t] || xf_[t].oldNode; mix.setChain(t, on ? &ChainsHost::hook : nullptr, on ? this : nullptr); }
  // C3: the taps and the sends of this patch (a plan that keeps the patch carries them too: a Source edited by `param` makes a keep-patch plan with the new patch)
  mix_ = &mix; tapMask_ = nNodes_ ? p->taps_ : 0; sendOn_ = nNodes_ > 0 && p->sends_;
  mix.setTaps(tapMask_); mix.setBlockHook(&ChainsHost::blockHook, this);
  mix.setPlan(p->bus_);   // last: a bus never exists before its node
  if (telOn_) telWatch(true, telTrack_);   // n1/chains-readouts: a node this commit brought in is watched too (one that was replaced or removed is in the plan's old list)
}

void ChainsHost::detach(Mixer& mix) {
  for (int t = 0; t < kSongNT; t++) mix.setChain(t, nullptr, nullptr);
  mix.setTaps(0); mix.setBlockHook(nullptr, nullptr);
  if (mix_ == &mix) mix_ = nullptr;
  tapMask_ = 0; sendOn_ = false;
  // (review) with the block hook gone nothing turns the sends around: forget what the nodes wrote and clear the sum, so a later commit() on this host does not hear a stale block
  sendW_ = 0; if (sendBuf_ && !inZero_) { std::memset(sendBuf_.get(), 0, sizeof(float) * (size_t)chains::kBlock * chains::kSends); inZero_ = true; }
}

void ChainsHost::resetSwitches() { for (int t = 0; t < kSongNT; t++) if (node_[t]) for (int k = 1; k <= chains::kBypSwitches + chains::kKnobs; k++) node_[t]->engine().setBypassSwitch(k, -1); }
void ChainsHost::applyAll() { for (int t = 0; t < kSongNT; t++) if (node_[t]) applyTransport(*node_[t]); }
void ChainsHost::play(double tempo, double lpb, double ticks) {
  if (playing_) { playing_ = false; applyAll(); }   // the page's tStart runs tStop(true) first (chainsTempo, playing false): the nodes see the transport stop and start again (startN + 1 once more)
  resetSwitches();   // a play starts from the patches' own switches (also with no Stop before it)
  tp_.tempo = tempo; tp_.lpb = lpb; tp_.ticks = ticks; nEv_ = 0; playing_ = true; applyAll();   // (the queue: look-ahead events of a Seq that is gone are not applied)
}
void ChainsHost::stop() { nEv_ = 0; resetSwitches(); playing_ = false; applyAll(); }
void ChainsHost::param(std::string_view id, std::string_view name, double v) { for (int t = 0; t < kSongNT; t++) if (node_[t]) node_[t]->engine().setParam(id, name, v); }
ChainsHostStats ChainsHost::audioStats() const {
  ChainsHostStats s; s.blocks = st_.blocks; s.failedBlocks = st_.failedBlocks; s.droppedEvents = st_.droppedEvents; s.badEvents = st_.badEvents; s.eventsApplied = st_.eventsApplied; s.feedMismatch = st_.feedMismatch; s.chcNoNode = st_.chcNoNode; s.sendLong = st_.sendLong;
  return s;
}
ChainsHostStats ChainsHost::ctlStats() const { ChainsHostStats s; s.refused = st_.refused; s.overBudget = st_.overBudget; s.busyRefused = st_.busyRefused; return s; }

// the two due-frame rules (chost.h)
int64_t ChainsHost::tempoDue(double t) const { if (!(t > 0)) return 0; const double k = std::ceil(t / q_) * 128.0; return k >= 9e15 ? (int64_t)9e15 : (int64_t)k; }
int64_t ChainsHost::chcDue(double t) const { if (!(t > 0)) return 0; const double f = std::ceil(t * sr_); const double d = std::ceil(f / 128.0) * 128.0; return d >= 9e15 ? (int64_t)9e15 : (int64_t)d; }

bool ChainsHost::put(const Ev& e) {
  if (!ev_) { st_.droppedEvents++; return false; }
  if (nEv_ >= kChainsHostEvents) { st_.droppedEvents++; return false; }
  int i = nEv_; while (i > 0 && ev_[i - 1].due > e.due) { ev_[i] = ev_[i - 1]; i--; }   // stable: after the events due at the same frame
  ev_[i] = e; nEv_++; return true;
}
bool ChainsHost::event(const SeqEvent& e) {
  if (!valid()) { st_.droppedEvents++; return false; }   // not valid() (the event array or C3's send buffers failed): nothing can be queued
  Ev v; v.track = 0; v.p = 0; v.v = e.v; v.tks = e.tks;
  if (e.type == SEV_CHC) {
    if (!(e.t == e.t) || e.track < 0 || e.track >= kSongNT || e.p < 1 || e.p > chains::kBypSwitches + chains::kKnobs || !std::isfinite(e.v)) { st_.badEvents++; return false; }
    if (!node_[e.track]) { st_.chcNoNode++; return false; }   // no node for the track: nothing to switch (and nothing queued: the queue is for events that will be applied)
    v.type = SEV_CHC; v.track = (int8_t)e.track; v.p = (int8_t)e.p; v.due = chcDue(e.t);
  } else if (e.type == SEV_TEMPO) {
    if (!(e.t == e.t) || !std::isfinite(e.v)) { st_.badEvents++; return false; }
    if (nNodes_ == 0) { tp_.tempo = e.v; if (e.tks > 0) tp_.ticks = e.tks; return true; }   // nothing to apply it to: the host's transport (a node made later starts from it)
    v.type = SEV_TEMPO; v.due = tempoDue(e.t);
  } else return false;
  return put(v);
}
void ChainsHost::beginBlock(int64_t frame) {
  // n1/chn-ramp: an old node whose fade ended goes to the control thread (serviceSpares deletes it), and its track's hook with it when no node came meanwhile. Here, between blocks, never inside Mixer::render.
  for (int t = 0; t < kSongNT; t++) { Xf& x = xf_[t];
    if (!x.oldNode || x.old.moving()) continue;
    if (!grave_.push(x.oldNode)) continue;   // the ring is full (the control loop has not run): it stays, silent (old = 0), and is retried next block
    x.oldNode = nullptr; x.old.snap(0.f);
    if (!node_[t] && mix_) mix_->setChain(t, nullptr, nullptr);
  }
  if (!ev_) return;
  int n = 0;
  while (n < nEv_ && ev_[n].due <= frame) {
    const Ev& e = ev_[n++];
    if (e.type == SEV_CHC) { if (node_[e.track]) { node_[e.track]->engine().setBypassSwitch(e.p, e.v); st_.eventsApplied++; } else st_.chcNoNode++; }   // (the node went away after the event was queued: counted, not applied)
    else {
      st_.eventsApplied++; tp_.tempo = e.v; if (e.tks > 0) tp_.ticks = e.tks;
      for (int t = 0; t < kSongNT; t++) if (node_[t]) { chains::ChainsEngine& g = node_[t]->engine(); waves::Transport tr = g.transport(); tr.tempo = e.v; if (e.tks > 0) tr.ticks = e.tks; g.setTransport(tr); }
    }
  }
  if (n) { std::memmove(ev_.get(), ev_.get() + n, sizeof(Ev) * (size_t)(nEv_ - n)); nEv_ -= n; }
}

// M3: running max(abs) of a stereo pair into two floats. `a > m` is false for a NaN, so a NaN never poisons the peak. Audio thread: no allocation, no branch on the data but the max.
static inline void peakMax(const float* L, const float* R, int frames, float& mL, float& mR) {
  float a = mL, b = mR;
  for (int i = 0; i < frames; i++) { const float x = std::fabs(L[i]), y = std::fabs(R[i]); a = x > a ? x : a; b = y > b ? y : b; }
  mL = a; mR = b;
}

// One node's block, in place on L / R. primary: the track's node (the bus's feeds, the sends); else a CHN-ramp old node (no feeds: the bus plan no longer has it; no sends: it no longer sends nor hears them)
void ChainsHost::runNode(ChainsNode* nd, int track, float* L, float* R, int frames, const MixFeed* feeds, int nFeeds, bool primary) {
  const float* fp[2 * kMixFeedMax]; int nf = 0;
  if (primary) {
    const std::vector<int>& bm = nd->engine().busMap();
    nf = nFeeds < kMixFeedMax ? nFeeds : kMixFeedMax; if (nf < 0) nf = 0;
    for (int j = 0; j < nf; j++) { fp[2 * j] = feeds[j].L; fp[2 * j + 1] = feeds[j].R; if (j >= (int)bm.size() || bm[(size_t)j] != feeds[j].track) st_.feedMismatch++; }
  }
  chains::NodeIn in; in.inL = L; in.inR = R; in.feeds = nf ? fp : nullptr; in.nFeeds = nf;
  chains::NodeOut out; out.L = L; out.R = R;   // in place: p1 copies the input into its own buffers first and writes the output last
  // C3 TAPS: input 2, one pointer per track (channel k = track k: the engine has no tapMap), the mixer's down-mix of this quantum or null (the engine reads zeros)
  const float* tp[kSongNT];
  if (tapMask_ && mix_) { for (int t = 0; t < kSongNT; t++) tp[t] = mix_->tap(t); in.taps = tp; in.nTaps = kSongNT; }
  // C3 SENDS: input 3 = the sum of last block's sends (blockHook); output 1 = this node's own buffer, summed by the next blockHook. One quantum at most (sendLong).
  float* so[chains::kSends]; const float* si[chains::kSends];
  if (primary && sendOn_) {
    if (frames <= chains::kBlock) {
      for (int k = 0; k < chains::kSends; k++) { si[k] = sendBuf_.get() + (size_t)k * chains::kBlock; so[k] = sendBuf_.get() + ((size_t)(1 + track) * chains::kSends + (size_t)k) * chains::kBlock; }
      in.sends = si; in.nSends = chains::kSends; out.sends = so; out.nSends = chains::kSends; sendW_ |= 1u << track;
    } else st_.sendLong++;
  }
  const uint64_t f0 = nd->engine().stats().failedBlocks;
  nd->process(in, out, frames);
  st_.blocks++;
  if (nd->engine().stats().failedBlocks != f0) st_.failedBlocks++;   // the engine cleared its buses: the output above is silence
}

void ChainsHost::hook(void* user, int track, float* L, float* R, int frames, double, const MixFeed* feeds, int nFeeds) {
  ChainsHost* h = static_cast<ChainsHost*>(user);
  if (track < 0 || track >= kSongNT) return;
  ChainsNode* nd = h->node_[track]; Xf& x = h->xf_[track];
  const bool fading = x.oldNode || x.dry.moving() || x.wet.moving();
  if (!nd && !fading) return;
  const bool tap = (h->pkWatch_ >> track) & 1u;   // M3: only a watched track pays for the peak scans
  if (tap) peakMax(L, R, frames, h->pk_[track][0], h->pk_[track][1]);
  if (fading && (frames > chains::kBlock || frames <= 0)) { x.dry.snap(nd ? 0.f : 1.f); x.wet.snap(nd ? 1.f : 0.f); x.old.snap(0.f); }   // n1/chn-ramp: a call longer than the scratch (not in LiveHost): the ramps end at once
  if (!(x.oldNode || x.dry.moving() || x.wet.moving()) || frames > chains::kBlock || frames <= 0) {   // the steady state: exactly the hook as it was (an old node left by a long call is silent: old = 0)
    if (nd) h->runNode(nd, track, L, R, frames, feeds, nFeeds, true);
  } else {
    // n1/chn-ramp (chost.h THE CHN SWITCH RAMP): out = dry x in + wet x node(in) + old x oldNode(in), each gain linear per sample (float32, as the page's GainNodes; summed dry, wet, old)
    float* dL = h->xfBuf_.get(); float* dR = dL + chains::kBlock; float* oL = dR + chains::kBlock; float* oR = oL + chains::kBlock;
    const size_t nb = sizeof(float) * (size_t)frames;
    std::memcpy(dL, L, nb); std::memcpy(dR, R, nb);
    if (x.oldNode) { std::memcpy(oL, L, nb); std::memcpy(oR, R, nb); h->runNode(x.oldNode, track, oL, oR, frames, nullptr, 0, false); }
    if (nd) h->runNode(nd, track, L, R, frames, feeds, nFeeds, true);
    for (int i = 0; i < frames; i++) {
      const float gd = x.dry.at(i), gw = nd ? x.wet.at(i) : 0.f, go = x.oldNode ? x.old.at(i) : 0.f;
      float l = dL[i] * gd, r = dR[i] * gd;
      if (nd) { l = l + L[i] * gw; r = r + R[i] * gw; }
      if (x.oldNode) { l = l + oL[i] * go; r = r + oR[i] * go; }
      L[i] = l; R[i] = r;
    }
    x.dry.step(frames); x.wet.step(frames); x.old.step(frames);
  }
  if (tap) peakMax(L, R, frames, h->pk_[track][2], h->pk_[track][3]);   // M3: the pair after the node (in place)
}
// C3: the start of every Mixer::render (mix.h setBlockHook). The page's sendBus sums every node's output 1 and its DelayNode hands the sum to every node one quantum
// later: what the nodes wrote in the block before (sendW_) becomes the sum every node reads in this one. In ascending track order: the first written copied, the
// others added (float32, as a summing input: a copy, then adds). Nothing written: zeros (cleared once, then left: inZero_). A node writes only the frames of its call
// (<= 128); the frames past them in its buffer are stale but no node reads past its own call's length. AUDIO THREAD: no allocation, no lock.
void ChainsHost::blockHook(void* user, int frames, double) {
  ChainsHost* h = static_cast<ChainsHost*>(user);
  float* in = h->sendBuf_.get(); const size_t B = chains::kBlock, n = (size_t)(frames < chains::kBlock ? (frames > 0 ? frames : 0) : chains::kBlock);
  const uint32_t w = h->sendW_; h->sendW_ = 0;
  if (!w) { if (!h->inZero_) { std::memset(in, 0, sizeof(float) * B * chains::kSends); h->inZero_ = true; } return; }
  bool first = true;
  for (int t = 0; t < kSongNT; t++) {
    if (!(w >> t & 1u)) continue;
    const float* src = in + (size_t)(1 + t) * chains::kSends * B;
    for (int k = 0; k < chains::kSends; k++) { float* d = in + (size_t)k * B; const float* s = src + (size_t)k * B;
      if (first) std::memcpy(d, s, sizeof(float) * n); else for (size_t i = 0; i < n; i++) d[i] = d[i] + s[i]; }
    first = false;
  }
  h->inZero_ = false;
}

void ChainsHost::telWatch(bool on, int track) {
  telOn_ = on; telTrack_ = track;
  for (int t = 0; t < kSongNT; t++) if (node_[t]) node_[t]->engine().setTelRt(on && (track < 0 || track == t));
}
int ChainsHost::telCollect(chains::TelMerge& M) {
  if (!telOn_) return 0;
  int n = 0;
  for (int t = 0; t < kSongNT; t++) if (node_[t] && (telTrack_ < 0 || telTrack_ == t) && node_[t]->engine().telCollect(M)) n++;
  return n;
}
void ChainsHost::setPeakWatch(uint32_t mask) {
  for (int t = 0; t < kSongNT; t++) if (((mask ^ pkWatch_) >> t) & 1u) for (int k = 0; k < 4; k++) pk_[t][k] = 0.f;   // an edge starts (or ends) from silence
  pkWatch_ = mask;
}
bool ChainsHost::popPeaks(int t, float pk[4]) {
  if (t < 0 || t >= kSongNT) return false;
  if (!node_[t]) { for (int k = 0; k < 4; k++) pk_[t][k] = 0.f; return false; }   // lead's read: a node that went away leaves no old peak for the next one
  for (int k = 0; k < 4; k++) { pk[k] = pk_[t][k]; pk_[t][k] = 0.f; }
  return true;
}

}  // namespace thunder
