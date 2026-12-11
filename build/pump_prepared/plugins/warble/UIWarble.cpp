// pump WARBLE: interface. The tape: two reels turning at the tape's real speed (they slow with a STOP, wobble with the
// live pitch), the tape running across the head below them and a ribbon of the output on it, both swaying with the pitch
// history (newest at the head, older toward the reels); drag it: left/right = wow, up/down = drift. BLOOM: the key that
// fires the come-up, the eased curve with where it is now, and a progress bar. Below: the warble (wow, flutter, drift and
// their rates, stereo), the tape (saturation, tone, hiss, dropouts), AGE, the output, and the pitch of both channels over
// the last seconds.
#include "ui/PumpUI.hpp"
#include "PluginWarble.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::warble;

class UIWarble : public PumpUI {
public:
    UIWarble() : PumpUI(params().data(), kNumParams, &presets(), pump::accents::warble(), "WARBLE", 1000, 572, kBypass)
    {
        wowDial = addDial(kWow, "WOW");
        wowDial->tip = "Wow: slow pitch drift of the tape, a delay swinging up to 12 ms (never more than 120 cents). Drag the display left/right";
        wowRateDial = addDial(kWowRate, "RATE");
        flutDial = addDial(kFlutter, "FLUTTER");
        flutDial->tip = "Flutter: fast wobble, up to 0.8 ms of delay (never more than 60 cents)";
        flutRateDial = addDial(kFlutterRate, "RATE");
        flutRateDial->tip = "Flutter rate, 4-20 Hz";
        driftDial = addDial(kDrift, "DRIFT");
        driftDial->tip = "Drift: the pitch wanders smoothly to random places, up to 8 ms of delay (never more than 80 cents). Drag the display up/down";
        driftSpeedDial = addDial(kDriftSpeed, "SPEED");
        driftSpeedDial->tip = "Drift speed: how often it picks a new direction, 0.05-2 Hz";
        stereoDial = addDial(kStereo, "STEREO");
        stereoDial->tip = "Stereo: 0 = the same warble on both channels, 100 = each channel warbles on its own";
        wowDial->tabGroup = wowRateDial->tabGroup = flutDial->tabGroup = flutRateDial->tabGroup = driftDial->tabGroup = driftSpeedDial->tabGroup = stereoDial->tabGroup = 1;
        syncBtn = addToggle(kSync, "SYNC");
        syncBtn->small = true;
        syncBtn->tip = "Sync: the wow rate is a note division of the host tempo, and BLOOM TIME counts bars (120 BPM without a host tempo)   (S)";

        satDial = addDial(kSaturation, "SATUR");
        satDial->tip = "Saturation: soft tape-style saturation, with a mild bump around 70 Hz";
        toneDial = addDial(kTone, "TONE");
        toneDial->tip = "Tone: bandwidth loss: a low-pass sweeping down from 20 kHz to 900 Hz and a slight high-pass rising to 110 Hz";
        hissDial = addDial(kHiss, "HISS");
        hissDial->tip = "Hiss: filtered noise, off by default";
        dropDial = addDial(kDropouts, "DROPOUTS");
        dropDial->tip = "Dropouts: now and then the level dips (6-30 dB, smoothly) and the tone darkens, more often and deeper the higher";
        satDial->tabGroup = toneDial->tabGroup = hissDial->tabGroup = dropDial->tabGroup = 2;

        ageDial = addDial(kAge, "AGE", Dial::Large);
        ageDial->tip = "Age: pushes wow, flutter, drift, saturation, bandwidth loss, hiss and dropouts up together, on top of their own settings";
        mixDial = addDial(kMix, "MIX");
        mixDial->tip = "Mix: the dry signal is delayed to line up with the warble (21.5 ms, reported as latency); an equal-power crossfade";
        outDial = addDial(kOutGain, "OUTPUT", Dial::Medium, true);
        outDial->tip = "Output gain";
        ageDial->tabGroup = mixDial->tabGroup = outDial->tabGroup = 3;

        bloomOnBtn = addToggle(kBloomOn, "BLOOM ON");
        bloomOnBtn->small = true;
        bloomOnBtn->tip = "Bloom on: the warble comes in from nothing whenever BLOOM fires (off: it is always at full strength)   (O)";
        bloomTimeDial = addDial(kBloomTime, "TIME");
        stopTimeDial = addDial(kStopTime, "STOP TIME");
        stopTimeDial->tip = "Tape stop time: how long the tape takes to slow to a halt, and to speed up again";
        bloomTimeDial->tabGroup = stopTimeDial->tabGroup = 4;

        if (auto* p = static_cast<PluginWarble*>(pluginPtr())) plug = p;
        bindControls();
    }

protected:
    std::string formatParam(int i, float v) const override
    {
        char b[32];
        switch (i)
        {
        case kBloomTime:
            if (value(kSync) >= 0.5f) { const int n = (int)std::lround(v); std::snprintf(b, sizeof b, n == 1 ? "1 BAR" : "%d BARS", n); return b; }
            std::snprintf(b, sizeof b, v < 9.95f ? "%.1f s" : "%.0f s", v); return b;
        case kHiss: case kDropouts: case kAge: if (v < 0.5f) return "OFF"; break;
        default: break;
        }
        return PumpUI::formatParam(i, v);
    }

