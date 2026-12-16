// ML-3d (ctest `live_fxstate`, docs/port/MASTER-LEARN-NATIVE.md 3(d)): what pump MASTER learned, back to the song. pump MASTER on the master track of a playing song (ELECTRO).
// (1) The call: the capability bit, E_ARG, nothing before anything was learned. (2) LEARN while playing, then STOP: nothing is read while the song plays (collect() after every quantum); after the stop the text comes
//     (fx_state_poll), it is an analysis ("pumpmaster1", with its loudness), it comes once; E_LIMIT keeps the record. (3) CANCEL: nothing comes. (4) FINISH while playing: read at the stop, not before. (5) A reload restores it:
//     a plan whose slot carries the text as pst.analysis makes an instance that says "learned" (report t[6]) with the same loudness (t[7]) at once, without a LEARN. (6) No allocation in thunder_live_process across the
//     LEARN, the stop and the read (glibc malloc / free counted around the process call only: the read itself is the control side's).
#include <atomic>
#include <cstdlib>
#include <functional>
#include <new>
#include <thread>

#include "live_common.h"
#include "fx/fxhost.h"
#include "engine/layer_pe.h"
using namespace lt;

#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && !defined(THUNDER_SANITIZE_BUILD)
#define ALLOC_AUDIT 1
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*); }
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" {
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); }
}
#endif

namespace {
const std::string MST = "[{\"type\":\"pmaster\",\"on\":true}]";
struct Got { int at = -1, n = 0; std::string text; unsigned long allocs = 0; uint32_t r[5] = {0, 0, 0, 0, 0}; };
bool g_limitTest = false, g_limitSeen = false;
int pollState(LiveHost* L, std::string* text) {
  thunder_live_fx_state s; std::memset(&s, 0, sizeof s); s.size = sizeof s; std::vector<char> b(65536);
  if (g_limitTest) { char small[16]; const int r0 = L->fxStatePoll(&s, small, 16); if (r0 == THUNDER_LIVE_E_LIMIT && s.len > 16) g_limitSeen = true; else if (r0 != 0) g_limitSeen = false; }
  const int rc = L->fxStatePoll(&s, b.data(), (int)b.size()); if (rc == 1 && text) *text = std::string(b.data(), (size_t)s.len);
  if (rc == 1) CHECK(s.track == 32 && s.slot == 0 && std::strcmp(s.key, "analysis") == 0 && fx_pump_key(s.pump_type) && std::strcmp(fx_pump_key(s.pump_type), "master") == 0, "the record names the master's slot 0, 'analysis', MASTER");
  return rc;
}
// The song with MASTER. An AUDIO thread pulls quanta as fast as it can (the shell's callback; the live host's quantum counter q is published); this thread is the CONTROL thread: ev(H, q) fires each event once when the
// audio side has reached quantum q (holds, the stop), and collect() and the poll run in between (the shell's control loop collects every 5 ms). `total` quanta in all.
struct Ev { int q; std::function<void(Host&)> f; };
Got run(const std::string& text, const PadSet& ps, int total, std::vector<Ev> evs, bool countAlloc = false) {
  Got g; Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); if (!H.h) return g;
  H.song(text); H.loadPads(ps); H->play(playOpts(0));
  H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)MST.data(), MST.size(), 120); H->fxCommit(THUNDER_LIVE_MASTER, -1);
  std::atomic<int> q{0}; std::atomic<bool> go{true}; std::atomic<int> gate{0};   // gate: the quantum the audio thread may run up to (the control side lets it on after each event)
  std::atomic<unsigned long> allocs{0};
  std::thread au([&] { thunder::pe_prepare();   // (layer_pe.h: every thread that renders under an allocation rule makes its Plaits / Elements workspace first, as the shells' audio threads do)
    std::vector<float> a(128), b(128); int64_t fr = 0; const auto t0 = std::chrono::steady_clock::now();
    while (go.load()) { const int k = q.load(); if (k >= gate.load()) { std::this_thread::yield(); continue; }
      std::this_thread::sleep_until(t0 + std::chrono::microseconds((int64_t)k * 128 * 1000000 / 48000));   // real time: the control side's waits (100 ms after a stop, retries) are in wall-clock time
#ifdef ALLOC_AUDIT
      if (countAlloc) { g_cnt = 0; g_on = 1; }
#endif
      H->process(a.data(), b.data(), 128, fr, 0);
#ifdef ALLOC_AUDIT
      if (countAlloc) { g_on = 0; allocs += g_cnt; }
#endif
      fr += 128; q.store(k + 1); } });
  size_t ei = 0;
  for (;;) {
    const int nextEv = ei < evs.size() ? evs[ei].q : total;
    gate.store(nextEv);
    while (q.load() < nextEv) { H->collect(); std::string t; if (pollState(H.h, &t) == 1) { if (g.at < 0) g.at = q.load(); g.n++; g.text = t; } std::this_thread::sleep_for(std::chrono::microseconds(200)); }
    if (ei >= evs.size()) break;
    evs[ei].f(H); ei++;
  }
  // after the last quantum asked for: the audio side runs on (stopped, silent) while the control side keeps collecting, 3 s of wall-clock time at most (a loaded machine runs late), 0.5 s more once a record came
  gate.store(1 << 30); const auto tEnd = std::chrono::steady_clock::now() + std::chrono::seconds(3); auto tGot = tEnd;
  while (std::chrono::steady_clock::now() < std::min(tEnd, tGot)) { H->collect(); std::string t; if (pollState(H.h, &t) == 1) { if (g.at < 0) g.at = q.load(); g.n++; g.text = t; tGot = std::chrono::steady_clock::now() + std::chrono::milliseconds(500); } std::this_thread::sleep_for(std::chrono::microseconds(200)); }
  go.store(false); au.join(); g.allocs = allocs.load(); for (int i = 0; i < 5; i++) g.r[i] = H->learnReads()[i];
  (void)countAlloc;
  return g;
}
double field(const std::string& t, const char* k) { const std::string n = std::string(";") + k + "="; const size_t i = t.find(n); return i == std::string::npos ? NAN : std::atof(t.c_str() + i + n.size()); }
}  // namespace

