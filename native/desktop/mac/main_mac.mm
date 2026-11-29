// H6: the Mac shell. A minimal Cocoa app: one NSWindow with a WKWebView that loads app://thunder/index.html (served by a WKURLSchemeHandler from the bundled web/ folder), the page bridges in
// shell_core.h (window.thunderCore, window.thunderDesktop), audio through the core's live host and miniaudio (Core Audio). UNSIGNED (the owner has no Apple Developer membership; H8 signs).
// Options: --selftest (run the page's selftest, print the verdict, exit 0 / 1), --null-audio (no sound device), --web <dir> (a web folder to serve instead of the bundled one), --a5-log <file> (H7: the A5 clock-drift logger, a snapshot every 10 s).
// H8: one copy at a time (a second launch asks the running copy to open its file through LaunchServices and leaves), .thunder files (application:openURLs: / openFile:, the document type is in Info.plist, mac/Info-extra.plist), the
// check-only updater (NSURLSession). Signing: mac/sign.sh with mac/Thunder.entitlements (hardened runtime + audio input). NOT HERE: the real Mac menu. A minimal menu (Quit, Edit, Window) is here so the keys work.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <memory>
#include <string>
#include <vector>

#include "app_scheme.h"
#include "audio_out.h"
#include "midi_backend.h"
#include "bootstrap_js.h"
#include "launch_args.h"
#include "shell_core.h"
#include "text_util.h"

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

