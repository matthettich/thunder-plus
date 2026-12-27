// n1/live-soundfont (ctest `live_sf`): SoundFont pads in the LIVE HOST (thunder_live_font_add / pad_sf / pad_sf_clear / font_remove, LiveHost::fontAdd .. padSfClear). NEEDS THE AUDIO LEAD'S REVIEW.
// Font: sounds/FluidR3Mono_GM.sf3 (the page's General MIDI font, 23.7 MB SF3): the organ (prog 19, every key) and the piano (prog 0, a few keys).
//   (1) PARITY: a song with two SoundFont pads (a mono organ with an OFF and a pitch bend; a poly piano chord), a sampler pad and a track where the two kinds take each other over, played through LiveHost from
//       its first frame, equals SongRenderer (the offline renderer's engine) with the same pads and the same prepared presets (an independent parse + prepare_preset with the renderer's DecodeOpts)
//       BIT FOR BIT, at call sizes 1, 128, 480, 4096 and a frame0 that is not 0. A run with the SoundFont pads on the SAMPLER route must differ (else the parity proves nothing).
//   (2) THE SAME PRESET AGAIN stages only the params (no new buffer, no decode); new params are heard by later notes.
//   (3) REPLACE / CLEAR / REMOVE WHILE PLAYING: the old preset is retired, not freed, while its voices sound; a removed font a retired preset holds waits (its bytes counted) and is freed by collect once the
//       voices are gone; the budget comes back to the sampler pad alone.
//   (4) BUDGET and ARGUMENTS: font_add and pad_sf judged against max_pad_bytes before they change anything (E_LIMIT: pad_bytes_held unchanged); bad arguments; 64 fonts then E_LIMIT. Prints what a pad costs.
//   (5) NO ALLOCATION on the audio path (glibc, no sanitizer; else that part is skipped): the quantum that adopts a SoundFont snapshot and the playing quanta with SoundFont voices.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <string>
#include <vector>
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#  define LIVE_TEST_SANITIZED 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#    define LIVE_TEST_SANITIZED 1
#  endif
#endif
#if defined(__GLIBC__) && !defined(LIVE_TEST_SANITIZED)
#define ALLOC_AUDIT 1
#include <execinfo.h>
#include <dlfcn.h>
#endif

#ifdef ALLOC_AUDIT
// The allocation audit of test_live_engines.cpp: while g_on is set on THIS thread, every malloc / calloc / realloc / free / aligned allocation is counted and the first one's backtrace kept.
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
#include "render/render.h"
#include "sf/sf.h"
#include "sf/sf_live.h"
using namespace lt;

static std::vector<uint8_t> readBytes(const std::string& p) { std::ifstream f(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); }

// ---- the song (test_render_sf.cpp's writer): 8 rows of 0.125 s (120 bpm, lpb 4), the song loops ----------------------------------------------------------------------------------------------------------
constexpr int kFxPBN = 16;
struct Row { int note = -1, inst = -1, fx = -1, fxv = -1; int c1 = -1, c2 = -1, c3 = -1; };
constexpr int NOTE_OFF_V = 200;
static Row N(int midiKey, int inst, int fx = -1, int fxv = -1) { Row r; r.note = midiKey - 12; r.inst = inst; r.fx = fx; r.fxv = fxv; return r; }   // tracker note 48 = rate 1 = key 60
static Row OFF() { Row r; r.note = NOTE_OFF_V; return r; }
static std::string songJson(const std::vector<std::vector<Row>>& tracks, const std::vector<int>& insts) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[";
  for (size_t t = 0; t < tracks.size(); t++) s += (t ? "," : "") + std::to_string(t);
  s += "]],\"chains\":[";
  for (size_t t = 0; t < tracks.size(); t++) s += std::string(t ? "," : "") + "[[" + std::to_string(t) + ",0]]";
  s += "],\"plen\":[";
  for (size_t t = 0; t < tracks.size(); t++) s += std::string(t ? "," : "") + "8";
  s += "],\"insts\":[";
  for (size_t i = 0; i < insts.size(); i++) s += std::string(i ? "," : "") + "{\"pad\":" + std::to_string(insts[i]) + ",\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}";
  s += "],\"phrases\":[";
  for (size_t t = 0; t < tracks.size(); t++) {
    s += t ? ",[" : "[";
    for (int r = 0; r < 8; r++) {
      const Row w = r < (int)tracks[t].size() ? tracks[t][(size_t)r] : Row();
      char b[140]; std::snprintf(b, sizeof b, "%s[%d,%d,%d,%d,-1,%d,%d,%d,-1,-1,-1,-1]", r ? "," : "", w.note, w.c1, w.c2, w.c3, w.inst, w.fx, w.fx >= 0 ? w.fxv : -1); s += b;
    }
    s += "]";
  }
  return s + "]}";
}

