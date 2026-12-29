// U09: see render.h. The block is core/core-processor.js process1 (steps 1 and 2) with the page's mixer in the core (mix/mix.h).
#include "render/render.h"

#include <algorithm>
#include <cassert>
#include <new>

#include "chains/chost.h"
#include "midi/midi_host.h"
#include "render/players.h"

namespace thunder {

static SeqOpts withChop(SeqOpts o, const RenderPads& pads) { o.chop = &pads.chop; return o; }

SongRenderer::SongRenderer(const Song& song, const SeqVars& vars, const RenderPads& pads, double sampleRate, int maxBlock, const SeqOpts& opts, int maxVoices)
    : S_(song), pads_(pads), sr_(sampleRate), maxBlock_(maxBlock), seq_(new Seq(song, vars, SeqMode::Song, withChop(opts, pads))), players_(new Players(&pads, sampleRate, maxVoices)), mix_(sampleRate, kRenderQuantum),
      evs_(new SeqEvent[kRenderEvents]), step_(new SeqStep), scratch_(new float[(size_t)maxBlock * 2]()), q_(new float[(size_t)kRenderQuantum * 2]()) {
  // the page's mixer as a render sets it (applyMix, live false) and the bus plan (no bus exists until a chains host is plugged in)
  mix_.setPlan(bus_plan(song.chainPatch, song.chainOn));
  mix_.load(song);
  if (opts.row > 0) { auto fx = std::make_shared<SeqFx0>(); seq_chase_fx(song, vars, opts.row, 0.0, chase_, &opts, fx.get()); if (fx->st) { seq_->stIn(*fx); if (seq_->bpm() != song.bpm || fx->hasTks) { SeqEvent e; e.type = SEV_TEMPO; e.v = seq_->bpm(); e.tks = seq_->tks(); chase_.push_back(e); } }   // S4: the tempo, ticks, LPB, grooves and instruments above the row (renderPipe's w.seq.stIn), and the tempo to the player after the chase's events
    if (fx->any) seq_->fxIn(std::move(fx)); }   // (FXS / FXV, 22 Dec: the Seq starts with what they left and sends the values with its first step: renderPipe's w.seq.fxIn)   // CHASE (index.html:26889): the effect commands above RENDER FROM, a silent run from the top; control thread, no audio
}
SongRenderer::~SongRenderer() = default;
int SongRenderer::voices() const { return players_->voices(); }
VoicePool& SongRenderer::pool() { return players_->pool(); }
sf::SfPool& SongRenderer::sfPool() { return players_->sfPool(); }
Players& SongRenderer::players() { return *players_; }

// ThunderCore.ev(), for what this path has: the mixer's events, the beat clock, the effects'; the sampler's / SoundFont's off / mod / stp / note are the Players'
void SongRenderer::dispatch(const SeqEvent& e) {
  st_.events++;
  switch (e.type) {
    case SEV_TVL: case SEV_TVA: case SEV_TPN: case SEV_MVOL: case SEV_MOUT: if (mix_.event(e)) st_.mixEvents++; return;
    case SEV_BEAT: { const bool was = mix_.clock().on(); if (mix_.event(e)) st_.beats++; if (!was && mix_.clock().on()) players_->live().seqGo(true, std::max(e.t, mix_.now())); return; }   // the beat clock (U10); its first beat starts the built-in sequencers (web 788, sqGoAll)
    case SEV_FXC: case SEV_FXP: if (fx_) fx_->event(e, mix_.now(), mix_); return;
    case SEV_CHC:
      if (e.p > kSeqKnobBase && e.p <= kSeqKnobBase + 8) players_->live().knob(e.track, e.p - kSeqKnobBase, e.v, e.t);   // n1/waves-live: KN1-KN8 also reach the track's …waves live nodes
      if (chains_) { chains_->event(e); return; } break;   // the tracker's BYP: counted as ignored below when there is no chains host
    case SEV_TEMPO: if (chains_) chains_->event(e); break;               // the chains' transport; the Players still see it (the live bass nodes follow the tempo)
    default: break;
  }
  if (!players_->dispatch(e, *seq_, S_)) st_.eventsIgnored++;   // chc (chains), eng, the MIDI events, tempo: no route yet (counted)
}

void SongRenderer::setPlan(const PdcPlan& plan, PdcMode mode, int64_t extraLatencyFrames) {
  plan_ = plan; extra_ = extraLatencyFrames < 0 ? 0 : extraLatencyFrames;
  mix_.setTime((double)qFrame_ / sr_);
  PdcApply a; a.mode = mode; a.live = false; pdc_apply(mix_, plan, a);
}

bool SongRenderer::setStem(int track) {
  if (track < 0 || track >= kSongNT || midi_ || chains_) return false;   // (a MIDI hook would read the stem's forced mask as the audible mask)
  const uint32_t aud = (uint32_t)mix_.audibleMask();   // mute / solo as the song has them (not yet forced)
  uint32_t m = 1u << track;
  // a bus's stem plays its audible sources with it, and theirs through any depth (busClosure: a walk over the feeds that adds a track only when it is audible, so a muted middle bus
  // does not pull in what only feeds it); from the patch's plan, as the page, whether or not a chains host has made the bus yet
  for (bool more = true; more;) { more = false; for (int b = 0; b < kSongNT; b++) if ((m >> b & 1u) && (mix_.plan().feedMask[b] & aud & ~m)) { m |= mix_.plan().feedMask[b] & aud; more = true; } }
  stem_ = track; mchain_.reset(); mix_.setMasterFx(nullptr, nullptr);
  mix_.setHeard(m);
  return true;
}
// The tracks that play a note, from the song's tables (the page: `notes.some(e => e.track === t)` over the notes the sequencer made, index.html:25909). A static scan: a track counts when any phrase
// its chains reach on any song row has a note (a note column 0..119) in a row, and the track is not a bus. It is a superset of the page's (a note that a mute, a CND or a loop never plays still counts).
static uint32_t noteTracksOf(const Song& S, const BusPlan& bp) {
  uint32_t m = 0;
  for (int t = 0; t < kSongNT; t++) {
    bool any = false;
    for (int r = 0; r < kSongRows && !any; r++) {
      const int16_t* ch = S.chain(S.cell(r, t)); if (!ch) continue;
      for (int c = 0; c < kChainRows && !any; c++) {
        const int16_t* ph = S.phrase(ch[c * 2]); if (!ph) continue;
        for (int y = 0; y < kPhraseRows && !any; y++) for (int k = 0; k < 4; k++) { const int v = ph[y * kRW + k]; if (v >= 0 && v < 120) { any = true; break; } }
      }
    }
    if (any) m |= 1u << t;
  }
  return m;
}
int SongRenderer::setChains(bool on, size_t budgetBytes) {
  if (!on) { if (chains_) { chains_->detach(mix_); mix_.setPlan(bus_plan(S_.chainPatch, S_.chainOn)); chains_.reset(); } linkFxSends(); return 0; }
  if (chains_) return 0;
  if (qFrame_ != 0) return kChainsLate;
  std::unique_ptr<ChainsHost> h(new (std::nothrow) ChainsHost(sr_, budgetBytes ? budgetBytes : kChainsHostDefaultBudget)); if (!h || !h->valid()) return kChainsNoMemory;
  ChainsSongTransport tp; tp.tempo = S_.bpm; tp.lpb = S_.lpb ? S_.lpb : 4; tp.ticks = S_.ticks ? S_.ticks : 6;   // pass(): S.bpm, S.lpb || 4, S.ticks || 6
  const uint32_t heard = stem_ >= 0 ? heardMask() : ChainsHost::keepMask(mix_.plan(), (uint32_t)mix_.audibleMask(), noteTracksOf(S_, mix_.plan()));
  std::unique_ptr<ChainsPlan> p(h->plan(S_.chainPatch, S_.chainOn, heard, tp));
  if (!p) return kChainsNoMemory;
  if (p->overBudget()) return kChainsOverBudget;
  if (p->refused()) return kChainsRefused;
  h->commit(p.get(), mix_); h->settle(p.get());
  p.reset();   // (the nodes the plan replaced: none, the host is new)
  chains_ = std::move(h);
  linkFxSends();
  return 0;
}
void SongRenderer::setMasterChain(const MasterChainConfig& cfg) {
  if (stem_ >= 0) return;   // a stem has no master chain
  if (!mchain_) mchain_.reset(new MasterChain(sr_, maxBlock_));
  mchain_->configure(cfg); mix_.setMasterFx(&SongRenderer::masterHook, this);
}
void SongRenderer::masterHook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds) {
  SongRenderer* r = (SongRenderer*)user;   // MASTER VOL -> master effects -> [mastering -> safety limiter] -> OUT
  // The master node hears the beat clock like a track node (page: setMfx calls clockTo(mfx)); without it master Flex / Step gate / Retrigger see a stopped clock.
  if (r->fx_ && r->fx_->host(kSongNT).slotCount() > 0) r->fx_->sources(kSongNT, frames);   // FX SIDECHAIN SOURCES (fxbank.h): the master's Sources hear this quantum's taps and the chains sends
  if (r->fx_ && r->fx_->host(kSongNT).slotCount() > 0) r->fx_->host(kSongNT).process(L, R, frames, t0, r->mix_.beat(kSongNT), frames);
  if (r->mchain_) MasterChain::hook(r->mchain_.get(), track, L, R, frames, t0, feeds, nFeeds);
}
void SongRenderer::setIrs(const modfx::SongIR* const* irs) {
  if (fx_) fx_->setIrs(irs);
  if (chains_) chains_->setIrs(irs);
}
// FX SIDECHAIN SOURCES (fxbank.h setSends): the effects bank hears the chains host's send sums while both exist, nothing otherwise (the page's sendBus with no chains node: zeros).
// Called whenever either is made or dropped (control thread, before the first block or between blocks of an offline render).
void SongRenderer::linkFxSends() {
  if (!fx_) return;
  if (!chains_) { fx_->setSends(nullptr, 0); return; }
  const float* s[chains::kSends]; for (int k = 0; k < chains::kSends; k++) s[k] = chains_->sendIn(k);
  fx_->setSends(s, chains::kSends);
}
void SongRenderer::setEffects(bool on) {
  if (!on) { fx_.reset(); mix_.setFxTaps(0); for (int t = 0; t < kSongNT; t++) mix_.setFx(t, nullptr, nullptr); mix_.setMasterFx(mchain_ ? &SongRenderer::masterHook : nullptr, mchain_ ? this : nullptr); return; }
  fx_.reset(new FxBank(sr_)); fx_->load(S_, S_.bpm);
  fx_->attach(mix_, false); linkFxSends();
  if (stem_ >= 0) {   // a stem: no master effects (the master hook stays off); effects only on the tracks that are heard (pass(): `for (const t of keep) pl.setFx(...)`, index.html:24256)
    const uint32_t heard = (uint32_t)mix_.audibleMask(); for (int t = 0; t < kSongNT; t++) if (!(heard >> t & 1u)) mix_.setFx(t, nullptr, nullptr);
    return;
  }
  mix_.setMasterFx((mchain_ || fx_->host(kSongNT).slotCount() > 0) ? &SongRenderer::masterHook : nullptr, this);
}
void SongRenderer::renderTrimmed(float* outL, float* outR, int64_t N) {
  int64_t skip = latencyFrames(), done = 0; float* sl = scratch_.get(); float* sr = sl + maxBlock_;
  while (skip > 0) { const int n = (int)std::min<int64_t>(skip, maxBlock_); block(sl, sr, n); skip -= n; }
  while (done < N) { const int n = (int)std::min<int64_t>(N - done, maxBlock_); block(outL + done, outR + done, n); done += n; }
}

