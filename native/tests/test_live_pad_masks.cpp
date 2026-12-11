// n1/live-pad-masks (ctest `live_pad_masks`; NEEDS FABLE REVIEW): TRACK MASKS FOR LIVE PADS, the shells' side (pad_filler.cpp livePadTracks / LiveMaskState / applyLivePads / liveMasksSong / liveMasksPlay) against the
// real thunder_live_* C API and the core's thunder_live_pad_live_masks. Shared by the Android and desktop shells (both compile pad_filler.cpp). No Android header. Parity row "pad memory" (docs/port/PARITY-AUDIT.md).
//   (1) WHO PLAYS A PAD: livePadTracks on a crafted song: instrument column, INS command, a bare note row (instrument 0), a phrase with an instrument and no note, vtrk, a PERFORM part, section and phrase plays.
//   (2) MEMORY SCALES WITH THE MASK: stats.live_bytes of one vox pad with 0 (NO_TRACKS), 1, 2, 4, 8 tracks and all 33 is linear in the track count.
//   (3) THE BUDGET: 14 vox pads, each played by one track, in a phone's 128 MiB: all 33 tracks each refuses pads and a reload fails E_LIMIT (the page's "pad memory" fall-back); masked, every pad is in and the reload works.
//   (4) BIT FOR BIT: a song with bass, acid, vox, mach (and a pump synth twin on two tracks where the build has the pump library) live pads plays the SAME samples masked as unmasked (the masks cover every user).
//   (5) AN EDIT WHILE PLAYING that gives a live pad a new track: with liveMasksSong the new track's notes are heard from the next quantum (no live note unplayed); without it they are dropped and counted
//       (notes_live - notes_live_played). While playing a mask only widens; stopped, the next publish narrows it. A PHRASE play on another track widens its pads (liveMasksPlay).
//   (6) thunder_live_pad_live_masks: arguments, unchanged = nothing rebuilt, E_LIMIT changes nothing; NO_TRACKS in pad_live's params.
//   (7) NO ALLOCATION on the audio path (glibc, no sanitizer; else skipped): process() while masked pads play, notes for unmasked tracks are dropped, and a widened pool is adopted.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
#include <dlfcn.h>
#endif
#ifdef ALLOC_AUDIT
static thread_local int g_on = 0; static thread_local unsigned long g_cnt = 0; static thread_local char g_first[64]; static thread_local bool g_have = false;
static void note(const char* w) { g_cnt++; if (!g_have) { g_have = true; std::snprintf(g_first, sizeof g_first, "%s", w); } }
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

#include "pad_filler.h"
#include "thunder/live.h"

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf("" __VA_ARGS__); std::printf("\n"); g_fail++; } } while (0)

namespace {
constexpr double SR = 48000;
constexpr uint64_t NONE = THUNDER_RENDER_LIVE_NO_TRACKS;
using Row = std::vector<int>;   // 12 ints: 4 notes, volume, instrument, 3 x (command, value)
Row row(int n, int inst = -1, int cmd = -1, int val = -1) { return Row{n, -1, -1, -1, -1, inst, cmd, val, -1, -1, -1, -1}; }
Row empty() { return row(-1); }
constexpr int INS = 7;

// A song: track t plays chain t (row 0 of the arrangement), chain t holds phrase t (8 rows). `pads[i]`: instrument i's pad. extra: more top-level members (",\"parts\":[...]").
std::string songOf(const std::vector<std::vector<Row>>& ph, const std::vector<int>& pads, const std::string& extra = "", int ntr = 16) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":" + std::to_string(ntr) + ",\"song\":[[";
  for (size_t t = 0; t < ph.size(); t++) s += (t ? "," : "") + std::to_string(t);
  s += "]],\"chains\":[";
  for (size_t t = 0; t < ph.size(); t++) s += (t ? ",[[" : "[[") + std::to_string(t) + ",0]]";
  s += "],\"plen\":[";
  for (size_t t = 0; t < ph.size(); t++) s += t ? ",8" : "8";
  s += "],\"insts\":[";
  for (size_t i = 0; i < pads.size(); i++) s += (i ? "," : "") + std::string("{\"pad\":") + std::to_string(pads[i]) + ",\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}";
  s += "],\"phrases\":[";
  for (size_t t = 0; t < ph.size(); t++) {
    s += t ? ",[" : "[";
    for (size_t y = 0; y < ph[t].size(); y++) { s += y ? ",[" : "["; for (int k = 0; k < 12; k++) s += (k ? "," : "") + std::to_string(ph[t][y][(size_t)k]); s += "]"; }
    s += "]";
  }
  return s + "]" + extra + "}";
}
// eight rows: notes on even rows with instrument `inst` (-1: none), an OFF on row 7
std::vector<Row> notes(int base, int inst) { std::vector<Row> r; for (int y = 0; y < 8; y++) r.push_back(y == 7 ? row(200) : y % 2 == 0 ? row(base + 3 * y, inst) : empty()); return r; }

