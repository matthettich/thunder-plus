// N5 (ctest `live_ownfont`): A FONT MADE READY OFF THE CONTROL THREAD (live.h font_make / _take / _free, CAP2_FONT_MAKE) and SOUNDFONT PADS ON THE DRY PATH (DRY_FONT, CAP2_DRY_SF).
//   1. SAME SOUND: a pad on a made font plays a song bit for bit as the same preset through font_add + pad_sf (key and velocity zones, loops, the stereo pair, a filter: sf_test.sf2's first preset), whatever bank / prog the pad says.
//   2. SHARED: eight pads on one font cost what one does; the file's bytes are not held.
//   3. BUDGET and ARGUMENTS: over the room, over max_pad_bytes, not a font, no preset: nothing kept. 64 fonts.
//   4. REMOVED OR REPLACED WHILE IT PLAYS: the samples stay until the voice ends, then everything is back.
//   5. DRY NOTE = the song's own note on a flat track, sample for sample: keys, levels (velocity zones), glide, a drum pad's Max len, any call size. A key with no zone is silent. Without the flag: the buffer.
//   6. TIE, off, cut, a buffer note on a font's voice and back, a font swapped under a held dry note.
//   7. No allocation on the audio path is covered by live_dry's audit of the same calls; here the pools' epochs are what (4) and (6) prove.
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "live_common.h"
using namespace lt;
static std::vector<uint8_t> readBytes(const std::string& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); }
static double peakOf(const std::vector<float>& v, size_t a, size_t b) { double p = 0; for (size_t i = a; i < b && i < v.size(); i++) p = std::max(p, (double)std::fabs(v[i])); return p; }
static double maxDiff(const std::vector<float>& x, const std::vector<float>& y) { double d = x.size() == y.size() ? 0 : 1e9; for (size_t i = 0; i < x.size() && i < y.size(); i++) d = std::max(d, (double)std::fabs(x[i] - y[i])); return d; }
static std::vector<uint8_t> g_font;
static thunder_render_sf_params params() { thunder_render_sf_params p; std::memset(&p, 0, sizeof p); p.size = sizeof p; p.trans = 0; p.velo = 1; p.atk = 1; p.rel = 1; return p; }
static int made(LiveHost* h) { thunder_live_font* f = nullptr; uint64_t held = 0; std::shared_ptr<LiveFont> lf; const int rc = LiveHost::fontMake(g_font.data(), g_font.size(), (uint64_t)64 << 20, &lf); (void)f; (void)held; return rc ? rc : h->fontTake(lf); }
static int setPad(LiveHost* h, int pad, int font, int bank = 0, int prog = 0, bool syn = true, double len = 0) {
  auto p = params(); p.len = len; const int a = h->padSf(pad, font, bank, prog, &p, nullptr, 0), b = h->padRoute(pad, THUNDER_RENDER_ROUTE_SF), c = h->padKit(pad, 0, syn ? 1 : 0, syn ? 0.3 : 0); return a ? a : b ? b : c; }
static std::string songText() {   // four tracks of the pad, keys all over the preset, VOL column for the velocity zones (a: note, inst 0, vol)
  std::string s = "{\"v\":6,\"bpm\":150,\"lpb\":4,\"ntr\":8,\"song\":[[0,1,2]],\"chains\":[[[0,0]],[[1,0]],[[2,0]]],\"plen\":[8,8,8],\"insts\":[{\"pad\":3,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[";
  const int keys[3][8] = {{36, 40, 47, 48, 200, 50, 55, 60}, {61, 200, 64, 67, 72, 79, 84, 200}, {52, 53, 57, 59, 62, 65, 69, 45}}, vol[8] = {255, 60, 200, 120, 255, 30, 255, 90};
  for (int t = 0; t < 3; t++) { s += t ? ",[" : "["; for (int r = 0; r < 8; r++) { char b[120]; std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,%d,0,-1,-1,-1,-1,-1,-1]", r ? "," : "", keys[t][r], keys[t][r] == 200 ? -1 : vol[(r + t) % 8]); s += b; } s += "]"; }
  return s + "]}";
}
static thunder_live_dry_note dn(int voice, int pad, double note, uint32_t flags = THUNDER_LIVE_DRY_NOLIM | THUNDER_LIVE_DRY_FONT) {
  thunder_live_dry_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = voice; n.pad = pad; n.pan = -1; n.flags = flags; n.note = note; n.vel = 1; n.from = -1; n.at = -1; n.release = 0.3; return n; }

