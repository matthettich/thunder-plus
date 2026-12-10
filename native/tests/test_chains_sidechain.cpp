// C3: ctest `chains_sidechain`. The parts of the chains sidechain (chost.h SIDECHAIN, mix.h setTaps / setBlockHook) that the song goldens (chains_song, the s/ cases: bit for bit against
// the page's worklet through native/tools/chains-song-dump.mjs) do not pin by themselves:
//   1. ChainsHost::sidechainOf: the page's keyTrackList / chnTaps / chnSends over a patch (index.html:22011-22049), quirks included (sckHasSend reads the RAW value, sckTrack the rounded one;
//      a pick past track 32 wires the merger but taps nothing; only the SCK_TYPES count; a module with no params is not looked at).
//   2. SLEEP: a keyed node runs while its own input is silent (a chains node never sleeps), and a key that is silent, or not there at all, gives zeros; a key that comes back is heard
//      in the same quantum.
//   3. The mixer's tap is the TRIM output down-mixed (0 + 0.5 L, then + 0.5 R; a mono track as it is), and a track that is not tapped has no tap.
//   4. detach (SongRenderer::setChains(false)): no taps and no block hook are left in the mixer; a plan with no node wires nothing.
//   5. A hook call longer than one quantum passes no sends (counted: sendLong).
//   6. ALLOCATION (glibc, no sanitizer): Mixer::render with the hooks, the taps and the send turn-around allocates nothing and frees nothing.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && !defined(THUNDER_SANITIZE_BUILD)
#define SC_ALLOC_AUDIT 1
#endif

#include "chains/chost.h"
#include "rt/json.h"

using namespace thunder;
static int g_fail = 0;
#define CHECK(msg, cond) do { if (!(cond)) { std::printf("FAIL %s (line %d)\n", msg, __LINE__); g_fail++; } } while (0)

#ifdef SC_ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#endif

struct Doc { JsonDoc d; Json r; explicit Doc(const std::string& t) { if (!d.parse(t)) std::printf("bad json: %s\n", t.c_str()); r = d.root(); } };
static std::string patchOf(const std::string& mods, const std::string& cables) { return "{\"format\":\"chains.patch\",\"version\":1,\"modules\":[" + mods + "],\"cables\":[" + cables + "]}"; }
static std::string M(const char* id, const char* type, const std::string& params) { return std::string("{\"id\":\"") + id + "\",\"type\":\"" + type + "\",\"params\":{" + params + "}}"; }
static std::string C(const char* a, const char* pa, const char* b, const char* pb) { return std::string("{\"from\":[\"") + a + "\",\"" + pa + "\"],\"to\":[\"" + b + "\",\"" + pb + "\"]}"; }

