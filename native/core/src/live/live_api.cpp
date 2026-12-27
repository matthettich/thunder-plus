// THE LIVE HOST'S C API (U37 P5): every function of include/thunder/live.h as a thin extern "C" wrapper over thunder::LiveHost (live_host.h). The contract is the header's; this file only
//   - turns a handle into a LiveHost (a NULL handle is E_ARG, a DEAD handle is E_STATE: see `dead` below),
//   - applies the ABI rule of the structs that cross the API (`size` first: a field the caller's struct does not reach keeps its default, a field past the end of ours must be zero),
//   - checks what LiveHost does not (a size above a limit, a pointer with a size, the flags a handle was made with),
//   - and keeps every exception inside: a std::bad_alloc is E_MEMORY (the call changed nothing: LiveHost's methods catch their own allocations and leave the host as it was), anything else
//     is E_INTERNAL and kills the handle (live.h, E_INTERNAL: only destroy, the getters and thunder_live_alloc / free work from then on).
// BUILT WITH EXCEPTIONS (core/CMakeLists.txt, like live_host.cpp and render_api.cpp). Built WITHOUT them (the wasm build) the try / catch below compile away (TL_TRY, TL_CATCH_*): an allocation failure
// in the parser is then not caught (live.h, OUT OF MEMORY).
// THREADS: nothing here takes a lock. thunder_live_process is the AUDIO function and goes straight to LiveHost::process after two loads; it allocates nothing, throws nothing (rt_harness pass 4 polices it).
#include "thunder/live.h"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>

#include "live/live_host.h"

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || (defined(_MSC_VER) && defined(_CPPUNWIND))
#define TL_TRY try
#define TL_CATCH_BADALLOC(...) catch (const std::bad_alloc&) { __VA_ARGS__ }
#define TL_CATCH_ALL(...) catch (...) { __VA_ARGS__ }
#else
#define TL_TRY
#define TL_CATCH_BADALLOC(...)
#define TL_CATCH_ALL(...)
#endif

using thunder::LiveHost;

struct thunder_live {
  LiveHost* h = nullptr;
  std::atomic<int> dead{0};   // 1: a CONTROL call met an exception that is not an allocation failure: every call but destroy, the getters, poll and alloc / free answers E_STATE
  uint32_t flags = 0;         // the create flags (dump_step needs F_DUMP_STEPS and must tell a bad argument from a missing part)
  int maxBlock = 128;         // the process call's limit (a dead handle still zeroes the outputs it was given)
};

namespace {

// The ABI rule for a struct the caller made: `size` is its first member. Copies what both have, leaves the rest zero (= default); a caller newer than this build must have zeroed what we do not know.
// Returns 0, or THUNDER_LIVE_E_ARG for a size below 4 or a nonzero byte past our struct. `dst` is zero-filled first and its `size` set to ours.
int abiCopyIn(const void* src, void* dst, size_t dstSize) {
  uint32_t sz = 0; std::memcpy(&sz, src, sizeof sz);
  std::memset(dst, 0, dstSize);
  if (sz < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  const size_t n = sz < dstSize ? (size_t)sz : dstSize;
  std::memcpy(dst, src, n);
  if (sz > dstSize) { const unsigned char* t = static_cast<const unsigned char*>(src); for (size_t i = dstSize; i < sz; i++) if (t[i]) return THUNDER_LIVE_E_ARG; }
  const uint32_t mine = (uint32_t)dstSize; std::memcpy(dst, &mine, sizeof mine);
  return THUNDER_LIVE_OK;
}

// One CONTROL call: handle checks, then `f(host)` with the exceptions kept in. (A lambda per call: it inlines to the same code a hand-written try block gives.)
template <class F> int ctl(thunder_live* L, F f) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (L->dead.load(std::memory_order_relaxed)) return THUNDER_LIVE_E_STATE;
  TL_TRY { return f(*L->h); }
  TL_CATCH_BADALLOC(return THUNDER_LIVE_E_MEMORY;)
  TL_CATCH_ALL(L->dead.store(1, std::memory_order_relaxed); return THUNDER_LIVE_E_INTERNAL;)
}

}  // namespace

