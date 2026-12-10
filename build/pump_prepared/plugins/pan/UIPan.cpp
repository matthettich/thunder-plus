// pump PAN: interface. An L-C-R arc with the position as a dot and its trail (drag it: the CENTER), the LFO's shape over two
// cycles with the playhead (drag: left/right = PHASE, up/down = DEPTH) and a scrolling trace of the position over the last
// seconds. Below: the LFO (rate or note, phase, depth, center, smooth), the input follower (env amount, retrigger and its
// threshold), the bass split, the pan law, the output.
#include "ui/PumpUI.hpp"
#include "PluginPan.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::pan;

class UIPan : public PumpUI {
public:
    UIPan() : PumpUI(params().data(), kNumParams, &presets(), pump::accents::pan(), "PAN", 900, 448, kBypass)
    {
        modeSeg = addSegmented(kMode, { "BALANCE", "PAN", "ROTATE", "HAAS" });
        modeSeg->tip = "Mode: Balance turns one side down (the stereo image stays), Pan sums to mono and places it by the pan law, Rotate turns the image M/S-style, Haas delays one channel by up to 1.2 ms";
        shapeSeg = addSegmented(kShape, { "SINE", "TRI", "SQUARE", "SAW UP", "SAW DN", "RANDOM", "DRIFT", "BOUNCE" });
        shapeSeg->tip = "LFO shape. Random: a new value every cycle. Drift: glides between them. Bounce: a ball, a ping-pong that decays and speeds up, once per cycle";

        rateDial = addDial(kRate, "RATE", Dial::Small);
        phaseDial = addDial(kPhase, "PHASE", Dial::Small);
        phaseDial->tip = "Phase: where in its cycle the LFO starts (and restarts, with RETRIG)";
        depthDial = addDial(kDepth, "DEPTH", Dial::Small);
        depthDial->tip = "Depth: how far the LFO swings (100% = edge to edge)";
        centerDial = addDial(kCenter, "CENTER", Dial::Small, true);
        centerDial->tip = "Center: where the LFO swings around, -100 left to +100 right";
        smoothDial = addDial(kSmooth, "SMOOTH", Dial::Small);
        smoothDial->tip = "Smooth: rounds the square's edges and slews the position, so steps and random jumps never click";
        rateDial->tabGroup = phaseDial->tabGroup = depthDial->tabGroup = centerDial->tabGroup = smoothDial->tabGroup = 1;
        syncBtn = addToggle(kSync, "SYNC");
        syncBtn->small = true;
        syncBtn->tip = "Sync: the rate is a note division of the host tempo (120 BPM without a host tempo)   (S)";
        lockBtn = addToggle(kLock, "LOCK");
        lockBtn->small = true;
        lockBtn->tip = "Lock: while the host plays, the LFO follows the song position, so a loop always starts on the same phase   (L)";

        envDial = addDial(kEnvAmount, "ENV AMT", Dial::Small, true);
        envDial->tip = "Envelope amount: the input level pushes the position to the right (+) or to the left (-)";
        threshDial = addDial(kThreshold, "THRESH", Dial::Small);
        threshDial->tip = "Threshold: the level an onset has to reach to restart the LFO";
        envDial->tabGroup = threshDial->tabGroup = 2;
        retrigBtn = addToggle(kRetrig, "RETRIG");
        retrigBtn->small = true;
        retrigBtn->tip = "Retrigger: a transient in the input restarts the LFO at PHASE (and draws new random values)   (R)";

        keepDial = addDial(kBassKeep, "BASS KEEP", Dial::Small);
        keepDial->tip = "Bass keep: below this frequency the signal is not moved (a phase-coherent split), so a full mix keeps its low end in the centre";
        lawSeg = addSegmented(kLaw, { "-3 DB", "-4.5 DB", "-6 DB" });
        lawSeg->tip = "Pan law of Pan mode: how far down the centre is against the sides (-3 dB is equal power)";
        mixDial = addDial(kMix, "MIX", Dial::Small);
        outDial = addDial(kOutGain, "OUTPUT", Dial::Small, true);
        outDial->tip = "Output gain";
        keepDial->tabGroup = mixDial->tabGroup = outDial->tabGroup = 3;

        if (auto* p = static_cast<PluginPan*>(pluginPtr())) plug = p;
        bindControls();
    }

protected:
    static std::string posText(float p)
    {
        const int v = (int)std::lround(pump::clampv(p, -1.0f, 1.0f) * 100.0f);
        char b[16];
        if (v == 0) return "C";
        std::snprintf(b, sizeof b, v < 0 ? "L%d" : "R%d", std::abs(v));
        return b;
    }
    std::string formatParam(int i, float v) const override
    {
        char b[32];
        switch (i)
        {
        case kCenter: return posText(v * 0.01f);
        case kEnvAmount: { const int n = (int)std::lround(v); if (n == 0) return "0%"; std::snprintf(b, sizeof b, n < 0 ? "L%d%%" : "R%d%%", std::abs(n)); return b; }
        case kPhase: std::snprintf(b, sizeof b, "%.0f DEG", v); return b;
        case kBassKeep: if (v < kBassKeepOff) return "OFF"; break;
        case kRate: std::snprintf(b, sizeof b, v < 1.0f ? "%.2f Hz" : (v < 10.0f ? "%.2f Hz" : "%.1f Hz"), v); return b;
        case kThreshold: std::snprintf(b, sizeof b, "%.0f dB", v); return b;
        default: break;
        }
        return PumpUI::formatParam(i, v);
    }

