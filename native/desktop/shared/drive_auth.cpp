#include "drive_auth.h"

#include <chrono>
#include <cstring>
#include <random>
#include <utility>
#include <vector>

#include "rt/json.h"
#include "text_util.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace tpd {
namespace driveauth {

// ---- SHA-256 (FIPS 180-4)
namespace {
const uint32_t K[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
void block(uint32_t h[8], const unsigned char* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) | ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
  for (int i = 16; i < 64; i++) {
    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; i++) {
    const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25), ch = (e & f) ^ (~e & g), t1 = hh + S1 + ch + K[i] + w[i];
    const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22), mj = (a & b) ^ (a & c) ^ (b & c), t2 = S0 + mj;
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}
}  // namespace

std::string sha256(const std::string& data) {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::string m = data;
  const uint64_t bits = (uint64_t)data.size() * 8;
  m.push_back((char)0x80);
  while (m.size() % 64 != 56) m.push_back('\0');
  for (int i = 7; i >= 0; i--) m.push_back((char)((bits >> (i * 8)) & 0xff));
  for (size_t off = 0; off < m.size(); off += 64) block(h, (const unsigned char*)m.data() + off);
  std::string out(32, '\0');
  for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) out[(size_t)i * 4 + (size_t)j] = (char)((h[i] >> (24 - j * 8)) & 0xff);
  return out;
}

std::string base64url(const std::string& s) {
  static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string o; size_t i = 0;
  for (; i + 2 < s.size(); i += 3) {
    const uint32_t v = ((uint32_t)(unsigned char)s[i] << 16) | ((uint32_t)(unsigned char)s[i + 1] << 8) | (uint32_t)(unsigned char)s[i + 2];
    o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += T[v & 63];
  }
  if (i + 1 == s.size()) { const uint32_t v = (uint32_t)(unsigned char)s[i] << 16; o += T[v >> 18]; o += T[(v >> 12) & 63]; }
  else if (i + 2 == s.size()) { const uint32_t v = ((uint32_t)(unsigned char)s[i] << 16) | ((uint32_t)(unsigned char)s[i + 1] << 8); o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; }
  return o;
}

std::string randomBytes(size_t n) {
  std::random_device rd; std::string o;
  while (o.size() < n) { const uint32_t v = rd(); for (int j = 0; j < 4 && o.size() < n; j++) o.push_back((char)((v >> (j * 8)) & 0xff)); }
  return o;
}

std::string urlEncode(const std::string& s) {
  static const char* H = "0123456789ABCDEF"; std::string o;
  for (unsigned char c : s) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') o += (char)c;
    else { o += '%'; o += H[c >> 4]; o += H[c & 15]; }
  }
  return o;
}
std::string urlDecode(const std::string& s, bool plus) {
  auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) { o += (char)(hex(s[i + 1]) * 16 + hex(s[i + 2])); i += 2; }
    else if (s[i] == '+' && plus) o += ' ';
    else o += s[i];
  }
  return o;
}

Pkce pkceFrom(const std::string& bytes) { Pkce p; p.verifier = base64url(bytes); p.challenge = base64url(sha256(p.verifier)); return p; }

std::string buildAuthUrl(const std::string& clientId, const std::string& redirectUri, const std::string& challenge, const std::string& state) {
  return std::string(kAuthEndpoint) + "?response_type=code&client_id=" + urlEncode(clientId) + "&redirect_uri=" + urlEncode(redirectUri) + "&scope=" + urlEncode(kScope) +
         "&code_challenge=" + urlEncode(challenge) + "&code_challenge_method=S256&state=" + urlEncode(state);
}

Redirect parseRedirect(const std::string& head, const std::string& expectedState) {
  Redirect r;
  const size_t sp1 = head.find(' ');
  if (head.compare(0, 4, "GET ") != 0 || sp1 == std::string::npos) return r;
  size_t sp2 = head.find(' ', sp1 + 1), eol = head.find("\r\n");
  if (sp2 == std::string::npos || (eol != std::string::npos && sp2 > eol)) return r;
  const std::string target = head.substr(sp1 + 1, sp2 - sp1 - 1);
  const size_t q = target.find('?');
  if (target.substr(0, q) != kCallbackPath) return r;
  std::string state, code, error;
  if (q != std::string::npos) {
    const std::string qs = target.substr(q + 1);
    size_t i = 0;
    while (i <= qs.size()) {
      size_t amp = qs.find('&', i); if (amp == std::string::npos) amp = qs.size();
      const std::string kv = qs.substr(i, amp - i); const size_t eq = kv.find('=');
      const std::string k = urlDecode(kv.substr(0, eq)), v = eq == std::string::npos ? "" : urlDecode(kv.substr(eq + 1));
      if (k == "state") state = v; else if (k == "code") code = v; else if (k == "error") error = v;
      i = amp + 1;
    }
  }
  r.kind = Redirect::Mismatch;
  if (expectedState.empty() || state != expectedState) return r;
  if (!error.empty()) { r.kind = Redirect::Error; r.error = error; }
  else if (!code.empty()) { r.kind = Redirect::Code; r.code = code; }
  return r;
}

