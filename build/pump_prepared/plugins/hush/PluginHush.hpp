// pump HUSH: plugin (DSP side). Declared in a header so the UI can read its feeds directly.
#pragma once
#include "PumpPlugin.hpp"
#include "HushParams.hpp"
#include "HushEngine.hpp"
#include "dsp/Bypass.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::hush;

class PluginHush : public PumpPlugin {
public:
    PluginHush() : PumpPlugin(params().data(), kNumParams, &presets(), 1)
    {
        prepareAll();
    }

    Engine engine;   // the UI reads its feeds (the spectrum, the noise estimate, the threshold, the gain)
    pump::MeterValue outPeak[2];

    // The LEARN and CLEAR keys (never host parameters: the profile is saved as the "profile" state instead)
    void setLearn(bool on) { engine.setLearn(on); }
    void clearProfile() { engine.clearProfile(); }

protected:
    const char* getLabel() const override { return "pump_hush"; }
    const char* getDescription() const override { return PUMP_PLUGIN_ABOUT; }

    void initState(uint32_t index, State& state) override
    {
        if (index < kPumpNumStates) { PumpPlugin::initState(index, state); return; }
        state.key = "profile";
        state.defaultValue = "";
        state.label = "Noise profile";
        state.hints = 0;
    }
    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, "profile") == 0) { engine.setProfileText(value ? value : ""); return; }
        PumpPlugin::setState(key, value);
    }
    String getState(const char* key) const override
    {
        if (std::strcmp(key, "profile") == 0) return String(const_cast<Engine&>(engine).profileText().c_str());
        return PumpPlugin::getState(key);
    }

    void activate() override { prepareAll(); }

    void prepareAll()
    {
        const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;
        engine.setSettings(settings());
        engine.prepare(sr, (int)getBufferSize());
        bypass.prepare(sr, Engine::latencyFor(sr, kNumSizes - 1) + 8, (int)std::max<uint32_t>(getBufferSize(), 8192));
        lastLatency = engine.latency();
        bypass.setLatency(lastLatency);
        setLatency((uint32_t)lastLatency);   // hosts (CLAP especially) read the latency right after activation
    }

    Settings settings() const
    {
        Settings s;
        s.reduction = pv(kReduction); s.threshold = pv(kThreshold); s.tilt = pv(kTilt);
        s.attack = pv(kAttack); s.release = pv(kRelease); s.freqSmooth = pv(kFreqSmooth);
        s.fft = (int)pv(kFftSize); s.autoFloor = pv(kAuto) >= 0.5f; s.listen = (int)pv(kListen);
        s.artifacts = pv(kArtifacts); s.smear = pv(kSmear); s.smearTime = pv(kSmearTime);
        s.freeze = pv(kFreeze) >= 0.5f; s.freezeLevel = pv(kFreezeLevel);
        s.crush = (int)pv(kCrush); s.scramble = pv(kScramble); s.tonal = pv(kTonal);
        s.pumpDepth = pv(kPumpDepth); s.pumpSync = pv(kPumpSync) >= 0.5f; s.pumpNote = (int)pv(kPumpNote); s.pumpRate = pv(kPumpRate);
        s.mix = pv(kMix); s.outDb = pv(kOutGain);
        return s;
    }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        const pump::DenormalGuard dg;
        if (takeAnyChanged())
        {
            for (uint32_t i = 0; i < (uint32_t)kNumParams; ++i) takeChanged(i);
            engine.setSettings(settings());
        }
        engine.setTransport(transport());
        float* L = outputs[0];
        float* R = outputs[1];
        if (L != inputs[0]) std::memcpy(L, inputs[0], sizeof(float) * frames);
        if (R != inputs[1]) std::memcpy(R, inputs[1], sizeof(float) * frames);
        const bool bypassed = pv(kBypass) >= 0.5f;

        uint32_t done = 0;
        while (done < frames)
        {
            const uint32_t end = std::min<uint32_t>(frames, done + 4096);
            const int n = (int)(end - done);
            float* l = L + done;
            float* r = R + done;
            bypass.capture(l, r, n);
            // a NaN / Inf from upstream would otherwise sit in the spectra for good (the bypass path, captured above,
            // stays a plain pass-through)
            pump::sanitizeBlock(l, n);
            pump::sanitizeBlock(r, n);
            engine.process(l, r, n);
            const int lat = engine.latency();
            if (lat != lastLatency) { lastLatency = lat; bypass.setLatency(lat); setLatency((uint32_t)lat); }
            bypass.apply(l, r, n, bypassed);
            float pl = 0.0f, pr = 0.0f;
            for (int i = 0; i < n; ++i) { pl = std::max(pl, std::fabs(l[i])); pr = std::max(pr, std::fabs(r[i])); }
            outPeak[0].setMax(pl); outPeak[1].setMax(pr);
            done = end;
        }
    }

private:
    pump::BypassMixer bypass;
    int lastLatency = 0;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginHush)
};

END_NAMESPACE_DISTRHO
