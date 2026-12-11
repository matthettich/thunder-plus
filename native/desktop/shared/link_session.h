// n1/desktop-link (PARITY-AUDIT "Recommended order" 7): Ableton Link in the desktop shells. The C++ twin of electron/link-session.js: it owns enable / start-stop sync / tempo / start / stop and tells the
// page what Link is doing, in the same messages the page already speaks (index.html "ABLETON LINK"):
//   thunder:link-state  {available, enabled, sync, peers, tempo, playing, playAt}   on any change of peers, tempo, playing (and when) or start/stop sync
//   thunder:link-time   {beat, phase, tempo, at, hostNow}                           every 20 ms while enabled: beat and phase (quantum 4) at Link time `at` (us, Link's own clock); hostNow = ms since the epoch
// The PAGE does the rest, as it does under Electron: it maps `at` to its audio clock, follows the tempo, books its start on the session's bar and nudges the tempo against drift, while it plays the song on its
// own engine. n1/link-engine adds the AUDIO SIDE for the NATIVE engine (live.h section 13, docs/port/LINK-FOLLOW-NOTES.md): the live host's audio callback asks audioSample() for Link's beat at the moment its
// first frame is heard (Link's captureAudioSessionState: real-time safe) and hands it to the core; the core's requests (our start on the bar, our stop) come back through audioRequest() and are committed with
// Link's commitAudioSessionState. Those two calls take no lock and allocate nothing: atomics, a fixed-size clock filter and the backend's audio calls only.
// The SDK is behind ILinkBackend (link_backend.cpp, THUNDER_WITH_LINK): Link's headers stay out of every other file, and the tests drive the session with a fake. Nothing is sent and no socket is open while Link is off.
#ifndef TPD_LINK_SESSION_H
#define TPD_LINK_SESSION_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace tpd {

constexpr double kLinkQuantum = 4;   // a bar of 4 beats: start on the next bar line, phase over the bar

struct LinkSnap {
  bool enabled = false, sync = false, playing = false;
  int peers = 0;
  double tempo = 0, beat = 0, phase = 0;   // beat and phase at `nowUs`, quantum kLinkQuantum
  double playAtUs = 0;                      // when isPlaying last changed (Link time, us)
  double nowUs = 0;                         // Link's clock when this was taken
};

// What the session needs from Ableton Link (every call on any thread: Link's app-thread session state is only touched under the session's lock).
class ILinkBackend {
 public:
  virtual ~ILinkBackend() = default;
  virtual void enable(bool on) = 0;
  virtual void startStopSync(bool on) = 0;
  virtual double nowUs() = 0;                           // Link's clock, us
  virtual LinkSnap snapshot(double quantum) = 0;
  virtual bool setTempo(double bpm) = 0;                // from now; any peer may change it. false: refused (outside 20..999)
  virtual void start(double atUs, double quantum, bool play) = 0;   // alone, Link's beat 0 moves to atUs; `play`: isPlaying goes true at atUs (peers with start/stop sync start on that bar)
  virtual void stop() = 0;                              // isPlaying false now
  // n1/link-engine: the AUDIO side (one audio thread; Link's captureAudioSessionState / commitAudioSessionState are real-time safe). They never make the Link object (that is the app thread's first use) and
  // never lock. A backend without them (the defaults) has no audio side: the native engine then does not follow Link.
  virtual double audioNowUs() { return 0; }                                                          // Link's clock, us; 0: no Link made yet
  virtual bool audioCapture(double atUs, double quantum, double* tempo, double* beat, bool* playing, double* playBeat) { (void)atUs; (void)quantum; (void)tempo; (void)beat; (void)playing; (void)playBeat; return false; }
  virtual void audioStart(double atUs, double quantum, bool alone, bool play) { (void)atUs; (void)quantum; (void)alone; (void)play; }   // alone: Link's beat 0 moves to atUs; play: isPlaying true at atUs
  virtual void audioStop(double atUs) { (void)atUs; }                                               // isPlaying false at atUs
};

