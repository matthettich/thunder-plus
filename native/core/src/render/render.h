// THE OFFLINE SONG RENDERER (N1, unit U09): the port's first whole path, sequencer -> sampler voices -> mixer, one block at a time.
// It runs the blocks as the web app's audio-thread core does (core/core-processor.js process1): at the top of each block the sequencer is
// stepped while its next step is due within LEAD (0.25 s) of the block's start, at most three steps a block, every event handed on at
// once (a note is booked at its own time, max(ev.t, the block's start): on the same sample as the web app's players book it), then the
// voices sound into the tracks' inputs and the mixer mixes. No effects, chains, mastering, live engines or SoundFonts yet: a pad plays
// the rendered buffer the host hands in (a live-engine pad its render, as the page does where the live module is not loaded).
//
// REAL-TIME RULES: the constructor allocates; block() allocates nothing, takes no lock and does no I/O (native/tests/rt_harness.cpp
// runs it under the allocation guard). The Song, the vars and the pad buffers must outlive the renderer.
#ifndef THUNDER_RENDER_RENDER_H
#define THUNDER_RENDER_RENDER_H
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "master/chain.h"
#include "meter/meter.h"
#include "mix/mix.h"
#include "mix/pdc.h"
#include "seq/seq.h"
#include "sf/sf_live.h"
#include "fx/fxbank.h"
#include "render/stretch.h"
#include "song/song.h"
#include "voice/voice.h"

struct thunder_midi;   // thunder/midi.h (the MIDI scheduler's handle): setMidi