    // SYNC turns the wow rate into a note and the bloom time into bars; the bloom time follows BLOOM ON
    void bindControls()
    {
        const bool sync = value(kSync) >= 0.5f;
        wowRateDial->param = sync ? kWowNote : kWowRate;
        wowRateDial->label = sync ? "NOTE" : "RATE";
        wowRateDial->tip = sync ? "Wow rate: a note division at the host tempo" : "Wow rate, 0.1-4 Hz";
        bloomTimeDial->tip = sync ? "Bloom time: 1-64 bars of the host tempo" : "Bloom time: 1-64 seconds (SYNC counts bars of the host tempo instead)";
        bloomTimeDial->enabled = value(kBloomOn) >= 0.5f;
    }
    void onParamChanged(int, float) override { bindControls(); }
    void onPresetApplied() override { bindControls(); }
    void releaseAllHeld() override { bloomKey(false); }

    void layout() override
    {
        dispR = Rect(14, 58, 592, 212);
        bloomPanel = Rect(620, 58, 334, 212);
        meterL = Rect(962, 58, 9, 212);
        meterR = Rect(973, 58, 9, 212);
        bloomKeyR = Rect(632, 84, 148, 54);
        curveR = Rect(794, 84, 148, 54);
        progR = Rect(632, 150, 310, 12);
        bloomOnBtn->r = Rect(632, 186, 84, 24);
        bloomTimeDial->r = Rect(722, 174, 72, Dial::heightFor(Dial::Medium));
        stopTimeDial->r = Rect(800, 174, 72, Dial::heightFor(Dial::Medium));
        stopKeyR = Rect(884, 182, 58, 58);

        const float y0 = 282;
        warblePanel = Rect(14, y0, 606, 124);
        const float dy = y0 + 28;
        Dial* wd[7] = { wowDial, wowRateDial, flutDial, flutRateDial, driftDial, driftSpeedDial, stereoDial };
        for (int i = 0; i < 7; ++i) wd[i]->r = Rect(22.0f + 85.0f * (float)i, dy, 80, Dial::heightFor(Dial::Medium));
        syncBtn->r = Rect(warblePanel.r() - 84, y0 + 6, 72, 20);
        tapePanel = Rect(632, y0, 354, 124);
        Dial* td[4] = { satDial, toneDial, hissDial, dropDial };
        for (int i = 0; i < 4; ++i) td[i]->r = Rect(640.0f + 86.0f * (float)i, dy, 82, Dial::heightFor(Dial::Medium));

        const float y1 = 414;
        agePanel = Rect(14, y1, 232, 124);
        ageDial->r = Rect(24, y1 + 24, 92, Dial::heightFor(Dial::Large));
        outPanel = Rect(254, y1, 172, 124);
        mixDial->r = Rect(260, y1 + 28, 80, Dial::heightFor(Dial::Medium));
        outDial->r = Rect(340, y1 + 28, 80, Dial::heightFor(Dial::Medium));
        pitchR = Rect(434, y1, 552, 124);
    }

