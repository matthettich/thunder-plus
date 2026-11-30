// F4d step 3 (docs/port/SCREENOFF-NOTES.md, "the render-ahead thread"): the ring and LiveEngine's renderer thread, with no Android in them.
//   1. AheadRing alone: wrap, a short read, no room, discard; a writer and a reader thread against a ramp (every sample once, in order).
//   2. BIT FOR BIT: an engine with renderAhead (the renderer thread fills the ring, a fake callback of mixed sizes copies) against an engine on the direct path, same song (ELECTRO),
//      same commands at the same quantum: the same samples.
//   3. A parked renderer: the callback gets what is left, then zeros and counts; the host frame stands still; after unpark the audio continues at the exact sample.
//   4. The depth while running (setAhead), the target's floor from the callback size, discardRing.
//   5. The wake: a callback's read wakes the renderer through the futex (not the 20 ms backstop); engineCalls counts process calls, audioCalls device callbacks.
//   6. Stop and destroy with the renderer parked; a parked engine after stopThreads; silence after destroy.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ahead_ring.h"
#include "live_engine.h"
#include "pad_filler.h"
#include "rt/json.h"
#ifdef THUNDER_HAVE_LXR
#include "thunder/lxr_module.h"
#endif

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string readFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
static int64_t nowNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
template <class F> static bool waitFor(F f, int ms) { const int64_t end = nowNs() + (int64_t)ms * 1000000LL; while (!f()) { if (nowNs() > end) return false; std::this_thread::yield(); } return true; }

using namespace tpa;

// song + pads + play, through the control thread. The pads' blocks pass to the engine (so each engine gets its own PadSet).
static int loadAndPlay(LiveEngine& E, std::string_view songT, PadSet& ps) {
  char e[200] = {0};
  int rc = E.call([&](thunder_live* L) { return thunder_live_song_publish(L, (const uint8_t*)songT.data(), songT.size(), nullptr, 0, 1, e, sizeof e); }, 20000);
  if (rc) { std::printf("song_publish %d %s\n", rc, e); return rc; }
  rc = E.call([&](thunder_live* L) -> int {
    for (auto& p : ps.pads) {
      if (p.kitDone) continue;
      if (p.block) { int r = thunder_live_pad_take(L, p.slot, p.block, 0, p.frames, 48000.0); if (r) return r; p.block = nullptr; }
      int r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r;
      p.kitDone = true;
    }
    return thunder_live_pads_publish(L);
  }, 20000);
  if (rc) { std::printf("pads %d\n", rc); return rc; }
  return E.call([&](thunder_live* L) { thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = THUNDER_LIVE_NOW; po.pdc_mode = 1; po.random_seed = 0x2545F491u; return thunder_live_play(L, &po); }, 20000);
}

