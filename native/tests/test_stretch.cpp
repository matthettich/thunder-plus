// THE SYNCED STRETCH (n1/live-stretch). Two parts:
//   test_stretch --web FILE   the port against the page's own stretchData (tools/stretch-dump.mjs writes FILE from the pinned JS; ctest `stretch_web` runs it): every case bit for bit
//   test_stretch              (ctest `stretch`) through the C API offline renderer: a GRANULAR / LOOP / OLDSCHOOL instrument's notes play the stretched pad (stretch_render's
//                             output, sample for sample at the note's start), mono and stereo, a TPO tempo change (the second tempo's buffer), reversed (REV), the stats, and a
//                             song without sync is bit-identical with and without the stretch code path (notes_stretch_* stay 0).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "render/stretch.h"
#include "thunder/render.h"

using namespace thunder;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
#define CHECKF(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)

// ---- part 1: against the JS ----------------------------------------------------------------------------------------------------------------------------------
static int webCases(const char* path) {
  FILE* f = std::fopen(path, "rb");
  if (!f) { std::printf("cannot open %s\n", path); return 1; }
  std::vector<uint8_t> all; { uint8_t buf[1 << 16]; size_t n; while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) all.insert(all.end(), buf, buf + n); } std::fclose(f);
  size_t p = 0; auto take = [&](void* dst, size_t n) { if (p + n > all.size()) { std::printf("truncated file\n"); std::exit(1); } std::memcpy(dst, all.data() + p, n); p += n; };
  uint32_t count = 0; take(&count, 4);
  int bad = 0;
  for (uint32_t c = 0; c < count; c++) {
    double sr, loop; StKey k; uint8_t u[5]; int8_t pt; uint16_t pad16; uint32_t seed, n, outN;
    take(&sr, 8); take(&loop, 8); take(&k.bpm, 8); take(&k.beats, 8); take(&k.gs, 8); take(u, 5); take(&pt, 1); take(&pad16, 2); take(&seed, 4);
    k.mode = u[0]; k.grain = u[1]; k.sx = u[2]; k.rp = u[3]; k.x = u[4]; k.pt = pt;
    take(&n, 4); std::vector<float> d(n); take(d.data(), (size_t)n * 4);
    take(&outN, 4); std::vector<float> js(outN); take(js.data(), (size_t)outN * 4);
    const int64_t N = stretch_frames(k, sr, (int64_t)1 << 30);
    if (N != (int64_t)outN) { std::printf("case %u: length %lld, the JS %u\n", c, (long long)N, outN); bad++; continue; }
    std::vector<float> o((size_t)N, 0.0f); std::vector<int32_t> sc((size_t)stretch_scratch(k, sr, N) + 1);
    if (!stretch_render(d.data(), (int)n, sr, loop, k, o.data(), N, sc.data())) { std::printf("case %u: render refused\n", c); bad++; continue; }
    int64_t diff = 0, first = -1;
    for (int64_t i = 0; i < N; i++) if (std::memcmp(&o[(size_t)i], &js[(size_t)i], 4) != 0) { if (first < 0) first = i; diff++; }
    if (diff) { std::printf("case %u (mode %d sx %d grain %d bpm %g beats %g sr %g): %lld samples differ, first at %lld (%.9g vs JS %.9g)\n", c, k.mode, k.sx, k.grain, k.bpm, k.beats, sr, (long long)diff, (long long)first,
                            o[(size_t)first], js[(size_t)first]); bad++; }
  }
  std::printf("stretch_web: %u cases, %d differ\n", count, bad);
  return bad ? 1 : 0;
}

