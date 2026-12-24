// LAYERED PADS (live.h thunder_live_pad_layers_set; THUNDER_LIVE_CAP2_LAYERS): a pad made of 1 .. 9 stereo int16 layers of one length and rate, read by ONE voice (so the layers stay sample-locked), each
// layer with its own level, low cut and high cut. Thunder Plus never makes one. The voice code is VoicePool::runLayered (voice.cpp).
//
// CONTROLS. They live in the pad's own buffer (LayerPad), so they survive a retrigger and a REPLACED pad starts at unity. The control thread writes LayerCtl (atomics, last value wins: wait-free, nothing to
// overflow) and bumps `seq`; the audio thread takes it at the first voice it renders from the pad in a block. Ramps are functions of engine time, so every voice of the pad reads the same value and the
// block size does not matter. A pad no voice was rendered from in the previous block takes new values at once (nothing is sounding); a sounding one ramps them (at least kLayerMinRampMs).
// NOT the command ring: its commands are applied BEFORE a quantum adopts new pads, so a call right after a publish would land on the replaced pad.
#ifndef THUNDER_VOICE_LAYERS_H
#define THUNDER_VOICE_LAYERS_H
#include <atomic>
#include <cmath>
#include <cstdint>

namespace thunder {

constexpr int kMaxLayers = 9;
constexpr int kLayerVoices = 32;              // layered voices with filter state at once (per VoicePool); one more plays with its gains and no cuts
constexpr double kLayerMinRampMs = 5;         // the shortest ramp of a sounding layer: no click from a level jump or a cut switched on / off

struct LayerRamp {                            // AUDIO: linear from a (at t0) to b (at t1)
  double a = 0, b = 0, t0 = 0, t1 = 0;
  double at(double t) const { return t >= t1 ? b : t <= t0 ? a : a + (b - a) * ((t - t0) / (t1 - t0)); }
  bool moving(double t) const { return t < t1; }
  void to(double v, double t, double dur) { a = at(t); b = v; t0 = t; t1 = t + dur; }
  void snap(double v) { a = b = v; t0 = t1 = 0; }
};

struct LayerCtl {                             // CONTROL writes, AUDIO reads
  std::atomic<float> gain{1.0f}, lc{0.0f}, hc{0.0f}, rampMs{0.0f};
  std::atomic<uint32_t> seq{0};
};

struct LayerState {                           // AUDIO only
  uint32_t seen = 0;
  LayerRamp gain{1, 1, 0, 0};
  LayerRamp hpG, hpMix, lpG, lpMix;           // the SVF's prewarped g and the wet share (0: the filter is bypassed): low cut = high pass, high cut = low pass
};

struct LayerPad {
  int n = 0;                                  // 1 .. kMaxLayers
  const int16_t* l[kMaxLayers] = {};          // immutable once published
  const int16_t* r[kMaxLayers] = {};
  float scale[kMaxLayers] = {};
  LayerCtl ctl[kMaxLayers];
  LayerState st[kMaxLayers];
  double blockT0 = -1, blockT1 = -1;          // AUDIO: the last block a voice of this pad was rendered in
  int16_t* own = nullptr;                     // CONTROL: the copy this pad owns (delete[]), or
  void (*release)(void*) = nullptr;           // the taker's callback for data it lent (called once, on the control thread, when no voice can read it)
  void* user = nullptr;

  // AUDIO, once per block and pad (later voices of the same block find it done).
  void pickup(double sr, double tb0, double tb1) {
    if (tb0 == blockT0) return;
    const bool sounding = blockT1 >= tb0 - 0.5 / sr;
    blockT0 = tb0; blockT1 = tb1;
    for (int k = 0; k < n; k++) {
      LayerState& s = st[k]; const uint32_t q = ctl[k].seq.load(std::memory_order_acquire);
      if (sounding && q == s.seen) continue;
      s.seen = q;
      const double g = ctl[k].gain.load(std::memory_order_relaxed), ms = ctl[k].rampMs.load(std::memory_order_relaxed);
      const double dur = (ms > kLayerMinRampMs ? ms : kLayerMinRampMs) / 1000;
      if (sounding) s.gain.to(g, tb0, dur); else s.gain.snap(g);
      cut(s.hpG, s.hpMix, ctl[k].lc.load(std::memory_order_relaxed), sr, tb0, dur, sounding);
      cut(s.lpG, s.lpMix, ctl[k].hc.load(std::memory_order_relaxed), sr, tb0, dur, sounding);
    }
  }
  static void cut(LayerRamp& g, LayerRamp& mix, double hz, double sr, double t, double dur, bool sounding) {
    if (!(hz > 0)) { if (sounding) mix.to(0, t, dur); else mix.snap(0); return; }   // off: fade to dry, the cutoff stays where it was
    const double f = hz < 10 ? 10 : (hz > sr * 0.45 ? sr * 0.45 : hz), v = std::tan(3.14159265358979323846 * f / sr);
    if (!sounding) { g.snap(v); mix.snap(1); return; }
    if (mix.at(t) == 0) g.snap(v); else g.to(v, t, dur);                            // switched on: at its cutoff at once, faded in
    mix.to(1, t, dur);
  }
};

// One voice's filter memory, one layer: [channel][high pass ic1, ic2, low pass ic1, ic2]
struct LayerVoiceState { double z[kMaxLayers][2][4]; };

}  // namespace thunder
#endif