    double bpmNow() const { return plug ? (double)plug->engine.tempo() : 120.0; }
    double barNow() const { return plug ? (double)plug->engine.barQuarters() : 4.0; }
    double bloomTotal() const { return bloomSeconds(value(kSync) >= 0.5f, value(kBloomTime), bpmNow(), barNow()); }
    bool bloomOn() const { return value(kBloomOn) >= 0.5f; }
    double latencyMs() const { return plug && plug->getSampleRate() > 0.0 ? 1000.0 * plug->engine.latency() / plug->getSampleRate() : kBaseMs; }

    void tick(float dt) override
    {
        if (!plug) return;
        outMeter.tick(plug->outPeak, dt);
        const Engine& e = plug->engine;
        bloomP = e.bloomProgress();
        bloomB = e.bloomAmount();
        speed = e.speed();
        dipNow = e.dip();
        for (int c = 0; c < 2; ++c) { cents[c] = e.pitchCents(c); e.pitchRing[c].readSmooth(hist[c], kHist); }
        e.outRing.readSmooth(wave, kWave);
        // the reels turn at the tape's speed (the pitch, wobble included); a stopped tape holds them
        const float pitch = speed < 0.002f ? 0.0f : std::exp2(pump::clampv(0.5f * (cents[0] + cents[1]), -600.0f, 600.0f) / 1200.0f);
        reelAngle += dt * 5.4f * pitch;
        if (reelAngle > 6.2831853f * 100.0f) reelAngle -= 6.2831853f * 100.0f;
        // the bloom key flashes when it fires
        if (bloomP < lastP - 0.05f) bloomFlash = 1.0f;
        lastP = bloomP;
        bloomFlash = std::max(bloomFlash - dt * 2.5f, bloomHeld ? 1.0f : 0.0f);
        float pk = 0.02f;
        for (int i = 0; i < kWave; ++i) pk = std::max(pk, std::fabs(wave[i]));
        const float want = 1.0f / pk;
        waveScale = want < waveScale ? want : waveScale + (want - waveScale) * std::min(1.0f, dt * 2.0f);
    }

    void drawBody() override
    {
        drawTape();
        drawBloom();
        drawOutMeter(outMeter, meterL, meterR);
        textAt(meterL.r() + 1, meterL.b() + 10, "OUT", kLabel, 9.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 0.8f);

        strokeRect(warblePanel, theme.dim, 1.0f);
        strokeRect(tapePanel, theme.dim, 1.0f);
        strokeRect(agePanel, theme.dim, 1.0f);
        strokeRect(outPanel, theme.dim, 1.0f);
        caption(warblePanel.x + 12, warblePanel.y + 16, "WARBLE");
        caption(tapePanel.x + 12, tapePanel.y + 16, "TAPE");
        caption(agePanel.x + 12, agePanel.y + 16, "AGE");
        caption(outPanel.x + 12, outPanel.y + 16, "OUTPUT");
        // what AGE does, next to its dial
        const char* lines[] = { "pushes together:", "WOW  FLUTTER  DRIFT", "SATUR  TONE", "HISS  DROPOUTS" };
        for (int i = 0; i < 4; ++i) textAt(agePanel.x + 128, agePanel.y + 52 + 15.0f * (float)i, lines[i], kLabel, 9.5f, i == 0 ? theme.ink2 : theme.ink, ALIGN_LEFT | ALIGN_MIDDLE, 0.4f);
        drawPitch();
    }

