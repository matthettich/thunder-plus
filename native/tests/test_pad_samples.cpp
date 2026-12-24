// ctest `pad_samples`: sample layers in the shells' pad filler (pad_filler.cpp renderPads; engine/sample_b64.h).
//   (1) golden/pad_samples.json (tools/pad-samples-dump.mjs: the page's own encode, decode and renderVoice): every pad bit for bit, mono and stereo;
//   (2) the decode's values; a stereo pad's right side is the right channel's own render;
//   (3) broken, oversized and reference-only samples: a note on the pad, never a crash;
//   (4) a pump synth's File sound saved as b64 gives the pad that the same sound as numbers gives (where the pump library is built).
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine/sample_b64.h"
#include "engine/xeng.h"
#include "pad_filler.h"
#include "rt/json.h"
#include "sha256.h"

#ifndef THUNDER_ROOT
#error THUNDER_ROOT
#endif
static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf("" __VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)

using namespace tpa;
using thunder::Json;

static std::string b64(const std::vector<int16_t>& s) {
  static const char* const T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string u, o; for (int16_t v : s) { u += (char)((uint16_t)v & 255); u += (char)((uint16_t)v >> 8); }
  for (size_t i = 0; i < u.size(); i += 3) {
    const size_t n = u.size() - i; uint32_t a = (uint32_t)(unsigned char)u[i] << 16; if (n > 1) a |= (uint32_t)(unsigned char)u[i + 1] << 8; if (n > 2) a |= (unsigned char)u[i + 2];
    o += T[a >> 18]; o += T[(a >> 12) & 63]; o += n > 1 ? T[(a >> 6) & 63] : '='; o += n > 2 ? T[a & 63] : '=';
  }
  return o;
}
static std::vector<int16_t> ramp(size_t n, int step) { std::vector<int16_t> v(n); for (size_t i = 0; i < n; i++) v[i] = (int16_t)((int)((i * (size_t)step) % 20001) - 10000); return v; }
static std::string kitOf(const std::string& sample, const char* type = "sample") {
  return std::string("{\"voices\":[{\"name\":\"p\",\"len\":2,\"layers\":[{\"on\":true,\"type\":\"") + type + "\",\"level\":0.8,\"seed\":5,\"hold\":50,\"dec\":100,\"sample\":" + sample + "}]}]}";
}
static float peak(const RenderedPad& p) { float m = 0; for (int64_t i = 0; i < p.frames * (p.stereo ? 2 : 1); i++) { const float a = p.block[i] < 0 ? -p.block[i] : p.block[i]; if (a > m) m = a; } return m; }

