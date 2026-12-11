// n1/desktop-drive-oauth: Drive sign-in (drive_auth.h): SHA-256 / PKCE against the RFC vectors, the auth URL, the redirect parser, the token request / response, the loopback listener, and the whole flow
// through DriveAuth and through DesktopApi with a fake platform (a client socket plays the browser; POSIX only).
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "check.h"
#include "desktop_api.h"
#include "drive_auth.h"
#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
using namespace tpd;
using namespace tpd::driveauth;

static std::string hex(const std::string& s) { static const char* H = "0123456789abcdef"; std::string o; for (unsigned char c : s) { o += H[c >> 4]; o += H[c & 15]; } return o; }
template <class F> static bool waitFor(F f, int ms = 5000) { for (int i = 0; i < ms / 10; i++) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10)); } return f(); }
static std::string param(const std::string& url, const std::string& key) {   // a query parameter of an auth URL or a form, decoded
  size_t at = url.find("&" + key + "="); if (at == std::string::npos) at = url.find("?" + key + "=");
  if (at == std::string::npos && url.compare(0, key.size() + 1, key + "=") == 0) at = (size_t)-1;   // the first field of a bare form
  if (at == std::string::npos) return "";
  const size_t s = at + 1 + key.size() + 1, e = url.find('&', s);
  return urlDecode(url.substr(s, e == std::string::npos ? std::string::npos : e - s), false);
}

#if !defined(_WIN32)
// the browser: GET <path> to 127.0.0.1:<port>, returns the whole answer
static std::string browserGet(int port, const std::string& path) {
  int s = ::socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::connect(s, (sockaddr*)&a, sizeof a) != 0) { ::close(s); return "CONNECT FAILED"; }
  const std::string rq = "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"; (void)!::write(s, rq.data(), rq.size());
  std::string out; char b[1024]; ssize_t n; while ((n = ::read(s, b, sizeof b)) > 0) out.append(b, (size_t)n);
  ::close(s); return out;
}
#endif

// DesktopApi with a fake platform: the cap in initJson, the channel's answers, the token push
struct Plat : IPlatform {
  std::string opened, posted; std::mutex m;
  std::string pickOpenFile(const std::string&) override { return ""; }
  std::string pickSaveFile(const std::string&, const std::string&, const std::string&, const std::string&) override { return ""; }
  void showInFolder(const std::string&) override {} void reloadPage() override {} void setPlaying(bool) override {} bool naturalScroll() override { return false; }
  void closeWindow(bool) override {} std::string knownDir(const std::string&) override { return "/"; }
  bool openAuthUrl(const std::string& u) override { std::lock_guard<std::mutex> g(m); opened = u; return true; }
  bool httpPostForm(const std::string&, const std::string& f, std::string* b) override { std::lock_guard<std::mutex> g(m); posted = f; *b = "{\"access_token\":\"T\",\"expires_in\":60}"; return true; }
};

