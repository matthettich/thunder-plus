// N4 (ctest `live_player`): THE BUFFER PLAYER on the dry bus (live.h BUFFER PLAYER, THUNDER_LIVE_CAP2_PLAYER; live/dry_player.h).
//   1. the API: the cap, the bounds, the budget; nothing sounds without a clip.
//   2. LEVEL, PITCH, LENGTH: 44.1, 48 and 96 kHz clips, mono and stereo: the straight line between samples, sample for sample, and its length; with the limiter the same, 3 ms later.
//   3. NO CLICKS: start inside a clip, stop, seek, a selection's end, a file that ends on a loud sample, a loop with a step; a seamless loop is left as it is.
//   4. DATA THAT COMES LATE and in any order: it starts, waits, goes on where it was; missing data is never read.
//   5. THE RECORDS: start, end, position at the frame the sound leaves.
//   6. A CLIP REPLACED or closed while it plays: it fades; freed by collect, only then.
//   7. THE SONG DOES NOT NOTICE; a stop leaves the player alone.
//   8. FIVE MINUTES in stereo: memory and time.
//   9. STRESS and ALLOCATION on the audio path.
//  10. THE REVIEW (27 Dec): a file of huge values, a slow fade over missing data (a sentinel), whole-clip loops, a quick stop in a slow fade, a stop after a play booked ahead, fast loops and their records, memory with no audio thread, a booked play and the limiter.
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
#include <execinfo.h>
#include <dlfcn.h>
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0; static thread_local char g_first[2048]; static thread_local bool g_have = false;
static void note(const char* w) { g_cnt++; if (!g_have) { g_have = true; void* bt[14]; int n = backtrace(bt, 14); char** sy = backtrace_symbols(bt, n); std::snprintf(g_first, sizeof g_first, "%s", w); for (int i = 2; i < n && std::strlen(g_first) < 1700; i++) { std::strcat(g_first, " <- "); std::strncat(g_first, sy[i], 110); } std::free(sy); } }
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) { g_on = 0; note("malloc"); g_on = 1; } return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) { g_on = 0; note("calloc"); g_on = 1; } return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) { g_on = 0; note("realloc"); g_on = 1; } return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) { g_on = 0; note("free"); g_on = 1; } __libc_free(p); }
static void* nextSym(const char* n) { return dlsym(RTLD_NEXT, n); }
int posix_memalign(void** r, size_t a, size_t n) { const int on = g_on; g_on = 0; static int (*f)(void**, size_t, size_t) = (int (*)(void**, size_t, size_t))nextSym("posix_memalign"); if (on) note("posix_memalign"); g_on = on; return f(r, a, n); }
void* aligned_alloc(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("aligned_alloc"); if (on) note("aligned_alloc"); g_on = on; return f(a, n); }
void* memalign(size_t a, size_t n) { const int on = g_on; g_on = 0; static void* (*f)(size_t, size_t) = (void* (*)(size_t, size_t))nextSym("memalign"); if (on) note("memalign"); g_on = on; return f(a, n); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0; static char g_first[1]; static bool g_have = false;
#endif

#include "live_common.h"
using namespace lt;
using V = std::vector<float>;
static double pk(const V& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }
static double step(const V& v, size_t a, size_t b) { double p = 0; for (size_t i = std::max<size_t>(a, 1); i < b && i < v.size(); i++) p = std::max(p, std::fabs((double)v[i] - v[i - 1])); return p; }
static thunder_live_player_note pn(int voice, int clip, int64_t from, int64_t to, uint32_t flags = THUNDER_LIVE_PLAYER_NOLIM) {
  thunder_live_player_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = voice; n.clip = clip; n.flags = flags; n.tag = 7; n.from = from; n.to = to; n.pos = from; n.rate = 1; n.gain = 1; n.at = -1; return n; }
static int fill(Host& H, int clip, const V& l, const V& r, int64_t a = 0, int64_t b = -1) {
  if (b < 0) b = (int64_t)l.size();
  for (int64_t o = a; o < b; o += THUNDER_LIVE_PLAYER_BLOCK) { const int64_t n = std::min<int64_t>(THUNDER_LIVE_PLAYER_BLOCK, (int64_t)l.size() - o); if (const int rc = H.h->playerData(clip, o, l.data() + o, r.empty() ? nullptr : r.data() + o, n)) return rc; }
  return 0; }
static int clip(Host& H, int id, const V& l, const V& r, double rate) { const int rc = H.h->playerOpen(id, r.empty() ? 1 : 2, (int64_t)l.size(), rate); return rc ? rc : fill(H, id, l, r); }
static V sine(size_t n, double hz, double rate, double a, double ph = 0) { V v(n); for (size_t i = 0; i < n; i++) v[i] = (float)(a * std::sin(2 * 3.14159265358979323846 * hz * (double)i / rate + ph)); return v; }
struct Rec { int voice, state; uint32_t tag; int64_t f; double pos, inc; };
static std::vector<Rec> recs(Host& H) { std::vector<Rec> o; for (auto& e : H.poll()) if (evType(e) == THUNDER_LIVE_EV_PLAYER) { auto p = evAs<thunder_live_ev_player>(e); CHECK(p.h.bytes == sizeof p, "size"); o.push_back({p.voice, p.state, p.tag, p.h.f, p.pos, p.inc}); } return o; }

int main() {
  // 1
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_PLAYER) != 0, "cap PLAYER");
  { Host H(opts()); if (!H.h) return 1;
    CHECK(H.h->playerOpen(-1, 1, 10, SR) == THUNDER_LIVE_E_ARG && H.h->playerOpen(8, 1, 10, SR) == THUNDER_LIVE_E_ARG && H.h->playerOpen(0, 3, 10, SR) == THUNDER_LIVE_E_ARG && H.h->playerOpen(0, 1, 0, SR) == THUNDER_LIVE_E_ARG && H.h->playerOpen(0, 1, 10, NAN) == THUNDER_LIVE_E_ARG, "open bounds");
    CHECK(H.h->playerOpen(0, 2, INT64_MAX, SR) == THUNDER_LIVE_E_LIMIT && H.h->playerOpen(0, 2, 33554433, SR) == THUNDER_LIVE_E_LIMIT, "over the budget");
    CHECK(H.h->playerOpen(0, 2, 28800000, 96000) == 0 && H.h->playerOpen(1, 2, 28800000, 96000) == THUNDER_LIVE_E_LIMIT && H.h->playerOpen(0, 2, 28800000, 96000) == 0, "five minutes at 96 kHz fit, once; the same name again takes its place");
    const V l = sine(40000, 200, SR, 0.5); CHECK(clip(H, 0, l, {}, SR) == 0, "clip");
    CHECK(H.h->playerData(1, 0, l.data(), nullptr, 100) == THUNDER_LIVE_E_ARG && H.h->playerData(0, 5, l.data(), nullptr, 100) == THUNDER_LIVE_E_ARG && H.h->playerData(0, 0, l.data(), nullptr, 100) == THUNDER_LIVE_E_ARG && H.h->playerData(0, 32768, l.data(), nullptr, 7233) == THUNDER_LIVE_E_ARG && H.h->playerData(0, 49152, l.data(), nullptr, 1) == THUNDER_LIVE_E_ARG && H.h->playerData(0, 0, nullptr, nullptr, 16384) == THUNDER_LIVE_E_ARG, "data bounds");
    auto bad = [&](void (*f)(thunder_live_player_note&)) { auto n = pn(0, 0, 0, 40000); f(n); return H.h->playerPlay(&n) == THUNDER_LIVE_E_ARG; };
    CHECK(bad([](thunder_live_player_note& n) { n.voice = 16; }) && bad([](thunder_live_player_note& n) { n.clip = 2; }) && bad([](thunder_live_player_note& n) { n.to = 40001; }) && bad([](thunder_live_player_note& n) { n.from = n.pos = 40000; }) && bad([](thunder_live_player_note& n) { n.pos = 40000; }) && bad([](thunder_live_player_note& n) { n.rate = 0; }) && bad([](thunder_live_player_note& n) { n.rate = NAN; }) && bad([](thunder_live_player_note& n) { n.gain = -1; }) && bad([](thunder_live_player_note& n) { n.flags = 4; }) && bad([](thunder_live_player_note& n) { n.size = 8; }), "play bounds");
    CHECK(H.h->playerPlay(nullptr) == THUNDER_LIVE_E_ARG && H.h->playerStop(1, -1, -1) == THUNDER_LIVE_E_ARG && H.h->playerClose(8) == THUNDER_LIVE_E_ARG && thunder_live_player_play(nullptr, nullptr) != 0 && thunder_live_player_open(nullptr, 0, 1, 1, SR) != 0, "null"); }
  // 2
  for (double rate : {44100.0, 48000.0, 96000.0}) for (int st = 0; st < 2; st++) for (double pitch : {1.0, 1.4983}) {
    Host H(opts()); int64_t f = 0; const size_t n = (size_t)(rate * 0.7) + 11; const V l = sine(n, 997, rate, 0.6, 0.4), r = st ? sine(n, 440, rate, 0.3, 1.1) : V(); CHECK(clip(H, 2, l, r, rate) == 0, "clip");
    auto p = pn(3, 2, 0, (int64_t)n); p.rate = pitch; CHECK(H.h->playerPlay(&p) == 0, "play"); V a, b; H.run(a, b, 60000, 480, f);
    const double inc = pitch * rate / SR; double d = 0; size_t k = 0; double x = 0;
    for (; x < (double)n; x += inc, k++) { const size_t j = (size_t)x, q = std::min(j + 1, n - 1); const double w = x - (double)j; const V& R = st ? r : l; d = std::max(d, std::fabs(a[k] - (l[j] + (l[q] - l[j]) * w))); d = std::max(d, std::fabs(b[k] - (R[j] + (R[q] - R[j]) * w))); }
    CHECK(d < 2e-7, "rate %g stereo %d pitch %g: %g", rate, st, pitch, d); if (rate == SR && pitch == 1) { bool same = true; for (size_t i = 0; i < n; i++) same = same && a[i] == l[i]; CHECK(same, "bit for bit"); }
    CHECK(pk(a, k + 640, a.size()) == 0 && step(a, k - 2, k + 640) < 0.14, "it ends after %zu frames, no click", k);
    auto q = pn(3, 2, 0, (int64_t)n, 0); q.rate = pitch; q.at = f + 200; V c, e; H.h->playerPlay(&q); H.run(c, e, 60200, 480, f); c.erase(c.begin(), c.begin() + 200); double dl = 0; for (size_t i = 0; i < k; i++) dl = std::max(dl, (double)std::fabs(a[i] - c[i + 144])); CHECK(dl < 1e-6, "through the limiter: 144 frames later, the same (%g)", dl); }
  // 3: 100 Hz at 0.8: its own steps are at most 0.0105; a click would be up to 0.8
  { Host H(opts()); int64_t f = 0; const V l = sine(96000, 100, SR, 0.8, 1.5707963); clip(H, 0, l, {}, SR); const double lim = 0.022; V a, b;
    auto p = pn(0, 0, 24000, 72000); H.h->playerPlay(&p); H.run(a, b, 9600, 480, f); CHECK(step(a, 0, 9600) < lim && pk(a, 200, 9600) > 0.79, "starts inside: %g", step(a, 0, 9600));
    H.h->playerStop(1, 0.005, -1); a.clear(); H.run(a, b, 4800, 480, f); CHECK(step(a, 0, 4800) < lim && pk(a, 300, 4800) == 0, "stop: %g", step(a, 0, 4800));
    H.h->playerPlay(&p); H.run(b, b, 4800, 480, f); a.clear(); for (int i = 0; i < 40; i++) { p.pos = 24000 + (i * 7919) % 47000; H.h->playerPlay(&p); H.run(a, b, 1000, 250, f); } CHECK(step(a, 1, a.size()) < 0.03 && pk(a, 0, a.size()) < 1.61, "seeks: %g", step(a, 1, a.size()));
    p.pos = 71000; p.at = f + 200; H.h->playerPlay(&p); a.clear(); H.run(a, b, 5000, 480, f); a.erase(a.begin(), a.begin() + 200); CHECK(step(a, 1, 4800) < 0.03 && pk(a, 1000, 4800) < 0.01 && pk(a, 1700, 4800) == 0, "a selection's end: %g", step(a, 1, 4800));
    const V e(l.begin(), l.begin() + 48001); clip(H, 1, e, {}, SR); auto q = pn(1, 1, 0, 48001); q.at = f + 200; H.h->playerPlay(&q); a.clear(); H.run(a, b, 53000, 480, f); a.erase(a.begin(), a.begin() + 200); CHECK(a[0] == e[0] && a[48000] == e[48000] && step(a, 1, 52800) < 0.03 && pk(a, 48600, 52800) == 0, "a file that ends on %g: %g", (double)e[48000], step(a, 1, 52800));
    p = pn(0, 0, 24000, 24000 + 480 * 20, THUNDER_LIVE_PLAYER_NOLIM | THUNDER_LIVE_PLAYER_LOOP); p.at = f + 200; H.h->playerPlay(&p); a.clear(); H.run(a, b, 48200, 480, f); a.erase(a.begin(), a.begin() + 200); double d = 0; for (size_t i = 200; i < 48000; i++) d = std::max(d, (double)std::fabs(a[i] - l[24000 + i % 9600])); CHECK(d < 2e-4, "a seamless loop is not touched: %g", d);
    p.to = 24000 + 480 * 20 + 240; p.at = f + 200; H.h->playerPlay(&p); a.clear(); H.run(a, b, 48000, 480, f); CHECK(step(a, 1, 48000) < 0.06 && pk(a, 0, 48000) < 1.9, "a loop with a step: %g", step(a, 1, 48000));
    H.h->playerStop(0xFFFF, 0, -1); a.clear(); H.run(a, b, 960, 480, f); CHECK(pk(a, 200, 960) < 1e-3, "stop at once"); }
  // 4
  { Host H(opts()); int64_t f = 0; const V l = sine(400000, 150, SR, 0.5, 0.3); V a, b; H.h->playerOpen(0, 1, 400000, SR); auto p = pn(0, 0, 0, 400000); p.pos = p.from = 98304; H.h->playerPlay(&p); H.run(a, b, 4800, 480, f); CHECK(pk(a, 0, 4800) == 0, "nothing there: silent");
    auto r = recs(H); CHECK(r.size() == 1 && r[0].state == THUNDER_LIVE_PLAYER_WAITING && r[0].tag == 7, "waiting");
    fill(H, 0, l, {}, 98304, 98304 + 16384); a.clear(); H.run(a, b, 24000, 480, f); CHECK(pk(a, 200, 15000) > 0.49 && step(a, 1, 24000) < 0.02 && pk(a, 16384, 24000) == 0, "plays what is there, then waits: %g", step(a, 1, 24000));
    r = recs(H); CHECK(r.size() >= 2 && r.front().state == THUNDER_LIVE_PLAYER_PLAYING && r.back().state == THUNDER_LIVE_PLAYER_WAITING, "records");
    fill(H, 0, l, {}, 0, 98304); H.run(b, b, 4800, 480, f); CHECK(recs(H).empty(), "still waiting"); fill(H, 0, l, {}, 98304, 400000); a.clear(); const int64_t f1 = f; H.run(a, b, 48000, 480, f); r = recs(H); CHECK(!r.empty() && r[0].state == THUNDER_LIVE_PLAYER_PLAYING && r[0].pos > 98304 + 15000 && r[0].pos < 98304 + 16384, "goes on where it was: %g", r.empty() ? -1 : r[0].pos);
    double d = 0; for (int64_t i = 300; i < 48000; i++) d = std::max(d, (double)std::fabs(a[(size_t)i] - l[(size_t)((int64_t)r[0].pos + i - (r[0].f - f1))])); CHECK(d < 1e-6 && step(a, 1, 48000) < 0.02, "the right place: %g", d); }
  // 5
  { Host H(opts()); int64_t f = 0; const V l = sine(30000, 150, SR, 0.5); clip(H, 0, l, {}, 24000); V a, b; auto p = pn(5, 0, 1000, 30000, 0); p.at = 777; p.tag = 0xFFFFFFFFu; H.h->playerPlay(&p); H.run(a, b, 72000, 333, f); auto r = recs(H);
    CHECK(r.size() > 10 && r[0].state == 1 && r[0].f == 777 + 144 && r[0].pos == 1000 && r[0].inc == 0.5 && r[0].tag == 0xFFFFFFFFu && r[0].voice == 5, "start %lld", r.empty() ? -1LL : (long long)r[0].f);
    for (auto& e : r) CHECK(std::fabs(e.pos - (1000 + 0.5 * (double)(e.f - 921))) < 1e-6, "position %g at %lld", e.pos, (long long)e.f); CHECK(r.back().state == 0 && r.back().f == 921 + 58000, "end %lld", (long long)r.back().f); }
  // 6
  { Host H(opts()); int64_t f = 0; const V l = sine(96000, 100, SR, 0.8), m = sine(96000, 300, SR, 0.2); V a, b; clip(H, 0, l, {}, SR); auto p = pn(0, 0, 0, 96000); H.h->playerPlay(&p); H.run(a, b, 5000, 480, f); H.h->collect(); const size_t one = 96000 * 4; CHECK(H.h->playerBytesForTest() == one, "one clip");
    clip(H, 0, m, {}, SR); H.h->playerPlay(&p); CHECK(H.h->playerBytesForTest() == 2 * one, "two while the audio side holds the first"); a.clear(); H.run(a, b, 4800, 480, f); H.h->collect(); CHECK(H.h->playerBytesForTest() == one && step(a, 1, 4800) < 0.03 && pk(a, 400, 4800) < 0.201, "the first faded and was freed: %g", step(a, 1, 4800));
    H.h->playerClose(-1); H.run(a, b, 4800, 480, f); H.h->collect(); CHECK(H.h->playerBytesForTest() == 0 && pk(a, a.size() - 4000, a.size()) == 0 && H.h->playerPlay(&p) == THUNDER_LIVE_E_ARG, "closed");
    for (int i = 0; i < 16; i++) CHECK(H.h->playerOpen(i % 8, 1, 100, SR) == 0, "open %d", i); CHECK(H.h->playerOpen(0, 1, 100, SR) == THUNDER_LIVE_E_BUSY, "no audio thread: busy, not more and more memory"); H.run(a, b, 480, 480, f); H.h->collect(); CHECK(H.h->playerOpen(0, 1, 100, SR) == 0, "then again"); }
  // 7
  { static PadSet ps; V a[3], b[3]; const V l = sine(200000, 333, SR, 0.1);
    for (int k = 0; k < 3; k++) { Host H(opts()); int64_t f = 0; H.loadPads(ps); if (k != 1) { H.song(electro()); auto o = playOpts(0); H.h->play(o); } if (k) { clip(H, 0, l, {}, SR); auto p = pn(0, 0, 0, 200000); p.at = 9000; H.h->playerPlay(&p); } H.run(a[k], b[k], 96000, 480, f); if (k == 2) { H.h->stop(-1); V c, d; H.run(c, d, 48000, 480, f); CHECK(pk(c, 40000, 48000) > 0.09, "a stop leaves the player alone"); } }
    double d = 0; for (size_t i = 0; i < 96000; i++) d = std::max(d, (double)std::fabs(a[2][i] - (a[0][i] + a[1][i]))); CHECK(d < 1e-6 && pk(a[0], 0, 96000) > 0.05, "song + player = the song + the player: %g", d); }
  // 8
  { Host H(opts()); int64_t f = 0; const size_t n = 14400000; const V l = sine(n, 100, SR, 0.4), r = sine(n, 101, SR, 0.4); const auto t0 = std::chrono::steady_clock::now(); CHECK(clip(H, 0, l, r, SR) == 0, "five minutes"); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    auto p = pn(0, 0, 0, (int64_t)n); p.pos = (int64_t)n - 96000; H.h->playerPlay(&p); V a, b; const auto t1 = std::chrono::steady_clock::now(); H.run(a, b, 96000, 480, f); const double run = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count(); double d = 0; for (size_t i = 200; i < 96000; i++) d = std::max(d, (double)std::fabs(b[i] - r[n - 96000 + i])); CHECK(d == 0, "its end: %g", d); std::printf("five minutes stereo: %.0f MB, filled in %.0f ms; two seconds played in %.1f ms\n", (double)H.h->playerBytesForTest() / 1e6, ms, run); }
  // 9
  { Host H(opts()); int64_t f = 0; uint32_t s = 12345; auto rnd = [&](uint32_t n) { s = s * 1664525u + 1013904223u; return (s >> 8) % n; }; V src = sine(100000, 500, SR, 0.2), a(480), b(480); double worst = 0;
    for (int it = 0; it < 6000; it++) {
      const int c = (int)rnd(8), v = (int)rnd(16);
      switch (rnd(8)) {
        case 0: { const int64_t n = 1 + (int64_t)rnd(100000); (void)H.h->playerOpen(c, 1 + (int)rnd(2), n, 8000 + rnd(180000)); break; }
        case 1: case 2: (void)H.h->playerData(c, (int64_t)rnd(7) * 16384, src.data(), src.data(), 16384); break;
        case 3: case 4: case 5: { auto p = pn(v, c, rnd(1000), 1000 + rnd(60000), rnd(4)); p.pos = p.from + rnd(100); p.rate = rnd(9) ? 0.25 + rnd(400) / 100.0 : 200; p.at = rnd(3) ? -1 : f + rnd(3000); (void)H.h->playerPlay(&p); break; }
        case 6: (void)H.h->playerStop(rnd(65536), rnd(100) / 1000.0, rnd(2) ? -1 : f + rnd(2000)); break;
        default: if (!rnd(4)) (void)H.h->playerClose((int)rnd(9) - 1); }
      const int n = 1 + (int)rnd(480); g_on = 1; const int rc = H.h->process(a.data(), b.data(), n, f, 0); g_on = 0; f += n; CHECK(rc == 0, "process"); for (int i = 0; i < n; i++) { if (!std::isfinite(a[(size_t)i])) worst = 1e9; worst = std::max(worst, (double)std::fabs(a[(size_t)i])); } if (!rnd(5)) { H.h->collect(); H.poll(); } }
    CHECK(worst < 12, "finite and sane: %g", worst); CHECK(g_cnt == 0, "%lu allocations on the audio path: %s", g_cnt, g_first); H.h->playerClose(-1); H.run(a, b, 48000, 480, f); H.h->collect(); CHECK(H.h->playerBytesForTest() == 0, "all freed"); }
  // 10
  { Host H(opts()); int64_t f = 0; V a, b; V bad(3000, 1e38f); bad[5] = NAN; bad[6] = INFINITY; clip(H, 0, bad, {}, SR); clip(H, 1, V(20000, 0.25f), {}, SR); for (uint32_t fl : {0u, 2u}) { auto p = pn(0, 0, 0, 3000, fl); p.gain = 4; H.h->playerPlay(&p); H.run(a, b, 9600, 480, f); p = pn(0, 1, 0, 20000, fl); H.h->playerPlay(&p); a.clear(); H.run(a, b, 9600, 480, f); CHECK(std::fabs(a[8000] - 0.25) < 1e-6, "after a bad file: %g", (double)a[8000]); } }
  { Host H(opts()); int64_t f = 0; V a, b; const V l = sine(60000, 150, SR, 0.5); for (double fade : {0.02, 1.0}) for (int late = 0; late < 12; late++) { H.h->playerOpen(0, 1, 60000, SR); { V junk(60000, 1234.f); for (auto& c : H.h->playerClipsForTest()) if (c->frames == 60000) std::copy(junk.begin(), junk.end(), c->data.get()); }
      fill(H, 0, l, {}, 0, 16384); auto p = pn(0, 0, 0, 60000); p.pos = p.from = 0; H.h->playerPlay(&p); H.run(b, b, 15000 + late * 128, 128, f); H.h->playerStop(1, fade, -1); a.clear(); H.run(a, b, 9600, 128, f); CHECK(pk(a, 0, 9600) < 0.52, "fade %g: missing data is never read: %g", fade, pk(a, 0, 9600)); H.h->collect(); } }
  for (double hz : {100.0, 1000.0, 5000.0}) { Host H(opts()); int64_t f = 0; V a, b; const V l = sine(9600, hz, SR, 0.8); clip(H, 0, l, {}, SR); auto p = pn(0, 0, 0, 9600, 3); H.h->playerPlay(&p); H.run(a, b, 48000, 480, f); double d = 0; for (size_t i = 0; i < 48000; i++) d = std::max(d, (double)std::fabs(a[i] - l[i % 9600])); CHECK(d < 1e-6, "a whole clip that loops without a step, %g Hz: %g", hz, d);
    const V o = sine(4410, hz, 44100, 0.8); clip(H, 1, o, {}, 44100); p = pn(1, 1, 0, 4410, 3); p.at = f + 200; H.h->playerStop(1, 0, -1); H.h->playerPlay(&p); a.clear(); H.run(a, b, 48200, 480, f); d = 0; const V w = sine(48000, hz, SR, 0.8); for (size_t i = 100; i < 48000; i++) d = std::max(d, (double)std::fabs(a[i + 200] - w[i])); CHECK(d < 0.8 * (1 - std::cos(3.1416 * hz / 44100)) + 2e-3, "and at another rate: %g", d); }
  { Host H(opts()); int64_t f = 0; V a, b; V l = sine(9600, 100, SR, 0.4); for (size_t i = 0; i < l.size(); i++) l[i] += (float)(0.5 * (double)i / 9600); clip(H, 0, l, {}, SR); auto p = pn(0, 0, 0, 9600, 3); H.h->playerPlay(&p); H.run(a, b, 48000, 480, f); CHECK(step(a, 1, 48000) < 0.03, "a whole clip that loops with a step: %g", step(a, 1, 48000)); }
  { Host H(opts()); int64_t f = 0; V a, b; clip(H, 0, V(480000, 0.5f), {}, SR); auto p = pn(0, 0, 0, 480000); H.h->playerPlay(&p); H.run(a, b, 4800, 480, f); H.h->playerStop(1, 5, -1); H.run(a, b, 4800, 480, f); H.h->playerStop(1, 0.005, -1); a.clear(); H.run(a, b, 1920, 480, f); CHECK(pk(a, 600, 1920) < 1e-3, "a quick stop ends a slow fade: %g", pk(a, 600, 1920));
    H.h->playerPlay(&p); H.run(a, b, 4800, 480, f); recs(H); auto q = p; q.at = f + 96000; q.tag = 9; H.h->playerPlay(&q); H.run(a, b, 24000, 480, f); CHECK(recs(H).size() >= 4, "it still says where it is"); H.h->playerStop(1, 0.005, -1); a.clear(); H.run(a, b, 144000, 480, f); CHECK(pk(a, 600, 144000) < 1e-3, "a stop ends the sound and the booked play: %g", pk(a, 600, 144000)); auto r = recs(H); int e7 = 0, e9 = 0; for (auto& e : r) if (e.state == 0) (e.tag == 7 ? e7 : e9)++; CHECK(e7 == 1 && e9 == 1, "one end each: %d %d", e7, e9); }
  { Host H(opts()); int64_t f = 0; V a, b; clip(H, 0, sine(20000, 100, SR, 0.5), {}, SR); for (int v = 0; v < 16; v++) { auto p = pn(v, 0, 0, 1200, 3); p.rate = 16 * (1 + v); H.h->playerPlay(&p); } H.run(a, b, 48000, 480, f); const size_t n = recs(H).size(); CHECK(n > 16 && n < 16 * 60, "%zu records in a second", n); CHECK(pk(a, 0, 48000) < 16 * 0.5 * 1.05, "no pile-up: %g", pk(a, 0, 48000)); H.h->playerStop(65535, 0.005, -1); H.run(a, b, 4800, 480, f); int e = 0; for (auto& r : recs(H)) e += r.state == 0; CHECK(e == 16, "%d of 16 ends", e); }
  { Host H(opts()); int n = 0; for (int i = 0; i < 16; i++) n += H.h->playerOpen(0, 2, 33554432, SR) == 0; CHECK(n == 2 && H.h->playerBytesForTest() <= 2 * THUNDER_LIVE_PLAYER_BYTES, "no audio thread: %d of 16", n); }
  { Host H(opts()); int64_t f = 0; V a, b; clip(H, 0, V(9600, 0.25f), {}, SR); auto p = pn(1, 0, 0, 9600, 0); p.at = (int64_t)1 << 40; H.h->playerPlay(&p); H.h->lowLatency(1); p = pn(0, 0, 0, 9600, 0); p.at = f + 200; H.h->playerPlay(&p); H.run(a, b, 4800, 480, f); size_t k = 0; while (k < a.size() && std::fabs(a[k]) < 1e-4) k++; CHECK(k == 248, "a booked play does not keep the limiter from its LOW LATENCY look-ahead: %zu", k); }
  { Host H(opts()); int64_t f = 0; V a, b; V c(100, 0.5f); c[99] = 0; clip(H, 0, c, {}, SR); clip(H, 1, V(4800, 0.f), {}, SR); auto p = pn(0, 0, 0, 100, 0); H.h->playerPlay(&p); H.run(a, b, 4800, 480, f); CHECK(std::fabs(pk(a, 0, 4800) - 0.5) < 1e-6, "a click shorter than a quantum comes out of the limiter: %g", pk(a, 0, 4800)); p = pn(0, 1, 0, 4800, 0); H.h->playerPlay(&p); a.clear(); H.run(a, b, 4800, 480, f); CHECK(pk(a, 0, 4800) == 0, "and not with the next sound"); }
  { Host H(opts()); int64_t f = 0; V a, b; const V l(32771, 0.f); H.h->playerOpen(0, 1, 32771, SR); std::fill(H.h->playerClipsForTest()[0]->data.get(), H.h->playerClipsForTest()[0]->data.get() + 32771, 1234.f); fill(H, 0, l, {}, 0, 16384); H.h->playerData(0, 32768, l.data(), nullptr, 3); auto p = pn(0, 0, 0, 32771, 3); p.pos = 32768; H.h->playerPlay(&p); H.run(a, b, 9600, 480, f); CHECK(pk(a, 0, 9600) == 0, "a loop from its last block, the middle missing"); }
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
