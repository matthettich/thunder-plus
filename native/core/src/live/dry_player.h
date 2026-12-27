// THE BUFFER PLAYER (N4) on the dry bus (dry_bus.h): plain sound files with no pad and no song (the page's preset and sample browsers, the sample editor, a recorded take, the test tone). docs/port/NOTE-ON-BRIDGE.md
// "The buffer player" has the contract and the reasons.
//
// CLIPS. A clip is one sound in memory: 1 or 2 channels of float at its own rate. The CONTROL side makes it whole and uninitialised (PlayerClip), fills it block by block from what the page sends, in any order, and frees it;
// the audio side gets a pointer, reads only blocks marked as there (release / acquire), and hands the pointer back once nothing plays it. So a sound can start while the rest of it is still on its way, a five-minute file is
// in the engine once (no staging copy), and memory nobody has written yet is never read.
//
// VOICES. The caller names a voice, 0 .. kPlayerVoices - 1. A play on a voice that still sounds lets the old sound go (kPlayerFade) as the new one starts: that is a seek too. Voices never touch each other.
//
// NO CLICKS (kPlayerEdge, kPlayerFade; a stop takes a millisecond at least). A sound that starts in the middle of its clip fades in (kPlayerEdge), one that ends before its clip's end fades out inside its range; a stop fades. A whole clip is played as it is, sample for sample; if its last
// sample is not 0 the step after it is smoothed (the residual). A LOOP's jump is smoothed the same way against the sample that would have come next, so a loop that is already seamless is not touched; at the clip's own end
// there is no next sample: the jump is left alone when it is no bigger than the steps around it (seamless). A loop that turns faster than kPlayerLoopRaw is a waveform of its own and is left alone. Data that is not there yet: the sound fades out, waits where it is, and fades in again when a tenth of a second is there.
//
// Between samples it reads on a straight line, as the song's sampler and the page's AudioBufferSourceNode do.
//
// REAL TIME. PlayerClip is made, filled and freed by the control side. Everything in DryPlayer but takeBack is the audio thread's: no allocation, no lock.
#ifndef THUNDER_LIVE_DRY_PLAYER_H
#define THUNDER_LIVE_DRY_PLAYER_H
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

#include "rt/spsc.h"

namespace thunder {

constexpr int kPlayerClips = 8;                 // THUNDER_LIVE_PLAYER_CLIPS
constexpr int kPlayerVoices = 16;               // THUNDER_LIVE_PLAYER_VOICES
constexpr int kPlayerBlock = 16384;             // THUNDER_LIVE_PLAYER_BLOCK: frames
constexpr int kPlayerRuns = 48;                 // sounds at once, those fading out included
constexpr int kPlayerOut = 16;                  // clips made and not freed yet, at most (LiveHost)
constexpr double kPlayerFade = 0.005, kPlayerEdge = 0.002, kPlayerLoopRaw = 0.02, kPlayerResume = 0.1, kPlayerReport = 0.1;   // seconds

struct PlayerClip {
  int64_t frames = 0; int ch = 1; double rate = 0; int blocks = 0; size_t bytes = 0;
  std::unique_ptr<float[]> data;                 // all of L, then all of R
  std::unique_ptr<std::atomic<uint8_t>[]> have;  // block k is there
  const float* l() const { return data.get(); }
  const float* r() const { return ch > 1 ? data.get() + frames : data.get(); }
  static PlayerClip* make(int ch, int64_t frames, double rate) {   // CONTROL; null: no memory
    std::unique_ptr<PlayerClip> c(new (std::nothrow) PlayerClip()); if (!c) return nullptr;
    c->frames = frames; c->ch = ch; c->rate = rate; c->blocks = (int)((frames + kPlayerBlock - 1) / kPlayerBlock); c->bytes = (size_t)frames * (size_t)ch * sizeof(float);
    c->data.reset(new (std::nothrow) float[(size_t)frames * (size_t)ch]); c->have.reset(new (std::nothrow) std::atomic<uint8_t>[(size_t)c->blocks]);
    if (!c->data || !c->have) return nullptr;
    for (int i = 0; i < c->blocks; i++) c->have[i].store(0, std::memory_order_relaxed);
    return c.release();
  }
  // CONTROL. [off, off + n) whole blocks (the last one may be short). A block that is there already is left alone: the audio side may be reading it.
  void put(int64_t off, const uint8_t* L, const uint8_t* R, int64_t n) {
    for (int64_t o = off; o < off + n; o += kPlayerBlock) {
      const int k = (int)(o / kPlayerBlock); if (have[k].load(std::memory_order_relaxed)) continue;
      const int64_t m = std::min<int64_t>(kPlayerBlock, frames - o);
      copy(data.get() + o, L + (o - off) * 4, m); if (ch > 1) copy(data.get() + frames + o, R + (o - off) * 4, m);
      have[k].store(1, std::memory_order_release);
    }
  }
  bool has(int64_t a, int64_t b) const {   // every block of [a, b)
    a = std::max<int64_t>(0, a); b = std::min(b, frames); if (b <= a) return true;
    for (int64_t k = a / kPlayerBlock, e = (b - 1) / kPlayerBlock; k <= e; k++) if (!have[(size_t)k].load(std::memory_order_acquire)) return false;
    return true;
  }
 private:
  static void copy(float* d, const uint8_t* s, int64_t n) { std::memcpy(d, s, (size_t)n * 4); for (int64_t i = 0; i < n; i++) if (!(std::fabs(d[i]) <= 1e4f)) d[i] = 0; }   // (bytes: they need not be aligned. NaN, infinite or absurd: silence, or one bad file would take the whole bus with it)
};

enum PlayerState { kPlayerRefused = -1, kPlayerEnded = 0, kPlayerPlaying = 1, kPlayerWaiting = 2 };
struct PlayerReport { int voice; uint32_t tag; int state; int64_t f; double pos, inc; };   // at engine frame f the voice reads `pos` and moves `inc` clip frames a frame

struct PlayerPlay { int voice = 0, clip = 0; uint32_t tag = 0; bool loop = false; int64_t from = 0, to = 0; double pos = 0, rate = 1; float gain = 1; int64_t start = 0; };

class DryPlayer {
 public:
  explicit DryPlayer(double sr) : sr_(sr), fadeN_(std::max(1.0, kPlayerFade * sr)), edgeN_(std::max(1.0, kPlayerEdge * sr)), resK_((float)std::exp(-1 / (0.0007 * sr))) {}
  bool takeBack(PlayerClip*& c) { return back_.pop(c); }   // CONTROL: a clip nothing plays any more