thunder_live* make(uint64_t budget) { thunder_live_opts o; std::memset(&o, 0, sizeof o); o.size = sizeof o; o.sample_rate = SR; o.max_block = 128; o.max_pad_bytes = budget; char e[200]; thunder_live* L = thunder_live_create(&o, e, sizeof e); if (!L) std::printf("create: %s\n", e); return L; }
thunder_live_stats stats(thunder_live* L) { thunder_live_stats s; std::memset(&s, 0, sizeof s); s.size = sizeof s; thunder_live_stats_get(L, &s); return s; }
int unplayed(thunder_live* L) { const thunder_live_stats s = stats(L); return s.notes_live - s.notes_live_played; }
int publish(thunder_live* L, const std::string& song, int64_t rev = 1) { char e[200]; return thunder_live_song_publish(L, (const uint8_t*)song.data(), song.size(), nullptr, 0, rev, e, sizeof e); }
// The shells' project load (live_jni.cpp nativeLoadProject): song, mask state, pads (take + kit), publish, live pads. ms null: no masks (all 33 tracks, as before). Returns the first take / kit error (the page's "pad memory").
int load(thunder_live* L, const std::string& song, const std::string& kit, tpa::LiveMaskState* ms, std::vector<int>* refused, int64_t rev = 1) {
  tpa::PadSet ps; if (!tpa::renderPads(kit, 120, 4, SR, &ps)) return -100;
  int r = publish(L, song, rev); if (r) return r;
  if (ms) tpa::liveMasksSong(L, *ms, std::make_shared<const std::string>(song), nullptr, false, false);
  for (auto& p : ps.pads) { r = thunder_live_pad_take(L, p.slot, p.block, 0, p.frames, SR); if (r) return r; p.block = nullptr; r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r; }
  r = thunder_live_pads_publish(L); if (r) return r;
  tpa::applyLivePads(L, ps, refused, ms);
  return 0;
}
int play(thunder_live* L, int64_t t0, int mode = THUNDER_LIVE_MODE_SONG, int track = 0, int phrase = -1) {
  thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = t0; po.spp = -1; po.mode = mode; po.track = track; po.sect = -1; po.phrase = phrase;
  return thunder_live_play(L, &po);
}
// n frames in 128-frame quanta; the output appended to *out (interleaved L, R) when given. audited: count allocator calls inside process() only.
int run(thunder_live* L, int64_t& fr, int64_t n, std::vector<float>* out = nullptr, bool audited = false) {
  static float a[128], b[128];
  for (int64_t k = 0; k < n; k += 128) {
    g_on = audited ? 1 : 0; const int r = thunder_live_process(L, a, b, 128, fr, 0); g_on = 0;
    if (r != 0) return r;
    fr += 128; thunder_live_collect(L);
    if (out) for (int i = 0; i < 128; i++) { out->push_back(a[i]); out->push_back(b[i]); }
  }
  return 0;
}
const char* kBass = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":600}}";
const char* kAcid = "{\"engine\":\"acid\",\"level\":0,\"tune\":0,\"drive\":0,\"acid\":{}}";
const char* kVox = "{\"engine\":\"vox\",\"level\":0,\"tune\":0,\"drive\":0,\"vox\":{\"txt\":\"one two\"}}";
const char* kMach = "{\"engine\":\"mach\",\"level\":0,\"tune\":0,\"drive\":0,\"mach\":{}}";
const char* kPsyn = "{\"engine\":\"pmonol\",\"level\":0,\"tune\":0,\"drive\":0,\"pmonol\":{}}";
std::string kitOf(const std::vector<std::string>& v) { std::string k = "{\"voices\":["; for (size_t i = 0; i < v.size(); i++) k += (i ? "," : "") + v[i]; return k + "]}"; }
uint64_t bit(int t) { return (uint64_t)1 << t; }
}  // namespace

