// SWAP FADE (owner, native Android beta 1271: a track slot changed from the reverb to pump BOUNCE while playing clicked; ctest `fx_swapfade`).
// A steady 220 Hz tone runs through one slot of an FxHost; mid-render a new plan changes the slot's TYPE (or adds / removes the slot) and is committed between blocks,
// as the live host does. Asserted: around the switch, no sample-to-sample step is larger than the largest step of the steady output before it and after it (plus a
// margin the 5 ms ramp itself can add), and the same switch on a host WITHOUT the swap fade (the code before the fix: setSwapFade(false), the one path commit() took)
// does jump: the test can tell a click. Also: the ghost is reaped by reapGhosts() once its fade is over, and (glibc, no sanitizer) commit() + process() over the
// fade allocate nothing.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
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
#include "fx/fxhost.h"
#include "fx/pumpfx.h"
#include "rt/json.h"

using namespace thunder;

static int fails = 0;
static void check(bool ok, const std::string& what) { std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) fails++; }

static constexpr double kSr = 48000;
static constexpr int kN = 128;

struct Run { float maxBefore = 0, maxAround = 0, maxAfter = 0; unsigned long allocs = 0; int ghostsAfter = -1, reaped = 0; };

// a: the slot list before, b: after (JSON arrays as planFromSong reads them); switch after `pre` blocks.
static Run render(const char* a, const char* b, bool fade, int pre = 200, int post = 200) {
  Run r; FxHost H(kSr); H.setSwapFade(fade);
  JsonDoc da, db; da.parse(std::string(a)); db.parse(std::string(b));
  std::unique_ptr<FxPlan> pa(H.planFromSong(da.root(), 120, 0)); if (pa) H.commit(pa.get());
  std::unique_ptr<FxPlan> pb;
  float L[kN], R[kN], bp[kN]; double ph = 0; const double w = 2 * 3.141592653589793 * 220 / kSr; float last = 0; bool have = false;
  const int sw = pre * kN;   // the frame of the switch
  for (int blk = 0; blk < pre + post; blk++) {
    if (blk == pre - 1) pb.reset(H.planFromSong(db.root(), 120, 0));   // planned on the "control thread", one block ahead
    for (int k = 0; k < kN; k++) { L[k] = R[k] = (float)(0.5 * std::sin(ph)); ph += w; bp[k] = (float)((blk * kN + k) / kSr * 2.0); }   // 120 BPM: 2 beats a second
#ifdef ALLOC_AUDIT
    const bool audit = blk >= pre && blk < pre + 8; if (audit) g_on = 1;
#endif
    if (blk == pre && pb) H.commit(pb.get());
    H.process(L, R, kN, blk * kN / kSr, bp, kN);
#ifdef ALLOC_AUDIT
    if (audit) { g_on = 0; } r.allocs = g_cnt;
#endif
    for (int k = 0; k < kN; k++) {
      const int f = blk * kN + k; const float v = L[k];
      if (have) { const float d = std::fabs(v - last);
        if (f >= sw - 9600 && f < sw - 64) r.maxBefore = std::max(r.maxBefore, d);          // 200 ms of the old slot's steady output
        else if (f >= sw - 64 && f < sw + 960) { if (std::getenv("SWDBG") && d > 0.05f) std::printf("  dbg fade=%d f-sw=%d d=%.4f v=%.4f\n", (int)fade, f - sw, d, v); r.maxAround = std::max(r.maxAround, d); }      // the switch and the next 20 ms
        else if (f >= sw + 4800) r.maxAfter = std::max(r.maxAfter, d); }                     // the new slot settled
      last = v; have = true;
    }
  }
  r.ghostsAfter = H.ghostsFading(); r.reaped = H.reapGhosts();
  return r;
}

// mustJump: the switch is one the old code audibly clicks on (asserted, so the test is shown to detect it). refB: the new effect makes steps of its own (BOUNCE slices the tone):
// the limit also allows the largest step the new chain makes in the same window when it has run from the start.
static void scenario(const std::string& name, const char* a, const char* b, bool mustJump = true, bool refB = false) {
#ifdef ALLOC_AUDIT
  g_cnt = 0;
#endif
  const Run f = render(a, b, true), o = render(a, b, false);
  float steady = std::max(f.maxBefore, f.maxAfter);
  if (refB) { const Run rb = render(b, b, false); steady = std::max(f.maxBefore, rb.maxAround); }
  const float limit = steady * 1.25f + 0.02f;   // (the ramp adds at most |new - old| / 240 a sample: < 0.01 for this level)
  std::printf("%s: steady step %.4f (before %.4f, after %.4f); around the switch: fade %.4f, no fade (old code) %.4f; limit %.4f\n", name.c_str(), steady, f.maxBefore, f.maxAfter, f.maxAround, o.maxAround, limit);
  check(f.maxAround <= limit, name + ": no click with the swap fade");
  if (mustJump) check(o.maxAround > limit, name + ": the same switch without the fade (the code before the fix) does jump: the test detects the click");
  check(f.ghostsAfter == 0, name + ": no ghost left fading after the switch");
  check(f.reaped == (std::string(a) == "[]" || std::string(a) == std::string(b) ? 0 : 1), name + ": the retired slot is deleted by reapGhosts (control thread)");
  check(o.reaped == 0, name + ": without the fade nothing is kept (the plan retires it, as before)");
#ifdef ALLOC_AUDIT
  check(f.allocs == 0, name + ": commit() + process() over the fade allocate nothing (" + std::to_string(f.allocs) + ")");
#endif
}

int main() {
  const bool havePump = pump::available();
  if (havePump) {   // the owner's case: the pump VERB (the page's "verb") changed to BOUNCE
    const char* wet = "[{\"type\":\"pverb\",\"on\":true,\"pump\":{\"mix\":100}}]";
    scenario("pump VERB (wet) -> pump BOUNCE (mix 0)", wet, "[{\"type\":\"pbounce\",\"on\":true,\"pump\":{\"mix\":0}}]");
    scenario("pump VERB (wet) -> pump BOUNCE (defaults)", wet, "[{\"type\":\"pbounce\",\"on\":true}]", true, true);
    scenario("pump VERB (defaults) -> pump BOUNCE (defaults)", "[{\"type\":\"pverb\",\"on\":true}]", "[{\"type\":\"pbounce\",\"on\":true}]", false, true);
    scenario("pump HEAT -> pump CRUSH (latency)", "[{\"type\":\"pheat\",\"on\":true}]", "[{\"type\":\"pcrush\",\"on\":true}]");
    scenario("pump VERB (wet) removed", wet, "[]");
  }
#ifdef THUNDER_HAVE_TFX
  const char* verb = "[{\"type\":\"reverb\",\"on\":true,\"mix\":255}]";
  if (havePump) scenario("tfx reverb -> pump BOUNCE (mix 0)", verb, "[{\"type\":\"pbounce\",\"on\":true,\"pump\":{\"mix\":0}}]");
  scenario("tfx reverb -> odrive", verb, "[{\"type\":\"odrive\",\"on\":true}]");
  scenario("tfx reverb removed", verb, "[]");
  scenario("odrive added", "[]", "[{\"type\":\"odrive\",\"on\":true}]", false);
#endif
  std::printf("%s\n", fails ? "test_fx_swapfade: FAILED" : "test_fx_swapfade: ok");
  return fails ? 1 : 0;
}
