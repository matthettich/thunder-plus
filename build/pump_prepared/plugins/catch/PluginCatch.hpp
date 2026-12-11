// pump CATCH: plugin (DSP side). Declared in a header so the UI can read its feeds directly.
#pragma once
#include "PumpPlugin.hpp"
#include "CatchParams.hpp"
#include "CatchEngine.hpp"
#include "dsp/Bypass.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::catchfx;

class PluginCatch : public PumpPlugin {
public:
    PluginCatch() : PumpPlugin(params().data(), kNumParams, &presets())
    {
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize());
        bypass.prepare(getSampleRate(), 64, (int)std::max<uint32_t>(getBufferSize(), 8192));
        setLatency(0); bypass.setLatency(0);
    }

    Engine engine;   // the UI reads its feeds
    pump::MeterValue outPeak[2];

protected:
    const char* getLabel() const override { return "pump_catch"; }
    const char* getDescription() const override { return PUMP_PLUGIN_ABOUT; }

    void activate() override
    {
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize());
        bypass.prepare(getSampleRate(), 64, (int)std::max<uint32_t>(getBufferSize(), 8192));
        setLatency(0); bypass.setLatency(0);
    }

    void sync()
    {
        Settings s;
        s.timeMs = pv(kTime);
        s.sync = pv(kSync) >= 0.5f;
        s.note = (int)pv(kDivision);
        s.duty = pv(kDuty);
        s.decayMs = pv(kDecay);
        s.sense = pv(kSense);
        s.mix = pv(kMix);
        s.outDb = pv(kOutGain);
        s.tail = pv(kTail) >= 0.5f;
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
        engine.setTransport(transport());
        float* L = outputs[0];
        float* R = outputs[1];
        if (L != inputs[0]) std::memcpy(L, inputs[0], sizeof(float) * frames);
        if (R != inputs[1]) std::memcpy(R, inputs[1], sizeof(float) * frames);

        const bool byp = pv(kBypass) >= 0.5f;
        const bool tail = pv(kTail) >= 0.5f;
        uint32_t done = 0;
        while (done < frames)
        {
            const uint32_t end = std::min<uint32_t>(frames, done + 4096);
            const int n = (int)(end - done);
            float* l = L + done;
            float* r = R + done;
            bypass.capture(l, r, n);
            pump::sanitizeBlock(l, n);
            pump::sanitizeBlock(r, n);
            engine.process(l, r, n, byp);
            // with TAIL the engine itself passes the dry and lets the held loop ring out; otherwise the plain bypass
            bypass.apply(l, r, n, byp && !tail);
            float pl = 0.0f, pr = 0.0f;
            for (int i = 0; i < n; ++i) { pl = std::max(pl, std::fabs(l[i])); pr = std::max(pr, std::fabs(r[i])); }
            outPeak[0].setMax(pl); outPeak[1].setMax(pr);
            done = end;
        }
    }

private:
    pump::BypassMixer bypass;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginCatch)
};

END_NAMESPACE_DISTRHO
