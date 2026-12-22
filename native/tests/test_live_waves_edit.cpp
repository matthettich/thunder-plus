#include <memory>
// n1/waves-live-edits (ctest `live_waves_edit`): …WAVES LIVE EDITS heard while playing (PARITY-AUDIT row 88; docs/port/WAVES-LIVE-NOTES.md "Live edits"). The page's WavesLiveProc applies the waves screen's {ed}
// in place; here:
//   (0) the cap (THUNDER_LIVE_CAP_WAVES_EDIT, bit 30) and the patch text the host keeps (live_waves_set_params: the page's wvLiveMod setP)
//   (1) a PARAMETER edit on a held note (LivePool::wavesParams): heard within one quantum of the runner's output; an edit to the value it already has changes NOTHING (bit for bit: in place, no reset)
//   (2) a STRUCTURAL edit (LivePool::wavesSwap): the new runner set swapped in at a quantum, the held note re-sounded on it; after the crossfade the output is the new patch's own note started at the swap
//       (the same samples as a pool that played the new patch from there); the crossfade is click-free (no sample step above the signals' own); the old set is let go when the fade ends
//   (3) the live host (thunder_live_waves_edit): param and structural edits while a song plays (applied, no rebuild, the old runners counted until collected), the refusals, a later pad_live of the edited voice
//       is a parameter update (the patch text the host keeps matches); a pool offered while playing is rebuilt from the edited patch
//   (4) NO ALLOCATION on the audio path for both kinds of edit, where glibc is used without a sanitizer
//   (5) macros M1: `batch` and `rename`. A batch of `param` / `params` entries only is a PARAMETER edit (in place: no doc read, no swap), bit for bit the same as one `params`; any other entry makes the whole batch one
//       structural edit; a rename is structural. Malformed and hostile batches are refused with nothing changed, or are no edit; the song plays on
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
#include "render/render_snap.h"
#include "seq/seq.h"
#include "waves/waves.h"
using namespace lt;

namespace {
std::string mod(const char* id, const char* type, const std::string& params = "{}") { return std::string("{\"id\":\"") + id + "\",\"type\":\"" + type + "\",\"params\":" + params + "}"; }
std::string cab(const char* a, const char* ap, const char* b, const char* bp) { return std::string("{\"from\":[\"") + a + "\",\"" + ap + "\"],\"to\":[\"" + b + "\",\"" + bp + "\"]}"; }
std::string patch(std::initializer_list<std::string> m, std::initializer_list<std::string> c) {
  std::string s = "{\"modules\":["; bool f = true; for (auto& x : m) { s += (f ? "" : ",") + x; f = false; } s += "],\"cables\":["; f = true; for (auto& x : c) { s += (f ? "" : ",") + x; f = false; } return s + "]}";
}
// the voice of test_live_waves (no random draw): VCO -> VCF -> VCA (ADSR) -> Out
const std::string kPlain = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("f", "vcf", "{\"cutoff\":0.5}"), mod("e", "adsr", "{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}"), mod("g", "vca"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("v", "out", "f", "in"), cab("f", "out", "g", "in"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in")});
// the same patch after a structural edit: the filter removed (and its cables), the oscillator straight into the VCA
const std::string kNoFilter = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("e", "adsr", "{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}"), mod("g", "vca"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in"), cab("v", "out", "g", "in")});

std::string voiceJson(const std::string& doc, double level = 0) {
  char b[200]; std::snprintf(b, sizeof b, "{\"engine\":\"wavesl\",\"level\":%g,\"tune\":0,\"drive\":0,\"wavesl\":{\"bus\":1,\"vel\":100},\"waves\":", level);
  return std::string(b) + doc + "}";
}
bool cfgOf(const std::string& j, LivePadConfig* c, uint64_t mask = 1) {
  thunder_render_live_params lp; std::memset(&lp, 0, sizeof lp); lp.size = sizeof lp; lp.track_mask = mask;
  return live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), &lp, c) == LiveCfgErr::Ok;
}
SeqEvent noteEv(double t, int track, double rate) { SeqEvent e; e.type = SEV_NOTE; e.t = t; e.track = track; e.pad = 0; e.rate = rate; e.gain = 1; e.pan = 128; e.vc = -1; e.vel = 1; e.poly = false; e.col = 0; return e; }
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
int64_t firstDiff(const std::vector<float>& a, const std::vector<float>& b) { for (size_t i = 0; i < a.size() && i < b.size(); i++) if (a[i] != b[i]) return (int64_t)i; return -1; }
double maxStep(const std::vector<float>& x, size_t a, size_t b) { double m = 0; for (size_t i = a + 1; i < b && i < x.size(); i++) m = std::max(m, std::fabs((double)x[i] - x[i - 1])); return m; }
WavesParamOp opOf(const LivePadConfig& c, const char* id, const char* name, double v) {
  WavesParamOp o; for (size_t i = 0; i < c.wavesIds.size(); i++) if (c.wavesIds[i] == id) o.mod = (int)i;
  if (o.mod >= 0) { const thunder::waves::WInfo* wi = thunder::waves::winfo(c.wavesTypes[(size_t)o.mod]); o.par = wi ? thunder::waves::wparam(*wi, name) : -1; }
  o.id = id; o.v = v; return o;
}
std::vector<std::unique_ptr<thunder::waves::WavesLive>> runnersOf(const std::string& doc, size_t n) {
  JsonDoc d; d.parse(doc); std::vector<std::unique_ptr<thunder::waves::WavesLive>> v;
  for (size_t i = 0; i < n; i++) { v.emplace_back(new thunder::waves::WavesLive(SR, kWavesVoices)); v.back()->engine().loadPatch(d.root()); }
  return v;
}
// the song of test_live_waves (6): two phrases of notes on pad 0 and 1
std::string songOf(int rows) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0,1]],\"chains\":[[[0,0]],[[1,0]]],\"plen\":[" + std::to_string(rows) + "," + std::to_string(rows) + "],\"insts\":[";
  for (int i = 0; i < 2; i++) { char b[80]; std::snprintf(b, sizeof b, "%s{\"pad\":%d,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}", i ? "," : "", i); s += b; }
  s += "],\"phrases\":[";
  for (int p = 0; p < 2; p++) { s += p ? ",[" : "["; for (int i = 0; i < rows; i++) { char b[120]; if (i % 2 == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,%d,-1,-1,-1,-1,-1,-1]", i ? "," : "", 48 + 5 * (i % 7) + p, 0); else std::snprintf(b, sizeof b, ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]"); s += b; } s += "]"; }
  return s + "]}"; }
