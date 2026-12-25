// STEM (phase 5 stage S4): thunder_render_opts.stem_silence and thunder_render_stem_groups, through the C API (docs/port/CORE-BRIDGE.md, render.h).
// The song (0-based tracks): t0 (STEM group 2) a pure source into the bus t1 through the chains host; t1 the bus: STEM group 3, then a compressor; t2 and t3 STEM group 1 (level and a low cut);
// t4 no STEM. A compressor on the master and the master chain.
//   * t5 (no STEM) feeds the bus too: the bus stem (group 3) is what is left of the bus once group 2 is gone;
//   * telescoping: groups 1 .. G silenced one after another: stem n = pass(n-1) - pass(n), REST = pass(G); they add up to pass(0) exactly; every stem has sound;
//   * silencing a group is the song with that group's STEMs at LEVEL off (sample for sample); a STEM that is switched off silences nothing; an FXO that switches it on puts it in the path;
//   * a sidechain goes on hearing a silenced track; repeats are bit-identical; the default and a struct that does not reach the field render as before; argument errors.
#include <algorithm>

#include "fx/fxhost.h"
#include "render_api_common.h"

using namespace u34;
static int g_fail = 0;
#define CHECK(cond, ...) do { if (!(cond)) { std::printf("FAIL (line %d): ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)

namespace {
std::string stemSlot(int grp, int lvl = 204, int lc = 0, bool on = true) {
  return "{\"type\":\"stem\",\"on\":" + std::string(on ? "true" : "false") + ",\"grp\":" + std::to_string(grp) + ",\"lvl\":" + std::to_string(lvl) + ",\"lc\":" + std::to_string(lc) + ",\"hc\":255,\"link\":0}";
}
const char* kComp = "{\"type\":\"comp\",\"on\":true,\"press\":230,\"speed\":100}";

// tracks: each entry of `used` plays its own phrase (inst = pad = track); tfx: the slot lists of tracks 0 .. 4
std::string song(const std::vector<int>& used, const std::string tfx[6], bool bus, bool masterFx) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[";
  int n = 0; std::string chains, plen, phrases;
  for (int t = 0; t < 6; t++) {
    const bool u = std::find(used.begin(), used.end(), t) != used.end();
    s += std::string(t ? "," : "") + std::to_string(u ? n : -1);
    if (!u) continue;
    chains += std::string(n ? "," : "") + "[[" + std::to_string(n) + ",0]]"; plen += std::string(n ? "," : "") + "16"; phrases += std::string(n ? "," : "") + "[";
    for (int r = 0; r < 16; r++) { char b[128]; if (r % (t + 2) == 0) std::snprintf(b, sizeof b, "%s[%d,-1,-1,-1,-1,%d,-1,-1,-1,-1,-1,-1]", r ? "," : "", 60 + t, t); else std::snprintf(b, sizeof b, "%s[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]", r ? "," : ""); phrases += b; }
    phrases += "]"; n++;
  }
  s += "]],\"chains\":[" + chains + "],\"plen\":[" + plen + "],\"phrases\":[" + phrases + "],\"insts\":[";
  for (int i = 0; i < 8; i++) s += std::string(i ? "," : "") + "{\"pad\":" + std::to_string(i) + ",\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}";
  s += "],\"stemNm\":[\"keys\",\"drums\",\"band\"],\"tfx\":[";
  for (int t = 0; t < 6; t++) s += std::string(t ? "," : "") + "[" + tfx[t] + "]";
  s += "]";
  if (masterFx) s += std::string(",\"mfx\":[") + kComp + "]";
  if (bus) s += ",\"chainOn\":[true,true,false,false,false,true],\"chainPatch\":{\"format\":\"chains.patch\",\"modules\":[{\"id\":\"a\",\"type\":\"trackIn\",\"params\":{\"track\":1}},{\"id\":\"c\",\"type\":\"trackIn\",\"params\":{\"track\":6}},{\"id\":\"b\",\"type\":\"chainOut\",\"params\":{\"track\":2}}],\"cables\":[{\"from\":[\"a\",\"out\"],\"to\":[\"b\",\"in\"]},{\"from\":[\"c\",\"out\"],\"to\":[\"b\",\"in\"]}]}";
  return s + "}";
}

struct Cfg3 { uint32_t silence = 0; int master = 0, chains = 0, stem = 0; uint32_t size = 0; };
struct Out { std::vector<float> v; int groups = -100; };
const int64_t N = 96000;
Out render(const std::string& js, const Cfg3& c, const PadSet& ps) {
  Out out; thunder_render_opts o; std::memset(&o, 0, sizeof o); o.size = c.size ? c.size : (uint32_t)sizeof o; o.effects = 1; o.master_chain = c.master; o.chains = c.chains; o.stem = c.stem; o.use_frames = 1; o.frames = N; o.stem_silence = c.silence;
  char e[256]; thunder_render* r = thunder_render_create((const uint8_t*)js.data(), js.size(), &o, e, sizeof e);
  if (!r) { std::printf("FAIL create: %s\n", e); g_fail++; out.v.assign((size_t)N * 2, 0); return out; }
  installPads(r, ps); out.groups = thunder_render_stem_groups(r);
  std::vector<float> L((size_t)N), R((size_t)N); int64_t got = 0;
  while (got < N) { const int64_t k = thunder_render_read(r, L.data() + got, R.data() + got, std::min<int64_t>(3000, N - got)); if (k <= 0) break; got += k; }
  CHECK(got == N, "the render stopped at %lld", (long long)got);
  thunder_render_free(r); out.v = L; out.v.insert(out.v.end(), R.begin(), R.end()); return out;
}
double peak(const std::vector<float>& a) { double p = 0; for (float x : a) p = std::max(p, (double)std::fabs(x)); return p; }
double maxDiff(const std::vector<float>& a, const std::vector<float>& b) { double p = 0; for (size_t i = 0; i < a.size(); i++) p = std::max(p, std::fabs((double)a[i] - b[i])); return p; }
bool same(const std::vector<float>& a, const std::vector<float>& b) { return a.size() == b.size() && !std::memcmp(a.data(), b.data(), a.size() * 4); }
}  // namespace

