// pump ZIP engine. Framework-free.
//
// Each voice makes spectra the way FREEZE does (its Spectra, its hop: GRAINS frames around POSITION averaged in power,
// blurred into the last hop's, mapped to the note, tilted, shimmered, band-limited, given phases, inverse transformed,
// windowed, overlap-added) and RECORDS what comes out: one hop (1024 samples) of the overlap-add buffer per hop made. A
// chunk of that recording, LOOP samples from LOOP START, becomes the voice's loop, and the voice plays the loop over and
// over. With the loop at its own rate (STUCK) and never refreshed it is exactly what a FREEZE voice does when its sound
// disappears mid-note: the last 1024 samples of its overlap-add buffer replayed for ever, a hard-edged buzz at
// sr / 1024 carrying the frozen spectrum.
//
// A new loop is grabbed when the note starts (three frames are made first so the overlap-add is full), when REFRESH
// says so (every N hops, or on a division of the host tempo), and, in NEVER, when a control that shapes the frame moves.
// A new loop replaces the old by a hard switch (XFADE 0) or a crossfade. EDGE bakes a crossfade into the seam (the
// first samples of the loop are mixed with what came after its end). GRIT adds the seam's own step back, decaying, and
// reduces the bits. Nothing allocates after prepare().
#pragma once

#include "../freeze/FreezeSources.hpp"
#include "dsp/Synth.hpp"
#include "dsp/Fx.hpp"
#include "dsp/FFT.hpp"
#include "dsp/Tempo.hpp"
#include "ZipParams.hpp"
#include <array>
#include <atomic>
#include <cstring>
#include <memory>

namespace pump { namespace zip {

using freeze::Spectra;
using freeze::Builtins;
using freeze::makeSpectra;
constexpr int kN = freeze::kN, kHop = freeze::kHop, kBins = freeze::kBins;
constexpr int kMaxVoicesAll = 16;
constexpr int kMaxLoop = 4096, kMinLoop = 64, kMaxStart = 1024, kMaxEdge = 1024;
constexpr int kGrabMax = kMaxStart + kMaxLoop + kMaxEdge;   // 6 hops
constexpr int kStealFade = 144;                              // 3 ms: a stolen voice fades before its replacement starts
constexpr int kOnset = 96;                                   // 2 ms: a note's first samples come up from silence

// sin / cos of a phase in turns from a table (16384 points, a phase is off by at most 1.9e-4 rad: -74 dB): a frame makes
// four per bin, and a chord starts a dozen frames at once
struct TurnTable {
    static constexpr int kSize = 16384;
    float t[kSize + kSize / 4];
    TurnTable() { for (int i = 0; i < kSize + kSize / 4; ++i) t[i] = (float)std::sin(kTwoPi * (double)(i % kSize) / kSize); }
    static const TurnTable& get() { static const TurnTable tt; return tt; }
};

struct Settings {
    // the frame
    double position = 0.3, speed = 0.08, spray = 0.4, blur = 0.3, track = 1.0, tilt = 0.0, shimmer = 0.5, low = 30.0, high = 9000.0, phase = 0.0, width = 1.0;
    int grains = 3, root = 60;
    // the loop
    int loopLen = 1024, loopStart = 0, pitchMode = 0, refreshMode = 0, refreshHops = 4, refreshNote = kNote16;
    double ratio = 1.0, xfade = 0.0, edge = 0.0, grit = 0.0, spread = 0.0;
    // the voice
    double attack = 0.3, decay = 0.8, sustain = 1.0, release = 1.5, velocity = 0.4, glide = 0.0, tune = 0.0;
    double cutoff = 20000.0, reso = 0.0, envAmt = 0.0, volumeDb = 0.0;
    int voices = 8, voiceMode = 0, octave = 0;
};

// the parameter values (pv(i) = the value of parameter i) as Settings
template <class F> inline Settings makeSettings(F&& pv, double trimDb = 0.0)
{
    Settings s;
    s.position = pv(kPosition) * 0.01; s.speed = pv(kSpeed) * 0.01; s.spray = pv(kSpray) * 0.01; s.grains = (int)pv(kGrains); s.blur = pv(kBlur) * 0.01;
    s.root = (int)pv(kRoot); s.track = pv(kTrack) * 0.01; s.tilt = pv(kTilt) * 0.01; s.shimmer = pv(kShimmer) * 0.01;
    s.low = pv(kLow); s.high = pv(kHigh); s.phase = pv(kPhase) * 0.01; s.width = pv(kWidth) * 0.01;
    s.loopLen = clampv((int)pv(kLoop), kMinLoop, kMaxLoop); s.loopStart = clampv((int)pv(kLoopStart), 0, kMaxStart);
    s.pitchMode = clampv((int)pv(kPitchMode), 0, 2); s.ratio = 0.25 * std::exp2((double)clampv((int)pv(kRatio), 0, 4));
    s.refreshMode = clampv((int)pv(kRefresh), 0, 2); s.refreshHops = clampv((int)pv(kRefreshHops), 1, 64); s.refreshNote = clampv((int)pv(kRefreshNote), 0, kNumNotes - 1);
    s.xfade = pv(kXfade) * 0.01; s.edge = pv(kEdge) * 0.01; s.grit = pv(kGrit) * 0.01; s.spread = pv(kSpread) * 0.01;
    s.attack = pv(kAttack) * 0.001; s.decay = pv(kDecay) * 0.001; s.sustain = pv(kSustain) * 0.01; s.release = pv(kRelease) * 0.001;
    s.velocity = pv(kVelocity) * 0.01; s.voices = clampv((int)pv(kVoices), 1, kMaxVoicesAll); s.voiceMode = (int)pv(kVoiceMode);
    s.glide = pv(kGlide); s.octave = (int)pv(kOctave); s.tune = pv(kTune);
    s.cutoff = pv(kCutoff); s.reso = pv(kReso) * 0.01; s.envAmt = pv(kEnvAmt) * 0.01;
    s.volumeDb = pv(kVolume) + trimDb;
    return s;
}

class Engine {
public:
    static constexpr int kMaxVoices = kMaxVoicesAll;