std::string tokenRequestBody(const std::string& id, const std::string& secret, const std::string& code, const std::string& verifier, const std::string& redirectUri) {
  std::string b = "grant_type=authorization_code&client_id=" + urlEncode(id);
  if (!secret.empty()) b += "&client_secret=" + urlEncode(secret);   // Google's Desktop-app clients have one (not confidential, per Google's installed-app docs) and the token endpoint asks for it
  b += "&code=" + urlEncode(code) + "&code_verifier=" + urlEncode(verifier) + "&redirect_uri=" + urlEncode(redirectUri);
  return b;
}

Token parseTokenResponse(const std::string& json) {
  Token t;
  thunder::JsonDoc d;
  if (!d.parse(json) || !d.root().isObj()) { t.error = "bad_token_response"; return t; }
  const thunder::Json j = d.root();
  const std::string tok(j.str("access_token"));
  if (!tok.empty()) { t.ok = true; t.accessToken = tok; const double e = j.num("expires_in", 3600); t.expiresIn = e >= 1 && e < 86400 * 2 ? (int64_t)e : 3600; return t; }
  t.error = std::string(j.str("error")); if (t.error.empty()) t.error = "no_access_token";
  return t;
}

std::string tokenPushJson(const Token& t) {
  if (t.ok) return "{\"access_token\":" + jsonQuote(t.accessToken) + ",\"expires_in\":" + std::to_string((long long)t.expiresIn) + "}";
  return "{\"error\":" + jsonQuote(t.error.empty() ? std::string("sign_in_failed") : t.error) + "}";
}

// ---- the loopback listener
#if defined(_WIN32)
typedef SOCKET sock_t;
static const sock_t kBad = INVALID_SOCKET;
static void closeSock(sock_t s) { closesocket(s); }
static void wsaOnce() { static const bool ok = [] { WSADATA w; return WSAStartup(MAKEWORD(2, 2), &w) == 0; }(); (void)ok; }
#else
typedef int sock_t;
static const sock_t kBad = -1;
static void closeSock(sock_t s) { ::close(s); }
static void wsaOnce() {}
#endif

LoopbackListener::LoopbackListener() {}
LoopbackListener::~LoopbackListener() { if (fd_ != -1) closeSock((sock_t)fd_); }

bool LoopbackListener::open() {
  wsaOnce();
  sock_t s = ::socket(AF_INET, SOCK_STREAM, 0);
  if (s == kBad) return false;
  sockaddr_in a; std::memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = 0; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1 only, never the network
  if (::bind(s, (sockaddr*)&a, sizeof a) != 0 || ::listen(s, 4) != 0) { closeSock(s); return false; }
  sockaddr_in b; std::memset(&b, 0, sizeof b);
#if defined(_WIN32)
  int bl = (int)sizeof b;
#else
  socklen_t bl = sizeof b;
#endif
  if (::getsockname(s, (sockaddr*)&b, &bl) != 0) { closeSock(s); return false; }
  port_ = (int)ntohs(b.sin_port); fd_ = (intptr_t)s;
  return port_ > 0;
}

namespace {
bool waitReadable(sock_t s, int ms) {
  fd_set f; FD_ZERO(&f); FD_SET(s, &f);
  timeval tv; tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
  return ::select((int)s + 1, &f, nullptr, nullptr, &tv) > 0;
}
void sendAll(sock_t c, const std::string& d) {
  size_t off = 0;
  for (int spins = 0; off < d.size() && spins < 200; spins++) {
    const int n = (int)::send(c, d.data() + off, (int)(d.size() - off), 0);
    if (n <= 0) break;
    off += (size_t)n;
  }
}
}  // namespace

