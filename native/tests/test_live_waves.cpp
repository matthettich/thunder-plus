// n1/waves-live (ctest `live_waves`): …WAVES LIVE (`wavesl`, the page's WavesLiveProc) as a live-host kind, THUNDER_RENDER_LIVE_WAVES (docs/port/WAVES-LIVE-NOTES.md).
//   (0) the caps (THUNDER_LIVE_CAP_WAVESL in every build) and live_pad_config's refusals (no patch, a refused patch, another engine)
//   (1) a mono note through the pool sounds on its own sample, and is BIT FOR BIT the U30 live runner's offline render of the same events (WavesLive::renderOffline); against the page's pad render
//       (waves_live_render: one note, the same patch) its loudness follows window by window (the oscillator's start phase is a random draw in both, from different generators, so not sample for sample)
//   (2) a poly track's chord takes three lanes of the one runner (polyPs), a mono note takes the track over; the VOL column is the velocity
//   (3) a parameter change (Level, Bus) on a held note is heard from its quantum (LivePool::setParams); another patch is refused there (the rebuild path)
//   (4) KN1-KN8 reach the patch's Knob modules (LivePool::knob, the sequencer's SEV_CHC)
//   (5) five tracks share the pad's four runners (the fifth note: noNode); a runner given back after its sleep is bound by another track
//   (6) the live host: thunder_live_pad_live kind 6 is adopted and plays a song's notes live; a Level change while playing is a parameter update, another patch the rebuild path; the budget; the offline renderer takes kind 6 too
//   (7) the memory: the runner's bytes (measured with the allocator) against the probe's estimate (LivePadConfig::wavesBytes); NO ALLOCATION on the audio path (adoption, notes, parameter updates, knobs, stop) where glibc is used without a sanitizer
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
#include <execinfo.h>
#include <dlfcn.h>
#endif

#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0; static thread_local char g_first[2048]; static thread_local bool g_have = false;
static thread_local int g_meas = 0; static thread_local size_t g_bytes = 0;   // (7): the bytes asked for while measuring
static void note(const char* w) { g_cnt++; if (!g_have) { g_have = true; void* bt[14]; int n = backtrace(bt, 14); char** sy = backtrace_symbols(bt, n); std::snprintf(g_first, sizeof g_first, "%s", w); for (int i = 2; i < n && std::strlen(g_first) < 1700; i++) { std::strcat(g_first, " <- "); std::strncat(g_first, sy[i], 110); } std::free(sy); } }
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_meas) g_bytes += n; if (g_on) { g_on = 0; note("malloc"); g_on = 1; } return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_meas) g_bytes += a * b; if (g_on) { g_on = 0; note("calloc"); g_on = 1; } return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_meas) g_bytes += n; if (g_on) { g_on = 0; note("realloc"); g_on = 1; } return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) { g_on = 0; note("free"); g_on = 1; } __libc_free(p); }
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) note("posix_memalign"); if (g_meas) g_bytes += n; g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) note("aligned_alloc"); if (g_meas) g_bytes += n; g_on = on; return f(a, n); }
void* memalign(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("memalign"); if (on) note("memalign"); if (g_meas) g_bytes += n; g_on = on; return f(a, n); } }
#endif

#include "live_common.h"
#include "engine/live_pool.h"
#include "render/live_cfg.h"
#include "seq/seq.h"
#include "waves/waves.h"
using namespace lt;

