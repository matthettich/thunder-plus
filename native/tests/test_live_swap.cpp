// n1/live-swap (ctest `live_swap`): live-engine pad edits heard WHILE A SONG PLAYS (CAP_LIVE_SWAP). NEEDS FABLE'S REVIEW (audio-thread pool swap with a tail).
//   (1) the swap is heard on the next note; the song is bit-identical before it (and through the old notes' ring-out); (2) a second swap waits for the tail; (3) a swap racing STOP; (4) stress + a threaded race; (5) no allocation.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <chrono>
#include <thread>
#include <new>
#include <string>
#include <vector>
// Clang before 22 does not define __SANITIZE_THREAD__ (nor, before 15, __SANITIZE_ADDRESS__): ask __has_feature too
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#  define LIVE_TEST_SANITIZED 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#    define LIVE_TEST_SANITIZED 1
#  endif
#endif
#if defined(__GLIBC__) && !defined(LIVE_TEST_SANITIZED)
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
// The aligned family (verifier D7): posix_memalign, aligned_alloc, memalign (and with them libstdc++'s aligned and nothrow operator new, which end in these or in malloc). The real ones are found with dlsym once.
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) note("posix_memalign"); g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) note("aligned_alloc"); g_on = on; return f(a, n); }
void* memalign(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("memalign"); if (on) note("memalign"); g_on = on; return f(a, n); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0; static char g_first[1]; static bool g_have = false;
#endif

#include "live_common.h"
#include "engine/pumpsynth.h"
#include "render/live_cfg.h"
#include "render/players.h"
#include "render/render.h"
using namespace lt;

static const char* kBass = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":600}}";
static const char* kAcid = "{\"engine\":\"acid\",\"level\":0,\"tune\":0,\"drive\":0,\"acid\":{}}";

// track 0: inst 0 -> pad 0 (live bass); track 1: inst 1 -> pad 1 (live acid); track 2: inst 2 -> pad 2 (sampler). Notes on even rows, offs on row 7.
static std::string song3() {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0,1,2]],\"chains\":[[[0,0]],[[1,0]],[[2,0]]],\"plen\":[8,8,8],\"insts\":[";
  for (int i = 0; i < 3; i++) { char b[80]; std::snprintf(b, sizeof b, "%s{\"pad\":%d,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}", i ? "," : "", i); s += b; }
  s += "],\"phrases\":[";
  for (int p = 0; p < 3; p++) {
    s += p ? ",[" : "[";
    for (int i = 0; i < 8; i++) { char b[120]; if (i % 2 == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,%d,-1,-1,-1,-1,-1,-1]", i ? "," : "", 40 + 5 * i + p, p); else std::snprintf(b, sizeof b, ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]"); s += b; }
    s += "]";
  }
  return s + "]}";
}


static const char* kMach = "{\"engine\":\"mach\",\"level\":0,\"tune\":0,\"drive\":0,\"mach\":{}}";
static const char* kBass2 = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.4,\"bass\":{\"cut\":2400}}";

static double rmsDiff(const std::vector<float>& a, const std::vector<float>& b, int64_t i0, int64_t i1) { double s = 0; for (int64_t i = i0; i < i1; i++) { const double d = (double)a[(size_t)i] - (double)b[(size_t)i]; s += d * d; } return std::sqrt(s / (double)(i1 - i0)); }
static bool finiteAll(const std::vector<float>& a) { for (float x : a) if (!std::isfinite(x) || std::fabs(x) > 64.f) return false; return true; }
static double peakOf(const std::vector<float>& a, size_t i0, size_t i1) { double p = 0; for (size_t i = i0; i < i1 && i < a.size(); i++) p = std::max(p, (double)std::fabs(a[i])); return p; }

// Pad 0 is bass; `kind0` is what it becomes at frame F (a rebuild: another kind). Returns the left channel; swapKind < 0: no swap.
static std::vector<float> runSong(const std::string& text, const PadSet& ps, const char* first, int firstKind, const char* second, int secondKind, int64_t F, int64_t N, int cs, unsigned* adopted = nullptr, const thunder_render_live_params* p2 = nullptr) {
  Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
  H->padLive(0, firstKind, (const uint8_t*)first, std::strlen(first), nullptr);
  H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr);
  H->play(playOpts(0)); std::vector<float> l, r; int64_t fr = 0;
  if (second) { H.run(l, r, F, cs, fr); H->padLive(0, secondKind, (const uint8_t*)second, std::strlen(second), p2); H.run(l, r, N - F, cs, fr); }
  else H.run(l, r, N, cs, fr);
  H.poll(); if (adopted) *adopted = H->liveAdoptedForTest();
  return l;
}

