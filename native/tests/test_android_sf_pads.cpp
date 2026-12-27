// n1/live-soundfont (ctest `android_sf_pads`): the SHELLS' side of SoundFont pads (pad_filler.cpp sfSpecOf / renderPads / applySfPads / publishOnePad, songfit.cpp's `font` reason), against the real thunder_live_*
// C API and sounds/FluidR3Mono_GM.sf3. Shared by the Android and desktop shells (both compile these files). No Android header.
//   (1) a kit voice {engine:"sf", sf:{bank, prog, trans, velo, atk, rel}, level, len, sfFont} is read as the page's coreSf reads it (defaults, rounding, the GM font id);
//   (2) renderPads lists it in PadSet::sf and renders no twin for it (not counted as skipped);
//   (3) applySfPads puts it in the live host: a song through the shell path equals the same song with thunder_live_pad_sf called directly, BIT FOR BIT; a second apply decodes nothing (no new buffer);
//       a kit without the voice clears the pad and removes the font; a user font and a budget refusal are marked refused;
//   (4) SongFit: `font` without CAP_SF, for a user font, without the GM font file, for a refused slot; none otherwise.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "pad_filler.h"
#include "songfit.h"
#include "rt/json.h"
#include "thunder/live.h"

#ifndef THUNDER_ROOT
#error THUNDER_ROOT
#endif
static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf("" __VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)

static std::vector<uint8_t> readBytes(const std::string& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); }
static thunder_live_stats stats(thunder_live* L) { thunder_live_stats s; std::memset(&s, 0, sizeof s); s.size = sizeof s; thunder_live_stats_get(L, &s); return s; }
static thunder_live* make(uint64_t budget = 0) { thunder_live_opts o; std::memset(&o, 0, sizeof o); o.size = sizeof o; o.sample_rate = 48000; o.max_block = 128; o.max_pad_bytes = budget; char e[200]; thunder_live* L = thunder_live_create(&o, e, sizeof e); if (!L) std::printf("create: %s\n", e); return L; }

// two tracks: inst 0 -> pad 0 (organ), inst 1 -> pad 1 (organ, other params); notes on even rows, an OFF on row 5
static const char* kSong = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0,1]],\"chains\":[[[0,0]],[[1,0]]],\"plen\":[8,8],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0},{\"pad\":1,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],"
                           "\"phrases\":[[[48,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[55,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[52,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1],[200,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[60,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]],"
                           "[[36,-1,-1,-1,-1,1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[43,-1,-1,-1,-1,1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1],[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]]]}";
static const char* kKit = "{\"voices\":[{\"name\":\"org\",\"engine\":\"sf\",\"sfFont\":\"gm-fluidr3\",\"sf\":{\"bank\":0,\"prog\":19.4,\"trans\":-1,\"velo\":0.4,\"atk\":2,\"rel\":0.5},\"level\":-2,\"len\":0,\"choke\":0},"
                          "{\"name\":\"org2\",\"engine\":\"sf\",\"sf\":{\"prog\":19},\"choke\":0}]}";

static std::vector<float> play(thunder_live* L, int64_t n) {
  thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = 0; po.spp = -1;
  std::vector<float> out; float a[128], b[128];
  if (thunder_live_play(L, &po) != 0) return out;
  for (int64_t f = 0; f < n; f += 128) { if (thunder_live_process(L, a, b, 128, f, 0) != 0) break; out.insert(out.end(), a, a + 128); out.insert(out.end(), b, b + 128); }
  return out;
}