// pads: 0 = organ (prog 19, every key, non-default params), 1 = piano (prog 0, keys 60 64 67), 2 = a sampler pad, 3 = organ again with the default params (track 3: SF and sampler take each other over)
static const uint8_t kPianoKeys[3] = {60, 64, 67};
static thunder_render_sf_params organParams() { thunder_render_sf_params p; std::memset(&p, 0, sizeof p); p.size = sizeof p; p.trans = 2; p.velo = 0.5; p.atk = 0.5; p.rel = 2; p.level = -3; p.len = 0; return p; }
static std::string theSong() {
  Row bend = N(60, 0, kFxPBN, 0x30);
  Row chord = N(60, 1); chord.c1 = 64 - 12; chord.c2 = 67 - 12;
  return songJson({
    {N(60, 0), Row(), bend, Row(), OFF(), Row(), N(67, 0), Row()},          // track 0: organ, a bend, an OFF
    {chord, Row(), Row(), Row(), Row(), Row(), N(64, 1), Row()},           // track 1: piano chord (poly)
    {N(48, 2), Row(), N(52, 2), Row(), N(55, 2), Row(), Row(), Row()},     // track 2: sampler
    {N(72, 3), Row(), N(60, 2), Row(), N(72, 3), Row(), N(60, 2), Row()},  // track 3: organ <-> sampler takeover
  }, {0, 1, 2, 3});
}

struct Prepared { sf::Font font; const sf::Preset* organ = nullptr; const sf::Preset* piano = nullptr; sf::PresetPcm organPcm, pianoPcm; };

static PadSet* g_ps = nullptr;
static void loadSampler(Host& H) { CHECK(H->padSet(2, g_ps->pad(5), nullptr, PadSet::NS, SR) == 0, "sampler pad"); CHECK(H->padKit(2, 0, 1, 0.1) == 0, "sampler kit"); }
static int g_font = -1;
static void loadSf(Host& H, const std::vector<uint8_t>& gm) {
  g_font = H->fontAdd(gm.data(), gm.size()); CHECK(g_font == 0, "font_add -> %d", g_font);
  const thunder_render_sf_params op = organParams();
  CHECK(H->padSf(0, g_font, 0, 19, &op, nullptr, 0) == 0, "pad_sf organ");
  CHECK(H->padSf(1, g_font, 0, 0, nullptr, kPianoKeys, 3) == 0, "pad_sf piano");
  CHECK(H->padSf(3, g_font, 0, 19, nullptr, nullptr, 0) == 0, "pad_sf organ 2");
  for (int p : {0, 1, 3}) { CHECK(H->padRoute(p, THUNDER_RENDER_ROUTE_SF) == 0, "route"); CHECK(H->padKit(p, 0, 1, 0) == 0, "kit"); }
}
static size_t diffCount(const std::vector<float>& a, const std::vector<float>& b, size_t* first) { size_t d = 0; *first = (size_t)-1; for (size_t i = 0; i < a.size() && i < b.size(); i++) if (std::memcmp(&a[i], &b[i], 4)) { if (*first == (size_t)-1) *first = i; d++; } return d + (a.size() > b.size() ? a.size() - b.size() : b.size() - a.size()); }

