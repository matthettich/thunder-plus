// ctest `live_layers`: LAYERED PADS (live.h "LAYERED PADS", THUNDER_LIVE_CAP2_LAYERS; voice/layers.h).
//   1. the cap, every argument error, layer calls for missing pads, var_set / offline render refused.
//   2. ONE LAYER at gain 1, cuts off, is bit for bit the float pad holding int16 * scale: pitch, REVERSE, start offset, pan, velocity, poly, retrigger, a note_off, every call size, and ELECTRO playing.
//   3. N layers are the float sum (within rounding); a layer at gain 0 is gone.
//   4. block-size independence with ramps and cuts moving.  5. the gain ramp has no step.  6. the filters' magnitude and -12 dB/oct slope.  7. cuts switched on / off without a click.
//   8. controls survive a retrigger; a mono note takes over.  9. replacing the pad while it plays (run under ASan too) and the take variant's release.  10. more than 32 layered voices.
//  11. no allocation on the audio path.  12. CPU of 8 voices x 9 layers, all filters (printed, not judged).
#include <algorithm>
#include <chrono>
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
using namespace lt;

namespace {
constexpr double PI = 3.14159265358979323846;
constexpr int NS = 24000;
struct Stems {                                    // n stereo int16 layers of `frames`
  std::vector<std::vector<int16_t>> l, r; thunder_live_layers d;
  Stems(int n, int frames, double scale = 1.0 / 32768) : l((size_t)n, std::vector<int16_t>((size_t)frames)), r(l) {
    std::memset(&d, 0, sizeof d); d.size = sizeof d; d.n_layers = n; d.frames = frames; d.rate = SR;
    for (int k = 0; k < n; k++) { d.l[k] = l[(size_t)k].data(); d.r[k] = r[(size_t)k].data(); d.scale[k] = (float)(scale * (1 + 0.07 * k)); }
  }
  void noise(uint32_t seed) { for (size_t k = 0; k < l.size(); k++) for (size_t i = 0; i < l[k].size(); i++) { seed = seed * 1664525u + 1013904223u; l[k][i] = (int16_t)((int)(seed >> 18) - 8192); seed = seed * 1664525u + 1013904223u; r[k][i] = (int16_t)((int)(seed >> 18) - 8192); } }
  void sine(double hz, int amp) { for (size_t k = 0; k < l.size(); k++) for (size_t i = 0; i < l[k].size(); i++) l[k][i] = r[k][i] = (int16_t)std::lround(amp * std::sin(2 * PI * hz * (double)i / SR)); }
  void flat(int v) { for (size_t k = 0; k < l.size(); k++) { std::fill(l[k].begin(), l[k].end(), (int16_t)v); std::fill(r[k].begin(), r[k].end(), (int16_t)v); } }
  // the float pad the layers stand for: sum of int16 * scale
  void floats(std::vector<float>& a, std::vector<float>& b) const {
    a.assign((size_t)d.frames, 0); b.assign((size_t)d.frames, 0);
    for (int k = 0; k < d.n_layers; k++) for (int64_t i = 0; i < d.frames; i++) { a[(size_t)i] += (float)d.l[k][i] * d.scale[k]; b[(size_t)i] += (float)d.r[k][i] * d.scale[k]; }
  }
};
struct Rig {                                      // a host with one pad at 0, ready for a note
  Host H{opts(0, 4096)}; std::vector<float> l, r; int64_t fr = 0;
  Rig() { run(128); }
  void run(int n, int cs = 128) { H.run(l, r, n, cs, fr); }
  int layered(const Stems& s, int pad = 0) { int rc = H->padLayers(pad, &s.d, nullptr, nullptr, false); if (rc) return rc; rc = H->padsPublish(); run(128); return rc; }
  int flt(const Stems& s, int pad = 0) { std::vector<float> a, b; s.floats(a, b); int rc = H->padSet(pad, a.data(), b.data(), s.d.frames, SR); if (rc) return rc; rc = H->padsPublish(); run(128); return rc; }
  int on(int track = 0, double note = 48, int flags = 0, double vel = 1, int pan = 128, int col = 0, int pad = 0) { return H->noteOn(track, pad, note, vel, pan, col, flags, -1); }
  void clear() { l.clear(); r.clear(); }
};
double peak(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }
double rms(const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b && i < v.size(); i++) s += (double)v[i] * v[i]; return std::sqrt(s / (double)(b - a)); }
double maxStep(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a + 1; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i] - v[i - 1])); return p; }
bool same(const std::vector<float>& a, const std::vector<float>& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0; }

