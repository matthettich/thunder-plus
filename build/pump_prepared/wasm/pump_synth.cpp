// pump's instruments in WebAssembly: MONO, POLY, COIL, ORBIT, FOLD, GLOSS, TRACT, STRIKE, BOING, X0X, LIFE, FREEZE, WOB, ACID, KIT,
// MODAL, PHASE, PRISM, VECTOR, ZIP and BREAK behind one C interface, for Thunder Plus's synth engines.
//
// Each Synth<Name> below runs its plugin's own DSP side, plugins/<name>/<Name>Dsp.hpp (the settings from the
// parameters, the output trim, the engine and the safety limiter: the code the plugin runs, not a copy), on SynthBase,
// which does what the plugin's run() does around it: 256-sample chunks with the MIDI messages that fall in each.
// tests/parity_synth.cpp checks each against its plugin.
//
// Thunder Plus renders a note at a time today (the note's audio becomes the pad's sound, re-pitched for the others),
// but nothing here assumes that: an instance plays any MIDI it is given, so the same build can run live in a worklet.
//
// Build: wasm/build.sh builds this into pump-synth.wasm next to pump.wasm (no threads: -DPUMP_SYNC_KERNELS=1).
//
// Interface (all exported, "C"):
//   psyn_types()                         number of instrument types (21); ids are the Type enum's order: mono, poly, coil, orbit, fold, gloss, tract, strike, boing, x0x, life, freeze, wob,
//                                        acid, kit, modal, phase, prism, vector, zip, break
//   psyn_nparams(type)                   parameter count (parameter i is params()[i] of that plugin)
//   psyn_stage()                         float[512]: write a new instance's values here before psyn_new (values not
//                                        written are the parameter's default: psyn_new clears the stage after use)
//   psyn_new(type, sr)                   an instance (an opaque handle >= 0, wasm/Handles.hpp) with the staged
//                                        values, prepared; -1 on failure. A freed instance's handle is refused
//   psyn_free(h)
//   psyn_values(h)                       float[nparams]: the instance's requested values; write, then psyn_commit(h)
//   psyn_commit(h)                       applies the values that changed (clamped as a host's setParameterValue)
//   psyn_midi(h, frame, status, d1, d2)  queues a MIDI message for the next psyn_process, at sample `frame` of it
//                                        (at most 512 a call; later ones are dropped)
//   psyn_out(ch)                         float[4096] output buffers: 0 = L, 1 = R
//   psyn_process(h, n)                   n <= 4096 samples into psyn_out(0/1), playing the queued messages
//   psyn_latency(h)                      the latency the plugin reports (samples): MONO's half-band decimator
//   psyn_tempo(h, bpm)                   the host's tempo (WOB's synced wobble, ACID's, ZIP's and BREAK's clocks; 120 until set)
//   psyn_warm(units)                     makes up to `units` of FREEZE's built-in spectra (see freezewarm); returns how many
//                                        of the seven are not ready (0: all are)
//   psyn_warm_type(type, units)          the same for the instruments with sounds of their own to make: FREEZE and ZIP (their spectra:
//                                        psyn_warm), PRISM (the analysed built-in sources one plays) and BREAK (the breaks one plays), a slice
//                                        of work a call; returns how many are not ready (0: all are). Other types: 0
//   psyn_buf(n)                          float[n] to write a sound into (mono, at most 192000 * 40 samples), then:
//   psyn_file_slot(h, slot, n, sr)       hands the first n samples of psyn_buf (at sample rate sr) to instance h's File source, as
//                                        the plugin does with a loaded file (n <= 0 clears it: the File source is silent again):
//                                          FREEZE (slot 0)    cut into spectra (PluginFreeze::setState: its first 20 s, ROOT its note)
//                                          ZIP (slot 0)       the same spectra (PluginZip::setState); SOURCE 0 (File) plays them
//                                          PRISM (slot 0, 1)  analysed (PluginPrism::setState's analyse(), first 20 s) as File A
//                                                             (slot 0: SOURCE A 0) or File B (slot 1: SOURCE B 1)
//                                          BREAK (slot 0)     the break (PluginBreak::setState: first 30 s, mono on both sides, fewer
//                                                             than 64 samples is no sound); FILE LENGTH (file_bars) says how many bars it is,
//                                                             so its tempo, and the engine cuts it into its 16 slices from that
//                                        Other types, or a slot a type has not got: ignored. The analysis runs here, on the calling
//                                        thread, before it returns (the plugins run it in setState, off the audio thread): FREEZE's and
//                                        ZIP's spectra and PRISM's analysis cost about as much as one built-in source (tens to a few
//                                        hundred ms for 20 s of sound); BREAK's is a copy. So call it from the host's loader, not
//                                        between psyn_process calls on a live audio thread. The sound is kept until the next call
//                                        (or psyn_free); instances do not share it. Not thread-safe against psyn_process on h.
//   psyn_file(h, n, sr)                  psyn_file_slot(h, 0, n, sr) (the first interface, FREEZE's File source; still works)
//
// ACID, KIT, MODAL, PHASE, PRISM, VECTOR, ZIP and BREAK (added for Thunder Plus) are the plugins' own DSP the same way. Left out
// of the web side on purpose: ACID's and BREAK's step sequencers (their pattern parameters are staged and read as the plugin does,
// the sequencer is off, the tracker plays them). BREAK's File source takes a mono sound (psyn_buf is mono).
#include <limits>
#include <atomic>
#include <mutex>
#if defined(__wasm__) && !defined(__wasm_threads__)
// wasi has no threads, so no std::mutex: SING's engine (PRISM's sources render with it, for FREEZE) keeps one for its
// lyrics, set from another thread in the plugin. Nothing here is on another thread: a lock that does nothing.
namespace std {
struct mutex { void lock() {} void unlock() {} bool try_lock() { return true; } };
// likewise no std::thread: FREEZE's, ZIP's, PRISM's and BREAK's background builders (FreezeSources.hpp, PrismSources.hpp, BreakSounds.hpp)
// are compiled in because their engines' headers include them, but nothing here starts one: the sources are made by
// freezewarm, prismwarm and breakwarm below, on this thread
class thread { public: thread() {} template <class F> explicit thread(F&&) {} bool joinable() const { return false; } void join() {} };
namespace this_thread { template <class D> inline void sleep_for(const D&) {} }
}
#endif
#include "Handles.hpp"
#include "../plugins/mono/MonoDsp.hpp"
#include "../plugins/poly/PolyDsp.hpp"
#include "../plugins/coil/CoilDsp.hpp"
#include "../plugins/orbit/OrbitParams.hpp"
#include "../plugins/orbit/OrbitEngine.hpp"
#include "../plugins/fold/FoldParams.hpp"
#include "../plugins/fold/FoldEngine.hpp"
#include "../plugins/gloss/GlossParams.hpp"
#include "../plugins/gloss/GlossEngine.hpp"
#include "../plugins/tract/TractParams.hpp"
#include "../plugins/tract/TractEngine.hpp"
#include "../plugins/strike/StrikeParams.hpp"
#include "../plugins/strike/StrikeEngine.hpp"
#include "../plugins/boing/BoingParams.hpp"
#include "../plugins/boing/BoingEngine.hpp"
#include "../plugins/x0x/X0xParams.hpp"
#include "../plugins/x0x/X0xEngine.hpp"
#include "../plugins/life/LifeParams.hpp"
#include "../plugins/life/LifeEngine.hpp"
#include "../plugins/freeze/FreezeParams.hpp"
#include "../plugins/freeze/FreezeEngine.hpp"
#include "../plugins/prism/PrismAudio.hpp"
#include "../plugins/wob/WobParams.hpp"
#include "../plugins/wob/WobEngine.hpp"
#include "../plugins/acid/AcidParams.hpp"
#include "../plugins/acid/AcidEngine.hpp"
#include "../plugins/kit/KitParams.hpp"
#include "../plugins/kit/KitEngine.hpp"
#include "../plugins/modal/ModalParams.hpp"
#include "../plugins/modal/ModalEngine.hpp"
#include "../plugins/phase/PhaseParams.hpp"
#include "../plugins/phase/PhaseEngine.hpp"
#include "../plugins/prism/PrismEngine.hpp"
#include "../plugins/vector/VectorParams.hpp"
#include "../plugins/vector/VectorEngine.hpp"
#include "../plugins/zip/ZipParams.hpp"
#include "../plugins/zip/ZipEngine.hpp"
#include "../plugins/break/BreakParams.hpp"
#include "../plugins/break/BreakEngine.hpp"
#include <algorithm>
#include <memory>

#if defined(__wasm__)
 #define PUMP_API extern "C" __attribute__((visibility("default"), used))
#else
 #define PUMP_API extern "C"
#endif

