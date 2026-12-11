// pump CATCH (engine only): an attack-triggered sample-and-hold delay.
//
// Every new attack in the input grabs a slice of TIME and loops it until the next attack replaces it.
//
// Capture and latency. The engine has no latency. The input is written to a circular history buffer (1 s + margin,
// preallocated). An onset is found within about a millisecond of the attack (a fast envelope well over a slow one and
// above a SENSE-dependent floor, summed to mono, with a lockout); the slice starts at the attack (the detection point
// minus the detector's own lag, kOnsetLookbackMs, plus kCaptureOffsetMs: 0 = at the attack, negative = pre-attack).
// The slice is complete TIME (+ one seam) after the attack, which is the earliest a held loop of that length can exist;
// until then the PREVIOUS held loop keeps sounding, and then the new slice (copied from the history in one go) takes
// over through a short equal-power crossfade (kSwapXfadeMs). Dry is the live input, so the attack itself is heard
// at once; the first repeat starts exactly when the live slice ends. An attack that arrives before the slice is
// complete restarts the capture (the old loop keeps sounding), so playing faster than TIME keeps the loop that was last
// completed.
//
// Looping. A slice is captured with one seam of extra audio behind it (kSeamMs, or a fifth of a short slice). At the
// start of every repeat the real continuation of the slice (what came after it in the input) fades out equal-power while
// the slice's own start fades in, so the loop point is a crossfade of audio that continues on from the previous repeat:
// no click, a barely audible dip, and the period stays exactly TIME. DUTY gates each repeat: the sounding part is DUTY of
// the repeat, the rest is silent, with equal-power fades (kGateFadeMs) at both gate edges (no gate at DUTY 100).
// DECAY is a per-sample exponential gain on each loop, 1.0 at its start and -60 dB after DECAY (INF = constant).
//
// TAIL: with TAIL on and the plugin bypassed, new attacks are ignored, the dry passes at unity and the held loop rings out
// with a smooth fade (-60 dB over kTailSeconds). Without TAIL a bypass is the plain latency-matched dry (BypassMixer).
//
// All the tuning of the above is in the constants at the top; they are expected to be tuned against recordings.
#pragma once

#include "dsp/Util.hpp"
#include "dsp/Tempo.hpp"
#include "CatchParams.hpp"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pump { namespace catchfx {

// ---- tuning constants (the one place) ----
constexpr double kMaxSliceMs = 1000.0;       // the longest slice (history is this plus the margin and a seam)
constexpr double kHistoryMarginMs = 100.0;   // history = kMaxSliceMs + kHistoryMarginMs + seam, rounded up to a power of 2
constexpr double kCaptureOffsetMs = 0.0;     // slice start relative to the attack: 0 = at the attack, negative = pre-attack
constexpr double kOnsetLookbackMs = 1.5;     // the detector's own lag: the slice starts this long before the detection
constexpr double kSeamMs = 8.0;              // loop-point crossfade (equal-power), at most a fifth of a short slice
constexpr double kGateFadeMs = 2.0;          // DUTY gate edge fades (equal-power), at most a quarter of the open part
constexpr double kSwapXfadeMs = 5.0;         // a new slice replacing the old loop (equal-power)
constexpr double kLockoutMs = 30.0;          // minimum time between onsets
constexpr double kTailSeconds = 2.0;         // TAIL: time for the held loop to reach -60 dB once bypassed
constexpr double kParamSmoothMs = 15.0;      // MIX / OUT / DUTY glides
constexpr double kDutySmoothMs = 20.0;
// onset detector: fast envelope (attack / release), slow envelope, and how SENSE moves the two criteria
constexpr double kFastAttackMs = 0.5, kFastReleaseMs = 20.0, kSlowAttackMs = 20.0, kSlowReleaseMs = 200.0;
constexpr double kRatioAtSense0 = 3.0, kRatioAtSense30 = 1.5;   // the fast envelope must exceed the slow by this factor
constexpr double kFloorDbAtSense0 = -20.0, kFloorDbPerSense = -2.0;   // the fast envelope must also exceed this level
constexpr double kRearmRatio = 1.25;         // the detector re-arms once fast < kRearmRatio * slow

