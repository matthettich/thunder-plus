// H6: the `thunderCore` side of the desktop shells (CORE-BRIDGE v1): a page message in, calls on the live host and events / replies out. The desktop twin of the Android LiveBridge.kt (same message rules through
// bridge_translator.h; same replies and events). One worker thread runs the messages in the order the page sent them; one timer drains the core's events every 20 ms. Nothing here is on the audio thread.
// Transport (the shells): page -> shell: a text message. "B:<base64>" is the bytes of the `put` chunk whose header came just before; anything else is a JSON message. Shell -> page: Emit gets one or more JSON
// objects joined by "\n" (the page's bootstrap splits them).
#ifndef TPD_BRIDGE_SESSION_H
#define TPD_BRIDGE_SESSION_H

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "thunder/live.h"

#include "audio_devices.h"
#include "bridge_translator.h"
#include "input_capture.h"
#include "live_host.h"
#include "put_store.h"
#include "recovery_store.h"
#include "render_job.h"   // n1/native-render
#include "thread_guard.h"

namespace tpd {

// R-1: the limits of what a page message may be (CORE-BRIDGE: `B:` 24 M chars, song.load = maxSongBytes). A message over its limit is refused at once (an err, and an error reply for an ask) and never queued.
constexpr size_t kMaxPutChars = 24000000;            // one `B:` chunk (the page sends ~1 MB ones)
constexpr size_t kMaxSongBytes = (size_t)16 << 20;   // song.load: the hello's maxSongBytes
constexpr size_t kMaxOtherBytes = (size_t)64 << 20;  // any other JSON message (recovery.put carries up to 24 M chars)
constexpr size_t kMaxQueueMsgs = 8192;               // the worker's queue: messages ...
constexpr size_t kMaxQueueBytes = (size_t)256 << 20; // ... and bytes; a full queue refuses (an err, an error reply for an ask)

// H7: the audio / MIDI parts the shell gives the session (all optional: a session without them, as the H6 tests make, answers dev.list with the null device, has no input and caps.midi false).
struct SessionIo {
  std::shared_ptr<AudioEnumerator> devices;     // dev.list, hot-plug; null: the null device only
  const AudioSettingsStore* settings = nullptr; // the saved choice (audio.json); null: not kept
  InputCapture* input = nullptr;                // the audio input and its takes; null: caps.inputs false, rec.* refused
  MidiControl* midi = nullptr;                  // null: caps.midi false (the host must have been given the same manager with setMidi)
  std::function<bool(int ms)> waitDrained;      // P2-6: called on the worker between the pieces of a take fetch; waits up to ms for the shell's outbound queue to drain, false: it did not (the page is not listening). Null: no back-pressure
  int devWatchMs = 1000;                        // how often the hot-plug watcher looks (tests make it short; 0: no watcher)
  int stallMs = 1000;                           // an open output whose callback has not run for this long is rebuilt (the watcher looks; 0: never)
};

class BridgeSession {
 public:
  // NAT-018: the event pump or the device watcher threw and ended (logged; the page was told with an `err` event where it could be). Any thread.
  bool threadFailed() const { return fault_.failed(); }
  const char* threadFaultText() const { return fault_.what(); }
  using Emit = std::function<void(const std::string& lines)>;
  // `recovery`: the recovery copy (null or not enabled: caps.recoveryPut is false and recovery.* answer "no recovery copy").
  BridgeSession(LiveHost& host, Emit emit, RecoveryStore* recovery = nullptr, SessionIo io = SessionIo());
  ~BridgeSession();
  // A page message. Returns at once; the work runs on the worker in order. false: refused (over its limit, or the queue is full): the page has been told.
  bool post(const std::string& msg);
  // ANY thread: the computer woke from sleep. The output is rebuilt on the current device (now, and once more ~3 s later, when the interface has come back).
  void noteWake();
  // Waits until every message posted so far has been handled (tests, the shell's selftest).
  void drain();
  // joins the threads; the host is NOT shut down (the shell owns it). timeoutMs >= 0: wait at most that long for the worker (it may be inside a long song load); false then, and the worker is still running: the caller must
  // leave the process without destroying this object or the host (L-2). -1: wait for ever.
  bool shutdown(int timeoutMs = -1);
  bool liveSession() const { return session_.load(); }

