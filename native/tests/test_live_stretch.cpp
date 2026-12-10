// STRETCH in the live host (n1/live-stretch; ctest `live_stretch`). Through LiveHost, as a shell drives it:
//   1. a song with a GRANULAR (sync 2) instrument: the plan renders its stretched pad at song_publish / pads_publish (stats.stretch_renders, stretch_buffers), and both notes of a
//      play find it (notes_stretch_exact), nothing unstretched; the output is the stretched pad (correlation with stretch_render's output at the onset); stereo the same, per side;
//   2. thunder_live_bpm while playing: the new tempo's buffer is rendered BEFORE the command (renders + 1) and the notes after it are exact, never stale;
//   3. tempos nobody foresaw (60 literal TPO tempos: the plan takes 3/4 of the table, 48): the notes past the plan ask, play the nearest tempo meanwhile (notes_stretch_stale > 0,
//      notes_stretched 0), thunder_live_collect renders them, and the second pass of the song is all exact;
//   4. the budget: max_pad_bytes too small for the stretched pad: refused (stretch_refused), the notes play the pad unstretched (notes_stretched), nothing breaks;
//   5. ALLOCATION AUDIT (Linux / glibc, not under a sanitizer): every process() call of 1-3 (snapshot adoption with new stretched buffers, the asks, the stale and exact lookups) makes no
//      allocator call (malloc / calloc / realloc / free / the aligned family / operator new, which ends in malloc).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#include <execinfo.h>
#include <dlfcn.h>
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0; static thread_local char g_first[2048]; static thread_local bool g_have = false;
static void note(const char* w) { g_cnt++; if (!g_have) { g_have = true; void* bt[14]; int n = backtrace(bt, 14); char** sy = backtrace_symbols(bt, n); std::snprintf(g_first, sizeof g_first, "%s", w); for (int i = 2; i < n && std::strlen(g_first) < 1700; i++) { std::strcat(g_first, " <- "); std::strncat(g_first, sy[i], 110); } std::free(sy); } }
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) { g_on = 0; note("malloc"); g_on = 1; } return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) { g_on = 0; note("calloc"); g_on = 1; } return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) { g_on = 0; note("realloc"); g_on = 1; } return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) { g_on = 0; note("free"); g_on = 1; } __libc_free(p); }
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) note("posix_memalign"); g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) note("aligned_alloc"); g_on = on; return f(a, n); }
void* memalign(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("memalign"); if (on) note("memalign"); g_on = on; return f(a, n); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0; static char g_first[1] = {0};
#endif

#include "live_common.h"
#include "render/stretch.h"
using namespace lt;

namespace {
constexpr int kRows = 32;
// one track; `rows` rows; a C-4 note every `every` rows; tpo[y] > 0: a TPO command on row y (FXC index 19), on the note's row
std::string songJson(const std::string& inst, int bpm, int rows = kRows, int every = 16, const std::vector<int>& tpo = {}) {
  std::string s = "{\"v\":6,\"bpm\":" + std::to_string(bpm) + ",\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[" + std::to_string(rows) + "],\"insts\":[" + inst + "],\"phrases\":[[";
  for (int y = 0; y < rows; y++) {
    s += y ? "," : "";
    const bool hit = y % every == 0; const int t = y < (int)tpo.size() ? tpo[(size_t)y] : 0;
    s += "[" + std::to_string(hit ? 48 : -1) + ",-1,-1,-1,-1,0," + (t > 0 ? "19," + std::to_string(t) : "-1,-1") + ",-1,-1,-1,-1]";
  }
  return s + "]]}";
}
// case 3: two phrases of 32 rows (song rows 0 and 1), a note on every row, TPO tpo[k] on the k-th row overall
std::string song2(const std::string& inst, int bpm, const std::vector<int>& tpo) {
  std::string s = "{\"v\":6,\"bpm\":" + std::to_string(bpm) + ",\"lpb\":4,\"ntr\":8,\"song\":[[0],[1]],\"chains\":[[[0,0]],[[1,0]]],\"plen\":[32,32],\"insts\":[" + inst + "],\"phrases\":[";
  for (int p = 0; p < 2; p++) { s += p ? ",[" : "[";
    for (int y = 0; y < 32; y++) { const int k = p * 32 + y, t = k < (int)tpo.size() ? tpo[(size_t)k] : 0; s += y ? "," : ""; s += "[48,-1,-1,-1,-1,0," + (t > 0 ? "19," + std::to_string(t) : std::string("-1,-1")) + ",-1,-1,-1,-1]"; }
    s += "]"; }
  return s + "]}";
}
std::vector<float> padData(int n, int seed) { std::vector<float> p((size_t)n); uint32_t x = (uint32_t)seed * 2654435761u + 1; for (int i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; p[(size_t)i] = 0.5f * (float)std::sin(i * 0.013) + 0.2f * ((float)(x >> 8) / 16777216.0f - 0.5f); } return p; }
std::vector<float> stretched(const std::vector<float>& d, double loop, const StKey& k) {
  const int64_t N = stretch_frames(k, SR, (int64_t)1 << 30); std::vector<float> o((size_t)N, 0.0f); std::vector<int32_t> sc((size_t)stretch_scratch(k, SR, N) + 1);
  stretch_render(d.data(), (int)d.size(), SR, loop, k, o.data(), N, sc.data()); return o;
}
int onset(const std::vector<float>& v, size_t from = 0) { for (size_t i = from; i < v.size(); i++) if (v[i] != 0) return (int)i; return -1; }
double corr(const std::vector<float>& out, int at, const std::vector<float>& ref, int n) {
  double xy = 0, xx = 0, yy = 0;
  for (int i = 0; i < n && at + i < (int)out.size() && i < (int)ref.size(); i++) { const double a = out[(size_t)(at + i)], b = ref[(size_t)i]; xy += a * b; xx += a * a; yy += b * b; }
  return xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0;
}
// `quanta` process calls of 128 frames (counted by the audit), a collect() after each (as a shell's control thread would, often): output appended
// count = false: a warm-up, not counted (the first process() of a thread makes its thread_local workspace once: __cxa_thread_atexit, as the other *_alloc tests' warm-up quanta skip)
void run(Host& H, int quanta, int64_t& fr, std::vector<float>* L = nullptr, std::vector<float>* R = nullptr, bool count = true) {
  static float l[128], r[128];
  for (int i = 0; i < quanta; i++) {
    g_on = count ? 1 : 0; const int rc = H->process(l, r, 128, fr, 0); g_on = 0;
    if (rc) { std::printf("process failed %d\n", rc); std::exit(1); }
    fr += 128; if (L) L->insert(L->end(), l, l + 128); if (R) R->insert(R->end(), r, r + 128);
    H->collect(); for (auto& e : H.poll()) (void)e;
  }
}
StKey key(int mode, double bpm, double beats, int grain) { StKey k; k.mode = (uint8_t)mode; k.bpm = bpm; k.beats = beats; k.grain = (uint8_t)grain; return k; }
}  // namespace

int main() {
  const std::vector<float> pad = padData(48000, 3), padR = padData(48000, 4);
  const double loop = 1.0;
  const std::string gran = "{\"pad\":0,\"sync\":2,\"beats\":2,\"grain\":1}";

  // ---- 1. the plan; exact notes; the output is the stretched pad (mono, then stereo) ----
  for (int stereo = 0; stereo < 2; stereo++) {
    Host H(opts()); if (!H.h) return 1;
    CHECK(H.song(songJson(gran, 100)) == 0);
    CHECK(H->padSet(0, pad.data(), stereo ? padR.data() : nullptr, (int64_t)pad.size(), SR) == 0 && H->padChop(0, loop) == 0 && H->padsPublish() == 0);
    thunder_live_stats s = stats(H.h);
    CHECK(s.stretch_renders == 1 && s.stretch_buffers == 1 && s.stretch_refused == 0, "plan: renders %u buffers %u refused %u", s.stretch_renders, s.stretch_buffers, s.stretch_refused);
    int64_t fr = 0; run(H, 4, fr, nullptr, nullptr, false);
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0);
    std::vector<float> L, R; run(H, (int)(2.5 * SR / 128), fr, &L, &R);   // the 32 rows at 100 BPM last 4.8 s: both notes (rows 0 and 16, 2.4 s apart)
    s = stats(H.h);
    CHECK(s.notes_stretch_exact == 2 && s.notes_stretch_stale == 0 && s.notes_stretched == 0, "1 (stereo %d): exact %d stale %d unstretched %d", stereo, s.notes_stretch_exact, s.notes_stretch_stale, s.notes_stretched);
    const std::vector<float> ref = stretched(pad, loop, key(2, 100, 2, 1)), refR = stretched(padR, loop, key(2, 100, 2, 1));
    const int at = onset(L);
    CHECK(at >= 0 && corr(L, at, ref, 3000) > 0.999, "1 (stereo %d): left corr %.6f at %d", stereo, corr(L, at, ref, 3000), at);
    if (stereo) CHECK(corr(R, at, refR, 3000) > 0.999, "1: right corr %.6f", corr(R, at, refR, 3000));
    H->stop(THUNDER_LIVE_NOW); run(H, 8, fr);
  }
  // ---- 2. thunder_live_bpm while playing: rendered before the command; the notes after it exact ----
  {
    Host H(opts()); if (!H.h) return 1;
    CHECK(H.song(songJson(gran, 100, kRows, 8)) == 0);
    CHECK(H->padSet(0, pad.data(), nullptr, (int64_t)pad.size(), SR) == 0 && H->padChop(0, loop) == 0 && H->padsPublish() == 0);
    int64_t fr = 0; run(H, 4, fr, nullptr, nullptr, false);
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0); run(H, 100, fr);
    const uint32_t r0 = stats(H.h).stretch_renders;
    CHECK(H->bpm(137.5, THUNDER_LIVE_NOW) == 0);
    CHECK(stats(H.h).stretch_renders == r0 + 1, "2: the 137.5 BPM buffer is rendered inside bpm() (renders %u, was %u)", stats(H.h).stretch_renders, r0);
    run(H, (int)(4 * SR / 128), fr);
    const thunder_live_stats s = stats(H.h);
    CHECK(s.notes_stretch_exact >= 4 && s.notes_stretch_stale == 0 && s.notes_stretched == 0, "2: exact %d stale %d unstretched %d", s.notes_stretch_exact, s.notes_stretch_stale, s.notes_stretched);
    H->stop(THUNDER_LIVE_NOW); run(H, 8, fr);
  }
  // ---- 3. 60 literal TPO tempos (the plan takes 48): the rest ask, play stale meanwhile, then exact on the second pass ----
  {
    Host H(opts()); if (!H.h) return 1;
    std::vector<int> tpo(64, 0); for (int y = 0; y < 60; y++) tpo[(size_t)y] = 180 - y;   // 180, 179 .. 121: a note on each row, each at its own tempo
    CHECK(H.song(song2("{\"pad\":0,\"sync\":2,\"beats\":1,\"grain\":2}", 181, tpo)) == 0);
    CHECK(H->padSet(0, pad.data(), nullptr, (int64_t)pad.size(), SR) == 0 && H->padChop(0, loop) == 0 && H->padsPublish() == 0);
    thunder_live_stats s = stats(H.h);
    CHECK(s.stretch_buffers == kRenderStretch * 3 / 4, "3: the plan stops at 3/4 of the table (%u buffers)", s.stretch_buffers);
    int64_t fr = 0; run(H, 4, fr, nullptr, nullptr, false);
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0);
    run(H, (int)(64 * 60.0 / 150 / 4 * SR / 128) + 40, fr);   // one pass (about 6.4 s at ~150 BPM)
    s = stats(H.h);
    CHECK(s.notes_stretch_stale > 0 && s.notes_stretched == 0, "3 (first pass): stale %d unstretched %d exact %d", s.notes_stretch_stale, s.notes_stretched, s.notes_stretch_exact);
    CHECK(s.stretch_renders > (uint32_t)(kRenderStretch * 3 / 4), "3: the asked keys were rendered (renders %u)", s.stretch_renders);
    const int stale1 = s.notes_stretch_stale, exact1 = s.notes_stretch_exact;
    run(H, (int)(64 * 60.0 / 150 / 4 * SR / 128), fr);   // the second pass
    s = stats(H.h);
    CHECK(s.notes_stretch_stale == stale1 && s.notes_stretch_exact > exact1 + 50, "3 (second pass): stale %d (was %d) exact %d (was %d)", s.notes_stretch_stale, stale1, s.notes_stretch_exact, exact1);
    CHECK(s.stretch_ask_dropped == 0 || s.stretch_ask_dropped < 10, "3: asks dropped %u", s.stretch_ask_dropped);
    H->stop(THUNDER_LIVE_NOW); run(H, 8, fr);
  }
  const unsigned long allocs = g_cnt;
  // ---- 4. over the budget: refused, the pad unstretched ----
  {
    thunder_live_opts o = opts(); o.max_pad_bytes = pad.size() * sizeof(float) + 1000;   // the pad fits, its 2-beat stretch (1.2 s) does not
    Host H(o); if (!H.h) return 1;
    CHECK(H.song(songJson(gran, 100)) == 0);
    CHECK(H->padSet(0, pad.data(), nullptr, (int64_t)pad.size(), SR) == 0 && H->padChop(0, loop) == 0 && H->padsPublish() == 0);
    int64_t fr = 0; run(H, 4, fr, nullptr, nullptr, false);
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0); run(H, (int)(2.5 * SR / 128), fr);
    const thunder_live_stats s = stats(H.h);
    CHECK(s.stretch_buffers == 0 && s.stretch_refused >= 1 && s.notes_stretched == 2 && s.notes_played == 2, "4: buffers %u refused %u unstretched %d played %d", s.stretch_buffers, s.stretch_refused, s.notes_stretched, s.notes_played);
    H->stop(THUNDER_LIVE_NOW); run(H, 8, fr);
  }
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_STRETCH) != 0, "the caps carry STRETCH");
#ifdef ALLOC_AUDIT
  std::printf("live_stretch: %lu allocator calls on the audio path (cases 1-3)\n", allocs);
  CHECK(allocs == 0, "allocation on the audio path; first: %s", g_first);
#else
  (void)allocs; std::printf("live_stretch: allocation audit skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf(g_fail ? "test_live_stretch: %d of %d checks FAILED\n" : "test_live_stretch: %d failed of %d checks, ok\n", g_fail, g_checks);
  return g_fail ? 1 : 0;
}
