// F4d: the Cabinet's nap (fxhost.cpp slotNap, kCabFloor / kCabNapS). On silence the Cabinet's output settles into a limit cycle over the general 1e-9 nap limit, so its host never slept.
// Checks: after signal then silence the slot naps within a few seconds and the host's output is then exact zeros; the host goes to sleep; signal wakes it and it sounds again.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "fx/fxhost.h"
#ifndef THUNDER_HAVE_TFX
int main() { std::printf("fx_cabnap: not run on this platform: no DSP library\n"); return 77; }
#else
using namespace thunder;
int main() {
  int fails = 0;
  FxHost H(48000.0); FxEntry e; const int id = 32; e.t = id; e.slot = 0; e.on = true; std::snprintf(e.key, kFxKey, "0:%s", fx_key_of(id)); e.nvals = fx_param_count(id);
  for (int k = 0; k < e.nvals; k++) e.vals[k] = fx_param_default(id, k);
  fx_map(id, e.vals, 48000.0, 120.0, 0.0, e.p);
  FxPlan* p = H.plan(&e, 1); H.commit(p); delete p;
  uint32_t sd = 7; int b = 0; float L[128], R[128];
  auto block = [&](bool sig) { for (int i = 0; i < 128; i++) { sd = sd * 1664525u + 1013904223u; const float v = sig ? ((float)(sd >> 8) / 16777216.f - 0.5f) * 0.5f : 0.f; L[i] = v; R[i] = v; }
    H.process(L, R, 128, b * 128 / 48000.0); b++; float pk = 0; for (int i = 0; i < 128; i++) { pk = std::fmax(pk, std::fabs(L[i])); pk = std::fmax(pk, std::fabs(R[i])); } return pk; };
  float pk = 0; for (int i = 0; i < 188; i++) pk = std::fmax(pk, block(true));        // half a second of noise
  if (!(pk > 1e-3f)) { std::printf("FAIL: the Cabinet passed no signal (peak %g)\n", (double)pk); fails++; }
  int napAt = -1, sleepAt = -1;
  for (int i = 0; i < 375 * 5; i++) { const float o = block(false);                    // five seconds of silence
    if (napAt < 0 && H.slotNapping(0)) napAt = i;
    if (napAt >= 0 && i > napAt && o != 0.f) { std::printf("FAIL: output %g after the nap (block %d)\n", (double)o, i); fails++; break; }
    if (sleepAt < 0 && H.asleep()) sleepAt = i; }
  if (napAt < 0 || napAt > 375 * 3) { std::printf("FAIL: the Cabinet did not nap within 3 s of silence (block %d)\n", napAt); fails++; }
  if (sleepAt < 0) { std::printf("FAIL: the host did not sleep within 5 s of silence\n"); fails++; }
  pk = 0; for (int i = 0; i < 40; i++) pk = std::fmax(pk, block(true));                // signal again
  if (H.slotNapping(0) || H.asleep() || !(pk > 1e-3f)) { std::printf("FAIL: no wake on signal (peak %g)\n", (double)pk); fails++; }
  std::printf(fails ? "fx_cabnap: FAILED\n" : "fx_cabnap: ok (nap after %.2f s, host asleep after %.2f s of silence)\n", napAt * 128 / 48000.0, sleepAt * 128 / 48000.0);
  return fails ? 1 : 0;
}
#endif
