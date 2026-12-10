// pump ZIP: parameters and factory presets (shared by the DSP and the UI).
//
// A zipper synth. Each voice makes spectra the way FREEZE does (a sound cut into spectra, GRAINS of them picked around
// POSITION, SPRAY apart, blurred, tilted, shimmered, band-limited, given phases, overlap-added), records a little of
// what that produces and then LOOPS a chunk of it, LOOP samples long, starting LOOP START samples in. Played at its own
// rate that loop is a hard-edged buzz (1024 samples = 46.9 Hz at 48 kHz) carrying the frozen spectrum: a zipper.
//   PITCH  STUCK: the loop plays at its own rate (only OCTAVE, TUNE and the bend resample it); the spectrum it was made
//          from follows the note by TRACK, as in FREEZE.  NOTE: the loop is resampled so that it repeats at the note's
//          frequency x RATIO (the spectrum stays where FREEZE would put it).  BOTH: like STUCK, but the spectrum always
//          follows the note fully and live (glide, bend) while the buzz stays.
//   REFRESH  how often the loop grabs a new frame: NEVER (it is made when the note starts, and again only when a frame
//          control moves), every HOPS hops (1 hop = 1024 samples), or every SYNC division of the host tempo.
//   XFADE  0: a hard switch to the new loop (extra ticks); up: a crossfade, up to the whole refresh interval.
//   EDGE   0: the loop's seam is as it falls (the zipper); up: the seam is crossfaded with the material after it.
//   GRIT   emphasises the seam click and crushes the bits a little.
//   SPREAD the right channel's loop starts later by up to a quarter of the loop.
#pragma once

#include "PumpParams.hpp"
#include "dsp/Tempo.hpp"
#include "../freeze/FreezeParams.hpp"
#include <vector>