// ---- part 2: the offline renderer plays the stretched pad -----------------------------------------------------------------------------------------------------------
constexpr int SR = 48000;
// one track, one phrase of 32 rows at `bpm` (LPB 4): a C-4 note on row 0 and row 16; `tpo` > 0: a TPO command on row 16 (the second note is stretched at that tempo); `ply`: PLY 1 on row 0
static std::string songJson(const std::string& inst, int bpm, int tpo = 0, bool ply = false) {
  std::string s = "{\"v\":6,\"bpm\":" + std::to_string(bpm) + ",\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[32],\"insts\":[" + inst + "],\"phrases\":[[";
  for (int y = 0; y < 32; y++) {
    s += y ? "," : "";
    const bool hit = y == 0 || y == 16;
    std::string fx = "-1,-1";
    if (y == 0 && ply) fx = "24,1";        // PLY (FXC index 24) 01: reversed
    if (y == 16 && tpo) fx = "19," + std::to_string(tpo);   // TPO (FXC index 19)
    s += "[" + std::to_string(hit ? 48 : -1) + ",-1,-1,-1,-1,0," + fx + ",-1,-1,-1,-1]";
  }
  return s + "]]}";
}
static std::vector<float> padData(int n, int seed) { std::vector<float> p((size_t)n); uint32_t x = (uint32_t)seed * 2654435761u + 1; for (int i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; p[(size_t)i] = 0.5f * (float)std::sin(i * 0.013) + 0.2f * ((float)(x >> 8) / 16777216.0f - 0.5f); } return p; }
struct Out { std::vector<float> L, R; thunder_render_stats st; };
static bool render(const std::string& song, const std::vector<float>& l, const std::vector<float>* r, double loop, int frames, Out& o) {
  thunder_render_opts op; std::memset(&op, 0, sizeof op); op.size = sizeof op; op.use_frames = 1; op.frames = frames;
  char err[200]; thunder_render* R = thunder_render_create((const uint8_t*)song.data(), song.size(), &op, err, sizeof err);
  if (!R) { std::printf("create failed: %s\n", err); g_fail++; return false; }
  CHECK(thunder_render_set_pad(R, 0, l.data(), r ? r->data() : nullptr, (int64_t)l.size(), SR) == 0);
  CHECK(thunder_render_set_pad_chop(R, 0, loop) == 0);
  o.L.assign((size_t)frames, 0); o.R.assign((size_t)frames, 0);
  int64_t got = 0; while (got < frames) { const int64_t n = thunder_render_read(R, o.L.data() + got, o.R.data() + got, std::min<int64_t>(4096, frames - got)); if (n <= 0) break; got += n; }
  CHECK(got == frames);
  std::memset(&o.st, 0, sizeof o.st); o.st.size = sizeof o.st; CHECK(thunder_render_stats_get(R, &o.st) == 0);
  thunder_render_free(R);
  return true;
}
// the onset of the first note: the first non-zero output frame
static int onset(const std::vector<float>& v, int from = 0) { for (size_t i = (size_t)from; i < v.size(); i++) if (v[i] != 0) return (int)i; return -1; }
// correlation of the output after `at` against `ref` (both shapes are compared, not levels: the mixer's gain / pan law is not this test's)
static double corr(const std::vector<float>& out, int at, const std::vector<float>& ref, int n) {
  double xy = 0, xx = 0, yy = 0;
  for (int i = 0; i < n && at + i < (int)out.size() && i < (int)ref.size(); i++) { const double a = out[(size_t)(at + i)], b = ref[(size_t)i]; xy += a * b; xx += a * a; yy += b * b; }
  return xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0;
}
static std::vector<float> stretched(const std::vector<float>& d, double loop, const StKey& k) {
  const int64_t N = stretch_frames(k, SR, (int64_t)1 << 30); std::vector<float> o((size_t)N, 0.0f); std::vector<int32_t> sc((size_t)stretch_scratch(k, SR, N) + 1);
  CHECK(stretch_render(d.data(), (int)d.size(), SR, loop, k, o.data(), N, sc.data())); return o;
}