    void prepare(double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate;
        fft.setup(kN);
        bufA.assign(kN, 0.0f); bufB.assign(kN, 0.0f); tmpA.assign(kN, 0.0f); tmpB.assign(kN, 0.0f);
        win.assign(kN, 0.0f); for (int i = 0; i < kN; ++i) win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(kTwoPi * i / kN));
        shape.assign(kBins, 0.0f);
        for (int i = 0; i < kMaxVoices; ++i)
        {
            Voice& v = voices[(size_t)i];
            v = Voice();
            v.amp.setSampleRate(sr);
            v.rng.seed(0x9E3779B9u * (uint32_t)(i + 1) ^ 0x21F0u);
            v.cur.assign(kBins, 0.0f); v.phL.assign(kBins, 0.0f); v.phR.assign(kBins, 0.0f);
            v.olaL.assign(kN, 0.0f); v.olaR.assign(kN, 0.0f);
            v.recL.assign(kGrabMax, 0.0f); v.recR.assign(kGrabMax, 0.0f);
            for (auto& lp : v.lp) { lp.l.assign(kMaxLoop, 0.0f); lp.r.assign(kMaxLoop, 0.0f); }
        }
        shapeKey = { -1e9, 0, 0 };
        rebuildShape();
        configure();
        volS.setRamp(std::max(1, (int)(0.02 * sr))); volS.reset(dbToGain(set.volumeDb));
    }
    void setSettings(const Settings& s)
    {
        const bool re = s.voiceMode != set.voiceMode || s.voices != set.voices;
        const std::array<double, 16> k = frameKeyOf(s);
        if (k != frameKey) { frameKey = k; ++frameGen; }
        set = s;
        for (auto& v : voices) v.amp.set(s.attack, s.decay, s.sustain, s.release);
        rebuildShape();
        if (re) configure();
    }
    // the sound to play (nullptr: silence); it must stay alive while it may be in use
    void setSource(const Spectra* s) { if (s != src) { src = s; ++frameGen; } }
    void setTransport(const Transport& t) { tr = t; }
    // a voice's random stream (tests: FREEZE's voices use 0xF2EE + 7919 i, with which a ZIP voice makes FREEZE's frames)
    void seedVoice(int i, uint32_t seed) { if (i >= 0 && i < kMaxVoices) voices[(size_t)i].rng.seed(seed); }

    // ---- feeds (UI) ----
    ScopeRing outRing { 1 << 13 };
    int voicesNow() const { return activeFeed.load(std::memory_order_relaxed); }
    bool noteLit(int n) const { return n >= 0 && n < 128 && ((litFeed[(n >> 6) & 1].load(std::memory_order_relaxed) >> (n & 63)) & 1); }
    static constexpr int kWavPoints = 512;
    // the newest voice's loop: min(loop length, 512) points (peaks), the loop's length, and where its edge crossfade ends
    int wavCount() const { return wavN.load(std::memory_order_relaxed); }
    float wavAt(int i) const { return wavFeed[(size_t)clampv(i, 0, kWavPoints - 1)].load(std::memory_order_relaxed); }
    int loopLenNow() const { return lenFeed.load(std::memory_order_relaxed); }
    int edgeNow() const { return edgeFeed.load(std::memory_order_relaxed); }
    // the loop's spectrum (the loop repeated), at 256 log-spaced points from 20 Hz to 20 kHz (0..1, 60 dB range)
    float spectrumAt(int i) const { return specFeed[(size_t)clampv(i, 0, 255)].load(std::memory_order_relaxed); }
    // how many refreshes the newest voice has had (the UI flashes on it)
    uint32_t grabCount() const { return grabFeed.load(std::memory_order_relaxed); }

