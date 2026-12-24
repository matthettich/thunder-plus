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

// ---- REPEATED CHANGES (review of 884): quick and stacked publishes, stopped, without callbacks, PLAY not yet applied, another song. In each: the last song wins (the host sounds as one that only ever had it), nothing refuses for good, and
// every effects plan comes back (fxOutstanding() == 0).
// k more MONO tracks than at the start: the poly tracks at 8 and 20 are at 8+k and 20+k (S.tid says so); the track at 2 never moves. Each has its own effect; `drive` differs when an edit is wanted beside the move.
struct Lay { int k = 0; int drive = 255; bool fx = true; int order = 0; bool noTid = false; };   // order 1: ANOTHER song: its own tid (reversed), tracks and effects elsewhere
std::string odrive(int drive, int out) { return "[{\"type\":\"odrive\",\"on\":true,\"drive\":" + std::to_string(drive) + ",\"tone\":100,\"out\":" + std::to_string(out) + ",\"mix\":255}]"; }
std::string lay(const Lay& y, bool every = false) {
  int ids[32]; for (int t = 0; t < 32; t++) ids[t] = y.order ? 31 - t : t;
  for (int i = 0; i < y.k; i++) { const int v = ids[31]; for (int t = 31; t > 8; t--) ids[t] = ids[t - 1]; ids[8] = v; }
  const int at[3] = {y.order ? 4 : 2, y.order ? 11 : 8 + y.k, y.order ? 25 : 20 + y.k};
  std::string rows, sng = "[", tfx = "[", mix = "[", tid = "[";
  for (int r = 0; r < 32; r++) rows += std::string(r ? "," : "") + (r % 2 ? "[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]" : "[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]");
  for (int r = 0; r < 4; r++) { sng += r ? ",[" : "["; for (int t = 0; t <= 32; t++) sng += std::string(t ? "," : "") + (t == at[0] || t == at[1] || t == at[2] ? "0" : "-1"); sng += "]"; }
  for (int t = 0; t < 32; t++) {
    const int w = t == at[0] ? 0 : t == at[1] ? 1 : t == at[2] ? 2 : -1;
    tfx += std::string(t ? "," : "") + (!y.fx ? std::string("[]") : every ? odrive(y.drive, 40) : w == 0 ? odrive(120, 60) : w == 1 ? odrive(y.drive, 40) : w == 2 ? odrive(200, 90) : std::string("[]"));
    mix += std::string(t ? "," : "") + (w == 1 ? "{\"vol\":160,\"trim\":128,\"pan\":40}" : w == 2 ? "{\"vol\":128,\"trim\":128,\"pan\":220}" : "{\"vol\":224,\"trim\":128,\"pan\":128}");
    tid += std::string(t ? "," : "") + std::to_string(ids[t]);
  }
  return "{\"v\":9,\"bpm\":120,\"swing\":50,\"ntr\":16,\"lpb\":8,\"ticks\":6,\"dlen\":32,\"limiter\":false,\"phrases\":[[" + rows + "]],\"chains\":[[[0,0]]],\"song\":" + sng + "],\"tfx\":" + tfx + "],\"mix\":" + mix + "],\"plen\":[32]" +
         (y.noTid ? std::string() : ",\"tid\":" + tid + "]") + "}";
}
struct Rig {
  Host H; std::vector<float> a, b; Out o; int64_t f = 0, rev = 0; bool ok = true;
  Rig(const PadSet& ps, const std::string& first) : H(opts(THUNDER_LIVE_F_EFFECTS, 4096)), a(kQ), b(kQ) { ok = H.h && !H.song(first, ++rev) && !H.loadPads(ps); }
  int pub(const std::string& s) { return H.song(s, ++rev); }
  void must(int rc, const char* what) { if (rc) { ok = false; std::printf("FAIL: %s: rc %d\n", what, rc); fails++; } }
  void run(int quanta) { for (int q = 0; q < quanta; q++) { if (H->process(a.data(), b.data(), kQ, f, 0)) ok = false; f += kQ; o.l.insert(o.l.end(), a.begin(), a.end()); o.r.insert(o.r.end(), b.begin(), b.end()); if (q % 16 == 15) H->collect(); (void)H.poll(); } }
  void play(const char* what) { must(H->play(playOpts(-1)), what); }
  void stop() { must(H->stop(-1), "stop"); }
  int left() { H->collect(); return H->fxOutstanding(); }
};
// the reference for a PLAY: a host that only ever had `song`, PLAY after `pre` quanta. For a swap while playing: PLAY first, run to the same frame.
void same(const PadSet& ps, Rig& got, const Lay& want, int64_t playAt, const char* what) {
  const int total = (int)(got.f / kQ);
  Lay d = want; d.fx = false;
  Rig w(ps, lay(want)), dry(ps, lay(d));
  for (Rig* r : {&w, &dry}) { r->run((int)(playAt / kQ)); r->play("reference play"); r->run(total - (int)(playAt / kQ)); }
  const size_t b = (size_t)total * kQ, a = b - SR;   // the last second
  const double level = rms(w.o.l, a, b), effect = diff(w.o, dry.o, a, b), off = diff(w.o, got.o, a, b);
  std::printf("%-58s level %.4f effect %.4f off %.5f plans left %d\n", what, level, effect, off, got.left());
  check(got.ok && w.ok && dry.ok, what);
  check(level > 0.005 && effect > level * 0.1, "the reference is heard and its effects change it");
  check(off < effect * 0.1, what);
  check(got.left() == 0, "every effects plan came back");
}
Lay K(int k, int drive = 255) { Lay y; y.k = k; y.drive = drive; return y; }

