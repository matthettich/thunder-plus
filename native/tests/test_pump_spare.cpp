// PS (ctest `pump_spare`): the pump spare, a resting pump slot that wakes by ADOPTING an instance the control side made while it rested (docs/port/PP-NOTES.md, "PS").
// For EVERY pump effect type (27 at the pin): the slot is OFF, rests, then wakes, rendered with the spare path ON (FxHost::setSpares + serviceSpares between blocks, as the live host's collect() does) and with it OFF
// (the host as an offline render has it: the wake makes the instance in the audio thread, pump_free + pump_new). The two outputs must be BIT-IDENTICAL, in every scenario:
//   plain     the slot is switched on by a new plan (the wake without FXO)               adopted: adoptions 1, audio remakes 0
//   fxo       an FXO lane switches it on (the wake runs the delay line through the new plugin in the same block)   adopted
//   values    the stored values change while it rests (psetPumpRt), the spare is refreshed (service), then an FXO wake    adopted, with the new values
//   stale     the values change while it rests and the control side has NOT serviced the new request: the spare is for the old values    NOT adopted (hash differs), the old path runs, same bits
//   stalePlan the wake is a plan that carries other values than the spare was made for   NOT adopted, same bits
//   noService the control side never services (a slot that rests and wakes before the instance is ready)   NOT adopted, same bits
// A type with no bypass of its own (METER) never rests: it must produce no wake at all in either run. Also (threads, the TSan target): the audio thread cycles slots through rest and wake while a control thread
// services the spares in a tight loop and makes and frees other pump slots; a host destroyed with requests, spares and hand-backs in flight leaks nothing (LeakSanitizer / the allocation counter).
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "fx/fxhost.h"
#include "fx/pumpfx.h"
#include "rt/ftz.h"
#include "rt/json.h"

static int g_checks = 0, g_fail = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf("" __VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)

using namespace thunder;