  bool awake() const { return nRuns_ > 0 || res_[0] != 0 || res_[1] != 0 || imp0_[0] != 0 || imp0_[1] != 0; }
  bool sounds() const { if (res_[0] != 0 || res_[1] != 0 || imp0_[0] != 0 || imp0_[1] != 0) return true; for (int i = 0; i < nRuns_; i++) if (runs_[i].begun && !(runs_[i].wait && runs_[i].g == 0)) return true; return false; }   // (a play booked ahead or one without its data makes no sound)
  int active() const { return nRuns_; }

  // AUDIO: slot gets clip `c` (null: empty). What plays the one it had lets go; that one goes back when it is silent.
  void clip(int slot, PlayerClip* c) {
    PlayerClip* old = clips_[slot]; clips_[slot] = c; if (!old) return;
    for (int i = 0; i < nRuns_; i++) if (runs_[i].c == old) letGo(runs_[i], 0, fadeN_);
    dying_[nDying_++] = old;   // (room: LiveHost never has more than kPlayerOut out)
  }
  void play(const PlayerPlay& p) {
    PlayerClip* c = clips_[p.clip]; if (!c) return;
    if (nRuns_ == kPlayerRuns) { report(p.voice, p.tag, kPlayerRefused, p.start, p.pos, 0); return; }   // (before anything lets go)
    for (int i = 0; i < nRuns_; i++) if (runs_[i].voice == p.voice) { letGo(runs_[i], p.start, fadeN_); runs_[i].quiet = std::min(runs_[i].quiet, p.start); }
    Run& r = runs_[nRuns_++]; r = Run(); r.c = c; r.voice = p.voice; r.tag = p.tag; r.loop = p.loop; r.from = p.from; r.to = p.to; r.pos = p.pos; r.inc = p.rate * c->rate / sr_; r.gain = p.gain; r.start = p.start;
    r.g = p.pos > 0 ? 0 : 1; r.up = 1 / edgeN_; r.edge = !p.loop && p.to < c->frames; r.raw = (double)(p.to - p.from) < kPlayerLoopRaw * sr_ * std::max(r.inc, c->rate / sr_);
  }
  void stop(uint32_t voices, int64_t at, double fade) { for (int i = 0; i < nRuns_; i++) if (voices >> runs_[i].voice & 1u) letGo(runs_[i], at, std::max(0.001, fade) * sr_); }   // (also a sound another play takes over later)

