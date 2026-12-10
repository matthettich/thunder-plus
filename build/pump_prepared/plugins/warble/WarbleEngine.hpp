// pump WARBLE engine: tape warble. Framework-free, allocation-free on the audio thread.
//
// The wet signal is the input read back from a delay line (cubic / Hermite reads) whose delay moves:
//   delay = BASE + wow + flutter + drift + tape transport
// BASE is a fixed 21.5 ms: wide enough for the largest excursions of the three warbles, and the dry signal is delayed by
// the same amount (reported as latency), so MIX only ever crossfades two time-aligned signals.
//   WOW      two slow sines (rate x 1 and x 0.43): a capstan that is not quite round. 0.1-4 Hz, or a note division of the
//            host tempo with SYNC.
//   FLUTTER  two fast sines (rate x 1 and x 2.71), 4-20 Hz.
//   DRIFT    smooth random wandering (a new random target every 1/speed seconds on a raised-cosine curve).
// Every depth is a delay excursion (at most 12 / 0.8 / 8 ms), limited so the pitch swing it makes stays inside 120 / 60 /
// 80 cents at the top of each rate range. Left and right each mix a shared source with a source of their own:
// channel = (1 - STEREO) shared + STEREO own, so 0 is the same warble on both and 100 two independent ones (each
// source, and so the mix, stays inside +-1 and inside the delay line).
// The tape: SATURATION is a soft curve blended in (0 = untouched) with a head bump at 70 Hz; TONE is bandwidth loss, a
// low-pass sweeping from 20 kHz down to 900 Hz and a high-pass rising from 20 to 110 Hz; HISS is noise band-limited to
// 300 Hz - 9 kHz; DROPOUTS are short random dips (6-30 dB, 40-350 ms, raised-cosine in and out) that also darken the low-pass.
// AGE pushes all seven toward their maximum: effective = set + (100 - set) x AGE x weight.
// BLOOM (while BLOOM ON): when it fires, a progress p runs 0 -> 1 over BLOOM TIME (bars with SYNC, else seconds); the
// eased b scales the three modulation depths, the stereo width and the wet amount, and opens the low-pass
// from 0.3 x to 1 x (never under 600 Hz). b is smoothed (0.15 s, in two stages), so a restart swoops instead of jumping.
// STOP: the transport phase u runs 0 -> 1 over STOP TIME and back; the tape speed is (1 - smoothstep(u))^2 (pitch), the level the
// speed to the 0.75. Slower than 1 the read head falls behind (the delay grows by 1 - speed per sample); fully stopped
// the wet is silent, and the head snaps to the live signal. Starting again the pitch climbs from nothing; when the
// speed is back to 1 the head that is still behind crossfades (60 ms) to the live one.
// All controls glide; the delay is interpolated across 16-sample chunks; nothing allocates after prepare().
#pragma once

#include "dsp/Fx.hpp"
#include "dsp/Tempo.hpp"
#include "WarbleParams.hpp"
#include <atomic>
#include <cmath>
#include <vector>