// ---- the app --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
@interface TPDApp : NSObject <NSApplicationDelegate, NSWindowDelegate, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate>
@end
@implementation TPDApp {
  NSWindow* _win; WKWebView* _web; TPDScheme* _scheme; NSTimer* _timer;
  std::unique_ptr<MacPlatform> _plat; std::unique_ptr<tpd::ShellCore> _core;
  bool _selftest, _nullAudio, _selfTestStarted, _devtools, _allowMultiple; std::vector<std::string> _launchArgs; std::string _webDir; std::string _pendingOpen; std::string _a5Log;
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
      else if ([args[i] hasSuffix:@".thunder"]) _launchArgs.push_back(S(args[i]));
    }
    _pendingOpen = tpd::projectFromArgs(_launchArgs);   // a .thunder file named on the command line (a double-click arrives as openURLs / openFile instead)
    if (_webDir.empty()) _webDir = S([[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"web"]);
  }
  return self;
}
- (void)applicationDidFinishLaunching:(NSNotification*)n {
  _plat.reset(new MacPlatform()); _plat->selftest = _selftest;
  tpd::ShellCore::Options o; o.nullAudio = _nullAudio; o.version = THUNDER_APP_VERSION; o.audio = [] { return tpd::makeMiniaudioOut(); };
  o.devices = tpd::makeMiniaudioEnumerator(); o.input = [] { return tpd::makeMiniaudioIn(); }; o.midi = [] { return tpd::makeCoreMidiBackend(); };   // H7: device list, every input channel, CoreMIDI (the backend is made on the main thread: CoreMIDI delivers hot-plug notifications on its run loop)
  o.a5LogPath = _a5Log;
  { NSString* ver = @THUNDER_APP_VERSION; o.autoUpdateCheck = !_selftest && !_nullAudio && [ver rangeOfString:@"-"].location == NSNotFound; }   // H8: a release build looks for a newer release by itself; dev builds (0.0.0-native.N) and CI runs do not
  TPDApp* me = self;
  o.requestFlush = [me] { dispatch_async(dispatch_get_main_queue(), ^{ [me flushToPage]; }); };
  o.deliver = [me](const std::string& text) { [me runInPage:"window.__thunderRecv(" + tpd::jsonQuote(text) + ")"]; };
  o.selfTest = _selftest;   // S-3: the page's "S:" verdict ends the process only under --selftest
  o.onSelfTest = [me](bool ok, const std::string& rep) { std::printf("SELFTEST %s\n%s", ok ? "PASS" : "FAIL", rep.c_str()); std::fflush(stdout); _exit(ok ? 0 : 1); };   // _exit: the worker and audio threads are not unwound (L-9)
  { NSArray* sup = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES); if (sup.count) o.dataDir = S([sup[0] stringByAppendingPathComponent:@"Thunder Plus Native"]); }   // recovery copy, picked-paths list (its own folder: the Electron app uses "Thunder Plus")
  _core.reset(new tpd::ShellCore(_plat.get(), o));
  if (!_pendingOpen.empty()) { logOpen(_pendingOpen); _core->api().openPath(_pendingOpen); _pendingOpen.clear(); }   // into DesktopApi's one pending slot now: a newer open request replaces it there (newest wins), a late drain cannot overwrite it

  WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
  _scheme = [[TPDScheme alloc] init]; _scheme.root = N(_webDir);
  [cfg setURLSchemeHandler:_scheme forURLScheme:@"app"];
  cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;   // audio can start without a click first (as the Electron shell's autoplay switch)
  // (L-3) Web Inspector only on request: --devtools. P2-11: the long-used (private) KVC key covers macOS < 13.3; guarded so an unknown key can never end the launch
  if (_devtools) { @try { [cfg.preferences setValue:@YES forKey:@"developerExtrasEnabled"]; } @catch (NSException* e) { NSLog(@"developerExtrasEnabled not settable: %@", e.reason); } }
  const std::string boot = _core->bootstrapScript((const char*)kBootstrapJs, (size_t)kBootstrapJs_len);
  WKUserScript* us = [[WKUserScript alloc] initWithSource:N(boot) injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES];
  [cfg.userContentController addUserScript:us];
  [cfg.userContentController addScriptMessageHandler:self name:@"thunder"];

  NSRect frame = NSMakeRect(0, 0, 1400, 900);
  _win = [[NSWindow alloc] initWithContentRect:frame styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable) backing:NSBackingStoreBuffered defer:NO];
  _win.title = @"Thunder Plus"; _win.minSize = NSMakeSize(380, 500); _win.delegate = self; _win.releasedWhenClosed = NO; [_win center];
  _web = [[WKWebView alloc] initWithFrame:frame configuration:cfg];
  _web.navigationDelegate = self; _web.UIDelegate = self; _web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  if (@available(macOS 13.3, *)) _web.inspectable = _devtools ? YES : NO;
  _win.contentView = _web;
  _plat->window = _win; _plat->web = _web;
  [self buildMenu];
  [_web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"app://thunder/index.html"]]];
  [_win makeKeyAndOrderFront:nil];
  [NSApp activateIgnoringOtherApps:YES];
  // DEVICE RECOVERY (Electron's powerMonitor 'resume'): the computer woke, the page checks its audio output again
  [[[NSWorkspace sharedWorkspace] notificationCenter] addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification*) { self->_core->api().push("thunder:power", "\"resume\""); }];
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
  if (_selftest && !_selfTestStarted) {
    _selfTestStarted = true;   // after the page has had a moment to run its own start-up
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(3 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ [self runInPage:tpd::ShellCore::selfTestCall()]; });
  }
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)w { _core->api().onLoadStart(); [w reload]; }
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
  NSAlert* al = [[NSAlert alloc] init]; al.messageText = msg; [al runModal]; done();
}
- (void)webView:(WKWebView*)w runJavaScriptConfirmPanelWithMessage:(NSString*)msg initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(BOOL))done {
  NSAlert* al = [[NSAlert alloc] init]; al.messageText = msg; [al addButtonWithTitle:@"OK"]; [al addButtonWithTitle:@"Cancel"]; done([al runModal] == NSAlertFirstButtonReturn);
}
- (void)webView:(WKWebView*)w runJavaScriptTextInputPanelWithPrompt:(NSString*)p defaultText:(NSString*)d initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(NSString*))done {
  NSAlert* al = [[NSAlert alloc] init]; al.messageText = p; [al addButtonWithTitle:@"OK"]; [al addButtonWithTitle:@"Cancel"];
  NSTextField* t = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 260, 24)]; t.stringValue = d ? d : @""; al.accessoryView = t;
  done([al runModal] == NSAlertFirstButtonReturn ? t.stringValue : nil);
}
- (void)webView:(WKWebView*)w runOpenPanelWithParameters:(WKOpenPanelParameters*)p initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(NSArray<NSURL*>*))done {
  if (_selftest) { done(nil); return; }
  NSOpenPanel* op = [NSOpenPanel openPanel]; op.allowsMultipleSelection = p.allowsMultipleSelection; op.canChooseDirectories = p.allowsDirectories;
  done([op runModal] == NSModalResponseOK ? op.URLs : nil);
}
// ---- window and app lifecycle: the close hand-off (page asked first), open-file
- (BOOL)windowShouldClose:(NSWindow*)s { return _core->api().requestClose(false) ? YES : NO; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)a { return _core->api().requestClose(true) ? NSTerminateNow : NSTerminateCancel; }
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
@end

// H8: ONE COPY AT A TIME (Electron: requestSingleInstanceLock). LaunchServices already keeps one copy of an app opened from the Finder; a copy started from a terminal or `open -n` is a second one: it asks the running copy to
// open its file (`open -a <that app> <file>` reaches it as application:openURLs:) or just brings it forward, and leaves. Not for --selftest / --allow-multiple (CI and dev runs).
static bool handedToRunningCopy(int argc, const char* argv[]) {
  std::vector<std::string> args; for (int i = 1; i < argc; i++) { const std::string a = argv[i]; if (a == "--selftest" || a == "--allow-multiple") return false; args.push_back(a); }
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
