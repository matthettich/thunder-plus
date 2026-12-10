// n1/fx-sidechain-sources: ctest `fx_sidechain`. Track and master effect slots whose Source / SC FROM (`sck`) is another track's own sound or a chains send.
//   1. fx_slot_sidechain (fxhost.h): which slots have an external Source, by the song reader's own rule (pump COMP / VOX: int(sck) > 0; a MODFX slot: its `sck` control clamped
//      as normTfx clamps it, > 0), and SongFit's `fx-sidechain` reason for them where the build lacks THUNDER_LIVE_CAP_FX_SC (every build reports it now).
//   2. FxPlan::keyTracks (the page's keyTrackList over the effect slots) and the mixer's tap mask (FxBank: the union over the committed plans, Mixer::setFxTaps; the union with the chains' own).
//   3. PARITY OF THE WIRING with the page's rule (index.html fxKeySync 24140-24149, tapNode 24125-24139, mctx.key 21514-21516): a rig (Mixer + FxBank, as SongRenderer / LiveHost hook them)
//      against a REFERENCE rig whose effects host is driven by hand with the key the page's graph gives: track k's TRIM output (inp), down-mixed 0 + 0.5 L, then + 0.5 R, of the SAME
//      quantum. Bit for bit, for a MODFX Compressor keyed by another track on a track and on the master (and a pump COMP where the pump library is built), at mixer blocks of 128, 64,
//      37 and 300 frames (FxHost cuts the 300 into 128s: the key is cut with it). Negative control: the key one quantum late must differ.
//   4. A MUTED key (the fader shuts, the tap is before it: the keyed sound is the same), a SILENT key (no voice: zeros, as the reference), and SLEEP: the keyed host follows the
//      worklet's rule (21909: only its OWN input counts; a key that sounds does not keep it awake), asleep exactly when the reference is, and wakes with its input.
//   5. SENDS: a chains Sidechain Out on track 1 (Send 1) keys a Compressor on track 3 (sck 1): the host hears ChainsHost::sendIn (the chains nodes' sends of the quantum before:
//      the page's DelayNode of 128 / sr). Bit for bit against a reference fed the same sum; the sum itself is the key track's signal one quantum late; a 256-frame block passes none.
//   6. ALLOCATION (glibc, no sanitizer): Mixer::render with keyed track and master hosts, taps and sends allocates nothing and frees nothing.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && !defined(THUNDER_SANITIZE_BUILD)
#define FXSC_ALLOC_AUDIT 1
#endif

#include "chains/chost.h"
#include "fx/fxbank.h"
#include "fx/fxhost.h"
#include "fx/pumpfx.h"
#include "mix/mix.h"
#include "rt/json.h"
#include "songfit.h"
#include "thunder/live.h"
#ifndef THUNDER_LIVE_CAP_FX_SC
#define THUNDER_LIVE_CAP_FX_SC 0x400000u
#endif

using namespace thunder;
static int g_fail = 0;
#define CHECK(msg, cond) do { if (!(cond)) { std::printf("FAIL %s (line %d)\n", msg, __LINE__); g_fail++; } } while (0)

#ifdef FXSC_ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#endif

static bool slotSc(const char* json) { JsonDoc d; if (!d.parse(json)) { std::printf("bad json: %s\n", json); return false; } return fx_slot_sidechain(d.root()); }
static bool hasCode(const tpa::FitResult& f, const char* code) { for (auto& r : f.reasons) if (r.code == code) return true; return false; }
static FxPlan* planOf(FxHost& H, const std::string& slots) { JsonDoc d; if (!d.parse(slots)) { std::printf("bad json: %s\n", slots.c_str()); return nullptr; } return H.planFromSong(d.root(), 120, 0); }