int main() {
  using namespace tpa;
  const bool psyn = (thunder_live_caps() & THUNDER_LIVE_CAP_PSYN) != 0;
  std::printf("live_pad_masks: pump synth twin in the parity song: %s\n", psyn ? "yes" : "no (no pump library in this build)");

  // ---- (1) who plays a pad
  { // t0: instrument 0 (pad 0) in the column; t1: instrument 1; t2: instrument 2; t3: an INS 0 on its first note, then bare notes; t4: an instrument 3 on a row with no note (no user); t5: bare notes only (instrument 0)
    std::vector<std::vector<Row>> ph = {notes(40, 0), notes(41, 1), notes(42, 2), {row(45, -1, INS, 0), empty(), row(50), empty(), empty(), empty(), empty(), empty()},
                                        {row(-1, 3), empty(), empty(), empty(), empty(), empty(), empty(), empty()}, notes(47, -1)};
    const std::string s = songOf(ph, {0, 1, 2, 3});
    uint64_t m[THUNDER_LIVE_PADS];
    CHECK(livePadTracks(s, LivePlayCtx(), false, m), "the song reads");
    CHECK(m[0] == (bit(0) | bit(3) | bit(5)), "pad 0: tracks 0, 3 (INS), 5 (bare notes: instrument 0) (got %llx)", (unsigned long long)m[0]);
    CHECK(m[1] == bit(1) && m[2] == bit(2), "pads 1 and 2: their own track (%llx %llx)", (unsigned long long)m[1], (unsigned long long)m[2]);
    CHECK(m[3] == 0, "pad 3: an instrument on a row with no note plays nothing (%llx)", (unsigned long long)m[3]);
    bool rest = true; for (int p = 4; p < THUNDER_LIVE_PADS; p++) if (m[p]) rest = false; CHECK(rest, "no other pad");
    CHECK(livePadTracks(s, LivePlayCtx(), true, m) && m[0] == 0 && m[8] == bit(0) && m[9] == bit(1) && m[10] == bit(2) && m[11] == bit(3) && m[12] == 0 && m[13] == bit(5), "vtrk: track t plays pad 8 + t only");
    LivePlayCtx pc; pc.mode = THUNDER_LIVE_MODE_PHRASE; pc.track = 9; pc.phrase = 1;
    CHECK(livePadTracks(s, pc, false, m) && m[1] == (bit(1) | bit(9)), "a phrase play of phrase 1 on track 9 adds track 9 to pad 1 (%llx)", (unsigned long long)m[1]);
    pc.mode = THUNDER_LIVE_MODE_SECT; pc.track = 7; pc.sect = 2; pc.phrase = -1;
    CHECK(livePadTracks(s, pc, false, m) && m[2] == (bit(2) | bit(7)), "a section play of chain 2 on track 7 adds track 7 to pad 2 (%llx)", (unsigned long long)m[2]);
    // a PERFORM part: its insts[0] is on pad 5 and it has no insts[1] / [2]: every instrument of the part's tracks may sound pad 5 (Seq::instOf: IS[ii] || IS[0])
    const std::string sp = songOf(ph, {0, 1, 2, 3}, ",\"parts\":[null,{\"insts\":[{\"pad\":5}]}]");
    CHECK(livePadTracks(sp, LivePlayCtx(), false, m) && m[5] == (bit(0) | bit(1) | bit(2) | bit(3) | bit(5)) && m[0] == (bit(0) | bit(3) | bit(5)), "a part's instruments add their pads (%llx)", (unsigned long long)m[5]);
    CHECK(!livePadTracks("{not a song", LivePlayCtx(), false, m), "an unreadable song: false");
    CHECK(!liveVarsVtrk("") && liveVarsVtrk("{\"vtrk\":true}") && !liveVarsVtrk("{\"vtrk\":0}") && !liveVarsVtrk("{\"NSLOT\":3}") && liveVarsVtrk("{bad"), "vars.vtrk");
  }

  // ---- (2) memory per pad scales with the mask
  { thunder_live* L = make((uint64_t)1 << 31);
    const char* tag[] = {"none", "1", "2", "4", "8", "all"}; const uint64_t mk[] = {NONE, 1, 3, 0xF, 0xFF, 0}; uint64_t b[6] = {};
    for (int i = 0; i < 6; i++) {
      thunder_render_live_params p; std::memset(&p, 0, sizeof p); p.size = sizeof p; p.track_mask = mk[i];
      CHECK(thunder_live_pad_live(L, 0, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)kVox, std::strlen(kVox), &p) == 0, "vox pad, mask %s", tag[i]);
      b[i] = stats(L).live_bytes;
    }
    const uint64_t per = b[1] - b[0];
    std::printf("live_pad_masks: one vox pad: %llu bytes with no track, %llu a track, %llu with all 33\n", (unsigned long long)b[0], (unsigned long long)per, (unsigned long long)b[5]);
    CHECK(b[0] < 4096 && per > 200000 && per < 400000, "no track: (almost) nothing; a track 235 KB to 400 KB (%llu, %llu)", (unsigned long long)b[0], (unsigned long long)per);
    CHECK(b[2] == b[0] + 2 * per && b[3] == b[0] + 4 * per && b[4] == b[0] + 8 * per && b[5] == b[0] + 33 * per, "linear in the tracks: %llu %llu %llu %llu", (unsigned long long)b[2], (unsigned long long)b[3], (unsigned long long)b[4], (unsigned long long)b[5]);
    thunder_live_destroy(L); }

  // ---- (3) the budget: 14 vox pads, one track each, in 128 MiB
  { std::vector<std::vector<Row>> ph; std::vector<int> pads; std::vector<std::string> v;
    for (int t = 0; t < 14; t++) { ph.push_back(notes(40 + t, t)); pads.push_back(t); v.push_back(kVox); }
    const std::string s = songOf(ph, pads), kit = kitOf(v); const uint64_t phone = (uint64_t)128 << 20;
    { thunder_live* L = make(phone); std::vector<int> ref;
      CHECK(load(L, s, kit, nullptr, &ref) == 0, "first load (no masks)");
      CHECK(!ref.empty(), "no masks: the budget refuses live pads (%zu refused; each 10.9 MB)", ref.size());
      std::vector<int> ref2; const int r = load(L, s, kit, nullptr, &ref2, 2);
      CHECK(r == THUNDER_LIVE_E_LIMIT, "no masks: a reload of the same project fails E_LIMIT (the page's \"pad memory\" fall-back) (rc %d)", r);
      thunder_live_destroy(L); }
    { thunder_live* L = make(phone); std::vector<int> ref; LiveMaskState ms;
      CHECK(load(L, s, kit, &ms, &ref) == 0 && ref.empty(), "masked: every live pad fits (%zu refused)", ref.size());
      const uint64_t lb = stats(L).live_bytes; std::printf("live_pad_masks: 14 vox pads, one track each: %llu bytes of nodes (all 33 tracks: about %llu)\n", (unsigned long long)lb, (unsigned long long)(lb * 33));
      CHECK(lb > 0 && lb < 14 * 400000ull, "masked: 14 tracks' nodes (%llu)", (unsigned long long)lb);
      std::vector<int> ref2; CHECK(load(L, s, kit, &ms, &ref2, 2) == 0 && ref2.empty(), "masked: the reload works");
      int64_t fr = 0; CHECK(play(L, 0) == 0, "play"); run(L, fr, (int64_t)(SR * 2));
      const thunder_live_stats st = stats(L); CHECK(st.notes_live_played > 50 && st.notes_live == st.notes_live_played, "every live note played (%d of %d)", st.notes_live_played, st.notes_live);
      thunder_live_destroy(L); }
  }

  // ---- (4) bit for bit: masked == unmasked when the masks cover every user
  std::vector<std::vector<Row>> ph4 = {notes(40, 0), notes(44, 1), notes(48, 2), {row(45, -1, INS, 3), empty(), row(50), empty(), row(52, 0), empty(), row(55, 3), row(200)}};
  std::vector<int> pads4 = {0, 1, 2, 3};
  std::vector<std::string> kit4v = {kBass, kAcid, kVox, kMach};
  if (psyn) { ph4.push_back(notes(36, 4)); ph4.push_back(notes(38, 4)); pads4.push_back(4); kit4v.push_back(kPsyn); }   // a pump synth twin on tracks 4 and 5 (two of its instances)
  const std::string s4 = songOf(ph4, pads4), kit4 = kitOf(kit4v);
  { const int64_t N = (int64_t)(SR * 4);
    std::vector<float> outU, outM; uint64_t lbU = 0, lbM = 0; int playedU = 0, playedM = 0;
    for (int masked = 0; masked < 2; masked++) {
      thunder_live* L = make((uint64_t)1 << 31); LiveMaskState ms; std::vector<int> ref;
      CHECK(load(L, s4, kit4, masked ? &ms : nullptr, &ref) == 0 && ref.empty(), "load (%s)", masked ? "masked" : "unmasked");
      int64_t fr = 0; CHECK(play(L, 0) == 0, "play"); run(L, fr, N, masked ? &outM : &outU);
      const thunder_live_stats st = stats(L); (masked ? lbM : lbU) = st.live_bytes; (masked ? playedM : playedU) = st.notes_live_played;
      CHECK(st.notes_live == st.notes_live_played, "%s: every live note played (%d of %d)", masked ? "masked" : "unmasked", st.notes_live_played, st.notes_live);
      thunder_live_destroy(L);
    }
    size_t bad = 0, first = (size_t)-1; double pk = 0;
    for (size_t i = 0; i < outU.size() && i < outM.size(); i++) { pk = std::max(pk, (double)std::fabs(outU[i])); if (std::memcmp(&outU[i], &outM[i], 4)) { if (first == (size_t)-1) first = i; bad++; } }
    CHECK(outU.size() == outM.size() && bad == 0, "masked output == unmasked BIT FOR BIT (%zu samples differ, first at %zu)", bad, first);
    CHECK(pk > 0.01 && playedU == playedM && playedU > 20, "not silent (peak %g), the same live notes (%d, %d)", pk, playedU, playedM);
    CHECK(lbM * 4 < lbU, "masked nodes are a fraction (%llu of %llu bytes)", (unsigned long long)lbM, (unsigned long long)lbU);
  }

  // ---- (5) an edit while playing gives pad 1 (acid) a new track; phrase plays
  { std::vector<std::vector<Row>> phB = ph4; phB.push_back(notes(52, 1));   // the next free track plays instrument 1 (pad 1) too
    const std::string s5 = songOf(phB, pads4);
    const int newT = (int)phB.size() - 1;
    std::vector<float> heard, dropped;
    for (int widen = 0; widen < 2; widen++) {
      thunder_live* L = make((uint64_t)1 << 31); LiveMaskState ms; std::vector<int> ref;
      CHECK(load(L, s4, kit4, &ms, &ref) == 0, "load");
      int64_t fr = 0; play(L, 0); run(L, fr, (int64_t)SR);
      CHECK(unplayed(L) == 0, "before the edit: nothing dropped");
      const uint64_t lb0 = stats(L).live_bytes;
      CHECK(publish(L, s5, 2) == 0, "the edit (a song_publish while playing)");
      if (widen) CHECK(liveMasksSong(L, ms, std::make_shared<const std::string>(s5)) == 0 && ms.cur[1] == (bit(1) | bit(newT)), "the shell widens pad 1 to track %d (%llx)", newT, (unsigned long long)ms.cur[1]);
      run(L, fr, (int64_t)SR * 2, widen ? &heard : &dropped);
      if (widen) {
        CHECK(unplayed(L) == 0, "widened: the new track's notes are heard (%d unplayed)", unplayed(L));
        CHECK(stats(L).live_bytes > lb0, "one more track's nodes (%llu > %llu)", (unsigned long long)stats(L).live_bytes, (unsigned long long)lb0);
        // while playing a mask never narrows: the edit undone keeps track newT's nodes
        const uint64_t lb1 = stats(L).live_bytes;
        CHECK(publish(L, s4, 3) == 0 && liveMasksSong(L, ms, std::make_shared<const std::string>(s4)) == 0 && ms.cur[1] == (bit(1) | bit(newT)) && stats(L).live_bytes == lb1, "playing: no narrowing");
        // stopped: the next publish narrows it
        thunder_live_stop(L, THUNDER_LIVE_NOW); run(L, fr, (int64_t)SR * 3);
        CHECK(stats(L).state == THUNDER_LIVE_STATE_IDLE, "idle");
        CHECK(publish(L, s4, 4) == 0 && liveMasksSong(L, ms, std::make_shared<const std::string>(s4)) == 0 && ms.cur[1] == bit(1), "stopped: narrowed again (%llx)", (unsigned long long)ms.cur[1]);
        run(L, fr, 128 * 4); CHECK(stats(L).live_bytes == lb0, "the nodes as before the edit (%llu, %llu)", (unsigned long long)stats(L).live_bytes, (unsigned long long)lb0);
        // a PHRASE play of phrase 1 (acid) on track 9: liveMasksPlay adds track 9 to pad 1 before the play
        const int before = unplayed(L);
        CHECK(liveMasksPlay(L, ms, THUNDER_LIVE_MODE_PHRASE, 9, -1, 1) == 0 && ms.cur[1] == (bit(1) | bit(9)), "a phrase play on track 9 widens pad 1 (%llx)", (unsigned long long)ms.cur[1]);
        CHECK(play(L, THUNDER_LIVE_NOW, THUNDER_LIVE_MODE_PHRASE, 9, 1) == 0, "phrase play"); run(L, fr, (int64_t)SR * 2);
        CHECK(unplayed(L) == before && stats(L).notes_live_played > 0, "the phrase play's notes are heard (%d unplayed)", unplayed(L) - before);
        thunder_live_stop(L, THUNDER_LIVE_NOW); run(L, fr, (int64_t)SR * 2);
        CHECK(liveMasksPlay(L, ms, THUNDER_LIVE_MODE_SONG, 0, -1, -1) == 0 && ms.cur[1] == bit(1), "a song play after it: the song's tracks again (stopped: narrowed)");
      } else {
        CHECK(unplayed(L) > 0, "not widened: the new track's notes are dropped and counted (%d)", unplayed(L));
        // the same phrase play WITHOUT liveMasksPlay: its notes are dropped (track 9 has no node)
        thunder_live_stop(L, THUNDER_LIVE_NOW); run(L, fr, (int64_t)SR * 2); const int before = unplayed(L);
        play(L, THUNDER_LIVE_NOW, THUNDER_LIVE_MODE_PHRASE, 9, 1); run(L, fr, (int64_t)SR * 2);
        CHECK(unplayed(L) > before, "a phrase play on an unmasked track without liveMasksPlay: dropped and counted");
      }
      thunder_live_destroy(L);
    }
    double e = 0; for (size_t i = 0; i < heard.size() && i < dropped.size(); i++) e += std::fabs((double)heard[i] - dropped[i]);
    CHECK(e > 1, "the widened run differs from the dropped one (the new track sounds) (%g)", e);
  }

  // ---- (6) thunder_live_pad_live_masks
  { thunder_live* L = make((uint64_t)8 << 20);   // 8 MiB: a vox pad on one track fits, on all 33 it does not
    thunder_render_live_params p; std::memset(&p, 0, sizeof p); p.size = sizeof p; p.track_mask = NONE | 1;
    CHECK(thunder_live_pad_live(L, 0, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)kVox, std::strlen(kVox), &p) == THUNDER_LIVE_E_ARG, "NO_TRACKS with a track bit: E_ARG");
    p.track_mask = NONE; CHECK(thunder_live_pad_live(L, 0, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)kVox, std::strlen(kVox), &p) == 0 && stats(L).live_bytes < 4096, "NO_TRACKS: accepted, no node");
    uint64_t m[THUNDER_LIVE_PADS] = {}; m[0] = 1;
    CHECK(thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS) == 0, "widen to track 0"); const uint64_t one = stats(L).live_bytes; CHECK(one > 200000, "one track's nodes (%llu)", (unsigned long long)one);
    CHECK(thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS) == 0 && stats(L).live_bytes == one, "unchanged: nothing rebuilt");
    m[5] = 0xFF; CHECK(thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS) == 0 && stats(L).live_bytes == one, "a pad with no live engine ignores its entry");
    m[0] = 0; CHECK(thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS) == THUNDER_LIVE_E_LIMIT && stats(L).live_bytes == one, "all 33 tracks over the budget: E_LIMIT, nothing changed");
    m[0] = bit(40); CHECK(thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS) == THUNDER_LIVE_E_ARG, "bit 40: E_ARG");
    m[0] = NONE | 2; CHECK(thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS) == THUNDER_LIVE_E_ARG, "NO_TRACKS with a track: E_ARG");
    CHECK(thunder_live_pad_live_masks(L, nullptr, 1) == THUNDER_LIVE_E_ARG && thunder_live_pad_live_masks(L, m, THUNDER_LIVE_PADS + 1) == THUNDER_LIVE_E_ARG && thunder_live_pad_live_masks(L, nullptr, 0) == 0, "n / null");
    m[0] = 1; p.track_mask = 1; CHECK(thunder_live_pad_live(L, 0, THUNDER_RENDER_LIVE_VOX, (const uint8_t*)kVox, std::strlen(kVox), &p) == 0 && stats(L).live_bytes == one, "pad_live again with its mask: unchanged");
    thunder_live_destroy(L); }

  // ---- (7) no allocation on the audio path