    void process(float* L, float* R, int n, const synth::Midi* ev, int nev)
    {
        volS.setTarget(dbToGain(set.volumeDb));
        const bool locked = tr.playing && tr.valid;
        const double q = noteQuarters(set.refreshNote), inc = clampv(tr.bpm, 20.0, 999.0) / (60.0 * sr);
        const double syncSamples = noteSeconds(set.refreshNote, tr.bpm) * sr;
        double ppq = tr.ppq;
        long long cell = locked ? (long long)std::floor(ppq / q) : 0;
        int e = 0;
        for (int i = 0; i < n; ++i)
        {
            while (e < nev && (int)ev[e].offset <= i) handle(ev[e++]);
            bool tick = false;
            if (locked && set.refreshMode == 2)
            {
                ppq += inc;
                const long long c = (long long)std::floor(ppq / q);
                tick = c != cell; cell = c;
            }
            double l = 0.0, r = 0.0;
            for (int vi = 0; vi < kMaxVoices; ++vi)
            {
                Voice& v = voices[(size_t)vi];
                if (!v.active) continue;
                stepVoice(v, vi, tick, locked, syncSamples, l, r);
            }
            const double vol = volS.next();
            L[i] = (float)(l * vol); R[i] = (float)(r * vol);
        }
        while (e < nev) handle(ev[e++]);
        double chk = 0.0; for (int i = 0; i < n; ++i) chk += L[i] + R[i];
        if (!std::isfinite(chk))
        {
            for (auto& v : voices) { v.active = false; v.pend = false; v.amp.kill(); v.hasLoop = false; std::fill(v.olaL.begin(), v.olaL.end(), 0.0f); std::fill(v.olaR.begin(), v.olaR.end(), 0.0f); std::fill(v.cur.begin(), v.cur.end(), 0.0f); }
            sanitizeBlock(L, n); sanitizeBlock(R, n);
        }
        int act = 0; uint64_t lit[2] = { 0, 0 };
        for (int vi = 0; vi < kMaxVoices; ++vi)
        {
            const Voice& v = voices[(size_t)vi];
            if (!v.active) continue;
            ++act;
            if (v.amp.state() != synth::Adsr::Release) lit[(v.note >> 6) & 1] |= 1ull << (v.note & 63);
        }
        activeFeed.store(act); litFeed[0].store(lit[0]); litFeed[1].store(lit[1]);
        for (int i = 0; i < n; ++i) outRing.push(0.5f * (L[i] + R[i]));
    }
    void uiNote(uint8_t nn, uint8_t vel) { synth::Midi m { 0, (uint8_t)(vel ? 0x90 : 0x80), nn, vel }; handle(m); }
    // tests: how many voices sound
    int activeVoices() const { int a = 0; for (const auto& v : voices) a += v.active ? 1 : 0; return a; }

private:
    struct Loop {
        std::vector<float> l, r;
        int len = kMinLoop;
        double pos = 0.0;
    };
    struct Voice {
        bool active = false, seam = false, fresh = true, needPrime = true, hasLoop = false, grabPending = false, pend = false;
        int note = 60, hopCtr = 0, ci = 0, fade = 0, pendNote = 60;
        float pendVel = 1.0f;
        long long sinceGrab = 0;
        uint32_t seenGen = 0, tick = 0;
        std::array<int, 4> loopKey { { 0, 0, 0, 0 } };
        int recLen = 0;
        uint64_t age = 0;
        double vel = 1.0, pitch = 60.0, pitchOn = 60.0, target = 60.0, gain = 1.0, pos = 0.3;
        double rateK = 1.0, cyc = 0.0, onset = 0.0, xf = 1.0, xfInc = 0.0, kickL = 0.0, kickR = 0.0, lastL = 0.0, lastR = 0.0;
        std::vector<float> cur, phL, phR, olaL, olaR, recL, recR;
        Loop lp[2];
        synth::Adsr amp;
        synth::Ladder fl, fr;
        fx::Rng rng { 1u };
    };
    struct FrameCtx { double rootIn, rootOut, kRatio, fCut; };