    // SYNC turns the rate into a note division; the follower's threshold only matters with RETRIG
    void bindControls()
    {
        const bool sync = value(kSync) >= 0.5f;
        rateDial->param = sync ? kNote : kRate;
        rateDial->label = sync ? "NOTE" : "RATE";
        rateDial->tip = sync ? "LFO rate: a note division of the host tempo (triplets T and dotted D)" : "LFO rate, 0.01-40 Hz";
        threshDial->enabled = value(kRetrig) >= 0.5f;
    }
    void onParamChanged(int, float) override { bindControls(); }
    void onPresetApplied() override { bindControls(); }

    void layout() override
    {
        arcR = Rect(14, 58, 316, 128);
        lfoR = Rect(338, 58, 516, 128);
        meterL = Rect(862, 58, 9, 128);
        meterR = Rect(873, 58, 9, 128);
        modeSeg->r = Rect(14, 190, 316, 22);
        shapeSeg->r = Rect(338, 190, 516, 22);

        const float y1 = 220;
        lfoPanel = Rect(14, y1, 508, 98);
        Dial* d[5] = { rateDial, phaseDial, depthDial, centerDial, smoothDial };
        for (int i = 0; i < 5; ++i) d[i]->r = Rect(22.0f + 82.0f * (float)i, y1 + 22, 76, Dial::heightFor(Dial::Small));
        syncBtn->r = Rect(444, y1 + 30, 68, 24);
        lockBtn->r = Rect(444, y1 + 60, 68, 24);
        followPanel = Rect(530, y1, 356, 98);
        envDial->r = Rect(538, y1 + 22, 76, Dial::heightFor(Dial::Small));
        threshDial->r = Rect(620, y1 + 22, 76, Dial::heightFor(Dial::Small));
        retrigBtn->r = Rect(710, y1 + 30, 68, 24);
        inBarR = Rect(710, y1 + 72, 164, 10);

        const float y2 = 326;
        keepPanel = Rect(14, y2, 312, 98);
        keepDial->r = Rect(22, y2 + 22, 76, Dial::heightFor(Dial::Small));
        lawSeg->r = Rect(116, y2 + 28, 200, 24);
        outPanel = Rect(334, y2, 168, 98);
        mixDial->r = Rect(340, y2 + 22, 76, Dial::heightFor(Dial::Small));
        outDial->r = Rect(420, y2 + 22, 76, Dial::heightFor(Dial::Small));
        traceR = Rect(510, y2, 376, 98);
    }

    void tick(float dt) override
    {
        if (!plug) return;
        outMeter.tick(plug->outPeak, dt);
        const Engine& e = plug->engine;
        pos = e.position();
        lfo = e.lfoValue();
        key = e.cycleKey();
        frac = e.cycleFrac();
        envN = e.envLevel();
        bpm = e.tempo();
        e.posRing.readSmooth(hist, kHist);
        const uint32_t t = e.triggers();
        if (t != lastTrig) { lastTrig = t; hitFlash = 1.0f; }
        hitFlash = std::max(0.0f, hitFlash - dt * 3.0f);
    }