int main() {
  // SHA-256 (FIPS 180-4 examples) and base64url
  CHECK(hex(sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256(abc)");
  CHECK(hex(sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256(empty)");
  CHECK(hex(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "sha256 over two blocks");
  CHECK(hex(sha256(std::string(1000, 'a'))) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3", "sha256 of 1000 x 'a'");
  CHECK(base64url("") == "" && base64url("f") == "Zg" && base64url("fo") == "Zm8" && base64url("foo") == "Zm9v" && base64url("\xfb\xff") == "-_8", "base64url: lengths 0..3, - and _, no padding");
  // PKCE: RFC 7636 appendix B
  { Pkce p; p.verifier = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"; CHECK(base64url(sha256(p.verifier)) == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM", "RFC 7636 appendix B challenge"); }
  { const std::string rb = randomBytes(32); Pkce p = pkceFrom(rb); CHECK(rb.size() == 32 && p.verifier.size() == 43 && p.challenge.size() == 43 && p.challenge == base64url(sha256(p.verifier)), "pkceFrom: 43-char verifier and challenge");
    CHECK(randomBytes(32) != rb, "randomBytes differs run to run"); }
  CHECK(urlEncode("a b&c=d/é~-._") == "a%20b%26c%3Dd%2F%C3%A9~-._" && urlDecode("a%20b+c%2") == "a b c%2" && urlDecode("a+b", false) == "a+b", "url encode / decode");
  // the auth URL
  { const std::string u = buildAuthUrl("id.apps.googleusercontent.com", "http://127.0.0.1:5555/thunder-oauth", "CHAL", "ST&ATE");
    CHECK(u.rfind(kAuthPrefix, 0) == 0 && u.rfind(kAuthEndpoint, 0) == 0, "auth URL is on accounts.google.com/o/oauth2/");
    CHECK(param(u, "client_id") == "id.apps.googleusercontent.com" && param(u, "redirect_uri") == "http://127.0.0.1:5555/thunder-oauth" && param(u, "scope") == kScope, "client_id, redirect_uri, scope");
    CHECK(param(u, "response_type") == "code" && param(u, "code_challenge") == "CHAL" && param(u, "code_challenge_method") == "S256" && param(u, "state") == "ST&ATE", "code flow, S256 challenge, state round-trips");
    CHECK(u.find("redirect_uri=http%3A%2F%2F127.0.0.1%3A5555%2Fthunder-oauth") != std::string::npos, "redirect_uri is percent-encoded"); }
  // the redirect
  { const std::string h = "GET /thunder-oauth?state=abc&code=4%2F0AX HTTP/1.1\r\nHost: 127.0.0.1:5555\r\n\r\n";
    Redirect r = parseRedirect(h, "abc"); CHECK(r.kind == Redirect::Code && r.code == "4/0AX", "code decoded");
    CHECK(parseRedirect(h, "other").kind == Redirect::Mismatch && parseRedirect(h, "").kind == Redirect::Mismatch, "wrong or empty expected state: Mismatch");
    CHECK(parseRedirect("GET /thunder-oauth?code=x HTTP/1.1\r\n\r\n", "abc").kind == Redirect::Mismatch, "no state: Mismatch");
    r = parseRedirect("GET /thunder-oauth?error=access_denied&state=abc HTTP/1.1\r\n\r\n", "abc"); CHECK(r.kind == Redirect::Error && r.error == "access_denied", "Google's error with the right state");
    CHECK(parseRedirect("GET /thunder-oauth?error=access_denied&state=zzz HTTP/1.1\r\n\r\n", "abc").kind == Redirect::Mismatch, "an error with the wrong state is ignored");
    CHECK(parseRedirect("GET /favicon.ico HTTP/1.1\r\n\r\n", "abc").kind == Redirect::NotCallback && parseRedirect("POST /thunder-oauth?state=abc&code=1 HTTP/1.1\r\n\r\n", "abc").kind == Redirect::NotCallback && parseRedirect("garbage", "abc").kind == Redirect::NotCallback, "other paths, methods, garbage: NotCallback");
    CHECK(parseRedirect("GET /thunder-oauth-x?state=abc&code=1 HTTP/1.1\r\n\r\n", "abc").kind == Redirect::NotCallback, "the path must match exactly");
    CHECK(parseRedirect("GET /thunder-oauth?state=abc HTTP/1.1\r\n\r\n", "abc").kind == Redirect::Mismatch, "right state but neither code nor error: not a result"); }
  // the token exchange
  { const std::string b = tokenRequestBody("cid", "sec ret", "4/0A", "VER", "http://127.0.0.1:1/thunder-oauth");
    CHECK(b == "grant_type=authorization_code&client_id=cid&client_secret=sec%20ret&code=4%2F0A&code_verifier=VER&redirect_uri=http%3A%2F%2F127.0.0.1%3A1%2Fthunder-oauth", "token request body");
    CHECK(tokenRequestBody("cid", "", "c", "v", "r").find("client_secret") == std::string::npos, "no secret configured: none sent");
    Token t = parseTokenResponse("{\"access_token\":\"ya29.x\",\"expires_in\":3599,\"scope\":\"s\",\"token_type\":\"Bearer\"}");
    CHECK(t.ok && t.accessToken == "ya29.x" && t.expiresIn == 3599 && tokenPushJson(t) == "{\"access_token\":\"ya29.x\",\"expires_in\":3599}", "token response parsed, push value");
    t = parseTokenResponse("{\"access_token\":\"t\"}"); CHECK(t.ok && t.expiresIn == 3600, "missing expires_in: 3600");
    t = parseTokenResponse("{\"error\":\"invalid_grant\",\"error_description\":\"Bad Request\"}"); CHECK(!t.ok && t.error == "invalid_grant" && tokenPushJson(t) == "{\"error\":\"invalid_grant\"}", "Google's error");
    t = parseTokenResponse("<html>"); CHECK(!t.ok && t.error == "bad_token_response", "not JSON"); t = parseTokenResponse("{}"); CHECK(!t.ok && t.error == "no_access_token", "no token"); }

#if !defined(_WIN32)
  // the listener: ignores a favicon request and a bad state, ends on the real redirect, answers each
  { LoopbackListener ls; CHECK(ls.open() && ls.port() > 0, "listener opens on a port");
    std::atomic<bool> cancel{false}; std::string a1, a2, a3; bool served = false;
    std::thread th([&] { served = ls.serve(5000, cancel, [](const std::string& head, int* st, std::string* html) { const Redirect r = parseRedirect(head, "S"); if (r.kind != Redirect::Code) { *st = 404; *html = "no"; return false; } *st = 200; *html = "done"; return true; }); });
    a1 = browserGet(ls.port(), "/favicon.ico"); a2 = browserGet(ls.port(), "/thunder-oauth?code=c&state=bad"); a3 = browserGet(ls.port(), "/thunder-oauth?code=c&state=S");
    th.join();
    CHECK(served && a1.find("404") != std::string::npos && a2.find("404") != std::string::npos && a3.find("200 OK") != std::string::npos && a3.find("\r\n\r\ndone") != std::string::npos && a3.find("Connection: close") != std::string::npos, "listener: stray requests answered and ignored, the redirect ends it"); }
  { LoopbackListener ls; ls.open(); std::atomic<bool> cancel{false}; const auto t0 = std::chrono::steady_clock::now();
    CHECK(!ls.serve(300, cancel, [](const std::string&, int*, std::string*) { return true; }) && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(3), "listener: times out");
    std::thread th([&] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); cancel = true; });
    const auto t1 = std::chrono::steady_clock::now(); CHECK(!ls.serve(30000, cancel, [](const std::string&, int*, std::string*) { return true; }) && std::chrono::steady_clock::now() - t1 < std::chrono::seconds(3), "listener: cancel ends it quickly"); th.join(); }
  { LoopbackListener ls; ls.open(); std::atomic<bool> cancel{false}; bool served = false;   // a client that only sends junk without the blank line is dropped, the listener lives on
    std::thread th([&] { served = ls.serve(5000, cancel, [](const std::string& head, int* st, std::string* html) { *st = 200; *html = "ok"; return parseRedirect(head, "S").kind == Redirect::Code; }); });
    const std::string r = browserGet(ls.port(), "/thunder-oauth?code=c&state=S"); th.join(); CHECK(served && r.find("200 OK") != std::string::npos, "listener: a normal request after startup"); }

  // the whole flow through DriveAuth: the "browser" is the openBrowser hook (connects while start() is still on the caller's thread: the listener already queues it)
  struct Flow { std::mutex m; std::string authUrl, form, tokenJson, browserAnswer, postUrl; bool postOk = true; std::string postBody; std::string cb; };
  auto run = [](std::shared_ptr<Flow> fp, DriveAuth::Config cfg, const std::string& callbackQuery /* "" = the real code + state; "ERR" = Google's access_denied with the real state */) {
    Flow& f = *fp;
    DriveAuth::Hooks h;
    h.openBrowser = [fp, callbackQuery](const std::string& url) {
      Flow& f = *fp;
      { std::lock_guard<std::mutex> g(f.m); f.authUrl = url; }
      const std::string redir = param(url, "redirect_uri"); const int port = std::stoi(redir.substr(redir.rfind(':') + 1, redir.find('/', 8) - redir.rfind(':') - 1));
      std::thread([fp, port, callbackQuery, url] { Flow& f = *fp; const std::string st = urlEncode(param(url, "state")); std::string q = callbackQuery.empty() ? "code=AUTHCODE&state=" + st : callbackQuery == "ERR" ? "error=access_denied&state=" + st : callbackQuery; std::string ans = browserGet(port, std::string(kCallbackPath) + "?" + q); std::lock_guard<std::mutex> g(f.m); f.browserAnswer = ans; }).detach();
      return true; };
    h.httpPostForm = [fp](const std::string& url, const std::string& form, std::string* body) { Flow& f = *fp; std::lock_guard<std::mutex> g(f.m); f.postUrl = url; f.form = form; if (!f.postOk) return false; *body = f.postBody; return true; };
    h.result = [fp](const std::string& j) { Flow& f = *fp; std::lock_guard<std::mutex> g(f.m); f.tokenJson = j; };
    return std::make_unique<DriveAuth>(cfg, h); };
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; f.postBody = "{\"access_token\":\"ya29.tok\",\"expires_in\":3599}";
    auto d = run(fp, {"cid.apps.googleusercontent.com", "sec"}, ""); CHECK(d->start().empty(), "start: opened the browser");
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(f.m); return !f.tokenJson.empty(); }), "flow: a result arrives");
    std::lock_guard<std::mutex> g(f.m);
    const std::string ver = param(f.form, "code_verifier");
    CHECK(f.tokenJson == "{\"access_token\":\"ya29.tok\",\"expires_in\":3599}", "flow: the token is pushed");
    CHECK(f.postUrl == kTokenEndpoint && param(f.form, "code") == "AUTHCODE" && param(f.form, "client_id") == "cid.apps.googleusercontent.com" && param(f.form, "client_secret") == "sec" && param(f.form, "redirect_uri") == param(f.authUrl, "redirect_uri"), "flow: the exchange carries the code, client and the same redirect_uri");
    CHECK(ver.size() == 43 && base64url(sha256(ver)) == param(f.authUrl, "code_challenge"), "flow: the verifier sent in the exchange matches the challenge in the auth URL");
    CHECK(f.browserAnswer.find("200 OK") != std::string::npos && f.browserAnswer.find("close this tab") != std::string::npos, "flow: the browser tab is told it may close"); }
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; auto d = run(fp, {"cid", ""}, "ERR"); d->start();
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(f.m); return !f.tokenJson.empty(); }) && f.tokenJson == "{\"error\":\"access_denied\"}" && f.form.empty(), "flow: the person said no: access_denied, no exchange"); }
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; f.postBody = "{\"error\":\"invalid_grant\"}"; auto d = run(fp, {"cid", ""}, ""); d->start();
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(f.m); return !f.tokenJson.empty(); }) && f.tokenJson == "{\"error\":\"invalid_grant\"}", "flow: Google's token error is pushed"); }
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; f.postOk = false; auto d = run(fp, {"cid", ""}, ""); d->start();
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(f.m); return !f.tokenJson.empty(); }) && f.tokenJson == "{\"error\":\"token_request_failed\"}", "flow: no HTTP answer: token_request_failed"); }
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; auto d = run(fp, {"cid", ""}, "code=x&state=wrong"); d->start();   // a wrong state never reaches the token endpoint; the sign-in stays open until cancelled, with no result
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(f.m); return !f.browserAnswer.empty(); }) && f.browserAnswer.find("400") != std::string::npos, "flow: a wrong state is refused (400)");
    d->cancel(); std::lock_guard<std::mutex> g(f.m); CHECK(f.tokenJson.empty() && f.form.empty(), "flow: cancelled: no result, no exchange"); }
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; auto d = run(fp, {"cid", "", 300}, "code=x&state=wrong"); d->start();   // timeout
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(f.m); return !f.tokenJson.empty(); }) && f.tokenJson == "{\"error\":\"timed_out\"}", "flow: timed_out"); }
  { auto fp = std::make_shared<Flow>(); Flow& f = *fp; auto d = run(fp, {"cid", ""}, "code=x&state=wrong"); d->start(); std::string first; { std::lock_guard<std::mutex> g(f.m); first = f.authUrl; }
    d->start(); std::string second; { std::lock_guard<std::mutex> g(f.m); second = f.authUrl; }
    CHECK(first != second && param(first, "state") != param(second, "state"), "a second start() makes a new state (the first is cancelled)"); d.reset(); }
