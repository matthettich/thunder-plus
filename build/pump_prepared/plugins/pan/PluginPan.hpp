// pump PAN: plugin (DSP side). Declared in a header so the UI can read its feeds directly.
#pragma once
#include "PumpPlugin.hpp"
#include "PanParams.hpp"
#include "PanEngine.hpp"
#include "dsp/Bypass.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::pan;

class PluginPan : public PumpPlugin {
public:
    PluginPan() : PumpPlugin(params().data(), kNumParams, &presets())
    {
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize());
        bypass.prepare(getSampleRate(), 1 << 10, (int)std::max<uint32_t>(getBufferSize(), 8192));
        reportLatency();
    }

    Engine engine;   // the UI reads its feeds (the position, the LFO, the follower)
    pump::MeterValue outPeak[2];

protected:
    const char* getLabel() const override { return "pump_pan"; }
    const char* getDescription() const override { return PUMP_PLUGIN_ABOUT; }

    void activate() override
    {
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize());
        bypass.prepare(getSampleRate(), 1 << 10, (int)std::max<uint32_t>(getBufferSize(), 8192));
        reportLatency();
    }
    // hosts (CLAP especially) read the latency right after activation, before the first block
    void reportLatency()
    {
        setLatency((uint32_t)engine.latency());
        bypass.setLatency(engine.latency());
    }

    void sync()
    {
        Settings s;
        s.mode = (int)pv(kMode);
        s.shape = (int)pv(kShape);
        s.sync = pv(kSync) >= 0.5f;
        s.rate = pv(kRate);
        s.note = (int)pv(kNote);
        s.phase = pv(kPhase);
        s.depth = pv(kDepth);
        s.center = pv(kCenter);
        s.smooth = pv(kSmooth);
        s.envAmount = pv(kEnvAmount);
        s.retrig = pv(kRetrig) >= 0.5f;
        s.threshold = pv(kThreshold);
        s.lock = pv(kLock) >= 0.5f;
        s.bassKeep = pv(kBassKeep);
        s.law = (int)pv(kLaw);
        s.mix = pv(kMix);
        s.outDb = pv(kOutGain);
        engine.setSettings(s);
    }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        const pump::DenormalGuard dg;
        if (takeAnyChanged())
        {
            for (uint32_t i = 0; i < (uint32_t)kNumParams; ++i) takeChanged(i);
            sync();
        }
        float* L = outputs[0];
        float* R = outputs[1];
        if (L != inputs[0]) std::memcpy(L, inputs[0], sizeof(float) * frames);
        if (R != inputs[1]) std::memcpy(R, inputs[1], sizeof(float) * frames);

        uint32_t done = 0;
        while (done < frames)
        {
            const uint32_t end = std::min<uint32_t>(frames, done + 4096);
            const int n = (int)(end - done);
            float* l = L + done;
            float* r = R + done;
            // the transport of each piece: the song position moves on by what was already processed
            pump::Transport tr = transport();
            if (tr.valid && tr.playing) tr.ppq += (double)done / getSampleRate() * tr.bpm / 60.0;
            engine.setTransport(tr);
            bypass.capture(l, r, n);
            // a NaN / Inf from upstream would otherwise circulate in the delay lines (the bypass path, captured above,
            // stays a plain pass-through)
            pump::sanitizeBlock(l, n);
            pump::sanitizeBlock(r, n);
            engine.process(l, r, n);
            bypass.apply(l, r, n, pv(kBypass) >= 0.5f);
            float pl = 0.0f, pr = 0.0f;
            for (int i = 0; i < n; ++i) { pl = std::max(pl, std::fabs(l[i])); pr = std::max(pr, std::fabs(r[i])); }
            outPeak[0].setMax(pl); outPeak[1].setMax(pr);
            done = end;
        }
    }

private:
    pump::BypassMixer bypass;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginPan)
};

END_NAMESPACE_DISTRHO
