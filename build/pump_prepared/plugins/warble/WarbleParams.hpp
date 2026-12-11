// pump WARBLE: parameters and factory presets (shared by the DSP and the UI).
#pragma once

#include "PumpParams.hpp"
#include "dsp/Tempo.hpp"
#include <vector>

namespace pump { namespace warble {

// Parameter indices. Symbols (first column of params()) never change once released; append only.
//   kWow / kWowRate      slow pitch drift of the tape (a capstan that is not quite round): depth, and 0.1-4 Hz; with kSync
//                        the rate is a note division of the host tempo (kWowNote).
//   kFlutter / kFlutterRate   fast wobble, 4-20 Hz.
//   kDrift / kDriftSpeed      smooth random wandering of the pitch: depth and how often it picks a new direction.
//   kStereo              0: the same warble on both channels, 100: each channel warbles on its own.
//   kSaturation          soft tape saturation with a mild head bump. kTone: bandwidth loss, a low-pass sweeping down and
//                        a slight high-pass. kHiss: filtered noise. kDropouts: random short level dips that darken.
//   kAge                 one knob that pushes wow, flutter, drift, saturation, bandwidth loss, hiss and dropouts together.
//   kBloomOn / kBloom    BLOOM: while BLOOM ON is set, the modulation depths, the stereo width, the wet amount and a filter
//                        opening ramp up from nearly nothing to their set values when kBloom fires (a momentary,
//                        host-automatable button: a rising edge restarts it; it is not part of presets, undo or A/B).
//   kBloomTime           1-64 bars of the host tempo with kSync, else seconds.
//   kStop / kStopTime    the tape stops (the pitch slows to nothing) over STOP TIME and starts again when released.
enum Param : int {
    kWow = 0, kWowRate, kSync, kWowNote, kFlutter, kFlutterRate, kDrift, kDriftSpeed, kStereo, kSaturation, kTone, kHiss,
    kDropouts, kAge, kBloomOn, kBloom, kBloomTime, kStop, kStopTime, kMix, kOutGain, kBypass,
    kNumParams
};

constexpr float kWowRateMin = 0.1f, kWowRateMax = 4.0f;
constexpr float kFlutterRateMin = 4.0f, kFlutterRateMax = 20.0f;
constexpr float kDriftSpeedMin = 0.05f, kDriftSpeedMax = 2.0f;
constexpr float kBloomMin = 1.0f, kBloomMax = 64.0f;
constexpr float kStopMin = 0.1f, kStopMax = 8.0f;

inline const std::vector<ParamSpec>& params()
{
    static const std::vector<ParamSpec> v = []() {
    std::vector<ParamSpec> v;
    const unsigned A = kPAutomatable;
    // every control glides (the buttons start ramps), so all stay automatable
    v.push_back({ "wow", "Wow", "Wow", 0, 100, 25, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "wow_rate", "Wow Rate", "Rate", kWowRateMin, kWowRateMax, 0.6f, PUnit::Hz, PScale::Log, A, nullptr, 1 });
    v.push_back({ "sync", "Sync", "Sync", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "wow_note", "Wow Note", "Note", 0, kNumNotes - 1, kNote2, PUnit::None, PScale::Linear, A | kPInteger, kNoteNames, 1 });
    v.push_back({ "flutter", "Flutter", "Flutter", 0, 100, 20, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "flutter_rate", "Flutter Rate", "Rate", kFlutterRateMin, kFlutterRateMax, 9, PUnit::Hz, PScale::Log, A, nullptr, 1 });
    v.push_back({ "drift", "Drift", "Drift", 0, 100, 30, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "drift_speed", "Drift Speed", "Speed", kDriftSpeedMin, kDriftSpeedMax, 0.4f, PUnit::Hz, PScale::Log, A, nullptr, 1 });
    v.push_back({ "stereo", "Stereo", "Stereo", 0, 100, 40, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "saturation", "Saturation", "Satur", 0, 100, 25, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "tone", "Tone", "Tone", 0, 100, 20, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "hiss", "Hiss", "Hiss", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "dropouts", "Dropouts", "Dropouts", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "age", "Age", "Age", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "bloom_on", "Bloom On", "Bloom", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "bloom", "Bloom Trigger", "Bloom", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean | kPNoUndo, nullptr, 1 });
    v.push_back({ "bloom_time", "Bloom Time", "Time", kBloomMin, kBloomMax, 8, PUnit::None, PScale::Log, A, nullptr, 1 });
    v.push_back({ "stop", "Tape Stop", "Stop", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean | kPNoUndo, nullptr, 1 });
    v.push_back({ "stop_time", "Stop Time", "Time", kStopMin, kStopMax, 1.5f, PUnit::Seconds, PScale::Log, A, nullptr, 1 });
    v.push_back({ "mix", "Mix", "Mix", 0, 100, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "out_gain", "Output Gain", "Output", -24, 24, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "bypass", "Bypass", "Bypass", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean | kPBypass, nullptr, 1 });
    return v;
    }();
    return v;
}

// Factory presets. Notes: 11 1/4, 14 1/2, 16 1/1, 17 2/1. BLOOM ON presets come in at full strength until BLOOM fires.
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> v = []() {
    std::vector<Preset> v;
    auto F = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p) }); };
    auto S = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p), "SUBTLE" }); };
    auto D = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p), "DREAM" }); };
    auto W = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p), "WORN" }); };
    F("Default", {});
    S("Subtle Wow", { { "wow", 14 }, { "wow_rate", 0.5f }, { "flutter", 6 }, { "drift", 12 }, { "stereo", 25 }, { "saturation", 12 }, { "tone", 10 }, { "mix", 100 } });
    S("Clean Cassette", { { "wow", 18 }, { "wow_rate", 0.8f }, { "flutter", 14 }, { "flutter_rate", 7 }, { "drift", 10 }, { "stereo", 20 }, { "saturation", 22 }, { "tone", 28 }, { "hiss", 8 } });
    S("Slow Reel", { { "wow", 30 }, { "wow_rate", 0.25f }, { "flutter", 4 }, { "drift", 35 }, { "drift_speed", 0.15f }, { "stereo", 55 }, { "saturation", 18 }, { "tone", 16 }, { "mix", 85 } });
    D("Come Up", { { "wow", 55 }, { "wow_rate", 0.45f }, { "flutter", 30 }, { "flutter_rate", 6 }, { "drift", 60 }, { "drift_speed", 0.3f }, { "stereo", 85 }, { "saturation", 30 }, { "tone", 24 }, { "bloom_on", 1 }, { "bloom_time", 16 }, { "sync", 1 }, { "wow_note", 14 } });
    D("Melting Cassette", { { "wow", 78 }, { "wow_rate", 0.35f }, { "flutter", 42 }, { "flutter_rate", 5 }, { "drift", 70 }, { "drift_speed", 0.2f }, { "stereo", 70 }, { "saturation", 45 }, { "tone", 55 }, { "hiss", 18 }, { "dropouts", 25 }, { "age", 30 } });
    D("Seasick", { { "wow", 85 }, { "wow_rate", 0.18f }, { "flutter", 10 }, { "drift", 55 }, { "drift_speed", 0.12f }, { "stereo", 100 }, { "saturation", 20 }, { "tone", 30 }, { "mix", 100 } });
    D("Warm Dissolve", { { "wow", 40 }, { "wow_rate", 0.3f }, { "flutter", 20 }, { "drift", 65 }, { "drift_speed", 0.25f }, { "stereo", 90 }, { "saturation", 38 }, { "tone", 45 }, { "mix", 70 }, { "bloom_on", 1 }, { "bloom_time", 12 } });
    D("Dream Reel", { { "wow", 50 }, { "wow_rate", 0.4f }, { "flutter", 16 }, { "flutter_rate", 8 }, { "drift", 50 }, { "drift_speed", 0.35f }, { "stereo", 100 }, { "saturation", 26 }, { "tone", 36 }, { "hiss", 6 }, { "mix", 80 } });
    D("Slow Bloom", { { "wow", 65 }, { "wow_rate", 0.2f }, { "flutter", 25 }, { "flutter_rate", 5 }, { "drift", 75 }, { "drift_speed", 0.18f }, { "stereo", 100 }, { "saturation", 34 }, { "tone", 40 }, { "bloom_on", 1 }, { "bloom_time", 32 }, { "sync", 1 }, { "wow_note", 16 } });
    W("Broken Pocket Player", { { "wow", 62 }, { "wow_rate", 1.4f }, { "flutter", 58 }, { "flutter_rate", 11 }, { "drift", 40 }, { "drift_speed", 0.7f }, { "stereo", 15 }, { "saturation", 55 }, { "tone", 62 }, { "hiss", 24 }, { "dropouts", 40 }, { "age", 35 } });
    W("Old Dub", { { "wow", 34 }, { "wow_rate", 0.7f }, { "flutter", 26 }, { "drift", 30 }, { "stereo", 30 }, { "saturation", 60 }, { "tone", 50 }, { "hiss", 14 }, { "dropouts", 12 }, { "age", 20 }, { "mix", 100 } });
    return v;
    }();
    return v;
}

}} // namespace pump::warble