// ---- 1. fx_slot_sidechain and SongFit ----
static void testFit() {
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

  const std::string kit = R"({"voices":[]})";
  const uint32_t caps = THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_CHAINS;
  const std::string tr = R"({"insts":[],"chainOn":[],"tfx":[[null,{"type":"pcomp","sck":9}],[]],"mfx":[]})";
  const std::string ms = R"({"insts":[],"chainOn":[],"tfx":[],"mfx":[{"type":"compressor","sck":2}]})";
  const std::string none = R"({"insts":[],"chainOn":[],"tfx":[[{"type":"pcomp","sck":0},{"type":"compressor"}]],"mfx":[{"type":"reverb"}]})";
  { tpa::FitResult f = tpa::songFit(tr, kit, caps, 0, true); CHECK("a track COMP keyed by a track, no CAP_FX_SC: fx-sidechain", hasCode(f, "fx-sidechain") && !f.ok);
    bool named = false; for (auto& r : f.reasons) if (r.code == "fx-sidechain" && r.text.find("track 1 effect 2") != std::string::npos) named = true;
    CHECK("the reason names the slot", named); }
  CHECK("a master compressor keyed by a send, no CAP_FX_SC: fx-sidechain", hasCode(tpa::songFit(ms, kit, caps, 0, true), "fx-sidechain"));
  { tpa::FitResult f = tpa::songFit(none, kit, caps, 0, true); CHECK("no Source anywhere: fits", f.ok && !hasCode(f, "fx-sidechain")); }
  CHECK("with CAP_FX_SC: no fx-sidechain reason", !hasCode(tpa::songFit(tr, kit, caps | THUNDER_LIVE_CAP_FX_SC, 0, true), "fx-sidechain"));
  CHECK("every build reports CAP_FX_SC", (thunder_live_caps() & THUNDER_LIVE_CAP_FX_SC) != 0);
  CHECK("this build's caps: the keyed songs fit", !hasCode(tpa::songFit(tr, kit, thunder_live_caps() | THUNDER_LIVE_CAP_CHAINS, 0, true), "fx-sidechain") && !hasCode(tpa::songFit(ms, kit, thunder_live_caps() | THUNDER_LIVE_CAP_CHAINS, 0, true), "fx-sidechain"));
}

// ---- 2. keyTracks and the tap masks ----
static void testMasks() {
  FxHost H(48000);
  { std::unique_ptr<FxPlan> p(planOf(H, R"([{"type":"compressor","sck":9},{"type":"compressor","sck":2},{"type":"glue","sck":12,"on":false},{"type":"plate"},null])")); CHECK("keyTracks: tracks 0 and 3 (an OFF slot counts), the send none", p && p->keyTracks() == (1u | 8u)); if (p) H.commit(p.get()); }
  { std::unique_ptr<FxPlan> p(planOf(H, R"([{"type":"compressor","sck":99}])")); CHECK("sck past 40 is clamped by the reader (normTfx) to 40: track 32", p && p->keyTracks() == (1u << 31)); if (p) H.commit(p.get()); }
  { std::unique_ptr<FxPlan> p(planOf(H, R"([{"type":"pcomp","sck":10.6}])")); CHECK("pump: int(sck) (rounded) 11: track 3, whether or not the pump library hosts the slot", p && p->keyTracks() == 4u); if (p) H.commit(p.get()); }
  Mixer mix(48000, 128); FxBank bank(48000);
  { std::unique_ptr<FxPlan> p(planOf(bank.host(2), R"([{"type":"compressor","sck":13}])")); bank.commitLive(2, p.get(), mix, 0); }
  { std::unique_ptr<FxPlan> p(planOf(bank.host(kSongNT), R"([{"type":"compressor","sck":9}])")); bank.commitLive(kSongNT, p.get(), mix, 0); }
  CHECK("the bank's mask: track 5 (track 3's slot) and track 1 (the master's)", bank.keyMask() == (1u | 16u) && mix.fxTaps() == (1u | 16u) && mix.taps() == (1u | 16u));
  mix.setTaps(2u); CHECK("the chains' own taps join the effects' (one merger in the page)", mix.taps() == (1u | 2u | 16u));
  mix.setTaps(0); CHECK("the chains' taps leave; the effects' stay", mix.taps() == (1u | 16u));
  { std::unique_ptr<FxPlan> p(planOf(bank.host(2), "[]")); bank.commitLive(2, p.get(), mix, 0); }
  CHECK("a host whose keyed slot is gone stops tapping its key", mix.fxTaps() == 1u);
}