namespace pump { namespace warble {

struct Settings {
    double wow = 25.0, wowRate = 0.6;
    bool sync = false;
    int note = kNote2;
    double flutter = 20.0, flutterRate = 9.0, drift = 30.0, driftSpeed = 0.4, stereo = 40.0;
    double saturation = 25.0, tone = 20.0, hiss = 0.0, dropouts = 0.0, age = 0.0;
    bool bloomOn = false;
    double bloomTime = 8.0;
    bool stop = false;
    double stopTime = 1.5, mix = 100.0, outDb = 0.0;
};

constexpr double kBaseMs = 21.5;
constexpr double kWowMaxMs = 12.0, kFlutterMaxMs = 0.8, kDriftMaxMs = 8.0;
constexpr double kWowCents = 120.0, kFlutterCents = 60.0, kDriftCents = 80.0;
constexpr double kResyncSeconds = 0.06;

// The shape of BLOOM: slow at first, then rising, settling at the top (smoothstep of p^1.35). p and the result are 0..1.
inline double bloomEase(double p)
{
    p = std::pow(clampv(p, 0.0, 1.0), 1.35);
    return p * p * (3.0 - 2.0 * p);
}
// The factor AGE puts on one control (0..1 in, 0..1 out): the set value plus the rest of its range x AGE x weight.
inline double aged(double set100, double age100, double weight)
{
    const double b = clampv(set100, 0.0, 100.0) * 0.01;
    return b + (1.0 - b) * clampv(age100, 0.0, 100.0) * 0.01 * weight;
}
// The delay excursion (ms) of one warble at depth 0..1: its own maximum, or less where that would swing the pitch past
// `cents` at this rate (`slopeHz`: the fastest the unit-size wave moves, in radians per second / 2 pi).
inline double excursionMs(double depth01, double maxMs, double cents, double slopeHz)
{
    const double ratio = std::exp2(cents / 1200.0) - 1.0;
    return clampv(depth01, 0.0, 1.0) * std::min(maxMs, 1000.0 * ratio / (kTwoPi * std::max(slopeHz, 1e-3)));
}
// The wow rate in Hz: free, or a note division at the tempo.
inline double wowHz(bool sync, int note, double hz, double bpm)
{
    if (!sync) return clampv(hz, (double)kWowRateMin, (double)kWowRateMax);
    return clampv(1.0 / noteSeconds(note, bpm), 0.05, 8.0);
}
// BLOOM TIME in seconds: whole bars of the host tempo with SYNC, else the value itself.
inline double bloomSeconds(bool sync, double t, double bpm, double barQuarters)
{
    if (!sync) return clampv(t, (double)kBloomMin, (double)kBloomMax);
    return clampv(std::round(clampv(t, (double)kBloomMin, (double)kBloomMax)) * clampv(barQuarters, 0.5, 16.0) * 60.0 / clampv(bpm, 20.0, 999.0), 0.5, 1800.0);
}
// The tape speed for a stop phase u (0 running .. 1 stopped), and the level that goes with it. The speed is (1 - smoothstep(u))^2:
// it leaves 1 and arrives at 0 without a corner (a corner in the speed is a kink in the pitch, which would click).
inline double tapeSpeed(double u)
{
    u = clampv(u, 0.0, 1.0);
    const double r = 1.0 - u * u * (3.0 - 2.0 * u);
    return r * r;
}
inline double tapeLevel(double u) { return u >= 1.0 ? 0.0 : std::pow(tapeSpeed(u), 0.75); }

class Engine {
public:
    static constexpr int kChunk = 16;

