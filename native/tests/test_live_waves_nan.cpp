// Web audit M4 in the live host (ctest `live_waves_nan`; NEEDS REVIEW). A …waves module whose output goes non-finite is zeroed on the audio thread and asks for a fresh state, which the CONTROL thread makes
// (WavesEngine::serviceNanRemakes through WavesLive::collectRetired). Until 29 Dec nothing in the app called that: on a live pad the module stayed silent for good. LiveHost::collect() now serves every runner the host made
// (waves.h WavesLiveList). Here, through the real host (process on one side, collect on the other):
//   (1) a held hand note (stopped), a song's note (playing), and a note on the dry path: the module goes NaN, its setting is put back, and the pad sounds again after a collect() or two, counted by stats().nanRemakes; until then it
//       is silent (the old state is NaN for good)
//   (2) a slow control thread does not cost the module the second's rest that is meant for one that is NaN with every fresh state; and that one makes at most a handful of fresh states a second
//   (3) the list follows the runners: a pad, a structural edit's old and new set, a pool replaced, a pad cleared, the dry path
//   (4) a long session: patches swapped into the pads' runners 400 times; every one is taken, and the heap does not grow (each retired patch is freed by collect())
//   (5) the OFFLINE render (nobody collects) makes the fresh state in place
//   (6) two threads: audio renders while control collects, edits (parameters and structure), plays hand and dry notes, and modules go NaN; (7) two threads on one runner: whole patches swapped while modules go NaN (`test_live_waves_nan 20` for a long run; under ThreadSanitizer: tools/tsan.sh)
//   The audio side allocates nothing in (1) and (4) (glibc, no sanitizer).
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define ALLOC_COUNT 1
#include <malloc.h>
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0;
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*);
void* malloc(size_t n) { if (g_on) g_cnt++; return __libc_malloc(n); } void* calloc(size_t a, size_t b) { if (g_on) g_cnt++; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_cnt++; return __libc_realloc(p, n); } void free(void* p) { if (g_on && p) g_cnt++; __libc_free(p); } }
#else
static int g_on = 0; static unsigned long g_cnt = 0;
#endif

#include "live_common.h"
#include "thunder/render.h"
#include "waves/waves.h"
using namespace lt;
namespace W = thunder::waves;

