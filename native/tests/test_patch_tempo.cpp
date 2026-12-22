// F4 (the native twin of web build 862, tests/patch-tempo.test.js): ctest `patch_tempo`. THE SONG OWNS THE TEMPO. A …waves / …chains patch saves a tempo of its own (its editor's tempo box, 120 unless set);
// in a hosted engine (EngineOptions::songTempo) that saved tempo is never taken when a patch is loaded or swapped in. As the web test, the tempo is MEASURED: a Clock at 1/16 into the output, the samples
// between its gates. The patch says 90 (or 60), the song 140.
//   (a) the yardstick, and the engines on their own (the option off): the patch's tempo is still the tempo (what the goldens and the editors rely on);
//   (b) the option on: loadPatch and the `patch` op keep the tempo and take the rest of the patch's transport (lpb, ticks);
//   (c) the two offline renders of a waves patch (waves_pre_render, waves_live_render: the second is every rendered …waves live pad of the native apps);
//   (d) the live waves runner: a new runner, and the Patch event (WavesLive::preparePatch);
//   (e) the live chains runner's Patch event; (f) the chains host: a fresh node and a patch swap by a second plan (a regression test: commit's applyTransport already did this).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "chains/chains.h"
#include "chains/chost.h"
#include "rt/json.h"
#include "waves/waves.h"

using namespace thunder;
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static const double SR = 48000; static const double SONG = 140, PATCH = 90;
struct Doc { JsonDoc d; Json r; explicit Doc(const std::string& t) { if (!d.parse(t)) { std::printf("FAIL bad test json: %s\n", t.c_str()); g_fail++; } r = d.root(); } };

// The samples between a Clock's gates: the middle one of the gaps between rising edges (the first edge is left out). -1: too few gates to measure.
static int period(const std::vector<float>& a, size_t from = 0) {
  std::vector<int> at; for (size_t i = std::max<size_t>(1, from); i < a.size(); i++) if (a[i] >= .25f && a[i - 1] < .25f) at.push_back((int)i);
  std::vector<int> d; for (size_t i = 2; i < at.size(); i++) d.push_back(at[i] - at[i - 1]);
  if (d.size() < 3) return -1;
  std::sort(d.begin(), d.end()); return d[d.size() >> 1];
}
static int want(double tempo) { return (int)std::lround(SR * 60 / tempo / 4); }
static bool near(int got, int w) { return got > 0 && std::abs(got - w) <= 2; }

