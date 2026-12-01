// 30 Nov (build 1010: the renderer at 70 % of real time on ELECTRO, a click switching apps): a DETERMINISTIC host benchmark of the live engine's render cost on a song, and a hash
// of what it rendered, so a speed change can be shown to leave the sound bit for bit as it was. Not a ctest: a measuring tool (prof_live_callback times callbacks under a real
// background pump, so its output is not reproducible; this one is).
//   bench_live_song [seconds] [repeats]      (default 20 s of song, 5 repeats; env BENCH_SONG = a file in sounds/, default ELECTRO.thunder)
// The engine is the direct path (LiveEngine without renderAhead: one render() = one thunder_live_process of 128 frames, which is exactly what the renderer thread does per quantum).
// It loads the song and pads the way the Android shell does (song publish, renderPads, pad take / kit / publish), plays from a fixed seed, renders `seconds` of audio in quanta
// and times every quantum. Each repeat is a fresh engine. Prints per repeat: mean / p99 / max microseconds a quantum, the load (mean time / the quantum's 2.67 ms), and the
// FNV-1a 64 hash of every output sample (identical on every repeat, and before and after a change that must not change the sound).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "live_engine.h"
#include "pad_filler.h"
#include "rt/json.h"
#ifdef THUNDER_HAVE_LXR
#include "thunder/lxr_module.h"
#endif

using namespace tpa;
static std::string readFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
static int64_t nowNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
extern "C" void thunder_live_prof_dump(void);
extern "C" void thunder_live_prof_reset(void);
extern "C" __attribute__((weak)) void thunder_live_prof_dump(void) {}
extern "C" __attribute__((weak)) void thunder_live_prof_reset(void) {}

int main(int argc, char** argv) {
  const double secs = argc > 1 ? std::atof(argv[1]) : 20.0;
  const int repeats = argc > 2 ? std::atoi(argv[2]) : 5;
#ifdef THUNDER_HAVE_LXR
  thunder_lxr_module_register();
#endif
  const char* songFile = std::getenv("BENCH_SONG");
  const std::string path = std::string(THUNDER_ROOT) + "/sounds/" + (songFile ? songFile : "ELECTRO.thunder");
  const std::string proj = readFile(path);
  if (proj.empty()) { std::printf("%s not found\n", path.c_str()); return 2; }
  const std::string songT(extractMember(proj, "song")), kitT(extractMember(proj, "kit"));
  double bpm = 120, lpb = 4; { thunder::JsonDoc sd; if (sd.parse(songT)) { bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); } }
  const int quanta = std::max(1, (int)(secs * 48000 / 128));
  std::printf("%s, %.1f s (%d quanta), %d repeats\n", path.c_str(), secs, quanta, repeats);
  double bestMean = 1e30; uint64_t firstHash = 0; bool same = true;
  for (int rep = 0; rep < repeats; rep++) {
    PadSet ps; if (!renderPads(kitT, bpm, lpb, 48000, &ps)) { std::printf("renderPads failed\n"); return 2; }
    LiveEngine E; LiveEngine::Config cfg; cfg.sampleRate = 48000; cfg.maxBlock = 128; std::string err;
    if (!E.create(cfg, &err)) { std::printf("create: %s\n", err.c_str()); return 2; }
    E.startThreads();
    char e[256] = {0};
    int rc = E.call([&](thunder_live* L) {
      int r = thunder_live_song_publish(L, (const uint8_t*)songT.data(), songT.size(), nullptr, 0, 1, e, sizeof e); if (r) return r;
      for (auto& p : ps.pads) { if (p.block) { r = thunder_live_pad_take(L, p.slot, p.block, 0, p.frames, 48000.0); if (r) return r; p.block = nullptr; } r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r; }
      return thunder_live_pads_publish(L); }, 30000);
    if (rc) { std::printf("load rc %d %s\n", rc, e); return 2; }
    rc = E.call([](thunder_live* L) { thunder_live_meters_want(L, 10.0); thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = THUNDER_LIVE_NOW; po.pdc_mode = 1; po.random_seed = 7; po.spp = -1; return thunder_live_play(L, &po); }, 10000);
    if (rc) { std::printf("play rc %d\n", rc); return 2; }
    std::vector<float> o(2 * 128); std::vector<double> t((size_t)quanta);
    uint64_t h = 0xcbf29ce484222325ull;
    thunder_live_prof_reset();
    for (int q = 0; q < quanta; q++) {
      const int64_t a = nowNs(); E.render(o.data(), 128, 0); t[(size_t)q] = (double)(nowNs() - a) * 1e-3;
      const unsigned char* u = (const unsigned char*)o.data(); for (size_t i = 0; i < sizeof(float) * o.size(); i++) { h ^= u[i]; h *= 0x100000001b3ull; }
    }
    std::vector<double> s = t; std::sort(s.begin(), s.end());
    double sum = 0; for (double v : t) sum += v;
    const double mean = sum / quanta, period = 1e6 * 128 / 48000;
    std::printf("  repeat %d: quantum us mean %.1f  p50 %.1f  p99 %.1f  max %.1f   load mean %.1f%%  p99 %.1f%%   hash %016llx\n", rep, mean, s[(size_t)quanta / 2], s[(size_t)(quanta * 0.99)], s.back(),
                100 * mean / period, 100 * s[(size_t)(quanta * 0.99)] / period, (unsigned long long)h);
    if (rep == repeats - 1) {
      std::vector<int> idx((size_t)quanta); for (int i = 0; i < quanta; i++) idx[(size_t)i] = i;
      std::partial_sort(idx.begin(), idx.begin() + std::min(quanta, 10), idx.end(), [&](int a, int b) { return t[(size_t)a] > t[(size_t)b]; });
      std::printf("  slowest quanta (index: us):"); for (int i = 0; i < std::min(quanta, 10); i++) std::printf(" %d:%.0f", idx[(size_t)i], t[(size_t)idx[(size_t)i]]); std::printf("\n");
      thunder_live_prof_dump();
    }
    if (rep == 0) firstHash = h; else if (h != firstHash) same = false;
    bestMean = std::min(bestMean, mean);
    E.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 2000);
    E.stopThreads(); E.destroy();
  }
  std::printf("best mean %.1f us a quantum (%.1f%% of real time); hash %016llx%s\n", bestMean, 100 * bestMean / (1e6 * 128 / 48000), (unsigned long long)firstHash, same ? " (every repeat the same)" : " (REPEATS DIFFER: not deterministic)");
  return same ? 0 : 1;
}
