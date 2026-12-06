// LOW LATENCY (ctest `live_lowlat`; owner, 5 Dec: "skipping look-ahead is fine"): thunder_live_low_latency on the live host.
//   1. OFF changes nothing: a host that never called it and one that called it with 0 give bit-identical output and the same latency (BETA-TESTING-ELECTRO and ELECTRO).
//   2. ON, taken at the next play: the latency drops by exactly pump MASTER's RESONANCE STFT + its limiter's lost look-ahead + the safety limiter's lost look-ahead (the figures are
//      measured here from the parts: a fresh pump MASTER with and without the mode, the safety limiter at 3 and at 1 ms); stats.latency_frames and the clock event's fx_lat say the same;
//      no output sample is over full scale; setting it while playing changes nothing until the next play.
//   3. RESONANCE switched on mid-song (fx_plan + fx_commit on the master) keeps the latency; the next play takes it into the path (+ its STFT).
//   4. A render (SongRenderer) after all this: the same latency and bit-identical output as one made before any low-latency host existed (exports keep the full look-ahead).
//   5. ALLOCATION (glibc, no sanitizer): pump MASTER's low-latency command on a running slot (what an adopted spare gets on the audio thread), FxHost::process with low-latency MASTER
//      slots, and MasterChain::setLowLatency + process: nothing allocated.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#include <dlfcn.h>
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); }
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) g_cnt++; g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) g_cnt++; g_on = on; return f(a, n); } }
#endif
#include "live_common.h"
#include "fx/fxhost.h"
#include "fx/pumpfx.h"
#include "master/chain.h"
#include "render/render.h"

using namespace lt;

namespace {
int fails = 0;
#define LCHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL: "); } else std::printf("ok: "); std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

struct Out { std::vector<float> l, r; int32_t lat = -1, fxLat = -1; double peak = 0; int rc = 0; };
// a live host with effects + the master chain, the song, pads; `ll`: -1 never called, 0 / 1 before the play; `midSet`: low_latency(1) called after `midAt` frames of play (taken by nothing until a next play)
Out live(const std::string& text, const PadSet& ps, int ll, int64_t N, int midSet = -1) {
  Out o; Host H(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER, 4096)); if (!H.h) { o.rc = -1; return o; }
  if (H.song(text) || H.loadPads(ps)) { o.rc = -2; return o; }
  if (ll >= 0 && H->lowLatency(ll)) { o.rc = -3; return o; }
  thunder_live_play_opts po = playOpts(0); po.pdc_mode = 1;
  if (H->play(po)) { o.rc = -4; return o; }
  int64_t frame = 0, done = 0;
  while (done < N) {
    const int64_t n = std::min<int64_t>(N - done, 4096);
    if (midSet >= 0 && done == 4096 * 4) H->lowLatency(midSet);
    if ((o.rc = H.run(o.l, o.r, n, 512, frame))) return o;
    done += n;
    for (auto& r : H.poll()) if (evType(r) == THUNDER_LIVE_EV_CLOCK) o.fxLat = evAs<thunder_live_ev_clock>(r).fx_lat;
  }
  o.lat = stats(H.h).latency_frames;
  for (size_t i = 0; i < o.l.size(); i++) o.peak = std::max(o.peak, (double)std::max(std::fabs(o.l[i]), std::fabs(o.r[i])));
  return o;
}
bool same(const Out& a, const Out& b) { return a.l.size() == b.l.size() && !a.l.empty() && std::memcmp(a.l.data(), b.l.data(), a.l.size() * 4) == 0 && std::memcmp(a.r.data(), b.r.data(), a.r.size() * 4) == 0; }

// pump MASTER's latency, fresh, at the defaults: full, and in the low-latency mode with / without RESONANCE kept (pump_hold kind 3, command 4)
struct MasterLat { int full = 0, low = 0, lowRes = 0; };
MasterLat masterLat() {
  MasterLat m; int pt = -1; for (int i = 0; i < kPumpTypes; i++) if (fx_pump_key(i) && !std::strcmp(fx_pump_key(i), "master")) pt = i;
  if (pt < 0) return m;
  FxEntry e; e.t = kPumpT0 + pt; e.npv = 0; e.bi = fx_pump_bypass(pt);
  m.full = PumpSlot::probeLatency(e, SR); e.ll = true; m.low = PumpSlot::probeLatency(e, SR); e.llRes = true; m.lowRes = PumpSlot::probeLatency(e, SR);
  return m;
}
// the safety limiter at SAFE_LIM's 3 ms and at the low-latency look-ahead
int safetyDrop() { MasterChain a(SR, 128), b(SR, 128); MasterChainConfig c = master_chain_fresh(true); a.configure(c); b.setLowLatency(true); b.configure(c); return a.latencySafety() - b.latencySafety(); }

