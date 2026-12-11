// n1/note-on (ctest `live_noteon`): HAND-PLAYED notes through the live host (live.h thunder_live_note_on / note_off, THUNDER_LIVE_CAP_NOTE_ON).
//   1. the API: the cap, the bounds (E_ARG), a note needs no song (IDLE).
//   2. a note sounds on the RIGHT TRACK: it goes through that track's mixer strip (mute / solo / volume of the track it was played on only).
//   3. SAMPLE-EXACT: a note with `at` starts on that very frame, whatever the call size; `at` NOW starts at the next quantum's first sample.
//   4. TAKEOVER: a mono note lets the track's sounding voices go (the page's coreTake), a poly note joins them up to the cap of four; the choke group is taken.
//   5. note_off: the track's voices (or the named columns) let go; a sampler pad with no off keeps ringing to its end.
//   6. DURING A PLAYING SONG: the song is bit-identical up to the note's frame, the note adds to it, a mono note on a track the song plays takes it over, the song keeps going.
//   7. STRESS: many notes on every track, ring full (E_BUSY keeps its meaning), a stop clears the waiting list, output finite, voices bounded.
//   8. ALLOCATION on the audio path (Linux / glibc, not under a sanitizer): note_on / note_off / song / stop, counted with malloc and friends.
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
// The pads snapshot is adopted in step 2 of a quantum, AFTER the commands of step 1: a note sent in the very first quantum after pads_publish finds no pads (counted notes_no_pad). The page publishes its pads long before a key is played.
static int loadW(Host& H, const PadSet& ps) { const int rc = H.loadPads(ps); std::vector<float> l, r; int64_t f = 0; H.run(l, r, 128, 128, f); return rc; }   // (the host's frame is 128 after this)

static double peakOf(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }
static int64_t firstNonZero(const std::vector<float>& l, const std::vector<float>& r) { for (size_t i = 0; i < l.size(); i++) if (l[i] != 0 || r[i] != 0) return (int64_t)i; return -1; }