#endif
  { DriveAuth::Hooks h; h.openBrowser = [](const std::string&) { return true; }; h.httpPostForm = [](const std::string&, const std::string&, std::string*) { return true; }; h.result = [](const std::string&) {};
    DriveAuth d({"", ""}, h); CHECK(!d.configured() && d.start() == "not_configured", "no client ID: not_configured");
    DriveAuth e({"cid", ""}, [] { DriveAuth::Hooks x; x.openBrowser = [](const std::string&) { return false; }; x.httpPostForm = [](const std::string&, const std::string&, std::string*) { return true; }; x.result = [](const std::string&) {}; return x; }());
    CHECK(e.start() == "browser_failed", "the browser would not open: browser_failed"); }
  { Plat p; std::vector<std::string> out; std::mutex om;
    DesktopApi::Config c; DesktopApi off(&p, [&](const std::string& j) { std::lock_guard<std::mutex> g(om); out.push_back(j); }, c);
    CHECK(off.initJson().find("\"drive\":{\"auth\":false}") != std::string::npos, "no client ID: initJson drive.auth false");
    off.handle("{\"ch\":\"thunder:drive-signin\",\"id\":1,\"a\":[]}");
    { std::lock_guard<std::mutex> g(om); CHECK(out.size() == 1 && out[0] == "{\"t\":\"dreply\",\"id\":1,\"v\":{\"error\":\"not_configured\"}}", "drive-signin without a client: {error:not_configured}"); } }
