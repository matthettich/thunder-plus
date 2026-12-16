// U33: the …pump synths (MONO, POLY, COIL, ORBIT, FOLD, GLOSS, TRACT, STRIKE, BOING, X0X, LIFE, FREEZE, WOB; since PUMP-SYNTHS-8 also ACID, KIT, MODAL, PHASE, PRISM, VECTOR, ZIP, BREAK) hosted natively: pump's own instruments (the pinned matthettich/pump,
// wasm/pump_synth.cpp: its C interface psyn_*, built STRICT by core/pump/CMakeLists.txt as thunder_pump_synth) behind two things:
//   PumpSynth        an instance that plays MIDI events with a sample offset and renders per block through pump's handle table (offline: the rendered path, the tests)
//   PsynLiveInst     the same outside the handle table, for the live host's audio thread (step C: the live twins, engine/live_pool.cpp)
//   xeng_psyn        the RENDERED path: PsynCore.render of pump/synth/pump-synth-engine.js (a note into a fresh instance, held, released, rendered until it has died away, folded to mono when the two sides match (web build 834: left + right when they differ, see xeng_psyn_st),
//                    the pad's Level / Drive, the silent tail trimmed, a 3 ms fade), line for line.
// THE JS IS THE SPECIFICATION. What differs from it, and only that: the arithmetic of pump's DSP, which here is a strict build (no -ffast-math) against the web's fast-math wasm; see docs/port/U33-NOTES.md.
// Threads: pump keeps process-global state in pump_synth.cpp (the handle table, the staging area, the two output blocks `psyn_out`): ONE thread at a time may use any of this
// (control thread: make / destroy / xeng_psyn; audio thread: midi / process / out). Not enforced here (as for U18's pump_*).
#ifndef THUNDER_ENGINE_PUMPSYNTH_H
#define THUNDER_ENGINE_PUMPSYNTH_H
#include <cstddef>
#include <cstdint>

