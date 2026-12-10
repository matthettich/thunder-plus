// C4 (ctest `live_chains_resample`): the …chains Resample module LIVE through LiveHost: its takes reach the shell (thunder_live_resample_poll), bit for bit what the engine recorded.
//  1. A song whose chain is Osc -> Resample (Record on, 1 bar, pad 5, 16 slices) -> Chain Out 2 plays. After a bar and a little, collect() has copied the take: the poll answers E_LIMIT with the length when given no room,
//     then the take: id, track, bars, pad, slices, sr, tempo as the module reported them, and the audio EQUAL (bit for bit) to the take an offline chains::ChainsEngine records from the same patch, from its start (the
//     Osc does not listen to the song, so the two runs see the same input; the module's clock restarts when the transport starts playing, in both). The audio path (process()) does not allocate while the take is
//     recorded and handed over (counted where the platform allows: glibc without a sanitizer).
//  2. Record stays on: no second take, however long it plays (the web's rule: Record must go back to Off first).
//  3. chain_edit Record 0 then 1 (the page's own way back: resampleApply sets rec 0): a second take, at the next bar line.
//  4. ChainsHost driven directly: a take of the OLD patch, still queued in the node when a whole-patch plan is committed, is drained by ChainsHost::settle before the old patch is freed
//     (chost.h RESAMPLE TAKES; a sanitizer build catches a read of the freed patch) and arrives intact.
//  5. The poll's argument rules: NULL out / short size / negative cap / NULL buffers with room -> E_ARG; nothing waiting -> 0.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0;
#endif

#include "chains/chains.h"
#include "chains/chost.h"
#include "mix/mix.h"
#include "live_common.h"
using namespace lt;

// Osc (saw, 330 Hz) -> Resample -> Chain Out 2 (track index 1 gets the node; track 1 plays a note, as test_live_chains_pump's song). extra: one more module (a structural change: a whole-patch swap).
static std::string patchOf(bool extra = false) {
  const std::string m = "{\"id\":\"osc1\",\"type\":\"osc\",\"params\":{\"wave\":1,\"freq\":330,\"fm\":0,\"level\":0.5}},"
    "{\"id\":\"rs1\",\"type\":\"resample\",\"params\":{\"rec\":1,\"bars\":0,\"pad\":5,\"slices\":3}},{\"id\":\"o2\",\"type\":\"chainOut\",\"params\":{\"track\":2,\"level\":1}}" + std::string(extra ? ",{\"id\":\"z1\",\"type\":\"vca\",\"params\":{\"gain\":1}}" : "");
  const std::string c = "{\"from\":[\"osc1\",\"out\"],\"to\":[\"rs1\",\"in\"]},{\"from\":[\"rs1\",\"out\"],\"to\":[\"o2\",\"in\"]},{\"from\":[\"rs1\",\"outR\"],\"to\":[\"o2\",\"inR\"]}";
  return "{\"format\":\"chains.patch\",\"version\":1,\"modules\":[" + m + "],\"cables\":[" + c + "]}";
}
static std::string songOf(const std::string& patch) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ticks\":6,\"master\":255,\"mout\":255,\"ntr\":8,\"song\":[[-1,0";
  for (int t = 2; t < kSongNT; t++) s += ",-1";
  s += "]],\"chains\":[[[0,0]]],\"plen\":[8],\"phrases\":[[[60,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]";
  for (int i = 1; i < 8; i++) s += ",[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]";
  s += "]],\"mix\":[";
  for (int t = 0; t < kSongNT; t++) s += std::string(t ? "," : "") + "{\"vol\":224,\"trim\":128,\"pan\":128,\"mute\":false,\"solo\":false}";
  s += "],\"chainOn\":[true,true";
  for (int t = 2; t < kSongNT; t++) s += ",false";
  s += "],\"chainPatch\":" + patch + "}";
  return s;
}
// the offline reference: the same patch in a chains::ChainsEngine playing from its first block at 120 BPM (the node's transport once the song plays); the first take it makes
static bool offlineTake(std::vector<float>& L, std::vector<float>& R) {
  thunder::JsonDoc d; const std::string p = patchOf(); if (!d.parse(p)) return false;
  thunder::chains::EngineOptions o; o.transport.playing = true; o.transport.tempo = 120; o.focus = 1; thunder::chains::Host h; thunder::chains::ChainsEngine e(SR, o, &h);
  if (!e.loadPatch(d.root())) return false;
  for (int b = 0; b < 2000; b++) { e.process(128); thunder::chains::ResampleTake t; if (e.popTake(&t)) { L.assign(t.L, t.L + t.n); R.assign(t.R, t.R + t.n); e.releaseTake(t); return true; } }
  return false;
}