int main() {
  PadSet ps;
  // 1. API ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_NOTE_ON) != 0, "cap NOTE_ON");
  {
    Host H(opts(0, 4096)); if (!H.h) return 1; CHECK(loadW(H, ps) == 0, "pads");
    LiveHost* h = H.h;
    CHECK(h->noteOn(-1, 0, 48, 1, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "track < 0");
    CHECK(h->noteOn(32, 0, 48, 1, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "track 32");
    CHECK(h->noteOn(0, -1, 48, 1, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "pad -1");
    CHECK(h->noteOn(0, kRenderPads, 48, 1, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "pad too big");
    CHECK(h->noteOn(0, 0, NAN, 1, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "note NaN");
    CHECK(h->noteOn(0, 0, 128, 1, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "note 128");
    CHECK(h->noteOn(0, 0, 48, 1.5, 128, 0, 0, -1) == THUNDER_LIVE_E_ARG, "vel 1.5");
    CHECK(h->noteOn(0, 0, 48, 1, 256, 0, 0, -1) == THUNDER_LIVE_E_ARG, "pan 256");
    CHECK(h->noteOn(0, 0, 48, 1, 128, 8, 0, -1) == THUNDER_LIVE_E_ARG, "col 8");
    CHECK(h->noteOn(0, 0, 48, 1, 128, 0, 4, -1) == THUNDER_LIVE_E_ARG, "flags 4");
    CHECK(h->noteOff(32, 0, -1) == THUNDER_LIVE_E_ARG && h->noteOff(0, 256, -1) == THUNDER_LIVE_E_ARG, "note_off bounds");
    CHECK(thunder_live_note_on(nullptr, 0, 0, 48, 1, 128, 0, 0, -1) != THUNDER_LIVE_OK, "NULL handle");
    // no song, IDLE: the note sounds
    std::vector<float> l, r; int64_t fr = 128;
    CHECK(h->noteOn(0, 0, 48, 1, 128, 0, 0, -1) == THUNDER_LIVE_OK, "note_on idle");
    CHECK(H.run(l, r, 4800, 480, fr) == 0, "process");
    CHECK(peakOf(l, 0, 4800) > 0.01, "an idle host sounds a hand-played note (peak %g)", peakOf(l, 0, 4800));
    CHECK(stats(h).notes_played >= 1, "notes_played counts it");
  }
  // 2. the right track ---------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    Host H(opts(0, 4096)); if (!H.h) return 1; loadW(H, ps); LiveHost* h = H.h;
    auto playOn = [&](int track, std::vector<float>& l, std::vector<float>& r, int64_t& fr) { h->noteOn(track, 0, 48, 1, 128, 0, 0, -1); H.run(l, r, 2400, 128, fr); h->stopTrack(track, -1); H.run(l, r, 2400, 128, fr); };
    h->mixSet(0, THUNDER_LIVE_MIX_MUTE, 1, 0, -1);
    std::vector<float> l0, r0, l1, r1; int64_t fr = 128; H.run(l0, r0, 512, 128, fr); l0.clear(); r0.clear();
    playOn(0, l0, r0, fr);
    CHECK(peakOf(l0, 0, 2400) == 0, "a note on the MUTED track 0 is silent (peak %g)", peakOf(l0, 0, 2400));
    playOn(1, l1, r1, fr);
    CHECK(peakOf(l1, 0, 2400) > 0.01, "a note on track 1 sounds while track 0 is muted (peak %g)", peakOf(l1, 0, 2400));
    h->mixSet(0, THUNDER_LIVE_MIX_MUTE, 0, 0, -1); h->mixSet(1, THUNDER_LIVE_MIX_MUTE, 1, 0, -1);
    std::vector<float> l2, r2, l3, r3; playOn(0, l2, r2, fr); playOn(1, l3, r3, fr);
    CHECK(peakOf(l2, 0, 2400) > 0.01 && peakOf(l3, 0, 2400) == 0, "mute moved to track 1: track 0 sounds (%g), track 1 does not (%g)", peakOf(l2, 0, 2400), peakOf(l3, 0, 2400));
    // the strip's volume scales the note: track 2 at half volume is quieter than track 3 at full
    h->mixSet(1, THUNDER_LIVE_MIX_MUTE, 0, 0, -1); h->mixSet(2, THUNDER_LIVE_MIX_VOL, 112, 0, -1); h->mixSet(3, THUNDER_LIVE_MIX_VOL, 224, 0, -1);
    std::vector<float> l4, r4, l5, r5; playOn(2, l4, r4, fr); playOn(3, l5, r5, fr);
    CHECK(peakOf(l4, 0, 2400) > 0 && peakOf(l4, 0, 2400) < 0.8 * peakOf(l5, 0, 2400), "VOL 112 (%g) is quieter than VOL 224 (%g)", peakOf(l4, 0, 2400), peakOf(l5, 0, 2400));
    // pan: hard left sounds only on the left
    std::vector<float> l6, r6; h->noteOn(4, 0, 48, 1, 0, 0, 0, -1); H.run(l6, r6, 2400, 128, fr);
    CHECK(peakOf(l6, 0, 2400) > 0.01 && peakOf(r6, 0, 2400) < 0.05 * peakOf(l6, 0, 2400), "pan 0: left %g right %g", peakOf(l6, 0, 2400), peakOf(r6, 0, 2400));
  }
  // 3. sample-exact ------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  for (int cs : {128, 480, 4096}) {
    for (int64_t at : {(int64_t)1000, (int64_t)1001, (int64_t)5000, (int64_t)12345}) {
      Host H(opts(0, 4096)); if (!H.h) return 1; loadW(H, ps);
      std::vector<float> l, r; int64_t fr = 128; H->noteOn(0, 0, 48, 1, 128, 0, 0, at); H.run(l, r, 16000, cs, fr);
      const int64_t f = firstNonZero(l, r) + 128;   // (the output starts at host frame 128)
      CHECK(f == at, "call size %d: note at %lld starts at %lld", cs, (long long)at, (long long)f);
    }
  }
  { // NOW: the next quantum's first sample (frame 256 when two quanta have run)
    Host H(opts(0, 4096)); loadW(H, ps); std::vector<float> l, r; int64_t fr = 128; H.run(l, r, 256, 128, fr); l.clear(); r.clear();
    H->noteOn(0, 0, 48, 1, 128, 0, 0, -1); H.run(l, r, 1024, 128, fr);
    CHECK(firstNonZero(l, r) == 0, "NOW starts at the quantum's first sample (%lld)", (long long)firstNonZero(l, r));
  }
  // pitch: an octave up (note 60) plays the pad at twice the rate: it ends in half the time
  {
    Host H(opts(0, 4096)); loadW(H, ps); std::vector<float> a, ar, b, br; int64_t fr = 128;
    H->noteOn(0, 0, 48, 1, 128, 0, 0, -1); H.run(a, ar, 30000, 480, fr); H->noteOn(1, 0, 60, 1, 128, 0, 0, -1); H.run(b, br, 30000, 480, fr);
    auto endOf = [](const std::vector<float>& v) { for (int64_t i = (int64_t)v.size() - 1; i >= 0; i--) if (std::fabs(v[(size_t)i]) > 1e-6) return i; return (int64_t)-1; };
    const int64_t ea = endOf(a), eb = endOf(b);
    CHECK(ea > 20000 && eb > 9000 && eb < 0.6 * ea, "note 60 ends in about half the time of note 48 (%lld vs %lld)", (long long)eb, (long long)ea);
  }
  // 4. takeover ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    Host H(opts(0, 4096)); loadW(H, ps); std::vector<float> l, r; int64_t fr = 128;
    for (int k = 0; k < 6; k++) { H->noteOn(0, 0, 48 + k, 1, 128, 0, 1, -1); H.run(l, r, 128, 128, fr); }
    H.run(l, r, 128 * 100, 128, fr);   // (a voice that is let go fades over 12 time constants of 6 ms: about 0.07 s, and counts until then)
    CHECK(stats(H.h).voices == 4, "six poly notes on one track: the cap of four (%d voices)", stats(H.h).voices);
    H->noteOn(0, 0, 48, 1, 128, 0, 0, -1); H.run(l, r, 128 * 100, 128, fr);   // mono: the track's voices give way (4 ms, then the fade)
    CHECK(stats(H.h).voices == 1, "a mono note takes the track over: 1 voice (%d)", stats(H.h).voices);
    for (int t = 0; t < 4; t++) H->noteOn(t, 0, 48, 1, 128, 0, 0, -1);
    H.run(l, r, 128 * 4, 128, fr);
    CHECK(stats(H.h).voices >= 4, "notes on other tracks do not take track 0 over (%d)", stats(H.h).voices);
    // the choke group: pad 3 is in choke group 1; a note of pad 3 on ANOTHER track lets a pad-3 voice go
    Host G(opts(0, 4096)); loadW(G, ps); std::vector<float> gl, gr; int64_t gf = 128;
    G->noteOn(0, 3, 48, 1, 128, 0, 0, -1); G.run(gl, gr, 1024, 128, gf);
    G->noteOn(1, 3, 48, 1, 128, 0, 0, -1); G.run(gl, gr, 128 * 100, 128, gf);
    CHECK(stats(G.h).voices == 1, "a choke-group note on another track takes the first (%d voices)", stats(G.h).voices);
  }
  // 5. note_off ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    auto tail = [&](int pad, int mode) {   // mode 0: no off, 1: off all, 2: off of the note's column, 3: off of ANOTHER column
      Host H(opts(0, 4096)); loadW(H, ps); std::vector<float> l, r; int64_t fr = 128;
      H->noteOn(0, pad, 48, 1, 128, 2, 0, -1); H.run(l, r, 4000, 128, fr);
      if (mode == 1) H->noteOff(0, 0, -1); else if (mode == 2) H->noteOff(0, 1 << 2, -1); else if (mode == 3) H->noteOff(0, 1 << 5, -1);
      H.run(l, r, 16000, 128, fr);
      return peakOf(l, 4000 + 14400, 4000 + 16000);   // 0.3 s after the off: a 0.1 s release is down to 5 %% (the pad itself is still at about 25 %%)
    };
    for (int pad : {8, 9}) {   // pads >= 8 are the synth-style ones (`syn`, a 0.1 s release)
      const double none = tail(pad, 0), all = tail(pad, 1), col = tail(pad, 2), other = tail(pad, 3);
      CHECK(none > 0.001, "pad %d rings without an off (%g)", pad, none);
      CHECK(all < 0.25 * none, "pad %d: note_off(all) lets go (%g vs %g)", pad, all, none);
      CHECK(col < 0.25 * none, "pad %d: note_off(its column) lets go (%g vs %g)", pad, col, none);
      CHECK(other > 0.7 * none, "pad %d: note_off(another column) leaves it (%g)", pad, other);
    }
    // a one-shot sampler pad (no `syn`): an off still ends it on the track (the page's off)
    CHECK(tail(0, 1) < 1e-6, "pad 0: note_off(all) lets go (%g)", tail(0, 1));
  }
  // 6. during a playing song ---------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    const std::string text = electro();
    auto run = [&](bool hand, int track, int flags, std::vector<float>& l, std::vector<float>& r, int* voicesAfter) {
      Host H(opts(0, 4096)); if (!H.h) { g_fail++; return; }
      CHECK(H.song(text) == 0 && loadW(H, ps) == 0, "song");
      CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play"); int64_t fr = 128;
      if (hand) H->noteOn(track, 20, 48, 1, 128, 0, flags, 48000 + 17 + 128);
      CHECK(H.run(l, r, 96000, 480, fr) == 0, "process");
      if (voicesAfter) *voicesAfter = stats(H.h).notes_played;
    };
    std::vector<float> aL, aR, bL, bR; int na = 0, nb = 0;
    run(false, 15, 1, aL, aR, &na); run(true, 15, 1, bL, bR, &nb);
    size_t first = 0; while (first < aL.size() && aL[first] == bL[first] && aR[first] == bR[first]) first++;
    CHECK(first == 48017, "the song is bit-identical up to the hand-played note's frame (first difference %zu)", first);
    CHECK(nb == na + 1, "one more note played (%d vs %d)", nb, na);
    double ea = 0, eb = 0; for (size_t i = 48017; i < 48017 + 4000; i++) { ea += aL[i] * aL[i]; eb += bL[i] * bL[i]; }
    CHECK(std::fabs(eb - ea) > 1e-6, "the note changes the sound after its frame");
    // a MONO note on the song's own track takes it over: the song's voice there is cut, so the result differs from the POLY note on the same track
    std::vector<float> mL, mR, pL, pR; run(true, 0, 0, mL, mR, nullptr); run(true, 0, 1, pL, pR, nullptr);
    size_t d = 0; while (d < mL.size() && mL[d] == pL[d]) d++;
    CHECK(d < mL.size() && d >= 48017 && d < 48017 + 4000, "mono and poly hand-played notes on the song's track 0 differ from the note on (%zu)", d);
    // the song keeps stepping after a takeover: still sound at the end (the last second)
    CHECK(peakOf(mL, 90000, 96000) > 0.001, "the song plays on after a takeover (peak %g)", peakOf(mL, 90000, 96000));
  }
  // 7. stress ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    Host H(opts(THUNDER_LIVE_F_METERS, 4096)); if (!H.h) return 1; CHECK(H.song(electro()) == 0 && loadW(H, ps) == 0, "song"); H->play(playOpts(THUNDER_LIVE_NOW));
    uint32_t rng = 12345; auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) & 0xFFFF; };
    int64_t fr = 128; int busy = 0, sent = 0; std::vector<float> l, r;
    for (int q = 0; q < 400; q++) {
      for (int k = 0; k < 40; k++) {
        const int rc = (rnd() & 7) ? H->noteOn((int)(rnd() % 32), (int)(rnd() % 64), (double)(30 + rnd() % 60), (rnd() % 100) / 100.0, (int)(rnd() % 256), (int)(rnd() % 9) - 1, (int)(rnd() & 3), (rnd() & 3) ? -1 : (int64_t)(fr + rnd() % 20000))
                                 : H->noteOff((int)(rnd() % 32), (int)(rnd() & 255), -1);
        if (rc == THUNDER_LIVE_E_BUSY) busy++; else if (rc == 0) sent++; else { CHECK(false, "unexpected rc %d", rc); }
      }
      l.clear(); r.clear(); H.run(l, r, 128, 128, fr);
      for (float x : l) if (!std::isfinite(x)) { CHECK(false, "non-finite output"); break; }
      CHECK(stats(H.h).voices <= 64, "voices bounded (%d)", stats(H.h).voices);
      if (g_fail) break;
    }
    CHECK(sent > 10000, "many notes went through (%d, busy %d)", sent, busy);
    H->stop(-1); H.run(l, r, 128 * 4, 128, fr); l.clear(); r.clear(); H.run(l, r, 4800, 128, fr);
    std::printf("live_noteon stress: %d commands accepted, %d refused as busy, peak voices %d, stats.cmd_late %u\n", sent, busy, stats(H.h).peak_voices, stats(H.h).cmd_late);
  }
  // 8. allocation --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
