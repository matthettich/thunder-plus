// pump ZIP: plugin (DSP side). Declared in a header so the UI can read its feeds and play its keyboard directly. A
// loaded sound is a state holding a file path ("file"), read and cut into spectra in setState (not the audio thread) the
// way FREEZE does it, and kept until the plugin goes (the audio thread may still read an old one).
#pragma once
#include "dsp/Retained.hpp"
#include "PumpPlugin.hpp"
#include "ZipParams.hpp"
#include "ZipEngine.hpp"
#include "dsp/Wav.hpp"
#include <mutex>

START_NAMESPACE_DISTRHO

using namespace pump::zip;

class PluginZip : public PumpPlugin {
public:
    PluginZip() : PumpPlugin(params().data(), kNumParams, &presets(), 1)
    {
        Builtins::get().retain();
        if (pump::testEnv("PUMP_TEST_NOTES") || pump::testEnv("PUMP_RENDER_DIR") || pump::testEnv("PUMP_WAIT_SOURCES")) { Builtins::get().start(); Builtins::get().waitReady(); }
        sync();
        engine.prepare(getSampleRate(), (int)getBufferSize()); outLimit.prepare(getSampleRate());
        if (const char* n = pump::testEnv("PUMP_TEST_NOTES")) testNotes = n;
    }

    // gain staging, as FREEZE's: VOLUME 0 dB is a typical voice at about -20 dBFS RMS
    static constexpr float kTrimDb = -8.0f;
    Engine engine;
    pump::SafetyLimiter outLimit;
    pump::synth::NoteQueue keys;
    pump::MeterValue outPeak[2];

    const Spectra* soundNow() const { return now.load(std::memory_order_acquire); }
    std::string fileInfo() const { std::lock_guard<std::mutex> g(lock); return info; }

    ~PluginZip() override { Builtins::get().release(); }

protected:
    const char* getLabel() const override { return "pump_zip"; }
    const char* getDescription() const override { return PUMP_PLUGIN_ABOUT; }

    void initState(uint32_t index, State& state) override
    {
        if (index < kPumpNumStates) { PumpPlugin::initState(index, state); return; }
        state.key = "file"; state.label = "Sound"; state.defaultValue = ""; state.hints = kStateIsFilenamePath;
    }
    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, "file") != 0) { PumpPlugin::setState(key, value); return; }
        path = value ? value : "";
        std::shared_ptr<Spectra> s;
        std::string inf;
        try   // setState() must never throw into the host
        {
            if (!path.empty())
            {
                const pump::WavData w = pump::readWav(path, (size_t)(48000.0 * 30.0));
                if (!w.ok()) inf = "couldn't load: " + w.error;
                else
                {
                    const size_t n = std::min(w.channels[0].size(), (size_t)(w.sampleRate * 20.0));
                    std::vector<float> mono(n, 0.0f);
                    for (const auto& c : w.channels) for (size_t i = 0; i < n; ++i) mono[i] += c[i] / (float)w.channels.size();
                    std::string nm = path;
                    const size_t sl = nm.find_last_of("/\\"); if (sl != std::string::npos) nm = nm.substr(sl + 1);
                    s = makeSpectra(mono, w.sampleRate, nm, (int)pv(kRoot));
                    inf = nm;
                }
            }
        }
        catch (...) { s.reset(); inf = "couldn't load the file"; }
        files.publish(std::move(s));   // the audio thread picks it up at its next block; the old one is freed later
        std::lock_guard<std::mutex> g(lock);
        info = inf;
    }
    String getState(const char* key) const override
    {
        if (std::strcmp(key, "file") == 0) return String(path.c_str());
        return PumpPlugin::getState(key);
    }

    // the built-in sounds are made when a plugin is first activated (not when a host only creates one to read it)
    void activate() override { Builtins::get().start(); sync(); engine.prepare(getSampleRate(), (int)getBufferSize()); outLimit.prepare(getSampleRate()); }

    void sync()
    {
        engine.setSettings(makeSettings([this](int i) { return pv((uint32_t)i); }, kTrimDb));
        rootNow = (int)pv(kRoot);   // a file's root is ROOT (its spectra keep the note they were cut with; ROOT is read again here)
    }
    void pickSource()
    {
        const int a = (int)pv(kSource);
        const Spectra* f = files.acquire();   // every block: acknowledges the file the audio thread now uses
        if (f && f->root != rootNow) const_cast<Spectra*>(f)->root = rootNow;   // only the audio thread reads root
        const Spectra* S = a == 0 ? f : Builtins::get().source(a);
        now.store(S, std::memory_order_release);
        engine.setSource(S);
    }

    void run(const float**, float** outputs, uint32_t frames, const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        const pump::DenormalGuard dg;
        engine.setTransport(transport());
        if (takeAnyChanged())
        {
            for (uint32_t i = 0; i < (uint32_t)kNumParams; ++i) takeChanged(i);
            sync();
        }
        pickSource();
        if (!testNotes.empty() && (testClock += frames) > (uint64_t)(0.3 * getSampleRate()))
        {
            for (const char* p = testNotes.c_str(); *p; ) { const int v = std::atoi(p); if (v > 0 && v < 128) keys.push((uint8_t)v, 100); while (*p && *p != ',') ++p; if (*p) ++p; }
            testNotes.clear();
        }
        keys.drain([&](uint8_t note, uint8_t vel) { engine.uiNote(note, vel); });
        uint32_t done = 0, ev = 0;
        while (done < frames)
        {
            const uint32_t n = std::min<uint32_t>(frames - done, 256u);
            int nm = 0;
            while (ev < midiEventCount && midiEvents[ev].frame < done + n)
            {
                const MidiEvent& m = midiEvents[ev++];
                if (m.size < 1 || m.size > 3 || nm >= 512) continue;
                midi[nm++] = { m.frame >= done ? m.frame - done : 0u, m.data[0], m.size > 1 ? m.data[1] : (uint8_t)0, m.size > 2 ? m.data[2] : (uint8_t)0 };
            }
            float* l = outputs[0] + done;
            float* r = outputs[1] + done;
            engine.process(l, r, (int)n, midi, nm);
            outLimit.process(l, r, (int)n);
            float pl = 0.0f, pr = 0.0f;
            for (uint32_t i = 0; i < n; ++i) { pl = std::max(pl, std::fabs(l[i])); pr = std::max(pr, std::fabs(r[i])); }
            outPeak[0].setMax(pl); outPeak[1].setMax(pr);
            done += n;
        }
    }

private:
    pump::synth::Midi midi[512] = {};
    std::string path, info, testNotes;
    pump::Retained<Spectra> files;   // the loaded sound (freed once the audio thread has moved on)
    std::atomic<const Spectra*> now { nullptr };
    int rootNow = 60;   // ROOT, for a loaded file (audio thread)
    mutable std::mutex lock;
    uint64_t testClock = 0;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginZip)
};

END_NAMESPACE_DISTRHO
