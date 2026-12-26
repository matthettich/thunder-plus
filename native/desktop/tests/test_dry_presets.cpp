// ctest `desktop_dry_presets` (N1): a DRY note sounds, at the level and sample for sample, as the same pad in a SONG on a flat track, with real factory pads (their own effects, long tails, chords, a held one).
// Fixtures (ctest dry_presets_ref: native/tools/dry-presets-dump.mjs): the pads are index.html's own presets, rendered here by tpa::renderPads (effects included), loaded into the core, played through the C API.
//   test_desktop_dry_presets <fixture dir>
// (a) dry note, limiter off, against the note of a PLAYING one-note song (VOL E0, TRIM 80, PAN 80, MASTER FF, OUT FF, mastering off) over the whole tail; (b) the limiter on both; (c) the held pad let go after
// 1.5 s against the song's note OFF; (d) the dry note while another song plays, and after a stop; (e) in (d) no track of the song uses the pad.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "pad_filler.h"
#include "rt/json.h"
#include "thunder/live.h"

namespace {

constexpr double SR = 48000;
constexpr int PADS = 5, ALL = 6;   // slots 0..4 compared; 5: the other song's pad
const char* const NAME[PADS] = {"Shear: Sub impact", "Shear: Debris", "Grid: Glass m9 stab", "Grid: Dry m7 blip", "Shear: Reed cluster"};
constexpr int REED = 4;
constexpr int64_t T0 = 4800;   // when the note (song or dry) is played

std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

struct Pad { std::vector<float> data; int stereo = 0; int64_t frames = 0; int choke = 0; bool syn = false; double rel = 0; };
Pad g_pads[ALL];

struct Core {
  thunder_live* L = nullptr; int64_t f = 0; std::vector<float> l, r;
  Core() {
    thunder_live_opts o; std::memset(&o, 0, sizeof o); o.size = sizeof o; o.sample_rate = SR; o.max_block = 4096; o.flags = THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER;
    char err[256] = {0}; L = thunder_live_create(&o, err, sizeof err); CHECK(L, "create: %s", err);
    for (int p = 0; p < ALL; p++) {
      const Pad& a = g_pads[p]; if (a.data.empty()) continue;
      float* b = thunder_live_alloc((int64_t)a.data.size()); std::memcpy(b, a.data.data(), a.data.size() * sizeof(float));
      CHECK(thunder_live_pad_take(L, p, b, a.stereo, a.frames, SR) == 0 && thunder_live_pad_kit(L, p, a.choke, a.syn ? 1 : 0, a.rel) == 0, "pad %d", p);
    }
    CHECK(thunder_live_pads_publish(L) == 0, "publish");
  }
  ~Core() { thunder_live_destroy(L); }
  void run(int64_t until) {   // renders up to host frame `until`
    float a[480], b[480];
    while (f < until) { const int n = (int)std::min<int64_t>(480, until - f); CHECK(thunder_live_process(L, a, b, n, f, 0) == 0, "process"); l.insert(l.end(), a, a + n); r.insert(r.end(), b, b + n); f += n; thunder_live_collect(L); }
  }
  void play(const std::string& song, int64_t at) {
    char err[256] = {0}; const int rc = thunder_live_song_publish(L, (const uint8_t*)song.data(), song.size(), nullptr, 0, 1, err, sizeof err); CHECK(rc == 0, "song: rc %d %s", rc, err);
    thunder_live_play_opts p; std::memset(&p, 0, sizeof p); p.size = sizeof p; p.t0 = at; p.spp = -1; CHECK(thunder_live_play(L, &p) == 0, "play");
  }
  void dry(int pad, bool limiter, int64_t at) {
    thunder_live_dry_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = 0; n.pad = pad; n.pan = -1; n.flags = limiter ? 0 : THUNDER_LIVE_DRY_NOLIM; n.note = 48; n.vel = 1; n.from = -1;
    n.release = g_pads[pad].syn ? g_pads[pad].rel : 0; n.at = at; CHECK(thunder_live_note_on_dry(L, &n) == 0, "dry note");
  }
};

int64_t onset(const std::vector<float>& l, const std::vector<float>& r) { for (size_t i = 0; i < l.size(); i++) if (l[i] != 0 || r[i] != 0) return (int64_t)i; return -1; }
double dB(double x) { return x > 0 ? 20 * std::log10(x) : -INFINITY; }

struct Cmp { double peakA = 0, peakD = 0, diffPk = 0, diffRms = 0, rmsA = 0; int64_t onA = -1, onD = -1, n = 0; };
// song output against dry output, each from its own first sample, over `n` frames
Cmp compare(const Core& s, const Core& d, int64_t n) {
  Cmp c; c.onA = onset(s.l, s.r); c.onD = onset(d.l, d.r); if (c.onA < 0 || c.onD < 0) return c;
  c.n = std::min({n, (int64_t)s.l.size() - c.onA, (int64_t)d.l.size() - c.onD});
  double e = 0, ea = 0;
  for (int64_t i = 0; i < c.n; i++) for (int ch = 0; ch < 2; ch++) {
    const double a = (ch ? s.r : s.l)[(size_t)(c.onA + i)], b = (ch ? d.r : d.l)[(size_t)(c.onD + i)];
    c.peakA = std::max(c.peakA, std::fabs(a)); c.peakD = std::max(c.peakD, std::fabs(b)); c.diffPk = std::max(c.diffPk, std::fabs(a - b)); e += (a - b) * (a - b); ea += a * a;
  }
  c.diffRms = std::sqrt(e / (double)(2 * c.n)); c.rmsA = std::sqrt(ea / (double)(2 * c.n));
  return c;
}
void report(const char* what, int pad, const Cmp& c) {
  std::printf("%s %-20s %6.2f s  song peak %7.2f dBFS  dry peak %7.2f dBFS  rms %7.2f dBFS  difference: peak %.1f dB, rms %.1f dB  (onset song %lld, dry %lld)\n",
              what, NAME[pad], (double)c.n / SR, dB(c.peakA), dB(c.peakD), dB(c.rmsA), dB(c.diffPk), dB(c.diffRms), (long long)c.onA, (long long)c.onD);
  CHECK(c.peakA > 0.02 && c.diffPk < 1e-6, "%s %s: difference %g", what, NAME[pad], c.diffPk);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("usage: test_desktop_dry_presets <fixture dir>\n"); return 2; }
  const std::string dir = std::string(argv[1]) + "/";
  const std::string kit = slurp(dir + "kit.json"), other = slurp(dir + "other.json");
  CHECK(kit.size() > 1000 && other.size() > 1000, "fixtures (ctest dry_presets_ref)");
  {
    tpa::PadSet ps; CHECK(tpa::renderPads(kit, 40, 1, SR, &ps), "renderPads");
    for (const std::string& s : ps.notes) std::printf("note: %s\n", s.c_str());
    CHECK(ps.dry == 0 && ps.skipped == 0 && ps.pads.size() == ALL && ps.live.empty() && ps.sf.empty(), "every pad rendered with its effects: %d dry, %d skipped, %zu pads", ps.dry, ps.skipped, ps.pads.size());
    for (const tpa::RenderedPad& p : ps.pads) {
      Pad& a = g_pads[p.slot]; a.data.assign(p.block, p.block + p.frames * (p.stereo ? 2 : 1)); a.stereo = p.stereo; a.frames = p.frames; a.choke = p.choke; a.syn = p.syn; a.rel = p.rel;
      std::printf("pad %d: %.2f s, %s, %s, release %g s\n", p.slot, (double)p.frames / SR, p.stereo ? "stereo" : "mono", p.syn ? "synth slot" : "drum pad", p.rel);
    }
    // the pads' own effects really are in the renders: a voice with effects on renders differently without them
    tpa::PadSet bare; CHECK(tpa::renderPads(slurp(dir + "kit-nofx.json"), 40, 1, SR, &bare) && bare.pads.size() == ps.pads.size(), "renderPads without effects");
    thunder::JsonDoc kd; CHECK(kd.parse(kit), "kit");
    for (size_t i = 0; i < bare.pads.size() && i < ps.pads.size(); i++) {
      const tpa::RenderedPad &a = ps.pads[i], &b = bare.pads[i];
      int on = 0; const thunder::Json fx = kd.root().arr("voices").at((size_t)a.slot).arr("fx"); for (size_t k = 0; k < fx.size(); k++) if (fx.at(k).boolean("on", true)) on++;
      const bool differs = a.frames != b.frames || std::memcmp(a.block, b.block, (size_t)a.frames * (a.stereo ? 2 : 1) * sizeof(float)) != 0;
      std::printf("pad %d: %d effects on, the render %s without them\n", a.slot, on, differs ? "differs" : "is the same");
      CHECK(differs == (on > 0), "pad %d: %d effects on", a.slot, on);
    }
  }
  for (int p = 0; p < PADS; p++) {
    const int64_t n = g_pads[p].frames + 24000, end = T0 + n + 4800;   // the whole render and half a second more
    CHECK(n < (int64_t)(46 * SR), "the tail ends before the song loops (%g s)", (double)n / SR);
    for (int lim = 0; lim < 2; lim++) {   // (a), (b)
      Core s, d; s.run(128); d.run(128);
      s.play(slurp(dir + "song-" + std::to_string(p) + "-" + std::to_string(lim) + ".json"), T0); d.dry(p, lim != 0, T0);
      s.run(end); d.run(end); report(lim ? "(b) limiter on " : "(a) limiter off", p, compare(s, d, n));
    }
    if (p == REED) for (int lim = 0; lim < 2; lim++) {   // (c)
      Core s, d; s.run(128); d.run(128);
      s.play(slurp(dir + "off-" + std::to_string(p) + "-" + std::to_string(lim) + ".json"), T0); d.dry(p, lim != 0, T0);
      CHECK(thunder_live_note_off_dry(d.L, 1u, 0, T0 + (int64_t)(1.5 * SR)) == 0, "off");
      s.run(end); d.run(end); report(lim ? "(c) release, lim" : "(c) release     ", p, compare(s, d, n));
      double tail = 0; for (size_t i = (size_t)(T0 + (int64_t)(4 * SR)); i < s.l.size(); i++) tail = std::max(tail, (double)std::fabs(s.l[i]));
      CHECK(tail < 1e-3, "the note was let go: %g left 2.5 s after the release", tail);
    }
    // (d), (e): another song playing (no track of it uses this pad), and after a stop
    {
      const int64_t at = 30000, stopEnd = at + n + 4800;
      Core song, both, alone; for (Core* c : {&song, &both, &alone}) c->run(128);
      song.play(other, T0); both.play(other, T0); both.dry(p, false, at); alone.dry(p, false, at);
      for (Core* c : {&song, &both, &alone}) c->run(stopEnd);
      double dp = 0, sp = 0, ap = 0; size_t bad = 0;
      for (size_t i = 0; i < both.l.size(); i++) { if (song.l[i] + alone.l[i] != both.l[i] || song.r[i] + alone.r[i] != both.r[i]) bad++; dp = std::max(dp, std::fabs((double)both.l[i] - song.l[i] - alone.l[i])); sp = std::max(sp, (double)std::fabs(song.l[i])); ap = std::max(ap, (double)std::fabs(alone.l[i])); }
      CHECK(sp > 0.02 && ap > 0.02 && bad == 0, "(d) %s while a song plays: song + dry note alone, bit for bit (%zu samples differ, %g)", NAME[p], bad, dp);
      // stopped after having played
      Core st; st.run(128); st.play(other, T0); st.run(96000); CHECK(thunder_live_stop(st.L, THUNDER_LIVE_NOW) == 0, "stop"); st.run(96000 + 48000 * 8);
      const int64_t a2 = st.f + 4800; const size_t z = st.l.size(); double left = 0; for (size_t i = z - 4800; i < z; i++) left = std::max(left, (double)std::fabs(st.l[i]));
      st.dry(p, false, a2); st.run(a2 + n);
      Core idle; idle.run(128); idle.dry(p, false, T0); idle.run(T0 + n);
      double sd = 0; for (int64_t i = 0; i < n; i++) sd = std::max({sd, (double)std::fabs(st.l[(size_t)(a2 + i)] - idle.l[(size_t)(T0 + i)]), (double)std::fabs(st.r[(size_t)(a2 + i)] - idle.r[(size_t)(T0 + i)])});
      CHECK(left == 0 && sd == 0, "(d) %s after a stop: the idle engine's note (difference %g, %g left of the song)", NAME[p], sd, left);
      std::printf("(d) %-20s while another song plays: %zu samples differ; after a stop: difference %.1f dB\n", NAME[p], bad, dB(sd));
    }
  }
  std::printf("desktop_dry_presets: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
