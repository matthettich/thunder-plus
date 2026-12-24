// FxBank (U14): the track-effect hosts of a song (one per track and one for the master), the commands that reach them (the sequencer's FXO / FLX /
// GAT / RTG `fxc`, FXV `fxp`, `fxreset`) and the hooks the mixer calls (Mixer::setFx / setMasterFx). Commands as the page player books them:
// at max(t, now) + the delay the node's beat clock has (Mixer::clockDelaySec, n._cd._pv); a command for a node that has no slots yet waits in
// `fxcPend` and is booked when the node is made, at max(t, now) WITHOUT that shift; FXV (the core's tcAt) is not shifted either. Those are
// the three "latency AUTO leftovers" of U10 as far as tfx can reach them (a clocked effect after a latency effect needs U15 / U18).
#ifndef THUNDER_FX_FXBANK_H
#define THUNDER_FX_FXBANK_H
#include <memory>

#include "fx/fxhost.h"
#include "mix/mix.h"
#include "mix/pdc.h"
#include "seq/seq.h"
#include "song/song.h"

namespace thunder {

class FxBank {
 public:
  explicit FxBank(double sr);
  FxHost& host(int t) { return *h_[t]; }              // 0..kSongNT-1 the tracks, kSongNT the master (the AUDIO side's numbering)
  // TRACKS MOVED (web 884: the MONO / POLY counts changed while playing). A track's host (its effects with their state and tails, its lanes) goes with the track: the host now at t is the one that was at from[t]
  // (a permutation of 0..kSongNT, the master fixed). Two views, so that neither thread reads what the other writes: CONTROL plans on ctlHost() (moveCtl at the song publish), AUDIO commits and renders on host()
  // (moveAudio, in the quantum that adopts that song). No allocation.
  FxHost& ctlHost(int t) { return *ctl_[t]; }
  void moveCtl(const int* from);
  void moveAudio(const int* from, Mixer& m);
  const FxHost& host(int t) const { return *h_[t]; }
  // Control thread: the song's S.tfx / S.mfx (normTfx + tfxChain, wasm effects only), committed now (offline: before the first block). bpm: the song's;
  // restartN: tgate's restart counter (the page's fxRestartN).
  void load(const Song& S, double bpm, double restartN = 0);
  // The mixer's hooks for every track that has slots (and the master's through `masterHook`, which the caller may wrap: the master chain follows).
  void attach(Mixer& m, bool master = true);
  // U37 P3, the LIVE host's commit (audio thread, between blocks; the plan was made on the control thread by host(track).planFromSong / plan). What load() + attach() do for one host, one at a time:
  // FxHost::commit, then the track's mixer hook is set (slots) or cleared (none), and the FXC commands that waited for a node are booked at max(t, now) (flush). The master (track kSongNT) has no mixer hook
  // here: the caller's master hook decides (it also carries the master chain). Allocates nothing, takes no lock. The plan stays its owner's: the objects it retired go with it (deleted on the control thread).
  void commitLive(int track, FxPlan* p, Mixer& m, double now);
  static void hook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds);
  /* FX SIDECHAIN SOURCES (n1/fx-sidechain-sources). The page connects every effects node (a track's or the master's) to the Sources its slots pick (fxKeySync, index.html
     24140-24149): input 1 = the one ChannelMerger of the tracks' own sounds (tapNode: `buses[t].inp`, the TRIM output, mono down-mix, the SAME quantum: Mixer::tap), told which
     channel is which track (`tapmap` = keyTrackList); input 2 = the chains sends after the page's 128-sample DelayNode (the sum every chains node's Sidechain Outs made in the
     quantum before: ChainsHost::sendIn). The worklet's mctx.key reads them (21514-21516, FxHost::srcKey).
     HERE: every host is given the identity tap map once (channel t = track t, as the chains hook does), and before each process() call `sources(t, frames)` hands it one
     pointer per track (Mixer::tap: null for a track that is not tapped, which the host reads as zeros, as the page's tapIdx -1) and the 8 send sums (setSends; none: zeros).
     The tracks tapped for the effects are the union of what the committed plans of all hosts pick (FxPlan::keyTracks), set on the mixer at every commit (Mixer::setFxTaps).
     sources(): AUDIO THREAD, nothing allocated, no lock; the arrays live in the bank (FxHost keeps the pointer to them until the next call). */
  void sources(int t, int frames);
  // CONTROL thread or between blocks, before the hooks read them: the chains host's 8 send sums (ChainsHost::sendIn(k), stable for the host's life), or nullptr / 0 when there is no chains host
  // (the page's sendBus then has no input: zeros). The buffers hold one 128-frame quantum: a hook call longer than that passes no sends (counted: sendLong()).
  void setSends(const float* const* sends, int n) { nSend_ = 0; for (int k = 0; k < kSendMax; k++) sendP_[k] = nullptr; if (sends) for (int k = 0; k < n && k < kSendMax; k++) sendP_[k] = sends[k]; nSend_ = sends && n > 0 ? (n < kSendMax ? n : kSendMax) : 0; }
  uint32_t keyMask() const { uint32_t m = 0; for (int t = 0; t <= kSongNT; t++) m |= keys_[t]; return m; }   // the tracks the committed plans pick as a Source (audio side; tests)
  uint64_t sendLong() const { return sendLong_; }
  // The sequencer's events. now: the block's start time. true: taken.
  bool event(const SeqEvent& e, double now, const Mixer& m);
  void reset(int track, double t, double now);      // fxreset
  // LATENCY COMP: one record per track slot (the pump slots' measured latency: the page counts only pump effects) for pdc_plan; returns the count (<= max)
  int pdcSlots(PdcSlot* out, int max) const;
  void setBpm(double bpm) { bpm_ = bpm; }
  void setIrs(const modfx::SongIR* const* irs) { for (int t = 0; t <= kSongNT; t++) own_[t]->setIrs(irs); }   // FxHost::setIrs on every host
  // FX1: the master's pump effects' latency in samples, as pass() adds it to a render's start (`pumpChainLatency(S.mfx, sr)`: a slot counts when it is ON or has a bypass of its own)
  int64_t masterPumpLatency() const;
  // FX1: slots of the song left out of a host, by reason (FxRefusal), over all hosts; FXV events for a pump slot (not played yet) and for slots that are not there
  uint32_t refused(int why) const { uint32_t n = 0; for (int t = 0; t <= kSongNT; t++) n += own_[t]->refused(why); return n; }
  uint32_t fxvRefused() const { return fxvRefused_; }
  // STEM groups silenced (FxHost::setStemSilence) on the tracks' hosts, buses included; an offline render only (STEM is not on the master)
  void setStemSilence(uint32_t mask) { for (int t = 0; t < kSongNT; t++) own_[t]->setStemSilence(mask); }
  // PS (1 Dec, the pump spare: fxpump.cpp): the live host switches the spares on for its hosts and services them from its control side (collect()); an offline render never does
  void setSpares(bool on) { for (int t = 0; t <= kSongNT; t++) own_[t]->setSpares(on); }
  // SWAP FADE (fxhost.h): the live host's hosts crossfade a slot swapped while sounding; the ghosts are deleted by reapGhosts (control thread, collect())
  void setSwapFade(bool on) { for (int t = 0; t <= kSongNT; t++) own_[t]->setSwapFade(on); }
  int reapGhosts() { int n = 0; for (int t = 0; t <= kSongNT; t++) n += own_[t]->reapGhosts(); return n; }
  // PS (2 Dec, the lead's review): AT MOST ONE instance per call over all hosts (a prepare is milliseconds and megabytes; a song stopping rests every pump slot at once, and the burst of prepares used to run inside one collect(), so a control
  // task that arrived meanwhile waited for all of them). Every host is still called (budget 1, then 0 once an instance is made) so their hand-backs are freed. The scan starts at a rotating host (spareFrom_: control thread only), advanced
  // one per call, so host 0 cannot starve host 32. Returns the number made (0 or 1); the rest is served by the following collect() calls.
  int serviceSpares() {
    int n = 0, prep = 0; const int nh = kSongNT + 1;
    for (int i = 0; i < nh; i++) { int pr = 0; n += own_[(spareFrom_ + i) % nh]->serviceSpares(prep >= 1 ? 0 : 1, &pr); prep += pr; }   // (the budget counts prepares run, not only instances kept)
    spareFrom_ = (spareFrom_ + 1) % nh; return n;
  }
  uint32_t spareAdopts() const { uint32_t n = 0; for (int t = 0; t <= kSongNT; t++) n += own_[t]->spareAdopts(); return n; }
  uint32_t spareDropped() const { uint32_t n = 0; for (int t = 0; t <= kSongNT; t++) n += own_[t]->spareDropped(); return n; }
  uint32_t modRemakes() const { uint32_t n = 0; for (int t = 0; t <= kSongNT; t++) n += own_[t]->modRemakes(); return n; }
  uint32_t modDead() const { uint32_t n = 0; for (int t = 0; t <= kSongNT; t++) n += own_[t]->modDead(); return n; }
  uint32_t pendDropped() const { return pendDropped_; }
  int pending() const { return nPend_; }