extern "C" {

// ---- 1. LIFE -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

uint32_t thunder_live_abi(void) { return THUNDER_LIVE_ABI; }

uint32_t thunder_live_caps(void) {
  // What THIS build has. n1/live-swap: CAP_LIVE_SWAP is set (a live pool is swapped DURING a play: the old pool's sounding notes ring out as a tail). CAP_SF: n1/live-soundfont (LiveHost::fontAdd .. padSfClear).
  // CAP_ENGINES: bass, vox, acid, mach (n1/live-engines-host: LiveHost::padLive).
  uint32_t c = THUNDER_LIVE_CAP_MASTER_SWAP | THUNDER_LIVE_CAP_TAKE | THUNDER_LIVE_CAP_CHAINS;   // LiveHost::masterConfig (P3), PadsHost::setPadTake (P2), ChainsHost live (C2: F_CHAINS, chain_edit)
  c |= THUNDER_LIVE_CAP_FXVALUES;   // PP
  c |= THUNDER_LIVE_CAP_RESAMPLE;   // C4: Resample takes (live.h 6c)
  c |= THUNDER_LIVE_CAP_FX_SC;      // n1/fx-sidechain-sources: track / master effect Sources (FxBank::sources)
  c |= THUNDER_LIVE_CAP_ENGINES;    // live engines (bits 5..8: bass, vox, acid, mach)
  c |= THUNDER_LIVE_CAP_LIVE_SWAP; // n1/live-swap: thunder_live_pad_live during a play is heard on the next note
  c |= THUNDER_LIVE_CAP_SF;         // SoundFont pads (n1/live-soundfont): font_add / font_remove / pad_sf / pad_sf_clear, in every build (the decoder is part of the core)
#ifdef THUNDER_HAVE_TFX
  c |= THUNDER_LIVE_CAP_EFFECTS;
#endif
  c |= THUNDER_LIVE_CAP_METERS2;   /* M1 */
  c |= THUNDER_LIVE_CAP_NOTES;     /* N1 */
  c |= THUNDER_LIVE_CAP_METRO;     /* NC */
  c |= THUNDER_LIVE_CAP_FXHOLD;    /* ML */
  c |= THUNDER_LIVE_CAP_FXSTATE;   /* ML-3d */
  c |= THUNDER_LIVE_CAP_COUNT_IN;  /* REC-NATIVE */
  c |= THUNDER_LIVE_CAP_CHAINS_TEL;   /* n1/chains-readouts: chains telemetry (live.h section 11) */
  c |= THUNDER_LIVE_CAP_PADSET;    /* per-pad live update (the shells' pad.set) */
  c |= THUNDER_LIVE_CAP_LOWLAT;    /* low latency (live pads) */
  c |= THUNDER_LIVE_CAP_CLOCK_FOLLOW;   /* n1/clock-follow: thunder_live_clock_* (LiveHost::clockBlock / clockService) */
  c |= THUNDER_LIVE_CAP_LXP;       /* live transpose (n1/live-lxp: LiveHost::lxp, Seq::setLx) */
  c |= THUNDER_LIVE_CAP_CHAINS_SC; /* C3: chains sidechain taps and sends (ChainsHost + Mixer::setTaps) */
  c |= THUNDER_LIVE_CAP_NOTE_ON;   /* n1/note-on: hand-played notes */
  c |= THUNDER_LIVE_CAP_SCOPE;     /* n1/spectrum-tap: the master's mono samples (LiveHost::scopeTap) */
  c |= THUNDER_LIVE_CAP_STRETCH;   /* n1/live-stretch: synced stretch (sync 2 / 3, sx) */
  c |= THUNDER_LIVE_CAP_WAVESL;    /* n1/waves-live: …waves live (LiveHost::padLive kind 6) */
  c |= THUNDER_LIVE_CAP_WAVES_EDIT;   /* n1/waves-live-edits: thunder_live_waves_edit (LiveHost::wavesEdit) */
  c |= THUNDER_LIVE_CAP_LINK_FOLLOW;  /* n1/link-engine: thunder_live_link_* (LiveHost::linkBlock / linkStart / linkService). Bit 31: the caps word is full; next caps go in thunder_live_caps2 */
#ifdef THUNDER_HAVE_PUMP
  c |= THUNDER_LIVE_CAP_PSYN;      /* step C: the pump synths' live twins (LiveHost::padLive kind 5) */
#endif
  return c;
}

// n1/caps2: the second caps word (live.h CAPS2).
uint32_t thunder_live_caps2(void) {
  uint32_t c = 0;
  c |= THUNDER_LIVE_CAP2_DRY;         /* bit 6, N1: thunder_live_note_on_dry */
  c |= THUNDER_LIVE_CAP2_DRY_LIVE;    /* bit 7, N3: thunder_live_dry_pad_live */
  c |= THUNDER_LIVE_CAP2_PLAYER;      /* bit 8, N4: thunder_live_player_play */
  c |= THUNDER_LIVE_CAP2_FONT_MAKE;   /* bit 9, N5: thunder_live_font_make / _take */
  c |= THUNDER_LIVE_CAP2_DRY_SF;      /* bit 10, N5: THUNDER_LIVE_DRY_FONT */
  c |= THUNDER_LIVE_CAP2_NOTE_CHOP;   /* bit 0, n1/note-on-chop: thunder_live_note_on_x (LiveHost::noteOn with a LiveNoteX) */
  c |= THUNDER_LIVE_CAP2_LIVE_PAD;    /* bit 1, n1/live-pad-note-on: thunder_live_live_ready (LiveHost::liveReady) */
  c |= THUNDER_LIVE_CAP2_RENDER;      /* bit 2, n1/native-render: thunder_live_render_snap_* (LiveHost::renderSnap, render_from_snap) */
  c |= THUNDER_LIVE_CAP2_RENDER_SEED; /* bit 3, n1/render-seed: render.start seed (thunder_render_opts.has_seed / seed) */
  c |= THUNDER_LIVE_CAP2_LAYERS;      /* bit 4: thunder_live_pad_layers_set / _take / thunder_live_pad_layer (LiveHost::padLayers / padLayer) */
  c |= THUNDER_LIVE_CAP2_STEM;        /* bit 5: the STEM track effect (fx/stemcore.h, FxHost kind 104) */
  return c;
}

thunder_live* thunder_live_create(const thunder_live_opts* opts, char* err, size_t err_cap) {
  if (err && err_cap) err[0] = 0;
  auto say = [&](const char* m) -> thunder_live* { if (err && err_cap) std::snprintf(err, err_cap, "%s", m); return nullptr; };
  thunder_live_opts o; std::memset(&o, 0, sizeof o); o.size = (uint32_t)sizeof o;
  if (opts && abiCopyIn(opts, &o, sizeof o) != 0) return say("opts: size is below 4 or a field this build does not know is not zero");
  thunder_live* L = new (std::nothrow) thunder_live();
  if (!L) return say("out of memory");
  TL_TRY {
    L->h = LiveHost::create(o, err, err_cap);   // it writes `err` on its own failures
  }
  TL_CATCH_ALL(L->h = nullptr; if (err && err_cap) std::snprintf(err, err_cap, "%s", "out of memory");)
  if (!L->h) { delete L; return nullptr; }
  L->flags = o.flags; L->maxBlock = o.max_block == 0 ? THUNDER_LIVE_QUANTUM : o.max_block;
  return L;
}

void thunder_live_destroy(thunder_live* L) {
  if (!L) return;
  delete L->h; L->h = nullptr;
  delete L;
}

int thunder_live_process(thunder_live* L, float* out_l, float* out_r, int frames, int64_t frame0, int64_t wall_ns) {
  if (!L) return THUNDER_LIVE_E_ARG;   // (nothing is known of the buffers' size: they are not written)
  if (L->dead.load(std::memory_order_relaxed)) {   // silence: the outputs are always written
    if (out_l && out_r && frames > 0 && frames <= L->maxBlock && !(out_l < out_r + frames && out_r < out_l + frames)) { std::memset(out_l, 0, (size_t)frames * sizeof(float)); std::memset(out_r, 0, (size_t)frames * sizeof(float)); }
    return THUNDER_LIVE_E_STATE;
  }
  return L->h->process(out_l, out_r, frames, frame0, wall_ns);
}

int thunder_live_stats_get(const thunder_live* L, thunder_live_stats* out) {
  if (!L || !out || out->size < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  return L->h->statsGet(out) ? THUNDER_LIVE_OK : THUNDER_LIVE_E_ARG;
}

int thunder_live_engine_offset(const thunder_live* L, int64_t* out) {
  if (!L || !out) return THUNDER_LIVE_E_ARG;
  *out = L->h->engineOffset();
  return THUNDER_LIVE_OK;
}

float* thunder_live_alloc(int64_t nfloats) {
  // `new float[]`, because the block is handed to PadsHost::setPadTake and freed there with delete[] (pads_snap.cpp freeBuf): U37-P0-NOTES.md, "P5 work list". Alignment: that of operator new[] (16 bytes on glibc, bionic 64-bit,
  // macOS, MSVC x64 and wasi-libc; nothing in the core needs more than alignof(float): live.h says so).
  if (nfloats <= 0 || nfloats > ((int64_t)1 << 30)) return nullptr;
  return new (std::nothrow) float[(size_t)nfloats];
}
void thunder_live_free(float* block) { delete[] block; }

// ---- 2. SONG -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_song_publish(thunder_live* L, const uint8_t* song, size_t song_bytes, const uint8_t* vars, size_t vars_bytes, int64_t rev, char* err, size_t err_cap) {
  if (err && err_cap) err[0] = 0;
  return ctl(L, [&](LiveHost& h) { return h.songPublish(song, song_bytes, vars, vars_bytes, rev, err, err_cap); });
}

// ---- 3. PADS -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_pad_set(thunder_live* L, int pad, const float* l, const float* r, int64_t frames, double rate) { return ctl(L, [&](LiveHost& h) { return h.padSet(pad, l, r, frames, rate); }); }
int thunder_live_pad_take(thunder_live* L, int pad, float* block, int stereo, int64_t frames, double rate) {
  return ctl(L, [&](LiveHost& h) { return (stereo != 0 && stereo != 1) ? THUNDER_LIVE_E_ARG : h.padTake(pad, block, stereo == 1, frames, rate); });
}
int thunder_live_pad_layers_set(thunder_live* L, int pad, const thunder_live_layers* d) { return ctl(L, [&](LiveHost& h) { return h.padLayers(pad, d, nullptr, nullptr, false); }); }
int thunder_live_pad_layers_take(thunder_live* L, int pad, const thunder_live_layers* d, thunder_live_release_fn release, void* user) { return ctl(L, [&](LiveHost& h) { return h.padLayers(pad, d, release, user, true); }); }
int thunder_live_pad_layer(thunder_live* L, int pad, int layer, double gain, double low_cut_hz, double high_cut_hz, double ramp_ms) { return ctl(L, [&](LiveHost& h) { return h.padLayer(pad, layer, gain, low_cut_hz, high_cut_hz, ramp_ms); }); }
int thunder_live_pad_kit(thunder_live* L, int pad, int choke, int syn, double rel) { return ctl(L, [&](LiveHost& h) { return h.padKit(pad, choke, syn, rel); }); }
int thunder_live_pad_route(thunder_live* L, int pad, int route) { return ctl(L, [&](LiveHost& h) { return h.padRoute(pad, route); }); }
int thunder_live_var_set(thunder_live* L, int ii, int kind, int num, int pad, const float* l, int64_t frames, double rate) { return ctl(L, [&](LiveHost& h) { return h.varSet(ii, kind, num, pad, l, frames, rate); }); }
int thunder_live_pad_chop(thunder_live* L, int pad, double loop_secs) { return ctl(L, [&](LiveHost& h) { return h.padChop(pad, loop_secs); }); }
int thunder_live_pad_hits(thunder_live* L, int pad, int n_slices, const double* pts, int count) { return ctl(L, [&](LiveHost& h) { return h.padHits(pad, n_slices, pts, count); }); }
// SoundFonts (n1/live-soundfont, CAP_SF) and live-engine pads (CAP_ENGINES): LiveHost::fontAdd .. padSfClear, padLive / padLiveClear. The two `_clear` calls answer 0 for a pad in range that has nothing
// to clear, E_ARG for a bad pad.
int thunder_live_font_add(thunder_live* L, const uint8_t* bytes, size_t n) { return ctl(L, [&](LiveHost& h) { return h.fontAdd(bytes, n); }); }
struct thunder_live_font { std::shared_ptr<thunder::LiveFont> f; };   // N5: owned by the caller until font_take
int thunder_live_font_make(const uint8_t* bytes, size_t n, uint64_t room, thunder_live_font** out, uint64_t* held) {
  if (held) *held = 0;
  if (!out) return THUNDER_LIVE_E_ARG;
  *out = nullptr;
  try {
    std::unique_ptr<thunder_live_font> h(new thunder_live_font());
    const int rc = LiveHost::fontMake(bytes, n, room, &h->f); if (rc != THUNDER_LIVE_OK) return rc;
    if (held) *held = h->f->held;
    *out = h.release(); return THUNDER_LIVE_OK;
  } catch (const std::bad_alloc&) { return THUNDER_LIVE_E_MEMORY; } catch (...) { return THUNDER_LIVE_E_INTERNAL; }
}
int thunder_live_font_take(thunder_live* L, thunder_live_font* f) {
  if (!f) return THUNDER_LIVE_E_ARG;
  const int id = ctl(L, [&](LiveHost& h) { return h.fontTake(f->f); });
  if (id >= 0) delete f;
  return id;
}
void thunder_live_font_free(thunder_live_font* f) { delete f; }
int thunder_live_font_remove(thunder_live* L, int font_id) { return ctl(L, [&](LiveHost& h) { return h.fontRemove(font_id); }); }
int thunder_live_pad_sf(thunder_live* L, int pad, int font_id, int bank, int prog, const thunder_render_sf_params* params, const uint8_t* keys, size_t nkeys) {
  return ctl(L, [&](LiveHost& h) { return h.padSf(pad, font_id, bank, prog, params, keys, nkeys); });
}
int thunder_live_pad_sf_clear(thunder_live* L, int pad) { return ctl(L, [&](LiveHost& h) { return h.padSfClear(pad); }); }
int thunder_live_pad_live(thunder_live* L, int pad, int kind, const uint8_t* voice_json, size_t n, const thunder_render_live_params* params) { return ctl(L, [&](LiveHost& h) { return h.padLive(pad, kind, voice_json, n, params); }); }
int thunder_live_pad_live_clear(thunder_live* L, int pad) { return ctl(L, [&](LiveHost& h) { return h.padLiveClear(pad); }); }
int thunder_live_pad_live_masks(thunder_live* L, const uint64_t* masks, int n) { return ctl(L, [&](LiveHost& h) { return h.padLiveMasks(masks, n); }); }   // n1/live-pad-masks
int thunder_live_pads_publish(thunder_live* L) { return ctl(L, [&](LiveHost& h) { return h.padsPublish(); }); }
int thunder_live_collect(thunder_live* L) { return ctl(L, [&](LiveHost& h) { return h.collect(); }); }

// ---- 4. TRANSPORT ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_play(thunder_live* L, const thunder_live_play_opts* o) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (!o) return THUNDER_LIVE_E_ARG;
  thunder_live_play_opts p;
  uint32_t callerSize = 0; std::memcpy(&callerSize, o, sizeof callerSize);
  if (abiCopyIn(o, &p, sizeof p) != 0) return THUNDER_LIVE_E_ARG;
  if (callerSize < offsetof(thunder_live_play_opts, t0) + sizeof(int64_t)) p.t0 = THUNDER_LIVE_NOW;   // live.h ABI: a struct too short to hold t0 gets the default, which is NOW, not frame 0
  return ctl(L, [&](LiveHost& h) { return h.play(p); });
}
int thunder_live_stop(thunder_live* L, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.stop(at); }); }
int thunder_live_hold(thunder_live* L, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.hold(at); }); }
int thunder_live_loop(thunder_live* L, int has, int y0, int y1, int64_t at) { return ctl(L, [&](LiveHost& h) { return (has != 0 && has != 1) ? THUNDER_LIVE_E_ARG : h.loop(has == 1, y0, y1, at); }); }
int thunder_live_bpm(thunder_live* L, double bpm, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.bpm(bpm, at); }); }
int thunder_live_lead(thunder_live* L, double seconds, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.lead(seconds, at); }); }
int thunder_live_perf(thunder_live* L, int what, int index, double v, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.perf(what, index, v, at); }); }
int thunder_live_lxp(thunder_live* L, int semitones) { return ctl(L, [&](LiveHost& h) { return h.lxp(semitones); }); }
int thunder_live_note_on(thunder_live* L, int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.noteOn(track, pad, note, vel, pan, col, flags, at); }); }
int thunder_live_note_on_dry(thunder_live* L, const thunder_live_dry_note* n) { return ctl(L, [&](LiveHost& h) { return h.noteOnDry(n); }); }
int thunder_live_dry_pad_live(thunder_live* L, int pad, int kind, const uint8_t* voice_json, size_t n, double bpm) { return ctl(L, [&](LiveHost& h) { return h.dryPadLive(pad, kind, voice_json, n, bpm); }); }
int thunder_live_player_open(thunder_live* L, int clip, int ch, int64_t frames, double rate) { return ctl(L, [&](LiveHost& h) { return h.playerOpen(clip, ch, frames, rate); }); }
int thunder_live_player_data(thunder_live* L, int clip, int64_t off, const void* l, const void* r, int64_t n) { return ctl(L, [&](LiveHost& h) { return h.playerData(clip, off, l, r, n); }); }
int thunder_live_player_close(thunder_live* L, int clip) { return ctl(L, [&](LiveHost& h) { return h.playerClose(clip); }); }
int thunder_live_player_play(thunder_live* L, const thunder_live_player_note* n) { return ctl(L, [&](LiveHost& h) { return h.playerPlay(n); }); }
int thunder_live_player_stop(thunder_live* L, uint32_t voices, double fade, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.playerStop(voices, fade, at); }); }
int thunder_live_dry_pad_clear(thunder_live* L, int pad) { return ctl(L, [&](LiveHost& h) { return h.dryPadClear(pad); }); }
int thunder_live_dry_pads(thunder_live* L, int32_t* pads, int cap) { return ctl(L, [&](LiveHost& h) { return h.dryPads(pads, cap); }); }
int thunder_live_note_off_dry(thunder_live* L, uint32_t voices, int cut, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.noteOffDry(voices, cut, at); }); }
int thunder_live_note_on_x(thunder_live* L, int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at, const thunder_live_note_x* x) { return ctl(L, [&](LiveHost& h) { return h.noteOnX(track, pad, note, vel, pan, col, flags, at, x); }); }
int thunder_live_live_ready(thunder_live* L, uint64_t* masks, int n, uint32_t* gen) { return ctl(L, [&](LiveHost& h) { return h.liveReady(masks, n, gen); }); }
int thunder_live_note_off(thunder_live* L, int track, int col_mask, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.noteOff(track, col_mask, at); }); }
int thunder_live_stop_track(thunder_live* L, int track, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.stopTrack(track, at); }); }