namespace thunder {

class Players;
class ChainsHost;   // chains/chost.h

constexpr int kRenderPads = 256;       // pad slots a kit can have (a pad number is one byte)
constexpr int kRenderQuantum = 128;    // frames a song is rendered in (the web core's block), whatever the host's block
constexpr int kRenderEvents = kSeqStepEvents;   // one sequencer step's events, sized for the worst case (seq.h; more are counted: stats().seqDropped)

// Which player a pad's notes are for (the kit entry's `live` / `sf` of coreKitV()). Sampler: the rendered pad (or a variation of it). Live: a live engine
// (bass, vox, acid, mach, xeng, pump synth, waves): its player is not wired into this renderer yet, so its notes are SILENT and counted (stats().notesLive).
// SoundFont: the sf player (sf/sf_live.h, one SfPool next to the VoicePool): a pad with a prepared preset (RenderPads::sf) plays through it; a pad without one is SILENT and counted (notesSf).
enum class PadRoute : uint8_t { Sampler = 0, Live = 1, SoundFont = 2 };

// A MUT / GEN variation the host rendered (the page's `vbuf`): mono, keyed as the core's varBufs are, by instrument, kind ('g' GEN / 'm' MUT), number and pad.
struct RenderVar {
  int ii = 0; char kind = 0; int num = 0, pad = 0;
  std::vector<float> data; VoiceBuf buf;   // buf.data points into data
};

// STRETCH (n1/live-stretch): one pre-rendered stretched pad (render/stretch.h): the page's rtBuf cache entry for (pad, stKey(st)), both channels (a reversed note reads it back to
// front, as the voice reads any reversed pad: the page's reversed copy of the stretched buffer is the same samples). buf.epoch is the PadBuf that owns the samples (a live host's
// snapshot), 0 when the owner is not epoch-tracked (the offline renderer's own vectors).
constexpr int kRenderStretch = 64;     // stretched buffers a snapshot can name (the page's rtB cache holds 96 entries of any kind)
struct RenderStretch { int pad = -1; StKey key; VoiceBuf buf; };

struct RenderPads {
  VoiceBuf buf[kRenderPads];           // data == nullptr: the kit has no buffer for the pad (its notes are silent, as `kit.voices[pad]` missing)
  VoiceKit kit[kRenderPads];
  PadRoute route[kRenderPads] = {};    // Sampler unless the host says otherwise
  sf::SfPad sf[kRenderPads];           // the prepared SoundFont of a pad (font == nullptr: none): borrowed, the host (the C API) keeps the font, the preset and the PCM alive for the renderer's life
  SeqChop chop;                        // per pad: the loop length and slice points applyChop reads (seq/chop.h); the renderer hands &chop to its Seq
  std::vector<RenderVar> var;          // sorted by (ii, kind, num, pad); read-only while a renderer runs
  // STRETCH: the stretched buffers there are (a fixed array: copying a RenderPads allocates nothing for them). AUDIO-SAFE lookups: a linear scan of at most kRenderStretch entries.
  RenderStretch st[kRenderStretch]; int nSt = 0;
  // the entry for exactly this pad and key (the page's rtB.get(pad + 'f' + stKey(st))), or null
  const RenderStretch* findStretch(int pad, const StKey& k) const { for (int i = 0; i < nSt; i++) if (st[i].pad == pad && st[i].key == k) return &st[i]; return nullptr; }
  // NOT THE WEB (the page always has the exact one: it renders it on the spot): while the exact key is being rendered on the control thread, the entry of the same pad and the same
  // algorithm and settings whose tempo is nearest (ties: the first), or null. Then the length differs from the note's: the voice still starts at ofsSec and is cut at the note's cut.
  const RenderStretch* nearStretch(int pad, const StKey& k) const {
    const RenderStretch* best = nullptr; double bd = 0;
    for (int i = 0; i < nSt; i++) { if (st[i].pad != pad || !st[i].key.sameKind(k)) continue; const double d = std::fabs(st[i].key.bpm - k.bpm) + std::fabs(st[i].key.beats - k.beats); if (!best || d < bd) { best = &st[i]; bd = d; } }
    return best; }
  static bool varLess(const RenderVar& a, int ii, char kind, int num, int pad) {
    if (a.ii != ii) return a.ii < ii;
    if (a.kind != kind) return a.kind < kind;
    if (a.num != num) return a.num < num;
    return a.pad < pad; }
  RenderVar* findVar(int ii, char kind, int num, int pad) {
    size_t lo = 0, hi = var.size();
    while (lo < hi) { const size_t m = (lo + hi) / 2; if (varLess(var[m], ii, kind, num, pad)) lo = m + 1; else hi = m; }
    return lo < var.size() && var[lo].ii == ii && var[lo].kind == kind && var[lo].num == num && var[lo].pad == pad ? &var[lo] : nullptr; }
  const RenderVar* findVar(int ii, char kind, int num, int pad) const { return const_cast<RenderPads*>(this)->findVar(ii, kind, num, pad); }
  // Control thread. Adds or replaces (frames == 0 removes). `mono` is copied. Returns false when the allocation failed (throws only if exceptions are on).
  void setVar(int ii, char kind, int num, int pad, const float* mono, int frames, double sr) {
    size_t lo = 0, hi = var.size();
    while (lo < hi) { const size_t m = (lo + hi) / 2; if (varLess(var[m], ii, kind, num, pad)) lo = m + 1; else hi = m; }
    const bool have = lo < var.size() && var[lo].ii == ii && var[lo].kind == kind && var[lo].num == num && var[lo].pad == pad;
    if (frames <= 0) { if (have) var.erase(var.begin() + (std::ptrdiff_t)lo); return; }
    std::vector<float> d(mono, mono + frames);
    if (!have) { RenderVar v; v.ii = ii; v.kind = kind; v.num = num; v.pad = pad; var.insert(var.begin() + (std::ptrdiff_t)lo, std::move(v)); }
    RenderVar& v = var[lo]; v.data.swap(d); v.buf = VoiceBuf(); v.buf.data = v.data.data(); v.buf.len = frames; v.buf.sr = sr;
  }
  // The bytes the variations of pad `pad` (any instrument) hold, and dropping them (the page drops a pad's variations whenever the pad's buffer changes:
  // core/core-processor.js:337 `case 'buf'` -> varDrop(d.pad), :239). Control thread. dropVarsOfPad returns the bytes freed; it allocates nothing.
  size_t varBytesOfPad(int pad) const { size_t b = 0; for (const RenderVar& v : var) if (v.pad == pad) b += v.data.size() * sizeof(float); return b; }
  size_t dropVarsOfPad(int pad) {
    size_t b = 0, w = 0;
    for (size_t i = 0; i < var.size(); i++) { if (var[i].pad == pad) { b += var[i].data.size() * sizeof(float); continue; } if (w != i) var[w] = std::move(var[i]); w++; }
    var.erase(var.begin() + (std::ptrdiff_t)w, var.end());   // (order kept: still sorted)
    return b; }
};

struct RenderStats {
  int64_t frames = 0;
  int steps = 0, events = 0, notes = 0, notesPlayed = 0, notesNoPad = 0, notesMidiOnly = 0, notesShapedRev = 0, mixEvents = 0, beats = 0;
  // D2 / D3 routing: notesLive / notesSf: notes of a live-engine / SoundFont pad (silent: no player wired); notesVar: notes that played a MUT / GEN variation;
  // notesVarMissing: a MUT / GEN note whose variation the host did not hand in (silent); notesUnshaped: notes of a sliced / synced instrument that had a MUT / GEN / CUT / RES / DEC and played the pad as it is (varRec);
  // notesSf counts every note of a SoundFont-route pad; notesSfPlayed those that sounded through the SfPool (a prepared font, a zone for the key, a free voice; NOT counted in notesPlayed);
  // eventsIgnored: events this renderer has no route for (eng, chc, tempo, the MIDI events)
  int notesLive = 0, notesSf = 0, notesSfPlayed = 0, notesVar = 0, notesVarMissing = 0, notesUnshaped = 0, eventsIgnored = 0;
  int peakVoices = 0, peakVoiceLane = 0, peakMixLane = 0, peakStepEvents = 0;
  uint32_t voiceDropped = 0, voiceOverflow = 0, voiceAutoDropped = 0, mixAutoDropped = 0;
  uint64_t seqDropped = 0;
  // appended with the SoundFont route's review (verify-242 F6): the SfPool's own counters (voiceDropped / voiceOverflow / voiceAutoDropped are the SAMPLER pool's) and the peak of both pools' voices together
  uint32_t sfVoiceDropped = 0, sfVoiceOverflow = 0, sfVoiceAutoDropped = 0; int peakVoicesAll = 0;
  // chop (CHOP-NOTES.md): notesStretched = notes with ev.st (sync 2 / 3) played UNSTRETCHED at `rate` (no stretched buffer of that pad and kind exists: n1/live-stretch); seqChopped = notes chopped; seqChopSkipped = a sliced / synced
  // instrument's note whose pad had no chop data handed in (unchopped); seqChopNoHits = SMODE on without handed-in hits (grid used)
  int notesStretched = 0; uint64_t seqChopped = 0, seqChopSkipped = 0, seqChopNoHits = 0;
  // STRETCH (n1/live-stretch): notesStretchExact = notes with ev.st that played their own stretched buffer (as the page); notesStretchStale = played the nearest-tempo buffer of the
  // same settings while theirs was not rendered yet (live host only; see RenderPads::nearStretch). notesStretched (above) is now only the notes with NO stretched buffer at all.
  int notesStretchExact = 0, notesStretchStale = 0;
  // LIVE ROUTE (L8): notesLive stays every note of a live pad; notesLivePlayed those a live node sounded; liveNoNode: no node for the track (silent); liveLate: events that arrived inside the look-ahead (applied at the node's clock);
  // liveQueueDropped: events a full node timeline dropped; liveForcedOff: note-offs that had to discard queued events (L5); liveFailed: nodes whose core refused (bad() / failed_)
  int notesLivePlayed = 0; uint32_t liveNoNode = 0, liveLate = 0, liveQueueDropped = 0, liveForcedOff = 0, liveFailed = 0, liveRefused = 0;
  // CHAINS (C1): the host's counters (ChainsHostStats), 0 without chains
  uint64_t chainsEventsApplied = 0, chainsEventsDropped = 0, chainsEventsBad = 0, chainsChcNoNode = 0, chainsFailedBlocks = 0, chainsFeedMismatch = 0, chainsRefused = 0;
};

class SongRenderer {
 public:
  // Control thread. opts: makeSeq's options (a render: row = the song's RENDER FROM, once = true).
  SongRenderer(const Song& song, const SeqVars& vars, const RenderPads& pads, double sampleRate, int maxBlock, const SeqOpts& opts, int maxVoices = 64);
  ~SongRenderer();
  SongRenderer(const SongRenderer&) = delete;
  SongRenderer& operator=(const SongRenderer&) = delete;

