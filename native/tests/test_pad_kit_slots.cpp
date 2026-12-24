// ctest `pad_kit_slots`: "a kit slot per track" as an argument of the shells' pad filler (pad_filler.cpp renderPads / renderOnePad / kitEntryOf). A 20-slot kit with slot 09 One-shot and slot 02 Held
// (kit.held): off goes by kit.held, on by position (slot 8 and up), no argument guesses on (more than 16 voices). A held pad renders its voice's `len`, so its audio differs too.
#include <cstdio>
#include <string>

#include "pad_filler.h"
#include "rt/json.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using namespace tpa;

int main() {
  const std::string voice = "{\"len\":0.5,\"layers\":[{\"type\":\"sine\",\"on\":true,\"level\":1,\"mode\":\"ADSR\",\"atk\":1,\"dec\":20,\"sus\":0.7,\"rel\":50}]}";
  std::string kit = "{\"voices\":[", held = "\"held\":[";
  for (int i = 0; i < 20; i++) { kit += (i ? "," : "") + voice; held += std::string(i ? "," : "") + (i == 2 || (i >= 8 && i != 9) ? "true" : "false"); }
  kit += "]," + held + "]}";
  thunder::JsonDoc d; CHECK(d.parse(kit), "the kit parses");

  const struct { const char* name; TrackSlots ts; bool syn2, syn9; } cases[] = {{"off", TrackSlots::Off, true, false}, {"on", TrackSlots::On, false, true}, {"guess", TrackSlots::Guess, false, true}};
  int64_t oneShot = 0, longer = 0;
  for (const auto& c : cases) {
    PadSet all; CHECK(renderPads(kit, 120, 4, 48000, &all, c.ts) && all.pads.size() == 20, "%s: renderPads gives 20 pads (%zu)", c.name, all.pads.size());
    for (const RenderedPad& p : all.pads) {
      const bool want = p.slot == 2 ? c.syn2 : p.slot == 9 ? c.syn9 : p.slot >= 8;
      CHECK(p.syn == want && (p.rel > 0) == want, "%s: renderPads slot %d: syn %d rel %g", c.name, p.slot, (int)p.syn, p.rel);
      if (p.syn) longer = p.frames; else oneShot = p.frames;
    }
    CHECK(oneShot > 0 && longer > oneShot, "%s: a held pad is longer than a one-shot (%lld / %lld)", c.name, (long long)longer, (long long)oneShot);
    for (int s : {2, 9}) {
      const bool want = s == 2 ? c.syn2 : c.syn9;
      PadSet one; CHECK(renderOnePad(kit, (size_t)s, 120, 4, 48000, &one, c.ts) && one.pads.size() == 1, "%s: renderOnePad %d", c.name, s);
      if (one.pads.size() == 1) CHECK(one.pads[0].syn == want && one.pads[0].frames == (want ? longer : oneShot), "%s: renderOnePad %d: syn %d, %lld frames", c.name, s, (int)one.pads[0].syn, (long long)one.pads[0].frames);
      int choke = -1; bool syn = false; double rel = -1;
      CHECK(kitEntryOf(d.root(), (size_t)s, &choke, &syn, &rel, c.ts) && syn == want && (rel > 0) == want, "%s: kitEntryOf %d: syn %d rel %g", c.name, s, (int)syn, rel);
    }
  }
  { int choke = -1; bool syn = false; double rel = 0; CHECK(kitEntryOf(d.root(), 9, &choke, &syn, &rel) && syn, "kitEntryOf without the argument guesses"); }
  std::printf("%s pad_kit_slots\n", g_fail ? "FAILED" : "OK");
  return g_fail ? 1 : 0;
}
