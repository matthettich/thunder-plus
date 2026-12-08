// ML (ctest `live_fxhold`, docs/port/MASTER-LEARN-NATIVE.md): thunder_live_fx_hold / fx_tel_on / fx_tel_off / fx_tel_poll, pump MASTER on the master track of a playing song.
// (1) The judgement: E_STATE without F_EFFECTS, E_ARG for a bad track / slot / kind / number / type, the capability bit, E_BUSY for a fifth slot watched (a second on for the same slot is not a new one), off for a slot
//     not watched is OK. (2) Bit-exact: a run that watches the slot, polls its reports and sends holds that cannot land (another type, an empty slot) equals the run that never did. (3) A hold reaches the plugin: the report
//     says learning after LEARN start, the seconds learned grow, CANCEL ends it; a hold for the slot under another type does nothing. (4) The reports: the snapshot's length is pump MASTER's (309), one report every 1536
//     frames, seq counts by one when every report is taken, each feed's samples follow on without a gap (position difference = samples handed out), the first reaches `back` samples back; a feed not in the mask sends none;
//     a report of an earlier watching (off, on again) is never handed out. (5) No allocation in thunder_live_process while holds and reports run (glibc: malloc / free / operator new counted around the process call and the
//     poll; under a sanitizer the counts are skipped).
#include <cstdlib>
#include <new>

#include "live_common.h"
#include "fx/fxhost.h"
#include "fx/pumpfx.h"
using namespace lt;

#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && !defined(THUNDER_SANITIZE_BUILD)
#define ALLOC_AUDIT 1
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*); }
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" {
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); }
}
#endif

namespace {
const std::string MST = "[{\"type\":\"pmaster\",\"on\":true}]";
struct Rep { thunder_live_fx_tel h; std::vector<float> t, r; };
// every report there is now (the consumer side), in order
std::vector<Rep> pollAll(LiveHost* L, bool count = false, unsigned long* allocs = nullptr) {
  std::vector<Rep> out; out.reserve(64);
  for (;;) { Rep p; p.t.assign(THUNDER_LIVE_FXTEL_MAX, 0.f); p.r.assign(4 * 8192, 0.f); std::memset(&p.h, 0, sizeof p.h); p.h.size = sizeof p.h;
#ifdef ALLOC_AUDIT
    if (count) { g_cnt = 0; g_on = 1; }
#endif
    const int rc = L->fxTelPoll(&p.h, p.t.data(), (int)p.t.size(), p.r.data(), (int)p.r.size());
#ifdef ALLOC_AUDIT
    if (count) { g_on = 0; if (allocs) *allocs += g_cnt; }
#endif
    (void)count; (void)allocs;
    if (rc != 1) break; out.push_back(std::move(p)); }
  return out;
}
struct Run { std::vector<float> l; std::vector<Rep> reps; unsigned long allocs = 0; };
// The song with pump MASTER on the master track; `mid(H, q)` is called before quantum q (q from 0 to total - 1); reports are polled after every quantum when `poll`.
template <class F> Run run(const std::string& text, const PadSet& ps, int total, bool poll, F mid, bool countAlloc = false) {
  Run o; Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); if (!H.h) return o;
  H.song(text); H.loadPads(ps); H->play(playOpts(0));
  H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)MST.data(), MST.size(), 120); H->fxCommit(THUNDER_LIVE_MASTER, -1);
  std::vector<float> a(128), b(128); o.l.reserve((size_t)128 * total); int64_t fr = 0;
  for (int q = 0; q < total; q++) {
    mid(H, q);
#ifdef ALLOC_AUDIT
    if (countAlloc) { g_cnt = 0; g_on = 1; }
#endif
    H->process(a.data(), b.data(), 128, fr, 0);
#ifdef ALLOC_AUDIT
    if (countAlloc) { g_on = 0; o.allocs += g_cnt; }
#endif
    fr += 128; o.l.insert(o.l.end(), a.begin(), a.end());
    if (poll) { auto r = pollAll(H.h, countAlloc, &o.allocs); for (auto& x : r) o.reps.push_back(std::move(x)); }
  }
  return o;
}
}  // namespace