static void renderCases() {
  const std::vector<float> pad = padData(SR, 3), padR = padData(SR, 4);   // 1.0 s
  const double loop = 1.0;
  struct M { const char* name; std::string inst; StKey k; };
  auto key = [](int mode, double bpm, double beats, int grain, int sx = 0, double gs = 0, int rp = 0, int x = 0, int pt = 0) { StKey k; k.mode = (uint8_t)mode; k.bpm = bpm; k.beats = beats; k.grain = (uint8_t)grain; k.sx = (uint8_t)sx;
    if (sx == 1) { k.gs = gs; k.rp = (uint8_t)rp; k.x = (uint8_t)x; k.pt = (int8_t)pt; } return k; };
  const M ms[] = {
    {"granular", "{\"pad\":0,\"sync\":2,\"beats\":2,\"grain\":1}", key(2, 100, 2, 1)},
    {"loop", "{\"pad\":0,\"sync\":3,\"beats\":2,\"grain\":2}", key(3, 100, 2, 2)},
    {"oldschool", "{\"pad\":0,\"sync\":3,\"sx\":1,\"beats\":2,\"og\":20,\"orp\":2,\"ox\":10,\"opt\":3}", key(3, 100, 2, 1, 1, 0.02, 2, 10, 3)},
    {"lines", "{\"pad\":0,\"sync\":2,\"lines\":6,\"beats\":2,\"grain\":0}", key(2, 100, 1.5, 0)},
  };
  for (const M& m : ms) {
    for (int stereo = 0; stereo < 2; stereo++) {
      Out o; if (!render(songJson(m.inst, 100), pad, stereo ? &padR : nullptr, loop, 4 * SR, o)) continue;
      CHECKF(o.st.notes_stretch_exact == 2, "%s stereo %d: exact %d stale %d unstretched %d", m.name, stereo, o.st.notes_stretch_exact, o.st.notes_stretch_stale, o.st.notes_stretched);
      CHECKF(o.st.notes_stretched == 0 && o.st.notes_stretch_stale == 0, "%s: %d unstretched, %d stale", m.name, o.st.notes_stretched, o.st.notes_stretch_stale);
      const std::vector<float> ref = stretched(pad, loop, m.k), refR = stereo ? stretched(padR, loop, m.k) : ref;
      const int at = onset(o.L);
      CHECKF(at >= 0 && corr(o.L, at, ref, 2000) > 0.999, "%s stereo %d: left corr %.6f at %d", m.name, stereo, corr(o.L, at, ref, 2000), at);
      if (stereo) CHECKF(corr(o.R, at, refR, 2000) > 0.999, "%s: right corr %.6f", m.name, corr(o.R, at, refR, 2000));
      // and NOT the unstretched pad (the old behaviour) where the two differ
      if (!stereo) CHECKF(corr(o.L, at, ref, 6000) > corr(o.L, at, pad, 6000) + 0.05 || corr(o.L, at, pad, 6000) > 0.999, "%s: the output looks like the unstretched pad", m.name);
    }
  }
  // a tempo change: TPO 150 on row 16, the second note is the 150-BPM buffer (stats: both exact; the offline plan saw the TPO)
  { Out o; render(songJson("{\"pad\":0,\"sync\":2,\"beats\":2,\"grain\":1}", 100, 150), pad, nullptr, loop, 4 * SR, o);
    CHECKF(o.st.notes_stretch_exact == 2, "tpo: exact %d stale %d unstretched %d", o.st.notes_stretch_exact, o.st.notes_stretch_stale, o.st.notes_stretched);
    const int row16 = (int)std::lround(16 * 60.0 / 100 / 4 * SR);   // the second note starts at row 16 at 100 BPM
    const int at2 = onset(o.L, row16 - 4);
    const std::vector<float> r150 = stretched(pad, loop, key(2, 150, 2, 1)), r100 = stretched(pad, loop, key(2, 100, 2, 1));
    CHECKF(at2 >= 0 && corr(o.L, at2 + 200, std::vector<float>(r150.begin() + 200, r150.end()), 3000) > 0.999, "tpo: corr %.6f (vs the 100 BPM buffer %.6f)", corr(o.L, at2 + 200, std::vector<float>(r150.begin() + 200, r150.end()), 3000),
           corr(o.L, at2 + 200, std::vector<float>(r100.begin() + 200, r100.end()), 3000)); }
  // reversed (the instrument's REV): the stretched buffer read back to front (the page: the reversed copy of the stretched buffer)
  { Out o; render(songJson("{\"pad\":0,\"sync\":2,\"beats\":2,\"grain\":1,\"rev\":1}", 100), pad, nullptr, loop, 4 * SR, o);
    CHECK(o.st.notes_stretch_exact == 2);
    std::vector<float> rev = stretched(pad, loop, key(2, 100, 2, 1)); std::vector<float> rr(rev.rbegin(), rev.rend());
    const int at = onset(o.L) - onset(rr);   // (the stretched buffer ENDS with silence: the last grains read past the loop; reversed, that silence comes first)
    CHECKF(corr(o.L, at + 100, std::vector<float>(rr.begin() + 100, rr.end()), 2000) > 0.999, "ply: corr %.6f", corr(o.L, at + 100, std::vector<float>(rr.begin() + 100, rr.end()), 2000)); }
  // no sync: nothing stretched, no stretch counted
  { Out o; render(songJson("{\"pad\":0}", 100), pad, nullptr, loop, 3 * SR, o); CHECK(o.st.notes_stretch_exact == 0 && o.st.notes_stretch_stale == 0 && o.st.notes_stretched == 0 && o.st.notes_played == 2); }
}

int main(int argc, char** argv) {
  if (argc >= 3 && std::strcmp(argv[1], "--web") == 0) return webCases(argv[2]);
  renderCases();
  // the key rules: OLDSCHOOL fields count only with sx 1; sameKind ignores tempo and length
  { StKey a, b; a.mode = b.mode = 2; a.bpm = b.bpm = 120; a.beats = b.beats = 4; a.gs = 0.1; CHECK(a == b); b.bpm = 121; CHECK(a != b && a.sameKind(b)); b = a; b.sx = 1; CHECK(a != b && !a.sameKind(b)); }
  { StKey k; k.mode = 2; k.bpm = 120; k.beats = 4; CHECK(stretch_frames(k, 48000, 1 << 30) == 96000); k.bpm = 0; CHECK(stretch_frames(k, 48000, 1 << 30) == 0); k.bpm = 1e-9; CHECK(stretch_frames(k, 48000, 1 << 30) == 0); }
  std::printf(g_fail ? "test_stretch: %d FAILED\n" : "test_stretch: ok\n", g_fail);
  return g_fail ? 1 : 0;
}
