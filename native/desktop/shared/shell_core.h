// H6: what the two shells share beyond their windows: one object that owns the live host, the thunderCore session and the thunderDesktop API, routes the page's text messages, batches the shell -> page
// lines (events come from other threads; one script call per flush, on the UI thread), builds the bootstrap script, and judges the `--selftest` result. The shells (win/main_win.cpp, mac/main_mac.mm)
// only make a window and a web view, hand every page message to onPageMessage() and run what deliver() gives them.
#ifndef TPD_SHELL_CORE_H
#define TPD_SHELL_CORE_H

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "audio_devices.h"
#include "bridge_session.h"
#include "input_capture.h"
#include "desktop_api.h"
#include "live_host.h"
#include "recovery_store.h"

namespace tpd {

class MidiBackend;   // midi_backend.h (not in a build without MIDI)
class MidiManager;   // midi_manager.h

class ShellCore {
 public:
  struct Options {
    bool nullAudio = false;                                   // --null-audio: no device (CI runners, headless)
    std::string version = "0.0.0";
    AudioOutFactory audio;                                    // the shell's real output (miniaudio); used unless nullAudio
    std::function<void()> requestFlush;                       // ANY thread: arrange for flush() to run on the UI thread soon (PostMessage / dispatch_async)
    std::function<void(const std::string& text)> deliver;     // UI thread: run window.__thunderRecv(<text as a JS string>) in the page
    std::string driveClientId, driveClientSecret;             // n1/desktop-drive-oauth: the Drive sign-in's Google Desktop-app OAuth client (build-time); "" id = the page sees drive.auth false
    bool sweep = false;                                       // N4: a UI-sweep run (Mac --sweep-dir, Windows --cdp-port): the bridge exposes thunderDesktop.sweep = true so the page installs its ?seqtest harness. Never set on a normal launch
    bool selfTest = false;                                    // --selftest: only then is an "S:" message the selftest verdict (S-3); in a normal run it is dropped
    std::function<void(bool ok, const std::string& report)> onSelfTest;   // UI thread: the selftest verdict (called only when selfTest is set)
    // H7 (all null / empty = the H6 behaviour: no device list beyond the null device, no input, no MIDI). Ignored under nullAudio.
    std::shared_ptr<AudioEnumerator> devices;                 // the OS device list (miniaudio)
    AudioInFactory input;                                     // the capture device factory (miniaudio)
    std::function<std::shared_ptr<MidiBackend>()> midi;       // the MIDI backend (CoreMIDI)
    size_t maxBuffered = (size_t)8 << 20;                     // P2-6: the outbound queue's cap in bytes. Past it events are dropped and ONE err marker (with the count) goes out at the next flush. A line that arrives when the queue is empty is always kept (a whole render's reply can be larger)
    std::string a5LogPath;                                    // --a5-log <file>: the A5 clock-drift logger's snapshot every 10 s, one line each (the 30-minute gate of WORKPLAN H7)
    int devWatchMs = 1000;
    bool autoUpdateCheck = false;                             // H8: look for a newer release 8 s after start and every 4 h (the shell sets it for a release build only: not for --selftest / --null-audio / a dev version)
    LinkBackendFactory link;                                  // n1/desktop-link: empty = the shell's own (Ableton Link when this build has the SDK, except under --null-audio / --selftest / a sweep run); tests pass a fake
    std::string dataDir;                                      // the app's data folder (UTF-8): recovery copy and the list of picked file paths live under it; "" = neither is kept
    std::string webDir;                                       // n1/live-soundfont: the page's files (UTF-8; the bundle the app:// scheme serves): the live host reads sounds/FluidR3Mono_GM.sf3 there for SoundFont pads. "" = none (SongFit: `font`)
  };
  ShellCore(IPlatform* plat, Options opt);
  ~ShellCore();
  // R-1 / S-3: a page message over this size is refused here (the largest legitimate one is a render's out-write).
  static constexpr size_t kMaxPageMessage = (size_t)720 << 20;
  // The page's text message (UI thread): "D:" thunderDesktop, "S:" the selftest result, "B:" and everything else thunderCore.
  void onPageMessage(const std::string& utf8);
  void flush();                                               // UI thread
  void tick() { api_.tick(); }                                // UI thread, ~100 ms
  DesktopApi& api() { return api_; }
  void onSystemWake() { api_.push("thunder:power", "\"resume\""); if (session_) session_->noteWake(); }   // the computer woke: the page checks its own context; the live output is rebuilt
  // The injected script: the embedded bootstrap with the constants of DesktopApi::initJson() in place of __TPD_INIT__.
  std::string bootstrapScript(const char* js, size_t len) const;
  static const char* selfTestCall();                          // the script that runs the page's selftest and posts "S:<json>" back through `post`
  // join the threads, stop the engine (idempotent). timeoutMs >= 0: wait at most that long for the bridge worker; false = it is still running (a long load): then NOTHING is destroyed or stopped and the caller must leave the process.
  bool shutdown(int timeoutMs = -1);
  // ANY thread but the UI thread: wait up to `ms` until the outbound queue is under half its cap (flush() drains it). true: it is (or the core is shutting down); false: the UI thread is not draining.
  bool waitDrained(int ms);

 private:
  void toPage(const std::string& lines);
  Options opt_;
  std::unique_ptr<LiveHost> host_;
  std::unique_ptr<AudioSettingsStore> settings_;
  std::unique_ptr<InputCapture> input_;
  std::shared_ptr<MidiManager> midi_;   // shared_ptr: the deleter is captured where the type is complete (a build without MIDI never makes one)
  std::thread a5_; std::mutex a5m_; std::condition_variable a5cv_; bool a5stop_ = false;
  RecoveryStore recovery_;
  DesktopApi api_;
  std::unique_ptr<BridgeSession> session_;
  std::mutex m_; std::condition_variable drainCv_; std::string buf_; bool flushPending_ = false; bool stopping_ = false; size_t dropped_ = 0;
};

// The selftest gate: `ok`, no failures, and every one of the 31 channels (plus core.hello and core.dev.list) answered. false: `report` says what is missing.
bool judgeSelfTest(const std::string& json, std::string* report);

}  // namespace tpd
#endif