// the song with MASTER's RESONANCE switched on (resonance_on: 1 in its pump values)
std::string withRes(const std::string& text) {
  std::string t = text; const size_t at = t.find("\"type\": \"pmaster\"") != std::string::npos ? t.find("\"type\": \"pmaster\"") : t.find("\"type\":\"pmaster\"");
  if (at == std::string::npos) return std::string();
  const size_t pu = t.find("\"pump\"", at); if (pu == std::string::npos) return std::string();
  const size_t br = t.find('{', pu); if (br == std::string::npos) return std::string();
  t.insert(br + 1, "\"resonance_on\":1,");
  return t;
}
// the song's master effects (song.mfx) as JSON text, for fx_plan
std::string mfxOf(const std::string& text) {   // the array after "mfx": (brackets matched outside strings)
  const size_t k = text.find("\"mfx\""); if (k == std::string::npos) return std::string();
  const size_t a = text.find('[', k); if (a == std::string::npos) return std::string();
  int depth = 0; bool str = false;
  for (size_t i = a; i < text.size(); i++) { const char c = text[i];
    if (str) { if (c == '\\') i++; else if (c == '"') str = false; continue; }
    if (c == '"') str = true; else if (c == '[' || c == '{') depth++; else if ((c == ']' || c == '}') && --depth == 0) return text.substr(a, i - a + 1); }
  return std::string();
}
}  // namespace

