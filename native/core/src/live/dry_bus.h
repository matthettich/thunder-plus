// THE DRY BUS (N1): hand-played pads with NO TRACK (live.h "DRY NOTES"). What the page's padOut() is to its Synth page, on the engine: a pool of voices of its own, their sum through a safety limiter of its own, added to the
// output AFTER the song's mixer, master and idle fade. No strip, no effects, no chains, no master: it needs no song and no play, a stop does not touch it, and the song is bit for bit what it is without it.
//
// VOICES. The caller names each note's voice, 0 .. kDryVoices - 1 (the page keeps the handles, as it keeps its AudioBufferSourceNodes): a note on a voice lets what that voice still sounds go (as a mono note takes its track:
// 4 ms, a synth pad's release up to 50 ms) and drops what was booked on it from its own start on; voices never touch each other, so choke, retrigger, Mono and the order of keys stay the page's own rules. The player is the song's own sampler (VoicePool, one of its "tracks" per
// voice), so a pad sounds here sample for sample as on a track with a flat strip.
//
// SOUNDFONTS (N5): a note that asks for it (DRY_FONT) plays a SoundFont pad's preset by the song's own SfPool code; the preset comes with the adopted pads, and the pads host counts these voices too (Players::setExtraPool), so it is
// never freed under one.
//
// LIVE ENGINES (N3): a pad made live here (dry_live.h) plays its engine instead of its buffer, in the same sum; the voices are named the same way.
//
// THE BUFFER PLAYER (N4, dry_player.h): sounds with no pad (a sample browser, the sample editor), in the same sum, with voices of its own.
//
// THE LIMITER is the song's safety limiter (MasterChain with nothing but SAFE_LIM: 3 ms of look-ahead, 1 ms with LOW LATENCY), in the path unless the note says THUNDER_LIVE_DRY_NOLIM (the song's LIMITER off; a switch
// while other dry voices sound moves them by the look-ahead at once, as the page's padRoute does).
//
// REAL TIME. The constructor allocates; on / off / render allocate nothing, take no lock, do no I/O. Quiet (no voice, and kDryTail seconds of silence run through the limiter, whose release is 120 ms): render() is not called.
#ifndef THUNDER_LIVE_DRY_BUS_H
#define THUNDER_LIVE_DRY_BUS_H
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

#include "live/dry_live.h"
#include "live/dry_player.h"
#include "master/chain.h"
#include "render/players.h"
#include "sf/sf_live.h"
#include "voice/voice.h"

namespace thunder {

constexpr int kDryVoices = 32;        // THUNDER_LIVE_DRY_VOICES
constexpr int kDryPool = 96;          // 64 slices booked ahead on one voice, and 32 keys
constexpr int kDrySf = 64;            // N5: SoundFont voices (about 40 KB each): 32 keys, and as many in their release
constexpr double kDryTail = 1.0;      // seconds
static_assert(kDryVoices <= kVoiceTracks - 1, "a dry voice is one track of the pool");

// One dry note, as the audio side gets it (checked by the control side: LiveHost::noteOnDry). ev: a SEV_NOTE whose track is the voice, with its time, rate, gain, pan, shape.
struct DryNote { bool font = false /* N5: DRY_FONT */; bool poly = false, tie = false, limiter = true, lowLat = false; double release = 0, glide = 0; int pad = -1; };

class DryBus {
 public:
  DryBus(double sr, int maxBlock) : sr_(sr), pool_(sr, kDryPool, false), lim_(sr, maxBlock), buf_(new float[(size_t)maxBlock * 2]()), max_(maxBlock), sf_(sr, kDrySf), live_(sr), player_(sr) {
    lim_.configure(master_chain_fresh(true)); }
  const VoicePool& pool() const { return pool_; }
  const sf::SfPool& fonts() const { return sf_; }   // N5
  DryLive& live() { return live_; }
  const DryLive& live() const { return live_; }
  DryPlayer& player() { return player_; }
  const DryPlayer& player() const { return player_; }
  bool busy() const { return pool_.active() > 0 || sf_.active() > 0 || tail_ > 0 || live_.awake() || player_.awake() || player_.dying(); }
  int voices() const { return pool_.active() + sf_.active() + live_.active() + player_.active(); }
  void setTime(double t, int64_t frame) { pool_.setTime(t); sf_.setFrame((uint64_t)frame); }