// ---- 5. MIXER ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_mix_set(thunder_live* L, int track, int key, double value, double ramp, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.mixSet(track, key, value, ramp, at); }); }
int thunder_live_pdc_set(thunder_live* L, int mode) { return ctl(L, [&](LiveHost& h) { return h.pdcSet(mode); }); }
int thunder_live_low_latency(thunder_live* L, int on) { return ctl(L, [&](LiveHost& h) { return h.lowLatency(on); }); }
int thunder_live_idle_fade(thunder_live* L, int seconds) { return ctl(L, [&](LiveHost& h) { return h.idleFade(seconds); }); }

// ---- 6. EFFECTS AND MASTER ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// A JSON text above 4 MiB (THUNDER_LIVE_MAX_VARS_BYTES, the vars' limit) is E_LIMIT before it is parsed: a slot list or a master chain object is a few KB (live.h).

int thunder_live_fx_plan(thunder_live* L, int track, const uint8_t* slots_json, size_t n, double bpm) {
  return ctl(L, [&](LiveHost& h) { return n > (size_t)THUNDER_LIVE_MAX_VARS_BYTES ? THUNDER_LIVE_E_LIMIT : h.fxPlan(track, slots_json, n, bpm); });
}
int thunder_live_fx_commit(thunder_live* L, int track, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.fxCommit(track, at); }); }
int thunder_live_fx_param(thunder_live* L, int track, int slot, const double* p12, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.fxParam(track, slot, p12, at); }); }
int thunder_live_fx_values(thunder_live* L, int track, int slot, int kind, const double* v, int n, int64_t at) { return ctl(L, [&](LiveHost& h) { return h.fxValues(track, slot, kind, v, n, at); }); }   // PP
int thunder_live_master_config(thunder_live* L, const uint8_t* mst_json, size_t n, int safety) {
  return ctl(L, [&](LiveHost& h) {
    if (n > (size_t)THUNDER_LIVE_MAX_VARS_BYTES) return (int)THUNDER_LIVE_E_LIMIT;
    if (n > 0 && !mst_json) return (int)THUNDER_LIVE_E_ARG;
    if (safety != 0 && safety != 1) return (int)THUNDER_LIVE_E_ARG;
    return h.masterConfig(mst_json, n, safety == 1);
  });
}

