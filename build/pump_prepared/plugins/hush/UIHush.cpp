// pump HUSH: interface. The spectrum screen: the input spectrum (filled), the noise estimate (the learned profile, or the
// tracked floor, in the contrasting colour), the threshold curve and, hanging from the top, the gain reduction of every
// bin (filled); drag it: up/down = THRESHOLD, left/right = TILT. LEARN is the big key: it averages the noise while it is on
// and keeps the profile with the session. Right of the screen: CLEAR, AUTO, LISTEN (output or the removed noise), the FFT
// size. Below: the denoiser (reduction, threshold, tilt, attack, release, smoothing), the creative stages (artifacts, smear,
// bin crush, scramble, tonal / noisy), FREEZE, the PUMP and the output.
#include "ui/PumpUI.hpp"
#include "PluginHush.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::hush;

class UIHush : public PumpUI {
public:
    UIHush() : PumpUI(params().data(), kNumParams, &presets(), pump::accents::hush(), "HUSH", 940, 480, kBypass)
    {
        learnBtn = addButton("LEARN", [this]() { toggleLearn(); }, [this]() { return plug && plug->engine.learning(); });
        learnBtn->tip = "Learn: while it is on, the noise of every bin is averaged. Play only the noise (a gap, a room tone), then press again. The profile is saved with the session  (L)";
        clearBtn = addButton("CLEAR", [this]() { clearProfile(); });
        clearBtn->small = true;
        clearBtn->tip = "Clear the learned profile (AUTO takes over if it is on)  (C)";
        autoBtn = addToggle(kAuto, "AUTO");
        autoBtn->small = true;
        autoBtn->tip = "Auto floor: with no learned profile, track the noise floor of every bin (each bin's quietest moment in the last 3 s)  (A)";
        listenSeg = addSegmented(kListen, { "OUTPUT", "NOISE" });
        listenSeg->tip = "Listen: the denoised output, or only what was taken away, the ghost  (N)";
        fftSeg = addSegmented(kFftSize, { "512", "1K", "2K", "4K", "8K" });
        fftSeg->tip = "FFT size: small = sharp in time and metallic, big = fine in pitch and smeared. Switching fades out and in; the latency is the size";

        reductionDial = addDial(kReduction, "REDUCTION");
        reductionDial->tip = "Reduction: how far the bins taken for noise are pulled down (the floor of the gain), 0-60 dB";
        thresholdDial = addDial(kThreshold, "THRESHOLD", Dial::Medium, true);
        thresholdDial->tip = "Threshold: how far over the noise estimate a bin has to be to count as signal. Drag the screen up/down";
        tiltDial = addDial(kTilt, "TILT", Dial::Medium, true);
        tiltDial->tip = "Tilt: the threshold's slope across frequency, dB per octave about 1 kHz. Drag the screen left/right";
        attackDial = addDial(kAttack, "ATTACK");
        attackDial->tip = "Attack: how fast a bin's gain opens";
        releaseDial = addDial(kRelease, "RELEASE");
        releaseDial->tip = "Release: how fast a bin's gain closes. Low attack and release = classic musical-noise birdies";
        smoothDial = addDial(kFreqSmooth, "SMOOTH");
        smoothDial->tip = "Freq smooth: the detection is averaged over neighbouring bins. Low = birdies, high = clean";
        reductionDial->tabGroup = thresholdDial->tabGroup = tiltDial->tabGroup = attackDial->tabGroup = releaseDial->tabGroup = smoothDial->tabGroup = 1;

        artDial = addDial(kArtifacts, "ARTIFACTS");
        artDial->tip = "Artifacts: exaggerates the musical noise: no smoothing, random thresholds, a hard on/off mask";
        smearDial = addDial(kSmear, "SMEAR");
        smearDial->tip = "Smear: the kept partials ring on, every bin holds its strongest value and fades over SMEAR TIME (a spectral reverb)";
        smearTimeDial = addDial(kSmearTime, "TIME");
        smearTimeDial->tip = "Smear time: how long the held bins take to fade";
        crushDial = addDial(kCrush, "CRUSH");
        crushDial->tip = "Bin crush: bins grouped in bands of N share one magnitude: a blocky, lo-fi spectrum (1 = off)";
        scrambleDial = addDial(kScramble, "SCRAMBLE");
        scrambleDial->tip = "Scramble: random phase on every bin: whisper textures";
        tonalDial = addDial(kTonal, "TONAL/NOISY", Dial::Medium, true);
        tonalDial->tip = "Tonal / noisy: left keeps only the peaky tonal bins, right keeps only the noisy ones";
        artDial->tabGroup = smearDial->tabGroup = smearTimeDial->tabGroup = crushDial->tabGroup = scrambleDial->tabGroup = tonalDial->tabGroup = 2;

        freezeBtn = addToggle(kFreeze, "FREEZE");
        freezeBtn->tip = "Freeze: hold the removed spectrum and keep resynthesising it with wandering phases, a drone made of the noise  (F)";
        freezeLevelDial = addDial(kFreezeLevel, "LEVEL");
        freezeLevelDial->tip = "Freeze level: how loud the frozen drone is mixed in";

        syncBtn = addToggle(kPumpSync, "SYNC");
        syncBtn->small = true;
        syncBtn->tip = "Sync: the pump follows a note division of the host tempo (120 BPM without a host tempo); off = a free rate  (S)";
        pumpRateDial = addDial(kPumpRate, "RATE");
        pumpDepthDial = addDial(kPumpDepth, "DEPTH");
        pumpDepthDial->tip = "Pump depth: how much of the reduction is gated off on the beat's second half (0 = off)";
        pumpRateDial->tabGroup = pumpDepthDial->tabGroup = 3;

        mixDial = addDial(kMix, "MIX");
        mixDial->tip = "Mix: the dry signal is delayed to line up with the denoised one (the FFT size, reported as latency)";
        outDial = addDial(kOutGain, "OUTPUT", Dial::Medium, true);
        outDial->tip = "Output gain";
        mixDial->tabGroup = outDial->tabGroup = 4;

        for (int i = 0; i < kGrid; ++i) { sIn[i] = -120.0f; sNoise[i] = sThr[i] = -200.0f; sGain[i] = 0.0f; }
        if (auto* p = static_cast<PluginHush*>(pluginPtr())) plug = p;
        bindControls();
    }

protected:
    std::string formatParam(int i, float v) const override
    {
        char b[32];
        switch (i)
        {
        case kReduction: std::snprintf(b, sizeof b, "%.0f dB", v); return b;
        case kThreshold: std::snprintf(b, sizeof b, "%+.1f dB", v); return b;
        case kTilt: if (std::fabs(v) < 0.05f) return "FLAT"; std::snprintf(b, sizeof b, "%+.1f dB/OCT", v); return b;
        case kFftSize: std::snprintf(b, sizeof b, "%d", sizeFor(rate(), (int)std::lround(v))); return b;
        case kArtifacts: case kSmear: case kScramble: case kPumpDepth: if (v < 0.5f) return "OFF"; break;
        case kCrush: if (v < 1.5f) return "OFF"; std::snprintf(b, sizeof b, "%d BINS", (int)std::lround(v)); return b;
        case kFreezeLevel: if (v <= kFreezeLevelMin + 0.05f) return "-INF"; std::snprintf(b, sizeof b, "%+.0f dB", v); return b;
        case kTonal:
            if (std::fabs(v) < 0.5f) return "OFF";
            std::snprintf(b, sizeof b, "%s %.0f%%", v < 0 ? "TONAL" : "NOISY", std::fabs(v)); return b;
        default: break;
        }
        return PumpUI::formatParam(i, v);
    }