 private:
  void worker();
  void pump();
  void run(const std::string& raw);
  void execute(const Call& c, const std::string& type);
  void hello(const Call& c);
  void engineReset();
  void renderStart(const Call& c);   // n1/native-render
  // H7
  bool rebuild(const AudioConfig& cfg, std::string* err);   // devMu_ held: stop, new output config, start; the engine events; the input is kept
  void devOpen(const Call& c);
  void devList(int id);
  void recOp(const Call& c);
  void takeFetch(const Call& c);
  void devWatch();
  void devEvents(bool initial);
  void devFallback();
  void devRebuild(const std::string& why);
  std::string audioBody();
  void closeInputKeepTake(const char* why);
  void emit(const std::string& json) { emit_(json); }
  void err(const std::string& where, const std::string& msg, bool fatal = false);
  void reply(int id, const std::string& fields);
  void check(const std::string& where, int rc);
  void startPump();
  void announce();
  // N4: the buffer player. `key` / `ch` of each open clip, and the player.data header waiting for its binary message (worker thread only).
  struct PlayerClip { int64_t key = -1; int ch = 0; };
  struct PlayerHdr { bool armed = false, font = false; Call::Player p; };   // font (N5): the header was a font.data
  void playerForget() { for (auto& c : clips_) c = PlayerClip(); }
  void playerClipEvent(const Call::Player& p, int rc, bool data);
  void playerRefused(const Call::Player& p, int rc);
  void playerDrop();                             // another header came: the waiting player.data is answered rc -1
  void playerBytes(const std::string& raw);      // the "B:" message of the waiting player.data
  void fontEvent(const Call::Player& p, int rc, bool data);   // N5
  void fontBytes(const std::string& raw);        // N5: the "B:" message of the waiting font.data
  PlayerClip clips_[THUNDER_LIVE_PLAYER_CLIPS];
  PlayerHdr phdr_;
  void applyClockFollow();   // n1/clock-follow (bridge_session.cpp)
  void applyLinkFollow();    // n1/link-engine (bridge_session.cpp)
  int fitFlags() const { return (lxpActive_ ? 1 : 0) | (clockFollow_ ? 2 : 0) | (followOn_ ? 4 : 0); }

  LiveHost& host_;
  SessionIo io_;
  Emit emit_;
  RecoveryStore* rec_;
  PutStore puts_;
  tpa::RenderJobs renders_;   // n1/native-render: the export job (one at a time; its own thread; events through the pump)
  std::atomic<bool> session_{false}, flag_{false}, lxpActive_{false}, clockFollow_{false}, followOn_{false}, linkOn_{false};   // clockFollow_: the page's midi.clkIn (midi.cfg clockIn, SongFit only); followOn_: `clock.follow {on}`, the core follows the clock
  std::atomic<int64_t> lastRev_{0};

  std::mutex qm_; std::condition_variable qcv_, idleCv_, doneCv_;
  std::deque<std::string> q_; size_t qBytes_ = 0; bool busy_ = false, stop_ = false, workerDone_ = false, abandoned_ = false;
  std::thread worker_;
  std::mutex pm_; std::condition_variable pcv_; bool pumpRun_ = false, pumpStop_ = false, closing_ = false;
  std::thread pump_;
  // H7
  std::string wantedOut_, wantedIn_;            // what the page chose (kept when a device is gone and the default plays: it is reported, not forgotten)
  AudioInConfig inCfg_;
  // NAT-035: the watcher thread reads wantedOut_ and inCfg_.inId while the worker writes them. The worker writes them
  // only under selM_; the watcher copies them under selM_ once per round. (The worker's own reads need no lock: it is
  // the only writer.) Never taken on an audio thread.
  std::mutex selM_;
  void setWantedOut(const std::string& v) { std::lock_guard<std::mutex> g(selM_); wantedOut_ = v; }
  void setInCfg(const AudioInConfig& v) { std::lock_guard<std::mutex> g(selM_); inCfg_ = v; }
  std::string lastDevList_;
  std::atomic<int64_t> wakeSecondNs_{0};         // steady ns at which the second wake rebuild is due (0: none)
  std::atomic<uint32_t> lifeGen_{0};             // bumped around every open / rebuild of the output (the watcher's stall rule skips a round that saw one)
  std::atomic<uint64_t> stallCb_{0}; std::atomic<uint32_t> stallGen_{0};   // what the watcher saw when it asked for a stall rebuild
  tpa::ThreadFault fault_;                       // NAT-018: the pump or the device watcher threw (both threads end; the live audio stream and the worker go on)
  std::thread watch_; std::mutex wm_; std::condition_variable wcv_; bool watchStop_ = false;
};

}  // namespace tpd
#endif
