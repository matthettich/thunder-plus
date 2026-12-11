// ABLETON LINK FOLLOW (n1/link-engine; THUNDER_LIVE_CAP_LINK_FOLLOW; live.h section 13; docs/port/LINK-FOLLOW-NOTES.md). The pure parts, with no host in them (tested alone by native/tests/test_link_follow.cpp):
//   LinkTimeline     one sample of the session as the shell's audio callback captured it: Link's beat at the moment a HOST frame is heard, the tempo, start/stop state. Between two samples the beat is a straight line.
//   link_next_bar    the page's lkNextBar in beats: ceil(beat / q - 1e-9) * q.
//   link_wrap        the page's `err -= LQ * Math.round(err / LQ)` (JavaScript's Math.round: halves go up).
//   LinkDrift        the page's lkDrift controller (index.html "ABLETON LINK", beta ~18962): a gross error (over 1/8 beat) catches up at up to +-4 %; otherwise PI: i learns the steady rate difference
//                    (only from errors up to 4 ms), the P part (0.7 / s) closes the rest; both together never past +-0.5 %; under 0.5 ms only i acts.
// All of it is plain arithmetic: no allocation, no lock, no log; safe on the audio thread.
#ifndef THUNDER_LIVE_LINK_FOLLOW_H
#define THUNDER_LIVE_LINK_FOLLOW_H

#include <cmath>
#include <cstdint>

namespace thunder {

constexpr double kLinkStartLeadS = 0.1;     // the page's lkPlan: a start is booked at least 100 ms ahead ("the sequencer books its first row 80 ms ahead; 100 ms leaves room")
constexpr double kLinkLateS = 0.06;         // the page's lkState: a peer's bar less than 60 ms ahead is too close to book: the next one
constexpr double kLinkDriftPeriodS = 1.0;   // the page's setInterval(lkDrift, 1000)
constexpr double kLinkCatchBeats = 3;      // after a tempo change the steps booked at the old tempo are caught up within 3 beats (not the page's: live_host.cpp CATCH-UP)
constexpr double kLinkCatchMinS = 0.3;     // ... never at a rate meant to close it in less than 0.3 s
constexpr double kLinkStaleS = 0.25;        // no sample for this long: Link is not followed (the shell stopped sending: Link off, the callback without a session)

struct LinkTimeline {
  int64_t frame = 0;     // HOST frame
  double beat = 0;       // Link's beat (quantum q) at the moment `frame` is HEARD
  double tempo = 120;    // BPM
  double q = 4;          // quantum (beats a bar)
  double playBeat = 0;   // Link's beat when isPlaying last changed (the page's playAt), same quantum
  int peers = 0;
  bool playing = false, sync = false;
};

inline double link_js_round(double x) { return std::floor(x + 0.5); }   // JavaScript's Math.round
inline double link_next_bar(double beat, double q) { return std::ceil(beat / q - 1e-9) * q; }
inline double link_wrap(double err, double q) { return err - q * link_js_round(err / q); }
inline double link_clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }

class LinkDrift {
 public:
  double r = 0;   // the nudge now (the page's lk.r): the Seq runs at Link's tempo * (1 + r)
  double i = 0;   // its learnt rate part (lk.i): kept across plays (the two clocks have not changed)
  // ms: Link's beat minus ours at our newest booked beat, wrapped into the bar, in ms (+: Link is ahead: speed up). spb: ms per beat at Link's tempo. Returns the new r.
  double step(double ms, double spb) {
    if (std::fabs(ms) > spb / 8) r = link_clamp(ms / 1000, -0.04, 0.04);
    else {
      if (std::fabs(ms) <= 4) i = link_clamp(i + 0.3 * ms / 1000, -0.005, 0.005);
      r = link_clamp(i + (std::fabs(ms) < 0.5 ? 0 : 0.7 * ms / 1000), -0.005, 0.005);
    }
    return r;
  }
};

// Link's beat at engine time t (seconds), from a sample whose host frame sits at engine time tFrame.
inline double link_beat_at(const LinkTimeline& tl, double tFrame, double t) { return tl.beat + (t - tFrame) * tl.tempo / 60.0; }
// The engine time of Link beat b.
inline double link_time_of(const LinkTimeline& tl, double tFrame, double b) { return tFrame + (b - tl.beat) * 60.0 / tl.tempo; }

struct LinkReq { int32_t kind; int32_t pad; double beat; };   // the audio thread -> control: kind 1 = a peer started: play with the song's first beat on Link beat `beat`

}  // namespace thunder
#endif
