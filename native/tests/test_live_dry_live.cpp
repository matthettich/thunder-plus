// N3 (ctest `live_dry_live`): LIVE ENGINES ON THE DRY PATH (live.h DRY NOTES, "live engines on the dry path"; live/dry_live.h). 1 the API and the four places; 2 level and sound: a flat track's note, by hand and in a song;
// 3 chords; 4 a knob in the held note; 5 tie, release, sleep, retrigger; 6 pads and voices apart; 7 another engine under a held note, many replaced; 8 the song does not notice; 9 the waves screen's edits; 10 the cost; 11 allocation.
#include <algorithm>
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
static int g_on = 0; static unsigned long g_cnt = 0; static char g_first[1]; static bool g_have = false;
#endif

#include "live_common.h"
#include "engine/pumpsynth.h"
#include "live/dry_live.h"
#include "render/live_cfg.h"
#include <chrono>
using namespace lt;
static double peakOf(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }
static double maxDiff(const std::vector<float>& x, const std::vector<float>& y) { double d = x.size() == y.size() ? 0 : 99; for (size_t i = 0; i < x.size() && i < y.size(); i++) d = std::max(d, (double)std::fabs(x[i] - y[i])); return d; }
static thunder_live_dry_note dn(int voice, int pad, double note = 48, uint32_t flags = THUNDER_LIVE_DRY_NOLIM) {
  thunder_live_dry_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = voice; n.pad = pad; n.pan = -1; n.flags = flags; n.note = note; n.vel = 1; n.from = -1; n.at = -1; return n; }
static int on(Host& H, const thunder_live_dry_note& n) { return H.h->noteOnDry(&n); }
static const char* kWaves = "{\"engine\":\"wavesl\",\"level\":0,\"tune\":0,\"drive\":0,\"wavesl\":{\"bus\":1,\"vel\":100},\"waves\":{\"modules\":[{\"id\":\"h\",\"type\":\"hostIn\",\"params\":{}},{\"id\":\"v\",\"type\":\"vco\",\"params\":{\"wave\":1}},"
  "{\"id\":\"e\",\"type\":\"adsr\",\"params\":{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}},{\"id\":\"g\",\"type\":\"vca\",\"params\":{}},{\"id\":\"o\",\"type\":\"out\",\"params\":{}}],\"cables\":[{\"from\":[\"h\",\"pitch\"],\"to\":[\"v\",\"pitch\"]},"
  "{\"from\":[\"h\",\"gate\"],\"to\":[\"e\",\"gate\"]},{\"from\":[\"v\",\"out\"],\"to\":[\"g\",\"in\"]},{\"from\":[\"e\",\"out\"],\"to\":[\"g\",\"cv\"]},{\"from\":[\"g\",\"out\"],\"to\":[\"o\",\"in\"]}]}}";
struct Kind { const char* name; int kind; const char* js; const char* js2; bool lanes; };   // js2: other values, the same engine
static std::vector<Kind> kinds() {
  std::vector<Kind> k = {
    {"bass", THUNDER_RENDER_LIVE_BASS, "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":600}}", "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.4,\"bass\":{\"cut\":2400}}", false},
    {"vox", THUNDER_RENDER_LIVE_VOX, "{\"engine\":\"vox\",\"level\":0,\"tune\":0,\"drive\":0,\"vox\":{\"txt\":\"la\"}}", "{\"engine\":\"vox\",\"level\":-6,\"tune\":0,\"drive\":0,\"vox\":{\"txt\":\"la\"}}", true},
    {"acid", THUNDER_RENDER_LIVE_ACID, "{\"engine\":\"acid\",\"level\":0,\"tune\":0,\"drive\":0,\"acid\":{}}", "{\"engine\":\"acid\",\"level\":0,\"tune\":0,\"drive\":0.5,\"acid\":{\"cut\":3000}}", false},
    {"mach", THUNDER_RENDER_LIVE_MACH, "{\"engine\":\"mach\",\"level\":0,\"tune\":0,\"drive\":0,\"mach\":{}}", "{\"engine\":\"mach\",\"level\":-8,\"tune\":0,\"drive\":0.5,\"mach\":{}}", false},
    {"waves", THUNDER_RENDER_LIVE_WAVES, kWaves, nullptr, true}};
  if (psyn_live_available()) { k.push_back({"pump MONO", THUNDER_RENDER_LIVE_PSYN, "{\"engine\":\"pmonol\",\"level\":0,\"tune\":0,\"drive\":0,\"pmonol\":{}}", "{\"engine\":\"pmonol\",\"level\":-6,\"tune\":0,\"drive\":0.4,\"pmonol\":{\"cutoff\":700}}", true});
    k.push_back({"pump POLY", THUNDER_RENDER_LIVE_PSYN, "{\"engine\":\"ppolyl\",\"level\":0,\"tune\":0,\"drive\":0,\"ppolyl\":{}}", "{\"engine\":\"ppolyl\",\"level\":-6,\"tune\":0,\"drive\":0.4,\"ppolyl\":{\"cutoff\":900}}", true}); }
  else std::printf("live_dry_live: no pump library in this build: its twins are skipped\n");
  return k; }
