// N1 (ctest `live_dry`): DRY NOTES through the live host (live.h thunder_live_note_on_dry / note_off_dry, THUNDER_LIVE_CAP2_DRY; live/dry_bus.h).
//   1. the API: the cap, the bounds, nothing sounds without a pad (DRYLVL no_pad), IDLE is enough.
//   2. LEVEL AND SOUND: the same pad on a flat track (note_on) and in a playing song: sample for sample, mono and stereo pads, pitches, reversed, chopped; with the limiter: the same, 3 ms (or 1 ms) later.
//   3. TIME: `at` is sample-exact whatever the call size; 64 slices booked ahead on ONE voice cut each other; a stop leaves them, a cut takes them.
//   4. THE SONG DOES NOT NOTICE: ELECTRO with dry notes = ELECTRO + the dry notes alone; stop, mute, reset track and the idle fade leave a dry note alone.
//   5. GLIDE from a note, TIE (Mono + Legato) also in the middle of a glide: no jump in the wave, the right pitch after, the gain kept.
//   6. RELEASE: the time constant of a synth pad, a drum pad's 4 ms, the gate (NX_REL), a retrigger on a voice, choke by `cut` without touching other voices.
//   7. AFTER AN EDIT: a note sent right after pads_publish plays the pads of that publish; a sounding note keeps its old buffer through collect().
//   8. THE LIMITER: a loud chord stays under the ceiling; NOLIM passes it; quiet: the bus is not run.
//   9. STRESS and ALLOCATION on the audio path.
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
using namespace lt;
static double peakOf(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }
static double maxDiff(const std::vector<float>& x, const std::vector<float>& y, size_t shiftY, size_t n) { double d = 0; for (size_t i = 0; i < n && i < x.size() && i + shiftY < y.size(); i++) d = std::max(d, (double)std::fabs(x[i] - y[i + shiftY])); return d; }
static int64_t firstNonZero(const std::vector<float>& l) { for (size_t i = 0; i < l.size(); i++) if (l[i] != 0) return (int64_t)i; return -1; }
static thunder_live_dry_note dn(int voice, int pad, double note = 48, uint32_t flags = THUNDER_LIVE_DRY_NOLIM) {
  thunder_live_dry_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = voice; n.pad = pad; n.pan = -1; n.flags = flags; n.note = note; n.vel = 1; n.from = -1; n.at = -1; return n; }
static int on(Host& H, const thunder_live_dry_note& n) { return H.h->noteOnDry(&n); }
static const int NS = 24000;
// pad 40: stereo, pad 41: a long steady sine (glides, releases), pad 42: a constant 0.9 (levels)
static void morePads(Host& H) {
  std::vector<float> l((size_t)NS), r((size_t)NS); for (int i = 0; i < NS; i++) { l[(size_t)i] = (float)(0.4 * std::sin(0.031 * i + 0.3)); r[(size_t)i] = (float)(0.25 * std::sin(0.047 * i + 1.1)); }
  H.h->padSet(40, l.data(), r.data(), NS, SR);
  std::vector<float> s(480000); for (size_t i = 0; i < s.size(); i++) s[i] = (float)(0.5 * std::sin(2 * 3.14159265358979323846 * 200 * (double)i / SR));
  H.h->padSet(41, s.data(), s.data(), (int64_t)s.size(), SR);
  std::vector<float> c(480000, 0.9f); H.h->padSet(42, c.data(), c.data(), (int64_t)c.size(), SR);
}
static int load(Host& H) { static PadSet ps; const int a = H.loadPads(ps); morePads(H); const int b = H.h->padsPublish(); std::vector<float> l, r; int64_t f = 0; H.run(l, r, 128, 128, f); return a ? a : b; }