    // SYNC turns the pump's rate into a note division
    void bindControls()
    {
        const bool sync = value(kPumpSync) >= 0.5f;
        pumpRateDial->param = sync ? kPumpNote : kPumpRate;
        pumpRateDial->label = sync ? "NOTE" : "RATE";
        pumpRateDial->tip = sync ? "Pump division: the note the gate follows at the host tempo" : "Pump rate, 0.1-20 Hz";
    }
    void onParamChanged(int, float) override { bindControls(); }
    void onPresetApplied() override { bindControls(); }

    void layout() override
    {
        screenR = Rect(14, 54, 690, 174);
        const float rx = 722, rw = 176;
        meterL = Rect(910, 54, 9, 174);
        meterR = Rect(921, 54, 9, 174);
        learnBtn->r = Rect(rx, 54, rw, 46);
        clearBtn->r = Rect(rx, 108, 82, 26);
        autoBtn->r = Rect(rx + 94, 108, 82, 26);
        listenCapY = 152;
        listenSeg->r = Rect(rx, 160, rw, 26);
        fftCapY = 198;
        fftSeg->r = Rect(rx, 206, rw, 24);

        const float y0 = 236, dy = y0 + 23;
        cleanPanel = Rect(14, y0, 456, 108);
        Dial* cd[6] = { reductionDial, thresholdDial, tiltDial, attackDial, releaseDial, smoothDial };
        for (int i = 0; i < 6; ++i) cd[i]->r = Rect(20.0f + 74.0f * (float)i, dy, 72, Dial::heightFor(Dial::Medium));
        creativePanel = Rect(480, y0, 446, 108);
        Dial* xd[6] = { artDial, smearDial, smearTimeDial, crushDial, scrambleDial, tonalDial };
        for (int i = 0; i < 6; ++i) xd[i]->r = Rect(484.0f + 73.0f * (float)i, dy, 72, Dial::heightFor(Dial::Medium));

        const float y1 = 350, dy1 = y1 + 23;
        freezePanel = Rect(14, y1, 200, 104);
        freezeBtn->r = Rect(26, y1 + 44, 92, 40);
        freezeLevelDial->r = Rect(126, dy1, 78, Dial::heightFor(Dial::Medium));
        pumpPanel = Rect(224, y1, 430, 104);
        syncBtn->r = Rect(236, y1 + 46, 70, 24);
        pumpRateDial->r = Rect(314, dy1, 76, Dial::heightFor(Dial::Medium));
        pumpDepthDial->r = Rect(392, dy1, 76, Dial::heightFor(Dial::Medium));
        pumpR = Rect(480, y1 + 28, 164, 66);
        outPanel = Rect(664, y1, 262, 104);
        mixDial->r = Rect(672, dy1, 80, Dial::heightFor(Dial::Medium));
        outDial->r = Rect(754, dy1, 80, Dial::heightFor(Dial::Medium));
    }

