// n1/desktop-drive-oauth (PARITY-AUDIT 11, Drive sign-in): Google Drive sign-in for the desktop shells, the "installed app" OAuth flow (RFC 8252 + RFC 7636 PKCE):
//   the system browser opens Google's consent page; Google redirects to http://127.0.0.1:<port>/thunder-oauth on a listener this module owns for the one sign-in; the code is exchanged for an access token
//   at https://oauth2.googleapis.com/token (an HTTPS POST done by the OS through IPlatform::httpPostForm: WinHTTP / NSURLSession); the token goes to the page as the push `thunder:drive-token`.
// Why not the GIS popup in a child web view: Google refuses OAuth in embedded web views (WebView2 / WKWebView: "disallowed_useragent"), and a popup the shell sends to the system browser has no
// `window.opener` link back to the page, so GIS reports popup_failed_to_open (the PARITY-AUDIT row). Native OAuth in the system browser is the path Google documents for desktop apps.
// Pure parts (PKCE, URLs, parsing) are tested on Linux (tests/test_drive_auth.cpp); the loopback listener uses BSD sockets / Winsock; the HTTPS and the browser come from IPlatform.
#ifndef TPD_DRIVE_AUTH_H
#define TPD_DRIVE_AUTH_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace tpd {
namespace driveauth {

constexpr const char* kAuthEndpoint = "https://accounts.google.com/o/oauth2/v2/auth";
constexpr const char* kAuthPrefix = "https://accounts.google.com/o/oauth2/";    // the only pages the shell opens for sign-in
constexpr const char* kTokenEndpoint = "https://oauth2.googleapis.com/token";   // the only URL the shell POSTs to
constexpr const char* kScope = "https://www.googleapis.com/auth/drive";          // the page's DRIVE_SCOPES (index.html): keep the two equal
constexpr const char* kCallbackPath = "/thunder-oauth";

std::string sha256(const std::string& data);                    // 32 raw bytes
std::string base64url(const std::string& bytes);                // RFC 4648 section 5, no padding
std::string randomBytes(size_t n);                              // the OS entropy (std::random_device)
std::string urlEncode(const std::string& s);                    // RFC 3986 unreserved kept, the rest %XX
std::string urlDecode(const std::string& s, bool plusIsSpace = true);

struct Pkce { std::string verifier, challenge; };               // challenge = base64url(sha256(verifier)), method S256
Pkce pkceFrom(const std::string& randomBytes32);                // verifier = base64url(bytes) (32 bytes -> 43 chars); deterministic, for the tests
std::string buildAuthUrl(const std::string& clientId, const std::string& redirectUri, const std::string& challenge, const std::string& state);

struct Redirect {
  enum Kind { NotCallback, Mismatch, Code, Error } kind = NotCallback;   // NotCallback: another path (favicon ...); Mismatch: no / wrong state (ignored: a stray request must not end the sign-in); Code; Error: Google said no (access_denied ...)
  std::string code, error;
};
// The head of the browser's request ("GET /thunder-oauth?code=..&state=.. HTTP/1.1 ...").
Redirect parseRedirect(const std::string& requestHead, const std::string& expectedState);

std::string tokenRequestBody(const std::string& clientId, const std::string& clientSecret, const std::string& code, const std::string& verifier, const std::string& redirectUri);
struct Token { bool ok = false; std::string accessToken, error; int64_t expiresIn = 0; };
Token parseTokenResponse(const std::string& json);
std::string tokenPushJson(const Token& t);                      // {"access_token":..,"expires_in":N} or {"error":".."}

// One loopback listener on 127.0.0.1 (an OS-chosen port), alive for one sign-in.
class LoopbackListener {
 public:
  LoopbackListener();
  ~LoopbackListener();
  bool open();                                                  // false: no socket / bind / listen
  int port() const { return port_; }
  // Serves requests until `handler` returns true (the sign-in is decided), `timeoutMs` pass, or `cancel` is set. The handler gets each request's head and fills the HTTP status and the HTML body to answer with.
  // Returns true when the handler ended it.
  bool serve(int timeoutMs, const std::atomic<bool>& cancel, const std::function<bool(const std::string& head, int* status, std::string* html)>& handler);
 private:
  intptr_t fd_ = -1; int port_ = 0;
};

}  // namespace driveauth

class DriveAuth {
 public:
  struct Config { std::string clientId, clientSecret; int timeoutMs = 180000; };
  struct Hooks {
    std::function<bool(const std::string& url)> openBrowser;                                                          // UI thread (start()); false = could not
    std::function<bool(const std::string& url, const std::string& form, std::string* body)> httpPostForm;           // worker thread; true = an HTTP answer arrived (any status), body filled
    std::function<void(const std::string& tokenJson)> result;                                                         // worker thread: the push value (tokenPushJson)
  };
  DriveAuth(Config cfg, Hooks hooks);
  ~DriveAuth();                                                   // cancels and joins (a token exchange in flight ends within the platform's HTTP timeout)
  bool configured() const { return !cfg_.clientId.empty(); }
  // UI thread. Starts a sign-in (a running one is cancelled without a result). Returns "" when the browser was opened and the answer will come through hooks.result, else why not.
  std::string start();
  void cancel();
 private:
  Config cfg_; Hooks hooks_;
  std::atomic<bool> cancel_{false};
  std::thread th_;
};

}  // namespace tpd
#endif