void repeated(const PadSet& ps) {
  for (int edit = 0; edit < 2; edit++) {   // 0: the tracks only move; 1: an effect edit in each change too (plans in the move)
    auto step = [&](int i) { return lay(K(i, edit ? 255 - 25 * i : 255)); };
    const Lay last = K(5, edit ? 130 : 255);
    { Rig g(ps, step(0)); g.play("play"); g.run(300); g.stop(); g.run(50);   // (a) STOPPED, callbacks running
      for (int i = 1; i <= 5; i++) g.must(g.pub(step(i)), "(a) publish while stopped");
      const int64_t at = g.f; g.play("(a) play"); g.run(900); same(ps, g, last, at, edit ? "(a) stopped, 5 changes with edits, PLAY" : "(a) stopped, 5 changes, PLAY"); }
    { Rig g(ps, step(0)); g.play("play"); g.run(300);   // a move made while playing and not yet taken, then STOP, then changes
      g.must(g.pub(step(1)), "(a) publish playing"); g.stop(); for (int i = 2; i <= 5; i++) g.must(g.pub(step(i)), "(a) publish after stop");
      g.run(50); check(g.left() == 0, "(a) a move left at STOP is taken and committed while stopped");
      const int64_t at = g.f; g.play("(a) play"); g.run(900); same(ps, g, last, at, edit ? "(a) move, STOP, 4 changes with edits, PLAY" : "(a) move, STOP, 4 changes, PLAY"); }
    { Rig g(ps, step(0)); g.play("play"); g.run(300);   // (b) PLAYING: 5 changes faster than the callbacks
      for (int i = 1; i <= 5; i++) g.must(g.pub(step(i)), "(b) publish while playing");
      g.run(900); same(ps, g, last, 0, edit ? "(b) playing, 5 changes with edits between callbacks" : "(b) playing, 5 changes between callbacks"); }
    { Rig g(ps, step(0));   // (c) NO callbacks at all, stopped
      for (int i = 1; i <= 5; i++) g.must(g.pub(step(i)), "(c) publish with no callbacks");
      g.play("(c) play"); g.run(900); same(ps, g, last, 0, edit ? "(c) no callbacks, 5 changes with edits, PLAY" : "(c) no callbacks, 5 changes, PLAY"); }
    { Rig g(ps, step(0)); g.play("play");   // (c) PLAY sent but not yet applied, changes behind it: the play's plans must go in before the moves
      for (int i = 1; i <= 5; i++) g.must(g.pub(step(i)), "(c) publish behind a PLAY");
      g.run(900); same(ps, g, last, 0, edit ? "(c) PLAY not applied, then 5 changes with edits" : "(c) PLAY not applied, then 5 changes"); }
    { Rig g(ps, step(0)); g.play("play"); g.run(300);   // (c) the device goes to sleep mid-song: change, STOP, change, PLAY, change, no callbacks between
      const int64_t at = g.f; g.must(g.pub(step(1)), "(c) a"); g.stop(); g.must(g.pub(step(2)), "(c) b"); g.play("(c) play again"); for (int i = 3; i <= 5; i++) g.must(g.pub(step(i)), "(c) c");
      g.run(900); same(ps, g, last, at, edit ? "(c) asleep: change, STOP, change, PLAY, 3 changes (edits)" : "(c) asleep: change, STOP, change, PLAY, 3 changes"); }
  }
  {   // (d) ANOTHER song (its own tid) while playing, then NEW (no tid), then back; and the same stopped
    Lay other; other.order = 1; other.drive = 180; Lay fresh; fresh.noTid = true; fresh.drive = 210;
    { Rig g(ps, lay(K(3))); g.play("play"); g.run(300); g.must(g.pub(lay(other)), "(d) other song"); g.run(900); same(ps, g, other, 0, "(d) playing: another song with another tid"); }
    { Rig g(ps, lay(K(3))); g.play("play"); g.run(300); g.must(g.pub(lay(other)), "(d) other song"); g.must(g.pub(lay(fresh)), "(d) new"); g.run(900); same(ps, g, fresh, 0, "(d) playing: another song, then New at once"); }
    { Rig g(ps, lay(K(3))); g.play("play"); g.run(300); g.stop(); g.run(20); g.must(g.pub(lay(fresh)), "(d) new"); const int64_t at = g.f; g.play("(d) play"); g.run(900); same(ps, g, fresh, at, "(d) stopped: New after a song with tid"); }
  }
  {   // every track's chain differs at every change: the plans cannot all wait at once, so a third publish with no callback between says BUSY (the shells retry it), and passes after one callback
    Rig g(ps, lay(K(0), true)); g.play("play"); g.run(300); g.must(g.pub(lay(K(1, 200), true)), "full: first"); g.must(g.pub(lay(K(2, 150), true)), "full: second (64 plans fit)");
    const int rc = g.pub(lay(K(3, 120), true)); check(rc == THUNDER_LIVE_E_BUSY, "full: a third whole set of plans is BUSY, not lost");
    g.run(1); g.H->collect(); g.must(g.pub(lay(K(3, 120), true)), "full: the retry"); g.run(20); g.stop(); g.run(20); g.play("full: play after"); g.run(20);
    check(g.ok && g.left() == 0, "full: every plan came back");
  }
}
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
  repeated(ps);
  return fails ? 1 : 0;
#endif
}
