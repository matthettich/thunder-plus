// n1/desktop-link (PARITY-AUDIT "Recommended order" 7): Ableton Link in the desktop shells. The C++ twin of electron/link-session.js: it owns enable / start-stop sync / tempo / start / stop and tells the
// page what Link is doing, in the same messages the page already speaks (index.html "ABLETON LINK"):
//   thunder:link-state  {available, enabled, sync, peers, tempo, playing, playAt}   on any change of peers, tempo, playing (and when) or start/stop sync
//   thunder:link-time   {beat, phase, tempo, at, hostNow}                           every 20 ms while enabled: beat and phase (quantum 4) at Link time `at` (us, Link's own clock); hostNow = ms since the epoch
// The PAGE does the rest, as it does under Electron: it maps `at` to its audio clock, follows the tempo, books its start on the session's bar and nudges the tempo against drift. While Link is on the page
// uses its own engine ("Ableton Link needs the old engine", `blocked` in index.html), so the live host and the core are not involved: nothing here touches the audio path. Link in the NATIVE engine is not built.
// The SDK is behind ILinkBackend (link_backend.cpp, THUNDER_WITH_LINK): Link's headers stay out of every other file, and the tests drive the session with a fake. Nothing is sent and no socket is open while Link is off.
#ifndef TPD_LINK_SESSION_H
#define TPD_LINK_SESSION_H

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
};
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

 private:
  void tickLocked();
  void pollLoop();
  std::unique_ptr<ILinkBackend> be_;
  Push push_; int pollMs_; std::function<double()> hostNowMs_;
  mutable std::mutex m_;
  bool on_ = false, haveLast_ = false; LinkSnap last_;
  std::mutex pm_; std::condition_variable pcv_; bool stop_ = false; std::thread poll_;
};

}  // namespace tpd
#endif
