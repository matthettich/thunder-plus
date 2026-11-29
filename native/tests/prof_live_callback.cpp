// F4d (docs/port/SCREENOFF-NOTES.md): where the live engine's time goes, per callback and per quantum, on ELECTRO.
// Not a ctest: a measuring tool. It loads sounds/ELECTRO.thunder the way the Android shell's nativeLoadProject does (song publish,
// renderPads, pad take / kit / publish), plays the song, and then calls LiveEngine::render back to back (no sleeping) with a fixed
// callback size, timing every call. With THUNDER_LIVE_PROF built in (live_host.cpp) it also prints the per-stage time of the quantum.
//   prof_live_callback [frames-per-callback ...]   (default: 96 128 768 4800)
// Output per size: calls, mean / p50 / p99 / max callback time, mean load (time / period), peak load, and the busiest quanta.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "live_engine.h"
#include "pad_filler.h"
#include "rt/json.h"
using namespace tpa;
static std::string readFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
static int64_t nowNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
extern "C" void thunder_live_prof_dump(void);   // live_host.cpp, THUNDER_LIVE_PROF only (a weak no-op otherwise)
extern "C" void thunder_live_prof_reset(void);
extern "C" __attribute__((weak)) void thunder_live_prof_dump(void) {}
extern "C" __attribute__((weak)) void thunder_live_prof_reset(void) {}

int main(int argc, char** argv) {
  std::vector<int> sizes; for (int i = 1; i < argc; i++) sizes.push_back(std::atoi(argv[i]));
  if (sizes.empty()) sizes = {96, 128, 768, 4800};
  const char* songFile = std::getenv("PROF_SONG"); const std::string path = std::string(THUNDER_ROOT) + "/sounds/" + (songFile ? songFile : "ELECTRO.thunder");
  const std::string proj = readFile(path);
  const std::string songT(extractMember(proj, "song")), kitT(extractMember(proj, "kit"));
  double bpm = 120, lpb = 4; { thunder::JsonDoc sd; if (sd.parse(songT)) { bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); } }
  PadSet ps; if (!renderPads(kitT, bpm, lpb, 48000, &ps)) { std::printf("renderPads failed\n"); return 2; }
  std::printf("%s: %zu pads (%d dry), bpm %.1f\n", path.c_str(), ps.pads.size(), ps.dry, bpm);
  LiveEngine E; LiveEngine::Config cfg; cfg.sampleRate = 48000; cfg.maxBlock = 4800; std::string err;
  if (!E.create(cfg, &err)) { std::printf("create: %s\n", err.c_str()); return 2; }
  E.startThreads();
  // a background callback while the control thread publishes (E_BUSY is retried after callbacks)
  std::atomic<bool> pump{true}; std::thread bg([&] { std::vector<float> o(2 * 480); int64_t w = 1; while (pump.load()) { E.render(o.data(), 480, w); w += 10000000; std::this_thread::sleep_for(std::chrono::milliseconds(2)); } });
  char e[256] = {0};
  int rc = E.call([&](thunder_live* L) {
    int r = thunder_live_song_publish(L, (const uint8_t*)songT.data(), songT.size(), nullptr, 0, 1, e, sizeof e); if (r) return r;
    for (auto& p : ps.pads) { if (p.block) { r = thunder_live_pad_take(L, p.slot, p.block, 0, p.frames, 48000.0); if (r) return r; p.block = nullptr; } r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r; }
    return thunder_live_pads_publish(L); }, 30000);
  if (rc) { std::printf("load rc %d %s\n", rc, e); return 2; }
  rc = E.call([](thunder_live* L) { thunder_live_meters_want(L, 10.0); thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = THUNDER_LIVE_NOW; po.pdc_mode = 1; po.random_seed = 7; po.spp = -1; return thunder_live_play(L, &po); }, 10000);
  if (rc) { std::printf("play rc %d\n", rc); return 2; }
  for (int i = 0; i < 300 && E.statusJson().find("\"state\":1") == std::string::npos; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  // PROF_IDLE=1: measure the STOPPED engine (the Fold's 29 Nov reading: the same load with 0 voices). The song has played for a moment first, as on the phone, so every effect and chain is built.
  if (std::getenv("PROF_IDLE") && std::atoi(std::getenv("PROF_IDLE"))) { std::this_thread::sleep_for(std::chrono::milliseconds(500)); const int sr = E.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 2000); if (sr) { std::printf("stop rc %d: not measuring a stopped engine\n", sr); return 2; } std::this_thread::sleep_for(std::chrono::milliseconds(1500)); std::printf("IDLE: transport stopped\n"); }
  pump = false; bg.join();
  const double secs = std::getenv("PROF_SECS") ? std::atof(std::getenv("PROF_SECS")) : 8.0;
  int64_t wall = 2000000000LL;
  const int mode = std::getenv("PROF_MODE") ? std::atoi(std::getenv("PROF_MODE")) : 0;   // 0 back to back; 1 sleep one period between calls (real time); 2 also evict the caches between calls (16 MiB touched)
  std::vector<char> junk(16 << 20, 1); volatile long sink = 0;
  for (int n : sizes) {
    std::vector<float> o(2 * (size_t)n);
    const int calls = std::max(1, (int)(secs * 48000 / n));
    std::vector<double> t(calls);
    thunder_live_prof_reset();
    int64_t due = nowNs();
    for (int i = 0; i < calls; i++) {
      if (mode >= 2) { long z = 0; for (size_t k = 0; k < junk.size(); k += 64) { junk[k]++; z += junk[k]; } sink = sink + z; }
      if (mode >= 1) { due += (int64_t)(1e9 * n / 48000); while (nowNs() < due) std::this_thread::sleep_for(std::chrono::microseconds(100)); }
      const int64_t a = nowNs(); E.render(o.data(), n, wall); t[i] = (double)(nowNs() - a) * 1e-6; wall += (int64_t)(1e9 * n / 48000); }
    const double period = 1000.0 * n / 48000; std::vector<double> s = t; std::sort(s.begin(), s.end());
    double sum = 0; for (double v : t) sum += v;
    std::printf("\n== %d frames (%.2f ms period), %d calls\n   callback ms: mean %.3f  p50 %.3f  p90 %.3f  p99 %.3f  max %.3f\n   load: mean %.0f%%  p99 %.0f%%  peak %.0f%%\n", n, period, calls,
                sum / calls, s[calls / 2], s[(size_t)(calls * 0.9)], s[(size_t)(calls * 0.99)], s.back(), 100 * sum / calls / period, 100 * s[(size_t)(calls * 0.99)] / period, 100 * s.back() / period);
    { std::vector<int> idx(calls); for (int i = 0; i < calls; i++) idx[i] = i; std::sort(idx.begin(), idx.end(), [&](int a, int b) { return t[a] > t[b]; });
      std::printf("   slowest calls (index: ms):"); for (int i = 0; i < std::min(calls, 12); i++) std::printf(" %d:%.2f", idx[i], t[idx[i]]); std::printf("\n");
      int over = 0; for (double v : t) if (v > 2 * s[calls / 2]) over++; std::printf("   calls over 2x the median: %d (%.1f%%)\n", over, 100.0 * over / calls); }
    thunder_live_prof_dump();
  }
  std::printf("\nstats %s\n", E.statsJson().c_str());
  E.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 2000);
  E.stopThreads(); E.destroy();
  return 0;
}