// ---- 3. / 4. parity of the wiring ----
// The reference's hook: one FxHost per keyed node, fed by hand with the page's key (keyOf below) for this block.
struct Ref { FxHost* H[kSongNT + 1] = {nullptr}; Mixer* mix = nullptr; const float* tapP[kSongNT] = {nullptr}; std::vector<float> tapB[kSongNT]; int late = 0; const float* sends[8] = {nullptr}; int nSends = 0; };
static void refHook(void* u, int track, float* L, float* R, int frames, double t0, const MixFeed*, int) {
  Ref* r = (Ref*)u; FxHost* H = r->H[track]; if (!H) return;
  H->setSources(r->tapP, kSongNT, r->nSends ? r->sends : nullptr, r->nSends);
  H->process(L, R, frames, t0, r->mix->beat(track), frames);
}
struct Scene { const char* name; std::string trackFx[kSongNT]; std::string masterFx; };
// the input of track t at absolute frame i (all tracks stereo, unity trim): 0 the key (a 4 Hz pulse of a 60 Hz tone), 1 a pad, 2 another pad (the master's sum); `silentKey`: track 0 has no voice;
// `quiet1`: track 1's own input is silent from 0.5 s to 2.5 s (its host sleeps there)
static float sig(int t, int64_t i, int ch, bool silentKey, bool quiet1) {
  const double s = (double)i / 48000.0;
  if (t == 0) { if (silentKey) return 0.f; const double env = std::fmod(s * 4, 1.0) < 0.25 ? 1.0 : 0.05; return (float)(env * 0.8 * std::sin(2 * 3.141592653589793 * 60 * s + ch)); }
  if (t == 1) { if (quiet1 && s >= 0.5 && s < 2.5) return 0.f; return (float)(0.4 * std::sin(2 * 3.141592653589793 * 220 * s + 0.3 * ch)); }
  if (t == 2) return (float)(0.3 * std::sin(2 * 3.141592653589793 * 330 * s + 0.7 * ch));
  return 0.f;
}
static void setup(Mixer& m) { for (int t = 0; t < kSongNT; t++) m.setTrack(t, 224, 128, 128, false, false); m.setMaster(255, 255); m.apply(); }