int edit(Host& H, const std::string& ed, const std::string& doc = "") { return H->wavesEdit((const uint8_t*)ed.data(), ed.size(), doc.empty() ? nullptr : (const uint8_t*)doc.data(), doc.size()); }
}  // namespace

#define POOL(n) const std::unique_ptr<LivePool> n##_heap(new LivePool(SR)); LivePool& n = *n##_heap   // heap: a LivePool is ~125 KB and MSVC's main stack is 1 MB (live_waves had the same overflow)
int main() { setvbuf(stdout, nullptr, _IONBF, 0); std::printf("live_waves_edit: start\n");
  // ---- (0) the cap; the patch text the host keeps
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_WAVES_EDIT) != 0 && THUNDER_LIVE_CAP_WAVES_EDIT == (1u << 30), "CAP_WAVES_EDIT (bit 30) is set in every build");
  { std::string out;
    CHECK(live_waves_set_params(kPlain, {{"f", "cutoff", 0.25}, {"f", "res", 0.7}, {"g", "gain", 2}, {"zz", "x", 1}, {"f", "cutoff", 0.125}}, &out), "live_waves_set_params");
    JsonDoc d; CHECK(d.parse(out) && d.root().isObj(), "the edited patch parses");
    const Json M = d.root().arr("modules"); double cut = -1, res = -1, gain = -1, wave = -1; size_t n = M.size();
    for (size_t i = 0; i < n; i++) { const Json m = M.at(i); const Json P = m.obj("params"); if (m.str("id") == "f") { cut = P.num("cutoff", -1); res = P.num("res", -1); } if (m.str("id") == "g") gain = P.num("gain", -1); if (m.str("id") == "v") wave = P.num("wave", -1); }
    CHECK(n == 6 && cut == 0.125 && res == 0.7 && gain == 2 && wave == 1, "the values written in (the last of two for one name, a new name added), the rest untouched (%zu, %g %g %g %g)", n, cut, res, gain, wave);
    CHECK(d.root().arr("cables").size() == 6, "the cables kept");
    std::string same; live_waves_set_params(kPlain, {{"zz", "x", 1}}, &same); JsonDoc a; a.parse(kPlain); CHECK(same == json_write(a.root()), "no module of that id: the text unchanged (json_write's)"); }
  // macros M1: the `macro` key beside the flat modules (ids with a '/') is kept by both ways the host keeps a patch: read whole (live_waves_patch) and edited (live_waves_set_params). (That such a patch SOUNDS as on the web: ctest waves, macro/loops; chains_song, m/macro-loops)
  { std::string m = kPlain; for (size_t at; (at = m.find("\"f\"")) != std::string::npos;) m.replace(at, 3, "\"xA/c0\"");
    const std::string mac = "\"macro\":{\"v\":1,\"xv\":1,\"defs\":[{\"id\":\"d1\",\"name\":\"Tone\"}],\"inst\":[{\"id\":\"xA\",\"ref\":\"d1\"}],\"cables\":[]}"; m.pop_back(); m += "," + mac + "}";
    JsonDoc d; LivePadConfig c; std::string out; CHECK(d.parse(m) && live_waves_patch(d.root(), &c) == LiveCfgErr::Ok && c.wavesIds.size() == 6 && c.wavesDoc.find(mac) != std::string::npos, "a patch with a macro loads and keeps its `macro` key");
    CHECK(live_waves_set_params(c.wavesDoc, {{"xA/c0", "cutoff", 0.25}}, &out) && out.find(mac) != std::string::npos && out.find("\"cutoff\":0.25") != std::string::npos, "and so does a knob edit of a module inside it"); }

  // ---- (1) a parameter edit on a held note
  { LivePadConfig c; CHECK(cfgOf(voiceJson(kPlain), &c) && c.wavesIds.size() == 6, "config (%zu modules)", c.wavesIds.size());
    POOL(lp); POOL(lq); POOL(lr); lp.addPad(0, c); lq.addPad(0, c); lr.addPad(0, c);
    std::vector<float> a, b, x, y, u, w; const int64_t at = 128 * 150;
    auto notes = [&](LivePool& p, int64_t q0) { if (q0 == 0) { p.note(noteEv(0.01, 0, 1), 0, 120, nullptr); p.off(offEv(1.2, 0)); } };
    renderPool(lp, 1.5, a, b, [&](int64_t q0) { notes(lp, q0); });
    const WavesParamOp half = opOf(c, "g", "gain", 0.25), keep = opOf(c, "f", "cutoff", 0.5);
    CHECK(half.mod >= 0 && half.par == 0 && keep.mod >= 0 && keep.par == 0, "resolved against the module list (%d %d, %d %d)", half.mod, half.par, keep.mod, keep.par);
    renderPool(lq, 1.5, x, y, [&](int64_t q0) { notes(lq, q0); if (q0 == at) CHECK(lq.wavesParams(0, &half, 1, 77), "wavesParams"); });
    const int64_t fd = firstDiff(a, x);
    CHECK(fd >= at && fd < at + 2 * 128, "VCA gain 1 -> 0.25 on a held note: heard from sample %lld (the edit at %lld: within one quantum of the runner's output)", (long long)fd, (long long)at);
    CHECK(peak(x, (size_t)at + 1024, (size_t)at + 8192) < peak(a, (size_t)at + 1024, (size_t)at + 8192) * 0.3 && peak(x, (size_t)at + 1024, (size_t)at + 8192) > 1e-4, "quieter, and still sounding (no reset: %g vs %g)", peak(x, (size_t)at + 1024, (size_t)at + 8192), peak(a, (size_t)at + 1024, (size_t)at + 8192));
    renderPool(lr, 1.5, u, w, [&](int64_t q0) { notes(lr, q0); if (q0 == at) lr.wavesParams(0, &keep, 1, 77); });
    CHECK(firstDiff(a, u) < 0, "an edit to the value the module has: nothing changes, bit for bit (in place: no reset)");
    WavesParamOp wrong = half; wrong.id = "v";   // (the module at that index is another: the runner holds another patch)
    POOL(ls); ls.addPad(0, c); std::vector<float> s1, s2; renderPool(ls, 0.6, s1, s2, [&](int64_t q0) { notes(ls, q0); if (q0 == at) ls.wavesParams(0, &wrong, 1, 77); });
    CHECK(firstDiff(std::vector<float>(a.begin(), a.begin() + (long)s1.size()), s1) < 0, "an op whose id is not the module's at that index: nothing done");
    CHECK(!lq.wavesParams(5, &half, 1, 0), "no such pad: false"); }

  // ---- (2) a structural edit: the new runner set swapped in, the held note re-sounded, crossfaded
  { LivePadConfig c, cn; cfgOf(voiceJson(kPlain), &c); cfgOf(voiceJson(kNoFilter), &cn);
    const int64_t at = 128 * 150; const int fade = (int)std::ceil(kWavesSwapFadeS * SR);
    POOL(lp); POOL(lq); POOL(ln); lp.addPad(0, c); lq.addPad(0, c); ln.addPad(0, cn);
    std::vector<float> a, b, x, y, nL, nR;
    renderPool(lp, 1.5, a, b, [&](int64_t q0) { if (q0 == 0) { lp.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lp.off(offEv(1.2, 0)); } });
    std::vector<std::unique_ptr<thunder::waves::WavesLive>> set = runnersOf(kNoFilter, lq.wavesRunners(0));
    thunder::waves::WavesLive* first = set[0].get(); bool fadingAfter = false, fadingLater = true; int64_t endQ = -1;
    renderPool(lq, 1.5, x, y, [&](int64_t q0) {
      if (q0 == 0) { lq.note(noteEv(0.01, 0, 1), 0, 120, nullptr); lq.off(offEv(1.2, 0)); }
      if (q0 == at) CHECK(lq.wavesSwap(0, set.data(), set.size(), cn.wavesHash, fade), "wavesSwap");
      if (q0 == at + 128) { fadingAfter = lq.wavesFading(0); CHECK(!lq.wavesSwap(0, set.data(), set.size(), 0, fade), "a second swap while the first fades: refused"); }
      if (q0 > at && endQ < 0 && !lq.wavesFading(0)) endQ = q0;
      if (q0 == at + 128 * 10) fadingLater = lq.wavesFading(0); });
    CHECK(lq.debugWavesRunner(0, 0) == first && set[0].get() != first, "the runner swapped by pointer (the set now holds the old one)");
    CHECK(fadingAfter && !fadingLater && endQ > at && endQ <= at + 128 * 4, "the crossfade runs, then the old runner is let go (at quantum %lld, fade %d samples)", (long long)(endQ - at) / 128, fade);
    // the reference: the new patch's own note, started at the swap (a pool of the edited patch from there)
    renderPool(ln, 1.5, nL, nR, [&](int64_t q0) { if (q0 == at) { ln.note(noteEv((double)at / SR, 0, 1), 0, 120, nullptr); ln.off(offEv(1.2, 0)); } });
    CHECK(firstDiff(a, x) >= at && firstDiff(a, x) < at + 128, "nothing changes before the swap (first difference %lld)", (long long)firstDiff(a, x));
    // (the reference's note is booked in the quantum it falls in, inside the pool's run-ahead: it is heard kLiveLatency late (liveLate); the re-sounded one starts on the swap's own sample, so it is compared 127 on, up to the note-off: booked ahead, that one is on time in both)
    double md = 0; for (size_t i = (size_t)(at + fade); i < (size_t)(1.2 * SR) - 256; i++) md = std::max(md, std::fabs((double)x[i] - nL[i + thunder::waves::kLiveLatency]));
    CHECK(md < 1e-6 && peak(x, (size_t)at + fade, (size_t)at + 4800) > 1e-3, "after the crossfade: the edited patch's note, re-sounded from the swap's sample (max difference %g to the new patch's own note)", md);
  }
  // ---- (2b) click-free: a sine voice, a filter added under a held note: no sample step across the swap much above the two signals' own (the old voice, the new note's attack); a cut (a one-sample fade) is far above
  { const std::string sine = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":3}"), mod("e", "adsr", "{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}"), mod("g", "vca"), mod("o", "out")},
      {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("v", "out", "g", "in"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in")});
    const std::string sineF = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":3}"), mod("e", "adsr", "{\"a\":0.005,\"d\":0.2,\"s\":0.6,\"r\":0.2}"), mod("g", "vca"), mod("o", "out"), mod("f", "vcf", "{\"cutoff\":0.9}")},
      {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in"), cab("v", "out", "f", "in"), cab("f", "out", "g", "in")});
    LivePadConfig c, cn; cfgOf(voiceJson(sine), &c); cfgOf(voiceJson(sineF), &cn);
    const int64_t at = 128 * 150 + 128 * 7; const int fade = (int)std::ceil(kWavesSwapFadeS * SR);
    auto run = [&](int f, bool swap, std::vector<float>& L) { POOL(lp); lp.addPad(0, swap ? c : cn); std::vector<float> R; auto set = runnersOf(sineF, lp.wavesRunners(0));
      renderPool(lp, 0.8, L, R, [&](int64_t q0) { if (q0 == (swap ? 0 : at - 128)) lp.note(noteEv(swap ? 0.01 : (double)at / SR, 0, 2), 0, 120, nullptr); if (swap && q0 == at) lp.wavesSwap(0, set.data(), set.size(), cn.wavesHash, f); }); };
    std::vector<float> xf, cut, nw; run(fade, true, xf); run(1, true, cut); run(0, false, nw);
    const double own = std::max(maxStep(xf, (size_t)at - 2048, (size_t)at), maxStep(nw, (size_t)at, (size_t)at + 2048)), sw = maxStep(xf, (size_t)at - 2048, (size_t)at + 2048), sc = maxStep(cut, (size_t)at - 2048, (size_t)at + 2048);
    std::printf("live_waves_edit: the largest sample step across the swap: crossfaded %g, cut %g, the signals' own %g\n", sw, sc, own);
    CHECK(sw <= own * 2 && sc > sw * 4, "the crossfade is click-free: the largest step %g (the signals' own %g; a cut %g)", sw, own, sc);
    // a free runner (no note on it) is swapped too; a pad that is not waves, or another runner count: refused
    { LivePadConfig c4; cfgOf(voiceJson(kPlain), &c4, 0xF); POOL(l4); l4.addPad(0, c4); auto s4 = runnersOf(kNoFilter, 4), s3 = runnersOf(kNoFilter, 3);
      CHECK(l4.wavesRunners(0) == 4 && !l4.wavesSwap(0, s3.data(), 3, 1, fade) && l4.wavesSwap(0, s4.data(), 4, 1, fade) && !l4.wavesFading(0), "no lead bound: swapped, nothing fades; another count: refused"); } }

  // ---- (2c) Fable review 14 Dec (F4): a pool adopted DURING a structural edit's crossfade. The pool that was swapped becomes the tail and its lead still reads the old runners (the edit message's):
  //      the message must not come back (and the runners be freed by collect()) before that fade has ended.
  { const std::string text = songOf(16), j0 = voiceJson(kPlain);
    Host H(opts(0, 4096)); if (!H.h) return 1;
    CHECK(H.song(text) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0 && H->play(playOpts(0)) == 0, "F4: song, pad_live wavesl, play");
    int64_t fr = 0; std::vector<float> l0, r0;
    bool seen = false;
    for (int tries = 0; tries < 400 && !seen; tries++) {   // find a quantum in which the pad sounds (a lead is bound), then edit
      l0.clear(); r0.clear(); H.run(l0, r0, 128, 128, fr);
      if (tries < 40 || peak(l0) < 1e-3) continue;
      const uint32_t ap = H->wavesEditsAppliedForTest(), ad = H->liveAdoptedForTest();
      if (edit(H, "{\"op\":\"remove\",\"id\":\"f\"}", kNoFilter) != 0 || H->livePendingForTest()) { CHECK(false, "F4: the structural edit was taken without a rebuild"); break; }
      H.run(128, 128, fr);   // the swap: the lead starts its 5 ms crossfade (two quanta at 48 kHz)
      if (H->wavesEditsAppliedForTest() != ap + 1) { CHECK(false, "F4: the edit applied in one quantum"); break; }
      const std::string j2 = voiceJson(kNoFilter); thunder_render_live_params m; std::memset(&m, 0, sizeof m); m.size = sizeof m; m.track_mask = 0x3;
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j2.data(), j2.size(), &m) == 0 && H->livePendingForTest(), "F4: another mask: a pool offered inside the fade");
      { std::vector<float> a, b; H.run(a, b, 128, 128, fr); }   // the offer is adopted at the top of this quantum; the old pool (a note sounds) is the tail and still crossfades in it
      CHECK(H->liveAdoptedForTest() == ad + 1, "F4: the offer adopted in the fade's second quantum (%u)", H->liveAdoptedForTest());
      H->collect();
      CHECK(H->wavesInflightForTest() > 0, "F4: the old runners are still held while the tail's lead crossfades (before the fix they came back in this quantum and collect() freed them under the tail)");
      seen = true;
      H.run(2048, 128, fr); H->collect();
      CHECK(H->wavesInflightForTest() == 0, "F4: after the fade the old runners came back and were freed");
    }
    CHECK(seen, "F4: a sounding quantum was found");
  }
  // ---- (3) the live host
  { const std::string text = songOf(16), j0 = voiceJson(kPlain);
    const std::string pEd = "{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":0.25}", sEd = "{\"op\":\"remove\",\"id\":\"f\"}";
    { Host H(opts(0, 4096)); if (!H.h) return 1;
      CHECK(edit(H, pEd) == 0, "no waves live pad: 0, nothing done");
      CHECK(H.song(text) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0 && H->play(playOpts(0)) == 0, "song, pad_live wavesl, play");
      int64_t fr = 0; std::vector<float> l0, r0; H.run(l0, r0, (int64_t)(SR * 1), 480, fr);
      CHECK(H->liveAdoptedForTest() == 1 && peak(l0) > 1e-3, "plays live (peak %g)", peak(l0));
      CHECK(edit(H, "{\"op\":\"bogus\"}") == THUNDER_LIVE_E_ARG && edit(H, "[1]") == THUNDER_LIVE_E_ARG && edit(H, "{\"op\":\"params\"}") == THUNDER_LIVE_E_ARG && edit(H, sEd) == THUNDER_LIVE_E_ARG
            && edit(H, sEd, "{\"modules\":5}") == THUNDER_LIVE_E_ARG && H->wavesEdit(nullptr, 3, nullptr, 0) == THUNDER_LIVE_E_ARG, "refusals: another op, not an object, params without a list, a structural edit without the patch or with one the engine refuses, NULL");
      CHECK(edit(H, pEd) == 0 && !H->livePendingForTest(), "a param edit while playing: no rebuild");
      std::vector<float> l1, r1; H.run(l1, r1, 4800, 480, fr);
      CHECK(H->wavesEditsAppliedForTest() == 1, "applied at the next quantum (%u)", H->wavesEditsAppliedForTest());
      // the shell's later pad_live of the edited voice (the page's kit.waves after the edit): the same patch text, so only a parameter update (no rebuild)
      std::string edited; live_waves_set_params(kPlain, {{"g", "gain", 0.25}}, &edited); const std::string j1 = voiceJson(edited, -3);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j1.data(), j1.size(), nullptr) == 0 && !H->livePendingForTest(), "pad_live with the edited patch and another Level: a parameter update (the host's patch text matches)");
      H.run(1024, 128, fr); CHECK(H->liveParamsAppliedForTest() == 1, "the Level update applied (%u: the hash the edit gave the pad matches)", H->liveParamsAppliedForTest());
      CHECK(edit(H, sEd, kNoFilter) == 0 && !H->livePendingForTest() && H->wavesInflightForTest() > 0, "a structural edit while playing: no rebuild; the old runners counted (%llu bytes)", (unsigned long long)H->wavesInflightForTest());
      std::vector<float> l2, r2; H.run(l2, r2, (int64_t)(SR * 1), 128, fr);
      CHECK(H->wavesEditsAppliedForTest() == 2 && peak(l2) > 1e-3 && peak(l2) < 100, "applied, and the song plays on (peak %g)", peak(l2));
      H->collect(); CHECK(H->wavesInflightForTest() == 0, "the old runners came back and were freed (%llu)", (unsigned long long)H->wavesInflightForTest());
      const std::string j2 = voiceJson(kNoFilter, -3);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j2.data(), j2.size(), nullptr) == 0 && !H->livePendingForTest(), "pad_live of the voice with the edited patch: no rebuild");
      // a pool offered while playing (another mask: the rebuild path) is rebuilt from the edited patch
      thunder_render_live_params m; std::memset(&m, 0, sizeof m); m.size = sizeof m; m.track_mask = 0x3;
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j2.data(), j2.size(), &m) == 0 && H->livePendingForTest(), "another mask: a pool offered (heard after STOP)");
      CHECK(edit(H, "{\"op\":\"add\",\"id\":\"f\",\"type\":\"vcf\"}", kPlain) == 0 && H->livePendingForTest(), "a structural edit with a pool offered: accepted, the offer rebuilt");
      H->stop(THUNDER_LIVE_NOW); H.run((int64_t)(SR * 6), 480, fr); H->collect();
      CHECK(H->liveAdoptedForTest() == 2 && !H->livePendingForTest(), "the rebuilt pool adopted after STOP (%u)", H->liveAdoptedForTest());
      const std::string j3 = voiceJson(kPlain, -3);
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j3.data(), j3.size(), &m) == 0 && !H->livePendingForTest(), "and it holds the edited patch (the same voice again: no rebuild)"); }
    { thunder_live_opts o = opts(0, 4096); o.max_pad_bytes = 8u << 20; Host H(o); H.song(text);
      const std::string jh = voiceJson(kPlain); thunder_render_live_params m; std::memset(&m, 0, sizeof m); m.size = sizeof m; m.track_mask = 0xF;
      CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)jh.data(), jh.size(), &m) == 0, "pad_live on four tracks");
      const std::string heavy = patch({mod("h", "hostIn"), mod("v", "vco"), mod("s", "space"), mod("o", "out")}, {cab("h", "pitch", "v", "pitch"), cab("v", "out", "s", "in"), cab("s", "out", "o", "in")});
      CHECK(edit(H, "{\"op\":\"add\",\"id\":\"s\",\"type\":\"space\"}", heavy) == THUNDER_LIVE_E_LIMIT && H->wavesInflightForTest() == 0, "a structural edit over the budget: E_LIMIT, nothing changed"); }
  }

  // ---- (3b) a render from the live host after an edit (review of #980): the snapshot's voice holds the edited patch, and the voice's own values
  { const std::string text = songOf(16), j0 = voiceJson(kPlain, -3); Host H(opts(0, 4096)); if (!H.h) return 1;
    CHECK(H.song(text) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0, "(3b) song, pad_live");
    auto snap = [&](const std::string& doc, const char* what) {   // doc: the patch text the pad plays now
      std::shared_ptr<LiveRenderSnap> s; CHECK(H->renderSnap(&s) == 0 && s && s->live.size() == 1, "(3b) %s: a snapshot with the live pad", what); if (!s || s->live.size() != 1) return;
      LivePadConfig c, want; const std::string wj = voiceJson(doc, -3); const std::vector<uint8_t>& j = s->live[0].json;
      CHECK(live_pad_config(THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)wj.data(), wj.size(), nullptr, &want) == LiveCfgErr::Ok, "(3b) %s: the voice to compare with", what);
      CHECK(live_pad_config(THUNDER_RENDER_LIVE_WAVES, j.data(), j.size(), nullptr, &c) == LiveCfgErr::Ok && c.wavesDoc == want.wavesDoc && c.wl.level == want.wl.level && c.wl.bus == want.wl.bus && c.wl.vel == want.wl.vel, "(3b) %s: its voice is the edited one (%zu bytes)", what, j.size());
      char e[256] = ""; thunder_render_opts o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o; o.sample_rate = SR; thunder_render* r = render_from_snap(s, &o, e, sizeof e, nullptr);
      CHECK(r != nullptr, "(3b) %s: a renderer is made (%s)", what, e); if (r) thunder_render_free(r); };
    snap(kPlain, "no edit");
    std::string p1, p2; live_waves_set_params(kPlain, {{"g", "gain", 0.25}}, &p1); live_waves_set_params(kPlain, {{"g", "gain", 0.5}}, &p2);
    CHECK(edit(H, "{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":0.25}") == 0, "(3b) a param edit"); snap(p1, "a param edit");
    CHECK(edit(H, "{\"op\":\"batch\",\"list\":[{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":0.5}]}") == 0, "(3b) a batch"); snap(p2, "a batch of values");
    CHECK(edit(H, "{\"op\":\"remove\",\"id\":\"f\"}", kNoFilter) == 0, "(3b) a structural edit"); snap(kNoFilter, "a structural edit");
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0, "(3b) pad_live with the first voice's bytes"); snap(kPlain, "the first voice again: not taken as unchanged"); }

  // ---- (5) macros M1: batch and rename
  { const std::string text = songOf(16), j0 = voiceJson(kPlain);
    const std::string pBatch = "{\"op\":\"batch\",\"list\":[{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":0.9},{\"op\":\"params\",\"list\":[[\"f\",\"cutoff\",0.3],[\"g\",\"gain\",0.25]]},{\"op\":\"param\",\"id\":\"zz\",\"name\":\"x\",\"value\":1}]}";
    const std::string pFlat = "{\"op\":\"params\",\"list\":[[\"g\",\"gain\",0.9],[\"f\",\"cutoff\",0.3],[\"g\",\"gain\",0.25],[\"zz\",\"x\",1]]}";
    const std::string sBatch = "{\"op\":\"batch\",\"list\":[{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":1},{\"op\":\"remove\",\"id\":\"f\"},{\"op\":\"connect\",\"from\":[\"v\",\"out\"],\"to\":[\"g\",\"in\"]}]}";
    std::string renamed = kPlain; for (size_t at; (at = renamed.find("\"f\"")) != std::string::npos;) renamed.replace(at, 3, "\"xA/c0\"");
    const std::string ren = "{\"op\":\"rename\",\"from\":\"f\",\"to\":\"xA/c0\"}";
    auto play = [&](const std::string& ed, const std::string& doc, std::vector<float>& l, uint32_t wantApplied) {   // a second of song, the edit, a second more
      Host H(opts(0, 4096)); int64_t fr = 0; std::vector<float> r;
      CHECK(H.song(text) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0 && H->play(playOpts(0)) == 0, "(5) song, pad_live wavesl, play");
      H.run(l, r, (int64_t)SR, 128, fr); CHECK(edit(H, ed, doc) == 0 && !H->livePendingForTest(), "(5) taken, no rebuild: %.60s", ed.c_str());
      const unsigned long long inflight = (unsigned long long)H->wavesInflightForTest();
      H.run(l, r, (int64_t)SR, 128, fr); CHECK(H->wavesEditsAppliedForTest() == wantApplied, "(5) applied as one edit (%u)", H->wavesEditsAppliedForTest());
      return inflight; };
    std::vector<float> lb, lf, lr, l0, ls;
    CHECK(play(pBatch, "", lb, 1) == 0, "a batch of parameter entries needs no doc and makes no new runners");
    play(pFlat, "", lf, 1); CHECK(firstDiff(lb, lf) < 0 && lb.size() == lf.size() && peak(lb) > 1e-3, "it sounds bit for bit as the same values in one `params` (first difference %lld)", (long long)firstDiff(lb, lf));
    CHECK(play(pBatch, kNoFilter, l0, 1) == 0 && firstDiff(lb, l0) < 0, "the doc that comes with it (the page sends one with every batch) is not read: no swap");
    std::vector<float> ln; play("{\"op\":\"params\",\"list\":[]}", "", ln, 0); CHECK(firstDiff(ln, lb) >= (int64_t)SR - 128, "(and the batch is heard)");
    CHECK(play(sBatch, kNoFilter, ls, 1) > 0 && peak(ls) > 1e-3, "a batch with a structural entry: one swap of the runner set for all of it");
    std::vector<float> lo; play("{\"op\":\"remove\",\"id\":\"f\"}", kNoFilter, lo, 1); CHECK(firstDiff(ls, lo) < 0, "the same as the plain structural edit with that doc");
    CHECK(play(ren, renamed, lr, 1) > 0 && peak(lr) > 1e-3, "a rename (an id with a '/', as a macro's): structural, the song plays on");
    std::vector<float> same; play("{\"op\":\"text\",\"id\":\"h\",\"text\":\"\"}", kPlain, same, 1); CHECK(firstDiff(lr, same) < 0, "and the renamed patch sounds as the same patch under the old id");

    Host H(opts(0, 4096)); int64_t fr = 0; std::vector<float> l, r;
    CHECK(H.song(text) == 0 && H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0 && H->play(playOpts(0)) == 0, "(5) song, pad_live wavesl, play");
    H.run(l, r, 9600, 480, fr);
    for (const char* bad : {"{\"op\":\"batch\"}", "{\"op\":\"batch\",\"list\":5}", "{\"op\":\"batch\",\"list\":{\"0\":{\"op\":\"remove\",\"id\":\"f\"}}}", "{\"op\":\"batch\",\"list\":null}", "{\"op\":[\"batch\"],\"list\":[]}", "{\"op\":\"Batch\",\"list\":[]}",
                            "{\"op\":\"batch\",\"list\":[{\"op\":\"add\"", "{\"op\":\"rename\"}"})
      CHECK(edit(H, bad) == THUNDER_LIVE_E_ARG, "refused: %s", bad);
    for (const std::string& ed : {sBatch, ren}) for (const char* d : {"", "5", "[]", "{", "{\"modules\":5}"}) CHECK(edit(H, ed, d) == THUNDER_LIVE_E_ARG, "structural without a patch the engine takes (doc '%s'): refused", d);
    // no edit in it: entries that are not edits, ops a batch may not hold (as BATCH_OPS in waves-worklet.js), values that are not numbers
    for (const char* none : {"{\"op\":\"batch\",\"list\":[]}", "{\"op\":\"batch\",\"list\":[null,5,\"remove\",[],[[]],{},true,{\"op\":5},{\"op\":null},{\"op\":\"constructor\"},{\"op\":\"__proto__\"}]}",
                             "{\"op\":\"batch\",\"list\":[{\"op\":\"batch\",\"list\":[{\"op\":\"remove\",\"id\":\"f\"}]},{\"op\":\"patch\",\"patch\":{}},{\"op\":\"transport\",\"tempo\":1},{\"op\":\"noteOn\",\"p\":60}]}",
                             "{\"op\":\"batch\",\"list\":[{\"op\":\"params\"},{\"op\":\"params\",\"list\":7},{\"op\":\"params\",\"list\":[1,null,[],[\"g\"],[\"g\",\"gain\",\"1\"]]},{\"op\":\"param\",\"id\":5,\"name\":\"gain\",\"value\":1},{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":null}]}"})
      CHECK(edit(H, none) == 0 && edit(H, none, kNoFilter) == 0 && H->wavesInflightForTest() == 0, "no edit in it: 0, nothing done: %.70s", none);
    H.run(l, r, 4800, 480, fr); CHECK(H->wavesEditsAppliedForTest() == 0, "none of these reached the audio side (%u)", H->wavesEditsAppliedForTest());
    CHECK(H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j0.data(), j0.size(), nullptr) == 0 && !H->livePendingForTest(), "and the patch text the host keeps is the old one");
    // a SEND / RECEIVE label inside a batch is another cable set: structural, as alone
    CHECK(edit(H, "{\"op\":\"batch\",\"list\":[{\"op\":\"param\",\"id\":\"f\",\"name\":\"lab\",\"value\":2}]}") == THUNDER_LIVE_E_ARG, "`lab` in a batch needs the doc");
    // more parameter entries than one message holds: `params` is refused (as before); a batch has its doc, so it goes as a structural edit
    { std::string many; for (int i = 0; i <= THUNDER_LIVE_WAVES_EDIT_OPS; i++) many += std::string(i ? "," : "") + "[\"g\",\"gain\",1]";
      const std::string big = "{\"op\":\"params\",\"list\":[" + many + "]}", bigB = "{\"op\":\"batch\",\"list\":[" + big + "]}";
      CHECK(edit(H, big, kPlain) == THUNDER_LIVE_E_LIMIT && edit(H, bigB) == THUNDER_LIVE_E_ARG && edit(H, bigB, kPlain) == 0 && H->wavesInflightForTest() > 0, "past the entry limit: `params` E_LIMIT, a batch swaps the patch in"); }
    H.run(l, r, 9600, 480, fr); H->collect(); CHECK(H->wavesEditsAppliedForTest() == 1 && H->wavesInflightForTest() == 0 && peak(l) > 1e-3 && peak(l) < 100, "the song plays on (peak %g)", peak(l));
    // the shell's pad_live after a batch: the kit text is edited by the same reader (kitWithWavesEdit: test_android_live_engine), so the texts match and nothing is rebuilt
    std::string edited; live_waves_set_params(kPlain, {{"g", "gain", 0.25}, {"f", "cutoff", 0.3}}, &edited); const std::string j1 = voiceJson(edited);
    CHECK(edit(H, pBatch, "{\"modules\":[]}") == 0 && H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j1.data(), j1.size(), nullptr) == 0 && !H->livePendingForTest(), "pad_live with the batch's values written in: no rebuild"); }

  // ---- (4) the audio path allocates nothing