// ---- 1. sidechainOf ----
static void testRules() {
  struct R { const char* mods; uint32_t taps; bool sends; const char* what; };
  const R rs[] = {
    {"", 0, false, "no module: nothing"},
    {"{\"id\":\"a\",\"type\":\"scin\",\"params\":{\"sck\":11}}", 1u << 2, false, "Sidechain In on track 3 (sck 11)"},
    {"{\"id\":\"a\",\"type\":\"scin\",\"params\":{\"sck\":10.4}}", 1u << 1, false, "sck rounded for the track (10.4 -> 10 -> track 2)"},
    {"{\"id\":\"a\",\"type\":\"sccomp\",\"params\":{\"sck\":0.6}}", 0, false, "sck 0.6: the engine hears Send 1 (rounded) but the page wires no sends (sckHasSend reads the raw value)"},
    {"{\"id\":\"a\",\"type\":\"sccomp\",\"params\":{\"sck\":1}}", 0, true, "a Source on Send 1 wires the sends"},
    {"{\"id\":\"a\",\"type\":\"scout\",\"params\":{\"snd\":3}}", 0, true, "a Sidechain Out wires the sends"},
    {"{\"id\":\"a\",\"type\":\"scout\"}", 0, true, "a Sidechain Out with no params still does"},
    {"{\"id\":\"a\",\"type\":\"scin\",\"params\":{\"sck\":60}}", 0, false, "a pick past track 32: chnTaps holds but keyTrackList has no such track"},
    {"{\"id\":\"a\",\"type\":\"scin\",\"params\":{\"sck\":60}},{\"id\":\"b\",\"type\":\"glue\",\"params\":{\"sck\":40}}", 1u << 31, false, "track 32 (sck 40) of the Glue Comp, and past it"},
    {"{\"id\":\"a\",\"type\":\"vcf\",\"params\":{\"sck\":12}}", 0, false, "a type outside SCK_TYPES is not counted"},
    {"{\"id\":\"a\",\"type\":\"scin\"}", 0, false, "a Sidechain In with no params is not counted (the engine makes it Off)"},
    {"{\"id\":\"a\",\"type\":\"scin\",\"params\":{\"sck\":\"12\"}}", 0, false, "a string sck counts 0 here (a patch saves numbers)"},
    {"{\"id\":\"a\",\"type\":\"compressor\",\"params\":{\"sck\":9}},{\"id\":\"b\",\"type\":\"ngate\",\"params\":{\"sck\":13}},{\"id\":\"c\",\"type\":\"envfilt\",\"params\":{\"sck\":2}},{\"id\":\"d\",\"type\":\"buscomp\",\"params\":{\"sck\":0}}",
     1u | (1u << 4), true, "every SCK type: tracks 1 and 5, Send 2"},
  };
  for (const R& r : rs) {
    Doc d(patchOf(r.mods, "")); uint32_t tk = 77; bool sd = true; ChainsHost::sidechainOf(d.r, &tk, &sd);
    if (tk != r.taps || sd != r.sends) { std::printf("FAIL rules: %s: taps %08x sends %d, want %08x %d\n", r.what, tk, (int)sd, r.taps, (int)r.sends); g_fail++; }
  }
}

// a mixer with one chains host on the given patch; all tracks at unity, every track's chain on
struct Rig {
  Mixer mix; ChainsHost host; std::unique_ptr<ChainsPlan> plan;
  Rig(const std::string& patch, int maxBlock = 128) : mix(48000, maxBlock), host(48000) {
    Doc d(patch); bool on[kSongNT]; for (bool& b : on) b = true;
    mix.setPlan(bus_plan(d.r, on)); for (int t = 0; t < kSongNT; t++) mix.setTrack(t, 224, 128, 128, false, false); mix.setMaster(255, 255); mix.apply();
    ChainsSongTransport tp; plan.reset(host.plan(d.r, on, 0xFFFFFFFFu, tp)); if (plan) { host.commit(plan.get(), mix); host.settle(plan.get()); }
  }
};
static float peak(const float* a, int n) { float m = 0; for (int i = 0; i < n; i++) m = std::max(m, std::fabs(a[i])); return m; }