static int live(Host& H, int pad, const Kind& k, const char* js = nullptr, double bpm = 120) { const char* j = js ? js : k.js; return H.h->dryPadLive(pad, k.kind, (const uint8_t*)j, std::strlen(j), bpm); }
static int songLive(Host& H, int pad, const Kind& k, const char* js = nullptr) { const char* j = js ? js : k.js; thunder_render_live_params q; std::memset(&q, 0, sizeof q); q.size = sizeof q; q.track_mask = 1; return H.h->padLive(pad, k.kind, (const uint8_t*)j, std::strlen(j), &q); }
static DryLive& D(Host& H) { return H.h->dryForTestMut().live(); }

int main() {
  const std::vector<Kind> K = kinds(); const Kind& bass = K[0]; PadSet ps;
  // 1 the API, the four places ------------------------------------------------------------------------------------------------------------------------------------------------------------------
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_DRY_LIVE) != 0, "cap DRY_LIVE");
  {
    Host H(opts()); if (!H.h) return 1; int32_t p[8]; std::vector<float> l, r; int64_t f = 0;
    CHECK(live(H, -1, bass) == THUNDER_LIVE_E_ARG && live(H, 256, bass) == THUNDER_LIVE_E_ARG && live(H, 0, bass, "{") == THUNDER_LIVE_E_ARG && live(H, 0, bass, nullptr, 0) == THUNDER_LIVE_E_ARG && live(H, 0, bass, nullptr, NAN) == THUNDER_LIVE_E_ARG
      && H.h->dryPadLive(0, 99, (const uint8_t*)"{}", 2, 120) == THUNDER_LIVE_E_ARG && H.h->dryPadLive(0, 1, nullptr, 0, 120) == THUNDER_LIVE_E_ARG && H.h->dryPadClear(-2) == THUNDER_LIVE_E_ARG && H.h->dryPads(nullptr, 1) == THUNDER_LIVE_E_ARG, "bounds");
    CHECK(thunder_live_dry_pad_live(nullptr, 0, 1, (const uint8_t*)"{}", 2, 120) != 0 && thunder_live_dry_pad_clear(nullptr, 0) != 0 && thunder_live_dry_pads(nullptr, p, 8) < 0, "null");
    CHECK(H.h->dryPads(p, 8) == 0, "none live");
    for (int i = 0; i < 4; i++) CHECK(live(H, 10 + i, bass) == 0, "pad %d", 10 + i);
    H.run(l, r, 128, 128, f); CHECK(live(H, 10, bass) == 0, "10 again: used now"); CHECK(live(H, 14, bass) == 0, "a fifth"); H.run(l, r, 128, 128, f);
    CHECK(H.h->dryPads(p, 8) == 4 && D(H).has(10) && !D(H).has(11) && D(H).has(12) && D(H).has(13) && D(H).has(14), "the one asked for longest ago (11) made room");
    CHECK(H.h->dryPadClear(12) == 0 && H.h->dryPads(p, 8) == 3, "clear one"); CHECK(live(H, 13, bass, "{\"engine\":\"nope\"}") == THUNDER_LIVE_E_ARG && H.h->dryPads(p, 8) == 2, "a refused voice: not live any more"); CHECK(H.h->dryPadClear(-1) == 0 && H.h->dryPads(p, 8) == 0, "clear all");
    H.run(l, r, 128, 128, f); CHECK(!D(H).has(10) && !D(H).awake() && peakOf(l, 0, l.size()) == 0, "gone, silent");
    // no audio thread takes the messages: E_BUSY, never a lost one
    int busy = 0; for (int i = 0; i < 100; i++) { const int rc = live(H, i, bass); if (rc == THUNDER_LIVE_E_BUSY) busy++; else CHECK(rc == 0, "rc %d", rc); } CHECK(busy > 50, "busy %d", busy);
    H.run(l, r, 256, 128, f); CHECK(live(H, 7, bass) == 0, "and on it goes");
  }
  // 2 LEVEL AND SOUND: the same live pad on a flat track, played by hand, and by a song ----------------------------------------------------------------------------------------------------------
  for (const Kind& k : K) {
    std::vector<float> a, ar, b, br, s, sr, c, cr; const int N = 40000; int64_t f = 128;
    { Host H(opts()); H.loadPads(ps); H.h->padsPublish(); CHECK(songLive(H, 0, k) == 0, "%s: pad_live", k.name); std::vector<float> x, y; H.run(x, y, 6784, 128, f); CHECK(H.h->noteOn(0, 0, 45, 0.7, 90, -1, 0, 7000) == 0, "on"); H.run(a, ar, 20000, 480, f); H.h->noteOff(0, 0, -1); H.run(a, ar, N, 480, f); }
    f = 128; { Host H(opts()); CHECK(live(H, 0, k) == 0, "%s: dry_pad_live", k.name); std::vector<float> x, y; H.run(x, y, 6784, 128, f); auto n = dn(9, 0, 45); n.pan = 90; n.vel = 0.7; n.at = 7000; on(H, n); H.run(b, br, 20000, 480, f); H.h->noteOffDry(1u << 9, 0, -1); H.run(b, br, N, 480, f); }
    if (k.kind == THUNDER_RENDER_LIVE_PSYN || k.kind == THUNDER_RENDER_LIVE_WAVES) std::printf("live_dry_live 2: %s: a hand note's velocity is the engine's on a track, the level here: %g, %g\n", k.name, peakOf(a, 0, a.size()), peakOf(b, 0, b.size()));
    else CHECK(peakOf(a, 0, a.size()) > 0.02 && maxDiff(a, b) == 0 && maxDiff(ar, br) == 0, "%s: no song, no pads: the flat track's note, bit for bit (diff %g, peak %g)", k.name, maxDiff(a, b), peakOf(a, 0, a.size()));
    std::string rows; for (int y = 0; y < 16; y++) rows += std::string(y ? "," : "") + "[" + std::to_string(y == 1 ? 45 : -1) + ",-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
    const std::string song = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[16],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[" + rows + "]]}";
    f = 128; { Host H(opts()); CHECK(H.song(song) == 0, "song"); H.loadPads(ps); H.h->padsPublish(); songLive(H, 0, k); std::vector<float> x, y; H.run(x, y, 512, 128, f); H.h->play(playOpts(THUNDER_LIVE_NOW)); H.run(s, sr, 30000, 128, f); }
    f = 128; { Host H(opts()); live(H, 0, k); std::vector<float> x, y; H.run(x, y, 512, 128, f); auto n = dn(0, 0, 45); n.at = 640 + 6000; on(H, n); H.run(c, cr, 30000, 128, f); }
    // (the song's play starts a little after 640 by its own lead: the same samples at one lag)
    size_t is = 0, ic = 0; while (is < s.size() && s[is] == 0) is++; while (ic < c.size() && c[ic] == 0) ic++;
    double d = 0, pk = 0; for (size_t i = 0; is + i < s.size() && ic + i < c.size(); i++) { d = std::max(d, (double)std::fabs(s[is + i] - c[ic + i])); pk = std::max(pk, (double)std::fabs(s[is + i])); }
    std::printf("live_dry_live 2: %s: song against dry: peak %g, largest difference %g, starts %zu / %zu\n", k.name, pk, d, is, ic);
    CHECK(pk > 0.02 && d < 2e-3 * pk, "%s: the song's own note, level and sound (diff %g of %g)", k.name, d, pk);
  }
  // 3 a chord, against the same chord on a track; with no POLY the note takes the engine over -------------------------------------------------------------------------------------------------------
  for (const Kind& k : K) if (k.lanes) {
    std::vector<float> a, ar, b, br; int64_t f = 128; const int t[3] = {45, 49, 52};
    { Host H(opts()); H.loadPads(ps); H.h->padsPublish(); songLive(H, 0, k); H.run(a, ar, 512, 128, f); for (int i = 0; i < 3; i++) { H.h->noteOn(0, 0, t[i], 1, -1, i, 1, f + 40); H.run(a, ar, 384, 128, f); } H.run(a, ar, 9600, 480, f); H.h->noteOff(0, 2, -1); H.run(a, ar, 30000, 480, f); }
    f = 128; { Host H(opts()); live(H, 0, k); H.run(b, br, 512, 128, f); for (int i = 0; i < 3; i++) { auto n = dn(5 + i, 0, t[i], THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_POLY); n.at = f + 40; on(H, n); H.run(b, br, 384, 128, f); } H.run(b, br, 9600, 480, f); H.h->noteOffDry(1u << 6, 0, -1); H.run(b, br, 30000, 480, f);
      CHECK(D(H).holds(5) && !D(H).holds(6) && D(H).holds(7), "%s: two of three held", k.name);
      on(H, dn(20, 0, 40)); H.run(b, br, 480, 480, f); CHECK(D(H).holds(20) && !D(H).holds(5) && !D(H).holds(7), "%s: a mono note takes the pad over", k.name); b.resize(b.size() - 480); br.resize(br.size() - 480); }
    CHECK(maxDiff(a, b) == 0 && maxDiff(ar, br) == 0 && peakOf(a, 0, a.size()) > 0.02, "%s: a chord as on a track (diff %g)", k.name, maxDiff(a, b));
  }
  // 4 A KNOB while it sounds: heard at once, as on a track; no new engine ----------------------------------------------------------------------------------------------------------------------------
  for (const Kind& k : K) if (k.js2) {
    std::vector<float> a, ar, b, br, c, cr; int64_t f = 128;
    { Host H(opts()); H.loadPads(ps); H.h->padsPublish(); songLive(H, 0, k); H.run(a, ar, 512, 128, f); H.h->noteOn(0, 0, 45, k.kind == THUNDER_RENDER_LIVE_ACID ? 0.7 : 1, -1, -1, 0, -1);   // (acid: a hand note at 0.75 or more is accented)
      H.run(a, ar, 9600, 480, f); songLive(H, 0, k, k.js2); H.run(a, ar, 14400, 480, f); }
    for (int e = 0; e < 2; e++) { f = 128; Host H(opts()); live(H, 0, k); auto& L = e ? c : b; auto& R = e ? cr : br; H.run(L, R, 512, 128, f); { auto n = dn(0, 0, 45); if (k.kind == THUNDER_RENDER_LIVE_ACID) n.vel = 0.7; on(H, n); } H.run(L, R, 9600, 480, f); const LivePool* p = D(H).poolOf(0); if (!e) CHECK(live(H, 0, k, k.js2) == 0, "knob"); H.run(L, R, 14400, 480, f); CHECK(D(H).poolOf(0) == p && D(H).tails() == 0, "%s: the same engine", k.name); }
    double d = 0; for (size_t i = 512 + 9600; i < b.size(); i++) d = std::max(d, (double)std::fabs(b[i] - c[i]));
    CHECK(maxDiff(a, b) == 0 && d > 0.005, "%s: a knob in the held note, as on a track (diff %g), and it is heard (%g)", k.name, maxDiff(a, b), d);
  }
  // 5 TIE: the song's slide (a pool of its own is the reference), its level kept; release; retrigger ----------------------------------------------------------------------------------------------------
  for (const Kind& k : K) {
    std::vector<float> a((size_t)48000), ar((size_t)48000), b, br;
    { LivePadConfig cfg; thunder_render_live_params q; std::memset(&q, 0, sizeof q); q.size = sizeof q; q.track_mask = 1; CHECK(live_pad_config(k.kind, (const uint8_t*)k.js, std::strlen(k.js), &q, &cfg) == LiveCfgErr::Ok, "cfg"); LivePool P(SR); P.addPad(0, cfg); P.setTime(0); P.render(nullptr, nullptr, 128, 0);
      for (int64_t fr = 0; fr < 48000; fr += 128) { P.setTime((double)(128 + fr) / SR); const double t = ((double)(128 + fr) - 0.01) / SR; SeqEvent e; e.type = SEV_NOTE; e.track = 0; e.pad = 0; e.ii = -1; e.vel = 1; e.gain = 0.7; e.vc = -1; e.pan = 128; e.col = 0; e.t = t;
        if (fr == 0) { e.rate = std::pow(2.0, -3.0 / 12); P.note(e, 0, 120, nullptr); } if (fr == 12800) { e.has = SH_SLIDE; e.slideFrom = std::pow(2.0, -3.0 / 12); e.slideDur = 0.1; e.rate = std::pow(2.0, 4.0 / 12); P.note(e, 0, 120, nullptr); }
        if (fr == 25600) P.releaseHeld(t);
        float* L[kVoiceTracks] = {&a[(size_t)fr]}; float* R[kVoiceTracks] = {&ar[(size_t)fr]}; P.render(L, R, 128, 128 + fr); } }
    int64_t f = 0; Host H(opts()); live(H, 0, k); H.run(b, br, 128, 128, f); b.clear(); br.clear(); auto n = dn(3, 0, 45); n.vel = 0.7; on(H, n); H.run(b, br, 12800, 128, f); auto t = dn(3, 0, 52, THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_TIE); t.glide = 0.1; on(H, t); H.run(b, br, 12800, 128, f);
    CHECK(std::fabs(D(H).poolOf(0)->debugRateAt(0, 0, 0, (double)f / SR) - std::pow(2.0, 4.0 / 12)) < 1e-9 && H.h->dryForTest().voices() == 1, "%s: one voice, at the new pitch", k.name);
    H.h->noteOffDry(1u << 3, 0, -1); H.run(b, br, 48000 - 25600, 128, f);
    CHECK(maxDiff(a, b) < 1e-5, "%s: tie and release: the song's slide (diff %g)", k.name, maxDiff(a, b));
    const uint64_t pk = 0; (void)pk; on(H, t); std::vector<float> z, zr; H.run(z, zr, 48000 * 6, 480, f); CHECK(H.h->dryForTest().voices() == 0, "%s: a tie with no held note is nothing", k.name);
    CHECK(!D(H).awake() && !H.h->dryForTest().busy(), "%s: asleep after its release", k.name);
    // asleep for six seconds, then a note: as the first one
    std::vector<float> w, wr; on(H, n); H.run(w, wr, 12800, 128, f); b.resize(12800); double p0 = peakOf(b, 0, 12800), p1 = peakOf(w, 0, 12800); CHECK(p1 > 0.5 * p0 && p1 < 2 * p0, "%s: after a sleep it sounds as before (%g, %g)", k.name, p0, p1);
    on(H, n); on(H, n); H.run(w, wr, 4800, 480, f); CHECK(H.h->dryForTest().voices() == 1, "%s: a retrigger is one voice", k.name); H.h->noteOffDry(1u << 3, 1, -1); H.run(w, wr, 48000 * 6, 480, f); CHECK(H.h->dryForTest().voices() == 0, "%s: cut lets go", k.name);
  }
  // 6 pads do not touch each other; a voice moves between a live pad and a buffer pad --------------------------------------------------------------------------------------------------------------------
  {
    std::vector<float> a, ar, b, br, c, cr; const Kind& acid = K[2];
    for (int w = 0; w < 3; w++) { Host H(opts()); int64_t f = 128; live(H, 0, bass); live(H, 1, acid); auto& L = w == 0 ? a : w == 1 ? b : c; auto& R = w == 0 ? ar : w == 1 ? br : cr; H.run(L, R, 512, 128, f); if (w != 1) on(H, dn(0, 0, 40)); if (w != 0) on(H, dn(1, 1, 52)); H.run(L, R, 24000, 480, f); if (w != 0) H.h->noteOffDry(2, 0, -1); H.run(L, R, 24000, 480, f); }
    double d = 0; for (size_t i = 0; i < a.size(); i++) d = std::max(d, (double)std::fabs(a[i] + b[i] - c[i])); CHECK(d < 1e-6 && peakOf(a, 0, a.size()) > 0.02 && peakOf(b, 0, b.size()) > 0.02, "two pads: their sum (diff %g)", d);
    Host H(opts()); H.loadPads(ps); H.h->padsPublish(); live(H, 0, bass); int64_t f = 128; std::vector<float> l, r; H.run(l, r, 512, 128, f);
    on(H, dn(4, 0, 40)); H.run(l, r, 4800, 480, f); CHECK(D(H).holds(4), "live"); on(H, dn(4, 12, 48)); H.run(l, r, 480, 480, f); CHECK(!D(H).holds(4) && H.h->dryForTest().pool().active() == 1, "the buffer note lets the live one go");
    on(H, dn(4, 0, 40)); H.run(l, r, 9600, 480, f); CHECK(D(H).holds(4) && H.h->dryForTest().pool().active() == 0, "and back"); H.h->dryPadClear(0); H.run(l, r, 480, 480, f); on(H, dn(4, 0, 48)); H.run(l, r, 480, 480, f); CHECK(H.h->dryForTest().pool().active() == 1, "cleared: the pad's buffer plays");
  }
  // 7 ANOTHER ENGINE while a note is held: it rings on until its off; many of them; everything comes back --------------------------------------------------------------------------------------------------
  {
    Host H(opts()); int64_t f = 128; std::vector<float> l, r; live(H, 0, bass); H.run(l, r, 512, 128, f); on(H, dn(0, 0, 40)); H.run(l, r, 4800, 480, f); CHECK(live(H, 0, K[2]) == 0, "acid now"); size_t z = l.size(); H.run(l, r, 24000, 480, f);
    CHECK(D(H).tails() == 1 && peakOf(l, z + 12000, l.size()) > 0.01, "the held bass rings on"); on(H, dn(1, 0, 52)); H.run(l, r, 4800, 480, f); CHECK(D(H).holds(0) && D(H).holds(1), "both"); H.h->noteOffDry(3, 0, -1); H.run(l, r, 48000 * 6, 480, f); CHECK(D(H).tails() == 0 && !D(H).awake(), "both gone");
    int most = 0; float jump = 0; z = l.size(); for (int i = 0; i < 60; i++) { CHECK(live(H, 0, i & 1 ? K[2] : bass) == 0, "swap %d", i); on(H, dn(i % 32, 0, 40 + i % 12)); H.run(l, r, i % 3 ? 960 : 1920, 480, f); most = std::max(most, D(H).tails()); }
    (void)jump; CHECK(most >= 3 && most <= kDryTailsSoft + 2, "held notes pile up to %d tails, no more", most); H.h->noteOffDry(0xFFFFFFFFu, 0, -1); H.run(l, r, 48000 * 6, 480, f); H.h->collect(); CHECK(D(H).tails() == 0 && !D(H).awake(), "all let go");
    for (int i = 0; i < 40; i++) { CHECK(live(H, i, i & 1 ? K[2] : bass) == 0, "%d in one quantum's time", i); on(H, dn(i % 32, i, 40)); if (i % 12 == 11) H.run(l, r, 128, 128, f); } H.run(l, r, 128, 128, f); H.h->collect(); CHECK(D(H).tails() <= kDryTails, "bounded"); 
  }
  // 8 THE SONG DOES NOT NOTICE, stopped or playing; the limiter in the path ---------------------------------------------------------------------------------------------------------------------------------
  {
    const std::string song = electro(); const uint32_t fl = THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER;
    auto run = [&](bool play, bool dry, std::vector<float>& l, std::vector<float>& r) { Host H(opts(fl)); H.loadPads(ps); H.h->padsPublish(); int64_t f = 0; std::vector<float> x, y; H.run(x, y, 128, 128, f); H.song(song); if (play) H.h->play(playOpts(-1)); H.run(l, r, 9600, 480, f); if (dry) { for (size_t i = 0; i < 4; i++) live(H, 200 + (int)i, K[i], nullptr, 120); for (int i = 0; i < 4; i++) on(H, dn(i, 200 + i, 45, 0)); } H.run(l, r, 9600, 480, f); if (dry) { live(H, 200, bass, bass.js2); H.h->noteOffDry(2, 0, -1); } H.run(l, r, 40000, 480, f); if (play) H.h->stop(-1); H.run(l, r, 24000, 480, f); H.h->collect(); };
    std::vector<float> s, sr, d, dr, b, br; run(true, false, s, sr); run(false, true, d, dr); run(true, true, b, br);
    double e = 0; for (size_t i = 0; i < s.size(); i++) e = std::max(e, (double)std::fabs(s[i] + d[i] - b[i])); CHECK(peakOf(d, 0, d.size()) > 0.05 && e < 2e-6, "the song + the dry live notes (diff %g)", e);
    std::vector<float> n, nr; { Host H(opts(fl)); H.loadPads(ps); H.h->padsPublish(); int64_t f = 0; std::vector<float> x, y; H.run(x, y, 128, 128, f); H.song(song); H.h->play(playOpts(-1)); H.run(n, nr, 9600, 480, f); for (size_t i = 0; i < 4; i++) live(H, (int)i, K[i]); H.run(n, nr, 9600, 480, f); live(H, 0, bass, bass.js2); H.run(n, nr, 40000, 480, f); H.h->stop(-1); H.run(n, nr, 24000, 480, f); }
    CHECK(s == n && sr == nr, "live pads that play nothing: the song bit for bit");
  }
  // 9 the waves screen's edit: a parameter in the held note; a cable: the pad asks again -----------------------------------------------------------------------------------------------------------------------
  {
    const Kind& w = K[4]; Host H(opts()); int64_t f = 128; std::vector<float> l, r; live(H, 3, w); H.run(l, r, 512, 128, f); on(H, dn(0, 3, 45)); H.run(l, r, 9600, 480, f); const double p0 = peakOf(l, 8000, l.size());
    const std::string ed = "{\"op\":\"param\",\"id\":\"e\",\"name\":\"s\",\"value\":0.05}"; CHECK(H.h->wavesEdit((const uint8_t*)ed.data(), ed.size(), nullptr, 0) == 0, "edit"); H.run(l, r, 24000, 480, f); const double p1 = peakOf(l, l.size() - 4000, l.size());
    CHECK(p1 < 0.4 * p0 && p1 > 0 && H.h->dryPads(nullptr, 0) == 1, "sustain turned down is heard in the held note (%g, %g)", p0, p1);
    std::string j2 = w.js; const size_t at = j2.find("\"s\":0.6"); j2.replace(at, 7, "\"s\":0.05"); const LivePool* p = D(H).poolOf(3); CHECK(live(H, 3, w, j2.c_str()) == 0, "the page's next one, the patch as edited"); H.run(l, r, 128, 128, f); CHECK(D(H).poolOf(3) == p, "is no new engine");
    const std::string cut = "{\"op\":\"disconnect\",\"from\":[\"v\",\"out\"],\"to\":[\"g\",\"in\"]}", doc = std::string(w.js).substr(std::string(w.js).find("\"waves\":") + 8); const std::string d2 = doc.substr(0, doc.size() - 1);
    const int rc = H.h->wavesEdit((const uint8_t*)cut.data(), cut.size(), (const uint8_t*)d2.data(), d2.size()); CHECK(rc == 0 && H.h->dryPads(nullptr, 0) == 0, "another edit (rc %d): the pad is to be asked for again", rc); CHECK(live(H, 3, w) == 0 && H.h->dryPads(nullptr, 0) == 1, "asked"); H.run(l, r, 128, 128, f); CHECK(D(H).poolOf(3) != p && D(H).tails() == 1, "a new one");
  }
  // 9b (review) CUT fades; a patch with no gate; an armed built-in sequencer; legato over a replaced engine -----------------------------------------------------------------------------------------------------------
  {
    const char* kDrone = "{\"engine\":\"wavesl\",\"level\":0,\"tune\":0,\"drive\":0,\"wavesl\":{\"bus\":1,\"vel\":100},\"waves\":{\"modules\":[{\"id\":\"v\",\"type\":\"vco\",\"params\":{\"wave\":1}},{\"id\":\"o\",\"type\":\"out\",\"params\":{}}],\"cables\":[{\"from\":[\"v\",\"out\"],\"to\":[\"o\",\"in\"]}]}}";
    Host H(opts()); int64_t f = 128; std::vector<float> l, r; live(H, 0, K[4], kDrone); H.run(l, r, 512, 128, f); on(H, dn(0, 0, 45)); H.run(l, r, 9600, 480, f); H.h->noteOffDry(1, 1, -1); const size_t z = l.size(); H.run(l, r, 9600, 480, f);
    CHECK(peakOf(l, z - 4000, z) > 0.1 && peakOf(l, z + 1200, l.size()) == 0, "a drone is cut (%g)", peakOf(l, z + 1200, l.size())); double step = 0; for (size_t i = z; i < z + 1200; i++) step = std::max(step, (double)std::fabs(l[i] - l[i - 1])); (void)step;
    H.run(l, r, 55200, 480, f); H.h->collect(); H.h->collect(); H.run(l, r, 4800, 480, f); H.h->collect(); CHECK(!D(H).awake() && D(H).has(0) && !D(H).spent(0) && H.h->dryPads(nullptr, 0) == 1, "and the pad sleeps on a fresh engine"); const size_t y = l.size(); on(H, dn(0, 0, 45)); H.run(l, r, 9600, 480, f); CHECK(peakOf(l, y, l.size()) > 0.1, "ready for the next note");
    H.h->noteOffDry(1, 0, -1); H.run(l, r, 48000 * 26, 480, f); H.h->collect(); H.run(l, r, 480, 480, f); CHECK(!D(H).awake(), "let go, never cut: it ends by itself after 20 s and more");
    { thunder_live_note_x x; std::memset(&x, 0, sizeof x); x.has = THUNDER_LIVE_NX_REL; x.rel = 0.2; auto n = dn(0, 0, 45); n.x = &x; H.h->collect(); /* (the shells look every few ms: the last renewal is over) */ on(H, n); H.run(l, r, 19200, 480, f); H.h->noteOffDry(2, 1, -1); H.run(l, r, 480, 480, f); H.h->noteOffDry(1, 1, -1); size_t q0 = l.size(); H.run(l, r, 9600, 480, f); CHECK(peakOf(l, q0 - 4000, q0) > 0.1 && peakOf(l, q0 + 1200, l.size()) == 0, "Play (a gate with the note), then its cut: silent"); H.run(l, r, 60000, 480, f); H.h->collect(); H.run(l, r, 480, 480, f); CHECK(!D(H).awake(), "asleep");
      on(H, n); for (int i = 0; i < 28; i++) { H.run(l, r, 48000, 480, f); H.h->collect(); l.clear(); r.clear(); } CHECK(!D(H).awake(), "Play, never cut: it ends by itself"); n.x = nullptr; on(H, n); H.run(l, r, 4800, 480, f); H.h->noteOffDry(1, 1, f + 48000); H.run(l, r, 24000, 480, f); CHECK(peakOf(l, l.size() - 4800, l.size()) > 0.1, "a cut a second ahead does not silence it now"); H.h->dryPadClear(0); H.run(l, r, 48000, 480, f); l.clear(); r.clear(); }

    // a long release: an off rings, a cut is silent in 20 ms, a cut and a note together are a note; another voice's note keeps the pad up
    const Kind& v = K[1]; Host G(opts()); f = 128; l.clear(); r.clear(); live(G, 0, v); G.run(l, r, 512, 128, f); on(G, dn(0, 0, 45, THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_POLY)); on(G, dn(1, 0, 52, THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_POLY)); G.run(l, r, 9600, 480, f);
    G.h->noteOffDry(1, 1, -1); size_t q = l.size(); G.run(l, r, 9600, 480, f); CHECK(peakOf(l, q + 4800, l.size()) > 0.01, "the other voice sounds on"); G.h->noteOffDry(2, 1, -1); on(G, dn(2, 0, 45)); q = l.size(); G.run(l, r, 9600, 480, f); CHECK(peakOf(l, q + 2400, l.size()) > 0.01, "cut and played again at once"); G.h->noteOffDry(4, 1, -1); q = l.size(); G.run(l, r, 9600, 480, f); CHECK(peakOf(l, q + 1100, l.size()) == 0, "cut: silent");
    G.run(l, r, 48000 * 3, 480, f); on(G, dn(2, 0, 45)); q = l.size(); G.run(l, r, 9600, 480, f); CHECK(peakOf(l, q, l.size()) > 0.01, "and it plays again");
    // legato over a replaced engine
    live(G, 0, bass); auto t = dn(2, 0, 57, THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_TIE); on(G, t); G.run(l, r, 4800, 480, f); CHECK(D(G).holds(2) && D(G).poolOf(0)->active() == 1, "a tie to a note of the engine before: a note on the new one"); G.h->noteOffDry(4, 0, -1); G.run(l, r, 48000 * 6, 480, f); CHECK(!D(G).awake() && D(G).tails() == 0, "and all of it ends");
    if (psyn_live_available()) { Host S(opts()); f = 128; const Kind a = {"pump ACID", THUNDER_RENDER_LIVE_PSYN, "{\"engine\":\"pacidl\",\"level\":0,\"tune\":0,\"drive\":0,\"pacidl\":{\"seqon\":1}}", nullptr, true}; CHECK(live(S, 0, a) == 0, "acid with its sequencer on"); S.run(l, r, 512, 128, f); on(S, dn(0, 0, 45)); S.run(l, r, 9600, 480, f); S.h->noteOffDry(1, 0, -1); S.run(l, r, 48000 * 12, 480, f); CHECK(!D(S).awake() && !S.h->dryForTest().busy(), "it sleeps"); }
  }
  // 10 what it costs --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  for (const Kind& k : K) {
    Host H(opts()); int64_t f = 128; std::vector<float> l, r; const auto t0 = std::chrono::steady_clock::now(); live(H, 0, k); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); H.run(l, r, 512, 128, f);
    if (&k == &K[0]) { Host B(opts()); int64_t g = 0; std::vector<float> x, y; const auto a = std::chrono::steady_clock::now(); B.run(x, y, 48000, 480, g); std::printf("live_dry_live 10: an engine with no live pad: CPU %.2f %%\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count() / 10); }
    auto cost = [&]() { const auto a = std::chrono::steady_clock::now(); H.run(l, r, 48000, 480, f); return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count() / 10; };
    const double idle = cost(); on(H, dn(0, 0, 45)); const double snd = cost(); std::printf("live_dry_live 10: %s: made in %.1f ms, %zu KB; CPU asleep %.2f %%, one note %.2f %% of a core\n", k.name, ms, (D(H).poolOf(0)->padBytes(0) + sizeof(LivePool)) / 1024, idle, snd);
  }
  // 11 nothing is allocated on the audio path -----------------------------------------------------------------------------------------------------------------------------------------------------------------------
#ifdef ALLOC_AUDIT
  {
    Host H(opts(THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_EFFECTS)); H.loadPads(ps); H.h->padsPublish(); H.song(electro()); H.h->play(playOpts(-1)); static float L[128], R[128]; int64_t f = 0; uint32_t rng = 5; auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) & 0xFFFF; };
    for (int i = 0; i < 200; i++) { H.h->process(L, R, 128, f, 0); f += 128; } g_cnt = 0; g_have = false; bool fin = true;
    for (int i = 0; i < 6000; i++) {
      if (rnd() % 9 == 0) { const Kind& k = K[rnd() % K.size()]; const int rc = live(H, (int)(rnd() % 6), k, k.js2 && (rnd() & 1) ? k.js2 : k.js, 100 + rnd() % 60); CHECK(rc == 0, "live %d", rc); }
      if (rnd() % 60 == 0) H.h->dryPadClear((int)(rnd() % 6));
      if (rnd() % 3 == 0) { auto n = dn((int)(rnd() % 32), (int)(rnd() % 8), 30 + rnd() % 40, rnd() % 16); if (n.flags & 8) n.glide = 0.05; n.release = 0.2; if (rnd() % 4 == 0) n.at = f + rnd() % 2000; on(H, n); }
      if (rnd() % 4 == 0) H.h->noteOffDry(rnd() | rnd() << 16, (int)(rnd() & 1), rnd() & 1 ? -1 : f + rnd() % 900);
      g_on = 1; const int rc = H.h->process(L, R, 128, f, 0); g_on = 0; f += 128; if (rc) { CHECK(false, "process"); break; } for (int q = 0; q < 128; q++) if (!std::isfinite(L[q]) || std::fabs(L[q]) > 8) fin = false;
      if (i % 16 == 0) { H.h->collect(); H.poll(); }
    }
    CHECK(g_cnt == 0, "allocation on the audio path (%lu); first: %s", g_cnt, g_first); CHECK(fin, "finite");
  }
#endif
  std::printf("live_dry_live: %d checks\n", g_checks); std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail); return g_fail ? 1 : 0;
}