#ifdef ALLOC_AUDIT
  { std::vector<std::vector<Row>> phB = ph4; phB.push_back(notes(52, 1)); const std::string s5 = songOf(phB, pads4);
    thunder_live* L = make((uint64_t)1 << 31); LiveMaskState ms; std::vector<int> ref;
    CHECK(load(L, s4, kit4, &ms, &ref) == 0, "load");
    int64_t fr = 0; play(L, 0); run(L, fr, (int64_t)SR / 2);   // warm-up (first adoption, the voices' first notes)
    g_cnt = 0; g_have = false;
    run(L, fr, (int64_t)SR, nullptr, true);                     // masked pads playing
    publish(L, s5, 2); run(L, fr, (int64_t)SR, nullptr, true);  // notes for a track outside pad 1's mask: dropped and counted
    const int dropped = unplayed(L);
    liveMasksSong(L, ms, std::make_shared<const std::string>(s5)); run(L, fr, (int64_t)SR * 2, nullptr, true);   // the widened pool adopted while playing
    std::printf("live_pad_masks: %lu allocator calls on the audio path (%d notes dropped, then the widened pool adopted)%s%s\n", g_cnt, dropped, g_have ? ", first: " : "", g_have ? g_first : "");
    CHECK(dropped > 0 && g_cnt == 0, "no allocation on the audio path (%lu)", g_cnt);
    thunder_live_destroy(L); }
#else
  std::printf("live_pad_masks: the allocation part is skipped (needs glibc without a sanitizer)\n");
#endif

  std::printf("live_pad_masks: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