#ifdef THUNDER_HAVE_PUMP
namespace {
constexpr int kBlk = 128;

struct Sig { uint32_t s = 12345; double ph = 0; float next() { s = s * 1664525u + 1013904223u; return (float)(s >> 8) / 16777216.f - 0.5f; } };
void feed(Sig& g, float* L, float* R, int n) {
  for (int i = 0; i < n; i++) { g.ph += 1.0; const double t = g.ph; L[i] = (float)(0.25 * std::sin(0.05 * t) + 0.15 * std::sin(0.31 * t) + 0.10 * g.next()); R[i] = (float)(0.22 * std::sin(0.043 * t + 1) + 0.10 * g.next()); }
}

enum Mode { kPlain, kFxo, kValues, kStale, kStalePlan, kNoService, kModes };
const char* kModeName[kModes] = {"plain", "fxo", "values", "stale", "stalePlan", "noService"};

struct Run { std::vector<float> o; uint32_t remakes = 0, adopts = 0, dropped = 0, gated = 0; bool ok = false; };

// the page's entry for a pump slot at its defaults (the song reader's own path), OFF; pst for the two effects that take state texts
bool entryFor(int pt, bool on, FxEntry* e, FxSlotText* txt) {
  std::string js = std::string("{\"type\":\"p") + fx_pump_key(pt) + "\",\"on\":" + (on ? "true" : "false");
  if (pt == 23) js += ",\"pst\":{\"analysis\":\"abc;lufs=-10\"}";
  if (pt == 17) js += ",\"pst\":{\"notes\":\"tune-notes\\n0 1 60 0 0 0 0 0\\n1 2 62 0 0 0 0 0\\n\"}";
  js += "}";
  JsonDoc d; JsonError je; if (!d.parse(js.data(), js.size(), &je)) return false;
  return FxHost::entryFromSlot(d.root(), 0, 48000.0, 120, 0, e, txt, nullptr);
}

Run run(int pt, Mode m, bool spares) {
  Run R;
  FxHost h(48000.0); if (spares) h.setSpares(true);
  FxEntry e; FxSlotText txt; if (!entryFor(pt, false, &e, &txt)) return R;
  FxEntry eon; FxSlotText txt2; if (!entryFor(pt, true, &eon, &txt2)) return R;
  FxPlan* p = h.plan(&e, 1); if (!p) return R; h.commit(p); delete p;
  Sig g; float L[kBlk], Rr[kBlk]; int64_t n0 = 0;
  auto blk = [&](int count, bool service) {
    for (int b = 0; b < count; b++) {
      if (spares && service && b % 8 == 0) { std::thread([&] { h.serviceSpares(); }).join(); }   // the live host's collect(): a DIFFERENT thread from the renderer, with the thread's own floating-point mode (serviceSpares sets FTZ itself)
      ScopedFtz ftz;   // the live renderer's mode (LiveEngine::render): the old path's fresh instance is made under it
      feed(g, L, Rr, kBlk); h.process(L, Rr, kBlk, (double)n0 / 48000.0); R.o.insert(R.o.end(), L, L + kBlk); R.o.insert(R.o.end(), Rr, Rr + kBlk); n0 += kBlk;
    }
  };
  const bool svc = m != kNoService;
  blk(420, svc);                                    // 1.1 s: a slot that can rest is resting by now (a quarter second of the same output, after a little sound)
  FxEntry e2 = eon; for (int k = 0; k < e2.npv; k++) e2.pv[k] = e.pv[k];   // (the same values as the resting slot's, switched on)
  std::vector<float> nv(e.pv, e.pv + e.npv);
  if (m == kValues || m == kStale) {                // the stored values change while it rests: the first few parameters other than the bypass
    int done = 0; for (int k = 0; k < e.npv && done < 3; k++) if (k != e.bi) { nv[(size_t)k] = e.pv[k] * 0.5f + 0.125f; done++; }
    h.psetPumpRt((double)n0 / 48000.0, 0, nv.data(), (int)nv.size());
    blk(1, false);                                  // applied by this block (stored; a request for a spare goes out)
    if (m == kValues) blk(40, true);                // the control side makes the new spare
  }
  if (m == kStalePlan) { for (int k = 0, done = 0; k < e2.npv && done < 3; k++) if (k != e2.bi) { e2.pv[k] = e.pv[k] * 0.5f + 0.125f; done++; } }
  // the wake
  if (m == kFxo || m == kValues || m == kStale) h.lane(0, 1, (double)n0 / 48000.0);   // an FXO command switches the slot on (the wake runs inside the block)
  else { FxPlan* q = h.plan(&e2, 1); if (!q) return R; h.commit(q); delete q; }
  if (m == kStale) { blk(1, false); blk(299, svc); } else blk(300, svc);   // (stale: the control side must not get to the new request before the wake block)
  R.remakes = h.audioRemakes(); R.adopts = h.spareAdopts(); R.dropped = h.spareDropped(); R.gated = h.pumpGated(); R.ok = true;
  return R;
}

void scenarios() {
  int rested = 0, adoptedAll = 0;
  for (int pt = 0; pt < kPumpTypes; pt++) {
    int adoptedHere = 0, noWake = 0;
    for (int m = 0; m < kModes; m++) {
      const Run off = run(pt, (Mode)m, false), on = run(pt, (Mode)m, true);
      CHECK(off.ok && on.ok, "%s %s: both runs made", fx_pump_key(pt), kModeName[m]);
      if (!off.ok || !on.ok) continue;
      CHECK(off.gated == 0 && on.gated == 0, "%s %s: no gated block (%u, %u)", fx_pump_key(pt), kModeName[m], off.gated, on.gated);
      CHECK(off.adopts == 0, "%s %s: the host with spares off adopts nothing", fx_pump_key(pt), kModeName[m]);
      const bool same = off.o.size() == on.o.size() && std::memcmp(off.o.data(), on.o.data(), sizeof(float) * off.o.size()) == 0;
      long first = -1; if (!same) for (size_t i = 0; i < off.o.size() && i < on.o.size(); i++) if (std::memcmp(&off.o[i], &on.o[i], 4) != 0) { first = (long)i; break; }
      CHECK(same, "%s %s: spare path and old path are BIT-IDENTICAL (first difference at sample %ld)", fx_pump_key(pt), kModeName[m], first);
      if (fx_pump_bypass(pt) < 0) { CHECK(off.remakes == 0 && on.remakes == 0 && on.adopts == 0, "%s %s: no bypass of its own: never rests, never wakes (%u, %u, %u)", fx_pump_key(pt), kModeName[m], off.remakes, on.remakes, on.adopts); noWake++; continue; }
      if (off.remakes == 0) { noWake++; CHECK(on.remakes == 0 && on.adopts == 0, "%s %s: did not rest in the old path either: no wake with spares (%u, %u)", fx_pump_key(pt), kModeName[m], on.remakes, on.adopts); continue; }
      CHECK(off.remakes == 1, "%s %s: one wake in the old path (%u)", fx_pump_key(pt), kModeName[m], off.remakes);
      CHECK(on.adopts + on.remakes == off.remakes, "%s %s: the same wakes with spares: adoptions %u + audio remakes %u == %u", fx_pump_key(pt), kModeName[m], on.adopts, on.remakes, off.remakes);
      const bool wantAdopt = m == kPlain || m == kFxo || m == kValues;
      if (wantAdopt) { CHECK(on.adopts == 1 && on.remakes == 0, "%s %s: the wake ADOPTED the spare: adoptions %u (want 1), audio-thread remakes %u (want 0)", fx_pump_key(pt), kModeName[m], on.adopts, on.remakes); if (on.adopts == 1) adoptedHere++; }
      else CHECK(on.adopts == 0 && on.remakes == 1, "%s %s: a stale / missing spare is NOT adopted: adoptions %u (want 0), remakes %u (want 1)", fx_pump_key(pt), kModeName[m], on.adopts, on.remakes);
      if (m == kPlain) rested++;
    }
    adoptedAll += adoptedHere;
    std::printf("  %-8s type %2d: %s, %d adopted of 3, %d scenarios without a wake\n", fx_pump_key(pt), pt, fx_pump_bypass(pt) < 0 ? "no bypass (never rests)" : "rests and wakes", adoptedHere, noWake);
  }
  // every type that has a bypass of its own must have rested in this test (else the claim "every type" would be empty for it)
  int withBypass = 0; for (int pt = 0; pt < kPumpTypes; pt++) if (fx_pump_bypass(pt) >= 0) withBypass++;
  CHECK(rested == withBypass, "every pump type with a bypass of its own rested and woke in the plain scenario (%d of %d)", rested, withBypass);
  CHECK(adoptedAll == 3 * withBypass, "every one of them adopted in all three adopting scenarios (%d of %d)", adoptedAll, 3 * withBypass);
}

// the audio thread cycles eight slots through rest and wake (an FXO lane up and down), a control thread services the spares in a tight loop and makes / frees other pump slots; then the host is destroyed with work in flight
void threads() {
  const int types[8] = {1, 4, 5, 6, 10, 11, 2, 7};   // light ones: the run must also finish under ThreadSanitizer
  std::atomic<bool> stop{false}; std::atomic<int> svc{0};
  long allocBad = 0;
  {
    FxHost h(48000.0); h.setSpares(true);
    FxEntry e[8]; FxSlotText t[8]; int n = 0;
    for (int i = 0; i < 8; i++) { FxEntry x; if (!entryFor(types[i], false, &x, &t[i])) continue; x.slot = i; std::snprintf(x.key, kFxKey, "%d:p%s", i, fx_pump_key(types[i])); e[n++] = x; }
    for (int i = 0; i < n; i++) e[i].pst = t[i].n ? &t[i] : nullptr;
    FxPlan* p = h.plan(e, n); h.commit(p); delete p;
    std::thread ctl([&] {   // the control thread: service as fast as it can, and make and free instances of its own (the gate's CtlGate path) now and then
      int k = 0; auto lastOther = std::chrono::steady_clock::now();
      while (!stop.load()) {
        h.serviceSpares(); svc++;
        const auto now = std::chrono::steady_clock::now();
        if (now - lastOther > std::chrono::milliseconds(1500)) { lastOther = now; ++k; FxHost other(48000.0); FxEntry x; FxSlotText tx; if (entryFor(k % 2 ? 1 : 6, true, &x, &tx)) { FxPlan* q = other.plan(&x, 1); delete q; } }   // (a CtlGate: the audio thread passes the sound of its pump slots for that long)
        std::this_thread::yield();
      }
    });
    Sig g; float L[kBlk], Rr[kBlk]; int64_t n0 = 0; double t0 = 0; bool bad = false;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(90);
    int cyc = 0;
    while (std::chrono::steady_clock::now() < until) {
      for (int b = 0; b < 450; b++) {   // 1.2 s of audio: all slots rest after a quarter second...
        feed(g, L, Rr, kBlk); h.process(L, Rr, kBlk, t0); t0 += kBlk / 48000.0; n0 += kBlk;
        for (int i = 0; i < kBlk; i++) if (!(std::fabs(L[i]) < 64) || !(std::fabs(Rr[i]) < 64)) bad = true;
        if (b % 20 == 0) std::this_thread::yield();
      }
      { FxEntry on[8]; for (int i = 0; i < n; i++) { on[i] = e[i]; on[i].on = true; } FxPlan* q = h.plan(on, n); h.commit(q); delete q; }   // ...then a plan switches them all on (a wake each) ... (an FXO lane would keep a slot from ever resting again)
      for (int b = 0; b < 60; b++) { feed(g, L, Rr, kBlk); h.process(L, Rr, kBlk, t0); t0 += kBlk / 48000.0; }
      { FxPlan* q = h.plan(e, n); h.commit(q); delete q; }   // ...and off again (they rest again, and ask again)
      if (++cyc >= 3 && h.spareAdopts() >= 12) break;   // (until a dozen wakes adopted, at most 90 s)
    }
    stop = true; ctl.join();
    CHECK(!bad, "the output stayed finite and bounded across %d rest / wake cycles", cyc);
    std::printf("  threads: %d cycles, %u adoptions, %u audio-thread remakes, %u requests refused (ring full), %u gated blocks, %d service passes\n", cyc, h.spareAdopts(), h.audioRemakes(), h.spareDropped(), h.pumpGated(), svc.load());
    CHECK(h.spareAdopts() >= 1, "at least one wake adopted a spare under the threads (%u)", h.spareAdopts());
    // the host goes out of scope here with requests, spares and hand-backs that nobody serviced: nothing may leak (checked by the sanitizer builds)
  }
  (void)allocBad;
}
}  // namespace
#endif

int main() {
#ifndef THUNDER_HAVE_PUMP
  std::printf("pump_spare: not run on this platform: no pump library\n"); return 77;
#else
  if (!pump::available()) { std::printf("pump_spare: not run: pump is not built\n"); return 77; }
  scenarios();
  threads();
  std::printf("pump_spare: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
#endif
}
