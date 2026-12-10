// n1/fx-sidechain-sources: ctest `fx_sidechain`. Track and master effect slots whose Source / SC FROM (`sck`) is another track's own sound or a chains send.
//   1. fx_slot_sidechain (fxhost.h): which slots have an external Source, by the song reader's own rule (pump COMP / VOX: int(sck) > 0; a MODFX slot: its `sck` control clamped
//      as normTfx clamps it, > 0), and SongFit's `fx-sidechain` reason for them where the build lacks THUNDER_LIVE_CAP_FX_SC.
#include <cstdio>
#include <string>

#include "fx/fxhost.h"
#include "rt/json.h"
#include "songfit.h"
#include "thunder/live.h"
#ifndef THUNDER_LIVE_CAP_FX_SC
#define THUNDER_LIVE_CAP_FX_SC 0x400000u
#endif

using namespace thunder;
static int g_fail = 0;
#define CHECK(msg, cond) do { if (!(cond)) { std::printf("FAIL %s (line %d)\n", msg, __LINE__); g_fail++; } } while (0)

static bool slotSc(const char* json) { JsonDoc d; if (!d.parse(json)) { std::printf("bad json: %s\n", json); return false; } return fx_slot_sidechain(d.root()); }
static bool hasCode(const tpa::FitResult& f, const char* code) { for (auto& r : f.reasons) if (r.code == code) return true; return false; }

int main() {
  // ---- 1. fx_slot_sidechain ----
  CHECK("pump COMP keyed by track 2 (sck 10)", slotSc(R"({"type":"pcomp","on":true,"sck":10})"));
  CHECK("pump COMP keyed by send 3", slotSc(R"({"type":"pcomp","sck":3})"));
  CHECK("pump VOX with a source", slotSc(R"({"type":"pvox","sck":9})"));
  CHECK("pump COMP, Source none", !slotSc(R"({"type":"pcomp","sck":0})"));
  CHECK("pump COMP, sck missing", !slotSc(R"({"type":"pcomp"})"));
  CHECK("pump COMP, sck 0.4 rounds to none (int())", !slotSc(R"({"type":"pcomp","sck":0.4})"));
  CHECK("pump COMP, sck as a numeric string", slotSc(R"({"type":"pcomp","sck":"12"})"));
  CHECK("pump EQ has no Source (a stray sck is not read)", !slotSc(R"({"type":"peq","sck":12})"));
  CHECK("MODFX compressor keyed by track 1", slotSc(R"({"type":"compressor","sck":9})"));
  CHECK("MODFX compressor, Self", !slotSc(R"({"type":"compressor","sck":0})"));
  CHECK("MODFX compressor, negative clamps to Self", !slotSc(R"({"type":"compressor","sck":-3})"));
  CHECK("tfx reverb: no Source", !slotSc(R"({"type":"reverb","sck":12})"));
  CHECK("empty slot", !slotSc("null"));

  // ---- 1b. SongFit ----
  const std::string kit = R"({"voices":[]})";
  const uint32_t caps = THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_CHAINS;
  const std::string tr = R"({"insts":[],"chainOn":[],"tfx":[[null,{"type":"pcomp","sck":9}],[]],"mfx":[]})";
  const std::string ms = R"({"insts":[],"chainOn":[],"tfx":[],"mfx":[{"type":"compressor","sck":2}]})";
  const std::string none = R"({"insts":[],"chainOn":[],"tfx":[[{"type":"pcomp","sck":0},{"type":"compressor"}]],"mfx":[{"type":"reverb"}]})";
  { tpa::FitResult f = tpa::songFit(tr, kit, caps, 0, true); CHECK("a track COMP keyed by a track: fx-sidechain", hasCode(f, "fx-sidechain") && !f.ok);
    bool named = false; for (auto& r : f.reasons) if (r.code == "fx-sidechain" && r.text.find("track 1 effect 2") != std::string::npos) named = true;
    CHECK("the reason names the slot", named); }
  CHECK("a master compressor keyed by a send: fx-sidechain", hasCode(tpa::songFit(ms, kit, caps, 0, true), "fx-sidechain"));
  { tpa::FitResult f = tpa::songFit(none, kit, caps, 0, true); CHECK("no Source anywhere: fits", f.ok && !hasCode(f, "fx-sidechain")); }
  CHECK("with CAP_FX_SC: no fx-sidechain reason", !hasCode(tpa::songFit(tr, kit, caps | THUNDER_LIVE_CAP_FX_SC, 0, true), "fx-sidechain"));

  std::printf(g_fail ? "fx_sidechain: %d FAILED\n" : "fx_sidechain: OK\n", g_fail);
  return g_fail ? 1 : 0;
}