    // ---- the tape ----
    static float sway(float c) { return 9.0f * std::tanh(c / 150.0f); }   // pixels for a pitch deviation in cents
    // the pitch deviation at u (0 .. 1 along the tape): the newest at the head in the middle, older toward the reels
    float wobbleAt(int ch, float u) const
    {
        const float d = std::fabs(u - 0.5f) * 2.0f;
        const int k = pump::clampv((int)(kHist - 1 - d * 0.55f * (float)(kHist - 1)), 0, kHist - 1);
        return sway(pump::clampv(hist[ch][k], -400.0f, 400.0f));
    }
    void drawReel(float cx, float cy, float R, float pack, float ang)
    {
        const float glow = bloomOn() ? bloomB : 1.0f;
        beginPath(); circle(cx, cy, pack); fillColor(withAlpha2(theme.neon, theme.dark ? 0.16f + 0.2f * glow : 0.22f + 0.3f * glow)); fill();
        strokeColor(theme.ink2); strokeWidth(1.0f); stroke();
        beginPath(); circle(cx, cy, R); strokeColor(theme.ink); strokeWidth(1.8f); stroke();
        // the three windows of a reel
        for (int k = 0; k < 3; ++k)
        {
            const float a = ang + (float)k * 2.0943951f;
            beginPath();
            arc(cx, cy, R * 0.6f, a - 0.36f, a + 0.36f, CW);
            strokeColor(theme.ink); strokeWidth(R * 0.26f); lineCap(ROUND); stroke();
        }
        beginPath(); circle(cx, cy, 9.0f); fillColor(theme.bg); fill(); strokeColor(theme.ink); strokeWidth(1.5f); stroke();
        beginPath(); circle(cx, cy, 2.5f); fillColor(theme.ink); fill();
    }
    void drawTape()
    {
        const Rect& r = dispR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "TAPE");
        // the pitch right now, top right
        char b[96];
        if (speed < 0.002f) std::snprintf(b, sizeof b, "STOPPED");
        else std::snprintf(b, sizeof b, "L %+.0f   R %+.0f CT", std::max(-999.0f, cents[0]), std::max(-999.0f, cents[1]));
        textAt(r.r() - 10, r.y + 14, b, kMono, 10.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);

        save();
        scissor(r.x + 2, r.y + 2, r.w - 4, r.h - 4);
        const float cy = r.y + 78.0f, R = 42.0f;
        const float lx = r.x + 150.0f, rx = r.r() - 150.0f;
        const float tapeY = r.y + 132.0f;
        // the tape pack of each reel and the tape between them
        const float packL = 36.0f, packR = 27.0f;
        drawReel(lx, cy, R, packL, reelAngle);
        drawReel(rx, cy, R, packR, reelAngle * 1.3f);
        const float g1 = lx + 30.0f, g2 = rx - 30.0f;   // the guides
        auto path = [&](int ch, float yOff, const Color& c, float w) {
            beginPath();
            moveTo(lx + packL * 0.5f, cy + packL * 0.87f);
            lineTo(g1, tapeY + yOff);
            constexpr int N = 56;
            for (int i = 0; i <= N; ++i)
            {
                const float u = (float)i / N;
                lineTo(g1 + (g2 - g1) * u, tapeY + yOff + wobbleAt(ch, u) * std::min(1.0f, 2.2f * std::min(u, 1.0f - u) + 0.05f));
            }
            lineTo(rx - packR * 0.5f, cy + packR * 0.87f);
            strokeColor(c); strokeWidth(w); lineJoin(ROUND); stroke();
        };
        path(1, 0.0f, withAlpha2(theme.ink, 0.35f), 1.0f);
        path(0, 0.0f, theme.ink, 1.8f);
        // the guides and the head
        for (float gx : { g1, g2 }) { beginPath(); circle(gx, tapeY, 4.5f); fillColor(theme.bg); fill(); strokeColor(theme.ink); strokeWidth(1.5f); stroke(); }
        const Rect head(r.cx() - 16.0f, tapeY + 4.0f, 32.0f, 12.0f);
        fillRect(head, theme.neon); strokeRect(head, theme.ink, 1.5f);

