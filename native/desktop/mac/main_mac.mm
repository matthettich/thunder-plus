// H6: the Mac shell. A minimal Cocoa app: one NSWindow with a WKWebView that loads app://thunder/index.html (served by a WKURLSchemeHandler from the bundled web/ folder), the page bridges in
// shell_core.h (window.thunderCore, window.thunderDesktop), audio through the core's live host and miniaudio (Core Audio). UNSIGNED (the owner has no Apple Developer membership; H8 signs).
// Options: --selftest (run the page's selftest, print the verdict, exit 0 / 1), --null-audio (no sound device), --web <dir> (a web folder to serve instead of the bundled one), --a5-log <file> (H7: the A5 clock-drift logger, a snapshot every 10 s).
// H8: one copy at a time (a second launch asks the running copy to open its file through LaunchServices and leaves), .thunder files (application:openURLs: / openFile:, the document type is in Info.plist, mac/Info-extra.plist), the
// check-only updater (NSURLSession). H9: --sweep-dir <dir> (with --null-audio; a test-only driver, see the SWEEP block below and docs/port/H9-NOTES.md). Signing: mac/sign.sh with mac/Thunder.entitlements (hardened runtime + audio input). NOT HERE: the real Mac menu. A minimal menu (Quit, Edit, Window) is here so the keys work.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <execinfo.h>
#include <signal.h>
#include <cstdlib>
#include <unistd.h>
#include <memory>
#include <string>
#include <vector>

#include "app_scheme.h"
#include "audio_out.h"
#include "midi_backend.h"
#include "bootstrap_js.h"
#include "wk_shims_js.h"
#include "launch_args.h"
#include "shell_core.h"
#include "text_util.h"
#include "window_state.h"

#ifndef THUNDER_DRIVE_CLIENT_ID
#define THUNDER_DRIVE_CLIENT_ID ""        // n1/desktop-drive-oauth: set by CMake (THUNDER_DRIVE_CLIENT_ID); "" = Drive sign-in off
#endif
#ifndef THUNDER_DRIVE_CLIENT_SECRET
#define THUNDER_DRIVE_CLIENT_SECRET ""
#endif
#ifndef THUNDER_APP_VERSION
#define THUNDER_APP_VERSION "0.0.0"
#endif

// R-2: UTF8String is nil for a string with a lone surrogate: an empty string then, never a crash
static std::string S(NSString* s) { const char* c = s ? [s UTF8String] : nullptr; return c ? std::string(c) : std::string(); }
static NSString* N(const std::string& s) { NSString* r = [NSString stringWithUTF8String:s.c_str()]; return r ? r : @""; }

static std::string g_openLog;   // --open-log <file> (a test hook): every path handed to the page is appended to this file
static void logOpen(const std::string& p) { if (g_openLog.empty()) return; FILE* f = std::fopen(g_openLog.c_str(), "ab"); if (f) { const std::string l = p + "\n"; std::fwrite(l.data(), 1, l.size(), f); std::fclose(f); } }

@class TPDApp;