// Runs the scene through the system (Mixer + FxBank) and the reference, `secs` seconds in blocks cycling through `sizes`. Returns the number of blocks that differed; fills the post of track 1
// (for the mute comparison) and counts the blocks where host 1 slept in each.
struct Run { int diff = 0, lateSame = 0, blocks = 0, sleptA = 0, sleptB = 0, sleepMismatch = 0; std::vector<float> post1; float peakKeyed = 0; };
static Run runScene(const Scene& sc, const std::vector<int>& sizes, double secs, bool muteKey, bool silentKey, bool quiet1, bool lateCheck) {
  Run out; const int maxB = 512;
  Mixer A(48000, maxB), B(48000, maxB), C(48000, maxB); setup(A); setup(B); setup(C);
  if (muteKey) { A.setTrack(0, 224, 128, 128, true, false); A.apply(); B.setTrack(0, 224, 128, 128, true, false); B.apply(); C.setTrack(0, 224, 128, 128, true, false); C.apply(); }
  FxBank bank(48000);
  std::unique_ptr<FxHost> refH[kSongNT + 1], lateH[kSongNT + 1]; Ref ref, late; ref.mix = &B; late.mix = &C; late.late = 1;
  for (int t = 0; t <= kSongNT; t++) {
    const std::string& s = t < kSongNT ? sc.trackFx[t] : sc.masterFx; if (s.empty()) continue;
    { std::unique_ptr<FxPlan> p(planOf(bank.host(t), s)); bank.commitLive(t, p.get(), A, 0); }
    refH[t].reset(new FxHost(48000)); { std::unique_ptr<FxPlan> p(planOf(*refH[t], s)); refH[t]->commit(p.get()); }
    lateH[t].reset(new FxHost(48000)); { std::unique_ptr<FxPlan> p(planOf(*lateH[t], s)); lateH[t]->commit(p.get()); }
    int id[kSongNT]; for (int k = 0; k < kSongNT; k++) id[k] = k; refH[t]->setTapMap(id, kSongNT); lateH[t]->setTapMap(id, kSongNT);
    ref.H[t] = refH[t].get(); late.H[t] = lateH[t].get();
    if (t < kSongNT) { B.setFx(t, &refHook, &ref); C.setFx(t, &refHook, &late); } else { B.setMasterFx(&refHook, &ref); C.setMasterFx(&refHook, &late); }
  }
  if (bank.host(kSongNT).running()) A.setMasterFx(&FxBank::hook, &bank);   // (the bank's own master hook: what SongRenderer / LiveHost's master hooks do before the master chain)
  const uint32_t keys = bank.keyMask();
  for (int k = 0; k < kSongNT; k++) { ref.tapB[k].assign(maxB, 0.f); late.tapB[k].assign(maxB, 0.f); }
  std::vector<float> prev[kSongNT]; for (int k = 0; k < kSongNT; k++) prev[k].assign(maxB, 0.f);
  std::vector<float> aL(maxB), aR(maxB), bL(maxB), bR(maxB), cL(maxB), cR(maxB);
  int64_t f = 0; int si = 0; const int64_t end = (int64_t)(secs * 48000);
  while (f < end) {
    const int N = sizes[(size_t)(si++ % (int)sizes.size())];
    for (int t = 0; t < 3; t++) for (int i = 0; i < N; i++) {
      const float l = sig(t, f + i, 0, silentKey, quiet1), r = sig(t, f + i, 1, silentKey, quiet1);
      A.inputsL()[t][i] = B.inputsL()[t][i] = C.inputsL()[t][i] = l; A.inputsR()[t][i] = B.inputsR()[t][i] = C.inputsR()[t][i] = r;
    }
    // the page's key: tapNode's merger input of track k = inp (TRIM: unity here, so the input itself) down-mixed 0 + 0.5 L, then + 0.5 R; only for the tracks keyTrackList holds
    for (int k = 0; k < kSongNT; k++) {
      ref.tapP[k] = late.tapP[k] = nullptr; if (!(keys >> k & 1u)) continue;
      for (int i = 0; i < N; i++) { float x = 0.0f + 0.5f * B.inputsL()[k][i]; x = x + 0.5f * B.inputsR()[k][i]; ref.tapB[k][(size_t)i] = x; }
      ref.tapP[k] = ref.tapB[k].data();
      // NEGATIVE CONTROL: the key one block late (what a wiring through a delay, or a tap taken after the track ran, would give)
      for (int i = 0; i < N; i++) late.tapB[k][(size_t)i] = prev[k][(size_t)i];
      late.tapP[k] = late.tapB[k].data();
      std::memcpy(prev[k].data(), ref.tapB[k].data(), sizeof(float) * (size_t)N);
    }
    const double t0 = (double)f / 48000.0;
    A.setTime(t0); B.setTime(t0); C.setTime(t0);
    A.render(aL.data(), aR.data(), N, t0); B.render(bL.data(), bR.data(), N, t0); C.render(cL.data(), cR.data(), N, t0);
    if (std::memcmp(aL.data(), bL.data(), sizeof(float) * (size_t)N) || std::memcmp(aR.data(), bR.data(), sizeof(float) * (size_t)N)) out.diff++;
    if (lateCheck && !std::memcmp(aL.data(), cL.data(), sizeof(float) * (size_t)N) && !std::memcmp(aR.data(), cR.data(), sizeof(float) * (size_t)N)) out.lateSame++;
    out.post1.insert(out.post1.end(), A.postL(1), A.postL(1) + N);
    for (int i = 0; i < N; i++) out.peakKeyed = std::max(out.peakKeyed, std::fabs(A.postL(1)[i]));
    if (ref.H[1]) { const bool a = bank.host(1).asleep(), b = ref.H[1]->asleep(); out.sleptA += a; out.sleptB += b; if (a != b) out.sleepMismatch++; }
    f += N; out.blocks++;
  }
  return out;
}

