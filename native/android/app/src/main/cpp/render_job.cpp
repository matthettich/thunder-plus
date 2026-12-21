// n1/native-render: the shells' render job (render_job.h has the contract and the page's rules it follows).
#include "render_job.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <chrono>
#include <cstdlib>
#include <fstream>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>   // SetThreadPriority (lowerRenderPriority)
#include <filesystem>   // (Windows only: a UTF-8 path needs u8path there; elsewhere a path is its UTF-8 bytes, and the NDK's libc++ is not asked for <filesystem>)
#include <system_error>
#endif

#include "rt/json.h"
#include "pad_filler.h"   // livePadTracks, liveVarsVtrk (Fable review, 11 Dec: the export's live-pad track masks are the whole song's)
#if defined(__APPLE__)
#include <pthread.h>
#include <pthread/qos.h>
#elif defined(__linux__)   // Linux and Android
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#include "thunder/render.h"

namespace tpa {

namespace {
// Paths are UTF-8 strings. Windows: through std::filesystem::u8path (wide APIs); elsewhere the bytes as they are (POSIX).
#if defined(_WIN32)
std::filesystem::path P(const std::string& s) { return std::filesystem::u8path(s); }
bool renameOver(const std::string& a, const std::string& b) { std::error_code ec; std::filesystem::rename(P(a), P(b), ec); if (ec) { ec.clear(); std::filesystem::remove(P(b), ec); ec.clear(); std::filesystem::rename(P(a), P(b), ec); } return !ec; }
void removeQuiet(const std::string& p) { std::error_code ec; std::filesystem::remove(P(p), ec); }
std::string tempDir() { std::error_code ec; const auto t = std::filesystem::temp_directory_path(ec); return ec ? std::string(".") : t.u8string(); }
const char kSep = '\\';
#else
const std::string& P(const std::string& s) { return s; }
bool renameOver(const std::string& a, const std::string& b) { return std::rename(a.c_str(), b.c_str()) == 0; }
void removeQuiet(const std::string& p) { std::remove(p.c_str()); }
std::string tempDir() { const char* t = std::getenv("TMPDIR"); return t && *t ? std::string(t) : std::string("/tmp"); }
const char kSep = '/';
#endif
}  // namespace

struct RenderJobState {
  RenderSpec spec;
  thunder_live_render_snap* snap = nullptr;
  std::atomic<bool> cancel{false};
  std::atomic<bool> ended{false};   // set just before the job's final event is queued: a cancel after that is "no such render" (running_ drops a little later, after the snapshot is freed: slow under ASan)
  ~RenderJobState() { thunder_live_render_snap_free(snap); }
};

namespace {

std::string jstr(std::string_view v) { std::string o; thunder::json_write_string(v, o); return o; }

// JavaScript's Math.round (round half up, exactly as the spec says: floor, then +1 when the fraction is at least one half)
double jsRound(double x) { const double r = std::floor(x); return (x - r >= 0.5) ? r + 1 : r; }

uint32_t crcTab[256];
bool crcInit() { for (uint32_t n = 0; n < 256; n++) { uint32_t c = n; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; crcTab[n] = c; } return true; }
const bool crcReady = crcInit();
uint32_t crcAdd(uint32_t c, const uint8_t* p, size_t n) { for (size_t i = 0; i < n; i++) c = crcTab[(c ^ p[i]) & 255] ^ (c >> 8); return c; }

void le16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
void le32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

// The page's wavN header (44 bytes): PCM, 2 channels.
void wavHeader(uint8_t h[44], int64_t frames, double sr, int bits) {
  const uint32_t bps = (uint32_t)bits / 8, nc = 2, data = (uint32_t)(frames * nc * bps), rate = (uint32_t)sr;
  std::memcpy(h, "RIFF", 4); le32(h + 4, 36 + data); std::memcpy(h + 8, "WAVE", 4); std::memcpy(h + 12, "fmt ", 4); le32(h + 16, 16);
  le16(h + 20, 1); le16(h + 22, nc); le32(h + 24, rate); le32(h + 28, rate * nc * bps); le16(h + 32, nc * bps); le16(h + 34, (uint32_t)bits); std::memcpy(h + 36, "data", 4); le32(h + 40, data);
}

// One sample as the page's wavN writes it (the sample is the page's float32 after its own cut and gain).
inline uint8_t* encode(uint8_t* o, float x, int bits) {
  const double s = std::max(-1.0, std::min(1.0, (double)x));
  if (bits == 16) { const int32_t v = (int32_t)jsRound(s * 32767); le16(o, (uint32_t)(int16_t)v); return o + 2; }
  const uint32_t v = (uint32_t)(int32_t)jsRound(s * 8388607); o[0] = (uint8_t)(v & 255); o[1] = (uint8_t)((v >> 8) & 255); o[2] = (uint8_t)((v >> 16) & 255); return o + 3;
}

// The output file: a plain WAV, or a zip of stored WAVs (the page's zipBlob: version 20, flag 0x0800 = UTF-8 names, method 0, local time). Sizes are known before each entry; the CRC is patched after it.
class Out {
 public:
  bool open(const std::string& path) { path_ = path; f_.open(P(path), std::ios::binary | std::ios::trunc | std::ios::out); return (bool)f_; }
  bool ok() const { return (bool)f_; }
  void write(const uint8_t* p, size_t n) { f_.write((const char*)p, (std::streamsize)n); if (inEntry_) crc_ = crcAdd(crc_, p, n); pos_ += n; }
  void beginEntry(const std::string& name, uint32_t size) {
    entryAt_ = pos_; inEntry_ = false; crc_ = 0xFFFFFFFFu; esize_ = size;
    uint8_t h[30] = {0}; le32(h, 0x04034b50); le16(h + 4, 20); le16(h + 6, 0x0800); le16(h + 8, 0); le16(h + 10, tm_); le16(h + 12, dt_); le32(h + 14, 0); le32(h + 18, size); le32(h + 22, size);
    le16(h + 26, (uint32_t)name.size()); le16(h + 28, 0);
    write(h, 30); write((const uint8_t*)name.data(), name.size());
    inEntry_ = true; names_.push_back(name); offs_.push_back((uint32_t)entryAt_);
  }
  void endEntry() {
    inEntry_ = false; const uint32_t crc = crc_ ^ 0xFFFFFFFFu; crcs_.push_back(crc); sizes_.push_back(esize_);
    const uint64_t here = pos_; uint8_t c[4]; le32(c, crc);
    f_.seekp((std::streamoff)(entryAt_ + 14)); f_.write((const char*)c, 4); f_.seekp((std::streamoff)here);
  }
  void finishZip() {
    const uint64_t cdAt = pos_;
    for (size_t i = 0; i < names_.size(); i++) {
      uint8_t c[46] = {0}; le32(c, 0x02014b50); le16(c + 4, 20); le16(c + 6, 20); le16(c + 8, 0x0800); le16(c + 10, 0); le16(c + 12, tm_); le16(c + 14, dt_); le32(c + 16, crcs_[i]);
      le32(c + 20, sizes_[i]); le32(c + 24, sizes_[i]); le16(c + 28, (uint32_t)names_[i].size()); le32(c + 42, offs_[i]);
      write(c, 46); write((const uint8_t*)names_[i].data(), names_[i].size());
    }
    const uint64_t cs = pos_ - cdAt;
    uint8_t e[22] = {0}; le32(e, 0x06054b50); le16(e + 8, (uint32_t)names_.size()); le16(e + 10, (uint32_t)names_.size()); le32(e + 12, (uint32_t)cs); le32(e + 16, (uint32_t)cdAt);
    write(e, 22);
  }
  bool close() { f_.flush(); const bool good = (bool)f_; f_.close(); return good; }
  uint64_t bytes() const { return pos_; }
  void stampNow() {
    std::time_t t = std::time(nullptr); std::tm lt{};
#if defined(_WIN32)
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    dt_ = (uint32_t)(((lt.tm_year + 1900 - 1980) << 9) | ((lt.tm_mon + 1) << 5) | lt.tm_mday); tm_ = (uint32_t)((lt.tm_hour << 11) | (lt.tm_min << 5));
  }
 private:
  std::ofstream f_; std::string path_; uint64_t pos_ = 0, entryAt_ = 0; bool inEntry_ = false; uint32_t crc_ = 0, esize_ = 0, dt_ = 0, tm_ = 0;
  std::vector<std::string> names_; std::vector<uint32_t> offs_, crcs_, sizes_;
};

struct Cancelled {};
struct Failed { std::string why; };

bool nameOk(const std::string& n) { if (n.empty() || n.size() > 240) return false; for (char c : n) if (c == '/' || c == '\\' || (unsigned char)c < 0x20) return false; return n != "." && n != ".."; }


}  // namespace

std::string renderSpecFromJson(std::string_view json, bool allowPath, RenderSpec* out) {
  thunder::JsonDoc d;
  if (!d.parse(json) || !d.root().isObj()) return "the message is not JSON";
  const thunder::Json j = d.root();
  RenderSpec s;
  const thunder::Json rid = j.get("rid");
  if (!rid.isNum() || !(rid.asNum() >= 0) || rid.asNum() > 9e15 || rid.asNum() != std::floor(rid.asNum())) return "render.start needs rid (a whole number >= 0)";
  s.rid = (int64_t)rid.asNum();
  const std::string_view what = j.str("what", "song");
  if (what == "song") s.stems = false; else if (what == "stems") s.stems = true; else return "render.start: what must be 'song' or 'stems'";
  const double bits = j.num("bits", 24); if (bits != 16 && bits != 24) return "render.start: bits must be 16 or 24";
  s.bits = (int)bits;
  const thunder::Json norm = j.get("norm"), tail = j.get("tail");
  if (!norm.missing() && !norm.isBool()) return "render.start: norm must be true or false";
  if (!tail.missing() && !tail.isBool()) return "render.start: tail must be true or false";
  s.norm = norm.isBool() ? norm.asBool() : true; s.tail = tail.isBool() && tail.asBool();
  const double pdc = j.num("pdc", 1); if (pdc != 0 && pdc != 1 && pdc != 2) return "render.start: pdc must be 0, 1 or 2";
  s.pdc = (int)pdc;
  const thunder::Json sr = j.get("sr");
  if (!sr.missing() && !sr.isNull()) { if (!sr.isNum() || !(sr.asNum() >= 8000 && sr.asNum() <= 384000)) return "render.start: sr must be 8000..384000"; s.sampleRate = sr.asNum(); }
  const thunder::Json sd = j.get("seed");   // n1/render-seed: absent or null = no seed (as before); else a whole number 0 .. 4294967295
  if (!sd.missing() && !sd.isNull()) {
    if (!sd.isNum() || !(sd.asNum() >= 0 && sd.asNum() <= 4294967295.0) || sd.asNum() != std::floor(sd.asNum())) return "render.start: seed must be a whole number 0..4294967295";
    s.hasSeed = true; s.seed = (uint32_t)sd.asNum();
  }
  const thunder::Json nm = j.get("name");
  if (nm.isStr()) s.name = std::string(nm.asStr());
  if (s.stems) {
    const thunder::Json st = j.arr("stems"), names = j.arr("names");
    if (st.missing() || names.missing()) return "render.start stems needs stems and names";
    if (st.size() < 1 || st.size() > 32) return "render.start: stems must list 1..32 tracks";
    if (names.size() != st.size() + 1) return "render.start: names must be the mix's then one per stem";
    uint32_t seen = 0;
    for (size_t i = 0; i < st.size(); i++) {
      const thunder::Json t = st.at(i);
      if (!t.isNum() || t.asNum() != std::floor(t.asNum()) || t.asNum() < 1 || t.asNum() > 32) return "render.start: a stem track must be 1..32";
      const int tr = (int)t.asNum(); if (seen & (1u << (tr - 1))) return "render.start: a stem track is listed twice";
      seen |= 1u << (tr - 1); s.stemTracks.push_back(tr);
    }
    for (size_t i = 0; i < names.size(); i++) {
      if (!names.at(i).isStr()) return "render.start: names must be strings";
      std::string n(names.at(i).asStr()); if (!nameOk(n)) return "render.start: a file name is empty, too long or holds a path";
      s.names.push_back(std::move(n));
    }
  }
  if (allowPath) {
    const thunder::Json p = j.get("path");
    if (!p.isStr() || p.asStr().empty()) return "render.start needs path (the Save dialog's answer)";
    s.out = std::string(p.asStr());
  }
  *out = std::move(s);
  return std::string();
}

RenderJobs::~RenderJobs() { shutdown(); }

// (Fable review, 11 Dec) force: the job's LAST event is never dropped, however long nobody polled (a page that never hears the end would wait for its quiet timeout); progress events are, past 4096.
void RenderJobs::push(const std::string& line, bool force) { std::lock_guard<std::mutex> g(m_); if (force || q_.size() < 4096) q_.push_back(line); }

std::string RenderJobs::poll() {
  std::lock_guard<std::mutex> g(m_);
  std::string o;
  while (!q_.empty()) { if (!o.empty()) o += '\n'; o += q_.front(); q_.pop_front(); }
  return o;
}

bool RenderJobs::cancel(int64_t rid) {
  std::shared_ptr<RenderJobState> st;
  { std::lock_guard<std::mutex> g(m_); st = cur_; }
  if (!st || !running_.load() || st->ended.load() || (rid >= 0 && st->spec.rid != rid)) return false;
  st->cancel.store(true);
  return true;
}

void RenderJobs::shutdown() {
  // (Fable review, 11 Dec) tm_: start() and shutdown() may come from two threads (the desktop session's worker and whoever closes it): th_ is theirs only under it, and nothing starts after a shutdown.
  std::lock_guard<std::mutex> tg(tm_);
  closed_ = true;
  std::shared_ptr<RenderJobState> st;
  { std::lock_guard<std::mutex> g(m_); st = cur_; }
  if (st) st->cancel.store(true);
  if (th_.joinable()) th_.join();
}

std::string RenderJobs::start(thunder_live_render_snap* snap, const RenderSpec& spec) {
  auto st = std::make_shared<RenderJobState>(); st->snap = snap; st->spec = spec;
  if (!snap) return "no snapshot";
  std::lock_guard<std::mutex> tg(tm_);
  if (closed_) return "the shell is closing";
  if (running_.load()) return "busy: another render is running";
  if (spec.out.empty()) return "no output file";
  thunder_render_opts o; thunder_live_render_snap_opts(snap, &o);
  if (spec.sampleRate > 0 && std::fabs(spec.sampleRate - o.sample_rate) > 0.5) {
    char b[160]; std::snprintf(b, sizeof b, "the export rate (%.0f Hz) is not the engine's (%.0f Hz)", spec.sampleRate, o.sample_rate); return b;
  }
  if (th_.joinable()) th_.join();   // the previous job has ended (running_ is false): its thread is done or about to be
  running_.store(true);
  { std::lock_guard<std::mutex> g(m_); cur_ = st; }
  try { th_ = std::thread([this, st] { run(st); }); }
  catch (...) { running_.store(false); { std::lock_guard<std::mutex> g(m_); cur_.reset(); } return "could not start the render thread"; }
  return std::string();
}

// The export runs flat out on its own thread: below normal priority, so on a phone it never competes with the live audio thread (or the UI) while a song plays. Best effort: a refusal is ignored.
// (Fable review, 11 Dec) It does meet the live engine in ONE place, pump (process-wide state, one thread at a time): each of the render's pump blocks holds pump's control gate, and the live host's pump effects
// and master chain pass their sound for the quanta that meet one (core fx/fxpump.cpp OFFLINE THREADS). The file is right; the live sound is not while an export runs.
static void lowerRenderPriority() {
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__APPLE__)
  pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
  setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);   // this thread only (Linux / Android: a tid is a process id for setpriority)