namespace pumpsynth {

using pump::ParamSpec;
constexpr int kMaxBlock = 4096, kStage = 512, kMaxEvents = 512, kChunk = 256;

// (the newer types are kT<Name>: a plugin's own parameter names (FOLD's kFold) must not be hidden by these)
enum Type : int { kMono = 0, kPoly, kCoil, kOrbit, kTFold, kTGloss, kTTract, kTStrike, kTBoing, kTX0x, kTLife, kTFreeze, kTWob, kTAcid, kTKit, kTModal, kTPhase, kTPrism, kTVector, kTZip, kTBreak, kNumTypes };

inline const std::vector<ParamSpec>& specsOf(int type)
{
    switch (type)
    {
    case kMono: return pump::mono::params();
    case kPoly: return pump::poly::params();
    case kOrbit: return pump::orbit::params();
    case kTFold: return pump::fold::params();
    case kTGloss: return pump::gloss::params();
    case kTTract: return pump::tract::params();
    case kTStrike: return pump::strike::params();
    case kTBoing: return pump::boing::params();
    case kTX0x: return pump::x0x::params();
    case kTLife: return pump::life::params();
    case kTFreeze: return pump::freeze::params();
    case kTWob: return pump::wob::params();
    case kTAcid: return pump::acid::params();
    case kTKit: return pump::kit::params();
    case kTModal: return pump::modal::params();
    case kTPhase: return pump::phase::params();
    case kTPrism: return pump::prism::params();
    case kTVector: return pump::vector::params();
    case kTZip: return pump::zip::params();
    case kTBreak: return pump::brk::params();
    default: return pump::coil::params();
    }
}

// PumpPlugin without DPF: values with change flags, as the plugins read them on the audio thread, and the MIDI queue.
class SynthBase {
public:
    SynthBase(int t, double rate) : type(t), specs(specsOf(t).data()), numParams((int)specsOf(t).size()), sr(rate)
    {
        values.resize((size_t)numParams); requested.resize((size_t)numParams);
        for (int i = 0; i < numParams; ++i) values[(size_t)i] = requested[(size_t)i] = specs[i].def;
    }
    virtual ~SynthBase() {}
    virtual void activate() = 0;
    virtual void sync() = 0;
    virtual void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) = 0;
    virtual int latency() const { return 0; }
    virtual void tempo(double) {}   // the host's tempo (WOB's wobble); the rest ignore it
    virtual void file(int, const float*, int, double, const char*) {}   // a sound of the host's for File source `slot` (FREEZE, ZIP, PRISM A/B, BREAK); the rest ignore it

    void commit()
    {
        for (int i = 0; i < numParams; ++i)
            if (requested[(size_t)i] != values[(size_t)i] || !(requested[(size_t)i] == requested[(size_t)i]))
            {
                if (specs[i].flags & pump::kPOutput) continue;
                values[(size_t)i] = requested[(size_t)i] = specs[i].clamp(requested[(size_t)i]);
                anyChanged = true;
            }
    }
    void queue(int frame, int status, int d1, int d2)
    {
        if (nq >= kMaxEvents) return;
        // a frame is within one call (< kMaxBlock): a wild one would wait forever and fill the queue, note-offs too
        frame = std::max(0, std::min(frame, kMaxBlock - 1));
        q[nq++] = { (uint32_t)frame, (uint8_t)status, (uint8_t)(d1 & 0x7F), (uint8_t)(d2 & 0x7F) };
    }
    // The plugin's run(): settings first (when a value changed), then 256-sample chunks with the messages in each.
    void run(float* L, float* R, int frames)
    {
        const pump::DenormalGuard dg;
        if (anyChanged) { anyChanged = false; sync(); }
        // stable insertion sort by offset, in place (std::stable_sort allocates a buffer on every block with an event);
        // the queue is short (kMaxEvents) and nearly always in order already
        for (int i = 1; i < nq; ++i)
        {
            const pump::synth::Midi m = q[i];
            int j = i;
            while (j > 0 && m.offset < q[j - 1].offset) { q[j] = q[j - 1]; --j; }
            q[j] = m;
        }
        int done = 0, ev = 0;
        while (done < frames)
        {
            const int n = std::min(frames - done, kChunk);
            int nm = 0;
            while (ev < nq && (int)q[ev].offset < done + n)
            {
                const pump::synth::Midi& m = q[ev++];
                chunk[nm++] = { m.offset >= (uint32_t)done ? m.offset - (uint32_t)done : 0u, m.status, m.d1, m.d2 };
            }
            render(L + done, R + done, n, chunk, nm);
            done += n;
        }
        // messages past the end (a frame >= frames) wait for the next call, at their frame less this call's length
        int k = 0;
        for (; ev < nq; ++ev) { pump::synth::Midi m = q[ev]; m.offset -= (uint32_t)frames; q[k++] = m; }
        nq = k;
    }

    const int type;
    const ParamSpec* specs;
    const int numParams;
    std::vector<float> requested;   // psyn_values(): written by the host, applied by commit()

protected:
    float pv(int i) const { return values[(size_t)i]; }
    double getSampleRate() const { return sr; }
    int getBufferSize() const { return kMaxBlock; }

    std::vector<float> values;
    bool anyChanged = true;
    double sr;
    pump::synth::Midi q[kMaxEvents] = {}, chunk[kMaxEvents] = {};
    int nq = 0;
};

// Each instrument below runs its plugin's own DSP side (plugins/<name>/<Name>Dsp.hpp: the settings, the trim, the
// engine and the output limiter), on SynthBase instead of PumpPlugin. tests/parity_synth.cpp checks each against its
// plugin.
// ---------------------------------------------------------------- MONO
class SynthMono : public pump::mono::MonoDsp<SynthBase> {
public:
    explicit SynthMono(double rate) : MonoDsp(kMono, rate) {}
    void activate() override { prepareDsp(); anyChanged = false; }
    int latency() const override { return engine.latency(); }
    void sync() override { syncSettings(); }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { renderChunk(l, r, n, ev, nev); }
};

// ---------------------------------------------------------------- POLY
class SynthPoly : public pump::poly::PolyDsp<SynthBase> {
public:
    explicit SynthPoly(double rate) : PolyDsp(kPoly, rate) {}
    void activate() override { prepareDsp(); anyChanged = false; }
    void sync() override { syncSettings(); }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { renderChunk(l, r, n, ev, nev); }
};

// ---------------------------------------------------------------- COIL (no KICK key, no test notes)
class SynthCoil : public pump::coil::CoilDsp<SynthBase> {
public:
    explicit SynthCoil(double rate) : CoilDsp(kCoil, rate) {}
    void activate() override { prepareDsp(); anyChanged = false; }
    void sync() override { syncSettings(); }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { renderChunk(l, r, n, ev, nev); }
};