// ---- 6b. CHAINS (C2) ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_chain_edit(thunder_live* L, const uint8_t* ops_json, size_t n, int64_t at) {
  return ctl(L, [&](LiveHost& h) { return h.chainEdit(ops_json, n, at); });   // (LiveHost judges, in the header's order: E_STATE, `at`, the size, NULL, the ops)
}

int thunder_live_waves_edit(thunder_live* L, const uint8_t* ed_json, size_t n, const uint8_t* doc_json, size_t dn) {   // n1/waves-live-edits
  return ctl(L, [&](LiveHost& h) { return h.wavesEdit(ed_json, n, doc_json, dn); });
}

// ---- 7. MIDI -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

thunder_midi* thunder_live_midi(thunder_live* L) { return L ? L->h->midi() : nullptr; }
int64_t thunder_live_midi_drain(thunder_live* L, thunder_midi_msg* out, int64_t cap) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (L->dead.load(std::memory_order_relaxed)) return THUNDER_LIVE_E_STATE;
  if (!L->h->midi()) return THUNDER_LIVE_E_STATE;
  if (!out || cap < 0) return THUNDER_LIVE_E_ARG;
  return L->h->midiDrain(out, cap);   // (CONSUMER: no allocation, no exception)
}
int thunder_live_midi_lead(thunder_live* L, double seconds) { return ctl(L, [&](LiveHost& h) { return h.midiLead(seconds); }); }

