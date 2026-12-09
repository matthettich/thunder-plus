// ctest `psyn_files` (web build 791, pump 8e5e452's psyn_file_slot): the File sources of ZIP, PRISM (File A, File B) and BREAK natively, as the page hands them over (pump-synth-engine.js FILE_SPEC /
// PsynCore.fileOf): the pad's own sound on a layer that never plays, listed in the voice's `fileL[twin]` (ZIP [6], PRISM [5, 4], BREAK [3]); FREEZE's stays on `frzL`.
//   (1) RENDERED (xeng_voice_from_json + xeng_render_voice = xeng_psyn): each of ZIP, PRISM A, PRISM B, BREAK with its SOURCE on File and a file makes a sound, differs from the same pad on a built-in source and
//       from the same pad with no file (which is silent, as before); PRISM B reads fileL[1] (A and B swapped: another sound); the pad path is bit-exact against xeng_psyn with the same PsynFile.
//   (2) LIVE (the twins pzipl, pprisml, pbreakl through thunder_live_pad_live / the live pool): the same four play a song non-silent and differently from the built-in source; a pad with the same file and
//       other values is a parameter update (no rebuild), another file is a rebuild.
//   (3) NO ALLOCATION on the audio path with file pads adopted and played, a parameter update moving SOURCE between File and a built-in one, and STOP (glibc without a sanitizer).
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
#endif

#include "live_common.h"
#include "engine/pumpsynth.h"
#include "engine/xeng.h"
#include "rt/json.h"
static constexpr double kPi = 3.14159265358979323846;   // (MSVC has no M_PI without _USE_MATH_DEFINES)
using namespace lt;

