// n1/spectrum-tap (ctest `scope_tap`): the master sample tap of the live host (live.h section 11, THUNDER_LIVE_CAP_SCOPE; docs/port/SCOPE-TAP.md).
// The tap is the LAST thing step 8 does, so a window must be, sample for sample, (L + R) / 2 of what process() handed out (the signal a page master's AnalyserNode would hear), ending at the frame the poll names.
// Checks: the cap bit; the validation; off = no windows and bit-identical output; on = the windows' samples, pacing (hz), frame numbers, window length; E_LIMIT keeps the window; a re-send replaces; a stalled reader is
// lapped and counted, never wrong; a pure 1 kHz sine (a sine pad played by a hand note on a host with no song) comes through with its frequency.
#include "live_common.h"
using namespace lt;

static thunder_live_scope_spec spec(int on, double hz, int frames) { thunder_live_scope_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.on = on; s.hz = hz; s.frames = frames; return s; }

int main() {
  CHECK(THUNDER_LIVE_CAP_SCOPE == 0x8000000u && (thunder_live_caps() & THUNDER_LIVE_CAP_SCOPE) == 0x8000000u, "bit 27 is in every build's caps");
  PadSet ps;
  // ---- validation ----
  {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    thunder_live_scope_spec s = spec(1, 20, 1024);
    CHECK(H->scopeSet(s) == 0, "a good spec");
    s = spec(2, 20, 1024); CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "on above 1");
    s = spec(1, 31, 1024); CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "hz above 30");
    s = spec(1, -1, 1024); CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "negative hz");
    s = spec(1, NAN, 1024); CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "NaN hz");
    s = spec(1, 20, 64); CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "frames below 128");
    s = spec(1, 20, 8193); CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "frames above 8192");
    s = spec(1, 20, 1024); s.reserved = 1; CHECK(H->scopeSet(s) == THUNDER_LIVE_E_ARG, "reserved");
    thunder_live_scope o; std::memset(&o, 0, sizeof o); float m[8192];
    CHECK(H->scopePoll(nullptr, m, 8192) == THUNDER_LIVE_E_ARG, "NULL out");
    o.size = 4; CHECK(H->scopePoll(&o, m, 8192) == THUNDER_LIVE_E_ARG, "size below 8");
    o.size = sizeof o; CHECK(H->scopePoll(&o, nullptr, 8) == THUNDER_LIVE_E_ARG, "cap with NULL mono");
    CHECK(H->scopePoll(&o, m, 8192) == 0, "nothing before any quantum ran");
  }
  // ---- off: no windows, and the output is the same bits as with the tap on ----
  std::vector<float> offL, offR;
  {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    CHECK(H.song(electro(), 1) == 0 && H.loadPads(ps) == 0, "song");
    thunder_live_play_opts po = playOpts(-1); CHECK(H->play(po) == 0, "play");
    int64_t fr = 0; thunder_live_scope o; float m[8192]; int got = 0;
    for (int i = 0; i < 400; i++) { H.run(offL, offR, 128, 128, fr); o.size = sizeof o; got += H->scopePoll(&o, m, 8192) > 0; }
    CHECK(got == 0, "the tap is off: no window (%d)", got);
  }
  // ---- on ----
  {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    CHECK(H.song(electro(), 1) == 0 && H.loadPads(ps) == 0, "song");
    thunder_live_scope_spec s = spec(1, 30, 512); CHECK(H->scopeSet(s) == 0, "on");
    thunder_live_play_opts po = playOpts(-1); CHECK(H->play(po) == 0, "play");
    std::vector<float> L, R; int64_t fr = 0; float m[8192]; int wins = 0, bad = 0, nonzero = 0; uint32_t lastSeq = 0; int64_t lastF = -1, minGap = 1 << 30;
    const int Q = 1500;   // 4 s
    for (int i = 0; i < Q; i++) {
      H.run(L, R, 128, 128, fr);
      thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o;
      if (H->scopePoll(&o, m, 8192) == 1) {
        wins++; CHECK(o.frames == 512 && o.sr == 48000 && o.seq == lastSeq + 1, "window header: frames %d sr %d seq %u", o.frames, o.sr, o.seq); lastSeq = o.seq;
        CHECK(o.f > 0 && o.f <= (int64_t)L.size() && o.f % 128 == 0, "f %lld is a quantum edge inside what was rendered (%zu)", (long long)o.f, L.size());
        if (lastF >= 0) minGap = std::min<int64_t>(minGap, o.f - lastF);
        lastF = o.f;
        for (int k = 0; k < 512; k++) { const int64_t ix = o.f - 512 + k; const float want = ix < 0 ? 0.f : 0.5f * (L[(size_t)ix] + R[(size_t)ix]); if (m[k] != want) bad++; if (m[k] != 0.f) nonzero++; }
      }
    }
    CHECK(bad == 0, "%d samples differ from (L + R) / 2 of the output", bad);
    CHECK(nonzero > 1000, "the windows carry sound (%d nonzero samples)", nonzero);
    CHECK(wins >= 4 * 30 - 8 && wins <= 4 * 30 + 4, "about 30 windows a second: %d in 4 s", wins);
    CHECK(minGap >= 1280, "windows are paced (gap %lld frames, 30 Hz is 1600 in whole quanta)", (long long)minGap);
    // the output with the tap on is the output with it off (the tap only reads)
    CHECK(L.size() >= offL.size() && std::memcmp(L.data(), offL.data(), sizeof(float) * (size_t)400 * 128) == 0 && std::memcmp(R.data(), offR.data(), sizeof(float) * (size_t)400 * 128) == 0, "tap on == tap off, bit for bit");
    // a new window only when one is ready
    { thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; int again = 0; for (int i = 0; i < 3; i++) again += H->scopePoll(&o, m, 8192) == 1; CHECK(again <= 1, "no window twice"); }
    // E_LIMIT keeps the window; a poll with room gets it
    { H.run(L, R, 128 * 80, 128, fr); thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o;
      CHECK(H->scopePoll(&o, m, 100) == THUNDER_LIVE_E_LIMIT && o.frames == 512, "E_LIMIT names the size (%d)", o.frames);
      CHECK(H->scopePoll(&o, m, 512) == 1 && o.frames == 512, "the window was kept"); }
    // a re-send replaces: 2048 frames at 10 Hz
    { s = spec(1, 10, 2048); CHECK(H->scopeSet(s) == 0, "re-send"); H.run(L, R, 128 * 4, 128, fr); int w = 0, n2 = 0; for (int i = 0; i < 400; i++) { H.run(L, R, 128, 128, fr); thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; if (H->scopePoll(&o, m, 8192) == 1) { w++; n2 = o.frames; } }
      CHECK(n2 == 2048 && w >= 9 && w <= 12, "2048-frame windows at 10 Hz: %d windows of %d in 1.07 s", w, n2); }
    // a stalled reader: the writer laps the ring, the read is repeated from the newest window and never torn (single thread here: the writer is idle during the read; lapped stays 0)
    { H.run(L, R, 128 * 400, 128, fr); thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; CHECK(H->scopePoll(&o, m, 8192) == 1, "after a long stall the newest window is delivered");
      bool ok = true; for (int k = 0; k < o.frames; k++) { const int64_t ix = o.f - o.frames + k; if (m[k] != 0.5f * (L[(size_t)ix] + R[(size_t)ix])) ok = false; } CHECK(ok, "and it is the newest samples"); }
    // off again: no more windows
    { s = spec(0, 0, 0); CHECK(H->scopeSet(s) == 0, "off"); H.run(L, R, 128 * 4, 128, fr); thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; (void)H->scopePoll(&o, m, 8192);
      int w = 0; for (int i = 0; i < 300; i++) { H.run(L, R, 128, 128, fr); w += H->scopePoll(&o, m, 8192) == 1; } CHECK(w == 0, "off: %d windows", w); }
  }
  // ---- a sine through the tap: a pad that is a 1 kHz sine, played by a hand note on an empty host, comes out as a 1 kHz sine in the window ----
  {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    const int N = 48000; std::vector<float> sn((size_t)N); for (int i = 0; i < N; i++) sn[(size_t)i] = 0.5f * (float)std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / 48000.0);
    CHECK(H->padSet(0, sn.data(), nullptr, N, SR) == 0 && H->padKit(0, 0, 0, 0) == 0 && H->padsPublish() == 0, "sine pad");
    thunder_live_scope_spec s = spec(1, 30, 2048); CHECK(H->scopeSet(s) == 0, "on");
    std::vector<float> L, R; int64_t fr = 0; H.run(L, R, 128 * 8, 128, fr);
    const int rc = H->noteOn(0, 0, 48.0, 1.0, -1, -1, 0, THUNDER_LIVE_NOW); CHECK(rc == 0, "note.on %d", rc);
    float m[8192], keep[8192]; thunder_live_scope o, ko; std::memset(&ko, 0, sizeof ko); int got = 0; double amp = 0, zc = 0;
    for (int i = 0; i < 300; i++) { H.run(L, R, 128, 128, fr); std::memset(&o, 0, sizeof o); o.size = sizeof o; if (H->scopePoll(&o, m, 8192) == 1) { got++; if (i >= 150) { ko = o; std::memcpy(keep, m, sizeof m); } } }   // the last window of the first 150 quanta onwards (the note sounds for 1 s)
    CHECK(got > 0, "windows");
    int n = ko.frames; double mx = 0; int cross = 0; for (int k = 0; k < n; k++) { mx = std::max<double>(mx, std::fabs(keep[k])); if (k && ((keep[k - 1] < 0) != (keep[k] < 0))) cross++; } amp = mx; zc = cross;
    // 2048 frames of 1 kHz at 48 kHz = 42.67 periods = about 85 zero crossings (the note's own rate is 1 at 48: the pad plays at its own speed)
    CHECK(amp > 0.05, "the sine's amplitude comes through (%.3f)", amp);
    CHECK(zc > 70 && zc < 100, "a 1 kHz sine: %g zero crossings in 2048 samples (about 85)", zc);
  }
  std::printf("scope_tap: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