// n1/link-engine: host frames -> Link's clock, for the audio callback. The callback's frame and Link's clock read in it are one pair a callback; their jitter (the callback wakes late by a varying amount) is
// taken out by a least-squares line over the last kPoints pairs (what Link's own HostTimeFilter does). Fixed arrays, plain arithmetic: real-time safe. One thread.
class LinkClockFilter {
 public:
  static constexpr int kPoints = 128;
  void reset() { n_ = 0; i_ = 0; }
  void add(int64_t frame, double us) {
    if (n_ > 0 && frame <= lastF_) reset();   // the host's frame went back (a new stream): start again
    f_[i_] = frame; u_[i_] = us; i_ = (i_ + 1) % kPoints; if (n_ < kPoints) n_++; lastF_ = frame; lastU_ = us;
    // the line: us = a + b * (frame - lastF_), fitted relative to the newest point (small numbers: no precision lost)
    if (n_ < 2) { a_ = us; b_ = 0; return; }
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int k = 0; k < n_; k++) { const double x = (double)(f_[k] - lastF_), y = u_[k] - lastU_; sx += x; sy += y; sxx += x * x; sxy += x * y; }
    const double d = n_ * sxx - sx * sx;
    if (!(d > 0)) { a_ = us; b_ = 0; return; }
    b_ = (n_ * sxy - sx * sy) / d; a_ = lastU_ + (sy - b_ * sx) / n_;
  }
  bool ready() const { return n_ >= 2; }
  double usAt(int64_t frame) const { return a_ + b_ * (double)(frame - lastF_); }
  double slope() const { return b_; }   // us per frame
 private:
  int64_t f_[kPoints] = {0}; double u_[kPoints] = {0};
  int n_ = 0, i_ = 0; int64_t lastF_ = 0; double lastU_ = 0, a_ = 0, b_ = 0;
};

// The core's sample, as live.h's thunder_live_link_tl holds it (this header does not include live.h)
struct LinkAudioSample { int64_t frame = 0; double beat = 0, tempo = 120, playBeat = 0; int peers = 0; bool playing = false, sync = false; };
using LinkBackendFactory = std::function<std::unique_ptr<ILinkBackend>()>;

// true: this build has the Ableton Link SDK (THUNDER_WITH_LINK); defaultLinkBackend() then makes the real one (null otherwise).
bool linkBuiltIn();
std::unique_ptr<ILinkBackend> defaultLinkBackend();

class LinkSession {
 public:
  using Push = std::function<void(const char* channel, const std::string& json)>;   // called with the session's lock held, from the UI thread or the poll thread: it must not call back in
  // pollMs: the timing message's period (20). pollMs 0: no poll thread, the caller drives tick() (tests).
  LinkSession(std::unique_ptr<ILinkBackend> be, Push push, int pollMs = 20, std::function<double()> hostNowMs = nullptr);
  ~LinkSession();
  LinkSession(const LinkSession&) = delete;
  LinkSession& operator=(const LinkSession&) = delete;

  // The page's calls (electron/link-session.js). enable(on, bpm): our tempo goes in first, so a session of one starts at the song's tempo; joining one that already runs, Link keeps the session's.
  bool enable(bool on, double bpm);
  bool sync(bool on);
  bool setTempo(double bpm);
  double start(double atUs, bool sync);   // returns the Link time used (atUs, or 100 ms from now when atUs is not a positive number)
  bool stop();
  double now();                            // Link's clock, us (the page's clock ping)
  void off();                              // the page went away (reload): leave the session
  bool enabled() const;
  void tick();                             // one poll: the timing message, and the state message if anything changed
  // n1/link-engine: AUDIO (one audio thread: the live host's callback). audioSample: Link's session at the moment host frame `frame` is heard (`latencyUs` after the callback's own time), false while Link is off or
  // has no audio side. audioRequest: the core's request (kind 1 start: Link's bar to `frame` when alone, isPlaying true there when `play`; kind 2 stop) at the time `frame` is heard. No lock, no allocation.
  bool audioSample(int64_t frame, double latencyUs, LinkAudioSample* out);
  void audioRequest(int kind, int64_t frame, bool play, double latencyUs);
  void audioReset() { filt_.reset(); }      // AUDIO, or with the callback stopped: a new stream

 private:
  void tickLocked();
  void pollLoop();
  std::unique_ptr<ILinkBackend> be_;
  Push push_; int pollMs_; std::function<double()> hostNowMs_;
  mutable std::mutex m_;
  bool on_ = false, haveLast_ = false; LinkSnap last_;
  std::mutex pm_; std::condition_variable pcv_; bool stop_ = false; std::thread poll_;
  std::atomic<bool> onA_{false}, syncA_{false}; std::atomic<int> peersA_{0};   // n1/link-engine: what the audio side may read (written under m_ by enable / sync / the poll)
  // n1/link-tempo-reapply: under m_ (control side only)
  static constexpr double kReapplyWindowUs = 1e6;   // the first second after enable
  bool reapply_ = false; double wantTempo_ = 0, enableUs_ = 0;
  LinkClockFilter filt_;                                                        // AUDIO only
};

}  // namespace tpd
#endif