static std::string tr(double tempo, double lpb = 4) { if (!(tempo > 0)) return ""; char b[120]; std::snprintf(b, sizeof b, "\"transport\":{\"tempo\":%g,\"lpb\":%g,\"ticks\":6,\"swing\":0},", tempo, lpb); return b; }
// A Clock at 1/16 into the output; `tempo` is the patch's own saved tempo (0: the patch has no transport).
static std::string wavesDoc(double tempo, double lpb = 4) {
  return "{\"format\":\"waves.patch\",\"version\":1," + tr(tempo, lpb) + "\"modules\":[{\"id\":\"k\",\"type\":\"clock\",\"params\":{\"div\":3}},{\"id\":\"o\",\"type\":\"out\",\"params\":{\"slot\":1,\"level\":1}}],"
         "\"cables\":[{\"from\":[\"k\",\"gate\"],\"to\":[\"o\",\"in\"]}]}";
}
static std::string chainsDoc(double tempo, int track = 1, double level = 1) {
  char m[200]; std::snprintf(m, sizeof m, "{\"id\":\"c\",\"type\":\"chainOut\",\"params\":{\"track\":%d,\"level\":%g}}", track, level);
  return "{\"format\":\"chains.patch\",\"version\":1,\"st2\":true,\"ti2\":true," + tr(tempo) + "\"modules\":[{\"id\":\"k\",\"type\":\"clock\",\"params\":{\"div\":3}}," + m + "],"
         "\"cables\":[{\"from\":[\"k\",\"gate\"],\"to\":[\"c\",\"in\"]}]}";
}
static std::vector<float> runWaves(waves::WavesEngine& e, int blocks) { std::vector<float> a; a.reserve((size_t)blocks * 128); for (int b = 0; b < blocks; b++) { e.process(128); const float* x = e.bus(1); a.insert(a.end(), x, x + 128); } return a; }
static std::vector<float> runChains(chains::ChainsEngine& e, int blocks) { std::vector<float> a; a.reserve((size_t)blocks * 128); for (int b = 0; b < blocks; b++) { e.process(128); const float* x = e.bus(1); a.insert(a.end(), x, x + 128); } return a; }

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  using waves::WavesEngine; using waves::WavesLive; using chains::ChainsEngine; using chains::ChainsLive;

  // ---- (a) the yardstick; the engines on their own ----
  {
    for (double t : {PATCH, SONG, 120.0}) { waves::EngineOptions o; o.transport.tempo = t; WavesEngine e(SR, o); Doc d(wavesDoc(0)); CHECK(e.loadPatch(d.r), "yardstick patch"); const int p = period(runWaves(e, 400)); CHECK(near(p, want(t)), "a waves Clock at %g: a gate every %d samples, expected %d", t, p, want(t)); }
    CHECK(want(PATCH) - want(SONG) > 2000, "90 and 140 are far apart");
    { waves::EngineOptions o; o.transport.tempo = SONG; WavesEngine e(SR, o); Doc d(wavesDoc(PATCH, 8)); CHECK(e.loadPatch(d.r), "patch"); const int p = period(runWaves(e, 400));
      CHECK(near(p, want(PATCH)) && e.transport().tempo == PATCH && e.transport().lpb == 8, "WavesEngine without songTempo: the patch's own tempo is the tempo (a gate every %d, expected %d)", p, want(PATCH)); }
    { chains::EngineOptions o; o.transport.tempo = SONG; o.transport.playing = true; ChainsEngine e(SR, o); Doc d(chainsDoc(PATCH)); CHECK(e.loadPatch(d.r), "chains patch: %s", e.lastError().c_str()); const int p = period(runChains(e, 400));
      CHECK(near(p, want(PATCH)) && e.transport().tempo == PATCH, "ChainsEngine without songTempo: the patch's own tempo is the tempo (a gate every %d, expected %d)", p, want(PATCH)); }
  }

  // ---- (b) the option on ----
  {
    waves::EngineOptions o; o.songTempo = true; o.transport.tempo = SONG; WavesEngine e(SR, o); Doc d(wavesDoc(PATCH, 8)); CHECK(e.loadPatch(d.r), "patch");
    CHECK(e.transport().tempo == SONG && e.transport().lpb == 8, "waves songTempo: loadPatch keeps the tempo (%g) and takes the patch's lpb (%g)", e.transport().tempo, e.transport().lpb);
    int p = period(runWaves(e, 400)); CHECK(near(p, want(SONG)), "waves songTempo: a gate every %d, expected %d", p, want(SONG));
    Doc m("{\"op\":\"patch\",\"value\":" + wavesDoc(60) + "}"); CHECK(e.handleMessage(m.r) && e.transport().tempo == SONG, "waves songTempo: the `patch` op keeps the tempo (%g)", e.transport().tempo);
    Doc t("{\"op\":\"transport\",\"value\":{\"tempo\":90}}"); e.handleMessage(t.r); p = period(runWaves(e, 400)); CHECK(near(p, want(PATCH)), "waves songTempo: a transport message is still followed (a gate every %d, expected %d)", p, want(PATCH));
  }
  {
    chains::EngineOptions o; o.songTempo = true; o.transport.tempo = SONG; o.transport.playing = true; ChainsEngine e(SR, o); Doc d(chainsDoc(PATCH)); CHECK(e.loadPatch(d.r), "chains patch");
    CHECK(e.transport().tempo == SONG && e.transport().playing, "chains songTempo: loadPatch keeps the tempo (%g)", e.transport().tempo);
    int p = period(runChains(e, 400)); CHECK(near(p, want(SONG)), "chains songTempo: a gate every %d, expected %d", p, want(SONG));
    const double n0 = e.transport().startN;
    Doc m("{\"op\":\"patch\",\"value\":" + chainsDoc(60) + "}"); CHECK(e.handleMessage(m.r) && e.transport().tempo == SONG, "chains songTempo: the `patch` op keeps the tempo (%g)", e.transport().tempo);
    CHECK(e.transport().playing && e.transport().startN == n0, "chains songTempo: the patch op does not restart the song for the modules");
    Doc t("{\"op\":\"transport\",\"value\":{\"tempo\":90}}"); e.handleMessage(t.r); p = period(runChains(e, 400)); CHECK(near(p, want(PATCH)), "chains songTempo: a transport message is still followed (a gate every %d, expected %d)", p, want(PATCH));
  }

  // ---- (c) the offline renders of a waves patch: the patch says 90, the song 140 ----
  {
    Doc d(wavesDoc(PATCH));
    waves::WavesPreArgs a; a.dur = 3; a.pA = 0; a.ptau = 1; a.tune = 0; a.vtune = 0; a.fine = 0; a.gate = 500; a.bus = 1; a.tempo = SONG; double rate = 0;
    const std::vector<float> pre = waves::waves_pre_render(d.r, a, &rate); int p = period(pre);
    CHECK(rate == 48000 && near(p, want(SONG)), "waves_pre_render: a gate every %d samples, expected %d (the song's 140; %d would be the patch's 90)", p, want(SONG), want(PATCH));
    waves::WavesLiveRenderArgs l; l.bus = 1; l.tune = 0; l.level = 0; l.drive = 0; l.vel = 100; l.hold = .5; l.bpm = SONG; l.sr = SR;
    const std::vector<float> lv = waves::waves_live_render(d.r, l); p = period(lv);
    CHECK(near(p, want(SONG)), "waves_live_render: a gate every %d samples, expected %d (the song's 140; %d would be the patch's 90)", p, want(SONG), want(PATCH));
    // from the first block: the Clock opens its first gate at sample 0 and the second a 1/16 at 140 later
    int first = -1; for (size_t i = 1; i < lv.size() && first < 0; i++) if (lv[i] >= .25f && lv[i - 1] < .25f) first = (int)i;
    CHECK(lv.size() > 1 && lv[0] >= .25f && near(first, want(SONG)), "waves_live_render: the tempo is the song's before the first block (second gate at %d, expected %d)", first, want(SONG));
    Doc d0(wavesDoc(0)); l.bpm = PATCH; p = period(waves::waves_live_render(d0.r, l)); CHECK(near(p, want(PATCH)), "waves_live_render at 90 (no saved transport): a gate every %d, expected %d", p, want(PATCH));
  }

  // ---- (d) the live waves runner: a new runner at the song's tempo, and the Patch event ----
  {
    WavesLive w(SR, 8); CHECK(w.valid(), "runner"); Doc d(wavesDoc(PATCH)), d2(wavesDoc(60));
    CHECK(w.engine().loadPatch(d.r), "the runner's patch");   // as the live pool makes a runner (live_pool.cpp, live_host.cpp)
    CHECK(w.engine().transport().tempo == 120, "a new runner: 120 until the Tempo event, not the patch's saved %g (got %g)", PATCH, w.engine().transport().tempo);
    waves::LiveEvent e; e.kind = waves::LiveEvent::Tempo; e.at = 0; e.a = SONG; CHECK(w.post(e), "post Tempo");
    std::vector<float> L((size_t)128 * 400), R(L.size()); w.process(L.data(), R.data(), (int)L.size());
    int p = period(L); CHECK(near(p, want(SONG)), "waves live, a new runner: a gate every %d, expected %d", p, want(SONG));
    CHECK(w.preparePatch(d2.r, w.enginePos() + 256), "preparePatch"); w.process(L.data(), R.data(), (int)L.size()); w.collectRetired();
    p = period(L, 2048); CHECK(near(p, want(SONG)) && w.engine().transport().tempo == SONG, "waves live, after the Patch event (a patch saved at 60): tempo %g, a gate every %d, expected %d", w.engine().transport().tempo, p, want(SONG));
    e.at = w.enginePos(); e.a = PATCH; w.post(e); w.process(L.data(), R.data(), (int)L.size());
    p = period(L, 2048); CHECK(near(p, want(PATCH)), "waves live: a Tempo event is still followed (a gate every %d, expected %d)", p, want(PATCH));
  }

  // ---- (e) the live chains runner: the Patch event ----
  {
    ChainsLive w(SR, 0); CHECK(w.valid(), "chains runner"); Doc d(chainsDoc(PATCH)), d2(chainsDoc(60, 1, .9));
    CHECK(w.loadPatch(d.r), "the runner's patch");
    chains::ChainsEvent e; e.kind = chains::ChainsEvent::Tempo; e.at = 0; e.a = SONG; CHECK(w.post(e), "post Tempo"); e.kind = chains::ChainsEvent::Playing; e.a = 1; CHECK(w.post(e), "post Playing");
    std::vector<float> L((size_t)128 * 400), R(L.size()), z(128, 0.f);
    auto run = [&] { for (int b = 0; b < 400; b++) { chains::NodeIn in; in.inL = z.data(); in.inR = z.data(); chains::NodeOut out; out.L = &L[(size_t)b * 128]; out.R = &R[(size_t)b * 128]; w.process(in, out, 128); w.service(); } };
    run(); int p = period(L); CHECK(near(p, want(SONG)), "chains live: a gate every %d, expected %d", p, want(SONG));
    CHECK(w.preparePatch(d2.r, w.enginePos() + 256), "chains preparePatch"); run();
    p = period(L, 2048); CHECK(near(p, want(SONG)) && w.node().engine().transport().tempo == SONG, "chains live, after the Patch event (a patch saved at 60): tempo %g, a gate every %d, expected %d", w.node().engine().transport().tempo, p, want(SONG));
  }

  // ---- (f) the chains host (the song's chains): a fresh node and a patch swap; an offline host plays from sample 0 ----
  {
    bool on[kSongNT]; for (int t = 0; t < kSongNT; t++) on[t] = t == 3;
    ChainsHost h(SR); std::unique_ptr<Mixer> mix(new Mixer(SR, 128)); ChainsSongTransport tp; tp.tempo = SONG; tp.lpb = 4; tp.ticks = 6;
    Doc d(chainsDoc(PATCH, 4)), d2(chainsDoc(60, 4, .9));
    std::unique_ptr<ChainsPlan> p1(h.plan(d.r, on, 0xffffffffu, tp)); CHECK(p1 != nullptr && p1->refused() == 0, "plan 1");
    std::vector<float> a((size_t)128 * 400), r(128); int q = 0;
    auto run = [&] { for (int b = 0; b < 400; b++, q++) { std::fill(a.begin() + b * 128, a.begin() + b * 128 + 128, 0.f); std::fill(r.begin(), r.end(), 0.f); ChainsHost::hook(&h, 3, &a[(size_t)b * 128], r.data(), 128, q * 128 / SR, nullptr, 0); } };
    if (p1) {
      h.commit(p1.get(), *mix); h.settle(p1.get());
      CHECK(h.node(3) != nullptr, "the bus track has a node");
      if (h.node(3)) {
        CHECK(h.node(3)->engine().transport().tempo == SONG && h.node(3)->engine().transport().playing, "chains host: tempo %g and playing before block 0", h.node(3)->engine().transport().tempo);
        run(); int p = period(a); CHECK(near(p, want(SONG)), "chains host, a fresh node: a gate every %d, expected %d", p, want(SONG));
        int first = -1; for (size_t i = 1; i < a.size() && first < 0; i++) if (a[i] >= .25f && a[i - 1] < .25f) first = (int)i;
        CHECK(a[0] >= .25f && near(first, want(SONG)), "chains host: on the song's tempo from the first sample (second gate at %d, expected %d)", first, want(SONG));
        std::unique_ptr<ChainsPlan> p2(h.plan(d2.r, on, 0xffffffffu, tp)); CHECK(p2 != nullptr && p2->refused() == 0, "plan 2");
        if (p2) { h.commit(p2.get(), *mix); h.settle(p2.get()); CHECK(p2->retiredPatches() == 1 && p2->retiredNodes() == 0, "plan 2 swapped the patch of the same node");
          CHECK(h.node(3)->engine().transport().tempo == SONG, "chains host: the tempo after the swap is %g", h.node(3)->engine().transport().tempo);
          run(); p = period(a, 2048); CHECK(near(p, want(SONG)), "chains host, after a patch swap (a patch saved at 60): a gate every %d, expected %d", p, want(SONG)); }
      }
    }
  }

  if (g_fail) { std::printf("patch_tempo: %d FAILED\n", g_fail); return 1; }
  std::printf("patch_tempo: all passed\n"); return 0;
}
