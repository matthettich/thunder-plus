// N1 (ctest `fxdyn_modfx`): the MODFX dynamics meters. FxHost's telemetry block asks a MODFX slot's module for show() (the JS def.show(st): [reduction dB, level in dB, peak out dB]) and posts it as
// an FXDYN entry (popDyn), as the web worklet does. compressor, buscomp, glue and limiter get a loud sine (reduction < 0), ngate a quiet one (it stays closed: reduction < 0); telemetry off posts nothing.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "fx/fxhost.h"
#include "modfx/modfx.h"
#include "rt/json.h"

using namespace thunder;
static int fails = 0;
static void check(bool ok, const std::string& what) { if (!ok) { std::printf("FAIL: %s\n", what.c_str()); fails++; } }

static void feed(FxHost& H, double amp, int blocks, int64_t* n0) {
  for (int b = 0; b < blocks; b++) {
    float L[128], R[128];
    for (int k = 0; k < 128; k++) { const double t = (double)(*n0 + k); L[k] = (float)(amp * std::sin(0.0575 * t)); R[k] = (float)(0.8 * amp * std::sin(0.0431 * t + 0.3)); }
    H.process(L, R, 128, (double)*n0 / 48000.0); *n0 += 128;
  }
}

int main() {
  struct Case { const char* type; double amp; };
  const Case cases[] = {{"compressor", 0.9}, {"buscomp", 0.9}, {"glue", 0.9}, {"ngate", 0.002}, {"limiter", 3.0}};
  for (const Case& c : cases) {
    const std::string tag = c.type;
    const std::string js = std::string("[{\"type\":\"") + c.type + "\"}]";
    JsonDoc sd; check(sd.parse(js), tag + ": slot text"); if (!sd.root().isArr()) continue;
    for (int tel = 1; tel >= 0; tel--) {
      FxHost H(48000); modfx::SeedCounter seeds; std::unique_ptr<FxPlan> pl(H.planFromSong(sd.root(), 120, 0, &seeds));
      check(pl && pl->size() == 1, tag + ": planned"); if (!pl || pl->size() != 1) continue;
      H.commit(pl.get()); H.setTelemetry(tel != 0);
      int64_t n0 = 0; FxDyn d[kFxSlots]; int got = 0; FxDyn last{};
      for (int round = 0; round < 6; round++) { feed(H, c.amp, 13, &n0); const int n = H.popDyn(d, kFxSlots); if (n > 0) { got += n; last = d[0]; } }
      if (!tel) { check(got == 0, tag + ": telemetry off posts nothing"); continue; }
      check(got > 0, tag + ": an FXDYN entry arrived"); if (got <= 0) continue;
      check(last.slot == 0, tag + ": slot 0");
      check(std::isfinite(last.v[0]) && std::isfinite(last.v[1]) && std::isfinite(last.v[2]), tag + ": finite values");
      check(last.v[0] < 0, tag + ": reduction below 0 dB (" + std::to_string(last.v[0]) + ")");
      if (std::strcmp(c.type, "ngate")) check(last.v[1] > -60 && last.v[2] > -60, tag + ": in / out levels are signal (" + std::to_string(last.v[1]) + ", " + std::to_string(last.v[2]) + ")");
      std::printf("%s: red %.2f in %.2f out %.2f\n", c.type, (double)last.v[0], (double)last.v[1], (double)last.v[2]);
    }
  }
  if (fails) { std::printf("%d FAILED\n", fails); return 1; }
  std::printf("fxdyn_modfx: ok\n"); return 0;
}