namespace {
std::string mod(const char* id, const char* type, const std::string& params = "{}") { return std::string("{\"id\":\"") + id + "\",\"type\":\"" + type + "\",\"params\":" + params + "}"; }
std::string cab(const char* a, const char* ap, const char* b, const char* bp) { return std::string("{\"from\":[\"") + a + "\",\"" + ap + "\"],\"to\":[\"" + b + "\",\"" + bp + "\"]}"; }
std::string patch(std::initializer_list<std::string> m, std::initializer_list<std::string> c) {
  std::string s = "{\"modules\":["; bool f = true; for (auto& x : m) { s += (f ? "" : ",") + x; f = false; } s += "],\"cables\":["; f = true; for (auto& x : c) { s += (f ? "" : ",") + x; f = false; } return s + "]}"; }
// VCO -> Phaser -> VCA (ADSR, full sustain) -> Out. Phaser Rate 1e39 makes its phase, and with it its filters, NaN: they stay NaN when Rate is put back (only a fresh state helps)
const std::string kPhaser = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("x", "phaser", "{\"rate\":0.5}"), mod("e", "adsr", "{\"a\":0.002,\"d\":0.1,\"s\":1,\"r\":0.05}"), mod("g", "vca"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("v", "out", "x", "in"), cab("x", "out", "g", "in"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in")});
const std::string kPlain = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("e", "adsr", "{\"a\":0.002,\"d\":0.1,\"s\":1,\"r\":0.05}"), mod("g", "vca"), mod("o", "out")},
  {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "e", "gate"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in"), cab("v", "out", "g", "in")});
const std::string kBad = "{\"op\":\"param\",\"id\":\"x\",\"name\":\"rate\",\"value\":1e39}", kGood = "{\"op\":\"param\",\"id\":\"x\",\"name\":\"rate\",\"value\":0.5}";
std::string voice(const std::string& doc) { return "{\"engine\":\"wavesl\",\"level\":0,\"tune\":0,\"drive\":0,\"wavesl\":{\"bus\":1,\"vel\":100},\"waves\":" + doc + "}"; }
// one long note on pad 0 (a song's), 64 rows
std::string songOf() { std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":8,\"song\":[[0]],\"chains\":[[[0,0]]],\"plen\":[64],\"insts\":[{\"pad\":0,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[";
  for (int i = 0; i < 64; i++) s += std::string(i ? "," : "") + "[" + (i ? "-1" : "48") + ",-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]"; return s + "]]}"; }
int edit(Host& H, const std::string& ed, const std::string& doc = "") { return H->wavesEdit((const uint8_t*)ed.data(), ed.size(), doc.empty() ? nullptr : (const uint8_t*)doc.data(), doc.size()); }
int padLive(Host& H, const std::string& doc, uint64_t mask = 1) { const std::string j = voice(doc); thunder_render_live_params m; std::memset(&m, 0, sizeof m); m.size = sizeof m; m.track_mask = mask; return H->padLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), &m); }
uint64_t remakes(Host& H) { uint64_t n = 0; for (size_t i = 0; i < H->wavesLivesForTest().size(); i++) n += H->wavesLivesForTest().at(i)->stats().nanRemakes; return n; }
// the audio side: n quanta of 128 (no control call), the peak of them; allocator calls inside process are counted into g_cnt
double audio(Host& H, int n, int64_t& f) { float l[128], r[128]; double p = 0; for (int q = 0; q < n; q++) { g_on = 1; const int rc = H->process(l, r, 128, f, 0); g_on = 0; if (rc) { CHECK(false, "process: %d", rc); return 0; } f += 128; for (int i = 0; i < 128; i++) { if (!std::isfinite(l[i]) || !std::isfinite(r[i])) { CHECK(false, "a non-finite sample left the host"); return 1e9; } p = std::max(p, (double)std::fabs(l[i])); } } return p; }
enum Where { Hand, Sng, Dry }; const char* const kWhere[] = {"a held hand note, stopped", "a song's note, playing", "the dry path"};
// a pad that sounds; false when it does not
bool start(Host& H, Where w, int64_t& f, uint64_t mask = 1) {
  if (w == Dry) { const std::string j = voice(kPhaser); CHECK(H->dryPadLive(0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), 120) == 0, "dry_pad_live"); audio(H, 4, f);
    thunder_live_dry_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = 1; n.pad = 0; n.pan = -1; n.flags = THUNDER_LIVE_DRY_NOLIM; n.note = 48; n.vel = 1; n.from = -1; n.at = -1; CHECK(H->noteOnDry(&n) == 0, "note"); }
  else { static const PadSet ps; CHECK(H.song(songOf()) == 0 && H.loadPads(ps, 1) == 0 && padLive(H, kPhaser, mask) == 0, "song, pad_live"); audio(H, 4, f);
    if (w == Sng) CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play"); else CHECK(H->noteOn(0, 0, 48, 1, -1, 0, 0, -1) == 0, "note_on"); }
  audio(H, 150, f); g_cnt = 0;   /* (the first process call of a thread prepares its workspace: it may allocate) */ const double p = audio(H, 20, f); CHECK(p > 0.05, "%s: it sounds (%g)", kWhere[w], p); return p > 0.05;
}

void nanAndBack(Where w) {
  Host H(opts(0, 4096)); if (!H.h) { g_fail++; return; } int64_t f = 0; if (!start(H, w, f)) return;
  CHECK(H->wavesLivesForTest().size() == 1 && remakes(H) == 0, "one runner, nothing remade");
  CHECK(edit(H, kBad) == 0, "Rate 1e39"); audio(H, 1, f);   // the module goes NaN in this quantum; it asks at its next turn
  CHECK(edit(H, kGood) == 0, "Rate back");                  // (wavesEdit collects first, as every control call does: nothing is asked yet)
  audio(H, 2, f);   // (what the runner had rendered before: it is 127 samples behind)
  CHECK(audio(H, 8, f) == 0 && remakes(H) == 0, "%s: the setting is good again and no collect() has run: silent, the old state is NaN for good", kWhere[w]);
  int turns = 0; double p = 0; for (; turns < 8 && p < 0.05; turns++) { H->collect(); p = audio(H, 2, f); }   // (a turn: a collect every two quanta, about 5 ms, the shells' idle wait)
  CHECK(p > 0.05 && turns <= 2, "%s: sounds again after %d collect turns (%g)", kWhere[w], turns, p);
  const uint64_t r = remakes(H); CHECK(r == 1, "%s: one fresh state, counted: %llu", kWhere[w], (unsigned long long)r);
  for (int i = 0; i < 100; i++) { audio(H, 4, f); H->collect(); } CHECK(remakes(H) == r && audio(H, 20, f) > 0.05, "%s: a second later it plays on and nothing more was made", kWhere[w]);
#ifdef ALLOC_COUNT
  CHECK(g_cnt == 0, "%s: the audio side allocated nothing and freed nothing (%lu)", kWhere[w], g_cnt); g_cnt = 0;
#endif
  // both edits in one quantum: the module never ran with the bad value
  CHECK(edit(H, kBad) == 0 && edit(H, kGood) == 0, "bad and good at once"); CHECK(audio(H, 12, f) > 0.05 && remakes(H) == r, "%s: a value that is gone before the module ran does nothing", kWhere[w]);
}

void slowControl() {
  Host H(opts(0, 4096)); int64_t f = 0; if (!start(H, Hand, f)) return;
  CHECK(edit(H, kBad) == 0, "bad"); audio(H, 1, f); CHECK(edit(H, kGood) == 0, "good"); audio(H, 2, f);   // (the state is NaN; the ask comes at the module's next turn)
  CHECK(audio(H, 38, f) == 0, "100 ms with no collect: silent"); CHECK(remakes(H) == 0, "nothing made");
  H->collect(); CHECK(audio(H, 4, f) > 0.05, "the first collect after a 100 ms stall brings it back at once: the wait is not counted as four bad states (which rest the module for a second)");
  // NaN with every fresh state: four in a row, then a second's rest, as the worklet
  CHECK(edit(H, kBad) == 0, "bad for good"); const uint64_t r0 = remakes(H);
  for (int i = 0; i < 1125; i++) { audio(H, 1, f); H->collect(); }   // 3 s
  const uint64_t n = remakes(H) - r0; CHECK(n >= 4 && n <= 20, "3 s of a setting that is NaN every time: %llu fresh states (4 to 5 a second, then a rest)", (unsigned long long)n);
  CHECK(edit(H, kGood) == 0, "good"); for (int i = 0; i < 400; i++) { audio(H, 1, f); H->collect(); } CHECK(audio(H, 8, f) > 0.05, "and it comes back after the rest");
}

void listFollows() {
  Host H(opts(0, 4096)); int64_t f = 0; const auto& L = H->wavesLivesForTest(); CHECK(L.size() == 0, "none");
  if (!start(H, Hand, f, 0xF)) return; CHECK(L.size() == 4, "four tracks: four runners (%zu)", L.size());
  CHECK(edit(H, "{\"op\":\"remove\",\"id\":\"x\"}", kPlain) == 0 && L.size() == 8, "a structural edit: the new set too (%zu)", L.size());
  audio(H, 1, f); H->collect(); CHECK(L.size() == 8, "the old set fades out: still served (%zu)", L.size()); audio(H, 8, f); H->collect(); CHECK(L.size() == 4, "then freed and off the list (%zu)", L.size());
  CHECK(padLive(H, kPhaser, 0x3) == 0 && L.size() == 6, "another pool offered: its two as well (%zu)", L.size()); CHECK(padLive(H, kPhaser, 0x1) == 0 && L.size() == 5, "the unadopted offer replaced (%zu)", L.size());
  audio(H, 2, f); H->collect(); CHECK(L.size() == 5, "adopted; the old pool still sounds as the tail (%zu)", L.size());
  const std::string j = voice(kPlain); CHECK(H->dryPadLive(3, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), 120) == 0 && L.size() == 6, "a dry pad (%zu)", L.size());
  H->noteOff(0, 0, -1); for (int i = 0; i < 2000; i++) { audio(H, 1, f); if (i % 8 == 0) H->collect(); }
  CHECK(L.size() == 2, "the tail ended: freed (%zu)", L.size());
  CHECK(H->padLiveClear(0) == 0 && H->dryPadClear(-1) == 0, "clear"); for (int i = 0; i < 2000 && L.size(); i++) { audio(H, 1, f); if (i % 8 == 0) H->collect(); } CHECK(L.size() == 0, "none left (%zu)", L.size());
}

