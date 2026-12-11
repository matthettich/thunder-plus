// MIDI CLOCK FOLLOW (n1/clock-follow; THUNDER_LIVE_CAP_CLOCK_FOLLOW; docs/port/CLOCK-FOLLOW-NOTES.md). The pure parts, with no host in them (tested alone by native/tests/test_clock_follow.cpp):
//   ClockEstimator   the page's tempo estimate (index.html clkIn): timestamps in ms, a window of at most 49, started again after a gap over 1000 ms, a tempo from 25 stamps on:
//                    bpm = 60000 / (24 * (T[last] - T[0]) / (n - 1)), kept only inside 20 .. 400.
//   clock_row_at     the page's songRowAt: among the rows with beat <= P + 1e-6 the one with the highest beat, equal beats: the higher row.
//   clock_phase      the page's phase nudge: target = bpm * (1 + clamp(err / 2, -lim, lim)), lim 0.08 when |err| > 0.05 else 0.03, only when |err| < 2.
//   ClockSource      the page's clkFrom: the first source that sends clock, kept until it has been quiet for 2 s.
// All of it is plain arithmetic on fixed arrays: no allocation, no lock, no log; safe on the audio thread.
#ifndef THUNDER_LIVE_CLOCK_FOLLOW_H
#define THUNDER_LIVE_CLOCK_FOLLOW_H

#include <cmath>
#include <cstdint>

namespace thunder {

constexpr int kClockWindow = 49;      // the page: `if (T.length > 49) T.shift()`
constexpr int kClockMinStamps = 25;   // the page: `if (T.length < 25) return`

class ClockEstimator {
 public:
  void reset() { n_ = 0; }
  int count() const { return n_; }
  // One tick at `ms` (the page's `ts`). Returns true and sets *bpm when the estimate is valid (>= 25 stamps and inside 20 .. 400), false otherwise.
  bool push(double ms, double* bpm) {
    if (n_ && ms - T_[n_ - 1] > 1000) n_ = 0;   // the clock stopped for a while: start over
    if (n_ == kClockWindow) { for (int i = 1; i < n_; i++) T_[i - 1] = T_[i]; n_--; }
    T_[n_++] = ms;
    if (n_ < kClockMinStamps) return false;
    const double b = 60000.0 / (24.0 * (T_[n_ - 1] - T_[0]) / (n_ - 1));
    if (!(b >= 20 && b <= 400)) return false;
    *bpm = b;
    return true;
  }
 private:
  double T_[kClockWindow] = {0};
  int n_ = 0;
};

struct ClockRow { int32_t row; int32_t reserved; double beat; };

// The row to start from for a position P (beats) into the block. Returns the index in rows[], or -1 (the page's `null`).
inline int clock_row_at(const ClockRow* rows, int n, double P) {
  int best = -1;
  for (int i = 0; i < n; i++) {
    if (!(rows[i].beat <= P + 1e-6)) continue;
    if (best < 0 || rows[i].beat > rows[best].beat || (rows[i].beat == rows[best].beat && rows[i].row > rows[best].row)) best = i;
  }
  return best;
}

// err: beats the other device is ahead of us ((inK - 1) / 24 + inOff - ours). Returns the tempo to run at.
inline double clock_phase(double bpm, double err) {
  const double lim = std::fabs(err) > 0.05 ? 0.08 : 0.03;
  if (std::fabs(err) < 2) { double c = err / 2; if (c < -lim) c = -lim; if (c > lim) c = lim; return bpm * (1 + c); }
  return bpm;
}

class ClockSource {
 public:
  void reset() { has_ = false; src_ = 0; seen_ = 0; }
  // true when a message from `src` at `ms` is the one followed
  bool from(uint64_t src, double ms) {
    if (!has_ || src_ == src || ms - seen_ > 2000) { has_ = true; src_ = src; seen_ = ms; return true; }
    return false;
  }
 private:
  bool has_ = false; uint64_t src_ = 0; double seen_ = 0;
};

struct ClockRec { int64_t ns; int64_t hostFrame; uint64_t src; uint8_t st, d1, d2, pad; };   // the shell's reader thread -> the audio thread
struct ClockReq { int32_t kind; int32_t pad; double P; };                                    // the audio thread -> control: kind 1 Start, 2 Continue, 3 Stop (cancel a play still on its way); P: beats (SPP / 4)

}  // namespace thunder
#endif
