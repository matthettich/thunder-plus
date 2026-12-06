// ML (ctest `fxhold_web`, docs/port/MASTER-LEARN-NATIVE.md): the calls the live host makes for a pump window (FxHost::pumpHandle, pump::hold, pump::tel, pump::rings / ring_pos / ring_read, setTelWatch) against the real
// ThunderFx worklet running the shipped pump.wasm in Node (tools/fxhold-dump.mjs: pump MASTER fed the 'mix' signal, a window subscribed from block 0, LEARN started at block 40 and cancelled at block 500, the window closed
// at 700). Checked: (1) the output against the worklet's within pump's gate (-100 dB below the reference's peak, test_pump's kGateDb: the wasm is fast-math, the native build strict); (2) at every block where the worklet
// posted a window frame, the native snapshot (pump_tel read once at the same block, as the worklet reads it) equals the frame's t within test_pump's {pump} tolerance (near(..., 0.05)), its length and latency exactly;
// (3) each sample feed: the same write position, and the samples the worklet sent equal pump_ring_read's within the -100 dB gate; (4) the hold reached the plugin: the snapshot says learning between the start and the
// cancel, and the seconds learned grow. A missing reference FAILS (no skip) where pump is built.
//   test_fxhold_web <refDir>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "fx/fxhost.h"
#include "fx/pumpfx.h"
#include "rt/json.h"

using namespace thunder;

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)
static bool readFile(const std::string& p, std::string* out) { std::ifstream f(p, std::ios::binary); if (!f) return false; std::stringstream ss; ss << f.rdbuf(); *out = ss.str(); return true; }
static double numOf(Json v) { if (v.isStr()) { const std::string_view s = v.asStr(); return s == "Infinity" ? INFINITY : s == "-Infinity" ? -INFINITY : NAN; } return v.asNum(); }
static bool near(double a, double b, double tol) { return a == b || std::fabs(a - b) <= tol + 1e-3 * std::fabs(b) || (std::isnan(a) && std::isnan(b)); }   // test_pump's
static const double kGateDb = -100.0;   // test_pump's gate