void longSession() {
  Host H(opts(0, 4096)); int64_t f = 0; if (!start(H, Hand, f)) return; W::WavesLive* w = H->wavesLivesForTest().at(0); JsonDoc a, b; a.parse(kPhaser); b.parse(kPlain);
  size_t base = 0, end = 0; (void)base; (void)end;
  for (int i = 0; i < 400; i++) {
    CHECK(w->preparePatch((i & 1 ? a : b).root(), 0), "swap %d prepared", i);
    audio(H, 3, f); H->collect();
#if defined(ALLOC_COUNT) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 33)
    if (i == 99) base = mallinfo2().uordblks; if (i == 399) end = mallinfo2().uordblks;
#endif
#endif
  }
  const W::LiveStats s = w->stats(); CHECK(s.refusedPatches == 0 && s.droppedEvents == 0, "400 swaps: none refused, none dropped for want of a place to hand the old patch back (%llu, %llu)", (unsigned long long)s.refusedPatches, (unsigned long long)s.droppedEvents);
  CHECK(end <= base + 4096, "300 more swaps: the heap is as big as before them (%zu -> %zu bytes)", base, end);
#ifdef ALLOC_COUNT
  CHECK(g_cnt == 0, "the audio side allocated nothing (%lu)", g_cnt);
#endif
}