  // AUDIO, after the quantum's pads were adopted. 1: it plays; 0: nothing sounds (no such pad in the core, or a note the sampler refuses); -1: a tie that found nothing to move.
  int note(const SeqEvent& e, const DryNote& n, double bpm, const RenderPads* pads, StretchAskRing* ask) {
    if (live_.has(n.pad) && (!n.tie || live_.holds(e.track))) {   // N3: the pad's engine
      if (!n.tie) limiter(n);
      const int k = live_.note(e, n.pad, n.poly, n.tie, n.glide);
      if (k > 0 && !n.tie) { pool_.takeTrack(e.track, e.t); sf_.takeTrack(e.track, e.t); }   // (a buffer or a font this voice still sounds)
      return k;
    }
    if (n.tie) return sf_.retune(e.track, e.t, e.rate, n.glide) || pool_.retune(e.track, e.t, e.rate, n.glide) ? 1 : -1;
    if (n.font && pads && n.pad >= 0 && n.pad < kRenderPads && pads->sf[n.pad].font && !(e.has & (SH_ST | SH_CHOP))) {   // N5: the pad's font, by the song's own player
      const sf::SfPad& S = pads->sf[n.pad]; if (!sf_.covers(e, S)) return 0;   // (no zone for this key and level: nothing sounds, nothing is taken over; as a song note)
      if (!sf_.makeRoom()) return 0;
      limiter(n);
      VoiceKit kit; kit.syn = n.release > 0; kit.rel = n.release;
      pool_.takeTrack(e.track, e.t); live_.let(e.track, e.t); sf_.takeTrack(e.track, e.t);
      return sf_.note(e, nullptr, S, kit) ? 1 : 0;
    }
    if (!pads || n.pad < 0 || n.pad >= kRenderPads) return 0;
    VoiceBuf b = pads->buf[n.pad]; if (!b.data && !b.lay) return 0;
    if (e.has & SH_ST) {   // STRETCH: as Players::note
      const StKey k = st_key_of(e);
      if (const RenderStretch* s = pads->findStretch(n.pad, k)) b = s->buf;
      else { if (ask && !b.lay) { StretchAsk a; a.pad = n.pad; a.key = k; ask->push(a); } if (const RenderStretch* s2 = pads->nearStretch(n.pad, k)) b = s2->buf; }
    }
    b.noShape = true;
    limiter(n);
    VoiceKit kit; kit.syn = n.release > 0; kit.rel = n.release;   // no choke here: voices never touch each other
    if (VoicePool::playable(e, b)) { pool_.takeTrack(e.track, e.t); live_.let(e.track, e.t); sf_.takeTrack(e.track, e.t); }   // (a note the sampler refuses touches nothing)
    return pool_.note(e, nullptr, b, kit, bpm) ? 1 : 0;
  }
  // N4: a clip of the buffer player starts. lim: the limiter is in the path (as a note's).
  void play(const PlayerPlay& p, bool lim, bool lowLat) { DryNote n; n.limiter = lim; n.lowLat = lowLat; limiter(n); player_.play(p); }
  // The voices whose bit is set let go at `t`: over their release, notes booked for later stay (cut false), or in 4 ms, booked notes dropped (cut true).
  void off(uint32_t voices, bool cut, double t) {
    for (int v = 0; v < kDryVoices; v++) if (voices >> v & 1u) { if (cut) { pool_.cutTrack(v, t); sf_.cutTrack(v, t); } else { pool_.offTrack(v, t); sf_.offTrack(v, t); } live_.let(v, t, cut); } }

  // AUDIO, once a quantum while busy(): ADDS the bus into outL / outR. Returns the loudest |(L + R) / 2| before the limiter: what the page's analyser on padOut() reads.
  float render(float* outL, float* outR, int frames, double t0, int64_t frame0) {
    float* L = buf_.get(); float* R = L + max_;
    std::fill(L, L + frames, 0.f); std::fill(R, R + frames, 0.f);
    tail_ = pool_.active() > 0 || sf_.active() > 0 || live_.awake() || player_.sounds() ? (int64_t)(kDryTail * sr_) : std::max<int64_t>(0, tail_ - frames);
    pool_.render(L, R, frames, t0); sf_.render(L, R, frames, (uint64_t)frame0); live_.render(L, R, frames, frame0); player_.render(L, R, frames, frame0);
    if (player_.made()) tail_ = (int64_t)(kDryTail * sr_);
    float pk = 0; for (int i = 0; i < frames; i++) pk = std::max(pk, std::fabs(0.5f * (L[i] + R[i])));
    if (!limOn_) for (int i = 0; i < frames; i++) { outL[i] += L[i]; outR[i] += R[i]; }
    lim_.process(L, R, frames);   // out of the path it still hears the bus: back in, it has no old sound in its delay line
    if (limOn_) for (int i = 0; i < frames; i++) { outL[i] += L[i]; outR[i] += R[i]; }
    return pk;
  }
  // AUDIO, a quantum in which render() is not called: the sleeping engines' clocks run on
  void idle(int frames, int64_t frame0) { live_.render(buf_.get(), buf_.get() + max_, frames, frame0); }
  int latency() const { return limOn_ ? lim_.latency() : 0; }

 private:
  void limiter(const DryNote& n) {
    if (!(pool_.active() > 0 || sf_.active() > 0 || tail_ > 0 || live_.awake() || player_.sounds()) && lowLat_ != n.lowLat) { lowLat_ = n.lowLat; lim_.setLowLatency(n.lowLat); }   // (clears the delay line: only while nothing is in it)
    limOn_ = n.limiter;
  }
  double sr_;
  VoicePool pool_;
  MasterChain lim_;
  std::unique_ptr<float[]> buf_;
  int max_;
  int64_t tail_ = 0;                  // frames of silence still to run through the limiter
  bool limOn_ = true, lowLat_ = false;
  sf::SfPool sf_;                     // N5: SoundFont pads, a "track" per voice as pool_
  DryLive live_;
  DryPlayer player_;
};

}  // namespace thunder
#endif