int main() {
#if !defined(THUNDER_HAVE_PUMP) || !defined(THUNDER_HAVE_TFX)
  std::printf("live_lowlat: skipped (no effects / pump library)\n"); return 77;
#else
  const std::string beta = readFile(std::string(THUNDER_ROOT) + "/sounds/BETA-TESTING-ELECTRO.thunder"), el = electro();
  if (beta.empty() || el.empty()) { std::printf("FAIL: cannot read the songs\n"); return 1; }
  PadSet ps; static RenderPads rp; fillRenderPads(rp, ps);
  const int64_t N = 48000 * 3;

  // ---- 4 (reference first): a render before any low-latency host exists ----
  auto render = [&](const std::string& text, int64_t* lat) {
    Song song; JsonError je; std::vector<float> l((size_t)N), r((size_t)N); if (!song.load(text.data(), text.size(), &je)) return l;
    SeqVars vars; SeqOpts so; so.once = false; SongRenderer R(song, vars, rp, SR, 512, so, 64);
    R.setEffects(true); R.setMasterChain(master_chain_from_song(song.mst, song.limiter));
    std::vector<PdcSlot> slots(1024); const int ns = R.fxBank() ? R.fxBank()->pdcSlots(slots.data(), (int)slots.size()) : 0;
    R.setPlan(pdc_plan(bus_plan(song.chainPatch, song.chainOn), slots.data(), ns, SR, PdcMode::Auto), PdcMode::Auto, 0);
    for (int64_t f = 0; f < N; f += 512) R.block(l.data() + f, r.data() + f, (int)std::min<int64_t>(512, N - f));
    *lat = R.latencyFrames(); l.insert(l.end(), r.begin(), r.end()); return l;
  };
  int64_t rLat0 = 0; const std::vector<float> r0 = render(beta, &rLat0);

  const MasterLat ml = masterLat(); const int sd = safetyDrop();
  std::printf("pump MASTER latency: %d full, %d low (RESONANCE kept: %d); safety limiter drop %d frames\n", ml.full, ml.low, ml.lowRes, sd);
  LCHECK(ml.full == 4454 && ml.low > 0 && ml.low < 200 && ml.lowRes - ml.low == 4096 && sd > 0, "the parts: MASTER %d -> %d (RESONANCE kept: %d, its STFT 4096 at 48 kHz), safety -%d", ml.full, ml.low, ml.lowRes, sd);

  struct V { const char* name; const std::string* text; int nMaster; bool safety; };
  const V vs[] = {{"BETA-TESTING-ELECTRO", &beta, 1, true}, {"ELECTRO", &el, 0, false}};   // (ELECTRO: no pump MASTER; its mastering has its own limiter on, so the safety limiter is out of the path)
  for (const V& v : vs) {
    // ---- 1. off changes nothing ----
    const Out never = live(*v.text, ps, -1, N), off = live(*v.text, ps, 0, N);
    LCHECK(never.rc == 0 && off.rc == 0 && same(never, off) && never.lat == off.lat && never.fxLat == never.lat, "%s, low latency off: bit-identical to a host that never set it (latency %d, fx_lat %d)", v.name, never.lat, never.fxLat);
    // ---- 2. on ----
    const Out on = live(*v.text, ps, 1, N);
    const int expect = never.lat - v.nMaster * (ml.full - ml.low) - (v.safety ? sd : 0);
    LCHECK(on.rc == 0 && on.lat == expect && on.fxLat == on.lat, "%s, low latency on: latency %d frames (%.1f ms; off %d, %.1f ms), fx_lat %d", v.name, on.lat, on.lat * 1000.0 / SR, never.lat, never.lat * 1000.0 / SR, on.fxLat);
    LCHECK(on.peak <= 1.0, "%s, low latency on: output peak %.4f (off %.4f), never over full scale", v.name, on.peak, never.peak);
    const Out mid = live(*v.text, ps, -1, N, 1);
    LCHECK(mid.rc == 0 && same(mid, never) && mid.lat == never.lat, "%s: set on while playing: nothing changes until the next play (latency %d)", v.name, mid.lat);
  }

  // ---- 3. RESONANCE switched on mid-song keeps the latency; the next play takes it ----
  {
    const std::string res = withRes(beta), mfxRes = mfxOf(res);
    LCHECK(!res.empty() && !mfxRes.empty(), "BETA-TESTING-ELECTRO with RESONANCE on: made (%zu bytes of master effects)", mfxRes.size());
    Host H(opts(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER, 4096)); H.song(beta); H.loadPads(ps); H->lowLatency(1);
    thunder_live_play_opts po = playOpts(0); po.pdc_mode = 1; H->play(po);
    int64_t frame = 0; H.run(48000, 512, frame); const int32_t l0 = stats(H.h).latency_frames;
    int rc1 = H->fxPlan(kSongNT, (const uint8_t*)mfxRes.data(), mfxRes.size(), 120), rc2 = H->fxCommit(kSongNT, frame + 1024);
    H.run(48000, 512, frame); const int32_t l1 = stats(H.h).latency_frames;
    LCHECK(rc1 == 0 && rc2 == 0 && l1 == l0, "RESONANCE switched on mid-song (fx_plan + fx_commit on the master): latency stays %d (was %d)", l1, l0);
    H.song(res, 2); H->stop(frame); H.run(4096, 512, frame); po = playOpts(frame); po.pdc_mode = 1; const int rc3 = H->play(po);
    H.run(48000, 512, frame); const int32_t l2 = stats(H.h).latency_frames;
    LCHECK(rc3 == 0 && l2 == l0 + (ml.lowRes - ml.low), "the next play takes RESONANCE into the path: latency %d (+%d, its STFT)", l2, l2 - l0);
  }

  // ---- 4. a render after all of it: unchanged ----
  { int64_t rLat1 = 0; const std::vector<float> r1 = render(beta, &rLat1);
    LCHECK(rLat1 == rLat0 && rLat0 == 8763 && r1.size() == r0.size() && std::memcmp(r1.data(), r0.data(), r0.size() * 4) == 0, "a render (export) keeps the full look-ahead: latency %lld, output bit-identical to one made before", (long long)rLat1); }

  // ---- 5. allocation ----
#ifdef ALLOC_AUDIT
  {
    FxHost h(SR); h.setLowLatency(true);
    const std::string js = "[{\"type\":\"pmaster\",\"on\":true},{\"type\":\"pcalm\",\"on\":true}]";
    JsonDoc d; JsonError je; d.parse(js.data(), js.size(), &je); FxPlan* p = h.planFromSong(d.root(), 120, 0, nullptr); h.commit(p); delete p;
    float L[128], R[128]; unsigned long cnt = 0; int64_t n0 = 0;
    for (int b = 0; b < 400; b++) {
      for (int i = 0; i < 128; i++) { L[i] = (float)(0.9 * std::sin(0.03 * (double)(n0 + i))); R[i] = L[i]; }
      if (b == 200) { g_cnt = 0; g_on = 1; h.hold("0:pmaster", 3, 4, 1, 0, 0); g_on = 0; cnt += g_cnt; }   // the command an adopted spare gets on the audio thread
      g_cnt = 0; g_on = 1; h.process(L, R, 128, (double)n0 / SR); g_on = 0; cnt += g_cnt; n0 += 128;
    }
    LCHECK(h.chainSize() == 2 && h.chainEntry(0)->ll && h.slotLatency(0) < 200 && cnt == 0, "FxHost with a low-latency MASTER (latency %.0f) + CALM: 400 blocks and the low-latency command, %lu allocations", h.slotLatency(0), cnt);
    MasterChain mc(SR, 128); mc.configure(master_chain_fresh(true)); cnt = 0;
    g_cnt = 0; g_on = 1; mc.setLowLatency(true); mc.configure(master_chain_fresh(true)); mc.process(L, R, 128); mc.setLowLatency(false); mc.process(L, R, 128); g_on = 0; cnt = g_cnt;
    LCHECK(cnt == 0, "MasterChain::setLowLatency on / off with configure and process: %lu allocations", cnt);
  }
#else
  std::printf("allocation checks skipped (glibc without a sanitizer only)\n");
#endif
  std::printf(fails ? "live_lowlat: %d FAILED\n" : "live_lowlat: all passed\n", fails);
  return fails ? 1 : 0;
#endif
}