  // AUDIO, once a quantum while awake() (frames <= kMax): adds into L / R
  static constexpr int kMax = 128;
  void render(float* L, float* R, int frames, int64_t f0) {
    made_ = false;
    float imp[2][kMax + 1] = {}; imp[0][0] = imp0_[0]; imp[1][0] = imp0_[1];
    for (int i = 0; i < nRuns_;) { if (one(runs_[i], L, R, imp, frames, f0)) i++; else runs_[i] = runs_[--nRuns_]; }
    imp0_[0] = imp[0][frames]; imp0_[1] = imp[1][frames];
    for (int c = 0; c < 2; c++) { float s = res_[c], *o = c ? R : L; for (int i = 0; i < frames; i++) { s = s * resK_ + imp[c][i]; o[i] += s; } res_[c] = std::fabs(s) >= 1e-6f && std::isfinite(s) ? s : 0; }
    for (int i = 0; i < nDying_;) { bool used = false; for (int k = 0; k < nRuns_; k++) used |= runs_[k].c == dying_[i]; if (used) i++; else { back_.push(dying_[i]); dying_[i] = dying_[--nDying_]; } }
  }
  bool made() const { return made_; }   // the last render() made sound: a click can start and end inside one quantum, and the limiter still holds it
  bool dying() const { return nDying_ > 0; }   // clips to hand back: render() is to be called although nothing sounds

  // AUDIO: what the voices did in the quantum (cleared by the reader)
  const PlayerReport* reports() const { return rep_; }
  int nReports() const { return nRep_; }
  void clearReports() { nRep_ = 0; }