#ifdef ALLOC_AUDIT
  { Host H(opts(0, 4096)); H.song(songOf(16));
    static float L[128], R[128]; int64_t fr = 0;
    auto quanta = [&](int n) { for (int i = 0; i < n; i++) { g_on = 1; const int rc = H->process(L, R, 128, fr, 0); g_on = 0; if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; } };
    const std::string j = voiceJson(kPlain); thunder_render_live_params m; std::memset(&m, 0, sizeof m); m.size = sizeof m; m.track_mask = 0x3;
    H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), &m);
    quanta(20); H.poll();
    g_cnt = 0; g_have = false;
    H->play(playOpts(THUNDER_LIVE_NOW)); quanta(300); H.poll();
    for (int k = 0; k < 6; k++) { char e[160]; std::snprintf(e, sizeof e, "{\"op\":\"params\",\"list\":[[\"f\",\"cutoff\",%g],[\"g\",\"gain\",%g],[\"o\",\"slot\",1]]}", 0.2 + 0.1 * k, 1.0 - 0.1 * k); edit(H, e); quanta(40); H.poll(); }
    edit(H, "{\"op\":\"remove\",\"id\":\"f\"}", kNoFilter); quanta(200); H.poll();
    edit(H, "{\"op\":\"add\",\"id\":\"f\",\"type\":\"vcf\"}", kPlain); quanta(200); H.poll();
    edit(H, "{\"op\":\"batch\",\"list\":[{\"op\":\"param\",\"id\":\"g\",\"name\":\"gain\",\"value\":0.5},{\"op\":\"params\",\"list\":[[\"f\",\"cutoff\",0.4]]}]}", kPlain); quanta(40); H.poll();   // macros M1: a parameter batch, a structural batch, a rename
    edit(H, "{\"op\":\"batch\",\"list\":[{\"op\":\"remove\",\"id\":\"f\"}]}", kNoFilter); quanta(200); H.poll();
    edit(H, "{\"op\":\"rename\",\"from\":\"e\",\"to\":\"xA/e\"}", kPlain); quanta(200); H.poll();
    H->stop(THUNDER_LIVE_NOW); quanta(1500); H.poll();
    const unsigned long n = g_cnt; const thunder_live_stats s = stats(H.h);
    CHECK(H->wavesEditsAppliedForTest() == 11 && s.notes_live > 4, "six parameter edits, two structural edits, two batches and a rename applied inside the counted run (%u), live notes (%d)", H->wavesEditsAppliedForTest(), s.notes_live);
    CHECK(n == 0, "%lu allocator calls on the audio path; first: %s", n, g_first);
    H->collect(); CHECK(H->wavesInflightForTest() == 0, "the old sets freed on the control thread");
  }
#else
  std::printf("live_waves_edit: allocation part skipped (needs glibc without a sanitizer)\n");
#endif
  std::printf("live_waves_edit: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