namespace {
constexpr double kFileSr = 22050;
// two made-up sounds: A a bright decaying chord (for ZIP's spectra / PRISM's analysis), B a lower one; BREAK's a 1 s drum loop of noise bursts and thumps
std::vector<float> soundA() { std::vector<float> s(22050); for (size_t i = 0; i < s.size(); i++) { const double t = (double)i / kFileSr; s[i] = (float)(0.6 * std::exp(-1.5 * t) * (std::sin(2 * kPi * 330 * t) + 0.5 * std::sin(2 * kPi * 495 * t) + 0.3 * std::sin(2 * kPi * 1320 * t)) / 1.8); } return s; }
std::vector<float> soundB() { std::vector<float> s(22050); for (size_t i = 0; i < s.size(); i++) { const double t = (double)i / kFileSr; s[i] = (float)(0.5 * std::exp(-0.8 * t) * (std::sin(2 * kPi * 98 * t) + 0.7 * std::sin(2 * kPi * 147 * t + 0.3 * std::sin(2 * kPi * 3 * t)))); } return s; }
std::vector<float> soundBreak() {
  std::vector<float> s(22050); uint32_t r = 7;
  for (size_t i = 0; i < s.size(); i++) {
    const double t = (double)i / kFileSr, b = std::fmod(t, 0.125), k = std::fmod(t, 0.5);
    r = r * 1664525u + 1013904223u; const double nz = ((r >> 8) / 8388608.0 - 1.0);
    s[i] = (float)(0.5 * nz * std::exp(-60 * b) + 0.7 * std::sin(2 * kPi * (60 + 200 * std::exp(-30 * k)) * k) * std::exp(-12 * k));
  }
  return s;
}
std::string num(double d) { char b[40]; std::snprintf(b, sizeof b, "%.9g", d); return b; }
std::string arr(const std::vector<float>& s) { std::string j = "["; for (size_t i = 0; i < s.size(); i++) { if (i) j += ","; j += num(s[i]); } return j + "]"; }

// a pad's voice JSON as the page writes it after "Load sound…" (index.html frzPanel): layers 0..7 (the file layers off, a sample each), fileL[twin] = [slot 0's layer, slot 1's layer]
struct FilePad { std::string key; std::string vals; int la = -1, lb = -1; const std::vector<float>* a = nullptr; const std::vector<float>* b = nullptr; std::string fileL; };
std::string padJson(const FilePad& P) {
  bool live = false; const PsynKind* K = psyn_kind_of_key(P.key.c_str(), P.key.size(), &live);
  std::string j = "{\"engine\":\"" + P.key + "\",\"level\":0,\"tune\":0,\"drive\":0,\"layers\":[";
  for (int i = 0; i < 8; i++) {
    if (i) j += ",";
    const std::vector<float>* s = i == P.la ? P.a : i == P.lb ? P.b : nullptr;
    j += s ? "{\"on\":false,\"type\":\"sample\",\"sample\":{\"sr\":" + num(kFileSr) + ",\"name\":\"f\",\"data\":" + arr(*s) + "}}" : "{\"on\":false,\"type\":\"sine\"}";
  }
  j += "]";
  if (!P.fileL.empty()) j += ",\"fileL\":{\"" + std::string(K->key) + "\":" + P.fileL + "}";
  return j + ",\"" + P.key + "\":{" + P.vals + "}}";
}

struct Out { bool ok = false; std::vector<float> d; };
Out render(const std::string& json, std::vector<float>* fA = nullptr, std::vector<float>* fB = nullptr) {
  Out o; JsonDoc doc; if (!doc.parse(json)) return o;
  std::unique_ptr<XengVoice> V(new XengVoice());
  if (!xeng_voice_from_json(*V, doc.root(), doc.root().arr("fx"))) return o;
  if (fA) *fA = V->psynFile; if (fB) *fB = V->psynFileB;
  EngRenderOpts r; r.sr = SR; r.hold = 0.4; r.bpm = 120;
  const size_t b = xeng_render_bound(*V, r); if (!b) return o;
  o.d.assign(b, 0.f); size_t n = 0;
  if (xeng_render_voice(*V, r, o.d.data(), o.d.size(), &n) != kEngOk) return o;
  o.d.resize(n); o.ok = n > 1; return o;
}
double peak(const std::vector<float>& x) { double p = 0; for (float v : x) { if (!std::isfinite(v)) return 1e9; p = std::max(p, (double)std::fabs(v)); } return p; }
// how far apart two sounds are: the largest sample difference over the shorter length, or 1 when the lengths differ
double apart(const std::vector<float>& a, const std::vector<float>& b) { if (a.size() != b.size()) return 1; double d = 0; for (size_t i = 0; i < a.size(); i++) d = std::max(d, (double)std::fabs(a[i] - b[i])); return d; }

struct Case { const char* what; const char* key; std::string fileVals, builtinVals; int la, lb; std::string fileL; };
std::vector<Case> cases() {
  return {
    {"ZIP File", "pzip", "\"source\":0", "\"source\":3", 6, -1, "[6]"},
    {"PRISM File A", "pprism", "\"source_a\":0,\"source_b\":0", "\"source_a\":2,\"source_b\":0", 5, 4, "[5,4]"},
    {"PRISM File B", "pprism", "\"source_a\":1,\"source_b\":1", "\"source_a\":1,\"source_b\":3", 5, 4, "[5,4]"},
    {"BREAK File", "pbreak", "\"source\":14", "\"source\":2", 3, -1, "[3]"},
  };
}
// the song for the live part: track 0 plays pad 0, notes on even rows (48 up), offs between
std::string songOf(int rows) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[" + std::to_string(rows) + "],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[";
  for (int i = 0; i < rows; i++) { char b[120]; if (i % 2 == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]", i ? "," : "", 48 + 2 * (i % 5)); else std::snprintf(b, sizeof b, ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]"); s += b; }
  return s + "]]}";
}
std::vector<float> playLive(const std::string& json, bool* ok) {
  std::vector<float> l, r; *ok = false;
  Host H(opts(0, 4096)); if (!H.h || H.song(songOf(16)) != 0) return l;
  if (H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)json.data(), json.size(), nullptr) != 0) return l;
  if (H->play(playOpts(0)) != 0) return l;
  int64_t fr = 0; if (H.run(l, r, (int64_t)(SR * 2), 256, fr) != 0) return l;
  *ok = H->liveAdoptedForTest() == 1 && stats(H.h).notes_live > 0; return l;
}
}  // namespace

