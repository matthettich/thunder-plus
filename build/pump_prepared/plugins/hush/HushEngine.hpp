// pump HUSH: the spectral denoiser and noise-as-instrument. Framework-free (tested offline in tests/test_hush.cpp).
//
// An STFT (sqrt-Hann, 75 % overlap, latency N) with one gain per bin shared by both channels:
//   noise estimate   a learned profile (the mean power of every bin while LEARN was on, kept on a log-frequency grid
//                    of kGrid points so it survives FFT size and sample rate changes and is saved as text), or with none
//                    the AUTO floor: minimum statistics per bin (3 s), then the lowest within +-8 bins (held tones don't lift it).
//   detection        the bin power smoothed across +-w bins (FREQ SMOOTH) against the estimate plus THRESHOLD and TILT;
//                    a soft knee (smoothstep) takes it to a target gain between the REDUCTION floor and 1.
//   gain             that target smoothed in time per bin: ATTACK opening, RELEASE closing.
//   output           the kept spectrum X*G, or with LISTEN = Noise the removed one X*(1-G): the two always sum to the input.
// The creative stages act on the listened spectrum: ARTIFACTS (random thresholds, hard mask, no smoothing), TONAL/NOISY
// (peak-vs-neighbours mask), SMEAR (per-bin magnitude hold with decay, phase advanced like a stationary partial),
// BIN CRUSH (bands of N bins share one magnitude), SCRAMBLE (random phase), then FREEZE adds a drone resynthesised from the
// held removed spectrum (partials at the bin centres with a slow random phase walk). PUMP gates the reduction amount in time
// with the host tempo.
// Real time: everything is allocated in prepare(); the FFT sizes are five STFT objects, switched with a fade out and in.
// The cost is one frame (two forward and two inverse transforms and a few passes over the bins) per hop, N/4 samples.
#pragma once

#include "HushParams.hpp"
#include "dsp/FFT.hpp"
#include "dsp/Fx.hpp"
#include "dsp/Tempo.hpp"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace pump { namespace hush {

// The profile's grid: kGrid points, log-spaced from 20 Hz to 24 kHz.
constexpr int kGrid = 384;
inline double gridFreq(int g) { return 20.0 * std::pow(1200.0, (double)g / (double)(kGrid - 1)); }
inline double gridPos(double f) { return f <= 20.0 ? 0.0 : std::log(f / 20.0) / std::log(1200.0) * (double)(kGrid - 1); }

struct Settings {
    float reduction = 12, threshold = 0, tilt = 0, attack = 8, release = 120, freqSmooth = 40;   // dB, dB, dB/oct, ms, ms, %
    int fft = 2;
    bool autoFloor = true;
    int listen = 0;                                    // 0 output, 1 noise
    float artifacts = 0, smear = 0, smearTime = 400;   // %, %, ms
    bool freeze = false;
    float freezeLevel = -6;                            // dB (<= -59.5: off)
    int crush = 1;
    float scramble = 0, tonal = 0;                     // %, % (-100 tonal only .. +100 noisy only)
    float pumpDepth = 0;                               // %
    bool pumpSync = true;
    int pumpNote = kNote8;
    float pumpRate = 2;                                // Hz
    float mix = 100, outDb = 0;                        // %, dB
};

class Engine {
public:
    Engine()
    {
        for (int i = 0; i < 4096; ++i)
        {
            sinT[i] = (float)std::sin(kTwoPi * i / 4096.0);
            cosT[i] = (float)std::cos(kTwoPi * i / 4096.0);
        }
        for (int i = 0; i < kGrid; ++i)
        {
            pubDb[i].store(0.0f); dIn[i].store(-120.0f); dGain[i].store(0.0f); dNoise[i].store(-200.0f); dThr[i].store(-200.0f);
        }
    }
    ~Engine()
    {
        Profile* p = nullptr;
        while (incoming.pop(p)) delete p;
        while (retired.pop(p)) delete p;
    }
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    struct Profile { float db[kGrid]; };

    static int latencyFor(double sr, int index) { return sizeFor(sr, index); }

    void setSettings(const Settings& s)
    {
        S = s;
        S.fft = clampv(S.fft, 0, kNumSizes - 1);
        S.crush = clampv(S.crush, 1, kCrushMax);
        if (!settingsSeen) { settingsSeen = true; mixS = clampv(S.mix, 0.0f, 100.0f) * 0.01f; outS = dbToGain(S.outDb); }
    }
    void setTransport(const Transport& t)
    {
        tr = t;
        if (tr.valid && tr.playing) freePpq = tr.ppq;
    }