#if !defined(_WIN32)
  { Plat p; std::vector<std::string> out; std::mutex om;
    DesktopApi::Config c; c.driveClientId = "cid"; c.driveClientSecret = "sec"; DesktopApi on(&p, [&](const std::string& j) { std::lock_guard<std::mutex> g(om); out.push_back(j); }, c);
    CHECK(on.initJson().find("\"drive\":{\"auth\":true}") != std::string::npos, "client ID set: initJson drive.auth true");
    on.handle("{\"ch\":\"thunder:drive-signin\",\"id\":7,\"a\":[]}");
    std::string url; { std::lock_guard<std::mutex> g(p.m); url = p.opened; }
    CHECK(url.rfind(kAuthPrefix, 0) == 0, "drive-signin opened Google's consent page through the platform");
    const std::string redir = param(url, "redirect_uri"); const int port = std::stoi(redir.substr(redir.rfind(':') + 1, redir.find('/', 8) - redir.rfind(':') - 1));
    const std::string ans = browserGet(port, std::string(kCallbackPath) + "?code=C&state=" + urlEncode(param(url, "state")));
    CHECK(ans.find("200 OK") != std::string::npos, "the redirect is answered");
    CHECK(waitFor([&] { std::lock_guard<std::mutex> g(om); return out.size() >= 2; }), "the token push arrives");
    std::lock_guard<std::mutex> g(om);
    CHECK(out.size() == 2 && out[0] == "{\"t\":\"dreply\",\"id\":7,\"v\":{\"ok\":true}}" && out[1] == "{\"t\":\"dpush\",\"ch\":\"thunder:drive-token\",\"v\":{\"access_token\":\"T\",\"expires_in\":60}}", "reply {ok:true}, then the push thunder:drive-token"); }
#endif
  DONE("drive_auth");
}
