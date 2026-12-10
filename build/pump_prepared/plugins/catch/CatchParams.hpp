// pump CATCH: parameters and factory presets (shared by the DSP and the UI).
// CATCH is an attack-triggered sample-and-hold delay: every new attack in the input grabs a
// short slice of the audio and repeats it until the next attack.
#pragma once

#include "PumpParams.hpp"
#include "dsp/Tempo.hpp"
#include <vector>

namespace pump { namespace catchfx {

// Parameter indices. Symbols (first column of params()) never change once released; append only.
//   kTime / kSync / kDivision   the slice (and repeat) length, 10-1000 ms; with kSync a note division of the host tempo
//                               (straight, dotted, triplet), limited to 1 s.
//   kDuty        the part of each repeat that sounds (25-100%); the rest is gated silent with short equal-power fades.
//   kDecay       how long the held repeats take to fade out after a trigger: time to -60 dB, 50 ms - 10 s; the top of
//                the range is INF (hold until the next trigger).
//   kSense       trigger sensitivity 0-30: higher triggers on softer attacks.
//   kTail        with TAIL on, bypassing lets the held repeats ring out (fade) instead of cutting them.
enum Param : int {
    kTime = 0, kSync, kDivision, kDuty, kDecay, kSense, kMix, kOutGain, kTail, kBypass,
    kNumParams
};

constexpr float kTimeMin = 10.0f, kTimeMax = 1000.0f;
constexpr float kDutyMin = 25.0f, kDutyMax = 100.0f;
constexpr float kDecayMin = 50.0f, kDecayMax = 10000.0f;   // ms; kDecayMax = INF
constexpr float kSenseMin = 0.0f, kSenseMax = 30.0f;
inline bool decayIsInf(float ms) { return ms >= kDecayMax - 0.5f; }

inline const std::vector<ParamSpec>& params()
{
    static const std::vector<ParamSpec> v = []() {
    std::vector<ParamSpec> v;
    const unsigned A = kPAutomatable;
    v.push_back({ "time", "Time", "Time", kTimeMin, kTimeMax, 100, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "sync", "Sync", "Sync", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "division", "Division", "Division", 0, kNumNotes - 1, kNote8, PUnit::None, PScale::Linear, A | kPInteger, kNoteNames, 1 });
    v.push_back({ "duty", "Duty", "Duty", kDutyMin, kDutyMax, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "decay", "Decay", "Decay", kDecayMin, kDecayMax, 1200, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "sense", "Sense", "Sense", kSenseMin, kSenseMax, 15, PUnit::None, PScale::Linear, A | kPInteger, nullptr, 1 });
    v.push_back({ "mix", "Mix", "Mix", 0, 100, 50, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "out_gain", "Output Gain", "Output", -24, 24, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "tail", "Tail", "Tail", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "bypass", "Bypass", "Bypass", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean | kPBypass, nullptr, 1 });
    return v;
    }();
    return v;
}

// Factory presets. Notes: 8 = 1/8, 5 = 1/16, 11 = 1/4. DECAY 10000 = INF.
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> v = []() {
    std::vector<Preset> v;
    auto F = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p) }); };
    F("Default", {});
    F("Short Catch", { { "time", 45 }, { "duty", 100 }, { "decay", 500 }, { "mix", 45 } });
    F("Half Duty", { { "time", 120 }, { "duty", 50 }, { "decay", 1500 }, { "mix", 50 } });
    F("Synced Eighth", { { "sync", 1 }, { "division", 8 }, { "duty", 75 }, { "decay", 2000 }, { "mix", 45 } });
    F("Synced Sixteenth", { { "sync", 1 }, { "division", 5 }, { "duty", 60 }, { "decay", 900 }, { "mix", 50 } });
    F("Soft Touch", { { "sense", 26 }, { "time", 150 }, { "duty", 80 }, { "decay", 900 }, { "mix", 40 } });
    F("Long Hold", { { "time", 200 }, { "duty", 100 }, { "decay", 10000 }, { "mix", 60 } });
    F("Ring Out", { { "time", 180 }, { "decay", 3000 }, { "tail", 1 }, { "mix", 55 } });
    return v;
    }();
    return v;
}

}} // namespace pump::catchfx