    void configure()
    {
        if (set.voiceMode == 0) vm.setup(clampv(set.voices, 1, kMaxVoices), synth::kPoly);
        else vm.setup(1, set.voiceMode == 2 ? synth::kLegato : synth::kMono);
        vm.reset();
        for (auto& v : voices) { v.active = false; v.pend = false; v.amp.kill(); }
    }
    static std::array<double, 16> frameKeyOf(const Settings& s)
    {
        // what shapes a frame (and, in NOTE, the loop's own rate)
        return { { s.position, s.spray, s.blur, s.track, s.tilt, s.shimmer, s.low, s.high, s.phase, s.width, (double)s.grains, (double)s.root,
                   (double)s.pitchMode, s.pitchMode == 1 ? s.ratio : 0.0, s.pitchMode == 1 ? (double)s.loopLen : 0.0, s.speed } };
    }
    void rebuildShape()
    {
        if (shape.size() < (size_t)kBins) return;   // not prepared yet (the plugin syncs its settings in its constructor)
        const std::array<double, 3> k = { { set.tilt, set.low, set.high } };
        if (k == shapeKey) return;
        shapeKey = k;
        const double binHz = sr / kN;
        for (int i = 1; i < kBins - 1; ++i)
        {
            const double f = i * binHz;
            double m = std::pow(std::max(1.0, f) / 1000.0, clampv(set.tilt, -1.0, 1.0));
            m *= 1.0 / (1.0 + std::pow(set.low / std::max(1.0, f), 4.0)) / (1.0 + std::pow(f / std::max(1.0, set.high), 4.0));
            shape[(size_t)i] = (float)m;
        }
    }
    static int edgeOf(const Settings& s) { return std::min({ kMaxEdge, (int)std::lround(clampv(s.edge, 0.0, 1.0) * 0.5 * s.loopLen) }); }
    static int rotOf(const Settings& s) { return (int)std::lround(clampv(s.spread, 0.0, 1.0) * 0.25 * s.loopLen); }
    static int needOf(const Settings& s) { return s.loopStart + s.loopLen + edgeOf(s); }
    static std::array<int, 4> keyOf(const Settings& s) { return { { s.loopLen, s.loopStart, edgeOf(s), rotOf(s) } }; }

    void handle(const synth::Midi& m)
    {
        vm.midi(m.status, m.d1, m.d2, [&](const synth::VoiceCmd& c) {
            const int vi = clampv(c.voice, 0, kMaxVoices - 1);
            Voice& v = voices[(size_t)vi];
            switch (c.kind)
            {
            case synth::VoiceCmd::Start:
            {
                const bool was = v.active;
                if (c.velocity < 0.0f)   // back to a held note in mono / legato: only the pitch moves
                {
                    v.note = c.note; v.target = c.note; v.pitchOn = c.note;
                    if (!(set.glide > 0.0 && was)) v.pitch = c.note;
                    break;
                }
                newest = vi;
                if (was && set.glide > 0.0 && vm.voices() == 1 && !v.pend)   // mono with glide: the voice slides to the new note, grabs again
                {
                    v.note = c.note; v.target = c.note; v.pitchOn = c.note; v.vel = c.velocity; v.gain = (1.0 - set.velocity) + set.velocity * v.vel;
                    v.amp.gate(true); v.grabPending = true;
                    break;
                }
                if (was && v.amp.level() > 1e-3)   // a stolen or restarted voice fades out first (a few ms), then starts
                {
                    v.pend = true; v.pendNote = c.note; v.pendVel = c.velocity; v.note = c.note;
                    if (v.fade <= 0) v.fade = kStealFade;
                    v.age = ++counter;
                    break;
                }
                startNote(v, c.note, c.velocity);
                break;
            }
            case synth::VoiceCmd::Glide: v.target = c.note; v.note = c.note; break;
            case synth::VoiceCmd::Release: v.amp.gate(false); break;
            case synth::VoiceCmd::Kill: v.active = false; v.pend = false; v.amp.kill(); break;
            }
        });
    }
    void startNote(Voice& v, int note, double vel)
    {
        v.active = true; v.pend = false; v.fade = 0;
        v.note = note; v.target = note; v.pitch = note; v.pitchOn = note; v.age = ++counter;
        v.vel = vel; v.gain = (1.0 - set.velocity) + set.velocity * v.vel;
        v.amp.kill(); v.amp.gate(true);
        v.fresh = true; v.needPrime = true; v.pos = clampv(set.position, 0.0, 1.0);
        v.hasLoop = false; v.xf = 1.0; v.ci = 0; v.grabPending = false; v.onset = 0.0;
        v.seam = false; v.sinceGrab = 0; v.hopCtr = 0; v.kickL = v.kickR = v.lastL = v.lastR = 0.0; v.recLen = 0;
        v.fl.reset(); v.fr.reset();
        std::fill(v.olaL.begin(), v.olaL.end(), 0.0f); std::fill(v.olaR.begin(), v.olaR.end(), 0.0f);
        std::fill(v.cur.begin(), v.cur.end(), 0.0f);
        for (int k = 0; k < kBins; ++k) { v.phL[(size_t)k] = (float)v.rng.uni(); v.phR[(size_t)k] = v.phL[(size_t)k]; }
        control(v);
        grab(v);
    }