void SongRenderer::block(float* outL, float* outR, int N) {
  while (N > 0) {
    if (qRead_ >= kRenderQuantum) { quantum(); qRead_ = 0; }
    const int n = std::min(N, kRenderQuantum - qRead_);
    std::copy(q_.get() + qRead_, q_.get() + qRead_ + n, outL);
    std::copy(q_.get() + kRenderQuantum + qRead_, q_.get() + kRenderQuantum + qRead_ + n, outR);
    outL += n; outR += n; qRead_ += n; N -= n; frame_ += n;
  }
}

void SongRenderer::releaseAtFrame() { players_->songOver(releaseAt_); releaseAt_ = -1; }

void SongRenderer::quantum() {
  const int N = kRenderQuantum;
  const double t0 = (double)qFrame_ / sr_;
  players_->setTime(t0, qFrame_); mix_.setTime(t0);
  // U36 PR B, MIDI OUT (null hook: nothing here runs). A. before the steps: the posted commands, this block's figures. latencyFrames() is read every block, no cache (the web's moFxLat, A6). The calls
  // cannot be refused (render.h): t0 is finite and >= 0, the quantum's length is a constant, the latency is clamped to 0..2 s, the Seq's tempo is 40..300 and its time finite. The live engines run ahead
  // by their latency and add none (LIVE-ROUTE-DESIGN L4).
  const bool midi = midi_ != nullptr;
  if (midi) { [[maybe_unused]] const int rc = midi_begin(midi_, t0, std::min(1.0, (double)kRenderQuantum / sr_), std::min(2.0, std::max(0.0, (double)latencyFrames() / sr_)), mix_.audibleMask()); assert(rc >= 0); }
  // 1. step the song up to LEAD ahead (at most 3 steps a quantum, as the web core's block)
  if (!chased_) { chased_ = true; for (SeqEvent& e : chase_) { e.t = seq_->time(); dispatch(e); } chase_.clear(); }   // CHASE: the page's `evs = chaseEvs(row, seq.time)` come before every step's events, at the Seq's first time
  int n = 0;
  while (seq_->alive() && seq_->time() < t0 + lead && n++ < 3) {
    if (releaseAt_ >= 0 && seq_->time() >= releaseAt_) releaseAtFrame();   // before the first step past it, so that this step's notes are not taken back
    const int k = seq_->step(evs_.get(), kRenderEvents, step_.get());
    st_.steps++; if (k > st_.peakStepEvents) st_.peakStepEvents = k;
    if (midi) midi_sched(midi_).onStep(evs_.get(), k, *step_, *seq_, t0);   // B. the whole step first, then its events are dispatched (the order midi_drive.h pins)
    for (int i = 0; i < k; i++) { dispatch(evs_[i]); players_->samplePeak(); }
  }
  if (midi) { [[maybe_unused]] const bool ok = midi_end(midi_, t0, seq_->time(), seq_->bpm(), seq_->alive()); assert(ok); }   // C. book the outbox, the clock, the LFOs and publish
  if (releaseAt_ >= 0 && (!seq_->alive() || seq_->time() >= releaseAt_)) releaseAtFrame();   // before the song's own release below, which then finds those voices already let go
  if (!liveReleased_ && !seq_->alive()) { liveReleased_ = true; players_->songOver(seq_->endTime()); players_->live().seqGo(false, seq_->endTime()); }   // (the built-in sequencers stop with the song: the page cuts the render there)   // C4: live voices are held until the song's end, the last step's start plus its line (the page cuts there; an unknown-length render must be able to end): booked now, a later quantum
  // 2. the voices into their tracks' inputs, then the mixer
  players_->render(mix_.inputsL(), mix_.inputsR(), N, t0, qFrame_);
  if (tap_) tap_(tapUser_, mix_.inputsL(), mix_.inputsR(), N, qFrame_);
  float* const qL = q_.get(); float* const qR = q_.get() + kRenderQuantum;
  if (chains_) chains_->beginBlock(qFrame_);   // the events due at or before this quantum's first frame (chost.h, EVENTS)
  mix_.render(qL, qR, N, t0);
  if (meters_) { meters_feed(*meters_, mix_, qL, qR, N); meters_->advance(N, t0 + (double)N / sr_); }
  qFrame_ += N;
}