static void testParity() {
  // a strong, fast Compressor (thresh low, ratio high, attack short) so the key's pulses are plainly heard in the pad
  const std::string comp9 = R"([{"type":"compressor","on":true,"thresh":30,"ratio":230,"attack":20,"release":60,"sck":9}])";
  Scene trk{"track 2 COMP keyed by track 1", {}, ""}; trk.trackFx[1] = comp9;
  Scene mst{"master COMP keyed by track 1", {}, comp9}; mst.trackFx[1] = comp9;   // (and the same on track 2: both kinds of node at once)
  const std::vector<std::vector<int>> sizesList = {{128}, {64}, {37}, {300}, {128, 37, 300, 64}};
  for (const Scene* sc : {&trk, &mst}) for (const auto& sz : sizesList) {
    const Run r = runScene(*sc, sz, 1.5, false, false, false, true);
    char m[200]; std::snprintf(m, sizeof m, "%s, blocks of %d...: bit for bit with the page's wiring (%d of %d blocks differ)", sc->name, sz[0], r.diff, r.blocks); CHECK(m, r.diff == 0);
    std::snprintf(m, sizeof m, "%s, blocks of %d...: the key one block late must differ (%d of %d blocks equal)", sc->name, sz[0], r.lateSame, r.blocks); CHECK(m, r.lateSame < r.blocks / 2);
  }
  // the key is really heard: the keyed pad differs from the pad keyed by silence
  const Run keyed = runScene(trk, {128}, 1.0, false, false, false, false), silent = runScene(trk, {128}, 1.0, false, true, false, false);
  CHECK("a silent key (no voice): bit for bit with the reference (zeros)", silent.diff == 0);
  { double dmax = 0; for (size_t i = 0; i < keyed.post1.size() && i < silent.post1.size(); i++) dmax = std::max(dmax, (double)std::fabs(keyed.post1[i] - silent.post1[i]));
    std::printf("the key is heard: the keyed pad peaks %.3f, differs from the pad keyed by silence by up to %.3f\n", keyed.peakKeyed, dmax);
    CHECK("the key is heard (the keyed pad differs from the pad with a silent key)", dmax > 0.05); }   // (the strong compressor pulls the pad far down while the key sounds)
  // 4. MUTED key: the tap is before the fader, so the keyed track sounds the same
  const Run muted = runScene(trk, {128}, 1.0, true, false, false, false);
  CHECK("a muted key: bit for bit with the reference", muted.diff == 0);
  CHECK("a muted key keys exactly as an unmuted one (the tap is the TRIM output, before the fader)", muted.post1 == keyed.post1);
  // SLEEP: track 2's own input is silent from 0.5 s to 2.5 s while its key keeps sounding. The worklet's rule: only the node's own input counts (ip), so the host sleeps after 1 s of
  // silence (output silence, as the page) and wakes the block its input comes back; the key never keeps it awake. Asleep exactly when the reference is, and bit for bit.
  for (const auto& sz : sizesList) {
    const Run sl = runScene(trk, sz, 3.5, false, false, true, false);
    char m[200]; std::snprintf(m, sizeof m, "sleep, blocks of %d...: bit for bit (%d differ), asleep in the same blocks (%d mismatches), and it did sleep (%d blocks)", sz[0], sl.diff, sl.sleepMismatch, sl.sleptA);
    CHECK(m, sl.diff == 0 && sl.sleepMismatch == 0 && sl.sleptA > 0 && sl.sleptA == sl.sleptB);
  }
  if (pump::available()) {   // a pump COMP with External sidechain from track 1 (pump's own DSP; the slot's io 2 / 3 get the key)
    Scene pc{"track 2 pump COMP keyed by track 1", {}, ""}; pc.trackFx[1] = R"([{"type":"pcomp","on":true,"sck":9}])";
    for (const auto& sz : sizesList) { const Run r = runScene(pc, sz, 1.0, false, false, false, false); char m[200]; std::snprintf(m, sizeof m, "%s, blocks of %d...: bit for bit (%d differ)", pc.name, sz[0], r.diff); CHECK(m, r.diff == 0); }
    std::printf("pump COMP keyed by a track: checked\n");
  } else std::printf("pump COMP: no pump library in this build, not run\n");
}