 private:
  struct Run {
    PlayerClip* c = nullptr; int voice = 0; uint32_t tag = 0; bool loop = false, edge = false, raw = false, begun = false, wait = false, told = false;
    int64_t from = 0, to = 0, start = 0, off = INT64_MAX, off2 = INT64_MAX, quiet = INT64_MAX, next = 0, last = 0;   // off: the frame it lets go, off2: a later one that may be faster; quiet: from here on another play has its voice: no reports; next, last: reports
    double pos = 0, inc = 1, g = 1, up = 1, down = 0, down2 = 0; float gain = 1;
  };
  static void letGo(Run& r, int64_t at, double fadeN) {   // the steeper of the ones that are due counts: a quick stop ends a slow fade
    const double d = 1 / fadeN;
    if (at < r.off) { if (r.off != INT64_MAX) { r.off2 = std::min(r.off2, r.off); r.down2 = std::max(r.down2, r.down); } r.off = at; r.down = d; } else { r.off2 = std::min(r.off2, at); r.down2 = std::max(r.down2, d); } }
  void report(int v, uint32_t tag, int st, int64_t f, double pos, double inc) { if (nRep_ < (st == kPlayerPlaying ? kReps / 4 : kReps)) rep_[nRep_++] = PlayerReport{v, tag, st, f, pos, inc}; }
  void say(Run& r, int st, int64_t f) { if (f < r.quiet) report(r.voice, r.tag, st, f, r.pos, r.inc); r.last = f; r.next = f + (int64_t)(kPlayerReport * sr_); r.told = true; }
  // Are the clip frames this run reads in its next `out` output frames there?
  static bool ready(const Run& r, double out) {
    const double e = r.pos + r.inc * out + 2; const int64_t a = (int64_t)r.pos;
    if (!r.c->has(a, (int64_t)std::min(e, (double)r.to))) return false;
    return !r.loop || e <= (double)r.to || r.c->has(r.from, (int64_t)std::min((double)r.from + (e - (double)r.to), (double)r.to));
  }
  // A loop whose end is the clip's end: does it go round without a step? No, when the jump from the last frame to the first is more than half as big again as the biggest step near either.
  static bool seamless(const Run& r) {
    if (!r.c->has(r.from, std::min(r.from + 9, r.to)) || !r.c->has(std::max(r.from, r.to - 9), r.to)) return false;   // (it looks further than ready() vouches for)
    for (int c = 0; c < r.c->ch; c++) {
      const float* D = c ? r.c->r() : r.c->l(); float m = 0; for (int64_t k = 1; k < 9 && r.from + k < r.to; k++) m = std::max(m, std::max(std::fabs(D[r.from + k] - D[r.from + k - 1]), std::fabs(D[r.to - k] - D[r.to - k - 1])));
      if (std::fabs(D[r.from] - D[r.to - 1]) > 1.5f * m) return false; }
    return true; }
  // The frame after j, the range's last one: a loop goes on to the clip's next frame (what comes after the turn is smoothed against it), to its first one when that is seamless or the loop is a waveform; else it holds.
  static int64_t after(const Run& r, int64_t j) { if (!r.loop) return j; if (r.raw) return r.from; if (j + 1 < r.c->frames) return r.c->has(j + 1, j + 2) ? j + 1 : j; return seamless(r) ? r.from : j; }
  // One read on a straight line at p in [from, to).
  static void read(const Run& r, double p, double& x, double& y) {
    const int64_t j = (int64_t)p; const double f = p - (double)j; const float *D = r.c->l(), *E = r.c->r();
    const int64_t k = j + 1 < r.to ? j + 1 : after(r, j);
    x = (double)D[j] + ((double)D[k] - (double)D[j]) * f; y = (double)E[j] + ((double)E[k] - (double)E[j]) * f;
  }
  // false: it is over
  bool one(Run& r, float* L, float* R, float imp[2][kMax + 1], int n, int64_t f0) {
    int i = 0;
    if (r.start > f0) { if (r.off <= r.start) { say(r, kPlayerEnded, f0); return false; } if (r.start >= f0 + n) return true; i = (int)(r.start - f0); }
    if (r.wait || !r.begun) {   // nothing sounds: it starts (again) once there is enough to go on for a while
      if (r.off <= f0 + i && (r.g == 0 || !r.begun)) { say(r, kPlayerEnded, f0 + i); return false; }
      if (ready(r, kPlayerResume * sr_)) { if (r.wait || !r.told) { r.wait = false; r.begun = true; say(r, kPlayerPlaying, f0 + i); } }
      else if (!r.begun) { if (!r.wait) { r.wait = true; say(r, kPlayerWaiting, f0 + i); } return true; }
      else if (r.g == 0) return true;
    } else if (!ready(r, 2 * kMax + fadeN_ + 2)) { r.wait = true; say(r, kPlayerWaiting, f0 + i); }   // (seen a quantum before the fade would run out of sound)
    else if (f0 + i >= r.next) say(r, kPlayerPlaying, f0 + i);
    made_ = true;
    const double k = r.gain, len = (double)(r.to - r.from), edge = edgeN_ * r.inc;
    if (r.g == 1 && !r.wait && r.off >= f0 + n && r.pos + r.inc * (n - i) + (r.edge ? edge : 0) + (r.loop ? 1 : 0) < (double)r.to) {   // the usual case: nothing moves in this quantum
      const float *D = r.c->l(), *E = r.c->r(); double p = r.pos; const int64_t last = r.to - 1;
      for (; i < n; i++) { const int64_t j = (int64_t)p, q = j < last ? j + 1 : j; const double f = p - (double)j;
        L[i] += (float)(((double)D[j] + ((double)D[q] - (double)D[j]) * f) * k); R[i] += (float)(((double)E[j] + ((double)E[q] - (double)E[j]) * f) * k); p += r.inc; }
      r.pos = p; return true;
    }
    for (; i < n; i++) {
      const bool end = f0 + i >= r.off, low = end || r.wait;
      if (low) { r.g = std::max(0.0, r.g - std::max(end ? (f0 + i >= r.off2 ? std::max(r.down, r.down2) : r.down) : 0.0, r.wait ? 1 / fadeN_ : 0.0));   // (without data never slower than the look ahead allows)
        if (r.g == 0) { if (end) { say(r, kPlayerEnded, f0 + i); return false; } return true; } }
      else if (r.g < 1) r.g = std::min(1.0, r.g + r.up);
      double x, y; read(r, r.pos, x, y);
      double g = r.g * k; if (r.edge) { const double left = ((double)r.to - r.pos) / edge; if (left < 1) g *= left; }
      L[i] += (float)(x * g); R[i] += (float)(y * g);
      r.pos += r.inc;
      if (r.pos < (double)r.to) continue;
      if (!r.loop) { imp[0][i + 1] += (float)(x * g); imp[1][i + 1] += (float)(y * g); r.pos = (double)r.to; say(r, kPlayerEnded, f0 + i + 1); return false; }
      const double was = r.pos; r.pos = (double)r.from + std::fmod(r.pos - (double)r.from, len);
      if (!r.raw) {   // the step a jump makes: what would have come next, less what comes
        double nx, ny, px = x, py = y; read(r, r.pos, nx, ny);
        const int64_t w = (int64_t)was; const bool own = r.to == r.c->frames && seamless(r); if (own) { px = nx; py = ny; }
        if (w + 1 < r.c->frames && r.c->has(w, w + 2)) { const double f = was - (double)w; px = r.c->l()[w] + ((double)r.c->l()[w + 1] - r.c->l()[w]) * f; py = r.c->r()[w] + ((double)r.c->r()[w + 1] - r.c->r()[w]) * f; }
        imp[0][i + 1] += (float)((px - nx) * g); imp[1][i + 1] += (float)((py - ny) * g);
      }
      if (f0 + i + 1 - r.last >= (int64_t)(kPlayerLoopRaw * sr_)) say(r, kPlayerPlaying, f0 + i + 1);
    }
    return true;
  }
  static constexpr int kReps = 128;
  double sr_, fadeN_, edgeN_; float resK_;
  PlayerClip* clips_[kPlayerClips] = {}; PlayerClip* dying_[kPlayerOut] = {}; int nDying_ = 0;
  Run runs_[kPlayerRuns]; int nRuns_ = 0;
  bool made_ = false;
  float res_[2] = {0, 0}, imp0_[2] = {0, 0};   // the residual, and a step that falls on the next quantum's first frame
  PlayerReport rep_[kReps]; int nRep_ = 0;
  Spsc<PlayerClip*, 32> back_;
};

}  // namespace thunder
#endif