// ---------------------------------------------------------------- ORBIT (no OrbitDsp split: PluginOrbit's sync() and
// the body of its run(), the engine then the safety limiter on each 256-sample chunk; keep in step with PluginOrbit.hpp)
class SynthOrbit : public SynthBase {
public:
    explicit SynthOrbit(double rate) : SynthBase(kOrbit, rate) {}
    static constexpr float kTrimDb = -4.0f;   // PluginOrbit::kTrimDb
    // the engine's prepare() starts its voices afresh (their envelopes too): the settings again after it, as the plugin's
    // first run() does (its parameters are still flagged as changed after activate())
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::orbit;
        Settings s;
        s.system = (int)pv(kSystem); s.chaos = pv(kChaos) * 0.01; s.sync = pv(kSync) * 0.01; s.axis = pv(kAxis) * 0.01; s.width = pv(kWidth) * 0.01;
        s.drive = pv(kDrive) * 0.01; s.cutoff = pv(kCutoff); s.reso = pv(kReso) * 0.01; s.keytrack = pv(kKeytrack) * 0.01;
        s.envCut = pv(kEnvCut) * 0.01; s.envChaos = pv(kEnvChaos) * 0.01;
        s.modA = pv(kModA) * 0.001; s.modD = pv(kModD) * 0.001; s.modS = pv(kModS) * 0.01; s.modR = pv(kModR) * 0.001;
        s.driftRate = pv(kDriftRate); s.driftPitch = pv(kDriftPitch) * 0.01; s.driftCut = pv(kDriftCut) * 0.01; s.driftChaos = pv(kDriftChaos) * 0.01;
        s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
        s.velocity = pv(kVelocity) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode); s.glide = pv(kGlide);
        s.octave = (int)pv(kOctave); s.fine = pv(kFine);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::orbit::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- FOLD (PluginFold.hpp's sync() and run() body: keep in step)
class SynthFold : public SynthBase {
public:
    explicit SynthFold(double rate) : SynthBase(kTFold, rate) {}
    static constexpr float kTrimDb = 2.0f;   // PluginFold::kTrimDb
    // the engine's prepare() starts its voices afresh: the settings again after it, as the plugin's first run() does
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::fold;
        Settings s;
        s.shape = pv(kShape) * 0.01; s.modWave = (int)pv(kModWaveP); s.modRatio = pv(kModRatio); s.modDetune = pv(kModDetune);
        s.fm = pv(kFmIndex) * 0.01; s.am = pv(kAmDepth) * 0.01; s.modFold = pv(kModFold) * 0.01;
        s.fold = pv(kFold) * 0.01; s.symmetry = pv(kSymmetry) * 0.01; s.edge = pv(kEdge) * 0.01; s.stages = (int)pv(kStages);
        s.gateMode = (int)pv(kGateModeP); s.gateOpen = pv(kGateOpen) * 0.01; s.vactrol = pv(kVactrol) * 0.01; s.gateReso = pv(kGateReso) * 0.01;
        s.funcMode = (int)pv(kFuncModeP); s.rise = pv(kRise) * 0.001; s.fall = pv(kFall) * 0.001; s.funcGate = pv(kFuncGate) * 0.01;
        s.funcFold = pv(kFuncFold) * 0.01; s.funcFm = pv(kFuncFm) * 0.01; s.funcPitch = pv(kFuncPitch);
        s.randRate = pv(kRandRate); s.randSmooth = pv(kRandSmooth) * 0.01; s.randFold = pv(kRandFold) * 0.01; s.randFm = pv(kRandFm) * 0.01; s.randPitch = pv(kRandPitch);
        s.velocity = pv(kVelocity) * 0.01; s.spread = pv(kSpread) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode);
        s.glide = pv(kGlide); s.octave = (int)pv(kOctave); s.fine = pv(kFine);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::fold::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- GLOSS (PluginGloss.hpp's sync() and run() body: keep in step)
class SynthGloss : public SynthBase {
public:
    explicit SynthGloss(double rate) : SynthBase(kTGloss, rate) {}
    // the engine's prepare() starts its voices afresh: the settings again after it, as the plugin's first run() does
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    int latency() const override { return engine.latency(); }
    void sync() override
    {
        using namespace pump::gloss;
        Settings s;
        s.machine = (int)pv(kMachine); s.a = pv(kA) * 0.01; s.b = pv(kB) * 0.01; s.c = pv(kC) * 0.01; s.d = pv(kD) * 0.01;
        s.tune = pv(kTune); s.pitchEnv = pv(kPitchEnv); s.pitchTime = pv(kPitchTime) * 0.001; s.glide = pv(kGlide); s.mode = (int)pv(kMode);
        s.filterType = (int)pv(kFilterType); s.cutoff = pv(kCutoff); s.res = pv(kRes) * 0.01; s.filterEnv = pv(kFilterEnv) * 0.01;
        s.filterDecay = pv(kFilterDecay) * 0.001; s.keyTrack = pv(kKeyTrack) * 0.01;
        s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001; s.velAmp = pv(kVelAmp) * 0.01;
        s.drive = pv(kDrive) * 0.01; s.driveType = (int)pv(kDriveType); s.crushBits = pv(kCrushBits); s.crushRate = pv(kCrushRate); s.width = pv(kWidth) * 0.01;
        s.lfoShape = (int)pv(kLfoShape); s.lfoRate = pv(kLfoRate); s.lfoDepth = pv(kLfoDepth) * 0.01; s.lfoDest = (int)pv(kLfoDest);
        s.bendRange = pv(kBendRange); s.volumeDb = pv(kVolume);
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::gloss::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- TRACT (PluginTract.hpp's sync() and run() body: keep in step)
class SynthTract : public SynthBase {
public:
    explicit SynthTract(double rate) : SynthBase(kTTract, rate) {}
    static constexpr float kTrimDb = -5.0f;   // PluginTract::kTrimDb
    // the engine's prepare() starts its voices afresh: the settings again after it, as the plugin's first run() does
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::tract;
        Settings s;
        s.vowel = pv(kVowel) * 0.01; s.motion = pv(kMotion) * 0.01; s.motionRate = pv(kMotionRate); s.size = pv(kSize) * 0.01;
        s.tense = pv(kTense) * 0.01; s.breath = pv(kBreath) * 0.01; s.vibrato = pv(kVibrato) * 0.01; s.vibRate = pv(kVibRate); s.jitter = pv(kJitter) * 0.01;
        s.singers = (int)pv(kSingers); s.detune = pv(kDetune); s.sizeSpread = pv(kSizeSpread) * 0.01; s.vowelSpread = pv(kVowelSpread) * 0.01;
        s.spread = pv(kSpread) * 0.01; s.bright = pv(kBright) * 0.01;
        s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
        s.velocity = pv(kVelocity) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode); s.glide = pv(kGlide); s.octave = (int)pv(kOctave);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::tract::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- STRIKE (PluginStrike.hpp's sync() and run() body: keep in step)
class SynthStrike : public SynthBase {
public:
    explicit SynthStrike(double rate) : SynthBase(kTStrike, rate) {}
    static constexpr float kTrimDb = 1.0f;   // PluginStrike::kTrimDb
    // the engine's prepare() starts its voices afresh: the settings again after it, as the plugin's first run() does
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::strike;
        Settings s;
        for (int p = 0; p < kPads; ++p)
        {
            PadSettings& q = s.pad[p];
            q.engine = (int)pv(pp(p, kEngine)); q.pitch = pv(pp(p, kPitch)); q.decay = pv(pp(p, kDecay)) * 0.001; q.tone = pv(pp(p, kTone)) * 0.01;
            q.a = pv(pp(p, kCharA)) * 0.01; q.b = pv(pp(p, kCharB)) * 0.01; q.bend = pv(pp(p, kBend)); q.bendTime = pv(pp(p, kBendTime)) * 0.001;
            q.noise = pv(pp(p, kNoise)) * 0.01; q.level = pv(pp(p, kLevel)); q.pan = pv(pp(p, kPan)) * 0.01;
        }
        s.choke = pv(kChoke) >= 0.5f; s.velocity = pv(kVelocity) * 0.01; s.drive = pv(kDrive) * 0.01; s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::strike::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- BOING (PluginBoing.hpp's sync() and run() body: keep in step)
class SynthBoing : public SynthBase {
public:
    explicit SynthBoing(double rate) : SynthBase(kTBoing, rate) {}
    static constexpr float kTrimDb = -2.0f;   // PluginBoing::kTrimDb
    // the engine's prepare() starts its voices afresh: the settings again after it, as the plugin's first run() does
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::boing;
        Settings s;
        for (int p = 0; p < kPads; ++p)
        {
            PadSettings& q = s.pad[p];
            q.tank = (int)pv(pp(p, kTank)); q.wave = (int)pv(pp(p, kWave)); q.blend = pv(pp(p, kBlend)) * 0.01; q.pitch = pv(pp(p, kPitch));
            q.decay = pv(pp(p, kDecay)) * 0.001; q.harmonic = pv(pp(p, kHarmonic)) * 0.01; q.spread = pv(pp(p, kSpread)) * 0.01; q.drip = pv(pp(p, kDrip));
            q.bend = pv(pp(p, kBend)); q.bendTime = pv(pp(p, kBendTime)) * 0.001; q.noise = pv(pp(p, kNoise)) * 0.01; q.noiseTone = pv(pp(p, kNoiseTone)) * 0.01;
            q.click = pv(pp(p, kClick)) * 0.01; q.hits = (int)pv(pp(p, kHits)); q.level = pv(pp(p, kLevel)); q.pan = pv(pp(p, kPan)) * 0.01; q.send = pv(pp(p, kSend)) * 0.01;
        }
        s.tankModel = (int)pv(kTankModel); s.tankDecay = pv(kTankDecay); s.tankLevel = pv(kTankLevel) * 0.01; s.choke = pv(kChoke) >= 0.5f;
        s.velocity = pv(kVelocity) * 0.01; s.drive = pv(kDrive) * 0.01; s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::boing::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- X0X (PluginX0x.hpp's sync() and run() body: keep in step)
class SynthX0x : public SynthBase {
public:
    explicit SynthX0x(double rate) : SynthBase(kTX0x, rate) {}
    // the engine's prepare() starts its voices afresh: the settings again after it, as the plugin's first run() does
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::x0x;
        Settings s;
        for (int i = 0; i < kInstr; ++i)
        {
            InstrSettings& q = s.in[i];
            q.machine = (int)pv(ip(i, kMachine)); q.tune = pv(ip(i, kTune)); q.decay = pv(ip(i, kDecay)) * 0.01; q.tone = pv(ip(i, kTone)) * 0.01;
            q.snap = pv(ip(i, kSnap)) * 0.01; q.levelDb = pv(ip(i, kLevel)); q.pan = pv(ip(i, kPan)) * 0.01;
        }
        s.accent = pv(kAccent) * 0.01; s.drive = pv(kDrive) * 0.01; s.volumeDb = pv(kVolume); s.velocity = pv(kVelocity) * 0.01;
        s.accentVel = (int)pv(kAccentVel); s.seqMode = (int)pv(kSeqMode); s.length = (int)pv(kSeqLength); s.rate = (int)pv(kSeqRate);
        s.swing = pv(kSwing) * 0.01;
        s.pattern = patternFrom([this](int i) { return pv((uint32_t)i); });
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.setTransport(tr); engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); tr.ppq += n * tr.bpm / 60.0 / sr; }

private:
    pump::x0x::Engine engine;
    pump::SafetyLimiter outLimit;
    pump::Transport tr;   // stopped: a host that isn't playing (the sequencer is off in Thunder Plus)
};

// ---------------------------------------------------------------- LIFE (PluginLife.hpp's sync() and run() body: keep in step;
// a stopped host, so the grid waits: in Thunder Plus the tracker plays its tones, C-4 up the white keys)
class SynthLife : public SynthBase {
public:
    explicit SynthLife(double rate) : SynthBase(kTLife, rate) {}
    static constexpr float kTrimDb = +2.0f;   // PluginLife::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::life;
        Settings s;
        s.volumeDb = pv(kVolume) + kTrimDb; s.drive = pv(kDrive) * 0.01; s.fmAll = pv(kFmAll) * 0.01; s.decayAll = pv(kDecayAll) * 0.01;
        s.pitchRange = pv(kPitchRange); s.lfoRate = pv(kLfoRate); s.lfoDepth = pv(kLfoDepth) * 0.01; s.width = pv(kWidth) * 0.01;
        s.mode = (int)pv(kMode); s.rate = (int)pv(kRate); s.length = (int)pv(kLength); s.offset = (int)pv(kOffset); s.sens = pv(kSens) * 0.01;
        s.xWrap = (int)pv(kXWrap); s.yWrap = (int)pv(kYWrap); s.colour = (int)pv(kColour); s.cols = (int)pv(kCols); s.rows = (int)pv(kRows);
        s.rule = (int)pv(kRule); s.trigger = (int)pv(kTrigger); s.pattern = (int)pv(kPattern); s.reseed = pv(kReseed) >= 0.5f;
        s.shift = pv(kShift); s.grain = pv(kGrain) * 0.001; s.time = pv(kTime) * 0.001; s.feedback = pv(kFeedback) * 0.01;
        s.filter = pv(kFilter) * 0.01; s.fxDecay = pv(kFxDecay) * 0.001; s.mix = pv(kMix) * 0.01;
        s.fmLoop = pv(kFmLoop) >= 0.5f;
        for (int t = 0; t < kTones; ++t)
        {
            ToneSettings& o = s.tone[t];
            o.pitch = pv(tone(t, kTPitch)); o.kick = pv(tone(t, kTKick)) * 0.01; o.fm = pv(tone(t, kTFm)) * 0.01; o.ring = pv(tone(t, kTRing)) * 0.01;
            o.decay = pv(tone(t, kTDecay)) * 0.001; o.level = pv(tone(t, kTLevel)) * 0.01; o.mute = pv(tone(t, kTMute)) >= 0.5f;
            o.fxSend = pv(fxSend(t)) * 0.01;
        }
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.setTransport(tr); engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); tr.ppq += n * tr.bpm / 60.0 / sr; }

private:
    pump::life::Engine engine;
    pump::SafetyLimiter outLimit;
    pump::Transport tr;
};

// ---------------------------------------------------------------- FREEZE's built-in spectra. They are PRISM's sounds
// (PrismAudio.hpp) cut into spectra as FreezeSources.hpp does, but with no threads here: about a second's work in all
// (33 to 406 ms a source), shared by every FREEZE in the instance and kept. psyn_new builds none of it. psyn_warm(units)
// does a bounded slice (a unit: one 256-sample engine block, or one 4096-point FFT frame; about 0.1 ms in Chrome), the
// source the newest FREEZE asked for first: a host calls it a few units per audio callback while a FREEZE exists (the
// web worklet), or to the end off its audio thread (a native host). A note on a source that is not ready yet finishes
// that one source there and then, as the first note did before (deb07d3): an offline render that never warms still
// plays. Built with PUMP_FREEZE_EAGER=1, psyn_new builds all seven at once instead (e43ee10's behaviour).
// Single-threaded: call psyn_warm and psyn_process from the same thread.
#ifndef PUMP_FREEZE_EAGER
#define PUMP_FREEZE_EAGER 0
#endif
namespace freezewarm {
constexpr int kIds = pump::freeze::kNumSources;   // 1..7 are built in (0 is File)
inline const int* roots() { static const int r[8] = { 60, 57, 48, 60, 45, 45, 69, 43 }; return r; }   // the notes they were played at
struct Slot {
    std::unique_ptr<pump::prism::detail::BuiltinJob> audio;
    std::unique_ptr<pump::freeze::SpectraBuilder> spec;
    std::shared_ptr<pump::freeze::Spectra> done;
};
inline Slot* slots() { static Slot s[kIds]; return s; }
inline std::atomic<int>& wanted() { static std::atomic<int> w{1}; return w; }
inline bool valid(int id) { return id >= 1 && id < kIds && id <= 7; }
// up to `units` of source `id`'s work; returns the units used
inline int stepOne(int id, int units)
{
    Slot& z = slots()[id];
    int used = 0;
    if (z.done || units <= 0) return 0;
    if (!z.spec)
    {
        if (!z.audio) z.audio = pump::prism::detail::builtinJob(id, 48000.0);
        const int before = z.audio->unitsLeft();
        const bool fin = z.audio->step(units);
        used += std::max(1, before - z.audio->unitsLeft());
        if (!fin) return used;
        z.spec = std::make_unique<pump::freeze::SpectraBuilder>(z.audio->take(), 48000.0, pump::freeze::kSourceNames[id], roots()[id]);
        z.audio.reset();
        return std::max(used, units);   // the builder's set-up (its tables) counts as the rest of this call
    }
    const int before = z.spec->unitsLeft();
    if (z.spec->step(units - used)) { z.done = z.spec->take(); z.spec.reset(); }
    used += std::max(1, before - (z.spec ? z.spec->unitsLeft() : 0));
    return used;
}
inline const pump::freeze::Spectra* get(int id)   // finishes `id` now if it is not ready
{
    if (!valid(id)) return nullptr;
    Slot& z = slots()[id];
    while (!z.done) stepOne(id, 1 << 20);
    return z.done.get();
}
inline const pump::freeze::Spectra* ready(int id) { return valid(id) ? slots()[id].done.get() : nullptr; }   // nullptr while not ready
inline int left()   // sources not ready
{
    int n = 0;
    for (int id = 1; id < kIds; ++id) if (valid(id) && !slots()[id].done) ++n;
    return n;
}
inline int warm(int units)
{
    const int w = wanted();
    if (valid(w)) units -= stepOne(w, units);
    for (int id = 1; id < kIds && units > 0; ++id) if (valid(id)) units -= stepOne(id, units);
    return left();
}
} // namespace freezewarm

// ---------------------------------------------------------------- FREEZE (PluginFreeze.hpp's sync() and run() body: keep in
// step). The built-in sources are freezewarm's, above. The File source (0) is the host's sound, handed over by psyn_file.
class SynthFreeze : public SynthBase {
public:
    explicit SynthFreeze(double rate) : SynthBase(kTFreeze, rate) { if (PUMP_FREEZE_EAGER) while (freezewarm::warm(1 << 30) > 0) {} }   // all seven, to the end (warm() can stop at a stage's end)
    static constexpr float kTrimDb = -8.0f;   // PluginFreeze::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::freeze;
        Settings s;
        s.position = pv(kPosition) * 0.01; s.speed = pv(kSpeed) * 0.01; s.spray = pv(kSpray) * 0.01; s.grains = (int)pv(kGrains); s.blur = pv(kBlur) * 0.01;
        s.root = (int)pv(kRoot); s.track = pv(kTrack) * 0.01; s.stretch = pv(kStretch) * 0.01; s.tilt = pv(kTilt) * 0.01; s.shimmer = pv(kShimmer) * 0.01;
        s.low = pv(kLow); s.high = pv(kHigh); s.phase = pv(kPhase) * 0.01; s.width = pv(kWidth) * 0.01;
        s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
        s.velocity = pv(kVelocity) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode); s.glide = pv(kGlide); s.octave = (int)pv(kOctave);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
        if (freezewarm::valid((int)pv(kSource))) freezewarm::wanted() = (int)pv(kSource);   // warmed first
    }
    // FILE (owner, 1 Nov): a sound of the host's, cut into spectra as PluginFreeze::setState does (mono, its first 20 s,
    // ROOT the note it is at); SOURCE 0 (File) plays it
    void file(int slot, const float* x, int n, double rate, const char* name) override
    {
        if (slot != 0) return;
        if (!x || n <= 0 || !(rate > 1000.0)) { fileSp.reset(); return; }
        const size_t m = std::min((size_t)n, (size_t)(rate * 20.0));
        fileSp = pump::freeze::makeSpectra(std::vector<float>(x, x + m), rate, name ? name : "File", (int)pv(pump::freeze::kRoot));
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override
    {
        const int a = (int)pv(pump::freeze::kSource);
        if (a == 0 && fileSp && fileSp->root != (int)pv(pump::freeze::kRoot)) fileSp->root = (int)pv(pump::freeze::kRoot);   // ROOT is read again (the plugin's rootNow)
        // a built-in source is finished here only when it is about to be heard (a note on in this block, or voices still
        // sounding); a silent block leaves it to psyn_warm, so a FREEZE that only exists costs nothing on the audio thread
        const pump::freeze::Spectra* sp = fileSp.get();
        if (a != 0)
        {
            bool need = engine.voicesNow() > 0;
            for (int i = 0; i < nev && !need; ++i) need = (ev[i].status & 0xF0) == 0x90 && ev[i].d2 > 0;
            sp = need ? source(a) : freezewarm::ready(a);
        }
        engine.setSource(sp);
        engine.process(l, r, n, ev, nev); outLimit.process(l, r, n);
    }

private:
    static const pump::freeze::Spectra* source(int id) { return freezewarm::get(id); }
    std::shared_ptr<pump::freeze::Spectra> fileSp;
    pump::freeze::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- WOB (PluginWob.hpp's sync() and run() body: keep in step).
// Its wobble follows the tempo: psyn_tempo() sets it (the host's, 120 until then); the transport is stopped, so the
// wobble runs free at that tempo, as in a host that isn't playing.
class SynthWob : public SynthBase {
public:
    explicit SynthWob(double rate) : SynthBase(kTWob, rate) {}
    static constexpr float kTrimDb = -8.5f;   // PluginWob::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void tempo(double bpm) override { if (bpm > 1.0 && bpm < 1000.0) tr.bpm = bpm; }
    void sync() override
    {
        using namespace pump::wob;
        Settings s;
        s.octave = (int)pv(kOctave); s.tune = pv(kTune); s.shape = pv(kShape) * 0.01; s.partials = (int)pv(kPartials);
        s.tilt = pv(kTilt) * 0.01; s.oddEven = pv(kOddEven) * 0.01; s.stretch = pv(kStretch) * 0.01;
        s.filterMode = (int)pv(kFilterMode); s.cutoff = pv(kCutoff); s.res = pv(kRes) * 0.01; s.filterEnv = pv(kFilterEnv);
        s.filterDecay = pv(kFilterDecay) * 0.001; s.keyTrack = pv(kKeyTrack) * 0.01;
        s.vowel = pv(kVowel) * 0.01; s.formant = pv(kFormant) * 0.01; s.combFreq = pv(kCombFreq) * 0.01; s.comb = pv(kComb) * 0.01;
        s.detune = pv(kDetune); s.width = pv(kWidth) * 0.01; s.sub = pv(kSub) * 0.01; s.subOct = (int)pv(kSubOct);
        s.wobSync = pv(kWobSync) >= 0.5f; s.wobDiv = (int)pv(kWobDiv); s.wobRate = pv(kWobRate); s.wobShape = (int)pv(kWobShape);
        s.wobRetrig = pv(kWobRetrig) >= 0.5f; s.wobPhase = pv(kWobPhase) * 0.01; s.wobSmooth = pv(kWobSmooth) * 0.01;
        s.wobDelay = pv(kWobDelay); s.wobFade = pv(kWobFade); s.wobDepth = pv(kWobDepth) * 0.01; s.wheel = pv(kWheel) * 0.01;
        s.wobCut = pv(kWobCut); s.wobVowel = pv(kWobVowel) * 0.01; s.wobComb = pv(kWobComb) * 0.01; s.wobAmp = pv(kWobAmp) * 0.01; s.wobPitch = pv(kWobPitch);
        s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
        s.glide = pv(kGlide); s.legato = pv(kLegato) >= 0.5f; s.drive = pv(kDrive) * 0.01; s.volumeDb = pv(kVolume) + kTrimDb;
        s.shapeB = pv(kShapeB) * 0.01; s.tiltB = pv(kTiltB) * 0.01; s.morph = pv(kMorph) * 0.01; s.wobMorph = pv(kWobMorph) * 0.01;
        s.inharm = pv(kInharm) * 0.01; s.spray = pv(kSpray) * 0.01; s.drift = pv(kDrift) * 0.01; s.driftRate = pv(kDriftRate);
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.setTransport(tr); engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::wob::Engine engine;
    pump::SafetyLimiter outLimit;
    pump::Transport tr;
};

// ---------------------------------------------------------------- ACID (PluginAcid.hpp's sync() and run() body: keep in step).
// A stopped host that Thunder Plus sets the tempo of; the plugin's step sequencer (SEQ MODE) is left to the host: Thunder Plus
// holds it Off (the tracker is the sequencer), and a MIDI note plays the voice (overlapping notes slide, a hard note accents).
class SynthAcid : public SynthBase {
public:
    explicit SynthAcid(double rate) : SynthBase(kTAcid, rate) {}
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    int latency() const override { return engine.latency(); }
    void tempo(double bpm) override { if (bpm > 1.0 && bpm < 1000.0) tr.bpm = bpm; }
    void sync() override
    {
        using namespace pump::acid;
        Settings s;
        s.model = (int)pv(kModel); s.tune = pv(kTune); s.wave = pv(kWave) * 0.01; s.cutoff = pv(kCutoff); s.res = pv(kRes) * 0.01;
        s.envMod = pv(kEnvMod) * 0.01; s.decay = pv(kDecay) * 0.001; s.accent = pv(kAccent) * 0.01; s.slide = pv(kSlide) * 0.001;
        s.drive = pv(kDrive) * 0.01; s.volumeDb = pv(kVolume);
        s.attack = pv(kAttack) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001; s.pw = pv(kPw) * 0.01;
        s.sub = pv(kSub) * 0.01; s.noise = pv(kNoise) * 0.01; s.detune = pv(kDetune); s.osc2 = pv(kOsc2) * 0.01; s.keyTrack = pv(kKeyTrack) * 0.01;
        s.accentVel = (int)pv(kAccentVel); s.lfoShape = (int)pv(kLfoShape); s.lfoRate = pv(kLfoRate); s.lfoPitch = pv(kLfoPitch) * 0.01;
        s.lfoCutoff = pv(kLfoCutoff) * 0.01; s.lfoPw = pv(kLfoPw) * 0.01; s.bendRange = pv(kBendRange); s.slope = (int)pv(kSlope);
        s.seqMode = (int)pv(kSeqMode); s.rate = (int)pv(kSeqRate); s.swing = pv(kSwing) * 0.01; s.gateLen = pv(kGateLen) * 0.01;
        s.transpose = (int)pv(kTranspose);
        s.pattern = patternFrom([this](int i) { return pv((uint32_t)i); });
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override
    {
        engine.setPreview(false); engine.setTransport(tr); engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); tr.ppq += n * tr.bpm / 60.0 / sr;
    }

private:
    pump::acid::Engine engine;
    pump::SafetyLimiter outLimit;
    pump::Transport tr;
};

// ---------------------------------------------------------------- KIT (PluginKit.hpp's sync() and run() body: keep in step).
// Its eight pads play from MIDI note 48 (Renoise's C-4) up the white keys, and the General MIDI drum notes below them.
class SynthKit : public SynthBase {
public:
    explicit SynthKit(double rate) : SynthBase(kTKit, rate) {}
    static constexpr float kTrimDb = -3.0f;   // PluginKit::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::kit;
        Settings s;
        for (int p = 0; p < kPads; ++p)
        {
            PadSettings& q = s.pad[p];
            q.model = (int)pv(pp(p, kModel)); q.tune = pv(pp(p, kTune)); q.decay = pv(pp(p, kDecay)) * 0.001; q.pitch = pv(pp(p, kPitch));
            q.pdecay = pv(pp(p, kPitchDecay)) * 0.001; q.tone = pv(pp(p, kTone)) * 0.01; q.noise = pv(pp(p, kNoise)) * 0.01; q.click = pv(pp(p, kClick)) * 0.01;
            q.chr = pv(pp(p, kChar)) * 0.01; q.drive = pv(pp(p, kDrive)) * 0.01; q.levelDb = pv(pp(p, kLevel)); q.pan = pv(pp(p, kPan)) * 0.01;
        }
        s.kitDrive = pv(kKitDrive) * 0.01; s.velocity = pv(kVelocity) * 0.01; s.humanize = pv(kHumanize) * 0.01; s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::kit::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- MODAL (PluginModal.hpp's sync() and run() body: keep in step)
class SynthModal : public SynthBase {
public:
    explicit SynthModal(double rate) : SynthBase(kTModal, rate) {}
    static constexpr float kTrimDb = 3.0f;   // PluginModal::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::modal;
        Settings s;
        s.model = (int)pv(kModel); s.modes = (int)pv(kModes); s.material = pv(kMaterial) * 0.01; s.decay = pv(kDecay); s.damp = pv(kDamp);
        s.bright = pv(kBright) * 0.01; s.stretch = pv(kStretch) * 0.01; s.position = pv(kPosition) * 0.01; s.exciter = (int)pv(kExciter);
        s.hardness = pv(kHardness) * 0.01; s.noise = pv(kNoise) * 0.01; s.pressure = pv(kPressure) * 0.01; s.vibrato = pv(kVibrato) * 0.01;
        s.vibRate = pv(kVibRate); s.velocity = pv(kVelocity) * 0.01; s.spread = pv(kSpread) * 0.01; s.voices = (int)pv(kVoices);
        s.voiceMode = (int)pv(kVoiceMode); s.glide = pv(kGlide); s.octave = (int)pv(kOctave);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::modal::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- PHASE (PluginPhase.hpp's sync() and run() body: keep in step)
class SynthPhase : public SynthBase {
public:
    explicit SynthPhase(double rate) : SynthBase(kTPhase, rate) {}
    static constexpr float kTrimDb = -2.5f;   // PluginPhase::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::phase;
        Settings s;
        s.engine = (int)pv(kEngine); s.algo = (int)pv(kAlgo); s.feedback = (int)pv(kFeedback); s.chip = pv(kChip) >= 0.5f;
        s.tone = pv(kTone) * 0.01; s.lfoRate = pv(kLfoRate); s.lfoAm = pv(kLfoAm) * 0.01; s.lfoPm = pv(kLfoPm) * 0.01;
        s.wheelVib = pv(kWheelVib) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode);
        s.glide = pv(kGlide); s.bend = pv(kBend); s.transpose = (int)pv(kTranspose); s.volumeDb = pv(kVolume) + kTrimDb;
        s.pitchEnv = pv(kPitchEnv); s.pitchDecay = pv(kPitchDecay) * 0.001;
        for (int k = 0; k < kOps; ++k)
        {
            OpSettings& o = s.op[k];
            o.wave = (int)pv(op(k, kOpWave)); o.ratio = (int)pv(op(k, kOpRatio)); o.fine = pv(op(k, kOpFine));
            o.detune = pv(op(k, kOpDetune)); o.level = pv(op(k, kOpLevel));
            o.a = pv(op(k, kOpA)) * 0.001; o.d = pv(op(k, kOpD)) * 0.001; o.s = pv(op(k, kOpS)) * 0.01; o.r = pv(op(k, kOpR)) * 0.001;
            o.vel = pv(op(k, kOpVel)) * 0.01; o.am = pv(op(k, kOpAm)) >= 0.5f; o.fixed = pv(op(k, kOpFixed)) >= 0.5f;
        }
        s.pdWave1 = (int)pv(kPdWave1); s.pdWave1b = (int)pv(kPdWave1b); s.pdWave2 = (int)pv(kPdWave2); s.pdWave2b = (int)pv(kPdWave2b);
        s.pdDcw1 = pv(kPdDcw1) * 0.01; s.pdDcw2 = pv(kPdDcw2) * 0.01; s.pdKey = pv(kPdKey) * 0.01;
        s.pdA = pv(kPdA) * 0.001; s.pdD = pv(kPdD) * 0.001; s.pdS = pv(kPdS) * 0.01; s.pdR = pv(kPdR) * 0.001;
        s.pdDetune = pv(kPdDetune); s.pdOctave = (int)pv(kPdOctave); s.pdMod = (int)pv(kPdMod);
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::phase::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- VECTOR (PluginVector.hpp's sync() and run() body: keep in step)
class SynthVector : public SynthBase {
public:
    explicit SynthVector(double rate) : SynthBase(kTVector, rate) {}
    static constexpr float kTrimDb = 3.0f;   // PluginVector::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::vector;
        Settings s;
        for (int k = 0; k < kSources; ++k)
        {
            SrcSettings& q = s.src[(size_t)k];
            q.type = (int)pv(ps(k, kType)); q.wave = (int)pv(ps(k, kWaveP)); q.tune = (int)pv(ps(k, kTune)); q.fine = pv(ps(k, kFine)); q.level = pv(ps(k, kLevel)) * 0.01;
        }
        s.x = pv(kX) * 0.01; s.y = pv(kY) * 0.01; s.vecAmt = pv(kVecAmt) * 0.01; s.vecTime = pv(kVecTime) * 0.001; s.vecLoop = (int)pv(kVecLoopP);
        for (int k = 0; k < 4; ++k) { s.px[k] = pv(kP1x + 2 * k) * 0.01; s.py[k] = pv(kP1y + 2 * k) * 0.01; }
        s.seqRate = pv(kSeqRate) * 0.001; s.seqSteps = (int)pv(kSeqSteps); s.seqStride = (int)pv(kSeqStride); s.seqXfade = pv(kSeqXfade) * 0.01;
        s.seqLoop = (int)pv(kSeqLoopP); s.seqTranspose = (int)pv(kSeqTranspose);
        s.scanTension = pv(kScanTension) * 0.01; s.scanDamp = pv(kScanDamp) * 0.01; s.scanCentre = pv(kScanCentre) * 0.01; s.scanHammer = pv(kScanHammer) * 0.01; s.scanSpeed = pv(kScanSpeed) * 0.01;
        s.cutoff = pv(kCutoff); s.reso = pv(kReso) * 0.01; s.envCut = pv(kEnvCut) * 0.01; s.keytrack = pv(kKeytrack) * 0.01;
        s.fA = pv(kFA) * 0.001; s.fD = pv(kFD) * 0.001; s.fS = pv(kFS) * 0.01; s.fR = pv(kFR) * 0.001;
        s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
        s.lfoRate = pv(kLfoRate); s.lfoPitch = pv(kLfoPitch) * 0.01; s.lfoX = pv(kLfoX) * 0.01; s.lfoY = pv(kLfoY) * 0.01; s.lfoCut = pv(kLfoCut) * 0.01;
        s.velocity = pv(kVelocity) * 0.01; s.spread = pv(kSpread) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode);
        s.glide = pv(kGlide); s.octave = (int)pv(kOctave);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override { engine.process(l, r, n, ev, nev); outLimit.process(l, r, n); }

private:
    pump::vector::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- PRISM's built-in sources, analysed (the audio is
// freezewarm's: PrismAudio.hpp's jobs). As FREEZE's spectra, no threads: psyn_warm_type(PRISM, units) does a bounded slice
// (of the sources the PRISMs play), a note on a source that is not ready yet finishes that one source there and
// then. The analysis of one source is one step (a few ms). Single-threaded.
namespace prismwarm {
constexpr int kIds = pump::prism::kNumSources;   // 1..7 are built in (0 is File A)
struct Slot { std::unique_ptr<pump::prism::detail::BuiltinJob> audio; std::unique_ptr<pump::prism::AnalysisJob> an; std::shared_ptr<pump::prism::Analysis> done; };
inline Slot* slots() { static Slot s[kIds]; return s; }
inline std::atomic<unsigned>& wanted() { static std::atomic<unsigned> w{0u}; return w; }   // bit id: a PRISM plays this source (asked for by its settings)
inline bool valid(int id) { return id >= 1 && id < kIds; }
inline void want(int id) { if (valid(id)) wanted() |= 1u << id; }
// up to `units` of source `id`'s work (a unit: one 256-sample engine block, or one frame's FFT or harmonics); returns the units used
inline int stepOne(int id, int units)
{
    Slot& z = slots()[id];
    int used = 0;
    if (z.done || units <= 0) return 0;
    if (!z.an)
    {
        if (!z.audio) z.audio = pump::prism::detail::builtinJob(id, 48000.0);
        const int before = z.audio->unitsLeft();
        const bool fin = z.audio->step(units);
        used += std::max(1, before - z.audio->unitsLeft());
        if (!fin) return used;
        z.an = std::make_unique<pump::prism::AnalysisJob>(z.audio->take(), 48000.0, pump::prism::kSourceNames[id]);
        z.audio.reset();
        return std::max(used, units);   // the analysis's set-up counts as the rest of this call
    }
    const int before = z.an->unitsLeft();
    if (z.an->step(units - used)) { z.done = z.an->take(); z.an.reset(); }
    used += std::max(1, before - (z.an ? z.an->unitsLeft() : 0));
    return used;
}
inline const pump::prism::Analysis* get(int id)   // finishes `id` now if it is not ready
{
    if (!valid(id)) return nullptr;
    while (!slots()[id].done) stepOne(id, 1 << 20);
    return slots()[id].done.get();
}
inline const pump::prism::Analysis* ready(int id) { return valid(id) ? slots()[id].done.get() : nullptr; }
inline int left() { int n = 0; for (int id = 1; id < kIds; ++id) if ((wanted() >> id & 1u) && !slots()[id].done) ++n; return n; }
// only the sources a PRISM plays are made (a PRISM on another source asks for that one later)
inline int warm(int units)
{
    for (int id = 1; id < kIds && units > 0; ++id) if (wanted() >> id & 1u) units -= stepOne(id, units);
    return left();
}
} // namespace prismwarm

// ---------------------------------------------------------------- PRISM (PluginPrism.hpp's sync() and run() body: keep in step).
// SOURCE A / B are the built-in sounds or the host's sounds (File A: SOURCE A 0, psyn_file_slot slot 0; File B: SOURCE B 1,
// slot 1), analysed as PluginPrism::setState does; a File with no sound handed over reads as nothing, as in the plugin.
class SynthPrism : public SynthBase {
public:
    explicit SynthPrism(double rate) : SynthBase(kTPrism, rate) {}
    static constexpr float kTrimDb = -4.0f;   // PluginPrism::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void sync() override
    {
        using namespace pump::prism;
        Settings s;
        s.morph = pv(kMorph) * 0.01; s.mode = (int)pv(kMode); s.speed = pv(kSpeed) * 0.01; s.start = pv(kStart) * 0.01; s.end = pv(kEnd) * 0.01;
        s.scan = pv(kScan) * 0.01; s.follow = pv(kFollow) * 0.01; s.partials = (int)pv(kPartials); s.tilt = pv(kTilt) * 0.01; s.oddEven = pv(kOddEven) * 0.01;
        s.inharm = pv(kInharm) * 0.01; s.own = pv(kTrue) * 0.01; s.formant = pv(kFormant) * 0.01; s.blur = pv(kBlur) * 0.01; s.noise = pv(kNoise) * 0.01;
        s.width = pv(kWidth) * 0.01; s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
        s.velocity = pv(kVelocity) * 0.01; s.voices = (int)pv(kVoices); s.voiceMode = (int)pv(kVoiceMode); s.glide = pv(kGlide); s.octave = (int)pv(kOctave);
        s.volumeDb = pv(kVolume) + kTrimDb;
        engine.setSettings(s);
        a = (int)pv(kSourceA); b = (int)pv(kSourceB);
        prismwarm::want(a); prismwarm::want(b - 1);   // made by psyn_warm_type
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override
    {
        // a built-in source is finished here only when it is about to be heard (a note on in this block, or voices still sounding);
        // a silent block leaves it to psyn_warm_type, so a PRISM that only exists costs nothing on the audio thread
        bool need = engine.voicesNow() > 0;
        for (int i = 0; i < nev && !need; ++i) need = (ev[i].status & 0xF0) == 0x90 && ev[i].d2 > 0;
        const pump::prism::Analysis* A = a == 0 ? fileA.get() : need ? prismwarm::get(a) : prismwarm::ready(a);
        const pump::prism::Analysis* B = b == 0 ? nullptr : b == 1 ? fileB.get() : need ? prismwarm::get(b - 1) : prismwarm::ready(b - 1);
        engine.setSources(A, B);
        // the files the engine was given stay alive until it is given others (a new file is never at an old one's address)
        if (inUseA.get() != A) inUseA = A && A == fileA.get() ? fileA : nullptr;
        if (inUseB.get() != B) inUseB = B && B == fileB.get() ? fileB : nullptr;
        engine.process(l, r, n, ev, nev); outLimit.process(l, r, n);
    }
    // FILE A / B: a sound of the host's, analysed as PluginPrism::setState does (mono, its first 20 s)
    void file(int slot, const float* x, int n, double rate, const char* name) override
    {
        if (slot != 0 && slot != 1) return;
        std::shared_ptr<pump::prism::Analysis>& f = slot ? fileB : fileA;
        if (!x || n <= 0 || !(rate > 1000.0)) { f.reset(); return; }
        const size_t m = std::min((size_t)n, (size_t)(rate * 20.0));
        f = pump::prism::analyse(std::vector<float>(x, x + m), rate, name ? name : (slot ? "File B" : "File A"));
    }

private:
    int a = 1, b = 0;
    std::shared_ptr<pump::prism::Analysis> fileA, fileB, inUseA, inUseB;
    pump::prism::Engine engine;
    pump::SafetyLimiter outLimit;
};

// ---------------------------------------------------------------- ZIP (PluginZip.hpp's sync() and run() body: keep in step).
// Its built-in sources are FREEZE's spectra (freezewarm); SOURCE 0 (File) is the host's sound (psyn_file_slot slot 0), cut into
// spectra as PluginZip::setState does; with none handed over it reads as nothing, as in the plugin.
class SynthZip : public SynthBase {
public:
    explicit SynthZip(double rate) : SynthBase(kTZip, rate) {}
    static constexpr float kTrimDb = -8.0f;   // PluginZip::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void tempo(double bpm) override { if (bpm > 1.0 && bpm < 1000.0) tr.bpm = bpm; }
    void sync() override
    {
        engine.setSettings(pump::zip::makeSettings([this](int i) { return pv((uint32_t)i); }, kTrimDb));
        src = (int)pv(pump::zip::kSource);
        if (freezewarm::valid(src)) freezewarm::wanted() = src;   // warmed first
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override
    {
        bool need = engine.voicesNow() > 0;
        for (int i = 0; i < nev && !need; ++i) need = (ev[i].status & 0xF0) == 0x90 && ev[i].d2 > 0;
        if (src == 0 && fileSp && fileSp->root != (int)pv(pump::zip::kRoot)) fileSp->root = (int)pv(pump::zip::kRoot);   // ROOT is read again (the plugin's rootNow)
        const pump::freeze::Spectra* S = src == 0 ? fileSp.get() : need ? freezewarm::get(src) : freezewarm::ready(src);
        engine.setSource(S);
        if (inUse.get() != S) inUse = S && S == fileSp.get() ? fileSp : nullptr;   // kept while the engine has it
        engine.setTransport(tr);
        engine.process(l, r, n, ev, nev); outLimit.process(l, r, n);
        tr.ppq += n * tr.bpm / 60.0 / sr;
    }
    // FILE: a sound of the host's, cut into spectra as PluginZip::setState does (mono, its first 20 s, ROOT the note it is at)
    void file(int slot, const float* x, int n, double rate, const char* name) override
    {
        if (slot != 0) return;
        if (!x || n <= 0 || !(rate > 1000.0)) { fileSp.reset(); return; }
        const size_t m = std::min((size_t)n, (size_t)(rate * 20.0));
        fileSp = pump::freeze::makeSpectra(std::vector<float>(x, x + m), rate, name ? name : "File", (int)pv(pump::zip::kRoot));
    }

private:
    int src = 6;
    std::shared_ptr<pump::freeze::Spectra> fileSp, inUse;
    pump::zip::Engine engine;
    pump::SafetyLimiter outLimit;
    pump::Transport tr;
};

// ---------------------------------------------------------------- BREAK's built-in breaks (BreakSounds.hpp's renderBreak,
// at its own 44.1 kHz), the ones a BREAK plays, a slice of work at a time (BreakJob: a unit is a hit, or 4096 samples of the room
// and the tape). No threads: psyn_warm_type(BREAK, units) does a bounded slice; a note on a break that is not ready yet
// makes that one there and then.
namespace breakwarm {
constexpr int kIds = pump::brk::kNumBreaks;
struct Slot { std::unique_ptr<pump::brk::BreakJob> job; std::shared_ptr<pump::brk::Source> done; };
inline Slot* slots() { static Slot s[kIds]; return s; }
inline std::atomic<unsigned>& wanted() { static std::atomic<unsigned> w{0u}; return w; }   // bit id: a BREAK plays this break
inline bool valid(int id) { return id >= 0 && id < kIds; }
inline void want(int id) { if (valid(id)) wanted() |= 1u << id; }
inline int stepOne(int id, int units)
{
    Slot& z = slots()[id];
    if (z.done || units <= 0) return 0;
    if (!z.job) z.job = std::make_unique<pump::brk::BreakJob>(id);
    const int before = z.job->unitsLeft();
    const bool fin = z.job->step(units);
    const int used = std::max(1, before - z.job->unitsLeft());
    if (fin) { z.done = z.job->take(); z.job.reset(); }
    return used;
}
inline const pump::brk::Source* get(int id)   // finishes `id` now if it is not ready
{
    if (!valid(id)) return nullptr;
    while (!slots()[id].done) stepOne(id, 1 << 20);
    return slots()[id].done.get();
}
inline const pump::brk::Source* ready(int id) { return valid(id) ? slots()[id].done.get() : nullptr; }
inline int left() { int n = 0; for (int id = 0; id < kIds; ++id) if ((wanted() >> id & 1u) && !slots()[id].done) ++n; return n; }
// only the breaks a BREAK plays are made
inline int warm(int units)
{
    for (int id = 0; id < kIds && units > 0; ++id) if (wanted() >> id & 1u) units -= stepOne(id, units);
    return left();
}
} // namespace breakwarm

// ---------------------------------------------------------------- BREAK (PluginBreak.hpp's sync() and run() body: keep in step).
// The slices play from MIDI note 48 (Renoise's C-4) up the white keys, the effects while the white keys up from note 24 are
// held; the step sequencer (SEQ MODE Song / Free) is left to the host, Thunder Plus holds it Off. The tempo is the host's.
// BREAK File is the host's sound (psyn_file_slot slot 0), as PluginBreak::setState loads one: FILE LENGTH gives its bars.
class SynthBreak : public SynthBase {
public:
    explicit SynthBreak(double rate) : SynthBase(kTBreak, rate) {}
    static constexpr float kTrimDb = -4.0f;   // PluginBreak::kTrimDb
    void activate() override { sync(); engine.prepare(sr, kMaxBlock); outLimit.prepare(sr); sync(); anyChanged = false; }
    void tempo(double bpm) override { if (bpm > 1.0 && bpm < 1000.0) tr.bpm = bpm; }
    void sync() override
    {
        using namespace pump::brk;
        Settings s;
        s.fit = pv(kFit) >= 0.5f; s.fileBars = (int)pv(kFileBars); s.transpose = pv(kTranspose); s.tone = pv(kTone) * 0.01; s.drive = pv(kDrive) * 0.01;
        s.volumeDb = pv(kVolume) + kTrimDb; s.seqMode = (int)pv(kSeqMode); s.length = (int)pv(kSeqLength); s.rate = (int)pv(kSeqRate); s.swing = pv(kSwing) * 0.01;
        for (int k = 0; k < kFx; ++k) { s.fxAmount[k] = pv((uint32_t)(kFxAmount1 + k)) * 0.01; s.fxHold[k] = pv((uint32_t)(kFxHold1 + k)) >= 0.5f; }
        s.pattern = patternFrom([this](int i) { return pv((uint32_t)i); });
        engine.setSettings(s);
        src = (int)pv(kSource);
        breakwarm::want(src);   // made by psyn_warm_type
    }
    void render(float* l, float* r, int n, const pump::synth::Midi* ev, int nev) override
    {
        engine.setPreview(false);
        // the break is made when a slice is about to play (a note on in this block) or one is sounding; a silent block leaves it to psyn_warm_type
        bool need = false;
        for (int i = 0; i < nev && !need; ++i) need = (ev[i].status & 0xF0) == 0x90 && ev[i].d2 > 0;
        const pump::brk::Source* S = src == pump::brk::kSourceFile ? fileSrc.get() : (need || engine.playPos() >= 0.0f) ? breakwarm::get(src) : breakwarm::ready(src);
        engine.setSource(S);
        if (inUse.get() != S) inUse = S && S == fileSrc.get() ? fileSrc : nullptr;   // kept while the engine has it
        engine.setTransport(tr);
        engine.process(l, r, n, ev, nev); outLimit.process(l, r, n);
        tr.ppq += n * tr.bpm / 60.0 / sr;
    }
    // BREAK FILE: a sound of the host's, as PluginBreak::setState loads one (its first 30 s; mono, so on both sides; bars 0: its
    // tempo comes from FILE LENGTH; under 64 samples it is no sound)
    void file(int slot, const float* x, int n, double rate, const char* name) override
    {
        if (slot != 0) return;
        if (!x || n <= 0 || !(rate > 1000.0)) { fileSrc.reset(); return; }
        const size_t m = std::min((size_t)n, (size_t)(rate * 30.0));
        if (m < 64) { fileSrc.reset(); return; }
        auto s = std::make_shared<pump::brk::Source>();
        s->L.assign(x, x + m); s->R = s->L;
        s->sr = rate; s->bars = 0; s->name = name ? name : "File";
        fileSrc = std::move(s);
    }

private:
    int src = 0;
    std::shared_ptr<pump::brk::Source> fileSrc, inUse;
    pump::brk::Engine engine;
    pump::SafetyLimiter outLimit;
    pump::Transport tr;
};

inline SynthBase* make(int type, double sr)
{
    switch (type)
    {
    case kMono: return new SynthMono(sr);
    case kPoly: return new SynthPoly(sr);
    case kCoil: return new SynthCoil(sr);
    case kOrbit: return new SynthOrbit(sr);
    case kTFold: return new SynthFold(sr);
    case kTGloss: return new SynthGloss(sr);
    case kTTract: return new SynthTract(sr);
    case kTStrike: return new SynthStrike(sr);
    case kTBoing: return new SynthBoing(sr);
    case kTX0x: return new SynthX0x(sr);
    case kTLife: return new SynthLife(sr);
    case kTFreeze: return new SynthFreeze(sr);
    case kTWob: return new SynthWob(sr);
    case kTAcid: return new SynthAcid(sr);
    case kTKit: return new SynthKit(sr);
    case kTModal: return new SynthModal(sr);
    case kTPhase: return new SynthPhase(sr);
    case kTPrism: return new SynthPrism(sr);
    case kTVector: return new SynthVector(sr);
    case kTZip: return new SynthZip(sr);
    case kTBreak: return new SynthBreak(sr);
    default: return nullptr;
    }
}

pumpwasm_handles::HandleTable<SynthBase> inst;
float stage[kStage];
const bool stageCleared = [] { for (float& v : stage) v = std::numeric_limits<float>::quiet_NaN(); return true; }();   // unwritten = default
float out[2][kMaxBlock];

inline SynthBase* at(int h) { return inst.at(h); }

} // namespace pumpsynth

using namespace pumpsynth;

PUMP_API int psyn_types() { return kNumTypes; }
PUMP_API int psyn_nparams(int type) { return type >= 0 && type < kNumTypes ? (int)specsOf(type).size() : 0; }
PUMP_API float* psyn_stage() { return stage; }
PUMP_API int psyn_new(int type, double sr)
{
    if (type < 0 || type >= kNumTypes || !(sr > 1000.0 && sr <= 768000.0)) return -1;
    SynthBase* s = make(type, sr);
    if (!s) return -1;
    // a host restores the state, then activates
    for (int i = 0; i < s->numParams && i < kStage; ++i) if (stage[i] == stage[i]) s->requested[(size_t)i] = stage[i];
    for (float& v : stage) v = std::numeric_limits<float>::quiet_NaN();   // unwritten = default, for the next one too
    s->commit();
    s->activate();
    return inst.add(s);
}
PUMP_API void psyn_free(int h) { inst.remove(h); }
PUMP_API float* psyn_values(int h) { SynthBase* s = at(h); return s ? s->requested.data() : nullptr; }
PUMP_API void psyn_commit(int h) { if (SynthBase* s = at(h)) s->commit(); }
PUMP_API void psyn_midi(int h, int frame, int status, int d1, int d2) { if (SynthBase* s = at(h)) s->queue(frame, status, d1, d2); }
PUMP_API float* psyn_out(int ch) { return out[ch ? 1 : 0]; }
PUMP_API void psyn_process(int h, int n)
{
    SynthBase* s = at(h);
    if (!s || n <= 0) return;
    s->run(out[0], out[1], n > kMaxBlock ? kMaxBlock : n);
}
PUMP_API int psyn_latency(int h) { SynthBase* s = at(h); return s ? s->latency() : 0; }
PUMP_API void psyn_tempo(int h, double bpm) { if (SynthBase* s = at(h)) s->tempo(bpm); }
namespace pumpsynth { std::vector<float> fileBuf; }
PUMP_API int psyn_warm(int units) { return freezewarm::warm(units); }
PUMP_API int psyn_warm_type(int type, int units) { return type == kTFreeze || type == kTZip ? freezewarm::warm(units) : type == kTPrism ? prismwarm::warm(units) : type == kTBreak ? breakwarm::warm(units) : 0; }   // the sources still to make (see the interface above)
PUMP_API float* psyn_buf(int n) { if (n < 1 || n > 192000 * 40) return nullptr; pumpsynth::fileBuf.assign((size_t)n, 0.0f); return pumpsynth::fileBuf.data(); }
PUMP_API void psyn_file_slot(int h, int slot, int n, double sr) { if (SynthBase* s = at(h)) s->file(slot, n > 0 && n <= (int)pumpsynth::fileBuf.size() ? pumpsynth::fileBuf.data() : nullptr, n, sr, nullptr); }
PUMP_API void psyn_file(int h, int n, double sr) { psyn_file_slot(h, 0, n, sr); }

// ---- PL (Thunder host builds only: prepare-pump.sh; the wasm build never sees this). An instance outside the handle table, played into the caller's buffers (the live host's pump synths). ----
PUMP_API void* psyn_prepare(int type, double sr, const float* values, int n)
{
    if (type < 0 || type >= kNumTypes || !(sr > 1000.0 && sr <= 768000.0)) return nullptr;
    try
    {
        std::unique_ptr<SynthBase> s(make(type, sr));
        if (!s) return nullptr;
        for (int i = 0; i < s->numParams && i < kStage && i < n; ++i) if (values && values[i] == values[i]) s->requested[(size_t)i] = values[i];
        s->commit();
        s->activate();
        return s.release();
    }
    catch (...) { return nullptr; }
}
PUMP_API void psyn_discard(void* inst) { delete static_cast<SynthBase*>(inst); }
PUMP_API float* psyn_i_values(void* inst) { return inst ? static_cast<SynthBase*>(inst)->requested.data() : nullptr; }
PUMP_API int psyn_i_nvalues(void* inst) { return inst ? static_cast<SynthBase*>(inst)->numParams : 0; }
PUMP_API void psyn_i_commit(void* inst) { if (inst) static_cast<SynthBase*>(inst)->commit(); }
PUMP_API void psyn_i_midi(void* inst, int frame, int status, int d1, int d2) { if (inst) static_cast<SynthBase*>(inst)->queue(frame, status, d1, d2); }
PUMP_API void psyn_i_process(void* inst, float* L, float* R, int n) { if (inst && L && R && n > 0) static_cast<SynthBase*>(inst)->run(L, R, n > kMaxBlock ? kMaxBlock : n); }
PUMP_API int psyn_i_latency(void* inst) { return inst ? static_cast<SynthBase*>(inst)->latency() : 0; }
PUMP_API void psyn_i_tempo(void* inst, double bpm) { if (inst) static_cast<SynthBase*>(inst)->tempo(bpm); }
PUMP_API void psyn_i_file_slot(void* inst, int slot, const float* data, int n, double sr) { if (inst) static_cast<SynthBase*>(inst)->file(slot, data && n > 0 ? data : nullptr, n, sr, nullptr); }
PUMP_API void psyn_i_file(void* inst, const float* data, int n, double sr) { psyn_i_file_slot(inst, 0, data, n, sr); }