// ---- 5. sends ----
static std::string M(const char* id, const char* type, const std::string& params) { return std::string("{\"id\":\"") + id + "\",\"type\":\"" + type + "\",\"params\":{" + params + "}}"; }
static std::string C(const char* a, const char* pa, const char* b, const char* pb) { return std::string("{\"from\":[\"") + a + "\",\"" + pa + "\"],\"to\":[\"" + b + "\",\"" + pb + "\"]}"; }
static void testSends() {
  // chains: track 1's Track In -> Chain Out 1 and -> Sidechain Out to Send 1. Effects: a Compressor on track 3 keyed by Send 1 (sck 1); the master's keyed by Send 1 too.
  const std::string patch = std::string("{\"format\":\"chains.patch\",\"version\":1,\"modules\":[") + M("i1", "trackIn", "\"track\":1") + "," + M("so", "scout", "\"snd\":1,\"level\":1") + "," +
                            M("o1", "chainOut", "\"track\":1,\"level\":1") + "],\"cables\":[" + C("i1", "out", "o1", "in") + "," + C("i1", "out", "so", "in") + "]}";
  const std::string comp1 = R"([{"type":"compressor","on":true,"thresh":30,"ratio":230,"attack":20,"release":60,"sck":1}])";
  for (int blk : {128, 256}) {
    Mixer A(48000, blk), B(48000, blk); setup(A); setup(B);
    JsonDoc pd; pd.parse(patch); bool on[kSongNT]; for (bool& b : on) b = true;
    ChainsHost chA(48000), chB(48000); ChainsSongTransport tp;
    A.setPlan(bus_plan(pd.root(), on)); B.setPlan(bus_plan(pd.root(), on));
    std::unique_ptr<ChainsPlan> pa(chA.plan(pd.root(), on, 0xFFFFFFFFu, tp)), pb(chB.plan(pd.root(), on, 0xFFFFFFFFu, tp));
    CHECK("chains plans", pa && pb && chA.sendsOn() == false); if (!pa || !pb) return;
    chA.commit(pa.get(), A); chA.settle(pa.get()); chB.commit(pb.get(), B); chB.settle(pb.get());
    CHECK("sends wired in the chains", chA.sendsOn() && chB.sendsOn());
    FxBank bank(48000); { const float* s[chains::kSends]; for (int k = 0; k < chains::kSends; k++) s[k] = chA.sendIn(k); bank.setSends(s, chains::kSends); }
    { std::unique_ptr<FxPlan> p(planOf(bank.host(2), comp1)); bank.commitLive(2, p.get(), A, 0); }
    { std::unique_ptr<FxPlan> p(planOf(bank.host(kSongNT), comp1)); bank.commitLive(kSongNT, p.get(), A, 0); } A.setMasterFx(&FxBank::hook, &bank);
    CHECK("a send Source taps no track", bank.keyMask() == 0);
    FxHost r2(48000), rm(48000); { std::unique_ptr<FxPlan> p(planOf(r2, comp1)); r2.commit(p.get()); } { std::unique_ptr<FxPlan> p(planOf(rm, comp1)); rm.commit(p.get()); }
    Ref ref; ref.mix = &B; ref.H[2] = &r2; ref.H[kSongNT] = &rm; B.setFx(2, &refHook, &ref); B.setMasterFx(&refHook, &ref);
    for (int k = 0; k < 8; k++) ref.sends[k] = chB.sendIn(k);
    std::vector<float> aL((size_t)blk), aR((size_t)blk), bL((size_t)blk), bR((size_t)blk), prevIn((size_t)blk, 0.f);
    int diff = 0, lateOk = 0, nb = 0; float pk = 0;
    for (int b = 0; b < 60; b++) {
      for (int t = 0; t < 3; t++) for (int i = 0; i < blk; i++) { const int64_t fi = (int64_t)b * blk + i; const float l = sig(t, fi, 0, false, false), r = sig(t, fi, 1, false, false); A.inputsL()[t][i] = B.inputsL()[t][i] = l; A.inputsR()[t][i] = B.inputsR()[t][i] = r; }
      std::vector<float> in0((size_t)blk); for (int i = 0; i < blk; i++) in0[(size_t)i] = (float)(((double)A.inputsL()[0][i] + (double)A.inputsR()[0][i]) * .5);
      ref.nSends = blk <= 128 ? 8 : 0;   // the page's quantum: a longer block passes no sends (counted)
      const double t0 = (double)b * blk / 48000.0; A.setTime(t0); B.setTime(t0);
      A.render(aL.data(), aR.data(), blk, t0); B.render(bL.data(), bR.data(), blk, t0);
      if (std::memcmp(aL.data(), bL.data(), sizeof(float) * (size_t)blk) || std::memcmp(aR.data(), bR.data(), sizeof(float) * (size_t)blk)) diff++;
      if (blk <= 128 && b > 0) { bool ok = true; for (int i = 0; i < blk; i++) if (std::fabs(chA.sendIn(0)[i] - prevIn[(size_t)i]) > 1e-6f) ok = false; lateOk += ok; }
      prevIn = in0; nb++; for (int i = 0; i < blk; i++) pk = std::max(pk, std::fabs(A.postL(2)[i]));
    }
    char m[200];
    std::snprintf(m, sizeof m, "sends, blocks of %d: track and master hosts keyed by Send 1 bit for bit with the reference (%d of %d differ)", blk, diff, nb); CHECK(m, diff == 0);
    if (blk <= 128) { std::snprintf(m, sizeof m, "Send 1 as the effects hear it is track 1's sound of the quantum before (%d of %d blocks)", lateOk, nb - 1); CHECK(m, lateOk == nb - 1); CHECK("no sendLong at 128", bank.sendLong() == 0); }
    else CHECK("a 256-frame block passes no sends to the effects (sendLong counted)", bank.sendLong() > 0);
    CHECK("the keyed track sounds", pk > 0.01f);
  }
}