// ---- app:// ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
@interface TPDScheme : NSObject <WKURLSchemeHandler>
@property(nonatomic, copy) NSString* root;
@end
@implementation TPDScheme
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)task {
  const std::string url = S(task.request.URL.absoluteString);
  tpd::AppResponse r = tpd::resolveAppUrl(url, S(self.root));
  NSMutableDictionary* h = [NSMutableDictionary dictionary];
  std::string body;
  if (r.status == 200 && tpd::readWholeFile(r.file, &body)) { for (auto& kv : r.headers) h[N(kv.first)] = N(kv.second); h[@"Content-Length"] = [NSString stringWithFormat:@"%lu", (unsigned long)body.size()]; }
  else { r.status = 404; body.clear(); h[@"Content-Type"] = @"text/plain"; h[@"Content-Length"] = @"0"; }
  NSHTTPURLResponse* resp = [[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:r.status HTTPVersion:@"HTTP/1.1" headerFields:h];
  [task didReceiveResponse:resp];
  if (!body.empty()) [task didReceiveData:[NSData dataWithBytes:body.data() length:body.size()]];
  [task didFinish];
}
- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task {}
@end

// ---- the platform: dialogs, window, sleep guard -------------------------------------------------------------------------------------------------------------------------------------------
class MacPlatform : public tpd::IPlatform {
 public:
  bool selftest = false;
  __weak NSWindow* window = nil; __weak WKWebView* web = nil; id activity = nil;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  std::string pickOpenFile(const std::string& startDir) override {
    if (selftest) return "";
    NSOpenPanel* p = [NSOpenPanel openPanel]; p.canChooseFiles = YES; p.canChooseDirectories = NO; p.allowsMultipleSelection = NO; p.allowedFileTypes = @[ @"thunder", @"json" ];
    if (!startDir.empty()) p.directoryURL = [NSURL fileURLWithPath:N(startDir)];
    return [p runModal] == NSModalResponseOK && p.URL ? S(p.URL.path) : std::string();
  }
  std::string pickSaveFile(const std::string& dir, const std::string& name, const std::string&, const std::string& ext) override {
    if (selftest) {   // P1-1: the selftest's render write goes to a real temp file (a name starting "tpd-selftest-"); every other Save dialog answers "cancelled"
      if (name.compare(0, 13, "tpd-selftest-") != 0) return "";
      return S([NSTemporaryDirectory() stringByAppendingPathComponent:N(name)]);
    }
    NSSavePanel* p = [NSSavePanel savePanel]; p.allowedFileTypes = @[ N(ext) ]; p.nameFieldStringValue = N(name); p.canCreateDirectories = YES;
    if (!dir.empty()) p.directoryURL = [NSURL fileURLWithPath:N(dir)];
    return [p runModal] == NSModalResponseOK && p.URL ? S(p.URL.path) : std::string();
  }
#pragma clang diagnostic pop
  void showInFolder(const std::string& path) override { [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:N(path)] ]]; }
  void reloadPage() override { [web reload]; }
  void setPlaying(bool on) override {   // App Nap guard (the page's `playing`): the song keeps its timers while it plays
    if (on && !activity) activity = [[NSProcessInfo processInfo] beginActivityWithOptions:(NSActivityUserInitiated | NSActivityLatencyCritical) reason:@"Thunder Plus is playing"];
    else if (!on && activity) { [[NSProcessInfo processInfo] endActivity:activity]; activity = nil; }
  }
  bool naturalScroll() override { id v = [[NSUserDefaults standardUserDefaults] objectForKey:@"com.apple.swipescrolldirection"]; return v ? [v boolValue] : true; }
  // ---- H8: the check-only updater (update_check.h). NSURLSession, HTTPS only, short timeout, at most 4 MiB; called from the updater's own thread.
  bool canHttp() override { return !selftest; }
  bool httpGet(const std::string& url, std::string* body) override {
    NSURL* u = [NSURL URLWithString:N(url)];
    if (!u || ![u.scheme isEqualToString:@"https"]) return false;
    NSMutableURLRequest* rq = [NSMutableURLRequest requestWithURL:u cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:8];
    [rq setValue:@"application/vnd.github+json" forHTTPHeaderField:@"Accept"]; [rq setValue:@"thunder-plus-desktop" forHTTPHeaderField:@"User-Agent"];
    __block bool ok = false; __block std::string got;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    NSURLSessionDataTask* t = [[NSURLSession sharedSession] dataTaskWithRequest:rq completionHandler:^(NSData* d, NSURLResponse* r, NSError* e) {
      if (!e && d && [r isKindOfClass:[NSHTTPURLResponse class]] && ((NSHTTPURLResponse*)r).statusCode == 200 && d.length <= (4u << 20)) { got.assign((const char*)d.bytes, d.length); ok = true; }
      dispatch_semaphore_signal(sem);
    }];
    [t resume];
    if (dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(10 * NSEC_PER_SEC))) != 0) { [t cancel]; return false; }
    if (ok) *body = std::move(got);
    return ok;
  }
  // n1/desktop-drive-oauth (drive_auth.h): Google's consent page in the system browser (called on the main thread by start()); the token exchange is one HTTPS POST to oauth2.googleapis.com (worker thread; 10 s cap).
  bool openAuthUrl(const std::string& url) override {
    if (selftest || url.rfind(tpd::driveauth::kAuthPrefix, 0) != 0) return false;
    NSURL* u = [NSURL URLWithString:N(url)]; return u && [[NSWorkspace sharedWorkspace] openURL:u];
  }
  bool httpPostForm(const std::string& url, const std::string& form, std::string* body) override {
    if (selftest || url != tpd::driveauth::kTokenEndpoint) return false;
    NSURL* u = [NSURL URLWithString:N(url)]; if (!u) return false;
    NSMutableURLRequest* rq = [NSMutableURLRequest requestWithURL:u cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:8];
    rq.HTTPMethod = @"POST"; rq.HTTPBody = [NSData dataWithBytes:form.data() length:form.size()];
    [rq setValue:@"application/x-www-form-urlencoded" forHTTPHeaderField:@"Content-Type"]; [rq setValue:@"thunder-plus-desktop" forHTTPHeaderField:@"User-Agent"];
    __block bool ok = false; __block std::string got;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    NSURLSessionDataTask* t = [[NSURLSession sharedSession] dataTaskWithRequest:rq completionHandler:^(NSData* d, NSURLResponse* r, NSError* e) {
      if (!e && d && [r isKindOfClass:[NSHTTPURLResponse class]] && d.length <= (1u << 20)) { got.assign((const char*)d.bytes, d.length); ok = true; }   // any HTTP status: Google's errors are JSON with a 400
      dispatch_semaphore_signal(sem);
    }];
    [t resume];
    if (dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(10 * NSEC_PER_SEC))) != 0) { [t cancel]; return false; }
    if (ok) *body = std::move(got);
    return ok;
  }
  void openUrl(const std::string& url) override {
    if (url.rfind(tpd::kReleasesPrefix, 0) != 0) return;
    NSURL* u = [NSURL URLWithString:N(url)]; if (u) dispatch_async(dispatch_get_main_queue(), ^{ [[NSWorkspace sharedWorkspace] openURL:u]; });
  }
  void notify(const std::string& title, const std::string& message) override {
    NSString* t = N(title); NSString* m = N(message);
    dispatch_async(dispatch_get_main_queue(), ^{ NSAlert* al = [[NSAlert alloc] init]; al.messageText = t; al.informativeText = m; [al runModal]; });
  }
  void closeWindow(bool quit) override { if (quit) [NSApp terminate:nil]; else [window close]; }
  std::string knownDir(const std::string& which) override {
    NSArray* a = NSSearchPathForDirectoriesInDomains(which == "music" ? NSMusicDirectory : NSDocumentDirectory, NSUserDomainMask, YES);
    return a.count ? S(a[0]) : std::string();
  }
};

// ---- H9: the SWEEP driver (test only: --sweep-dir <dir> together with --null-audio; the default launch path never reaches this code) -------------------------------------------------------
// WKWebView has no DevTools Protocol, so the repo's own sweeps (tests/sweep/layout.mjs, keys.mjs, run unedited by native/desktop/tests/sweep/wk/) talk to the running shell through a folder:
// the driver (node) writes `cmd-<n>.json` (atomically: .tmp then rename), the shell does it on the main thread and answers with `res-<n>.json`. One command at a time, in order of n. Ops:
//   eval {js}                run the function BODY `js` in the page (async allowed; WKWebView callAsyncFunction); the answer is its return value, a string
//   inject {js}              a WKUserScript for every later load (document start, main frame), and run it now
//   nav {url} / reload       navigate; answers when the load has finished (or failed)
//   size {w,h}               set the window's content size; answers the web view's actual size
//   snapshot {path}          the web view as a PNG file (takeSnapshot)
//   key {down,kc,mods,chars,charsIm} / mouse {t,x,y,button,clicks,mods} / wheel {x,y,dx,dy,line}   real NSEvents sent through NSApp / the window (not DOM events made by script)
//   info                     macOS version, screens, window, web view
//   quit {code}              _exit(code)
// Commands are files in a folder the caller names: do not use this flag outside a test (it runs any script in the page).
// H9: in a sweep run the shell says why it ends: a fatal signal (with a backtrace), an uncaught Objective-C exception, exit(), or a terminate request, on stderr (the CI log prints it). A sweep that loses its shell otherwise leaves no trace.
static void sweepSignal(int sig) { char m[64]; int n = snprintf(m, sizeof m, "SWEEP: the shell got signal %d\n", sig); if (n > 0) write(2, m, (size_t)n); void* bt[48]; int c = backtrace(bt, 48); backtrace_symbols_fd(bt, c, 2); _exit(128 + sig); }
static void sweepAtExit() { const char m[] = "SWEEP: exit() called\n"; write(2, m, sizeof m - 1); }
static void sweepException(NSException* e) { fprintf(stderr, "SWEEP: uncaught exception %s: %s\n%s\n", [[e name] UTF8String], [[e reason] UTF8String], [[[e callStackSymbols] description] UTF8String]); fflush(stderr); }
static void sweepInstallDiagnostics() { for (int sg : { SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTERM, SIGHUP, SIGPIPE, SIGINT }) signal(sg, sweepSignal); atexit(sweepAtExit); NSSetUncaughtExceptionHandler(&sweepException); }