int main() {
#ifndef THUNDER_HAVE_PUMP
  std::printf("psyn_files: not run on this platform: no pump library (it is not built here)\n");
  return 77;
#endif
  const std::vector<float> A = soundA(), B = soundB(), BR = soundBreak();
  std::printf("psyn_files: the File sources of ZIP, PRISM A / B and BREAK (web 791, pump psyn_file_slot)\n");
  // (1) rendered
  for (const Case& c : cases()) {
    const bool brk = !std::strcmp(c.key, "pbreak");
    FilePad f; f.key = c.key; f.vals = c.fileVals; f.la = c.la; f.lb = c.lb; f.a = brk ? &BR : &A; f.b = &B; f.fileL = c.fileL;
    std::vector<float> gotA, gotB;
    const Out withFile = render(padJson(f), &gotA, &gotB);
    FilePad bi = f; bi.vals = c.builtinVals; const Out builtin = render(padJson(bi));
    FilePad nf = f; nf.fileL.clear(); const Out noFile = render(padJson(nf));
    CHECK(gotA.size() == (brk ? BR : A).size() && (c.lb < 0 ? gotB.empty() : gotB.size() == B.size()), "%s: the voice took fileL's layers (%zu, %zu)", c.what, gotA.size(), gotB.size());
    CHECK(withFile.ok && peak(withFile.d) > 1e-3 && peak(withFile.d) < 100, "%s: with a file it sounds (peak %g)", c.what, withFile.ok ? peak(withFile.d) : -1.0);
    CHECK(builtin.ok && apart(withFile.d, builtin.d) > 1e-3, "%s: differs from its built-in source (%g)", c.what, apart(withFile.d, builtin.d));
    // no file: File A / ZIP / BREAK File read as nothing (silent); PRISM File B with no file leaves A playing, so it only has to differ
    const double pn = noFile.ok ? peak(noFile.d) : 0;
    CHECK(apart(withFile.d, noFile.d) > 1e-3 && (!std::strcmp(c.what, "PRISM File B") || pn < 1e-3), "%s: without the file: peak %g, apart %g", c.what, pn, apart(withFile.d, noFile.d));
    // bit-exact against xeng_psyn with the same PsynFile (the pad path adds nothing)
    { JsonDoc doc; doc.parse(padJson(f)); std::unique_ptr<XengVoice> V(new XengVoice()); xeng_voice_from_json(*V, doc.root(), Json());
      PsynPad P = V->psyn; P.tune = 0; P.drive = 0; P.level = 0;
      PsynFile F; F.data = gotA.data(); F.len = (double)gotA.size(); F.sr = kFileSr; if (!gotB.empty()) { F.b.data = gotB.data(); F.b.len = (double)gotB.size(); F.b.sr = kFileSr; }
      std::vector<float> w(xeng_psyn(P, SR, 0.4, 0, 120, &F, nullptr, 0)); w.resize(xeng_psyn(P, SR, 0.4, 0, 120, &F, w.data(), w.size()));
      CHECK(w.size() == withFile.d.size() && std::memcmp(w.data(), withFile.d.data(), w.size() * 4) == 0, "%s: the pad render is xeng_psyn's (%zu vs %zu samples)", c.what, withFile.d.size(), w.size()); }
    std::printf("  rendered %-13s %6zu samples, peak %.3f; built-in apart %.3f; no file peak %.4f\n", c.what, withFile.d.size(), peak(withFile.d), apart(withFile.d, builtin.d), pn);
  }
  { // PRISM File B is fileL[1]: the two layers swapped play another sound
    FilePad f; f.key = "pprism"; f.vals = "\"source_a\":1,\"source_b\":1"; f.la = 5; f.lb = 4; f.a = &A; f.b = &B; f.fileL = "[5,4]";
    FilePad s = f; s.fileL = "[4,5]";
    const Out a = render(padJson(f)), b = render(padJson(s));
    CHECK(a.ok && b.ok && apart(a.d, b.d) > 1e-3, "PRISM: File B is fileL[1] (swapped: apart %g)", apart(a.d, b.d)); }
  { // FREEZE is untouched: its file stays on frzL (fileL is not read for it)
    FilePad f; f.key = "pfreeze"; f.vals = "\"source\":0"; f.la = 7; f.a = &A; f.fileL = "[7]";
    std::vector<float> got; render(padJson(f), &got);
    CHECK(got.empty(), "FREEZE reads frzL, not fileL (%zu)", got.size()); }

  // (2) live
  for (const Case& c : cases()) {
    const bool brk = !std::strcmp(c.key, "pbreak");
    FilePad f; f.key = std::string(c.key) + "l"; f.vals = c.fileVals; f.la = c.la; f.lb = c.lb; f.a = brk ? &BR : &A; f.b = &B; f.fileL = c.fileL;
    FilePad bi = f; bi.vals = c.builtinVals;
    bool ok1 = false, ok2 = false;
    const std::vector<float> lf = playLive(padJson(f), &ok1), lb = playLive(padJson(bi), &ok2);
    double pk = 0; for (float v : lf) pk = std::max(pk, (double)std::fabs(v));
    CHECK(ok1 && ok2 && pk > 1e-3 && pk < 100, "%s live: plays (adopted, notes) with peak %g", c.what, pk);
    CHECK(apart(lf, lb) > 1e-3, "%s live: differs from its built-in source (%g)", c.what, apart(lf, lb));
    std::printf("  live     %-13s peak %.3f; built-in apart %.3f\n", c.what, pk, apart(lf, lb));
  }
  { // same file, other values: a parameter update; another file: a rebuild
    Host H(opts(0, 4096)); H.song(songOf(16));
    FilePad f; f.key = "pzipl"; f.vals = "\"source\":0"; f.la = 6; f.a = &A; f.fileL = "[6]";
    const std::string j0 = padJson(f); FilePad g = f; g.vals = "\"source\":2"; const std::string j1 = padJson(g); FilePad h = f; h.a = &B; const std::string j2 = padJson(h);
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0, "ZIP live with a file");
    H->play(playOpts(0)); int64_t fr = 0; H.run((int64_t)SR / 2, 128, fr);
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j1.data(), j1.size(), nullptr) == 0 && !H->livePendingForTest(), "the same file, SOURCE moved: a parameter update");
    H.run(1024, 128, fr); CHECK(H->liveParamsAppliedForTest() == 1, "applied (%u)", H->liveParamsAppliedForTest());
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j2.data(), j2.size(), nullptr) == 0 && H->livePendingForTest(), "another file: the rebuild path"); }