    // ---- the loop ----
    // the loop's rate (its own samples per output sample) at the voice's current pitch
    double rateOf(const Voice& v, int len) const
    {
        if (set.pitchMode == 1) return std::min((double)len, v.cyc * len);
        return v.rateK;
    }
    // a pitch's resample ratio and, in NOTE, the cycles per output sample
    void control(Voice& v)
    {
        if (set.glide > 0.0)
        {
            const double tau = std::max(1e-4, set.glide * 0.001 / 3.0);
            v.pitch += (v.target - v.pitch) * (1.0 - std::exp(-32.0 / (sr * tau)));
        }
        else v.pitch = v.target;
        const double semis = 12.0 * set.octave + set.tune + vm.pitchBend() * 2.0;
        if (set.pitchMode == 1) v.cyc = synth::midiToHz(v.pitch + semis) * set.ratio / sr;
        else v.rateK = std::exp2(semis / 12.0);
        v.cyc = clampv(v.cyc, 0.0, 0.45);
    }
    // one hop of a voice's frames: drop the hop just played, make the next spectrum and add its two frames in
    void makeFrame(Voice& v, const Spectra& S, const FrameCtx& c)
    {
        const Settings& s = set;
        std::memmove(v.olaL.data(), v.olaL.data() + kHop, sizeof(float) * (kN - kHop)); std::fill(v.olaL.begin() + (kN - kHop), v.olaL.end(), 0.0f);
        std::memmove(v.olaR.data(), v.olaR.data() + kHop, sizeof(float) * (kN - kHop)); std::fill(v.olaR.begin() + (kN - kHop), v.olaR.end(), 0.0f);
        const int G = clampv(s.grains, 1, 8);
        std::array<const float*, 8> fr {};
        const float* fq0 = nullptr;
        for (int g = 0; g < G; ++g)
        {
            const double off = (g == 0 && G == 1) ? 0.0 : s.spray * 0.25 * v.rng.bi();
            double p = v.pos + off; p -= std::floor(p);
            fr[(size_t)g] = S.frame((int)std::lround(p * (S.frames - 1)));
            if (g == 0) fq0 = S.freqs((int)std::lround(p * (S.frames - 1)));
        }
        const double binHz = sr / kN;
        const double keep = 0.95 * clampv(s.blur, 0.0, 1.0), take = v.fresh ? 1.0 : 1.0 - keep;
        v.fresh = false;
        const double ph = clampv(s.phase, 0.0, 1.0), wd = clampv(s.width, 0.0, 1.0);
        const double jitL = (1.0 - ph) * 0.5, jitR = jitL + wd * (0.5 - jitL);   // in turns
        const float* tt = TurnTable::get().t;
        const bool coherent = s.phase > 0.0;
        const double rootRatio = c.rootOut / c.rootIn;
        bufA[0] = bufA[1] = bufB[0] = bufB[1] = 0.0f;
        const double sc = 1.0 / (kN * 1.5) * 2.0 * 0.631;   // as FREEZE: a frozen sine comes back at its level
        const double lift = 1.0 + 0.57 * (1.0 - ph);        // random phases add up 3.9 dB quieter
        for (int k = 1; k < kBins - 1; ++k)
        {
            const double f = k * binHz;
            const double kin = k * c.kRatio;
            double m = 0.0, fOut = f;
            if (f <= c.fCut && kin < kBins - 1)
            {
                const int k0 = (int)kin; const double fr0 = kin - k0;
                const double fin = fq0[std::min(kBins - 1, (int)std::lround(kin))];
                fOut = fin > 0.0 ? fin * rootRatio : f;
                double pw = 0.0;
                for (int g = 0; g < G; ++g) { const double a = fr[(size_t)g][k0] + (fr[(size_t)g][k0 + 1] - fr[(size_t)g][k0]) * fr0; pw += a * a; }
                m = std::sqrt(pw / G) * shape[(size_t)k];
            }
            v.cur[(size_t)k] = (float)(v.cur[(size_t)k] + (m - v.cur[(size_t)k]) * take);
            double mm = v.cur[(size_t)k];
            // (the random numbers are drawn in FREEZE's order for every bin, silent or not: with the same seed a ZIP voice makes
            // the very frames a FREEZE voice does)
            if (s.shimmer > 0.0) mm *= std::max(0.0, 1.0 + 1.5 * s.shimmer * (v.rng.uni() - 0.5));
            mm *= lift;
            double pl, pr;   // phases in turns
            if (coherent)
            {
                const double adv = fOut * kHop / sr;
                pl = v.phL[(size_t)k] + adv + jitL * v.rng.bi(); pr = v.phR[(size_t)k] + adv + jitR * v.rng.bi();
            }
            else { pl = v.rng.uni(); pr = pl + wd * 0.5 * v.rng.bi(); }
            pl -= std::floor(pl); pr -= std::floor(pr);
            v.phL[(size_t)k] = (float)pl; v.phR[(size_t)k] = (float)pr;
            if (mm <= 1e-12) { bufA[(size_t)(2 * k)] = bufA[(size_t)(2 * k + 1)] = bufB[(size_t)(2 * k)] = bufB[(size_t)(2 * k + 1)] = 0.0f; continue; }
            const int il = (int)(pl * TurnTable::kSize + 0.5) & (TurnTable::kSize - 1), ir = (int)(pr * TurnTable::kSize + 0.5) & (TurnTable::kSize - 1);
            bufA[(size_t)(2 * k)] = (float)(mm * tt[il + TurnTable::kSize / 4]); bufA[(size_t)(2 * k + 1)] = (float)(mm * tt[il]);
            bufB[(size_t)(2 * k)] = (float)(mm * tt[ir + TurnTable::kSize / 4]); bufB[(size_t)(2 * k + 1)] = (float)(mm * tt[ir]);
        }
        fft.inverse(bufA.data(), tmpA.data()); fft.inverse(bufB.data(), tmpB.data());
        for (int i = 0; i < kN; ++i) { v.olaL[(size_t)i] += (float)(tmpA[(size_t)i] * win[(size_t)i] * sc); v.olaR[(size_t)i] += (float)(tmpB[(size_t)i] * win[(size_t)i] * sc); }
    }

