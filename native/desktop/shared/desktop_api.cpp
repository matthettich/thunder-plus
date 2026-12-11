#include "desktop_api.h"

#include <cctype>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <string_view>
#include <system_error>

#include "rt/json.h"
#include "launch_args.h"
#include "text_util.h"

namespace fs = std::filesystem;

namespace tpd {

const Channel kChannels[kChannelCount] = {
  {"thunder:file-open", Channel::Handle}, {"thunder:file-read", Channel::Handle}, {"thunder:file-save", Channel::Handle}, {"thunder:file-saveas", Channel::Handle},
  {"thunder:out-pick", Channel::Handle}, {"thunder:out-write", Channel::Handle}, {"thunder:out-show", Channel::Handle},
  {"thunder:link-enable", Channel::Handle}, {"thunder:link-sync", Channel::Handle}, {"thunder:link-tempo", Channel::Handle}, {"thunder:link-start", Channel::Handle},
  {"thunder:link-stop", Channel::Handle}, {"thunder:link-now", Channel::Handle},
  {"thunder:io-start", Channel::Handle}, {"thunder:io-mic", Channel::Handle}, {"thunder:natural-scroll", Channel::Handle},
  {"thunder:upd-state", Channel::Handle}, {"thunder:upd-check", Channel::Handle}, {"thunder:upd-act", Channel::Handle},
  {"thunder:page-ready", Channel::Send}, {"thunder:close-ack", Channel::Send}, {"thunder:close-reply", Channel::Send}, {"thunder:playing", Channel::Send}, {"thunder:reload", Channel::Send},
  {"thunder:link-avail", Channel::SendSync},
  {"thunder:close-ask", Channel::Push}, {"thunder:open-path", Channel::Push}, {"thunder:link-state", Channel::Push}, {"thunder:link-time", Channel::Push}, {"thunder:upd", Channel::Push},
  {"thunder:io-port", Channel::Push}};
const Channel kExtraChannels[kExtraChannelCount] = {{"thunder:power", Channel::Push}, {"thunder:drive-signin", Channel::Handle}, {"thunder:drive-token", Channel::Push}};

namespace {
fs::path u8(const std::string& s) { return fs::u8path(s); }
std::string lowerExt(const std::string& p) { const size_t d = p.find_last_of('.'); std::string e = d == std::string::npos ? "" : p.substr(d + 1); for (auto& c : e) c = (char)std::tolower((unsigned char)c); return e; }
std::string err(const std::string& m) { return "{\"error\":" + jsonQuote(m) + "}"; }
std::string sanitizeName(std::string n) { for (auto& c : n) if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = '_'; return n; }
std::string parentDirIfProj(const std::string& near) {
  if (!DesktopApi::isProj(near)) return "";
  std::error_code ec; const fs::path d = u8(near).parent_path();
  return !d.empty() && fs::exists(d, ec) ? d.u8string() : "";
}
// A path as one comparable key: absolute, normalised, symlinks resolved as far as the path exists (lower-cased on Windows, where the file system is case-insensitive).
std::string pathKey(const std::string& p) {
  try {
    std::error_code ec; fs::path c = fs::weakly_canonical(u8(p), ec);
    std::string k = (ec ? u8(p).lexically_normal() : c).generic_u8string();
#ifdef _WIN32
    for (auto& ch : k) ch = (char)std::tolower((unsigned char)ch);
#endif
    return k;
  } catch (...) { return p; }
}
const size_t kAllowMax = 64;
// What the page's deliver() writes through out-pick / out-write: renders (.wav), kits of pad renders (.zip), MIDI (.mid), and the page's JSON / text exports (kit .json, presets .json, chains .json,
// "project (before Thunder import).json", thunder-unreadable-song.json, thunder-playback-report.txt, and a .thunder when Share falls back to a save). The Electron app took only wav / zip / mid, so every JSON or
// text export there and in the first native shells answered "cancelled" without a dialog (overnight 1 Dec). The S-1 rule is unchanged: only a path the person picked in this Save dialog is written.
const char* outFilter(const std::string& ext) {
  if (ext == "wav") return "WAV audio";
  if (ext == "zip") return "Zip archive";
  if (ext == "mid") return "MIDI file";
  if (ext == "json") return "JSON file";
  if (ext == "txt") return "Text file";
  if (ext == "thunder") return "Thunder Plus project";
  return nullptr;
}
std::string linkNum(double v) { char b[40]; std::snprintf(b, sizeof b, "%.0f", v); return b; }   // a Link time in us: a whole number, exact in a double
std::string argStr(thunder::Json a, size_t i) { thunder::Json v = a.at(i); return v.isStr() ? std::string(v.asStr()) : std::string(); }
}  // namespace

bool DesktopApi::isProj(const std::string& p) { const std::string e = lowerExt(p); return e == "thunder" || e == "json"; }

std::string DesktopApi::readProj(const std::string& p) {
  try {
    if (!isProj(p)) return err("that isn\xe2\x80\x99t a .thunder or .json file");
    std::error_code ec; const bool there = fs::is_regular_file(u8(p), ec);
    if (!there) return err(fs::exists(u8(p), ec) ? "could not read it" : "it isn\xe2\x80\x99t there any more");
    const uintmax_t sz = fs::file_size(u8(p), ec);
    if (!ec && sz > kMaxProjBytes) return err("that file is too large (over 256 MiB)");
    std::ifstream in(u8(p), std::ios::binary);
    if (!in) return err("could not read it");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    text = textAsWebReads(text);   // the text the web app's File.text() gives for the same file (BOM dropped, bad bytes U+FFFD): every build opens the same files
    return "{\"path\":" + jsonQuote(p) + ",\"name\":" + jsonQuote(u8(p).filename().u8string()) + ",\"text\":" + jsonQuote(text) + "}";
  } catch (const std::exception& e) { return err(std::string("could not read it: ") + e.what()); } catch (...) { return err("could not read it"); }
}

// Written next to the file first, then renamed over it, so a crash mid-save never leaves half a project.
static std::string writeProjImpl_(const std::string& p, const std::string& text) {
  if (!DesktopApi::isProj(p)) return err("not a project file");
  if (text.size() > kMaxProjBytes) return err("that project is too large to save (over 256 MiB)");
  const std::string tmp = p + ".saving";
  const std::string bytes = utf8AsWebWrites(text);   // a lone surrogate from the page's JSON is written as U+FFFD, as a browser writes it
  std::error_code ec;
  { std::ofstream o(u8(tmp), std::ios::binary | std::ios::trunc); if (!o) return err("could not write next to the file"); o.write(bytes.data(), (std::streamsize)bytes.size()); o.flush(); if (!o) { o.close(); fs::remove(u8(tmp), ec); return err("write failed"); } }
  fs::rename(u8(tmp), u8(p), ec);
  if (ec) { std::error_code e2; fs::remove(u8(tmp), e2); return err(ec.message()); }
  return "{\"ok\":true,\"path\":" + jsonQuote(p) + "}";
}

// One render file being written: a temp file beside the target, renamed over it on commit. The one-message writeOut and the chunked transfers both go through this, so there is one writer.
struct OutFile {
  std::string path, tmp; std::ofstream f; uint64_t total = 0, next = 0; int64_t lastMs = 0; bool open_ = false;
  ~OutFile() { discard(); }
  std::string begin(const std::string& p, uint64_t bytes, int64_t tid) {   // "" or an error reply
    if (bytes > kMaxOutBytes) return err("that file is too large (over 512 MiB)");
    const std::string e = lowerExt(p);
    if (!outFilter(e)) return err("not a render or export file");
    path = p; total = bytes; tmp = p + ".tpd-" + std::to_string(tid) + ".part";
    f.open(u8(tmp), std::ios::binary | std::ios::trunc);
    if (!f) return err("could not write the file");
    open_ = true; return "";
  }
  std::string append(uint64_t off, const char* d, size_t n) {
    if (!open_) return err("that transfer is closed");
    if (off != next) return err("chunk out of order (expected offset " + std::to_string(next) + ")");
    if (n > total - next) return err("more data than the transfer announced");
    f.write(d, (std::streamsize)n);
    if (!f) return err("write failed");
    next += n; return "";
  }
  std::string commit() {
    if (!open_) return err("that transfer is closed");
    if (next != total) return err("the transfer ended early (" + std::to_string(next) + " of " + std::to_string(total) + " bytes)");
    f.flush(); const bool ok = (bool)f; f.close();
    if (!ok) return err("write failed");
    std::error_code ec; fs::rename(u8(tmp), u8(path), ec);
    if (ec) return err(ec.message());
    open_ = false;
    return "{\"ok\":true,\"path\":" + jsonQuote(path) + ",\"bytes\":" + std::to_string(total) + "}";
  }
  void discard() { if (open_) { f.close(); std::error_code ec; fs::remove(u8(tmp), ec); open_ = false; } }
};

static std::string writeOutImpl_(const std::string& p, const std::string& bytes) {
  OutFile o;
  std::string e = o.begin(p, bytes.size(), 0); if (!e.empty()) return e;
  e = o.append(0, bytes.data(), bytes.size()); if (!e.empty()) return e;   // (the OutFile destructor deletes the temp file on any failure)
  return o.commit();
}

std::string DesktopApi::writeProj(const std::string& p, const std::string& text) {
  try { return writeProjImpl_(p, text); } catch (const std::exception& e) { return err(std::string("could not write: ") + e.what()); } catch (...) { return err("could not write"); }
}
std::string DesktopApi::writeOut(const std::string& p, const std::string& bytes) {
  try { return writeOutImpl_(p, bytes); } catch (const std::exception& e) { return err(std::string("could not write: ") + e.what()); } catch (...) { return err("could not write"); }
}

DesktopApi::DesktopApi(IPlatform* plat, Emit emit, Config cfg) : plat_(plat), emit_(std::move(emit)), cfg_(std::move(cfg)) {
  if (!cfg_.nowMs) cfg_.nowMs = [] { return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  if (!cfg_.allowFile.empty()) {   // the paths picked in earlier runs (S-1: "Open recent" keeps working; nothing the page says can add to this list)
    try {
      std::ifstream in(u8(cfg_.allowFile), std::ios::binary); std::string line;
      while (in && std::getline(in, line)) { while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back(); if (!line.empty()) allowed_.push_back({pathKey(line), line}); }
      while (allowed_.size() > kAllowMax) allowed_.erase(allowed_.begin());
    } catch (...) {}
  }
  UpdateChecker::Hooks h;
  h.httpGet = [plat](const std::string& u, std::string* b) { return plat->httpGet(u, b); };
  h.openUrl = [plat](const std::string& u) { plat->openUrl(u); };
  h.notify = [plat](const std::string& t, const std::string& m) { plat->notify(t, m); };
  h.pushState = [this](const std::string& st) { push("thunder:upd", st); };
  upd_.reset(new UpdateChecker(cfg_.version, std::move(h)));
  if (cfg_.linkBackend) {   // n1/desktop-link: Link's pushes come from the session's poll thread, like the updater's: Emit is thread-safe (the shell batches them)
    std::unique_ptr<ILinkBackend> be = cfg_.linkBackend();
    if (be) link_.reset(new LinkSession(std::move(be), [this](const char* ch, const std::string& v) { push(ch, v); }));
  }
  {   // n1/desktop-drive-oauth: Google Drive sign-in through the system browser (drive_auth.h)
    DriveAuth::Config dc; dc.clientId = cfg_.driveClientId; dc.clientSecret = cfg_.driveClientSecret;
    DriveAuth::Hooks dh;
    dh.openBrowser = [this](const std::string& url) { return url.rfind(driveauth::kAuthPrefix, 0) == 0 && plat_->openAuthUrl(url); };
    dh.httpPostForm = [this](const std::string& url, const std::string& form, std::string* body) { return url == driveauth::kTokenEndpoint && plat_->httpPostForm(url, form, body); };
    dh.result = [this](const std::string& tokenJson) { push("thunder:drive-token", tokenJson); };
    drive_.reset(new DriveAuth(std::move(dc), std::move(dh)));
  }
  if (cfg_.asyncIo) io_ = std::thread([this] { ioLoop(); });
}

DesktopApi::~DesktopApi() { drive_.reset(); link_.reset(); upd_.reset(); stopIo(); abortAllXfers(); }
void DesktopApi::stopIo() {
  { std::lock_guard<std::mutex> g(ioM_); ioStop_ = true; }
  ioCv_.notify_all();
  if (io_.joinable()) io_.join();
}

void DesktopApi::ioLoop() {
  for (;;) {
    std::function<void()> f;
    { std::unique_lock<std::mutex> lk(ioM_); ioCv_.wait(lk, [&] { return !ioQ_.empty() || ioStop_; }); if (ioQ_.empty()) return; f = std::move(ioQ_.front()); ioQ_.pop_front(); ioBusy_ = true; }
    try { f(); } catch (...) {}
    { std::lock_guard<std::mutex> g(ioM_); ioBusy_ = false; }
    ioIdle_.notify_all();
  }
}
void DesktopApi::runIo(std::function<void()> fn) {
  if (!cfg_.asyncIo || ioStop_) { try { fn(); } catch (...) {} return; }
  { std::lock_guard<std::mutex> g(ioM_); ioQ_.push_back(std::move(fn)); }
  ioCv_.notify_one();
}
void DesktopApi::waitIdle() { std::unique_lock<std::mutex> lk(ioM_); ioIdle_.wait(lk, [&] { return ioQ_.empty() && !ioBusy_; }); }

bool DesktopApi::pathAllowed(const std::string& p) const {
  if (p.empty()) return false;
  const std::string k = pathKey(p);
  std::lock_guard<std::mutex> g(allowM_);
  for (auto& a : allowed_) if (a.first == k) return true;
  for (auto& d : cfg_.allowDirs) { std::string dk = pathKey(d); if (!dk.empty() && dk.back() != '/') dk += '/'; if (k.size() > dk.size() && k.compare(0, dk.size(), dk) == 0) return true; }
  return false;
}
void DesktopApi::allowPath(const std::string& p) {
  if (p.empty() || p.find('\n') != std::string::npos || p.find('\r') != std::string::npos) return;
  const std::string k = pathKey(p);
  { std::lock_guard<std::mutex> g(allowM_);
    for (size_t i = 0; i < allowed_.size(); i++) if (allowed_[i].first == k) { allowed_.erase(allowed_.begin() + (long)i); break; }
    allowed_.push_back({k, p}); while (allowed_.size() > kAllowMax) allowed_.erase(allowed_.begin()); }
  saveAllowed();
}
void DesktopApi::saveAllowed() {
  if (cfg_.allowFile.empty()) return;
  std::string all; { std::lock_guard<std::mutex> g(allowM_); for (auto& a : allowed_) all += a.second + "\n"; }
  const std::string file = cfg_.allowFile;
  runIo([file, all] { try { const fs::path f = u8(file); std::error_code ec; fs::create_directories(f.parent_path(), ec); std::ofstream o(f, std::ios::binary | std::ios::trunc); o.write(all.data(), (std::streamsize)all.size()); } catch (...) {} });
}

// ---- render transfers (P1-1). Every call arrives on the IO worker (or inline in tests); tick() / onLoadStart() / the destructor come from other threads: all of it under xferM_.
size_t DesktopApi::openTransfers() const { std::lock_guard<std::mutex> g(xferM_); return xfers_.size(); }
std::string DesktopApi::xferBegin(const std::string& path, uint64_t bytes) {
  std::lock_guard<std::mutex> g(xferM_);
  if ((int)xfers_.size() >= kMaxOutTransfers) return err("too many renders being written at once");
  const int64_t tid = nextTid_++;
  auto x = std::make_shared<OutFile>();
  const std::string e = x->begin(path, bytes, tid); if (!e.empty()) return e;
  x->lastMs = cfg_.nowMs(); xfers_[tid] = x;
  return "{\"ok\":true,\"tid\":" + std::to_string(tid) + "}";
}
std::string DesktopApi::xferChunk(int64_t tid, uint64_t off, const std::string& b64) {
  std::lock_guard<std::mutex> g(xferM_);
  auto it = xfers_.find(tid); if (it == xfers_.end()) return err("no such transfer (it timed out, was aborted, or the page reloaded)");
  std::string bytes;
  std::string e = b64.empty() ? err("no data") : b64.size() / 4 * 3 > kOutChunkBytes + 3 ? err("that chunk is too large") : !base64Decode(b64, &bytes) ? err("no data") : it->second->append(off, bytes.data(), bytes.size());
  if (!e.empty()) { xfers_.erase(it); return e; }   // any fault ends the transfer: the OutFile destructor deletes the temp file
  it->second->lastMs = cfg_.nowMs();
  return "{\"ok\":true}";
}
std::string DesktopApi::xferEnd(int64_t tid) {
  std::lock_guard<std::mutex> g(xferM_);
  auto it = xfers_.find(tid); if (it == xfers_.end()) return err("no such transfer (it timed out, was aborted, or the page reloaded)");
  const std::string r = it->second->commit(); xfers_.erase(it); return r;
}
void DesktopApi::xferAbort(int64_t tid) { std::lock_guard<std::mutex> g(xferM_); xfers_.erase(tid); }
void DesktopApi::abortAllXfers() { std::lock_guard<std::mutex> g(xferM_); xfers_.clear(); }
void DesktopApi::expireXfers() {
  const int64_t now = cfg_.nowMs(); std::lock_guard<std::mutex> g(xferM_);
  for (auto it = xfers_.begin(); it != xfers_.end();) { if (now - it->second->lastMs >= kOutIdleMs) it = xfers_.erase(it); else ++it; }
}

int DesktopApi::droppedPaths(const std::vector<std::string>& paths) {
  std::string arr; int n = 0;
  for (const auto& p : paths) {
    if (n >= 64) break;
    const std::string ok = openablePath(p);
    if (ok.empty()) continue;
    allowPath(ok);
    arr += (n ? "," : "") + jsonQuote(ok); n++;
  }
  if (n) push("thunder:dropped", "[" + arr + "]");
  return n;
}

void DesktopApi::reply(const std::string& id, const std::string& v) { if (id.empty()) return; emit_("{\"t\":\"dreply\",\"id\":" + id + ",\"v\":" + v + "}"); }
void DesktopApi::push(const char* ch, const std::string& v) { emit_(std::string("{\"t\":\"dpush\",\"ch\":\"") + ch + "\",\"v\":" + (v.empty() ? "null" : v) + "}"); }

std::string DesktopApi::initJson() const {
  return "{\"version\":" + jsonQuote(cfg_.version) + (cfg_.sweep ? ",\"sweep\":true" : "") + (link_ ? ",\"link\":{\"available\":true,\"why\":\"\"}," : ",\"link\":{\"available\":false,\"why\":\"Ableton Link is not built into this shell\"},") +
         "\"io\":{\"available\":false}," + std::string("\"drive\":{\"auth\":") + (cfg_.driveClientId.empty() ? "false" : "true") + "}}";
}

bool DesktopApi::handle(const std::string& json) {
  try { return handleImpl(json); }
  catch (...) {   // R-2: nothing escapes to the shell's callback; the page's call still gets an answer
    try { thunder::JsonDoc d; if (d.parse(json) && d.root().isObj()) { thunder::Json idj = d.root().get("id"); int64_t idv; if (idj.isNum() && safeInt(idj.asNum(), &idv)) reply(std::to_string((long long)idv), err("the shell could not handle that call")); } } catch (...) {}
    return false;
  }
}

bool DesktopApi::handleImpl(const std::string& json) {
  thunder::JsonDoc d;
  if (!d.parse(json) || !d.root().isObj()) return false;
  const thunder::Json j = d.root();
  const std::string ch(j.str("ch"));
  thunder::Json idj = j.get("id");
  int64_t idv = 0;   // NAT-019: an id that is not a safe integer is no id (no cast of NaN / inf / 1e30)
  const std::string id = idj.isNum() && safeInt(idj.asNum(), &idv) ? std::to_string((long long)idv) : "";
  const thunder::Json a = j.arr("a");
  const Channel* known = nullptr;
  for (int i = 0; i < kChannelCount; i++) if (ch == kChannels[i].name) known = &kChannels[i];
  if (!known) for (int i = 0; i < kExtraChannelCount; i++) if (ch == kExtraChannels[i].name && kExtraChannels[i].kind == Channel::Handle) known = &kExtraChannels[i];
  if (!known || (known->kind != Channel::Handle && known->kind != Channel::Send)) { if (!id.empty()) emit_("{\"t\":\"dreply\",\"id\":" + id + ",\"err\":" + jsonQuote("unknown channel " + ch) + "}"); return false; }
  auto done = [&](const std::string& v) { if (!id.empty()) reply(id, v); return true; };

  if (known->kind == Channel::Send) {
    if (ch == "thunder:page-ready") { pageReady_ = true; if (!pendingPath_.empty()) { const std::string p = pendingPath_; pendingPath_.clear(); push("thunder:open-path", jsonQuote(p)); } }
    else if (ch == "thunder:close-ack") closeDeadline_ = 0;
    else if (ch == "thunder:close-reply") {
      closeDeadline_ = 0;
      if (!(a.at(0).isBool() && a.at(0).asBool())) { quitting_ = false; return true; }
      closeOk_ = true; const bool q = quitting_; plat_->closeWindow(q);
    }
    else if (ch == "thunder:playing") plat_->setPlaying(a.at(0).isBool() && a.at(0).asBool());
    else if (ch == "thunder:reload") plat_->reloadPage();
    return true;
  }
  // ---- handle ----
  const std::string notPicked = "not allowed: the shell only reads and writes files you chose in a dialog (Open, Save as) or opened with the app";
  auto saved = [this](const std::string& r) { if (r.compare(0, 6, "{\"ok\":") == 0 && cfg_.onSaved) cfg_.onSaved(); };
  if (ch == "thunder:file-open") { const std::string p = plat_->pickOpenFile(""); if (p.empty()) return done("null"); allowPath(p); runIo([this, id, p] { reply(id, readProj(p)); }); return true; }
  if (ch == "thunder:file-read") { const std::string p = argStr(a, 0); if (!pathAllowed(p)) return done(err(notPicked)); runIo([this, id, p] { reply(id, readProj(p)); }); return true; }
  if (ch == "thunder:file-save") {
    const std::string p = argStr(a, 0); thunder::Json t = a.at(1);
    if (!t.isStr()) return done(err("not a project file"));
    if (!pathAllowed(p)) return done(err(notPicked));
    runIo([this, id, p, text = std::string(t.asStr()), saved] { const std::string r = writeProj(p, text); saved(r); reply(id, r); });
    return true;
  }
  if (ch == "thunder:file-saveas") {
    std::string base = sanitizeName(a.at(0).isStr() && !a.at(0).asStr().empty() ? std::string(a.at(0).asStr()) : "Song.thunder");
    std::string dir = parentDirIfProj(argStr(a, 2)); if (dir.empty()) dir = plat_->knownDir("documents");
    std::string p = plat_->pickSaveFile(dir, base, "Thunder Plus project", "thunder");
    if (p.empty()) return done("null");
    if (!isProj(p)) p += ".thunder";
    thunder::Json t = a.at(1);
    if (!t.isStr()) return done(err("not a project file"));
    allowPath(p);   // the person chose it in the Save dialog
    runIo([this, id, p, text = std::string(t.asStr()), saved] { const std::string r = writeProj(p, text); saved(r); reply(id, r); });
    return true;
  }
  if (ch == "thunder:out-pick") {
    const std::string base = sanitizeName(a.at(0).isStr() && !a.at(0).asStr().empty() ? std::string(a.at(0).asStr()) : "Render.wav");
    std::string ext = lowerExt(base); if (ext.empty()) ext = "wav";
    if (!outFilter(ext)) return done("null");
    std::error_code ec; std::string dir;
    if (!lastOut_.empty() && fs::exists(u8(lastOut_), ec)) dir = lastOut_; else { dir = parentDirIfProj(argStr(a, 1)); if (dir.empty()) dir = plat_->knownDir("music"); }
    std::string p = plat_->pickSaveFile(dir, base, outFilter(ext), ext);
    if (p.empty()) return done("null");
    if (lowerExt(p) != ext) p += "." + ext;
    lastOut_ = u8(p).parent_path().u8string();
    allowPath(p);
    return done(jsonQuote(p));
  }
  if (ch == "thunder:out-write") {
    // a[1] = {op:'begin', bytes} -> {ok, tid} | {op:'chunk', tid, o, b64} -> {ok} | {op:'end', tid} -> {ok, path, bytes} | {op:'abort', tid} -> {ok}; or the older one-message {b64}. All write a temp file beside the target and rename it.
    thunder::Json data = a.at(1);
    const std::string p = argStr(a, 0);
    if (!data.isObj()) return done(err("no data"));
    const std::string op(data.str("op"));
    if (op == "chunk" || op == "end" || op == "abort") {
      int64_t tid = 0; if (!safeInt(data.num("tid"), &tid)) return done(err("bad transfer id"));   // NAT-019: range-checked before the cast
      if (op == "abort") { runIo([this, id, tid] { xferAbort(tid); reply(id, "{\"ok\":true}"); }); return true; }
      if (op == "end") { runIo([this, id, tid] { reply(id, xferEnd(tid)); }); return true; }
      const double o = data.num("o"); if (!(o >= 0 && o <= 9007199254740991.0)) return done(err("bad offset"));
      runIo([this, id, tid, off = (uint64_t)o, b64 = std::string(data.str("b64"))] { reply(id, xferChunk(tid, off, b64)); });
      return true;
    }
    if (!pathAllowed(p)) return done(err(notPicked));
    if (op == "begin") {
      if (!data.get("bytes").isNum()) return done(err("bad size"));
      const double n = data.num("bytes"); if (!(n >= 0)) return done(err("bad size"));
      if (n > (double)kMaxOutBytes) return done(err("that file is too large (over 512 MiB)"));
      runIo([this, id, p, bytes = (uint64_t)n] { reply(id, xferBegin(p, bytes)); });
      return true;
    }
    const std::string_view b64v = data.str("b64");
    if (b64v.size() / 4 * 3 > kMaxOutBytes + 3) return done(err("that file is too large (over 512 MiB)"));
    runIo([this, id, p, b64 = std::string(b64v)] { std::string bytes; if (!base64Decode(b64, &bytes)) { reply(id, err("no data")); return; } reply(id, writeOut(p, bytes)); });
    return true;
  }
  if (ch == "thunder:out-show") { const std::string p = argStr(a, 0); std::error_code ec; if (!p.empty() && fs::exists(u8(p), ec)) plat_->showInFolder(p); return done("true"); }
  // n1/desktop-link: Ableton Link (link_session.h). The same answers as electron/main.js: enable -> whether Link is on, sync / tempo / stop -> bool, start -> the Link time used (us), now -> Link's clock (us). No backend: false / 0.
  if (ch == "thunder:link-enable") return done(link_ && link_->enable(a.at(0).isBool() && a.at(0).asBool(), a.at(1).isNum() ? a.at(1).asNum() : 0) ? "true" : "false");
  if (ch == "thunder:link-sync") return done(link_ && link_->sync(a.at(0).isBool() && a.at(0).asBool()) ? "true" : "false");
  if (ch == "thunder:link-tempo") return done(link_ && a.at(0).isNum() && link_->setTempo(a.at(0).asNum()) ? "true" : "false");
  if (ch == "thunder:link-stop") return done(link_ && link_->stop() ? "true" : "false");
  if (ch == "thunder:link-start") { if (!link_) return done("0"); return done(linkNum(link_->start(a.at(0).isNum() ? a.at(0).asNum() : 0, a.at(1).isBool() && a.at(1).asBool()))); }
  if (ch == "thunder:link-now") return done(link_ ? linkNum(link_->now()) : "0");
  if (ch == "thunder:io-start") return done("{\"ok\":false,\"why\":\"the Electron I/O helper is replaced by thunderCore in the native shell (audio and MIDI devices: H7)\"}");
  if (ch == "thunder:io-mic") return done("{\"ok\":false,\"why\":\"audio input is H7 (not in the H6 shell skeleton)\"}");
  if (ch == "thunder:natural-scroll") return done(plat_->naturalScroll() ? "true" : "false");
  // H8: the updater is check-only (update_check.h): state / check / act answer for real; the page's Update button opens the release page
  if (ch == "thunder:upd-state") return done(upd_->stateJson());
  if (ch == "thunder:upd-check") { if (!plat_->canHttp()) return done("false"); upd_->check(true, [this, id](bool ok) { reply(id, ok ? "true" : "false"); }); return true; }
  if (ch == "thunder:upd-act") { upd_->act(); return done("true"); }
  // n1/desktop-drive-oauth: the page asks for a Drive token; the browser opens, the answer comes later as the push `thunder:drive-token` {access_token, expires_in} | {error}. This reply only says the browser was opened.
  if (ch == "thunder:drive-signin") { const std::string why = drive_->start(); return done(why.empty() ? "{\"ok\":true}" : "{\"error\":" + jsonQuote(why) + "}"); }
  return done("null");
}

bool DesktopApi::requestClose(bool quitting) {
  if (closeOk_ || !pageReady_) { closeOk_ = false; return true; }
  quitting_ = quitting;
  push("thunder:close-ask", "");
  closeDeadline_ = cfg_.nowMs() + cfg_.closeTimeoutMs;
  return false;
}

void DesktopApi::tick() {
  if (cfg_.autoUpdateCheck && plat_->canHttp()) {   // H8: Electron checks 8 s after it opens and every 4 hours
    const int64_t now = cfg_.nowMs();
    if (!nextAuto_) nextAuto_ = now + 8000;
    else if (now >= nextAuto_) { nextAuto_ = now + 4LL * 3600 * 1000; upd_->check(false, nullptr); }
  }
  expireXfers();
  if (closeDeadline_ && cfg_.nowMs() >= closeDeadline_) { closeDeadline_ = 0; closeOk_ = true; plat_->closeWindow(quitting_); }   // a page that does not answer in 3 s does not stop the window closing
}

void DesktopApi::onLoadStart() { if (link_) link_->off(); abortAllXfers(); pageReady_ = false; closeOk_ = false; closeDeadline_ = 0; }

void DesktopApi::openPath(const std::string& path) { allowPath(path); if (pageReady_) push("thunder:open-path", jsonQuote(path)); else pendingPath_ = path; }

}  // namespace tpd
