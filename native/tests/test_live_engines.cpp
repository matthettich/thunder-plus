// n1/live-engines-host (ctest `live_engines`): live-engine pads (bass, vox, acid, mach) in the LIVE HOST (thunder_live_pad_live). NEEDS THE AUDIO LEAD'S REVIEW (owner, 4 Dec: merged before review).
//   (1) PARITY: a song with live bass and live acid pads played through LiveHost from its first frame equals SongRenderer with the same pads as PadRoute::Live and the same LivePool configs BIT FOR BIT,
//       at call sizes 1, 128, 480, 4096. The host's pads hold a buffer (the shells' rendered twin): it must NOT sound (the live pool wins whatever the route).
//   (2) THE SWAP RULE: a pad_live while a song plays is offered, not adopted; after the stop it is adopted once the old pool is silent; an unchanged voice offers nothing; clear goes back to the buffer.
//   (3) BUDGET and arguments. (4) NO ALLOCATION on the audio path: the adoption quantum and the playing quanta with live nodes (glibc, no sanitizer; else that part is skipped).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
#include "render/live_cfg.h"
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

static bool cfgOf(int kind, const char* j, LivePadConfig* c) { return live_pad_config(kind, (const uint8_t*)j, std::strlen(j), nullptr, c) == LiveCfgErr::Ok; }