    void prepare(double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate;
        lat = (int)std::lround(0.001 * kBaseMs * sr);
        base = (double)lat;
        xMax = std::ceil(0.67 * (double)kStopMax * sr) + 0.5 * sr;
        for (int c = 0; c < 2; ++c) { ring[c].setMax((int)(base + xMax + 0.05 * sr) + 8); dry[c].setMaxDelay(lat + 1); dry[c].setDelay(lat); }
        const double cr = sr / kChunk;
        for (Smooth* s : { &smWowHz, &smFlutHz, &smDriftHz }) s->setTime(0.08, cr);
        smWow.setTime(0.12, cr); smFlut.setTime(0.12, cr); smDrift.setTime(0.12, cr);
        smStereo.setTime(0.1, cr); smSat.setTime(0.08, cr); smTone.setTime(0.08, cr); smHiss.setTime(0.08, cr);
        smMix.setTime(0.04, cr); smOut.setTime(0.04, cr); smBloom.setTime(0.15, cr);
        const double mult[3][2] = { { 1.0, 1.0 }, { 1.13, 0.91 }, { 0.89, 1.07 } };   // the shared source, left's own, right's own
        for (int k = 0; k < 3; ++k)
        {
            Source& s = src[k];
            s.mw = mult[k][0]; s.mf = mult[k][1];
            s.wander.setup(cr, 0x1234567u + 7919u * (uint32_t)k);
            s.pw1 = 0.17 + 0.31 * k; s.pw2 = 0.62 + 0.23 * k; s.pf1 = 0.05 + 0.4 * k; s.pf2 = 0.71 + 0.17 * k;
        }
        for (int c = 0; c < 2; ++c)
        {
            hissRng[c].seed(0xA5A5A5u + 31u * (uint32_t)c);
            bump[c].set(70.0, 0.8, sr);
        }
        dropRng.seed(0x51F15EEDu);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            ring[c].clear(); dry[c].clear();
            bump[c].reset(); hp[c].reset(); lp[c].reset(); hissHp[c].reset(); hissLp[c].reset();
            dCur[c] = dPrev[c] = 0.0;
        }
        for (Source& s : src) s.wander.from = s.wander.to = 0.0;
        phase = 0;
        u = S.stop ? 1.0 : 0.0; X = 0.0; resync = false; rsPos = 0; rsLen = std::max(16, (int)(kResyncSeconds * sr)); Xr = 0.0;
        bloomP = 1.0;
        dropLeft = (int)(3.0 * sr); dropPos = 0; dropLen = 0; dropDepth = 0.0; dropDb = 0.0; dropE = 0.0;
        dropNow = dropPrev = 0.0; darkNow = darkPrev = 1.0;
        newBloom = false;
        const Targets t = targets();
        smWow.reset(t.wowMs); smFlut.reset(t.flutMs); smDrift.reset(t.driftMs);
        smWowHz.reset(t.wowHz); smFlutHz.reset(t.flutHz); smDriftHz.reset(t.driftHz);
        smStereo.reset(t.stereo); smSat.reset(t.sat); smTone.reset(t.tone); smHiss.reset(t.hiss);
        smMix.reset(t.mix); smOut.reset(dbToGain(S.outDb)); smBloom.reset(1.0);
        gPrev = gCur = Gains { 1.0, 0.0, dbToGain(S.outDb) };
        sPrev = sCur = Shape {};
        bloomFeed.store(1.0f, std::memory_order_relaxed); bloomEaseFeed.store(1.0f, std::memory_order_relaxed);
        speedFeed.store(1.0f, std::memory_order_relaxed); dipFeed.store(0.0f, std::memory_order_relaxed);
        for (int c = 0; c < 2; ++c) pitchFeed[c].store(0.0f, std::memory_order_relaxed);
        stepAcc = 0;
    }

    void setSettings(const Settings& s) { S = s; }
    // the host transport at the start of the block (tempo for the synced rate and bloom time)
    void setTransport(const Transport& t) { tr = t; }
    // the BLOOM button: the ramp starts again from nothing (only while BLOOM ON is set: otherwise nothing is ramping)
    void triggerBloom() { newBloom = true; }

    int latency() const { return lat; }

    // feeds for the UI (any thread)
    float bloomProgress() const { return bloomFeed.load(std::memory_order_relaxed); }     // p, linear 0..1
    float bloomAmount() const { return bloomEaseFeed.load(std::memory_order_relaxed); }   // b, eased and smoothed
    float speed() const { return speedFeed.load(std::memory_order_relaxed); }             // the tape speed, 1 running
    float dip() const { return dipFeed.load(std::memory_order_relaxed); }                 // the dropout in progress, 0..1
    float tempo() const { return tempoFeed.load(std::memory_order_relaxed); }             // the host tempo and bar length
    float barQuarters() const { return barFeed.load(std::memory_order_relaxed); }
    float pitchCents(int c) const { return pitchFeed[c].load(std::memory_order_relaxed); }   // right now, left / right
    // the pitch deviation, left / right, in cents, one value every kHistStep samples (the window's trace)
    static constexpr int kHistStep = 128;
    pump::ScopeRing pitchRing[2] = { pump::ScopeRing(2048), pump::ScopeRing(2048) };
    pump::ScopeRing outRing { 1 << 13 };   // the output (mono), for the picture on the tape