    // the rate as it runs now, in Hz
    double rateNow() const { return lfoHz(value(kSync) >= 0.5f, (int)value(kNote), value(kRate), bpm); }

    void drawBody() override
    {
        drawArc();
        drawLfo();
        drawOutMeter(outMeter, meterL, meterR);
        textAt(meterL.r() + 1, meterL.b() + 15, "OUT", kLabel, 9.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 0.8f);
        strokeRect(lfoPanel, theme.dim, 1.0f);
        strokeRect(followPanel, theme.dim, 1.0f);
        strokeRect(keepPanel, theme.dim, 1.0f);
        strokeRect(outPanel, theme.dim, 1.0f);
        caption(lfoPanel.x + 12, lfoPanel.y + 16, "LFO");
        caption(followPanel.x + 12, followPanel.y + 16, "FOLLOW");
        caption(keepPanel.x + 12, keepPanel.y + 16, "MIX SAFE");
        textAt(keepPanel.x + 116, keepPanel.y + 16, "PAN LAW (PAN MODE)", kLabel, 9.5f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE, 1.0f);
        const char* kl[] = { "below the frequency", "nothing is moved" };
        for (int i = 0; i < 2; ++i) textAt(keepPanel.x + 116, keepPanel.y + 84 - 12.0f * (float)(1 - i), kl[i], kLabel, 9.0f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE, 0.4f);
        caption(outPanel.x + 12, outPanel.y + 16, "OUTPUT");
        drawFollow();
        drawTrace();
    }

    // ---- the arc ----
    void drawArc()
    {
        const Rect& r = arcR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "POSITION");
        textAt(r.r() - 10, r.y + 14, modeNameNow(), kMono, 10.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        const float cx = r.cx(), cy = r.b() - 26.0f, R = std::min(r.w * 0.5f - 34.0f, r.h - 52.0f);
        // the arc and its ticks
        beginPath(); arc(cx, cy, R, 3.14159265f, 6.2831853f, CW); strokeColor(theme.ink); strokeWidth(1.6f); stroke();
        beginPath(); arc(cx, cy, R - 7.0f, 3.14159265f, 6.2831853f, CW); strokeColor(theme.dim); strokeWidth(1.0f); stroke();
        for (int k = -4; k <= 4; ++k)
        {
            const float a = 4.712389f + (float)k * 0.39269908f, len = (k % 4 == 0) ? 9.0f : 5.0f;
            line(cx + std::cos(a) * (R - len), cy + std::sin(a) * (R - len), cx + std::cos(a) * (R + 1.0f), cy + std::sin(a) * (R + 1.0f), theme.ink, 1.0f);
        }
        textAt(cx - R - 12, cy + 12, "L", kBold, 14.0f, theme.ink, ALIGN_CENTER | ALIGN_MIDDLE);
        textAt(cx + R + 12, cy + 12, "R", kBold, 14.0f, theme.ink, ALIGN_CENTER | ALIGN_MIDDLE);
        textAt(cx, cy - R - 10, "C", kBold, 12.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE);
        auto at = [&](float p, float rad, float& x, float& y) { const float a = 3.14159265f + (pump::clampv(p, -1.0f, 1.0f) + 1.0f) * 1.5707963f; x = cx + std::cos(a) * rad; y = cy + std::sin(a) * rad; };
        // the centre and depth range of the LFO as a band on the arc
        {
            const float c = (float)value(kCenter) * 0.01f, dp = (float)value(kDepth) * 0.01f;
            const float lo = pump::clampv(c - dp, -1.0f, 1.0f), hi = pump::clampv(c + dp, -1.0f, 1.0f);
            beginPath(); arc(cx, cy, R + 5.0f, 3.14159265f + (lo + 1.0f) * 1.5707963f, 3.14159265f + (hi + 1.0f) * 1.5707963f, CW);
            strokeColor(withAlpha2(theme.neon, theme.dark ? 0.8f : 1.0f)); strokeWidth(5.0f); lineCap(BUTT); stroke();
        }
        // the trail: the position over the last 0.6 s, fading
        constexpr int T = 14, step = 8;
        for (int k = T; k >= 1; --k)
        {
            float x, y; at(hist[kHist - 1 - k * step], R - 14.0f, x, y);
            beginPath(); circle(x, y, 2.0f + 3.0f * (1.0f - (float)k / T)); fillColor(withAlpha2(theme.second, 0.5f * (1.0f - (float)k / (T + 1)))); fill();
        }
        float x, y; at(pos, R - 14.0f, x, y);
        line(cx, cy, x, y, withAlpha2(theme.ink, 0.35f), 1.0f);
        beginPath(); circle(x, y, 8.0f); fillColor(theme.second); fill(); strokeColor(theme.ink); strokeWidth(1.8f); stroke();
        textAt(cx, cy - R * 0.38f, posText(pos), kBold, 30.0f, theme.ink, ALIGN_CENTER | ALIGN_MIDDLE, 1.0f);
        const float centre = (float)value(kCenter) * 0.01f;
        float x2, y2; at(centre, R + 14.0f, x2, y2);
        beginPath(); circle(x2, y2, 2.5f); fillColor(theme.ink); fill();
    }
    const char* modeNameNow() const { return kModeNames[pump::clampv((int)std::lround(value(kMode)), 0, kNumModes - 1)]; }

