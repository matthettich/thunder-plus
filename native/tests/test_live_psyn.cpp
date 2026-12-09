// Step C (ctest `live_psyn`): the …pump synths' LIVE TWINS (pmonol ... pbreakl, THUNDER_RENDER_LIVE_PSYN) played by the live pool / the live host on the audio thread (docs/port/PUMP-SYNTHS-LIVE-NOTES.md).
//   (1) each of the 21 live twins makes a sound through the pool (a mono note on lane 0), and the instrument is the twin's: kits from note 48, BREAK's all-notes-off on the note-off
//   (2) the tempo reaches ZIP and BREAK (the rendered path's psyn_tempo): the same notes at 90 and 180 BPM differ; MONO (no tempo) is the same at both
//   (3) a parameter change (LivePool::setParams, the live host's n1/live-params message) is heard at once on a held note; the engine targets (SEV_ENG, cCut) reach MONO's cutoff
//   (4) a poly track's chord takes three lanes of the one instance (polyPs), a mono note takes the track over; five tracks at once share the pad's four instances (the fifth: noNode)
//   (5) the live host: thunder_live_pad_live kind 5 for every twin is adopted and plays a song's notes live; a parameter update while playing (PRISM's source too: warmed on the control thread first) applies without a rebuild;
//       a type change rebuilds; NO ALLOCATION on the audio path (adoption, notes, parameter updates, stop) where glibc is used without a sanitizer
//   (6) the caps: THUNDER_LIVE_CAP_PSYN is set exactly where pump is built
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
std::string twinJson(int type, const std::string& extra = "", double level = 0) {
  const PsynKind* K = psyn_kind(type); const std::string key = std::string(K->key) + "l";
  char b[96]; std::snprintf(b, sizeof b, "{\"engine\":\"%s\",\"level\":%g,\"tune\":0,\"drive\":0,\"", key.c_str(), level);
  return std::string(b) + key + "\":{" + extra + "}}";
}
bool cfgOf(int type, LivePadConfig* c, uint64_t mask = 1, const std::string& extra = "") {
  const std::string j = twinJson(type, extra);
  thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = mask;
  return live_pad_config(THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j.data(), j.size(), &lp, c) == LiveCfgErr::Ok;
}
SeqEvent noteEv(double t, int track, double rate, bool poly = false, int col = 0) { SeqEvent e; e.type = SEV_NOTE; e.t = t; e.track = track; e.pad = 0; e.rate = rate; e.gain = 1; e.pan = 128; e.vc = -1; e.vel = 1; e.poly = poly; e.col = col; return e; }
SeqEvent offEv(double t, int track) { SeqEvent o; o.type = SEV_OFF; o.t = t; o.track = track; return o; }

// renders the pool for `secs`, the per-track output summed into L / R (stereo); `hook(q0)` runs before each quantum (events, parameter changes)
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

// one mono note on track 0 (rate 1: the plugin's note 60, a kit's first drum at 48), held `hold` seconds
void oneNote(int type, double bpm, double hold, std::vector<float>& L, std::vector<float>& R, double secs = 1.5, const std::string& extra = "") {
  LivePool lp(SR); LivePadConfig c; if (!cfgOf(type, &c, 1, extra) || !lp.addPad(0, c)) { L.clear(); R.clear(); return; }
  renderPool(lp, secs, L, R, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, bpm, nullptr); lp.off(offEv(0.01 + hold, 0)); } });
}
}  // namespace