int main() {
  g_font = readBytes(std::string(THUNDER_ROOT) + "/native/tests/golden/sf_test.sf2"); if (g_font.size() < 1000) { std::printf("FAIL: no test font\n"); return 1; }
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_FONT_MAKE) && (thunder_live_caps2() & THUNDER_LIVE_CAP2_DRY_SF), "caps");
  // 1
  {
    std::vector<float> a, ar, b, br; int64_t f = 0; const std::string text = songText();
    { Host H(opts(0, 4096)); CHECK(H.song(text) == 0, "song"); const int id = H->fontAdd(g_font.data(), g_font.size()); CHECK(id >= 0 && setPad(H.h, 3, id) == 0 && H->padsPublish() == 0 && H->play(playOpts(0)) == 0, "added"); H.run(a, ar, 150000, 480, f); CHECK(stats(H.h).notes_sf > 12, "notes"); }
    f = 0; { Host H(opts(0, 4096)); H.song(text); const int id = made(H.h); CHECK(id >= 0 && setPad(H.h, 3, id, 7, 33) == 0 && H->padsPublish() == 0 && H->play(playOpts(0)) == 0, "made (id %d)", id); H.run(b, br, 150000, 480, f); }
    CHECK(peakOf(a, 0, a.size()) > 0.05 && maxDiff(a, b) == 0 && maxDiff(ar, br) == 0, "bit for bit (peak %g, diff %g %g)", peakOf(a, 0, a.size()), maxDiff(a, b), maxDiff(ar, br));
    CHECK(maxDiff(a, ar) > 1e-3, "the stereo pair and the zone pan are heard");
  }
  // 2
  {
    Host H(opts(0, 4096)); const uint64_t h0 = stats(H.h).pad_bytes_held; const int id = made(H.h); const uint64_t h1 = stats(H.h).pad_bytes_held - h0; for (int p = 0; p < 8; p++) CHECK(setPad(H.h, p, id) == 0, "pad %d", p); H->padsPublish();
    CHECK(h1 > 0 && stats(H.h).pad_bytes_held - h0 == h1, "eight pads cost what the font does (%llu)", (unsigned long long)h1);
    CHECK(H->fontRemove(id) == THUNDER_LIVE_E_ARG, "in use"); for (int p = 0; p < 8; p++) H->padSfClear(p); H->padsPublish(); int64_t f = 0; H.run(1280, 128, f); H->collect(); CHECK(H->fontRemove(id) == 0, "removed"); H.run(1280, 128, f); H->collect(); CHECK(stats(H.h).pad_bytes_held == h0, "all of it is back");
  }
  // 3
  {
    thunder_live_font* f = nullptr; uint64_t held = 0; CHECK(thunder_live_font_make(g_font.data(), g_font.size(), (uint64_t)64 << 20, &f, &held) == 0 && f && held > 10000, "make: %llu bytes", (unsigned long long)held); thunder_live_font_free(f);
    CHECK(thunder_live_font_make(g_font.data(), g_font.size(), held, &f, nullptr) == 0 && f, "exactly its room"); thunder_live_font_free(f);
    CHECK(thunder_live_font_make(g_font.data(), g_font.size(), held - 1, &f, nullptr) == THUNDER_LIVE_E_LIMIT && !f, "one byte less: refused");
    CHECK(thunder_live_font_make(g_font.data(), 200, held, &f, nullptr) == THUNDER_LIVE_E_FONT && !f && thunder_live_font_make(nullptr, 10, held, &f, nullptr) == THUNDER_LIVE_E_ARG && thunder_live_font_make(g_font.data(), g_font.size(), held, nullptr, nullptr) == THUNDER_LIVE_E_ARG, "not a font, nothing, nowhere");
    thunder_live_font_free(nullptr); CHECK(thunder_live_font_take(nullptr, nullptr) != 0, "null");
    auto o = opts(0, 4096); o.max_pad_bytes = held - 1; Host S(o); CHECK(made(S.h) == THUNDER_LIVE_E_LIMIT && stats(S.h).pad_bytes_held == 0, "over the host's budget");
    Host H(opts(0, 4096)); int n = 0; while (n < 100 && made(H.h) == n) n++; CHECK(n == 64, "64 fonts (%d)", n);
  }
  // 4
  {
    Host H(opts(0, 4096)); H.song(songText()); const uint64_t h0 = stats(H.h).pad_bytes_held; const int id = made(H.h); setPad(H.h, 3, id); H->padsPublish(); H->play(playOpts(0)); int64_t f = 0; H.run(30000, 480, f);
    const int id2 = made(H.h); CHECK(id2 >= 0 && setPad(H.h, 3, id2) == 0 && H->padsPublish() == 0, "replaced while it plays"); H->collect(); CHECK(H->fontRemove(id) == 0, "the old one: removed"); const uint64_t both = stats(H.h).pad_bytes_held;
    std::vector<float> l, r; H.run(l, r, 60000, 480, f); CHECK(peakOf(l, 0, l.size()) > 0.02, "it plays on"); H->collect(); CHECK(stats(H.h).pad_bytes_held < both, "the old samples went when its voices had ended");
    H->padSfClear(3); H->padsPublish(); CHECK(H->fontRemove(id2) == 0, "taken away while it plays"); H.run(96000, 480, f); H->collect(); CHECK(stats(H.h).pad_bytes_held == h0, "and all of it is back");
  }
  // 5
  {
    struct { double note, vel, from; bool syn; int cs; } T[] = {{48, 1, -1, true, 480}, {36, 1, -1, true, 480}, {36, 0.1, -1, true, 128}, {60, 1, -1, true, 480}, {72, 0.3, -1, true, 77}, {50.5, 0.6, -1, true, 480}, {55, 1, 43, true, 480}, {48, 1, -1, false, 480}, {64, 0.12, -1, true, 4096}};
    for (auto& t : T) {
      std::vector<float> a, ar, b, br; int64_t f = 128;
      auto prep = [&](Host& H) { const int id = made(H.h); setPad(H.h, 3, id, 0, 0, t.syn, 0.25); H->padsPublish(); H.run(128, 128, f = 0); };
      { Host H(opts(0, 4096)); prep(H); thunder_live_note_x x; std::memset(&x, 0, sizeof x); H->noteOnX(5, 3, t.note, t.vel, -1, -1, 0, 1000, &x); H.run(a, ar, 40000, t.cs, f); }
      { Host H(opts(0, 4096)); prep(H); auto n = dn(9, 3, t.note); n.vel = t.vel; n.at = 1000; n.release = t.syn ? 0.3 : 0; if (t.from >= 0) { n.from = t.from; n.glide = 0.2; } CHECK(H->noteOnDry(&n) == 0, "on"); H.run(b, br, 40000, t.cs, f); }
      if (t.from >= 0) { CHECK(maxDiff(a, b) > 1e-3 && peakOf(b, 1000, 40000) > 0.02, "glide: heard"); continue; }
      CHECK(peakOf(a, 0, a.size()) > 0.01 && maxDiff(a, b) < 1e-6 && maxDiff(ar, br) < 1e-6, "note %g vel %g syn %d: the flat track's note (diff %g %g, peak %g)", t.note, t.vel, t.syn, maxDiff(a, b), maxDiff(ar, br), peakOf(a, 0, a.size()));
      if (!t.syn) CHECK(peakOf(b, 36000, 40000) < 1e-3, "a drum pad lets go after its Max len");
    }
    Host H(opts(0, 4096)); int64_t f = 0; std::vector<float> l, r; const int id = made(H.h); setPad(H.h, 3, id); std::vector<float> c(48000, 0.5f); H->padSet(3, c.data(), nullptr, 48000, SR); H->padsPublish(); H.run(128, 128, f);
    auto n = dn(0, 3, 48, THUNDER_LIVE_DRY_NOLIM); H->noteOnDry(&n); H.run(l, r, 4800, 480, f); CHECK(std::fabs(l[4000] - r[4000]) < 1e-6 && std::fabs(l[4000] - l[4100]) < 1e-6 && l[4000] > 0.2, "without the flag: the buffer (%g)", l[4000]); H->noteOffDry(~0u, 1, -1); H.run(4800, 480, f);
    auto m = dn(0, 77, 48); H.poll(); H->noteOnDry(&m); l.clear(); r.clear(); H.run(l, r, 4800, 480, f); CHECK(peakOf(l, 0, l.size()) == 0, "a pad with neither: silent");
  }
  // 6
  {
    Host H(opts(0, 4096)); int64_t f = 0; std::vector<float> l, r; auto run = [&](int64_t n) { l.clear(); r.clear(); H.run(l, r, n, 480, f); return peakOf(l, (size_t)(n / 2), l.size()); };
    const uint64_t h0 = stats(H.h).pad_bytes_held; int id = made(H.h); setPad(H.h, 3, id); H->padsPublish(); run(480);
    auto period = [&]() {   // samples: the lag at which the wave repeats (the loop), by normalized correlation
      const size_t a = l.size() - 9000; double top = 0; std::vector<double> c(3000);
      for (int d = 100; d < 3000; d++) { double x = 0, y = 0, z = 0; for (size_t k = 0; k < 5000; k++) { const double p = l[a + k], q = l[a + k + (size_t)d]; x += p * q; y += p * p; z += q * q; } c[(size_t)d] = x / std::sqrt(y * z + 1e-30); top = std::max(top, c[(size_t)d]); }
      for (int d = 101; d < 2999; d++) if (c[(size_t)d] > top - 0.01 && c[(size_t)d] >= c[(size_t)d - 1] && c[(size_t)d] >= c[(size_t)d + 1]) return (double)d;
      return 0.0; };
    auto n = dn(4, 3, 40); H->noteOnDry(&n); CHECK(run(24000) > 0.01, "held"); const double p0 = period(); auto t = dn(4, 3, 47); t.flags |= THUNDER_LIVE_DRY_TIE; t.glide = 0.05; H->noteOnDry(&t); CHECK(run(24000) > 0.01, "tied"); CHECK(std::fabs(p0 / period() - 1.498) < 0.03, "a fifth up (a period of %g -> %g samples)", p0, period());
    H->noteOffDry(1u << 4, 0, -1); CHECK(run(192000) < 1e-3, "off: it ends"); H->noteOnDry(&n); run(9600); H->noteOffDry(1u << 4, 1, -1); CHECK(run(4800) < 1e-4, "cut: gone in a few ms");
    H->noteOnDry(&n); run(9600); const int id2 = made(H.h); setPad(H.h, 3, id2); H->padsPublish(); run(480); H->collect(); CHECK(H->fontRemove(id) == 0, "the font of a held dry note goes"); H->collect(); CHECK(run(9600) > 0.01, "the note plays on"); H->noteOffDry(1u << 4, 1, -1); run(9600); H->collect();
    H->padSfClear(3); H->padsPublish(); run(480); H->collect(); CHECK(H->fontRemove(id2) == 0, "gone"); run(4800); H->collect(); CHECK(stats(H.h).pad_bytes_held == h0, "nothing left (%llu)", (unsigned long long)(stats(H.h).pad_bytes_held - h0));
    std::vector<float> c(96000, 0.5f); H->padSet(5, c.data(), nullptr, 96000, SR); id = made(H.h); setPad(H.h, 3, id); H->padsPublish(); run(480);
    H->noteOnDry(&n); run(4800); auto b = dn(4, 5, 48); H->noteOnDry(&b); run(48000); CHECK(std::fabs(l[47000] - l[47300]) < 1e-5 && l[47000] > 0.2, "a buffer takes a font's voice (%g %g)", l[47000], l[47300]); H->noteOnDry(&n); run(24000); double mean = 0; for (size_t i = 12000; i < 24000; i++) mean += l[i]; CHECK(std::fabs(mean / 12000) < 0.12, "and a font the buffer's (%g)", mean / 12000);
  }
  // 7. every voice busy with long releases: each new note still sounds (the one letting go the longest makes room)
  {
    Host H(opts(0, 4096)); int64_t f = 0; const int id = made(H.h); auto p = params(); p.rel = 50; H->padSf(3, id, 0, 0, &p, nullptr, 0); H->padRoute(3, THUNDER_RENDER_ROUTE_SF); H->padKit(3, 0, 1, 0.3); H->padsPublish(); H.run(128, 128, f); H.poll();
    int most = 0; thunder_live_ev_drylvl d{}; for (int i = 0; i < 200; i++) { auto n = dn(i % 32, 3, 40 + i % 12); H->noteOnDry(&n); H.run(2400, 480, f); H->noteOffDry(1u << (i % 32), 0, -1); H.run(1440, 480, f); for (auto& e : H.poll()) if (evType(e) == THUNDER_LIVE_EV_DRYLVL) { d = evAs<thunder_live_ev_drylvl>(e); most = std::max(most, (int)d.voices); } }
    CHECK(d.notes == 200 && d.no_pad == 0 && most == 64, "200 notes, none dropped (%u, %u, at most %d voices)", d.notes, d.no_pad, most);
  }
  std::printf("live_ownfont: %d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
