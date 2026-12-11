// n1/chn-ramp: ctest `chains_chn_ramp`. THE CHN SWITCH RAMP (chost.h; the page's chnIn / chnOut, index.html:24794-24824, XF = 0.02 s): a LIVE ChainsHost
// committing with `ramp` crossfades a track whose node comes (CHN on) or goes (CHN off) over 20 ms, through a real Mixer, against the hard switch of a commit without it.
//   1. the hard switch clicks: the largest sample step at the switch is many times the signal's own (the test can tell);
//   2. the ramped switch on, and off, is click-free: no sample step around the switch above the signal's own (plus the ramp's own slope, < 1 %);
//   3. once the ramp has ended the output equals the hard switch's bit for bit (the steady state is the un-ramped one), on and off; the old node's hook is gone and the node
//      reaches the control thread (serviceSpares deletes it);
//   4. a switch reversed mid-ramp (on, off 3 quanta later, on again 3 quanta later) stays click-free and ends in the steady state;
//   5. where the platform allows (glibc, no sanitizer): no malloc / free / operator new on the audio side (commit, beginBlock, Mixer::render with the ramping hook), the
//      existing alloc-audit pattern (test_chains_host.cpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0;
#endif
#include "chains/chost.h"
#include "mix/mix.h"
#include "rt/json.h"

using namespace thunder;
static int g_fail = 0;
#define CHECK(msg, cond) do { if (!(cond)) { std::printf("FAIL %s (line %d)\n", msg, __LINE__); g_fail++; } else std::printf("ok   %s\n", msg); } while (0)
static const double kSr = 48000;
static const int kQ = 128, kT = 0;   // the quantum; the track switched (track 1 in the page's numbering)

// Track In 1 -> VCA (gain 0.2) -> Chain Out 1: the chain's return is far quieter than the dry track, so a hard switch at a loud sample is a step
static const char* kPatch =
  "{\"format\":\"chains.patch\",\"version\":1,\"transport\":{\"tempo\":120,\"lpb\":4,\"ticks\":6,\"swing\":0},"
  "\"modules\":[{\"id\":\"a\",\"type\":\"trackIn\",\"params\":{\"track\":1}},{\"id\":\"g\",\"type\":\"vca\",\"params\":{\"gain\":0.2}},{\"id\":\"c\",\"type\":\"chainOut\",\"params\":{\"track\":1,\"level\":1}}],"
  "\"cables\":[{\"from\":[\"a\",\"out\"],\"to\":[\"g\",\"in\"]},{\"from\":[\"a\",\"outR\"],\"to\":[\"g\",\"inR\"]},{\"from\":[\"g\",\"out\"],\"to\":[\"c\",\"in\"]},{\"from\":[\"g\",\"outR\"],\"to\":[\"c\",\"inR\"]}]}";

// the track's sound: a 60 Hz sine (0.8), the right side a little quieter; its own largest step is 2 pi 60 / 48000 x 0.8 = 0.0063
static float sig(int64_t n, int ch) { return (float)((ch ? 0.7 : 0.8) * std::sin(2.0 * 3.14159265358979323846 * 60.0 * (double)n / kSr)); }

struct Rig {
  JsonDoc doc; Json patch; ChainsHost h; Mixer mix; std::vector<float> L, R; int64_t frame = 0;
  explicit Rig(bool live) : h(kSr, 0, live), mix(kSr, kQ) { doc.parse(kPatch); patch = doc.root(); }
  ChainsPlan* plan(bool on) { bool co[kSongNT] = {}; co[kT] = on; ChainsSongTransport tp; return h.plan(patch, co, 0xffffffffu, tp); }
  // control side: plan; audio side: commit (ramped or hard); control side: settle and free (the LiveHost protocol, collapsed onto one thread)
  bool switchTo(bool on, bool ramp, bool audit = false) {
    std::unique_ptr<ChainsPlan> p(plan(on)); if (!p) return false;
    if (audit) g_on = 1;
    h.commit(p.get(), mix, ramp);
    if (audit) g_on = 0;
    h.settle(p.get()); return true;
  }
  void quantum(bool audit = false) {   // LiveHost::render's order: beginBlock, the voices into the inputs, the mixer
    if (audit) g_on = 1;
    h.beginBlock(frame);
    float* iL = mix.inputsL()[kT]; float* iR = mix.inputsR()[kT];
    for (int i = 0; i < kQ; i++) { iL[i] = sig(frame + i, 0); iR[i] = sig(frame + i, 1); }
    float oL[kQ], oR[kQ]; mix.render(oL, oR, kQ, (double)frame / kSr);
    if (audit) g_on = 0;
    for (int i = 0; i < kQ; i++) { L.push_back(oL[i]); R.push_back(oR[i]); }
    frame += kQ;
  }
  void run(int quanta, bool audit = false) { for (int q = 0; q < quanta; q++) quantum(audit); }
};