int main() {
  // 1 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_DRY) != 0, "cap DRY");
  {
    Host H(opts()); if (!H.h) return 1;
    auto bad = [&](void (*f)(thunder_live_dry_note&)) { thunder_live_dry_note n = dn(0, 0); f(n); return on(H, n) == THUNDER_LIVE_E_ARG; };
    CHECK(bad([](thunder_live_dry_note& n) { n.voice = -1; }) && bad([](thunder_live_dry_note& n) { n.voice = 32; }), "voice bounds");
    CHECK(bad([](thunder_live_dry_note& n) { n.pad = -1; }) && bad([](thunder_live_dry_note& n) { n.pad = 256; }), "pad bounds");
    CHECK(bad([](thunder_live_dry_note& n) { n.note = NAN; }) && bad([](thunder_live_dry_note& n) { n.note = 127.5; }) && bad([](thunder_live_dry_note& n) { n.vel = 1.1; }) && bad([](thunder_live_dry_note& n) { n.pan = 256; }), "note, vel, pan");
    CHECK(bad([](thunder_live_dry_note& n) { n.flags = 1; }) && bad([](thunder_live_dry_note& n) { n.flags = 16; }) && bad([](thunder_live_dry_note& n) { n.from = -2; }) && bad([](thunder_live_dry_note& n) { n.glide = -1; }) && bad([](thunder_live_dry_note& n) { n.release = NAN; }) && bad([](thunder_live_dry_note& n) { n.size = 8; }), "flags, glide, release, size");
    CHECK(H.h->noteOnDry(nullptr) == THUNDER_LIVE_E_ARG && H.h->noteOffDry(1, 2, -1) == THUNDER_LIVE_E_ARG && thunder_live_note_on_dry(nullptr, nullptr) != 0 && thunder_live_note_off_dry(nullptr, 1, 0, -1) != 0, "null");
    thunder_live_note_x x; std::memset(&x, 0, sizeof x); x.has = THUNDER_LIVE_NX_CHOP; x.dur_sec = 0; thunder_live_dry_note n = dn(0, 0); n.x = &x; CHECK(on(H, n) == THUNDER_LIVE_E_ARG, "a bad shape");
    x.dur_sec = 0.1; n.flags |= THUNDER_LIVE_DRY_TIE; CHECK(on(H, n) == THUNDER_LIVE_E_ARG, "a tie has no shape");
    std::vector<float> l, r; int64_t f = 0; CHECK(on(H, dn(0, 0)) == 0, "before any pad"); H.run(l, r, 4800, 480, f); CHECK(peakOf(l, 0, 4800) == 0, "silent");
    load(H); H.poll(); on(H, dn(0, 200)); on(H, dn(1, 0)); l.clear(); r.clear(); H.run(l, r, 9600, 480, f); CHECK(peakOf(l, 0, 9600) > 0.05, "IDLE, no song: it sounds");
    int recs = 0; thunder_live_ev_drylvl d{}; float pk = 0; for (auto& e : H.poll()) if (evType(e) == THUNDER_LIVE_EV_DRYLVL) { d = evAs<thunder_live_ev_drylvl>(e); recs++; pk = std::max(pk, d.pk); CHECK(d.h.bytes == sizeof d, "size"); }
    double want = 0; for (size_t i = 0; i < l.size(); i++) want = std::max(want, 0.5 * std::fabs((double)l[i] + r[i]));
    CHECK(recs >= 4 && d.notes == 1 && d.no_pad == 2 && std::fabs(pk - want) < 1e-6, "DRYLVL %d records, notes %u, no pad %u, pk %g (%g)", recs, d.notes, d.no_pad, pk, want);
    CHECK(stats(H.h).notes == 0, "not one of the song's notes");
  }
  // 2 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    struct { int pad; double note; int pan; bool rev; double ofs, dur; } T[] = {{0, 48, -1, false, 0, 0}, {40, 48, -1, false, 0, 0}, {40, 55, -1, false, 0, 0}, {12, 41.5, -1, false, 0, 0}, {40, 48, 30, false, 0, 0}, {0, 48, 200, false, 0, 0}, {40, 50, -1, true, 0, 0}, {40, 48, -1, false, 0.1, 0.12}, {0, 60, -1, true, 0.1, 0.2}};
    for (auto& t : T) {
      thunder_live_note_x x; std::memset(&x, 0, sizeof x); if (t.dur > 0) { x.has = THUNDER_LIVE_NX_CHOP; x.ofs_sec = t.ofs; x.dur_sec = t.dur; }
      std::vector<float> a, b, c, ar, br, cr; int64_t f = 128;
      { Host H(opts()); load(H); H.h->noteOnX(5, t.pad, t.note, 0.8, t.pan, -1, t.rev ? 2 : 0, 1000, &x); H.run(a, ar, 26000, 480, f); }
      f = 128; { Host H(opts()); load(H); auto n = dn(3, t.pad, t.note, THUNDER_LIVE_DRY_NOLIM | (t.rev ? THUNDER_LIVE_DRY_REV : 0)); n.vel = 0.8; n.pan = t.pan; n.at = 1000; n.x = &x; CHECK(on(H, n) == 0, "on"); H.run(b, br, 26000, 480, f); }
      CHECK(peakOf(a, 0, a.size()) > 0.03 && maxDiff(a, b, 0, a.size()) < 1e-7 && maxDiff(ar, br, 0, a.size()) < 1e-7, "pad %d note %g pan %d: the flat track's note (diff %g %g, peak %g)", t.pad, t.note, t.pan, maxDiff(a, b, 0, a.size()), maxDiff(ar, br, 0, a.size()), peakOf(a, 0, a.size()));
      for (int low = 0; low < 2; low++) {
        c.clear(); cr.clear(); f = 128; Host H(opts()); load(H); H.h->lowLatency(low); auto n = dn(3, t.pad, t.note, t.rev ? THUNDER_LIVE_DRY_REV : 0); n.vel = 0.8; n.pan = t.pan; n.at = 1000; n.x = &x; on(H, n); H.run(c, cr, 26400, 480, f);
        const int lat = H.h->dryForTest().latency(); CHECK(lat > 0 && lat <= (low ? 60 : 160), "limiter latency %d", lat);
        CHECK(maxDiff(a, c, (size_t)lat, a.size()) < 1e-6 && maxDiff(ar, cr, (size_t)lat, a.size()) < 1e-6, "with the limiter (low %d): the same, %d frames later (diff %g)", low, lat, maxDiff(a, c, (size_t)lat, a.size()));
      }
    }
  }
  // 3 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  for (int cs : {128, 480, 4096}) for (int64_t at : {(int64_t)1000, (int64_t)1001, (int64_t)5000, (int64_t)12345}) {
    Host H(opts(0, 4096)); load(H); auto n = dn(0, 0); n.at = at; on(H, n); std::vector<float> l, r; int64_t f = 128; H.run(l, r, 16000, cs, f);
    CHECK(firstNonZero(l) == at - 128, "at %lld, calls of %d: %lld", (long long)at, cs, (long long)firstNonZero(l) + 128);
  }
  {
    auto slices = [&](int mode, std::vector<float>& l, std::vector<float>& r) { Host H(opts()); load(H);
      for (int k = 0; k < 64; k++) { thunder_live_note_x x; std::memset(&x, 0, sizeof x); x.has = THUNDER_LIVE_NX_CHOP; x.ofs_sec = 0; x.dur_sec = 0.4; auto n = dn(7, 42); n.vel = (k % 2) ? 0.5 : 1; n.x = &x; n.at = 2000 + (int64_t)k * 3000; CHECK(on(H, n) == 0, "slice %d", k); }
      int64_t f = 128; H.run(l, r, 6000, 480, f); if (mode == 1) H.h->stop(-1); if (mode == 2) H.h->noteOffDry(1u << 7, 1, -1); H.run(l, r, 200000, 480, f); return H.h->dryForTest().pool().dropped(); };
    std::vector<float> l, r, l2, r2, l3, r3; CHECK(slices(0, l, r) == 0, "none dropped"); slices(1, l2, r2); slices(2, l3, r3);
    int ok = 0; for (int k = 0; k < 64; k++) { const size_t i = (size_t)(2000 - 128 + k * 3000 + 1500); const double w = 0.9 * ((k % 2) ? 0.5 : 1); if (std::fabs(l[i] - w) < 1e-3) ok++; }
    CHECK(ok == 64, "every slice alone at its time (%d of 64)", ok); CHECK(l == l2, "a stop leaves them"); CHECK(peakOf(l3, 6000 + 2500, l3.size()) == 0, "a cut takes the booked ones (%g)", peakOf(l3, 6000 + 2500, l3.size()));
  }
  // 4 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    const std::string song = electro(); const uint32_t fl = THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER;
    auto run = [&](bool play, bool dry, std::vector<float>& l, std::vector<float>& r) { Host H(opts(fl)); load(H); CHECK(H.song(song) == 0, "song"); int64_t f = 128; if (play) { auto p = playOpts(-1); CHECK(H.h->play(p) == 0, "play"); }
      auto d = [&](thunder_live_dry_note n) { if (dry) on(H, n); };
      H.run(l, r, 20000, 480, f); d(dn(0, 40, 48, 0)); H.run(l, r, 9000, 480, f); d(dn(1, 12, 60, 0)); d(dn(2, 200, 60, 0)); H.run(l, r, 9000, 480, f); if (dry) H.h->noteOffDry(2, 0, -1); H.run(l, r, 60000, 480, f); H.h->collect(); };
    std::vector<float> s, sr, d, dr, b, br; run(true, false, s, sr); run(false, true, d, dr); run(true, true, b, br);
    bool same = s.size() == b.size(); size_t at = 0; for (size_t i = 0; same && i < s.size(); i++) if (s[i] + d[i] != b[i] || sr[i] + dr[i] != br[i]) { same = false; at = i; }
    CHECK(peakOf(s, 0, s.size()) > 0.01 && peakOf(d, 0, d.size()) > 0.05 && same, "the song + the dry notes, bit for bit (first difference at %zu)", at);
  }
  {
    std::vector<float> l, r, m, mr; for (int k = 0; k < 2; k++) { Host H(opts()); load(H); int64_t f = 128; on(H, dn(0, 41)); auto& L = k ? m : l; auto& R = k ? mr : r; H.run(L, R, 4800, 480, f);
      if (k) { H.h->stop(-1); for (int t = 0; t < 32; t++) { H.h->mixSet(t, THUNDER_LIVE_MIX_MUTE, 1, 0, -1); H.h->stopTrack(t, -1); } H.h->mixSet(32, THUNDER_LIVE_MIX_VOL, 0, 0, -1); H.h->idleFade(1); } H.run(L, R, 48000 * 5, 480, f); }
    CHECK(l == m, "stop, mute, reset track, master 0, the idle fade: the dry note does not hear them");
  }
  // 5 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    auto period = [](const std::vector<float>& v, size_t a, size_t b) { double first = -1, last = -1; int n = 0; for (size_t i = a + 1; i < b; i++) if (v[i - 1] < 0 && v[i] >= 0) { const double z = (double)(i - 1) + v[i - 1] / (v[i - 1] - (double)v[i]); if (first < 0) first = z; else n++; last = z; } return n ? (last - first) / n : 0; };
    auto step = [](const std::vector<float>& v, size_t a, size_t b) { double d = 0; for (size_t i = a + 1; i < b; i++) d = std::max(d, (double)std::fabs(v[i] - v[i - 1])); return d; };
    const double P = SR / 200;   // the pad's own period
    { Host H(opts()); load(H); auto n = dn(0, 41, 60); n.from = 48; n.glide = 0.2; on(H, n); std::vector<float> l, r; int64_t f = 128; H.run(l, r, 24000, 480, f);
      const double p0 = period(l, 0, 960), p1 = period(l, 9600 - 960, 9600), p2 = period(l, 12000, 24000);
      CHECK(p0 < P && p0 > 0.9 * P && p1 < 0.53 * P && std::fabs(p2 - P / 2) < 0.01, "glide 48 -> 60 in 0.2 s: periods %g, %g, %g (pad %g)", p0, p1, p2, P); }
    { Host H(opts()); load(H); std::vector<float> l, r; int64_t f = 128; auto n = dn(4, 41, 48); n.vel = 0.7; n.release = 0.3; on(H, n); H.run(l, r, 4800, 480, f);
      auto t = dn(4, 41, 60, THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_TIE); t.glide = 0.2; on(H, t); H.run(l, r, 4800, 480, f);   // half way: rate 1.5
      t.note = 48; t.glide = 0.1; on(H, t); H.run(l, r, 9600, 480, f); t.note = 55; t.glide = 0; on(H, t); H.run(l, r, 9600, 480, f);
      const double mid = period(l, 9600 - 480, 9600), back = period(l, 15000, 19000), fifth = period(l, 19400, 28800), up = std::pow(2.0, 7.0 / 12);
      CHECK(std::fabs(mid - P / 1.475) < 0.06 * P && std::fabs(back - P) < 0.01 && std::fabs(fifth - P / up) < 0.01, "tie, tie in mid-glide, tie at once: periods %g, %g, %g", mid, back, fifth);
      CHECK(step(l, 100, l.size()) < 0.35 * 2 * 3.1416 * 200 / SR * 2.05, "no jump in the wave (largest step %g)", step(l, 100, l.size())); CHECK(std::fabs(peakOf(l, 20000, 28000) - 0.35) < 0.002, "the first note's level (%g)", peakOf(l, 20000, 28000));
      CHECK(H.h->dryForTest().voices() == 1, "one voice"); H.h->noteOffDry(1u << 4, 0, -1); H.run(l, r, 48000, 480, f); CHECK(H.h->dryForTest().voices() == 0, "released"); const size_t z = l.size(); on(H, t); H.run(l, r, 4800, 480, f); CHECK(peakOf(l, z, l.size()) == 0, "a tie with nothing sounding is nothing"); }
  }
  // 6 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    Host H(opts()); load(H); std::vector<float> l, r; int64_t f = 128;
    auto n = dn(0, 42); n.release = 0.46; on(H, n); H.run(l, r, 4800, 480, f); H.h->noteOffDry(1, 0, f); H.run(l, r, 9600, 480, f);
    CHECK(std::fabs(l[4799] - 0.9) < 1e-6 && std::fabs(l[10000] / l[5200] - std::exp(-1.0)) < 0.001, "release 0.46 s: 1/e after 0.1 s (%g)", l[10000] / l[5200]);
    H.h->noteOffDry(~0u, 1, f); H.run(l, r, 9600, 480, f); size_t z = l.size();
    { auto m = dn(0, 42); m.at = f; on(H, m); } H.run(l, r, 4800, 480, f); H.h->noteOffDry(1, 0, f); H.run(l, r, 4800, 480, f); CHECK(l[z + 4800 + 480] < 0.9 * 0.1 && peakOf(l, z + 4800 + 2400, l.size()) == 0, "a drum pad let go: 4 ms (%g)", l[z + 5280]);
    // a cut on a voice already in its release fades it in 4 ms (the page's stopVoice)
    z = l.size(); { auto m = dn(0, 42); m.at = f; m.release = 2; on(H, m); } H.run(l, r, 960, 480, f); H.h->noteOffDry(1, 0, f); H.run(l, r, 960, 480, f); H.h->noteOffDry(1, 1, f); H.run(l, r, 4800, 480, f);
    CHECK(l[z + 1919] > 0.8 && l[z + 1920] > 0.8 && std::fabs(l[z + 2300] / l[z + 2108] - std::exp(-1.0)) < 0.01 && peakOf(l, z + 1920 + 2400, l.size()) == 0, "cut in the release (%g, %g)", l[z + 1920], l[z + 2300] / l[z + 2108]);
    z = l.size(); thunder_live_note_x x; std::memset(&x, 0, sizeof x); x.has = THUNDER_LIVE_NX_REL; x.rel = 0.05; n = dn(1, 42); n.release = 0.46; n.x = &x; n.at = f; on(H, n); H.run(l, r, 9600, 480, f);
    CHECK(std::fabs(l[z + 2390] - 0.9) < 1e-6 && std::fabs(l[z + 2400 + 4800] / 0.9 - std::exp(-1.0)) < 0.003, "the gate: held 50 ms, then its release (%g)", l[z + 7200] / 0.9);
    H.h->noteOffDry(~0u, 1, f); H.run(l, r, 9600, 480, f); z = l.size();
    auto q = [&](int v, double vel) { auto m = dn(v, 42); m.vel = vel; m.at = f; on(H, m); }; q(2, 0.25); q(3, 0.5); H.run(l, r, 4800, 480, f); CHECK(std::fabs(l[z + 4000] - 0.675) < 1e-5, "two voices add (%.9g)", l[z + 4000]);
    q(2, 0.25); H.run(l, r, 4800, 480, f); CHECK(std::fabs(l[z + 9000] - 0.675) < 1e-5, "a retrigger replaces its own voice only (%g)", l[z + 9000]);
    H.h->noteOffDry(1u << 3, 1, f); q(4, 0.1); H.run(l, r, 4800, 480, f); CHECK(std::fabs(l[z + 14000] - 0.315) < 1e-5, "choke: voice 3 cut, 2 and 4 sound (%g)", l[z + 14000]);
  }
  // 6b: what sounds and what is booked on one voice ------------------------------------------------------------------------------------------------------------------------------------------
  {
    auto lv = [](Host& H, double vel, int voice, int64_t at, double rel = 0) { auto m = dn(voice, 42); m.vel = vel; m.at = at; m.release = rel; on(H, m); };
    std::vector<float> l, r; int64_t f = 128;
    { Host H(opts()); load(H); lv(H, 1, 0, 128, 0.1); lv(H, 0.5, 0, 48000, 0.1); H.run(l, r, 4800, 480, f); H.h->noteOffDry(1, 0, f + 480); H.run(l, r, 34000, 480, f); CHECK(l[4000] > 0.89 && peakOf(l, 30000, 38000) == 0, "an off lets the SOUNDING note go though another is booked (%g)", peakOf(l, 30000, 38000)); H.run(l, r, 12000, 480, f); CHECK(std::fabs(l[49000] - 0.45) < 1e-5, "the booked note still comes (%g)", l[49000]); }
    l.clear(); r.clear(); f = 128;
    { Host H(opts()); load(H); lv(H, 1, 0, 128, 0.1); H.h->noteOffDry(1, 0, 40000); H.run(l, r, 4800, 480, f); lv(H, 0.5, 0, -1); H.run(l, r, 9600, 480, f); CHECK(std::fabs(l[14000] - 0.45) < 1e-3, "an off booked for later, then a retrigger: the old note gives way (%g)", l[14000]); }
    l.clear(); r.clear(); f = 128;
    { Host H(opts()); load(H); for (int k = 0; k < 60; k++) lv(H, 1, 0, 1000 + k * 12000); H.run(l, r, 24000, 480, f); lv(H, 0.5, 0, -1); H.run(l, r, 4800, 480, f); CHECK(H.h->dryForTest().voices() == 1, "a note now drops what was booked on its voice (%d)", H.h->dryForTest().voices()); H.run(l, r, 48000, 480, f); CHECK(std::fabs(peakOf(l, 30000, 70000) - 0.45) < 1e-5, "and plays alone (%g)", peakOf(l, 30000, 70000));
      for (int q = 0; q < 6; q++) { for (int k = 0; k < 64; k++) lv(H, 1, 3, f + 1000 + (int64_t)k * 12000); H.run(l, r, 960, 480, f); H.h->noteOffDry(1u << 3, 1, -1); H.run(l, r, 960, 480, f); }
      for (int q = 0; q < 4; q++) { if (q & 1) H.h->noteOffDry(1u << 3, 1, -1); for (int k = 0; k < 64; k++) lv(H, 1, 3, f + 2000 + (int64_t)k * 12000); if (q >= 2) H.run(l, r, 480, 480, f); }   // again at once, with a cut and without, in one quantum
      CHECK(H.h->dryForTest().pool().dropped() == 0 && H.h->dryForTest().voices() <= 66, "64 slices again with nothing rendered between (%u dropped, %d voices)", H.h->dryForTest().pool().dropped(), H.h->dryForTest().voices()); H.h->noteOffDry(1u << 3, 1, -1); H.run(l, r, 960, 480, f);
      CHECK(H.h->dryForTest().pool().dropped() == 0 && H.h->dryForTest().voices() <= 2, "booked and cut six times: no voice kept, none dropped (%u, %d)", H.h->dryForTest().pool().dropped(), H.h->dryForTest().voices()); }
    // a tie booked for later keeps the glide that runs until then
    l.clear(); r.clear(); f = 128;
    { std::vector<float> a, ar; int64_t fa = 128; Host G(opts()), H(opts()); load(G); load(H); for (Host* q : {&G, &H}) { auto n = dn(0, 41, 60); n.from = 48; n.glide = 0.4; n.at = 128; on(*q, n); } auto t = dn(0, 41, 50, THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_TIE); t.glide = 0.1; t.at = 128 + 9600; on(H, t); G.run(a, ar, 24000, 480, fa); H.run(l, r, 24000, 480, f);
      CHECK(maxDiff(a, l, 0, 9590) < 1e-6 && maxDiff(a, l, 0, 14000) > 0.05, "the running glide goes on until the tie (diff %g, after it %g)", maxDiff(a, l, 0, 9590), maxDiff(a, l, 0, 14000)); }
    // the limiter comes back with nothing old in it
    l.clear(); r.clear(); f = 128;
    { Host H(opts()); load(H); auto n = dn(0, 42, 48, 0); n.vel = 0.5; on(H, n); H.run(l, r, 4800, 480, f); on(H, dn(1, 41)); H.run(l, r, 4800, 480, f); H.h->noteOffDry(3, 1, -1); H.run(l, r, 48000 * 3, 480, f); const size_t z = l.size(); n = dn(2, 42, 48, 0); n.vel = 1e-6; on(H, n); H.run(l, r, 4800, 480, f); CHECK(peakOf(l, z, l.size()) < 1e-5, "no old sound (%g)", peakOf(l, z, l.size())); }
  }
  // other rates: the flat track's note there too
  for (double sr : {44100.0, 96000.0, 192000.0}) {
    auto o = opts(); o.sample_rate = sr; std::vector<float> a, ar, b, br; int64_t f = 128; { Host H(o); load(H); H.h->noteOn(5, 40, 50, 0.8, 128, -1, 0, 1000); H.run(a, ar, 20000, 480, f); } f = 128; { Host H(o); load(H); auto n = dn(3, 40, 50); n.vel = 0.8; n.at = 1000; on(H, n); H.run(b, br, 20000, 480, f); }
    CHECK(peakOf(a, 0, a.size()) > 0.1 && maxDiff(a, b, 0, a.size()) < 1e-7, "%g Hz (diff %g)", sr, maxDiff(a, b, 0, a.size()));
  }
  // 7 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    Host H(opts()); load(H); std::vector<float> l, r; int64_t f = 128; on(H, dn(0, 42)); H.run(l, r, 4800, 480, f);
    for (int k = 0; k < 20; k++) { const float v = 0.1f + 0.02f * (float)k; std::vector<float> c(48000, v); H.h->padSet(42, c.data(), c.data(), 48000, SR); CHECK(H.h->padsPublish() == 0, "publish"); auto n = dn(1, 42); on(H, n); const size_t z = l.size(); H.run(l, r, 1920, 480, f); H.h->collect();
      CHECK(std::fabs(l[z + 1900] - (0.9f + v)) < 1e-4, "edit %d: the note right after it plays it, the old note goes on (%g, want %g)", k, l[z + 1900], 0.9f + v); }
  }
  // 8 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    std::vector<float> l, r, m, mr; for (int k = 0; k < 2; k++) { Host H(opts()); load(H); int64_t f = 128; for (int v = 0; v < 5; v++) on(H, dn(v, 41, 48 + v * 3, k ? THUNDER_LIVE_DRY_NOLIM : 0)); auto& L = k ? m : l; H.run(L, k ? mr : r, 48000, 480, f); H.h->noteOffDry(~0u, 1, -1); H.run(L, k ? mr : r, 4800, 480, f); CHECK(H.h->dryForTest().busy(), "the limiter runs on"); H.run(L, k ? mr : r, 48000 * 2, 480, f); CHECK(!H.h->dryForTest().busy(), "then rests"); }
    CHECK(peakOf(l, 0, l.size()) <= 0.8913 && peakOf(l, 0, l.size()) > 0.8 && peakOf(m, 0, m.size()) > 2, "limited to %g, without it %g", peakOf(l, 0, l.size()), peakOf(m, 0, m.size()));
  }
  // 9 ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    Host H(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER)); load(H); int64_t f = 128; uint32_t rnd = 1; auto R = [&](uint32_t n) { rnd = rnd * 1664525u + 1013904223u; return (rnd >> 8) % n; };
    std::vector<float> a(480), b(480); double pk = 0; bool fin = true; int busy = 0;
    for (int q = 0; q < 1500; q++) {
      const int k = q % 100 == 50 ? 400 : (int)R(6);
      for (int i = 0; i < k; i++) { auto n = dn((int)R(32), (int)R(64), 24 + R(72), (R(4) ? 0 : THUNDER_LIVE_DRY_NOLIM) | (R(8) ? 0 : THUNDER_LIVE_DRY_TIE) | (R(8) ? 0 : THUNDER_LIVE_DRY_REV)); n.release = R(2) ? 0.2 : 0; n.from = R(3) ? -1 : 40; n.glide = R(3) * 0.05; if (R(3) == 0) n.at = f + R(9000); const int rc = on(H, n); if (rc == THUNDER_LIVE_E_BUSY) busy++; else CHECK(rc == 0, "rc %d", rc); if (R(3) == 0) H.h->noteOffDry(1u << R(32), (int)R(2), R(2) ? -1 : f + R(3000)); }
      g_on = 1; H.h->process(a.data(), b.data(), 480, f, 0); g_on = 0; f += 480;
      for (float v : a) { fin = fin && std::isfinite(v); pk = std::max(pk, (double)std::fabs(v)); }
      if (q % 7 == 0) H.h->collect();
    }
    CHECK(fin && pk > 0.1 && busy > 0, "finite, peak %g, busy %d", pk, busy); CHECK(H.h->dryForTest().voices() <= kDryPool, "voices");
    CHECK(H.h->dryForTest().pool().autoDropped() == 0, "no automation event dropped (%u)", H.h->dryForTest().pool().autoDropped());
#ifdef ALLOC_AUDIT
    CHECK(g_cnt == 0, "allocations on the audio path: %lu: %s", g_cnt, g_first);
#endif
  }
  std::printf("live_dry: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
