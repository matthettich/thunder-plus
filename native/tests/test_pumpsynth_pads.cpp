// U33 wiring: the …pump synths as PADS of a song (XKind::Psyn in xeng_voice.cpp): a pad's voice JSON, written the way the PAGE writes it (index.html: the voice's engine key, its level / tune / drive / len,
// and the plugin's values under the engine's own key with the page's names: psyn_pad_key = pump-synth-engine.js `al`; vel and kd), through xeng_voice_from_json + xeng_render_bound + xeng_render_voice,
// against xeng_psyn called directly with the PsynPad the JS would build (PsynCore.render's P: xParams(V) = normX(pad's values) + the voice's tune / drive / level). Bit-exact: the same code path with the same numbers,
// so the web parity of xeng_psyn itself (test_pumpsynth: goldens of tools/psyn-dump.mjs) carries over. Also: all 42 keys (21 rendered + 21 live twins) are voices, a live twin renders as its twin, a pad effect reaches a
// rendered synth and NOT a live twin (engFx), FREEZE's File is the pad's frzL layer sample, a voice without len plays the instrument's own, and a rate pump refuses is refused (never silence).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "engine/xeng.h"
#include "rt/json.h"

using namespace thunder;
static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

static std::string num(double d) { char b[40]; std::snprintf(b, sizeof b, "%.17g", d); return b; }

struct Spec {
  std::string key; double level = 0, tune = 0, drive = 0, len = -1, hold = 0, bpm = 120, vel = -1, kd = -1, sr = 24000;
  int seed = 1; std::string fxJson = "[]"; bool file = false; std::string extra;
};
// the plugin's values the test sets: every 4th parameter (not an output) moved a third of the way from its default towards its maximum, the one in between a quarter towards its minimum (rounded where the plugin's is an int / bool)
static void valuesOf(int type, int seed, std::vector<double>* v, std::vector<bool>* set) {
  const int n = psyn_param_count(type); v->assign(n, std::nan("")); set->assign(n, false);
  for (int i = 0; i < n; i++) {
    const PsynParamInfo* p = psyn_param(type, i); if (p->flags & kPsynFlagOutput) continue;
    if ((i + seed) % 4 != 0 && (i + seed) % 4 != 2) continue;
    double x = ((i + seed) % 4 == 0) ? p->def + (p->mx - p->def) / 3.0 : p->def - (p->def - p->mn) / 4.0;
    if (p->flags & (kPsynFlagInt | kPsynFlagBool)) x = std::floor(x + 0.5);
    (*v)[i] = (double)(float)x; (*set)[i] = true;
  }
}
static std::vector<float> sampleOf() { std::vector<float> s(4000); for (size_t i = 0; i < s.size(); i++) s[i] = (float)(0.5 * std::sin(0.05 * (double)i) * (1.0 - (double)i / 4000.0)); return s; }

static std::string voiceJson(const Spec& S, const PsynKind* K) {
  std::vector<double> v; std::vector<bool> set; valuesOf(K->type, S.seed, &v, &set);
  std::string j = "{\"engine\":\"" + S.key + "\",\"name\":\"pad\",\"level\":" + num(S.level) + ",\"tune\":" + num(S.tune) + ",\"drive\":" + num(S.drive);
  if (S.len >= 0) j += ",\"len\":" + num(S.len);
  j += ",\"tail\":1.5,\"fx\":" + S.fxJson + ",\"layers\":[";
  if (S.file) { j += "{\"on\":false,\"type\":\"sine\"},{\"on\":false,\"type\":\"sample\",\"sample\":{\"sr\":22050,\"data\":["; const std::vector<float> s = sampleOf(); for (size_t i = 0; i < s.size(); i++) j += (i ? "," : "") + num(s[i]); j += "]}}"; }
  j += "]"; if (S.file) j += ",\"frzL\":1";
  j += ",\"" + S.key + "\":{";
  bool first = true; auto add = [&](const std::string& k, double d) { j += (first ? "" : ",") + std::string("\"") + k + "\":" + num(d); first = false; };
  for (int i = 0; i < (int)v.size(); i++) if (set[i]) add(psyn_pad_key(psyn_param(K->type, i)->sym), v[i]);
  if (S.vel >= 0) add("vel", S.vel);
  if (S.kd >= 0) add("kd", S.kd);
  j += "}" + S.extra + "}";
  return j;
}
// PsynCore.render's P by hand, from the same numbers
static PsynPad padOf(const Spec& S, const PsynKind* K) {
  PsynPad P; P.type = K->type; std::vector<double> v; std::vector<bool> set; valuesOf(K->type, S.seed, &v, &set);
  for (int i = 0; i < (int)v.size(); i++) if (set[i]) P.v[i] = v[i];
  if (S.vel >= 0) P.vel = S.vel;
  if (S.kd >= 0) P.kd = S.kd;
  P.tune = S.tune; P.drive = S.drive; P.level = S.level; return P;
}

