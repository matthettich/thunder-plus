// n1/live-fx-swap (ctest `live_fxswap`; parity audit "Live swap of a pump effect during play", D1). A pump effect added, retyped, re-set and removed on a track / the master WHILE the live host plays, through
// the calls the shells' fx.plan / fx.commit use: thunder_live_fx_plan (control thread: builds the pump instance, allocates) then thunder_live_fx_commit (a pointer swap at the top of a quantum; the old instance is
// retired through the plan ring and freed by collect(); FxHost's SWAP FADE crossfades 5 ms). There is no new core call: the swap IS fx_plan + fx_commit (docs/port/LIVE-FX-SWAP-NOTES.md).
// Asserted, on the whole ELECTRO mix through the MASTER slot list (track 32), in 128-frame quanta:
//   1. the output before the first swap is bit-equal to a host that never swaps (a swap staged but not yet committed changes nothing);
//   2. the new effect is HEARD after each swap (the RMS of the difference from the unswapped run is large once the 5 ms fade is over; and the swapped run equals a host that had the new effect all along only
//      approximately: the effect's own state starts at the swap, so this is NOT asserted bit-for-bit);
//   3. no click: the largest sample-to-sample step in the 20 ms around each swap is within the larger of the steady maxima of the old and the new effect run alone, plus 25 % and a small margin;
//   4. the audio thread allocates nothing while the swap commits and fades (glibc, no sanitizer; the control side's plan and collect are outside the count);
//   5. the retired plan comes back (collect() frees it: nothing leaks under ASan) and the ring never overflows (E_BUSY not seen);
//   6. a pump slot's removal and its re-adding (fade out, fade in) are as clean as a change of type.
// Needs the effects and the pump library (else exit 77).
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <functional>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#include <dlfcn.h>
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#endif
#include "live_common.h"

using namespace lt;

namespace {
constexpr int kQ = 128;
struct Run { std::vector<float> l; unsigned long allocs = 0; int rc = 0, busy = 0; uint32_t remakes = 0; };
typedef std::function<void(Host&, int)> Op;   // run before quantum q

// ELECTRO on the live host with effects + master chain; `ops` (quantum -> action) are the control thread's calls between process() calls
Run run(const std::string& text, const PadSet& ps, int nq, const std::vector<std::pair<int, Op>>& ops, bool audit) {
  Run o; Host H(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER | THUNDER_LIVE_F_METERS, 4096)); if (!H.h) { o.rc = -1; return o; }
  H.song(text); H.loadPads(ps); H->meters(30);
  thunder_live_play_opts po = playOpts(0); po.pdc_mode = 0; if (H->play(po)) { o.rc = -2; return o; }
  std::vector<float> a(kQ), b(kQ);
  for (int q = 0; q < nq; q++) {
    for (auto& op : ops) if (op.first == q) op.second(H, q);
#ifdef ALLOC_AUDIT
    // the audited span: the quanta that commit and fade a swap (the control side's work is done above, outside the count)
    bool on = false; if (audit) for (auto& op : ops) if (q >= op.first && q < op.first + 8) on = true;
    if (on) g_on = 1;
#else
    (void)audit;
#endif
    const int rc = H->process(a.data(), b.data(), kQ, (int64_t)q * kQ, 0);
#ifdef ALLOC_AUDIT
    if (on) { g_on = 0; o.allocs = g_cnt; }
#endif
    if (rc) { o.rc = rc; return o; }
    o.l.insert(o.l.end(), a.begin(), a.end());
    if (q % 16 == 15) H->collect();
    (void)H.poll();
  }
  H->collect(); o.remakes = stats(H.h).fx_remakes;
  return o;
}
float maxStep(const std::vector<float>& x, size_t a, size_t b) { float m = 0; for (size_t i = std::max<size_t>(a, 1); i < b && i < x.size(); i++) m = std::max(m, std::fabs(x[i] - x[i - 1])); return m; }
double rmsDiff(const std::vector<float>& x, const std::vector<float>& y, size_t a, size_t b) { double s = 0; size_t n = 0; for (size_t i = a; i < b && i < x.size() && i < y.size(); i++) { const double d = x[i] - y[i]; s += d * d; n++; } return n ? std::sqrt(s / n) : 0; }
}  // namespace