// the largest |x[n] - x[n - 1]| over [a, b) on both sides
static double maxStep(const Rig& r, size_t a, size_t b) {
  double m = 0; for (size_t i = std::max<size_t>(a, 1); i < b && i < r.L.size(); i++) m = std::max(m, (double)std::max(std::fabs(r.L[i] - r.L[i - 1]), std::fabs(r.R[i] - r.R[i - 1])));
  return m;
}
static bool sameFrom(const Rig& a, const Rig& b, size_t from) {
  if (a.L.size() != b.L.size()) return false;
  return std::memcmp(a.L.data() + from, b.L.data() + from, (a.L.size() - from) * sizeof(float)) == 0 && std::memcmp(a.R.data() + from, b.R.data() + from, (a.R.size() - from) * sizeof(float)) == 0;
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const int xf = (int)std::lround(0.02 * kSr), xfQ = (xf + kQ - 1) / kQ;   // 960 frames, 8 quanta
  // the switches land at a loud part of the sine (60 Hz: a quarter period is 200 frames; quantum 25 starts at frame 3200 = 4 periods; +1.5 quanta ~ the peak region)
  const int qOn = 21, qOff = 61, qEnd = 101;
  Rig hard(true), soft(true);
  CHECK("hosts valid", hard.h.valid() && soft.h.valid());
  // CHN off at the start: no node, dry
  CHECK("plans (off)", hard.switchTo(false, false) && soft.switchTo(false, false));
  hard.run(qOn); soft.run(qOn);
  const double own = maxStep(hard, 0, hard.L.size());   // the signal's own largest step (dry, no chain)
  std::printf("     the signal's own largest step %.6f; the ramp is %d frames (%d quanta)\n", own, xf, xfQ);

  // CHN on
  CHECK("plans (on)", hard.switchTo(true, false) && soft.switchTo(true, true, true));
  CHECK("commit (ramped, a node comes) allocates nothing", g_cnt == 0); g_cnt = 0;
  CHECK("a node, ramping", soft.h.hasNode(kT) && soft.h.ramping(kT) && !hard.h.ramping(kT));
  hard.run(qOff - qOn); soft.run(qOff - qOn, true);
  CHECK("render with the ramp in (beginBlock + Mixer::render + hook) allocates nothing", g_cnt == 0); g_cnt = 0;
  const size_t sOn = (size_t)qOn * kQ;
  const double hOn = maxStep(hard, sOn - kQ, sOn + kQ), rOn = maxStep(soft, sOn - kQ, sOn + (size_t)(xfQ + 2) * kQ);
  std::printf("     CHN on:  hard switch step %.6f, ramped %.6f\n", hOn, rOn);
  CHECK("on: the hard switch clicks (step > 10 x the signal's own)", hOn > 10 * own);
  CHECK("on: the ramped switch is click-free (step <= the signal's own + 1 %)", rOn <= own * 1.01 + 1e-6);
  CHECK("on: the ramp has ended", !soft.h.ramping(kT));
  CHECK("on: after the ramp the output equals the hard switch's, bit for bit", sameFrom(hard, soft, sOn + (size_t)xfQ * kQ));
  CHECK("on: during the ramp it does not (the test can tell)", !sameFrom(hard, soft, sOn));

  // CHN off
  CHECK("plans (off again)", hard.switchTo(false, false) && soft.switchTo(false, true, true));
  CHECK("commit (ramped, a node goes) allocates nothing", g_cnt == 0); g_cnt = 0;
  CHECK("no node, the old one fading", !soft.h.hasNode(kT) && soft.h.fadingNode(kT) && !hard.h.fadingNode(kT));
  hard.run(qEnd - qOff); soft.run(qEnd - qOff, true);
  CHECK("render with the ramp out (the old node retired in beginBlock) allocates nothing", g_cnt == 0); g_cnt = 0;
  const size_t sOff = (size_t)qOff * kQ;
  const double hOff = maxStep(hard, sOff - kQ, sOff + kQ), rOff = maxStep(soft, sOff - kQ, sOff + (size_t)(xfQ + 2) * kQ);
  std::printf("     CHN off: hard switch step %.6f, ramped %.6f\n", hOff, rOff);
  CHECK("off: the hard switch clicks", hOff > 10 * own);
  CHECK("off: the ramped switch is click-free", rOff <= own * 1.01 + 1e-6);
  CHECK("off: the old node is retired and the hook gone", !soft.h.fadingNode(kT) && !soft.h.ramping(kT));
  CHECK("off: after the ramp the output equals the hard switch's (dry), bit for bit", sameFrom(hard, soft, sOff + (size_t)(xfQ + 1) * kQ));
  soft.h.serviceSpares();   // control: the retired node is deleted here (a sanitizer build checks it is not leaked nor used after)

  // 4. reversed mid-ramp: on, off 3 quanta later (the fresh node becomes the old one part-way up), on again 3 quanta later (a new node in while the old still fades)
  {
    Rig h4(true), s4(true);
    h4.switchTo(false, false); s4.switchTo(false, false); h4.run(20); s4.run(20);
    const size_t a = s4.L.size();
    s4.switchTo(true, true); s4.run(3);
    s4.switchTo(false, true, true); CHECK("4: commit (off mid-ramp) allocates nothing", g_cnt == 0); g_cnt = 0;
    CHECK("4: the part-way node fades out", s4.h.fadingNode(kT) && !s4.h.hasNode(kT));
    s4.run(3, true);
    s4.switchTo(true, true, true); CHECK("4: commit (on while the old fades) allocates nothing", g_cnt == 0); g_cnt = 0;
    CHECK("4: a new node fades in beside the old", s4.h.fadingNode(kT) && s4.h.hasNode(kT));
    s4.run(20, true); CHECK("4: render allocates nothing", g_cnt == 0); g_cnt = 0;
    const double r4 = maxStep(s4, a - kQ, s4.L.size());
    std::printf("     reversed mid-ramp: ramped step %.6f\n", r4);
    CHECK("4: click-free through both reversals", r4 <= own * 1.01 + 1e-6);
    CHECK("4: the ramps have ended, the old node is retired", !s4.h.ramping(kT) && !s4.h.fadingNode(kT));
    // the steady state: a host switched on hard at the same frame as s4's last switch runs a fresh node from the same frame: the same output once the ramp has ended
    h4.run(6); h4.switchTo(true, false); h4.run(20);
    CHECK("4: after the ramp the output equals the hard switch's, bit for bit", sameFrom(h4, s4, a + (size_t)(6 + xfQ) * kQ));
    s4.h.serviceSpares();
  }

  // an offline host (live false) never ramps: a ramped commit is the hard switch
  {
    Rig off(false); off.switchTo(false, false); off.run(2); off.switchTo(true, true);
    CHECK("offline host: no ramp", off.h.hasNode(kT) && !off.h.ramping(kT));
  }
#ifndef ALLOC_AUDIT
  std::printf("     (allocation audit skipped on this platform / sanitizer build)\n");
#endif
  std::printf(g_fail ? "chains_chn_ramp: %d FAILED\n" : "chains_chn_ramp: all passed\n", g_fail);
  return g_fail ? 1 : 0;
}