  // The next `frames` samples, any count (N1 review B1/C8). The song is rendered in fixed quanta of kRenderQuantum (128) frames on one
  // global grid, as the web core's 128-frame blocks are, and handed out from a small buffer: the samples are the same whatever block
  // size the host asks for (1, 480, 4096...), and a fast song is stepped as often at 4096 frames as at 128 (the old "three steps a block"
  // made a 4096-frame callback play a 300 BPM song at 0.44 speed).
  void block(float* outL, float* outR, int frames);

  // LATENCY COMPENSATION (pass()): the plan is set in force at once (a render's pdcSync) and everything plays plan.T later, so the render is
  // `N + latencyFrames()` long and the start is trimmed. extraLatencyFrames: what pass() adds for the master side (mastering, the master's pump
  // effects, the limiter's look-ahead: U11 / U12 / U18 say how much). Call before the first block.
  void setPlan(const PdcPlan& plan, PdcMode mode, int64_t extraLatencyFrames = 0);
  int64_t latencyFrames() const { return extra_ + (mchain_ ? mchain_->latency() : 0) + pdc_trim_frames(plan_, sr_) + (fx_ && stem_ < 0 ? fx_->masterPumpLatency() : 0); }   // FX1: + the master's pump effects (pass(): pumpChainLatency(S.mfx))
  // THE MASTER CHAIN (U12): between MASTER VOL and OUT, as the page routes it: [mastering: EQ, suppressor / compressor / limiter] -> [the safety limiter].
  // OFF by default (no chain: what U09 / U10 rendered). master_chain_from_song(song.mst, song.limiter) is the song's own. Its latency (mastering's
  // suppressor + limiter look-ahead, the safety limiter's look-ahead) is part of latencyFrames() and renderTrimmed() trims it, as pass() does.
  // Control thread, before the first block (the processors start from rest).
  void setMasterChain(const MasterChainConfig& cfg);
  MasterChain* masterChain() { return mchain_.get(); }
  // A STEM render (U34b, renderOut's pass(evs, {t}, N, sr, getB, false, false), index.html:24351): track `track` (0..kSongNT-1) alone is heard (plus, when it is a bus of the song's chains patch, its audible
  // sources: pass's k2, :24228) whatever mute / solo say; every track still plays (chokes, takeovers). No master effects, no master chain (mastering, safety limiter) and no master
  // latency: setMasterChain / the master hook are refused from here on and a chain already set is dropped. MASTER VOL and OUT stay. Control thread, before the first block,
  // and before setEffects / setMasterChain (which then leave the master alone). Returns false for a bad track.
  bool setStem(int track);   // also false once setChains(true) or setMidi has set a hook (a stem's forced heard mask would reach the MIDI scheduler as the audible mask)
  // A chains host, once there is one, must set a chain hook (Mixer::setChain) only on the tracks in heardMask() of a stem render, as pass() does (`routeTrack` for `keep` only, :24258):
  // a bus that is not heard does not exist there, so a pure source heard alone plays on its own, not through it.
  int stem() const { return stem_; }                     // -1: the mix
  // THE CHAINS (C1, chains/chost.h): the song's chainPatch / chainOn played through one chains node per heard CHN track (Mixer::setChain), the bus plan's buses with them; `chc` and `tempo` events reach the nodes.
  // OFF by default: every render is then bit-identical to what it was. ORDER: after setStem (the hooks go on heardMask() only: in a stem a track that is not heard has no node, so a pure source heard alone plays on its own),
  // before the first block; setStem is refused once chains are on. setEffects / setMasterChain may come before or after (the chain hook, the track-effect hook and the master hook are separate; chains come first in the strip,
  // the track effects after them). setChains(false) takes the hooks off again (control thread, before the first block). Zero latency: nothing is added to latencyFrames().
  // Returns 0, or why chains cannot be made (nothing is changed then): kChainsLate (a block was rendered), kChainsNoMemory, kChainsRefused (the engine refused the chainPatch), kChainsOverBudget (D7: the nodes
  // would pass budgetBytes, default 1.5 GiB). A stem render (setStem) takes its own heard set; the mix takes keepMask(): the audible tracks that play notes, the buses they feed, the sources of those buses.
  enum { kChainsLate = 1, kChainsNoMemory = 2, kChainsRefused = 3, kChainsOverBudget = 4 };
  int setChains(bool on, size_t budgetBytes = 0);
  ChainsHost* chainsHost() { return chains_.get(); }
  uint32_t heardMask() const { return (uint32_t)mix_.audibleMask(); }
  // TRACK AND MASTER EFFECTS (U14): the song's tfx effects (S.tfx / S.mfx, the 34 wasm effects) in the mixer's setFx / setMasterFx hooks, their FXO / FLX / GAT /
  // RTG / FXV events dispatched to them. Effects of the other kinds (U15 to U18) are left out. Control thread, before the first block.
  void setEffects(bool on);
  // MIDI OUT (U36 PR B, docs/port/U36-SPEC.md 2.2): the host's MIDI scheduler, fed from the block render. Null (the default) = nothing changes: every render, stem and golden is bit-identical.
  // With a hook, each quantum calls midi_begin(h, t0, kRenderQuantum / sr, latencyFrames() / sr, mixer().audibleMask()) before the step loop, MidiSched::onStep(evs, k, step, seq, t0) for each
  // step before its events are dispatched, and midi_end(h, t0, seq time, bpm, alive) after the loop (so the records are made in the 128-frame quanta, whatever the host's block). Every argument is
  // finite and in range by construction (t0 >= 0, the quantum's length is a constant, the latency is clamped to 0..2 s, the Seq keeps its tempo in 40..300): the calls cannot be refused.
  // WHAT THE HOST OWES (the renderer never touches the scheduler's transport): (1) the handle outlives the renderer (or setMidi(nullptr) first, between blocks); setMidi only before the first block, like
  // setEffects, from the control thread; (2) post thunder_midi_start(h, spp) before the quantum in which the song starts, and setSeqStart(0.08) when it does (below: the web starts its sequencer 80 ms after
  // Play, which is what gives SPP its 50 ms and a Gear delay its room); (3) post thunder_midi_stop(h) when STOP is asked, or 0.3 s after songOver() (the web's frame() rule); (4) run one more
  // quantum (begin / end) after stopping before the renderer is destroyed, so the scheduler's releases and CLEARs are booked; (5) call thunder_midiout_clock_map once per audio callback AFTER the block.
  // SEQUENCER START: the Seq starts at `sec` on the core's timeline (default 0: an offline render starts at once). The web's PLAY does seq.setTime(now + 0.08). Control thread, before the first block (false after it).
  bool setSeqStart(double sec) { if (qFrame_ != 0 || !(sec >= 0) || !(sec < 3600)) return false; seq_->setTime(sec); return true; }
  bool setMidi(thunder_midi* h) { if (h && stem_ >= 0) return false; midi_ = h; return true; }
  FxBank* fxBank() { return fx_.get(); }
  void setStemSilence(uint32_t mask) { if (fx_) fx_->setStemSilence(mask); }   // STEM groups silenced (thunder_render_opts.stem_silence); after setEffects
  // The song's impulse responses for the effects and chains nodes there are now (before the first block): four entries the caller keeps alive (render.cpp)
  void setIrs(const modfx::SongIR* const* irs);
  // METERS (U13): every block, after the mixer, the tracks' post-pan pairs and the master output are fed to `bank` and its clock advanced (null: none). The bank outlives the renderer.
  void setMeters(MeterBank* bank) { meters_ = bank; }
  // N frames of the song with the latency trimmed off the start, as pass() returns them: renders latencyFrames() + N and drops the first
  // latencyFrames(). Allocates nothing (a scratch block made at construction).
  void renderTrimmed(float* outL, float* outR, int64_t N);
  // Let the live voices still held go at `sec` of engine time (output frame / rate: the trim is of the mix's delay, not of the voices' clock), not only at the song's end. Control thread, before the first block.
  void setLiveRelease(double sec) { releaseAt_ = sec; }
  bool songOver() const { return !seq_->alive(); }       // the sequencer has reached the end
  double seqTime() const { return seq_->time(); }        // the sequencer's time: once songOver() it is the song's end (the start of the last row), which the render's audio clock may not have reached yet (it runs `lead` behind the sequencer)
  int voices() const;   // voices still sounding (the sampler's and the SoundFont pool's)
  double time() const { return (double)frame_ / sr_; }
  int64_t frame() const { return frame_; }
  Mixer& mixer() { return mix_; }
  VoicePool& pool();
  sf::SfPool& sfPool();
  Players& players();
  // A tap on the mixer's per-track inputs (the sampler's and the SoundFont pool's voices summed), called each quantum just before the mixer runs; for tests. Null: none.
  typedef void (*InputTap)(void* user, const float* const* inL, const float* const* inR, int frames, int64_t frame0);
  void setInputTap(InputTap fn, void* user) { tap_ = fn; tapUser_ = user; }
  RenderStats stats() const;