#ifdef ALLOC_AUDIT
  { // (3) no allocator call on the audio path: file pads adopted and played, SOURCE moved between File and built-in while playing, STOP
    Host H(opts(0, 4096));
    std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0,1,2]],\"chains\":[[[0,0]],[[1,0]],[[2,0]]],\"plen\":[16,16,16],\"insts\":[";
    for (int i = 0; i < 3; i++) { char b[80]; std::snprintf(b, sizeof b, "%s{\"pad\":%d,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}", i ? "," : "", i); s += b; }
    s += "],\"phrases\":[";
    for (int p = 0; p < 3; p++) { s += p ? ",[" : "["; for (int i = 0; i < 16; i++) { char b[120]; if (i % 2 == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,%d,-1,-1,-1,-1,-1,-1]", i ? "," : "", 48 + 2 * (i % 5), p); else std::snprintf(b, sizeof b, ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]"); s += b; } s += "]"; }
    s += "]}"; H.song(s);
    static float L[128], R[128]; int64_t fr = 0;
    auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
    quanta(20); H.poll();
    FilePad z; z.key = "pzipl"; z.vals = "\"source\":0"; z.la = 6; z.a = &A; z.fileL = "[6]";
    FilePad p; p.key = "pprisml"; p.vals = "\"source_a\":0,\"source_b\":1"; p.la = 5; p.lb = 4; p.a = &A; p.b = &B; p.fileL = "[5,4]";
    FilePad b; b.key = "pbreakl"; b.vals = "\"source\":14"; b.la = 3; b.a = &BR; b.fileL = "[3]";
    const std::string jz = padJson(z), jp = padJson(p), jb = padJson(b);
    FilePad z2 = z; z2.vals = "\"source\":4"; FilePad p2 = p; p2.vals = "\"source_a\":3,\"source_b\":1"; FilePad b2 = b; b2.vals = "\"source\":5";
    const std::string jz2 = padJson(z2), jp2 = padJson(p2), jb2 = padJson(b2);
    g_cnt = 0; g_have = false;
    H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jz.data(), jz.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jp.data(), jp.size(), nullptr);
    H->padLive(2, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jb.data(), jb.size(), nullptr);
    quanta(4);
    H->play(playOpts(THUNDER_LIVE_NOW)); quanta(600); H.poll();
    H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jz2.data(), jz2.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jp2.data(), jp2.size(), nullptr);
    H->padLive(2, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jb2.data(), jb2.size(), nullptr);   // to built-in sources (warmed here, on this thread)
    quanta(600); H.poll();
    H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jz.data(), jz.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jp.data(), jp.size(), nullptr);
    H->padLive(2, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)jb.data(), jb.size(), nullptr);   // and back to the files
    quanta(600); H.poll();
    H->stop(THUNDER_LIVE_NOW); quanta(2500); H.poll();
    const unsigned long n = g_cnt; const thunder_live_stats st = stats(H.h);
    CHECK(H->liveAdoptedForTest() == 1 && H->liveParamsAppliedForTest() == 6 && st.notes_live > 10, "one adoption, six parameter updates, live notes inside the counted run (%u, %u, %d)", H->liveAdoptedForTest(), H->liveParamsAppliedForTest(), st.notes_live);
    CHECK(n == 0, "%lu allocator calls on the audio path; first: %s", n, g_first);
  }
#else
  std::printf("psyn_files: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf("psyn_files: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
