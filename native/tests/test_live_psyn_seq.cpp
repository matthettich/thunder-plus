// Web build 788 mirrored (ctest `live_psyn_seq`): ACID live's and BREAK live's BUILT-IN STEP SEQUENCERS (pump-synth-worklet.js sq / sqAt, docs/port/PUMP-SYNTHS-LIVE-NOTES.md "Built-in sequencers").
//   (1) Sequencer On and the song playing: ACID live sounds long after its one (binding) note has ended; stopped: silent; Sequencer Off: silent; a stop silences it; BREAK live too
//   (2) a start restarts the pattern at step 1: after STOP / PLAY and after PLAY on PLAY the pattern lines up with one started fresh at the same moment (and not with one started a quarter beat later)
//   (3) a pad whose instance is bound mid-song (its first note late) catches up: in phase with one bound at the song's start (and silent while it catches up)
//   (4) the rendered twins stay one note (seqon is ignored by xeng_psyn)
//   (5) the live host: the first beat starts it and STOP stops it; NO allocation on the audio path over play, a late bind, PLAY on PLAY, stop and play again (glibc without a sanitizer)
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
#endif

#include "live_common.h"
#include "engine/live_pool.h"
#include "engine/pumpsynth.h"
#include "render/live_cfg.h"
#include "seq/seq.h"
using namespace lt;

namespace {
constexpr int kAcid = 13, kBreak = 20;
std::string twinJson(int type, const std::string& extra = "") {
  const std::string key = std::string(psyn_kind(type)->key) + "l";
  return "{\"engine\":\"" + key + "\",\"level\":0,\"tune\":0,\"drive\":0,\"" + key + "\":{" + extra + "}}";
}
bool cfgOf(int type, LivePadConfig* c, const std::string& extra = "") {
  const std::string j = twinJson(type, extra);
  thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = 1;
  return live_pad_config(THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j.data(), j.size(), &lp, c) == LiveCfgErr::Ok;
}
SeqEvent noteEv(double t, int track, double rate) { SeqEvent e; e.type = SEV_NOTE; e.t = t; e.track = track; e.pad = 0; e.rate = rate; e.gain = 1; e.pan = 128; e.vc = -1; e.vel = 1; e.col = 0; return e; }
SeqEvent offEv(double t, int track) { SeqEvent o; o.type = SEV_OFF; o.t = t; o.track = track; return o; }
template <class F> void renderPool(LivePool& lp, double secs, std::vector<float>& L, F hook) {
  static std::vector<float> bl((size_t)kVoiceTracks * 128), br((size_t)kVoiceTracks * 128); float* inL[kVoiceTracks]; float* inR[kVoiceTracks];
  for (int t = 0; t < kVoiceTracks; t++) { inL[t] = bl.data() + (size_t)t * 128; inR[t] = br.data() + (size_t)t * 128; }
  const int64_t total = (int64_t)(secs * SR); L.assign((size_t)total, 0.f);
  for (int64_t q0 = 0; q0 < total; q0 += 128) {
    const int n = (int)std::min<int64_t>(128, total - q0);
    lp.setTime((double)q0 / SR); hook(q0);
    std::fill(bl.begin(), bl.end(), 0.f); std::fill(br.begin(), br.end(), 0.f);
    lp.render(inL, inR, n, q0);
    for (int t = 0; t < kVoiceTracks; t++) for (int i = 0; i < n; i++) L[(size_t)(q0 + i)] += 0.5f * (inL[t][i] + inR[t][i]);
  }
}
double peak(const std::vector<float>& x, double a, double b) { double p = 0; for (size_t i = (size_t)(a * SR); i < x.size() && i < (size_t)(b * SR); i++) { if (!std::isfinite(x[i])) return 1e9; p = std::max(p, (double)std::fabs(x[i])); } return p; }
constexpr size_t kW = 2400;   // 50 ms: longer than a period of the lowest note, so the oscillators' phase does not show
// the RMS envelope in kW-sample windows over [a, b) s, and how far two are apart (sum |x - y| / sum x)
std::vector<double> env(const std::vector<float>& x, double a, double b) { std::vector<double> e; for (size_t i = (size_t)(a * SR); i + kW <= (size_t)(b * SR) && i + kW <= x.size(); i += kW) { double s = 0; for (size_t k = 0; k < kW; k++) s += (double)x[i + k] * x[i + k]; e.push_back(std::sqrt(s / kW)); } return e; }
double envDist(const std::vector<float>& x, const std::vector<float>& y, double a, double b) { const auto ex = env(x, a, b), ey = env(y, a, b); double d = 0, s = 0; for (size_t i = 0; i < ex.size() && i < ey.size(); i++) { d += std::fabs(ex[i] - ey[i]); s += ex[i]; } return s > 0 ? d / s : 1e9; }
struct Ev { double t; int what; };   // what: 0 note on (track 0) at t, with its off 10 ms later; 1 seqGo(true, t); 2 seqGo(false, t)
// one pool of `type` (pad extra values), the events booked in the quantum before their time (seqGo at the quantum of t, as the host books the first beat ahead)
std::vector<float> run(int type, const std::string& extra, std::vector<Ev> evs, double secs, double bpm = 120) {
  LivePool lp(SR); LivePadConfig c; std::vector<float> L;
  if (!cfgOf(type, &c, extra) || !lp.addPad(0, c)) return L;
  std::vector<bool> done(evs.size(), false);
  renderPool(lp, secs, L, [&](int64_t q0) {
    if (q0 == 0) lp.tempo(0, bpm);
    for (size_t k = 0; k < evs.size(); k++) if (!done[k] && (double)(q0 + 128) / SR > evs[k].t - 0.05) {
      done[k] = true; const Ev& e = evs[k];
      if (e.what == 0) { lp.note(noteEv(e.t, 0, 1), 0, bpm, nullptr); lp.off(offEv(e.t + 0.01, 0)); } else lp.seqGo(e.what == 1, e.t);
    } });
  return L;
}
}  // namespace

