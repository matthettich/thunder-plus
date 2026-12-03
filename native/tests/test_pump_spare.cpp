// PS (ctest `pump_spare`): the pump spare, a resting pump slot that wakes by ADOPTING an instance the control side made while it rested (docs/port/PP-NOTES.md, "PS").
// For EVERY pump effect type (27 at the pin): the slot is OFF, rests, then wakes, rendered with the spare path ON (FxHost::setSpares + serviceSpares between blocks, as the live host's collect() does) and with it OFF
// (the host as an offline render has it: the wake makes the instance in the audio thread, pump_free + pump_new). The two outputs must be BIT-IDENTICAL, in every scenario:
//   plain     the slot is switched on by a new plan (the wake without FXO)               adopted: adoptions 1, audio remakes 0
//   fxo       an FXO lane switches it on (the wake runs the delay line through the new plugin in the same block)   adopted
//   values    the stored values change while it rests (psetPumpRt), the spare is refreshed (service), then an FXO wake    adopted, with the new values
//   stale     the values change while it rests and the control side has NOT serviced the new request: the spare is for the old values    NOT adopted (hash differs), the old path runs, same bits
//   stalePlan the wake is a plan that carries other values than the spare was made for   NOT adopted, same bits
//   noService the control side never services (a slot that rests and wakes before the instance is ready)   NOT adopted, same bits
// PS (2 Dec): scenarios() runs at 48000 AND 44100 Hz. budget(): FxHost::serviceSpares(maxMake) and FxBank::serviceSpares() make at most one instance per call (bit-identical to unlimited, later wakes adopt). timing(): prepare + discard per type, printed.
// A type with no bypass of its own (METER) never rests: it must produce no wake at all in either run. Also (threads, the TSan target): the audio thread cycles slots through rest and wake while a control thread
// services the spares in a tight loop and makes and frees other pump slots; a host destroyed with requests, spares and hand-backs in flight leaks nothing (LeakSanitizer / the allocation counter).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "fx/fxbank.h"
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
bool entryFor(int pt, bool on, FxEntry* e, FxSlotText* txt, double sr = 48000.0) {
  std::string js = std::string("{\"type\":\"p") + fx_pump_key(pt) + "\",\"on\":" + (on ? "true" : "false");
  if (pt == 23) js += ",\"pst\":{\"analysis\":\"abc;lufs=-10\"}";
  if (pt == 17) js += ",\"pst\":{\"notes\":\"tune-notes\\n0 1 60 0 0 0 0 0\\n1 2 62 0 0 0 0 0\\n\"}";
  js += "}";
  JsonDoc d; JsonError je; if (!d.parse(js.data(), js.size(), &je)) return false;
  return FxHost::entryFromSlot(d.root(), 0, sr, 120, 0, e, txt, nullptr);
}