  double lead = 0.25;                                    // LEAD (the core's `lead` command: 0.05..2 s)

 private:
  void dispatch(const SeqEvent& e);                      // the mixer's, the beat clock's and the effects' events here; the note, off, mod and stp events go to the Players
  void quantum();                                        // renders the next kRenderQuantum frames into q_
  const Song& S_; const RenderPads& pads_;
  double sr_; int maxBlock_;
  std::unique_ptr<Seq> seq_;
  std::vector<SeqEvent> chase_; bool chased_ = false;     // RENDER FROM's CHASE (index.html chaseEvs): found in the constructor, dispatched once before the first step
  std::unique_ptr<Players> players_;                     // the note players (render/players.h): the sampler's and the SoundFont pool, the routing, the shared voice list
  Mixer mix_;
  std::unique_ptr<SeqEvent[]> evs_;
  std::unique_ptr<SeqStep> step_;
  int64_t frame_ = 0;                                    // frames handed to the host
  int64_t qFrame_ = 0; int qRead_ = kRenderQuantum;      // frames rendered into q_; how many of the last quantum the host has had
  std::unique_ptr<float[]> q_;                           // the last quantum: left then right
  PdcPlan plan_; int64_t extra_ = 0;
  std::unique_ptr<float[]> scratch_;
  std::unique_ptr<MasterChain> mchain_;
  void linkFxSends();   // FX SIDECHAIN SOURCES: fx_->setSends from chains_ (render.cpp)
  std::unique_ptr<FxBank> fx_;
  std::unique_ptr<ChainsHost> chains_;
  static void masterHook(void* user, int track, float* L, float* R, int frames, double t0, const MixFeed* feeds, int nFeeds);
  MeterBank* meters_ = nullptr;
  int stem_ = -1;
  thunder_midi* midi_ = nullptr;                         // setMidi
  bool liveReleased_ = false;   // C4: the live voices were released at the song's end
  double releaseAt_ = -1;       // setLiveRelease: seconds, until it has been booked (then -1)
  void releaseAtFrame();   // booked at its sample, which may be in a later quantum
  RenderStats st_;
  InputTap tap_ = nullptr; void* tapUser_ = nullptr;
};

}  // namespace thunder
#endif