    void process(float* L, float* R, int n)
    {
        int i = 0;
        while (i < n)
        {
            if (phase == 0) chunkUpdate();
            const int m = std::min(n - i, kChunk - phase);
            for (int j = 0; j < m; ++j) sample(L[i + j], R[i + j], phase + j);
            i += m;
            phase += m;
            if (phase >= kChunk) phase = 0;
        }
        tempoFeed.store((float)tr.bpm, std::memory_order_relaxed);
        barFeed.store((float)tr.barQuarters, std::memory_order_relaxed);
    }

private:
    // one source of warble (shared, left's own, right's own): the same three waves, at their own slightly different rates
    struct Source {
        double mw = 1.0, mf = 1.0;
        double pw1 = 0, pw2 = 0, pf1 = 0, pf2 = 0;   // phases in cycles
        fx::Wander wander;
        double wow = 0, flut = 0, drift = 0;         // the values for this chunk, -1..1
    };
    // control-rate glide with a snap (a value that has arrived is exactly the target)
    struct Smooth {
        double y = 0.0, c = 0.0;
        void setTime(double seconds, double rate) { c = tauCoef(seconds, rate); }
        void reset(double v) { y = v; }
        inline double next(double target) { y = target + (y - target) * c; if (std::fabs(y - target) < 1e-9) y = target; return y; }
    };
    // two of them in a row: the output starts moving gently (no step in its slope): for whatever moves the delay (a step in
    // its slope is a step in pitch) and for the gains (a step in their slope is a click at the top of a loud signal)
    struct Smooth2 {
        Smooth a, b;
        void setTime(double seconds, double rate) { a.setTime(0.5 * seconds, rate); b.setTime(0.5 * seconds, rate); }
        void reset(double v) { a.reset(v); b.reset(v); }
        inline double next(double target) { return b.next(a.next(target)); }
    };
    struct Targets { double wowMs, flutMs, driftMs, wowHz, flutHz, driftHz, stereo, sat, tone, hiss, mix; };
    struct Gains { double dry, wet, out; };
    struct Shape { double a = 0.0, drive = 1.0, bumpG = 1.0, hpHz = 20.0, lpHz = 20000.0, hiss = 0.0, tape = 1.0; };

    // the controls as they should be now: AGE applied, depths as delay excursions, the rates at the tempo
    Targets targets() const
    {
        Targets t;
        const double age = S.age;
        const double wowHz_ = wowHz(S.sync, S.note, S.wowRate, tr.bpm);
        const double flutHz_ = clampv(S.flutterRate, (double)kFlutterRateMin, (double)kFlutterRateMax);
        const double driftHz_ = clampv(S.driftSpeed, (double)kDriftSpeedMin, (double)kDriftSpeedMax);
        t.wowHz = wowHz_; t.flutHz = flutHz_; t.driftHz = driftHz_;
        t.wowMs = excursionMs(aged(S.wow, age, 0.70), kWowMaxMs, kWowCents, wowHz_ * 1.2);
        t.flutMs = excursionMs(aged(S.flutter, age, 0.50), kFlutterMaxMs, kFlutterCents, flutHz_ * 1.55);
        t.driftMs = excursionMs(aged(S.drift, age, 0.70), kDriftMaxMs, kDriftCents, driftHz_ * 4.5 / kTwoPi);
        t.stereo = clampv(S.stereo, 0.0, 100.0) * 0.01;
        t.sat = aged(S.saturation, age, 0.60);
        t.tone = aged(S.tone, age, 0.70);
        t.hiss = aged(S.hiss, age, 0.45);
        t.mix = clampv(S.mix, 0.0, 100.0) * 0.01;
        return t;
    }