namespace {
// a LivePool is ~125 KB: the test keeps each on the heap (eleven of them in main's scopes overran MSVC's 1 MB main-thread stack: CI's Windows live_waves SegFault, nothing printed)
#define POOL(n) const std::unique_ptr<LivePool> n##_heap(new LivePool(SR)); LivePool& n = *n##_heap
std::string mod(const char* id, const char* type, const std::string& params = "{}") { return std::string("{\"id\":\"") + id + "\",\"type\":\"" + type + "\",\"params\":" + params + "}"; }
std::string cab(const char* a, const char* ap, const char* b, const char* bp) { return std::string("{\"from\":[\"") + a + "\",\"" + ap + "\"],\"to\":[\"" + b + "\",\"" + bp + "\"]}"; }
std::string patch(std::initializer_list<std::string> m, std::initializer_list<std::string> c) {
  std::string s = "{\"modules\":["; bool f = true; for (auto& x : m) { s += (f ? "" : ",") + x; f = false; } s += "],\"cables\":["; f = true; for (auto& x : c) { s += (f ? "" : ",") + x; f = false; } return s + "]}";
}
// a plain voice (no random draw): the oscillator through an envelope to Out (bus 1)
const std::string kPlain = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("f", "vcf", "{\"cutoff\":0.5}"), mod("e", "adsr", "{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}"), mod("g", "vca"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("v", "out", "f", "in"), cab("f", "out", "g", "in"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in")});
// the same voice, its level from Knob 1 (Value 0.2)
const std::string kKnobbed = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("k", "knob", "{\"n\":1,\"value\":0.2}"), mod("g", "vca"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("v", "out", "g", "in"), cab("k", "out", "g", "cv"), cab("g", "out", "o", "in")});
// heavier: a reverb and a delay after the voice (the budget's measurement)
const std::string kHeavy = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":0}"), mod("e", "adsr"), mod("g", "vca"), mod("d", "delay", "{\"time\":0.3,\"mix\":0.3}"), mod("r", "reverb"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("v", "out", "g", "in"), cab("e", "out", "g", "cv"), cab("g", "out", "d", "in"), cab("d", "out", "r", "in"), cab("r", "out", "o", "in"), cab("r", "outR", "o", "inR")});

// a patch of the heaviest effects (the budget's table)
const std::string kHuge = patch({mod("h", "hostIn"), mod("v", "vco"), mod("s", "space"), mod("c", "clouds"), mod("p", "plaits"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "pitch", "p", "pitch"), cab("v", "out", "s", "in"), cab("p", "out", "c", "in"), cab("s", "out", "o", "in"), cab("c", "out", "o", "inR")});

std::string voiceJson(const std::string& doc, double bus = 1, double level = 0, double vel = 100, double tune = 0) {
  char b[200]; std::snprintf(b, sizeof b, "{\"engine\":\"wavesl\",\"level\":%g,\"tune\":%g,\"drive\":0,\"wavesl\":{\"bus\":%g,\"vel\":%g},\"waves\":", level, tune, bus, vel);
  return std::string(b) + doc + "}";
}
bool cfgOf(const std::string& j, LivePadConfig* c, uint64_t mask = 1) {
  thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = mask;
  return live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), &lp, c) == LiveCfgErr::Ok;
}
SeqEvent noteEv(double t, int track, double rate, bool poly = false, int col = 0) { SeqEvent e; e.type = SEV_NOTE; e.t = t; e.track = track; e.pad = 0; e.rate = rate; e.gain = 1; e.pan = 128; e.vc = -1; e.vel = 1; e.poly = poly; e.col = col; return e; }
SeqEvent offEv(double t, int track) { SeqEvent o; o.type = SEV_OFF; o.t = t; o.track = track; return o; }