static NSString* sweepJson(id o) { NSData* d = [NSJSONSerialization dataWithJSONObject:o options:0 error:nil]; return d ? [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] : @"{}"; }
static NSEventModifierFlags sweepMods(NSArray* a) {
  NSEventModifierFlags f = 0;
  for (NSString* m in a) { if ([m isEqualToString:@"shift"]) f |= NSEventModifierFlagShift; else if ([m isEqualToString:@"ctrl"]) f |= NSEventModifierFlagControl; else if ([m isEqualToString:@"alt"]) f |= NSEventModifierFlagOption; else if ([m isEqualToString:@"meta"]) f |= NSEventModifierFlagCommand; }
  return f;
}

// H9: in a sweep run the window may be as large as the sweep asks (a CI runner's screen is 1024x768; AppKit would shrink a titled window to fit its screen). Otherwise an ordinary NSWindow.
static bool g_sweepWindow = false;
@interface TPDWindow : NSWindow
@end
@implementation TPDWindow
- (NSRect)constrainFrameRect:(NSRect)frameRect toScreen:(NSScreen*)screen { return g_sweepWindow ? frameRect : [super constrainFrameRect:frameRect toScreen:screen]; }
@end

// DROPPED PROJECT FILES (overnight 1 Dec): the web view gives the page a dropped File with no path, so the shell reads the paths from the drag itself before the web view takes it, and DesktopApi::droppedPaths
// hands the .thunder / .json ones to the page (thunderDesktop.files.pathOf), so Save writes back to the dropped file. Nothing else about the drop changes: the page still gets it as before.
static tpd::ShellCore* g_dropCore = nullptr;
@interface TPDWebView : WKWebView
@end
@implementation TPDWebView
// First open (owner, 30 Dec): an unsigned app opened from a download starts behind the system's "Open" dialog, so its window is not key. Without this the first click on the page (the welcome's
// "Got it") only makes the window key and never reaches the page. With it the click does both, as in a DAW.
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
  @try {
    if (g_dropCore) {
      NSArray* urls = [[info draggingPasteboard] readObjectsForClasses:@[ [NSURL class] ] options:@{ NSPasteboardURLReadingFileURLsOnlyKey : @YES }];
      std::vector<std::string> paths; for (NSURL* u in urls) if (u.isFileURL && u.path) paths.push_back(S(u.path));
      if (!paths.empty()) g_dropCore->api().droppedPaths(paths);
    }
  } @catch (NSException* e) {}
  return [super performDragOperation:info];
}
@end

