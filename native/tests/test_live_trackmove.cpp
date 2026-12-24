// ctest `live_trackmove` (web 884). The MONO count goes up while a song plays: the poly track at 8 becomes track 9 (S.song, S.tfx, S.mix shift; S.tid says so). The ONE call the page makes for it is
// song_publish. Asserted: from the swap on, the moved track keeps playing (the sequencer's state moves with it) through its own effect, level and pan, as a host that had the new layout all along; no click;
// without S.tid (and no
// fx.plan / mix.set) the track plays dry. Needs the effects (else exit 77).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_AUDIT 1
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); }
void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#endif
#include "live_common.h"
using namespace lt;

namespace {
constexpr int kQ = 128, kSwap = 700, kEnd = 1800;   // quanta: the swap is about 1.9 s in, inside song row 0 (a row is 32 lines = 4 s)
const char* kCrush = "{\"type\":\"odrive\",\"on\":true,\"drive\":255,\"tone\":100,\"out\":40,\"mix\":255}";

// one pattern of notes on track `at` (every second line), a few song rows of it; the effect (or none) and the mixer row on the same track
std::string song(int at, bool fx, bool tid) {
  std::string rows, phr = "[", sng = "[", tfx = "[", mix = "[", ids = "[", plen = "[32]";
  for (int r = 0; r < 32; r++) rows += std::string(r ? "," : "") + (r % 2 ? "[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]" : "[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]");
  phr += "[" + rows + "]]";
  for (int y = 0; y < 4; y++) { sng += y ? ",[" : "["; for (int t = 0; t <= 32; t++) sng += std::string(t ? "," : "") + (t == at ? "0" : "-1"); sng += "]"; }
  sng += "]";
  for (int t = 0; t < 32; t++) {
    tfx += std::string(t ? "," : "") + (t == at && fx ? std::string("[") + kCrush + "]" : std::string("[]"));
    mix += std::string(t ? "," : "") + (t == at ? "{\"vol\":160,\"trim\":128,\"pan\":40}" : "{\"vol\":224,\"trim\":128,\"pan\":128}");
    const int id = !tid ? t : (t == 8 ? 15 : (t >= 9 && t <= 15) ? t - 1 : t);   // one more MONO track: an empty one comes in at 8, everything from 8 up moves one on
    ids += std::string(t ? "," : "") + std::to_string(id);
  }
  tfx += "]"; mix += "]"; ids += "]";
  return "{\"v\":9,\"bpm\":120,\"swing\":50,\"ntr\":16,\"lpb\":8,\"ticks\":6,\"dlen\":32,\"limiter\":false,\"phrases\":" + phr + ",\"chains\":[[[0,0]]],\"song\":" + sng + ",\"tfx\":" + tfx + ",\"mix\":" + mix +
         ",\"plen\":" + plen + (tid ? ",\"tid\":" + ids : std::string()) + "}";
}
struct Out { std::vector<float> l, r; bool ok = false; };
Out run(const std::string& first, const std::string* next, const PadSet& ps) {
  Out o; Host H(opts(THUNDER_LIVE_F_EFFECTS, 4096)); if (!H.h || H.song(first) || H.loadPads(ps)) return o;
  if (H->play(playOpts(0))) return o;
  std::vector<float> a(kQ), b(kQ);
  for (int q = 0; q < kEnd; q++) {
    if (q == kSwap && next && H.song(*next, 2)) return o;
#ifdef ALLOC_AUDIT
    g_on = next && q >= kSwap && q < kSwap + 8;   // the quanta that adopt the song and move the tracks
#endif
    const int rc = H->process(a.data(), b.data(), kQ, (int64_t)q * kQ, 0);
#ifdef ALLOC_AUDIT
    g_on = 0;
#endif
    if (rc) return o;
    o.l.insert(o.l.end(), a.begin(), a.end()); o.r.insert(o.r.end(), b.begin(), b.end());
    if (q % 16 == 15) H->collect();
    (void)H.poll();
  }
  o.ok = true; return o;
}
double rms(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return std::sqrt(s / (double)(b - a)); }
double diff(const Out& x, const Out& y, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) { const double l = x.l[i] - y.l[i], r = x.r[i] - y.r[i]; s += l * l + r * r; } return std::sqrt(s / (double)(2 * (b - a))); }
float maxStep(const std::vector<float>& x, size_t a, size_t b) { float m = 0; for (size_t i = a; i < b; i++) m = std::max(m, std::fabs(x[i] - x[i - 1])); return m; }
int fails = 0;
void check(bool c, const char* what) { if (!c) { fails++; std::printf("FAIL: %s\n", what); } }
}  // namespace

int main() {
#if !defined(THUNDER_HAVE_TFX)
  std::printf("live_trackmove: skipped (no effects library)\n"); return 77;
#else
  PadSet ps;
  const std::string before = song(8, true, false), after = song(9, true, true), old = song(9, true, false);
  const Out want = run(after, nullptr, ps), dry = run(song(9, false, true), nullptr, ps), got = run(before, &after, ps), broken = run(before, &old, ps);
  if (!want.ok || !dry.ok || !got.ok || !broken.ok) { std::printf("FAIL: a run did not complete\n"); return 1; }
  const size_t at = (size_t)kSwap * kQ, a = at + SR / 4, b = (size_t)kEnd * kQ;   // from 250 ms after the swap (the effect fades in over a few ms)
  const double level = rms(want.l, a, b), effect = diff(want, dry, a, b), off = diff(want, got, a, b);
  std::printf("level %.5f effect %.5f off %.5f broken %.5f (broken level %.5f)\n", level, effect, off, diff(want, broken, a, b), rms(broken.l, a, b));
  check(level > 0.005 && effect > level * 0.2, "the test song is heard, and its effect changes it");
  check(off < effect * 0.1, "after the swap the moved track sounds as it does in the new layout: notes, effect, level and pan");
  // right after the swap the moved track is already playing (the cut tails make it quieter, never silent)
  check(diff(want, got, at + SR / 50, a) < effect * 0.1, "from 20 ms after the swap: what was sounding goes on through its own effect, level and pan (no gap, nothing dry)");
  check(maxStep(got.l, at, a) <= std::max(maxStep(want.l, a, b), maxStep(want.l, 1, b)) * 1.25f + 0.02f, "no click at the swap (left)");
  check(maxStep(got.r, at, a) <= maxStep(want.r, 1, b) * 1.25f + 0.02f, "no click at the swap (right)");
  check(diff(want, broken, a, b) > effect * 0.5, "negative control: without S.tid (and no other message) the moved track stays dry");
#ifdef ALLOC_AUDIT
  check(g_cnt == 0, "the audio thread allocates and frees nothing while the tracks move");
#endif
  return fails ? 1 : 0;
#endif
}