Run run(int pt, Mode m, bool spares, double sr) {
  Run R;
  FxHost h(sr); if (spares) h.setSpares(true);
  FxEntry e; FxSlotText txt; if (!entryFor(pt, false, &e, &txt, sr)) return R;
  FxEntry eon; FxSlotText txt2; if (!entryFor(pt, true, &eon, &txt2, sr)) return R;
  FxPlan* p = h.plan(&e, 1); if (!p) return R; h.commit(p); delete p;
  Sig g; float L[kBlk], Rr[kBlk]; int64_t n0 = 0;
  auto blk = [&](int count, bool service) {
    for (int b = 0; b < count; b++) {
      if (spares && service && b % 8 == 0) { std::thread([&] { h.serviceSpares(); }).join(); }   // the live host's collect(): a DIFFERENT thread from the renderer, with the thread's own floating-point mode (serviceSpares sets FTZ itself)
      ScopedFtz ftz;   // the live renderer's mode (LiveEngine::render): the old path's fresh instance is made under it
      feed(g, L, Rr, kBlk); h.process(L, Rr, kBlk, (double)n0 / sr); R.o.insert(R.o.end(), L, L + kBlk); R.o.insert(R.o.end(), Rr, Rr + kBlk); n0 += kBlk;
    }
  };
  const bool svc = m != kNoService;
  blk(420, svc);                                    // 1.1 s: a slot that can rest is resting by now (a quarter second of the same output, after a little sound)
  FxEntry e2 = eon; for (int k = 0; k < e2.npv; k++) e2.pv[k] = e.pv[k];   // (the same values as the resting slot's, switched on)
  std::vector<float> nv(e.pv, e.pv + e.npv);
  if (m == kValues || m == kStale) {                // the stored values change while it rests: the first few parameters other than the bypass
    int done = 0; for (int k = 0; k < e.npv && done < 3; k++) if (k != e.bi) { nv[(size_t)k] = e.pv[k] * 0.5f + 0.125f; done++; }
    h.psetPumpRt((double)n0 / sr, 0, nv.data(), (int)nv.size());
    blk(1, false);                                  // applied by this block (stored; a request for a spare goes out)
    if (m == kValues) blk(40, true);                // the control side makes the new spare
  }
  if (m == kStalePlan) { for (int k = 0, done = 0; k < e2.npv && done < 3; k++) if (k != e2.bi) { e2.pv[k] = e.pv[k] * 0.5f + 0.125f; done++; } }
  // the wake
  if (m == kFxo || m == kValues || m == kStale) h.lane(0, 1, (double)n0 / sr);   // an FXO command switches the slot on (the wake runs inside the block)
  else { FxPlan* q = h.plan(&e2, 1); if (!q) return R; h.commit(q); delete q; }
  if (m == kStale) { blk(1, false); blk(299, svc); } else blk(300, svc);   // (stale: the control side must not get to the new request before the wake block)
  R.remakes = h.audioRemakes(); R.adopts = h.spareAdopts(); R.dropped = h.spareDropped(); R.gated = h.pumpGated(); R.ok = true;
  return R;
}