#ifdef ALLOC_AUDIT
  {
    Host H(opts(THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_METERS, 4096)); if (!H.h) return 1;
    CHECK(H.song(electro()) == 0 && loadW(H, ps) == 0, "song"); H->play(playOpts(THUNDER_LIVE_NOW));
    static float L[128], R[128]; int64_t fr = 128; int cnt = 0; uint32_t rng = 777; auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) & 0xFFFF; };
    auto quanta = [&](int n, bool notes) { for (int i = 0; i < n; i++) {
      if (notes) for (int k = 0; k < 6; k++) { if (rnd() & 1) H->noteOn((int)(rnd() % 32), (int)(rnd() % 64), (double)(36 + rnd() % 48), 0.9, 128, (int)(rnd() % 8), (int)(rnd() & 3), (rnd() & 1) ? -1 : fr + 500 + rnd() % 3000); else H->noteOff((int)(rnd() % 32), (int)(rnd() & 255), -1); }
      g_on = cnt; if (H->process(L, R, 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); } fr += 128; g_on = 0; } };
    quanta(400, false); for (auto& r : H.poll()) (void)r;
    g_cnt = 0; cnt = 1; quanta(1500, true); H->stop(-1); quanta(40, true); H->play(playOpts(-1)); quanta(600, true); cnt = 0;
    std::printf("live_noteon: %lu allocator calls on the audio path\n", g_cnt);
    CHECK(g_cnt == 0, "allocation on the audio path; first: %s", g_first);
  }
#else
  std::printf("live_noteon: allocation audit skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf("live_noteon: %d checks\n", g_checks);
  std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail); return g_fail ? 1 : 0;
}
