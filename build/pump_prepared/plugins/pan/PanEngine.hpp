// pump PAN engine: auto pan. Framework-free, allocation-free on the audio thread.
//
// One position p in -1 (L) .. +1 (R) moves the sound. p = CENTER + DEPTH x LFO + ENV AMOUNT x input level, clamped, then
// slewed by two one-pole filters in a row (SMOOTH: 1.5 ms up to ~150 ms; the second stage keeps the start of a move
// gentle), at the sample rate, so no mode, shape or stepped LFO can click.
// MODE (the four are crossfaded over 20 ms when it changes):
//   Balance  levels only: the side away from p is turned down (unity at the centre), the stereo image stays.
//   Pan      mono sum (L+R)/2 placed by the pan law (-3 dB: equal power, sides at unity and the centre 3 dB down; -6 dB:
//            linear; -4.5 dB: the geometric mean of the two).
//   Rotate   the image turned M/S-style by up to 45 degrees: a mono source travels from one side to the other, a wide one
//            keeps its width; scaled so no channel ever exceeds the input's peak.
//   Haas     p is a delay between the channels (0 .. 1.2 ms on the side away from p, cubic reads, 2 dB down at the edge).
// LFO: the phase is counted in cycles (free: RATE Hz, or a note division of the tempo). With LOCK, while the host plays, the
// phase is the song position (so a loop always starts on the same phase). Shapes: Sine, Triangle, Square (the edges
// round with SMOOTH), Saw up / down, Random (a new hashed value every cycle), Drift (cosine glide between those values) and
// Bounce (a ball dropped from one side: each bounce is 0.72 of the one before in time and 0.8 in height, one drop per cycle).
// The random values are a hash of the cycle number, so they repeat with the song position.
// RETRIG: an onset (a fast envelope 6 dB over a slow one, above THRESHOLD, with a 60 ms refractory time) restarts the LFO at
// PHASE and draws new random values.
// BASS KEEP: a Linkwitz-Riley split at the frequency: only the high band is positioned, the low band stays as it was (and
// the two sum phase-coherently, as an allpass). The position stage always runs on both paths, so the control is a crossfade.
// The dry for MIX is the input delayed by the engine's 2 samples (kLatency), which is what every mode reads at zero
// position, so MIX and bypass line up exactly.
#pragma once

#include "dsp/Fx.hpp"
#include "dsp/Crossover.hpp"
#include "dsp/Tempo.hpp"
#include "PanParams.hpp"
#include <atomic>
#include <cmath>
#include <vector>