void offline() {
  // a burst at the note's start (two VCAs of gain 3e38 on a 1 ms envelope: each finite, their sum in the next input Infinity) and the plain voice into a Width: its filters are NaN long after the burst is over
  const std::string p = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("b", "adsr", "{\"a\":0.0001,\"d\":0.001,\"s\":0,\"r\":0.001}"), mod("k", "vca", "{\"gain\":3e38}"), mod("k2", "vca", "{\"gain\":3e38}"), mod("x", "width"), mod("g", "vca"), mod("e", "adsr", "{\"a\":0.002,\"d\":0.1,\"s\":1,\"r\":0.05}"), mod("o", "out")},
    {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "b", "gate"), cab("h", "gate", "e", "gate"), cab("v", "out", "k", "in"), cab("b", "out", "k", "cv"), cab("k", "out", "x", "in"), cab("v", "out", "k2", "in"), cab("b", "out", "k2", "cv"), cab("k2", "out", "x", "in"), cab("v", "out", "x", "in"), cab("x", "out", "g", "in"), cab("e", "out", "g", "cv"), cab("g", "out", "o", "in")});
  // the reference: the runner's own offline render, one thread, inline (its engine is bit for bit the worklet's: ctest waves)
  JsonDoc d; CHECK(d.parse(p), "patch"); W::LiveEvent load, on; load.kind = W::LiveEvent::Patch; on.a = 0; on.b = 100.0 / 127; std::vector<float> rl, rr; CHECK(W::WavesLive::renderOffline(SR, 8, nullptr, {load, on}, {d.root()}, 48000 * 3, rl, rr), "reference");
  double ref = 0; for (size_t i = 48000 * 2; i < rl.size(); i++) ref = std::max(ref, (double)std::fabs(rl[i])); std::printf("live_waves_nan (5): the engine alone %g\n", ref); CHECK(ref > 0.05, "the engine plays on after the burst (%g)", ref);
  const std::string text = songOf(), j = voice(p); thunder_render_opts ro; std::memset(&ro, 0, sizeof ro); ro.size = sizeof ro; ro.sample_rate = SR; char err[256] = {0};
  thunder_render* r = thunder_render_create((const uint8_t*)text.data(), text.size(), &ro, err, sizeof err); if (!r) { CHECK(false, "%s", err); return; }
  CHECK(thunder_render_set_pad_live(r, 0, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), nullptr) == 0 && thunder_render_set_pad_route(r, 0, THUNDER_RENDER_ROUTE_LIVE) == 0, "render: pad_live");
  std::vector<float> l((size_t)SR * 3), rt(l.size()); CHECK(thunder_render_read(r, l.data(), rt.data(), (int64_t)l.size()) == (int64_t)l.size(), "read"); thunder_render_free(r);
  double pk = 0; for (size_t i = (size_t)SR * 2; i < l.size(); i++) pk = std::max(pk, (double)std::fabs(l[i])); CHECK(pk > 0.05 && pk < 10, "the song's render plays the note on after the burst (%g)", pk);
}

