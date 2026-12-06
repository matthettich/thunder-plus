// N1 CLICK (PADFLASH-DESIGN 4): the page's metronome click, rendered by the core on its own beat clock.
//
// The page's click (index.html `click` / `metRun`): a triangle oscillator, 1568 Hz on the accent (beat n with n % 4 == 0, counted from PLAY) and 1046 Hz otherwise, a gain that is 0 at the start, rises
// linearly to `lv` over 2 ms and then exponentially to 0.0001 at 60 ms; lv = level x (accent ? 0.55 : 0.35); the same signal on both channels, added to the output (never into a render).
// Here: the SEV_BEAT events (t = a step's time in seconds, v = the song position in beats at it) give the beat grid; between two of them the beats are placed on the straight line that the Seq itself used to
// make `v` (v advances with the tempo that holds over the step, so the line is exact; no bpm is needed), and a step that sits on a beat clicks at its own time. Each click gets the frame llround(t * sr) of its
// beat, the same rule as the ROWS / NOTES records, and starts at that sample inside its quantum: sample 0 of a click is silent (the gain starts at 0), so the first non-zero sample is frame + 1.
//
// AUDIO THREAD ONLY (apart from construction): fixed arrays, no allocation, no lock, no log. The beat count runs while the click is off (the page's `met.next++` rule: switching it on mid-song stays on the beat);
// only the scheduling and the voices need `on`. With the click off, nothing pending and no voice sounding, render() is not called and the output is untouched (bit-identical).
#pragma once
#include <cmath>
#include <cstdint>

namespace thunder {

class MetroClick {
 public:
  static constexpr int kPend = 16;      // clicks waiting for their frame (the look-ahead is 0.25 s: 5 beats at 1200 bpm)
  static constexpr int kVoices = 2;     // a click lasts 60 ms; two overlap only above 1000 bpm; the oldest is stolen
  static constexpr double kAccentHz = 1568.0, kBeatHz = 1046.0, kAttack = 0.002, kLen = 0.060, kFloor = 0.0001, kAccentGain = 0.55, kBeatGain = 0.35;
  static constexpr double kLateSec = 0.02;   // the page: `tk >= ctx.currentTime - 0.02`: a click up to 20 ms late is played at once, later ones are skipped

  void setRate(double sr) { sr_ = sr; len_ = (int64_t)std::ceil(kLen * sr); }
  // The setting (LiveCmd::Metro). `level` 0..1 (the page's recS.lvl / 100), `every` the accent period in beats (0: no accent).
  void set(bool on, float level, int every) { on_ = on; level_ = level; every_ = every; }
  bool on() const { return on_; }
  // true while there is anything to render: the quantum loop calls render() only then (off and quiet: not at all).
  bool busy() const { return nPend_ > 0 || nVoice_ > 0 || on_; }

  // A new play (or a stop): the beat count starts again (the Seq's v starts at 0 at a play), what waits is dropped. Voices already sounding finish their 60 ms.
  void reset() { have_ = false; next_ = 0; nPend_ = 0; }
  // Drops the clicks that wait for a frame at or after `frame` (a stop at `frame`, an EXACT STOP at the pattern edge).
  void cutFrom(int64_t frame) { int w = 0; for (int i = 0; i < nPend_; i++) if (pend_[i].frame < frame) pend_[w++] = pend_[i]; nPend_ = w; }

  // One SEV_BEAT, in step order. `qStart`: the engine frame of the quantum that is being prepared (clicks are started in it or later).
  void beat(double t, double v, int64_t qStart) {
    if (!std::isfinite(t) || !std::isfinite(v)) return;
    if (have_ && v < vp_ - kEps) have_ = false;                       // the position went back (a snapshot took over, a jump): count again from here
    if (!have_) { next_ = (int64_t)std::ceil(v - kEps); if (next_ < 0) next_ = 0; }
    else if (v - vp_ > 1e-9) {
      while ((double)next_ < v - kEps) {                              // the beats inside the interval (tp, t)
        const double tk = tp_ + ((double)next_ - vp_) * (t - tp_) / (v - vp_);
        if ((double)next_ >= vp_ - kEps) place(tk, next_, qStart);
        next_++;
      }
    }
    if ((double)next_ <= v + kEps) { place(t, next_, qStart); next_++; }   // this step sits on a beat
    have_ = true; tp_ = t; vp_ = v;
  }

  // REC-NATIVE COUNT-IN: one click at engine time `tk` that sounds whatever `on` says (the page's countIn clicks with METRONOME off too), at the level set. Late by up to 20 ms: now; later: skipped. A full list drops it (counted).
  void cue(double tk, bool accent, int64_t qStart) {
    if (!std::isfinite(tk)) return;
    int64_t f = (int64_t)std::llround(tk * sr_);
    if (f < qStart) { if ((double)(qStart - f) > kLateSec * sr_) { late_++; return; } f = qStart; }
    if (nPend_ >= kPend) { dropped_++; return; }
    pend_[nPend_].frame = f; pend_[nPend_].accent = accent; pend_[nPend_].force = true; nPend_++;
  }

