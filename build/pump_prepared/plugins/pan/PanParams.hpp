// pump PAN: parameters and factory presets (shared by the DSP and the UI).
#pragma once

#include "PumpParams.hpp"
#include "dsp/Tempo.hpp"
#include <vector>

namespace pump { namespace pan {

// Parameter indices. Symbols (first column of params()) never change once released; append only.
//   kMode       how the position is made: Balance (levels only, the stereo image stays), Pan (mono sum, then a pan law),
//               Rotate (the image turned M/S-style), Haas (a delay of up to 1.2 ms between the channels).
//   kShape      the LFO: Sine, Triangle, Square, Saw up, Saw down, Random (sample and hold), Drift (smooth random) and
//               Bounce (a ball: decaying ping-pong that speeds up, once per LFO cycle).
//   kSync/kRate/kNote   rate in Hz, or a note division of the host tempo.   kPhase  offset in degrees.
//   kDepth      how far the LFO swings (100 = edge to edge).   kCenter  where it swings around (-100 L .. +100 R).
//   kSmooth     rounds the edges of the square and slews the position (clicks, S&H, square).
//   kEnvAmount  the input level pushes the position to the right (+) or left (-).
//   kRetrig/kThreshold  an input transient above THRESHOLD restarts the LFO.
//   kLock       while the host plays, the LFO follows the song position.
//   kBassKeep   below this frequency the signal is not panned (OFF .. 400 Hz).
//   kLaw        the pan law of Pan mode: the centre is 3 / 4.5 / 6 dB down.
enum Param : int {
    kMode = 0, kShape, kSync, kRate, kNote, kPhase, kDepth, kCenter, kSmooth, kEnvAmount, kRetrig, kThreshold, kLock,
    kBassKeep, kLaw, kMix, kOutGain, kBypass,
    kNumParams
};
enum Mode : int { kBalance = 0, kPan, kRotate, kHaas, kNumModes };
enum Shape : int { kSine = 0, kTriangle, kSquare, kSawUp, kSawDown, kRandom, kDrift, kBounce, kNumShapes };
enum Law : int { kLaw3 = 0, kLaw45, kLaw6, kNumLaws };

static const char* const kModeNames[] = { "Balance", "Pan", "Rotate", "Haas" };
static const char* const kShapeNames[] = { "Sine", "Triangle", "Square", "Saw Up", "Saw Down", "Random", "Drift", "Bounce" };
static const char* const kLawNames[] = { "-3 dB", "-4.5 dB", "-6 dB" };

constexpr float kRateMin = 0.01f, kRateMax = 40.0f;
constexpr float kBassKeepMax = 400.0f, kBassKeepOff = 20.0f;   // below kBassKeepOff the split is off

inline const std::vector<ParamSpec>& params()
{
    static const std::vector<ParamSpec> v = []() {
    std::vector<ParamSpec> v;
    const unsigned A = kPAutomatable;
    // everything is smoothed in the engine (mode changes crossfade), so all stay automatable
    v.push_back({ "mode", "Mode", "Mode", 0, kNumModes - 1, kBalance, PUnit::None, PScale::Linear, A | kPInteger, kModeNames, 1 });
    v.push_back({ "shape", "Shape", "Shape", 0, kNumShapes - 1, kSine, PUnit::None, PScale::Linear, A | kPInteger, kShapeNames, 1 });
    v.push_back({ "sync", "Sync", "Sync", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "rate", "Rate", "Rate", kRateMin, kRateMax, 1.0f, PUnit::Hz, PScale::Log, A, nullptr, 1 });
    v.push_back({ "note", "Division", "Note", 0, kNumNotes - 1, kNote4, PUnit::None, PScale::Linear, A | kPInteger, kNoteNames, 1 });
    v.push_back({ "phase", "Phase", "Phase", 0, 360, 0, PUnit::None, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "depth", "Depth", "Depth", 0, 100, 70, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "center", "Center", "Center", -100, 100, 0, PUnit::None, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "smooth", "Smooth", "Smooth", 0, 100, 20, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "env_amount", "Envelope Amount", "Env Amt", -100, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "retrig", "Retrigger", "Retrig", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "threshold", "Threshold", "Thresh", -48, 0, -24, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "lock", "Song Lock", "Lock", 0, 1, 1, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "bass_keep", "Bass Keep", "Bass", 0, kBassKeepMax, 0, PUnit::Hz, PScale::Power, A, nullptr, 2.0f });
    v.push_back({ "law", "Pan Law", "Law", 0, kNumLaws - 1, kLaw3, PUnit::None, PScale::Linear, A | kPInteger, kLawNames, 1 });
    v.push_back({ "mix", "Mix", "Mix", 0, 100, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "out_gain", "Output Gain", "Output", -24, 24, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "bypass", "Bypass", "Bypass", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean | kPBypass, nullptr, 1 });
    return v;
    }();
    return v;
}

// Factory presets. Notes: 5 1/16, 8 1/8, 11 1/4, 14 1/2, 16 1/1. Shapes: 0 sine 1 tri 2 square 3 saw up 4 saw down 5 random
// 6 drift 7 bounce. Modes: 0 balance 1 pan 2 rotate 3 haas.
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> v = []() {
    std::vector<Preset> v;
    auto F = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p) }); };
    F("Default", {});
    F("Gentle Drift", { { "mode", 0 }, { "shape", 6 }, { "rate", 0.35f }, { "depth", 45 }, { "smooth", 40 }, { "mix", 100 } });
    F("Hard Ping-Pong 1/8", { { "mode", 1 }, { "shape", 2 }, { "sync", 1 }, { "note", 8 }, { "depth", 100 }, { "smooth", 12 }, { "law", 0 } });
    F("Bouncing Ball", { { "mode", 1 }, { "shape", 7 }, { "sync", 1 }, { "note", 16 }, { "depth", 100 }, { "smooth", 8 }, { "retrig", 1 }, { "threshold", -20 } });
    F("Haas Wobble", { { "mode", 3 }, { "shape", 0 }, { "rate", 0.8f }, { "depth", 85 }, { "smooth", 30 }, { "mix", 100 } });
    F("Random Hops 1/16", { { "mode", 0 }, { "shape", 5 }, { "sync", 1 }, { "note", 5 }, { "depth", 90 }, { "smooth", 18 } });
    F("Rotate Slow", { { "mode", 2 }, { "shape", 0 }, { "rate", 0.12f }, { "depth", 100 }, { "smooth", 30 } });
    F("Transient Flip", { { "mode", 0 }, { "shape", 5 }, { "sync", 1 }, { "note", 16 }, { "depth", 100 }, { "smooth", 10 }, { "retrig", 1 }, { "threshold", -26 } });
    F("Mix-Safe Sway", { { "mode", 0 }, { "shape", 0 }, { "rate", 0.25f }, { "depth", 55 }, { "smooth", 40 }, { "bass_keep", 180 } });
    F("Seasick", { { "mode", 2 }, { "shape", 1 }, { "rate", 0.2f }, { "depth", 100 }, { "smooth", 55 }, { "env_amount", 25 }, { "mix", 100 } });
    F("Strobe", { { "mode", 0 }, { "shape", 2 }, { "rate", 11.0f }, { "depth", 100 }, { "smooth", 0 }, { "bass_keep", 120 } });
    F("Saw Sweep 1/2", { { "mode", 1 }, { "shape", 3 }, { "sync", 1 }, { "note", 14 }, { "depth", 100 }, { "smooth", 15 }, { "law", 1 } });
    return v;
    }();
    return v;
}

}} // namespace pump::pan
