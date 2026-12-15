// n1/native-render: the export through the bridge (CORE-BRIDGE 7.4; render_job.h). A desktop session with a live engine (ELECTRO's kit and song, a hand-driven output) answers
// `render.start` and writes the file itself:
//   1. hello caps.nativeRender; a bad render.start (no path, a bad `what`, a stems list without names) is refused with an error reply;
//   2. RENDER SONG (24-bit, no normalise, no tails): the WAV's samples are, bit for bit, the core's render of the live host's snapshot (render_from_snap, the C API) encoded as the page's wavN; its length is
//      the song's (the direct unknown-length render) + 0.05 s, within one read block;
//   3. RENDER STEMS (16-bit): a zip of stored WAVs, the mix then one per stem, each CRC right, each stem bit for bit the core's stem render at the mix's length;
//   4. render.cancel: the job stops, says cancelled, and leaves no file (neither the output nor its .part); a second start while one runs is refused (busy);
//   5. RenderJobs directly: a cancel at a known point of the mix pass (the test hook) ends the job with `cancelled` and no file.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "bridge_session.h"
#include "check.h"
#include "render_job.h"
#include "rt/json.h"
#include "test_audio.h"
#include "text_util.h"
#include "thunder/live.h"
#include "thunder/render.h"

namespace fs = std::filesystem;
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static double jsRound(double x) { const double r = std::floor(x); return (x - r >= 0.5) ? r + 1 : r; }
// the page's wavN for one sample (an independent copy of render_job.cpp's encode)
static int32_t pcm(float x, int bits) { const double s = std::max(-1.0, std::min(1.0, (double)x)); return (int32_t)jsRound(s * (bits == 16 ? 32767 : 8388607)); }
static int32_t rd(const uint8_t* p, int bits) { if (bits == 16) return (int16_t)(p[0] | (p[1] << 8)); int32_t v = p[0] | (p[1] << 8) | (p[2] << 16); if (v & 0x800000) v -= 0x1000000; return v; }
static uint32_t u32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t crc32(const uint8_t* p, size_t n) { uint32_t c = 0xFFFFFFFFu; for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; } return c ^ 0xFFFFFFFFu; }

struct Raw { std::vector<float> l, r; };
static Raw renderSnap(tpd::LiveHost& host, int stem, int64_t frames) {   // frames < 0: unknown length
  Raw o; auto box = std::make_shared<thunder_live_render_snap*>(nullptr);
  host.call([box](thunder_live* L) { int rc = 0; *box = thunder_live_render_snap_make(L, &rc); return rc; }, 20000);
  if (!*box) return o;
  thunder_render_opts op; thunder_live_render_snap_opts(*box, &op); op.stem = stem; op.pdc_mode = 1;
  if (frames >= 0) { op.use_frames = 1; op.frames = frames; }
  char e[256]; thunder_render* r = thunder_live_render_snap_render(*box, &op, e, sizeof e);
  thunder_live_render_snap_free(*box);
  if (!r) { std::printf("snap render: %s\n", e); return o; }
  std::vector<float> a(4096), b(4096);
  for (;;) { const int64_t k = thunder_render_read(r, a.data(), b.data(), 4096); if (k <= 0) break; o.l.insert(o.l.end(), a.begin(), a.begin() + k); o.r.insert(o.r.end(), b.begin(), b.begin() + k); }
  thunder_render_free(r); return o;
}
// the WAV at `p` (44-byte header) against the raw render: frames, then every sample (gain g as the job applies it)
static size_t wavDiff(const uint8_t* w, size_t n, const Raw& raw, int bits, double g, int64_t* frames) {
  if (n < 44 || std::memcmp(w, "RIFF", 4) || std::memcmp(w + 8, "WAVE", 4)) return (size_t)-1;
  const int bps = bits / 8; const uint32_t data = u32(w + 40); *frames = data / (2 * bps);
  if (44 + (size_t)data > n || (size_t)*frames > raw.l.size()) return (size_t)-2;
  size_t bad = 0;
  for (int64_t i = 0; i < *frames; i++) for (int c = 0; c < 2; c++) {
    const float x = c ? raw.r[(size_t)i] : raw.l[(size_t)i]; const float y = g != 1 ? (float)((double)x * g) : x;
    if (rd(w + 44 + ((size_t)i * 2 + c) * bps, bits) != pcm(y, bits)) bad++;
  }
  return bad;
}

