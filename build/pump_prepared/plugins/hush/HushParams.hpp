// pump HUSH: parameters and factory presets (shared by the DSP and the UI).
#pragma once

#include "PumpParams.hpp"
#include "dsp/Tempo.hpp"
#include <vector>

namespace pump { namespace hush {

// Parameter indices. Symbols (first column of params()) never change once released; append only.
//   kReduction      how far the gate pulls a bin it takes for noise down (the floor of the gain), 0..60 dB.
//   kThreshold      the gate's threshold over the noise estimate (the learned profile, or the tracked floor), in dB;
//                   kTilt tilts it across frequency, dB per octave about 1 kHz.
//   kAttack/kRelease  how fast each bin's gain opens / closes (time smoothing); kFreqSmooth smooths the detection across
//                   neighbouring bins. Low values are the classic musical-noise "birdies", high values are clean.
//   kFftSize        512 .. 8192 samples at 48 kHz (doubled at 88.2 kHz and up, quadrupled from 176.4 kHz): not automatable
//                   (the latency is the window), switching fades out and in.
//   kAuto           with no learned profile, track the noise floor of every bin (its minimum over the last 3 s, so held notes aren't taken for noise).
//   kListen         Output, or Noise: the part the gate removed (the ghost).
//   kArtifacts      exaggerates musical noise: less smoothing, randomised thresholds, a hard on/off mask.
//   kSmear/kSmearTime  the kept spectrum rings on: per-bin magnitude hold with a decay time.
//   kFreeze/kFreezeLevel  holds the removed spectrum and keeps resynthesising it (an evolving drone), at FREEZE LEVEL.
//   kCrush          bins grouped in bands of N share one magnitude (blocky, lo-fi spectrum); 1 = off.
//   kScramble       randomises the phase of the output bins (whisper textures).
//   kTonal          -100: keep only the peaky tonal bins, +100: keep only the noisy bins.
//   kPumpDepth/kPumpSync/kPumpNote/kPumpRate  a gate on the reduction amount: it pumps on and off, on a note division of
//                   the host tempo or at a free rate. Depth 0 = off.
enum Param : int {
    kReduction = 0, kThreshold, kTilt, kAttack, kRelease, kFreqSmooth, kFftSize, kAuto, kListen, kArtifacts, kSmear, kSmearTime,
    kFreeze, kFreezeLevel, kCrush, kScramble, kTonal, kPumpDepth, kPumpSync, kPumpNote, kPumpRate, kMix, kOutGain, kBypass,
    kNumParams
};

constexpr int kNumSizes = 5;
constexpr int kSizeSamples[kNumSizes] = { 512, 1024, 2048, 4096, 8192 };   // at 44.1 / 48 kHz
static const char* const kSizeNames[] = { "512", "1024", "2048", "4096", "8192" };
static const char* const kListenNames[] = { "Output", "Noise" };

constexpr float kAttackMin = 0.5f, kAttackMax = 200.0f;
constexpr float kReleaseMin = 5.0f, kReleaseMax = 2000.0f;
constexpr float kSmearTimeMin = 20.0f, kSmearTimeMax = 4000.0f;
constexpr float kFreezeLevelMin = -60.0f, kFreezeLevelMax = 12.0f;
constexpr float kPumpRateMin = 0.1f, kPumpRateMax = 20.0f;
constexpr int kCrushMax = 64;

// The FFT size at a sample rate: the sizes are for 44.1 / 48 kHz, doubled from 88.2 kHz and quadrupled from 176.4 kHz so
// the times stay the same.
inline int sizeFor(double sr, int index)
{
    const int i = index < 0 ? 0 : (index >= kNumSizes ? kNumSizes - 1 : index);
    return kSizeSamples[i] * (sr >= 176000.0 ? 4 : (sr >= 88000.0 ? 2 : 1));
}

inline const std::vector<ParamSpec>& params()
{
    static const std::vector<ParamSpec> v = []() {
    std::vector<ParamSpec> v;
    const unsigned A = kPAutomatable;
    v.push_back({ "reduction", "Reduction", "Reduction", 0, 60, 12, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "threshold", "Threshold", "Threshold", -20, 20, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "tilt", "Tilt", "Tilt", -6, 6, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "attack", "Attack", "Attack", kAttackMin, kAttackMax, 8, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "release", "Release", "Release", kReleaseMin, kReleaseMax, 120, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "freq_smooth", "Freq Smooth", "Smooth", 0, 100, 40, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "fft_size", "FFT Size", "FFT", 0, kNumSizes - 1, 2, PUnit::None, PScale::Linear, kPInteger, kSizeNames, 1 });   // not automatable
    v.push_back({ "auto", "Auto Floor", "Auto", 0, 1, 1, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "listen", "Listen", "Listen", 0, 1, 0, PUnit::None, PScale::Linear, A | kPInteger, kListenNames, 1 });
    v.push_back({ "artifacts", "Artifacts", "Artifacts", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "smear", "Smear", "Smear", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "smear_time", "Smear Time", "Time", kSmearTimeMin, kSmearTimeMax, 400, PUnit::ms, PScale::Log, A, nullptr, 1 });
    v.push_back({ "freeze", "Freeze", "Freeze", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "freeze_level", "Freeze Level", "Level", kFreezeLevelMin, kFreezeLevelMax, -6, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "crush", "Bin Crush", "Crush", 1, kCrushMax, 1, PUnit::None, PScale::Log, A | kPInteger, nullptr, 1 });
    v.push_back({ "scramble", "Scramble", "Scramble", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "tonal", "Tonal / Noisy", "Tonal", -100, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "pump_depth", "Pump Depth", "Depth", 0, 100, 0, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "pump_sync", "Pump Sync", "Sync", 0, 1, 1, PUnit::None, PScale::Linear, A | kPBoolean, nullptr, 1 });
    v.push_back({ "pump_note", "Pump Division", "Division", 0, kNumNotes - 1, kNote8, PUnit::None, PScale::Linear, A | kPInteger, kNoteNames, 1 });
    v.push_back({ "pump_rate", "Pump Rate", "Rate", kPumpRateMin, kPumpRateMax, 2, PUnit::Hz, PScale::Log, A, nullptr, 1 });
    v.push_back({ "mix", "Mix", "Mix", 0, 100, 100, PUnit::Percent, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "out_gain", "Output Gain", "Output", -24, 24, 0, PUnit::dB, PScale::Linear, A, nullptr, 1 });
    v.push_back({ "bypass", "Bypass", "Bypass", 0, 1, 0, PUnit::None, PScale::Linear, A | kPBoolean | kPBypass, nullptr, 1 });
    return v;
    }();
    return v;
}

// Factory presets. FFT sizes: 0 = 512, 1 = 1024, 2 = 2048, 3 = 4096, 4 = 8192 (at 48 kHz). Notes: 8 = 1/8, 11 = 1/4.
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> v = []() {
    std::vector<Preset> v;
    auto F = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p) }); };
    auto C = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p), "CLEAN" }); };
    auto X = [&](const char* n, std::vector<PresetValue> p) { v.push_back({ n, std::move(p), "CREATIVE" }); };
    F("Default", {});
    C("Clean Hiss", { { "reduction", 24 }, { "threshold", 2 }, { "tilt", 1.5f }, { "attack", 5 }, { "release", 150 }, { "freq_smooth", 60 }, { "fft_size", 3 } });
    C("Tape Clean", { { "reduction", 18 }, { "threshold", 3 }, { "tilt", 1.0f }, { "attack", 8 }, { "release", 250 }, { "freq_smooth", 70 }, { "fft_size", 3 } });
    C("Gentle Room Tone", { { "reduction", 9 }, { "threshold", 0 }, { "tilt", -1.0f }, { "attack", 15 }, { "release", 400 }, { "freq_smooth", 80 }, { "fft_size", 4 } });
    X("Birdies", { { "reduction", 40 }, { "threshold", 4 }, { "attack", 0.5f }, { "release", 20 }, { "freq_smooth", 0 }, { "artifacts", 60 }, { "fft_size", 2 } });
    X("Underwater", { { "reduction", 36 }, { "threshold", 6 }, { "attack", 40 }, { "release", 600 }, { "freq_smooth", 20 }, { "fft_size", 0 }, { "artifacts", 45 }, { "smear", 55 }, { "smear_time", 600 }, { "crush", 3 } });
    X("Ghost (noise only)", { { "reduction", 40 }, { "threshold", 3 }, { "listen", 1 }, { "fft_size", 3 }, { "smear", 25 }, { "smear_time", 300 } });
    X("Spectral Bloom", { { "reduction", 30 }, { "attack", 100 }, { "release", 800 }, { "fft_size", 4 }, { "smear", 85 }, { "smear_time", 1800 }, { "scramble", 10 } });
    X("Frozen Air", { { "reduction", 45 }, { "listen", 1 }, { "fft_size", 4 }, { "freeze", 1 }, { "freeze_level", -3 }, { "mix", 80 } });
    X("Crushed Whisper", { { "reduction", 36 }, { "artifacts", 30 }, { "fft_size", 2 }, { "crush", 8 }, { "scramble", 70 }, { "tonal", 50 } });
    X("Tonal Only", { { "reduction", 20 }, { "freq_smooth", 20 }, { "fft_size", 3 }, { "tonal", -85 } });
    X("Pumping 1/8", { { "reduction", 36 }, { "release", 80 }, { "fft_size", 1 }, { "artifacts", 15 }, { "pump_depth", 100 }, { "pump_sync", 1 }, { "pump_note", 8 } });
    return v;
    }();
    return v;
}

}} // namespace pump::hush
