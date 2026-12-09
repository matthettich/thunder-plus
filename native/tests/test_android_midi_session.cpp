// NAT-008: a new engine is a new MIDI session. midiInSessionReset (midi_in.h; midi_jni.cpp's midiInStart runs it per port before the reader starts, with AMidi's receive as `recv`) must clear a half message held by the
// port's parser and throw away what the device queued while no reader ran. No Android in this test: a fake queue stands in for the AMidi output port.
#include <cstdio>
#include <deque>
#include <vector>

#include "midi_in.h"

using namespace tpa;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static std::vector<std::vector<uint8_t>> got;
static void fn(void*, const MidiInMsg& m) { got.emplace_back(m.b, m.b + m.len); }

int main() {
  // half a CC (B0 07) in the parser at stop; start without a reset completes it with the first byte of the new session (the defect)
  { MidiInParser p; const uint8_t half[2] = {0xB0, 0x07}, tail[1] = {0x55};
    got.clear(); p.feed(half, 2, fn, nullptr); p.feed(tail, 1, fn, nullptr);
    CHECK(got.size() == 1 && got[0][0] == 0xB0 && got[0][2] == 0x55, "without a reset the old half message completes (the NAT-008 behaviour this test guards)"); }
  { MidiInParser p; const uint8_t half[2] = {0xB0, 0x07}, tail[1] = {0x55}, fresh[3] = {0x90, 0x41, 0x50};
    got.clear(); p.feed(half, 2, fn, nullptr);
    std::deque<std::vector<uint8_t>> q = {{0x90, 0x40, 0x64}, {0x80, 0x40, 0x00}, {0xB0, 0x01, 0x10}};   // queued by the device while stopped
    const int n = midiInSessionReset(p, [&] { if (q.empty()) return false; q.pop_front(); return true; });
    CHECK(n == 3 && q.empty(), "the queue is drained (%d discarded, %zu left)", n, q.size());
    p.feed(tail, 1, fn, nullptr); p.feed(fresh, 3, fn, nullptr);
    CHECK(got.empty() == false && got.size() == 1 && got[0][0] == 0x90 && got[0][1] == 0x41, "only the new session's message arrives (%zu messages)", got.size());
    CHECK(p.strayData == 1, "the orphaned data byte is dropped and counted (%llu)", (unsigned long long)p.strayData); }
  // a device that never runs dry cannot hold the caller
  { MidiInParser p; long calls = 0; const int n = midiInSessionReset(p, [&] { calls++; return true; });
    CHECK(n == 4096 && calls == 4096, "the drain is bounded (%d)", n); }
  if (fails) { std::printf("test_android_midi_session: %d failures\n", fails); return 1; }
  std::printf("test_android_midi_session: ok\n"); return 0;
}
