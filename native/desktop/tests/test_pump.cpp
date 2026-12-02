// W-PUMP: the shell's library, as built here, hosts pump: THUNDER_HAVE_PUMP is set, all 27 effect types can be made and all 13 synths answer, and the 27 effects run as slots of the core's host
// (finite output) through the pump libraries the build linked. THUNDER_EXPECT_PUMP=1 (set by CMake when the pump libraries are prebuilt clang-cl ones, i.e. the Windows shell) turns "PUMP: no" into a failure.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "check.h"
#include "engine/pumpsynth.h"
#include "fx/fxhost.h"
#include "fx/pumpfx.h"
int main() {
  const char* ex = std::getenv("THUNDER_EXPECT_PUMP");
#ifndef THUNDER_HAVE_PUMP
  std::printf("PUMP: no\n");
  CHECK(!(ex && ex[0] == '1'), "THUNDER_EXPECT_PUMP is set but this build has no pump library");
  DONE("pump");
#else
  std::printf("PUMP: yes\n");
  using namespace thunder;
  CHECK(pump::available(), "pump::available()");
  int made = 0, ran = 0, loud = 0;
  for (int pt = 0; pt < kPumpTypes; pt++) {
    CHECK(pump::nparams(pt) > 0, "type %d: parameters", pt);
    const int h = pump::create(pt, 48000.0);
    CHECK(h >= 0, "type %d: pump::create", pt);
    if (h >= 0) { made++; pump::destroy(h); }
    FxHost H(48000.0); FxEntry e; e.t = kPumpT0 + pt; e.slot = 0; e.on = true; std::snprintf(e.key, kFxKey, "0:pump%d", pt); e.npv = 0; e.bi = -1;
    FxPlan* p = H.plan(&e, 1); H.commit(p); delete p;
    double sum = 0; bool fin = true; uint32_t sd = 99;
    for (int b = 0; b < 400; b++) {
      float L[128], R[128];
      for (int i = 0; i < 128; i++) { sd = sd * 1664525u + 1013904223u; L[i] = (float)(sd >> 8) / 16777216.f - 0.5f; sd = sd * 1664525u + 1013904223u; R[i] = (float)(sd >> 8) / 16777216.f - 0.5f; }
      H.process(L, R, 128, b * 128 / 48000.0);
      for (int i = 0; i < 128; i++) { if (!std::isfinite(L[i]) || !std::isfinite(R[i])) fin = false; sum += std::fabs(L[i]) + std::fabs(R[i]); }
    }
    CHECK(fin, "pump type %d: finite output through FxHost", pt);
    if (fin) ran++;
    if (fin && sum > 0) loud++;
  }
  CHECK(made == kPumpTypes, "all %d effect types made (%d)", kPumpTypes, made);
  CHECK(loud >= kPumpTypes - 2, "the effects are not silent on noise (%d of %d)", loud, kPumpTypes);
  int synths = 0;
  for (int t = 0; t < kPsynTypes; t++) if (psyn_kind(t) && psyn_param_count(t) > 0) synths++;
  CHECK(synths == kPsynTypes, "the synth tables answer for all %d instruments (%d)", kPsynTypes, synths);
  std::printf("pump: %d of %d effects made, %d ran finite, %d not silent; %d synths\n", made, kPumpTypes, ran, loud, synths);
  DONE("pump");
#endif
}