// ---- 8. EVENTS TO THE HOST ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------

void thunder_live_host_stats(thunder_live* L, int out_latency_frames, int underruns) { if (L) L->h->hostStats(out_latency_frames, underruns); }
int thunder_live_poll(thunder_live* L, void* buf, int cap) {
  if (!L || !buf || cap < 0) return THUNDER_LIVE_E_ARG;
  return L->h->poll(buf, cap);   // (CONSUMER: allocates nothing; it still works on a dead handle, so that the records posted before the failure can be read)
}
/* ML */ int thunder_live_fx_hold(thunder_live* L, int track, int slot, const char* fx_type, int kind, double a, double b, double c, double d) { return ctl(L, [&](LiveHost& h) { return h.fxHold(track, slot, fx_type, kind, a, b, c, d); }); }
/* ML */ int thunder_live_fx_tel_on(thunder_live* L, int track, int slot, const char* fx_type, int back, uint32_t ring_mask) { return ctl(L, [&](LiveHost& h) { return h.fxTelOn(track, slot, fx_type, back, ring_mask); }); }
/* ML */ int thunder_live_fx_tel_off(thunder_live* L, int track, int slot) { return ctl(L, [&](LiveHost& h) { return h.fxTelOff(track, slot); }); }
/* ML */ int thunder_live_fx_tel_poll(thunder_live* L, thunder_live_fx_tel* out, float* t, int t_cap, float* rings, int rings_cap) {
  if (!L) return THUNDER_LIVE_E_ARG;
  return L->h->fxTelPoll(out, t, t_cap, rings, rings_cap);   // (CONSUMER: allocates nothing, takes no lock)
}
/* n1/chains-readouts */ int thunder_live_chains_tel(thunder_live* L, int on, int track, double rate_hz) { return ctl(L, [&](LiveHost& h) { return h.chainsTel(on, track, rate_hz); }); }
/* n1/chains-readouts */ int thunder_live_chains_tel_poll(thunder_live* L, thunder_live_chtel_frame* out) {
  if (!L) return THUNDER_LIVE_E_ARG;
  return L->h->chainsTelPoll(out);   // (CONSUMER: allocates nothing, takes no lock)
}
/* ML-3d */ int thunder_live_fx_state_poll(thunder_live* L, thunder_live_fx_state* out, char* text, int text_cap) {
  if (!L) return THUNDER_LIVE_E_ARG;
  return L->h->fxStatePoll(out, text, text_cap);   // (ANY thread: the control side's mutex; never the audio thread)
}
/* C4 */ int thunder_live_resample_poll(thunder_live* L, thunder_live_resample* out, float* left, float* right, int cap_frames) {
  if (!L) return THUNDER_LIVE_E_ARG;
  return L->h->resamplePoll(out, left, right, cap_frames);   // (ANY thread: the control side's mutex; never the audio thread)
}
/* n1/spectrum-tap */ int thunder_live_scope_set(thunder_live* L, const thunder_live_scope_spec* spec) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (!spec) return THUNDER_LIVE_E_ARG;
  thunder_live_scope_spec sp;
  if (abiCopyIn(spec, &sp, sizeof sp) != 0) return THUNDER_LIVE_E_ARG;
  return ctl(L, [&](LiveHost& h) { return h.scopeSet(sp); });
}
/* n1/track-analysers */ int thunder_live_track_scope_set(thunder_live* L, const thunder_live_tscope_spec* spec) {
  if (!L || !spec) return THUNDER_LIVE_E_ARG;
  thunder_live_tscope_spec sp;
  if (abiCopyIn(spec, &sp, sizeof sp) != 0) return THUNDER_LIVE_E_ARG;
  return ctl(L, [&](LiveHost& h) { return h.trackScopeSet(sp); });
}
/* n1/track-analysers */ int thunder_live_track_scope_poll(thunder_live* L, thunder_live_tscope* out, float* mono, int cap) {
  if (!L) return THUNDER_LIVE_E_ARG;
  return L->h->trackScopePoll(out, mono, cap);   // (CONSUMER: allocates nothing, takes no lock)
}
/* n1/spectrum-tap */ int thunder_live_scope_poll(thunder_live* L, thunder_live_scope* out, float* mono, int cap) {
  if (!L) return THUNDER_LIVE_E_ARG;
  return L->h->scopePoll(out, mono, cap);   // (CONSUMER: allocates nothing, takes no lock)
}
int thunder_live_meters_want(thunder_live* L, double rate_hz) { return ctl(L, [&](LiveHost& h) { return h.meters(rate_hz); }); }
/* M1 */ int thunder_live_meters_set(thunder_live* L, const thunder_live_meters_spec* spec) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (!spec) return THUNDER_LIVE_E_ARG;
  thunder_live_meters_spec sp;
  if (abiCopyIn(spec, &sp, sizeof sp) != 0) return THUNDER_LIVE_E_ARG;
  return ctl(L, [&](LiveHost& h) { return h.metersSet(sp); });
}
/* NC */ int thunder_live_metro(thunder_live* L, const thunder_live_metro_spec* spec) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (!spec) return THUNDER_LIVE_E_ARG;
  thunder_live_metro_spec sp;
  if (abiCopyIn(spec, &sp, sizeof sp) != 0) return THUNDER_LIVE_E_ARG;
  return ctl(L, [&](LiveHost& h) { return h.metro(sp); });
}
/* M1: the page's type string of a core effect type id: the table the plan reader uses, reversed (fx_key_of for the wasm / JS-core effects, "p" + the pump name, the MODFX key). */
const char* thunder_fx_type_name(int type_id) {
  using namespace thunder;
  if (fx_is_pump(type_id)) {
    struct Names { char n[kPumpTypes][16]; Names() { for (int pt = 0; pt < kPumpTypes; pt++) { const char* k = fx_pump_key(pt); std::snprintf(n[pt], sizeof n[pt], "p%s", k ? k : ""); } } };
    static const Names names;   // the page's pump type is "p" + the pump name (FxHost::entryFromSlot); built once (thread-safe static), on the first call: not for the audio thread
    return names.n[type_id - kPumpT0];
  }
  if (fx_is_mod(type_id)) return fx_mod_key(type_id);
  return fx_key_of(type_id);
}