        // the output on the tape: a ribbon (the peak of each column), swaying with the tape
        const Rect band(r.x + 14.0f, r.y + 146.0f, r.w - 28.0f, 40.0f);
        const int cols = (int)band.w;
        beginPath();
        for (int i = 0; i < cols; ++i)
        {
            const float u = (float)i / (float)(cols - 1);
            const int s0 = (int)(u * (float)(kWave - 8));
            float mx = 0.0f;
            for (int k = 0; k < 8; ++k) mx = std::max(mx, std::fabs(wave[s0 + k]));
            const float amp = std::min(1.0f, mx * waveScale) * 17.0f;
            const float yc = band.cy() + wobbleAt(0, u) * 0.6f;
            const float x = band.x + (float)i;
            moveTo(x, yc - amp); lineTo(x, yc + amp);
        }
        strokeColor(withAlpha2(theme.second, 0.9f)); strokeWidth(1.0f); stroke();
        // dropouts show as a shaded dip on the band
        if (dipNow > 0.02f) fillRect(band, withAlpha2(theme.bg, std::min(0.7f, dipNow * 2.5f)));
        strokeRect(band, withAlpha2(theme.ink, 0.35f), 1.0f);
        restore();

        std::snprintf(b, sizeof b, "SPEED %.0f%%", 100.0f * speed);
        textAt(r.x + 10, r.b() - 10, b, kMono, 10.0f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE);
        std::snprintf(b, sizeof b, "LATENCY %.1f MS", latencyMs());
        textAt(r.r() - 10, r.b() - 10, b, kMono, 10.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    // ---- BLOOM ----
    void drawBloom()
    {
        strokeRect(bloomPanel, theme.dim, 1.0f);
        caption(bloomPanel.x + 12, bloomPanel.y + 16, "BLOOM");
        line(797.0f, 178.0f, 797.0f, 262.0f, theme.dim, 1.0f);   // the tape stop is the other half of the panel
        const bool on = bloomOn();
        // the key
        const float flash = on ? bloomFlash : 0.0f;
        const bool down = bloomHeld || flash > 0.7f;
        Color fillC = pump::mixColor(theme.neon, theme.ink, flash);
        keyBox(bloomKeyR, false, down, &fillC, 4.0f);
        const Rect k = down ? Rect(bloomKeyR.x + 3, bloomKeyR.y + 3, bloomKeyR.w, bloomKeyR.h) : bloomKeyR;
        const Color txt = flash > 0.5f ? theme.on : theme.neonInk;
        textAt(k.cx(), k.cy() - 1.0f, "BLOOM", kBold, 24.0f, txt, ALIGN_CENTER | ALIGN_MIDDLE, 4.0f);
        textAt(k.r() - 8, k.y + 9, "B", kMono, 9.5f, withAlpha2(txt, 0.7f), ALIGN_RIGHT | ALIGN_MIDDLE);

        // the curve: how much of the warble, the stereo width and the wet there is as the bloom runs
        const Rect& c = curveR;
        fillRect(c, theme.screen);
        for (int i = 1; i < 4; ++i) line(c.x + c.w * 0.25f * (float)i, c.y, c.x + c.w * 0.25f * (float)i, c.b(), theme.grid, 1.0f);
        for (int i = 1; i < 2; ++i) line(c.x, c.y + c.h * 0.5f, c.r(), c.y + c.h * 0.5f, theme.grid, 1.0f);
        const float p = on ? bloomP : 1.0f;
        constexpr int N = 48;
        beginPath();
        moveTo(c.x, c.b());
        for (int i = 0; i <= N; ++i) { const float u = (float)i / N; if (u > p + 1e-4f) break; lineTo(c.x + c.w * u, c.b() - c.h * (float)bloomEase(u)); }
        lineTo(c.x + c.w * p, c.b());
        closePath();
        fillColor(withAlpha2(on ? theme.second : theme.neon, theme.dark ? 0.35f : 0.45f)); fill();
        beginPath();
        for (int i = 0; i <= N; ++i) { const float u = (float)i / N; const float x = c.x + c.w * u, y = c.b() - c.h * (float)bloomEase(u); if (i == 0) moveTo(x, y); else lineTo(x, y); }
        strokeColor(on ? theme.ink : theme.dim); strokeWidth(1.5f); lineJoin(ROUND); stroke();
        if (on)
        {
            const float dx = c.x + c.w * p, dyy = c.b() - c.h * (float)bloomEase(p);
            beginPath(); circle(dx, dyy, 4.0f); fillColor(theme.second); fill(); strokeColor(theme.ink); strokeWidth(1.2f); stroke();
        }
        strokeRect(c, theme.ink, 1.0f);

        // the progress bar
        fillRect(progR, theme.panel2);
        if (on) fillRect(Rect(progR.x, progR.y, progR.w * pump::clampv(bloomP, 0.0f, 1.0f), progR.h), theme.second);
        strokeRect(progR, theme.ink, 1.0f);
        char b[64];
        const double total = bloomTotal();
        if (on)
        {
            if (bloomP >= 0.9995f) std::snprintf(b, sizeof b, "BLOOMED   %.0f S", total);
            else std::snprintf(b, sizeof b, "%.0f%%   %.1f / %.1f S", 100.0f * bloomP, bloomP * total, total);
        }
        else std::snprintf(b, sizeof b, "OFF: FULL STRENGTH");
        textAt(progR.x, progR.b() + 11, b, kMono, 10.0f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE);
        std::snprintf(b, sizeof b, "NOW %.0f%%", 100.0f * (on ? bloomB : 1.0f));
        textAt(progR.r(), progR.b() + 11, b, kMono, 10.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);

        // the stop key
        const bool st = value(kStop) >= 0.5f;
        const bool sdown = stopHeld;
        Color sc = st ? theme.ink : theme.neon;
        keyBox(stopKeyR, false, sdown, &sc, 4.0f);
        const Rect s = sdown ? Rect(stopKeyR.x + 3, stopKeyR.y + 3, stopKeyR.w, stopKeyR.h) : stopKeyR;
        const Color stxt = st ? theme.on : theme.neonInk;
        textAt(s.cx(), s.cy() - 6.0f, st ? "START" : "STOP", kBold, st ? 13.0f : 15.0f, stxt, ALIGN_CENTER | ALIGN_MIDDLE, 1.5f);
        textAt(s.cx(), s.cy() + 12.0f, "T", kMono, 9.5f, withAlpha2(stxt, 0.7f), ALIGN_CENTER | ALIGN_MIDDLE);
    }
    void bloomKey(bool down)
    {
        if (down == bloomHeld) return;
        bloomHeld = down;
        if (down)
        {
            if (!bloomOn()) { setParamGesture(kBloomOn, 1.0f); setStatus("BLOOM ON switched on: the warble comes in from nothing"); }
            else setStatus("BLOOM: the warble comes in from nothing");
            beginEdit(kBloom); setParam(kBloom, 1.0f);
        }
        else { setParam(kBloom, 0.0f); endEdit(kBloom); }
        repaint();
    }
    void stopKey()
    {
        const bool now = value(kStop) < 0.5f;
        setParamGesture(kStop, now ? 1.0f : 0.0f);
        setStatus(now ? "The tape slows to a halt" : "The tape speeds up again");
        repaint();
    }

    // ---- the pitch of both channels over the last seconds ----
    void drawPitch()
    {
        const Rect& r = pitchR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "PITCH");
        textAt(r.r() - 10, r.y + 14, "CENTS   L / R", kMono, 9.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        const Rect p(r.x + 40, r.y + 26, r.w - 52, r.h - 38);
        const float range = 300.0f;
        auto Y = [&](float c) { return p.cy() - pump::clampv(c, -range, range) / range * p.h * 0.5f; };
        for (int k = -2; k <= 2; ++k)
        {
            const float c = 100.0f * (float)k;
            line(p.x, Y(c), p.r(), Y(c), k == 0 ? withAlpha2(theme.ink, 0.4f) : theme.grid, 1.0f);
            char b[8]; std::snprintf(b, sizeof b, "%+d", (int)c);
            if (k != 0) textAt(p.x - 4, Y(c), b, kMono, 8.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        textAt(p.x - 4, Y(0), "0", kMono, 8.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        save();
        scissor(p.x, p.y - 2, p.w, p.h + 4);
        for (int ch = 1; ch >= 0; --ch)
        {
            beginPath();
            const int step = std::max(1, kHist / (int)p.w);
            for (int i = 0; i < kHist; i += step)
            {
                const float x = p.x + p.w * (float)i / (float)(kHist - 1), y = Y(hist[ch][i]);
                if (i == 0) moveTo(x, y); else lineTo(x, y);
            }
            strokeColor(ch == 0 ? theme.ink : withAlpha2(theme.second, 0.9f)); strokeWidth(ch == 0 ? 1.6f : 1.3f); lineJoin(ROUND); stroke();
        }
        restore();
        strokeRect(p, withAlpha2(theme.ink, 0.35f), 1.0f);
    }

    // ---- mouse: the tape (wow, drift), the curve (bloom time), the keys ----
    bool bodyMouseDown(float x, float y, int button, uint mod, bool dbl) override
    {
        if (button != kMouseButtonLeft) return false;
        if (bloomKeyR.contains(x, y)) { bloomKey(true); drag = DragBloom; return true; }
        if (stopKeyR.contains(x, y)) { stopHeld = true; drag = DragStop; stopKey(); return true; }
        const bool onTape = dispR.contains(x, y), onCurve = curveR.contains(x, y);
        if (!onTape && !onCurve) return false;
        const int pa = onTape ? kWow : kBloomTime, pb = onTape ? kDrift : -1;
        if (dbl || cmdKey(mod))
        {
            beginGroup(); setParamGesture(pa, spec(pa).def); if (pb >= 0) setParamGesture(pb, spec(pb).def); endGroup();
            return false;
        }
        drag = onTape ? DragTape : DragCurve;
        dragX = x; dragY = y; dragF = 1.0f;
        dragA = norm(pa); dragB = pb >= 0 ? norm(pb) : 0.0f;
        beginEdit(pa); if (pb >= 0) beginEdit(pb);
        return true;
    }
    void bodyMouseDrag(float x, float y, uint mod) override
    {
        if (drag != DragTape && drag != DragCurve) return;
        const float f = (mod & kModifierShift) ? 0.15f : 1.0f;
        if (f != dragF)   // Shift pressed/released mid-drag: rebase so the new factor only applies to later movement
        {
            dragF = f; dragX = x; dragY = y;
            dragA = norm(drag == DragTape ? kWow : kBloomTime);
            if (drag == DragTape) dragB = norm(kDrift);
        }
        if (drag == DragTape)
        {
            setParamNorm(kWow, dragA + (x - dragX) * 0.0022f * f);
            setParamNorm(kDrift, dragB + (dragY - y) * 0.0032f * f);
            setStatus(paramStatus(kWow) + "    " + paramStatus(kDrift));
        }
        else
        {
            setParamNorm(kBloomTime, dragA + (x - dragX) * 0.004f * f);
            setStatus(paramStatus(kBloomTime));
        }
    }
    void bodyMouseUp(float, float) override
    {
        if (drag == DragTape) { endEdit(kDrift); endEdit(kWow); }
        else if (drag == DragCurve) endEdit(kBloomTime);
        else if (drag == DragBloom) bloomKey(false);
        stopHeld = false;
        drag = DragNone;
    }
    void bodyHover(float x, float y) override
    {
        if (dispR.contains(x, y)) setStatus("Drag the tape: left/right = wow, up/down = drift (Shift = fine, double-click = reset; wheel = wow)");
        else if (bloomKeyR.contains(x, y)) setStatus("BLOOM: the warble, stereo width and wet amount come in from nothing along the curve (switches BLOOM ON on; key B). A host-automatable parameter");
        else if (curveR.contains(x, y)) setStatus("The bloom curve: slow at first, then rising. Drag left/right = bloom time (double-click = reset)");
        else if (progR.contains(x, y)) setStatus("How far the bloom has come");
        else if (stopKeyR.contains(x, y)) setStatus("STOP: the tape slows to a halt over STOP TIME, START speeds it up again (key T)");
    }
    bool bodyScroll(float x, float y, float dy, uint mod) override
    {
        const int p = dispR.contains(x, y) ? kWow : (curveR.contains(x, y) ? kBloomTime : -1);
        if (p < 0) return false;
        const float step = (mod & kModifierShift) ? 0.004f : 0.03f;
        beginEdit(p); setParamNorm(p, norm(p) + (dy > 0 ? step : -step)); endEdit(p);
        setStatus(paramStatus(p));
        return true;
    }
    bool keyPress(uint key, uint mod) override
    {
        if (cmdKey(mod)) return false;
        const uint k = key >= 'A' && key <= 'Z' ? key + 32 : key;
        if (k == 'b') { bloomKey(true); return true; }
        if (k == 't') { stopKey(); return true; }
        if (k == 's') { setParamGesture(kSync, value(kSync) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 'o') { setParamGesture(kBloomOn, value(kBloomOn) >= 0.5f ? 0.0f : 1.0f); return true; }
        return false;
    }
    bool keyRelease(uint key, uint) override
    {
        if (key == 'b' || key == 'B') { bloomKey(false); return true; }
        return false;
    }
    std::vector<std::pair<std::string, std::string>> helpLines() override
    {
        return {
            { "Drag the tape", "left/right = wow, up/down = drift (double-click resets both)" },
            { "BLOOM / B", "the come-up: the warble comes in from nothing (switches BLOOM ON on)" },
            { "Drag the curve", "left/right = bloom time (double-click resets)" },
            { "STOP / T", "the tape slows to a halt, again to start it" },
            { "S / O", "sync, bloom on" },
        };
    }
    std::string footerInfo() override
    {
        char buf[128];
        const bool on = bloomOn();
        if (on) std::snprintf(buf, sizeof buf, "BLOOM %.0f%% OF %s   LATENCY %.1f MS", 100.0f * bloomP, formatParam(kBloomTime, value(kBloomTime)).c_str(), latencyMs());
        else std::snprintf(buf, sizeof buf, "BLOOM OFF   LATENCY %.1f MS", latencyMs());
        std::string s = buf;
        for (char& ch : s) ch = (char)std::toupper((unsigned char)ch);
        return s;
    }

private:
    static constexpr int kHist = 1024, kWave = 2048;
    enum Drag { DragNone, DragTape, DragCurve, DragBloom, DragStop };
    PluginWarble* plug = nullptr;
    Rect dispR, bloomPanel, meterL, meterR, bloomKeyR, curveR, progR, stopKeyR, warblePanel, tapePanel, agePanel, outPanel, pitchR;
    OutMeter outMeter;
    float hist[2][kHist] = {}, wave[kWave] = {}, waveScale = 1.0f;
    float cents[2] = {}, speed = 1.0f, dipNow = 0.0f, bloomP = 1.0f, bloomB = 1.0f, lastP = 1.0f, bloomFlash = 0.0f, reelAngle = 0.0f;
    bool bloomHeld = false, stopHeld = false;
    Drag drag = DragNone;
    float dragX = 0, dragY = 0, dragA = 0, dragB = 0, dragF = 1.0f;

    Button *syncBtn, *bloomOnBtn;
    Dial *wowDial, *wowRateDial, *flutDial, *flutRateDial, *driftDial, *driftSpeedDial, *stereoDial, *satDial, *toneDial, *hissDial, *dropDial, *ageDial, *mixDial, *outDial, *bloomTimeDial, *stopTimeDial;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIWarble)
};

UI* createUI() { return new UIWarble(); }

END_NAMESPACE_DISTRHO