int main() {
  const std::string text = song3();
  Song song; JsonError je; if (!song.load(text.data(), text.size(), &je, true)) { std::printf("FAIL: song does not load: %s\n", je.msg ? je.msg : "?"); return 1; }
  PadSet ps; static RenderPads rp; fillRenderPads(rp, ps);
  SeqVars vars;   // (SongRenderer keeps a reference: it must outlive the renderers)
  const int64_t N = (int64_t)(SR * 6);
  // ---- (1) the reference: SongRenderer, pads 0 and 1 on the live route with the same configs
  std::vector<float> refL((size_t)N), refR((size_t)N);
  { LivePadConfig cb, ca; CHECK(cfgOf(THUNDER_RENDER_LIVE_BASS, kBass, &cb) && cfgOf(THUNDER_RENDER_LIVE_ACID, kAcid, &ca), "configs parse");
    rp.route[0] = PadRoute::Live; rp.route[1] = PadRoute::Live;
    SeqOpts so; so.once = false; so.live = false; so.sim = false; so.randomSeed = 0x2545F491u;
    SongRenderer R(song, vars, rp, SR, 512, so, 64);
    CHECK(R.players().live().addPad(0, cb) && R.players().live().addPad(1, ca), "reference pads");
    R.block(refL.data(), refR.data(), (int)N);
    rp.route[0] = PadRoute::Sampler; rp.route[1] = PadRoute::Sampler; }
  // the same song with pads 0 / 1 as samplers (the rendered twin's stand-in): must differ, or the parity proves nothing
  std::vector<float> smpL((size_t)N), smpR((size_t)N);
  { SeqOpts so; so.once = false; so.live = false; so.sim = false; so.randomSeed = 0x2545F491u; SongRenderer R(song, vars, rp, SR, 512, so, 64); R.block(smpL.data(), smpR.data(), (int)N); }
  { size_t d = 0; for (int64_t i = 0; i < N; i++) if (refL[(size_t)i] != smpL[(size_t)i]) d++; double pk = 0; for (float x : refL) pk = std::max(pk, (double)std::fabs(x));
    CHECK(d > (size_t)N / 4 && pk > 0.01, "the live reference differs from the sampler one (%zu samples) and is not silent (peak %g)", d, pk); }

  for (int cs : {1, 128, 480, 4096}) {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    CHECK(H.song(text) == 0, "song_publish");
    CHECK(H.loadPads(ps, 3) == 0, "pads (with buffers: the rendered twin)");
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0, "pad_live bass");
    CHECK(H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr) == 0, "pad_live acid");
    CHECK(H->livePendingForTest() && H->liveAdoptedForTest() == 0, "offered, not adopted before a quantum");
    CHECK(H->play(playOpts(0)) == 0, "play");
    std::vector<float> l, r; int64_t frame = 0; CHECK(H.run(l, r, N, cs, frame) == 0, "process");
    size_t bad = 0, first = (size_t)-1;
    for (int64_t i = 0; i < N; i++) if (std::memcmp(&l[(size_t)i], &refL[(size_t)i], 4) || std::memcmp(&r[(size_t)i], &refR[(size_t)i], 4)) { if (first == (size_t)-1) first = (size_t)i; bad++; }
    CHECK(bad == 0, "call size %d: %zu samples differ from SongRenderer with live pads, first at %zu", cs, bad, first);
    CHECK(H->liveAdoptedForTest() == 1 && !H->livePendingForTest(), "adopted once, in the first quantum (before the play)");
    thunder_live_stats s = stats(H.h); CHECK(s.notes_live > 0, "notes went to the live engines (%d)", s.notes_live);
  }

  // ---- (2) the swap rule
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
    int64_t fr = 0; CHECK(H->play(playOpts(0)) == 0, "play"); H.run(48000, 128, fr);
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0, "pad_live while playing: accepted");
    H.run(48000, 128, fr);
    CHECK(H->livePendingForTest() && H->liveAdoptedForTest() == 0, "not adopted while playing");
    CHECK(H->stop(THUNDER_LIVE_NOW) == 0, "stop"); H.run(48000, 128, fr); H.poll();
    CHECK(H->liveAdoptedForTest() == 1 && !H->livePendingForTest(), "adopted after the stop");
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0 && !H->livePendingForTest(), "the same voice again: nothing offered");
    // a live note sounds, then: stop while it rings; the next offer waits for silence
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play 2"); H.run(24000, 128, fr);
    CHECK(H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr) == 0, "a second pad");
    H->stop(THUNDER_LIVE_NOW); H.run(128, 128, fr);
    CHECK(H->livePendingForTest(), "not adopted in the stop's own quantum while the bass still rings (or a voice is still counted)");
    H.run(48000 * 5, 128, fr); H.poll();
    CHECK(H->liveAdoptedForTest() == 2 && !H->livePendingForTest(), "adopted once silent (%u)", H->liveAdoptedForTest());
    // clear: pad 0 back to its buffer: the host then plays the sampler reference
    CHECK(H->padLiveClear(0) == 0 && H->padLiveClear(1) == 0, "clears");
    CHECK(H->padLiveClear(0) == 0, "clear again: 0");
    H.run(256, 128, fr); H.poll();
    CHECK(H->liveAdoptedForTest() == 3, "the cleared pool adopted");
  }
  { // after clears, a fresh host that was given live pads and cleared them before the play equals the sampler render
    Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
    H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr); H->padLiveClear(0);
    H->play(playOpts(0)); std::vector<float> l, r; int64_t fr = 0; H.run(l, r, N, 4096, fr);
    size_t bad = 0; for (int64_t i = 0; i < N; i++) if (std::memcmp(&l[(size_t)i], &smpL[(size_t)i], 4)) bad++;
    CHECK(bad == 0, "a cleared pad plays its buffer, as SongRenderer's sampler route (%zu differ)", bad);
  }
  // ---- (2b) n1/live-params: a knob change on a live pad while playing is heard at once (no rebuild), bit-exact with SongRenderer given the same change at the same quantum
  { const char* kBass2 = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.4,\"bass\":{\"cut\":2400}}";
    const int64_t N1 = 128 * 700;   // (a quantum boundary, inside the song)
    std::vector<float> rL((size_t)N), rR((size_t)N);
    { LivePadConfig cb, ca, cb2; cfgOf(THUNDER_RENDER_LIVE_BASS, kBass, &cb); cfgOf(THUNDER_RENDER_LIVE_ACID, kAcid, &ca); cfgOf(THUNDER_RENDER_LIVE_BASS, kBass2, &cb2);
      rp.route[0] = PadRoute::Live; rp.route[1] = PadRoute::Live;
      SeqOpts so; so.once = false; so.live = false; so.sim = false; so.randomSeed = 0x2545F491u;
      SongRenderer R(song, vars, rp, SR, 512, so, 64); R.players().live().addPad(0, cb); R.players().live().addPad(1, ca);
      R.block(rL.data(), rR.data(), (int)N1);
      CHECK(R.players().live().setParams(0, cb2), "reference setParams");
      R.block(rL.data() + N1, rR.data() + N1, (int)(N - N1));
      rp.route[0] = PadRoute::Sampler; rp.route[1] = PadRoute::Sampler; }
    { size_t d = 0; for (int64_t i = N1; i < N; i++) if (rL[(size_t)i] != refL[(size_t)i]) d++; CHECK(d > 1000, "the changed parameters change the sound (%zu samples differ after the change)", d); }
    Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
    H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr);
    H->play(playOpts(0)); std::vector<float> l, r; int64_t fr = 0; H.run(l, r, N1, 128, fr);
    const uint32_t ad0 = H->liveAdoptedForTest();
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass2, std::strlen(kBass2), nullptr) == 0, "a knob change while playing: accepted");
    CHECK(!H->livePendingForTest(), "no rebuild offered for a parameter change");
    H.run(l, r, N - N1, 128, fr);
    CHECK(H->liveParamsAppliedForTest() == 1 && H->liveAdoptedForTest() == ad0, "applied once, no pool swapped (%u applied)", H->liveParamsAppliedForTest());
    size_t bad = 0, first = (size_t)-1; for (int64_t i = 0; i < N; i++) if (std::memcmp(&l[(size_t)i], &rL[(size_t)i], 4) || std::memcmp(&r[(size_t)i], &rR[(size_t)i], 4)) { if (first == (size_t)-1) first = (size_t)i; bad++; }
    CHECK(bad == 0, "the live host with a mid-song knob change equals SongRenderer with setParams at the same quantum (%zu differ, first at %zu)", bad, first);
    // a vox lyrics change is NOT a parameter update (it allocates): it takes the rebuild path (offered, heard after STOP)
    const char* v1 = "{\"engine\":\"vox\",\"level\":0,\"tune\":0,\"drive\":0,\"vox\":{\"txt\":\"one two\"}}";
    const char* v2 = "{\"engine\":\"vox\",\"level\":0,\"tune\":0,\"drive\":0,\"vox\":{\"txt\":\"three four\"}}";
    const char* v3 = "{\"engine\":\"vox\",\"level\":0.5,\"tune\":0,\"drive\":0,\"vox\":{\"txt\":\"one two\"}}";
    thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = 1 << 2;
    CHECK(H->padLive(2, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)v1, std::strlen(v1), &lp) == 0 && H->livePendingForTest(), "a new vox pad while playing: offered");
    H->stop(THUNDER_LIVE_NOW); H.run(48000 * 5, 128, fr); H.poll();
    CHECK(!H->livePendingForTest(), "adopted after the stop");
    const uint32_t ap = H->liveParamsAppliedForTest();
    CHECK(H->padLive(2, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)v3, std::strlen(v3), &lp) == 0 && !H->livePendingForTest(), "vox: same lyrics, a new level: a parameter update");
    H.run(256, 128, fr); CHECK(H->liveParamsAppliedForTest() == ap + 1, "vox parameter update applied");
    CHECK(H->padLive(2, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)v2, std::strlen(v2), &lp) == 0 && H->livePendingForTest(), "vox: new lyrics: the rebuild path");
  }
  // ---- (2c) review (5 Dec): a parameter message older than the pool the audio side adopts is skipped (it must not overwrite the newer pool's values)
  { Host H(opts(0, 4096)); H.song(text);
    const char* kBassB = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.4,\"bass\":{\"cut\":2400}}";
    const char* kBassC = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.1,\"bass\":{\"cut\":900}}";
    thunder_render_live_params m1; std::memset(&m1, 0, sizeof m1); m1.size = sizeof m1; m1.track_mask = 1;
    thunder_render_live_params m2 = m1; m2.track_mask = 2;
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &m1) == 0, "A offered");
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBassB, std::strlen(kBassB), &m1) == 0, "B: a parameter update while A is still offered");
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBassC, std::strlen(kBassC), &m2) == 0 && H->livePendingForTest(), "C (another mask): a rebuild");
    int64_t fr = 0; H.run(1024, 128, fr);
    CHECK(!H->livePendingForTest() && H->liveParamsAppliedForTest() == 0, "C's pool adopted, B's older message skipped (%u applied)", H->liveParamsAppliedForTest());
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBassB, std::strlen(kBassB), &m2) == 0 && !H->livePendingForTest(), "a later update for the pool in use");
    H.run(256, 128, fr); CHECK(H->liveParamsAppliedForTest() == 1, "applied (%u)", H->liveParamsAppliedForTest());
  }
  // ---- (3) budget and arguments
  { thunder_live_opts o = opts(0, 4096); o.max_pad_bytes = 4u << 20;   // 4 MiB: one bass pad on 33 tracks (2.4 MB) fits, a vox (10.9 MB) does not
    Host H(o); H.song(text);
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == 0, "bass fits");
    const char* vox = "{\"engine\":\"vox\",\"level\":0,\"tune\":0,\"drive\":0,\"vox\":{}}";
    CHECK(H->padLive(1, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)vox, std::strlen(vox), nullptr) == THUNDER_LIVE_E_LIMIT, "vox over the budget: E_LIMIT");
    thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = 1;
    CHECK(H->padLive(1, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)vox, std::strlen(vox), &lp) == 0, "vox on one track fits");
    CHECK(H->padLive(-1, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == THUNDER_LIVE_E_ARG && H->padLive(256, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == THUNDER_LIVE_E_ARG, "bad pad");
    CHECK(H->padLive(2, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == THUNDER_LIVE_E_ARG, "kind and engine disagree");
    CHECK(H->padLive(2, 5, (const uint8_t*)kBass, std::strlen(kBass), nullptr) == THUNDER_LIVE_E_ARG, "kind 5 (not built)");
    CHECK(H->padLive(2, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)"{x", 2, nullptr) == THUNDER_LIVE_E_ARG, "bad JSON");
    lp.track_mask = (uint64_t)1 << 40; CHECK(H->padLive(2, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &lp) == THUNDER_LIVE_E_ARG, "mask above track 32");
    CHECK(H->padLiveClear(-1) == THUNDER_LIVE_E_ARG && H->padLiveClear(256) == THUNDER_LIVE_E_ARG, "clear: bad pad");
  }
  // ---- (4) no allocation on the audio path (adoption, live notes, stop, the next adoption)
#ifdef ALLOC_AUDIT
  { Host H(opts(0, 4096)); H.song(text); H.loadPads(ps, 3);
    static float L[128], R[128]; int64_t fr = 0;
    auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
    quanta(50); H.poll();
    g_cnt = 0; g_have = false;
    H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_ACID, (const uint8_t*)kAcid, std::strlen(kAcid), nullptr);
    quanta(4);
    H->play(playOpts(THUNDER_LIVE_NOW)); quanta(700); H.poll();
    { const char* kb2 = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0.4,\"bass\":{\"cut\":2400}}"; H->padLive(0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kb2, std::strlen(kb2), nullptr); }   // n1/live-params: applied on the audio side inside the count
    quanta(800); H.poll();
    H->padLive(2, THUNDER_RENDER_LIVE_MACH, (const uint8_t*)"{\"engine\":\"mach\",\"level\":0,\"tune\":0,\"drive\":0,\"mach\":{}}", 56, nullptr);
    H->stop(THUNDER_LIVE_NOW); quanta(2500); H.poll();
    const unsigned long n = g_cnt;
    CHECK(H->liveAdoptedForTest() == 2 && H->liveParamsAppliedForTest() == 1, "two adoptions and one parameter update inside the counted run (%u, %u)", H->liveAdoptedForTest(), H->liveParamsAppliedForTest());
    CHECK(n == 0, "%lu allocator calls on the audio path; first: %s", n, g_first);
  }
#else
  std::printf("live_engines: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf("live_engines: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