int main() {
  // ---- (1) the page's renders
  {
    std::ifstream f(std::string(THUNDER_ROOT) + "/native/tests/golden/pad_samples.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    thunder::JsonDoc d; CHECK(d.parse(text), "golden"); if (g_fail) return 1;
    const Json E = d.root().arr("expect");
    PadSet ps; CHECK(renderPads(extractMember(text, "kit"), 120, 4, 48000, &ps), "renderPads");
    CHECK(E.size() > 0 && ps.pads.size() == E.size() && ps.skipped == 0 && ps.notes.empty(), "%zu pads of %zu, %d skipped, %zu notes", ps.pads.size(), E.size(), ps.skipped, ps.notes.size());
    for (size_t i = 0; i < ps.pads.size() && i < E.size(); i++) {
      const RenderedPad& p = ps.pads[i]; const Json e = E.at(i);
      Sha256 h; h.add((const char*)p.block, (size_t)p.frames * (p.stereo ? 2 : 1) * 4);
      CHECK(p.stereo == (int)e.num("stereo") && p.frames == (int64_t)e.num("frames"), "pad %zu: stereo %d frames %lld", i, p.stereo, (long long)p.frames);
      CHECK(h.hex() == std::string(e.str("sha256")), "pad %zu differs from the page's render", i);
      CHECK(peak(p) > 0.05f, "pad %zu is silent", i);
    }
  }
  // ---- (2) the decode, and the two sides
  {
    std::vector<float> o;
    CHECK(!thunder::sample_b64_decode(b64({-32768, -1, 0, 1, 32767}), o) && o.size() == 5, "decode");
    const int want[5] = {-32768, -1, 0, 1, 32767};
    for (size_t i = 0; i < o.size() && i < 5; i++) CHECK(o[i] == (float)(want[i] / 32767.0), "value %zu: %.9g", i, (double)o[i]);
    const std::string L = b64(ramp(3000, 301)), R = b64(ramp(3000, 907));
    PadSet st, l, r;
    renderPads(kitOf("{\"sr\":48000,\"b64\":\"" + L + "\",\"b64r\":\"" + R + "\"}"), 120, 4, 48000, &st);
    renderPads(kitOf("{\"sr\":48000,\"b64\":\"" + L + "\"}"), 120, 4, 48000, &l);
    renderPads(kitOf("{\"sr\":48000,\"b64\":\"" + R + "\"}"), 120, 4, 48000, &r);
    CHECK(st.pads.size() == 1 && l.pads.size() == 1 && r.pads.size() == 1 && st.pads[0].stereo == 1 && l.pads[0].stereo == 0, "shapes");
    if (st.pads.size() == 1 && l.pads.size() == 1 && r.pads.size() == 1) {
      const RenderedPad &s = st.pads[0], &a = l.pads[0], &b = r.pads[0];
      CHECK(s.frames == a.frames && s.frames == b.frames, "frames %lld %lld %lld", (long long)s.frames, (long long)a.frames, (long long)b.frames);
      if (s.frames == a.frames && s.frames == b.frames) {
        CHECK(!std::memcmp(s.block, a.block, (size_t)s.frames * 4), "left side");
        CHECK(!std::memcmp(s.block + s.frames, b.block, (size_t)s.frames * 4), "right side");
        CHECK(std::memcmp(a.block, b.block, (size_t)s.frames * 4) != 0, "the two sides differ");
      }
    }
  }
  // ---- (3) refusals
  {
    const std::string good = b64(ramp(100, 301));
    std::vector<float> o;
    CHECK(thunder::sample_b64_decode(b64(ramp(100, 1)), o, 99) && o.empty(), "over the limit");
    CHECK(!thunder::sample_b64_decode(b64(ramp(100, 1)), o, 100) && o.size() == 100, "at the limit");
    for (const std::string& t : {std::string(""), std::string("A"), std::string("AAA"), std::string("===="), std::string("A==="), std::string("AA=A"), std::string("AA A"), std::string("AAB="), std::string("!!!!"), std::string("AAAA"), std::string("AAAAAAA=AAAA")})
      CHECK(thunder::sample_b64_decode(t, o) && o.empty(), "'%s' taken", t.c_str());
    const std::string bad[] = {
      "{\"sr\":48000,\"b64\":\"@@@@\"}", "{\"sr\":48000,\"b64\":\"AAAA\"}" /* 3 bytes */, "{\"sr\":48000,\"b64\":\"abc\"}", "{\"sr\":48000,\"b64\":7}",
      "{\"sr\":48000,\"b64\":\"" + good + "\",\"b64r\":\"x\"}", "{\"sr\":-1,\"b64\":\"" + good + "\"}", "{\"sr\":\"fast\",\"b64\":\"" + good + "\"}", "{\"sr\":1e30,\"b64\":\"" + good + "\"}", "{\"ref\":\"abc\",\"sr\":48000}"};
    for (const std::string& s : bad) for (const char* type : {"sample", "grains", "pwm"}) {
      PadSet ps; CHECK(renderPads(kitOf(s, type), 120, 4, 48000, &ps), "renderPads");
      CHECK(ps.notes.size() == 1 && ps.notes[0].find("sample refused") != std::string::npos, "%s %.60s: %zu notes", type, s.c_str(), ps.notes.size());
    }
    for (const char* s : {"null", "{}", "{\"b64\":\"\"}", "5", "[]"}) { PadSet ps; renderPads(kitOf(s), 120, 4, 48000, &ps); CHECK(ps.notes.empty(), "%s: a note", s); }   // no sample: as the page, silent without a word
    // every cut of a good text, and every byte of it replaced: taken or refused, nothing else
    for (size_t i = 0; i <= good.size(); i++) { thunder::sample_b64_decode(std::string_view(good).substr(0, i), o); std::string t = good; if (i < t.size()) { t[i] = (char)(i * 37); thunder::sample_b64_decode(t, o); } }
  }
  // ---- (4) a pump synth's File sound
  {
    const std::vector<int16_t> s = ramp(24000, 331);
    std::string nums; for (size_t i = 0; i < s.size(); i++) { char b[40]; std::snprintf(b, sizeof b, "%s%.17g", i ? "," : "", (double)(float)(s[i] / 32767.0)); nums += b; }
    auto kit = [](const std::string& sm) { return "{\"voices\":[{\"name\":\"z\",\"engine\":\"pzip\",\"pzip\":{\"source\":0},\"fileL\":{\"pzip\":[0]},\"layers\":[{\"on\":false,\"type\":\"sample\",\"sample\":" + sm + "}]}]}"; };
    thunder::XengVoice probe; thunder::JsonDoc d; const std::string k = kit("{\"sr\":48000,\"b64\":\"" + b64(s) + "\"}"); CHECK(d.parse(k), "kit");
    const Json v = d.root().arr("voices").at(0);
    if (thunder::xeng_voice_from_json(probe, v, v.arr("fx"))) {
      CHECK(probe.psynFile.size() == s.size() && probe.psynFileSr == 48000 && !probe.psynFileErr, "file: %zu frames", probe.psynFile.size());
      PadSet a, b, none, bad;
      renderPads(k, 120, 4, 48000, &a); renderPads(kit("{\"sr\":48000,\"data\":[" + nums + "]}"), 120, 4, 48000, &b); renderPads(kit("null"), 120, 4, 48000, &none); renderPads(kit("{\"b64\":\"??\"}"), 120, 4, 48000, &bad);
      CHECK(a.pads.size() == 1 && b.pads.size() == 1 && a.notes.empty(), "rendered");
      if (a.pads.size() == 1 && b.pads.size() == 1) {
        const size_t bytes = (size_t)a.pads[0].frames * (a.pads[0].stereo ? 2 : 1) * 4;
        CHECK(a.pads[0].frames == b.pads[0].frames && a.pads[0].stereo == b.pads[0].stereo && !std::memcmp(a.pads[0].block, b.pads[0].block, bytes), "b64 and numbers differ");
        CHECK(!none.pads.empty() && (none.pads[0].frames != a.pads[0].frames || std::memcmp(none.pads[0].block, a.pads[0].block, bytes) != 0), "the File sound is not heard");
      }
      CHECK(bad.notes.size() == 1 && bad.notes[0].find("File sound refused") != std::string::npos, "a broken File sound: %zu notes", bad.notes.size());
    } else std::printf("(no pump synths in this build: File sources not run)\n");
  }
  std::printf("%d checks, %d failures\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