namespace pump { namespace pan {

struct Settings {
    int mode = kBalance, shape = kSine;
    bool sync = false;
    double rate = 1.0;
    int note = kNote4;
    double phase = 0.0, depth = 70.0, center = 0.0, smooth = 20.0, envAmount = 0.0;
    bool retrig = false;
    double threshold = -24.0;
    bool lock = true;
    double bassKeep = 0.0;
    int law = kLaw3;
    double mix = 100.0, outDb = 0.0;
};

constexpr int kLatency = 2;              // samples: the cubic Haas reads need one sample of room each side
constexpr double kHaasMs = 1.2;
constexpr double kBounceRatio = 0.72, kBounceHeight = 0.8;
constexpr int kBounces = 14;

// A value in -1..1 from a whole number (the cycle): the same number gives the same value on every play.
inline double hashBi(int64_t n)
{
    uint64_t x = (uint64_t)n * 0x9E3779B97F4A7C15ull + 0x1234567ull;
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27; x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return (double)(x >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
}
// The sharpness of the square's edges for SMOOTH 0..100 (the gain inside tanh): 40 = nearly hard, 1.2 = nearly a sine.
inline double squareSharpness(double smooth) { const double s = 1.0 - clampv(smooth, 0.0, 100.0) * 0.01; return 1.2 + 38.8 * s * s * s; }

// The LFO at cycle `key` (an integer, hashed for the random shapes) and position f in the cycle (0..1): -1 .. +1.
inline double shapeValue(int shape, int64_t key, double f, double edge)
{
    switch (shape)
    {
    default:
    case kSine: return std::sin(kTwoPi * f);
    case kTriangle: return f < 0.25 ? 4.0 * f : (f < 0.75 ? 2.0 - 4.0 * f : 4.0 * f - 4.0);
    case kSquare: return (double)fastTanh((float)(edge * std::sin(kTwoPi * f))) / (double)fastTanh((float)edge);
    case kSawUp: return 2.0 * f - 1.0;
    case kSawDown: return 1.0 - 2.0 * f;
    case kRandom: return hashBi(key);
    case kDrift:
    {
        const double c = 0.5 - 0.5 * std::cos(kPi * f);
        const double a = hashBi(key), b = hashBi(key + 1);
        return a + (b - a) * c;
    }
    case kBounce:
    {
        const double r = kBounceRatio;
        const double total = (1.0 - std::pow(r, kBounces)) / (1.0 - r);
        const double s = clampv(f, 0.0, 1.0) * total;
        int k = (int)std::floor(std::log(std::max(1e-12, 1.0 - s * (1.0 - r))) / std::log(r));
        k = clampv(k, 0, kBounces - 1);
        const double sk = (1.0 - std::pow(r, k)) / (1.0 - r), len = std::pow(r, k);
        const double u = clampv((s - sk) / len, 0.0, 1.0);
        const double e = 0.35 * u + 0.65 * (0.5 - 0.5 * std::cos(kPi * u));
        const double aPrev = k == 0 ? 0.0 : ((k - 1) % 2 ? -1.0 : 1.0) * std::pow(kBounceHeight, k - 1);
        const double aNow = (k % 2 ? -1.0 : 1.0) * std::pow(kBounceHeight, k);
        return aPrev + (aNow - aPrev) * e;
    }
    }
}
// The LFO rate in cycles per second: free, or a note division at the tempo.
inline double lfoHz(bool sync, int note, double hz, double bpm)
{
    if (!sync) return clampv(hz, (double)kRateMin, (double)kRateMax);
    return clampv(1.0 / noteSeconds(note, bpm), 0.01, 400.0);
}
// The pan law's gains for a position p (-1 L .. +1 R).
inline void lawGains(int law, double p, double& gl, double& gr)
{
    const double t = 0.5 * (clampv(p, -1.0, 1.0) + 1.0);
    const double c = std::cos(0.5 * kPi * t), s = std::sin(0.5 * kPi * t);
    if (law == kLaw6) { gl = 1.0 - t; gr = t; }
    else if (law == kLaw45) { gl = std::sqrt(c * (1.0 - t)); gr = std::sqrt(s * t); }
    else { gl = c; gr = s; }
}

class Engine {
public:
    static constexpr int kChunk = 16;

    void prepare(double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate;
        const int room = (int)std::ceil(0.001 * kHaasMs * sr) + kLatency + 8;
        for (int c = 0; c < 2; ++c) { x[c].setMax(room); hi[c].setMax(room); lo[c].setMax(room); }
        xfLen = std::max(1, (int)std::lround(0.020 * sr));
        const double cr = sr / kChunk;
        smKeep.setTime(0.05, cr); smEnv.setTime(0.03, cr);
        mixCoef = tauCoef(0.015, sr); outCoef = tauCoef(0.015, sr); keepCoef = tauCoef(0.02, sr);
        envFastA = tauCoef(0.0005, sr); envFastR = tauCoef(0.020, sr); envSlowA = tauCoef(0.020, sr); envSlowR = tauCoef(0.200, sr);
        envOutA = tauCoef(0.005, sr); envOutR = tauCoef(0.150, sr);
        refractory = (int)(0.060 * sr);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { x[c].clear(); hi[c].clear(); lo[c].clear(); split[c].reset(); }
        ph = 0.0; trigBase = 0.0; trigCount = 0; fresh = false; chunkPos = 0;
        s1 = s2 = S.center * 0.01;
        curMode = prevMode = clampv(S.mode, 0, kNumModes - 1); xf = xfLen;
        fast = slow = envOut = 0.0; sinceTrig = refractory; armed = true;
        keepHz = clampv(S.bassKeep, (double)kBassKeepOff, (double)kBassKeepMax);
        for (int c = 0; c < 2; ++c) split[c].set(keepHz, sr);
        keepAmt = keepTarget = S.bassKeep >= kBassKeepOff ? 1.0 : 0.0;
        smKeep.reset(std::log(keepHz));
        smEnv.reset(0.0);
        mixNow = clampv(S.mix, 0.0, 100.0) * 0.01; outNow = dbToGain(S.outDb);
        tickCoef();
        posFeed.store((float)s2, std::memory_order_relaxed); lfoFeed.store(0.0f, std::memory_order_relaxed);
        keyFeed.store(0, std::memory_order_relaxed); fracFeed.store(0.0f, std::memory_order_relaxed);
        envFeed.store(0.0f, std::memory_order_relaxed); trigFeed.store(0, std::memory_order_relaxed);
        hop = 0;
    }

    void setSettings(const Settings& s) { S = s; }
    // the host transport at the start of the block
    void setTransport(const Transport& t) { tr = t; fresh = true; }
    int latency() const { return kLatency; }

    // feeds for the UI (any thread)
    float position() const { return posFeed.load(std::memory_order_relaxed); }        // -1 .. +1
    float lfoValue() const { return lfoFeed.load(std::memory_order_relaxed); }        // the LFO alone, -1 .. +1
    int cycleKey() const { return keyFeed.load(std::memory_order_relaxed); }          // the cycle's seed (shapeValue's key)
    float cycleFrac() const { return fracFeed.load(std::memory_order_relaxed); }      // 0 .. 1 in that cycle
    float envLevel() const { return envFeed.load(std::memory_order_relaxed); }        // the follower, 0 .. 1
    uint32_t triggers() const { return trigFeed.load(std::memory_order_relaxed); }    // onsets so far (counts up)
    float tempo() const { return tempoFeed.load(std::memory_order_relaxed); }
    static constexpr int kHopSamples = 256;                                           // the trace: one position per hop
    pump::ScopeRing posRing { 1024 };

    // Positions: the stereo image of the block, in place.
    void process(float* L, float* R, int n)
    {
        if (fresh)
        {
            fresh = false;
            if (S.lock && tr.playing && tr.valid)
            {
                const double bpm = clampv(tr.bpm, 20.0, 999.0);
                const double target = S.sync ? tr.ppq / noteQuarters(S.note) : tr.ppq * 60.0 / bpm * clampv(S.rate, (double)kRateMin, (double)kRateMax);
                if (std::fabs(target - ph) > 1e-3) { ph = target; trigBase = 0.0; }
            }
        }
        for (int i = 0; i < n; ++i)
        {
            if (chunkPos == 0) chunkUpdate();
            sample(L[i], R[i]);
            if (++chunkPos >= kChunk) chunkPos = 0;
        }
        tempoFeed.store((float)tr.bpm, std::memory_order_relaxed);
    }

private:
    struct Smooth {
        double y = 0.0, c = 0.0;
        void setTime(double seconds, double rate) { c = tauCoef(seconds, rate); }
        void reset(double v) { y = v; }
        inline double next(double target) { y = target + (y - target) * c; if (std::fabs(y - target) < 1e-9) y = target; return y; }
    };

    // a float that would be denormal (tails of the filters and the delay lines) is zero
    static inline float flush(double v) { return std::fabs(v) < 1e-30 ? 0.0f : (float)v; }
    static inline void flushState(SVF& f) { if (std::fabs(f.ic1) < 1e-30) f.ic1 = 0.0; if (std::fabs(f.ic2) < 1e-30) f.ic2 = 0.0; }

    void tickCoef()
    {
        const double s = clampv(S.smooth, 0.0, 100.0) * 0.01;
        slewCoef = tauCoef(0.0015 + 0.15 * s * s, sr);   // per stage
        edge = squareSharpness(S.smooth);
    }

    void chunkUpdate()
    {
        tickCoef();
        for (int c = 0; c < 2; ++c) { flushState(split[c].lp1); flushState(split[c].lp2); flushState(split[c].hp1); flushState(split[c].hp2); }
        const double bpm = clampv(tr.bpm, 20.0, 999.0);
        hz = lfoHz(S.sync, S.note, S.rate, bpm);
        inc = hz / sr;
        // mode: a change waits for a running crossfade to finish, so a quick succession never jumps
        if (xf >= xfLen && S.mode != curMode) { prevMode = curMode; curMode = clampv(S.mode, 0, kNumModes - 1); xf = 0; }
        // bass keep
        const bool keepOn = S.bassKeep >= kBassKeepOff;
        keepTarget = keepOn ? 1.0 : 0.0;
        if (keepOn)
        {
            const double lf = smKeep.next(std::log(clampv(S.bassKeep, (double)kBassKeepOff, (double)kBassKeepMax)));
            keepHz = std::exp(lf);
            for (int c = 0; c < 2; ++c) split[c].set(keepHz, sr);
        }
        else if (keepAmt > 0.0)
        {
            smKeep.reset(std::log(keepHz));   // fading out: the split holds its frequency
        }
        // the follower, in dB mapped to 0..1 (-42 .. -6 dB)
        const double db = 20.0 * std::log10(envOut + 1e-9);
        envN = smEnv.next(clampv((db + 42.0) / 36.0, 0.0, 1.0));
        envFeed.store((float)envN, std::memory_order_relaxed);
        thresholdLin = dbToGain(clampv(S.threshold, -48.0, 0.0));
        centerP = clampv(S.center, -100.0, 100.0) * 0.01;
        depthP = clampv(S.depth, 0.0, 100.0) * 0.01;
        envAmtP = clampv(S.envAmount, -100.0, 100.0) * 0.01;
        phaseOff = clampv(S.phase, 0.0, 360.0) / 360.0;
    }

    // the position stage on one pair of delay lines: the input delayed by kLatency, or (Haas) read at a fractional delay
    inline void place(int mode, double p, fx::FracDelay* d, double& ol, double& or_) const
    {
        const double l = d[0].at(kLatency), r = d[1].at(kLatency);
        switch (mode)
        {
        default:
        case kBalance:
            ol = l * std::min(1.0, 1.0 - p); or_ = r * std::min(1.0, 1.0 + p); break;
        case kPan:
        {
            double gl, gr; lawGains(S.law, p, gl, gr);
            const double m = 0.5 * (l + r);
            ol = m * gl; or_ = m * gr; break;
        }
        case kRotate:
        {
            const double phi = -p * 0.25 * kPi;
            const double cs = std::cos(phi), sn = std::sin(phi);
            const double norm = 1.0 / (std::fabs(cs) + std::fabs(sn));
            const double m = 0.5 * (l + r), s = 0.5 * (l - r);
            const double m2 = m * cs - s * sn, s2 = m * sn + s * cs;
            ol = (m2 + s2) * norm; or_ = (m2 - s2) * norm; break;
        }
        case kHaas:
        {
            const double dl = p > 0.0 ? p : 0.0, dr = p < 0.0 ? -p : 0.0;   // the channel away from p is late
            const double D = 0.001 * kHaasMs * sr;
            ol = d[0].read((double)kLatency + dl * D) * (1.0 - 0.2 * dl);
            or_ = d[1].read((double)kLatency + dr * D) * (1.0 - 0.2 * dr);
            break;
        }
        }
    }

    inline void sample(float& L, float& R)
    {
        const double inL = L, inR = R;
        // ---- follower and onsets
        const double a = std::max(std::fabs(inL), std::fabs(inR));
        fast += (a > fast ? 1.0 - envFastA : 1.0 - envFastR) * (a - fast);
        slow += (a > slow ? 1.0 - envSlowA : 1.0 - envSlowR) * (a - slow);
        envOut += (a > envOut ? 1.0 - envOutA : 1.0 - envOutR) * (a - envOut);
        if (fast < 1e-20) fast = 0.0;
        if (slow < 1e-20) slow = 0.0;
        if (envOut < 1e-20) envOut = 0.0;
        ++sinceTrig;
        if (S.retrig)
        {
            if (armed && sinceTrig >= refractory && fast > thresholdLin && fast > 2.0 * slow + 1e-6)
            {
                trigBase = ph; ++trigCount; sinceTrig = 0; armed = false;
                trigFeed.fetch_add(1, std::memory_order_relaxed);
            }
            else if (!armed && fast < 1.25 * slow + 1e-6) armed = true;
        }
        // ---- the LFO
        ph += inc;
        const double eff = ph - trigBase + phaseOff;
        const double cyc = std::floor(eff);
        const double f = eff - cyc;
        const int64_t key = (int64_t)cyc + (int64_t)trigCount * 7919;
        const double lfo = shapeValue(S.shape, key, f, edge);
        double target = centerP + depthP * lfo + envAmtP * envN;
        target = clampv(target, -1.0, 1.0);
        s1 += (1.0 - slewCoef) * (target - s1);
        s2 += (1.0 - slewCoef) * (s1 - s2);
        if (std::fabs(s1) < 1e-20) s1 = 0.0;
        if (std::fabs(s2) < 1e-20) s2 = 0.0;
        const double p = s2;

        // ---- the signal
        x[0].push(L); x[1].push(R);
        const double dryL = x[0].at(kLatency), dryR = x[1].at(kLatency);
        // the split (always running, so its state is warm whenever BASS KEEP is switched on)
        double loL, hiL, loR, hiR;
        split[0].process(inL, loL, hiL);
        split[1].process(inR, loR, hiR);
        hi[0].push(flush(hiL)); hi[1].push(flush(hiR));
        lo[0].push(flush(loL)); lo[1].push(flush(loR));
        keepAmt += (keepTarget - keepAmt) * (1.0 - keepCoef);
        if (std::fabs(keepAmt - keepTarget) < 1e-6) keepAmt = keepTarget;

        double fl, fr, cl, cr;   // current mode, full band and high band
        double wl, wr;
        auto run = [&](int mode, double& ol, double& or_) {
            double al, ar, bl, br;
            place(mode, p, x, al, ar);
            if (keepAmt > 0.0)
            {
                place(mode, p, hi, bl, br);
                bl += (double)lo[0].at(kLatency); br += (double)lo[1].at(kLatency);
                ol = al + (bl - al) * keepAmt; or_ = ar + (br - ar) * keepAmt;
            }
            else { ol = al; or_ = ar; }
        };
        run(curMode, fl, fr);
        if (xf < xfLen)
        {
            run(prevMode, cl, cr);
            const double w = ((double)xf + 1.0) / (double)xfLen;
            wl = cl + (fl - cl) * w; wr = cr + (fr - cr) * w;
            ++xf;
        }
        else { wl = fl; wr = fr; }

        mixNow += (clampv(S.mix, 0.0, 100.0) * 0.01 - mixNow) * (1.0 - mixCoef);
        outNow += (dbToGain(S.outDb) - outNow) * (1.0 - outCoef);
        const double g = outNow;
        L = flush((dryL + (wl - dryL) * mixNow) * g);
        R = flush((dryR + (wr - dryR) * mixNow) * g);

        // ---- feeds
        if (++hop >= kHopSamples) { hop = 0; posRing.push((float)p); }
        if ((chunkPos & 7) == 0)
        {
            posFeed.store((float)p, std::memory_order_relaxed);
            lfoFeed.store((float)lfo, std::memory_order_relaxed);
            keyFeed.store((int)(key & 0x3FFFFFFF), std::memory_order_relaxed);
            fracFeed.store((float)f, std::memory_order_relaxed);
        }
    }

    double sr = 48000.0;
    Settings S;
    Transport tr;
    bool fresh = false;
    fx::FracDelay x[2], hi[2], lo[2];
    LR4Split split[2];
    double ph = 0.0, trigBase = 0.0, inc = 0.0, hz = 1.0, phaseOff = 0.0, edge = 10.0;
    uint32_t trigCount = 0;
    int chunkPos = 0, hop = 0;
    double s1 = 0.0, s2 = 0.0, slewCoef = 0.9;
    double centerP = 0.0, depthP = 0.7, envAmtP = 0.0, envN = 0.0, thresholdLin = 0.06;
    int curMode = 0, prevMode = 0, xf = 0, xfLen = 960;
    double keepHz = 100.0, keepAmt = 0.0, keepTarget = 0.0, keepCoef = 0.99;
    Smooth smKeep, smEnv;
    double mixNow = 1.0, outNow = 1.0, mixCoef = 0.99, outCoef = 0.99;
    double fast = 0, slow = 0, envOut = 0;
    double envFastA = 0, envFastR = 0, envSlowA = 0, envSlowR = 0, envOutA = 0, envOutR = 0;
    int refractory = 2880, sinceTrig = 2880;
    bool armed = true;
    std::atomic<float> posFeed { 0.0f }, lfoFeed { 0.0f }, fracFeed { 0.0f }, envFeed { 0.0f }, tempoFeed { 120.0f };
    std::atomic<int> keyFeed { 0 };
    std::atomic<uint32_t> trigFeed { 0 };
};

}} // namespace pump::pan