int main() {
  if (!psyn_live_available()) { std::printf("live_psyn_seq: no pump library in this build (skipped)\n"); return 0; }
  const std::string on = "\"seqon\":1", off = "\"seqon\":0";
  // ---- (1) the pattern sounds on its own while the song plays and the Sequencer is On
  {
    const auto a = run(kAcid, on, {{0, 1}, {0.01, 0}}, 3.0), s = run(kAcid, on, {{0.01, 0}}, 3.0), o = run(kAcid, off, {{0, 1}, {0.01, 0}}, 3.0);
    CHECK(!a.empty() && peak(a, 1.0, 3.0) > 1e-3, "ACID live, Sequencer On, playing: it sounds with no note held (peak %g from 1 s)", a.empty() ? 0 : peak(a, 1.0, 3.0));
    CHECK(peak(s, 1.0, 3.0) < 1e-6, "Sequencer On, the song stopped: silent after the note (peak %g)", peak(s, 1.0, 3.0));
    CHECK(peak(o, 1.0, 3.0) < 1e-6, "Sequencer Off, playing: silent after the note (peak %g)", peak(o, 1.0, 3.0));
    const auto st = run(kAcid, on, {{0, 1}, {0.01, 0}, {2.0, 2}}, 5.0);
    CHECK(peak(st, 1.0, 2.0) > 1e-3 && peak(st, 3.5, 5.0) < 1e-5, "STOP stops it (the notes ring out): %g before, %g from 1.5 s after", peak(st, 1.0, 2.0), peak(st, 3.5, 5.0));
    const auto b = run(kBreak, on, {{0, 1}, {0.01, 0}}, 4.0), bo = run(kBreak, off, {{0, 1}, {0.01, 0}}, 4.0);
    CHECK(peak(b, 2.5, 4.0) > 1e-3 && peak(bo, 2.5, 4.0) < 1e-6, "BREAK live: the pattern sounds (%g), Off is silent (%g)", peak(b, 2.5, 4.0), peak(bo, 2.5, 4.0));
    // the tempo: the same pattern at 90 BPM is another sound
    const auto a90 = run(kAcid, on, {{0, 1}, {0.01, 0}}, 3.0, 90);
    CHECK(envDist(a, a90, 1.0, 3.0) > 0.2, "the pattern follows the song's tempo (120 / 90 BPM envelopes %g apart)", envDist(a, a90, 1.0, 3.0));
  }
  // ---- (2) a start restarts the pattern at step 1
  {
    const auto ref = run(kAcid, on, {{0.01, 0}, {3.0, 1}}, 6.0);                       // bound at 0.01, the song starts at 3.0 (the first start this instance sees)
    const auto late = run(kAcid, on, {{0.01, 0}, {3.0 + 0.125, 1}}, 6.0);              // ... a quarter beat later: the control
    const auto sp = run(kAcid, on, {{0, 1}, {0.01, 0}, {2.0, 2}, {3.0, 1}}, 6.0);      // STOP at 2, PLAY at 3
    const auto pp = run(kAcid, on, {{0, 1}, {0.01, 0}, {3.0, 1}}, 6.0);                // PLAY on PLAY at 3 (FREE stays FREE: the one-frame seq_mode 0 pass resets it)
    const double dc = envDist(ref, late, 3.2, 6.0), d1 = envDist(ref, sp, 3.2, 6.0), d2 = envDist(ref, pp, 3.2, 6.0);
    CHECK(peak(ref, 3.2, 6.0) > 1e-3 && dc > 0.3, "the control: a start a quarter beat later is another envelope (%g)", dc);
    CHECK(d1 < 0.1, "STOP then PLAY: the pattern starts at step 1 at the play (envelope %g from a fresh start's)", d1);
    CHECK(d2 < 0.1, "PLAY on PLAY: the pattern starts at step 1 again (envelope %g from a fresh start's)", d2);
    const auto b1 = run(kBreak, on, {{0.01, 0}, {3.0, 1}}, 6.0), b2 = run(kBreak, on, {{0, 1}, {0.01, 0}, {3.0, 1}}, 6.0), b3 = run(kBreak, on, {{0.01, 0}, {3.0 + 0.125, 1}}, 6.0);
    CHECK(envDist(b1, b2, 3.2, 6.0) < 0.1 && envDist(b1, b3, 3.2, 6.0) > 0.3, "BREAK: PLAY on PLAY restarts it (%g), the control differs (%g)", envDist(b1, b2, 3.2, 6.0), envDist(b1, b3, 3.2, 6.0));
  }
  // ---- (3) a pad bound mid-song catches up, in phase with one bound at the start
  {
    const auto early = run(kAcid, on, {{0, 1}, {0.01, 0}}, 8.0);
    const auto lateB = run(kAcid, on, {{0, 1}, {3.37, 0}}, 8.0);                        // its first note (the bind) 3.37 s into the song: 1.37 s into the 2 s loop
    const auto wrong = run(kAcid, on, {{0.25, 1}, {0.26, 0}}, 8.0);                     // the control: a pattern started 0.25 s later
    const double d = envDist(early, lateB, 4.5, 8.0), dc = envDist(early, wrong, 4.5, 8.0);
    CHECK(d < 0.1 && dc > 0.3, "bound 3.37 s late: in phase with one bound at the start (envelope %g; the control %g)", d, dc);
    // the note is booked (and the instance bound) at 3.32 s: 1.32 s of pattern to catch up at 2048 frames a quantum (31 quanta, to ~3.40 s), muted meanwhile (the note at 3.37 too)
    CHECK(peak(lateB, 0, 3.31) < 1e-6 && peak(lateB, 3.31, 3.39) < 1e-6 && peak(lateB, 3.6, 5.0) > 1e-3, "silent before the bind and while catching up (%g, %g), then sounds (%g)", peak(lateB, 0, 3.31), peak(lateB, 3.31, 3.39), peak(lateB, 3.6, 5.0));
  }
  // ---- (4) the rendered twin is one note: seqon changes nothing
  {
    PsynPad P; P.type = kAcid; P.setDefaults(); const size_t cap = xeng_psyn(P, SR, 0.3, 0, 120, nullptr, nullptr, 0);
    std::vector<float> x(cap), y(cap); const size_t nx = xeng_psyn(P, SR, 0.3, 0, 120, nullptr, x.data(), cap); P.seqon = 1; const size_t ny = xeng_psyn(P, SR, 0.3, 0, 120, nullptr, y.data(), cap);
    CHECK(nx > 1 && nx == ny && std::memcmp(x.data(), y.data(), nx * sizeof(float)) == 0 && nx < (size_t)(SR * 3), "rendered ACID: seqon is ignored (one note, %zu samples)", nx);
  }
  // ---- (5) the live host: the first beat starts the sequencers, STOP stops them; no allocation on the audio path
  {
    // track 0 plays pad 0: one note on row 0, the rest empty (16 rows, looped)
    std::string text = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[16],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[";
    for (int i = 0; i < 16; i++) text += i ? ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]" : "[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
    text += "]]}";
    auto hostRun = [&](const std::string& extra, std::vector<float>& l) {
      Host H(opts(0, 4096)); if (!H.h) return false;
      if (H.song(text) != 0) return false;
      const std::string j = twinJson(kAcid, extra);
      if (H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j.data(), j.size(), nullptr) != 0) return false;
      if (H->play(playOpts(0)) != 0) return false;
      std::vector<float> r; int64_t fr = 0; H.run(l, r, (int64_t)(SR * 4), 128, fr);
      H->stop(THUNDER_LIVE_NOW); std::vector<float> l2; H.run(l2, r, (int64_t)(SR * 2), 128, fr); l.insert(l.end(), l2.begin(), l2.end());
      return true; };
    std::vector<float> hOn, hOff;
    CHECK(hostRun(on, hOn) && hostRun(off, hOff), "host runs");
    const double dOn = envDist(hOn, hOff, 0.5, 4.0);
    CHECK(dOn > 0.3 && peak(hOn, 0.5, 4.0) > 1e-3, "live host: with the Sequencer On the pattern plays from the song's first beat (envelope %g from Off)", dOn);
    CHECK(peak(hOn, 5.0, 6.0) < 1e-5, "live host: STOP stops the pattern (peak %g 1 s after)", peak(hOn, 5.0, 6.0));
#ifdef ALLOC_AUDIT
    { Host H(opts(0, 4096)); H.song(text);
      static float L[128], R[128]; int64_t fr = 0;
      auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
      const std::string a = twinJson(kAcid, on), b = twinJson(kBreak, on), a2 = twinJson(kAcid, "\"seqon\":1,\"seq_length\":7,\"swing\":30,\"s03_note\":5");
      H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)a.data(), a.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)b.data(), b.size(), nullptr);
      quanta(20); H.poll();
      g_cnt = 0; g_have = false;
      H->play(playOpts(THUNDER_LIVE_NOW)); quanta(900); H.poll();                              // the start, the bind at row 0, the pattern
      H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)a2.data(), a2.size(), nullptr); quanta(400); H.poll();   // a parameter update (length 7, swing: a two-loop pattern)
      H->play(playOpts(THUNDER_LIVE_NOW)); quanta(900); H.poll();                              // PLAY on PLAY: the restart
      H->stop(THUNDER_LIVE_NOW); quanta(600); H.poll();
      H->play(playOpts(THUNDER_LIVE_NOW)); quanta(600); H.poll();                              // STOP then PLAY
      H->stop(THUNDER_LIVE_NOW); quanta(400); H.poll();
      const unsigned long n = g_cnt;
      CHECK(n == 0, "%lu allocator calls on the audio path over play / update / PLAY on PLAY / stop / play; first: %s", n, g_first);
    }
    // a pad bound late (its first note mid-song) under the guard: the catch-up
    { LivePool lp(SR); LivePadConfig c; cfgOf(kAcid, &c, on); lp.addPad(0, c); std::vector<float> L;
      g_cnt = 0; g_have = false;
      renderPool(lp, 6.0, L, [&](int64_t q0) { g_on = 0; if (q0 == 0) { g_on = 1; lp.seqGo(true, 0); g_on = 0; }
        if (q0 == 128 * 1500) lp.note(noteEv((double)q0 / SR + 0.01, 0, 1), 0, 120, nullptr);   // (booking is the control side's here: the pool's own note() allocates nothing either, but the guard is on render)
        if (q0 == 128 * 2000) { g_on = 1; lp.seqGo(false, (double)q0 / SR); lp.seqGo(true, (double)q0 / SR + 0.2); g_on = 0; }
        g_on = 1; });
      g_on = 0;
      CHECK(g_cnt == 0 && peak(L, 4.6, 6.0) > 1e-3, "late bind, catch-up, stop / start under the guard: %lu allocator calls (first: %s); it plays (%g)", g_cnt, g_first, peak(L, 4.6, 6.0));
    }
#else
    std::printf("live_psyn_seq: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  }
  std::printf("live_psyn_seq: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