int main() {
  // 1. the ring alone
  {
    AheadRing R; R.init(1000);
    CHECK(R.capacity() == 1024 && R.fill() == 0 && R.avail() == 0, "capacity %d", R.capacity());
    std::vector<float> l(700), r(700), o(2 * 1024);
    uint64_t wn = 0, rn = 0; bool ok = true;
    auto put = [&](int n) { for (int i = 0; i < n; i++) { l[i] = (float)(wn + i); r[i] = -(float)(wn + i); } const bool b = R.push(l.data(), r.data(), n); if (b) wn += n; return b; };
    auto get = [&](int n) { const int k = R.pop(o.data(), n); for (int i = 0; i < k; i++) if (o[2 * i] != (float)(rn + i) || o[2 * i + 1] != -(float)(rn + i)) ok = false; rn += k; return k; };
    CHECK(put(700) && R.fill() == 700, "push 700");
    CHECK(!put(400) && R.fill() == 700, "no room: nothing written");
    CHECK(get(500) == 500 && R.fill() == 200, "pop 500");
    CHECK(put(700) && R.fill() == 900, "push across the wrap");
    CHECK(get(1024) == 900 && R.fill() == 0 && ok, "a short read gives what there is, in order (across the wrap)");
    CHECK(get(10) == 0, "empty");
    CHECK(put(128) && R.discard() == 128 && R.fill() == 0 && R.readPos() == R.written() && R.written() == wn, "discard: read jumps to written");
    rn = wn;
    for (int k = 0; k < 2000; k++) { CHECK(put(128), "push"); if (get(37 + k % 200) < 0) ok = false; while (R.fill() > 600) get(128); }
    CHECK(ok, "ramp intact after 2000 rounds");
    // two threads
    AheadRing T; T.init(2048);
    const uint64_t total = 3000000; std::atomic<bool> bad{false};
    std::thread w([&] { std::vector<float> a(128), b(128); uint64_t n = 0; while (n < total) { if (T.fill() + 128 <= 2048 - 128) { for (int i = 0; i < 128; i++) { a[i] = (float)((n + i) & 0xffffff); b[i] = (float)((n + i) % 977); } if (!T.push(a.data(), b.data(), 128)) bad = true; n += 128; } else std::this_thread::yield(); } });
    { std::vector<float> ob(2 * 512); uint64_t n = 0; int sz = 1;
      while (n < total) { const int k = T.pop(ob.data(), sz); for (int i = 0; i < k; i++) if (ob[2 * i] != (float)((n + i) & 0xffffff) || ob[2 * i + 1] != (float)((n + i) % 977)) bad = true; n += k; sz = sz % 509 + 1; if (!k) std::this_thread::yield(); } }
    w.join();
    CHECK(!bad.load() && T.fill() <= 128, "two threads: every sample once, in order");
  }

  // the song
#ifdef THUNDER_HAVE_LXR
  thunder_lxr_module_register();
#endif
  const std::string root = THUNDER_ROOT;
  const std::string proj = readFile(root + "/sounds/ELECTRO.thunder");
  CHECK(!proj.empty(), "sounds/ELECTRO.thunder not found");
  const std::string_view songT = extractMember(proj, "song"), kitT = extractMember(proj, "kit");
  double bpm = 120, lpb = 4;
  { thunder::JsonDoc sd; CHECK(sd.parse(songT), "song parses"); bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); }
  PadSet psA, psD;
  CHECK(renderPads(kitT, bpm, lpb, 48000, &psA) && renderPads(kitT, bpm, lpb, 48000, &psD), "renderPads");

  // 2. bit for bit against the direct path
  LiveEngine A, D; std::string err;
  LiveEngine::Config ca; ca.sampleRate = 48000; ca.maxBlock = 1024; ca.renderAhead = true; ca.aheadQuanta = 4;
  LiveEngine::Config cd = ca; cd.renderAhead = false;
  CHECK(A.create(ca, &err), "create ahead: %s", err.c_str());
  CHECK(D.create(cd, &err), "create direct: %s", err.c_str());
  CHECK(A.renderAhead() && !D.renderAhead() && A.ahead() == 4 && A.aheadTarget() == 512 && D.aheadTarget() == 0, "modes; target %d", A.aheadTarget());
  A.startThreads(); D.startThreads();
  CHECK(waitFor([&] { return A.ringFill() == 512; }, 3000), "the renderer fills the ring to its target with no callback: fill %d", A.ringFill());
  A.parkRenderer();
  const int64_t K = A.engineCalls();   // quanta rendered before the song: the direct engine renders the same number, so both meet the commands at the same quantum
  CHECK(K == 4 && A.audioCalls() == 0, "4 quanta rendered, no device callback: %lld / %lld", (long long)K, (long long)A.audioCalls());
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(A.engineCalls() == K, "a parked renderer makes no process call");
  { std::vector<float> o(2 * 128); for (int64_t k = 0; k < K; k++) D.render(o.data(), 128, 0); }
  CHECK(loadAndPlay(A, songT, psA) == 0, "load + play on the parked ahead engine (no process call needed)");
  CHECK(loadAndPlay(D, songT, psD) == 0, "load + play on the direct engine");
  const int N = 48000 * 6;
  std::vector<float> refD(2 * (size_t)N + 2 * 4096), gotA;
  for (int at = 0; at < N + 4096; at += 128) D.render(refD.data() + 2 * (size_t)at, 128, 0);
  A.setAhead(6);   // 768 frames: a first 480-frame callback finds its frames (at depth 4 the fill rests in 385 .. 512 until a callback of that size has been SEEN; on a device that first one is short, once)
  A.unparkRenderer();
  {
    const int sizes[] = {96, 96, 37, 480, 96, 128, 1, 96, 200, 96};
    std::vector<float> o(2 * 480); int si = 0; int64_t wall = 1000000000LL;
    gotA.reserve(2 * (size_t)N + 2 * 512);
    // the first K quanta of both are the silence before the song: skip the ring's
    { std::vector<float> s(2 * 128); for (int64_t k = 0; k < K; k++) { A.render(s.data(), 128, wall); for (float v : s) CHECK(v == 0.f, "pre-song silence"); } }
    while ((int)(gotA.size() / 2) < N) {
      const int n = sizes[si++ % 10];
      if (!waitFor([&] { return A.ringFill() >= n; }, 5000)) { CHECK(false, "the renderer stalled: fill %d, want %d", A.ringFill(), n); break; }
      A.render(o.data(), n, wall); wall += (int64_t)n * 1000000000LL / 48000;
      gotA.insert(gotA.end(), o.begin(), o.begin() + 2 * n);
    }
  }
  {
    const size_t n = std::min(gotA.size(), (size_t)2 * N);
    size_t firstDiff = n; double pk = 0;
    for (size_t i = 0; i < n; i++) { if (std::memcmp(&gotA[i], &refD[i], sizeof(float)) != 0) { firstDiff = i; break; } pk = std::max(pk, (double)std::fabs(gotA[i])); }
    CHECK(firstDiff == n, "ahead != direct at sample %zu (frame %zu): %g vs %g", firstDiff, firstDiff / 2, firstDiff < n ? (double)gotA[firstDiff] : 0.0, firstDiff < n ? (double)refD[firstDiff] : 0.0);
    CHECK(pk > 0.01, "the song is audible: peak %g", pk);
    A.setAhead(4);
    A.parkRenderer();   // the counters below are compared with each other: no quantum may run between the reads (section 3 parks again: a second park returns at once)
    const AheadStats st = A.aheadStats(false);
    CHECK(st.on && st.shortReads == 0 && st.shortFrames == 0, "no short read while the callback waits for its frames: %llu", (unsigned long long)st.shortReads);
    CHECK(st.cbMax == 480 && st.target == 768 && A.aheadTarget() == 768, "the target follows the largest callback at depth 4: 480 -> 4 quanta + 2 = 768, got %d (cbMax %d)", st.target, st.cbMax);
    CHECK(st.quanta == (uint64_t)A.engineCalls() && st.loadAvg > 0 && st.loadPeak > 0, "renderer figures: quanta %llu load %.3f", (unsigned long long)st.quanta, st.loadAvg);
    std::printf("ahead: %zu frames bit-identical to the direct path; renderer load avg %.0f %% peak %.0f %% of real time (this machine), fill min %d\n", n / 2, 100 * st.loadAvg, 100 * st.loadPeak, st.fillMin);
  }

  // 3. parked: what is left, then zeros and counts; the host frame stands still; after unpark the exact next sample
  {
    size_t done = gotA.size() / 2;   // frames of the song read so far (after the K silent quanta)
    A.parkRenderer();
    const int left = A.ringFill();
    const int64_t h0 = A.hostFrameNow();
    CHECK(h0 == (int64_t)done + K * 128, "the host frame is the ring's read position: %lld, read %zu + %lld", (long long)h0, done, (long long)K * 128);
    std::vector<float> o(2 * 96);
    int real = 0, zeroCalls = 0; const uint64_t s0 = A.shortReads();
    for (int k = 0; k < 40; k++) {
      const int64_t before = A.hostFrameNow();
      std::fill(o.begin(), o.end(), 9.f);
      A.render(o.data(), 96, 5000000000LL + k);
      const int n = (int)(A.hostFrameNow() - before);
      for (int i = 0; i < 2 * n; i++) if (std::memcmp(&o[i], &refD[2 * done + i], sizeof(float)) != 0) { CHECK(false, "parked: frame %zu differs", done + i / 2); break; }
      for (int i = 2 * n; i < 2 * 96; i++) if (o[i] != 0.f) { CHECK(false, "parked: the missing frames are not zeros"); break; }
      done += n; real += n; if (n == 0) zeroCalls++;
    }
    const AheadStats st = A.aheadStats(false);
    CHECK(real == left && zeroCalls >= 30, "parked: %d real frames of %d left, %d all-zero callbacks", real, left, zeroCalls);
    CHECK(st.shortReads - s0 == (uint64_t)(40 - left / 96) && st.shortFrames == (uint64_t)(40 * 96 - left), "short reads %llu, frames %llu (left %d)", (unsigned long long)(st.shortReads - s0), (unsigned long long)st.shortFrames, left);
    CHECK(A.hostFrameNow() == h0 + left && st.parked && st.fill == 0, "the host frame stopped at the last real sample");
    CHECK(A.hostFrameAt(5000000000LL + 39 + 10000000LL) == A.hostFrameNow() + 480, "hostFrameAt: the last callback's frame plus the time since: %lld", (long long)A.hostFrameAt(5000000000LL + 39 + 10000000LL));
    A.unparkRenderer();
    CHECK(waitFor([&] { return A.ringFill() == 768; }, 3000), "refilled to the target after unpark: %d", A.ringFill());
    for (int k = 0; k < 20; k++) {
      waitFor([&] { return A.ringFill() >= 96; }, 3000);
      A.render(o.data(), 96, 6000000000LL);
      CHECK(std::memcmp(o.data(), &refD[2 * done], sizeof(float) * 2 * 96) == 0, "after the gap the audio continues at the exact sample (frame %zu)", done);
      done += 96;
    }
    CHECK(A.aheadStats(false).shortFrames == st.shortFrames, "no short read after the refill");
  }

  // 4. the depth while running, the floor, discard
  {
    CHECK(A.setAhead(1) == 2 && A.setAhead(100) == 64 && A.setAhead(12) == 12 && A.ahead() == 12, "setAhead clamps to 2 .. 64");
    CHECK(A.aheadTarget() == 12 * 128, "target %d", A.aheadTarget());
    CHECK(waitFor([&] { return A.ringFill() == 12 * 128; }, 3000), "a deeper target is filled without a callback: %d", A.ringFill());
    A.setAhead(2);
    CHECK(A.aheadTarget() == 768, "the floor is the largest callback (480 -> 512) + 2 quanta: %d", A.aheadTarget());
    A.parkRenderer();
    const int64_t w = A.hostFrameNow() + A.ringFill();
    CHECK(A.discardRing() == 12 * 128 && A.ringFill() == 0 && A.hostFrameNow() == w, "discard: the host frame skips to the write position");
    CHECK(A.aheadTarget() == 256, "a new stream's callbacks are measured afresh: target %d", A.aheadTarget());
    A.unparkRenderer();
    CHECK(waitFor([&] { return A.ringFill() == 256; }, 3000), "depth 2: fill %d", A.ringFill());
    A.setAhead(4);
    CHECK(waitFor([&] { return A.ringFill() == 512; }, 3000), "depth 4 again: fill %d", A.ringFill());
    // the shell's background floor: deeper while it is set, the user's depth untouched, and the ring drains back by itself when it is lifted
    A.setAheadFloor(24);
    CHECK(A.ahead() == 4 && A.aheadTarget() == 24 * 128 && A.aheadStats(false).floor == 24, "floor 24: target %d", A.aheadTarget());
    CHECK(waitFor([&] { return A.aheadFull(); }, 3000), "aheadFull after the floor was raised (what a play boost waits for): fill %d", A.ringFill());
    CHECK(waitFor([&] { return A.ringFill() == 24 * 128; }, 3000), "the floor is filled: %d", A.ringFill());
    CHECK(A.aheadFull(), "full at the floor");
    A.setAheadFloor(0);
    CHECK(A.aheadTarget() == 512, "floor lifted: target %d", A.aheadTarget());
    { const int64_t c0 = A.engineCalls(); std::vector<float> o(2 * 128); int reads = 0;
      while (A.ringFill() > 512 && reads < 100) { A.render(o.data(), 128, 7000000000LL); reads++; }
      CHECK(reads == 20 && A.engineCalls() == c0, "the ring drained to the depth by reads alone (%d reads, %lld quanta rendered meanwhile)", reads, (long long)(A.engineCalls() - c0));
      CHECK(waitFor([&] { return A.ringFill() == 512; }, 3000) && A.aheadStats(false).shortReads == A.shortReads(), "and holds there: %d", A.ringFill()); }
    // (parked: a renderer woken by this floor of 64 quanta renders past the depth before the floor is lifted again. The wait test below then stamped its SECOND read (+50 ms), not the first: "0.0 ms", CI of PR #398;
    //  and part 5's first reads needed no new quantum: "no process call after a read", CI of PR #397)
    A.parkRenderer(); A.setAheadFloor(1000); CHECK(A.aheadStats(false).floor == 64, "the floor is clamped"); A.setAheadFloor(0); A.unparkRenderer();
    // the wait figure: callbacks keep coming while the renderer is held (parked here), and the wait is counted from the FIRST one that left the ring short, not from the last
    { CHECK(waitFor([&] { return A.ringFill() == 512; }, 3000), "full before the wait test"); (void)A.aheadStats(true);
      A.parkRenderer(); std::vector<float> o(2 * 128); const int64_t base = nowNs();
      for (int k = 0; k < 4; k++) A.render(o.data(), 128, base + (int64_t)k * 50000000LL);   // reads at +0, +50, +100, +150 ms on the engine's own clock (steady_clock is CLOCK_MONOTONIC here)
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      A.unparkRenderer(); CHECK(waitFor([&] { return A.ringFill() == 512; }, 3000), "refilled");
      const AheadStats w = A.aheadStats(true);
      CHECK(w.wakeNs >= 25000000LL && w.wakeMaxNs >= w.wakeNs, "the wait is counted from the first short callback: %.1f ms (at least the 30 ms the renderer was held)", (double)w.wakeNs * 1e-6); }
  }

  // 5. the wake: a read wakes the renderer (well inside the 20 ms backstop); the two counters
  {
    std::vector<float> o(2 * 128); std::vector<double> ms;
    for (int k = 0; k < 60; k++) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));   // the renderer is asleep on a full ring
      const int64_t c0 = A.engineCalls(), a0 = A.audioCalls(), t0 = nowNs();
      A.render(o.data(), 128, t0);
      CHECK(A.audioCalls() == a0 + 1, "one device callback");
      if (!waitFor([&] { return A.engineCalls() > c0; }, 2000)) { CHECK(false, "no process call after a read"); break; }
      ms.push_back((double)(nowNs() - t0) * 1e-6);
    }
    std::sort(ms.begin(), ms.end());
    const double med = ms.empty() ? 1e9 : ms[ms.size() / 2];
    // the time includes the quantum itself: judged only where a quantum is quick (a sanitizer build renders slower than real time; the figure is printed all the same)
    const bool quick = A.aheadStats(false).loadAvg < 0.5;
    CHECK(!quick || med < 8.0, "the callback's wake reaches the renderer: median %.2f ms from the read to the next quantum (the backstop alone would be ~10)", med);
    std::printf("wake: median %.2f ms, worst %.2f ms from a read to the next rendered quantum (this machine)\n", med, ms.empty() ? 0.0 : ms.back());
    // a control call still goes through (the control thread waits on process calls, not on device callbacks)
    CHECK(A.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }) == 0, "stop");
  }

  // 6. stop / destroy parked; the direct engine as before
  {
    A.parkRenderer();
    A.parkRenderer();   // a second park while parked returns
    const int64_t t0 = nowNs();
    A.stopThreads();
    CHECK(nowNs() - t0 < 2000000000LL, "stopThreads with a parked renderer returns");
    A.parkRenderer(); A.unparkRenderer();   // no threads: both return
    std::vector<float> o(2 * 96, 1.f);
    A.render(o.data(), 96, 0);   // the stream may still call while the shell tears down: the ring is still there
    A.destroy();
    std::fill(o.begin(), o.end(), 1.f); A.render(o.data(), 96, 0);
    float s = 0; for (float v : o) s += std::fabs(v); CHECK(s == 0.f, "silence after destroy");
    CHECK(A.aheadTarget() == 0 && A.ringFill() == 0, "no ring after destroy");
    CHECK(!A.aheadStats(true).on, "no ring figures after destroy");
    { LiveEngine S; LiveEngine::Config cs; cs.sampleRate = 48000; cs.maxBlock = 64; cs.renderAhead = true; CHECK(S.create(cs, &err), "create: %s", err.c_str()); S.startThreads();   // a callback limit under one quantum: the renderer still gets its quanta
      CHECK(waitFor([&] { return S.ringFill() == 512; }, 3000) && S.call([](thunder_live* L) { thunder_live_stats t; std::memset(&t, 0, sizeof t); t.size = sizeof t; return thunder_live_stats_get(L, &t) == 0 && t.quanta >= 4 ? 0 : -1; }) == 0, "maxBlock 64 with renderAhead: the core ran the quanta");
      S.stopThreads(); S.destroy(); }
    D.stopThreads(); D.destroy();
  }
  // a second life: create again in ring mode, start, stop unparked while a callback thread reads
  {
    LiveEngine B; LiveEngine::Config cb; cb.sampleRate = 48000; cb.renderAhead = true; cb.aheadQuanta = 3;
    CHECK(B.create(cb, &err), "create: %s", err.c_str());
    B.startThreads();
    std::atomic<bool> stop{false};
    std::thread cbk([&] { std::vector<float> o(2 * 96); while (!stop.load()) { B.render(o.data(), 96, nowNs()); std::this_thread::sleep_for(std::chrono::milliseconds(2)); } });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const AheadStats st = B.aheadStats(true);
    CHECK(st.quanta > 50 && st.target == 384, "running at depth 3: %llu quanta, target %d", (unsigned long long)st.quanta, st.target);
    for (int k = 0; k < 20; k++) { B.parkRenderer(); B.unparkRenderer(); }
    stop = true; cbk.join();
    B.stopThreads(); B.destroy();
  }
  std::printf(g_fail ? "test_android_render_ahead: %d FAILED\n" : "test_android_render_ahead: all passed\n", g_fail);
  return g_fail ? 1 : 0;
}
