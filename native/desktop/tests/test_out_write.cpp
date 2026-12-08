// P1-1: the chunked render write (thunder:out-write with begin / chunk / end / abort, desktop_api.h): >= 100 MB in 1 MiB chunks through the real channel, the size and a hash of the file checked, the peak RSS recorded
// before and after; and the refusals (a wrong offset, an abort, an idle transfer, a page reload, too many at once, too big, a path nobody picked) leave no file behind.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include "check.h"
#include "desktop_api.h"
#include "rt/json.h"
#include "text_util.h"
#ifndef _WIN32
#include <sys/resource.h>
#endif
namespace fs = std::filesystem;
using namespace tpd;

struct FakePlat : IPlatform {
  std::string pickOpenFile(const std::string&) override { return ""; }
  std::string pickSaveFile(const std::string&, const std::string&, const std::string&, const std::string&) override { return ""; }
  void showInFolder(const std::string&) override {}
  void reloadPage() override {}
  void setPlaying(bool) override {}
  bool naturalScroll() override { return true; }
  void closeWindow(bool) override {}
  std::string knownDir(const std::string&) override { return ""; }
};

static double peakRssMb() {
#ifdef _WIN32
  return -1;
#else
  struct rusage ru; if (getrusage(RUSAGE_SELF, &ru) != 0) return -1;
#ifdef __APPLE__
  return (double)ru.ru_maxrss / (1024.0 * 1024.0);   // bytes on macOS
#else
  return (double)ru.ru_maxrss / 1024.0;              // kilobytes on Linux
#endif
#endif
}
#if defined(__SANITIZE_ADDRESS__)
#define TPD_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TPD_ASAN 1
#endif
#endif

static uint64_t fnv(uint64_t h, const uint8_t* p, size_t n) { for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; } return h; }
static void fill(std::vector<uint8_t>& b, uint64_t& s) { for (auto& c : b) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; c = (uint8_t)(s >> 24); } }
static size_t filesIn(const fs::path& d) { size_t n = 0; for (auto& e : fs::directory_iterator(d)) { (void)e; n++; } return n; }