    // bake the recording into loop `idx`: LOOP samples from LOOP START, the first EDGE of them crossfaded with what
    // follows the loop's end (so the seam is continuous), the right channel's loop rotated by SPREAD
    void bake(Voice& v, int idx)
    {
        Loop& lp = v.lp[idx];
        const Settings& s = set;
        const int len = s.loopLen, E = edgeOf(s), rot = rotOf(s), st = s.loopStart;
        lp.len = len;
        for (int p = 0; p < len; ++p)
        {
            double a = v.recL[(size_t)(st + p)], b = v.recR[(size_t)(st + p)];
            if (p < E)
            {
                const double x = (p + 0.5) / E * 1.5707963267948966, wt = std::cos(x), wh = std::sin(x);
                a = a * wh + v.recL[(size_t)(st + len + p)] * wt; b = b * wh + v.recR[(size_t)(st + len + p)] * wt;
            }
            lp.l[(size_t)p] = (float)a;
            lp.r[(size_t)((p + len - rot) % len)] = (float)b;   // the right channel's loop starts `rot` samples later
        }
        v.loopKey = keyOf(s);
    }
    // the loop `idx` has just been baked: switch to it, by a crossfade or a hard cut
    void swapIn(Voice& v, int idx, long long interval, bool toSilence)
    {
        if (!v.hasLoop) { v.ci = idx; v.hasLoop = true; v.xf = 1.0; v.lp[idx].pos = 0.0; return; }
        Loop& nl = v.lp[idx];
        const Loop& ol = v.lp[v.ci];
        nl.pos = ol.pos * nl.len / std::max(1, ol.len);
        double fadeLen = set.xfade * (double)std::max<long long>(interval, 1);
        if (set.xfade > 0.0) fadeLen = std::max(16.0, fadeLen);
        if (toSilence) fadeLen = std::max(256.0, fadeLen);
        if (fadeLen < 1.0) { v.ci = idx; v.xf = 1.0; return; }
        v.xf = 0.0; v.xfInc = 1.0 / fadeLen;   // v.ci stays the old loop; idx (= ci ^ 1) fades in
    }
    long long intervalOf(const Voice&) const
    {
        if (set.refreshMode == 1) return (long long)set.refreshHops * kHop;
        if (set.refreshMode == 2) return (long long)(noteSeconds(set.refreshNote, tr.bpm) * sr);
        return kHop;
    }
    // grab a new loop: make the frames (three first for a new note), record them, bake
    void grab(Voice& v)
    {
        const Spectra* S = src;
        const long long since = v.sinceGrab;
        v.sinceGrab = 0; v.seenGen = frameGen; v.grabPending = false; v.hopCtr = 0;
        grabFeed.fetch_add(1, std::memory_order_relaxed);
        const int idx = v.hasLoop ? (v.ci ^ 1) : v.ci;
        if (!S || S->frames <= 0)   // no sound (SOURCE: File with no file): silence, faded in if a loop is playing
        {
            if (!v.hasLoop) return;
            Loop& nl = v.lp[idx];
            nl.len = kMinLoop;
            std::fill(nl.l.begin(), nl.l.begin() + kMinLoop, 0.0f); std::fill(nl.r.begin(), nl.r.begin() + kMinLoop, 0.0f);
            swapIn(v, idx, intervalOf(v), true);
            return;
        }
        const Settings& s = set;
        const int len = s.loopLen, need = needOf(s);
        const int nHops = (need + kHop - 1) / kHop;
        // the pitch the frame is made for, and the loop's own rate
        const double semis = 12.0 * s.octave + s.tune + vm.pitchBend() * 2.0;
        double rate, shift;
        const double trk = s.pitchMode == 2 ? 1.0 : clampv(s.track, 0.0, 1.0);
        if (s.pitchMode == 1)
        {
            rate = std::max(1e-3, std::min((double)len, v.cyc * len));
            shift = (v.pitch + semis - S->root) * trk - 12.0 * std::log2(rate);   // the spectrum comes out where FREEZE would put it
        }
        else
        {
            rate = v.rateK;
            shift = ((s.pitchMode == 0 ? v.pitchOn : v.pitch) - S->root) * trk;
        }
        FrameCtx c;
        c.rootIn = synth::midiToHz(S->root);
        c.rootOut = c.rootIn * std::exp2(shift / 12.0);
        c.kRatio = (sr / S->sr) * c.rootIn / c.rootOut;   // output bin k reads source bin k * kRatio
        c.fCut = 0.47 * sr / std::max(1.0, rate);           // what a faster loop would fold over Nyquist is left out
        const double dt = (double)kHop / sr;
        if (v.needPrime)
        {
            for (int h = 0; h < 3; ++h) makeFrame(v, *S, c);   // the overlap-add fills up (three frames, the fourth is recorded)
            v.needPrime = false;
        }
        else if (s.refreshMode != 0 && S->seconds > 0.0) { v.pos += s.speed * ((double)since / sr) / S->seconds; v.pos -= std::floor(v.pos); }
        for (int h = 0; h < nHops; ++h)
        {
            if (h > 0 && S->seconds > 0.0) { v.pos += s.speed * dt / S->seconds; v.pos -= std::floor(v.pos); }
            makeFrame(v, *S, c);
            std::memcpy(v.recL.data() + (size_t)h * kHop, v.olaL.data(), sizeof(float) * kHop);
            std::memcpy(v.recR.data() + (size_t)h * kHop, v.olaR.data(), sizeof(float) * kHop);
        }
        v.recLen = nHops * kHop;
        bake(v, idx);
        swapIn(v, idx, intervalOf(v), false);
        if (newest == (int)(&v - voices.data())) feedLoop(v.lp[idx], edgeOf(s));
    }
    void rebake(Voice& v)
    {
        const int idx = v.hasLoop ? (v.ci ^ 1) : v.ci;
        bake(v, idx);
        swapIn(v, idx, kHop, false);
        if (newest == (int)(&v - voices.data())) feedLoop(v.lp[idx], edgeOf(set));
    }
    // the UI's picture of a loop: its waveform (peaks) and its spectrum
    void feedLoop(const Loop& lp, int edge)
    {
        const int len = lp.len, n = std::min(len, kWavPoints);
        for (int i = 0; i < n; ++i)
        {
            if (len <= kWavPoints) { wavFeed[(size_t)i].store(lp.l[(size_t)i], std::memory_order_relaxed); continue; }
            const int a = (int)((long long)i * len / n), b = std::max(a + 1, (int)((long long)(i + 1) * len / n));
            float pk = 0.0f; for (int j = a; j < b; ++j) if (std::fabs(lp.l[(size_t)j]) > std::fabs(pk)) pk = lp.l[(size_t)j];
            wavFeed[(size_t)i].store(pk, std::memory_order_relaxed);
        }
        wavN.store(n); lenFeed.store(len); edgeFeed.store(edge);
        // the spectrum of the loop repeated to 4096 samples
        for (int i = 0; i < kN; ++i) tmpA[(size_t)i] = lp.l[(size_t)(i % len)] * win[(size_t)i];
        fft.forward(tmpA.data(), tmpB.data());
        const double binHz = sr / kN;
        auto mag = [&](int k) { if (k <= 0) return (double)std::fabs(tmpB[0]); if (k >= kBins - 1) return (double)std::fabs(tmpB[1]); const double re = tmpB[(size_t)(2 * k)], im = tmpB[(size_t)(2 * k + 1)]; return std::sqrt(re * re + im * im); };
        double mx = 1e-9; for (int k = 1; k < kBins - 1; ++k) mx = std::max(mx, mag(k));
        for (int j = 0; j < 256; ++j)
        {
            const int lo = clampv((int)(20.0 * std::pow(1000.0, j / 255.0) / binHz), 1, kBins - 2);
            const int hi = clampv((int)(20.0 * std::pow(1000.0, (j + 1) / 255.0) / binHz), lo + 1, kBins - 1);
            double m = 0.0; for (int k = lo; k < hi; ++k) m = std::max(m, mag(k));
            specFeed[(size_t)j].store((float)clampv((20.0 * std::log10(m / mx + 1e-9) + 60.0) / 60.0, 0.0, 1.0), std::memory_order_relaxed);
        }
    }