template <class F> void renderPool(LivePool& lp, double secs, std::vector<float>& L, std::vector<float>& R, F hook) {
  static std::vector<float> bl((size_t)kVoiceTracks * 128), br((size_t)kVoiceTracks * 128); float* inL[kVoiceTracks]; float* inR[kVoiceTracks];
  for (int t = 0; t < kVoiceTracks; t++) { inL[t] = bl.data() + (size_t)t * 128; inR[t] = br.data() + (size_t)t * 128; }
  const int64_t total = (int64_t)(secs * SR); L.assign((size_t)total, 0.f); R.assign((size_t)total, 0.f);
  for (int64_t q0 = 0; q0 < total; q0 += 128) {
    const int n = (int)std::min<int64_t>(128, total - q0);
    lp.setTime((double)q0 / SR); hook(q0);
    std::fill(bl.begin(), bl.end(), 0.f); std::fill(br.begin(), br.end(), 0.f);
    lp.render(inL, inR, n, q0);
    for (int t = 0; t < kVoiceTracks; t++) for (int i = 0; i < n; i++) { L[(size_t)(q0 + i)] += inL[t][i]; R[(size_t)(q0 + i)] += inR[t][i]; }
  }
}
double peak(const std::vector<float>& x, size_t a = 0, size_t b = (size_t)-1) { double p = 0; for (size_t i = a; i < x.size() && i < b; i++) { if (!std::isfinite(x[i])) return 1e9; p = std::max(p, (double)std::fabs(x[i])); } return p; }
size_t differ(const std::vector<float>& a, const std::vector<float>& b, size_t from = 0) { size_t d = 0; for (size_t i = from; i < a.size() && i < b.size(); i++) if (a[i] != b[i]) d++; return d; }
int64_t firstSound(const std::vector<float>& x) { for (size_t i = 0; i < x.size(); i++) if (x[i] != 0) return (int64_t)i; return -1; }
void oneNote(const std::string& doc, double on, double off, std::vector<float>& L, std::vector<float>& R, double secs, double level = 0, double bus = 1) {
  POOL(lp); LivePadConfig c; if (!cfgOf(voiceJson(doc, bus, level), &c) || !lp.addPad(0, c)) { L.clear(); R.clear(); return; }
  renderPool(lp, secs, L, R, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(on, 0, 1), 0, 120, nullptr); lp.off(offEv(off, 0)); } });
}
}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);   // unbuffered: a crash on CI still shows how far the test got
  std::printf("live_waves: start\n");
  using WLE = thunder::waves::LiveEvent; using thunder::waves::WavesLive; using thunder::waves::waves_live_pitch; using thunder::waves::WavesLiveRenderArgs; using thunder::waves::waves_live_render;
  // ---- (0) caps and arguments
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_WAVESL) != 0, "CAP_WAVESL is set in every build");
  { LivePadConfig c;
    const std::string noDoc = "{\"engine\":\"wavesl\",\"wavesl\":{\"bus\":1}}", bass = "{\"engine\":\"bass\",\"bass\":{},\"waves\":" + kPlain + "}", bad = voiceJson("{\"modules\":[null]}");
    CHECK(live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)noDoc.data(), noDoc.size(), nullptr, &c) == LiveCfgErr::Arg, "no patch: E_ARG (the pad keeps its rendered twin)");
    CHECK(live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)bass.data(), bass.size(), nullptr, &c) == LiveCfgErr::Arg, "another engine is not kind 6");
    CHECK(live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)bad.data(), bad.size(), nullptr, &c) == LiveCfgErr::Arg, "a patch the engine refuses: E_ARG");
    CHECK(cfgOf(voiceJson(kPlain, 3, -6, 90, 2), &c) && c.kind == LiveKind::Waves && c.wl.bus == 3 && c.wl.level == -6 && c.wl.vel == 90 && c.wl.tune == 2 && c.wavesBytes > 0 && !c.wavesDoc.empty(),
          "the voice's values and the patch (%zu bytes a runner)", c.wavesBytes);
    const std::string dflt = "{\"engine\":\"wavesl\",\"waves\":" + kPlain + "}";
    CHECK(live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)dflt.data(), dflt.size(), nullptr, &c) == LiveCfgErr::Ok && c.wl.bus == 1 && c.wl.vel == 100, "no wavesl object: bus 1, vel 100 (normX's defaults)"); }

  // ---- (1) one note: on its own sample; bit for bit the live runner's offline render; the page's pad render where comparable
  {
    const double on = 0.01, off = 0.01 + 256.0 * 128 / SR;   // (the off 256 blocks after the note: the pad render lets go at a block start)
    std::vector<float> L, R; oneNote(kPlain, on, off, L, R, 1.5);
    CHECK(!L.empty() && peak(L) > 1e-3 && peak(L) < 2, "a note sounds (peak %g)", L.empty() ? 0.0 : peak(L));
    const int64_t T = (int64_t)std::ceil(on * SR - 1e-9);
    CHECK(firstSound(L) >= T && firstSound(L) < T + 8, "it starts on its own sample (%lld, note at %lld)", (long long)firstSound(L), (long long)T);
    // the reference: the U30 runner, same patch, the events the pool posts (Level / Drive / Bus / the eight knobs at 0, the tempo and the note at T, the off)
    JsonDoc pd; pd.parse(kPlain); std::vector<WLE> ev;
    auto E = [&](WLE::Kind k, int64_t at, double a, double b = 0) { WLE e; e.kind = k; e.at = at; e.a = a; e.b = b; ev.push_back(e); };
    E(WLE::Patch, 0, 0); E(WLE::Level, 0, 0); E(WLE::Drive, 0, 0); E(WLE::Bus, 0, 1); for (int k = 1; k <= 8; k++) E(WLE::Knob, 0, k, -1);
    E(WLE::Tempo, T, 120); E(WLE::NoteOn, T, waves_live_pitch(0, 1), 100.0 / 127); E(WLE::NoteOff, (int64_t)std::ceil(off * SR - 1e-9), 0);
    std::vector<float> oL, oR; CHECK(WavesLive::renderOffline(SR, kWavesVoices, nullptr, ev, {pd.root()}, (int64_t)L.size(), oL, oR), "the runner's offline render");
    size_t bad = 0; double mx = 0; for (size_t i = 0; i < L.size(); i++) { const double d = std::max(std::fabs((double)L[i] - oL[i]), std::fabs((double)R[i] - oR[i])); if (d > 0) bad++; mx = std::max(mx, d); }
    CHECK(mx < 1e-7, "the pool's waves live note equals the U30 runner's offline render (%zu samples differ, max %g)", bad, mx);
    WavesLiveRenderArgs a; a.bus = 1; a.tune = 0; a.level = 0; a.drive = 0; a.vel = 100; a.hold = off - on; a.bpm = 120; a.sr = SR;
    const std::vector<float> pr = waves_live_render(pd.root(), a);
    double m2 = 0; size_t cmp = 0; for (size_t i = 0; i < pr.size() && (size_t)T + i < L.size(); i++) { const double x = ((double)L[(size_t)T + i] + R[(size_t)T + i]) * 0.5; if (std::fabs(x) < 0.8) { m2 = std::max(m2, std::fabs(x - pr[i])); cmp++; } }
    // the oscillator's start phase is a random draw (the page: Math.random in the live node, a seeded mulberry32 in the pad render), so the two are compared window by window: RMS over 1024 samples within 2 %
    double worst = 0; int wins = 0;
    for (size_t w0 = 0; w0 + 1024 <= pr.size() && (size_t)T + w0 + 1024 <= L.size(); w0 += 1024) {
      double a2 = 0, b2 = 0; for (size_t i = w0; i < w0 + 1024; i++) { const double x = ((double)L[(size_t)T + i] + R[(size_t)T + i]) * 0.5; a2 += x * x; b2 += (double)pr[i] * pr[i]; }
      const double ra = std::sqrt(a2 / 1024), rb = std::sqrt(b2 / 1024); if (rb < 1e-3) continue;
      worst = std::max(worst, std::fabs(ra - rb) / rb); wins++;
    }
    CHECK(pr.size() > 10000 && wins > 20 && worst < 0.02, "the page's pad render (waves_live_render) of the same note: window RMS within %.3f %% over %d windows", worst * 100, wins);
  }

  // ---- (2) poly lanes, mono takeover, velocity
  { POOL(lp); POOL(lq); LivePadConfig c; cfgOf(voiceJson(kPlain, 1, -18), &c); lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y;
    const double r[3] = {1, std::pow(2.0, 4.0 / 12), std::pow(2.0, 7.0 / 12)};
    renderPool(lp, 1.0, a, b, [&](int64_t q0) { if (q0 == 0) for (int k = 0; k < 3; k++) { bool pv = false; lp.note(noteEv(0.01, 0, r[k], true, k), 0, 120, nullptr, 0, &pv); CHECK(pv, "a poly note goes the polyPs way"); } });
    int lanes = 0; for (int j = 0; j < 4; j++) { LiveDebugNode d; if (lp.debugNode(0, 0, j, &d) && d.curLive && !d.curStop) lanes++; }
    CHECK(lanes == 3, "a three-note chord holds three lanes (%d)", lanes);
    renderPool(lq, 1.0, x, y, [&](int64_t q0) { if (q0 == 0) for (int k = 0; k < 3; k++) lq.note(noteEv(0.01, 0, r[k], false, k), 0, 120, nullptr); });
    int mono = 0; for (int j = 0; j < 4; j++) { LiveDebugNode d; if (lq.debugNode(0, 0, j, &d) && d.curLive && !d.curStop) mono++; }
    auto en = [](const std::vector<float>& v) { double e = 0; for (float f : v) e += (double)f * f; return e; };
    CHECK(mono == 1 && differ(a, x) > 1000 && en(a) > en(x) * 1.5, "the same notes on a mono track: one lane (%d), less energy than the chord (%g vs %g)", mono, en(x), en(a));
    POOL(lv); lv.addPad(0, c); std::vector<float> v1, v2;
    renderPool(lv, 0.5, v1, v2, [&](int64_t q0) { if (q0 == 0) { SeqEvent e = noteEv(0.01, 0, 1); e.vc = 64; lv.note(e, 0, 120, nullptr); } });
    std::vector<float> d1, d2; oneNote(kPlain, 0.01, 2, d1, d2, 0.5);
    CHECK(differ(v1, d1) > 1000, "the VOL column is the note's velocity (%zu samples differ from the pad's own)", differ(v1, d1)); }

  // ---- (3) parameters on a held note; another patch
  { POOL(lp); POOL(lq); LivePadConfig c, c2, c3, c4; cfgOf(voiceJson(kPlain), &c); cfgOf(voiceJson(kPlain, 1, -12), &c2); cfgOf(voiceJson(kPlain, 2), &c3); cfgOf(voiceJson(kKnobbed), &c4);
    lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y; const int64_t at = 128 * 150;
    renderPool(lp, 1.5, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(1.0, 0)); } });
    renderPool(lq, 1.5, x, y, [&](int64_t q0) { if (q0 == 0) { lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lq.off(offEv(1.0, 0)); } if (q0 == at) CHECK(lq.setParams(0, c2), "setParams Level"); });
    const size_t from = (size_t)at + 128 + 127;   // (posted at the next quantum's runner position: heard kLiveLatency later)
    CHECK(differ(a, x, 0) == differ(a, x, (size_t)at) && differ(a, x, from) > 1000 && peak(x, from, from + 4800) < peak(a, from, from + 4800) * 0.3, "Level -12 dB on a held note: heard from its quantum (%zu differ)", differ(a, x, from));
    CHECK(!lq.setParams(0, c4), "another patch: refused by setParams (the rebuild path)");
    POOL(lb); lb.addPad(0, c); std::vector<float> e1, e2;
    renderPool(lb, 1.5, e1, e2, [&](int64_t q0) { if (q0 == 0) { lb.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lb.off(offEv(1.0, 0)); } if (q0 == at) lb.setParams(0, c3); });
    CHECK(peak(e1, 0, (size_t)at) > 1e-3 && peak(e1, from + 128, (size_t)(1.0 * SR)) < 1e-9, "Bus 2 (the patch plays bus 1): silent from the change (%g)", peak(e1, from + 128, (size_t)(1.0 * SR))); }

  // ---- (4) KN1-KN8
  { POOL(lp); POOL(lq); LivePadConfig c; cfgOf(voiceJson(kKnobbed), &c); lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y; const int64_t at = 128 * 100;
    renderPool(lp, 1.0, a, b, [&](int64_t q0) { if (q0 == 0) lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); });
    renderPool(lq, 1.0, x, y, [&](int64_t q0) { if (q0 == 0) lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); if (q0 == at) lq.knob(0, 1, 1.0, (double)q0 / SR); });
    CHECK(differ(a, x, 0) == differ(a, x, (size_t)at) && peak(x, (size_t)at + 2000) > peak(a, (size_t)at + 2000) * 3, "KN1 = FF on a Knob (Value 0.2) driving the level: louder from its quantum (%g vs %g)", peak(x, (size_t)at + 2000), peak(a, (size_t)at + 2000));
    // a knob set before any runner is bound reaches the runner the note binds (the page's knSt for a node met later)
    POOL(lk); lk.addPad(0, c); std::vector<float> k1, k2;
    renderPool(lk, 1.0, k1, k2, [&](int64_t q0) { if (q0 == 0) lk.knob(0, 1, 1.0, 0); if (q0 == 128 * 20) lk.note(noteEv((double)q0 / SR, 0, 1), 0, 120, nullptr); });
    CHECK(peak(k1) > peak(a) * 3, "a knob set before the note: the bound runner has it (%g vs %g)", peak(k1), peak(a)); }

  // ---- (5) the shared runners
  { POOL(lp); LivePadConfig c; cfgOf(voiceJson(kPlain), &c, 0x7F); lp.addPad(0, c); std::vector<float> a, b; uint32_t nn1 = 0;
    renderPool(lp, 7.0, a, b, [&](int64_t q0) {
      if (q0 == 0) for (int t = 0; t < 5; t++) lp.note(noteEv(0.01, t, 1), 0, 120, nullptr);
      if (q0 == 128 * 100) { for (int t = 0; t < 5; t++) lp.off(offEv((double)q0 / SR, t)); nn1 = lp.stats().noNode; }
      if (q0 == 128 * 1500) { lp.note(noteEv((double)q0 / SR + 0.01, 6, 1), 0, 120, nullptr); lp.off(offEv((double)q0 / SR + 0.3, 6)); } });
    CHECK(nn1 == 1 && peak(a, 0, 128 * 100) > 1e-3, "five tracks at once: four runners play, the fifth note is counted noNode (%u)", nn1);
    CHECK(lp.stats().noNode == 1 && peak(a, 128 * 1500) > 1e-3, "a runner given back after its sleep is bound by another track (noNode %u, peak %g)", lp.stats().noNode, peak(a, 128 * 1500));
    CHECK(lp.idleNodes() > 0, "asleep, the leads are skipped (%u)", lp.idleNodes()); }

  // ---- (6) the live host
  {
    auto songOf = [](int rows) {
      std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0,1]],\"chains\":[[[0,0]],[[1,0]]],\"plen\":[" + std::to_string(rows) + "," + std::to_string(rows) + "],\"insts\":[";
      for (int i = 0; i < 2; i++) { char b[80]; std::snprintf(b, sizeof b, "%s{\"pad\":%d,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}", i ? "," : "", i); s += b; }
      s += "],\"phrases\":[";
      for (int p = 0; p < 2; p++) { s += p ? ",[" : "["; for (int i = 0; i < rows; i++) { char b[120]; if (i % 2 == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,%d,-1,-1,-1,-1,-1,-1]", i ? "," : "", 48 + 5 * (i % 7) + p, p); else std::snprintf(b, sizeof b, ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]"); s += b; } s += "]"; }
      return s + "]}"; };
    const std::string text = songOf(16), j0 = voiceJson(kPlain), j1 = voiceJson(kPlain, 1, -6), j2 = voiceJson(kKnobbed);
    { Host H(opts(0, 4096)); if (!H.h) return 1;
      CHECK(H.song(text) == 0, "song");
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0, "pad_live wavesl");
      CHECK(H->play(playOpts(0)) == 0, "play");
      std::vector<float> l, r; int64_t fr = 0; H.run(l, r, (int64_t)(SR * 2), 480, fr);
      const thunder_live_stats s = stats(H.h);
      CHECK(H->liveAdoptedForTest() == 1 && s.notes_live > 0 && peak(l) > 1e-3 && peak(l) < 100, "wavesl plays live in the host: adopted %u, %d live notes, peak %g", H->liveAdoptedForTest(), s.notes_live, peak(l));
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j1.data(), j1.size(), nullptr) == 0 && !H->livePendingForTest(), "Level while playing: a parameter update, no rebuild");
      H.run(1024, 128, fr); CHECK(H->liveParamsAppliedForTest() == 1, "applied (%u)", H->liveParamsAppliedForTest());
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j2.data(), j2.size(), nullptr) == 0 && H->livePendingForTest(), "another patch: the rebuild path (offered, heard after STOP)"); }
    { thunder_live_opts o = opts(0, 4096); o.max_pad_bytes = 1u << 20; Host H(o); H.song(text);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == THUNDER_LIVE_E_LIMIT, "on 33 tracks over 1 MiB: E_LIMIT"); }
    // the offline renderer takes kind 6 (the same config parse and pool): a song render with the wavesl pad sounds
    { thunder_render_opts ro; std::memset(&ro, 0, sizeof ro); ro.size = sizeof ro; ro.sample_rate = SR; char err[256] = {0};
      thunder_render* rr = thunder_render_create((const uint8_t*)text.data(), text.size(), &ro, err, sizeof err);
      CHECK(rr != nullptr, "render create: %s", err);
      if (rr) {
        CHECK(thunder_render_set_pad_live(rr, 0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0 && thunder_render_set_pad_route(rr, 0, THUNDER_RENDER_ROUTE_LIVE) == 0, "render: pad_live kind 6");
        std::vector<float> l((size_t)SR * 2), r(l.size()); const int64_t got = thunder_render_read(rr, l.data(), r.data(), (int64_t)l.size());
        CHECK(got > 0 && peak(l) > 1e-3 && peak(l) < 100, "the offline render plays the wavesl pad (peak %g)", peak(l));
        thunder_render_free(rr);
      } }
  }

  // ---- (7) memory and the audio path
