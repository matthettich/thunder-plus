// F4d step 3 (docs/port/SCREENOFF-NOTES.md, "the render-ahead thread"): the ring and LiveEngine's renderer thread, with no Android in them.
//   1. AheadRing alone: wrap, a short read, no room, discard; a writer and a reader thread against a ramp (every sample once, in order).
//   2. BIT FOR BIT: an engine with renderAhead (the renderer thread fills the ring, a fake callback of mixed sizes copies) against an engine on the direct path, same song (ELECTRO),
//      same commands at the same quantum: the same samples.
//   3. A parked renderer: the callback gets what is left, then zeros and counts; the host frame stands still; after unpark the audio continues at the exact sample.
//   4. The depth while running (setAhead), the target's floor from the callback size, discardRing.
//   5. The wake: a callback's read wakes the renderer through the futex (not the 20 ms backstop); engineCalls counts process calls, audioCalls device callbacks.
//   6. Stop and destroy with the renderer parked; a parked engine after stopThreads; silence after destroy.
//   7. (30 Nov) CATCH-UP: raising the floor calls RendererHooks::pace(on) once, reaching it pace(off) once (on the renderer thread); ordinary reads, a steady background ring drained by
//      callbacks and refilled, and a lifted floor never start one; the counts and times in AheadStats.
//   9. (1 Dec) the HIDDEN floor of 144 quanta (384 ms): floorOf, the ring holds it, one catch-up to reach it, no flapping while callbacks drain and the renderer refills, a stall of 300 ms is one catch-up, the ring
//      shrinks by reads alone when the app comes back (144 -> 48 -> 0) with no quantum rendered, the hidden short-read counts and the renderer's longest gap under target while hidden.
//  10. (2 Dec) coresToUse: which CPUs the renderer may use (uniform / unreadable / single class = no change; 2 little + 5 mid + 1 prime = the six; an already restricted mask; never empty).
//   0. (30 Nov, build 1010's click switching apps) ShortReadFade alone, against a sine: full reads bit-identical, and no sample-to-sample step above the signal's own plus a fade
//      step across forced short reads of every shape (a gap inside a callback, a gap at a callback's start, a gap inside the fade in, one-frame callbacks). Section 3 checks it in the engine.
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
#include "core_mask.h"
#include "floor_policy.h"
#include "short_read_fade.h"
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
  // 0. the short-read concealment alone: a 200 Hz sine at 0.9 (its own largest step 0.0236) read through a fake ring that delivers `n` of each callback's frames
  {
    const double kSr = 48000; const float amp = 0.9f;
    auto sig = [&](uint64_t k) { return amp * (float)std::sin(2.0 * M_PI * 200.0 * (double)k / kSr); };
    ShortReadFade F; F.init(kSr);
    CHECK(F.length() == 120 && F.idle(), "2.5 ms at 48 kHz = 120 frames: %d", F.length());
    const float natural = (float)(amp * 2.0 * M_PI * 200.0 / kSr), limit = natural + amp / (float)F.length() + 1e-5f;
    // (callback size, frames the ring has) in order; the read position moves only by what was delivered, as the host frame does
    const int plan[][2] = {{96, 96}, {96, 96}, {96, 96}, {96, 50}, {96, 0}, {96, 0}, {96, 96}, {96, 96}, {96, 96},   // a gap inside a callback, then two empty ones
                           {96, 96}, {96, 0}, {96, 96}, {96, 96}, {96, 96},                                         // a gap at a callback's start (the previous one was full)
                           {96, 0}, {96, 30}, {96, 10}, {96, 96}, {96, 96}, {96, 96},                               // a short read inside the fade in
                           {16, 0}, {96, 96}, {96, 96},                                                             // a gap shorter than the fade
                           {1, 1}, {1, 0}, {1, 0}, {1, 1}, {1, 1}, {1, 0}, {1, 1}, {96, 96}, {96, 96}, {96, 96},   // one-frame callbacks
                           {480, 400}, {480, 480}, {480, 480}};                                                     // a large callback, a long fade room
    uint64_t pos = 0; float prevL = 0.f, prevR = 0.f, worst = 0.f, hardCut = 0.f; bool exactBefore = true, exactAfter = true, zerosAfterTail = true; int sinceShort = 1 << 20, gapRun = 0;
    std::vector<float> o(2 * 480);
    for (auto& pl : plan) {
      const int fr = pl[0], n = pl[1];
      for (int i = 0; i < n; i++) { o[2 * i] = sig(pos + i); o[2 * i + 1] = -0.5f * sig(pos + i); }
      std::fill(o.begin() + 2 * n, o.begin() + 2 * fr, 0.f);
      if (n < fr && n > 0) hardCut = std::max(hardCut, std::fabs(sig(pos + n - 1)));
      const bool before = F.idle() && n == fr && sinceShort > (1 << 19);
      F.apply(o.data(), fr, n);
      for (int i = 0; i < fr; i++) {
        worst = std::max(worst, std::max(std::fabs(o[2 * i] - prevL), std::fabs(o[2 * i + 1] - prevR)));
        prevL = o[2 * i]; prevR = o[2 * i + 1];
        if (i < n) {
          if (gapRun > 0) { gapRun = 0; sinceShort = 1; } else sinceShort++;
          const bool exact = o[2 * i] == sig(pos + i) && o[2 * i + 1] == -0.5f * sig(pos + i);
          if (before && !exact) exactBefore = false;
          if (sinceShort > F.length() + 2 && n == fr && !exact) exactAfter = false;
        } else {
          gapRun++; if (gapRun > F.length() + 1 && (o[2 * i] != 0.f || o[2 * i + 1] != 0.f)) zerosAfterTail = false;
        }
      }
      pos += (uint64_t)n;
    }
    CHECK(exactBefore, "full reads before any short read are bit-identical");
    CHECK(exactAfter, "full reads once the fade in has finished are bit-identical");
    CHECK(zerosAfterTail, "after the tail a long gap is silence");
    CHECK(worst <= limit, "largest step across the short reads %.4f, allowed %.4f (the sine's own %.4f; a hard cut here was up to %.3f)", worst, limit, natural, hardCut);
    std::printf("fade: largest step %.4f across forced short reads (sine's own %.4f, a hard cut %.3f)\n", worst, natural, hardCut);
  }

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

  // 3. parked: what is left, then silence and counts; the host frame stands still; after unpark the next sample. 30 Nov: the cut is concealed (short_read_fade.h): the real frames of
  //    the callback that runs dry fade out, a short tail holds the last sample down to zero, the audio after the gap fades in over the fade's length, then is exact again. No step
  //    from one output sample to the next is larger than the song's own largest step here plus the fade's (peak / fade length): the hard cut it replaces is printed.
  {
    size_t done = gotA.size() / 2;   // frames of the song read so far (after the K silent quanta)
    const size_t done0 = done;
    const int fadeLen = 120;         // 2.5 ms at 48 kHz (ShortReadFade's default)
    A.parkRenderer();
    const int left = A.ringFill();
    const int64_t h0 = A.hostFrameNow();
    CHECK(h0 == (int64_t)done + K * 128, "the host frame is the ring's read position: %lld, read %zu + %lld", (long long)h0, done, (long long)K * 128);
    std::vector<float> o(2 * 96);
    float prevL = gotA[gotA.size() - 2], prevR = gotA[gotA.size() - 1], worst = 0.f;
    auto steps = [&](const float* b, int n) { for (int i = 0; i < n; i++) { worst = std::max(worst, std::max(std::fabs(b[2 * i] - prevL), std::fabs(b[2 * i + 1] - prevR))); prevL = b[2 * i]; prevR = b[2 * i + 1]; } };
    auto within = [](float got, float ref) { return std::fabs(got) <= std::fabs(ref) + 1e-7f && (got == 0.f || ref == 0.f || (got > 0.f) == (ref > 0.f)); };
    int real = 0, zeroCalls = 0, gapFrames = 0; const uint64_t s0 = A.shortReads(); float hardCut = 0.f;
    for (int k = 0; k < 40; k++) {
      const int64_t before = A.hostFrameNow();
      std::fill(o.begin(), o.end(), 9.f);
      A.render(o.data(), 96, 5000000000LL + k);
      const int n = (int)(A.hostFrameNow() - before);
      if (n == 96) { if (std::memcmp(o.data(), &refD[2 * done], sizeof(float) * 2 * 96) != 0) CHECK(false, "parked: a full read differs (frame %zu)", done); }
      else {
        if (n > 0) hardCut = std::max(hardCut, std::max(std::fabs(refD[2 * (done + n) - 2]), std::fabs(refD[2 * (done + n) - 1])));
        else if (gapFrames == 0) hardCut = std::max(hardCut, std::max(std::fabs(prevL), std::fabs(prevR)));
        for (int i = 0; i < 2 * n; i++) if (!within(o[i], refD[2 * done + i])) { CHECK(false, "parked: the fade out is not the song at a gain <= 1 (frame %zu: %g vs %g)", done + i / 2, (double)o[i], (double)refD[2 * done + i]); break; }
        for (int i = n; i < 96; i++, gapFrames++) if (gapFrames > fadeLen && (o[2 * i] != 0.f || o[2 * i + 1] != 0.f)) { CHECK(false, "parked: after the fade's tail the missing frames are not zeros"); break; }
      }
      steps(o.data(), 96);
      done += n; real += n; if (n == 0) zeroCalls++;
    }
    const AheadStats st = A.aheadStats(false);
    CHECK(real == left && zeroCalls >= 30, "parked: %d real frames of %d left, %d all-zero callbacks", real, left, zeroCalls);
    CHECK(st.shortReads - s0 == (uint64_t)(40 - left / 96) && st.shortFrames == (uint64_t)(40 * 96 - left), "short reads %llu, frames %llu (left %d)", (unsigned long long)(st.shortReads - s0), (unsigned long long)st.shortFrames, left);
    CHECK(A.hostFrameNow() == h0 + left && st.parked && st.fill == 0, "the host frame stopped at the last real sample");
    CHECK(A.hostFrameAt(5000000000LL + 39 + 10000000LL) == A.hostFrameNow() + 480, "hostFrameAt: the last callback's frame plus the time since: %lld", (long long)A.hostFrameAt(5000000000LL + 39 + 10000000LL));
    A.unparkRenderer();
    CHECK(waitFor([&] { return A.ringFill() == 768; }, 3000), "refilled to the target after unpark: %d", A.ringFill());
    int since = 0;
    for (int k = 0; k < 20; k++) {
      waitFor([&] { return A.ringFill() >= 96; }, 3000);
      A.render(o.data(), 96, 6000000000LL);
      for (int i = 0; i < 96; i++, since++) {
        const float* g = &o[2 * i]; const float* w = &refD[2 * (done + i)];
        if (since <= fadeLen + 1) { if (!within(g[0], w[0]) || !within(g[1], w[1])) { CHECK(false, "after the gap: the fade in is not the song at a gain <= 1 (frame %zu)", done + i); break; } }
        else if (std::memcmp(g, w, sizeof(float) * 2) != 0) { CHECK(false, "after the gap and its fade in the audio continues at the exact sample (frame %zu)", done + i); break; }
      }
      steps(o.data(), 96);
      done += 96;
    }
    CHECK(A.aheadStats(false).shortFrames == st.shortFrames, "no short read after the refill");
    float natural = 0.f, peak = 0.f;   // the song's own, over the frames around the gap
    for (size_t f = done0 - 256; f < done; f++) { for (int c = 0; c < 2; c++) { natural = std::max(natural, std::fabs(refD[2 * f + 2 + c] - refD[2 * f + c])); peak = std::max(peak, std::fabs(refD[2 * f + c])); } }
    const float limit = natural + peak / (float)fadeLen + 1e-5f;
    CHECK(worst <= limit, "largest output step across the short reads %.4f, allowed %.4f (the song's own %.4f, peak %.3f)", worst, limit, natural, peak);
    std::printf("short read in the engine: largest step %.4f (song's own %.4f here; the hard cut at the gap would have been %.4f)\n", worst, natural, hardCut);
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
    A.parkRenderer(); A.setAheadFloor(1000); CHECK(A.aheadStats(false).floor == LiveEngine::kFloorMax && LiveEngine::kFloorMax == 192, "the floor is clamped to kFloorMax (1 Dec: was kAheadMax = 64), not to the user's depth range"); A.setAheadFloor(0); A.unparkRenderer();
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
  // 7. catch-up edges
  {
    struct PaceLog { std::atomic<int> on{0}, off{0}, bad{0}; std::atomic<bool> state{false}; std::thread::id rid; std::atomic<bool> haveRid{false}; LiveEngine* eng = nullptr; std::atomic<bool> lift{false}; } pl;
    LiveEngine C; LiveEngine::Config cc; cc.sampleRate = 48000; cc.renderAhead = true; cc.aheadQuanta = 4;
    CHECK(C.create(cc, &err), "create: %s", err.c_str());
    RendererHooks h; h.user = &pl;
    h.start = [](void* u, int64_t) { auto* p = (PaceLog*)u; p->rid = std::this_thread::get_id(); p->haveRid = true; };
    h.pace = [](void* u, bool on, int64_t q) { auto* p = (PaceLog*)u; if (!p->haveRid.load() || std::this_thread::get_id() != p->rid || q <= 0 || on == p->state.load()) p->bad++; p->state = on; (on ? p->on : p->off)++; if (on && p->lift.load()) p->eng->setAheadFloor(0); };
    C.setRendererHooks(h);
    C.startThreads();
    CHECK(waitFor([&] { return C.ringFill() == 512; }, 3000), "catch-up engine filled: %d", C.ringFill());
    // ordinary reads at the user's depth (callbacks of 480: the target follows them) never start a catch-up
    std::vector<float> o(2 * 480);
    for (int k = 0; k < 40; k++) { waitFor([&] { return C.ringFill() >= 480; }, 3000); C.render(o.data(), 480, nowNs()); }
    CHECK(waitFor([&] { return C.aheadFull(); }, 3000), "full at depth");
    CHECK(pl.on == 0 && pl.off == 0 && C.aheadStats(false).catchups == 0, "no catch-up without a floor: on %d off %d", pl.on.load(), pl.off.load());
    // the floor raised (the app leaving the screen): one catch-up, ended when the ring reached the floor
    C.setAheadFloor(48);
    CHECK(waitFor([&] { return pl.off.load() == 1; }, 3000), "the catch-up ends at the floor: on %d off %d", pl.on.load(), pl.off.load());
    CHECK(pl.on == 1 && C.ringFill() + 128 > C.aheadTarget() && C.aheadTarget() == 48 * 128, "one catch-up to the floor: fill %d target %d", C.ringFill(), C.aheadTarget());
    { const AheadStats st = C.aheadStats(false); CHECK(st.catchups == 1 && !st.catching && st.catchupMaxNs > 0 && st.catchupLastNs == st.catchupMaxNs, "stats: %d catch-ups, longest %.2f ms", st.catchups, (double)st.catchupMaxNs * 1e-6); }
    // a steady background ring: callbacks drain a callback's worth, the renderer refills; no new catch-up
    for (int k = 0; k < 60; k++) { waitFor([&] { return C.aheadFull(); }, 3000); C.render(o.data(), 480, nowNs()); }   // (refilled before each read: a slow sanitizer build must not turn this into a real catch-up)
    CHECK(waitFor([&] { return C.aheadFull(); }, 3000), "full at the floor again");
    CHECK(pl.on == 1 && pl.off == 1, "a floor drained by callbacks does not flap: on %d off %d", pl.on.load(), pl.off.load());
    // lifted: no catch-up; raised again while parked: a second catch-up
    C.setAheadFloor(0);
    { std::vector<float> d(2 * 128); int reads = 0; while (C.ringFill() > 600 && reads < 100) { C.render(d.data(), 128, nowNs()); reads++; } }
    CHECK(pl.on == 1, "lifting the floor starts nothing");
    C.parkRenderer(); C.setAheadFloor(48); C.unparkRenderer();
    CHECK(waitFor([&] { return pl.off.load() == 2; }, 3000) && pl.on == 2, "a second raise: a second catch-up (on %d off %d)", pl.on.load(), pl.off.load());
    CHECK(pl.bad == 0, "pace: on the renderer thread, edges only, with the quantum's length (%d bad calls)", pl.bad.load());
    // (review) lifted WHILE catching up: the hook itself lifts the floor at the start of the catch-up (on the renderer thread, between quanta), so the ring cannot have reached it:
    // the catch-up ends by the lift, far below the floor
    C.setAheadFloor(0); { std::vector<float> d(2 * 128); int reads = 0; while (C.ringFill() > 600 && reads < 100) { C.render(d.data(), 128, nowNs()); reads++; } }
    pl.eng = &C; pl.lift = true;
    C.parkRenderer(); C.setAheadFloor(64); C.unparkRenderer();
    CHECK(waitFor([&] { return pl.off.load() == 3; }, 3000) && pl.on == 3, "a floor lifted during the catch-up ends it (on %d off %d)", pl.on.load(), pl.off.load());
    CHECK(C.ringFill() < 32 * 128 && C.aheadStats(false).floor == 0 && !C.aheadStats(false).catching, "ended by the lift, not by reaching the floor: fill %d", C.ringFill());
    pl.lift = false;
    CHECK(pl.bad == 0, "pace edges stay in order across a lift (%d bad calls)", pl.bad.load());
    // stopping while catching up puts it back (pace(off) from the renderer before it leaves)
    C.setAheadFloor(0); { std::vector<float> d(2 * 128); int reads = 0; while (C.ringFill() > 600 && reads < 100) { C.render(d.data(), 128, nowNs()); reads++; } }
    C.parkRenderer(); C.setAheadFloor(64); C.unparkRenderer();
    waitFor([&] { return pl.on.load() == 4; }, 3000);
    C.stopThreads();
    CHECK(pl.on == pl.off && !pl.state.load(), "after stop no catch-up is left on (on %d off %d)", pl.on.load(), pl.off.load());
    C.destroy();
  }
  // 8. the adaptive depth (1 Dec): learned from short reads on screen, capped, forgotten slowly; never learned from a parked renderer, a filling ring, a larger callback or under the shell's floor
  {
    struct Stall { std::atomic<bool> on{false}, blocked{false}; } stl;
    LiveEngine E; LiveEngine::Config ce; ce.sampleRate = 48000; ce.renderAhead = true; ce.aheadQuanta = 4; ce.adaptive = true; ce.adaptCapQuanta = 16; ce.adaptHoldSec = 0.5; ce.adaptDecaySec = 0.1;
    CHECK(E.create(ce, &err), "create: %s", err.c_str());
    RendererHooks h; h.user = &stl;
    h.work = [](void* u, int64_t, int64_t) { auto* s = (Stall*)u; while (s->on.load()) { s->blocked = true; std::this_thread::sleep_for(std::chrono::microseconds(200)); } s->blocked = false; };   // a renderer the system keeps waiting: it stops AFTER a quantum, between quanta
    E.setRendererHooks(h);
    E.startThreads();
    std::vector<float> o(2 * 1024);
    // full: the ring is AT its target (within a quantum). A ring over it (the cap was lowered, the target fell under what was already there: nothing but a callback drains it) is read down
    // by this thread, as the device's callback would; one read of 128 per poll, never under the target
    auto full = [&] { std::vector<float> d(2 * 128); return waitFor([&] { const int f = E.ringFill(), t = E.aheadTarget(); if (f >= t + 128) { E.render(d.data(), 128, nowNs()); return false; } return E.aheadFull() && f <= t && f + 128 > t; }, 5000); };
    // everything the last reads taught is in: refilled, armed again, the episode closed
    auto settled = [&] { return full() && waitFor([&] { const AheadStats s = E.aheadStats(false); return s.adaptArmed && !s.adaptEpisode; }, 3000); };
    // `shorts` reads of 128 come up short: the renderer is held after ONE more quantum, the callback empties the ring, then reads `shorts` times more
    auto starve = [&](int shorts) {
      CHECK(full(), "full before a starve: fill %d target %d", E.ringFill(), E.aheadTarget());
      CHECK(settled(), "armed on the full ring, no episode open");   // (the renderer's next look after the last quantum)
      const uint64_t s0 = E.shortReads();
      stl.on = true;
      E.render(o.data(), 128, nowNs());
      // held for sure: `blocked` is only set by a hook that READ on == true, and it stays there until on is false (whether it was woken by this read and made one more quantum, or was already on its way into the hook)
      CHECK(waitFor([&] { return stl.blocked.load(); }, 5000), "the renderer is held between quanta");
      const int n = E.ringFill() / 128;
      for (int k = 0; k < n + shorts; k++) E.render(o.data(), 128, nowNs());
      CHECK(E.shortReads() - s0 == (uint64_t)shorts, "%d short reads made: %llu", shorts, (unsigned long long)(E.shortReads() - s0));
      stl.on = false;
    };
    CHECK(full() && E.aheadTarget() == 512 && E.adaptive() == 0, "adaptive engine at the user's depth: target %d", E.aheadTarget());
    for (int k = 0; k < 40; k++) { full(); E.render(o.data(), 128, nowNs()); }
    { const AheadStats st = E.aheadStats(false); CHECK(st.adaptOn && st.adapt == 0 && st.adaptGrows == 0 && st.adaptCap == 16 && st.shortReads == 0, "full reads teach nothing: adapt %d", st.adapt); }
    // a parked renderer: the short reads are not its lateness
    CHECK(full(), "full before the park");
    E.parkRenderer(); for (int k = 0; k < 8; k++) E.render(o.data(), 128, nowNs()); E.unparkRenderer();
    CHECK(full() && E.shortReads() == 4, "parked: 4 short reads (%llu)", (unsigned long long)E.shortReads());
    CHECK(settled(), "armed again after the park");   // (armed = the look after the refill: the short reads are behind its snapshot)
    CHECK(E.adaptive() == 0 && E.aheadStats(false).adaptGrows == 0, "short reads under a parked renderer are not learned from: %d", E.adaptive());
    // two short reads (256 frames) on screen: + max(4, 2 + 2) = 8 quanta (one shortfall is one growth, whether the renderer looked once or twice in between)
    starve(2);
    CHECK(waitFor([&] { return E.adaptive() == 8; }, 3000) && settled() && E.adaptive() == 8 && E.aheadStats(false).adaptGrows == 1, "4 -> 8 after a short read, once: %d (raised %d times)", E.adaptive(), E.aheadStats(false).adaptGrows);
    CHECK(E.aheadTarget() == 1024 && E.aheadTargetNoFloor() == 1024 && E.ahead() == 4, "the target follows it, the user's depth is not touched: %d", E.aheadTarget());
    // three (384 frames): + max(4, 3 + 2) = 13
    starve(3);
    CHECK(waitFor([&] { return E.adaptive() == 13; }, 3000) && settled() && E.adaptive() == 13 && E.aheadStats(false).adaptGrows == 2, "8 -> 13 by what was missing, once more: %d", E.adaptive());
    // the cap
    starve(1);
    CHECK(waitFor([&] { return E.adaptive() == 16; }, 3000), "13 -> 16, the cap: %d", E.adaptive());
    starve(2);
    CHECK(settled(), "refilled at the cap");   // (refilled from empty: every quantum of it came after a look that saw the short reads)
    { const AheadStats st = E.aheadStats(false); CHECK(st.adapt == 16 && st.adaptGrows == 3 && st.adaptPeak == 16 && st.target == 16 * 128, "never over the cap: %d (raised %d times)", st.adapt, st.adaptGrows); }
    // under the shell's floor (the background, a PLAY boost): short reads there say nothing about the on-screen depth
    E.setAdaptive(false); CHECK(waitFor([&] { return E.adaptive() == 0; }, 3000) && !E.aheadStats(false).adaptOn, "off: what was learned is dropped");
    { int reads = 0; while (E.ringFill() > 512 && reads++ < 200) E.render(o.data(), 128, nowNs()); }
    E.setAdaptive(true, 16);
    E.setAheadFloor(48);
    starve(2);
    CHECK(settled(), "refilled at the floor");
    CHECK(E.adaptive() == 0 && E.aheadStats(false).adaptGrows == 3, "short reads under the shell's floor are not learned from: %d", E.adaptive());
    E.setAheadFloor(0);
    { int reads = 0; while (E.ringFill() > 512 && reads++ < 500) E.render(o.data(), 128, nowNs()); }
    // a callback larger than any before: the read is short of frames nobody had asked for
    CHECK(full() && waitFor([&] { return E.aheadStats(false).adaptArmed; }, 3000), "full and armed at depth 4");
    { const uint64_t s0 = E.shortReads(); E.render(o.data(), 640, nowNs()); CHECK(E.shortReads() == s0 + 1, "a 640 read of a 512 ring is short"); }
    CHECK(full() && E.aheadTarget() == 896, "the target follows the callback: %d", E.aheadTarget());
    CHECK(waitFor([&] { return E.aheadStats(false).adaptArmed; }, 3000), "the larger callback disarmed it at its own look; armed again at a later one");
    CHECK(E.adaptive() == 0, "a first larger callback is not learned from: %d", E.adaptive());
    // decay: 0.5 s of rendered audio without a short read, then a quantum every 0.1 s, down to the user's depth (then 0)
    starve(2);
    CHECK(waitFor([&] { return E.adaptive() == 8; }, 3000), "learned again: %d", E.adaptive());
    auto readFrames = [&](int64_t frames) { for (int64_t f = 0; f < frames; f += 128) { if (!waitFor([&] { return E.ringFill() >= 128; }, 10000)) { CHECK(false, "the renderer stalled"); return; } E.render(o.data(), 128, nowNs()); } };
    { const uint64_t s0 = E.shortReads();
      readFrames(12000); CHECK(E.adaptive() == 8, "held for the first quarter second: %d", E.adaptive());
      int last = 8, steps = 0; bool mono = true; int64_t read = 0;
      while (E.adaptive() != 0 && read < 48000 * 4) { readFrames(1280); read += 1280; const int a = E.adaptive(); if (a > last) mono = false; if (a != last) { steps++; last = a; } }
      CHECK(E.adaptive() == 0 && mono && steps >= 3, "decayed to the user's depth one quantum at a time: now %d, %d changes seen, %lld frames", E.adaptive(), steps, (long long)read);
      CHECK(read >= 24000 - 12000 - 2048 && read <= 12000 + 5 * 4800 + 8192, "about 0.5 s + 4 x 0.1 s of audio: %lld frames after the first 12000", (long long)read);
      CHECK(E.shortReads() == s0, "no short read on the way down (the ring drains by reads alone)");
      CHECK(full() && E.aheadTarget() == 896, "back at the callback's own target: %d", E.aheadTarget()); }
    // a short read after a step down: learned again, and held twice as long (1 s)
    starve(2);
    CHECK(waitFor([&] { return E.adaptive() == 5; }, 3000), "back to the depth before the last step down (5), not a full step past it: %d", E.adaptive());
    readFrames(36000); CHECK(E.adaptive() == 5, "the hold doubled: still 5 after 0.75 s: %d", E.adaptive());
    readFrames(24000); CHECK(E.adaptive() == 0, "and steps down after it: %d", E.adaptive());
    // (review) a new stream (discardRing, renderer parked) forgets what was learned AND the doubled hold (1 s now, 0.5 s configured)
    starve(2); CHECK(waitFor([&] { return E.adaptive() == 5; }, 3000), "learned before the discard: %d", E.adaptive());
    E.parkRenderer(); E.discardRing(); E.unparkRenderer();
    CHECK(waitFor([&] { return E.adaptive() == 0; }, 3000) && settled() && E.adaptive() == 0, "a discarded ring drops the learned depth: %d", E.adaptive());
    E.render(o.data(), 128, nowNs()); CHECK(settled(), "the new stream's first callback (its size is new to the renderer) disarmed it, then armed again");
    starve(2); CHECK(waitFor([&] { return E.adaptive() == 8; }, 3000), "a fresh start learns a full step (not the step-down memory's 5): %d", E.adaptive());
    readFrames(36000); CHECK(E.adaptive() < 8, "and the hold is the configured 0.5 s again, not the doubled 1 s: %d after 0.75 s", E.adaptive());
    readFrames(48000); CHECK(E.adaptive() == 0, "stepped down: %d", E.adaptive());
    // the same for an off -> on toggle (the renderer may never have seen the off)
    starve(2); CHECK(waitFor([&] { return E.adaptive() == 5; }, 3000), "after the step down it goes back to 5: %d", E.adaptive());
    E.setAdaptive(false); E.setAdaptive(true, 16);
    CHECK(waitFor([&] { return E.adaptive() == 0; }, 3000) && settled(), "off -> on drops what was learned: %d", E.adaptive());
    starve(2); CHECK(waitFor([&] { return E.adaptive() == 8; }, 3000), "and the step-down memory (5): a full step again: %d", E.adaptive());
    // a lowered cap pulls a learned depth down with it
    E.setAdaptive(false); CHECK(waitFor([&] { const AheadStats s = E.aheadStats(false); return !s.adaptOn && !s.adaptArmed && s.adapt == 0; }, 3000), "off (and the renderer has seen it: not armed)"); E.setAdaptive(true, 16);
    starve(2); CHECK(waitFor([&] { return E.adaptive() == 8; }, 3000), "a fresh start learns a full step: %d", E.adaptive());
    E.setAdaptive(true, 6); CHECK(waitFor([&] { return E.adaptive() == 6; }, 3000), "the cap lowered to 6: %d", E.adaptive());
    E.setAdaptive(true, 16);
    // the user's depth passes it
    starve(2); CHECK(waitFor([&] { return E.adaptive() >= 10; }, 3000), "learned: %d", E.adaptive());
    E.setAhead(20); CHECK(waitFor([&] { return E.adaptive() == 0; }, 3000) && E.aheadTarget() == 20 * 128, "a deeper user depth takes over: adapt %d target %d", E.adaptive(), E.aheadTarget());
    E.stopThreads(); E.destroy();
    // off by default: the same starve teaches nothing
    { LiveEngine N; LiveEngine::Config cn; cn.sampleRate = 48000; cn.renderAhead = true; CHECK(N.create(cn, &err), "create: %s", err.c_str()); N.startThreads();
      CHECK(waitFor([&] { return N.ringFill() == 512; }, 3000), "filled");
      N.parkRenderer(); for (int k = 0; k < 6; k++) N.render(o.data(), 128, nowNs()); N.unparkRenderer();
      CHECK(waitFor([&] { return N.ringFill() == 512; }, 3000) && N.adaptive() == 0 && !N.aheadStats(false).adaptOn && N.aheadTarget() == 512, "adaptive is off unless asked for");
      N.stopThreads(); N.destroy(); }
  }
  // 9. (1 Dec) the hidden floor: 144 quanta = 384 ms, on a ring of 32768 frames
  {
    CHECK(floorOf(true, true, true) == 144 && floorOf(true, false, false) == 144 && floorOf(false, true, true) == 48 && floorOf(false, true, false) == 48 && floorOf(false, false, true) == 32 && floorOf(false, false, false) == 0,
          "floorOf: hidden 144 wins over everything; then the on-screen 48; the play boost 32; none 0");
    CHECK(kHiddenQuanta == 144 && kHiddenQuanta <= LiveEngine::kFloorMax && (kHiddenQuanta + 1) * 128 <= LiveEngine::Config().ringFrames, "the hidden floor fits the default ring with a quantum to spare");
    struct Edges { std::atomic<int> on{0}, off{0}; } ed;
    LiveEngine D; LiveEngine::Config cd; cd.sampleRate = 48000; cd.renderAhead = true; cd.aheadQuanta = 4;
    CHECK(D.create(cd, &err), "create: %s", err.c_str());
    RendererHooks h; h.user = &ed;
    h.pace = [](void* u, bool on, int64_t) { auto* e = (Edges*)u; (on ? e->on : e->off)++; };
    D.setRendererHooks(h);
    D.startThreads();
    CHECK(waitFor([&] { return D.ringFill() == 512; }, 3000), "filled at the user's depth: %d", D.ringFill());
    std::vector<float> o(2 * 480), d128(2 * 128);
    for (int k = 0; k < 20; k++) { waitFor([&] { return D.ringFill() >= 480; }, 3000); D.render(o.data(), 480, nowNs()); }   // callbacks of 480: the ordinary target follows them (768)
    CHECK(waitFor([&] { return D.aheadFull(); }, 3000), "full at depth");
    const int normal = D.aheadTargetNoFloor();
    // the app is really hidden: the floor
    D.setHidden(true); D.setAheadFloor(kHiddenQuanta);
    CHECK(D.aheadTarget() == 144 * 128 && D.aheadStats(false).floor == 144 && D.aheadStats(false).hidden, "target %d (ordinary %d)", D.aheadTarget(), normal);
    CHECK(waitFor([&] { return D.ringFill() == 144 * 128; }, 5000) && D.aheadFull(), "the deep ring is filled: %d", D.ringFill());
    CHECK(waitFor([&] { return ed.off.load() == 1; }, 3000) && ed.on == 1, "one catch-up to reach it (on %d off %d)", ed.on.load(), ed.off.load());
    // pace at 144 over an ordinary ~6: callbacks drain 480 frames and the renderer refills, a hundred times: no flapping, no short read
    { const uint64_t s0 = D.shortReads();
      for (int k = 0; k < 100; k++) { waitFor([&] { return D.aheadFull(); }, 3000); D.render(o.data(), 480, nowNs()); }
      CHECK(waitFor([&] { return D.aheadFull(); }, 3000) && ed.on == 1 && ed.off == 1 && D.shortReads() == s0, "the steady deep ring does not flap (on %d off %d, %llu short reads)", ed.on.load(), ed.off.load(), (unsigned long long)(D.shortReads() - s0)); }
    // a stall: the renderer is kept off the CPU for 300 ms (12800 frames of callbacks): one catch-up, ended at the floor, and no short read (the ring is deep enough: that is the point)
    { const uint64_t s0 = D.shortReads();
      D.parkRenderer(); for (int k = 0; k < 112; k++) D.render(d128.data(), 128, nowNs()); D.unparkRenderer();   // 112 x 128 frames = 299 ms
      CHECK(waitFor([&] { return ed.off.load() == 2; }, 5000) && ed.on == 2, "a 300 ms stall is ONE catch-up (on %d off %d)", ed.on.load(), ed.off.load());
      CHECK(waitFor([&] { return D.aheadFull(); }, 3000) && D.ringFill() + 128 > D.aheadTarget() && D.shortReads() == s0, "refilled to the floor with no short read: fill %d", D.ringFill()); }
    // hidden short reads are counted apart: drain the ring dry while parked
    { D.parkRenderer(); int reads = 0; while (D.ringFill() > 0 && reads++ < 1000) D.render(d128.data(), 128, nowNs());
      const AheadStats a0 = D.aheadStats(false);
      D.render(d128.data(), 128, nowNs());
      const AheadStats a1 = D.aheadStats(false);
      CHECK(a1.shortReads == a0.shortReads + 1 && a1.hidShortReads == a0.hidShortReads + 1 && a1.hidShortFrames == a0.hidShortFrames + 128, "a short read while hidden is a hidden one (%llu / %llu)", (unsigned long long)a1.hidShortReads, (unsigned long long)a1.shortReads);
      D.setHidden(false);
      D.render(d128.data(), 128, nowNs());
      const AheadStats a2 = D.aheadStats(false);
      CHECK(a2.shortReads == a1.shortReads + 1 && a2.hidShortReads == a1.hidShortReads && !a2.hidden, "and one while shown is not");
      D.setHidden(true); D.unparkRenderer();
      CHECK(waitFor([&] { return D.aheadFull(); }, 5000), "refilled after the dry spell"); }
    // the app comes back (onStart): the floor falls to the on-screen 48, the ring shrinks by READS ALONE (no quantum rendered, nothing discarded), then to the user's depth
    D.setHidden(false); D.setAheadFloor(floorOf(false, true, false));
    CHECK(D.aheadTarget() == 48 * 128, "target after the return: %d", D.aheadTarget());
    { const int64_t c0 = D.engineCalls(); int reads = 0;
      while (D.ringFill() > 48 * 128 && reads < 300) { D.render(d128.data(), 128, nowNs()); reads++; }
      CHECK(reads == (144 - 48) && D.engineCalls() == c0, "144 -> 48 q by reads alone: %d reads of 128 frames (= %.0f ms of playing), %lld quanta rendered meanwhile", reads, reads * 128 / 48.0, (long long)(D.engineCalls() - c0)); }
    CHECK(waitFor([&] { return D.ringFill() == 48 * 128; }, 3000), "and it holds at 48 q: %d", D.ringFill());
    D.setAheadFloor(floorOf(false, false, false));
    { const int64_t c0 = D.engineCalls(); int reads = 0; const int tgt = D.aheadTarget();
      while (D.ringFill() > tgt && reads < 300) { D.render(d128.data(), 128, nowNs()); reads++; }
      CHECK(reads == (48 * 128 - tgt) / 128 && D.engineCalls() == c0, "48 q -> the user's depth (%d frames) by reads alone: %d reads", tgt, reads); }
    CHECK(waitFor([&] { return D.ringFill() == D.aheadTarget(); }, 3000) && waitFor([&] { return ed.on.load() == ed.off.load(); }, 3000), "back at the ordinary target %d, no catch-up left on", D.aheadTarget());
    D.stopThreads(); D.destroy();
    // the renderer's longest gap under target, counted only while hidden
    struct Stall { std::atomic<bool> once{false}; std::atomic<int> n{0}; } stl;
    LiveEngine G; LiveEngine::Config cg; cg.sampleRate = 48000; cg.renderAhead = true; cg.aheadQuanta = 4;
    CHECK(G.create(cg, &err), "create: %s", err.c_str());
    RendererHooks hg; hg.user = &stl;
    hg.work = [](void* u, int64_t, int64_t) { auto* s = (Stall*)u; if (s->once.exchange(false)) { s->n++; std::this_thread::sleep_for(std::chrono::milliseconds(40)); } };   // the system holds the renderer off for 40 ms after a quantum
    G.setRendererHooks(hg);
    G.startThreads();
    G.setAheadFloor(24); CHECK(waitFor([&] { return G.ringFill() == 24 * 128; }, 3000), "filled to 24 q: %d", G.ringFill());
    // n1/render-ahead-flake: the renderer is PARKED while the 10 reads drain the ring, then released with the hold armed. Unparked early, it woke after the first read, refilled to the target at once (so the engine's "still under target after this quantum" test was false and the 40 ms hold was, rightly, not a stall: the check read 0.3 ms) whenever the sanitizer-slowed test thread was slower than the renderer. Parked, the first quantum after the release always ends 9 quanta under target.
    auto stallOnce = [&] { const int n0 = stl.n; G.parkRenderer(); for (int k = 0; k < 10; k++) G.render(d128.data(), 128, nowNs()); stl.once = true; G.unparkRenderer(); waitFor([&] { return stl.n.load() > n0; }, 3000); CHECK(waitFor([&] { return G.aheadFull(); }, 3000), "refilled"); };
    stallOnce();   // shown
    CHECK(G.aheadStats(false).hidGapMaxNs == 0, "a gap while shown is not counted: %.1f ms", (double)G.aheadStats(false).hidGapMaxNs * 1e-6);
    G.setHidden(true); stallOnce();
    { const int64_t g = G.aheadStats(false).hidGapMaxNs; CHECK(g >= 30000000LL && g < 2000000000LL, "a 40 ms hold while hidden shows as the longest gap: %.1f ms", (double)g * 1e-6); }
    { const int64_t g0 = G.aheadStats(false).hidGapMaxNs; std::this_thread::sleep_for(std::chrono::milliseconds(60)); G.render(d128.data(), 128, nowNs());   // a renderer ASLEEP on a full ring (60 ms) is not a stall
      waitFor([&] { return G.aheadFull(); }, 3000); CHECK(G.aheadStats(false).hidGapMaxNs == g0, "sleeping on a full ring is not counted"); }
    G.stopThreads(); G.destroy();
  }
  // 10. (2 Dec) the renderer's cores
  {
    const int64_t fold[8] = {307, 307, 1024, 1024, 1024, 1024, 1024, 1024};   // (shape only) 2 little + 6 others
    const int64_t three[8] = {250, 250, 700, 700, 700, 700, 700, 1024};        // 2 little + 5 mid + 1 prime
    const int64_t flat[8] = {512, 512, 512, 512, 512, 512, 512, 512};
    const int64_t bad[8] = {250, 250, 700, -1, 700, 700, 700, 1024};
    CHECK(coresToUse(three, 8, 0xff) == 0xfc, "2 little + 5 mid + 1 prime: the six: 0x%llx", (unsigned long long)coresToUse(three, 8, 0xff));
    CHECK(coresToUse(fold, 8, 0xff) == 0xfc, "two classes: the lower one is dropped");
    CHECK(coresToUse(flat, 8, 0xff) == 0xff, "uniform capacities: no change");
    CHECK(coresToUse(bad, 8, 0xff) == 0xff, "one unreadable capacity: no change");
    CHECK(coresToUse(nullptr, 8, 0xff) == 0xff && coresToUse(three, 0, 0xff) == 0xff && coresToUse(three, 65, 0xff) == 0xff, "no data / bad size: no change");
    CHECK(coresToUse(three, 8, 0xfc) == 0xfc, "already restricted to the six: unchanged (the middle class is NOT the lowest of the phone)");
    CHECK(coresToUse(three, 8, 0xf0) == 0xf0, "restricted to mid and prime: unchanged");
    CHECK(coresToUse(three, 8, 0x0f) == 0x0c, "restricted to cpu0-3: the little ones go");
    CHECK(coresToUse(three, 8, 0x03) == 0x03, "restricted to the little ones only: never an empty set");
    CHECK(coresToUse(three, 8, 0x07) == 0x04, "allowed little + one mid: the mid one");
    CHECK(coresToUse(three, 8, 0x1ff) == 0x1fc, "a bit outside the n CPUs read is left as it was");
    const int64_t one[1] = {512}; CHECK(coresToUse(one, 1, 1) == 1, "a single-class single core phone: no change");
    const int64_t two[2] = {100, 200}; CHECK(coresToUse(two, 2, 3) == 2 && coresToUse(two, 2, 1) == 1, "two cores: the faster one; only the slow one allowed: unchanged");
  }
  std::printf(g_fail ? "test_android_render_ahead: %d FAILED\n" : "test_android_render_ahead: all passed\n", g_fail);
  return g_fail ? 1 : 0;
}