int main() {
  using namespace tpa;
  const std::vector<uint8_t> gm = readBytes(std::string(THUNDER_ROOT) + "/" + kGmFontPath);
  if (gm.size() < 1000000) { std::printf("FAIL: cannot read %s\n", kGmFontPath); return 1; }

  // ---- (1) the spec
  { thunder::JsonDoc d; CHECK(d.parse(std::string_view(kKit)), "kit parses"); const thunder::Json V = d.root().arr("voices");
    SfPadSpec a, b; CHECK(sfSpecOf(V.at(0), 0, &a) && sfSpecOf(V.at(1), 1, &b), "both are sf voices");
    CHECK(a.builtIn && a.font == kGmFontId && a.bank == 0 && a.prog == 19 && a.P.trans == -1 && a.P.velo == 0.4 && a.P.atk == 2 && a.P.rel == 0.5 && a.P.level == -2 && a.P.len == 0 && a.P.size == sizeof(thunder_render_sf_params), "voice 0 read (prog 19.4 rounds to 19)");
    CHECK(b.builtIn && b.prog == 19 && b.bank == 0 && b.P.trans == 0 && b.P.velo == 0.7 && b.P.atk == 1 && b.P.rel == 1 && b.P.level == 0, "voice 1: the page's defaults (no sfFont: the GM font)");
    thunder::JsonDoc u; u.parse(std::string_view("{\"engine\":\"sf\",\"sfFont\":\"user-123\",\"sf\":{\"prog\":\"x\",\"bank\":200000}}")); SfPadSpec c; CHECK(sfSpecOf(u.root(), 3, &c) && !c.builtIn && c.prog == 0 && c.bank == 16383, "a user font is not built in; a non-number is the default; out of range clamps");
    thunder::JsonDoc w; w.parse(std::string_view("{\"engine\":\"acid\"}")); SfPadSpec x; CHECK(!sfSpecOf(w.root(), 0, &x), "not an sf voice"); }

  // ---- (2) renderPads
  PadSet ps; CHECK(renderPads(kKit, 120, 4, 48000, &ps), "renderPads");
  CHECK(ps.sf.size() == 2 && ps.pads.empty() && ps.skipped == 0, "two SoundFont slots, no twin rendered, nothing skipped (%zu, %zu, %d)", ps.sf.size(), ps.pads.size(), ps.skipped);

  { // N5: a live engine whose File sound is not in the text (the page's `noFile`) is not made live: the page's render, which has the sound, plays
    PadSet a, b; const std::string v = "{\"name\":\"b\",\"engine\":\"bass\",\"bass\":{},\"layers\":[],\"fx\":[]", h = "{\"app\":\"thunder\",\"v\":1,\"voices\":[";
    CHECK(renderPads(h + v + "}]}", 120, 4, 48000, &a) && a.live.size() == 1 && a.pads.size() == 1 && renderPads(h + v + ",\"noFile\":1}]}", 120, 4, 48000, &b) && b.live.empty() && b.pads.size() == 1, "noFile: no live engine, still a render (%zu %zu)", a.live.size(), b.live.size()); }

  // ---- (3) applySfPads against a direct pad_sf
  const int64_t N = 48000 * 2;
  std::vector<float> ref;
  { thunder_live* L = make(); char e[200];
    CHECK(thunder_live_song_publish(L, (const uint8_t*)kSong, std::strlen(kSong), nullptr, 0, 1, e, sizeof e) == 0, "song");
    const int f = thunder_live_font_add(L, gm.data(), gm.size());
    thunder_render_sf_params p0; std::memset(&p0, 0, sizeof p0); p0.size = sizeof p0; p0.trans = -1; p0.velo = 0.4; p0.atk = 2; p0.rel = 0.5; p0.level = -2;
    CHECK(thunder_live_pad_sf(L, 0, f, 0, 19, &p0, nullptr, 0) == 0 && thunder_live_pad_sf(L, 1, f, 0, 19, nullptr, nullptr, 0) == 0, "direct pad_sf");
    for (int p = 0; p < 2; p++) { thunder_live_pad_route(L, p, THUNDER_RENDER_ROUTE_SF); thunder_live_pad_kit(L, p, 0, 0, 0); }
    CHECK(thunder_live_pads_publish(L) == 0, "publish");
    ref = play(L, N); thunder_live_destroy(L); }
  { thunder_live* L = make(); char e[200]; SfHostState st;
    CHECK(thunder_live_song_publish(L, (const uint8_t*)kSong, std::strlen(kSong), nullptr, 0, 1, e, sizeof e) == 0, "song");
    CHECK(sfNeedsGmFont(ps, st), "the first load needs the font's bytes");
    std::vector<int> refused;
    CHECK(applySfPads(L, ps, st, &gm, &refused) == 2 && refused.empty() && st.gmId.load() == 0 && st.slot[0] && st.slot[1], "both in place");
    CHECK(!sfNeedsGmFont(ps, st), "then the bytes are not needed");
    CHECK(thunder_live_pads_publish(L) == 0, "publish");
    thunder_live_collect(L); const thunder_live_stats a = stats(L);
    CHECK(applySfPads(L, ps, st, nullptr) == 2 && thunder_live_pads_publish(L) == 0, "again (an E_BUSY retry, a kit reload): no bytes needed");
    thunder_live_collect(L); const thunder_live_stats b = stats(L);
    CHECK(a.pad_buffers == b.pad_buffers && a.pad_bytes_held == b.pad_bytes_held, "no new buffer (%d -> %d)", a.pad_buffers, b.pad_buffers);
    const std::vector<float> got = play(L, N);
    size_t bad = 0; for (size_t i = 0; i < got.size() && i < ref.size(); i++) if (std::memcmp(&got[i], &ref[i], 4)) bad++;
    double pk = 0; for (float v : ref) pk = std::fmax(pk, std::fabs(v));
    CHECK(got.size() == ref.size() && bad == 0 && pk > 0.01, "the shell path equals a direct pad_sf bit for bit (%zu of %zu differ, peak %g)", bad, ref.size(), pk);
    CHECK(stats(L).notes_sf > 4, "SoundFont notes (%d)", stats(L).notes_sf);
    // pad.set: slot 1 becomes a sampler voice (layers): publishOnePad clears its preset, the font stays for slot 0
    { const std::string kit2 = "{\"voices\":[{\"name\":\"org\",\"engine\":\"sf\",\"sf\":{\"prog\":19}},{\"name\":\"s\",\"layers\":[{\"type\":\"sine\",\"on\":true,\"level\":1}]}]}";
      PadSet one; CHECK(renderOnePad(kit2, 1, 120, 4, 48000, &one), "renderOnePad");
      CHECK(publishOnePad(L, one, 1, 48000, &st, nullptr) == 0 && !st.slot[1] && st.slot[0] && st.gmId.load() == 0, "pad.set: slot 1 cleared, slot 0 and the font kept"); }
    // a kit with no SoundFont voice: everything cleared, the font removed (freed once its retired presets are)
    { PadSet none; CHECK(renderPads("{\"voices\":[{\"layers\":[{\"type\":\"sine\",\"on\":true,\"level\":1}]}]}", 120, 4, 48000, &none), "kit without sf");
      CHECK(applySfPads(L, none, st, nullptr) == 0 && st.gmId.load() == -1 && !st.slot[0], "cleared, font removed");
      thunder_live_pads_publish(L); thunder_live_stop(L, THUNDER_LIVE_NOW); float a2[128], b2[128]; for (int q = 0; q < 2000; q++) thunder_live_process(L, a2, b2, 128, N + 128 * q, 0); thunder_live_collect(L);
      CHECK(stats(L).pad_bytes_held < 100000 && stats(L).pad_buffers == 1, "after the voices only slot 1's rendered sine is held: no font, no preset (%llu bytes, %d buffers)", (unsigned long long)stats(L).pad_bytes_held, stats(L).pad_buffers); }
    thunder_live_destroy(L); }
  { // refusals: a user font; the whole piano in a phone's 128 MiB
    thunder_live* L = make((uint64_t)128 << 20); SfHostState st;
    PadSet p2; CHECK(renderPads("{\"voices\":[{\"engine\":\"sf\",\"sfFont\":\"user-1\",\"sf\":{}},{\"engine\":\"sf\",\"sf\":{\"prog\":0}},{\"engine\":\"sf\",\"sf\":{\"prog\":19}}]}", 120, 4, 48000, &p2), "kit");
    std::vector<int> refused;
    CHECK(applySfPads(L, p2, st, &gm, &refused) == 1, "only the organ fits");
    CHECK(refused.size() == 2 && st.isRefused(0) && st.isRefused(1) && !st.isRefused(2), "the user font and the piano are refused (%zu)", refused.size());
    // SongFit with that state
    const char* song0 = "{\"insts\":[],\"chainOn\":[]}";
    const std::string kit = "{\"voices\":[{\"engine\":\"sf\",\"sfFont\":\"user-1\",\"sf\":{}},{\"engine\":\"sf\",\"sf\":{\"prog\":0}},{\"engine\":\"sf\",\"sf\":{\"prog\":19}}]}";
    const uint32_t caps = THUNDER_LIVE_CAP_EFFECTS | THUNDER_LIVE_CAP_SF;
    auto fonts = [](const FitResult& r) { std::string t; int n = 0; for (auto& x : r.reasons) if (x.code == "font") { n++; t += x.text + " | "; } return std::make_pair(n, t); };
    FitContext ctx; ctx.sfGmFont = true; ctx.sf = &st;
    { auto f = fonts(songFit(song0, kit, caps, 0, true, ctx)); CHECK(f.first == 2 && f.second.find("pad 0") != std::string::npos && f.second.find("pad 1") != std::string::npos && f.second.find("pad 2") == std::string::npos, "font for the user font and the refused piano only: %s", f.second.c_str()); }
    { auto f = fonts(songFit(song0, kit, THUNDER_LIVE_CAP_EFFECTS, 0, true, ctx)); CHECK(f.first == 3, "without CAP_SF every sf pad: %d", f.first); }
    { FitContext c2; c2.sfGmFont = false; auto f = fonts(songFit(song0, kit, caps, 0, true, c2)); CHECK(f.first == 3, "without the GM font file every sf pad: %d", f.first); }
    { FitContext c3; c3.sfGmFont = true; const std::string k3 = "{\"voices\":[{\"engine\":\"sf\",\"sf\":{\"prog\":19}}]}"; FitResult r = songFit(song0, k3, caps, 0, true, c3);
      CHECK(fonts(r).first == 0 && r.ok, "a GM organ pad with CAP_SF and the file: no reason, ok"); }
    thunder_live_destroy(L); }
  std::printf("android_sf_pads: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
