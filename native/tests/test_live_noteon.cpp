// n1/note-on (ctest `live_noteon`): HAND-PLAYED notes through the live host (live.h thunder_live_note_on / note_off, THUNDER_LIVE_CAP_NOTE_ON).
//   1. the API: the cap, the bounds (E_ARG), a note needs no song (IDLE).
//   2. a note sounds on the RIGHT TRACK: it goes through that track's mixer strip (mute / solo / volume of the track it was played on only).
//   3. SAMPLE-EXACT: a note with `at` starts on that very frame, whatever the call size; `at` NOW starts at the next quantum's first sample.
//   4. TAKEOVER: a mono note lets the track's sounding voices go (the page's coreTake), a poly note joins them up to the cap of four; the choke group is taken.
//   5. note_off: the track's voices (or the named columns) let go; a sampler pad with no off keeps ringing to its end.
//   6. DURING A PLAYING SONG: the song is bit-identical up to the note's frame, the note adds to it, a mono note on a track the song plays takes it over, the song keeps going.
//   7. STRESS: many notes on every track, ring full (E_BUSY keeps its meaning), a stop clears the waiting list, output finite, voices bounded.
//   8. ALLOCATION on the audio path (Linux / glibc, not under a sanitizer): note_on / note_off / song / stop, counted with malloc and friends; note_on_x too (n1/note-on-chop).
//   9. A NOTE WITH A SHAPE (n1/note-on-chop, thunder_live_note_on_x, caps2 THUNDER_LIVE_CAP2_NOTE_CHOP): the cap; the checks (E_ARG, nothing queued); x NULL / has 0 is note_on bit for bit;
//      NX_CHOP plays the window of the pad (the plain note's output from ofsSec on) and ends at durSec / rate; reversed from the far end; the SAME as the song's own chopped note (a SLICES
//      instrument's slice 1, applyChop in the Seq) on the same frame; NX_OFS starts at ofs / 256 of the pad; NX_REL lets a synth pad go; a timed shaped note keeps its shape while it waits;
//      NX_ST finds the pad's stretched buffer (notes_stretch_exact; the output is the stretched pad) and with no buffer plays it unstretched, counted.
//  11. a hand-played note of a live pump synth twin and of a …waves live pad sounds, at the level of a note with no VOL column (it carries none).
//  10. LIVE-ENGINE PADS BY HAND (n1/live-pad-note-on, thunder_live_live_ready, caps2 THUNDER_LIVE_CAP2_LIVE_PAD): the cap; the report follows the pool the AUDIO SIDE holds (nothing before the quantum that
//      adopts an offer; a mask widened by pad_live_masks; 0 = all 33; NO_TRACKS = none; an offer replaced before adoption never shows; a parameter update moves nothing; a clear empties it); the checks (E_ARG);
//      a hand-played note of a live bass pad on a READY track is the song's own note of that pad (same onset, correlation 1), on a track the report leaves out it is silent and counted; no allocation on the
//      audio path for hand-played live notes.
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
#include "render/stretch.h"
#include "engine/pumpsynth.h"
using namespace lt;
// The pads snapshot is adopted in step 2 of a quantum, AFTER the commands of step 1: a note sent in the very first quantum after pads_publish finds no pads (counted notes_no_pad). The page publishes its pads long before a key is played.
static int loadW(Host& H, const PadSet& ps) { const int rc = H.loadPads(ps); std::vector<float> l, r; int64_t f = 0; H.run(l, r, 128, 128, f); return rc; }   // (the host's frame is 128 after this)