RenderStats SongRenderer::stats() const {
  RenderStats s = st_; s.frames = frame_;
  const PlayerStats& p = players_->stats(); const VoicePool& pool_ = players_->pool(); const sf::SfPool& sfpool_ = players_->sfPool();
  s.notes = p.notes; s.notesPlayed = p.notesPlayed; s.notesNoPad = p.notesNoPad; s.notesMidiOnly = p.notesMidiOnly; s.notesShapedRev = p.notesShapedRev;
  s.notesLive = p.notesLive; s.notesSf = p.notesSf; s.notesSfPlayed = p.notesSfPlayed; s.notesVar = p.notesVar; s.notesVarMissing = p.notesVarMissing; s.notesUnshaped = p.notesUnshaped; s.notesStretched = p.notesStretched; s.notesStretchExact = p.notesStretchExact; s.notesStretchStale = p.notesStretchStale;
  s.notesLivePlayed = p.notesLivePlayed; { const LiveStats l = players_->live().stats(); s.liveNoNode = l.noNode; s.liveLate = l.late; s.liveQueueDropped = l.queueDropped; s.liveForcedOff = l.forcedOff; s.liveFailed = players_->live().failedNodes(); s.liveRefused = l.refused; }
  s.peakVoices = pool_.peakVoices(); s.peakVoiceLane = pool_.peakEvents(); s.peakMixLane = mix_.peakEvents();
  s.voiceDropped = pool_.dropped(); s.voiceOverflow = pool_.tOverflow(); s.voiceAutoDropped = pool_.autoDropped(); s.mixAutoDropped = mix_.autoDropped(); s.seqDropped = seq_->dropped();
  s.seqChopped = seq_->chopped(); s.seqChopSkipped = seq_->chopSkipped(); s.seqChopNoHits = seq_->chopNoHits(); s.sfVoiceDropped = sfpool_.dropped(); s.sfVoiceOverflow = sfpool_.tOverflow(); s.sfVoiceAutoDropped = sfpool_.autoDropped(); s.peakVoicesAll = std::max(p.peakAll, pool_.peakVoices());
  if (chains_) { const ChainsHostStats c = chains_->stats(); s.chainsEventsApplied = c.eventsApplied; s.chainsEventsDropped = c.droppedEvents; s.chainsEventsBad = c.badEvents; s.chainsChcNoNode = c.chcNoNode; s.chainsFailedBlocks = c.failedBlocks; s.chainsFeedMismatch = c.feedMismatch; s.chainsRefused = c.refused + c.busyRefused; }
  return s;
}

}  // namespace thunder