int main() {
  FakePlat plat; std::vector<std::string> out; int64_t now = 1000;
  DesktopApi::Config cfg; cfg.nowMs = [&] { return now; };
  DesktopApi api(&plat, [&](const std::string& j) { out.push_back(j); }, cfg);
  const fs::path dir = fs::temp_directory_path() / "tpd_out_write_test"; fs::remove_all(dir); fs::create_directories(dir);
  int nid = 1;
  // one call through the channel; the reply's "v" object parsed into `d`
  auto call = [&](const std::string& path, const std::string& arg, thunder::JsonDoc& d) {
    out.clear(); api.handle("{\"ch\":\"thunder:out-write\",\"id\":" + std::to_string(nid++) + ",\"a\":[" + jsonQuote(path) + "," + arg + "]}");
    CHECK(out.size() == 1, "one reply"); if (out.empty()) return thunder::Json(); d.parse(out.back()); return d.root().get("v");
  };
  auto begin = [&](const std::string& p, uint64_t n) { thunder::JsonDoc d; thunder::Json v = call(p, "{\"op\":\"begin\",\"bytes\":" + std::to_string(n) + "}", d); return v.boolean("ok") ? (int64_t)v.num("tid") : (int64_t)-1; };
  auto beginErr = [&](const std::string& p, uint64_t n) { thunder::JsonDoc d; return std::string(call(p, "{\"op\":\"begin\",\"bytes\":" + std::to_string(n) + "}", d).str("error")); };
  auto chunk = [&](const std::string& p, int64_t tid, uint64_t o, const std::string& b64, std::string* e) { thunder::JsonDoc d; thunder::Json v = call(p, "{\"op\":\"chunk\",\"tid\":" + std::to_string(tid) + ",\"o\":" + std::to_string(o) + ",\"b64\":\"" + b64 + "\"}", d); if (e) *e = std::string(v.str("error")); return v.boolean("ok"); };
  const std::string small = base64Encode((const uint8_t*)"RIFFxxxx", 8);

  // ---- 100 MB through the channel in 1 MiB chunks ----
  { const std::string p = (dir / "big.wav").u8string(); api.allowPath(p);
    const uint64_t total = ((uint64_t)100 << 20) + 12345;   // not a multiple of the chunk
    const size_t C = 1 << 20; std::vector<uint8_t> buf(C); uint64_t seed = 88172645463325252ULL, h = 14695981039346656037ULL;
    const double before = peakRssMb();
    const int64_t tid = begin(p, total); CHECK(tid > 0, "begin gives a transfer id");
    uint64_t o = 0; bool allOk = true; int chunks = 0;
    while (o < total) {
      const size_t n = (size_t)std::min<uint64_t>(C, total - o); buf.resize(n); fill(buf, seed); h = fnv(h, buf.data(), n);
      std::string e; if (!chunk(p, tid, o, base64Encode(buf.data(), n), &e)) { allOk = false; std::printf("chunk at %llu: %s\n", (unsigned long long)o, e.c_str()); break; }
      o += n; chunks++;
    }
    CHECK(allOk && chunks == 101, "all %d chunks accepted", chunks);
    CHECK(fs::exists(p + ".tpd-" + std::to_string(tid) + ".part") && !fs::exists(p), "before end: only the temp file exists, the target is untouched");
    thunder::JsonDoc d; thunder::Json v = call(p, "{\"op\":\"end\",\"tid\":" + std::to_string(tid) + "}", d);
    CHECK(v.boolean("ok") && (uint64_t)v.num("bytes") == total, "end: ok with the byte count (%s)", out.empty() ? "" : out.back().c_str());
    const double after = peakRssMb();
    CHECK(fs::exists(p) && fs::file_size(p) == total, "the file has the announced size");
    uint64_t fh = 14695981039346656037ULL; { std::ifstream in(p, std::ios::binary); std::vector<uint8_t> r(C); while (in) { in.read((char*)r.data(), (std::streamsize)C); const size_t g = (size_t)in.gcount(); if (!g) break; fh = fnv(fh, r.data(), g); } }
    CHECK(fh == h, "the file's FNV-1a hash is the one of the bytes sent");
    CHECK(filesIn(dir) == 1 && api.openTransfers() == 0, "no temp file left, no transfer open");
    std::printf("100 MB write: %llu bytes in %d chunks; peak RSS before %.1f MB, after %.1f MB (growth %.1f MB)\n", (unsigned long long)total, chunks, before, after, after - before);
#ifndef TPD_ASAN
    if (before > 0) CHECK(after - before < 64, "peak RSS grew by %.1f MB for a 100 MB write (the one-message path needs several times that)", after - before);
#endif
    fs::remove(p); }

  // ---- the one-message form still works (same writer, temp + rename) ----
  { const std::string p = (dir / "r.wav").u8string(); api.allowPath(p); thunder::JsonDoc d; thunder::Json v = call(p, "{\"b64\":\"" + small + "\"}", d);
    CHECK(v.boolean("ok") && fs::file_size(p) == 8 && filesIn(dir) == 1, "{b64}: written, no temp left"); fs::remove(p); }

  // ---- NAT-019: a transfer id or offset that is not a safe integer is refused before any cast (1e30, -1e30, 1.5) ----
  { const std::string p = (dir / "nat019.wav").u8string();   // (chunk / end / abort name a transfer, not a path)
    for (const char* tid : {"1e30", "-1e30", "1.5"}) { thunder::JsonDoc d; thunder::Json v = call(p, std::string("{\"op\":\"chunk\",\"tid\":") + tid + ",\"o\":0,\"b64\":\"" + small + "\"}", d);
      CHECK(!v.boolean("ok") && std::string(v.str("error")).find("transfer id") != std::string::npos, "NAT-019: chunk with tid %s refused (%s)", tid, out.empty() ? "" : out.back().c_str()); }
    { thunder::JsonDoc d; thunder::Json v = call(p, "{\"op\":\"chunk\",\"tid\":1,\"o\":1e30,\"b64\":\"" + small + "\"}", d); CHECK(!v.boolean("ok") && std::string(v.str("error")).find("offset") != std::string::npos, "NAT-019: chunk at offset 1e30 refused"); }
    out.clear(); api.handle("{\"ch\":\"thunder:out-write\",\"id\":1e30,\"a\":[\"x\",{\"op\":\"abort\",\"tid\":1}]}");
    CHECK(out.size() <= 1 && (out.empty() || out.back().find("1e30") == std::string::npos), "NAT-019: a request id of 1e30 is not cast (%s)", out.empty() ? "no reply" : out.back().c_str()); }
  // ---- refusals leave no file ----
  { const std::string p = (dir / "bad.wav").u8string(); api.allowPath(p); std::string e;
    int64_t t = begin(p, 16); CHECK(t > 0, "begin");
    CHECK(chunk(p, t, 0, small, &e), "first 8 bytes");
    CHECK(!chunk(p, t, 4, small, &e) && e.find("out of order") != std::string::npos, "a wrong offset is refused (%s)", e.c_str());
    CHECK(api.openTransfers() == 0 && filesIn(dir) == 0 && !fs::exists(p), "a wrong offset ends the transfer and deletes the temp file");
    CHECK(!chunk(p, t, 8, small, &e) && !e.empty(), "a chunk for a dead transfer is refused");

    t = begin(p, 16); chunk(p, t, 0, small, &e); thunder::JsonDoc d; thunder::Json v = call(p, "{\"op\":\"abort\",\"tid\":" + std::to_string(t) + "}", d);
    CHECK(v.boolean("ok") && api.openTransfers() == 0 && filesIn(dir) == 0, "abort deletes the temp file");

    t = begin(p, 16); chunk(p, t, 0, small, &e); thunder::JsonDoc d2; v = call(p, "{\"op\":\"end\",\"tid\":" + std::to_string(t) + "}", d2);
    CHECK(!v.str("error").empty() && api.openTransfers() == 0 && filesIn(dir) == 0 && !fs::exists(p), "end before all announced bytes arrived: refused, nothing left");

    t = begin(p, 4); CHECK(!chunk(p, t, 0, small, &e) && e.find("more data") != std::string::npos && filesIn(dir) == 0, "more data than announced: refused, nothing left");
    t = begin(p, 8); chunk(p, t, 0, "!!!notbase64", &e); CHECK(!e.empty() && filesIn(dir) == 0, "bad base64: refused, nothing left");
    t = begin(p, 8); thunder::JsonDoc d3; v = call(p, "{\"op\":\"chunk\",\"tid\":" + std::to_string(t) + "}", d3); CHECK(!v.str("error").empty() && api.openTransfers() == 0 && filesIn(dir) == 0, "a chunk with no data ends the transfer");

    // idle: tick() after kOutIdleMs drops it
    t = begin(p, 16); chunk(p, t, 0, small, &e); now += kOutIdleMs - 1; api.tick(); CHECK(api.openTransfers() == 1, "not yet idle");
    now += 2; api.tick(); CHECK(api.openTransfers() == 0 && filesIn(dir) == 0, "an idle transfer is dropped and its temp file deleted");
    // a chunk keeps it alive
    t = begin(p, 24); chunk(p, t, 0, small, &e); now += kOutIdleMs - 1; chunk(p, t, 8, small, &e); now += kOutIdleMs - 1; api.tick(); CHECK(api.openTransfers() == 1, "a chunk renews the idle timer"); api.onLoadStart();
    CHECK(api.openTransfers() == 0 && filesIn(dir) == 0, "a page reload drops open transfers and deletes their temp files");

    // limits
    const int64_t a = begin(p, 8), b = begin(p, 8); CHECK(a > 0 && b > 0, "two transfers at once");
    CHECK(beginErr(p, 8).find("too many") != std::string::npos, "a third is refused"); api.onLoadStart();
    CHECK(beginErr(p, kMaxOutBytes + 1).find("too large") != std::string::npos && api.openTransfers() == 0, "a transfer over 512 MiB is refused up front");
    CHECK(beginErr((dir / "x.exe").u8string(), 8) != "" && filesIn(dir) == 0, "only .wav .zip .mid .json .txt .thunder");
    CHECK(beginErr((dir / "never-picked.wav").u8string(), 8).find("not allowed") != std::string::npos && filesIn(dir) == 0, "a path out-pick never returned is refused");
    { const std::string q = (dir / "nodir" / "x.wav").u8string(); api.allowPath(q); CHECK(!beginErr(q, 8).empty() && api.openTransfers() == 0, "a folder that is not there: refused"); }
    // end replaces an existing file only when the whole render arrived
    { std::ofstream(p, std::ios::binary) << "old"; t = begin(p, 16); chunk(p, t, 0, small, &e); api.onLoadStart(); thunder::JsonDoc d4; v = call(p, "{\"op\":\"end\",\"tid\":" + std::to_string(t) + "}", d4);
      std::ifstream in(p, std::ios::binary); std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      CHECK(!v.str("error").empty() && got == "old" && filesIn(dir) == 1, "an aborted render leaves the earlier file as it was"); }
  }
  // destroying the api with a transfer open deletes its temp file
  { fs::remove_all(dir); fs::create_directories(dir); const std::string p = (dir / "z.wav").u8string();
    { DesktopApi a2(&plat, [&](const std::string& j) { out.push_back(j); }, cfg); a2.allowPath(p); out.clear(); a2.handle("{\"ch\":\"thunder:out-write\",\"id\":1,\"a\":[" + jsonQuote(p) + ",{\"op\":\"begin\",\"bytes\":8}]}"); CHECK(a2.openTransfers() == 1 && filesIn(dir) == 1, "a transfer is open"); }
    CHECK(filesIn(dir) == 0, "shutdown deletes half-written temp files"); }
  fs::remove_all(dir);
  DONE("out_write");
}