    void prepare(double sampleRate, int /*maxBlock*/)
    {
        sr = sampleRate > 0 ? sampleRate : 48000.0;
        if (!settingsSeen) { mixS = S.mix * 0.01f; outS = dbToGain(S.outDb); settingsSeen = true; }
        maxN = sizeFor(sr, kNumSizes - 1);
        const int maxBins = maxN / 2 + 1;
        for (int i = 0; i < kNumSizes; ++i) stft[i].prepare(sizeFor(sr, i), 2);
        for (auto& d : dry) { d.setMaxDelay(maxN + 8); d.clear(); }
        subMin.assign((size_t)maxBins * kSubs, 1e30f);
        for (auto* v : { &g, &nz, &sS, &curMin, &profBin, &pw, &octs, &tmpT, &tau, &mult }) v->assign((size_t)maxBins, 0.0f);
        for (int c = 0; c < 2; ++c) for (auto* v : { &hr[c], &hi[c], &rm[c], &zr[c], &zi[c] }) v->assign((size_t)maxBins, 0.0f);
        cum.assign((size_t)maxBins + 1, 0.0);
        cumF.assign((size_t)maxBins + 1, 0.0);
        binCell.assign((size_t)maxBins, 0);
        smoothK = (float)(1.0 - std::exp(-1.0 / (0.005 * sr)));
        fadeStep = (float)(1.0 / (0.010 * sr));
        fadeG = 1.0f; fadeState = 0;
        rng.seed(0x1234567u);
        curIdx = S.fft;
        enterSize();
        learning_ = false; learnReq.store(false); learnActive.store(false);
        dispCounter = 0;
        freePpq = 0.0; freeCycles = 0.0;
    }

    int latency() const { return latencyNow.load(std::memory_order_relaxed); }
    int fftSize() const { return latencyNow.load(std::memory_order_relaxed); }

    // ---- the noise profile ----
    // LEARN: while it is on, every bin's power is averaged; switching it off keeps the average as the profile (a learn of
    // fewer than 3 frames is dropped). Any thread; the audio thread acts at the next block.
    void setLearn(bool on) { learnReq.store(on, std::memory_order_release); }
    bool learning() const { return learnActive.load(std::memory_order_relaxed); }
    float learnSeconds() const { return learnSecs.load(std::memory_order_relaxed); }
    void clearProfile() { clearReq.store(true, std::memory_order_release); }
    bool hasProfile() const { return pubHas.load(std::memory_order_acquire); }

    // The profile as session text ("hush1 384 v0 v1 ..." with the power of each grid point in 0.1 dB steps; "" = none).
    // Not for the audio thread.
    std::string profileText()
    {
        collect();
        if (!pubHas.load(std::memory_order_acquire)) return "";
        float db[kGrid];
        for (int tries = 0; tries < 1000; ++tries)
        {
            const uint32_t v1 = pubVer.load(std::memory_order_acquire);
            if (v1 & 1u) continue;
            for (int i = 0; i < kGrid; ++i) db[i] = pubDb[i].load(std::memory_order_relaxed);
            if (pubVer.load(std::memory_order_acquire) == v1) break;
        }
        std::string s = "hush1 " + std::to_string(kGrid);
        for (int i = 0; i < kGrid; ++i) { s += ' '; s += std::to_string((int)std::lround(db[i] * 10.0f)); }
        return s;
    }
    // Load a profile from text (any thread but the audio thread; the audio thread takes it at the next block). "" clears.
    bool setProfileText(const char* text)
    {
        collect();
        if (!text) return false;
        const char* p = text;
        while (*p == ' ') ++p;
        if (*p == 0) { clearProfile(); return true; }
        if (std::strncmp(p, "hush1 ", 6) != 0) return false;
        p += 6;
        char* e = nullptr;
        const long n = std::strtol(p, &e, 10);
        if (e == p || n != kGrid) return false;
        p = e;
        std::unique_ptr<Profile> pr(new Profile());
        for (int i = 0; i < kGrid; ++i)
        {
            const long v = std::strtol(p, &e, 10);
            if (e == p) return false;
            p = e;
            pr->db[i] = clampv((float)v * 0.1f, -200.0f, 100.0f);
        }
        if (!incoming.push(pr.get())) return false;
        pr.release();
        return true;
    }