// 16 phrase rows, `first` the note of row 0 (-1 none), the rest empty
static std::string rows16(int first) { std::string s; for (int y = 0; y < 16; y++) s += std::string(y ? "," : "") + "[" + std::to_string(y == 0 ? first : -1) + ",-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]"; return s; }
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
  // 9. NOTE WITH A SHAPE (n1/note-on-chop) ----------------------------------------------------------------------------------------------------------------------------------------------------
  {
    CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_NOTE_CHOP) != 0, "caps2 NOTE_CHOP");
    auto nx = []() { thunder_live_note_x x; std::memset(&x, 0, sizeof x); return x; };
    { // the checks: every refusal is E_ARG and queues nothing
      Host H(opts(0, 4096)); if (!H.h) return 1; loadW(H, ps); LiveHost* h = H.h;
      auto bad = [&](const thunder_live_note_x& x, const char* what) { CHECK(h->noteOnX(0, 0, 48, 1, 128, -1, 0, -1, &x) == THUNDER_LIVE_E_ARG, "note_on_x refuses: %s", what); };
      thunder_live_note_x x = nx(); x.has = 16; bad(x, "an unknown bit");
      x = nx(); x.has = THUNDER_LIVE_NX_OFS; x.ofs = 256; bad(x, "ofs 256"); x.ofs = -1; bad(x, "ofs -1"); x.ofs = NAN; bad(x, "ofs NaN");
      x = nx(); x.has = THUNDER_LIVE_NX_CHOP; x.ofs_sec = 0; x.dur_sec = 0; bad(x, "durSec 0"); x.dur_sec = 0.1; x.ofs_sec = -0.1; bad(x, "ofsSec < 0"); x.ofs_sec = INFINITY; bad(x, "ofsSec inf"); x.ofs_sec = 0; x.dur_sec = 2e6; bad(x, "durSec 2e6");
      x = nx(); x.has = THUNDER_LIVE_NX_REL; x.rel = 0; bad(x, "rel 0"); x.rel = NAN; bad(x, "rel NaN");
      x = nx(); x.has = THUNDER_LIVE_NX_ST; x.st_mode = 2; x.st_bpm = 100; x.st_beats = 2; x.st_grain = 1; bad(x, "st without chop");
      x.has |= THUNDER_LIVE_NX_CHOP; x.dur_sec = 1; x.st_mode = 1; bad(x, "st mode 1"); x.st_mode = 2; x.st_bpm = 0; bad(x, "st bpm 0"); x.st_bpm = 100; x.st_beats = -1; bad(x, "st beats -1"); x.st_beats = 2; x.st_grain = 256; bad(x, "grain 256");
      x.st_grain = 1; x.st_sx = 2; bad(x, "sx 2"); x.st_sx = 1; x.st_gs = -1; bad(x, "gs -1"); x.st_gs = 0.05; x.st_pt = 128; bad(x, "pt 128"); x.st_pt = 0; x.st_rp = 256; bad(x, "rp 256");
      x.st_rp = 0; CHECK(h->noteOnX(0, 0, 48, 1, 128, -1, 0, -1, &x) == THUNDER_LIVE_OK, "a whole OLDSCHOOL key is taken");
      x = nx(); x.has = THUNDER_LIVE_NX_OFS; x.ofs = 10; CHECK(h->noteOnX(32, 0, 48, 1, 128, -1, 0, -1, &x) == THUNDER_LIVE_E_ARG && h->noteOnX(0, 0, 48, 1, 128, -1, 4, -1, &x) == THUNDER_LIVE_E_ARG, "the note's own checks still hold");
      CHECK(thunder_live_note_on_x(nullptr, 0, 0, 48, 1, 128, -1, 0, -1, &x) != THUNDER_LIVE_OK, "NULL handle");
      std::vector<float> l, r; int64_t fr = 128; H.run(l, r, 256, 128, fr);
      CHECK(h->handShapedForTest() == 1 && h->handNotesForTest() == 1, "only the accepted note reached the audio side (shaped %llu, notes %llu)", (unsigned long long)h->handShapedForTest(), (unsigned long long)h->handNotesForTest());
    }
    // one hand-played note on a fresh idle host at frame `at`; `x` may be null; output from host frame 128
    auto one = [&](int pad, double note, int flags, const thunder_live_note_x* x, int64_t at, int frames, std::vector<float>& l, std::vector<float>& r, int* exact = nullptr, int* unstr = nullptr) {
      Host H(opts(0, 4096)); if (!H.h) { g_fail++; return; } loadW(H, ps); int64_t fr = 128;
      const int rc = x ? H->noteOnX(0, pad, note, 1, 128, -1, flags, at, x) : H->noteOn(0, pad, note, 1, 128, -1, flags, at);
      CHECK(rc == THUNDER_LIVE_OK, "note (rc %d)", rc);
      H.run(l, r, frames, 480, fr);
      if (exact) *exact = stats(H.h).notes_stretch_exact; if (unstr) *unstr = stats(H.h).notes_stretched;
    };
    { // x NULL and has 0: exactly note_on
      std::vector<float> a, ar, b, br, c, cr; thunder_live_note_x z = nx();
      one(0, 50, 0, nullptr, 1000, 20000, a, ar); one(0, 50, 0, &z, 1000, 20000, b, br);
      Host H(opts(0, 4096)); loadW(H, ps); int64_t fr = 128; H->noteOnX(0, 0, 50, 1, 128, -1, 0, 1000, nullptr); H.run(c, cr, 20000, 480, fr);
      CHECK(a == b && a == c && ar == br, "note_on_x with no shape is note_on bit for bit");
    }
    const int64_t AT = 1000; const size_t S0 = (size_t)(AT - 128);   // the note's first output sample
    { // NX_CHOP: the window of the pad, cut at durSec / rate
      std::vector<float> p, pr, c, cr; thunder_live_note_x x = nx(); x.has = THUNDER_LIVE_NX_CHOP; x.ofs_sec = 0.1; x.dur_sec = 0.05;
      one(0, 48, 0, nullptr, AT, 30000, p, pr); one(0, 48, 0, &x, AT, 30000, c, cr);
      const size_t ofsF = (size_t)(0.1 * SR), durF = (size_t)(0.05 * SR);
      double md = 0; for (size_t i = 200; i < durF - 10; i++) md = std::max(md, (double)std::fabs(c[S0 + i] - p[S0 + ofsF + i]));
      CHECK(md < 1e-6, "NX_CHOP: after the 1.5 ms fade-in the note IS the pad from ofsSec on (max diff %g)", md);
      CHECK(peakOf(c, S0 + durF + 600, S0 + durF + 2300) < 0.1 * peakOf(p, S0 + ofsF + durF + 600, S0 + ofsF + durF + 2300) && peakOf(c, S0 + durF + 2400, S0 + durF + 6000) == 0,
            "NX_CHOP: let go at durSec (4 ms fade, silent after its 48 ms) (peaks %g, %g)", peakOf(c, S0 + durF + 600, S0 + durF + 2300), peakOf(c, S0 + durF + 2400, S0 + durF + 6000));
      CHECK(peakOf(c, S0 + durF - 200, S0 + durF) > 0.01, "NX_CHOP: still sounding just before the cut");
      // an octave up: the same window ends in half the time (cut = t + durSec / rate)
      std::vector<float> o, orr; one(0, 60, 0, &x, AT, 30000, o, orr);
      CHECK(peakOf(o, S0 + durF / 2 + 2400, S0 + durF + 6000) == 0 && peakOf(o, S0 + durF / 2 - 200, S0 + durF / 2) > 0.01, "NX_CHOP at rate 2 ends after durSec / 2");
      // reversed: from the far end of the window (dur - ofsSec - durSec): sounds for durSec, then silent
      std::vector<float> v, vr; one(0, 48, 2, &x, AT, 30000, v, vr);
      CHECK(peakOf(v, S0 + 200, S0 + durF - 200) > 0.01 && peakOf(v, S0 + durF + 2400, S0 + durF + 6000) == 0, "NX_CHOP reversed: sounds for durSec, then silent");
    }
    { // the SAME as the song's own chopped note: a SLICES 4 instrument plays C#4 (slice 1) on row 0 of track 0; the hand note gets what applyChop gives (ofsSec = loop/4, durSec = loop/4, rate 1)
      const std::string song = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[16],\"insts\":[{\"pad\":0,\"slc\":4}],\"phrases\":[[" + rows16(49) + "]]}";
      const double loop = (double)PadSet::NS / SR;
      Host S(opts(0, 4096)); if (!S.h) return 1; CHECK(S.song(song) == 0, "slices song"); loadW(S, ps); CHECK(S->padChop(0, loop) == 0 && S->padsPublish() == 0, "pad_chop");
      std::vector<float> sl, sr2; int64_t fr = 128; S.run(sl, sr2, 512, 128, fr); sl.clear(); sr2.clear();
      CHECK(S->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play"); S.run(sl, sr2, 16000, 128, fr);
      int64_t on = firstNonZero(sl, sr2); CHECK(on >= 0, "the song's slice sounds");
      const int64_t atH = 128 + 512 + on - 1;   // (the 1.5 ms fade-in of a note that starts inside the pad begins at 0: the note's own first frame is silent, so it started one frame before the first sound)
      thunder_live_note_x x = nx(); x.has = THUNDER_LIVE_NX_CHOP; x.ofs_sec = loop / 4; x.dur_sec = loop / 4;
      std::vector<float> hl, hr; one(0, 48, 0, &x, atH, 512 + 16000, hl, hr); hl.erase(hl.begin(), hl.begin() + 512);
      const int64_t onH = firstNonZero(hl, hr);
      double xy = 0, xx = 0, yy = 0; for (size_t i = (size_t)on; i < (size_t)on + (size_t)(loop / 4 * SR) - 64 && i < sl.size(); i++) { xy += sl[i] * hl[i]; xx += sl[i] * sl[i]; yy += hl[i] * hl[i]; }
      const double cr = xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0;
      CHECK(std::llabs(onH - on) <= 1 && cr > 0.999999, "a hand-played chop note is the song's own sliced note: onset %lld vs %lld, correlation %.9f", (long long)onH, (long long)on, cr);
      auto endOf = [](const std::vector<float>& v) { for (int64_t i = (int64_t)v.size() - 1; i >= 0; i--) if (v[(size_t)i] != 0) return i; return (int64_t)-1; };
      CHECK(std::llabs(endOf(sl) - endOf(hl)) <= 2, "and ends with it (%lld vs %lld)", (long long)endOf(sl), (long long)endOf(hl));
    }
    { // NX_OFS: from ofs / 256 of the pad
      std::vector<float> p, pr, c, cr; thunder_live_note_x x = nx(); x.has = THUNDER_LIVE_NX_OFS; x.ofs = 128;
      one(0, 48, 0, nullptr, AT, 30000, p, pr); one(0, 48, 0, &x, AT, 30000, c, cr);
      const size_t half = PadSet::NS / 2; double md = 0; for (size_t i = 200; i < 8000; i++) md = std::max(md, (double)std::fabs(c[S0 + i] - p[S0 + half + i]));
      CHECK(md < 1e-6, "NX_OFS 128: the pad from its middle (max diff %g)", md);
      CHECK(peakOf(c, S0 + half + 100, S0 + half + 4000) == 0, "NX_OFS 128: ends half a pad sooner");
    }
    { // NX_REL: a synth-style pad (8: syn, 0.1 s release) lets go `rel` after its start; without, it rings
      std::vector<float> a, ar, b, br; thunder_live_note_x x = nx(); x.has = THUNDER_LIVE_NX_REL; x.rel = 0.05;
      one(8, 48, 0, nullptr, AT, 20000, a, ar); one(8, 48, 0, &x, AT, 20000, b, br);
      const double ra = peakOf(a, S0 + 16000, S0 + 18000), rb = peakOf(b, S0 + 16000, S0 + 18000);
      CHECK(ra > 0.001 && rb < 0.1 * ra, "NX_REL 0.05 s: let go (%g) where the plain note rings (%g)", rb, ra);
      CHECK(peakOf(b, S0, S0 + 2000) > 0.01, "NX_REL: it sounded first");
    }
    { // timed: a shaped note waiting in pend_ keeps its shape (the same as the NOW note, shifted); a STOP drops it with its shape
      thunder_live_note_x x = nx(); x.has = THUNDER_LIVE_NX_CHOP; x.ofs_sec = 0.1; x.dur_sec = 0.05;
      std::vector<float> a, ar, b, br; one(0, 48, 0, &x, 1000, 20000, a, ar); one(0, 48, 0, &x, 9000, 28000, b, br);
      CHECK(firstNonZero(b, br) == 9000 - 128 && std::equal(a.begin() + 872, a.begin() + 872 + 4000, b.begin() + 8872), "a timed shaped note is the NOW one, 8000 frames later");
      Host H(opts(0, 4096)); loadW(H, ps); int64_t fr = 128; std::vector<float> l, r; H->noteOnX(0, 0, 48, 1, 128, -1, 0, 20000, &x); H.run(l, r, 1024, 128, fr); H->stop(-1); H.run(l, r, 30000, 480, fr);
      CHECK(peakOf(l, 0, l.size()) == 0, "a STOP drops a waiting shaped note");
    }
    { // NX_ST: the pad's stretched buffer (a GRANULAR instrument in the published song: its buffer at 100 BPM, 2 beats), as the song's note would; no buffer: unstretched, counted
      const std::string gran = "{\"v\":6,\"bpm\":100,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[16],\"insts\":[{\"pad\":0,\"sync\":2,\"beats\":2,\"grain\":1}],\"phrases\":[[" + rows16(-1) + "]]}";
      std::vector<float> pad((size_t)48000); for (size_t i = 0; i < pad.size(); i++) pad[i] = 0.5f * (float)std::sin((double)i * 0.013) + 0.1f * (float)std::sin((double)i * 0.0071);
      Host H(opts(0, 4096)); if (!H.h) return 1; CHECK(H.song(gran) == 0, "granular song");
      CHECK(H->padSet(0, pad.data(), nullptr, (int64_t)pad.size(), SR) == 0 && H->padChop(0, 1.0) == 0 && H->padsPublish() == 0, "pad + chop");
      std::vector<float> l, r; int64_t fr = 128; H.run(l, r, 1024, 128, fr); l.clear(); r.clear();
      thunder_live_note_x x = nx(); x.has = THUNDER_LIVE_NX_CHOP | THUNDER_LIVE_NX_ST; x.ofs_sec = 0; x.dur_sec = 1.2; x.st_mode = 2; x.st_bpm = 100; x.st_beats = 2; x.st_grain = 1;
      CHECK(H->noteOnX(0, 0, 48, 1, 128, -1, 0, -1, &x) == 0, "st note"); H.run(l, r, 9600, 128, fr);
      StKey k; k.mode = 2; k.bpm = 100; k.beats = 2; k.grain = 1;
      const int64_t N = stretch_frames(k, SR, (int64_t)1 << 30); std::vector<float> ref((size_t)N, 0.0f); std::vector<int32_t> sc((size_t)stretch_scratch(k, SR, N) + 1);
      stretch_render(pad.data(), (int)pad.size(), SR, 1.0, k, ref.data(), N, sc.data());
      const int64_t on = firstNonZero(l, r); double xy = 0, xx = 0, yy = 0; for (int i = 0; i < 3000 && on >= 0; i++) { const double a = l[(size_t)on + (size_t)i], b = ref[(size_t)i]; xy += a * b; xx += a * a; yy += b * b; }
      const double cr = xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0;
      CHECK(stats(H.h).notes_stretch_exact == 1 && stats(H.h).notes_stretched == 0 && cr > 0.999, "NX_ST: the stretched buffer (exact %d, unstretched %d, corr %.6f)", stats(H.h).notes_stretch_exact, stats(H.h).notes_stretched, cr);
      int ex = -1, un = -1; std::vector<float> a, ar; one(0, 48, 0, &x, AT, 4000, a, ar, &ex, &un);   // the plain pads, no song: no buffer
      CHECK(ex == 0 && un == 1 && peakOf(a, S0, S0 + 2000) > 0.01, "NX_ST with no buffer: the pad unstretched, counted (exact %d, unstretched %d)", ex, un);
    }
  }
  // 10. LIVE-ENGINE PADS BY HAND (n1/live-pad-note-on) -------------------------------------------------------------------------------------------------------------------------------------------
  {
    CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_LIVE_PAD) != 0, "caps2 LIVE_PAD");
    static const char* kBass = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":600}}";
    static const char* kBass2 = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.4,\"bass\":{\"cut\":2400}}";
    auto lp = [](uint64_t mask) { thunder_render_live_params q; std::memset(&q, 0, sizeof q); q.size = sizeof q; q.track_mask = mask; return q; };
    const uint64_t ALL = ((uint64_t)1 << 33) - 1;
    { // the report
      Host H(opts(0, 4096)); if (!H.h) return 1; loadW(H, ps); LiveHost* h = H.h; int64_t fr = 128;
      uint64_t m[256]; uint32_t g = 99;
      CHECK(h->liveReady(m, 256, &g) == 0 && g == 0 && m[0] == 0, "no live pad: nothing ready, gen 0");
      CHECK(h->liveReady(m, -1, &g) == THUNDER_LIVE_E_ARG && h->liveReady(m, 257, &g) == THUNDER_LIVE_E_ARG && h->liveReady(nullptr, 1, &g) == THUNDER_LIVE_E_ARG, "bad n / masks: E_ARG");
      CHECK(h->liveReady(nullptr, 0, nullptr) == 0, "masks NULL, n 0, gen NULL: fine");
      CHECK(thunder_live_live_ready(nullptr, m, 1, &g) != THUNDER_LIVE_OK, "NULL handle");
      thunder_render_live_params q = lp(1 | 8);
      CHECK(h->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &q) == 0, "pad_live bass on tracks 0 and 3");
      CHECK(h->liveReady(m, 256, &g) == 0 && m[0] == 0 && g == 0, "offered, not adopted: not ready yet (gen %u)", g);
      H.run(128, 128, fr);
      CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == (1 | 8) && g == 1, "adopted: pad 0 ready on tracks 0 and 3 (mask %llx, gen %u)", (unsigned long long)m[0], g);
      uint32_t g2 = 0; CHECK(h->liveReady(nullptr, 0, &g2) == 1 && g2 == 1, "polled again: the same gen");
      uint64_t mk[1] = {1 | 8 | 32}; CHECK(h->padLiveMasks(mk, 1) == 0, "widen to track 5");
      CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == (1 | 8) && g == 1, "the widened pool is not held yet: still tracks 0 and 3");
      H.run(128, 128, fr);
      CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == (1 | 8 | 32) && g == 2, "the widened pool held: tracks 0, 3, 5 (gen %u)", g);
      q = lp(1 | 8 | 32); CHECK(h->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass2, std::strlen(kBass2), &q) == 0 && !h->livePendingForTest(), "a parameter update (same kind and mask): no rebuild");
      H.run(128, 128, fr); CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == (1 | 8 | 32) && g == 2, "a parameter update moves nothing (gen %u)", g);
      // two offers before a quantum: only the second is ever held
      mk[0] = 0; CHECK(h->padLiveMasks(mk, 1) == 0, "all tracks (offer A)");
      mk[0] = 4; CHECK(h->padLiveMasks(mk, 1) == 0 && h->liveReady(m, 256, &g) == 1 && m[0] == (1 | 8 | 32), "track 2 only (offer B replaces A): still the old pool");
      H.run(128, 128, fr); CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == 4 && g == 3, "B held: track 2 only (mask %llx, gen %u)", (unsigned long long)m[0], g);
      // an offer after an adopted one (its exchange finds the slot empty): the adopted one is taken as held even with no liveReady call between
      mk[0] = 0; h->padLiveMasks(mk, 1); H.run(128, 128, fr);   // adopted, nobody asked
      mk[0] = THUNDER_RENDER_LIVE_NO_TRACKS; h->padLiveMasks(mk, 1);   // offered, not adopted
      CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == ALL, "mask 0 = all 33 tracks (mask %llx), learnt at the next offer", (unsigned long long)m[0]);
      H.run(128, 128, fr); CHECK(h->liveReady(m, 256, &g) == 0 && m[0] == 0, "NO_TRACKS: no node, not ready");
      mk[0] = 2; h->padLiveMasks(mk, 1); H.run(128, 128, fr);
      CHECK(h->padLiveClear(0) == 0, "clear"); CHECK(h->liveReady(m, 256, &g) == 1 && m[0] == 2, "cleared, not adopted: still ready on track 1");
      H.run(128, 128, fr); const uint32_t gc = g; CHECK(h->liveReady(m, 256, &g) == 0 && m[0] == 0 && g == gc + 1, "cleared and adopted: nothing ready");
      CHECK(h->liveReady(m, 4, &g) == 0, "n below 256: the count is still of all pads");
    }
    // a hand-played note of the live bass pad on a ready track IS the song's own note of the pad (track 0, ROW 1, note 40). Row 1 (6000 frames after the play's start, 112 frames into a quantum), not row 0:
    // a live engine runs `latency()` frames ahead of the mixer (bass 32), so a hand note whose frame is within the first latency frames of a quantum (row 0 is the play's first sample; a NOW note always is)
    // is booked late and sounds at the engine's clock (stats live_late), up to latency frames after its `at`. The song's own row-0 note is booked by the sequencer ahead of time.
    std::string rows; for (int y = 0; y < 16; y++) rows += std::string(y ? "," : "") + "[" + std::to_string(y == 1 ? 40 : -1) + ",-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
    const std::string song = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[16],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[" + rows + "]]}";
    const int64_t NN = 30000;
    std::vector<float> sl, sr2; int64_t onS = -1, atH = -1;
    { Host S(opts(0, 4096)); if (!S.h) return 1; CHECK(S.song(song) == 0, "bass song"); loadW(S, ps);
      thunder_render_live_params q = lp(1); CHECK(S->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &q) == 0, "song host: pad_live");
      int64_t fr = 128; S.run(512, 128, fr);
      CHECK(S->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play"); S.run(sl, sr2, NN, 128, fr);
      onS = firstNonZero(sl, sr2);
      CHECK(onS >= 0 && stats(S.h).notes_live_played >= 1, "the song's live bass note sounds (onset %lld)", (long long)onS); }
    auto hand = [&](int track, uint64_t mask, int64_t at, std::vector<float>& l, std::vector<float>& r, int* live, int* played) {
      Host H(opts(0, 4096)); if (!H.h) { g_fail++; return; } loadW(H, ps);
      thunder_render_live_params q = lp(mask); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &q);
      int64_t fr = 128; H.run(512, 128, fr);
      uint64_t m[1]; H->liveReady(m, 1, nullptr);
      CHECK(((m[0] >> track) & 1) == ((mask >> track) & 1), "the report for track %d says what the note will do", track);
      CHECK(H->noteOn(track, 0, 40, 1, 128, -1, 0, at) == 0, "hand note"); H.run(l, r, NN, 128, fr);
      *live = stats(H.h).notes_live; *played = stats(H.h).notes_live_played;
    };
    { // the engine's own time from note-on to its first non-zero sample (a bass's attack): a probe note at a known frame; the song's note-on is that much before its first sound
      std::vector<float> pl0, pr0; int a = 0, b = 0; hand(0, 1, 640 + 2000, pl0, pr0, &a, &b);
      const int64_t d = firstNonZero(pl0, pr0) - 2000; CHECK(d >= 0 && d < 2000, "probe: the bass sounds %lld frames after its note-on", (long long)d);
      atH = 640 + onS - d; }
    { std::vector<float> hl, hr; int lv = 0, pl = 0; hand(0, 1, atH, hl, hr, &lv, &pl);
      const int64_t onH = firstNonZero(hl, hr);
      double xy = 0, xx = 0, yy = 0; for (size_t i = 0; i < (size_t)NN && i < sl.size() && i < hl.size(); i++) { xy += (double)sl[i] * hl[i]; xx += (double)sl[i] * sl[i]; yy += (double)hl[i] * hl[i]; }
      const double cr = xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0;
      double ratio = xx > 0 ? std::sqrt(yy / xx) : 0;
      std::printf("live_noteon 10: song onset %lld, hand onset %lld, correlation %.9f, level ratio %.6f\n", (long long)onS, (long long)onH, cr, ratio);
      CHECK(lv == 1 && pl == 1, "a hand-played live note on a ready track: the node took it (live %d, played %d)", lv, pl);
      CHECK(onH == onS && cr > 0.999999, "a hand-played live bass note is the song's own note of the pad: onset %lld vs %lld, correlation %.9f", (long long)onH, (long long)onS, cr);
    }
    { // NOW (the next quantum's first sample): late by the engine's run-ahead at most, counted (live_late); the page's keys are NOW notes
      Host H(opts(0, 4096)); if (!H.h) return 1; loadW(H, ps); thunder_render_live_params q = lp(1); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &q);
      int64_t fr = 128; H.run(512, 128, fr); std::vector<float> l, r; CHECK(H->noteOn(0, 0, 40, 1, 128, -1, 0, -1) == 0, "NOW note"); H.run(l, r, 4096, 128, fr);
      const int64_t on = firstNonZero(l, r);
      std::printf("live_noteon 10: a NOW live bass note sounds %lld frames after the quantum's start (live_late %u)\n", (long long)on, stats(H.h).live_late);
      CHECK(on >= 0 && on <= 40 && stats(H.h).notes_live_played == 1, "a NOW live note sounds within the engine's run-ahead (%lld frames)", (long long)on);
    }
    { std::vector<float> hl, hr; int lv = 0, pl = 0; hand(2, 1, -1, hl, hr, &lv, &pl);
      CHECK(lv == 1 && pl == 0 && peakOf(hl, 0, hl.size()) == 0, "on a track the report leaves out: silent and counted (live %d, played %d, peak %g)", lv, pl, peakOf(hl, 0, hl.size()));
    }
  }
  // 11. PUMP SYNTH TWINS AND …waves LIVE BY HAND ------------------------------------------------------------------------------------------------------------------------------------------------------
  {
    const char* kWaves = "{\"engine\":\"wavesl\",\"level\":0,\"tune\":0,\"drive\":0,\"wavesl\":{\"bus\":1,\"vel\":100},\"waves\":{\"modules\":[{\"id\":\"h\",\"type\":\"hostIn\",\"params\":{}},{\"id\":\"v\",\"type\":\"vco\",\"params\":{\"wave\":1}},"
                         "{\"id\":\"e\",\"type\":\"adsr\",\"params\":{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}},{\"id\":\"g\",\"type\":\"vca\",\"params\":{}},{\"id\":\"o\",\"type\":\"out\",\"params\":{}}],\"cables\":[{\"from\":[\"h\",\"pitch\"],\"to\":[\"v\",\"pitch\"]},"
                         "{\"from\":[\"h\",\"gate\"],\"to\":[\"e\",\"gate\"]},{\"from\":[\"v\",\"out\"],\"to\":[\"g\",\"in\"]},{\"from\":[\"e\",\"out\"],\"to\":[\"g\",\"cv\"]},{\"from\":[\"g\",\"out\"],\"to\":[\"o\",\"in\"]}]}}";
    struct K { const char* name; int kind; const char* js; }; const K ks[] = {{"pump MONO twin", THUNDER_RENDER_LIVE_PSYN, "{\"engine\":\"pmonol\",\"level\":0,\"tune\":0,\"drive\":0,\"pmonol\":{}}"}, {"waves live", THUNDER_RENDER_LIVE_WAVES, kWaves}};
    for (const K& k : ks) {
      if (k.kind == THUNDER_RENDER_LIVE_PSYN && !psyn_live_available()) { std::printf("live_noteon 11: %s skipped (no pump library in this build)\n", k.name); continue; }
      Host H(opts(0, 4096)); if (!H.h) return 1; loadW(H, ps); thunder_render_live_params q; std::memset(&q, 0, sizeof q); q.size = sizeof q; q.track_mask = 1;
      CHECK(H->padLive(0, k.kind, (const uint8_t*)k.js, std::strlen(k.js), &q) == 0, "%s: pad_live", k.name);
      int64_t fr = 0; H.run(512, 128, fr); uint64_t m[1] = {0}; H->liveReady(m, 1, nullptr); CHECK(m[0] == 1, "%s: reported ready, so the page sends its keys here (mask %llx)", k.name, (unsigned long long)m[0]);
      std::vector<float> l, r; CHECK(H->noteOn(0, 0, 60, 1, 128, 0, 0, -1) == 0, "%s: note_on", k.name); H.run(l, r, 24000, 128, fr);
      double pk = 0; for (float x : l) pk = std::max(pk, (double)std::fabs(x)); CHECK(pk > 0.02, "%s: a hand-played note sounds: peak %g", k.name, pk);
      std::printf("live_noteon 11: %s: peak %g\n", k.name, pk);
    }
  }
  // 8. allocation --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