// ---- 6. allocation ----
static void testAlloc() {
#ifdef FXSC_ALLOC_AUDIT
  Mixer A(48000, 128); setup(A); FxBank bank(48000); ChainsHost ch(48000);
  const std::string patch = std::string("{\"format\":\"chains.patch\",\"version\":1,\"modules\":[") + M("i1", "trackIn", "\"track\":1") + "," + M("so", "scout", "\"snd\":1,\"level\":1") + "," +
                            M("o1", "chainOut", "\"track\":1,\"level\":1") + "],\"cables\":[" + C("i1", "out", "o1", "in") + "," + C("i1", "out", "so", "in") + "]}";
  JsonDoc pd; pd.parse(patch); bool on[kSongNT]; for (bool& b : on) b = true; ChainsSongTransport tp; A.setPlan(bus_plan(pd.root(), on));
  std::unique_ptr<ChainsPlan> cp(ch.plan(pd.root(), on, 0xFFFFFFFFu, tp)); if (cp) { ch.commit(cp.get(), A); ch.settle(cp.get()); }
  { const float* s[chains::kSends]; for (int k = 0; k < chains::kSends; k++) s[k] = ch.sendIn(k); bank.setSends(s, chains::kSends); }
  { std::unique_ptr<FxPlan> p(planOf(bank.host(1), R"([{"type":"compressor","sck":9}])")); bank.commitLive(1, p.get(), A, 0); }
  { std::unique_ptr<FxPlan> p(planOf(bank.host(2), R"([{"type":"compressor","sck":1}])")); bank.commitLive(2, p.get(), A, 0); }
  { std::unique_ptr<FxPlan> p(planOf(bank.host(kSongNT), R"([{"type":"compressor","sck":10}])")); bank.commitLive(kSongNT, p.get(), A, 0); } A.setMasterFx(&FxBank::hook, &bank);
  std::vector<float> L(128), R(128);
  for (int b = 0; b < 4; b++) { for (int t = 0; t < 3; t++) for (int i = 0; i < 128; i++) { A.inputsL()[t][i] = sig(t, b * 128 + i, 0, false, false); A.inputsR()[t][i] = sig(t, b * 128 + i, 1, false, false); } A.render(L.data(), R.data(), 128, b * 128 / 48000.0); }   // warm up
  g_cnt = 0; g_on = 1;
  for (int b = 4; b < 400; b++) { for (int t = 0; t < 3; t++) for (int i = 0; i < 128; i++) { A.inputsL()[t][i] = sig(t, b * 128 + i, 0, false, false); A.inputsR()[t][i] = sig(t, b * 128 + i, 1, false, false); } A.setTime(b * 128 / 48000.0); A.render(L.data(), R.data(), 128, b * 128 / 48000.0); }
  g_on = 0;
  char m[160]; std::snprintf(m, sizeof m, "allocation audit: 396 renders with keyed track / master hosts, taps and sends: %lu malloc / free calls", g_cnt); CHECK(m, g_cnt == 0);
  CHECK("the taps are on for tracks 1 and 2", A.taps() == 3u);
#else
  std::printf("allocation audit: not in this build (sanitizer or not glibc)\n");
#endif
}

int main() {
  testFit();
  testMasks();
  testParity();
  testSends();
  testAlloc();
  std::printf(g_fail ? "fx_sidechain: %d FAILED\n" : "fx_sidechain: OK\n", g_fail);
  return g_fail ? 1 : 0;
}