// ---- 2. a keyed node with a silent input; a silent / absent key; 3. the tap's arithmetic ----
static void testSleepAndTap() {
  // track 1: its own Track In is NOT patched; Sidechain In (Source track 2) Out -> Chain Out 1. Track 2 plays straight, MUTED (gain 0), so the master holds track 1's chain alone.
  const std::string p = patchOf(M("i1", "trackIn", "\"track\":1") + "," + M("s1", "scin", "\"send\":1,\"sens\":0,\"release\":100,\"sck\":10") + "," + M("o1", "chainOut", "\"track\":1,\"level\":1"),
                                C("s1", "out", "o1", "in") + "," + C("s1", "out", "o1", "inR"));
  Rig r(p); CHECK("rig plan", r.plan && r.host.hasNode(0) && r.host.tapMask() == 2u && !r.host.sendsOn() && r.mix.taps() == 2u);
  r.mix.setTrack(1, 224, 150, 128, true, false); r.mix.apply();
  std::vector<float> L(128), R(128), xL(128), xR(128);
  float pk[3] = {0, 0, 0};
  for (int b = 0; b < 30; b++) {
    const int phase = b < 10 ? 0 : b < 20 ? 1 : 2;   // 0: the key sounds, 1: the key has no voice (its input stays zero), 2: it sounds again
    for (int i = 0; i < 128; i++) { xL[i] = phase == 1 ? 0.f : 0.5f * std::sin(0.05f * (float)(b * 128 + i)); xR[i] = phase == 1 ? 0.f : 0.25f * std::cos(0.031f * (float)(b * 128 + i)); }
    std::memcpy(r.mix.inputsL()[1], xL.data(), sizeof(float) * 128); std::memcpy(r.mix.inputsR()[1], xR.data(), sizeof(float) * 128);   // track 0 gets nothing at all: its node still runs
    const double t0 = b * 128 / 48000.0; r.mix.setTime(t0); r.mix.render(L.data(), R.data(), 128, t0);
    // 3. the tap of this quantum: the TRIM output (trim 150 = +x dB, a float32 gain), 0 + 0.5 L, then + 0.5 R
    const float* tp = r.mix.tap(1); bool exact = tp != nullptr && r.mix.tap(0) == nullptr && r.mix.tap(2) == nullptr;
    const float g = (float)mix_trim_gain(150);
    for (int i = 0; i < 128 && exact && b > 3; i++) { const float l = xL[i] * g, rr = xR[i] * g; float x = 0.0f + 0.5f * l; x = x + 0.5f * rr; if (std::memcmp(&x, &tp[i], 4) != 0) exact = false; }
    if (b > 3) CHECK("the tap is the TRIM output down-mixed (after the trim's glide settled)", exact);
    // the Sidechain In's Out is x * send with x = (tap + tap) * .5: the chain output follows the key IN THE SAME QUANTUM
    if (b > 3) { bool same = true; for (int i = 0; i < 128; i++) { const double x = ((double)tp[i] + (double)tp[i]) * .5; if (std::fabs(L[i] - (float)x) > 1e-6f) same = false; } CHECK("the keyed node hears this quantum's key (its own input silent)", same); }
    pk[phase] = std::max(pk[phase], peak(L.data(), 128));
  }
  CHECK("the keyed node runs while the key sounds", pk[0] > 0.1f && pk[2] > 0.1f);
  CHECK("a key with no voice gives zeros", pk[1] == 0.f);
  const ChainsHostStats st = r.host.stats(); CHECK("no failed block", st.failedBlocks == 0 && st.blocks == 30);
}

// ---- 4. detach and a plan without nodes; 5. sendLong ----
static void testDetachAndLong() {
  const std::string p = patchOf(M("i1", "trackIn", "\"track\":1") + "," + M("so", "scout", "\"snd\":1,\"level\":1") + "," + M("s1", "scin", "\"sck\":1") + "," + M("o1", "chainOut", "\"track\":1,\"level\":1"),
                                C("i1", "out", "o1", "in") + "," + C("i1", "out", "so", "in"));
  {
    Rig r(p); CHECK("sends wired", r.host.sendsOn() && r.mix.taps() == 0);
    std::vector<float> L(128), R(128);
    for (int b = 0; b < 3; b++) { for (int i = 0; i < 128; i++) r.mix.inputsL()[0][i] = r.mix.inputsR()[0][i] = 0.25f; r.mix.render(L.data(), R.data(), 128, b * 128 / 48000.0); }
    // the send of block 1 is what every node hears in block 2: 0.25 at level 1 ((L + R) * .5 * 1)
    const float* s0 = r.host.sendIn(0); CHECK("the send sum of the block before", s0 && s0[5] == 0.25f && r.host.sendIn(1)[5] == 0.f);
    r.host.detach(r.mix); CHECK("detach: no taps, no block hook, no sends", r.mix.taps() == 0 && !r.host.sendsOn());
    r.mix.render(L.data(), R.data(), 128, 0.01); CHECK("after detach the host is not called", r.host.stats().blocks == 3);
  }
  {   // a mixer whose block is 256 frames: the node runs, the sends are not passed (counted)
    Rig r(p, 256); std::vector<float> L(256), R(256);
    for (int i = 0; i < 256; i++) r.mix.inputsL()[0][i] = r.mix.inputsR()[0][i] = 0.25f;
    r.mix.render(L.data(), R.data(), 256, 0); CHECK("a 256-frame hook call: sendLong", r.host.audioStats().sendLong == 1 && peak(L.data(), 256) > 0.1f);
  }
  {   // no node (CHN on but the patch has no Chain Out): nothing is wired
    Rig r(patchOf(M("s1", "scin", "\"sck\":12"), "")); CHECK("no node: no taps, no sends", r.host.audioNodes() == 0 && r.mix.taps() == 0 && !r.host.sendsOn());
  }
}