 private:
  int spareFrom_ = 0;   // PS (2 Dec): the host the next serviceSpares() scan starts at (control thread only)
  struct Pend { int track, p; double v, t; };
  struct Ov { double v[kModMaxParams]; unsigned mask; };
  void flush(int track, double now);
  double sr_, bpm_ = 120, restartN_ = 0;
  const Mixer* mix_ = nullptr;   // attach(): the hooks read the beat clock each effects node hears (Mixer::beat) from it
  std::unique_ptr<FxHost> own_[kSongNT + 1];   // the hosts themselves, never moved (control-side sweeps go over these)
  FxHost* h_[kSongNT + 1] = {nullptr};          // AUDIO: the host of each number
  FxHost* ctl_[kSongNT + 1] = {nullptr};        // CONTROL: the same, ahead by a publish not yet adopted
  static constexpr int kPend = 256;
  Pend pend_[kPend]; int nPend_ = 0; uint32_t pendDropped_ = 0, fxvRefused_ = 0;
  Ov ov_[kSongNT + 1][kFxSlots];
  // FX SIDECHAIN SOURCES (sources() above). keys_: per host, the committed plan's FxPlan::keyTracks (written where the plan is committed: load(), commitLive()).
  static constexpr int kSendMax = 8;
  uint32_t keys_[kSongNT + 1] = {0};
  const float* tapP_[kSongNT] = {nullptr};
  const float* sendP_[kSendMax] = {nullptr}; int nSend_ = 0; uint64_t sendLong_ = 0;
};

}  // namespace thunder
#endif