#endif
}

void RenderJobs::run(std::shared_ptr<RenderJobState> st) {
  lowerRenderPriority();
  const RenderSpec& S = st->spec;
  const std::string part = S.out + ".part";
  const std::string tdir = S.tmpDir.empty() ? tempDir() : S.tmpDir;
  const std::string tmp = tdir + ((!tdir.empty() && (tdir.back() == '/' || tdir.back() == '\\')) ? "" : std::string(1, kSep)) + "tp-render-" + std::to_string(S.rid) + ".mix.f32";
  const int passes = 1 + (S.stems ? (int)S.stemTracks.size() : 0);
  const int B = std::max(1, std::min(blockFrames, 1 << 16));
  std::string last;
  auto ev = [&](const std::string& body, bool last = false) { push("{\"t\":\"render\",\"rid\":" + std::to_string(S.rid) + "," + body + "}", last); };
  auto lastProg = std::chrono::steady_clock::now() - std::chrono::seconds(1);
  auto progress = [&](int pass, double frac, const char* stage, int track) {
    const auto now = std::chrono::steady_clock::now();
    if (now - lastProg < std::chrono::milliseconds(250)) return;
    lastProg = now;
    char b[200]; std::snprintf(b, sizeof b, "\"pass\":%d,\"passes\":%d,\"done\":%.4f,\"stage\":\"%s\",\"track\":%d", pass, passes, std::max(0.0, std::min(1.0, frac)), stage, track);
    ev(b);
  };
  thunder_render* r = nullptr;
  std::fstream tf;
  Out out;
  bool ok = false; std::string doneJson;
  try {
    thunder_render_opts base; thunder_live_render_snap_opts(st->snap, &base);
    base.has_seed = S.hasSeed ? 1 : 0; base.seed = S.seed;   // n1/render-seed: every pass (the mix and each stem) the same seed
    const double sr = base.sample_rate;
    char err[256] = {0};
    // (Fable review, 11 Dec) THE LIVE PADS' TRACKS. The snapshot carries the live host's track masks, which follow its last PLAY: after a section / phrase audition (and the song.load the export itself sends
    // while stopped) a live-engine pad has nodes only on the auditioned track, and the whole-song export would be silent wherever else the song plays it. The export is always a song-mode render: give every
    // pass the song-mode masks (pad_filler.h livePadTracks, the rule the live host itself uses for a song PLAY). An unreadable song keeps the snapshot's masks (the core refuses the render below anyway).
    {
      const uint8_t* sj = nullptr; const uint8_t* vj = nullptr; size_t sn = 0, vn = 0;
      if (thunder_live_render_snap_texts(st->snap, &sj, &sn, &vj, &vn) == 0 && sj && sn) {
        std::vector<uint64_t> need((size_t)THUNDER_LIVE_PADS, 0);
        const bool vtrk = liveVarsVtrk(std::string_view((const char*)vj, vj ? vn : 0));
        if (livePadTracks(std::string_view((const char*)sj, sn), LivePlayCtx(), vtrk, need.data())) {
          for (uint64_t& m : need) { m &= kLiveAllTracks; if (!m) m = THUNDER_RENDER_LIVE_NO_TRACKS; }
          if (thunder_live_render_snap_live_masks(st->snap, need.data(), THUNDER_LIVE_PADS) != 0) throw Failed{"could not set the live pads' tracks"};
        }
      }
    }
    // ---- PASS 0: THE MIX, to the temp file, until the song is over and silent (+ 0.05 s, + 8 s of tails) ----
    thunder_render_opts o = base; o.stem = 0; o.pdc_mode = S.pdc; o.use_frames = 1;
    const int64_t tailN = S.tail ? (int64_t)std::ceil(8.0 * sr) : 0, padN = (int64_t)std::ceil(0.05 * sr), limitN = (int64_t)std::ceil(S.maxSecs * sr);
    o.frames = limitN + padN + tailN; o.max_frames = 0;
    r = thunder_live_render_snap_render(st->snap, &o, err, sizeof err);
    if (!r) throw Failed{std::string("the core refused the render: ") + err};
    const int64_t est = std::max<int64_t>(1, thunder_render_song_end(r));   // (length_estimate of a use_frames render is `frames`)
    tf.open(P(tmp), std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
    if (!tf) throw Failed{"could not open the temp file"};
    std::vector<float> L((size_t)B), R((size_t)B), I((size_t)B * 2);
    int64_t pos = 0, N = -1, N0 = -1; double pk0 = 0; bool hitLimit = false;
    thunder_render_stats rs; std::memset(&rs, 0, sizeof rs); rs.size = (uint32_t)sizeof rs;
    while (N < 0 || pos < N) {
      if (st->cancel.load()) throw Cancelled{};
      const int64_t want = N < 0 ? B : std::min<int64_t>(B, N - pos);
      const int64_t k = thunder_render_read(r, L.data(), R.data(), want);
      if (k < 0) throw Failed{"the render failed (" + std::to_string(k) + ")"};
      if (k == 0) break;   // (cannot happen with use_frames: the render runs on past the song's end)
      for (int64_t i = 0; i < k; i++) { I[(size_t)(2 * i)] = L[(size_t)i]; I[(size_t)(2 * i + 1)] = R[(size_t)i]; const double a = std::max(std::fabs((double)L[(size_t)i]), std::fabs((double)R[(size_t)i])); if (a > pk0) pk0 = a; }
      tf.write((const char*)I.data(), (std::streamsize)(k * 2 * sizeof(float)));
      if (!tf) throw Failed{"could not write the temp file (disk full?)"};
      pos += k;
      if (N < 0) {
        thunder_render_stats_get(r, &rs);
        if (rs.song_over && rs.voices_active == 0 && pos >= est) { N0 = pos + padN; N = N0 + tailN; }
        else if (pos >= limitN) { N0 = pos; N = pos; hitLimit = true; }
      }
      if (testHook) testHook(pos);
      progress(0, N > 0 ? (double)pos / (double)N : (double)pos / (double)(est + padN + tailN), "mix", 0);
    }
    thunder_render_free(r); r = nullptr;
    if (N < 0) N = N0 = pos;
    // ---- the page's cut: the silence after the tails, then a 20 ms fade ----
    int64_t len = N;
    if (S.tail && !hitLimit) {
      const double th = std::max(pk0 * 1e-4, 1e-6); int64_t lastI = N0;
      std::vector<float> c((size_t)B * 2);
      for (int64_t hi = N; hi > lastI + 1;) {
        const int64_t lo = std::max<int64_t>(lastI + 1, hi - B);
        tf.seekg((std::streamoff)(lo * 2 * (int64_t)sizeof(float))); tf.read((char*)c.data(), (std::streamsize)((hi - lo) * 2 * sizeof(float)));
        if (!tf) throw Failed{"could not read the temp file"};
        bool found = false;
        for (int64_t i = hi - 1; i >= lo; i--) { const size_t q = (size_t)(i - lo) * 2; if (std::fabs((double)c[q]) > th || std::fabs((double)c[q + 1]) > th) { lastI = i; found = true; break; } }
        if (found) break;
        hi = lo;
      }
      len = std::min<int64_t>(N, lastI + (int64_t)jsRound(sr * 0.05));
    }
    const int64_t fl = len < N ? std::min<int64_t>(len, (int64_t)jsRound(sr * 0.02)) : 0;
    auto cutAt = [&](int64_t i, float x) -> float { const int64_t back = len - 1 - i; return back < fl ? (float)((double)x * ((double)back / (double)fl)) : x; };
    // the peak of the cut mix, and the gain
    double pk = 0;
    tf.clear(); tf.seekg(0);
    {
      std::vector<float> c((size_t)B * 2);
      for (int64_t i0 = 0; i0 < len; i0 += B) {
        const int64_t n = std::min<int64_t>(B, len - i0);
        tf.read((char*)c.data(), (std::streamsize)(n * 2 * sizeof(float))); if (!tf) throw Failed{"could not read the temp file"};
        for (int64_t i = 0; i < n; i++) for (int ch = 0; ch < 2; ch++) { const double a = std::fabs((double)cutAt(i0 + i, c[(size_t)(2 * i + ch)])); if (a > pk) pk = a; }
      }
    }
    const double g = S.norm ? (pk > 0 ? 0.966 / pk : 1) : (pk > 1 ? 0.999 / pk : 1);
    auto scaled = [&](float x) -> float { return g != 1 ? (float)((double)x * g) : x; };
    const uint32_t bps = (uint32_t)S.bits / 8;
    const uint64_t wavBytes = 44 + (uint64_t)len * 2 * bps;
    if (wavBytes > 0xFFFFFFFFull) throw Failed{"the WAV would be over 4 GB"};
    if (S.stems) {   // (Fable review, 11 Dec) the zip has no zip64: its offsets are 32 bits, so a long song with many stems must be refused here, not written as a file no tool can open
      uint64_t zb = 22;
      for (int i = 0; i < passes; i++) zb += wavBytes + 30 + 46 + 2 * (uint64_t)S.names[(size_t)i].size();
      if (zb > 0xFFFFFFFFull) throw Failed{"the stems zip would be over 4 GB: render fewer stems at once, or 16 bit"};
    }
    // ---- the output: the mix's WAV (alone, or as the zip's first entry) ----
    if (!out.open(part)) throw Failed{"could not create the file"};
    out.stampNow();
    uint8_t hdr[44]; wavHeader(hdr, len, sr, S.bits);
    if (S.stems) out.beginEntry(S.names[0], (uint32_t)wavBytes);
    out.write(hdr, 44);
    tf.clear(); tf.seekg(0);
    {
      std::vector<float> c((size_t)B * 2); std::vector<uint8_t> e((size_t)B * 2 * 3);
      for (int64_t i0 = 0; i0 < len; i0 += B) {
        if (st->cancel.load()) throw Cancelled{};
        const int64_t n = std::min<int64_t>(B, len - i0);
        tf.read((char*)c.data(), (std::streamsize)(n * 2 * sizeof(float))); if (!tf) throw Failed{"could not read the temp file"};
        uint8_t* w = e.data();
        for (int64_t i = 0; i < n; i++) for (int ch = 0; ch < 2; ch++) w = encode(w, scaled(cutAt(i0 + i, c[(size_t)(2 * i + ch)])), S.bits);
        out.write(e.data(), (size_t)(w - e.data()));
        if (!out.ok()) throw Failed{"could not write the file (disk full?)"};
      }
    }
    if (S.stems) out.endEntry();
    tf.close(); removeQuiet(tmp);
    // ---- the stems: each streamed straight into the zip (the gain is known) ----
    for (size_t si = 0; S.stems && si < S.stemTracks.size(); si++) {
      thunder_render_opts so = base; so.stem = S.stemTracks[si]; so.pdc_mode = S.pdc; so.use_frames = 1; so.frames = N;
      r = thunder_live_render_snap_render(st->snap, &so, err, sizeof err);
      if (!r) throw Failed{std::string("the core refused stem ") + std::to_string(S.stemTracks[si]) + ": " + err};
      out.beginEntry(S.names[si + 1], (uint32_t)wavBytes);
      out.write(hdr, 44);
      std::vector<uint8_t> e((size_t)B * 2 * 3);
      for (int64_t i0 = 0; i0 < len; i0 += B) {
        if (st->cancel.load()) throw Cancelled{};
        const int64_t n = std::min<int64_t>(B, len - i0);
        const int64_t k = thunder_render_read(r, L.data(), R.data(), n);
        if (k != n) throw Failed{"the stem render failed (" + std::to_string(k) + ")"};
        uint8_t* w = e.data();
        for (int64_t i = 0; i < n; i++) { w = encode(w, scaled(cutAt(i0 + i, L[(size_t)i])), S.bits); w = encode(w, scaled(cutAt(i0 + i, R[(size_t)i])), S.bits); }
        out.write(e.data(), (size_t)(w - e.data()));
        if (!out.ok()) throw Failed{"could not write the file (disk full?)"};
        progress((int)si + 1, (double)(i0 + n) / (double)len, "stem", S.stemTracks[si]);
      }
      out.endEntry();
      thunder_render_free(r); r = nullptr;
    }
    if (S.stems) out.finishZip();
    if (!out.close()) throw Failed{"could not finish the file"};
    if (!renameOver(part, S.out)) throw Failed{"could not put the file in place (" + S.out + ")"};
    char b[256]; std::snprintf(b, sizeof b, "\"ok\":true,\"bytes\":%llu,\"frames\":%lld,\"sr\":%.0f,\"peak\":%.6f,\"gain\":%.6f,\"files\":%d,\"limit\":%s,\"path\":", (unsigned long long)out.bytes(), (long long)len, sr, pk, g, passes, hitLimit ? "true" : "false");
    doneJson = std::string(b) + jstr(S.out) + ",\"name\":" + jstr(S.name);
    ok = true;
  } catch (const Cancelled&) {
    doneJson = "\"ok\":false,\"cancelled\":true";
  } catch (const Failed& f) {
    doneJson = "\"ok\":false,\"err\":" + jstr(f.why);
  } catch (const std::bad_alloc&) {
    doneJson = "\"ok\":false,\"err\":\"out of memory\"";
  } catch (const std::exception& e) {
    doneJson = std::string("\"ok\":false,\"err\":") + jstr(std::string("render error: ") + e.what());
  } catch (...) {
    doneJson = "\"ok\":false,\"err\":\"render error\"";
  }
  if (r) thunder_render_free(r);
  if (tf.is_open()) tf.close();
  removeQuiet(tmp);
  if (!ok) { out.close(); removeQuiet(part); }
  st->ended.store(true);
  ev(doneJson, true);
  thunder_live_render_snap_free(st->snap); st->snap = nullptr;   // the pads' copy goes now, not when the shell next starts a render
  if (onDone) { try { onDone(S, ok, "{\"t\":\"render\",\"rid\":" + std::to_string(S.rid) + "," + doneJson + "}"); } catch (...) {} }
  running_.store(false);
}

}  // namespace tpa