    double rate() const { return plug && plug->getSampleRate() > 0.0 ? plug->getSampleRate() : 48000.0; }
    double latencyMs() const { return plug ? 1000.0 * plug->engine.latency() / rate() : 0.0; }

    void toggleLearn()
    {
        if (!plug) return;
        const bool on = !plug->engine.learning();
        plug->setLearn(on);
        learnWant = on;
        setStatus(on ? "Learning: play only the noise, then press LEARN again" : "Profile kept");
    }
    void clearProfile()
    {
        if (!plug) return;
        plug->setLearn(false);
        learnWant = false;
        plug->clearProfile();
        setStatus("Profile cleared");
    }

    void tick(float dt) override
    {
        if (!plug) return;
        outMeter.tick(plug->outPeak, dt);
        const Engine& e = plug->engine;
        // the fft keys name the sizes at this rate
        const double sr = rate();
        if (sr != fftRate)
        {
            fftRate = sr;
            fftSeg->options.clear();
            for (int i = 0; i < kNumSizes; ++i) { const int n = sizeFor(sr, i); fftSeg->options.push_back(n >= 1024 ? std::to_string(n / 1024) + "K" : std::to_string(n)); }
        }
        const float k = std::min(1.0f, dt * 14.0f);
        for (int i = 0; i < kGrid; ++i)
        {
            const float vi = e.dispIn(i), vn = e.dispNoise(i), vt = e.dispThr(i), vg = e.dispGain(i);
            sIn[i] += (vi - sIn[i]) * k;
            sGain[i] += (vg - sGain[i]) * k;
            sNoise[i] = vn < -150.0f ? -200.0f : (sNoise[i] < -150.0f ? vn : sNoise[i] + (vn - sNoise[i]) * k);
            sThr[i] = vt < -150.0f ? -200.0f : (sThr[i] < -150.0f ? vt : sThr[i] + (vt - sThr[i]) * k);
        }
        learning = e.learning(); learnSecs = e.learnSeconds(); haveProfile = e.hasProfile(); haveNoise = e.haveNoiseEstimate();
        // the pump's envelope, as a trace
        pumpHist[pumpPos] = e.pumpEnv(); pumpPos = (pumpPos + 1) % kPumpHist;
        flash = learning ? 1.0f : std::max(0.0f, flash - dt * 2.0f);
    }

