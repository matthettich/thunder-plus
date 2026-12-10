// THE SYNCED STRETCH (n1/live-stretch): SYNC GRANULAR (sync 2), LOOP (sync 3) and OLDSCHOOL (sync 3 + sx 1), the page's `stretchData` /
// `oldschoolData` / `osStarts` (index.html on beta, the STRETCH PICKER block and "break chopping"), ported line for line.
//
// HOW THE WEB PLAYS A STRETCHED NOTE. applyChop gives the note `ev.st` = {mode, bpm, beats, grain} (+ {sx, gs, rp, x, pt} for OLDSCHOOL); the audio-thread core refuses such a
// note (core-processor.js mine(): `if (ev.st) return false`), so the PAGE plays it: startNote -> getBuf(pad, rev, st) -> rtBuf, which renders the WHOLE stretched pad once per
// (pad, rev, stKey(st)) on the main thread (stretchData of each channel, reversed after for PLY), keeps it in a 96-entry cache, and plays it as an ordinary AudioBuffer at
// ev.rate from ev.ofsSec. An offline render (renderGetB) does the same with its own map. So the stretch is a PRE-RENDERED BUFFER, never a real-time process: this file is the
// renderer, run on the CONTROL thread (stretch_render allocates nothing itself, but it is O(output) and is never called on the audio thread); the audio thread only looks a
// finished buffer up (RenderPads::findStretch) and plays it as a pad (Players::note).
//
// NUMERICS. The JS output is a Float32Array: every `o[n] += v * w` reads a float32, adds in double and rounds back to float32. Here: o[n] = (float)((double)o[n] + v * w), in the
// JS's order. The pad's samples are float32 (the page's Float32Array). Math.cos / Math.pow are fdlibm's (js_cos / js_pow, bit for bit with V8 12.4); Math.round is js_round.
// So the output equals the page's bit for bit (proven against the pinned JS: ctest `stretch_web`, tools/stretch-dump.mjs).
#ifndef THUNDER_RENDER_STRETCH_H
#define THUNDER_RENDER_STRETCH_H
#include <cstdint>

namespace thunder {

struct SeqEvent;

// The JS's ev.st, i.e. stKey(st) (index.html): every setting that changes the stretched samples. Two keys are equal exactly when the JS's key strings are (the numbers are
// compared as doubles: the JS prints them, and two finite doubles print alike iff they are equal; -0 never occurs: bpm and beats are > 0, gs > 0). The OLDSCHOOL fields are
// part of the key only with sx == 1 (the JS appends them only then); they are 0 otherwise (the Seq writes them so).
struct StKey {
  uint8_t mode = 0;     // st.mode: I.sync | 0 (2 GRANULAR, 3 LOOP / OLDSCHOOL; a part's raw sync 4.. renders as GRANULAR, as in the JS)
  uint8_t grain = 0;    // st.grain: 0..4, GRAIN_BEATS index (the Seq clamps it, as the song loader does)
  uint8_t sx = 0;       // st.sx: 0 classic, 1 OLDSCHOOL
  uint8_t rp = 0, x = 0; int8_t pt = 0;   // OLDSCHOOL: ramp 0..3, smooth % 0..50, pitch semitones -24..24
  double bpm = 0;       // st.bpm: round(bpm * 100) / 100
  double beats = 0;     // st.beats: round(beats * 1e6) / 1e6
  double gs = 0;        // OLDSCHOOL: grain seconds, round(osGrainSecs * 1e6) / 1e6
  bool operator==(const StKey& o) const {
    return mode == o.mode && grain == o.grain && sx == o.sx && bpm == o.bpm && beats == o.beats && (sx != 1 || (gs == o.gs && rp == o.rp && x == o.x && pt == o.pt));
  }
  bool operator!=(const StKey& o) const { return !(*this == o); }
  // the same algorithm and settings, any tempo / length (RenderPads::nearStretch: the fall-back while the exact key is being rendered)
  bool sameKind(const StKey& o) const { return mode == o.mode && grain == o.grain && sx == o.sx && (sx != 1 || (rp == o.rp && x == o.x && pt == o.pt)); }
};

// The key of a note the Seq stretched (e.has & SH_ST): the event's stMode / stBpm / stBeats / stGrain / stSx / stGs / stRp / stX / stPt. Audio thread; allocation-free.
StKey st_key_of(const SeqEvent& e);

// The stretched buffer's length in frames: outN = max(64, round(beats * 60 / bpm * sr)) (stretchData's outN and oldschoolData's T: the same expression). 0 when the key or
// sr cannot make a buffer (not finite, <= 0, or more than maxFrames): the caller then has nothing to render.
int64_t stretch_frames(const StKey& st, double sr, int64_t maxFrames);

// stretchData(d, sr, loop, st) into `out` (outN = stretch_frames(st, sr, ...) floats; ZEROED by the caller, as `new Float32Array(outN)` is). `d` is one channel of the pad,
// dLen frames at `sr`; `loop` the pad's loopSecs (the chop table's value: the page computes it and sends it with pad_chop). `scratch` holds ceil(outN / g) int32 for
// OLDSCHOOL's grain starts (osStarts' Int32Array): stretch_scratch(st, sr, outN) of them, or null when that is 0. CONTROL thread (O(outN)); allocates nothing itself.
// Returns false (out untouched) for arguments the JS could not have given (dLen < 1, loop not finite or <= 0, sr <= 0, a key whose grain index is outside 0..4).
bool stretch_render(const float* d, int dLen, double sr, double loop, const StKey& st, float* out, int64_t outN, int32_t* scratch);
int64_t stretch_scratch(const StKey& st, double sr, int64_t outN);

}  // namespace thunder
#endif