struct Out { bool parsed = false; int st = 99; size_t bound = 0, n = 0; std::vector<float> d; XKind kind = XKind::None; bool live = false; };
static Out viaVoice(const std::string& json, const Spec& S) {
  Out o; JsonDoc doc; if (!doc.parse(json)) return o;
  auto V = std::make_unique<XengVoice>();
  o.parsed = xeng_voice_from_json(*V, doc.root(), doc.root().arr("fx")); o.kind = V->kind; o.live = V->psynLive; if (!o.parsed) return o;
  EngRenderOpts r; r.sr = S.sr; r.hold = S.hold; r.bpm = S.bpm;
  o.bound = xeng_render_bound(*V, r); if (!o.bound) { o.st = kEngUnsupported; return o; }
  o.d.assign(o.bound, -777.f); o.st = xeng_render_voice(*V, r, o.d.data(), o.d.size(), &o.n);
  return o;
}
static std::vector<float> direct(const Spec& S, const PsynKind* K, bool withFile) {
  const PsynPad P = padOf(S, K); const std::vector<float> smp = sampleOf(); PsynFile F; F.data = smp.data(); F.len = (double)smp.size(); F.sr = 22050;
  const double vlen = S.len >= 0 ? S.len : 0;
  const size_t need = xeng_psyn(P, S.sr, S.hold, vlen, S.bpm, withFile ? &F : nullptr, nullptr, 0);
  std::vector<float> w(need ? need : 1); const size_t n = xeng_psyn(P, S.sr, S.hold, vlen, S.bpm, withFile ? &F : nullptr, w.data(), w.size()); w.resize(n); return w;
}
static bool same(const std::vector<float>& a, const float* b, size_t n) { if (a.size() != n) return false; for (size_t i = 0; i < n; i++) if (std::memcmp(&a[i], &b[i], 4) != 0 && !(a[i] == b[i])) return false; return true; }
static bool sameOut(const Out& a, const Out& b) { return a.n == b.n && a.n > 0 && std::memcmp(a.d.data(), b.d.data(), a.n * 4) == 0; }

static void exactCase(const char* what, Spec S, const char* twinOf = nullptr) {
  bool live = false; const PsynKind* K = psyn_kind_of_key(S.key.c_str(), S.key.size(), &live);
  CHECK(K != nullptr, "%s: %s is not a pump key", what, S.key.c_str()); if (!K) return;
  const Out o = viaVoice(voiceJson(S, K), S);
  CHECK(o.parsed && o.kind == XKind::Psyn && o.live == live, "%s: parsed %d kind %d live %d (want %d)", what, (int)o.parsed, (int)o.kind, (int)o.live, (int)live);
  CHECK(o.st == kEngOk && o.n > 1 && o.n <= o.bound, "%s: status %d, %zu samples, bound %zu", what, o.st, o.n, o.bound); if (o.st != kEngOk) return;
  const std::vector<float> ref = direct(S, K, S.file);
  const bool eq = same(ref, o.d.data(), o.n);
  double pk = 0; for (size_t i = 0; i < o.n; i++) pk = std::fmax(pk, std::fabs((double)o.d[i]));
  CHECK(eq && pk > 1e-4, "%s: the pad render is %zu samples (peak %.4g), xeng_psyn direct %zu: %s", what, o.n, pk, ref.size(), eq ? "equal but silent" : "DIFFERENT");
  std::printf("  %-34s %-9s %7zu samples (bound %zu), peak %.3f  %s\n", what, S.key.c_str(), o.n, o.bound, pk, eq ? "bit-exact against xeng_psyn" : "DIFFERENT");
  if (twinOf) {   // a live twin is its twin: the same values under the twin's key give the same sound
    Spec T = S; T.key = twinOf; const Out t = viaVoice(voiceJson(T, psyn_kind_by_key(twinOf)), T);
    CHECK(t.st == kEngOk && sameOut(t, o), "%s: %s renders as %s: %zu vs %zu samples", what, S.key.c_str(), twinOf, o.n, t.n);
  }
}