int main() {
  std::atomic<ManualOut*> mo{nullptr};
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  std::atomic<bool> run{true};
  std::thread dev([&] { while (run) { ManualOut* m = mo; if (m && host.active()) m->tick(480); std::this_thread::sleep_for(std::chrono::milliseconds(5)); } });
  std::mutex m; std::vector<std::string> lines;
  tpd::SessionIo io; io.devWatchMs = 0;
  tpd::BridgeSession s(host, [&](const std::string& l) { std::lock_guard<std::mutex> g(m); size_t i = 0; while (i <= l.size()) { size_t j = l.find('\n', i); if (j == std::string::npos) j = l.size(); if (j > i) lines.push_back(l.substr(i, j - i)); i = j + 1; } }, nullptr, io);
  auto find = [&](const char* a, const char* b = "", const char* c = "") { std::lock_guard<std::mutex> g(m); for (auto& l : lines) if (l.find(a) != std::string::npos && l.find(b) != std::string::npos && l.find(c) != std::string::npos) return l; return std::string(); };
  auto waitFor = [&](const char* a, const char* b, int ms) { for (int i = 0; i < ms / 10; i++) { const std::string l = find(a, b); if (!l.empty()) return l; std::this_thread::sleep_for(std::chrono::milliseconds(10)); } return find(a, b); };
  const fs::path dir = fs::temp_directory_path() / ("tp-render-test-" + std::to_string((long long)std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(dir);

  s.post("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":1}"); s.drain();
  CHECK(host.active(), "engine up");
  CHECK(!find("\"id\":1", "\"nativeRender\":true").empty(), "hello caps say nativeRender");
  CHECK(!find("\"id\":1", "\"renderSeed\":true").empty(), "hello caps say renderSeed (caps2 bit 3, n1/render-seed)");
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  const std::string K(tpa::extractMember(file, "kit")), S(tpa::extractMember(file, "song"));
  CHECK(!K.empty() && !S.empty(), "ELECTRO read");
  s.post("{\"t\":\"kit.load\",\"kit\":" + K + ",\"rev\":1}"); s.post("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + S + ",\"vars\":null,\"rev\":2,\"id\":3}"); s.drain();
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  // 1. refusals
  s.post("{\"t\":\"render.start\",\"id\":10,\"rid\":1,\"what\":\"song\"}"); s.post("{\"t\":\"render.start\",\"id\":11,\"rid\":1,\"what\":\"mix\",\"path\":\"x\"}");
  s.post("{\"t\":\"render.start\",\"id\":12,\"rid\":1,\"what\":\"stems\",\"stems\":[1],\"path\":\"x\"}"); s.post("{\"t\":\"render.start\",\"id\":13,\"rid\":1,\"bits\":20,\"path\":\"x\"}"); s.drain();
  s.post("{\"t\":\"render.start\",\"id\":14,\"rid\":1,\"seed\":-1,\"path\":\"x\"}"); s.post("{\"t\":\"render.start\",\"id\":15,\"rid\":1,\"seed\":1.5,\"path\":\"x\"}");
  s.post("{\"t\":\"render.start\",\"id\":16,\"rid\":1,\"seed\":4294967296,\"path\":\"x\"}"); s.post("{\"t\":\"render.start\",\"id\":17,\"rid\":1,\"seed\":\"7\",\"path\":\"x\"}"); s.drain();
  CHECK(!find("\"id\":14", "seed must be").empty() && !find("\"id\":15", "seed must be").empty() && !find("\"id\":16", "seed must be").empty() && !find("\"id\":17", "seed must be").empty(), "a bad render.start seed (negative, fractional, above 2^32-1, a string) is refused");
  CHECK(!find("\"t\":\"reply\"", "\"id\":10", "path").empty() && !find("\"id\":11", "what must be").empty() && !find("\"id\":12", "names").empty() && !find("\"id\":13", "bits").empty(), "bad render.start messages are refused with a reason");
  CHECK(find("\"t\":\"render\"").empty(), "nothing rendered");

  // 2. RENDER SONG
  const std::string mixPath = (dir / "ELECTRO mix.wav").u8string();
  s.post("{\"t\":\"render.start\",\"id\":20,\"rid\":7,\"what\":\"song\",\"bits\":24,\"norm\":false,\"tail\":false,\"pdc\":1,\"sr\":48000,\"name\":\"ELECTRO mix.wav\",\"path\":" + tpd::jsonQuote(mixPath) + "}"); s.drain();
  CHECK(!find("\"t\":\"reply\"", "\"id\":20", "\"ok\":true").empty(), "render.start answers ok: %s", find("\"id\":20").c_str());
  std::string done = waitFor("{\"t\":\"render\",\"rid\":7,", "\"ok\":", 180000);
  CHECK(done.find("\"ok\":true") != std::string::npos, "the song render ends ok: %s", done.c_str());
  CHECK(!find("\"rid\":7", "\"done\":").empty() || done.find("\"ok\":true") != std::string::npos, "progress events (or a render too quick for one)");
  thunder::JsonDoc dd; dd.parse(done);
  const double gain = dd.root().num("gain", -1); const int64_t evFrames = (int64_t)dd.root().num("frames", -1);
  CHECK(fs::exists(fs::u8path(mixPath)) && !fs::exists(fs::u8path(mixPath + ".part")), "the WAV is in place, no .part left");
  { const std::string w = slurp(mixPath); const Raw unk = renderSnap(host, 0, -1); const Raw raw = renderSnap(host, 0, evFrames);
    int64_t fr = 0; const size_t bad = wavDiff((const uint8_t*)w.data(), w.size(), raw, 24, gain, &fr);
    CHECK(fr == evFrames && fr > 48000 && bad == 0, "RENDER SONG: %lld frames, every sample the core's render encoded as the page's (%zu differ, gain %g)", (long long)fr, bad, gain);
    const int64_t want = (int64_t)unk.l.size() + 2400;
    CHECK(std::llabs(fr - want) <= 512, "its length is the song's (%zu) + 0.05 s, within a read block (%lld vs %lld)", unk.l.size(), (long long)fr, (long long)want);
    CHECK(w.size() == 44 + (size_t)fr * 6 && done.find("\"bytes\":" + std::to_string(w.size())) != std::string::npos, "the event's byte count is the file's"); }

  // 3. RENDER STEMS
  int32_t tr[32]; int ns = 0;
  { auto box = std::make_shared<thunder_live_render_snap*>(nullptr); host.call([box](thunder_live* L) { int rc = 0; *box = thunder_live_render_snap_make(L, &rc); return rc; }, 20000);
    thunder_render_opts op; thunder_live_render_snap_opts(*box, &op); char e[256]; thunder_render* r = thunder_live_render_snap_render(*box, &op, e, sizeof e); ns = thunder_render_stem_tracks(r, tr, 32); thunder_render_free(r); thunder_live_render_snap_free(*box); }
  ns = std::min(ns, 3);
  CHECK(ns >= 2, "ELECTRO has stems (%d used)", ns);
  std::string st = "[", nm = "[\"ELECTRO mix.wav\"";
  for (int i = 0; i < ns; i++) { st += (i ? "," : "") + std::to_string(tr[i]); nm += ",\"ELECTRO " + std::to_string(tr[i]) + " \xe2\x80\x99stem.wav\""; }
  st += "]"; nm += "]";
  const std::string zipPath = (dir / "ELECTRO stems.zip").u8string();
  s.post("{\"t\":\"render.start\",\"id\":30,\"rid\":8,\"what\":\"stems\",\"stems\":" + st + ",\"names\":" + nm + ",\"bits\":16,\"norm\":false,\"tail\":false,\"pdc\":1,\"path\":" + tpd::jsonQuote(zipPath) + "}"); s.drain();
  done = waitFor("{\"t\":\"render\",\"rid\":8,", "\"ok\":", 300000);
  CHECK(done.find("\"ok\":true") != std::string::npos && done.find("\"files\":" + std::to_string(ns + 1)) != std::string::npos, "the stems render ends ok with %d files: %s", ns + 1, done.c_str());
  { thunder::JsonDoc d2; d2.parse(done); const double g2 = d2.root().num("gain", -1); const int64_t len = (int64_t)d2.root().num("frames", -1);
    const std::string z = slurp(zipPath); const uint8_t* p = (const uint8_t*)z.data(); size_t o = 0; int entries = 0; size_t bad = 0;
    while (o + 30 <= z.size() && u32(p + o) == 0x04034b50) {
      const uint32_t crc = u32(p + o + 14), size = u32(p + o + 18); const size_t nl = (size_t)(p[o + 26] | (p[o + 27] << 8));
      const std::string name(z.data() + o + 30, nl); const uint8_t* w = p + o + 30 + nl;
      if (crc32(w, size) != crc) { bad++; std::printf("CRC of %s\n", name.c_str()); }
      int64_t fr = 0; const Raw raw = entries == 0 ? renderSnap(host, 0, len) : renderSnap(host, tr[entries - 1], len);
      const size_t d = wavDiff(w, size, raw, 16, g2, &fr);
      if (d != 0 || fr != len) { bad++; std::printf("%s: %zu samples differ, %lld frames\n", name.c_str(), d, (long long)fr); }
      if (entries > 0 && name != "ELECTRO " + std::to_string(tr[entries - 1]) + " \xe2\x80\x99stem.wav") { bad++; std::printf("name %s\n", name.c_str()); }
      entries++; o += 30 + nl + size;
    }
    CHECK(entries == ns + 1 && bad == 0, "RENDER STEMS: %d zip entries (want %d), CRCs, names (UTF-8) and every sample right (%zu problems)", entries, ns + 1, bad);
    CHECK(o + 4 <= z.size() && u32(p + o) == 0x02014b50, "the central directory follows the entries"); }

  // 4. cancel and busy
  const std::string cPath = (dir / "cancel.wav").u8string();
  s.post("{\"t\":\"render.start\",\"id\":40,\"rid\":9,\"what\":\"stems\",\"stems\":" + st + ",\"names\":" + nm + ",\"path\":" + tpd::jsonQuote(cPath) + "}");
  s.post("{\"t\":\"render.start\",\"id\":41,\"rid\":10,\"what\":\"song\",\"path\":" + tpd::jsonQuote(cPath + "2") + "}");
  s.post("{\"t\":\"render.cancel\",\"rid\":9,\"id\":42}"); s.drain();
  CHECK(!find("\"t\":\"reply\"", "\"id\":41", "busy").empty(), "a second render while one runs is refused (busy)");
  done = waitFor("{\"t\":\"render\",\"rid\":9,", "\"ok\":false", 60000);
  CHECK(done.find("\"cancelled\":true") != std::string::npos, "render.cancel: the job says cancelled: %s", done.c_str());
  CHECK(!fs::exists(fs::u8path(cPath)) && !fs::exists(fs::u8path(cPath + ".part")) && !fs::exists(fs::u8path(cPath + "2")), "a cancelled render leaves no file");
  s.post("{\"t\":\"render.cancel\",\"rid\":9,\"id\":43}"); s.drain();
  // (15 Dec: the reply can land after drain() on a slow Windows runner: wait up to 10 s for it, as waitFor does for events; a reply with another answer still fails)
  std::string r43; for (int i = 0; i < 1000 && (r43 = find("\"t\":\"reply\"", "\"id\":43")).empty(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CHECK(r43.find("no such render") != std::string::npos, "cancelling a render that ended: no such render (%s)", r43.c_str());

  // 5. RenderJobs directly: a cancel at a known point
  { tpa::RenderJobs jobs; jobs.blockFrames = 256; std::atomic<int64_t> seen{0};
    jobs.testHook = [&](int64_t pos) { seen = pos; if (pos >= 48000) jobs.cancel(-1); };
    auto box = std::make_shared<thunder_live_render_snap*>(nullptr); host.call([box](thunder_live* L) { int rc = 0; *box = thunder_live_render_snap_make(L, &rc); return rc; }, 20000);
    tpa::RenderSpec sp; sp.rid = 77; sp.out = (dir / "hook.wav").u8string(); sp.tmpDir = dir.u8string();
    const std::string e = jobs.start(*box, sp); *box = nullptr;
    CHECK(e.empty(), "a job starts (%s)", e.c_str());
    for (int i = 0; i < 3000 && jobs.busy(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const std::string ev = jobs.poll();
    CHECK(!jobs.busy() && ev.find("\"rid\":77,\"ok\":false,\"cancelled\":true") != std::string::npos && seen >= 48000 && seen < 48000 + 256 * 4, "a cancel at frame %lld ends the job at its next block: %s", (long long)seen.load(), ev.substr(ev.size() > 200 ? ev.size() - 200 : 0).c_str());
    std::size_t left = 0; for (auto& f : fs::directory_iterator(dir)) if (f.path().filename().u8string().rfind("hook", 0) == 0 || f.path().filename().u8string().find(".f32") != std::string::npos) left++;
    CHECK(left == 0, "no output, part or temp file left (%zu)", left);
    tpa::RenderSpec bad = sp; bad.sampleRate = 44100;
    auto box2 = std::make_shared<thunder_live_render_snap*>(nullptr); host.call([box2](thunder_live* L) { int rc = 0; *box2 = thunder_live_render_snap_make(L, &rc); return rc; }, 20000);
    CHECK(jobs.start(*box2, bad).find("not the engine's") != std::string::npos, "an export rate that is not the engine's is refused"); *box2 = nullptr; }

  run = false; dev.join(); s.shutdown(); host.shutdown();
  std::error_code ec; fs::remove_all(dir, ec);
  DONE("render_session");
}