// ---- the app --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
@interface TPDApp : NSObject <NSApplicationDelegate, NSWindowDelegate, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate>
@end
@implementation TPDApp {
  NSWindow* _win; WKWebView* _web; TPDScheme* _scheme; NSTimer* _timer;
  std::unique_ptr<MacPlatform> _plat; std::unique_ptr<tpd::ShellCore> _core;
  bool _selftest, _nullAudio, _selfTestStarted, _devtools, _allowMultiple; std::string _sweepDir; NSTimer* _sweepTimer; NSString* _sweepNavId; bool _sweepBusy; NSString* _sweepCur; id _sweepActivity; std::vector<std::string> _launchArgs; std::string _webDir; std::string _pendingOpen; std::string _a5Log;
}
- (instancetype)init {
  if ((self = [super init])) {
    NSArray<NSString*>* args = [[NSProcessInfo processInfo] arguments];
    for (NSUInteger i = 1; i < args.count; i++) {
      if ([args[i] isEqualToString:@"--selftest"]) _selftest = true;
      else if ([args[i] isEqualToString:@"--null-audio"]) _nullAudio = true;
      else if ([args[i] isEqualToString:@"--devtools"]) _devtools = true;
      else if ([args[i] isEqualToString:@"--a5-log"] && i + 1 < args.count) _a5Log = S(args[++i]);   // H7: the clock-drift logger's snapshot every 10 s into this file (WORKPLAN H7's 30-minute gate)
      else if ([args[i] isEqualToString:@"--web"] && i + 1 < args.count) _webDir = S(args[++i]);
      else if ([args[i] isEqualToString:@"--open-log"] && i + 1 < args.count) g_openLog = S(args[++i]);
      else if ([args[i] isEqualToString:@"--allow-multiple"]) _allowMultiple = true;
      else if ([args[i] isEqualToString:@"--sweep-dir"] && i + 1 < args.count) _sweepDir = S(args[++i]);   // H9: the test-only sweep driver's command folder
      else if ([[args[i] lowercaseString] hasSuffix:@".thunder"])   /* D-12: case-insensitive, as projectFromArgs is */ _launchArgs.push_back(S(args[i]));
    }
    if (!_sweepDir.empty()) sweepInstallDiagnostics();
    if (!_sweepDir.empty() && !_nullAudio) { std::fprintf(stderr, "--sweep-dir needs --null-audio (it is a test-only driver)\n"); std::exit(2); }
    _pendingOpen = tpd::projectFromArgs(_launchArgs);   // a .thunder file named on the command line (a double-click arrives as openURLs / openFile instead)
    if (_webDir.empty()) _webDir = S([[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"web"]);
  }
  return self;
}
- (void)applicationDidFinishLaunching:(NSNotification*)n {
  _plat.reset(new MacPlatform()); _plat->selftest = _selftest || !_sweepDir.empty();   // H9: a sweep run must never block on a native dialog (as --selftest)
  tpd::ShellCore::Options o; o.nullAudio = _nullAudio; o.version = THUNDER_APP_VERSION; o.audio = [] { return tpd::makeMiniaudioOut(); };
  o.devices = tpd::makeMiniaudioEnumerator(); o.input = [] { return tpd::makeMiniaudioIn(); }; o.midi = [] { return tpd::makeCoreMidiBackend(); };   // H7: device list, every input channel, CoreMIDI (the backend is made on the main thread: CoreMIDI delivers hot-plug notifications on its run loop)
  o.a5LogPath = _a5Log;
  o.driveClientId = THUNDER_DRIVE_CLIENT_ID; o.driveClientSecret = THUNDER_DRIVE_CLIENT_SECRET;   // n1/desktop-drive-oauth
  { NSString* ver = @THUNDER_APP_VERSION; o.autoUpdateCheck = !_selftest && !_nullAudio && [ver rangeOfString:@"-"].location == NSNotFound; }   // H8: a release build looks for a newer release by itself; dev builds (0.0.0-native.N) and CI runs do not
  TPDApp* me = self;
  o.requestFlush = [me] { dispatch_async(dispatch_get_main_queue(), ^{ [me flushToPage]; }); };
  o.deliver = [me](const std::string& text) { [me runInPage:"window.__thunderRecv(" + tpd::jsonQuote(text) + ")"]; };
  o.sweep = !_sweepDir.empty();   // N4: only a sweep run (--sweep-dir) tells the page it may install its ?seqtest harness
  o.selfTest = _selftest;   // S-3: the page's "S:" verdict ends the process only under --selftest
  o.onSelfTest = [me](bool ok, const std::string& rep) { std::printf("SELFTEST %s\n%s", ok ? "PASS" : "FAIL", rep.c_str()); std::fflush(stdout); _exit(ok ? 0 : 1); };   // _exit: the worker and audio threads are not unwound (L-9)
  { NSArray* sup = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES); if (sup.count) o.dataDir = S([sup[0] stringByAppendingPathComponent:@"Thunder Plus Native"]); }   // recovery copy, picked-paths list (its own folder: the Electron app uses "Thunder Plus")
  o.webDir = _webDir;   // n1/live-soundfont: the GM font (sounds/FluidR3Mono_GM.sf3) for SoundFont pads
  _core.reset(new tpd::ShellCore(_plat.get(), o));
  if (!_pendingOpen.empty()) { logOpen(_pendingOpen); _core->api().openPath(_pendingOpen); _pendingOpen.clear(); }   // into DesktopApi's one pending slot now: a newer open request replaces it there (newest wins), a late drain cannot overwrite it

  WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
  _scheme = [[TPDScheme alloc] init]; _scheme.root = N(_webDir);
  [cfg setURLSchemeHandler:_scheme forURLScheme:@"app"];
  if (!_sweepDir.empty()) cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];   // H9: a sweep starts from an empty localStorage and leaves nothing behind
  cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;   // audio can start without a click first (as the Electron shell's autoplay switch)
  // (L-3) Web Inspector only on request: --devtools. P2-11: the long-used (private) KVC key covers macOS < 13.3; guarded so an unknown key can never end the launch
  if (_devtools) { @try { [cfg.preferences setValue:@YES forKey:@"developerExtrasEnabled"]; } @catch (NSException* e) { NSLog(@"developerExtrasEnabled not settable: %@", e.reason); } }
  const std::string boot = _core->bootstrapScript((const char*)kBootstrapJs, (size_t)kBootstrapJs_len);
  WKUserScript* us = [[WKUserScript alloc] initWithSource:N(boot) injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES];
  [cfg.userContentController addUserScript:us];
  { WKUserScript* sh = [[WKUserScript alloc] initWithSource:[[NSString alloc] initWithBytes:kWkShimsJs length:kWkShimsJs_len encoding:NSUTF8StringEncoding] injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]; [cfg.userContentController addUserScript:sh]; }   // H9: feature-checked WKWebView shims (js/wk_shims.js)
  [cfg.userContentController addScriptMessageHandler:self name:@"thunder"];

  NSRect frame = NSMakeRect(0, 0, 1400, 900);
  g_sweepWindow = !_sweepDir.empty();
  _win = [[TPDWindow alloc] initWithContentRect:frame styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable) backing:NSBackingStoreBuffered defer:NO];
  _win.title = @"Thunder Plus"; _win.minSize = _sweepDir.empty() ? NSMakeSize(380, 500) : NSMakeSize(100, 100); _win.delegate = self; _win.releasedWhenClosed = NO; [_win center];
  _web = [[TPDWebView alloc] initWithFrame:frame configuration:cfg];
  g_dropCore = _core.get();
  _web.navigationDelegate = self; _web.UIDelegate = self; _web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  if (@available(macOS 13.3, *)) _web.inspectable = _devtools ? YES : NO;
  _win.contentView = _web;
  _plat->window = _win; _plat->web = _web;
  // Window basics (overnight 1 Dec): the title follows the page's document.title (its "• " unsaved mark becomes the dot in the close button), and the window opens where it was left (NSWindow frame autosave; not in
  // CI runs, which need a known size). Electron's BrowserWindow did both by itself.
  [_web addObserver:self forKeyPath:@"title" options:NSKeyValueObservingOptionNew context:nil];
  if (!_selftest && _sweepDir.empty()) [_win setFrameAutosaveName:@"ThunderPlusMainWindow"];
  [self buildMenu];
  [_web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:_sweepDir.empty() ? @"app://thunder/index.html" : @"app://thunder/index.html?seqtest=1"]]];   // H9: the sweeps need the page's ?seqtest=1 hook (as the Windows sweep)
  if (!_sweepDir.empty()) { _win.acceptsMouseMovedEvents = YES; _sweepActivity = [[NSProcessInfo processInfo] beginActivityWithOptions:(NSActivityUserInitiated | NSActivityLatencyCritical) reason:@"sweep driver"];   // no App Nap / timer coalescing for a test shell that sits behind a CI session
    _sweepTimer = [NSTimer timerWithTimeInterval:0.025 repeats:YES block:^(NSTimer*) { [self sweepPoll]; }]; [[NSRunLoop mainRunLoop] addTimer:_sweepTimer forMode:NSRunLoopCommonModes]; }   // common modes: a tracking / modal loop (a menu, a resize) must not stop the poll
  [_win makeKeyAndOrderFront:nil];
  [NSApp activateIgnoringOtherApps:YES];
  // DEVICE RECOVERY (Electron's powerMonitor 'resume'): the computer woke, the page checks its audio output again
  [[[NSWorkspace sharedWorkspace] notificationCenter] addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification*) { self->_core->onSystemWake(); }];
  // N4: Electron's powerMonitor 'unlock-screen' (same channel as 'resume'; the Windows shell pushes it on WTS_SESSION_UNLOCK): the page checks its audio output again
  [[NSDistributedNotificationCenter defaultCenter] addObserverForName:@"com.apple.screenIsUnlocked" object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification*) { self->_core->api().push("thunder:power", "\"unlock-screen\""); }];
  _timer = [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer*) { self->_core->tick(); }];
  if (_selftest) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(120 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ std::printf("SELFTEST FAIL\nno result in 120 s\n"); std::fflush(stdout); _exit(2); });
}
- (void)buildMenu {
  NSMenu* bar = [[NSMenu alloc] init];
  NSMenuItem* appItem = [[NSMenuItem alloc] init]; [bar addItem:appItem];
  NSMenu* app = [[NSMenu alloc] init];
  [app addItemWithTitle:@"About Thunder Plus" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
  [app addItem:[NSMenuItem separatorItem]];
  [app addItemWithTitle:@"Hide Thunder Plus" action:@selector(hide:) keyEquivalent:@"h"];
  [app addItem:[NSMenuItem separatorItem]];
  [app addItemWithTitle:@"Quit Thunder Plus" action:@selector(terminate:) keyEquivalent:@"q"];
  appItem.submenu = app;
  NSMenuItem* editItem = [[NSMenuItem alloc] init]; [bar addItem:editItem];
  NSMenu* edit = [[NSMenu alloc] initWithTitle:@"Edit"];
  [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
  [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
  [edit addItem:[NSMenuItem separatorItem]];
  [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
  [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
  [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
  [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
  editItem.submenu = edit;
  NSMenuItem* winItem = [[NSMenuItem alloc] init]; [bar addItem:winItem];
  NSMenu* win = [[NSMenu alloc] initWithTitle:@"Window"];
  [win addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
  winItem.submenu = win; [NSApp setWindowsMenu:win];
  [NSApp setMainMenu:bar];
}
- (void)observeValueForKeyPath:(NSString*)path ofObject:(id)obj change:(NSDictionary*)change context:(void*)ctx {
  if (obj == _web && [path isEqualToString:@"title"]) {
    const tpd::WindowTitle wt = tpd::windowTitleFromPage(S(_web.title), false);
    NSString* nt = N(wt.text); if (nt && ![_win.title isEqualToString:nt]) _win.title = nt;
    if (_win.documentEdited != (BOOL)wt.edited) _win.documentEdited = wt.edited;
    return;
  }
  [super observeValueForKeyPath:path ofObject:obj change:change context:ctx];
}
- (void)flushToPage { if (_core) _core->flush(); }
- (void)runInPage:(const std::string&)js { if (_web) [_web evaluateJavaScript:N(js) completionHandler:nil]; }
// ---- page -> shell
- (void)userContentController:(WKUserContentController*)c didReceiveScriptMessage:(WKScriptMessage*)m {
  // S-2: only the main frame of the app's own origin talks to the shell (the handler is registered for every frame)
  WKSecurityOrigin* so = m.frameInfo.securityOrigin;
  if (!m.frameInfo.isMainFrame || !so || ![so.protocol isEqualToString:@"app"] || ![so.host isEqualToString:@"thunder"]) return;
  if ([m.body isKindOfClass:[NSString class]]) _core->onPageMessage(S((NSString*)m.body));
}
- (void)webView:(WKWebView*)w didStartProvisionalNavigation:(WKNavigation*)nav { _core->api().onLoadStart(); }
- (void)webView:(WKWebView*)w didFinishNavigation:(WKNavigation*)nav {
  [self sweepNavDone:nil];
  if (_selftest && !_selfTestStarted) {
    _selfTestStarted = true;   // after the page has had a moment to run its own start-up
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(3 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ [self runInPage:tpd::ShellCore::selfTestCall()]; });
  }
}
- (void)webView:(WKWebView*)w didFailNavigation:(WKNavigation*)nav withError:(NSError*)e { [self sweepNavDone:e.localizedDescription]; }
- (void)webView:(WKWebView*)w didFailProvisionalNavigation:(WKNavigation*)nav withError:(NSError*)e { [self sweepNavDone:e.localizedDescription]; }
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)w { if (!_sweepDir.empty()) { std::fprintf(stderr, "SWEEP: the web content process terminated\n"); if (_sweepCur) { NSString* c = _sweepCur; _sweepNavId = nil; [self sweepAnswer:c with:@{ @"err" : @"the web content process terminated" }]; } } _core->api().onLoadStart(); [w reload]; }
- (void)webView:(WKWebView*)w decidePolicyForNavigationAction:(WKNavigationAction*)a decisionHandler:(void (^)(WKNavigationActionPolicy))h {
  NSString* s = a.request.URL.scheme;   // S-4: the window only ever shows app://thunder (a data: or blob: page would still get the bridge); https links go to the browser
  if (tpd::isAppOrigin(S(a.request.URL.absoluteString)) || [s isEqualToString:@"about"]) { h(WKNavigationActionPolicyAllow); return; }
  if ([s isEqualToString:@"http"] || [s isEqualToString:@"https"]) [[NSWorkspace sharedWorkspace] openURL:a.request.URL];
  h(WKNavigationActionPolicyCancel);
}
- (WKWebView*)webView:(WKWebView*)w createWebViewWithConfiguration:(WKWebViewConfiguration*)c forNavigationAction:(WKNavigationAction*)a windowFeatures:(WKWindowFeatures*)f {
  NSString* s = a.request.URL.scheme; if ([s isEqualToString:@"http"] || [s isEqualToString:@"https"]) [[NSWorkspace sharedWorkspace] openURL:a.request.URL];
  return nil;
}
// alert / confirm / prompt and <input type=file>
- (void)webView:(WKWebView*)w runJavaScriptAlertPanelWithMessage:(NSString*)msg initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(void))done {
  if (!_sweepDir.empty()) { done(); return; }   // H9: dismissed, as the Chrome sweep's page.on('dialog')
  NSAlert* al = [[NSAlert alloc] init]; al.messageText = msg; [al runModal]; done();
}
- (void)webView:(WKWebView*)w runJavaScriptConfirmPanelWithMessage:(NSString*)msg initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(BOOL))done {
  if (!_sweepDir.empty()) { done(NO); return; }
  NSAlert* al = [[NSAlert alloc] init]; al.messageText = msg; [al addButtonWithTitle:@"OK"]; [al addButtonWithTitle:@"Cancel"]; done([al runModal] == NSAlertFirstButtonReturn);
}
- (void)webView:(WKWebView*)w runJavaScriptTextInputPanelWithPrompt:(NSString*)p defaultText:(NSString*)d initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(NSString*))done {
  if (!_sweepDir.empty()) { done(nil); return; }
  NSAlert* al = [[NSAlert alloc] init]; al.messageText = p; [al addButtonWithTitle:@"OK"]; [al addButtonWithTitle:@"Cancel"];
  NSTextField* t = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 260, 24)]; t.stringValue = d ? d : @""; al.accessoryView = t;
  done([al runModal] == NSAlertFirstButtonReturn ? t.stringValue : nil);
}
- (void)webView:(WKWebView*)w runOpenPanelWithParameters:(WKOpenPanelParameters*)p initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(NSArray<NSURL*>*))done {
  if (_selftest || !_sweepDir.empty()) { done(nil); return; }
  NSOpenPanel* op = [NSOpenPanel openPanel]; op.allowsMultipleSelection = p.allowsMultipleSelection; op.canChooseDirectories = p.allowsDirectories;
  done([op runModal] == NSModalResponseOK ? op.URLs : nil);
}
// ---- window and app lifecycle: the close hand-off (page asked first), open-file
- (BOOL)windowShouldClose:(NSWindow*)s { if (!_sweepDir.empty()) std::fprintf(stderr, "SWEEP: windowShouldClose\n"); return _core->api().requestClose(false) ? YES : NO; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)a { if (!_sweepDir.empty()) std::fprintf(stderr, "SWEEP: applicationShouldTerminate\n"); return _core->api().requestClose(true) ? NSTerminateNow : NSTerminateCancel; }
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)a { return YES; }
// H8: a .thunder file double-clicked in the Finder, dropped on the Dock icon, or handed over by a second launch (LaunchServices sends it to THIS copy). Only an existing .thunder / .json file is taken (S-1 then allows exactly that path).
- (void)openOne:(NSString*)path {
  const std::string p = tpd::openablePath(S(path)); if (p.empty()) return;
  if (_core) { logOpen(p); _core->api().openPath(p); }   // openPath holds it until the page is ready
  else _pendingOpen = p;                                  // before the core exists: the newest one is given to DesktopApi when the core is made
  [_win deminiaturize:nil]; [NSApp activateIgnoringOtherApps:YES];
}
- (BOOL)application:(NSApplication*)a openFile:(NSString*)f { [self openOne:f]; return YES; }
- (void)application:(NSApplication*)a openURLs:(NSArray<NSURL*>*)urls { for (NSURL* u in urls) if (u.isFileURL) [self openOne:u.path]; }
- (void)applicationWillTerminate:(NSNotification*)n { if (_core && !_core->shutdown(3000)) {   // P2-10: an abandoned shutdown is not a clean quit: exit 2 (the watchdog's code), reason on stdout under --selftest
    if (_selftest) { std::printf("SELFTEST FAIL\nshutdown abandoned: the bridge worker was still inside a long load after 3 s\n"); std::fflush(stdout); }
    _exit(2);
  } }   // L-2: a worker inside a long load is waited for 3 s at most
