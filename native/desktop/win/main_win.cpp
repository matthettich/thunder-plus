// H6: the Windows shell. One Win32 window with a WebView2 control that loads app://thunder/index.html (served from the bundled web\ folder next to the exe through a registered custom scheme and
// WebResourceRequested), the page bridges in shell_core.h (window.thunderCore, window.thunderDesktop), audio through the core's live host and miniaudio (WASAPI). UNSIGNED.
// Options: --selftest (run the page's selftest, write the verdict, exit 0 / 1 / 2), --null-audio (no sound device), --web <dir> (serve another web folder), --cdp-port <n> (DevTools Protocol for the UI sweeps), --report <file> (the selftest verdict as a file:
// a GUI-subsystem exe has no console on a CI runner). UNVERIFIED on a PC: this box cannot build it; the Windows runner of .github/workflows/native-desktop.yml is the compile check and runs --selftest.
// NOT HERE (H8): single instance, .thunder association, updater, signing. The WebView2 loader is the DLL (WebView2Loader.dll, copied next to the exe), the Evergreen runtime is on Windows 11 and most Windows 10.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commdlg.h>
#include <dbt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl.h>

#include <cstdio>
#include <memory>
#include <string>

#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#include "app_scheme.h"
#include "audio_out.h"
#include "bootstrap_js.h"
#include "midi_backend.h"
#include "shell_core.h"
#include "text_util.h"

#ifndef THUNDER_APP_VERSION
#define THUNDER_APP_VERSION "0.0.0"
#endif

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace {

constexpr UINT WM_FLUSH = WM_APP + 1;
constexpr UINT_PTR TIMER_TICK = 1, TIMER_SELFTEST = 2, TIMER_WATCHDOG = 3;

std::wstring W(const std::string& s) {
  if (s.empty()) return std::wstring();
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}
std::string U(const wchar_t* w) {
  if (!w || !*w) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s((size_t)(n > 0 ? n - 1 : 0), '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
  return s;
}
std::string U(const std::wstring& w) { return U(w.c_str()); }

HWND g_hwnd = nullptr;
ComPtr<ICoreWebView2Environment> g_env;
ComPtr<ICoreWebView2Controller> g_ctrl;
ComPtr<ICoreWebView2> g_web;
std::unique_ptr<tpd::ShellCore> g_core;
std::string g_webDir, g_report;
int g_cdpPort = 0;   // --cdp-port N: the DevTools Protocol on 127.0.0.1:N, for the UI sweeps (tests/sweep/ui-lib-shell.mjs)
bool g_selftest = false, g_nullAudio = false, g_selfTestStarted = false, g_devtools = false;
std::string g_pendingOpen;

void finishSelfTest(bool ok, const std::string& rep, UINT code = 0) {
  const std::string text = std::string("SELFTEST ") + (ok ? "PASS" : "FAIL") + "\n" + rep;
  if (!g_report.empty()) { FILE* f = _wfopen(W(g_report).c_str(), L"wb"); if (f) { fwrite(text.data(), 1, text.size(), f); fclose(f); } }
  if (AttachConsole(ATTACH_PARENT_PROCESS)) { FILE* o; freopen_s(&o, "CONOUT$", "w", stdout); std::fputs(text.c_str(), stdout); std::fflush(stdout); }
  ExitProcess(code ? code : (ok ? 0 : 1));
}

class WinPlatform : public tpd::IPlatform {
 public:
  std::string pickOpenFile(const std::string& startDir) override {
    if (g_selftest) return "";
    std::wstring buf(32768, L'\0'), dir = W(startDir);
    OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = g_hwnd; o.lpstrFile = &buf[0]; o.nMaxFile = (DWORD)buf.size();
    o.lpstrFilter = L"Thunder Plus project (*.thunder, *.json)\0*.thunder;*.json\0All files\0*.*\0"; o.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&o) ? U(buf.c_str()) : std::string();
  }
  std::string pickSaveFile(const std::string& dir, const std::string& name, const std::string& filterName, const std::string& ext) override {
    if (g_selftest) {   // P1-1: the selftest's render write goes to a real temp file (a name starting "tpd-selftest-"); every other Save dialog answers "cancelled"
      if (name.compare(0, 13, "tpd-selftest-") != 0) return "";
      wchar_t tmp[MAX_PATH + 2]; const DWORD n = GetTempPathW(MAX_PATH, tmp);
      return n && n < MAX_PATH ? U(std::wstring(tmp, n) + W(name)) : std::string();
    }
    std::wstring buf = W(name); buf.resize(32768, L'\0');
    std::wstring d = W(dir), e = W(ext), filter = W(filterName) + L" (*." + e + L")";
    filter.push_back(L'\0'); filter += L"*." + e; filter.push_back(L'\0'); filter += L"All files"; filter.push_back(L'\0'); filter += L"*.*"; filter.push_back(L'\0');
    OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = g_hwnd; o.lpstrFile = &buf[0]; o.nMaxFile = (DWORD)buf.size();
    o.lpstrFilter = filter.c_str(); o.lpstrInitialDir = d.empty() ? nullptr : d.c_str(); o.lpstrDefExt = e.c_str();
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetSaveFileNameW(&o) ? U(buf.c_str()) : std::string();
  }
  void showInFolder(const std::string& path) override {
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(W(path).c_str());
    if (pidl) { SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0); ILFree(pidl); }
  }
  void reloadPage() override { if (g_web) g_web->Reload(); }
  void setPlaying(bool on) override { SetThreadExecutionState(on ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED) : ES_CONTINUOUS); }   // no sleep while the song plays
  bool naturalScroll() override { return false; }
  void closeWindow(bool) override { PostMessageW(g_hwnd, WM_CLOSE, 0, 0); }   // asked from inside a handler: closed after it returns; DesktopApi lets this close through
  std::string knownDir(const std::string& which) override {
    PWSTR p = nullptr; std::string r;
    if (SUCCEEDED(SHGetKnownFolderPath(which == "music" ? FOLDERID_Music : FOLDERID_Documents, 0, nullptr, &p))) { r = U(p); CoTaskMemFree(p); }
    return r;
  }
};
WinPlatform g_plat;