namespace thunder {

// ---- the table (generated, pumpsynthtable.inc: from the pinned pump's own parameter tables) ----------------------------------------------------------------------------------------------
constexpr int kPsynTypes = 21;          // psyn_types(): mono poly coil orbit fold gloss tract strike boing x0x life freeze wob, then acid kit modal phase prism vector zip break (ids 13-20; pump_synth.cpp's Type enum order)
constexpr int kPsynMaxParams = 256;     // the most parameters of any instrument is 144 (BOING); a static_assert in pumpsynth.cpp
constexpr int kPsynFlagInt = 2, kPsynFlagBool = 4, kPsynFlagOutput = 8;   // pump::ParamSpec flags the page looks at (rowOf, the HIDE / flags & (8 | 32) filter)
struct PsynParamInfo { const char* sym; float mn, mx, def; int flags; };
struct PsynKind {                       // KINDS[key] of pump-synth-engine.js (what is not in the meta)
  const char* key;                      // the engine key in the page's XENG: "pmono" ...
  const char* name;                     // the plugin's key in the meta: "mono" ...
  int type;                             // the instrument's id in pump-synth.wasm
  double len;                           // the note's default length (seconds)
  double trim;                          // the render's level trim (POLY 1.5)
  bool kit;                             // a drum machine: a pad plays one of the kit's drums
  int drums;                            // a kit's drum count (K.drums, derived by the page from the parameter names: tests/psyn_test checks it against the page)
  bool bpm;                             // WOB, ZIP, BREAK: the page's flag (the render passes the song's tempo to every instrument, as PsynCore.render does)
};
const PsynKind* psyn_kind(int type);                // nullptr outside 0..kPsynTypes-1
const PsynKind* psyn_kind_by_key(const char* key);  // "pmono" ...; the live twins ("pmonol") are not here: they render as their twin
// Any key of the page's XENG that PsynCore.xeng() adds (the 21 rendered ones and their 21 live twins, pump-synth-engine.js LIVE: every twin is its rendered key + "l"): the kind, `*live` set for a twin; nullptr for any other key.
const PsynKind* psyn_kind_of_key(const char* key, size_t n, bool* live);
int psyn_param_count(int type);
const PsynParamInfo* psyn_param(int type, int i);   // nullptr outside the table
int psyn_param_index(int type, const char* sym);    // the plugin's own symbol ("cutoff"); -1 if there is none
// The pad's key for a plugin symbol: the page's `al`: drive, tune and level are the pad's own names, so the plugin's are kept under o_drive, o_tune and o_level.
const char* psyn_pad_key(const char* sym);

// ---- an instance: MIDI in at a sample offset, a block out ---------------------------------------------------------------------------------------------------------------------------------
class PumpSynth {
 public:
  PumpSynth() = default; ~PumpSynth() { destroy(); }
  PumpSynth(const PumpSynth&) = delete; PumpSynth& operator=(const PumpSynth&) = delete;
  // Control thread (allocates): an instance of `type` at `sr` (pump refuses a rate outside 1000..768000 Hz, or a type outside the table: false). `values` are the plugin's values in its
  // parameter order, `n` of them (NaN, or fewer than the instrument has: the default; clamped by pump as a host's setParameterValue is).
  // PRISM, ZIP and BREAK: the built-in sounds this instance plays (PRISM's analysed sources A / B, ZIP's FREEZE spectra, BREAK's break) are made HERE, to completion (psyn_warm_type until 0, at most
  // kPsynWarmCalls calls: false when the bound is reached), so no process() of it reaches pump's lazy warm (which would make them inside psyn_process). A value moved later by set() (another source) is not
  // warmed: the offline render never does that (the live host uses PsynLiveInst and psyn_warm_for).
  bool make(int type, double sr, const double* values, int n);
  void destroy();
  bool ok() const { return h_ >= 0; }
  int latency() const;                 // what the plugin reports (MONO's oversampler, GLOSS): the output is this many samples late
  void tempo(double bpm);              // the host's tempo (WOB's wobble)
  void file(const float* mono, int n, double sr, int slot = 0);   // a File source (pump's psyn_file_slot: FREEZE / ZIP / BREAK slot 0, PRISM File A 0 / File B 1); control thread: copies and analyses it HERE
  void set(int i, double v);           // a value of the running instance: written now, applied at the next process()
  // Audio thread: no allocation after make() for every instrument but FREEZE's first note of a built-in source (builtins() warms them) and the event sort of pump's SynthBase::run (see the notes).
  // (This class goes through pump's handle table and psyn_out: offline / one thread only. The live host's audio thread uses PsynLiveInst below, step C.)
  // midi(): status 0x90 note on / 0x80 note off / 0xE0 pitch bend ..., `frame` the sample of the NEXT process() call (0..4095, a later one is clamped by pump); at most 512 events per process(), the rest are dropped by pump.
  void midi(int frame, int status, int d1, int d2);
  void process(int n);                 // n <= 4096 frames (more is cut to 4096 by pump), into out(0) / out(1)
  static const float* out(int ch);     // pump's process-global output blocks (4096 floats each, valid until the next process() of ANY instance)
  static void builtins();              // control thread: builds FREEZE's seven built-in spectra (also ZIP's sources), PRISM's seven analysed sources and BREAK's built-in breaks now (pump caches them), so no later note makes one
 private:
  int h_ = -1, type_ = -1;
};
constexpr int kPsynBlock = 4096;       // BLK: the render's block, and pump's most frames per call
// The warm loop's bound (PumpSynth::make, PsynLiveInst::make, psyn_warm_for): psyn_warm_type(type, 1 << 20) is called at most this many times. The whole built-in set is a few thousand units and a call stops early
// only at a stage's end (two a source), so about 20 calls finish everything; reaching the bound means pump's warm is not making progress, and the instance is refused rather than handed on half warm.
constexpr int kPsynWarmCalls = 256;

// ---- PL (step C, docs/port/PUMP-SYNTHS-LIVE-NOTES.md): an instance for the LIVE host -----------------------------------------------------------------------------------------------------------
// Made and freed on a CONTROL thread, played on the AUDIO thread. It lives OUTSIDE pump's handle table and plays into the caller's own buffers (host builds: third_party/prepare-pump.sh "PL": psyn_prepare /
// psyn_i_*), so the audio thread touches no pump global (handle table, stage, psyn_out) but the warm caches' FINISHED sources (read only) and the atomic `wanted` set. The control-thread calls of this file (make /
// destroy of both classes, psyn_warm_for, psyn_live_prime, builtins) are serialised by one mutex among control threads; the audio thread never takes it.
// The pad's own sounds for the File sources (web build 791, pump-synth-engine.js FILE_SPEC / PsynCore.fileOf): slot 0 = FREEZE's File (V.layers[V.frzL].sample), ZIP's File, PRISM's File A, BREAK's File;
// slot 1 (`b`) = PRISM's File B. data == nullptr: none. Only the first psyn_file_secs(type) seconds are handed over (len is cut there, as the page does).
struct PsynFileSlot { const float* data = nullptr; double len = 0, sr = 0; };
struct PsynFile : PsynFileSlot { PsynFileSlot b; };
int psyn_file_slots(int type);          // FILE_SPEC[k].layers.length: FREEZE, ZIP, BREAK 1; PRISM 2 (A, B); any other type 0
double psyn_file_secs(int type);        // FILE_SPEC[k].sec: BREAK 30, the others 20
class PsynLiveInst {
 public:
  PsynLiveInst() = default; ~PsynLiveInst() { destroy(); }
  PsynLiveInst(const PsynLiveInst&) = delete; PsynLiveInst& operator=(const PsynLiveInst&) = delete;
  // Control thread (allocates). values: the plugin's values in its order, n of them (NaN = the default). file: the File sources of FREEZE, ZIP, PRISM (A, B) and BREAK (copied and analysed HERE, psyn_i_file_slot;
  // nullptr: none). PRISM / ZIP / BREAK: every built-in source the
  // values ask for is finished HERE (bounded by kPsynWarmCalls: false and nothing made when the bound is reached), so no process() of the instance reaches pump's lazy warm.
  bool make(int type, double sr, const double* values, int n, const PsynFile* file = nullptr);
  void destroy();                      // control thread
  bool ok() const { return p_ != nullptr; }
  int type() const { return type_; }
  int latency() const;
  // Audio thread, allocation-free: the requested values (write, then commit(): applied at the next process()); MIDI at a frame of the next process(); the tempo; n <= 4096 frames into L / R.
  // A value written here that asks for another PRISM / ZIP / BREAK source must have been finished first on the control thread (psyn_warm_for), or that source's first note makes it on the audio thread.
  float* values();
  int nvalues() const;
  void commit();
  void midi(int frame, int status, int d1, int d2);
  void tempo(double bpm);
  void process(float* L, float* R, int n);
 private:
  void* p_ = nullptr; int type_ = -1;
};
// Control thread: the built-in sources an instance of `type` with these values plays (PRISM's A / B, ZIP's spectra, BREAK's break), finished now; true at once for the other types. false: pump is not built, the
// instance is refused, or the warm bound was reached (then the sources are not all ready: do not hand such values to the audio thread).
bool psyn_warm_for(int type, double sr, const double* values, int n);
// Control thread, once per type per process (later calls return at once): a throwaway instance of `type` plays a note on, a bend, a note off and a few blocks, so whatever the instrument makes lazily on its first
// use (a function's static table) is made here and not on the audio thread.
void psyn_live_prime(int type);
// pump is built in (the live instances can be made)
bool psyn_live_available();
// An estimate of what one instance of `type` holds at `sr` (bytes; measured at 48 kHz with glibc's mallinfo2, x1.25, scaled up with the rate): the live pool's budget
size_t psyn_live_inst_bytes(int type, double sr);

// ---- the rendered path -----------------------------------------------------------------------------------------------------------------------------------------------------------------------
struct PsynPad {                        // `P` of PsynCore.render: the pad's values (the plugin's parameters in order) and its own tune / drive / level / vel / kd
  int type = 0;
  double v[kPsynMaxParams];             // the plugin's parameters by index; NaN or any non-finite value: the plugin's default (the JS: typeof v === 'number' && isFinite(v) ? v : specs[i].def)
  double tune = 0, drive = 0, level = 0;   // P.tune (+P.tune || 0), P.drive, P.level (the pad's, not the plugin's o_*)
  double vel = 100;                     // P.vel (Hit): `P.vel || 100`, rounded, 1..127
  double kd = 0;                        // P.kd (a kit's Drum): `P.kd || 0`, rounded, clamped to the kit
  double seqon = 0;                     // the pad's `seqon` (web build 788): ACID live's / BREAK live's built-in step sequencer On (>= 0.5) or Off; not a plugin parameter (the live pool turns it into seq_mode FREE while the song plays). The rendered path ignores it
  PsynPad();                            // every parameter NaN (its default)
  void setDefaults();                   // every parameter at the table's default (the page's `d()`)
};
// One note rendered: `hold` (`hold || V.len || K.len`: pass V.len as `vlen`, 0 for none), `bpm` (> 0: the song's tempo, psyn_tempo: WOB's wobble, ZIP's and BREAK's clocks), `file` (the File sources: FREEZE, ZIP, PRISM A / B, BREAK). out == nullptr: only the size the caller's buffer must have (an upper bound
// of the work area, at least 1). Otherwise the finished sound goes into out and its length is returned; 0 if `cap` is too small, 1 (a zero sample) where the JS returns Float32Array(1): an unknown type, or a
// rate pump refuses. No allocation except what PumpSynth::make does (control thread, offline).
size_t xeng_psyn(const PsynPad& pad, double sr, double hold, double vlen, double bpm, const PsynFile* file, float* out, size_t cap);   // the left channel only (the mid when the sides match)
// Stereo (web build 834): PsynCore.render's left (+ .r): `out` and `outR` both `cap` >= the size query's floats (outR may be nullptr: then the right is discarded). *stereo: the sides differ by more than 2e-4 (outR is meant; else the render is the mid in `out` alone). Both sides have one length (the return).
size_t xeng_psyn_st(const PsynPad& pad, double sr, double hold, double vlen, double bpm, const PsynFile* file, float* out, float* outR, size_t cap, bool* stereo);
// Whether xeng_psyn would really render `pad` at `sr`: pump is built in AND the instance is not refused (a type outside the table, an effective rate outside 1000..768000 Hz). Where it is false the JS gives Float32Array(1)
// (a sound of one zero sample): the pad path refuses the voice instead (kEngUnsupported), never plays silence.
bool xeng_psyn_accepts(const PsynPad& pad, double sr);
// PsynCore.latency(k, sr): the latency the instrument reports at `sr` (48000 when sr is 0 / NaN), 0 when pump refuses the instance.
int xeng_psyn_latency(int type, double sr);

}  // namespace thunder
#endif