int main(int argc, char** argv) {
#ifndef THUNDER_HAVE_PUMP
  std::printf("fxhold_web: not run (no pump library)\n"); return 77;
#else
  if (argc < 2) { std::printf("usage: test_fxhold_web <refDir>\n"); return 2; }
  const std::string dir = argv[1], name = "v_learn_master";
  std::string js, in, ref;
  if (!readFile(dir + "/" + name + ".json", &js) || !readFile(dir + "/" + name + ".in.f32", &in) || !readFile(dir + "/" + name + ".f32", &ref)) { std::printf("FAIL: reference files missing in %s\n", dir.c_str()); return 1; }
  JsonDoc doc; if (!doc.parse(js)) { std::printf("FAIL: reference unreadable\n"); return 1; }
  Json M = doc.root(); const int n = (int)M.num("n");
  if ((size_t)n * 8 != in.size() || (size_t)n * 8 != ref.size()) { std::printf("FAIL: reference sizes\n"); return 1; }
  const float* I = (const float*)in.data(); const float* J = (const float*)ref.data();
  std::vector<float> L(I, I + n), R(I + n, I + 2 * (size_t)n);
  // the chain (test_pump's entriesOf)
  FxHost H(48000.0); int pt = -1;
  { Json ch = M.arr("chain"); std::vector<FxEntry> v;
    for (size_t i = 0; i < ch.size(); i++) { Json c = ch.at(i); FxEntry e; std::snprintf(e.key, kFxKey, "%s", std::string(c.str("key")).c_str());
      e.t = kPumpT0 + (int)c.num("pt", -1); e.slot = (int)c.num("slot", -1); e.on = c.boolean("on", true); e.bi = (int)c.num("bi", -1); e.sck = (int)c.num("sck", 0); e.cr = c.boolean("cr"); e.clk = c.boolean("clk");
      Json pv = c.arr("pv"); e.npv = (int)std::min<size_t>(pv.size(), kPumpMaxParams); for (int k = 0; k < e.npv; k++) e.pv[k] = (float)pv.at((size_t)k).asNum();
      v.push_back(e); pt = e.t - kPumpT0; }
    FxPlan* p = H.plan(v.data(), (int)v.size()); H.commit(p); delete p; }
  CHECK(pt >= 0 && fx_pump_key(pt) && std::strcmp(fx_pump_key(pt), "master") == 0, "the chain is pump MASTER (pt %d)", pt);
  Json msgs = M.arr("msgs"), posted = M.arr("posted");
  size_t pk = 0; int frames = 0, learnSeen = 0; double tWorst = 0, rWorst = 0, rPeak = 0; float lastSec = -1; bool secGrew = false;
  for (int b = 0, f0 = 0; f0 < n; b++, f0 += 128) {
    const int m = std::min(128, n - f0);
    for (size_t i = 0; i < msgs.size(); i++) { Json e = msgs.at(i); if ((int)e.num("b") != b) continue; Json g = e.get("msg");
      if (g.get("ptel").isObj()) H.setTelWatch(0, g.get("ptel").boolean("on"));
      else if (g.get("phold").isObj()) { Json x = g.get("phold"); const int h = H.pumpHandle(0, pt); PumpGate gt(true); CHECK(h >= 0 && gt.ok, "the hold finds the instance");
        if (h >= 0 && gt.ok) pump::hold(h, (int)x.num("kind"), (float)x.num("a"), (float)x.num("b"), (float)x.num("c"), (float)x.num("d")); } }
    H.process(L.data() + f0, R.data() + f0, m, f0 / 48000.0);
    if (b == 0) CHECK(H.pumpHandle(0, pt) >= 0 && H.pumpHandle(0, (pt + 1) % kPumpTypes) < 0 && H.pumpHandle(1, pt) < 0, "pumpHandle: the slot of that number and type only");
    for (; pk < posted.size() && (int)posted.at(pk).num("b") == b; pk++) {
      Json d = posted.at(pk).get("m").get("pump"); if (!d.isArr()) continue;
      for (size_t q = 0; q < d.size(); q++) { Json fr = d.at(q); if (!fr.get("rings").isArr()) continue;
        frames++;
        const int h = H.pumpHandle(0, pt); PumpGate gt(true); if (h < 0 || !gt.ok) { CHECK(false, "block %d: no instance for the snapshot", b); continue; }
        const int len = pump::tel_len(pt); const float* t = pump::tel(h); Json wt = fr.arr("t");
        CHECK(t && len == (int)wt.size(), "block %d: snapshot length %d, the worklet's %zu", b, len, wt.size());
        CHECK(pump::latency(h) == (int)fr.num("lat"), "block %d: latency %d, the worklet's %g", b, pump::latency(h), fr.num("lat"));
        for (int c = 0; t && c < len && c < (int)wt.size(); c++) { const double w = numOf(wt.at((size_t)c)); if (!near(t[c], w, 0.05)) { CHECK(false, "block %d: t[%d] %g, the worklet's %g", b, c, t[c], w); } else if (std::isfinite(w)) tWorst = std::max(tWorst, std::fabs(t[c] - w)); }
        if (t) { if (t[5] >= 0.5f) learnSeen++; if (t[5] >= 0.5f && lastSec >= 0 && t[8] > lastSec) secGrew = true; if (t[5] >= 0.5f) lastSec = t[8]; }
        if (t) CHECK((t[5] >= 0.5f) == (b > 40 && b < 500), "block %d: learning %g (started at 40, cancelled at 500)", b, t[5]);
        Json rg = fr.arr("rings"); CHECK((int)rg.size() == pump::rings(h), "block %d: %zu feeds, the plugin has %d", b, rg.size(), pump::rings(h));
        for (size_t k = 0; k < rg.size(); k++) { Json r = rg.at(k); const int kk = (int)r.num("k"); const uint32_t pos = (uint32_t)r.num("pos"); Json dd = r.arr("d");
          CHECK(pump::ring_pos(h, kk) == pos, "block %d feed %d: position %u, the worklet's %u", b, kk, pump::ring_pos(h, kk), pos);
          const int cnt = (int)dd.size(); const float* s = cnt ? pump::ring_read(h, kk, pos - (uint32_t)cnt, cnt) : nullptr;
          for (int i = 0; i < cnt && s; i++) { const double w = numOf(dd.at((size_t)i)); rPeak = std::max(rPeak, std::fabs(w)); rWorst = std::max(rWorst, std::fabs(s[i] - w)); } } } }
  }
  CHECK(pk == posted.size(), "every post of the worklet was looked at (%zu of %zu)", pk, posted.size());
  CHECK(frames >= 50, "window frames compared: %d", frames);
  CHECK(learnSeen >= 30 && secGrew, "the hold reached MASTER: %d frames say learning, the seconds grew: %d", learnSeen, (int)secGrew);
  const double rDb = rWorst > 0 ? 20 * std::log10(rWorst / std::max(rPeak, 1e-30)) : -INFINITY;
  CHECK(rDb <= kGateDb, "the feeds' samples within the gate: %.1f dB", rDb);
  double peak = 0, err = 0; for (int i = 0; i < n; i++) { peak = std::max({peak, (double)std::fabs(J[i]), (double)std::fabs(J[n + i])}); err = std::max({err, (double)std::fabs(L[i] - J[i]), (double)std::fabs(R[i] - J[n + i])}); }
  const double oDb = err > 0 ? 20 * std::log10(err / std::max(peak, 1e-30)) : -INFINITY;
  CHECK(oDb <= kGateDb, "the output within the gate: %.1f dB", oDb);
  std::printf("fxhold_web: %d window frames; snapshot worst |diff| %.3g (tolerance 0.05 + 0.1 %%); feeds %.1f dB; output %.1f dB; %d frames learning\n", frames, tWorst, rDb, oDb, learnSeen);
  // ---- ML-3d: the learned text (v_learn_state: LEARN at block 40, FINISH at 1150, the worklet's own {pst} read). The native read is the live host's: pump_state_get inside pump_ctl_gated, at the block the worklet posted it.
  { std::string js2, in2; JsonDoc d2;
    if (!readFile(dir + "/v_learn_state.json", &js2) || !readFile(dir + "/v_learn_state.in.f32", &in2) || !d2.parse(js2)) { CHECK(false, "v_learn_state reference missing"); }
    else { Json M2 = d2.root(); const int n2 = (int)M2.num("n"); const float* I2 = (const float*)in2.data(); std::vector<float> L2(I2, I2 + n2), R2(I2 + n2, I2 + 2 * (size_t)n2);
      FxHost H2(48000.0); { Json c = M2.arr("chain").at(0); FxEntry e; std::snprintf(e.key, kFxKey, "%s", std::string(c.str("key")).c_str()); e.t = kPumpT0 + (int)c.num("pt", -1); e.slot = 0; e.on = true; e.bi = (int)c.num("bi", -1); e.cr = c.boolean("cr");
        Json pv = c.arr("pv"); e.npv = (int)std::min<size_t>(pv.size(), kPumpMaxParams); for (int k = 0; k < e.npv; k++) e.pv[k] = (float)pv.at((size_t)k).asNum(); FxPlan* p = H2.plan(&e, 1); H2.commit(p); delete p; }
      Json msgs2 = M2.arr("msgs"), posted2 = M2.arr("posted"); int postB = -1; std::string want;
      for (size_t i = 0; i < posted2.size(); i++) { Json e = posted2.at(i); Json ps = e.get("m").get("pst"); if (ps.isArr() && ps.size()) { postB = (int)e.num("b"); want = std::string(ps.at(0).at(3).asStr()); } }
      CHECK(postB > 1150 && want.compare(0, 11, "pumpmaster1") == 0, "the worklet posted the learned text after FINISH (block %d)", postB);
      std::string got; bool read = false;
      for (int b = 0, f0 = 0; f0 < n2 && b <= postB; b++, f0 += 128) {
        for (size_t i = 0; i < msgs2.size(); i++) { Json e = msgs2.at(i); if ((int)e.num("b") != b) continue; Json x = e.get("msg").get("phold"); const int h = H2.pumpHandle(0, pt); PumpGate gt(true);
          if (h >= 0 && gt.ok) pump::hold(h, (int)x.num("kind"), (float)x.num("a"), 0, 0, 0); }
        H2.process(L2.data() + f0, R2.data() + f0, std::min(128, n2 - f0), f0 / 48000.0);
        if (b == postB) { struct C { FxHost* H; int pt; std::string* out; bool ok; } cx{&H2, pt, &got, false};
          pump_ctl_gated([](void* u) { C& c = *static_cast<C*>(u); const int h = c.H->pumpHandle(0, c.pt); c.ok = h >= 0 && pump::state_get(h, "analysis", c.out); }, &cx); read = cx.ok; }
      }
      CHECK(read, "the native read under the control gate");
      if (got == want) std::printf("fxhold_web: the learned text is byte-identical to the worklet's (%zu bytes)\n", got.size());
      else { size_t i = 0; while (i < got.size() && i < want.size() && got[i] == want[i]) i++; CHECK(false, "the learned text differs from the worklet's at byte %zu: native '%.40s' worklet '%.40s'", i, got.c_str() + std::min(i, got.size()), want.c_str() + std::min(i, want.size())); }
    } }
  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "OK", g_checks, g_fail);
  return g_fail ? 1 : 0;
#endif
}