int main() {
  const PadSet ps;
  const std::string tfx[6] = { stemSlot(2), stemSlot(3) + "," + kComp, stemSlot(1, 230), stemSlot(1, 204, 90), "", "" };
  const std::string full = song({0, 2, 3, 4, 5}, tfx, true, true);
  Cfg3 c; c.master = 1; c.chains = 1;

  // telescoping
  std::vector<Out> pass;
  for (uint32_t g = 0; g <= 3; g++) { Cfg3 k = c; k.silence = (1u << g) - 1; pass.push_back(render(full, k, ps)); }
  CHECK(pass[0].groups == 7, "groups used: %d", pass[0].groups);
  CHECK(peak(pass[0].v) > 0.01, "the song is silent");
  std::vector<double> sum(pass[3].v.begin(), pass[3].v.end());
  for (int n = 1; n <= 3; n++) {
    double pk = 0; for (size_t i = 0; i < sum.size(); i++) { const double s = (double)pass[(size_t)n - 1].v[i] - pass[(size_t)n].v[i]; sum[i] += s; pk = std::max(pk, std::fabs(s)); }
    std::printf("stem %d peak %.4f\n", n, pk); CHECK(pk > 0.005, "stem %d has no sound (%g)", n, pk);
  }
  // exact in the float render: the differences summed in double, rounded to float. Where the song is dither (1e-16) and a pass is not, the double cancellation leaves under 1e-18
  size_t off = 0; for (size_t i = 0; i < sum.size(); i++) if ((float)sum[i] != pass[0].v[i] && std::fabs(sum[i] - (double)pass[0].v[i]) > 1e-18) off++;
  CHECK(!off, "stems + REST differ from the song at %zu samples", off);
  std::printf("REST peak %.4f, song peak %.4f\n", peak(pass[3].v), peak(pass[0].v));
  CHECK(peak(pass[3].v) > 0.005, "REST (track 5) has no sound");

  // repeats
  { Cfg3 k = c; k.silence = 3; CHECK(same(render(full, k, ps).v, pass[2].v), "a silenced render does not repeat bit for bit"); CHECK(same(render(full, c, ps).v, pass[0].v), "the song does not repeat"); }
  // silencing a group = its STEMs at LEVEL off
  for (int g = 1; g <= 3; g++) {
    std::string t2[6] = { g == 2 ? stemSlot(2, 0) : tfx[0], (g == 3 ? stemSlot(3, 0) : stemSlot(3)) + "," + kComp, g == 1 ? stemSlot(1, 0) : tfx[2], g == 1 ? stemSlot(1, 0, 90) : tfx[3], "", "" };
    Cfg3 k = c; k.silence = 1u << (g - 1);
    const Out a = render(full, k, ps), b = render(song({0, 2, 3, 4, 5}, t2, true, true), c, ps);
    size_t d = 0; for (size_t i = 0; i < a.v.size(); i++) if (a.v[i] != b.v[i]) d++;
    CHECK(!d, "group %d silenced differs from LEVEL off at %zu samples", g, d);
    CHECK(maxDiff(a.v, pass[0].v) > 0.005, "group %d silenced changes nothing", g);
  }
  // a STEM switched off is not in the path
  { const std::string t2[6] = { stemSlot(2, 204, 0, false), tfx[1], tfx[2], tfx[3], "", "" };
    const std::string js = song({0, 2, 3, 4, 5}, t2, true, true); Cfg3 k = c; k.silence = 2;
    const Out a = render(js, c, ps), b = render(js, k, ps);
    CHECK(same(a.v, b.v), "a switched-off STEM silenced something");
    CHECK(a.groups == 5, "a switched-off STEM is counted: %d", a.groups); }
  // no STEM: no groups, and silence bits change nothing
  { const std::string none[6] = {"", kComp, "", "", "", ""}; const std::string js = song({0, 2, 3, 4, 5}, none, true, true); Cfg3 k = c; k.silence = 0xff;
    const Out a = render(js, c, ps); CHECK(a.groups == 0 && same(a.v, render(js, k, ps).v), "a song with no STEM changed (groups %d)", a.groups); }
  // a STEM at 0 dB with no cuts, against no STEM at all (a track that had no effects gets a host, whose 1e-18 anti-denormal dither is all that may differ)
  { const std::string u[6] = { stemSlot(2), stemSlot(3) + "," + kComp, stemSlot(1), stemSlot(1), "", "" }, none[6] = {"", kComp, "", "", "", ""};
    const double d = maxDiff(render(song({0, 2, 3, 4, 5}, u, true, true), c, ps).v, render(song({0, 2, 3, 4, 5}, none, true, true), c, ps).v); CHECK(d <= 1e-6, "a neutral STEM changes the render (%g)", d); }

#ifdef THUNDER_HAVE_PUMP   // (the keyed compressor is a pump one: not in the closed MSVC build)
  // sidechain: track 2 (STEM group 1) is the Source of the compressor on track 3; silenced, it still ducks
  { const std::string pc = "{\"type\":\"pcomp\",\"on\":true,\"sck\":9,\"pump\":{\"sc_source\":1,\"threshold\":-50,\"ratio\":20}}", pn = "{\"type\":\"pcomp\",\"on\":true,\"sck\":0,\"pump\":{\"sc_source\":1,\"threshold\":-50,\"ratio\":20}}";
    const std::string keyed[6] = { stemSlot(1), pc, "", "", "", "" }, unkeyed[6] = { stemSlot(1), pn, "", "", "", "" };
    const std::string js = song({0, 1}, keyed, false, false);
    Cfg3 k; k.silence = 1; Cfg3 only; only.stem = 2;
    const Out rest = render(js, k, ps), alone = render(js, only, ps), self = render(song({0, 1}, unkeyed, false, false), k, ps);
    std::printf("sidechain: rest peak %.4f, |rest - track alone| %.3g, |rest - unkeyed| %.3g\n", peak(rest.v), maxDiff(rest.v, alone.v), maxDiff(rest.v, self.v));
    CHECK(maxDiff(rest.v, self.v) > 0.005, "the keyed compressor does not duck: the test proves nothing");
    CHECK(maxDiff(rest.v, alone.v) <= 1e-6, "the silenced track no longer ducks as before"); }
#endif

  // FXO: a STEM that is off in the song and switched on by the lane is in the path, and silenced there
  { FxHost H(48000.0); H.setStemSilence(1); const std::string slots = "[" + stemSlot(1, 204, 0, false) + "]";
    JsonDoc d; CHECK(d.parse(slots), "json"); std::unique_ptr<FxPlan> p(H.planFromSong(d.root(), 120, 0)); H.commit(p.get());
    float L[128], R[128]; int silent = 0, passed = 0;
    H.lane(0, 1, 100 * 128 / 48000.0); H.lane(0, 0, 200 * 128 / 48000.0);
    for (int q = 0; q < 300; q++) { for (int i = 0; i < 128; i++) L[i] = R[i] = 0.25f; H.process(L, R, 128, q * 128 / 48000.0);
      double pk = 0; for (int i = 0; i < 128; i++) pk = std::max(pk, (double)std::fabs(L[i]));
      if (q > 100 && q < 200) silent += pk == 0; if (q < 95 || q > 205) passed += pk > 0.2; }   // (from the first whole block: the switch's own 5 ms fade lets nothing through)
    CHECK(silent == 99, "switched on by FXO: silent in %d of 99 blocks", silent); CHECK(passed == 95 + 94, "off: passes in %d of 189 blocks", passed); }

  // arguments, and the default
  { Cfg3 k = c; k.size = (uint32_t)offsetof(thunder_render_opts, stem_silence); k.silence = 0xffffffffu;
    CHECK(same(render(full, k, ps).v, pass[0].v), "a struct that does not reach stem_silence renders something else"); }
  for (uint32_t bad : {0x100u, 0x80000000u, 0x1ffu}) { thunder_render_opts o; std::memset(&o, 0, sizeof o); o.size = sizeof o; o.stem_silence = bad; char e[256] = {0};
    thunder_render* r = thunder_render_create((const uint8_t*)full.data(), full.size(), &o, e, sizeof e); CHECK(!r && std::strstr(e, "stem_silence"), "bits 0x%x accepted (%s)", bad, e); thunder_render_free(r); }
  CHECK(thunder_render_stem_groups(nullptr) == THUNDER_RENDER_E_ARG, "null handle");

  std::printf(g_fail ? "render_stem_silence: %d FAILED\n" : "render_stem_silence: ok\n", g_fail);
  return g_fail ? 1 : 0;
}