    // ---- feeds for the UI (any thread): the grid's points as dB, ~every 25 ms ----
    // input spectrum, the noise estimate, the threshold curve, the gain (<= 0 dB); noise / threshold are -200 without an estimate
    float dispIn(int i) const { return dIn[i].load(std::memory_order_relaxed); }
    float dispNoise(int i) const { return dNoise[i].load(std::memory_order_relaxed); }
    float dispThr(int i) const { return dThr[i].load(std::memory_order_relaxed); }
    float dispGain(int i) const { return dGain[i].load(std::memory_order_relaxed); }
    bool haveNoiseEstimate() const { return noiseFeed.load(std::memory_order_relaxed); }
    bool frozenNow() const { return frozenFeed.load(std::memory_order_relaxed); }
    float pumpEnv() const { return pumpFeed.load(std::memory_order_relaxed); }
    double sampleRate() const { return sr; }

    void process(float* L, float* R, int n)
    {
        pollControls();
        int off = 0;
        while (off < n)
        {
            const int m = std::min(n - off, kChunk);
            if (fadeState == 0 && S.fft != curIdx) fadeState = 1;
            float* io[2] = { L + off, R + off };
            for (int i = 0; i < m; ++i) { dryB[0][i] = dry[0].process(io[0][i]); dryB[1][i] = dry[1].process(io[1][i]); }
            stft[curIdx].process(io, m, &Engine::cb, this);
            const float mt = clampv(S.mix, 0.0f, 100.0f) * 0.01f, ot = dbToGain(clampv(S.outDb, -60.0f, 60.0f));
            bool switchNow = false;
            for (int i = 0; i < m; ++i)
            {
                mixS += (mt - mixS) * smoothK;
                outS += (ot - outS) * smoothK;
                if (fadeState == 1) { fadeG -= fadeStep; if (fadeG <= 0.0f) { fadeG = 0.0f; switchNow = true; fadeState = 3; } }
                else if (fadeState == 4) { if (--holdLeft <= 0) fadeState = 2; }   // the new size's first output comes N samples after the switch
                else if (fadeState == 2) { fadeG += fadeStep; if (fadeG >= 1.0f) { fadeG = 1.0f; fadeState = 0; } }
                const float gain = outS * fadeG;
                for (int c = 0; c < 2; ++c)
                {
                    const float d = dryB[c][i], w = io[c][i];
                    io[c][i] = (d + (w - d) * mixS) * gain;
                }
            }
            if (switchNow) { curIdx = S.fft; enterSize(); fadeState = 4; holdLeft = N; }
            freePpq += (double)m * clampv(tr.bpm, 20.0, 999.0) / (60.0 * sr);
            freeCycles += (double)m * (double)S.pumpRate / sr;
            freeCycles -= std::floor(freeCycles);
            off += m;
        }
    }

private:
    static constexpr int kChunk = 256;
    static inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }
    static void cb(void* user, float* const* spectra, int, int N) { static_cast<Engine*>(user)->frame(spectra, N); }

    // Fills the gaps (cells with nothing) by linear interpolation along the grid; the ends hold.
    static void fillGaps(float* v, const bool* have)
    {
        int first = -1, last = -1;
        for (int i = 0; i < kGrid; ++i) if (have[i]) { if (first < 0) first = i; last = i; }
        if (first < 0) { for (int i = 0; i < kGrid; ++i) v[i] = -200.0f; return; }
        for (int i = 0; i < first; ++i) v[i] = v[first];
        for (int i = last + 1; i < kGrid; ++i) v[i] = v[last];
        int prev = first;
        for (int i = first + 1; i <= last; ++i)
        {
            if (!have[i]) continue;
            for (int j = prev + 1; j < i; ++j) v[j] = v[prev] + (v[i] - v[prev]) * (float)(j - prev) / (float)(i - prev);
            prev = i;
        }
    }

    void collect() { Profile* p = nullptr; while (retired.pop(p)) delete p; }

    // the size just selected (curIdx): tables, per-bin state, the dry delay
    void enterSize()
    {
        N = stft[curIdx].fftSize();
        nb = N / 2 + 1;
        stft[curIdx].reset();
        for (auto& d : dry) { d.clear(); d.setDelay(N); }
        latencyNow.store(N, std::memory_order_relaxed);
        for (int k = 0; k < nb; ++k)
        {
            const double f = (double)k * sr / (double)N;
            binCell[(size_t)k] = clampv((int)std::lround(gridPos(f)), 0, kGrid - 1);
            octs[(size_t)k] = f > 1.0 ? (float)std::log2(f / 1000.0) : -10.0f;
            g[(size_t)k] = 1.0f;
            nz[(size_t)k] = sS[(size_t)k] = curMin[(size_t)k] = 0.0f;
            for (int c = 0; c < 2; ++c) { hr[c][(size_t)k] = hi[c][(size_t)k] = rm[c][(size_t)k] = zr[c][(size_t)k] = zi[c][(size_t)k] = 0.0f; }
        }
        autoInit = true;
        fzG = 0.0f; wasFrozen = false; smearWas = false;
        rebuildProfileBins();
    }

    // the profile on the grid -> the bins' dB at this size and rate
    void rebuildProfileBins()
    {
        for (int k = 0; k < nb; ++k)
        {
            const double f = (double)k * sr / (double)N;
            const double p = clampv(gridPos(f), 0.0, (double)(kGrid - 1));
            const int i0 = (int)p, i1 = std::min(i0 + 1, kGrid - 1);
            const float fr = (float)(p - i0);
            profBin[(size_t)k] = prof[i0] + (prof[i1] - prof[i0]) * fr;
        }
    }

    void setProfile(const float* db)
    {
        std::memcpy(prof, db, sizeof prof);
        hasProf = true;
        rebuildProfileBins();
        const uint32_t v = pubVer.load(std::memory_order_relaxed);
        pubVer.store(v + 1, std::memory_order_release);
        for (int i = 0; i < kGrid; ++i) pubDb[i].store(db[i], std::memory_order_relaxed);
        pubVer.store(v + 2, std::memory_order_release);
        pubHas.store(true, std::memory_order_release);
    }

    void pollControls()
    {
        Profile* p = nullptr;
        while (retired.hasSpace() && incoming.pop(p))
        {
            setProfile(p->db);
            retired.push(p);   // (freed on a non-audio thread)
        }
        if (clearReq.exchange(false, std::memory_order_acq_rel)) { hasProf = false; pubHas.store(false, std::memory_order_release); }
        const bool want = learnReq.load(std::memory_order_acquire);
        if (want && !learning_)
        {
            learning_ = true; learnFrames = 0;
            std::memset(gsum, 0, sizeof gsum); std::memset(gcnt, 0, sizeof gcnt);
            learnActive.store(true, std::memory_order_relaxed);
        }
        else if (!want && learning_)
        {
            learning_ = false;
            learnActive.store(false, std::memory_order_relaxed);
            if (learnFrames >= 3)
            {
                float db[kGrid]; bool have[kGrid];
                for (int i = 0; i < kGrid; ++i)
                {
                    have[i] = gcnt[i] > 0.0;
                    db[i] = have[i] ? 10.0f * std::log10((float)(gsum[i] / gcnt[i]) + 1e-20f) : 0.0f;
                }
                fillGaps(db, have);
                setProfile(db);
            }
        }
    }

    static inline float smooth01(float x) { x = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); return x * x * (3.0f - 2.0f * x); }
    inline float box(int k, int w) const
    {
        const int lo = k - w < 0 ? 0 : k - w, hi = k + w > nb - 1 ? nb - 1 : k + w;
        return (float)((cum[(size_t)hi + 1] - cum[(size_t)lo]) / (double)(hi - lo + 1));
    }
    static inline float coefFor(double ms, double hopSec)
    {
        if (ms <= 0.05) return 1.0f;
        return (float)(1.0 - std::exp(-hopSec / (ms * 0.001)));
    }

    // one STFT frame: spectra of both channels in the ordered layout [re0, reN/2, re1, im1, ...]
    void frame(float* const* sp, int Nn)
    {
        const int nbb = Nn / 2 + 1;
        const float inv = 2.0f / (float)Nn;
        const double hopSec = (double)(Nn / 4) / sr;
        float* s0 = sp[0]; float* s1 = sp[1];
        const float art = clampv(S.artifacts, 0.0f, 100.0f) * 0.01f;

        // ---- power (the mean of the channels), normalised so white noise of variance v reads v in every bin ----
        pw[0] = 0.5f * (s0[0] * s0[0] + s1[0] * s1[0]) * inv;
        pw[(size_t)nbb - 1] = 0.5f * (s0[1] * s0[1] + s1[1] * s1[1]) * inv;
        for (int k = 1; k < nbb - 1; ++k)
        {
            const float a = s0[2 * k], b = s0[2 * k + 1], c = s1[2 * k], d = s1[2 * k + 1];
            pw[(size_t)k] = 0.5f * (a * a + b * b + c * c + d * d) * inv;
        }
        cum[0] = 0.0;
        for (int k = 0; k < nbb; ++k) cum[(size_t)k + 1] = cum[(size_t)k] + (double)pw[(size_t)k];

        if (learning_)
        {
            for (int k = 0; k < nbb; ++k) { gsum[binCell[(size_t)k]] += (double)pw[(size_t)k]; gcnt[binCell[(size_t)k]] += 1.0; }
            ++learnFrames;
            learnSecs.store((float)((double)learnFrames * (double)(Nn / 4) / sr), std::memory_order_relaxed);
        }

        // ---- the AUTO floor: minimum statistics. The 60 ms smoothed power's minimum over the last ~3 s (kSubs
        //      sub-windows of ~0.375 s each): music rarely holds a bin up for 3 s without a gap, stationary noise does ----
        if (S.autoFloor)
        {
            const float aS = (float)(1.0 - std::exp(-hopSec / 0.06));
            const int subLen = std::max(1, (int)std::lround(0.375 / hopSec));
            for (int k = 0; k < nbb; ++k)
            {
                const float pt = std::max(box(k, 2), 1e-20f);
                float* ring = &subMin[(size_t)k * kSubs];
                if (autoInit) { sS[(size_t)k] = pt; curMin[(size_t)k] = pt; for (int j = 0; j < kSubs; ++j) ring[j] = pt; nz[(size_t)k] = pt; continue; }
                float& sm = sS[(size_t)k];
                sm += (pt - sm) * aS;
                curMin[(size_t)k] = std::min(curMin[(size_t)k], sm);
                float m = curMin[(size_t)k];
                for (int j = 0; j < kSubs; ++j) m = std::min(m, ring[j]);
                nz[(size_t)k] = std::max(m, 1e-20f);
            }
            // noise is smooth across frequency, a held tone is a narrow peak: the floor is the lowest value within
            // +-kFloorHalf bins (wider than a partial's main lobe), lifted by kFloorLift (the minimum of that many
            // bins of noise sits under their mean). A pad held longer than the 3 s window then still doesn't lift it.
            if (!autoInit)
            {
                for (int k = 0; k < nbb; ++k) tmpT[(size_t)k] = nz[(size_t)k];
                for (int k = 0; k < nbb; ++k)
                {
                    const int lo = std::max(0, k - kFloorHalf), hi = std::min(nbb - 1, k + kFloorHalf);
                    float m = tmpT[(size_t)lo];
                    for (int j = lo + 1; j <= hi; ++j) m = std::min(m, tmpT[(size_t)j]);
                    nz[(size_t)k] = m * kFloorLift;
                }
            }
            if (autoInit) subCount = 0;
            else if (++subCount >= subLen)
            {
                subCount = 0;
                for (int k = 0; k < nbb; ++k) { subMin[(size_t)k * kSubs + (size_t)subPos] = curMin[(size_t)k]; curMin[(size_t)k] = 1e30f; }
                subPos = (subPos + 1) % kSubs;
            }
            autoInit = false;
        }
        else autoInit = true;
        const bool haveNoise = hasProf || S.autoFloor;

        // ---- the pump: the reduction amount is gated with the tempo ----
        float env = 1.0f;
        const float depth = clampv(S.pumpDepth, 0.0f, 100.0f) * 0.01f;
        if (depth > 0.0f)
        {
            double cyc;
            const double latPpq = (double)(Nn / 2) * clampv(tr.bpm, 20.0, 999.0) / (60.0 * sr);
            if (S.pumpSync) cyc = (freePpq - latPpq) / noteQuarters(S.pumpNote);
            else cyc = freeCycles - (double)(Nn / 2) * (double)S.pumpRate / sr;
            cyc -= std::floor(cyc);
            const float ph = (float)cyc;
            env = smooth01(ph / 0.1f) * (1.0f - smooth01((ph - 0.5f) / 0.1f));
        }
        pumpFeed.store(depth > 0.0f ? env : 1.0f, std::memory_order_relaxed);
        const float redEff = clampv(S.reduction, 0.0f, 60.0f) * (1.0f - depth * (1.0f - env));
        const float floorG = std::pow(10.0f, -redEff * 0.05f);

        // ---- detection and the target gain ----
        const int w = (int)std::lround((double)clampv(S.freqSmooth, 0.0f, 100.0f) * 0.12 * (1.0 - 0.9 * (double)art));
        const float kneeW = 8.0f - 6.5f * art, kneeLo = kneeCenter - kneeW * 0.5f;
        const float thr = S.threshold, tilt = S.tilt;
        const float tonal = clampv(S.tonal, -100.0f, 100.0f) * 0.01f;
        if (tonal != 0.0f)
        {
            for (int k = 0; k < nbb; ++k)
            {
                const int a0 = k + 3, a1 = std::min(k + 6, nbb - 1), b1 = k - 3, b0 = std::max(k - 6, 0);
                double sum = 0.0; int cnt = 0;
                if (a0 <= a1) { sum += cum[(size_t)a1 + 1] - cum[(size_t)a0]; cnt += a1 - a0 + 1; }
                if (b0 <= b1) { sum += cum[(size_t)b1 + 1] - cum[(size_t)b0]; cnt += b1 - b0 + 1; }
                const float ctx = cnt > 0 ? (float)(sum / cnt) : pw[(size_t)k];
                const float cdB = 10.0f * std::log10((pw[(size_t)k] + 1e-30f) / (ctx + 1e-30f));
                tmpT[(size_t)k] = smooth01((cdB - 6.0f) * 0.1f);
            }
            for (int k = 0; k < nbb; ++k)
            {
                float t = tmpT[(size_t)k];
                if (k > 0) t = std::max(t, tmpT[(size_t)k - 1]);
                if (k < nbb - 1) t = std::max(t, tmpT[(size_t)k + 1]);
                tau[(size_t)k] = t;
            }
        }
        const float upC = coefFor((double)clampv(S.attack, 0.0f, 1000.0f) * (1.0 - (double)art), hopSec);
        const float dnC = coefFor((double)clampv(S.release, 0.0f, 10000.0f) * (1.0 - (double)art), hopSec);
        const bool dispDue = (dispCounter += Nn / 4) >= (int)(0.025 * sr);
        if (dispDue) dispCounter = 0;
        for (int k = 0; k < nbb; ++k)
        {
            float tg = 1.0f;
            if (haveNoise)
            {
                const float nDb = hasProf ? profBin[(size_t)k] : 10.0f * std::log10(nz[(size_t)k]) + autoBias;
                const float psm = w > 0 ? box(k, w) : pw[(size_t)k];
                float rdB = 10.0f * std::log10(psm + 1e-30f) - nDb - (thr + tilt * octs[(size_t)k]);
                if (art > 0.0f) rdB += art * 9.0f * rng.bif();
                float sk = smooth01((rdB - kneeLo) / kneeW);
                if (art > 0.0f) sk += ((sk > 0.5f ? 1.0f : 0.0f) - sk) * 0.85f * art;
                tg = floorG + (1.0f - floorG) * sk;
            }
            if (tonal != 0.0f) tg *= tonal < 0.0f ? 1.0f + tonal * (1.0f - tau[(size_t)k]) : 1.0f - tonal * tau[(size_t)k];
            float& gk = g[(size_t)k];
            gk += (tg - gk) * (tg > gk ? upC : dnC);
            mult[(size_t)k] = S.listen == 1 ? 1.0f - gk : gk;
        }

        // ---- the feeds for the display ----
        if (dispDue) updateDisplay(nbb, haveNoise, thr, tilt);

        // ---- apply, per channel ----
        const float level = S.freezeLevel <= -59.5f ? 0.0f : std::pow(10.0f, clampv(S.freezeLevel, -60.0f, 24.0f) * 0.05f);
        const float fzTarget = S.freeze ? level : 0.0f;
        fzG += (fzTarget - fzG) * (float)(1.0 - std::exp(-hopSec / 0.15));
        if (fzG < 1e-6f && fzTarget == 0.0f) fzG = 0.0f;
        const bool holdRes = S.freeze || fzG > 0.0f;
        const bool capture = level > 0.0f && !holdRes;
        const float aC = (float)(1.0 - std::exp(-hopSec / 0.25));
        const bool startFreeze = S.freeze && !wasFrozen;
        wasFrozen = S.freeze;
        frozenFeed.store(S.freeze, std::memory_order_relaxed);
        const float amt = clampv(S.smear, 0.0f, 100.0f) * 0.01f;
        const float decay = (float)std::exp(-hopSec / (clampv(S.smearTime, 1.0f, 20000.0f) * 0.001));
        const int crush = S.crush;
        const int scQ = (int)(clampv(S.scramble, 0.0f, 100.0f) * 0.01f * 2048.0f);
        for (int c = 0; c < 2; ++c)
        {
            float* s = sp[c];
            float* RM = rm[c].data();
            s[0] *= mult[0];
            s[1] *= mult[(size_t)nbb - 1];
            for (int k = 1; k < nbb - 1; ++k)
            {
                float re = s[2 * k], im = s[2 * k + 1];
                if (capture) RM[k] += (std::sqrt(re * re + im * im) * (1.0f - g[(size_t)k]) - RM[k]) * aC;
                const float m = mult[(size_t)k];
                s[2 * k] = re * m; s[2 * k + 1] = im * m;
            }
            // smear: each bin's strongest recent value rings on, turning like a steady partial
            if (amt > 0.0f)
            {
                float* HR = hr[c].data(); float* HI = hi[c].data();
                for (int k = 1; k < nbb - 1; ++k)
                {
                    float a = HR[k] * decay, b = HI[k] * decay;
                    switch (k & 3) { case 1: { const float t = a; a = -b; b = t; break; } case 2: a = -a; b = -b; break;
                                     case 3: { const float t = a; a = b; b = -t; break; } default: break; }
                    float re = s[2 * k], im = s[2 * k + 1];
                    if (a * a + b * b < 1e-24f) a = b = 0.0f;
                    if (re * re + im * im >= a * a + b * b) { a = re; b = im; }
                    else { re += amt * (a - re); im += amt * (b - im); s[2 * k] = re; s[2 * k + 1] = im; }
                    HR[k] = a; HI[k] = b;
                }
                smearWas = true;
            }
            else if (smearWas) { std::fill(hr[c].begin(), hr[c].end(), 0.0f); std::fill(hi[c].begin(), hi[c].end(), 0.0f); if (c == 1) smearWas = false; }
            // bin crush: bands of `crush` bins share one magnitude (the RMS of the band), each bin keeps its phase
            if (crush > 1)
            {
                for (int k0 = 1; k0 < nbb - 1; k0 += crush)
                {
                    const int k1 = std::min(k0 + crush, nbb - 1);
                    float sum = 0.0f;
                    for (int k = k0; k < k1; ++k) sum += s[2 * k] * s[2 * k] + s[2 * k + 1] * s[2 * k + 1];
                    const float avg = sum / (float)(k1 - k0);
                    if (!(avg > 0.0f)) continue;
                    for (int k = k0; k < k1; ++k)
                    {
                        const float m2 = s[2 * k] * s[2 * k] + s[2 * k + 1] * s[2 * k + 1];
                        if (m2 < 1e-30f) continue;
                        const float sc = std::sqrt(avg / m2);
                        s[2 * k] *= sc; s[2 * k + 1] *= sc;
                    }
                }
            }
            // scramble: every bin's phase turned by a random angle up to +-180 degrees x SCRAMBLE
            if (scQ > 0)
            {
                for (int k = 1; k < nbb - 1; ++k)
                {
                    const int u = (int)(rng.next() >> 20) - 2048;
                    const int idx = ((u * scQ) >> 11) & 4095;
                    const float cs = cosT[idx], sn = sinT[idx];
                    const float re = s[2 * k], im = s[2 * k + 1];
                    s[2 * k] = re * cs - im * sn; s[2 * k + 1] = re * sn + im * cs;
                }
            }
            // freeze: the held removed spectrum as steady partials whose phases wander
            if (startFreeze)
                for (int k = 1; k < nbb - 1; ++k) { const int idx = (int)(rng.next() >> 20); zr[c][(size_t)k] = cosT[idx]; zi[c][(size_t)k] = sinT[idx]; }
            if (fzG > 0.0f)
            {
                float* ZR = zr[c].data(); float* ZI = zi[c].data();
                for (int k = 1; k < nbb - 1; ++k)
                {
                    float a = ZR[k], b = ZI[k];
                    switch (k & 3) { case 1: { const float t = a; a = -b; b = t; break; } case 2: a = -a; b = -b; break;
                                     case 3: { const float t = a; a = b; b = -t; break; } default: break; }
                    const int idx = ((int)(((float)(rng.next() >> 8) * (1.0f / 16777216.0f) - 0.5f) * 782.0f)) & 4095;   // +-0.6 rad
                    const float cj = cosT[idx], sj = sinT[idx];
                    const float na = a * cj - b * sj, nbv = a * sj + b * cj;
                    const float f = 1.5f - 0.5f * (na * na + nbv * nbv);
                    ZR[k] = na * f; ZI[k] = nbv * f;
                    const float mag = RM[k] * fzG;
                    s[2 * k] += mag * ZR[k]; s[2 * k + 1] += mag * ZI[k];
                }
            }
        }
    }

    void updateDisplay(int nbb, bool haveNoise, float thr, float tilt)
    {
        std::memset(aIn, 0, sizeof aIn); std::memset(aNoise, 0, sizeof aNoise); std::memset(aThr, 0, sizeof aThr);
        std::memset(aGain, 0, sizeof aGain); std::memset(aCnt, 0, sizeof aCnt);
        for (int k = 0; k < nbb; ++k)
        {
            const int c = binCell[(size_t)k];
            aCnt[c] += 1.0f;
            aIn[c] += pw[(size_t)k];
            aGain[c] += g[(size_t)k];
            if (haveNoise)
            {
                const float nDb = hasProf ? profBin[(size_t)k] : 10.0f * std::log10(nz[(size_t)k]) + autoBias;
                aNoise[c] += nDb;
                aThr[c] += nDb + thr + tilt * octs[(size_t)k] + kneeCenter;
            }
        }
        float vIn[kGrid], vNo[kGrid], vTh[kGrid], vGr[kGrid]; bool have[kGrid];
        for (int i = 0; i < kGrid; ++i)
        {
            have[i] = aCnt[i] > 0.0f;
            if (!have[i]) continue;
            vIn[i] = 10.0f * std::log10(aIn[i] / aCnt[i] + 1e-20f);
            vGr[i] = 20.0f * std::log10(aGain[i] / aCnt[i] + 1e-6f);
            vNo[i] = haveNoise ? aNoise[i] / aCnt[i] : -200.0f;
            vTh[i] = haveNoise ? aThr[i] / aCnt[i] : -200.0f;
        }
        fillGaps(vIn, have); fillGaps(vGr, have);
        if (haveNoise) { fillGaps(vNo, have); fillGaps(vTh, have); }
        else for (int i = 0; i < kGrid; ++i) vNo[i] = vTh[i] = -200.0f;
        for (int i = 0; i < kGrid; ++i)
        {
            dIn[i].store(vIn[i], std::memory_order_relaxed); dGain[i].store(vGr[i], std::memory_order_relaxed);
            dNoise[i].store(vNo[i], std::memory_order_relaxed); dThr[i].store(vTh[i], std::memory_order_relaxed);
        }
        noiseFeed.store(haveNoise, std::memory_order_relaxed);
    }

    // the knee: the gate is closed below kneeCenter - W/2 dB over the noise estimate (plus THRESHOLD) and open above
    // kneeCenter + W/2; autoBias raises the tracked floor (a minimum follower sits under the mean) to the noise's mean power
    static constexpr float kneeCenter = 7.0f, autoBias = 2.5f;

    Settings S;
    Transport tr;
    double sr = 48000.0;
    int maxN = 8192, N = 2048, nb = 1025, curIdx = 2;
    bool settingsSeen = false;
    STFT stft[kNumSizes];
    DelayLine dry[2];
    float dryB[2][kChunk] = {};
    float mixS = 1.0f, outS = 1.0f, smoothK = 0.004f;
    // the switch of FFT size: 0 running, 1 fading out, 3 faded out (switch at the end of the chunk), 4 silent until the new
    // size's first output, 2 fading in
    int fadeState = 0, holdLeft = 0;
    float fadeG = 1.0f, fadeStep = 0.002f;
    std::atomic<int> latencyNow { 2048 };

    static constexpr int kSubs = 8;
    static constexpr int kFloorHalf = 8;
    static constexpr float kFloorLift = 1.6f;   // +2 dB
    std::vector<float> subMin;
    int subCount = 0, subPos = 0;
    std::vector<float> g, nz, sS, curMin, profBin, pw, octs, tmpT, tau, mult, hr[2], hi[2], rm[2], zr[2], zi[2];
    std::vector<double> cum, cumF;
    std::vector<int> binCell;
    bool autoInit = true, wasFrozen = false, smearWas = false;
    float fzG = 0.0f;
    fx::Rng rng;
    float sinT[4096], cosT[4096];

    // the profile
    float prof[kGrid] = {};
    bool hasProf = false, learning_ = false;
    int learnFrames = 0;
    double gsum[kGrid] = {}, gcnt[kGrid] = {};
    std::atomic<bool> learnReq { false }, learnActive { false }, clearReq { false }, pubHas { false };
    std::atomic<float> learnSecs { 0.0f };
    std::atomic<uint32_t> pubVer { 0 };
    std::atomic<float> pubDb[kGrid];
    SpscPtrQueue<Profile, 8> incoming, retired;

    // tempo
    double freePpq = 0.0, freeCycles = 0.0;

    // the display
    int dispCounter = 0;
    float aIn[kGrid], aNoise[kGrid], aThr[kGrid], aGain[kGrid], aCnt[kGrid];
    std::atomic<float> dIn[kGrid], dNoise[kGrid], dThr[kGrid], dGain[kGrid];
    std::atomic<bool> noiseFeed { false }, frozenFeed { false };
    std::atomic<float> pumpFeed { 1.0f };
};

}} // namespace pump::hush