int main() {
  // (6) the caps
  CHECK(((thunder_live_caps() & THUNDER_LIVE_CAP_PSYN) != 0) == psyn_live_available(), "CAP_PSYN exactly where pump is built (%u, %d)", thunder_live_caps(), (int)psyn_live_available());
  if (!psyn_live_available()) {
    LivePadConfig c; CHECK(!cfgOf(0, &c), "no pump library: kind 5 is refused (the pad keeps its rendered twin)");
    std::printf("live_psyn: no pump library in this build: %d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
  }
  // ---- arguments: a rendered key is not a live twin; another engine is not a pump synth
  { LivePadConfig c; const char* r = "{\"engine\":\"pmono\",\"level\":0,\"tune\":0,\"drive\":0,\"pmono\":{}}"; const char* b = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{}}";
    CHECK(live_pad_config(THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)r, std::strlen(r), nullptr, &c) == LiveCfgErr::Arg, "pmono (rendered) is not kind 5");
    CHECK(live_pad_config(THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)b, std::strlen(b), nullptr, &c) == LiveCfgErr::Arg, "bass is not kind 5"); }

  // ---- (1) each of the 21 makes a sound, ends after its note-off, and is finite
  for (int t = 0; t < kPsynTypes; t++) {
    std::vector<float> L, R; oneNote(t, 120, 0.4, L, R, 3.0);
    CHECK(!L.empty(), "type %d (%s): the pad is made", t, psyn_kind(t)->key);
    if (L.empty()) continue;
    const double pk = std::max(peak(L), peak(R)), pkEarly = std::max(peak(L, 0, 480), peak(R, 0, 480));
    CHECK(pk > 1e-3 && pk < 100, "type %d (%sl) makes a sound: peak %g", t, psyn_kind(t)->key, pk);
    CHECK(pkEarly < 1e-6, "type %d: silent before its note at 10 ms (peak %g in the first 10 ms)", t, pkEarly);
  }
  // a kit's lane plays its drums from note 48 up the white keys: rate 2^(2/12) (D-4) is the second drum, not the first played higher
  { LivePool lp(SR); LivePadConfig c; CHECK(cfgOf(14, &c) && lp.addPad(0, c), "KIT live");
    std::vector<float> a, b, L2, R2;
    renderPool(lp, 1.0, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(0.2, 0)); } });
    LivePool lp2(SR); lp2.addPad(0, c);
    renderPool(lp2, 1.0, L2, R2, [&](int64_t q0) { if (q0 == 0) { lp2.note(noteEv(0.01, 0, std::pow(2.0, 2.0 / 12)), 0, 120, nullptr); lp2.off(offEv(0.2, 0)); } });
    CHECK(differ(a, L2) > 1000 && peak(L2) > 1e-3, "KIT: D-4 plays another drum (%zu samples differ, peak %g)", differ(a, L2), peak(L2)); }

  // ---- (2) tempo: ZIP and BREAK follow it, MONO does not care
  for (int t : {19, 20}) {
    const std::string ex = t == 19 ? "\"refresh\":2" : "";   // (ZIP's Refresh synced to the beat, as psyn-dump's bpm_pzip rows)
    std::vector<float> a, b, c, d; oneNote(t, 90, 1.0, a, b, 2.0, ex); oneNote(t, 180, 1.0, c, d, 2.0, ex);
    CHECK(differ(a, c) > 1000, "type %d follows the tempo: 90 and 180 BPM differ in %zu samples", t, differ(a, c));
  }
  { std::vector<float> a, b, c, d; oneNote(0, 90, 0.5, a, b); oneNote(0, 180, 0.5, c, d); CHECK(differ(a, c) == 0, "MONO ignores the tempo (%zu differ)", differ(a, c)); }
  // and a SEV_TEMPO while the note is held reaches ZIP
  { LivePool lp(SR), lq(SR); LivePadConfig c; cfgOf(19, &c, 1, "\"refresh\":2"); lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y;
    renderPool(lp, 2.0, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(1.5, 0)); } });
    renderPool(lq, 2.0, x, y, [&](int64_t q0) { if (q0 == 0) { lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lq.off(offEv(1.5, 0)); } if (q0 == 128 * 200) lq.tempo((double)q0 / SR, 200); });
    CHECK(differ(a, x, 0) > 1000 && differ(a, x, 0) == differ(a, x, 128 * 200), "a tempo change during a ZIP note is heard from its quantum on (%zu differ, %zu after)", differ(a, x, 0), differ(a, x, 128 * 200)); }

  // ---- (3) a parameter change on a held note is heard at once (MONO's cutoff), and the engine targets reach it
  { LivePool lp(SR), lq(SR); LivePadConfig c, c2; cfgOf(0, &c); cfgOf(0, &c2, 1, "\"cutoff\":300"); lp.addPad(0, c); lq.addPad(0, c);
    std::vector<float> a, b, x, y; const int64_t at = 128 * 150;
    renderPool(lp, 1.5, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(1.0, 0)); } });
    renderPool(lq, 1.5, x, y, [&](int64_t q0) { if (q0 == 0) { lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lq.off(offEv(1.0, 0)); } if (q0 == at) CHECK(lq.setParams(0, c2), "setParams MONO"); });
    CHECK(differ(a, x) == differ(a, x, (size_t)at) && differ(a, x, (size_t)at) > 1000, "MONO's cutoff changed while held: heard from the change on (%zu differ, %zu after it)", differ(a, x), differ(a, x, (size_t)at));
    LivePadConfig c3; cfgOf(1, &c3); CHECK(!lq.setParams(0, c3), "setParams with another instrument: refused (the rebuild path)");
    LivePool le(SR); le.addPad(0, c); std::vector<float> e1, e2;
    renderPool(le, 1.5, e1, e2, [&](int64_t q0) { if (q0 == 0) { le.note(noteEv(0.01, 0, 1), 0, 120, nullptr); le.off(offEv(1.0, 0)); }
      if (q0 == at) { SeqEvent g; g.type = SEV_ENG; g.t = (double)q0 / SR; g.track = 0; for (double& v : g.engC) v = -1; for (double& v : g.engO) v = 0; g.engC[0] = 20; le.eng(g); } });
    CHECK(differ(a, e1, (size_t)at) > 1000 && differ(a, e1) == differ(a, e1, (size_t)at), "a CUT command (engine target) on a held MONO note is heard from its quantum (%zu differ)", differ(a, e1, (size_t)at)); }

  // ---- (3b) the engine targets of ACID / MODAL / PRISM / VECTOR / ZIP live (build 787 TMAP rows): the command, sent before the note, changes the sound; ACID's DEC (no row) does nothing
  { struct Row { int type; int lane; double v; const char* what; const char* own; };   // own: the pad's own values (a time target needs one to scale from, as in the worklet)   // lane: engC index (0 cut, 1 res, 2 dec, 3 atk, 4 rel)
    const Row rows[] = {{13, 0, 20, "ACID CUT", ""}, {13, 1, 200, "ACID RES", ""}, {15, 2, 200, "MODAL DEC", "\"decay\":1"}, {15, 4, 200, "MODAL REL", "\"damp\":0.5"},
                        {17, 3, 250, "PRISM ATK", "\"attack\":10"}, {17, 2, 20, "PRISM DEC", "\"decay\":500,\"sustain\":30"},
                        {18, 0, 20, "VECTOR CUT", ""}, {18, 3, 250, "VECTOR ATK", "\"attack\":10"}, {19, 0, 20, "ZIP CUT", ""}, {19, 1, 200, "ZIP RES", ""}};
    for (const Row& r : rows) {
      LivePool lp(SR), lq(SR); LivePadConfig c; if (!cfgOf(r.type, &c, 1, std::string(r.type == 19 ? "\"refresh\":2" : "") + (r.type == 19 && *r.own ? "," : "") + r.own)) { CHECK(false, "%s: config", r.what); continue; }
      lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y;
      renderPool(lp, 1.5, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(1.0, 0)); } });
      renderPool(lq, 1.5, x, y, [&](int64_t q0) { if (q0 == 0) { SeqEvent g; g.type = SEV_ENG; g.t = 0; g.track = 0; for (double& v : g.engC) v = -1; for (double& v : g.engO) v = 0; g.engC[r.lane] = r.v; lq.eng(g);
        lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lq.off(offEv(1.0, 0)); } });
      CHECK(peak(x) > 1e-4 && peak(x) < 100 && differ(a, x) > 500, "%s reaches the live engine (%zu samples differ)", r.what, differ(a, x)); }
    LivePool lp(SR), lq(SR); LivePadConfig c; cfgOf(13, &c); lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y;
    renderPool(lp, 1.0, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(0.5, 0)); } });
    renderPool(lq, 1.0, x, y, [&](int64_t q0) { if (q0 == 0) { SeqEvent g; g.type = SEV_ENG; g.t = 0; g.track = 0; for (double& v : g.engC) v = -1; for (double& v : g.engO) v = 0; g.engC[2] = 200; lq.eng(g);
      lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lq.off(offEv(0.5, 0)); } });
    CHECK(differ(a, x) == 0, "ACID has no DEC target: the command changes nothing (%zu differ)", differ(a, x)); }

  // ---- (4) poly lanes and the shared instances
  { LivePool lp(SR), lq(SR); LivePadConfig c; cfgOf(1, &c); lp.addPad(0, c); lq.addPad(0, c); std::vector<float> a, b, x, y;
    const double r[3] = {1, std::pow(2.0, 4.0 / 12), std::pow(2.0, 7.0 / 12)};
    renderPool(lp, 1.5, a, b, [&](int64_t q0) { if (q0 == 0) for (int k = 0; k < 3; k++) { bool pv = false; lp.note(noteEv(0.01, 0, r[k], true, k), 0, 120, nullptr, 0, &pv); CHECK(pv, "a poly note goes the polyPs way (takes nothing over)"); } });
    int lanes = 0; for (int j = 0; j < 4; j++) { LiveDebugNode d; if (lp.debugNode(0, 0, j, &d) && d.curLive && !d.curStop) lanes++; }
    CHECK(lanes == 3, "a three-note chord on a poly track holds three lanes (%d)", lanes);
    renderPool(lq, 1.5, x, y, [&](int64_t q0) { if (q0 == 0) for (int k = 0; k < 3; k++) lq.note(noteEv(0.01, 0, r[k], false, k), 0, 120, nullptr); });
    int monoLanes = 0; for (int j = 0; j < 4; j++) { LiveDebugNode d; if (lq.debugNode(0, 0, j, &d) && d.curLive && !d.curStop) monoLanes++; }
    CHECK(monoLanes == 1 && differ(a, x) > 1000, "the same notes on a mono track: one lane (%d), another sound (%zu differ)", monoLanes, differ(a, x)); }
  { LivePool lp(SR); LivePadConfig c; cfgOf(0, &c, 0x7F); lp.addPad(0, c); std::vector<float> a, b; uint32_t nn1 = 0;
    renderPool(lp, 5.0, a, b, [&](int64_t q0) {
      if (q0 == 0) for (int t = 0; t < 5; t++) lp.note(noteEv(0.01, t, 1), 0, 120, nullptr);
      if (q0 == 128 * 100) { for (int t = 0; t < 5; t++) lp.off(offEv((double)q0 / SR, t)); nn1 = lp.stats().noNode; }
      if (q0 == 128 * 1100) { lp.note(noteEv((double)q0 / SR + 0.01, 6, 1), 0, 120, nullptr); lp.off(offEv((double)q0 / SR + 0.3, 6)); } });
    CHECK(nn1 == 1 && peak(a, 0, 128 * 100) > 1e-3, "five tracks at once on one pad: four instances play, the fifth note is counted noNode (%u)", nn1);
    // after the voices have ended and slept, the instances are free again: a sixth track plays
    CHECK(lp.stats().noNode == 1 && peak(a, 128 * 1100) > 1e-3, "an instance given back is bound by another track (noNode %u, peak %g)", lp.stats().noNode, peak(a, 128 * 1100)); }
  { size_t est = live_pad_bytes_estimate(THUNDER_RENDER_LIVE_PSYN, 0, 2); LivePool lp(SR); LivePadConfig c; cfgOf(2, &c, 0); lp.addPad(0, c);
    CHECK(lp.padBytes(0) <= est * 2 && lp.padBytes(0) * 2 >= est, "COIL on 33 tracks: the estimate %zu and the pool's count %zu agree within 2x", est, lp.padBytes(0));
    CHECK(est < (size_t)40 << 20, "COIL on 33 tracks stays under 40 MB (%zu)", est); }

  // ---- (5) the live host
  {
    // tracks 0 and 1 play pad 0 and pad 1 (notes on even rows, offs on row 7)
    auto songOf = [](int rows) {
      std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0,1]],\"chains\":[[[0,0]],[[1,0]]],\"plen\":[" + std::to_string(rows) + "," + std::to_string(rows) + "],\"insts\":[";
      for (int i = 0; i < 2; i++) { char b[80]; std::snprintf(b, sizeof b, "%s{\"pad\":%d,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}", i ? "," : "", i); s += b; }
      s += "],\"phrases\":[";
      for (int p = 0; p < 2; p++) { s += p ? ",[" : "["; for (int i = 0; i < rows; i++) { char b[120]; if (i % 2 == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,%d,-1,-1,-1,-1,-1,-1]", i ? "," : "", 48 + 5 * (i % 7) + p, p); else std::snprintf(b, sizeof b, ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]"); s += b; } s += "]"; }
      return s + "]}"; };
    const std::string text = songOf(16);
    for (int t = 0; t < kPsynTypes; t++) {
      Host H(opts(0, 4096)); if (!H.h) return 1;
      CHECK(H.song(text) == 0, "song");
      const std::string j = twinJson(t);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j.data(), j.size(), nullptr) == 0, "pad_live %sl", psyn_kind(t)->key);
      CHECK(H->play(playOpts(0)) == 0, "play");
      std::vector<float> l, r; int64_t fr = 0; H.run(l, r, (int64_t)(SR * 2), 480, fr);
      const thunder_live_stats s = stats(H.h);
      CHECK(H->liveAdoptedForTest() == 1 && s.notes_live > 0 && peak(l) > 1e-3 && peak(l) < 100, "%sl plays live in the host: adopted %u, %d live notes, peak %g", psyn_kind(t)->key, H->liveAdoptedForTest(), s.notes_live, peak(l));
    }
    // parameter updates while playing: no rebuild, applied; PRISM's source moved (warmed on this thread before the message); another instrument: the rebuild path
    { Host H(opts(0, 4096)); H.song(text);
      const std::string j0 = twinJson(17), j1 = twinJson(17, "\"source_a\":5,\"source_b\":7");
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0, "PRISM live");
      H->play(playOpts(0)); int64_t fr = 0; H.run((int64_t)SR, 128, fr);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j1.data(), j1.size(), nullptr) == 0 && !H->livePendingForTest(), "PRISM: another source while playing: a parameter update, no rebuild");
      H.run(1024, 128, fr); CHECK(H->liveParamsAppliedForTest() == 1, "applied (%u)", H->liveParamsAppliedForTest());
      const std::string j2 = twinJson(18);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j2.data(), j2.size(), nullptr) == 0 && H->livePendingForTest(), "another instrument: the rebuild path (offered, heard after STOP)"); }
    // the budget: a phone's 128 MiB holds a COIL live pad on every track; 8 MiB does not
    { thunder_live_opts o = opts(0, 4096); o.max_pad_bytes = 8u << 20; Host H(o); H.song(text); const std::string j = twinJson(2);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j.data(), j.size(), nullptr) == THUNDER_LIVE_E_LIMIT, "COIL on 33 tracks over 8 MiB: E_LIMIT");
      thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = 1;
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)j.data(), j.size(), &lp) == 0, "COIL on one track fits 8 MiB"); }
#ifdef ALLOC_AUDIT
    { Host H(opts(0, 4096)); H.song(songOf(32));
      static float L[128], R[128]; int64_t fr = 0;
      auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
      quanta(20); H.poll();
      g_cnt = 0; g_have = false;
      const std::string a = twinJson(17), b = twinJson(20), a2 = twinJson(17, "\"source_a\":3"), b2 = twinJson(20, "\"source\":4,\"tone\":20");
      H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)a.data(), a.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)b.data(), b.size(), nullptr);
      quanta(4);
      H->play(playOpts(THUNDER_LIVE_NOW)); quanta(600); H.poll();
      H->padLive(0, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)a2.data(), a2.size(), nullptr); H->padLive(1, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)b2.data(), b2.size(), nullptr);   // PRISM / BREAK: new sources, warmed here
      quanta(800); H.poll();
      const std::string m = twinJson(0); H->padLive(2, THUNDER_RENDER_LIVE_PSYN, (const uint8_t*)m.data(), m.size(), nullptr);
      H->stop(THUNDER_LIVE_NOW); quanta(2500); H.poll();
      const unsigned long n = g_cnt; const thunder_live_stats s = stats(H.h);
      CHECK(H->liveAdoptedForTest() == 2 && H->liveParamsAppliedForTest() == 2 && s.notes_live > 10, "two adoptions, two parameter updates, live notes inside the counted run (%u, %u, %d)", H->liveAdoptedForTest(), H->liveParamsAppliedForTest(), s.notes_live);
      CHECK(n == 0, "%lu allocator calls on the audio path; first: %s", n, g_first);
    }
#else
    std::printf("live_psyn: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  }
  std::printf("live_psyn: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