// H9: EVERY command that was read gets exactly one answer. The answer of a command that is no longer the current one (it already timed out) is dropped, so it can neither be written twice nor free the shell for the wrong command.
// The file goes out as res-<n>.tmp, then rename() (atomic, and it replaces a res-<n>.json that is still there; NSFileManager's move would fail on it and lose the answer).
- (void)sweepAnswer:(NSString*)cid with:(NSDictionary*)d {
  if (!_sweepCur || ![_sweepCur isEqualToString:cid]) { std::fprintf(stderr, "SWEEP: dropped a late answer for cmd %s (current: %s)\n", [cid UTF8String], _sweepCur ? [_sweepCur UTF8String] : "none"); return; }
  NSString* dir = N(_sweepDir);
  NSString* tmp = [dir stringByAppendingPathComponent:[NSString stringWithFormat:@"res-%@.tmp", cid]];
  NSString* fin = [dir stringByAppendingPathComponent:[NSString stringWithFormat:@"res-%@.json", cid]];
  NSError* we = nil;
  if (![sweepJson(d) writeToFile:tmp atomically:NO encoding:NSUTF8StringEncoding error:&we] || rename([tmp fileSystemRepresentation], [fin fileSystemRepresentation]) != 0) std::fprintf(stderr, "SWEEP: could not write the answer of cmd %s: %s\n", [cid UTF8String], we ? [[we localizedDescription] UTF8String] : strerror(errno));
  if (_sweepNavId && [_sweepNavId isEqualToString:cid]) _sweepNavId = nil;
  _sweepCur = nil; _sweepBusy = false;
}
// The command did not finish in its time (an eval whose completion handler never fires, a page promise that never settles, a load that never ends): answer it with an error so the shell is free for the next one.
- (void)sweepTimeout:(NSString*)cid op:(NSString*)op ms:(double)ms {
  if (!_sweepCur || ![_sweepCur isEqualToString:cid]) return;
  std::fprintf(stderr, "SWEEP: cmd %s (%s) did not finish in %.0f ms (web view loading=%d url=%s window visible=%d key=%d occlusion=%d active=%d); answering it with an error\n", [cid UTF8String], [op UTF8String], ms, (int)_web.isLoading, _web.URL ? [_web.URL.absoluteString UTF8String] : "-", (int)_win.isVisible, (int)_win.isKeyWindow, (int)((_win.occlusionState & NSWindowOcclusionStateVisible) != 0), (int)NSApp.isActive);
  [self sweepAnswer:cid with:@{ @"err" : [NSString stringWithFormat:@"shell timed out: '%@' did not finish in %.0f ms (the page's promise never settled, or WebKit never called back)", op, ms] }];
}
- (void)sweepNavDone:(NSString*)err {
  if (!_sweepNavId) return;
  NSString* cid = _sweepNavId; _sweepNavId = nil;
  [self sweepAnswer:cid with:err ? @{ @"err" : err } : @{ @"r" : @"ok" }];
}
- (void)sweepPoll {
  if (_sweepBusy || _sweepDir.empty()) return;
  NSString* dir = N(_sweepDir);
  NSArray* names = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:dir error:nil];
  NSString* best = nil; long bestN = -1;
  for (NSString* n in names) {
    if (![n hasPrefix:@"cmd-"] || ![n hasSuffix:@".json"]) continue;
    long v = [[[n substringFromIndex:4] stringByDeletingPathExtension] longLongValue];
    if (!best || v < bestN) { best = n; bestN = v; }
  }
  if (!best) return;
  NSString* path = [dir stringByAppendingPathComponent:best];
  NSData* data = [NSData dataWithContentsOfFile:path];
  [[NSFileManager defaultManager] removeItemAtPath:path error:nil];
  NSString* cid = [NSString stringWithFormat:@"%ld", bestN];
  _sweepCur = cid;
  NSDictionary* c = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
  if (![c isKindOfClass:[NSDictionary class]]) { _sweepBusy = true; [self sweepAnswer:cid with:@{ @"err" : @"bad command file" }]; return; }
  _sweepBusy = true;
  NSString* op = c[@"op"];
  TPDApp* me = self;
  { const bool isNav = [op isEqualToString:@"nav"] || [op isEqualToString:@"reload"];   // the shell's own time limit: the driver sends `tmo` (a little under its own wait); without one, a default per op
    double tmo = [c[@"tmo"] isKindOfClass:[NSNumber class]] ? [c[@"tmo"] doubleValue] : (isNav ? 85000 : [op isEqualToString:@"eval"] ? 50000 : 25000);
    tmo = std::min(600000.0, std::max(1000.0, tmo)); NSString* tc = cid; NSString* to = op;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(tmo * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{ [me sweepTimeout:tc op:to ms:tmo]; }); }
  if ([op isEqualToString:@"eval"]) {
    if (@available(macOS 11.0, *)) {
    [_web callAsyncJavaScript:c[@"js"] arguments:@{} inFrame:nil inContentWorld:[WKContentWorld pageWorld] completionHandler:^(id r, NSError* e) {
      if (e) [me sweepAnswer:cid with:@{ @"err" : e.localizedDescription ? e.localizedDescription : @"eval failed" }];
      else [me sweepAnswer:cid with:@{ @"r" : [r isKindOfClass:[NSString class]] ? r : [NSNull null] }];
    }];
    } else [self sweepAnswer:cid with:@{ @"err" : @"needs macOS 11" }];
  } else if ([op isEqualToString:@"inject"]) {
    WKUserScript* us = [[WKUserScript alloc] initWithSource:c[@"js"] injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES];
    [_web.configuration.userContentController addUserScript:us];
    [_web evaluateJavaScript:c[@"js"] completionHandler:^(id r, NSError* e) { [me sweepAnswer:cid with:@{ @"r" : @"ok" }]; }];
  } else if ([op isEqualToString:@"nav"]) {
    NSURL* u = [NSURL URLWithString:c[@"url"]];
    if (!u || !tpd::isAppOrigin(S(u.absoluteString))) { [self sweepAnswer:cid with:@{ @"err" : @"only app://thunder URLs" }]; return; }
    _sweepNavId = cid; [_web loadRequest:[NSURLRequest requestWithURL:u]];
  } else if ([op isEqualToString:@"reload"]) {
    _sweepNavId = cid; [_web reload];
  } else if ([op isEqualToString:@"size"]) {
    [_win setContentSize:NSMakeSize([c[@"w"] doubleValue], [c[@"h"] doubleValue])];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(350 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
      [me sweepAnswer:cid with:@{ @"r" : sweepJson(@{ @"w" : @(me->_web.bounds.size.width), @"h" : @(me->_web.bounds.size.height) }) }];
    });
  } else if ([op isEqualToString:@"snapshot"]) {
    NSString* out = c[@"path"];
    [_web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* img, NSError* e) {
      NSData* png = nil;
      if (img) { NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithData:[img TIFFRepresentation]]; png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]; }
      if (png && [png writeToFile:out atomically:YES]) [me sweepAnswer:cid with:@{ @"r" : @"ok" }];
      else [me sweepAnswer:cid with:@{ @"err" : e.localizedDescription ? e.localizedDescription : @"snapshot failed" }];
    }];
  } else if ([op isEqualToString:@"key"]) {
    [_win makeKeyAndOrderFront:nil]; [_win makeFirstResponder:_web];
    const bool down = [c[@"down"] boolValue];
    NSEvent* ev = [NSEvent keyEventWithType:down ? NSEventTypeKeyDown : NSEventTypeKeyUp location:NSZeroPoint modifierFlags:sweepMods(c[@"mods"]) timestamp:[NSProcessInfo processInfo].systemUptime
                               windowNumber:_win.windowNumber context:nil characters:c[@"chars"] ? c[@"chars"] : @"" charactersIgnoringModifiers:c[@"charsIm"] ? c[@"charsIm"] : @"" isARepeat:NO keyCode:(unsigned short)[c[@"kc"] intValue]];
    [NSApp sendEvent:ev];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(40 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{ [me sweepAnswer:cid with:@{ @"r" : @"ok" }]; });
  } else if ([op isEqualToString:@"mouse"]) {
    [_win makeKeyAndOrderFront:nil];
    NSString* t = c[@"t"]; const int btn = [c[@"button"] intValue];   // 0 left, 2 right
    NSPoint pt = NSMakePoint([c[@"x"] doubleValue], [c[@"y"] doubleValue]);
    if (!_web.isFlipped) pt.y = _web.bounds.size.height - pt.y;
    pt = [_web convertPoint:pt toView:nil];
    NSEventType type = NSEventTypeMouseMoved;
    if ([t isEqualToString:@"down"]) type = btn == 2 ? NSEventTypeRightMouseDown : NSEventTypeLeftMouseDown;
    else if ([t isEqualToString:@"up"]) type = btn == 2 ? NSEventTypeRightMouseUp : NSEventTypeLeftMouseUp;
    else if ([t isEqualToString:@"drag"]) type = btn == 2 ? NSEventTypeRightMouseDragged : NSEventTypeLeftMouseDragged;
    NSEvent* ev = [NSEvent mouseEventWithType:type location:pt modifierFlags:sweepMods(c[@"mods"]) timestamp:[NSProcessInfo processInfo].systemUptime windowNumber:_win.windowNumber context:nil
                                  eventNumber:0 clickCount:c[@"clicks"] ? [c[@"clicks"] intValue] : 1 pressure:([t isEqualToString:@"down"] || [t isEqualToString:@"drag"]) ? 1.0 : 0.0];
    [NSApp sendEvent:ev];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(30 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{ [me sweepAnswer:cid with:@{ @"r" : @"ok" }]; });
  } else if ([op isEqualToString:@"wheel"]) {
    // a real scroll-wheel event (CGEvent -> NSEvent), pixels or lines, placed over the point (x, y) of the page; the page's own `wheel` listener then sees what WebKit makes of it
    [_win makeKeyAndOrderFront:nil];
    NSPoint pt = NSMakePoint([c[@"x"] doubleValue], [c[@"y"] doubleValue]);
    if (!_web.isFlipped) pt.y = _web.bounds.size.height - pt.y;
    NSPoint scr = [_win convertPointToScreen:[_web convertPoint:pt toView:nil]];
    const CGFloat primaryH = [NSScreen screens].firstObject.frame.size.height;
    bool sent = false;
    CGEventRef cg = CGEventCreateScrollWheelEvent(NULL, [c[@"line"] boolValue] ? kCGScrollEventUnitLine : kCGScrollEventUnitPixel, 2, (int32_t)[c[@"dy"] intValue], (int32_t)[c[@"dx"] intValue]);
    if (cg) {
      CGEventSetLocation(cg, CGPointMake(scr.x, primaryH - scr.y));
      CGEventSetIntegerValueField(cg, kCGMouseEventWindowUnderMousePointer, (int64_t)_win.windowNumber);
      if (![c[@"line"] boolValue]) CGEventSetIntegerValueField(cg, kCGScrollWheelEventIsContinuous, 1);
      NSEvent* ev = [NSEvent eventWithCGEvent:cg]; CFRelease(cg);
      if (ev) { [_web scrollWheel:ev]; sent = true; }   // straight to the web view: an event from a CGEvent has no window of its own to be routed by
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(60 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{ [me sweepAnswer:cid with:@{ @"r" : sent ? @"ok" : @"no event" }]; });
  } else if ([op isEqualToString:@"info"]) {
    NSMutableArray* scr = [NSMutableArray array];
    for (NSScreen* s in [NSScreen screens]) [scr addObject:@{ @"w" : @(s.frame.size.width), @"h" : @(s.frame.size.height), @"scale" : @(s.backingScaleFactor) }];
    [self sweepAnswer:cid with:@{ @"r" : sweepJson(@{ @"os" : [NSProcessInfo processInfo].operatingSystemVersionString, @"screens" : scr, @"win" : @{ @"w" : @(_win.frame.size.width), @"h" : @(_win.frame.size.height), @"key" : @(_win.isKeyWindow), @"visible" : @(_win.isVisible) },
                                                    @"web" : @{ @"w" : @(_web.bounds.size.width), @"h" : @(_web.bounds.size.height) }, @"active" : @(NSApp.isActive) }) }];
  } else if ([op isEqualToString:@"quit"]) {
    std::fflush(stdout); [self sweepAnswer:cid with:@{ @"r" : @"bye" }];
    const int code = [c[@"code"] intValue];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(100 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{ _exit(code); });   // _exit as the selftest: the worker and audio threads are not unwound (L-9)
  } else {
    [self sweepAnswer:cid with:@{ @"err" : [NSString stringWithFormat:@"unknown op %@", op] }];
  }
}
@end

