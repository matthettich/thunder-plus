// See fxbank.h.
#include "fx/fxbank.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "modfx/modfx.h"
#include "rt/jsmath.h"

namespace thunder {

FxBank::FxBank(double sr) : sr_(sr) {
  for (int t = 0; t <= kSongNT; t++) { own_[t].reset(new FxHost(sr)); h_[t] = ctl_[t] = own_[t].get(); }
  for (int t = 0; t <= kSongNT; t++) for (int k = 0; k < kFxSlots; k++) ov_[t][k].mask = 0;
  int id[kSongNT]; for (int t = 0; t < kSongNT; t++) id[t] = t;
  for (int t = 0; t <= kSongNT; t++) h_[t]->setTapMap(id, kSongNT);   // FX SIDECHAIN SOURCES: channel t of the taps is track t (sources())
}
void FxBank::load(const Song& S, double bpm, double restartN) {
  bpm_ = bpm; restartN_ = restartN;
  // the MODFX modules draw their seeds from ONE counter, as the page's audio thread has one (chains-worklet.js nextSeed): the master's node is made first (pass()), then the tracks in order
  modfx::SeedCounter seeds;
  { std::unique_ptr<FxPlan> p(h_[kSongNT]->planFromSong(S.mfx, bpm, restartN, &seeds)); if (p) { h_[kSongNT]->commit(p.get()); keys_[kSongNT] = p->keyTracks(); } }
  for (int t = 0; t < kSongNT; t++) { std::unique_ptr<FxPlan> p(h_[t]->planFromSong(S.tfx.at((size_t)t), bpm, restartN, &seeds)); if (p) { h_[t]->commit(p.get()); keys_[t] = p->keyTracks(); } }
  for (int t = 0; t <= kSongNT; t++) if (h_[t]->slotCount() > 0) flush(t, 0);
}
void FxBank::attach(Mixer& m, bool master) {
  mix_ = &m;
  m.setFxTaps(keyMask());   // FX SIDECHAIN SOURCES: the tracks the slots pick are tapped by the mixer (the master's picks too, whether or not the caller lets this bank hook the master)
  for (int t = 0; t < kSongNT; t++) m.setFx(t, h_[t]->slotCount() > 0 ? &FxBank::hook : nullptr, this);
  if (master && h_[kSongNT]->slotCount() > 0) m.setMasterFx(&FxBank::hook, this);
}
void FxBank::commitLive(int track, FxPlan* p, Mixer& m, double now) {
  if (track < 0 || track > kSongNT || !p) return;
  mix_ = &m;
  h_[track]->commit(p);
  keys_[track] = p->keyTracks(); m.setFxTaps(keyMask());   // FX SIDECHAIN SOURCES: this host's picks from now on
  if (track < kSongNT) m.setFx(track, h_[track]->running() ? &FxBank::hook : nullptr, this);   // SWAP FADE: on while slots retired by this commit still fade out
  if (h_[track]->slotCount() > 0) flush(track, now);
}
void FxBank::moveCtl(const int* from) {
  FxHost* was[kSongNT + 1]; for (int t = 0; t <= kSongNT; t++) was[t] = ctl_[t];
  for (int t = 0; t < kSongNT; t++) ctl_[t] = was[from[t]];
}
void FxBank::moveAudio(const int* from, Mixer& m) {
  FxHost* was[kSongNT + 1]; uint32_t keys[kSongNT + 1]; for (int t = 0; t <= kSongNT; t++) { was[t] = h_[t]; keys[t] = keys_[t]; }
  int to[kSongNT + 1]; for (int t = 0; t <= kSongNT; t++) to[t] = t;
  for (int t = 0; t < kSongNT; t++) { h_[t] = was[from[t]]; keys_[t] = keys[from[t]]; to[from[t]] = t; }
  for (int i = 0; i < nPend_; i++) if (pend_[i].track >= 0 && pend_[i].track < kSongNT) pend_[i].track = to[pend_[i].track];
  // the FXV override masks go with their hosts too (reset() reads them to give each moved slot its own settings back): one row of temporary, cycle by cycle, no allocation
  uint32_t done = 0;
  for (int s = 0; s < kSongNT; s++) {
    if (done >> s & 1u) continue;
    Ov first[kFxSlots]; std::memcpy(first, ov_[s], sizeof first);
    int t = s; for (; from[t] != s; t = from[t]) { std::memcpy(ov_[t], ov_[from[t]], sizeof first); done |= 1u << t; }
    std::memcpy(ov_[t], first, sizeof first); done |= 1u << t;
  }
  for (int t = 0; t < kSongNT; t++) m.setFx(t, h_[t]->running() ? &FxBank::hook : nullptr, this);
  m.setFxTaps(keyMask());
}
void FxBank::hook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed*, int) {
  FxBank* b = (FxBank*)user; if (track < 0 || track > kSongNT) return;
  b->sources(track, frames);   // FX SIDECHAIN SOURCES: this quantum's taps and sends (fxbank.h)
  // the clock this node hears (clkBus through the node's own delay), valid during the mixer's render: the node's `bp` param, `frames` long
  b->h_[track]->process(L, R, frames, t0, b->mix_ ? b->mix_->beat(track) : nullptr, b->mix_ ? frames : 0);
}
// FX SIDECHAIN SOURCES (fxbank.h). AUDIO THREAD, inside Mixer::render (a track's hook, or the master hook through its caller): the taps are this render()'s (Mixer::render made them
// before any track ran: the same quantum, as the page's DAG), the sends are what ChainsHost::blockHook summed at the start of this render() (the chains nodes' sends of the
// quantum before: the page's DelayNode of 128 / sr). Pointer copies only: 32 + 8 stores, no allocation, no lock. The host reads them only inside the process() call that follows.
void FxBank::sources(int t, int frames) {
  if (t < 0 || t > kSongNT) return;
  for (int k = 0; k < kSongNT; k++) tapP_[k] = mix_ ? mix_->tap(k) : nullptr;
  const bool snd = nSend_ > 0 && frames <= 128;   // (the send sums hold one quantum: FxHost::srcKey adds the chunk offset of a longer call, which would read past them)
  if (nSend_ > 0 && !snd) sendLong_++;
  h_[t]->setSources(tapP_, kSongNT, snd ? sendP_ : nullptr, snd ? nSend_ : 0);
}
void FxBank::flush(int track, double now) {   // fxcFlush: booked at max(t, now), no clock-delay shift
  int w = 0;
  for (int i = 0; i < nPend_; i++) { const Pend& e = pend_[i]; if (e.track == track) h_[track]->lane(e.p, e.v, std::max(e.t, now)); else pend_[w++] = e; }
  nPend_ = w;
}
void FxBank::reset(int track, double t, double now) {
  if (track < 0 || track > kSongNT) return;
  const double at = std::max(t, now); h_[track]->reset(at);
  // resetSeq: fxOv.clear() and each moved slot gets its own settings again (FXV values must not come back with the next FXV of the slot, nor into the next song)
  // applied NOW, not queued (`at` is inside this quantum: the live host's command time): a PLAY or an fx commit that follows in the same quantum must find nothing of the old song waiting
  FxHost& H = *h_[track]; H.dropFxv();
  for (int k = 0; k < kFxSlots; k++) {
    Ov& o = ov_[track][k]; if (!o.mask) continue; o.mask = 0;
    const FxEntry* c = nullptr; for (int i = 0; i < H.chainSize(); i++) if (H.chainEntry(i)->slot == k) { c = H.chainEntry(i); break; }
    if (!c || fx_is_pump(c->t)) continue;
    if (fx_is_mod(c->t)) { double bytes[kModMaxParams], mp[kModMaxParams]; for (int i = 0; i < c->nmp; i++) bytes[i] = c->mb[i]; fx_mod_map(c->t, bytes, mp); H.restore(k, mp, c->nmp); }
    else { double p[12]; fx_map(c->t, c->vals, sr_, bpm_, restartN_, p); H.restore(k, p, 12); }
  }
  int w = 0; for (int i = 0; i < nPend_; i++) if (pend_[i].track != track) pend_[w++] = pend_[i]; nPend_ = w;
}
bool FxBank::event(const SeqEvent& e, double now, const Mixer& m) {
  const int tr = e.track >= kSongNT ? kSongNT : e.track; if (tr < 0) return false;
  if (e.type == SEV_FXC) {
    if (e.p < 0 || e.p > 10) return false;
    FxHost& H = *h_[tr];
    if (H.slotCount() > 0) { H.lane(e.p, e.v, std::max(e.t, now) + m.clockDelaySec(tr)); return true; }
    if (nPend_ < kPend) pend_[nPend_++] = Pend{tr, e.p, e.v, e.t}; else pendDropped_++;   // FIRST PLAY: the node is not there yet
    return true;
  }
  if (e.type == SEV_FXP) {   // FXV: the slot's controls with this one moved, mapped, queued at its time (unshifted)
    FxHost& H = *h_[tr]; const FxEntry* c = nullptr; for (int i = 0; i < H.chainSize(); i++) if (H.chainEntry(i)->slot == e.slot) { c = H.chainEntry(i); break; }
    if (c && fx_is_pump(c->t)) { fxvRefused_++; return false; }   // a pump slot's FXV (pumpPv over the rows that are LFO targets) is not played yet: counted
    if (c && fx_is_mod(c->t)) {   // a MODFX slot: the control's byte moved to q.min + round((q.max - q.min) * v / 255), the module's values made again (fxvMsg: {pset:{slot, mp}})
      int bmin, bmax; if (e.slot < 0 || e.slot >= kFxSlots || !fx_mod_bounds(c->t, e.pi, &bmin, &bmax)) return false;
      Ov& o = ov_[tr][e.slot]; o.v[e.pi] = bmin + js_round((double)(bmax - bmin) * e.v / 255); o.mask |= 1u << e.pi;
      double bytes[kModMaxParams], mp[kModMaxParams]; for (int i = 0; i < c->nmp; i++) bytes[i] = o.mask >> i & 1u ? o.v[i] : c->mb[i];
      fx_mod_map(c->t, bytes, mp); H.psetMod(std::max(e.t, now), e.slot, mp, c->nmp, true); return true;
    }
    if (!c || e.slot < 0 || e.slot >= kFxSlots || e.pi < 0 || e.pi >= c->nvals) return false;
    Ov& o = ov_[tr][e.slot]; const int mn = fx_param_min(c->t, e.pi), mx = fx_param_max(c->t, e.pi);
    o.v[e.pi] = mn + js_round((double)(mx - mn) * e.v / 255); o.mask |= 1u << e.pi;
    double vals[12]; for (int i = 0; i < 12; i++) vals[i] = c->vals[i]; for (int i = 0; i < c->nvals; i++) if (o.mask >> i & 1u) vals[i] = o.v[i];
    double p[12]; fx_map(c->t, vals, sr_, bpm_, restartN_, p); H.psetAt(std::max(e.t, now), e.slot, p, true); return true;
  }
  return false;
}
int64_t FxBank::masterPumpLatency() const {
  const FxHost& H = *h_[kSongNT]; int64_t n = 0;
  for (int i = 0; i < H.slotCount(); i++) if (fx_is_pump(H.slotType(i)) && (H.slotOn(i) || H.slotBypass(i))) n += (int64_t)H.slotLatency(i);   // pumpSlotLat: on, or a bypass of its own
  return n;
}
int FxBank::pdcSlots(PdcSlot* out, int max) const {
  int n = 0;
  for (int t = 0; t < kSongNT; t++) for (int i = 0; i < h_[t]->slotCount() && n < max; i++) out[n++] = PdcSlot{t, h_[t]->slotNumber(i), h_[t]->slotOn(i), h_[t]->slotBypass(i), h_[t]->slotLatency(i)};
  return n;
}

}  // namespace thunder