    void chunkUpdate()
    {
        const Targets t = targets();
        // ---- BLOOM
        if (newBloom) { newBloom = false; if (S.bloomOn) bloomP = 0.0; }
        if (!S.bloomOn) bloomP = 1.0;
        else if (bloomP < 1.0) bloomP = std::min(1.0, bloomP + (double)kChunk / (bloomSeconds(S.sync, S.bloomTime, tr.bpm, tr.barQuarters) * sr));
        const double b = smBloom.next(S.bloomOn ? bloomEase(bloomP) : 1.0);

        // ---- the warbles
        const double wowMs = smWow.next(t.wowMs) * b, flutMs = smFlut.next(t.flutMs) * b, driftMs = smDrift.next(t.driftMs) * b;
        const double wHz = smWowHz.next(t.wowHz), fHz = smFlutHz.next(t.flutHz), dHz = smDriftHz.next(t.driftHz);
        const double stereo = smStereo.next(t.stereo) * b;
        const double cs = (double)kChunk / sr;
        for (Source& s : src)
        {
            s.pw1 += wHz * s.mw * cs; s.pw2 += wHz * 0.43 * s.mw * cs;
            s.pf1 += fHz * s.mf * cs; s.pf2 += fHz * 2.71 * s.mf * cs;
            s.pw1 -= std::floor(s.pw1); s.pw2 -= std::floor(s.pw2); s.pf1 -= std::floor(s.pf1); s.pf2 -= std::floor(s.pf2);
            s.wow = (0.78 * std::sin(kTwoPi * s.pw1) + 0.42 * std::sin(kTwoPi * s.pw2)) * (1.0 / 1.2);
            s.flut = (0.80 * std::sin(kTwoPi * s.pf1) + 0.35 * std::sin(kTwoPi * s.pf2)) * (1.0 / 1.15);
            s.wander.setRate(dHz * s.mw);
            s.drift = s.wander.next();
        }
        const double sr_ = sr * 0.001;
        for (int c = 0; c < 2; ++c)
        {
            const Source& own = src[1 + c];
            const Source& sh = src[0];
            const double ws = 1.0 - stereo;
            const double w = ws * sh.wow + stereo * own.wow, f = ws * sh.flut + stereo * own.flut, d = ws * sh.drift + stereo * own.drift;
            dPrev[c] = dCur[c];
            dCur[c] = (wowMs * w + flutMs * f + driftMs * d) * sr_;   // samples, on top of the base delay
        }

        // ---- transport (control rate part: the stop phase moves per sample)
        // ---- dropouts
        stepDropout(t);

        // ---- the tape
        const double sat = smSat.next(t.sat), tone = smTone.next(t.tone), hiss = smHiss.next(t.hiss);
        Shape sh;
        sh.a = sat;
        sh.drive = 1.0 + 3.5 * sat;
        sh.bumpG = dbToGain(3.0 * sat);
        sh.hpHz = 20.0 + 90.0 * std::pow(tone, 1.5);
        const double open = std::pow(0.3, 1.0 - b);
        sh.lpHz = clampv(20000.0 * std::pow(0.045, tone) * open * darkNow, 600.0, 20000.0);
        sh.hiss = 0.0158 * std::pow(hiss, 1.7);
        sPrev = sCur; sCur = sh;
        for (int c = 0; c < 2; ++c)
        {
            hp[c].set(sh.hpHz, 0.707, sr);
            lp[c].set(std::min(sh.lpHz, 0.45 * sr), 0.707, sr);
            // a state that has decayed to nothing would turn denormal
            if (std::fabs(lp[c].ic1) < 1e-30) lp[c].ic1 = 0.0;
            if (std::fabs(lp[c].ic2) < 1e-30) lp[c].ic2 = 0.0;
            if (std::fabs(hp[c].ic1) < 1e-30) hp[c].ic1 = 0.0;
            if (std::fabs(hp[c].ic2) < 1e-30) hp[c].ic2 = 0.0;
            if (std::fabs(bump[c].ic1) < 1e-30) bump[c].ic1 = 0.0;
            if (std::fabs(bump[c].ic2) < 1e-30) bump[c].ic2 = 0.0;
        }
        hissHp[0].set(300.0, sr); hissHp[1].set(300.0, sr); hissLp[0].set(9000.0, sr); hissLp[1].set(9000.0, sr);

        // ---- mix and output (equal-power crossfade of the aligned dry and wet)
        const double m = smMix.next(t.mix) * b;
        gPrev = gCur;
        gCur.dry = std::cos(0.5 * kPi * m);
        gCur.wet = std::sin(0.5 * kPi * m);
        gCur.out = smOut.next(dbToGain(S.outDb));
        if (m <= 0.0) { gCur.dry = 1.0; gCur.wet = 0.0; }

        // ---- feeds
        bloomFeed.store((float)bloomP, std::memory_order_relaxed);
        bloomEaseFeed.store((float)b, std::memory_order_relaxed);
        dipFeed.store((float)dropNow, std::memory_order_relaxed);
        // the pitch right now: the speed of the tape less the speed the delay changes at
        const double sp = tapeSpeed(u);
        for (int c = 0; c < 2; ++c)
        {
            const double ratio = std::max(0.02, sp - (dCur[c] - dPrev[c]) / (double)kChunk);
            const float cents = (float)(1200.0 * std::log2(ratio));
            pitchFeed[c].store(cents, std::memory_order_relaxed);
            stepCents[c] = cents;
        }
        speedFeed.store((float)sp, std::memory_order_relaxed);
    }

