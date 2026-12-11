// H6: `window.thunderDesktop.*` for the native shells: the 31 IPC channels the Electron app has today (docs/port/BRIDGE-TODAY.md section 4; electron/main.js + preload.js), answered by one platform-neutral
// dispatcher. The platform (WebView2 / WKWebView shell) supplies the few things that need a window: the system dialogs, "show in folder", reload, the sleep guard, closing the window.
// Transport: page -> shell: text "D:" + {"ch":"thunder:...","id":N,"a":[args]}; shell -> page: {"t":"dreply","id":N,"v":value} (or "err":text) for a `handle` channel, {"t":"dpush","ch":...,"v":...} for main -> page.
// The page's bootstrap (js/desktop_bridge.js) builds window.thunderDesktop from the same table. REAL: files, dialogs, show-in-folder, reload, playing, natural-scroll, the close and open-path hand-offs.
// "NOT YET" (a clear reply, never silence): the Electron io helper (replaced by thunderCore + H7). docs/port/H6-NOTES.md lists each.
#ifndef TPD_DESKTOP_API_H
#define TPD_DESKTOP_API_H

#include <cstdint>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "link_session.h"
#include "drive_auth.h"
#include "update_check.h"

namespace tpd {

struct Channel {
  enum Kind { Handle, Send, SendSync, Push };   // Handle: ipcRenderer.invoke (a reply); Send: ipcRenderer.send; SendSync: answered by the bootstrap's constants; Push: main -> page
  const char* name; Kind kind;
};
// The 31 channels, in the order of BRIDGE-TODAY 4: 19 handle, 5 send, 1 sendSync, 6 push. kExtraChannels: what preload.js has beyond that count (the `power` push).
extern const Channel kChannels[];
constexpr int kChannelCount = 31;
// R-1: what one file call may carry (decided here, noted in H6-NOTES): a project file read or saved, and a render written (decoded bytes).
constexpr size_t kMaxProjBytes = (size_t)256 << 20;
constexpr size_t kMaxOutBytes = (size_t)512 << 20;
// P1-1: a render crosses the web view in pieces (thunder:out-write with {op:'begin'|'chunk'|'end'|'abort'}), never as one string. Limits (decided here):
constexpr size_t kOutChunkBytes = (size_t)4 << 20;       // the most one chunk may carry, decoded (the page's shim sends 1 MiB)
constexpr int kMaxOutTransfers = 2;                       // transfers open at once
constexpr int64_t kOutIdleMs = 30000;                     // a transfer that hears nothing for this long is dropped (its temp file deleted)
extern const Channel kExtraChannels[];
constexpr int kExtraChannelCount = 3;   // power (push), and n1/desktop-drive-oauth: drive-signin (handle), drive-token (push)

struct OutFile;   // one half-written render (desktop_api.cpp)

class IPlatform {
 public:
  virtual ~IPlatform() = default;
  // The system Open dialog for a project (.thunder / .json), starting in startDir ("" = the platform's choice). UTF-8 path, "" when cancelled.
  virtual std::string pickOpenFile(const std::string& startDir) = 0;
  // The Save dialog: default folder + file name, a filter label and an extension (no dot). UTF-8 path, "" when cancelled.
  virtual std::string pickSaveFile(const std::string& dir, const std::string& name, const std::string& filterName, const std::string& ext) = 0;
  virtual void showInFolder(const std::string& path) = 0;
  virtual void reloadPage() = 0;
  virtual void setPlaying(bool on) = 0;        // the sleep / App Nap guard while a song plays
  virtual bool naturalScroll() = 0;
  virtual void closeWindow(bool quit) = 0;     // the page said yes (or did not answer): close for good
  virtual std::string knownDir(const std::string& which) = 0;   // "documents" | "music"
  // H8 (the updater; defaults = no network / no browser, so a shell or test that has none simply cannot check). httpGet and notify are called from the updater's own thread: they must be thread-safe.
  virtual bool canHttp() { return false; }                                   // false: upd-check answers false at once (headless / selftest / a test)
  virtual bool httpGet(const std::string& url, std::string* body) { (void)url; (void)body; return false; }   // HTTPS GET, follows redirects, a few seconds' timeout; true on HTTP 200
  virtual void openUrl(const std::string& url) { (void)url; }               // the system browser (only github.com/matthettich/thunder-plus/ URLs are ever passed)
  virtual void notify(const std::string& title, const std::string& message) { (void)title; (void)message; }   // a message box the person closes (the result of "Check for updates")
  // n1/desktop-drive-oauth (Drive sign-in, drive_auth.h; defaults = cannot): open Google's consent page in the SYSTEM browser (UI thread; the shell opens only https://accounts.google.com/o/oauth2/ URLs, driveauth::kAuthPrefix),
  // and POST a urlencoded form over HTTPS (worker thread; the shell sends only to https://oauth2.googleapis.com/token). httpPostForm returns true when an HTTP answer arrived, whatever its status (Google's errors are JSON with a 400), body = the answer.
  virtual bool openAuthUrl(const std::string& url) { (void)url; return false; }
  virtual bool httpPostForm(const std::string& url, const std::string& form, std::string* body) { (void)url; (void)form; (void)body; return false; }
};

class DesktopApi {
 public:
  using Emit = std::function<void(const std::string& json)>;
  struct Config {
    std::string version = "0.0.0"; int closeTimeoutMs = 3000; std::function<int64_t()> nowMs;
    bool asyncIo = false;                      // T-1: file reads / writes and base64 decoding run on a worker thread and the reply is emitted from there (Emit must then be thread-safe); false: inline (tests)
    std::function<void()> onSaved;             // a project file was written (any thread): the recovery copy is older than the save
    std::vector<std::string> allowDirs;        // S-1: folders whose files the page may read / write without a dialog (the app's own songs folder, if there is one; none today)
    bool sweep = false;                        // N4: the UI sweeps' shells (--sweep-dir / --cdp-port) only: initJson() says so and the bridge sets thunderDesktop.sweep = true, which the page needs before it installs its ?seqtest harness
    bool autoUpdateCheck = false;              // H8: look for a newer release 8 s after start and every 4 h (a release build only; the shells leave it off for dev builds, --selftest and --null-audio)
    LinkBackendFactory linkBackend;            // n1/desktop-link: makes the Ableton Link backend (defaultLinkBackend when this build has the SDK); empty / null result = no Link: link-avail says so and the link-* calls answer false / 0
    std::string driveClientId, driveClientSecret;   // n1/desktop-drive-oauth: the Google "Desktop app" OAuth client of the Drive sign-in (build-time: THUNDER_DRIVE_CLIENT_ID / _SECRET). "" id = not set up: initJson says drive.auth false and drive-signin answers {error:"not_configured"}
    std::string allowFile;                     // S-1: where the list of picked paths is kept between runs (so "Open recent" works); "" = this run only
  };
  DesktopApi(IPlatform* plat, Emit emit, Config cfg);
  ~DesktopApi();