struct Settings {
    double timeMs = 100.0;
    bool sync = false;
    int note = kNote8;
    double duty = 100.0, decayMs = 1200.0, sense = 15.0, mix = 50.0, outDb = 0.0;
    bool tail = false;
};

class Engine {
public:
    void prepare(double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const int maxSlice = (int)std::ceil(kMaxSliceMs * 0.001 * sr);
        const int seamMax = (int)std::ceil(kSeamMs * 0.001 * sr) + 2;
        int cap = 1024;
        const int want = maxSlice + seamMax + (int)std::ceil(kHistoryMarginMs * 0.001 * sr);
        while (cap < want) cap <<= 1;
        histCap = cap; mask = cap - 1;
        histL.assign((size_t)cap, 0.0f); histR.assign((size_t)cap, 0.0f);
        sliceCap = maxSlice + seamMax;
        for (auto& b : bufs) { b.l.assign((size_t)sliceCap, 0.0f); b.r.assign((size_t)sliceCap, 0.0f); }
        fastA = tauCoef(kFastAttackMs * 0.001, sr); fastR = tauCoef(kFastReleaseMs * 0.001, sr);
        slowA = tauCoef(kSlowAttackMs * 0.001, sr); slowR = tauCoef(kSlowReleaseMs * 0.001, sr);
        lockout = (int)(kLockoutMs * 0.001 * sr);
        lookback = (int)std::lround(kOnsetLookbackMs * 0.001 * sr);
        offset = (int)std::lround(kCaptureOffsetMs * 0.001 * sr);
        swapLen = std::max(1, (int)(kSwapXfadeMs * 0.001 * sr));
        gateFade = kGateFadeMs * 0.001 * sr;
        smoothC = tauCoef(kParamSmoothMs * 0.001, sr);
        dutyC = tauCoef(kDutySmoothMs * 0.001, sr);
        tailDec = std::pow(10.0, -3.0 / (kTailSeconds * sr));
        tailRise = tauCoef(0.010, sr);
        applySettings();
        reset();
        dryG = dryT; wetG = wetT; outG = outT; dutyS = dutyT;
    }
    void reset()
    {
        std::fill(histL.begin(), histL.end(), 0.0f); std::fill(histR.begin(), histR.end(), 0.0f);
        count = 0; fast = slow = 0.0; sinceTrig = lockout; armed = true; capturing = false;
        cur = Voice(); old = Voice(); swapPos = swapLen; tailG = 1.0; frozen = false;
    }
    void setSettings(const Settings& s) { S = s; applySettings(); }
    void setTransport(const Transport& t) { tr = t; }
    int latency() const { return 0; }

    uint32_t onsets() const { return onsetFeed.load(std::memory_order_relaxed); }   // attacks found so far
    float loopPhase() const { return phaseFeed.load(std::memory_order_relaxed); }   // 0..1 in the repeat (-1: no loop)
    float loopSeconds() const { return lenFeed.load(std::memory_order_relaxed); }
    float tempo() const { return (float)tr.bpm; }
    pump::ScopeRing outRing { 1 << 15 };

    // In place. `bypassed` matters with TAIL (see the top); otherwise the plugin's BypassMixer does the bypass.
    void process(float* L, float* R, int n, bool bypassed)
    {
        const bool fz = bypassed && S.tail;
        if (fz != frozen)
        {
            frozen = fz;
            if (fz) capturing = false;
            applySettings();
        }
        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R[i];
            const size_t w = (size_t)((int64_t)count & mask);
            histL[w] = inL; histR[w] = inR;
            ++count;
            detect(0.5 * ((double)inL + (double)inR));
            if (capturing && count >= needEnd) finishCapture();

            double wl = 0.0, wr = 0.0;
            renderWet(wl, wr);
            dryG = glide(dryG, dryT); wetG = glide(wetG, wetT); outG = glide(outG, outT);
            dutyS = dutyT + (dutyS - dutyT) * dutyC; if (std::fabs(dutyS - dutyT) < 1e-6) dutyS = dutyT;
            if (frozen) { tailG *= tailDec; if (tailG < 1e-5) { tailG = 1e-5; cur.on = false; old.on = false; } }
            else tailG += (1.0 - tailG) * (1.0 - tailRise);
            const double g = wetG * tailG;
            const double ol = ((double)inL * dryG + wl * g) * outG;
            const double orr = ((double)inR * dryG + wr * g) * outG;
            L[i] = flush(ol); R[i] = flush(orr);
            outRing.push(L[i]);
        }
        phaseFeed.store(cur.on ? (float)cur.pos / (float)std::max(1, cur.len) : -1.0f, std::memory_order_relaxed);
        lenFeed.store(cur.on ? (float)(cur.len / sr) : 0.0f, std::memory_order_relaxed);
    }