    // ---- the LFO shape over two cycles, with the playhead ----
    Rect lfoPlot() const { return Rect(lfoR.x + 28, lfoR.y + 24, lfoR.w - 40, lfoR.h - 34); }
    void drawLfo()
    {
        const Rect& r = lfoR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "LFO");
        char b[96];
        const bool sync = value(kSync) >= 0.5f;
        if (sync) std::snprintf(b, sizeof b, "%s   %.2f HZ", pump::kNoteNames[pump::clampv((int)std::lround(value(kNote)), 0, pump::kNumNotes - 1)], rateNow());
        else std::snprintf(b, sizeof b, "%.2f HZ   %.0f MS", rateNow(), 1000.0 / rateNow());
        textAt(r.r() - 10, r.y + 14, b, kMono, 10.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        const Rect p = lfoPlot();
        auto Y = [&](float v) { return p.cy() - pump::clampv(v, -1.0f, 1.0f) * p.h * 0.5f; };
        for (int k = -1; k <= 1; ++k) line(p.x, Y((float)k), p.r(), Y((float)k), k == 0 ? withAlpha2(theme.ink, 0.4f) : theme.grid, 1.0f);
        line(p.cx(), p.y, p.cx(), p.b(), theme.grid, 1.0f);
        textAt(p.x - 6, Y(1.0f) + 4, "R", kMono, 9.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        textAt(p.x - 6, Y(0.0f), "C", kMono, 9.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        textAt(p.x - 6, Y(-1.0f) - 4, "L", kMono, 9.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        const int shape = pump::clampv((int)std::lround(value(kShape)), 0, kNumShapes - 1);
        const double edge = squareSharpness(value(kSmooth));
        const float c = (float)value(kCenter) * 0.01f, dp = (float)value(kDepth) * 0.01f;
        auto curve = [&](float u) { // u 0..2
            const int cyc = u >= 1.0f ? 1 : 0;
            return pump::clampv(c + dp * (float)shapeValue(shape, (int64_t)key + cyc, (double)(u - (float)cyc), edge), -1.0f, 1.0f);
        };
        save();
        scissor(p.x - 1, p.y - 2, p.w + 2, p.h + 4);
        constexpr int N = 360;
        beginPath();
        moveTo(p.x, Y(c));
        for (int i = 0; i <= N; ++i) lineTo(p.x + p.w * (float)i / N, Y(curve(2.0f * (float)i / N - (i == N ? 1e-4f : 0.0f))));
        lineTo(p.r(), Y(c));
        closePath();
        fillColor(withAlpha2(theme.neon, theme.dark ? 0.28f : 0.55f)); fill();
        beginPath();
        for (int i = 0; i <= N; ++i) { const float x = p.x + p.w * (float)i / N, y = Y(curve(2.0f * (float)i / N - (i == N ? 1e-4f : 0.0f))); if (i == 0) moveTo(x, y); else lineTo(x, y); }
        strokeColor(theme.ink); strokeWidth(1.8f); lineJoin(ROUND); stroke();
        // the playhead (cycle position in the first of the two cycles) and the position itself
        const float px = p.x + p.w * 0.5f * pump::clampv(frac, 0.0f, 1.0f);
        line(px, p.y, px, p.b(), withAlpha2(theme.second, 0.8f), 1.2f);
        beginPath(); circle(px, Y(pos), 5.0f); fillColor(theme.second); fill(); strokeColor(theme.ink); strokeWidth(1.4f); stroke();
        restore();
        strokeRect(p, withAlpha2(theme.ink, 0.35f), 1.0f);
    }

    // ---- the follower: input level, threshold, onset flash ----
    void drawFollow()
    {
        const bool on = value(kRetrig) >= 0.5f;
        fillRect(inBarR, theme.panel2);
        fillRect(Rect(inBarR.x, inBarR.y, inBarR.w * pump::clampv(envN, 0.0f, 1.0f), inBarR.h), theme.second);
        const float tx = inBarR.x + inBarR.w * pump::clampv((value(kThreshold) + 42.0f) / 36.0f, 0.0f, 1.0f);
        if (on) line(tx, inBarR.y - 3, tx, inBarR.b() + 3, theme.ink, 1.6f);
        strokeRect(inBarR, theme.ink, 1.0f);
        textAt(inBarR.x, inBarR.y - 8, "INPUT", kLabel, 9.0f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE, 0.8f);
        if (on) textAt(inBarR.r(), inBarR.y - 8, "HIT", kMono, 10.0f, withAlpha2(theme.ink, 0.3f + 0.7f * hitFlash), ALIGN_RIGHT | ALIGN_MIDDLE, 1.0f);
        if (on && hitFlash > 0.02f) fillRect(Rect(retrigBtn->r.r() + 6, retrigBtn->r.y, 10, retrigBtn->r.h), withAlpha2(theme.neon, hitFlash));
    }

    // ---- the position over the last seconds ----
    void drawTrace()
    {
        const Rect& r = traceR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "TRACE");
        textAt(r.r() - 10, r.y + 14, "LAST 5 S", kMono, 9.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        const Rect p(r.x + 22, r.y + 24, r.w - 34, r.h - 34);
        auto Y = [&](float v) { return p.cy() - pump::clampv(v, -1.0f, 1.0f) * p.h * 0.5f; };
        for (int k = -1; k <= 1; ++k) line(p.x, Y((float)k), p.r(), Y((float)k), k == 0 ? withAlpha2(theme.ink, 0.4f) : theme.grid, 1.0f);
        textAt(p.x - 5, Y(1.0f) + 4, "R", kMono, 8.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        textAt(p.x - 5, Y(-1.0f) - 4, "L", kMono, 8.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        save();
        scissor(p.x, p.y - 2, p.w, p.h + 4);
        const int step = std::max(1, kHist / (int)p.w);
        beginPath();
        moveTo(p.x, Y(0.0f));
        for (int i = 0; i < kHist; i += step) lineTo(p.x + p.w * (float)i / (float)(kHist - 1), Y(hist[i]));
        lineTo(p.r(), Y(hist[kHist - 1])); lineTo(p.r(), Y(0.0f));
        closePath();
        fillColor(withAlpha2(theme.neon, theme.dark ? 0.25f : 0.5f)); fill();
        beginPath();
        for (int i = 0; i < kHist; i += step) { const float x = p.x + p.w * (float)i / (float)(kHist - 1), y = Y(hist[i]); if (i == 0) moveTo(x, y); else lineTo(x, y); }
        strokeColor(theme.ink); strokeWidth(1.6f); lineJoin(ROUND); stroke();
        restore();
        strokeRect(p, withAlpha2(theme.ink, 0.35f), 1.0f);
    }

    // ---- mouse: the arc (CENTER), the LFO plot (phase, depth) ----
    bool bodyMouseDown(float x, float y, int button, uint mod, bool dbl) override
    {
        if (button != kMouseButtonLeft) return false;
        const bool onArc = arcR.contains(x, y), onLfo = lfoPlot().contains(x, y);
        if (!onArc && !onLfo) return false;
        if (dbl || cmdKey(mod))
        {
            beginGroup();
            if (onArc) setParamGesture(kCenter, spec(kCenter).def);
            else { setParamGesture(kPhase, spec(kPhase).def); setParamGesture(kDepth, spec(kDepth).def); }
            endGroup();
            return false;
        }
        drag = onArc ? DragArc : DragLfo;
        dragX = x; dragY = y; dragF = 1.0f;
        dragA = norm(kPhase); dragB = norm(kDepth);
        if (onArc) { beginEdit(kCenter); dragArc(x, mod); }
        else { beginEdit(kPhase); beginEdit(kDepth); }
        return true;
    }
    void dragArc(float x, uint mod)
    {
        const float cx = arcR.cx(), R = std::min(arcR.w * 0.5f - 34.0f, arcR.h - 52.0f);
        const float f = (mod & kModifierShift) ? 0.2f : 1.0f;
        if (f != dragF) { dragF = f; dragX = x; dragA = (float)value(kCenter); }
        const float v = f == 1.0f ? (x - cx) / R * 100.0f : dragA + (x - dragX) / R * 100.0f * f;
        setParam(kCenter, pump::clampv(std::round(v), -100.0f, 100.0f));
        setStatus(paramStatus(kCenter));
    }
    void bodyMouseDrag(float x, float y, uint mod) override
    {
        if (drag == DragArc) { dragArc(x, mod); return; }
        if (drag != DragLfo) return;
        const float f = (mod & kModifierShift) ? 0.15f : 1.0f;
        if (f != dragF) { dragF = f; dragX = x; dragY = y; dragA = norm(kPhase); dragB = norm(kDepth); }
        setParamNorm(kPhase, dragA + (x - dragX) * 0.0022f * f);
        setParamNorm(kDepth, dragB + (dragY - y) * 0.004f * f);
        setStatus(paramStatus(kPhase) + "    " + paramStatus(kDepth));
    }
    void bodyMouseUp(float, float) override
    {
        if (drag == DragArc) endEdit(kCenter);
        else if (drag == DragLfo) { endEdit(kDepth); endEdit(kPhase); }
        drag = DragNone;
    }
    void bodyHover(float x, float y) override
    {
        if (arcR.contains(x, y)) setStatus("Drag the arc: CENTER, where the LFO swings around (Shift = fine, double-click = reset)");
        else if (lfoPlot().contains(x, y)) setStatus("The LFO over two cycles: drag left/right = PHASE, up/down = DEPTH (Shift = fine, double-click = reset)");
        else if (traceR.contains(x, y)) setStatus("The position over the last few seconds");
        else if (inBarR.contains(x, y)) setStatus("The input level the follower sees; the line is the retrigger threshold");
    }
    bool keyPress(uint key_, uint mod) override
    {
        if (cmdKey(mod)) return false;
        const uint k = key_ >= 'A' && key_ <= 'Z' ? key_ + 32 : key_;
        if (k == 's') { setParamGesture(kSync, value(kSync) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 'l') { setParamGesture(kLock, value(kLock) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 'r') { setParamGesture(kRetrig, value(kRetrig) >= 0.5f ? 0.0f : 1.0f); return true; }
        return false;
    }
    std::vector<std::pair<std::string, std::string>> helpLines() override
    {
        return {
            { "Drag the arc", "CENTER: where the LFO swings around (double-click resets)" },
            { "Drag the LFO", "left/right = phase, up/down = depth (double-click resets both)" },
            { "S / L / R", "sync, song lock, retrigger" },
        };
    }
    std::string footerInfo() override
    {
        char buf[128];
        std::snprintf(buf, sizeof buf, "%s   POSITION %s   %s", modeNameNow(), posText(pos).c_str(), value(kRetrig) >= 0.5f ? "RETRIG ON" : "");
        std::string s = buf;
        for (char& ch : s) ch = (char)std::toupper((unsigned char)ch);
        return s;
    }

private:
    static constexpr int kHist = 1024;
    enum Drag { DragNone, DragArc, DragLfo };
    PluginPan* plug = nullptr;
    Rect arcR, lfoR, meterL, meterR, lfoPanel, followPanel, keepPanel, outPanel, traceR, inBarR;
    OutMeter outMeter;
    float hist[kHist] = {};
    float pos = 0.0f, lfo = 0.0f, frac = 0.0f, envN = 0.0f, hitFlash = 0.0f, bpm = 120.0f;
    int key = 0;
    uint32_t lastTrig = 0;
    Drag drag = DragNone;
    float dragX = 0, dragY = 0, dragA = 0, dragB = 0, dragF = 1.0f;

    Segmented *modeSeg, *shapeSeg, *lawSeg;
    Button *syncBtn, *lockBtn, *retrigBtn;
    Dial *rateDial, *phaseDial, *depthDial, *centerDial, *smoothDial, *envDial, *threshDial, *keepDial, *mixDial, *outDial;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIPan)
};

UI* createUI() { return new UIPan(); }

END_NAMESPACE_DISTRHO