int main() {
  const std::string text = electro();
  if (text.empty()) { std::printf("FAIL: cannot read ELECTRO\n"); return 1; }
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_FXSTATE) != 0, "the capability bit (caps 0x%x)", thunder_live_caps());
  CHECK(sizeof(thunder_live_fx_state) == 40, "the record is 40 bytes (%zu)", sizeof(thunder_live_fx_state));
  CHECK(thunder_live_fx_state_poll(nullptr, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG, "a NULL handle is E_ARG");
  PadSet ps;
#if defined(THUNDER_HAVE_TFX) && defined(THUNDER_HAVE_PUMP)
  { Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); thunder_live_fx_state s; std::memset(&s, 0, sizeof s); char b[8];
    CHECK(H->fxStatePoll(&s, b, 8) == THUNDER_LIVE_E_ARG, "size 0 is E_ARG"); s.size = sizeof s; CHECK(H->fxStatePoll(&s, nullptr, 8) == THUNDER_LIVE_E_ARG, "NULL text with a capacity"); CHECK(H->fxStatePoll(&s, b, 8) == 0, "nothing yet"); }
  const int Q = 1500, STOP = 1200;   // ~3.2 s of song, then the stop
  std::string learned;

  {   // ---- (2) LEARN while playing, then STOP; (6) no allocation ----
    const Got g = run(text, ps, Q, {{30, [](Host& H) { CHECK(H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0) == 0, "LEARN"); }}, {STOP, [](Host& H) { CHECK(H->stop(-1) == 0, "STOP"); }}}, true);
    CHECK(g.n == 1, "the analysis came once (%d; reads: got %u, no answer %u, not silent %u, no MASTER %u, listening %u)", g.n, g.r[0], g.r[1], g.r[2], g.r[3], g.r[4]);
    CHECK(g.at > STOP, "not before the stop (quantum %d, stop at %d)", g.at, STOP);
    CHECK(g.at >= 0 && g.at < STOP + 1200, "within about 3 s of it (%d quanta)", g.at - STOP);
    CHECK(g.text.compare(0, 11, "pumpmaster1") == 0 && std::isfinite(field(g.text, "lufs")) && field(g.text, "sec") > 2.5, "an analysis: %.60s... (lufs %g, sec %g)", g.text.c_str(), field(g.text, "lufs"), field(g.text, "sec"));
#ifdef ALLOC_AUDIT
    CHECK(g.allocs == 0, "no allocation in process across LEARN, STOP and the read: %lu", g.allocs);