// a fixed script of hand-played notes: pitch, pan, velocity, poly, REVERSE, start offset, retrigger, note_off
void script(Rig& R, int cs) {
  R.clear();
  R.on(0, 48); R.run(4096, cs); R.on(0, 55, 0, 0.6, 40); R.run(4096, cs);            // a mono takeover, up a fifth, panned
  R.on(1, 41, 2, 0.9, 200); R.run(4096, cs); R.on(1, 60, 3, 0.5); R.run(4096, cs);    // REVERSE, and reverse + poly
  thunder_live_note_x x; std::memset(&x, 0, sizeof x); x.has = THUNDER_LIVE_NX_OFS; x.ofs = 97;
  CHECK(R.H->noteOnX(2, 0, 50.5, 1, 128, 0, 0, -1, &x) == THUNDER_LIVE_OK, "note_on_x"); R.run(4096, cs);
  CHECK(R.H->noteOnX(3, 0, 46, 1, 90, 0, 2, -1, &x) == THUNDER_LIVE_OK, "note_on_x reversed"); R.run(4096, cs);
  R.H->noteOff(2, 0, -1); R.on(0, 48); R.run(4096 * 8, cs);
}

void api() {
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_LAYERS) != 0, "caps2 LAYERS");
  Rig R; LiveHost* h = R.H.h; Stems s(2, 1000); s.noise(1);
  auto set = [&](const thunder_live_layers& d, int pad = 0) { return h->padLayers(pad, &d, nullptr, nullptr, false); };
  CHECK(set(s.d, -1) == THUNDER_LIVE_E_ARG && set(s.d, 256) == THUNDER_LIVE_E_ARG && h->padLayers(0, nullptr, nullptr, nullptr, false) == THUNDER_LIVE_E_ARG, "pad / NULL");
  thunder_live_layers d = s.d; d.size = sizeof d - 1; CHECK(set(d) == THUNDER_LIVE_E_ARG, "size short");
  d = s.d; d.n_layers = 0; CHECK(set(d) == THUNDER_LIVE_E_ARG, "0 layers");
  d = s.d; d.n_layers = 10; CHECK(set(d) == THUNDER_LIVE_E_ARG, "10 layers");
  d = s.d; d.frames = -1; CHECK(set(d) == THUNDER_LIVE_E_ARG, "frames -1");
  d = s.d; d.frames = (int64_t)THUNDER_LIVE_MAX_PAD_FRAMES + 1; CHECK(set(d) == THUNDER_LIVE_E_LIMIT, "frames above the limit");
  d = s.d; d.frames = 40000000; CHECK(set(d) == THUNDER_LIVE_E_LIMIT, "above the budget");
  d = s.d; d.rate = 0; CHECK(set(d) == THUNDER_LIVE_E_ARG, "rate 0"); d.rate = NAN; CHECK(set(d) == THUNDER_LIVE_E_ARG, "rate NaN");
  d = s.d; d.l[1] = nullptr; CHECK(set(d) == THUNDER_LIVE_E_ARG, "l NULL"); d = s.d; d.r[0] = nullptr; CHECK(set(d) == THUNDER_LIVE_E_ARG, "r NULL");
  d = s.d; d.scale[0] = NAN; CHECK(set(d) == THUNDER_LIVE_E_ARG, "scale NaN"); d.scale[0] = 2e6f; CHECK(set(d) == THUNDER_LIVE_E_ARG, "scale huge");
  d = s.d; d.reserved0 = 1; CHECK(set(d) == THUNDER_LIVE_E_ARG, "reserved");
  CHECK(h->padLayers(0, &s.d, nullptr, nullptr, true) == THUNDER_LIVE_E_ARG, "take without a release");
  CHECK(h->padLayer(0, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "layer call, nothing staged (every refused call changed nothing)");
  std::vector<float> one(100, 0.1f); CHECK(h->padSet(1, one.data(), nullptr, 100, SR) == 0 && h->padLayer(1, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "layer call on a float pad");
  CHECK(set(s.d) == 0, "set"); CHECK(h->padLayer(0, 0, 1, 0, 0, 0) == 0 && h->padLayer(0, 1, 4, 100, 1000, 10) == 0, "staged, not published: allowed");
  CHECK(h->padLayer(0, 2, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && h->padLayer(0, -1, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && h->padLayer(-1, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && h->padLayer(256, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && h->padLayer(7, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "no such layer / pad");
  const double bad[][4] = {{-0.1, 0, 0, 0}, {4.1, 0, 0, 0}, {NAN, 0, 0, 0}, {1, -1, 0, 0}, {1, NAN, 0, 0}, {1, 0, -1, 0}, {1, 0, INFINITY, 0}, {1, 0, 0, -1}, {1, 0, 0, NAN}, {1, 0, 0, 60001}};
  for (const auto& b : bad) CHECK(h->padLayer(0, 0, b[0], b[1], b[2], b[3]) == THUNDER_LIVE_E_ARG, "bad value %g %g %g %g", b[0], b[1], b[2], b[3]);
  CHECK(h->varSet(0, 'm', 1, 0, one.data(), 100, SR) == THUNDER_LIVE_E_UNSUPPORTED, "no variations on a layered pad");
  CHECK(h->padsPublish() == 0, "publish");
  CHECK(R.H.song(electro()) == 0, "song");
  std::shared_ptr<LiveRenderSnap> snap; CHECK(h->renderSnap(&snap) == THUNDER_LIVE_E_UNSUPPORTED, "offline render refused");
  CHECK(stats(h).pad_bytes_held >= 2u * 2 * 1000 * 2, "bytes counted");
  d = s.d; d.frames = 0; CHECK(set(d) == 0 && h->padLayer(0, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "frames 0 removes");
  CHECK(h->renderSnap(&snap) == THUNDER_LIVE_OK, "offline render again");
  CHECK(thunder_live_pad_layer(nullptr, 0, 0, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && thunder_live_pad_layers_set(nullptr, 0, &s.d) == THUNDER_LIVE_E_ARG, "NULL handle");
}

void oneLayer() {
  Stems s(1, NS, 0.9 / 8192); s.noise(7);
  std::vector<float> refL, refR;
  for (int cs : {128, 1, 64, 480, 4096}) {
    Rig A, B; CHECK(A.flt(s) == 0 && B.layered(s) == 0, "pads");
    script(A, cs); script(B, cs);
    CHECK(peak(A.l, 0, A.l.size()) > 0.1, "it sounds");
    CHECK(same(A.l, B.l) && same(A.r, B.r), "one layer == the float pad, bit for bit (call size %d)", cs);
    if (refL.empty()) { refL = B.l; refR = B.r; } else CHECK(same(refL, B.l) && same(refR, B.r), "call size %d: the same samples", cs);
  }
}

void song() {
  const PadSet ps; std::vector<float> l[2], r[2];
  std::vector<std::vector<int16_t>> q((size_t)PadSet::PN, std::vector<int16_t>(PadSet::NS));
  for (int which = 0; which < 2; which++) {
    Host H(opts(0, 4096));
    CHECK(H.song(electro()) == 0, "song");
    for (int p = 0; p < PadSet::PN; p++) {
      for (int i = 0; i < PadSet::NS; i++) q[(size_t)p][(size_t)i] = (int16_t)std::lround(ps.pad(p)[i] * 32767);
      if (which == 0) { std::vector<float> f((size_t)PadSet::NS); for (int i = 0; i < PadSet::NS; i++) f[(size_t)i] = (float)q[(size_t)p][(size_t)i] * (1.0f / 32767); CHECK(H->padSet(p, f.data(), f.data(), PadSet::NS, SR) == 0, "float pad"); }
      else { thunder_live_layers d; std::memset(&d, 0, sizeof d); d.size = sizeof d; d.n_layers = 1; d.frames = PadSet::NS; d.rate = SR; d.l[0] = d.r[0] = q[(size_t)p].data(); d.scale[0] = 1.0f / 32767; CHECK(H->padLayers(p, &d, nullptr, nullptr, false) == 0, "layered pad"); }
      H->padKit(p, PadSet::choke(p), PadSet::syn(p) ? 1 : 0, PadSet::rel(p));
    }
    CHECK(H->padsPublish() == 0, "publish");
    int64_t fr = 0; H.run(l[which], r[which], 128, 128, fr);
    const thunder_live_play_opts po = playOpts(-1); CHECK(H->play(po) == 0, "play");
    H.run(l[which], r[which], 8 * 48000, 480, fr);
    CHECK(stats(H.h).notes_played > 40, "the song plays its pads (%d)", (int)stats(H.h).notes_played);
  }
  CHECK(peak(l[0], 0, l[0].size()) > 0.05 && same(l[0], l[1]) && same(r[0], r[1]), "ELECTRO on layered pads == on float pads, bit for bit");
}

void sum() {
  Stems s(9, NS, 1.0 / 90000); s.noise(3);
  Rig A, B; CHECK(A.flt(s) == 0 && B.layered(s) == 0, "pads");
  script(A, 128); script(B, 128);
  double e = 0; for (size_t i = 0; i < A.l.size(); i++) e = std::max(e, (double)std::max(std::fabs(A.l[i] - B.l[i]), std::fabs(A.r[i] - B.r[i])));
  const double p = peak(A.l, 0, A.l.size());
  CHECK(p > 0.1 && e < p * 1e-6, "9 layers are the float sum (peak %g, largest difference %g)", p, e);
  // gain 0 on all but layer 4, set before the pad is ever played: settled from the first sample
  Stems t(9, NS, 1.0 / 90000); t.noise(3); Stems only(1, NS); only.l[0] = t.l[4]; only.r[0] = t.r[4]; only.d.l[0] = only.l[0].data(); only.d.r[0] = only.r[0].data(); only.d.scale[0] = t.d.scale[4];
  Rig C, D; CHECK(C.flt(only) == 0 && D.layered(t) == 0, "pads"); for (int k = 0; k < 9; k++) if (k != 4) D.H->padLayer(0, k, 0, 0, 0, 500);
  script(C, 128); script(D, 128);
  CHECK(same(C.l, D.l) && same(C.r, D.r), "the other layers at gain 0 are gone from the first sample");
}

void blocks() {
  Stems s(3, NS); s.noise(11);
  std::vector<float> ref;
  for (int cs : {128, 64, 480, 4096, 37}) {
    Rig R; R.layered(s); R.clear(); R.on(); R.on(1, 53, 1); R.run(2048, cs);
    R.H->padLayer(0, 0, 0.2, 500, 0, 30); R.H->padLayer(0, 1, 2, 0, 900, 5); R.run(3072, cs);
    R.H->padLayer(0, 0, 1, 3000, 200, 40); R.H->padLayer(0, 1, 0, 0, 0, 10); R.H->padLayer(0, 2, 1, 80, 8000, 0); R.run(3072, cs);
    R.on(0, 46, 2); R.run(8192, cs);
    if (ref.empty()) ref = R.l; else CHECK(same(ref, R.l), "call size %d: the same samples with ramps and cuts moving", cs);
  }
}

void ramp() {
  Stems s(1, NS * 2, 1.0 / 32768); s.flat(16384);
  Rig R; R.layered(s); R.on(); R.run(4096); R.clear();
  R.H->padLayer(0, 0, 0.25, 0, 0, 20); R.run(4096);
  const double a = R.l[0], b = R.l.back();
  CHECK(a > 0.2 && std::fabs(b / a - 0.25) < 1e-3, "from %g to %g", a, b);
  CHECK(maxStep(R.l, 0, R.l.size()) < (a - b) / 960 * 1.1, "20 ms: the largest step %g of %g", maxStep(R.l, 0, R.l.size()), a - b);
  R.clear(); R.H->padLayer(0, 0, 1, 0, 0, 0); R.run(4096);
  CHECK(maxStep(R.l, 0, R.l.size()) < (a - b) / 240 * 1.1, "ramp 0 while sounding is still 5 ms: step %g", maxStep(R.l, 0, R.l.size()));
  // 100 Hz updates, every 10 ms with a 10 ms ramp: no step larger than one ramp's slope
  R.clear(); for (int i = 0; i < 20; i++) { R.H->padLayer(0, 0, 1 - 0.04 * i, 0, 0, 10); R.run(480, 480); }
  CHECK(maxStep(R.l, 0, R.l.size()) < a * 0.04 / 480 * 2.5, "a moving fader: step %g", maxStep(R.l, 0, R.l.size()));
}

double respDb(double hz, double lc, double hc) {
  Stems s(1, NS * 2); s.sine(hz, 8000);
  double v[2];
  for (int k = 0; k < 2; k++) { Rig R; R.layered(s); if (k) R.H->padLayer(0, 0, 1, lc, hc, 0); R.clear(); R.on(); R.run(24000); v[k] = rms(R.l, 12000, 24000); }
  return 20 * std::log10(v[1] / v[0]);
}
void filters() {
  auto near = [](double v, double want, double tol, const char* w) { CHECK(std::fabs(v - want) < tol, "%s: %.2f dB, wanted %.2f", w, v, want); };
  near(respDb(1000, 1000, 0), -3.01, 0.2, "low cut at its frequency"); near(respDb(1000, 0, 1000), -3.01, 0.2, "high cut at its frequency");
  near(respDb(8000, 1000, 0), 0, 0.1, "low cut, passband"); near(respDb(100, 0, 4000), 0, 0.1, "high cut, passband");
  const double h1 = respDb(250, 2000, 0), h2 = respDb(125, 2000, 0), l1 = respDb(2000, 0, 250), l2 = respDb(4000, 0, 250);
  near(h1 - h2, 12, 0.6, "low cut slope per octave"); near(h1, -36.1, 1, "low cut three octaves down"); near(l1 - l2, 12, 1.2, "high cut slope per octave"); near(l1, -36.1, 1.5, "high cut three octaves up");
  near(respDb(1000, 500, 2000), 2 * -0.263, 0.2, "both cuts");
}

void switching() {
  Stems s(1, NS * 2); s.sine(200, 12000);
  Rig R; R.layered(s); R.on(); R.run(4096); R.clear(); R.run(2048);
  const double amp = peak(R.l, 0, R.l.size()), step = maxStep(R.l, 0, R.l.size());
  R.clear();
  const double set[][2] = {{2000, 0}, {0, 0}, {0, 60}, {0, 0}, {150, 300}, {0, 0}, {3000, 5000}, {0, 0}, {20, 20000}};
  for (const auto& c : set) { R.H->padLayer(0, 0, 1, c[0], c[1], 0); R.run(2048); }
  CHECK(amp > 0.1 && peak(R.l, 0, R.l.size()) < amp * 1.6 && maxStep(R.l, 0, R.l.size()) < step * 2.2, "cuts switched: step %g against %g, peak %g against %g", maxStep(R.l, 0, R.l.size()), step, peak(R.l, 0, R.l.size()), amp);
  // a low cut swept far down in one move keeps a decaying offset (any high pass does): louder for a moment, still no step
  R.H->padLayer(0, 0, 1, 3000, 0, 0); R.run(2048); R.clear(); R.H->padLayer(0, 0, 1, 20, 0, 0); R.run(2048);
  CHECK(peak(R.l, 0, R.l.size()) < amp * 2.2 && maxStep(R.l, 0, R.l.size()) < step * 2.2, "a swept low cut: step %g, peak %g", maxStep(R.l, 0, R.l.size()), peak(R.l, 0, R.l.size()));
}

void retrigger() {
  Stems s(2, NS); s.noise(5);
  Stems one(1, NS); one.l[0] = s.l[0]; one.r[0] = s.r[0]; one.d.l[0] = one.l[0].data(); one.d.r[0] = one.r[0].data();
  Rig A, B; A.layered(one); B.layered(s); B.H->padLayer(0, 1, 0, 0, 0, 0);
  A.H->padLayer(0, 0, 0.5, 300, 3000, 0); B.H->padLayer(0, 0, 0.5, 300, 3000, 0);
  for (Rig* R : {&A, &B}) { R->clear(); R->on(); R->run(4096); R->on(); R->run(4096); R->on(0, 50); R->run(4096); R->H->stop(-1); R->run(4096); R->on(0, 48); R->run(8192); CHECK(stats(R->H.h).voices == 1, "a mono note takes over (%d voices)", stats(R->H.h).voices); }
  CHECK(peak(A.l, 20000, A.l.size()) > 0.01 && same(A.l, B.l) && same(A.r, B.r), "gain 0 and the cuts survive retrigger and stop");
}

void replace() {
  static int released; released = 0;
  auto rel = +[](void* u) { released += *static_cast<int*>(u); };
  int one = 1, hundred = 100;
  {
    Rig R; Stems* a = new Stems(9, NS); a->noise(9); Stems b(2, NS); b.noise(10);
    CHECK(R.H->padLayers(0, &a->d, rel, &one, true) == 0 && R.H->padsPublish() == 0, "take");
    R.run(128); for (int k = 0; k < 9; k++) R.H->padLayer(0, k, 0.5, 200, 4000, 0);
    R.on(); R.run(1024);
    CHECK(R.H->padLayers(0, &b.d, rel, &hundred, true) == 0 && R.H->padsPublish() == 0, "replace while it plays");
    R.clear(); R.run(4096); R.H->collect();
    CHECK(released == 0 && peak(R.l, 0, 4096) > 0.01, "the old voice keeps the old samples; not released (%d)", released);
    R.H->stopTrack(0, -1); R.run(9600); R.H->collect(); R.run(128); R.H->collect();
    CHECK(released == 1, "released once, after the voice (%d)", released);
    delete a;   // (ASan: nothing may read it now)
    // the new pad starts at unity
    Stems c(2, NS); c.noise(10); Rig F; F.flt(c); R.run(9600); R.clear(); F.clear(); R.on(1); F.on(1); R.run(4096); F.run(4096);
    double e = 0; for (size_t i = 0; i < 4096; i++) e = std::max(e, (double)std::fabs(R.l[i] - F.l[i]));
    CHECK(peak(F.l, 0, 4096) > 0.01 && e < 1e-6, "a replaced pad is at unity (%g)", e);
    // replaced by copies many times while playing
    for (int i = 0; i < 40; i++) { Stems n(3, 2000); n.noise((uint32_t)i); R.H->padLayers(0, &n.d, nullptr, nullptr, false); R.H->padsPublish(); R.H->padLayer(0, 2, 0.5, 100, 0, 5); R.on(i % 4, 36, 1); R.run(128); }
    R.H->stop(-1); R.run(9600); R.H->collect(); R.run(128); R.H->collect();
    CHECK(released == 101, "the second block released once replaced and silent (%d)", released);
    released = 0; CHECK(R.H->padLayers(3, &b.d, rel, &one, true) == 0 && R.H->padsPublish() == 0, "take");
    R.on(0, 48, 0, 1, 128, 0, 3); R.run(128);
  }
  CHECK(released == 1, "destroy releases what is still held (%d)", released);
}

void manyVoices() {
  Stems s(1, NS * 2); s.sine(6000, 8000);
  Rig R; R.layered(s); R.H->padLayer(0, 0, 1, 0, 100, 0); R.clear();
  for (int i = 0; i < 32; i++) R.on(i / 4, 48, 1);
  R.run(9600);
  const double quiet = peak(R.l, 4800, 9600);
  R.clear(); R.on(20, 48, 1); R.run(4800);
  const double loud = peak(R.l, 2400, 4800);
  CHECK(stats(R.H.h).voices == 33 && loud > 0.1 && loud > 20 * quiet, "the 33rd layered voice plays without its cuts (%d voices; %g against %g)", stats(R.H.h).voices, loud, quiet);
  R.H->stop(-1); R.run(48000); R.clear(); R.on(20, 48, 1); R.run(4800);
  CHECK(peak(R.l, 2400, 4800) < 0.01, "states are free again: filtered (%g)", peak(R.l, 2400, 4800));
}

void allocAndCpu() {
  Stems s(9, NS * 40); s.noise(21);
  Rig R; CHECK(R.layered(s) == 0, "pad");
  for (int k = 0; k < 9; k++) R.H->padLayer(0, k, 0.8, 100, 8000, 0);
  std::vector<float> a(128), b(128);
  for (int t = 0; t < 8; t++) R.on(t, 48 - (t % 3));
  R.H->process(a.data(), b.data(), 128, R.fr, 0); R.fr += 128;
  auto go = [&](int quanta) { for (int i = 0; i < quanta; i++) { R.H->process(a.data(), b.data(), 128, R.fr, 0); R.fr += 128; } };
  auto time = [&](int quanta) { const auto t0 = std::chrono::steady_clock::now(); go(quanta); return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (quanta * 128 / SR) * 100; };
  const double steady = time(3750);
  CHECK(stats(R.H.h).voices == 8, "8 voices (%d)", stats(R.H.h).voices);
  double moving = 0;
  { const int n = 750; const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < n; i++) { if (i % 4 == 0) for (int k = 0; k < 9; k++) R.H->padLayer(0, k, 0.5 + 0.001 * (i % 100), 100 + i % 200, 8000 - i % 300, 10); go(1); } moving = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (n * 128 / SR) * 100; }
  std::printf("CPU, 8 voices x 9 layers, both cuts on: %.2f %% of real time; faders and cuts all moving: %.2f %%\n", steady, moving);
  for (int k = 0; k < 9; k++) R.H->padLayer(0, k, 0.5, 0, 0, 10);
  go(20); std::printf("CPU, the same with cuts off: %.2f %%\n", time(1500));
  R.H->padLayer(0, 0, 1, 500, 500, 20);
  g_on = 1; R.on(0, 48); R.on(9, 50, 2); go(100); R.H->noteOff(0, 0, -1); go(200); g_on = 0;
  CHECK(g_cnt == 0, "no allocation on the audio path (%lu: %s)", g_cnt, g_first);
}
}  // namespace

int main() {
  api(); oneLayer(); song(); sum(); blocks(); ramp(); filters(); switching(); retrigger(); replace(); manyVoices(); allocAndCpu();
  std::printf("live_layers: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