int main() {
#ifndef THUNDER_HAVE_PUMP
  std::printf("pumpsynth_pads: not run on this platform: no pump library (it is not built here)\n");
  return 77;
#endif
  std::printf("pumpsynth_pads: a pad's voice JSON (as the page writes it) through xeng_voice_from_json / xeng_render_voice against xeng_psyn direct\n");
  { Spec s; s.key = "pmono"; s.len = 0.3; s.tune = 3.4; s.level = -2; s.drive = 0.2; s.vel = 90; exactCase("MONO: tune 3.4, level, drive, Hit", s); }
  { Spec s; s.key = "ppoly"; s.len = 0.3; s.tune = -2; s.seed = 2; exactCase("POLY: trim 1.5, tune -2", s); }
  { Spec s; s.key = "pcoil"; s.len = 0.25; s.seed = 3; s.vel = 120; exactCase("COIL: Hit 120", s); }
  { Spec s; s.key = "porbit"; s.len = 0.25; s.seed = 1; s.hold = 0.2; exactCase("ORBIT: hold 0.2 from the song step", s); }
  { Spec s; s.key = "pmonol"; s.len = 0.3; s.tune = 3.4; s.level = -2; s.drive = 0.2; s.vel = 90; exactCase("MONO live: renders as MONO", s, "pmono"); }
  { Spec s; s.key = "ppolyl"; s.len = 0.3; s.seed = 2; exactCase("POLY live: renders as POLY", s, "ppoly"); }
  { Spec s; s.key = "pstrike"; s.len = 0.3; s.kd = 3; s.vel = 70; s.tune = 1.5; exactCase("STRIKE kit: Drum 3 (tune as rate)", s); }
  { Spec s; s.key = "pwob"; s.len = 0.3; s.bpm = 90; s.seed = 2; exactCase("WOB: the song's tempo 90", s); }
  { Spec s; s.key = "pwobl"; s.len = 0.3; s.bpm = 90; s.seed = 2; exactCase("WOB live: the song's tempo 90", s, "pwob"); }
  { Spec s; s.key = "pfreeze"; s.len = 0.3; s.file = true; exactCase("FREEZE: File = layer frzL's sample", s); }
  { Spec s; s.key = "pfreezel"; s.len = 0.3; s.file = true; exactCase("FREEZE live: File = layer frzL's sample", s, "pfreeze"); }
  // PUMP-SYNTHS-8: the eight added instruments as pads
  { Spec s; s.key = "pacid"; s.len = 0.3; s.tune = -5; s.seed = 2; exactCase("ACID: its sequencer held off (FIXED)", s); }
  { Spec s; s.key = "pkit"; s.len = 0.3; s.kd = 5; s.vel = 80; s.tune = 0.6; exactCase("KIT kit: Drum 5 (tune as rate)", s); }
  { Spec s; s.key = "pbreak"; s.len = 0.3; s.kd = 11; s.bpm = 140; exactCase("BREAK: Slice 12, tempo 140, CC 123", s); }
  { Spec s; s.key = "pbreakl"; s.len = 0.3; s.kd = 2; s.bpm = 95; exactCase("BREAK live: renders as BREAK", s, "pbreak"); }
  { Spec s; s.key = "pprism"; s.len = 0.3; s.seed = 3; exactCase("PRISM: built-in sources warmed in make()", s); }
  { Spec s; s.key = "pzip"; s.len = 0.3; s.bpm = 100; exactCase("ZIP: the song's tempo 100", s); }
  { Spec s; s.key = "pmono"; exactCase("MONO: no len in the voice (K.len 2 s)", s); }
  { Spec s; s.key = "pmono"; s.len = 5; s.hold = 0.15; exactCase("MONO: hold beats V.len", s); }

  // every key of the page's XENG (21 rendered + 21 live twins): a voice, the right kind, a sound (not the zero sample), refused only where stated
  { int n = 0, live = 0; static const char* const rendered[] = {"pmono", "ppoly", "pcoil", "porbit", "pfold", "pgloss", "ptract", "pstrike", "pboing", "px0x", "plife", "pfreeze", "pwob",
      "pacid", "pkit", "pmodal", "pphase", "pprism", "pvector", "pzip", "pbreak"};
    for (const char* r : rendered) for (int l = 0; l < 2; l++) {
      Spec s; s.key = std::string(r) + (l ? "l" : ""); s.len = 0.2; s.sr = 16000; s.seed = 1 + n % 3; s.file = !std::strcmp(r, "pfreeze");
      bool lv = false; const PsynKind* K = psyn_kind_of_key(s.key.c_str(), s.key.size(), &lv); CHECK(K && lv == (l == 1) && K->type >= 0, "%s: key table", s.key.c_str()); if (!K) continue;
      const Out o = viaVoice(voiceJson(s, K), s); n++; live += l;
      const std::vector<float> ref = direct(s, K, s.file);
      CHECK(o.parsed && o.kind == XKind::Psyn && o.st == kEngOk && o.n > 1 && same(ref, o.d.data(), o.n), "%s: parsed %d kind %d status %d len %zu (direct %zu)", s.key.c_str(), (int)o.parsed, (int)o.kind, o.st, o.n, ref.size());
    }
    CHECK(n == 2 * kPsynTypes && live == kPsynTypes, "%d keys expected, %d (%d live)", 2 * kPsynTypes, n, live);
    std::printf("  all %d keys (%d live twins): voice, XKind::Psyn, rendered, bit-exact against xeng_psyn\n", n, live); }
  CHECK(xeng_kind("pmono", 5) == XKind::Psyn && xeng_kind("pcoil", 5) == XKind::Psyn && xeng_kind("pcoill", 6) == XKind::Psyn && xeng_kind("pwobl", 5) == XKind::Psyn && xeng_kind("pmonoll", 7) == XKind::None && xeng_kind("p", 1) == XKind::None && xeng_kind("sf", 2) == XKind::Other, "xeng_kind");

  // pad effects: a rendered synth takes them (engFx), a live twin does not; the same values otherwise
  { const std::string fx = "[{\"type\":\"degrade\",\"on\":true,\"bits\":5,\"rate\":0.4,\"noise\":0.1,\"color\":0.5,\"follow\":0,\"dry\":0,\"wet\":1}]";
    Spec a; a.key = "pmono"; a.len = 0.3; a.fxJson = fx; Spec b = a; b.key = "pmonol"; Spec d = a; d.fxJson = "[]";
    const Out oa = viaVoice(voiceJson(a, psyn_kind_by_key("pmono")), a), ob = viaVoice(voiceJson(b, psyn_kind_by_key("pmono")), b), od = viaVoice(voiceJson(d, psyn_kind_by_key("pmono")), d);
    CHECK(oa.st == kEngOk && ob.st == kEngOk && od.st == kEngOk, "fx cases render: %d %d %d", oa.st, ob.st, od.st);
    CHECK(oa.bound > od.bound && !sameOut(od, oa), "pmono + degrade differs from dry (bound %zu vs %zu, %zu vs %zu samples)", oa.bound, od.bound, oa.n, od.n);
    // (the live twin's voice here is written under the key "pmono" by voiceJson's body, so build it by hand)
    Spec c = a; c.key = "pmonol"; const std::string jc = voiceJson(c, psyn_kind_by_key("pmono")); const Out oc = viaVoice(jc, c);
    Spec e = d; e.key = "pmonol"; const Out oe = viaVoice(voiceJson(e, psyn_kind_by_key("pmono")), e);
    CHECK(oc.st == kEngOk && oe.st == kEngOk && sameOut(oc, oe), "pmonol + degrade is dry (engFx is false for a live engine): %zu vs %zu samples", oc.n, oe.n);
    std::printf("  pad effect (degrade): MONO %zu samples vs dry %zu; MONO live %zu vs dry %zu (unchanged)\n", oa.n, od.n, oc.n, oe.n); (void)ob; }

  // refusals: never silence
  { Spec s; s.key = "pmono"; s.len = 0.3; s.sr = 500; const Out o = viaVoice(voiceJson(s, psyn_kind_by_key("pmono")), s); CHECK(o.parsed && o.bound == 0 && o.st == kEngUnsupported, "a rate pump refuses (500 Hz): bound %zu status %d", o.bound, o.st);
    JsonDoc d; d.parse(std::string("{\"engine\":\"pnope\"}")); auto V = std::make_unique<XengVoice>(); CHECK(!xeng_voice_from_json(*V, d.root(), Json()) && V->kind == XKind::None, "an unknown pump key is not a voice"); }
  { Spec s; s.key = "pmono"; s.len = 0.3; s.sr = 24000; JsonDoc doc; doc.parse(voiceJson(s, psyn_kind_by_key("pmono"))); auto V = std::make_unique<XengVoice>(); xeng_voice_from_json(*V, doc.root(), Json());
    EngRenderOpts r; r.sr = 24000; const size_t b = xeng_render_bound(*V, r); std::vector<float> small(b - 1); size_t n = 0; CHECK(xeng_render_voice(*V, r, small.data(), small.size(), &n) == kEngTooSmall, "a buffer under the bound is kEngTooSmall"); }

  std::printf("pumpsynth_pads: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