    // dropouts: a Poisson-ish scheduler at chunk rate; each dip's depth, length and darkening are fixed when it starts
    void stepDropout(const Targets&)
    {
        const double amount = aged(S.dropouts, S.age, 0.50);
        dropPrev = dropNow; darkPrev = darkNow;
        if (dropPos < dropLen)
        {
            dropPos += kChunk;
            const double t = clampv((double)dropPos / (double)dropLen, 0.0, 1.0);
            const double rise = 0.35;
            dropE = t < rise ? 0.5 - 0.5 * std::cos(kPi * t / rise) : 0.5 + 0.5 * std::cos(kPi * (t - rise) / (1.0 - rise));
            if (dropPos >= dropLen) dropE = 0.0;
        }
        else
        {
            dropE = 0.0;
            dropLeft -= kChunk;
            if (dropLeft <= 0 && amount > 0.002)
            {
                dropLen = (int)((0.05 + 0.20 * dropRng.uni()) * (0.6 + 0.8 * amount) * sr);
                dropLen = std::max(dropLen, (int)(0.04 * sr));
                dropPos = 0;
                dropDb = 6.0 + 24.0 * amount * (0.4 + 0.6 * dropRng.uni());
                const double rate = 0.04 + 1.6 * amount * amount;   // events per second
                dropLeft = (int)(std::max(0.25, -std::log(1.0 - dropRng.uni() * 0.999) / rate) * sr);
            }
            else if (dropLeft <= 0) dropLeft = (int)(0.5 * sr);
        }
        dropDepth = 1.0 - dbToGain(-dropDb);
        dropNow = dropE * dropDepth;                          // the level taken away, 0..1
        darkNow = std::pow(0.12, dropE * std::min(1.0, dropDb / 30.0));
    }