    // ---- the spectrum screen ----
    float dbToY(const Rect& p, float v) const { return p.b() - (pump::clampv(v, kLo, kHi) - kLo) / (kHi - kLo) * p.h; }
    int topCell() const { return pump::clampv((int)std::lround(gridPos(rate() * 0.5)), 8, kGrid - 1); }

    void drawBody() override
    {
        drawScreen();
        drawOutMeter(outMeter, meterL, meterR);
        textAt(meterL.r() + 1, meterL.b() + 10, "OUT", kLabel, 9.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 0.8f);
        caption(listenSeg->r.x, listenCapY, "LISTEN");
        caption(fftSeg->r.x, fftCapY, "FFT SIZE");
        textAt(fftSeg->r.r(), fftCapY, formatParam(kFftSize, value(kFftSize)) + " SAMPLES", kMono, 9.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);

        strokeRect(cleanPanel, theme.dim, 1.0f);
        strokeRect(creativePanel, theme.dim, 1.0f);
        strokeRect(freezePanel, theme.dim, 1.0f);
        strokeRect(pumpPanel, theme.dim, 1.0f);
        strokeRect(outPanel, theme.dim, 1.0f);
        caption(cleanPanel.x + 12, cleanPanel.y + 12, "DENOISE");
        caption(creativePanel.x + 12, creativePanel.y + 12, "CREATIVE");
        caption(freezePanel.x + 12, freezePanel.y + 12, "FREEZE");
        caption(pumpPanel.x + 12, pumpPanel.y + 12, "PUMP");
        caption(outPanel.x + 12, outPanel.y + 12, "OUTPUT");
        char t[64];
        std::snprintf(t, sizeof t, "%.1f MS", latencyMs());
        textAt(outPanel.r() - 10, outPanel.y + 52, "LATENCY", kLabel, 9.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE, 0.8f);
        textAt(outPanel.r() - 10, outPanel.y + 66, t, kMono, 10.5f, theme.ink, ALIGN_RIGHT | ALIGN_MIDDLE);
        drawPump();
    }