// H8: ONE COPY AT A TIME (Electron: requestSingleInstanceLock). LaunchServices already keeps one copy of an app opened from the Finder; a copy started from a terminal or `open -n` is a second one: it asks the running copy to
// open its file (`open -a <that app> <file>` reaches it as application:openURLs:) or just brings it forward, and leaves. Not for --selftest / --allow-multiple (CI and dev runs).
static bool handedToRunningCopy(int argc, const char* argv[]) {
  std::vector<std::string> args; for (int i = 1; i < argc; i++) { const std::string a = argv[i]; if (a == "--selftest" || a == "--allow-multiple" || a == "--sweep-dir") return false; args.push_back(a); }
  NSString* bid = [[NSBundle mainBundle] bundleIdentifier]; if (!bid) return false;
  NSRunningApplication* other = nil;
  for (NSRunningApplication* r in [NSRunningApplication runningApplicationsWithBundleIdentifier:bid]) if (r.processIdentifier != getpid() && !r.terminated) { other = r; break; }
  if (!other || !other.bundleURL) return false;
  const std::string file = tpd::projectFromArgs(args);
  if (!file.empty()) {
    NSTask* t = [[NSTask alloc] init]; t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/open"]; t.arguments = @[ @"-a", other.bundleURL.path, N(file) ];
    NSError* err = nil;
    if (![t launchAndReturnError:&err]) { NSLog(@"Thunder Plus: could not hand the file to the running copy: %@", err); return false; }
    [t waitUntilExit];
    if (t.terminationStatus != 0) { NSLog(@"Thunder Plus: `open` could not hand the file to the running copy (status %d)", t.terminationStatus); return false; }   // not handed over: this copy opens it itself rather than exiting as if it had
  }
  [other activateWithOptions:NSApplicationActivateIgnoringOtherApps];
  return true;
}

int main(int argc, const char* argv[]) {
  @autoreleasepool {
    if (handedToRunningCopy(argc, argv)) return 0;
    NSApplication* app = [NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    TPDApp* d = [[TPDApp alloc] init];
    app.delegate = d;
    [app run];
  }
  return 0;
}
