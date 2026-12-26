// THE DRY BUS (N1): hand-played pads with NO TRACK (live.h "DRY NOTES"). What the page's padOut() is to its Synth page, on the engine: a pool of voices of its own, their sum through a safety limiter of its own, added to the
// output AFTER the song's mixer, master and idle fade. No strip, no effects, no chains, no master: it needs no song and no play, a stop does not touch it, and the song is bit for bit what it is without it.
//
// VOICES. The caller names each note's voice, 0 .. kDryVoices - 1 (the page keeps the handles, as it keeps its AudioBufferSourceNodes): a note on a voice lets what that voice still sounds go (as a mono note takes its track:
// 4 ms, a synth pad's release up to 50 ms); voices never touch each other, so choke, retrigger, Mono and the order of keys stay the page's own rules. The player is the song's own sampler (VoicePool, one of its "tracks" per
// voice), so a pad sounds here sample for sample as on a track with a flat strip.
//
// THE LIMITER is the song's safety limiter (MasterChain with nothing but SAFE_LIM: 3 ms of look-ahead, 1 ms with LOW LATENCY), in the path unless the note says THUNDER_LIVE_DRY_NOLIM (the song's LIMITER off).
//
// REAL TIME. The constructor allocates; on / off / render allocate nothing, take no lock, do no I/O. Quiet (no voice, and kDryTail seconds of silence run through the limiter, whose release is 120 ms): render() is not called.
#ifndef THUNDER_LIVE_DRY_BUS_H
#define THUNDER_LIVE_DRY_BUS_H
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

#include "master/chain.h"
#include "render/players.h"
#include "voice/voice.h"

namespace thunder {

constexpr int kDryVoices = 32;        // THUNDER_LIVE_DRY_VOICES
constexpr int kDryPool = 96;          // 64 slices booked ahead on one voice, and 32 keys
constexpr double kDryTail = 1.0;      // seconds
static_assert(kDryVoices <= kVoiceTracks - 1, "a dry voice is one track of the pool");

// One dry note, as the audio side gets it (checked by the control side: LiveHost::noteOnDry). ev: a SEV_NOTE whose track is the voice, with its time, rate, gain, pan, shape.
struct DryNote { bool tie = false, limiter = true, lowLat = false; double release = 0, glide = 0; int pad = -1; };

class DryBus {
 public:
  DryBus(double sr, int maxBlock) : sr_(sr), pool_(sr, kDryPool, false), lim_(sr, maxBlock), buf_(new float[(size_t)maxBlock * 2]()), max_(maxBlock) {
    lim_.configure(master_chain_fresh(true)); }
  const VoicePool& pool() const { return pool_; }
  bool busy() const { return pool_.active() > 0 || tail_ > 0; }
  int voices() const { return pool_.active(); }
  void setTime(double t) { pool_.setTime(t); }

  // AUDIO, after the quantum's pads were adopted. false: nothing sounds (no such pad in the core, or a note the sampler refuses).
  bool note(const SeqEvent& e, const DryNote& n, double bpm, const RenderPads* pads, StretchAskRing* ask) {
    if (n.tie) { pool_.retune(e.track, e.t, e.rate, n.glide); return true; }
    if (!pads || n.pad < 0 || n.pad >= kRenderPads) return false;
    VoiceBuf b = pads->buf[n.pad]; if (!b.data && !b.lay) return false;
    if (e.has & SH_ST) {   // STRETCH: as Players::note
      const StKey k = st_key_of(e);
      if (const RenderStretch* s = pads->findStretch(n.pad, k)) b = s->buf;
      else { if (ask && !b.lay) { StretchAsk a; a.pad = n.pad; a.key = k; ask->push(a); } if (const RenderStretch* s2 = pads->nearStretch(n.pad, k)) b = s2->buf; }
    }
    b.noShape = true;
    if (!busy() && lowLat_ != n.lowLat) { lowLat_ = n.lowLat; lim_.setLowLatency(n.lowLat); }   // (clears the delay line: only while nothing is in it)
    limOn_ = n.limiter;
    VoiceKit kit; kit.syn = n.release > 0; kit.rel = n.release;   // no choke here: voices never touch each other
    return pool_.note(e, nullptr, b, kit, bpm);
  }
  // The voices whose bit is set let go at `t`: over their release (cut false), or in 4 ms, one booked for later never sounding (cut true).
  void off(uint32_t voices, bool cut, double t) {
    for (int v = 0; v < kDryVoices; v++) if (voices >> v & 1u) { if (cut) pool_.cutTrack(v, t); else { SeqEvent e; e.type = SEV_OFF; e.t = t; e.track = v; pool_.off(e); } } }

  // AUDIO, once a quantum while busy(): ADDS the bus into outL / outR. Returns the loudest |(L + R) / 2| before the limiter: what the page's analyser on padOut() reads.
  float render(float* outL, float* outR, int frames, double t0) {
    float* L = buf_.get(); float* R = L + max_;
    std::fill(L, L + frames, 0.f); std::fill(R, R + frames, 0.f);
    tail_ = pool_.active() > 0 ? (int64_t)(kDryTail * sr_) : std::max<int64_t>(0, tail_ - frames);
    pool_.render(L, R, frames, t0);
    float pk = 0; for (int i = 0; i < frames; i++) pk = std::max(pk, std::fabs(0.5f * (L[i] + R[i])));
    if (limOn_) lim_.process(L, R, frames);
    for (int i = 0; i < frames; i++) { outL[i] += L[i]; outR[i] += R[i]; }
    return pk;
  }
  int latency() const { return limOn_ ? lim_.latency() : 0; }

 private:
  double sr_;
  VoicePool pool_;
  MasterChain lim_;
  std::unique_ptr<float[]> buf_;
  int max_;
  int64_t tail_ = 0;                  // frames of silence still to run through the limiter
  bool limOn_ = true, lowLat_ = false;
};

}  // namespace thunder
#endif
