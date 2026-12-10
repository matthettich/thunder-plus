// THE MASTER CHAIN (N1, unit U12): what the page puts between the master's MASTER VOL and its OUT fader (index.html rtRoute, pass()):
//
//   out (MASTER VOL) -> [master pump FX: U18] -> [mastering: EQ biquads -> the thunder-master worklet (suppressor, compressor, limiter)]
//                    -> [safety limiter] -> mo (OUT) -> the device
//
//   mastering  S.mst.on (OFF by default: freshMst). The EQ is native biquads (master/eq.h), only while mst.on and eq.on; the worklet is made only when a
//              stage needs it (mstNeedsWk: sup, comp or lim on); freshMst has the compressor and the limiter ON and the suppressor off, the EQ flat, so a
//              song that only switches mastering on gets the EQ (flat) -> compressor -> limiter. Auto master / the pump mastering effects are U18, not this.
//   safety     S.limiter (ON by default, `limiter:true` in a song): the worklet's limiter alone with SAFE_LIM (3 ms look-ahead, true peak, -1 dB ceiling,
//              120 ms release, no drive), and it is bypassed when the mastering chain has its own limiter on (rtRoute's mLim = mst.on && mst.lim.on).
//              Chrome's DynamicsCompressorNode + soft-clip WaveShaper (mkLimiter / softClip) is only the page's stand-in until the worklet has loaded
//              and where worklets are missing: NOT ported (nothing in a render uses it: pass() waits for mwReady).
//   OUT        the mixer's `mo` lane: after this chain (the Mixer's master hook is called at exactly this point, then OUT).
//   DC / soft clip: none in the chain (the soft clip is the stand-in's); samples outside (-64, 64) and NaN are zeroed at the worklet's input only.
//
// Latency (what pass() trims): mastering's (suppressor 2560 + limiter look) + the safety limiter's look, in samples: latency().
#ifndef THUNDER_MASTER_CHAIN_H
#define THUNDER_MASTER_CHAIN_H
#include <memory>

#include "master/eq.h"
#include "master/master.h"
#include "mix/mix.h"
#include "rt/json.h"

namespace thunder {

struct MasterChainConfig {
  bool mstOn = false;                 // S.mst.on
  bool eqOn = true; int nBands = 0; EqBand bands[kEqMaxBands];
  MasterSet set;                      // mstSet(M): sup, comp and lim as the song has them (all three present)
  bool safety = false;                // S.limiter
  MasterChainConfig();
};
// normMst() for the song's `mst` (a Missing / non-object gives freshMst) and the song's limiter flag. Clamps to MST_RANGES / the band limits as the page does.
MasterChainConfig master_chain_from_song(Json mst, bool limiter);
// freshMst's defaults (mst off, flat EQ with the six default bands, comp + lim on, sup off), safety as given
MasterChainConfig master_chain_fresh(bool safety);

class MasterChain {
 public:
  MasterChain(double sampleRate, int maxBlock);   // allocates (control thread)
  // rtRoute / pass(): the chain for this configuration. Allocation-free; the processors' states are kept (a render configures once, before its first block).
  void configure(const MasterChainConfig& c);
  void process(float* L, float* R, int frames);   // in place
  // LOW LATENCY (live only: LiveHost applies it with a play's configuration; a render never calls it): the SAFETY limiter runs with kLowLatSafetyLookMs of look-ahead instead of SAFE_LIM's 3 ms
  // (its true-peak detector and its clip at the ceiling stay, so no sample passes -1 dBFS). Mastering's own stages are the song's and are not touched. Audio thread, allocation-free (the
  // limiter's buffers are sized at construction); a change clears the safety limiter's delay line, so it is made only as a song starts. Off: exactly the chain of before.
  static constexpr double kLowLatSafetyLookMs = 1.0;
  void setLowLatency(bool on);
  bool lowLatency() const { return lowLat_; }
  bool mstActive() const { return mstOn_; }        // mastering is in the path (mst.on)
  bool eqActive() const { return eq_.nodes() > 0; }
  bool workletActive() const { return wkOn_; }     // the thunder-master worklet exists (a stage needs it)
  bool safetyActive() const { return safeOn_; }    // the safety limiter is in the path (S.limiter and not replaced by mastering's limiter)
  int latency() const;                             // mstLatency + safeLatency, samples
  int latencyMastering() const;
  int latencySafety() const;
  MasterEq& eq() { return eq_; }
  // SLEEP (N1): the one switch for the whole chain (the EQ, mastering's suppressor, the safety limiter), what the tests compare against; default on (-DTHUNDER_MASTER_NO_SLEEP builds it off).
  void setSleep(bool on) { eq_.setSleep(on); mst_->setSleep(on); safe_->setSleep(on); }
  // THE DITHER FLOOR, chain-wide (see MasterProcessor::setSilenceFloor, which this also sets for mastering): a block that reaches the EQ with every sample at or under `f` is replaced by exact zeros before
  // it, so a bus that carries nothing but the effects hosts' 1e-18 anti-denormal dither lets the EQ run down to +0 and sleep. The same one approximation as mastering's (the output differs by about
  // 1e-18 absolute while the dither lasts); the sleep itself stays exact, compared with the sleep off at the same floor. 0 (default): none, the chain is exactly the worklet's.
  void setSilenceFloor(double f) { floor_ = f > 0 ? f : 0; mst_->setSilenceFloor(f); }
  bool eqSleeping() const { return eq_.sleeping(); }
  MasterProcessor& mastering() { return *mst_; }
  MasterProcessor& safety() { return *safe_; }
  // the Mixer's master hook (Mixer::setMasterFx(&MasterChain::hook, chain))
  static void hook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds);
 private:
  double sr_;
  MasterEq eq_; std::unique_ptr<MasterProcessor> mst_, safe_;
  bool mstOn_ = false, wkOn_ = false, safeOn_ = false, lowLat_ = false;
  double floor_ = 0;
  MasterSet safeSet() const;   // SAFE_LIM, with the low-latency look-ahead when lowLat_
};

}  // namespace thunder
#endif