void threads(double secs) {
  Host H(opts(0, 1024)); int64_t f = 0; if (!start(H, Sng, f, 0x3)) return;
  { const std::string j = voice(kPhaser); CHECK(H->dryPadLive(1, THUNDER_RENDER_LIVE_WAVES, (const uint8_t*)j.data(), j.size(), 120) == 0, "dry"); }
  std::atomic<bool> stop{false}; std::atomic<int> bad{0}; std::atomic<uint64_t> quanta{0};
  std::thread au([&] { std::vector<float> l(1024), r(1024); int64_t fr = f; uint32_t g = 7; while (!stop.load(std::memory_order_acquire)) { g = g * 1664525u + 1013904223u; const int n = (g >> 28) ? 128 : 1 + (int)((g >> 8) & 1023); if (H->process(l.data(), r.data(), n, fr, 0)) bad++; fr += n; quanta++;
    for (int i = 0; i < n; i++) if (!std::isfinite(l[(size_t)i]) || !std::isfinite(r[(size_t)i])) bad++; if ((g >> 24 & 7) == 0) std::this_thread::sleep_for(std::chrono::microseconds(300)); } });
  uint32_t g = 99; auto below = [&](int n) { g = g * 1664525u + 1013904223u; return (int)((g >> 10) % (uint32_t)n); }; bool filter = true; int rc = 0, ops = 0; uint64_t made = 0;
  const auto t0 = std::chrono::steady_clock::now();
  auto ok = [&](int x) { if (x != 0 && x != THUNDER_LIVE_E_BUSY) rc = x; };
  while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < secs) {
    const int k = below(100); ops++;
    if (k < 25) ok(edit(H, kBad)); else if (k < 50) ok(edit(H, kGood));
    else if (k < 54) { const int e = edit(H, filter ? "{\"op\":\"remove\",\"id\":\"x\"}" : "{\"op\":\"add\",\"id\":\"x\",\"type\":\"phaser\"}", filter ? kPlain : kPhaser); ok(e); if (e == 0) filter = !filter; }
    else if (k < 60) ok(padLive(H, filter ? kPhaser : kPlain, 1 + (uint64_t)below(3)));
    else if (k < 62) { thunder_live_dry_note n; std::memset(&n, 0, sizeof n); n.size = sizeof n; n.voice = below(4); n.pad = 1; n.pan = -1; n.flags = THUNDER_LIVE_DRY_NOLIM; n.note = 40 + below(20); n.vel = 1; n.from = -1; n.at = -1; H->noteOnDry(&n); }
    else if (k < 64) ok(H->noteOn(below(2), 0, 40 + below(20), 1, -1, 0, 0, -1));
    else H->collect();
    made = std::max(made, remakes(H)); std::this_thread::sleep_for(std::chrono::microseconds(below(3000)));
  }
  stop.store(true, std::memory_order_release); au.join();
  CHECK(rc == 0 && bad.load() == 0, "every control call answered 0 or E_BUSY (%d); no failed call, no non-finite sample (%d)", rc, bad.load()); CHECK(made > 0, "fresh states were made while it ran");
  std::printf("live_waves_nan (6): %.0f s, %d control operations, %llu process calls, at most %llu fresh states on the runners at once\n", secs, ops, (unsigned long long)quanta.load(), (unsigned long long)made);
}
// the runner's own patch swap (WavesLive::preparePatch) under two threads, on a runner nobody else posts to (a pool's lead posts from the audio thread: a runner's queue has one producer): the patch goes NaN by itself every note
void patchThreads(double secs) {
  const std::string burst = patch({mod("h", "hostIn"), mod("v", "vco", "{\"wave\":1}"), mod("b", "adsr", "{\"a\":0.0001,\"d\":0.001,\"s\":0,\"r\":0.001}"), mod("k", "vca", "{\"gain\":3e38}"), mod("k2", "vca", "{\"gain\":3e38}"), mod("x", "width"), mod("n", "noise"), mod("o", "out")},
    {cab("h", "pitch", "v", "pitch"), cab("h", "gate", "b", "gate"), cab("v", "out", "k", "in"), cab("b", "out", "k", "cv"), cab("v", "out", "k2", "in"), cab("b", "out", "k2", "cv"), cab("k", "out", "x", "in"), cab("k2", "out", "x", "in"), cab("v", "out", "x", "in"), cab("n", "out", "x", "in"), cab("x", "out", "o", "in")});
  W::WavesLiveList list; const std::unique_ptr<W::WavesLive> wp(new W::WavesLive(SR, 8)); W::WavesLive& w = *wp; w.join(&list); JsonDoc a, b; CHECK(a.parse(burst) && b.parse(kPhaser), "patches"); CHECK(w.engine().loadPatch(a.root()), "loaded");
  std::atomic<bool> stop{false}; std::atomic<int> bad{0};
  std::thread au([&] { float l[128], r[128]; int k = 0; while (!stop.load(std::memory_order_acquire)) { w.process(l, r, 128); for (int i = 0; i < 128; i++) if (!std::isfinite(l[i]) || !std::isfinite(r[i])) bad++; if (++k % 8 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200)); } });
  int swaps = 0, i = 0; const auto t0 = std::chrono::steady_clock::now();
  while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < secs) {
    W::LiveEvent e; e.lane = (uint8_t)(i & 3); e.kind = i % 3 == 2 ? W::LiveEvent::NoteOff : W::LiveEvent::NoteOn; e.a = i % 12; e.b = 1; w.post(e);
    if (i % 5 == 0 && w.preparePatch((i % 10 ? b : a).root(), 0)) swaps++;
    list.collect(); i++; std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  stop.store(true, std::memory_order_release); au.join(); list.collect(); const W::LiveStats s = w.stats();
  CHECK(bad.load() == 0 && swaps > 0 && s.nanRemakes > 0, "patches swapped (%d) and fresh states made (%llu) while it renders; nothing non-finite (%d)", swaps, (unsigned long long)s.nanRemakes, bad.load());
  std::printf("live_waves_nan (7): %d patches swapped, %llu fresh states\n", swaps, (unsigned long long)s.nanRemakes);
}
}  // namespace

int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  for (const Where w : {Hand, Sng, Dry}) nanAndBack(w);
  slowControl(); listFollows(); g_cnt = 0; longSession(); offline(); { const double t = argc > 1 ? std::atof(argv[1]) : 3; threads(t); patchThreads(t / 2); }
  std::printf("live_waves_nan: %d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