void scenarios(double sr) {
  int rested = 0, adoptedAll = 0;
  for (int pt = 0; pt < kPumpTypes; pt++) {
    int adoptedHere = 0, noWake = 0;
    for (int m = 0; m < kModes; m++) {
      const Run off = run(pt, (Mode)m, false, sr), on = run(pt, (Mode)m, true, sr);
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
    std::printf("  [%g Hz] %-8s type %2d: %s, %d adopted of 3, %d scenarios without a wake\n", sr, fx_pump_key(pt), pt, fx_pump_bypass(pt) < 0 ? "no bypass (never rests)" : "rests and wakes", adoptedHere, noWake);
  }
  // every type that has a bypass of its own must have rested in this test (else the claim "every type" would be empty for it)
  int withBypass = 0; for (int pt = 0; pt < kPumpTypes; pt++) if (fx_pump_bypass(pt) >= 0) withBypass++;
  CHECK(rested == withBypass, "every pump type with a bypass of its own rested and woke in the plain scenario (%d of %d)", rested, withBypass);
  CHECK(adoptedAll == 3 * withBypass, "every one of them adopted in all three adopting scenarios (%d of %d)", adoptedAll, 3 * withBypass);
}

// PS (2 Dec, the lead's review): the spare budget. FxHost::serviceSpares(maxMake) makes AT MOST maxMake instances per call and leaves the rest queued; FxBank::serviceSpares() makes at most ONE per call over all hosts, from a rotating start.
// Three slots of one host all rest; with maxMake 1 each call makes exactly one until all are served, a later wake of each adopts, and the output is bit-identical to the unlimited run.
struct BudgetRun { std::vector<float> o; std::vector<int> made; uint32_t adopts = 0, remakes = 0; bool ok = false; };
BudgetRun budgetRun(int maxMake) {   // maxMake < 0: the unlimited call (the default argument)
  BudgetRun R; const int types[3] = {1, 4, 5}; const double sr = 48000.0;
  FxHost h(sr); h.setSpares(true);
  FxEntry e[3], on[3]; FxSlotText t[3], t2[3];
  for (int i = 0; i < 3; i++) {
    if (!entryFor(types[i], false, &e[i], &t[i], sr) || !entryFor(types[i], true, &on[i], &t2[i], sr)) return R;
    e[i].slot = on[i].slot = i; std::snprintf(e[i].key, kFxKey, "%d:p%s", i, fx_pump_key(types[i])); std::snprintf(on[i].key, kFxKey, "%d:p%s", i, fx_pump_key(types[i]));
    for (int k = 0; k < on[i].npv; k++) on[i].pv[k] = e[i].pv[k];
    e[i].pst = t[i].n ? &t[i] : nullptr; on[i].pst = t2[i].n ? &t2[i] : nullptr;
  }
  FxPlan* p = h.plan(e, 3); if (!p) return R; h.commit(p); delete p;
  Sig g; float L[kBlk], Rr[kBlk]; int64_t n0 = 0;
  auto blk = [&](int count) { for (int b = 0; b < count; b++) { ScopedFtz ftz; feed(g, L, Rr, kBlk); h.process(L, Rr, kBlk, (double)n0 / sr); R.o.insert(R.o.end(), L, L + kBlk); R.o.insert(R.o.end(), Rr, Rr + kBlk); n0 += kBlk; } };
  blk(420);   // all three rest, their three requests are queued (nobody serviced yet)
  for (int call = 0; call < 6; call++) { R.made.push_back(maxMake < 0 ? h.serviceSpares() : h.serviceSpares(maxMake)); blk(2); }
  FxPlan* q = h.plan(on, 3); if (!q) return R; h.commit(q); delete q;   // the wake of all three
  blk(300);
  R.adopts = h.spareAdopts(); R.remakes = h.audioRemakes(); R.ok = true; return R;
}
void budget() {
  const BudgetRun all = budgetRun(-1), one = budgetRun(1), zero = budgetRun(0);
  CHECK(all.ok && one.ok && zero.ok, "budget: runs made");
  if (!all.ok || !one.ok || !zero.ok) return;
  CHECK(all.made[0] == 3 && all.made[1] == 0, "unlimited: the first call makes all three (%d, then %d)", all.made[0], all.made[1]);
  CHECK(one.made[0] == 1 && one.made[1] == 1 && one.made[2] == 1 && one.made[3] == 0 && one.made[4] == 0, "maxMake 1: one instance per call until all three are served, then none (%d %d %d %d %d)", one.made[0], one.made[1], one.made[2], one.made[3], one.made[4]);
  CHECK(one.adopts == 3 && one.remakes == 0, "maxMake 1: the later wake of each ADOPTS (adoptions %u want 3, audio remakes %u want 0)", one.adopts, one.remakes);
  CHECK(all.adopts == 3 && all.remakes == 0, "unlimited: three adoptions (%u, %u)", all.adopts, all.remakes);
  const bool same = one.o.size() == all.o.size() && std::memcmp(one.o.data(), all.o.data(), sizeof(float) * all.o.size()) == 0;
  CHECK(same, "maxMake 1 and the unlimited run are BIT-IDENTICAL");
  int zsum = 0; for (int v : zero.made) zsum += v;
  CHECK(zsum == 0 && zero.adopts == 0 && zero.remakes == 3, "maxMake 0 never prepares: made %d, adoptions %u, audio remakes %u (want 0, 0, 3: every wake falls back to the old path)", zsum, zero.adopts, zero.remakes);
  // a request left in the ring by maxMake 0 is still served by the next call (not consumed)
  {
    FxHost h(48000.0); h.setSpares(true); FxEntry e; FxSlotText t; if (!entryFor(6, false, &e, &t)) { CHECK(false, "entry"); return; }
    FxPlan* p = h.plan(&e, 1); h.commit(p); delete p; Sig g; float L[kBlk], Rr[kBlk]; int64_t n0 = 0;
    for (int b = 0; b < 420; b++) { ScopedFtz ftz; feed(g, L, Rr, kBlk); h.process(L, Rr, kBlk, (double)n0 / 48000.0); n0 += kBlk; }
    const int a = h.serviceSpares(0), b2 = h.serviceSpares(0), c = h.serviceSpares(1), d = h.serviceSpares(1);
    CHECK(a == 0 && b2 == 0 && c == 1 && d == 0, "a request skipped by maxMake 0 stays queued: %d %d then %d %d (want 0 0 1 0)", a, b2, c, d);
  }
  // FxBank: hosts 0, 7 and the master (32) each have a resting pump slot, host 7 two: ONE instance per call over all hosts, every host reached within a few calls (the rotating start)
  {
    FxBank bank(48000.0); bank.setSpares(true);
    const int hosts[4] = {0, 7, 7, kSongNT}; const int types[4] = {1, 4, 5, 6}; int slotOf[kSongNT + 1] = {0};
    FxEntry e[kSongNT + 1][2]; FxSlotText t[4]; int n[kSongNT + 1] = {0};
    for (int i = 0; i < 4; i++) { const int hh = hosts[i]; FxEntry& x = e[hh][n[hh]]; if (!entryFor(types[i], false, &x, &t[i])) { CHECK(false, "entry"); return; } x.slot = n[hh]; std::snprintf(x.key, kFxKey, "%d:p%s", n[hh], fx_pump_key(types[i])); x.pst = t[i].n ? &t[i] : nullptr; n[hh]++; }
    (void)slotOf;
    Sig g; float L[kBlk], Rr[kBlk]; int64_t n0 = 0;
    for (int hh = 0; hh <= kSongNT; hh++) if (n[hh]) { FxPlan* p = bank.host(hh).plan(e[hh], n[hh]); bank.host(hh).commit(p); delete p; }
    for (int b = 0; b < 420; b++) { ScopedFtz ftz; for (int hh = 0; hh <= kSongNT; hh++) if (n[hh]) { feed(g, L, Rr, kBlk); bank.host(hh).process(L, Rr, kBlk, (double)n0 / 48000.0); } n0 += kBlk; }
    int calls = 0, total = 0, maxPer = 0;
    for (; calls < 12; calls++) { const int m = bank.serviceSpares(); total += m; if (m > maxPer) maxPer = m; }
    CHECK(maxPer == 1 && total == 4, "FxBank: at most one instance per call (max %d), four resting slots over three hosts all served within 12 calls (%d)", maxPer, total);
    // every host's spare is really there: wake them all and count adoptions
    for (int hh = 0; hh <= kSongNT; hh++) if (n[hh]) { FxEntry on[2]; FxSlotText tt[2]; for (int i = 0; i < n[hh]; i++) { on[i] = e[hh][i]; on[i].on = true; } FxPlan* q = bank.host(hh).plan(on, n[hh]); bank.host(hh).commit(q); delete q; (void)tt; }
    for (int b = 0; b < 300; b++) { ScopedFtz ftz; for (int hh = 0; hh <= kSongNT; hh++) if (n[hh]) { feed(g, L, Rr, kBlk); bank.host(hh).process(L, Rr, kBlk, (double)n0 / 48000.0); } n0 += kBlk; }
    CHECK(bank.spareAdopts() == 4 && bank.host(0).audioRemakes() + bank.host(7).audioRemakes() + bank.host(kSongNT).audioRemakes() == 0, "FxBank: all four woke by adoption (%u adoptions)", bank.spareAdopts());
  }
}

// PS (2 Dec): what ONE pump::prepare + pump::discard costs, per type, at 48000 Hz: median and max of 5 (printed, not asserted). The prepare is what serviceSpares makes (the NaN-filled default values, under the same FTZ mode).
// The first of the five is the cold one (first touch of the type's tables), so it often is the max.
void timing() {
  std::printf("  prepare + discard wall time, 48000 Hz, 5 runs per type (ms):\n  %-4s %-9s %9s %9s\n", "type", "key", "median", "max");
  double worst = 0, sum = 0;
  for (int pt = 0; pt < kPumpTypes; pt++) {
    double ms[5];
    for (int r = 0; r < 5; r++) {
      ScopedFtz ftz; float vals[512]; for (float& v : vals) v = std::nanf("");
      const auto t0 = std::chrono::steady_clock::now(); void* inst = pump::prepare(pt, 48000.0, vals, 512); pump::discard(inst); const auto t1 = std::chrono::steady_clock::now();
      ms[r] = std::chrono::duration<double, std::milli>(t1 - t0).count(); if (!inst) ms[r] = -1;
    }
    double s[5]; std::memcpy(s, ms, sizeof s); std::sort(s, s + 5);
    std::printf("  %-4d %-9s %9.3f %9.3f%s\n", pt, fx_pump_key(pt), s[2], s[4], s[0] < 0 ? "   (prepare refused)" : "");
    if (s[4] > worst) worst = s[4]; sum += s[2];
  }
  std::printf("  all 27: sum of medians %.1f ms, worst single max %.1f ms\n", sum, worst);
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
  scenarios(48000.0);
  scenarios(44100.0);   // PS (2 Dec): the thread_local patch must carry the rate too (a bug that used 48000 everywhere would be invisible at 48000 alone)
  budget();
  timing();
  threads();
  std::printf("pump_spare: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
#endif
}