static int pollTake(Host& H, thunder_live_resample& rh, std::vector<float>& L, std::vector<float>& R) {
  std::memset(&rh, 0, sizeof rh); rh.size = sizeof rh;
  int rc = H->resamplePoll(&rh, nullptr, nullptr, 0);
  if (rc != THUNDER_LIVE_E_LIMIT) return rc;
  L.assign((size_t)rh.frames, 0.f); R.assign((size_t)rh.frames, 0.f);
  return H->resamplePoll(&rh, L.data(), R.data(), rh.frames);
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_RESAMPLE) != 0, "caps has RESAMPLE (0x%x)", thunder_live_caps());
  static float L[128], R[128]; bool finite = true; unsigned long allocs = 0;
  auto quanta = [&](Host& H, int64_t& fr, int n, bool count) { for (int i = 0; i < n; i++) { if (count) { g_cnt = 0; g_on = 1; } const int rc = H->process(L, R, 128, fr, 0); if (count) { g_on = 0; allocs += g_cnt; } if (rc) { std::printf("process failed\n"); std::exit(1); } fr += 128; for (int k = 0; k < 128; k++) if (!std::isfinite(L[k]) || !std::isfinite(R[k])) finite = false; } };
  const int bar = (int)std::lround(4 * 60 / 120.0 * SR);   // the module's bar at 120 BPM (96000 at 48 kHz)
  std::vector<float> refL, refR; CHECK(offlineTake(refL, refR), "the offline engine makes a take");

  Host H(opts(THUNDER_LIVE_F_CHAINS, 4096)); if (!H.h) return 1;
  // 5. the argument rules, before anything plays
  { thunder_live_resample rh; std::memset(&rh, 0, sizeof rh); rh.size = sizeof rh; float x[4];
    CHECK(H->resamplePoll(nullptr, x, x, 4) == THUNDER_LIVE_E_ARG, "NULL out: E_ARG");
    thunder_live_resample sh; std::memset(&sh, 0, sizeof sh); sh.size = 4; CHECK(H->resamplePoll(&sh, x, x, 4) == THUNDER_LIVE_E_ARG, "size 4: E_ARG");
    CHECK(H->resamplePoll(&rh, x, x, -1) == THUNDER_LIVE_E_ARG, "negative cap: E_ARG");
    CHECK(H->resamplePoll(&rh, nullptr, x, 4) == THUNDER_LIVE_E_ARG && H->resamplePoll(&rh, x, nullptr, 4) == THUNDER_LIVE_E_ARG, "NULL buffer with room: E_ARG");
    CHECK(H->resamplePoll(&rh, nullptr, nullptr, 0) == 0, "nothing waiting: 0"); }

  CHECK(H.song(songOf(patchOf()), 1) == 0, "song");
  CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play");
  int64_t fr = 0; quanta(H, fr, 8, false); H->collect();   // the plan is committed and settled (outside the count)
  // 1. one bar and a little: the take, copied by collect()
  thunder_live_resample rh; std::vector<float> tl, tr;
  const int nq = bar / 128 + 16;
  for (int q = 0; q < nq; q += 8) { quanta(H, fr, 8, true); H->collect(); }
  int rc = pollTake(H, rh, tl, tr);
  CHECK(rc == 1, "1: a take after a bar (rc %d)", rc);
  if (rc == 1) {
    CHECK(std::strcmp(rh.id, "rs1") == 0 && rh.track == 1 && rh.bars == 1 && rh.pad == 5 && rh.slices == 16, "1: id '%s' track %d bars %d pad %d slices %d", rh.id, rh.track, rh.bars, rh.pad, rh.slices);
    CHECK(rh.sr == SR && rh.tempo == 120 && rh.frames == bar && rh.dropped == 0, "1: sr %g tempo %g frames %d (bar %d) dropped %u", rh.sr, rh.tempo, rh.frames, bar, rh.dropped);
    CHECK(refL.size() == (size_t)rh.frames && std::memcmp(refL.data(), tl.data(), sizeof(float) * refL.size()) == 0 && std::memcmp(refR.data(), tr.data(), sizeof(float) * refR.size()) == 0,
          "1: the take is bit for bit the offline engine's take (%zu / %d frames)", refL.size(), rh.frames);
    double pk = 0; for (float v : tl) pk = std::fmax(pk, std::fabs((double)v)); CHECK(pk > 0.1, "1: the take is not silence (peak %g)", pk);
  }
  CHECK(allocs == 0, "1: the audio path allocated %lu times while recording and handing the take over", allocs);
  CHECK(finite, "the output stays finite");
  // 2. Record stays on: no second take
  for (int q = 0; q < 2 * nq; q += 8) { quanta(H, fr, 8, false); H->collect(); }
  { thunder_live_resample x; std::memset(&x, 0, sizeof x); x.size = sizeof x; CHECK(H->resamplePoll(&x, nullptr, nullptr, 0) == 0, "2: no second take while Record stays on"); }
  // 3. Record Off then Armed through chain_edit: a second take at the next bar line
  { const std::string off = "[{\"op\":\"param\",\"id\":\"rs1\",\"name\":\"rec\",\"value\":0}]", on = "[{\"op\":\"param\",\"id\":\"rs1\",\"name\":\"rec\",\"value\":1}]";
    CHECK(H->chainEdit((const uint8_t*)off.data(), off.size(), THUNDER_LIVE_NOW) == 0, "3: chain_edit rec 0"); quanta(H, fr, 4, false); H->collect();
    CHECK(H->chainEdit((const uint8_t*)on.data(), on.size(), THUNDER_LIVE_NOW) == 0, "3: chain_edit rec 1");
    for (int q = 0; q < 2 * nq + 8; q += 8) { quanta(H, fr, 8, false); H->collect(); }
    rc = pollTake(H, rh, tl, tr); CHECK(rc == 1 && rh.frames == bar && std::strcmp(rh.id, "rs1") == 0, "3: a second take after Off -> Armed (rc %d, frames %d)", rc, rc == 1 ? rh.frames : -1); }
  // 4. THE SETTLE DRAIN, on a ChainsHost driven directly (through LiveHost a publish collects first, so a take is always drained before the next plan exists: this path is the safety net, and needs a host that is
  //    told what to do step by step). A take finishes in the node; a whole-patch plan is committed (the old patch is now the plan's to free) and settled; the plan is deleted (the old patch freed); the take, which
  //    pointed into the old patch's Resample, was copied by settle() and is intact (a sanitizer build: no read of freed memory).
  { thunder::ChainsHost CH(SR, 0, true); thunder::Mixer mix(SR, 128); bool on[kSongNT] = {}; on[0] = on[1] = true; thunder::ChainsSongTransport tp; tp.tempo = 120;
    thunder::JsonDoc d1, d2; const std::string p1 = patchOf(), p2 = patchOf(true); CHECK(d1.parse(p1) && d2.parse(p2), "4: patches");
    std::unique_ptr<thunder::ChainsPlan> a(CH.plan(d1.root(), on, 0xffffffffu, tp)); CHECK(a && !a->noop() && (a->nodeMask() >> 1 & 1u), "4: a node for track index 1");
    if (a) { CH.commit(a.get(), mix); CH.settle(a.get()); }
    CH.play(120, 4, 6);
    thunder::chains::ChainsNode* n = CH.node(1); static float zl[128], zr[128], ol[128], orr[128]; int pushed = 0;
    for (int b = 0; n && b < bar / 128 + 4; b++) { thunder::chains::NodeIn in; in.inL = zl; in.inR = zr; thunder::chains::NodeOut out; out.L = ol; out.R = orr; n->process(in, out, 128); }
    pushed = CH.takesWaiting(); CHECK(pushed == 0, "4: nothing collected before the plan (the take waits in the node's queue)");
    std::unique_ptr<thunder::ChainsPlan> b2(CH.plan(d2.root(), on, 0xffffffffu, tp)); CHECK(b2 && !b2->noop() && b2->full(), "4: a whole-patch plan");
    if (b2) { CH.commit(b2.get(), mix); CHECK(b2->retiredPatches() == 1, "4: the commit swapped the old patch out (%d)", b2->retiredPatches()); CH.settle(b2.get()); b2.reset(); }   // the old patch is freed HERE
    thunder::ChainsTake tk; const bool got = CH.popTake(&tk);
    CHECK(got && tk.n == bar && tk.track == 1 && std::strcmp(tk.id, "rs1") == 0, "4: settle() copied the old patch's take before freeing it (%d, n %d)", (int)got, got ? tk.n : -1);
    CHECK(got && refL.size() == (size_t)tk.n && std::memcmp(refL.data(), tk.L.get(), sizeof(float) * refL.size()) == 0 && std::memcmp(refR.data(), tk.R.get(), sizeof(float) * refR.size()) == 0, "4: and it is intact (bit for bit the offline take)");
    CHECK(!CH.popTake(&tk) && CH.takesDropped() == 0, "4: one take, none dropped"); }
  CHECK(H->stop(THUNDER_LIVE_NOW) == 0, "stop"); quanta(H, fr, 8, false); H->collect();
  std::printf("live_chains_resample: bar %d frames, %lu allocator calls on the audio path%s; %d checks, %d failed\n", bar, allocs,
#ifdef ALLOC_AUDIT
    "",
#else
    " (not counted on this platform)",
#endif
    g_checks, g_fail);
  return g_fail ? 1 : 0;
}