namespace pump { namespace zip {

static const char* const kPitchModeNames[] = { "Stuck", "Note", "Both" };
static const char* const kRatioNames[] = { "1/4", "1/2", "1", "2", "4" };
static const char* const kRefreshNames[] = { "Never", "Hops", "Sync" };
static const char* const kVoiceModeNames[] = { "Poly", "Mono", "Legato" };
constexpr int kNumSources = freeze::kNumSources;

enum Param : int {
    kSource = 0, kPosition, kSpeed, kSpray, kGrains, kBlur, kRoot, kTrack, kTilt, kShimmer, kLow, kHigh, kPhase, kWidth,
    kLoop, kLoopStart, kPitchMode, kRatio, kRefresh, kRefreshHops, kRefreshNote, kXfade, kEdge, kGrit, kSpread,
    kAttack, kDecay, kSustain, kRelease, kVelocity, kVoices, kVoiceMode, kGlide, kOctave, kTune,
    kCutoff, kReso, kEnvAmt, kVolume,
    kNumParams
};

inline const std::vector<ParamSpec>& params()
{
    static const std::vector<ParamSpec> v = []() {
    std::vector<ParamSpec> v;
    const unsigned A = kPAutomatable, I = kPAutomatable | kPInteger;
    v.push_back({ "source", "Source", "Source", 0, kNumSources - 1, 6, PUnit::None, PScale::Linear, I, freeze::kSourceNames, 1 });
    v.push_back({ "position", "Position", "Position", 0, 100, 30, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "speed", "Speed", "Speed", -100, 100, 8, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "spray", "Spray", "Spray", 0, 100, 40, PUnit::Percent, PScale::Power, A, nullptr, 2 });
    v.push_back({ "grains", "Grains", "Grains", 1, 8, 3, PUnit::None, PScale::Linear, I, nullptr, 1 });
    v.push_back({ "blur", "Blur", "Blur", 0, 100, 30, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "root", "Root Note", "Root", 24, 96, 60, PUnit::None, PScale::Linear, I, nullptr, 1 });
    v.push_back({ "track", "Key Tracking", "Track", 0, 100, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "tilt", "Tilt", "Tilt", -100, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "shimmer", "Shimmer", "Shimmer", 0, 100, 50, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "low", "Low Cut", "Low", 20, 2000, 30, PUnit::Hz, PScale::Log, A, nullptr, 0 });
    v.push_back({ "high", "High Cut", "High", 500, 20000, 9000, PUnit::Hz, PScale::Log, A, nullptr, 0 });
    v.push_back({ "phase", "Phase", "Phase", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "width", "Width", "Width", 0, 100, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "loop", "Loop Length", "Loop", 64, 4096, 1024, PUnit::None, PScale::Log, I, nullptr, 1 });
    v.push_back({ "loop_start", "Loop Start", "Start", 0, 1024, 0, PUnit::None, PScale::Linear, I, nullptr, 1 });
    v.push_back({ "pitch_mode", "Pitch Mode", "Pitch", 0, 2, 0, PUnit::None, PScale::Linear, I, kPitchModeNames, 1 });
    v.push_back({ "ratio", "Loop Ratio", "Ratio", 0, 4, 2, PUnit::None, PScale::Linear, I, kRatioNames, 1 });
    v.push_back({ "refresh", "Refresh", "Refresh", 0, 2, 0, PUnit::None, PScale::Linear, I, kRefreshNames, 1 });
    v.push_back({ "refresh_hops", "Refresh Hops", "Hops", 1, 64, 4, PUnit::None, PScale::Linear, I, nullptr, 1 });
    v.push_back({ "refresh_note", "Refresh Sync", "Sync", 0, kNumNotes - 1, kNote16, PUnit::None, PScale::Linear, I, kNoteNames, 1 });
    v.push_back({ "xfade", "Crossfade", "Xfade", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "edge", "Edge", "Edge", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "grit", "Grit", "Grit", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "spread", "Stereo Spread", "Spread", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "attack", "Attack", "A", 1, 8000, 300, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "decay", "Decay", "D", 1, 10000, 800, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "sustain", "Sustain", "S", 0, 100, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "release", "Release", "R", 1, 12000, 1500, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "velocity", "Velocity", "Velocity", 0, 100, 40, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "voices", "Voices", "Voices", 1, 16, 8, PUnit::None, PScale::Linear, I, nullptr, 1 });
    v.push_back({ "voice_mode", "Voice Mode", "Mode", 0, 2, 0, PUnit::None, PScale::Linear, I, kVoiceModeNames, 1 });
    v.push_back({ "glide", "Glide", "Glide", 0, 2000, 0, PUnit::ms, PScale::Power, A, nullptr, 2 });
    v.push_back({ "octave", "Octave", "Oct", -3, 3, 0, PUnit::None, PScale::Linear, I, nullptr, 1 });
    v.push_back({ "tune", "Tune", "Tune", -12, 12, 0, PUnit::None, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "cutoff", "Cutoff", "Cutoff", 20, 20000, 20000, PUnit::Hz, PScale::Log, A, nullptr, 0 });
    v.push_back({ "reso", "Resonance", "Reso", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "env_amt", "Filter Env", "Env", -100, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "volume", "Volume", "Volume", -48, 12, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    return v;
    }();
    return v;
}

inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> v = []() {
    std::vector<Preset> v;
    auto F = [&](const char* sec, const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p), sec }); };
    v.push_back({ "Default", {} });   // the accident: FREEZE's Breath fog, its last frame looped forever
    F("ZIPPER", "Breath zipper", { { "source", 6 }, { "speed", 8 }, { "spray", 40 }, { "shimmer", 50 }, { "high", 9000 }, { "width", 100 },
                                   { "loop", 1024 }, { "pitch_mode", 0 }, { "refresh", 0 }, { "edge", 0 } });
    F("ZIPPER", "Vowel buzz", { { "source", 1 }, { "position", 35 }, { "spray", 15 }, { "grains", 4 }, { "blur", 40 }, { "speed", 0 }, { "shimmer", 20 }, { "high", 12000 },
                                { "loop", 512 }, { "edge", 10 }, { "grit", 20 }, { "attack", 20 }, { "release", 400 }, { "width", 80 } });
    F("ZIPPER", "Bell zipper", { { "source", 3 }, { "position", 8 }, { "spray", 6 }, { "speed", 0 }, { "shimmer", 30 }, { "high", 16000 }, { "loop", 768 }, { "pitch_mode", 2 },
                                 { "grit", 30 }, { "attack", 5 }, { "decay", 1200 }, { "sustain", 40 }, { "release", 900 } });
    F("ZIPPER", "Gong grinder", { { "source", 7 }, { "position", 20 }, { "grains", 6 }, { "blur", 70 }, { "speed", 0 }, { "loop", 2048 }, { "octave", -1 }, { "grit", 60 }, { "track", 60 },
                                  { "cutoff", 4000 }, { "reso", 30 }, { "attack", 10 }, { "release", 2500 } });
    F("TONAL", "Saw comb", { { "source", 5 }, { "speed", 0 }, { "spray", 0 }, { "grains", 1 }, { "blur", 0 }, { "shimmer", 5 }, { "phase", 80 }, { "high", 16000 },
                             { "loop", 256 }, { "pitch_mode", 1 }, { "ratio", 2 }, { "edge", 30 }, { "cutoff", 6000 }, { "reso", 20 }, { "env_amt", 30 },
                             { "attack", 5 }, { "decay", 400 }, { "sustain", 70 }, { "release", 250 } });
    F("TONAL", "Soft zipper pad", { { "source", 1 }, { "position", 40 }, { "speed", 5 }, { "grains", 5 }, { "blur", 60 }, { "shimmer", 30 }, { "high", 8000 }, { "loop", 2048 }, { "pitch_mode", 2 },
                                    { "refresh", 1 }, { "refresh_hops", 8 }, { "xfade", 80 }, { "edge", 85 }, { "spread", 60 }, { "attack", 600 }, { "release", 2500 }, { "cutoff", 5000 } });
    F("TONAL", "Sub zip bass", { { "source", 7 }, { "position", 15 }, { "speed", 0 }, { "spray", 10 }, { "grains", 2 }, { "blur", 10 }, { "shimmer", 10 }, { "high", 3000 }, { "loop", 512 }, { "pitch_mode", 1 }, { "ratio", 1 },
                                 { "edge", 15 }, { "octave", -1 }, { "voice_mode", 1 }, { "glide", 40 }, { "cutoff", 700 }, { "reso", 25 }, { "env_amt", 40 },
                                 { "attack", 3 }, { "decay", 300 }, { "sustain", 80 }, { "release", 120 }, { "velocity", 60 } });
    F("MOVING", "Refresh 1/16 stutter", { { "source", 6 }, { "spray", 60 }, { "grains", 2 }, { "blur", 0 }, { "high", 12000 }, { "pitch_mode", 2 }, { "refresh", 2 }, { "refresh_note", 5 },
                                          { "grit", 25 }, { "attack", 5 }, { "release", 200 } });
    F("MOVING", "Glass ticks", { { "source", 3 }, { "position", 12 }, { "speed", 20 }, { "spray", 30 }, { "high", 18000 }, { "tilt", 40 }, { "loop", 96 }, { "pitch_mode", 2 }, { "refresh", 1 }, { "refresh_hops", 2 },
                                 { "grit", 70 }, { "attack", 1 }, { "decay", 200 }, { "sustain", 0 }, { "release", 300 } });
    F("MOVING", "Wobble motor", { { "source", 4 }, { "speed", -30 }, { "blur", 80 }, { "grains", 6 }, { "loop", 1536 }, { "octave", -1 }, { "refresh", 1 }, { "refresh_hops", 3 }, { "xfade", 50 },
                                  { "spread", 40 }, { "cutoff", 1200 }, { "reso", 45 }, { "env_amt", 60 }, { "attack", 8 }, { "decay", 600 }, { "sustain", 60 } });
    F("MOVING", "Sweep chatter", { { "source", 5 }, { "speed", 30 }, { "spray", 20 }, { "phase", 40 }, { "tilt", 20 }, { "loop", 320 }, { "pitch_mode", 2 }, { "refresh", 1 }, { "refresh_hops", 1 },
                                   { "xfade", 20 }, { "grit", 40 }, { "attack", 5 }, { "release", 300 } });
    return v;
    }();
    return v;
}

}} // namespace pump::zip