// ---- 6. allocation ----
static void testAlloc() {
#ifdef SC_ALLOC_AUDIT
  // taps (Sidechain Comp on track 1 keyed by track 3, Sidechain In on track 4) and sends (track 1 to Send 2, track 2 hears it) in one patch, three nodes
  const std::string p = patchOf(M("i1", "trackIn", "\"track\":1") + "," + M("c1", "sccomp", "\"sck\":11") + "," + M("o1", "chainOut", "\"track\":1,\"level\":1") + "," + M("so", "scout", "\"snd\":2") + "," +
                                M("i2", "trackIn", "\"track\":2") + "," + M("s2", "scin", "\"sck\":2") + "," + M("v2", "vca", "\"gain\":1") + "," + M("o2", "chainOut", "\"track\":2,\"level\":1") + "," +
                                M("s4", "scin", "\"sck\":12") + "," + M("o4", "chainOut", "\"track\":4,\"level\":1"),
                                C("i1", "out", "c1", "in") + "," + C("c1", "out", "o1", "in") + "," + C("c1", "out", "so", "in") + "," + C("i2", "out", "v2", "in") + "," + C("s2", "duck", "v2", "cv") + "," + C("v2", "out", "o2", "in") + "," +
                                C("s4", "out", "o4", "in"));
  Rig r(p); CHECK("alloc rig", r.host.audioNodes() == 3 && r.mix.taps() == ((1u << 2) | (1u << 3)) && r.host.sendsOn());
  std::vector<float> L(128), R(128);
  for (int b = 0; b < 4; b++) r.mix.render(L.data(), R.data(), 128, b * 128 / 48000.0);   // warm-up (first calls of lazily made tables happen in plan(); this is belt and braces)
  g_cnt = 0;
  for (int b = 4; b < 200; b++) {
    for (int t = 0; t < 4; t++) for (int i = 0; i < 128; i++) { r.mix.inputsL()[t][i] = 0.3f * std::sin(0.01f * (float)((t + 1) * (b * 128 + i))); r.mix.inputsR()[t][i] = r.mix.inputsL()[t][i]; }
    const double t0 = b * 128 / 48000.0; r.mix.setTime(t0); g_on = 1; r.host.beginBlock((int64_t)b * 128); r.mix.render(L.data(), R.data(), 128, t0); g_on = 0;
  }
  CHECK("Mixer::render with taps, sends and three nodes allocates nothing", g_cnt == 0);
  if (g_cnt) std::printf("  %lu allocation calls\n", g_cnt);
#else
  std::printf("  (allocation audit skipped: needs glibc without a sanitizer)\n");
#endif
}

int main() {
  testRules(); testSleepAndTap(); testDetachAndLong(); testAlloc();
  std::printf(g_fail ? "chains_sidechain: FAILED (%d)\n" : "chains_sidechain: OK\n", g_fail);
  return g_fail ? 1 : 0;
}