  // A page message after the "D:" prefix. UI thread (the dialogs). Returns false when the channel is unknown (an err reply was sent).
  bool handle(const std::string& json);

  // The window's close request (WM_CLOSE / windowShouldClose). true: close now. false: the page was asked (close-ask) and the window stays until it answers or 3 s pass (tick()).
  bool requestClose(bool quitting);
  void tick();                                  // the shell calls it every ~100 ms: the 3 s close timer
  void onLoadStart();                           // the page is (re)loading: it is not ready, a pending close answer is void
  void openPath(const std::string& path);       // a .thunder file opened from the desktop / a second launch: held until the page is ready
  // A project file dropped on the window (overnight 1 Dec): the OS gives the shell its path (Mac: the drag's file URLs; Windows: the page hands the dropped File back with postMessageWithAdditionalObjects).
  // Each path that is an existing .thunder / .json (tpd::openablePath) is allowed (S-1: the person chose it by dropping it) and sent to the page as the push `thunder:dropped` ["<path>", ...], where
  // thunderDesktop.files.pathOf(file) finds it by name, so Save writes back to the dropped file as it does in the Electron app. Returns how many were sent.
  int droppedPaths(const std::vector<std::string>& paths);
  void push(const char* channel, const std::string& valueJson);
  bool pageReady() const { return pageReady_; }
  // S-1: file-read / file-save / out-write touch only a path the person picked in a dialog (file-open, file-saveas, out-pick), a path handed over by openPath, a path kept from an earlier run, or a file in allowDirs.
  bool pathAllowed(const std::string& p) const;
  void allowPath(const std::string& p);
  void stopIo();                                // finish what is queued and join the IO worker (idempotent; the destructor does it too)
  void waitIdle();                              // tests: until the IO worker has finished everything queued
  LinkSession* linkSession() { return link_.get(); }   // n1/link-engine: the live host's audio callback reads Link through it (ShellCore wires it; null: no Link in this shell)
  // The constants the bootstrap defines before the page runs (the sendSync answers): {"link":{...},"version":...}
  std::string initJson() const;

  // File rules (electron/main.js readProj / writeProj / out-*), public for the tests.
  static bool isProj(const std::string& p);
  static std::string readProj(const std::string& p);                          // {"path","name","text"} | {"error"}
  static std::string writeProj(const std::string& p, const std::string& text);   // {"ok":true,"path"} | {"error"}; written to p + ".saving" then renamed
  static std::string writeOut(const std::string& p, const std::string& bytes);   // only .wav .zip .mid .json .txt .thunder (outFilter in desktop_api.cpp); the one-message form of the chunked writer: temp file beside the target, renamed on success
  size_t openTransfers() const;                 // render transfers begun and not yet ended / aborted (tests)

 private:
  void reply(const std::string& id, const std::string& valueJson);
  void runIo(std::function<void()> fn);
  void ioLoop();
  void saveAllowed();
  bool handleImpl(const std::string& json);
  std::string xferBegin(const std::string& path, uint64_t bytes);
  std::string xferChunk(int64_t tid, uint64_t off, const std::string& b64);
  std::string xferEnd(int64_t tid);
  void xferAbort(int64_t tid);
  void abortAllXfers();
  void expireXfers();
  IPlatform* plat_; Emit emit_; Config cfg_;
  std::unique_ptr<LinkSession> link_;   // null: no Link in this shell (declared before upd_ so it is destroyed after it; the destructor resets it first)
  std::unique_ptr<UpdateChecker> upd_; int64_t nextAuto_ = 0;
  std::unique_ptr<DriveAuth> drive_;            // n1/desktop-drive-oauth; its worker pushes the token, so it is destroyed first (~DesktopApi)
  bool pageReady_ = false, closeOk_ = false, quitting_ = false;
  int64_t closeDeadline_ = 0;
  std::string pendingPath_, lastOut_;
  std::vector<std::pair<std::string, std::string>> allowed_;   // (normalised key, path as given), oldest first, at most 64
  mutable std::mutex allowM_;
  mutable std::mutex xferM_; std::map<int64_t, std::shared_ptr<OutFile>> xfers_; int64_t nextTid_ = 1;   // render transfers (P1-1); every access under xferM_
  std::mutex ioM_; std::condition_variable ioCv_, ioIdle_; std::deque<std::function<void()>> ioQ_; bool ioBusy_ = false, ioStop_ = false; std::thread io_;
};

}  // namespace tpd
#endif