void openExternal(const std::wstring& url) { ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
bool isHttp(const std::wstring& u) { return u.rfind(L"http://", 0) == 0 || u.rfind(L"https://", 0) == 0; }

void resizeWeb() { if (g_ctrl) { RECT r; GetClientRect(g_hwnd, &r); g_ctrl->put_Bounds(r); } }

void navigate() { if (g_web) g_web->Navigate(L"app://thunder/index.html"); }

// app://thunder/* from the bundle: the whole file in a memory stream, with the headers app_scheme.h gives
void onResourceRequested(ICoreWebView2WebResourceRequestedEventArgs* args) {
  ComPtr<ICoreWebView2WebResourceRequest> req; args->get_Request(&req);
  LPWSTR uri = nullptr; req->get_Uri(&uri);
  const std::string url = U(uri); CoTaskMemFree(uri);
  tpd::AppResponse r = tpd::resolveAppUrl(url, g_webDir);
  std::string body; std::wstring headers;
  const bool ok = r.status == 200 && tpd::readWholeFile(r.file, &body);
  if (ok) for (auto& kv : r.headers) headers += W(kv.first) + L": " + W(kv.second) + L"\r\n";
  else { r.status = 404; headers = L"Content-Type: text/plain\r\n"; }
  ComPtr<IStream> stream; stream.Attach(SHCreateMemStream(body.empty() ? nullptr : (const BYTE*)body.data(), (UINT)body.size()));
  ComPtr<ICoreWebView2WebResourceResponse> resp;
  if (g_env && SUCCEEDED(g_env->CreateWebResourceResponse(stream.Get(), r.status, ok ? L"OK" : L"Not Found", headers.c_str(), &resp))) args->put_Response(resp.Get());
}

void onControllerReady() {
  g_ctrl->get_CoreWebView2(&g_web);
  ComPtr<ICoreWebView2Settings> st; g_web->get_Settings(&st);
  // (L-3) DevTools only on request: --devtools or --cdp-port
  if (st) { st->put_IsStatusBarEnabled(FALSE); st->put_AreDevToolsEnabled(g_devtools || g_cdpPort > 0 ? TRUE : FALSE); st->put_IsZoomControlEnabled(FALSE); }
  resizeWeb();
  EventRegistrationToken tok;
  g_web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>([](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
    // S-2: only the app's own page talks to the shell: a message from any other origin (a frame, a page the window was somehow sent to) is dropped
    LPWSTR src = nullptr; a->get_Source(&src); const std::string from = U(src); CoTaskMemFree(src);
    if (!tpd::isAppOrigin(from)) return S_OK;
    try {
      LPWSTR s = nullptr;
      if (SUCCEEDED(a->TryGetWebMessageAsString(&s)) && s) { const std::string m = U(s); CoTaskMemFree(s); if (g_core) g_core->onPageMessage(m); }
    } catch (...) {}   // R-2: nothing escapes into WebView2
    return S_OK;
  }).Get(), &tok);
  g_web->AddWebResourceRequestedFilter(L"app://thunder/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
  g_web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* a) -> HRESULT { try { onResourceRequested(a); } catch (...) {} return S_OK; }).Get(), &tok);
  // the window only ever shows the app: https links go to the browser, anything else is refused
  g_web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
    LPWSTR u = nullptr; a->get_Uri(&u); const std::wstring url = u ? u : L""; CoTaskMemFree(u);
    // S-4: the window only ever shows app://thunder (a data: or blob: page would still get the bridge); http(s) links open in the browser, anything else is refused
    if (tpd::isAppOrigin(U(url))) { if (g_core) g_core->api().onLoadStart(); return S_OK; }
    if (isHttp(url)) openExternal(url);
    a->put_Cancel(TRUE);
    return S_OK;
  }).Get(), &tok);
  // S-2: a frame inside the page may load the app or about:blank only (the bridge is injected into the main frame only, see bootstrapScript)
  g_web->add_FrameNavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
    LPWSTR u = nullptr; a->get_Uri(&u); const std::wstring url = u ? u : L""; CoTaskMemFree(u);
    if (!tpd::isAppOrigin(U(url)) && url.rfind(L"about:", 0) != 0) a->put_Cancel(TRUE);
    return S_OK;
  }).Get(), &tok);
  g_web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
    LPWSTR u = nullptr; a->get_Uri(&u); const std::wstring url = u ? u : L""; CoTaskMemFree(u);
    if (isHttp(url)) openExternal(url);
    a->put_Handled(TRUE);
    return S_OK;
  }).Get(), &tok);
  g_web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
    if (!g_pendingOpen.empty() && g_core) { g_core->api().openPath(g_pendingOpen); g_pendingOpen.clear(); }
    if (g_selftest && !g_selfTestStarted) { g_selfTestStarted = true; SetTimer(g_hwnd, TIMER_SELFTEST, 3000, nullptr); }   // after the page has had a moment to run its own start-up
    return S_OK;
  }).Get(), &tok);
  g_web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) -> HRESULT { if (g_core) g_core->api().onLoadStart(); if (g_web) g_web->Reload(); return S_OK; }).Get(), &tok);
  // the bootstrap goes in first; the page loads when it is in
  const std::string boot = g_core->bootstrapScript((const char*)kBootstrapJs, (size_t)kBootstrapJs_len);
  g_web->AddScriptToExecuteOnDocumentCreated(W(boot).c_str(), Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>([](HRESULT, LPCWSTR) -> HRESULT { navigate(); return S_OK; }).Get());
}

