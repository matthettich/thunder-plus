// pump WARBLE: plugin (DSP side). Declared in a header so the UI can read its feeds directly.
#pragma once
#include "PumpPlugin.hpp"
#include "WarbleParams.hpp"
#include "WarbleEngine.hpp"
#include "dsp/Bypass.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::warble;

class PluginWarble : public PumpPlugin {
public:
    PluginWarble() : PumpPlugin(params().data(), kNumParams, &presets())
    {
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize());
        bypass.prepare(getSampleRate(), 1 << 14, (int)std::max<uint32_t>(getBufferSize(), 8192));
        reportLatency();
        testBloom = pump::testEnv("PUMP_TEST_BLOOM") != nullptr;
    }

    Engine engine;   // the UI reads its feeds (the bloom, the pitch, the speed)
    pump::MeterValue outPeak[2];

protected:
    const char* getLabel() const override { return "pump_warble"; }
    const char* getDescription() const override { return PUMP_PLUGIN_ABOUT; }

    void activate() override
    {
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize());
        bypass.prepare(getSampleRate(), 1 << 14, (int)std::max<uint32_t>(getBufferSize(), 8192));
        bloomSeen = bloomEdges.load(std::memory_order_acquire);
        reportLatency();
    }
    // hosts (CLAP especially) read the latency right after activation, before the first block
    void reportLatency()
    {
        setLatency((uint32_t)engine.latency());
        bypass.setLatency(engine.latency());
    }

    // The BLOOM button is a momentary parameter: every rising edge counts, so a click that is up again before the next
    // block still fires (the value alone would read 0 by then).
    void setParameterValue(uint32_t index, float value) override
    {
        if (index == (uint32_t)kBloom && value >= 0.5f && pv(kBloom) < 0.5f) bloomEdges.fetch_add(1, std::memory_order_release);
        PumpPlugin::setParameterValue(index, value);
    }

    void sync()
    {
        Settings s;
        s.wow = pv(kWow);
        s.wowRate = pv(kWowRate);
        s.sync = pv(kSync) >= 0.5f;
        s.note = (int)pv(kWowNote);
        s.flutter = pv(kFlutter);
        s.flutterRate = pv(kFlutterRate);
        s.drift = pv(kDrift);
        s.driftSpeed = pv(kDriftSpeed);
        s.stereo = pv(kStereo);
        s.saturation = pv(kSaturation);
        s.tone = pv(kTone);
        s.hiss = pv(kHiss);
        s.dropouts = pv(kDropouts);
        s.age = pv(kAge);
        s.bloomOn = pv(kBloomOn) >= 0.5f;
        s.bloomTime = pv(kBloomTime);
        s.stop = pv(kStop) >= 0.5f;
        s.stopTime = pv(kStopTime);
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
        engine.setTransport(transport());
        const uint32_t edges = bloomEdges.load(std::memory_order_acquire);
        if (edges != bloomSeen)
        {
            bloomSeen = edges;
            sync();   // BLOOM ON is written just before the BLOOM edge: apply it now so this press can never be dropped
            if (pv(kBypass) < 0.5f) engine.triggerBloom();   // (presses before the block count as one: the ramp restarts)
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
            if (testBloom)   // headless screenshots: a bloom every 14 s
            {
                testClock += n;
                if (testClock >= (uint64_t)(14.0 * getSampleRate())) { testClock = 0; engine.triggerBloom(); }
            }
            bypass.capture(l, r, n);
            // a NaN / Inf from upstream would otherwise circulate in the line (the bypass path, captured above,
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
    std::atomic<uint32_t> bloomEdges { 0 };
    uint32_t bloomSeen = 0;
    bool testBloom = false;
    uint64_t testClock = 0;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWarble)
};

END_NAMESPACE_DISTRHO
