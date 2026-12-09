// NAT-003: the debug-only check of fxpump.cpp's "ONE AUDIO THREAD ONLY" contract. Two threads inside a PumpGate at once are counted (and assert, unless a test turns the abort off); one thread nesting
// gates and threads taking turns are not. A release build (NDEBUG) has no check at all: the test then only proves the gate still works. Needs no pump library: the gate is plain atomics.
#include <atomic>
#include <cstdio>
#include <thread>

#include "fx/pumpfx.h"

using namespace thunder;

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s (line %d)\n", msg, __LINE__); fails++; } } while (0)

int main() {
#ifndef NDEBUG
  pump_gate_abort_on_overlap(false);
  const unsigned base = pump_gate_overlaps();
  { PumpGate a(true); PumpGate b(true); CHECK(a.ok && b.ok, "nested gates on one thread are ok"); }
  std::thread([] { PumpGate c(true); }).join();
  CHECK(pump_gate_overlaps() == base, "threads taking turns, and nesting, are not an overlap");
  std::atomic<int> in{0}; std::atomic<bool> go{false};
  std::thread t([&] { PumpGate d(true); in = 1; while (!go.load()) std::this_thread::yield(); });
  while (in.load() == 0) std::this_thread::yield();
  { PumpGate x(true, false); CHECK(x.ok, "a non-block entry (FxHost::set) is not judged"); }
  CHECK(pump_gate_overlaps() == base, "no overlap counted for it");
  { PumpGate e(true); CHECK(e.ok, "the gate itself still admits (no control thread)"); }   // this thread enters while t is inside
  CHECK(pump_gate_overlaps() == base + 1, "a second thread inside the gate is counted");
  go = true; t.join();
  { PumpGate f(true); }
  CHECK(pump_gate_overlaps() == base + 1, "a solo entry after the overlap is clean");
  std::printf("pump_gate (debug guard): %s\n", fails ? "FAIL" : "ok");
#else
  { PumpGate a(true); PumpGate b(true); CHECK(a.ok && b.ok, "release: the gate admits"); }
  std::printf("pump_gate (release: no guard compiled): %s\n", fails ? "FAIL" : "ok");
#endif
  return fails ? 1 : 0;
}