int main() {
  const std::vector<uint8_t> gm = readBytes(std::string(THUNDER_ROOT) + "/sounds/FluidR3Mono_GM.sf3");
  if (gm.size() < 1000000) { std::printf("FAIL: cannot read sounds/FluidR3Mono_GM.sf3\n"); return 1; }
  PadSet ps; g_ps = &ps;
  const std::string text = theSong();
  Song song; JsonError je; if (!song.load(text.data(), text.size(), &je, true)) { std::printf("FAIL: song does not load: %s\n", je.msg ? je.msg : "?"); return 1; }
  SeqVars vars;
  const int64_t N = (int64_t)(SR * 3);

  // ---- (1) the reference: SongRenderer with presets prepared independently of the live host (the renderer's DecodeOpts)
  static Prepared pp;
  CHECK(sf::parse(gm.data(), gm.size(), pp.font) == sf::kParseOk, "parse");
  pp.organ = sf::sf_preset(pp.font, 0, 19); pp.piano = sf::sf_preset(pp.font, 0, 0);
  { sf::DecodeOpts o; CHECK(sf::prepare_preset(pp.font, pp.organ, o, pp.organPcm) == sf::kPrepOk, "organ prepared"); }
  { sf::DecodeOpts o; uint8_t fl[128] = {}; for (uint8_t k : kPianoKeys) fl[k] = 1; CHECK(sf::prepare_preset(pp.font, pp.piano, o, pp.pianoPcm, fl) == sf::kPrepOk, "piano prepared"); }
  static RenderPads rp;
  rp.buf[2].data = ps.pad(5); rp.buf[2].len = PadSet::NS; rp.buf[2].sr = SR; rp.kit[2].syn = true; rp.kit[2].rel = 0.1;
  { sf::PadParams P; const thunder_render_sf_params op = organParams(); P.bank = 0; P.prog = 19; P.trans = op.trans; P.velo = op.velo; P.atk = op.atk; P.rel = op.rel; P.level = op.level; P.len = op.len;
    rp.sf[0].font = &pp.font; rp.sf[0].pr = pp.organ; rp.sf[0].pcm = &pp.organPcm; rp.sf[0].P = P; }
  { sf::PadParams P; P.prog = 0; rp.sf[1].font = &pp.font; rp.sf[1].pr = pp.piano; rp.sf[1].pcm = &pp.pianoPcm; rp.sf[1].P = P; }
  { sf::PadParams P; P.prog = 19; rp.sf[3].font = &pp.font; rp.sf[3].pr = pp.organ; rp.sf[3].pcm = &pp.organPcm; rp.sf[3].P = P; }
  for (int p : {0, 1, 3}) { rp.route[p] = PadRoute::SoundFont; rp.kit[p].syn = true; }
  std::vector<float> refL((size_t)N), refR((size_t)N); int refSf = 0;
  { SeqOpts so; so.once = false; so.live = false; so.sim = false; so.randomSeed = 0x2545F491u;
    SongRenderer R(song, vars, rp, SR, 512, so, 64); R.block(refL.data(), refR.data(), (int)N); refSf = R.stats().notesSfPlayed; }
  double peak = 0; for (float x : refL) peak = std::max(peak, (double)std::fabs(x));
  CHECK(peak > 0.01 && refSf > 10, "the reference is not silent (peak %g) and its SoundFont notes sounded (%d)", peak, refSf);
  // the same song with the SoundFont pads on the SAMPLER route (no buffer: silent there): must differ
  { std::vector<float> l((size_t)N), r((size_t)N); RenderPads rq = rp; for (int p : {0, 1, 3}) rq.route[p] = PadRoute::Sampler;
    SeqOpts so; so.once = false; so.live = false; so.sim = false; so.randomSeed = 0x2545F491u; SongRenderer R(song, vars, rq, SR, 512, so, 64); R.block(l.data(), r.data(), (int)N);
    size_t f; CHECK(diffCount(l, refL, &f) > (size_t)N / 4, "the SoundFont pads are what sounds (without them the render differs)"); }

  struct Case { int cs; int64_t f0; };
  for (const Case& c : {Case{1, 0}, Case{128, 0}, Case{480, 0}, Case{4096, 0}, Case{333, 77}}) {
    Host H(opts(0, 4096)); if (!H.h) return 1;
    CHECK(H.song(text) == 0, "song_publish");
    loadSampler(H); loadSf(H, gm);
    CHECK(H->padsPublish() == 0, "publish");
    CHECK(H->play(playOpts(c.f0)) == 0, "play");
    std::vector<float> l, r; int64_t frame = c.f0; CHECK(H.run(l, r, N, c.cs, frame) == 0, "process");
    size_t fl, fr; const size_t bl = diffCount(l, refL, &fl), br = diffCount(r, refR, &fr);
    double md = 0; for (size_t i = 0; i < l.size() && i < refL.size(); i++) md = std::max(md, std::max(std::fabs((double)l[i] - refL[i]), std::fabs((double)r[i] - refR[i])));
    CHECK(bl == 0 && br == 0, "call size %d, frame0 %lld: %zu / %zu samples differ from SongRenderer (first %zu), max |d| %g", c.cs, (long long)c.f0, bl, br, fl, md);
    const thunder_live_stats s = stats(H.h);
    CHECK(s.notes_sf > 10 && s.seq_dropped == 0 && s.notes_late == 0, "SoundFont notes routed (%d), nothing dropped or late", s.notes_sf);
    std::printf("parity, call size %4d, frame0 %3lld: %s (%zu samples differ in %lld; %d SoundFont notes)\n", c.cs, (long long)c.f0, bl || br ? "DIFFERENT" : "bit-equal", bl + br, (long long)N, s.notes_sf);
  }

  // ---- (2) the same preset again: params only
  { Host H(opts(0, 4096)); H.song(text); loadSampler(H); loadSf(H, gm); H->padsPublish(); int64_t fr = 0; H.run(1280, 128, fr);
    const thunder_live_stats a = stats(H.h);
    const auto t0 = std::chrono::steady_clock::now();
    const thunder_render_sf_params op = organParams();
    CHECK(H->padSf(0, g_font, 0, 19, &op, nullptr, 0) == 0, "the same organ again");
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(H->padsPublish() == 0, "publish"); H.run(1280, 128, fr); H->collect();
    const thunder_live_stats b = stats(H.h);
    CHECK(b.pad_buffers == a.pad_buffers && b.pad_bytes_held == a.pad_bytes_held, "no new buffer (%d -> %d), the same bytes (%llu -> %llu)", a.pad_buffers, b.pad_buffers, (unsigned long long)a.pad_bytes_held, (unsigned long long)b.pad_bytes_held);
    std::printf("the same preset again: %.2f ms (no decode)\n", ms);
    // new params (level) only: no new buffer, and the next notes are quieter
    thunder_render_sf_params q = op; q.level = -40;
    CHECK(H->padSf(0, g_font, 0, 19, &q, nullptr, 0) == 0 && H->padsPublish() == 0, "the organ at -40 dB");
    CHECK(stats(H.h).pad_buffers == a.pad_buffers, "params only: no new buffer");
    // a different key list IS a new preset (decoded again)
    const uint8_t k60[1] = {60};
    CHECK(H->padSf(0, g_font, 0, 19, &q, k60, 1) == 0 && H->padsPublish() == 0, "the organ, key 60 only");
    H.run(1280, 128, fr); H->collect();
    CHECK(stats(H.h).pad_bytes_held < b.pad_bytes_held, "key 60 only holds less (%llu < %llu)", (unsigned long long)stats(H.h).pad_bytes_held, (unsigned long long)b.pad_bytes_held); }
  { // params heard: the organ pad at level -40 against level -3: the song's output with pad 0 quieter differs and is quieter on track 0's notes (whole mix compared by RMS over the first second)
    auto runWith = [&](double level) { Host H(opts(0, 4096)); H.song(text); loadSampler(H); loadSf(H, gm); thunder_render_sf_params q = organParams(); q.level = level; H->padSf(0, g_font, 0, 19, &q, nullptr, 0); H->padsPublish(); H->play(playOpts(0));
      std::vector<float> l, r; int64_t fr = 0; H.run(l, r, (int64_t)SR, 128, fr); double s = 0; for (float x : l) s += (double)x * x; return std::sqrt(s / (double)l.size()); };
    const double loud = runWith(-3), quiet = runWith(-40);
    CHECK(quiet < loud * 0.95, "pad_sf params reach the voices (rms %g at -40 dB, %g at -3 dB)", quiet, loud); }

  // ---- (3) replace / clear / remove while playing
  { Host H(opts(0, 4096)); H.song(text); loadSampler(H); H->padsPublish(); H->collect();
    const uint64_t samplerOnly = stats(H.h).pad_bytes_held;
    loadSf(H, gm); H->padsPublish();
    CHECK(H->play(playOpts(0)) == 0, "play"); int64_t fr = 0; H.run((int64_t)(SR * 0.6), 128, fr);   // organ voices sound on pads 0 and 3
    const uint8_t k60[1] = {60};
    CHECK(H->padSf(0, g_font, 0, 0, nullptr, k60, 1) == 0 && H->padsPublish() == 0, "pad 0 -> piano while its organ voice sounds");
    H.run(256, 128, fr); H->collect();
    thunder_live_stats s = stats(H.h);
    CHECK(s.pad_retired >= 1, "the replaced organ preset is retired, not freed, while a voice may read it (%d retired)", s.pad_retired);
    CHECK(H->fontRemove(g_font) == THUNDER_LIVE_E_ARG, "font_remove while pads use it: E_ARG");
    CHECK(H->padSfClear(0) == 0 && H->padSfClear(1) == 0 && H->padSfClear(3) == 0 && H->padsPublish() == 0, "clear the three while playing");
    CHECK(H->padSfClear(0) == 0, "clear again: 0");
    H.run(256, 128, fr); H->collect();
    CHECK(H->fontRemove(g_font) == 0, "font_remove once no current preset uses it");
    s = stats(H.h);
    CHECK(s.pad_bytes_held > samplerOnly + gm.size(), "the font still counts while retired presets hold it (%llu > %llu)", (unsigned long long)s.pad_bytes_held, (unsigned long long)(samplerOnly + gm.size()));
    CHECK(H->padSf(0, g_font, 0, 19, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG, "the removed id is unknown");
    CHECK(H->stop(THUNDER_LIVE_NOW) == 0, "stop"); H.run((int64_t)(SR * 6), 128, fr); H.poll();
    H->collect();
    s = stats(H.h);
    CHECK(s.voices == 0 && s.pad_retired == 0 && s.pad_bytes_held == samplerOnly, "after the voices: everything freed, the budget back to the sampler pad (%llu, want %llu; %d retired)", (unsigned long long)s.pad_bytes_held, (unsigned long long)samplerOnly, s.pad_retired);
    CHECK(H->fontAdd(gm.data(), gm.size()) == 0, "the id is free again"); }

  // ---- (4) budget and arguments
  { thunder_live_opts o = opts(0, 4096); o.max_pad_bytes = (uint64_t)20 << 20;
    Host H(o); const uint64_t h0 = stats(H.h).pad_bytes_held;
    CHECK(H->fontAdd(gm.data(), gm.size()) == THUNDER_LIVE_E_LIMIT && stats(H.h).pad_bytes_held == h0, "a 23.7 MB font in a 20 MiB budget: E_LIMIT, nothing held"); }
  { thunder_live_opts o = opts(0, 4096); o.max_pad_bytes = (uint64_t)64 << 20;
    Host H(o);
    const int f = H->fontAdd(gm.data(), gm.size()); CHECK(f == 0, "the font in 64 MiB");
    const uint64_t fontCost = stats(H.h).pad_bytes_held;
    CHECK(H->padSf(1, f, 0, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_LIMIT && stats(H.h).pad_bytes_held == fontCost && stats(H.h).pad_buffers == 0, "the whole piano (191 MB) does not fit: E_LIMIT, nothing changed");
    CHECK(H->padSf(0, f, 0, 19, nullptr, nullptr, 0) == 0, "the organ fits");
    const uint64_t organCost = stats(H.h).pad_bytes_held - fontCost;
    CHECK(H->padSf(1, f, 0, 0, nullptr, kPianoKeys, 3) == 0, "three piano keys fit");
    const uint64_t piano3 = stats(H.h).pad_bytes_held - fontCost - organCost;
    std::printf("COST (FluidR3Mono_GM.sf3): font %.2f MB (file %.2f MB + tables); organ prog 19, every key: %.2f MB; piano prog 0, keys 60 64 67: %.2f MB; per sample header of the font: %zu bytes\n",
                fontCost / 1e6, gm.size() / 1e6, organCost / 1e6, piano3 / 1e6, sizeof(sf::Pcm));
    CHECK(fontCost > gm.size() && fontCost < gm.size() + ((size_t)4 << 20), "the font costs its bytes + its tables");
    // arguments
    CHECK(H->fontAdd(nullptr, 10) == THUNDER_LIVE_E_ARG && H->fontAdd(gm.data(), 0) == THUNDER_LIVE_E_ARG, "font_add: no bytes");
    { std::vector<uint8_t> junk(4000, 7); CHECK(H->fontAdd(junk.data(), junk.size()) == THUNDER_LIVE_E_FONT, "font_add: not a font"); }
    CHECK(H->padSf(-1, f, 0, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG && H->padSf(256, f, 0, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG, "pad_sf: pad");
    CHECK(H->padSf(0, 5, 0, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG && H->padSf(0, -1, 0, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG && H->padSf(0, 16, 0, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG, "pad_sf: font id");
    CHECK(H->padSf(0, f, -1, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG && H->padSf(0, f, 16384, 0, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG && H->padSf(0, f, 0, 128, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG, "pad_sf: bank / prog");
    { const uint8_t bad[1] = {128}; CHECK(H->padSf(0, f, 0, 19, nullptr, bad, 1) == THUNDER_LIVE_E_ARG && H->padSf(0, f, 0, 19, nullptr, nullptr, 3) == THUNDER_LIVE_E_ARG && H->padSf(0, f, 0, 19, nullptr, kPianoKeys, 0) == THUNDER_LIVE_E_ARG, "pad_sf: keys"); }
    { thunder_render_sf_params q = organParams(); q.velo = std::nan(""); CHECK(H->padSf(0, f, 0, 19, &q, nullptr, 0) == THUNDER_LIVE_E_ARG, "pad_sf: NaN param"); q = organParams(); q.reserved0 = 1; CHECK(H->padSf(0, f, 0, 19, &q, nullptr, 0) == THUNDER_LIVE_E_ARG, "pad_sf: reserved"); q = organParams(); q.size = 4; CHECK(H->padSf(0, f, 0, 19, &q, nullptr, 0) == THUNDER_LIVE_E_ARG, "pad_sf: short size"); }
    CHECK(stats(H.h).pad_bytes_held == fontCost + organCost + piano3, "the refusals changed nothing");
    CHECK(H->padSfClear(-1) == THUNDER_LIVE_E_ARG && H->padSfClear(256) == THUNDER_LIVE_E_ARG && H->fontRemove(16) == THUNDER_LIVE_E_ARG && H->fontRemove(3) == THUNDER_LIVE_E_ARG, "clear / remove: bad ids"); }
  { // 16 fonts (the 15 KB test font), then E_LIMIT
    const std::vector<uint8_t> small = readBytes(std::string(THUNDER_ROOT) + "/native/tests/golden/sf_test.sf2");
    Host H(opts(0, 4096)); int ok = 0; for (int i = 0; i < THUNDER_LIVE_MAX_FONTS; i++) if (H->fontAdd(small.data(), small.size()) == i) ok++;
    CHECK(ok == THUNDER_LIVE_MAX_FONTS && H->fontAdd(small.data(), small.size()) == THUNDER_LIVE_E_LIMIT, "64 fonts, the next E_LIMIT");
    CHECK(H->fontRemove(7) == 0 && H->fontAdd(small.data(), small.size()) == 7, "a removed id is reused"); }

  // ---- (5) no allocation on the audio path
#ifdef ALLOC_AUDIT
  { Host H(opts(0, 4096)); H.song(text); loadSampler(H); H->padsPublish(); int64_t fr = 0; H.run(1280, 128, fr);   // (the first call's pe_prepare happens here, outside the audit)
    loadSf(H, gm); CHECK(H->padsPublish() == 0, "publish");
    CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play");
    std::vector<float> a(128), b(128);
    g_cnt = 0; g_have = false;
    for (int q = 0; q < 1500; q++) {   // 4 s: the adopt quantum of the SoundFont snapshot, the play's start, SoundFont notes, offs, bends, takeovers, the song's loop
      g_on = 1; const int rc = H->process(a.data(), b.data(), 128, fr, 0); g_on = 0; fr += 128;
      if (rc) { CHECK(false, "process %d", rc); break; }
      if (q == 700) {   // a replace while playing (control side, outside the audit), adopted under the audit
        const uint8_t k60[1] = {60}; H->padSf(0, g_font, 0, 0, nullptr, k60, 1); H->padsPublish(); H->collect(); }
    }
    const thunder_live_stats s = stats(H.h);
    CHECK(s.notes_sf > 10, "SoundFont notes played under the audit (%d)", s.notes_sf);
    CHECK(g_cnt == 0, "no allocation on the audio path with SoundFont voices: %lu, first: %s", g_cnt, g_have ? g_first : "");
    std::printf("allocation audit: %lu allocations in 1500 quanta with %d SoundFont notes\n", g_cnt, s.notes_sf); }
#else
  std::printf("allocation audit: SKIPPED (not glibc, or a sanitizer build)\n"); (void)g_on; (void)g_cnt; (void)g_first; (void)g_have;
#endif
  std::printf("live_sf: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