private:
    struct Buf { std::vector<float> l, r; };
    struct Voice {
        bool on = false;
        int buf = -1, len = 1, seam = 1, pos = 0;
        double gain = 1.0;
    };

    static inline float flush(double v) { return std::fabs(v) < 1e-30 ? 0.0f : (float)v; }
    inline double glide(double y, double t) const { y = t + (y - t) * smoothC; return std::fabs(y - t) < 1e-9 ? t : y; }

    void applySettings()
    {
        if (sr <= 0.0) return;
        const double m = clampv(S.mix, 0.0, 100.0) * 0.01;
        dryT = frozen ? 1.0 : std::cos(m * 1.5707963267948966);
        wetT = std::sin(m * 1.5707963267948966);
        outT = frozen ? 1.0 : dbToGain(clampv(S.outDb, -24.0, 24.0));
        dutyT = clampv(S.duty, (double)kDutyMin, (double)kDutyMax);
        decayCoef = decayIsInf((float)S.decayMs) ? 1.0 : std::pow(10.0, -3.0 / (clampv(S.decayMs, (double)kDecayMin, (double)kDecayMax) * 0.001 * sr));
        const double sense = clampv(S.sense, (double)kSenseMin, (double)kSenseMax);
        ratio = kRatioAtSense0 + (kRatioAtSense30 - kRatioAtSense0) * (sense / kSenseMax);
        floorLin = dbToGain(kFloorDbAtSense0 + kFloorDbPerSense * sense);
    }

    // onset detector: the approach of pump PAN's RETRIG (fast over slow envelope, above a floor, re-arming when the
    // fast one falls back), with SENSE moving the ratio and the floor, and a lockout
    inline void detect(double a)
    {
        a = std::fabs(a);
        fast += (a > fast ? 1.0 - fastA : 1.0 - fastR) * (a - fast);
        slow += (a > slow ? 1.0 - slowA : 1.0 - slowR) * (a - slow);
        if (fast < 1e-20) fast = 0.0;
        if (slow < 1e-20) slow = 0.0;
        ++sinceTrig;
        if (armed && sinceTrig >= lockout && fast > floorLin && fast > ratio * slow + 1e-6)
        {
            armed = false; sinceTrig = 0;
            onsetFeed.fetch_add(1, std::memory_order_relaxed);
            if (!frozen) beginCapture();
        }
        else if (!armed && fast < kRearmRatio * slow + 1e-6) armed = true;
    }

    double sliceSeconds() const
    {
        double ms = S.sync ? noteSeconds(S.note, tr.bpm) * 1000.0 : S.timeMs;
        return clampv(ms, (double)kTimeMin, (double)kTimeMax) * 0.001;
    }
    void beginCapture()
    {
        pLen = std::max(1, (int)std::lround(sliceSeconds() * sr));
        pSeam = std::max(1, (int)std::min(kSeamMs * 0.001 * sr, 0.2 * pLen));
        startAbs = (int64_t)count - 1 - lookback + offset;
        needEnd = startAbs + pLen + pSeam;
        capturing = true;
    }
    void finishCapture()
    {
        capturing = false;
        int b = 0;
        while (b == cur.buf || b == old.buf) ++b;   // three buffers: the new one is never one that is still sounding
        const int total = pLen + pSeam;
        float* dl = bufs[b].l.data();
        float* dr = bufs[b].r.data();
        for (int k = 0; k < total; ++k)
        {
            const size_t idx = (size_t)((startAbs + k) & mask);
            dl[k] = histL[idx]; dr[k] = histR[idx];
        }
        old = cur;
        if (swapPos < swapLen) old.on = false;   // (cannot happen with a lockout longer than the crossfade)
        cur.on = true; cur.buf = b; cur.len = pLen; cur.seam = pSeam; cur.pos = 0; cur.gain = 1.0;
        swapPos = 0;
    }

    // one sample of a voice: the repeat with its seam, the DUTY gate and the DECAY gain
    inline void voiceSample(Voice& v, double& l, double& r)
    {
        const Buf& B = bufs[(size_t)v.buf];
        const int p = v.pos;
        l = B.l[(size_t)p]; r = B.r[(size_t)p];
        if (p < v.seam)
        {
            const double a = ((double)p + 0.5) / v.seam;
            const double fi = std::sin(a * 1.5707963267948966), fo = std::cos(a * 1.5707963267948966);
            l = l * fi + B.l[(size_t)(v.len + p)] * fo;
            r = r * fi + B.r[(size_t)(v.len + p)] * fo;
        }
        if (dutyS < 99.999)
        {
            const double G = dutyS * 0.01 * v.len;
            const double F = std::min(gateFade, 0.25 * G);
            double gate = 1.0;
            if (p < F) gate = std::sin(((double)p + 0.5) / F * 1.5707963267948966);
            const double x = G - (double)p;   // distance to the closing edge
            if (x <= 0.0) gate = 0.0;
            else if (x < F) gate *= std::cos((1.0 - x / F) * 1.5707963267948966);
            l *= gate; r *= gate;
        }
        l *= v.gain; r *= v.gain;
        if (++v.pos >= v.len) v.pos = 0;
        v.gain *= decayCoef;
        if (v.gain < 1e-6) v.on = false;   // -120 dB: gone
    }
    inline void renderWet(double& wl, double& wr)
    {
        wl = wr = 0.0;
        if (!cur.on && !old.on) return;
        double cl = 0.0, cr = 0.0, ql = 0.0, qr = 0.0;
        if (cur.on) voiceSample(cur, cl, cr);
        if (old.on) voiceSample(old, ql, qr);
        if (swapPos < swapLen)
        {
            const double a = ((double)swapPos + 0.5) / swapLen;
            const double fi = std::sin(a * 1.5707963267948966), fo = std::cos(a * 1.5707963267948966);
            wl = cl * fi + ql * fo; wr = cr * fi + qr * fo;
            if (++swapPos >= swapLen) old.on = false;
        }
        else { wl = cl; wr = cr; }
    }

    Settings S;
    Transport tr;
    double sr = 48000.0;
    int histCap = 0, mask = 0, sliceCap = 0;
    std::vector<float> histL, histR;
    Buf bufs[3];
    int64_t count = 0, startAbs = 0, needEnd = 0;
    int pLen = 1, pSeam = 1;
    bool capturing = false, frozen = false;
    Voice cur, old;
    int swapPos = 0, swapLen = 1;
    // detector
    double fast = 0.0, slow = 0.0, fastA = 0, fastR = 0, slowA = 0, slowR = 0, ratio = 2.25, floorLin = 0.003;
    int sinceTrig = 0, lockout = 0, lookback = 0, offset = 0;
    bool armed = true;
    // gains
    double dryT = 0.7, wetT = 0.7, outT = 1.0, dutyT = 100.0, dryG = 0.7, wetG = 0.7, outG = 1.0, dutyS = 100.0;
    double decayCoef = 1.0, gateFade = 96.0, smoothC = 0.0, dutyC = 0.0, tailG = 1.0, tailDec = 1.0, tailRise = 0.0;
    std::atomic<uint32_t> onsetFeed { 0 };
    std::atomic<float> phaseFeed { -1.0f }, lenFeed { 0.0f };
};

}} // namespace pump::catchfx