    void drawScreen()
    {
        const Rect& r = screenR;
        screenBox(r);
        // the legend
        float lx = r.x + 10;
        auto key = [&](const char* s, const Color& c, bool fillKey) {
            if (fillKey) fillRect(Rect(lx, r.y + 8, 10, 8), c); else fillRect(Rect(lx, r.y + 11, 12, 2), c);
            textAt(lx + 16, r.y + 12, s, kLabel, 9.5f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE, 0.8f);
            lx += 22 + textWidth(s, kLabel, 9.5f) + 8;
        };
        key("INPUT", withAlpha2(theme.neon, theme.dark ? 0.7f : 1.0f), true);
        key("NOISE", theme.second, false);
        key("THRESHOLD", theme.ink, false);
        key("GAIN REDUCTION", withAlpha2(theme.second, 0.5f), true);
        const char* st = learning ? "LEARNING" : (haveProfile ? "PROFILE LEARNED" : (haveNoise ? "AUTO FLOOR" : "NO NOISE ESTIMATE: LEARN, OR AUTO ON"));
        char t[96];
        if (learning) std::snprintf(t, sizeof t, "LEARNING  %.1f S", learnSecs); else std::snprintf(t, sizeof t, "%s", st);
        textAt(r.r() - 10, r.y + 12, t, kMono, 10.5f, learning ? theme.ink : theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE, 0.5f);

        const Rect p(r.x + 30, r.y + 24, r.w - 42, r.h - 24 - 18);
        const int top = topCell();
        auto X = [&](int i) { return p.x + (float)i / (float)top * p.w; };
        save();
        scissor(p.x, p.y, p.w, p.h);
        for (float v = -80.0f; v <= 20.0f; v += 20.0f) line(p.x, dbToY(p, v), p.r(), dbToY(p, v), theme.grid, 1.0f);
        for (double f : { 100.0, 1000.0, 10000.0 })
        {
            const float x = p.x + (float)(gridPos(f) / (double)top) * p.w;
            line(x, p.y, x, p.b(), theme.grid, 1.0f);
        }
        // the input spectrum, filled
        beginPath();
        moveTo(X(0), p.b());
        for (int i = 0; i <= top; ++i) lineTo(X(i), dbToY(p, sIn[i]));
        lineTo(X(top), p.b());
        closePath();
        fillColor(withAlpha2(theme.neon, theme.dark ? 0.55f : 0.85f)); fill();
        beginPath();
        for (int i = 0; i <= top; ++i) { if (i == 0) moveTo(X(i), dbToY(p, sIn[i])); else lineTo(X(i), dbToY(p, sIn[i])); }
        strokeColor(theme.ink); strokeWidth(1.0f); lineJoin(ROUND); stroke();
        // the gain reduction, hanging from the top: 60 dB = 60 % of the height
        beginPath();
        moveTo(X(0), p.y);
        for (int i = 0; i <= top; ++i) lineTo(X(i), p.y + std::min(1.0f, -sGain[i] / 60.0f) * 0.6f * p.h);
        lineTo(X(top), p.y);
        closePath();
        fillColor(withAlpha2(theme.second, theme.dark ? 0.40f : 0.42f)); fill();
        // the noise estimate and the threshold
        if (sNoise[0] > -150.0f)
        {
            beginPath();
            for (int i = 0; i <= top; ++i) { if (i == 0) moveTo(X(i), dbToY(p, sNoise[i])); else lineTo(X(i), dbToY(p, sNoise[i])); }
            strokeColor(theme.second); strokeWidth(2.0f); lineJoin(ROUND); stroke();
            beginPath();
            for (int i = 0; i <= top; ++i) { if (i == 0) moveTo(X(i), dbToY(p, sThr[i])); else lineTo(X(i), dbToY(p, sThr[i])); }
            strokeColor(withAlpha2(theme.ink, 0.85f)); strokeWidth(1.2f); lineJoin(ROUND); stroke();
        }
        restore();
        // scales
        for (float v = -80.0f; v <= 20.0f; v += 20.0f)
        {
            char s[16]; std::snprintf(s, sizeof s, "%+.0f", v);
            textAt(p.x - 4, dbToY(p, v), s, kMono, 8.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        struct L { double f; const char* t; };
        for (const L& l : { L{ 50, "50" }, L{ 100, "100" }, L{ 200, "200" }, L{ 500, "500" }, L{ 1000, "1K" }, L{ 2000, "2K" }, L{ 5000, "5K" }, L{ 10000, "10K" }, L{ 20000, "20K" } })
            if (gridPos(l.f) <= (double)top) textAt(p.x + (float)(gridPos(l.f) / (double)top) * p.w, r.b() - 8, l.t, kMono, 9.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE);
        // learning: a frame in the contrasting colour
        if (flash > 0.01f) strokeRect(r.inset(1.5f), withAlpha2(theme.second, flash), 3.0f);
    }

    void drawPump()
    {
        const Rect& r = pumpR;
        fillRect(r, theme.screen);
        strokeRect(r, theme.ink, 1.5f);
        const bool on = value(kPumpDepth) >= 0.5f;
        save();
        scissor(r.x, r.y, r.w, r.h);
        beginPath();
        moveTo(r.x, r.b());
        for (int i = 0; i < kPumpHist; ++i)
        {
            const float v = pumpHist[(pumpPos + i) % kPumpHist];
            lineTo(r.x + (float)i / (float)(kPumpHist - 1) * r.w, r.b() - 4.0f - v * (r.h - 10.0f));
        }
        lineTo(r.r(), r.b());
        closePath();
        fillColor(withAlpha2(on ? theme.neon : theme.dim, on ? (theme.dark ? 0.6f : 0.9f) : 0.4f)); fill();
        restore();
        textAt(r.x + 6, r.y + 9, "REDUCTION GATE", kLabel, 8.5f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE, 0.8f);
    }

    // drag the screen: up/down = threshold, left/right = tilt
    bool bodyMouseDown(float x, float y, int button, uint mod, bool dbl) override
    {
        if (!screenR.contains(x, y)) return false;
        if (dbl || cmdKey(mod))
        {
            beginGroup(); setParamGesture(kThreshold, spec(kThreshold).def); setParamGesture(kTilt, spec(kTilt).def); endGroup();
            return false;
        }
        dragging_ = true; dragX = x; dragY = y; dragF = 1.0f;
        dragA = norm(kThreshold); dragB = norm(kTilt);
        beginEdit(kThreshold); beginEdit(kTilt);
        return true;
    }
    void bodyMouseDrag(float x, float y, uint mod) override
    {
        if (!dragging_) return;
        const float f = (mod & kModifierShift) ? 0.15f : 1.0f;
        if (f != dragF) { dragF = f; dragX = x; dragY = y; dragA = norm(kThreshold); dragB = norm(kTilt); }
        setParamNorm(kThreshold, dragA + (dragY - y) * 0.004f * f);
        setParamNorm(kTilt, dragB + (x - dragX) * 0.0025f * f);
        setStatus(paramStatus(kThreshold) + "    " + paramStatus(kTilt));
    }
    void bodyMouseUp(float, float) override
    {
        if (!dragging_) return;
        endEdit(kTilt); endEdit(kThreshold);
        dragging_ = false;
    }
    void bodyHover(float x, float y) override
    {
        if (screenR.contains(x, y)) setStatus("Drag the screen: up/down = threshold, left/right = tilt (Shift = fine, double-click = reset; wheel = reduction)");
    }
    bool bodyScroll(float x, float y, float dy, uint mod) override
    {
        if (!screenR.contains(x, y)) return false;
        const float step = (mod & kModifierShift) ? 0.004f : 0.03f;
        beginEdit(kReduction); setParamNorm(kReduction, norm(kReduction) + (dy > 0 ? step : -step)); endEdit(kReduction);
        setStatus(paramStatus(kReduction));
        return true;
    }
    bool keyPress(uint key, uint mod) override
    {
        if (cmdKey(mod)) return false;
        const uint k = key >= 'A' && key <= 'Z' ? key + 32 : key;
        if (k == 'l') { toggleLearn(); return true; }
        if (k == 'c') { clearProfile(); return true; }
        if (k == 'f') { setParamGesture(kFreeze, value(kFreeze) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 'a') { setParamGesture(kAuto, value(kAuto) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 'n') { setParamGesture(kListen, value(kListen) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 's') { setParamGesture(kPumpSync, value(kPumpSync) >= 0.5f ? 0.0f : 1.0f); return true; }
        return false;
    }
    std::vector<std::pair<std::string, std::string>> helpLines() override
    {
        return {
            { "LEARN / L", "average the noise while it is on (play only the noise); the profile is saved with the session" },
            { "CLEAR / C", "drop the profile (AUTO takes over if on)" },
            { "Drag the screen", "up/down = threshold, left/right = tilt (double-click resets both)" },
            { "FREEZE / F", "hold the removed spectrum as an endless drone" },
            { "N / A / S", "listen to the noise, auto floor, pump sync" },
        };
    }
    std::string footerInfo() override
    {
        char buf[128];
        std::snprintf(buf, sizeof buf, "%s   FFT %d   LATENCY %.1f MS", learning ? "LEARNING" : (haveProfile ? "PROFILE LEARNED" : (haveNoise ? "AUTO FLOOR" : "NO NOISE ESTIMATE")),
                      sizeFor(rate(), (int)value(kFftSize)), latencyMs());
        return buf;
    }

private:
    static constexpr float kLo = -100.0f, kHi = 30.0f;
    static constexpr int kPumpHist = 160;
    PluginHush* plug = nullptr;
    Rect screenR, meterL, meterR, cleanPanel, creativePanel, freezePanel, pumpPanel, outPanel, pumpR;
    OutMeter outMeter;
    float sIn[kGrid], sNoise[kGrid], sThr[kGrid], sGain[kGrid];
    float pumpHist[kPumpHist] = {};
    int pumpPos = 0;
    float listenCapY = 0, fftCapY = 0, flash = 0.0f, learnSecs = 0.0f;
    bool learning = false, haveProfile = false, haveNoise = false, learnWant = false, dragging_ = false;
    double fftRate = 0.0;
    float dragX = 0, dragY = 0, dragA = 0, dragB = 0, dragF = 1.0f;

    Button *learnBtn, *clearBtn, *autoBtn, *freezeBtn, *syncBtn;
    Segmented *listenSeg, *fftSeg;
    Dial *reductionDial, *thresholdDial, *tiltDial, *attackDial, *releaseDial, *smoothDial, *artDial, *smearDial, *smearTimeDial, *crushDial, *scrambleDial,
         *tonalDial, *freezeLevelDial, *pumpRateDial, *pumpDepthDial, *mixDial, *outDial;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIHush)
};

UI* createUI() { return new UIHush(); }

END_NAMESPACE_DISTRHO