#ifdef ALLOC_AUDIT
  { // n1/live-pad-note-on: hand-played notes of a live-engine pad (the LivePool::note path through Players::handNote), adoption included
    static const char* kAcid = "{\"engine\":\"acid\",\"level\":0,\"tune\":0,\"drive\":0,\"acid\":{}}";
    Host H(opts(THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_METERS, 4096)); if (!H.h) return 1; loadW(H, ps);
    thunder_render_live_params q; std::memset(&q, 0, sizeof q); q.size = sizeof q; q.track_mask = 0xFF;
    CHECK(H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), &q) == 0, "acid pad");
    static float L[128], R[128]; int64_t fr = 128; uint32_t rng = 99; auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) & 0xFFFF; };
    g_cnt = 0; g_have = false;
    for (int i = 0; i < 1500; i++) {
      if (i % 3 == 0) H->noteOn((int)(rnd() % 10), 1, (double)(30 + rnd() % 40), 0.9, 128, (int)(rnd() % 8), (int)(rnd() & 3), -1);
      if (i % 7 == 0) H->noteOff((int)(rnd() % 10), 0, -1);
      g_on = 1; if (H->process(L, R, 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); } fr += 128; g_on = 0;
      if (i % 50 == 0) { uint64_t m[256]; H->liveReady(m, 256, nullptr); }   // (control side, between quanta)
    }
    std::printf("live_noteon 10: %lu allocator calls on the audio path (hand-played live notes)\n", g_cnt);
    CHECK(g_cnt == 0 && stats(H.h).notes_live_played > 0, "allocation on the audio path for hand-played live notes (%lu, played %d); first: %s", g_cnt, stats(H.h).notes_live_played, g_first);
  }
  {
    Host H(opts(THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_METERS, 4096)); if (!H.h) return 1;
    CHECK(H.song(electro()) == 0 && loadW(H, ps) == 0, "song"); H->play(playOpts(THUNDER_LIVE_NOW));
    static float L[128], R[128]; int64_t fr = 128; int cnt = 0; uint32_t rng = 777; auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) & 0xFFFF; };
    auto quanta = [&](int n, bool notes) { for (int i = 0; i < n; i++) {
      if (notes) { thunder_live_note_x x; std::memset(&x, 0, sizeof x); x.has = THUNDER_LIVE_NX_CHOP | THUNDER_LIVE_NX_REL | ((rnd() & 1) ? THUNDER_LIVE_NX_OFS : 0u) | ((rnd() & 1) ? THUNDER_LIVE_NX_ST : 0u);   // n1/note-on-chop
        x.ofs = rnd() % 256; x.ofs_sec = (rnd() % 1000) / 4000.0; x.dur_sec = 0.01 + (rnd() % 1000) / 4000.0; x.rel = 0.02 + (rnd() % 100) / 200.0; x.st_mode = 2 + (int)(rnd() & 1); x.st_bpm = 120; x.st_beats = 4; x.st_grain = 1;
        H->noteOnX((int)(rnd() % 32), (int)(rnd() % 64), (double)(36 + rnd() % 48), 0.8, 128, -1, (int)(rnd() & 3), (rnd() & 1) ? -1 : fr + 200 + rnd() % 3000, &x); }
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