  // Adds the click to L / R (the quantum's samples `qStart` .. `qStart + n`): starts the voices that fall due, mixes every voice that sounds.
  void render(float* L, float* R, int n, int64_t qStart) {
    const int64_t qEnd = qStart + n;
    int w = 0;
    for (int i = 0; i < nPend_; i++) {
      if (pend_[i].frame < qEnd) { if (on_ || pend_[i].force) start(pend_[i]); }   // (a beat click that was waiting when the setting went off does not sound; a count-in click does)
      else pend_[w++] = pend_[i];
    }
    nPend_ = w;
    for (int vi = 0; vi < kVoices; vi++) {
      Voice& V = voice_[vi]; if (!V.live) continue;
      const double hz = V.accent ? kAccentHz : kBeatHz, wr = 6.283185307179586 * hz / sr_;
      const int K = (int)std::floor((0.5 * sr_ / hz - 1.0) / 2.0);   // odd harmonics 1, 3 .. 2K+1 below Nyquist (a band-limited triangle, like the page's PeriodicWave)
      const double lv = V.lv, decay = std::log(kFloor / lv) / (kLen - kAttack);
      int64_t k = qStart - V.start; int j = 0;
      if (k < 0) { j = (int)(-k); k = 0; }                              // the voice starts later in this quantum
      for (; j < n; j++, k++) {
        if (k >= len_) { V.live = false; nVoice_--; break; }
        const double ts = (double)k / sr_;
        const double g = ts < kAttack ? lv * ts / kAttack : lv * std::exp(decay * (ts - kAttack));
        const double ph = wr * (double)k, s1 = std::sin(ph), c2 = 1.0 - 2.0 * s1 * s1;
        double sm = -s1, s0 = s1, acc = s0;   // sin(-phi), sin(phi): the recurrence sin((m+2) phi) = 2 cos(2 phi) sin(m phi) - sin((m-2) phi) gives the odd harmonics
        acc = s0;
        for (int h = 1; h <= K; h++) { const double sn = 2.0 * c2 * s0 - sm; sm = s0; s0 = sn; acc += ((h & 1) ? -1.0 : 1.0) * s0 / (double)((2 * h + 1) * (2 * h + 1)); }
        const float o = (float)(g * acc * 0.8105694691387022);         // 8 / pi^2
        L[j] += o; R[j] += o;
      }
    }
  }

  uint32_t late() const { return late_; }          // clicks skipped because they were more than 20 ms late
  uint32_t dropped() const { return dropped_; }    // clicks lost because kPend were waiting

 private:
  struct Pend { int64_t frame; bool accent; bool force; };   // force: a count-in click (cue), sounds with the setting off
  struct Voice { bool live = false, accent = false; int64_t start = 0; double lv = 0; };
  static constexpr double kEps = 1e-6;

  void place(double tk, int64_t n, int64_t qStart) {
    if (!on_) return;
    int64_t f = (int64_t)std::llround(tk * sr_);
    if (f < qStart) { if ((double)(qStart - f) > kLateSec * sr_) { late_++; return; } f = qStart; }
    if (nPend_ >= kPend) { dropped_++; return; }
    pend_[nPend_].frame = f; pend_[nPend_].accent = every_ > 0 && n % every_ == 0; pend_[nPend_].force = false; nPend_++;
  }
  void start(const Pend& p) {
    const double lv = (double)level_ * (p.accent ? kAccentGain : kBeatGain);
    if (!(lv > 0)) return;                                              // level 0: silence (the page's gain ramp from 0 to 0)
    int vi = -1;
    for (int i = 0; i < kVoices; i++) if (!voice_[i].live) { vi = i; break; }
    if (vi < 0) { vi = voice_[0].start <= voice_[1].start ? 0 : 1; nVoice_--; }   // steal the oldest
    Voice& V = voice_[vi]; V.live = true; V.accent = p.accent; V.start = p.frame; V.lv = lv; nVoice_++;
  }

  double sr_ = 48000; int64_t len_ = 2880;
  bool on_ = false; float level_ = 0.6f; int every_ = 4;
  bool have_ = false; double tp_ = 0, vp_ = 0; int64_t next_ = 0;
  Pend pend_[kPend]; int nPend_ = 0;
  Voice voice_[kVoices]; int nVoice_ = 0;
  uint32_t late_ = 0, dropped_ = 0;
};

}  // namespace thunder