// run `n` frames in 0.25 s steps, collecting (control thread's collect, as a shell does) between them
static void runPoll(Host& H, std::vector<float>& l, std::vector<float>& r, int64_t n, int64_t& fr) { while (n > 0) { const int64_t c = std::min<int64_t>(n, 12000); H.run(l, r, c, 128, fr); H.poll(); H->collect(); n -= c; } }

int main() {
  const std::string text = song3();
  PadSet ps;
  const int64_t N = (int64_t)(SR * 5), F = 128 * 700;   // F: a quantum boundary inside phrase 2; notes every 0.25 s
  const int64_t NEXT = 108000;   // the sequencer books notes ahead of the audio: the note at 2.0 s was already booked on the old pool when the swap came; the first note that reaches the new pool is 2.25 s
  // ---- (1) the swap is heard on the next note; the song stays bit-identical up to and through the old note's ring-out
  for (int cs : {128, 480}) {
    const int64_t Fq = cs == 128 ? F : (F / 480) * 480;   // (a host call boundary)
    unsigned ad = 0;
    const std::vector<float> a = runSong(text, ps, kBass, THUNDER_RENDER_LIVE_BASS, nullptr, 0, 0, N, cs);                           // no swap
    const std::vector<float> s = runSong(text, ps, kBass, THUNDER_RENDER_LIVE_BASS, kAcid, THUNDER_RENDER_LIVE_ACID, Fq, N, cs, &ad);  // pad 0 becomes acid at Fq
    thunder_render_live_params m3; std::memset(&m3, 0, sizeof m3); m3.size = sizeof m3; m3.track_mask = 7;
    const std::vector<float> b = runSong(text, ps, kAcid, THUNDER_RENDER_LIVE_ACID, kAcid, THUNDER_RENDER_LIVE_ACID, Fq, N, cs, nullptr, &m3);   // acid on pad 0 all along, rebuilt (same sound, fresh nodes) at Fq: what the swapped run's new pool should sound like
    CHECK(ad == 2, "call size %d: the first pool and the swapped one were adopted (%u)", cs, ad);
    // bit-identical before the swap's frame AND until the first note the new pool plays (the old bass note keeps ringing on its old parameters; the other tracks' sounding notes are not cut)
    size_t bad = 0, first = (size_t)-1; for (int64_t i = 0; i < NEXT; i++) if (std::memcmp(&a[(size_t)i], &s[(size_t)i], 4)) { if (first == (size_t)-1) first = (size_t)i; bad++; }
    CHECK(bad == 0, "call size %d: %zu samples before the next note differ from the run with no swap, first at %zu (the swap was at %lld)", cs, bad, first, (long long)Fq);
    CHECK(Fq < NEXT && NEXT < N && peakOf(a, (size_t)Fq, (size_t)NEXT) > 0.01, "the old notes sound across the swap (peak %g)", peakOf(a, (size_t)Fq, (size_t)NEXT));
    // from the next note on, pad 0 plays the new engine: once the old voice's release is over the swapped run equals the run whose pad was acid with fresh nodes, and not the unswapped one
    const int64_t w0 = NEXT + 36000, w1 = NEXT + 72000;
    const double dSB = rmsDiff(s, b, w0, w1), dAB = rmsDiff(a, b, w0, w1), dSA = rmsDiff(s, a, w0, w1);
    CHECK(finiteAll(s) && dAB > 1e-3 && dSB < 0.05 * dAB && dSA > 1e-3, "call size %d: after the next note the swapped run follows the new engine (|swapped - new| %g, |old - new| %g, |swapped - old| %g)", cs, dSB, dAB, dSA);
  }
  // ---- (1b) a parameter-only change is not a swap (n1/live-params) and a mask change is: both heard while playing
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr);
    H->play(playOpts(0)); int64_t fr = 0; H.run(F, 128, fr);
    thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = 1;
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &lp) == 0 && H->livePendingForTest(), "a new track mask while playing: a rebuild is offered");
    H.run(256, 128, fr); H.poll();
    CHECK(!H->livePendingForTest() && H->liveAdoptedForTest() == 2, "and adopted during the play (%u)", H->liveAdoptedForTest());
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass2, std::strlen(kBass2), &lp) == 0 && !H->livePendingForTest(), "a knob: no rebuild");
    CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_LIVE_SWAP) != 0, "the cap is set");
  }
  // ---- (2) a second swap while the first one's tail still rings waits, then lands; the final state is the last one offered
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr);
    H->play(playOpts(0)); int64_t fr = 0; H.run(F, 128, fr);
    H->padLive(0, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr); H.run(128, 128, fr);
    H->padLive(0, THUNDER_RENDER_LIVE_MACH, (const uint8_t*)kMach, std::strlen(kMach), nullptr); H.run(128, 128, fr);
    CHECK(H->livePendingForTest(), "a tail still rings: the second offer waits");
    H->stop(THUNDER_LIVE_NOW); { std::vector<float> l, r; runPoll(H, l, r, (int64_t)(SR * 6), fr); }
    CHECK(!H->livePendingForTest() && H->liveAdoptedForTest() == 3, "the waiting offer was adopted once the tail was silent (%u)", H->liveAdoptedForTest());
  }
  // ---- (2b) F2 (Fable review 14 Dec): an offer that waited about 1 s on a tail whose note is still HELD releases that note once; the tail ends after its release and the offer is adopted
  {
    auto held = [&](Host& H, int64_t& fr) { H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr); H.run(256, 128, fr);
      H->noteOn(0, 0, 48, 1, 128, 0, 0, -1); H.run(4800, 128, fr);   // a hand note held on pad 0 (no note-off is ever sent)
      H->padLive(0, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr); H.run(256, 128, fr); };   // pool B adopted: A is the tail with the held note
    { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3); int64_t fr = 0; std::vector<float> l, r; held(H, fr);
      CHECK(H->liveAdoptedForTest() == 2, "F2: B was adopted, the held note is in the tail (%u)", H->liveAdoptedForTest());
      H->padLive(0, THUNDER_RENDER_LIVE_MACH, (const uint8_t*)kMach, std::strlen(kMach), nullptr);   // C waits on the tail
      runPoll(H, l, r, (int64_t)(SR * 0.9), fr);
      CHECK(H->livePendingForTest() && H->liveAdoptedForTest() == 2 && peakOf(l, l.size() - 4800, l.size()) > 0.005, "F2: under 1 s: C still waits and the tail's note still sounds (peak %g)", peakOf(l, l.size() - 4800, l.size()));
      l.clear(); r.clear(); runPoll(H, l, r, (int64_t)(SR * 6), fr);
      CHECK(!H->livePendingForTest() && H->liveAdoptedForTest() == 3, "F2: after 1 s the held tail note was released, the tail ended and C was adopted (%u)", H->liveAdoptedForTest());
      CHECK(finiteAll(l), "F2: finite output");
    }
    { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3); int64_t fr = 0; std::vector<float> l, r; held(H, fr);
      runPoll(H, l, r, (int64_t)(SR * 6), fr);   // no offer waiting: the held tail note is never force-released
      CHECK(H->liveAdoptedForTest() == 2 && peakOf(l, l.size() - 4800, l.size()) > 0.005, "F2: no offer waiting: the held tail note still sounds after 6 s (peak %g)", peakOf(l, l.size() - 4800, l.size()));
    }
  }
  // ---- (2c) a tail whose voice is still audible 4 s after its note-off (C4's limit; ORBIT with a 10 s release) is faded out, not cut with a step
  if (psyn_live_available()) {
    const char* kOrbit = "{\"engine\":\"porbitl\",\"level\":0,\"tune\":0,\"drive\":0,\"porbitl\":{\"release\":10000}}";
    const std::string one = "{\"v\":6,\"bpm\":40,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[32],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]]]}";   // one note, then nothing for 12 s
    for (int late = 0; late < 2; late++) {   // late: the note is let go 4.5 s BEFORE the swap (the limit has passed: the replaced pool counts no voice, but is still heard)
    Host H(opts(0, 4096)); H.song(one); H.loadPads(ps, 3); int64_t fr = 0; std::vector<float> l, r;
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)kOrbit, std::strlen(kOrbit), nullptr) == 0, "tail end: an ORBIT twin"); H.run(256, 128, fr); H.poll();
    H->play(playOpts(THUNDER_LIVE_NOW)); H.run(24000, 128, fr);
    if (late) { H->noteOff(0, 0, THUNDER_LIVE_NOW); H.run((int64_t)(SR * 4.5), 128, fr); }
    H->padLive(0, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr); H.run(l, r, late ? 9600 : 256, 128, fr); H.poll();
    CHECK(H->liveAdoptedForTest() == 2, "tail end: the swap was adopted, late %d (%u)", late, H->liveAdoptedForTest());
    if (!late) { l.clear(); r.clear(); H->noteOff(0, 0, THUNDER_LIVE_NOW); runPoll(H, l, r, (int64_t)(SR * 6), fr); }
    else CHECK(peakOf(l, 0, 256) > 2e-3, "tail end: still heard at the swap (peak %g)", peakOf(l, 0, 256));
    size_t end = l.size(); while (end > 0 && l[end - 1] == 0.f) end--;   // one past the last sample of the tail
    if (!late) CHECK(end >= (size_t)(SR * 4) && end <= (size_t)(SR * 4.1), "tail end: it ends 4 s after the note-off (%.3f s)", (double)end / SR);
    else CHECK(end >= 900 && end <= 1200, "tail end: it fades out over 20 ms at the swap (%zu samples)", end);
    if (!late && end >= 4800) {
      const double before = peakOf(l, end - 4800, end - 1200), last = peakOf(l, end - 48, end);   // before the 20 ms fade; its last millisecond
      double sb = 0, se = 0; for (size_t i = end - 4800; i < end - 1200; i++) sb = std::max(sb, (double)std::fabs(l[i] - l[i - 1])); for (size_t i = end - 1200; i <= end && i < l.size(); i++) se = std::max(se, (double)std::fabs(l[i] - l[i - 1]));
      CHECK(before > 2e-3, "tail end: still audible when the limit came (peak %g)", before);
      CHECK(last < 0.08 * before, "tail end: faded out, not cut (last ms %g, before the fade %g)", last, before);
      CHECK(se <= 1.05 * sb, "tail end: no sample-to-sample step above the sound's own (%g, before the fade %g)", se, sb);
    } else if (late && end >= 900) {
      double st = 0; for (size_t i = 1; i <= end && i < l.size(); i++) st = std::max(st, (double)std::fabs(l[i] - l[i - 1]));
      CHECK(peakOf(l, end - 48, end) < 0.1 * peakOf(l, 0, 256) && st < 0.2 * peakOf(l, 0, 256), "tail end: no step at the swap (last ms %g, step %g, level %g)", peakOf(l, end - 48, end), st, peakOf(l, 0, 256));
    }
    }
    // the players' OWN pool as the tail: faded, retired, adopted again: its next note is at full level (the fade does not stay on)
    {
      RenderPads rp; PadSet ps2; fillRenderPads(rp, ps2); const std::unique_ptr<Players> P(new Players(&rp, SR, 16)); P->setLiveOverridesRoute(true); const std::unique_ptr<Song> sg(new Song());
      LivePadConfig c; CHECK(live_pad_config(THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)kOrbit, std::strlen(kOrbit), nullptr, &c) == LiveCfgErr::Ok && P->live().addPad(0, c), "own pool: an ORBIT pad");
      static float inL[kVoiceTracks][128], inR[kVoiceTracks][128]; float* pl[kVoiceTracks]; float* pr[kVoiceTracks]; for (int t = 0; t < kVoiceTracks; t++) { pl[t] = inL[t]; pr[t] = inR[t]; }
      int64_t f0 = 0; LivePool* back = nullptr; bool retired = false;
      auto quantum = [&] { std::memset(inL, 0, sizeof inL); std::memset(inR, 0, sizeof inR); const double t = (double)f0 / SR; if (P->hasTail() && P->retireTail(&back)) retired = true; P->setTime(t, f0); P->render(pl, pr, 128, t, f0); f0 += 128; double p = 0; for (float x : inL[0]) p = std::max(p, (double)std::fabs(x)); return p; };
      auto hit = [&] { SeqEvent e; e.type = SEV_NOTE; e.t = (double)f0 / SR; e.track = 0; e.pad = 0; e.ii = -1; e.rate = 1; e.mn = 60; e.vel = 1; e.gain = 1; e.vc = -1; e.pan = 128; e.col = 0; P->handNote(e, 120, *sg); double p = 0; for (int i = 0; i < 188; i++) p = std::max(p, quantum()); return p; };
      auto off = [&] { SeqEvent e; e.type = SEV_OFF; e.t = (double)f0 / SR; e.track = 0; P->handOff(e); };
      const double first = hit(); off(); CHECK(first > 0.02, "own pool: the first note sounds (%g)", first);
      LivePool* fresh = new LivePool(SR); LivePool* r0 = nullptr; CHECK(P->swapLive(fresh, &r0) && r0 == nullptr && P->hasTail(), "own pool: it is the tail");
      for (int i = 0; i < 1600 && !retired; i++) quantum();   // 4.27 s
      CHECK(retired && back == nullptr, "own pool: faded and retired (it is not handed back)");
      LivePool* o = P->adoptLive(nullptr); CHECK(o == fresh, "own pool: live again"); delete o;
      const double again = hit(); CHECK(again > 0.8 * first, "own pool: its next note is at full level (%g, the first %g)", again, first);
    }
  } else std::printf("live_swap: tail end part skipped (no pump library in this build)\n");
  // ---- (3) a swap racing STOP: every order of the two within and across quanta; silent after, nothing pending, no crash
  for (int gap = 0; gap < 4; gap++) for (int order = 0; order < 2; order++) {
    Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr);
    H->play(playOpts(0)); int64_t fr = 0; H.run(F, 128, fr);
    auto sw = [&] { H->padLive(0, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr); };
    auto st = [&] { H->stop(THUNDER_LIVE_NOW); };
    std::vector<float> l, r;
    if (order == 0) { sw(); H.run(l, r, 128 * gap, 128, fr); st(); } else { st(); H.run(l, r, 128 * gap, 128, fr); sw(); }
    runPoll(H, l, r, (int64_t)(SR * 6), fr);
    CHECK(finiteAll(l) && finiteAll(r), "gap %d order %d: finite output", gap, order);
    CHECK(peakOf(l, l.size() - 48000, l.size()) < 1e-4 && peakOf(r, r.size() - 48000, r.size()) < 1e-4, "gap %d order %d: silent after the stop (%g)", gap, order, peakOf(l, l.size() - 48000, l.size()));
    CHECK(!H->livePendingForTest(), "gap %d order %d: nothing left pending", gap, order);
    // and a new play after it still sounds (the pools are consistent)
    H->play(playOpts(THUNDER_LIVE_NOW)); std::vector<float> l2, r2; H.run(l2, r2, (int64_t)(SR * 2), 128, fr); CHECK(peakOf(l2, 0, l2.size()) > 0.01, "gap %d order %d: plays again after the race", gap, order);
  }
  // ---- (4) stress: many swaps during a play with voices sounding (kinds and masks change; some wait for a tail), then stop
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
    H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr);
    H->play(playOpts(0)); int64_t fr = 0; std::vector<float> l, r; unsigned rng = 12345; auto rnd = [&] { rng = rng * 1664525u + 1013904223u; return rng >> 8; };
    for (int it = 0; it < 400; it++) {
      const unsigned k = rnd() % 5; thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = (rnd() % 3 == 0) ? 3u : 0u;
      const char* js = k == 0 ? kBass : k == 1 ? kAcid : k == 2 ? kMach : k == 3 ? kBass2 : kBass; const int kind = k == 0 || k == 3 || k == 4 ? THUNDER_RENDER_LIVE_BASS : k == 1 ? THUNDER_RENDER_LIVE_ACID : THUNDER_RENDER_LIVE_MACH;
      const int pad = (int)(rnd() % 3 == 0 ? 1 : 0); if (pad == 1) { js = kAcid; }
      H->padLive(pad, pad == 1 ? THUNDER_RENDER_LIVE_ACID : kind, (const uint8_t*)js, std::strlen(js), &lp);
      if (rnd() % 7 == 0) { H.poll(); H->collect(); }
      H.run(l, r, 128 + (int64_t)(rnd() % 3000), 128, fr);
      if (rnd() % 50 == 0) H->padLiveClear((int)(rnd() % 2));
    }
    CHECK(finiteAll(l) && finiteAll(r), "stress: finite, bounded output over %zu frames", l.size());
    CHECK(peakOf(l, 0, l.size()) > 0.01, "stress: sound");
    CHECK(H->liveAdoptedForTest() > 10, "stress: swaps were adopted during the play (%u)", H->liveAdoptedForTest());
    H->stop(THUNDER_LIVE_NOW); l.clear(); r.clear(); runPoll(H, l, r, (int64_t)(SR * 8), fr);
    CHECK(!H->livePendingForTest() && peakOf(l, l.size() - 48000, l.size()) < 1e-4, "stress: settled and silent after the stop");
  }
  // ---- (4b) the control thread swaps and stops while the audio thread runs (a real race)
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3); H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr);
    std::atomic<bool> go(true); std::atomic<int> bad(0);
    std::thread audio([&] { static float L[128], R[128]; int64_t fr = 0; while (go.load()) { if (H->process(L, R, 128, fr, 0)) bad++; for (int i = 0; i < 128; i++) if (!std::isfinite(L[i]) || std::fabs(L[i]) > 64.f) bad++; fr += 128; std::this_thread::sleep_for(std::chrono::microseconds(100)); } });
    H->play(playOpts(THUNDER_LIVE_NOW));
    unsigned rng = 99; for (int it = 0; it < 600; it++) {
      rng = rng * 1664525u + 1013904223u; const unsigned k = (rng >> 8) % 4;
      const char* js = k == 0 ? kBass : k == 1 ? kAcid : k == 2 ? kMach : kBass2; const int kind = k == 1 ? THUNDER_RENDER_LIVE_ACID : k == 2 ? THUNDER_RENDER_LIVE_MACH : THUNDER_RENDER_LIVE_BASS;
      H->padLive(0, kind, (const uint8_t*)js, std::strlen(js), nullptr); H.poll();
      if (it % 40 == 39) { H->stop(THUNDER_LIVE_NOW); std::this_thread::sleep_for(std::chrono::milliseconds(2)); H->play(playOpts(THUNDER_LIVE_NOW)); }
      std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    go = false; audio.join();
    CHECK(bad.load() == 0, "threaded race: %d bad blocks", bad.load());
  }
  // ---- (5) no allocator call on the audio path through swaps with voices sounding, tails, retiring and a stop
