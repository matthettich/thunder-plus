// n1/track-analysers (ctest `track_scope`): the per-track scope taps of the live host (live.h section 11b; docs/port/SCOPE-TAP.md 'Per-track taps').
// Checks: validation; the slot table (4 slots, E_LIMIT for a fifth track, a re-send keeps the slot, off frees it); a 1 kHz sine played on track 3 is in track 3's windows (1 kHz, header track = 3)
// and track 4's windows are silent; the master output is bit-identical with the tracks watched and not; the master tap's windows are unchanged by them; E_LIMIT on a small poll buffer keeps the window; off = no windows.
#include "live_common.h"
using namespace lt;

static thunder_live_tscope_spec spec(int track, int on, double hz, int frames) { thunder_live_tscope_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.track = track; s.on = on; s.hz = hz; s.frames = frames; return s; }
static void sinePad(Host& H) {
  const int N = 48000; std::vector<float> sn((size_t)N); for (int i = 0; i < N; i++) sn[(size_t)i] = 0.5f * (float)std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / 48000.0);
  CHECK(H->padSet(0, sn.data(), nullptr, N, SR) == 0 && H->padKit(0, 0, 0, 0) == 0 && H->padsPublish() == 0, "sine pad");
}

int main() {
  // ---- validation and the slot table ----
  {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    thunder_live_tscope_spec s = spec(3, 1, 20, 512);
    CHECK(H->trackScopeSet(s) == 0, "on");
    s = spec(-1, 1, 20, 512); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "track -1");
    s = spec(32, 1, 20, 512); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "track 32 (the master column has no analyser)");
    s = spec(3, 2, 20, 512); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "on = 2");
    s = spec(3, 1, 31, 512); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "hz above 30");
    s = spec(3, 1, NAN, 512); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "NaN hz");
    s = spec(3, 1, 20, 64); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "frames 64");
    s = spec(3, 1, 20, 8192); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "frames 8192 (above the track tap's 4096)");
    s = spec(3, 1, 20, 512); s.reserved = 1; CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_ARG, "reserved");
    for (int t : {4, 5, 6}) { s = spec(t, 1, 20, 512); CHECK(H->trackScopeSet(s) == 0, "slot %d", t); }
    s = spec(7, 1, 20, 512); CHECK(H->trackScopeSet(s) == THUNDER_LIVE_E_LIMIT, "a fifth track is E_LIMIT");
    s = spec(5, 1, 10, 1024); CHECK(H->trackScopeSet(s) == 0, "a re-send of a watched track keeps its slot");
    s = spec(5, 0, 0, 0); CHECK(H->trackScopeSet(s) == 0, "off");
    s = spec(7, 1, 20, 512); CHECK(H->trackScopeSet(s) == 0, "the freed slot takes a new track");
    s = spec(9, 0, 0, 0); CHECK(H->trackScopeSet(s) == 0, "ending an unwatched track is OK");
  }
  // ---- a sine on track 3: in track 3's windows, not in track 4's ----
  {
    Host H(opts(0, 4096)); if (!H.h) return 1; sinePad(H);
    thunder_live_tscope_spec s = spec(3, 1, 30, 2048); CHECK(H->trackScopeSet(s) == 0, "watch 3");
    s = spec(4, 1, 30, 512); CHECK(H->trackScopeSet(s) == 0, "watch 4");
    std::vector<float> L, R; int64_t fr = 0; H.run(L, R, 128 * 8, 128, fr);
    CHECK(H->noteOn(3, 0, 48.0, 1.0, -1, -1, 0, THUNDER_LIVE_NOW) == 0, "note.on track 3");
    float m[8192], keep3[8192], keep4[8192]; int n3 = 0, n4 = 0, got3 = 0, got4 = 0, hdr = 0; int64_t f3 = 0;
    for (int i = 0; i < 300; i++) { H.run(L, R, 128, 128, fr);
      for (;;) { thunder_live_tscope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; const int rc = H->trackScopePoll(&o, m, 8192); if (rc != 1) break;
        if (o.sr != 48000) hdr++;
        if (o.track == 3) { got3++; if (o.frames != 2048) hdr++; if (i >= 150) { n3 = o.frames; f3 = o.f; std::memcpy(keep3, m, sizeof(float) * (size_t)o.frames); } }
        else if (o.track == 4) { got4++; if (o.frames != 512) hdr++; if (i >= 150) { n4 = o.frames; std::memcpy(keep4, m, sizeof(float) * (size_t)o.frames); } }
        else hdr++; } }
    CHECK(got3 > 20 && got4 > 20 && hdr == 0, "windows %d / %d, header faults %d", got3, got4, hdr);
    double mx = 0; int cross = 0; for (int k = 0; k < n3; k++) { mx = std::max<double>(mx, std::fabs(keep3[k])); if (k && ((keep3[k - 1] < 0) != (keep3[k] < 0))) cross++; }
    CHECK(mx > 0.05, "track 3 carries the sine (%.3f)", mx);
    CHECK(cross > 70 && cross < 100, "1 kHz: %d zero crossings in 2048", cross);
    double mx4 = 0; for (int k = 0; k < n4; k++) mx4 = std::max<double>(mx4, std::fabs(keep4[k]));
    CHECK(n4 == 512 && mx4 == 0.0, "track 4 is silent (%g)", mx4);
    CHECK(f3 > 0 && f3 <= fr, "f is a host frame (%lld of %lld)", (long long)f3, (long long)fr);
    // E_LIMIT keeps the window
    for (int i = 0; i < 40; i++) H.run(L, R, 128, 128, fr);
    thunder_live_tscope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; float small[16];
    int rc = 0, tries = 0; while (rc != THUNDER_LIVE_E_LIMIT && tries++ < 8) rc = H->trackScopePoll(&o, small, 16);
    CHECK(rc == THUNDER_LIVE_E_LIMIT && (o.frames == 2048 || o.frames == 512), "E_LIMIT names the window (%d)", o.frames);
    const int want = o.track; int again = 0; for (int k = 0; k < 8 && !again; k++) { std::memset(&o, 0, sizeof o); o.size = sizeof o; if (H->trackScopePoll(&o, m, 8192) == 1 && o.track == want) again = 1; }
    CHECK(again, "the refused window was kept");
    // off = no windows
    s = spec(3, 0, 0, 0); CHECK(H->trackScopeSet(s) == 0, "off 3"); s = spec(4, 0, 0, 0); CHECK(H->trackScopeSet(s) == 0, "off 4");
    H.run(L, R, 128 * 4, 128, fr); for (int k = 0; k < 8; k++) { std::memset(&o, 0, sizeof o); o.size = sizeof o; (void)H->trackScopePoll(&o, m, 8192); }
    int w = 0; for (int i = 0; i < 300; i++) { H.run(L, R, 128, 128, fr); std::memset(&o, 0, sizeof o); o.size = sizeof o; w += H->trackScopePoll(&o, m, 8192) == 1; }
    CHECK(w == 0, "off: %d windows", w);
  }
  // ---- the master is untouched: bit-identical output and the same master windows, tracks watched or not ----
  {
    std::vector<float> outA, outB, winA, winB;
    for (int pass = 0; pass < 2; pass++) {
      Host H(opts(0, 4096)); if (!H.h) return 1; sinePad(H);
      thunder_live_scope_spec ms; std::memset(&ms, 0, sizeof ms); ms.size = sizeof ms; ms.on = 1; ms.hz = 30; ms.frames = 1024; CHECK(H->scopeSet(ms) == 0, "master tap on");
      if (pass == 1) for (int t : {0, 3, 4, 31}) { thunder_live_tscope_spec s = spec(t, 1, 30, 1024); CHECK(H->trackScopeSet(s) == 0, "watch %d", t); }
      std::vector<float> L, R; int64_t fr = 0; H.run(L, R, 128 * 8, 128, fr);
      CHECK(H->noteOn(3, 0, 48.0, 1.0, -1, -1, 0, THUNDER_LIVE_NOW) == 0, "note.on");
      std::vector<float>& out = pass ? outB : outA; std::vector<float>& win = pass ? winB : winA; float m[8192];
      for (int i = 0; i < 200; i++) { H.run(L, R, 128, 128, fr); out.insert(out.end(), L.begin(), L.end()); out.insert(out.end(), R.begin(), R.end());
        thunder_live_scope o; std::memset(&o, 0, sizeof o); o.size = sizeof o; if (H->scopePoll(&o, m, 8192) == 1) win.insert(win.end(), m, m + o.frames);
        thunder_live_tscope t; std::memset(&t, 0, sizeof t); t.size = sizeof t; while (H->trackScopePoll(&t, m, 8192) == 1) {} }
    }
    CHECK(!outA.empty() && outA.size() == outB.size() && std::memcmp(outA.data(), outB.data(), outA.size() * sizeof(float)) == 0, "the master output is bit-identical");
    CHECK(!winA.empty() && winA.size() == winB.size() && std::memcmp(winA.data(), winB.data(), winA.size() * sizeof(float)) == 0, "the master tap's windows are bit-identical");
  }
  std::printf("track_scope: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