// ---- 10. MIDI CLOCK IN (n1/clock-follow) --------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_clock_enable(thunder_live* L, int on) { return ctl(L, [&](LiveHost& h) { return h.clockEnable(on != 0); }); }
int thunder_live_clock_plan(thunder_live* L, const thunder_live_play_opts* o, const thunder_live_clock_row* rows, int n) {
  if (!L) return THUNDER_LIVE_E_ARG;
  thunder_live_play_opts p;
  if (o) { uint32_t callerSize = 0; std::memcpy(&callerSize, o, sizeof callerSize); if (abiCopyIn(o, &p, sizeof p) != 0) return THUNDER_LIVE_E_ARG; if (callerSize < offsetof(thunder_live_play_opts, t0) + sizeof(int64_t)) p.t0 = THUNDER_LIVE_NOW; }
  return ctl(L, [&](LiveHost& h) { return h.clockPlan(o ? &p : nullptr, rows, n); });
}
int thunder_live_clock_in(thunder_live* L, uint64_t src, const uint8_t* bytes, int n, int64_t ns, int64_t host_frame) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (L->dead.load(std::memory_order_relaxed)) return THUNDER_LIVE_E_STATE;
  return L->h->clockIn(src, bytes, n, ns, host_frame);   // (CLOCK-IN: no allocation, no lock, no exception)
}
int thunder_live_clock_status_get(const thunder_live* L, thunder_live_clock_status* out) {
  if (!L || !out || out->size < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  return L->h->clockStatus(out);
}

// ---- 13. ABLETON LINK FOLLOW (n1/link-engine) ----------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_link_enable(thunder_live* L, int on) { return ctl(L, [&](LiveHost& h) { return h.linkEnable(on != 0); }); }
int thunder_live_link_audio(thunder_live* L, const thunder_live_link_tl* tl) {
  if (!L || !tl) return THUNDER_LIVE_E_ARG;
  if (L->dead.load(std::memory_order_relaxed)) return THUNDER_LIVE_E_STATE;
  uint32_t sz = 0; std::memcpy(&sz, tl, sizeof sz); if (sz < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  thunder_live_link_tl t; std::memset(&t, 0, sizeof t);
  if (abiCopyIn(tl, &t, sizeof t) != 0) return THUNDER_LIVE_E_ARG;
  return L->h->linkAudio(t);   // (AUDIO: no allocation, no lock, no exception)
}
int thunder_live_link_take(thunder_live* L, thunder_live_link_req* out) {
  if (!L || !out || out->size < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  if (L->dead.load(std::memory_order_relaxed)) return 0;
  return L->h->linkTake(out);
}
int thunder_live_link_status_get(const thunder_live* L, thunder_live_link_status* out) {
  if (!L || !out || out->size < sizeof(uint32_t)) return THUNDER_LIVE_E_ARG;
  return L->h->linkStatus(out);
}

// ---- 9. TEST ONLY ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

int thunder_live_dump_step(thunder_live* L, char* json, int cap) {
  if (!L) return THUNDER_LIVE_E_ARG;
  if (L->dead.load(std::memory_order_relaxed) || !(L->flags & THUNDER_LIVE_F_DUMP_STEPS)) return THUNDER_LIVE_E_STATE;
  if (!json || cap < 0) return THUNDER_LIVE_E_ARG;
  return ctl(L, [&](LiveHost& h) { return h.dumpStep(json, cap); });
}

}  // extern "C"

// ---- n1/native-render: OFFLINE RENDER FROM THE LIVE HOST (live.h; render/render_snap.h) ----------------------------------------------------------------------------------------------------------------------------
struct thunder_live_render_snap { std::shared_ptr<const thunder::LiveRenderSnap> s; std::vector<uint64_t> masks; };   // masks: empty, or THUNDER_LIVE_PADS track masks that replace the snapshot's (snap_live_masks)

extern "C" {
thunder_live_render_snap* thunder_live_render_snap_make(thunder_live* L, int* rc) {
  int dummy = 0; if (!rc) rc = &dummy;
  std::shared_ptr<thunder::LiveRenderSnap> s;
  *rc = ctl(L, [&](LiveHost& h) { return h.renderSnap(&s); });
  if (*rc != THUNDER_LIVE_OK || !s) { if (*rc == THUNDER_LIVE_OK) *rc = THUNDER_LIVE_E_INTERNAL; return nullptr; }
  thunder_live_render_snap* w = new (std::nothrow) thunder_live_render_snap();
  if (!w) { *rc = THUNDER_LIVE_E_MEMORY; return nullptr; }
  w->s = std::move(s);
  return w;
}
void thunder_live_render_snap_opts(const thunder_live_render_snap* w, thunder_render_opts* o) {
  if (!o) return;
  std::memset(o, 0, sizeof *o); o->size = (uint32_t)sizeof *o;
  if (!w || !w->s) return;
  o->sample_rate = w->s->sr;
  o->effects = (w->s->flags & THUNDER_LIVE_F_EFFECTS) ? 1 : 0;
  o->master_chain = (w->s->flags & THUNDER_LIVE_F_MASTER) ? 1 : 0;
  o->chains = (w->s->flags & THUNDER_LIVE_F_CHAINS) ? 1 : 0;
  o->page_timing = (w->s->flags & THUNDER_LIVE_F_PAGE_TIMING) ? 1 : 0;
}
thunder_render* thunder_live_render_snap_render(const thunder_live_render_snap* w, const thunder_render_opts* opts, char* err, size_t cap) {
  if (!w || !w->s) { if (err && cap) std::snprintf(err, cap, "%s", "no snapshot"); return nullptr; }
  return thunder::render_from_snap(w->s, opts, err, cap, w->masks.empty() ? nullptr : w->masks.data());
}
int thunder_live_render_snap_texts(const thunder_live_render_snap* w, const uint8_t** song, size_t* songN, const uint8_t** vars, size_t* varsN) {
  if (!w || !w->s || !w->s->song) return THUNDER_LIVE_E_ARG;
  if (song) *song = (const uint8_t*)w->s->song->data();
  if (songN) *songN = w->s->song->size();
  const bool hv = w->s->vars && !w->s->vars->empty();
  if (vars) *vars = hv ? (const uint8_t*)w->s->vars->data() : nullptr;
  if (varsN) *varsN = hv ? w->s->vars->size() : 0;
  return THUNDER_LIVE_OK;
}
int thunder_live_render_snap_live_masks(thunder_live_render_snap* w, const uint64_t* masks, int n) {
  if (!w || !w->s || !masks || n != THUNDER_LIVE_PADS) return THUNDER_LIVE_E_ARG;
  for (int p = 0; p < n; p++) if ((masks[p] >> 33) != 0 && masks[p] != THUNDER_RENDER_LIVE_NO_TRACKS) return THUNDER_LIVE_E_ARG;
  try { w->masks.assign(masks, masks + n); } catch (...) { return THUNDER_LIVE_E_MEMORY; }
  return THUNDER_LIVE_OK;
}
int64_t thunder_live_render_snap_bytes(const thunder_live_render_snap* w) { return w && w->s ? (int64_t)w->s->bytes : 0; }
void thunder_live_render_snap_free(thunder_live_render_snap* w) { delete w; }
}