bool LoopbackListener::serve(int timeoutMs, const std::atomic<bool>& cancel, const std::function<bool(const std::string&, int*, std::string*)>& handler) {
  if (fd_ == -1) return false;
  const sock_t ls = (sock_t)fd_;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (!cancel.load() && std::chrono::steady_clock::now() < deadline) {
    if (!waitReadable(ls, 100)) continue;
    sock_t c = ::accept(ls, nullptr, nullptr);
    if (c == kBad) continue;
    std::string head;   // read until the blank line; a client that stalls for 1.5 s or sends over 8 KiB is dropped
    while (head.size() < 8192 && head.find("\r\n\r\n") == std::string::npos && waitReadable(c, 1500)) {
      char buf[1024]; const int n = (int)::recv(c, buf, sizeof buf, 0);
      if (n <= 0) break;
      head.append(buf, (size_t)n);
    }
    int status = 404; std::string html = "Not found";
    const bool done = head.find("\r\n") != std::string::npos && handler(head, &status, &html);
    if (head.find("\r\n") == std::string::npos) { status = 400; html = "Bad request"; }
    const char* text = status == 200 ? "OK" : status == 400 ? "Bad Request" : "Not Found";
    sendAll(c, "HTTP/1.1 " + std::to_string(status) + " " + text + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(html.size()) +
                   "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + html);
    closeSock(c);
    if (done) return true;
  }
  return false;
}

}  // namespace driveauth

// ---- DriveAuth
namespace {
std::string pageFor(const std::string& title, const std::string& line) {
  return "<!doctype html><meta charset=utf-8><title>Thunder Plus</title><body style=\"font:16px system-ui,sans-serif;background:#111;color:#eee;display:flex;align-items:center;justify-content:center;height:100vh;margin:0\">"
         "<div style=\"text-align:center\"><h2>" + title + "</h2><p>" + line + "</p></div>";
}
}  // namespace

DriveAuth::DriveAuth(Config cfg, Hooks hooks) : cfg_(std::move(cfg)), hooks_(std::move(hooks)) {}
DriveAuth::~DriveAuth() { cancel(); }

void DriveAuth::cancel() {
  cancel_ = true;
  if (th_.joinable()) th_.join();
}

std::string DriveAuth::start() {
  using namespace driveauth;
  if (!configured()) return "not_configured";
  if (!hooks_.openBrowser || !hooks_.httpPostForm || !hooks_.result) return "unsupported";
  cancel();   // a sign-in still waiting is replaced, without a result (the page asked again)
  cancel_ = false;
  auto ls = std::make_shared<LoopbackListener>();
  if (!ls->open()) return "listen_failed";
  const Pkce pk = pkceFrom(randomBytes(32));
  const std::string state = base64url(randomBytes(16));
  const std::string redirect = "http://127.0.0.1:" + std::to_string(ls->port()) + kCallbackPath;
  if (!hooks_.openBrowser(buildAuthUrl(cfg_.clientId, redirect, pk.challenge, state))) return "browser_failed";
  const Config cfg = cfg_; const Hooks hk = hooks_;
  th_ = std::thread([this, ls, pk, state, redirect, cfg, hk] {
    Redirect got;
    const bool done = ls->serve(cfg.timeoutMs, cancel_, [&](const std::string& head, int* status, std::string* html) {
      const Redirect r = parseRedirect(head, state);
      if (r.kind == Redirect::NotCallback) { *status = 404; *html = "Not found"; return false; }
      if (r.kind == Redirect::Mismatch) { *status = 400; *html = "Bad request"; return false; }
      got = r; *status = 200;
      *html = r.kind == Redirect::Code ? pageFor("Signed in", "You can close this tab and go back to Thunder Plus.") : pageFor("Sign-in was not completed", "You can close this tab and try again in Thunder Plus.");
      return true;
    });
    if (cancel_) return;   // cancelled (a new sign-in, or the app is closing): no result
    Token t;
    if (!done) t.error = "timed_out";
    else if (got.kind == Redirect::Error) t.error = got.error;
    else {
      std::string body;
      if (!hk.httpPostForm(kTokenEndpoint, tokenRequestBody(cfg.clientId, cfg.clientSecret, got.code, pk.verifier, redirect), &body)) t.error = "token_request_failed";
      else t = parseTokenResponse(body);
    }
    if (!cancel_) hk.result(tokenPushJson(t));
  });
  return "";
}

}  // namespace tpd
