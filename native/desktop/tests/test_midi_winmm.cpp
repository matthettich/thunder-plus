// H7 (Windows only): the WinMM backend (midi_winmm.cpp) against whatever the machine has. A CI runner has no MIDI hardware but usually the "Microsoft GS Wavetable Synth" output, so this checks that the
// calls work and nothing crashes: the lists are stable between calls, every listed output opens and closes, the output is declared unstamped, an input opens / closes cleanly when there is one, and the
// shell-facing entry points are safe. By DEFAULT NOTHING IS SENT to any device (this may run on a PC with real gear attached). Set THUNDER_MIDI_HW_TEST=1 to also send a few harmless messages (a CC on
// channel 16 that no instrument maps, a timing clock byte, a SysEx device inquiry); never a GM / GS reset or a note. It does NOT check sound or MIDI in (owner punch-list: docs/port/WINMM-NOTES.md).
// Outputs that refuse to open are reported, not failed (a device can be held by another process).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include "check.h"
#include "host_clock.h"
#include "midi_backend.h"

using namespace tpd;

int main() {
  auto be = makeWinMmBackend();
  CHECK(be != nullptr, "the backend exists");
  if (!be) DONE("test_midi_winmm");
  CHECK(!be->outputStamped(), "WinMM output is not stamped (THUNDER_MIDIOUT_DEV_TS stays off)");
  CHECK(be->ticksToNs(12345) == 12345, "ticksToNs is the identity: the callback pushes host_clock ns");

  int changed = 0;
  be->setChangeHandler([&] { changed++; });
  winMmDeviceChanged();
  CHECK(changed == 1, "WM_DEVICECHANGE reaches the handler (%d)", changed);
  be->setChangeHandler(nullptr);
  winMmDeviceChanged();   // no handler: nothing, no crash
  CHECK(changed == 1, "a cleared handler is not called");

  const auto o1 = be->listOutputs(), o2 = be->listOutputs();
  const auto i1 = be->listInputs(), i2 = be->listInputs();
  std::printf("outputs: %d, inputs: %d\n", (int)o1.size(), (int)i1.size());
  for (const auto& p : o1) std::printf("  out %lld '%s'\n", (long long)p.key, p.name.c_str());
  for (const auto& p : i1) std::printf("  in  %lld '%s'\n", (long long)p.key, p.name.c_str());
  CHECK(o1.size() == o2.size() && i1.size() == i2.size(), "two scans see the same ports");
  for (size_t i = 0; i < o1.size() && i < o2.size(); i++) CHECK(o1[i].key == o2[i].key && o1[i].name == o2[i].name, "output %d keeps its key", (int)i);
  for (size_t i = 0; i < i1.size() && i < i2.size(); i++) CHECK(i1[i].key == i2[i].key, "input %d keeps its key", (int)i);
  CHECK(be->openOutput(987654321) == nullptr, "an unknown output key does not open");
  CHECK(!be->openInput(987654321, std::make_shared<MidiRxRing>()), "an unknown input key does not open");

  const char* e = std::getenv("THUNDER_MIDI_HW_TEST");
  const bool hw = e && std::string(e) == "1";
  std::printf("sending to devices: %s (THUNDER_MIDI_HW_TEST=1 to enable)\n", hw ? "yes" : "no");
  int opened = 0;
  for (const auto& p : o1) {
    auto io = be->openOutput(p.key);
    if (!io) { std::printf("  (output '%s' did not open: in use?)\n", p.name.c_str()); continue; }
    opened++;
    if (!hw) continue;   // open and close only
    const uint8_t cc[3] = {0xBF, 110, 0}, clk[1] = {0xF8};
    CHECK(io->send(cc, 3, 0) == 0 && io->send(clk, 1, 0) == 0, "a CC and a clock byte to '%s' accepted", p.name.c_str());
    const uint8_t inquiry[6] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};   // universal Device Inquiry: a device may answer, nothing sounds or changes
    const int64_t t0 = hostNowNs();
    const int r = io->send(inquiry, 6, 0);
    const double ms = (double)(hostNowNs() - t0) / 1e6;
    std::printf("  SysEx (6 bytes) to '%s': rc %d in %.1f ms\n", p.name.c_str(), r, ms);
    CHECK(r == 0, "a SysEx is sent and waited for on '%s'", p.name.c_str());
    CHECK(ms < 1500, "the SysEx wait is bounded (%.1f ms)", ms);
  }
  std::printf("opened %d of %d outputs, busy drops %llu\n", opened, (int)o1.size(), (unsigned long long)winMmBusyDrops());

  for (const auto& p : i1) {   // open every input, let it run a moment, close it: must not hang or crash; nothing is expected to arrive
    auto ring = std::make_shared<MidiRxRing>(); ring->init(4096);
    if (!be->openInput(p.key, ring)) { std::printf("  (input '%s' did not open: in use?)\n", p.name.c_str()); continue; }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    be->closeInput(p.key);
    be->closeInput(p.key);   // twice: harmless
  }
  be.reset();   // timeEndPeriod, hooks, handles
  DONE("test_midi_winmm");
}