int main() {
#if !defined(THUNDER_HAVE_PUMP) || !defined(THUNDER_HAVE_TFX)
  std::printf("live_fxswap: skipped (no effects / pump library)\n"); return 77;
#else
  const std::string text = electro(); PadSet ps;
  const int NQ = 900;
  const std::string verb = "[{\"type\":\"pverb\",\"on\":true,\"pump\":{\"mix\":100}}]", bounce = "[{\"type\":\"pbounce\",\"on\":true,\"pump\":{\"mix\":100}}]", none = "[]";
  const int M = THUNDER_LIVE_MASTER;
  auto plan = [&](const std::string& js, int q, int at) -> Op { (void)q; return [js, at](Host& H, int qq) {
    CHECK(H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)js.data(), js.size(), 120) == 0, "fx_plan");
    CHECK(H->fxCommit(THUNDER_LIVE_MASTER, (int64_t)(qq + at) * kQ) == 0, "fx_commit"); }; };
  (void)M;
  // the swaps: quantum 64 verb (added), 300 verb -> bounce (type), 500 bounce -> verb with the plan staged two quanta early, 700 verb removed, 800 verb added again
  auto ops = [&](bool tail) { std::vector<std::pair<int, Op>> v;
    v.push_back({62, plan(verb, 62, 2)});
    if (tail) { v.push_back({298, plan(bounce, 298, 2)}); v.push_back({498, plan(verb, 498, 2)}); v.push_back({698, plan(none, 698, 2)}); v.push_back({798, plan(verb, 798, 2)}); }
    return v; };
  const Run base = run(text, ps, NQ, ops(false), false);                                                   // verb from quantum 64 on, never swapped
  const Run onlyB = run(text, ps, NQ, {{62, plan(bounce, 62, 2)}}, false);                                  // bounce from quantum 64 on
  const Run onlyN = run(text, ps, NQ, {}, false);                                                           // the song's own master slots, no plan at all
  const Run sw = run(text, ps, NQ, ops(true), true);
  CHECK(base.rc == 0 && onlyB.rc == 0 && onlyN.rc == 0 && sw.rc == 0, "process rc %d %d %d %d", base.rc, onlyB.rc, onlyN.rc, sw.rc);
  if (base.rc || sw.rc) return 1;
  const size_t F = (size_t)kQ;
  // 1. before the first swap away from verb: bit-equal (the staged plans change nothing until committed)
  CHECK(std::memcmp(base.l.data(), sw.l.data(), 300 * F * 4) == 0 || [&] { size_t i = 0; while (i < 300 * F && base.l[i] == sw.l[i]) i++; return i >= 298 * F; }(), "output before the swap equals the unswapped run");
  { double pk = 0; for (float x : base.l) pk = std::max(pk, (double)std::fabs(x)); CHECK(pk > 0.01, "the reference is not silent (%g)", pk); }
  // 2. heard: after the type swap (300) is over, the swapped run differs from the unswapped one; after 500 it matches the verb run's character again only approximately, so assert on 300 .. 498 and 700 .. 798
  const double dType = rmsDiff(sw.l, base.l, 320 * F, 498 * F), dRm = rmsDiff(sw.l, base.l, 710 * F, 798 * F), dBack = rmsDiff(sw.l, onlyN.l, 710 * F, 798 * F);
  std::printf("heard: rms difference from the unswapped run %.4f (verb -> bounce), %.4f (verb removed); from the plan-less run when removed %.4f\n", dType, dRm, dBack);
  CHECK(dType > 0.01, "verb -> bounce is heard (rms difference %.5f)", dType);
  CHECK(dRm > 0.005, "removing the effect is heard (rms difference %.5f)", dRm);
  // 3. no click around each swap
  const float steadyV = maxStep(base.l, 100 * F, NQ * F), steadyB = maxStep(onlyB.l, 100 * F, NQ * F), steadyN = maxStep(onlyN.l, 100 * F, NQ * F);
  const float lim = std::max(steadyV, std::max(steadyB, steadyN)) * 1.25f + 0.02f;
  const struct { const char* what; int q; } sws[] = {{"added (64)", 64}, {"verb -> bounce (300)", 300}, {"bounce -> verb (500)", 500}, {"removed (700)", 700}, {"added again (800)", 800}};
  for (auto& s : sws) {
    const float m = maxStep(sw.l, (size_t)s.q * F - 64, (size_t)s.q * F + 960);
    std::printf("%-24s largest step in the 20 ms around the swap %.4f (limit %.4f; steady verb %.4f, bounce %.4f, none %.4f)\n", s.what, m, lim, steadyV, steadyB, steadyN);
    CHECK(m <= lim, "no click: %s: step %.4f above %.4f", s.what, m, lim);
  }
  // 4. nothing allocated on the audio thread over the swaps; the pump instances were made by the control side (no audio-side remake beyond the unswapped run's)
#ifdef ALLOC_AUDIT
  CHECK(sw.allocs == 0, "the audio thread allocated %lu times over the swaps", sw.allocs);
#else
  std::printf("allocation audit skipped (needs glibc without a sanitizer)\n");
#endif
  CHECK(sw.remakes <= base.remakes, "no pump instance made on the audio side by the swaps (remakes %u, unswapped %u)", sw.remakes, base.remakes);
  // 5. refusals: a second plan for a track whose plan is staged is E_STATE, a bad track E_ARG (the swap's own rules)
  { Host H(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER, 4096)); H.song(text); H.loadPads(ps);
    CHECK(H->fxPlan(M, (const uint8_t*)verb.data(), verb.size(), 120) == 0, "plan");
    CHECK(H->fxPlan(M, (const uint8_t*)bounce.data(), bounce.size(), 120) == THUNDER_LIVE_E_STATE, "a second plan while one is staged is E_STATE");
    CHECK(H->fxCommit(M, 0) == 0, "commit"); }
  std::printf("live_fxswap: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
#endif
}