#endif
    learned = g.text;
  }
  {   // ---- (3) CANCEL ----
    const Got g = run(text, ps, Q, {{30, [](Host& H) { H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0); }}, {600, [](Host& H) { H->fxHold(32, 0, "pmaster", 3, 3, 0, 0, 0); }}, {STOP, [](Host& H) { H->stop(-1); }}});
    CHECK(g.n == 0, "CANCEL: nothing comes (%d)", g.n);
  }
  {   // ---- (4) FINISH while playing: read at the stop ----
    const Got g = run(text, ps, Q, {{30, [](Host& H) { H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0); }}, {900, [](Host& H) { H->fxHold(32, 0, "pmaster", 3, 2, 0, 0, 0); }}, {STOP, [](Host& H) { H->stop(-1); }}});
    CHECK(g.n == 1 && g.at > STOP, "FINISH while playing: read once, after the stop (%d at %d)", g.n, g.at);
    CHECK(g.text.compare(0, 11, "pumpmaster1") == 0 && field(g.text, "sec") < field(learned, "sec"), "it is the FINISHed one (sec %g < %g)", field(g.text, "sec"), field(learned, "sec"));
  }
  {   // ---- E_LIMIT keeps the record ----
    g_limitTest = true;
    const Got g = run(text, ps, Q, {{30, [](Host& H) { H->fxHold(32, 0, "pmaster", 3, 1, 0, 0, 0); }}, {STOP, [](Host& H) { H->stop(-1); }}});
    g_limitTest = false;
    CHECK(g.n == 1 && g_limitSeen, "too small: E_LIMIT with the size, the record kept, then it comes once (%d, %d)", g.n, (int)g_limitSeen);
  }
  {   // ---- (5) a reload restores it ----
    std::string js = learned; std::string esc; for (char c : js) { if (c == '"' || c == '\\') esc += '\\'; esc += c; }
    const std::string withPst = "[{\"type\":\"pmaster\",\"on\":true,\"pst\":{\"analysis\":\"" + esc + "\"}}]";
    for (int pass = 0; pass < 2; pass++) {
      const std::string& plan = pass ? withPst : MST;
      Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); H.song(text); H.loadPads(ps); H->play(playOpts(0));
      H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)plan.data(), plan.size(), 120); H->fxCommit(THUNDER_LIVE_MASTER, -1);
      H->fxTelOn(32, 0, "pmaster", 0, 0); int64_t fr = 0; H.run(128 * 40, 128, fr);
      thunder_live_fx_tel h; std::memset(&h, 0, sizeof h); h.size = sizeof h; std::vector<float> t(1024); float r[1]; int n = 0; float lastValid = -1, lastLufs = 0;
      while (H->fxTelPoll(&h, t.data(), 1024, r, 0) == 1) { n++; lastValid = t[6]; lastLufs = t[7]; }
      CHECK(n > 0, "reports (%d)", n);
      if (pass == 0) CHECK(lastValid < 0.5f, "without the text: not learned");
      else CHECK(lastValid >= 0.5f && std::fabs(lastLufs - field(learned, "lufs")) < 0.002, "with pst.analysis: learned at once, loudness %g (the text says %g)", lastLufs, field(learned, "lufs"));
    }
  }
  {   // ---- (7) the learned analysis does not carry into the next plan (FxHost::plan reused the pump instance by key and kept what it had learned: "auto master loads already learned") ----
    std::string esc; for (char c : learned) { if (c == '"' || c == '\\') esc += '\\'; esc += c; }
    const std::string withPst = "[{\"type\":\"pmaster\",\"on\":true,\"pst\":{\"analysis\":\"" + esc + "\"}}]";
    Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); H.song(text); H.loadPads(ps); H->play(playOpts(0)); int64_t fr = 0;
    auto learnedNow = [&](const std::string& plan, float* lufs) {
      H->fxPlan(THUNDER_LIVE_MASTER, (const uint8_t*)plan.data(), plan.size(), 120); H->fxCommit(THUNDER_LIVE_MASTER, -1);
      H->fxTelOn(32, 0, "pmaster", 0, 0); H.run(128 * 40, 128, fr);
      thunder_live_fx_tel h; std::memset(&h, 0, sizeof h); h.size = sizeof h; std::vector<float> t(1024); float r[1]; float v = -1; *lufs = 0;
      while (H->fxTelPoll(&h, t.data(), 1024, r, 0) == 1) { v = t[6]; *lufs = t[7]; }
      return v >= 0.5f; };
    float lu = 0;
    CHECK(learnedNow(withPst, &lu) && std::fabs(lu - field(learned, "lufs")) < 0.002, "7: a plan with the analysis: learned");
    CHECK(!learnedNow(MST, &lu), "7: the next plan has no analysis: the same slot is NOT learned any more (a reused instance kept it)");
    CHECK(learnedNow(withPst, &lu) && std::fabs(lu - field(learned, "lufs")) < 0.002, "7: and the analysis again: learned");
    CHECK(learnedNow(withPst, &lu), "7: the same text again keeps it (no needless new instance)");
  }
#else
  std::printf("  (no effects / pump library: the call only)\n");
#endif
  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "OK", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