void createWebView() {
  auto opts = Make<CoreWebView2EnvironmentOptions>();
  // what Electron's switches did (electron/main.js): audio without a first click; no throttling of a window in the back, so the sequencer keeps feeding on time
  std::wstring browserArgs = L"--autoplay-policy=no-user-gesture-required --disable-renderer-backgrounding --disable-background-timer-throttling --disable-backgrounding-occluded-windows";
  if (g_cdpPort > 0) browserArgs += L" --remote-debugging-port=" + std::to_wstring(g_cdpPort) + L" --remote-allow-origins=*";
  opts->put_AdditionalBrowserArguments(browserArgs.c_str());
  ComPtr<ICoreWebView2EnvironmentOptions4> o4;
  if (SUCCEEDED(opts.As(&o4))) {
    const WCHAR* allowed[1] = {L"app://thunder"};   // S-2: only the app's own origin may request app:// resources from another origin
    auto reg = Make<CoreWebView2CustomSchemeRegistration>(L"app");
    reg->put_TreatAsSecure(TRUE);
    reg->put_HasAuthorityComponent(TRUE);
    reg->SetAllowedOrigins(1, allowed);
    ICoreWebView2CustomSchemeRegistration* regs[1] = {reg.Get()};
    o4->SetCustomSchemeRegistrations(1, regs);
  }
  PWSTR local = nullptr; std::wstring dataDir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) { dataDir = std::wstring(local) + L"\\Thunder Plus Native\\WebView2"; CoTaskMemFree(local); }
  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, dataDir.empty() ? nullptr : dataDir.c_str(), opts.Get(),
    Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([](HRESULT r, ICoreWebView2Environment* env) -> HRESULT {
      if (FAILED(r) || !env) { if (g_selftest) finishSelfTest(false, "WebView2 environment failed: " + std::to_string((long)r) + "\n"); MessageBoxW(g_hwnd, L"WebView2 could not start. Install the Microsoft Edge WebView2 Runtime.", L"Thunder Plus", MB_ICONERROR); return r; }
      g_env = env;
      env->CreateCoreWebView2Controller(g_hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([](HRESULT r2, ICoreWebView2Controller* c) -> HRESULT {
        if (FAILED(r2) || !c) { if (g_selftest) finishSelfTest(false, "WebView2 controller failed: " + std::to_string((long)r2) + "\n"); return r2; }
        g_ctrl = c; onControllerReady(); return S_OK;
      }).Get());
      return S_OK;
    }).Get());
  if (FAILED(hr)) { if (g_selftest) finishSelfTest(false, "CreateCoreWebView2EnvironmentWithOptions failed: " + std::to_string((long)hr) + "\n"); MessageBoxW(g_hwnd, L"WebView2 could not start. Install the Microsoft Edge WebView2 Runtime.", L"Thunder Plus", MB_ICONERROR); }
}

LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_SIZE: resizeWeb(); return 0;
    case WM_GETMINMAXINFO: { auto* mm = (MINMAXINFO*)l; mm->ptMinTrackSize.x = 380; mm->ptMinTrackSize.y = 500; return 0; }
    case WM_FLUSH: if (g_core) g_core->flush(); return 0;
    case WM_TIMER:
      if (w == TIMER_TICK) { if (g_core) g_core->tick(); }
      else if (w == TIMER_SELFTEST) { KillTimer(h, TIMER_SELFTEST); if (g_web) g_web->ExecuteScript(W(tpd::ShellCore::selfTestCall()).c_str(), nullptr); }
      else if (w == TIMER_WATCHDOG) finishSelfTest(false, "no result in 120 s\n", 2);
      return 0;
    case WM_CLOSE:
      if (g_core && !g_core->api().requestClose(false)) return 0;   // the page was asked (close-ask); it answers, or 3 s pass
      DestroyWindow(h); return 0;
    case WM_DESTROY:
      KillTimer(h, TIMER_TICK);
      // L-2: the window is gone first; the worker may be inside a long song load: wait for it at most 3 s, then leave the process (the objects it uses are never destroyed under it)
      if (g_core && !g_core->shutdown(3000)) {
        // P2-10: abandoned shutdown is not a clean quit: exit 2 (the watchdog's code); under --selftest the reason goes to the report file too
        if (g_selftest) finishSelfTest(false, "shutdown abandoned: the bridge worker was still inside a long load after 3 s\n", 2);
        ExitProcess(2);
      }
      PostQuitMessage(0); return 0;
    case WM_DEVICECHANGE: if (w == DBT_DEVNODES_CHANGED) tpd::winMmDeviceChanged(); return TRUE;   // H7: WinMM has no hot-plug notification: a device node came or went, the MIDI manager rescans (a flag only)
    case WM_POWERBROADCAST:   // DEVICE RECOVERY: the computer woke. P2-10: TRUE only for the event handled here; every other power event goes to DefWindowProc
      if (w == PBT_APMRESUMEAUTOMATIC) { if (g_core) g_core->api().push("thunder:power", "\"resume\""); return TRUE; }
      break;
  }
  return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  for (int i = 1; i < argc; i++) {
    const std::wstring a = argv[i];
    if (a == L"--selftest") g_selftest = true;
    else if (a == L"--null-audio") g_nullAudio = true;
    else if (a == L"--web" && i + 1 < argc) g_webDir = U(argv[++i]);
    else if (a == L"--report" && i + 1 < argc) g_report = U(argv[++i]);
    else if (a == L"--devtools") g_devtools = true;
    else if (a == L"--cdp-port" && i + 1 < argc) g_cdpPort = _wtoi(argv[++i]);
    else if (a.size() > 8 && a.compare(a.size() - 8, 8, L".thunder") == 0) g_pendingOpen = U(a);
  }
  if (g_webDir.empty()) { wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); PathRemoveFileSpecW(exe); g_webDir = U(std::wstring(exe) + L"\\web"); }

  WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = wndProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); HBRUSH bgBrush = CreateSolidBrush(RGB(0xf0, 0xe6, 0xf4)); wc.hbrBackground = bgBrush; wc.lpszClassName = L"ThunderPlusNative";
  RegisterClassExW(&wc);
  g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"Thunder Plus", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1400, 900, nullptr, nullptr, inst, nullptr);

  tpd::ShellCore::Options o; o.nullAudio = g_nullAudio; o.version = THUNDER_APP_VERSION; o.audio = [] { return tpd::makeMiniaudioOut(); };
  o.midi = [] { return tpd::makeWinMmBackend(); };   // H7: plain WinMM (shared/midi_winmm.cpp); hot-plug: WM_DEVICECHANGE below + the manager's 3 s scan
  o.requestFlush = [] { PostMessageW(g_hwnd, WM_FLUSH, 0, 0); };
  o.deliver = [](const std::string& text) { if (g_web) g_web->PostWebMessageAsString(W(text).c_str()); };
  o.selfTest = g_selftest;   // S-3: the page's "S:" verdict ends the process only under --selftest
  o.onSelfTest = [](bool ok, const std::string& rep) { finishSelfTest(ok, rep); };
  { PWSTR local = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) { o.dataDir = U(std::wstring(local) + L"\\Thunder Plus Native\\data"); CoTaskMemFree(local); } }   // recovery copy, picked-paths list
  g_core.reset(new tpd::ShellCore(&g_plat, o));

  ShowWindow(g_hwnd, show == SW_HIDE ? SW_SHOWNORMAL : show);
  SetTimer(g_hwnd, TIMER_TICK, 100, nullptr);
  if (g_selftest) SetTimer(g_hwnd, TIMER_WATCHDOG, 120000, nullptr);
  createWebView();
  MSG msg;
  int gm;
  while ((gm = GetMessageW(&msg, nullptr, 0, 0)) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  g_core.reset();
  // L-2: release the WebView2 objects while COM is still up (their static destructors would run after CoUninitialize)
  if (g_ctrl) g_ctrl->Close();
  g_web.Reset(); g_ctrl.Reset(); g_env.Reset();
  CoUninitialize();
  UnregisterClassW(wc.lpszClassName, inst);
  if (bgBrush) DeleteObject(bgBrush);   // P3-10: the class is gone, the brush is ours to free
  return gm == -1 ? 1 : (int)msg.wParam;   // P3-10: GetMessageW == -1 is an error, not success
}