int main() {
  const std::string text = electro();
  if (text.empty()) { std::printf("FAIL: cannot read ELECTRO\n"); return 1; }
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_FXHOLD) != 0, "the capability bit (caps 0x%x)", thunder_live_caps());
  CHECK(thunder_live_fx_hold(nullptr, 32, 0, "pmaster", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && thunder_live_fx_tel_poll(nullptr, nullptr, nullptr, 0, nullptr, 0) == THUNDER_LIVE_E_ARG, "a NULL handle is E_ARG");
  CHECK(sizeof(thunder_live_fx_tel) == 80, "the report header is 80 bytes (%zu)", sizeof(thunder_live_fx_tel));
  PadSet ps;
  { Host H(opts(0, 4096)); thunder_live_fx_tel h; std::memset(&h, 0, sizeof h); h.size = sizeof h;
    CHECK(H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_STATE && H->fxTelOn(32, 0, "pmaster", 0, 2) == THUNDER_LIVE_E_STATE && H->fxTelOff(32, 0) == THUNDER_LIVE_E_STATE && H->fxTelPoll(&h, nullptr, 0, nullptr, 0) == THUNDER_LIVE_E_STATE, "no F_EFFECTS: E_STATE"); }
#if defined(THUNDER_HAVE_TFX) && defined(THUNDER_HAVE_PUMP)
  {   // ---- (1) the judgement ----
    Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096));
    CHECK(H->fxHold(-1, 0, "pmaster", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(33, 0, "pmaster", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 8, "pmaster", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, -1, "pmaster", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "track / slot out of range");
    CHECK(H->fxHold(32, 0, "pmaster", 3, 4, 1, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "pmaster", 3, 0, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "pmaster", 3, 2.5, 0, 0, 0) == THUNDER_LIVE_E_ARG, "MASTER kind 3: command 4 (LOW LATENCY is the host's own), 0 and 2.5 are E_ARG");
    CHECK(H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0) == 0 && H->fxHold(32, 0, "pmaster", 3, 2, 0, 0, 0) == 0 && H->fxHold(32, 0, "pmaster", 3, 3, 0, 0, 0) == 0, "MASTER kind 3: 1, 2, 3 are accepted");
    CHECK(H->fxHold(32, 0, "ptune", 3, 4, 1, 0, 0) == 0 && H->fxHold(32, 0, "pmaster", 2, 4, 0, 0, 0) == 0, "kind 3 a = 4 on another pump type, and MASTER's other kinds, are accepted as before");
    { const thunder_live_opts o2 = opts(THUNDER_LIVE_F_EFFECTS, 4096); char e2[256] = {0}; thunder_live* L = thunder_live_create(&o2, e2, sizeof e2); CHECK(L != nullptr, "the C handle (%s)", e2); if (L) CHECK(thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "pmaster", 3, 4, 1, 0, 0) == THUNDER_LIVE_E_ARG && thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "pmaster", 3, 0, 1, 0, 0) == THUNDER_LIVE_E_ARG && thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "pmaster", 3, 2.5, 1, 0, 0) == THUNDER_LIVE_E_ARG && thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "pmaster", 3, 1, 1, 0, 0) == 0 && thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "pmaster", 3, 2, 1, 0, 0) == 0 && thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "pmaster", 3, 3, 1, 0, 0) == 0 && thunder_live_fx_hold(L, THUNDER_LIVE_MASTER, 0, "ptune", 3, 4, 1, 0, 0) == 0, "the C API: the same"); thunder_live_destroy(L); }
    CHECK(H->fxHold(32, 0, "pmaster", 4, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "pmaster", -1, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "kind out of range");
    CHECK(H->fxHold(32, 0, "tape", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "pnope", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, nullptr, 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "master", 3, 1, 0, 0, 0) == THUNDER_LIVE_E_ARG, "a type that is not a pump effect");
    CHECK(H->fxHold(32, 0, "pmaster", 3, std::nan(""), 0, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "pmaster", 3, 1, INFINITY, 0, 0) == THUNDER_LIVE_E_ARG && H->fxHold(32, 0, "pmaster", 3, 1, 0, 1e300, 0) == THUNDER_LIVE_E_ARG, "a number that is not a finite float32");
    CHECK(H->fxTelOn(32, 0, "pmaster", -1, 2) == THUNDER_LIVE_E_ARG && H->fxTelOn(32, 0, "pmaster", 32769, 2) == THUNDER_LIVE_E_ARG && H->fxTelOn(32, 0, "pmaster", 0, 16) == THUNDER_LIVE_E_ARG && H->fxTelOn(32, 0, "tape", 0, 2) == THUNDER_LIVE_E_ARG, "tel_on: back / mask / type");
    CHECK(H->fxTelOff(5, 3) == THUNDER_LIVE_OK && H->fxTelOff(40, 0) == THUNDER_LIVE_E_ARG, "off for a slot not watched: OK; out of range: E_ARG");
    { thunder_live_fx_tel h; std::memset(&h, 0, sizeof h); float t[4]; CHECK(H->fxTelPoll(&h, t, 4, nullptr, 0) == THUNDER_LIVE_E_ARG, "a header with size 0 is E_ARG"); h.size = sizeof h; CHECK(H->fxTelPoll(&h, nullptr, 4, nullptr, 0) == THUNDER_LIVE_E_ARG, "t NULL with a capacity is E_ARG"); CHECK(H->fxTelPoll(&h, t, 4, nullptr, 0) == 0, "nothing watched: 0"); }
    CHECK(H->fxTelOn(0, 0, "pcomp", 0, 0) == 0 && H->fxTelOn(1, 0, "pcomp", 0, 0) == 0 && H->fxTelOn(2, 0, "pcomp", 0, 0) == 0 && H->fxTelOn(3, 0, "pcomp", 0, 0) == 0, "four slots watched");
    CHECK(H->fxTelOn(4, 0, "pcomp", 0, 0) == THUNDER_LIVE_E_BUSY, "a fifth is E_BUSY");
    CHECK(H->fxTelOn(2, 0, "pcomp", 100, 1) == 0, "the same slot again is not a new one");
    CHECK(H->fxTelOff(1, 0) == 0 && H->fxTelOn(4, 0, "pcomp", 0, 0) == 0, "off frees one");
  }
  const int Q = 900;   // ~2.4 s
  {   // ---- (2) bit-exact ----
    const Run A = run(text, ps, Q, false, [](Host&, int) {});
    const Run B = run(text, ps, Q, true, [](Host& H, int q) {
      if (q == 100) { CHECK(H->fxTelOn(32, 0, "pmaster", 4096, 3) == 0, "tel on"); CHECK(H->fxHold(32, 0, "pcomp", 3, 1, 0, 0, 0) == 0 && H->fxHold(32, 5, "pmaster", 3, 1, 0, 0, 0) == 0 && H->fxHold(7, 0, "pmaster", 3, 1, 0, 0, 0) == 0, "holds that cannot land are accepted"); }
      if (q == 600) CHECK(H->fxTelOff(32, 0) == 0, "tel off"); });
    CHECK(A.l.size() == B.l.size() && std::memcmp(A.l.data(), B.l.data(), A.l.size() * 4) == 0, "watching, polling and holds that cannot land change no sample (first diff %ld)", [&] { for (size_t i = 0; i < A.l.size() && i < B.l.size(); i++) if (std::memcmp(&A.l[i], &B.l[i], 4)) return (long)i; return -1L; }());
    double pk = 0; for (float v : A.l) pk = std::max(pk, (double)std::fabs(v)); CHECK(pk > 0.01, "the master hears the song (peak %g)", pk);
    CHECK(B.reps.size() >= 40, "reports came (%zu)", B.reps.size());
    bool noLearn = true; for (const Rep& r : B.reps) if (r.h.n_t > 5 && r.t[5] >= 0.5f) noLearn = false;
    CHECK(noLearn, "a hold under another type, for an empty slot or another track did not start LEARN");
    // ---- (4) the reports ----
    bool okLen = true, okSeq = true, okGap = true, okSrc = true; uint32_t prevSeq = 0; uint32_t prevPos[4] = {0}; int64_t first = -1;
    for (size_t i = 0; i < B.reps.size(); i++) { const thunder_live_fx_tel& h = B.reps[i].h;
      if (h.n_t != 309 || h.track != 32 || h.slot != 0 || !fx_pump_key(h.pump_type) || std::strcmp(fx_pump_key(h.pump_type), "master") != 0 || h.n_rings != 2 || h.lat <= 0 || h.sr != SR) okLen = false;
      if (h.seq != prevSeq + 1) okSeq = false; prevSeq = h.seq;
      if (i == 0) { first = 0; CHECK(h.ring_n[0] >= 4096 && h.ring_n[0] <= 4096 + 1536 + 128 && h.ring_n[1] == h.ring_n[0], "the first report reaches back 4096 samples (%d / %d)", h.ring_n[0], h.ring_n[1]); }
      else for (int k = 0; k < 2; k++) if (h.ring_pos[k] - prevPos[k] != (uint32_t)h.ring_n[k]) okGap = false;
      for (int k = 0; k < 2; k++) prevPos[k] = h.ring_pos[k];
      if (h.ring_n[2] || h.ring_n[3] || h.ring_lost) okSrc = false; }
    (void)first;
    CHECK(okLen, "every report: MASTER's 309 floats, track 32 slot 0, two feeds, a latency, the rate");
    CHECK(okSeq, "seq counts by one (every report taken)");
    CHECK(okGap, "each feed follows on without a gap");
    CHECK(okSrc, "no feed beyond the plugin's, nothing lost");
    CHECK(B.reps.size() >= 2 && B.reps[1].h.ring_n[0] == 1536, "one report every 1536 frames (%d)", B.reps.size() >= 2 ? B.reps[1].h.ring_n[0] : -1);
    const size_t want = (size_t)((600 - 100) * 128 / 1536); CHECK(B.reps.size() + 2 >= want && B.reps.size() <= want + 2, "reports while watched: %zu (about %zu)", B.reps.size(), want);
  }
  {   // ---- (3) a hold reaches MASTER ----
    const Run C = run(text, ps, Q, true, [](Host& H, int q) {
      if (q == 0) H->fxTelOn(32, 0, "pmaster", 0, 0);
      if (q == 50) CHECK(H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0) == 0, "LEARN start");
      if (q == 700) CHECK(H->fxHold(32, 0, "pmaster", 3, 3, 0, 0, 0) == 0, "LEARN cancel"); });
    int before = 0, during = 0, after = 0; float sec0 = -1, sec1 = -1; bool okRing = true;
    for (const Rep& r : C.reps) { const int64_t qEnd = (int64_t)r.h.seq * 12;   // (one report every 12 quanta from the quantum the watching began)
      if (r.h.ring_n[0] || r.h.ring_n[1]) okRing = false;
      const bool L = r.t[5] >= 0.5f;
      if (qEnd < 45) before += L ? 0 : 1; else if (qEnd > 60 && qEnd < 690) { during += L ? 1 : 0; if (L) { if (sec0 < 0) sec0 = r.t[8]; sec1 = r.t[8]; } } else if (qEnd > 712) after += L ? 0 : 1; }
    CHECK(before >= 3, "not learning before the start (%d)", before);
    CHECK(during >= 45, "learning after the start (%d reports)", during);
    CHECK(sec1 > sec0 + 1.0f, "the seconds learned grow (%g -> %g)", sec0, sec1);
    CHECK(after >= 10, "not learning after the cancel (%d)", after);
    CHECK(okRing, "mask 0: no feed samples");
  }
  {   // ---- (3b) a hold right after a block the control thread's pump gate skipped still lands (ML-3d: pumpHandle once read the last block's gate and dropped it as "no instance"; seen on the macOS CI runner) ----
    Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); H.song(text); H.loadPads(ps); H->play(playOpts(0));
    H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)MST.data(), MST.size(), 120); H->fxCommit(THUNDER_LIVE_MASTER, -1);
    int64_t fr = 0; H->fxTelOn(32, 0, "pmaster", 0, 0); H.run(128 * 40, 128, fr);
    struct G { Host* H; int64_t* fr; } gx{&H, &fr};
    thunder::pump_ctl_gated([](void* u) { G& g = *static_cast<G*>(u); g.H->run(128, 128, *g.fr); }, &gx);   // one block with the gate held: the pump slots are skipped in it
    CHECK(H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0) == 0, "LEARN right after it");
    H.run(128 * 30, 128, fr); auto r = pollAll(H.h); bool learning = false; for (const Rep& x : r) if (x.h.n_t > 5 && x.t[5] >= 0.5f) learning = true;
    CHECK(learning, "the hold landed: MASTER listens (%zu reports)", r.size());
  }
  {   // ---- (4) an earlier watching is never handed out ----
    Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); H.song(text); H.loadPads(ps); H->play(playOpts(0));
    H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)MST.data(), MST.size(), 120); H->fxCommit(THUNDER_LIVE_MASTER, -1);
    int64_t fr = 0; H->fxTelOn(32, 0, "pmaster", 0, 2); H.run(128 * 100, 128, fr);   // reports made, none taken
    H->fxTelOff(32, 0); H->fxTelOn(32, 0, "pmaster", 0, 2);
    auto none = pollAll(H.h); CHECK(none.empty(), "after off / on, nothing of the earlier watching (%zu)", none.size());
    H.run(128 * 13, 128, fr); auto r = pollAll(H.h);
    CHECK(r.size() == 1 && r[0].h.seq >= 1 && r[0].h.seq <= 2 && r[0].h.ring_n[1] > 0 && r[0].h.ring_n[1] <= 2 * 1536 + 128, "the new watching's newest report, with its samples only (%zu, seq %u, %d samples)", r.size(), r.empty() ? 0 : r[0].h.seq, r.empty() ? -1 : r[0].h.ring_n[1]);
    H->fxTelOff(32, 0); H.run(128 * 30, 128, fr); CHECK(pollAll(H.h).empty(), "nothing after off");
  }
#ifdef ALLOC_AUDIT
  {   // ---- (5) no allocation ----
    const Run D = run(text, ps, Q, true, [](Host& H, int q) {
      if (q == 0) H->fxTelOn(32, 0, "pmaster", 32768, 3);
      if (q == 30) H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0);
      if (q == 400) H->fxHold(32, 0, "pmaster", 3, 2, 0, 0, 0);   // FINISH: the plugin learns and plans (on its own audio path)
      if (q == 500) H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0);
      if (q == 800) H->fxHold(32, 0, "pmaster", 3, 3, 0, 0, 0);
      if (q == 850) H->fxTelOff(32, 0); }, true);
    CHECK(D.allocs == 0, "no allocation in process (holds, reports) or in the poll: %lu", D.allocs);
    CHECK(D.reps.size() >= 60, "reports (%zu)", D.reps.size());
  }
#else
  std::printf("  (allocation count skipped: not glibc, or a sanitizer)\n");
#endif
#else
  std::printf("  (no effects / pump library: the judgement only)\n");
#endif
  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "OK", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