    void sample(float& l, float& r, int pos)
    {
        const float in[2] = { l, r };
        // ---- the tape transport (per sample)
        const double du = 1.0 / std::max(0.05 * sr, S.stopTime * sr);
        const double uT = S.stop ? 1.0 : 0.0;
        if (u != uT) u = uT > u ? std::min(uT, u + du) : std::max(uT, u - du);
        double tape = 1.0, spd = 1.0;
        if (u > 0.0)
        {
            spd = tapeSpeed(u);
            tape = tapeLevel(u);
            if (u >= 1.0) X = 0.0;
            else X = std::min(xMax, X + (1.0 - spd));
        }
        else if (X > 0.0 && !resync) { resync = true; rsPos = 0; Xr = X; X = 0.0; }
        double wOld = 0.0;
        if (resync)
        {
            wOld = 0.5 + 0.5 * std::cos(kPi * (double)rsPos / (double)rsLen);
            if (++rsPos >= rsLen) { resync = false; wOld = 0.0; }
        }

        const double f = (double)(pos + 1) * (1.0 / kChunk);
        const double gd = gPrev.dry + (gCur.dry - gPrev.dry) * f;
        const double gw = gPrev.wet + (gCur.wet - gPrev.wet) * f;
        const double go = gPrev.out + (gCur.out - gPrev.out) * f;
        float out[2];
        float mono = 0.0f;
        for (int c = 0; c < 2; ++c)
        {
            const float dryS = dry[c].process(in[c]);
            ring[c].push(in[c]);
            const double mod = dPrev[c] + (dCur[c] - dPrev[c]) * f;
            double w = ring[c].read(base + mod + X);
            if (wOld > 0.0) w = w * (1.0 - wOld) + ring[c].read(base + mod + Xr) * wOld;
            w *= tape;
            // head bump, saturation (blended in), then the bandwidth
            const double a = sPrev.a + (sCur.a - sPrev.a) * f;
            double x = bump[c].peak(w, sPrev.bumpG + (sCur.bumpG - sPrev.bumpG) * f);
            if (a > 0.0)
            {
                const double drive = sPrev.drive + (sCur.drive - sPrev.drive) * f;
                x += a * ((double)satCurve(SatMode::Tape, (float)(x * drive)) / drive - x);
            }
            x = hp[c].highpass(x);
            x = lp[c].lowpass(x);
            // dropouts take level away (the same dip on both channels); hiss is the tape's own and stays
            x *= 1.0 - (dropPrev + (dropNow - dropPrev) * f);
            const double hg = sPrev.hiss + (sCur.hiss - sPrev.hiss) * f;
            if (hg > 0.0)
            {
                double nz = hissHp[c].hp((double)hissRng[c].bif());
                nz = hissLp[c].lp(nz);
                x += nz * hg;
            }
            x = clampv(x, -64.0, 64.0);
            const double y = ((double)dryS * gd + x * gw) * go;
            float o = (float)y;
            if (std::fabs(o) < 1e-20f) o = 0.0f;   // never a denormal
            out[c] = o;
            mono += o;
        }
        l = out[0]; r = out[1];
        if (++stepAcc >= kHistStep)
        {
            stepAcc = 0;
            pitchRing[0].push(stepCents[0]); pitchRing[1].push(stepCents[1]);
        }
        outRing.push(0.5f * mono);
    }

    double sr = 48000.0, base = 1032.0, xMax = 0.0;
    int lat = 1032, phase = 0;
    Settings S;
    Transport tr;
    fx::FracDelay ring[2];
    DelayLine dry[2];
    Source src[3];
    Smooth2 smWow, smFlut, smDrift, smStereo, smBloom, smSat, smTone, smHiss, smMix, smOut;
    Smooth smWowHz, smFlutHz, smDriftHz;
    double dPrev[2] = {}, dCur[2] = {};
    Gains gPrev { 1.0, 0.0, 1.0 }, gCur { 1.0, 0.0, 1.0 };
    Shape sPrev, sCur;
    fx::Svf bump[2], hp[2], lp[2];
    fx::OnePole hissHp[2], hissLp[2];
    fx::Rng hissRng[2], dropRng;

    // transport
    double u = 0.0, X = 0.0, Xr = 0.0;
    bool resync = false;
    int rsPos = 0, rsLen = 2880;
    // bloom
    double bloomP = 1.0;
    bool newBloom = false;
    // dropouts
    int dropLeft = 0, dropPos = 0, dropLen = 0;
    double dropDepth = 0.0, dropDb = 0.0, dropE = 0.0, dropNow = 0.0, dropPrev = 0.0, darkNow = 1.0, darkPrev = 1.0;
    // feeds
    int stepAcc = 0;
    float stepCents[2] = {};
    std::atomic<float> bloomFeed { 1.0f }, bloomEaseFeed { 1.0f }, speedFeed { 1.0f }, dipFeed { 0.0f }, tempoFeed { 120.0f }, barFeed { 4.0f }, pitchFeed[2] = { { 0.0f }, { 0.0f } };
};

}} // namespace pump::warble