    // four-point (Catmull-Rom) read of a loop at a position in its samples; exact at whole samples
    static inline float readAt(const std::vector<float>& x, int len, double pos)
    {
        const int i1 = (int)pos; const float f = (float)(pos - i1);
        if (f == 0.0f) return x[(size_t)i1];
        const int i0 = i1 > 0 ? i1 - 1 : len - 1, i2 = i1 + 1 >= len ? i1 + 1 - len : i1 + 1, i3 = i2 + 1 >= len ? i2 + 1 - len : i2 + 1;
        const float p0 = x[(size_t)i0], p1 = x[(size_t)i1], p2 = x[(size_t)i2], p3 = x[(size_t)i3];
        return p1 + 0.5f * f * (p2 - p0 + f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + f * (3.0f * (p1 - p2) + p3 - p0)));
    }
    // step a loop on by one output sample; true when it wrapped
    inline bool advance(Loop& lp, double rate)
    {
        lp.pos += rate;
        if (lp.pos >= lp.len) { do lp.pos -= lp.len; while (lp.pos >= lp.len); return true; }
        return false;
    }

    inline void stepVoice(Voice& v, int vi, bool syncTick, bool locked, double syncSamples, double& l, double& r)
    {
        double g = 1.0;
        if (v.pend)
        {
            g = (double)v.fade / kStealFade;
            if (--v.fade <= 0) { startNote(v, v.pendNote, v.pendVel); g = 0.0; }
        }
        if ((v.tick++ & 31u) == 0) control(v);
        // refresh events
        bool due = false;
        if (set.refreshMode == 1) due = v.sinceGrab >= (long long)set.refreshHops * kHop;
        else if (set.refreshMode == 2) due = locked ? syncTick : (double)v.sinceGrab >= syncSamples;
        if (due && v.hasLoop) v.grabPending = true;
        if (v.hopCtr >= kHop)
        {
            v.hopCtr = 0;
            if (v.seenGen != frameGen) v.grabPending = true;
            else if (v.hasLoop && keyOf(set) != v.loopKey)
            {
                if (needOf(set) <= v.recLen && v.xf >= 1.0) rebake(v); else v.grabPending = true;
            }
        }
        if (v.grabPending && v.xf >= 1.0) grab(v);
        // the loop
        double ll = 0.0, rr = 0.0;
        if (v.hasLoop)
        {
            Loop& a = v.lp[v.ci];
            ll = readAt(a.l, a.len, a.pos); rr = readAt(a.r, a.len, a.pos);
            const bool wrapped = advance(a, rateOf(v, a.len));
            if (v.xf < 1.0)
            {
                Loop& b = v.lp[v.ci ^ 1];
                const double bl = readAt(b.l, b.len, b.pos), br = readAt(b.r, b.len, b.pos);
                advance(b, rateOf(v, b.len));
                const double x = v.xf * 1.5707963267948966, wo = std::cos(x), wn = std::sin(x);
                ll = ll * wo + bl * wn; rr = rr * wo + br * wn;
                v.xf += v.xfInc;
                if (v.xf >= 1.0) { v.xf = 1.0; v.ci ^= 1; }
            }
            // GRIT: the seam's step comes back, decaying; and fewer bits
            if (set.grit > 0.0)
            {
                const double q = std::exp2(1.0 - (16.0 - 9.0 * set.grit));
                if (set.grit > 0.02) { ll = std::round(ll / q) * q; rr = std::round(rr / q) * q; }
                if (v.seam) { v.kickL = (ll - v.lastL) * set.grit * 1.5; v.kickR = (rr - v.lastR) * set.grit * 1.5; v.seam = false; }   // the step at the seam
                v.lastL = ll; v.lastR = rr;
                if (wrapped) v.seam = true;
                ll += v.kickL; rr += v.kickR;
                v.kickL *= 0.82; v.kickR *= 0.82;
            }
        }
        // the filter
        if (set.cutoff < 19900.0 || set.envAmt != 0.0 || set.reso > 0.0)
        {
            if ((v.tick & 31u) == 1)
            {
                const double fc = clampv(set.cutoff * std::exp2(set.envAmt * 6.0 * v.amp.level()), 20.0, 20000.0);
                v.fl.set(fc, set.reso, sr); v.fr.set(fc, set.reso, sr);
            }
            ll = v.fl.process(ll); rr = v.fr.process(rr);
        }
        const double a = v.amp.next() * v.gain * g * v.onset;
        if (v.onset < 1.0) v.onset = std::min(1.0, v.onset + 1.0 / kOnset);
        l += ll * a; r += rr * a;
        ++v.sinceGrab; ++v.hopCtr;
        if (!v.amp.active()) { v.active = false; v.pend = false; if (vi < vm.voices()) vm.voiceFinished(vi); }
    }

    Settings set;
    Transport tr;
    double sr = 48000.0;
    const Spectra* src = nullptr;
    RealFFT fft;
    std::vector<float> bufA, bufB, tmpA, tmpB, win, shape;
    std::array<Voice, kMaxVoices> voices {};
    synth::VoiceManager vm;
    uint64_t counter = 0;
    int newest = 0;
    uint32_t frameGen = 1;
    std::array<double, 16> frameKey {};
    std::array<double, 3> shapeKey { { -1e9, 0, 0 } };
    LinearSmoother volS;
    std::atomic<int> activeFeed { 0 }, wavN { 0 }, lenFeed { 1024 }, edgeFeed { 0 };
    std::atomic<uint32_t> grabFeed { 0 };
    std::array<std::atomic<float>, kWavPoints> wavFeed {};
    std::array<std::atomic<float>, 256> specFeed {};
    std::atomic<uint64_t> litFeed[2] { { 0 }, { 0 } };
};

}} // namespace pump::zip