#ifdef ALLOC_AUDIT
  for (const std::string* p : {&kPlain, &kKnobbed, &kHeavy, &kHuge}) {
    LivePadConfig c; if (!cfgOf(voiceJson(*p), &c)) { CHECK(false, "config"); continue; }
    JsonDoc d; d.parse(*p);
    g_bytes = 0; g_meas = 1; WavesLive* w = new WavesLive(SR, kWavesVoices); w->engine().loadPatch(d.root()); g_meas = 0;
    const size_t got = g_bytes + sizeof(WavesLive), est = c.wavesBytes;
    std::printf("live_waves: a runner holds %zu bytes (estimate %zu)\n", got, est);
    CHECK(est >= got && est < got * 4, "the estimate (%zu) is not below the runner's measured bytes (%zu), nor 4x over", est, got);
    delete w;
  }
  { Host H(opts(0, 4096)); H.song(R"({"v":6,"bpm":120,"lpb":4,"ntr":8,"song":[[0,1]],"chains":[[[0,0]],[[1,0]]],"plen":[32,32],"insts":[{"pad":0,"tsp":0,"slc":0,"sync":0,"mo":0},{"pad":1,"tsp":0,"slc":0,"sync":0,"mo":0}],"phrases":[[[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[55,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[60,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]],[[50,-1,-1,-1,-1,1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[57,-1,-1,-1,-1,1,-1,-1,-1,-1,-1,-1]]]})");
    static float L[128], R[128]; int64_t fr = 0;
    auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
    quanta(20); H.poll();
    g_cnt = 0; g_have = false;
    const std::string a = voiceJson(kKnobbed), b = voiceJson(kHeavy), a2 = voiceJson(kKnobbed, 1, -3), b2 = voiceJson(kHeavy, 1, 0, 80, 5);
    H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)a.data(), a.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)b.data(), b.size(), nullptr);
    quanta(4);
    H->play(playOpts(THUNDER_LIVE_NOW)); quanta(600); H.poll();
    H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)a2.data(), a2.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)b2.data(), b2.size(), nullptr);
    quanta(800); H.poll();
    H->stop(THUNDER_LIVE_NOW); quanta(2500); H.poll();
    const unsigned long n = g_cnt; const thunder_live_stats s = stats(H.h);
    CHECK(H->liveAdoptedForTest() == 1 && H->liveParamsAppliedForTest() == 2 && s.notes_live > 4, "an adoption, two parameter updates, live notes inside the counted run (%u, %u, %d)", H->liveAdoptedForTest(), H->liveParamsAppliedForTest(), s.notes_live);
    CHECK(n == 0, "%lu allocator calls on the audio path; first: %s", n, g_first);
  }
  { POOL(lp); LivePadConfig c; cfgOf(voiceJson(kKnobbed), &c, 0xF); lp.addPad(0, c); std::vector<float> a, b;
    a.reserve((size_t)SR * 6); b.reserve(a.capacity());
    g_cnt = 0; g_have = false;
    static std::vector<float> bl((size_t)kVoiceTracks * 128), br((size_t)kVoiceTracks * 128); float* inL[kVoiceTracks]; float* inR[kVoiceTracks];
    for (int t = 0; t < kVoiceTracks; t++) { inL[t] = bl.data() + (size_t)t * 128; inR[t] = br.data() + (size_t)t * 128; }
    for (int64_t q0 = 0; q0 < (int64_t)(SR * 6); q0 += 128) {
      g_on = 1; lp.setTime((double)q0 / SR); const double t = (double)q0 / SR;
      if (q0 % (128 * 40) == 0) for (int k = 0; k < 4; k++) lp.note(noteEv(t + 0.001 * k, k, 1 + 0.1 * k, k % 2 == 1, k), 0, 100 + q0 % 7, nullptr);
      if (q0 % (128 * 40) == 128 * 25) for (int k = 0; k < 4; k++) lp.off(offEv(t, k));
      if (q0 % (128 * 33) == 0) lp.knob(q0 % 4, 1 + (int)(q0 % 8), (q0 % 3) / 2.0, t);
      if (q0 == 128 * 900) lp.tempo(t, 90);
      if (q0 == 128 * 1200) lp.stopAll(t);
      lp.render(inL, inR, 128, q0); g_on = 0;
    }
    CHECK(g_cnt == 0, "the pool alone: %lu allocator calls (notes, poly lanes, knobs, tempo, stopAll, binds and give-backs); first: %s", g_cnt, g_first);
  }
#else
  std::printf("live_waves: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf("live_waves: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