#ifdef ALLOC_AUDIT
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
    static float L[128], R[128]; int64_t fr = 0;
    auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
    quanta(50); H.poll();
    H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr);
    quanta(4); H->play(playOpts(THUNDER_LIVE_NOW)); quanta(700); H.poll();
    g_cnt = 0; g_have = false;
    const char* js[3] = {kAcid, kMach, kBass}; const int kinds[3] = {THUNDER_RENDER_LIVE_ACID, THUNDER_RENDER_LIVE_MACH, THUNDER_RENDER_LIVE_BASS};
    for (int i = 0; i < 12; i++) { H->padLive(0, kinds[i % 3], (const uint8_t*)js[i % 3], std::strlen(js[i % 3]), nullptr); quanta(300); H.poll(); }
    H->padLive(1, THUNDER_RENDER_LIVE_MACH, (const uint8_t*)kMach, std::strlen(kMach), nullptr);
    quanta(10); H->stop(THUNDER_LIVE_NOW); quanta(3000); H.poll();
    const unsigned long n = g_cnt;
    CHECK(H->liveAdoptedForTest() >= 10, "swaps were adopted inside the counted run (%u)", H->liveAdoptedForTest());
    CHECK(n == 0, "%lu allocator calls on the audio path; first: %s", n, g_first);
  }
#else
  std::printf("live_swap: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf("live_swap: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
