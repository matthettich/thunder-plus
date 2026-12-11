// pump CATCH: interface. The screen: the output of the last second (the held repeats are the repeating shapes after each
// attack), a lamp that flashes at every trigger, and below it the repeat: its length, the part DUTY lets through, and
// where the loop is now. Below: the loop (TIME or DIVISION, DUTY, DECAY, SYNC), the trigger (SENSE, TAIL) and the output.
#include "ui/PumpUI.hpp"
#include "PluginCatch.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::catchfx;

class UICatch : public PumpUI {
public:
    UICatch() : PumpUI(params().data(), kNumParams, &presets(), pump::accents::catchfx(), "CATCH", 760, 384, kBypass)
    {
        timeDial = addDial(kTime, "TIME");
        dutyDial = addDial(kDuty, "DUTY");
        dutyDial->tip = "Duty: the part of each repeat that sounds; the rest is silent (short equal-power fades at the edges)";
        decayDial = addDial(kDecay, "DECAY");
        decayDial->tip = "Decay: time for the held repeats to fade by 60 dB after a trigger; INF holds until the next trigger";
        timeDial->tabGroup = dutyDial->tabGroup = decayDial->tabGroup = 1;
        syncBtn = addToggle(kSync, "SYNC");
        syncBtn->small = true;
        syncBtn->tip = "Sync: the slice is a note division of the host tempo (120 BPM without a host tempo; at most 1 s)   (S)";

        senseDial = addDial(kSense, "SENSE");
        senseDial->tip = "Sense: how soft an attack still triggers a new slice (higher = softer attacks)";
        tailBtn = addToggle(kTail, "TAIL");
        tailBtn->small = true;
        tailBtn->tip = "Tail: when bypassed, the held repeats fade out instead of being cut   (T)";
        senseDial->tabGroup = 2;

        mixDial = addDial(kMix, "MIX");
        mixDial->tip = "Mix: dry to the held repeats, an equal-power crossfade";
        outDial = addDial(kOutGain, "OUTPUT", Dial::Medium, true);
        outDial->tip = "Output gain";
        mixDial->tabGroup = outDial->tabGroup = 3;

        if (auto* p = static_cast<PluginCatch*>(pluginPtr())) plug = p;
        bindControls();
    }

protected:
    std::string formatParam(int i, float v) const override
    {
        if (i == kDecay)
        {
            if (decayIsInf(v)) return "INF";
            char b[32];
            if (v >= 1000.0f) std::snprintf(b, sizeof b, v < 9950.0f ? "%.2f s" : "%.1f s", v / 1000.0f);
            else std::snprintf(b, sizeof b, "%.0f ms", v);
            return b;
        }
        return PumpUI::formatParam(i, v);
    }
    // SYNC turns TIME into a note division
    void bindControls()
    {
        const bool sync = value(kSync) >= 0.5f;
        timeDial->param = sync ? kDivision : kTime;
        timeDial->label = sync ? "DIVISION" : "TIME";
        timeDial->tip = sync ? "Division: the slice is this note at the host tempo (straight, dotted, triplet)" : "Time: the length of the slice and of each repeat, 10-1000 ms";
    }
    void onParamChanged(int, float) override { bindControls(); }
    void onPresetApplied() override { bindControls(); }

    void layout() override
    {
        dispR = Rect(14, 58, 732, 150);
        const float y0 = 222;
        loopPanel = Rect(14, y0, 400, 124);
        const float dy = y0 + 28;
        Dial* ld[3] = { timeDial, dutyDial, decayDial };
        for (int i = 0; i < 3; ++i) ld[i]->r = Rect(22.0f + 100.0f * (float)i, dy, 92, Dial::heightFor(Dial::Medium));
        syncBtn->r = Rect(loopPanel.r() - 84, y0 + 6, 72, 20);
        trigPanel = Rect(422, y0, 150, 124);
        senseDial->r = Rect(430, dy, 80, Dial::heightFor(Dial::Medium));
        tailBtn->r = Rect(trigPanel.r() - 60, y0 + 6, 52, 20);
        outPanel = Rect(580, y0, 166, 124);
        mixDial->r = Rect(586, dy, 76, Dial::heightFor(Dial::Medium));
        outDial->r = Rect(664, dy, 76, Dial::heightFor(Dial::Medium));
    }

    void tick(float dt) override
    {
        if (!plug) return;
        const Engine& e = plug->engine;
        plug->outPeak[0].exchange(0.0f); plug->outPeak[1].exchange(0.0f);
        e.outRing.readSmooth(wave, kWave);
        phase = e.loopPhase();
        loopSec = e.loopSeconds();
        const uint32_t o = e.onsets();
        if (o != lastOnsets) { lastOnsets = o; flash = 1.0f; }
        flash = std::max(0.0f, flash - dt * 4.0f);
        float pk = 0.02f;
        for (int i = 0; i < kWave; ++i) pk = std::max(pk, std::fabs(wave[i]));
        const float want = 1.0f / pk;
        waveScale = want < waveScale ? want : waveScale + (want - waveScale) * std::min(1.0f, dt * 2.0f);
    }

    void drawBody() override
    {
        const Rect& r = dispR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "OUTPUT");
        // the lamp
        const Rect lamp(r.r() - 86, r.y + 6, 76, 16);
        fillRect(lamp, pump::mixColor(theme.screen, theme.neon, flash));
        strokeRect(lamp, theme.ink, 1.0f);
        textAt(lamp.cx(), lamp.cy(), "TRIGGER", kBold, 9.5f, flash > 0.5f ? theme.neonInk : theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 1.0f);

        // the output, a peak per column
        const Rect wv(r.x + 10, r.y + 28, r.w - 20, 80);
        save();
        scissor(wv.x, wv.y, wv.w, wv.h);
        const int cols = (int)wv.w;
        const int per = std::max(1, kWave / cols);
        beginPath();
        for (int i = 0; i < cols; ++i)
        {
            const int s0 = std::min(kWave - per, (int)((float)i / (float)cols * (float)(kWave - per)));
            float mx = 0.0f;
            for (int k = 0; k < per; ++k) mx = std::max(mx, std::fabs(wave[s0 + k]));
            const float amp = std::min(1.0f, mx * waveScale) * (wv.h * 0.5f - 2.0f);
            moveTo(wv.x + (float)i, wv.cy() - amp); lineTo(wv.x + (float)i, wv.cy() + amp);
        }
        strokeColor(withAlpha2(theme.second, 0.9f)); strokeWidth(1.0f); stroke();
        restore();
        strokeRect(wv, withAlpha2(theme.ink, 0.35f), 1.0f);

        // the repeat: the part DUTY lets through, and the playhead
        const Rect bar(r.x + 10, r.y + 120, r.w - 20, 16);
        fillRect(bar, theme.panel2);
        const float duty = value(kDuty) * 0.01f;
        fillRect(Rect(bar.x, bar.y, bar.w * duty, bar.h), theme.neon);
        strokeRect(bar, theme.ink, 1.0f);
        if (phase >= 0.0f) line(bar.x + bar.w * phase, bar.y - 3, bar.x + bar.w * phase, bar.b() + 3, theme.ink, 2.0f);
        char b[96];
        if (loopSec > 0.0f) std::snprintf(b, sizeof b, "HELD %.0f MS   DUTY %.0f%%", loopSec * 1000.0f, 100.0f * duty);
        else std::snprintf(b, sizeof b, "NOTHING HELD YET");
        textAt(r.x + 10, r.b() - 6, b, kMono, 10.0f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE);

        strokeRect(loopPanel, theme.dim, 1.0f);
        strokeRect(trigPanel, theme.dim, 1.0f);
        strokeRect(outPanel, theme.dim, 1.0f);
        caption(loopPanel.x + 12, loopPanel.y + 16, "LOOP");
        caption(trigPanel.x + 12, trigPanel.y + 16, "TRIGGER");
        caption(outPanel.x + 12, outPanel.y + 16, "OUTPUT");
    }

    bool keyPress(uint key, uint mod) override
    {
        if (cmdKey(mod)) return false;
        const uint k = key >= 'A' && key <= 'Z' ? key + 32 : key;
        if (k == 's') { setParamGesture(kSync, value(kSync) >= 0.5f ? 0.0f : 1.0f); return true; }
        if (k == 't') { setParamGesture(kTail, value(kTail) >= 0.5f ? 0.0f : 1.0f); return true; }
        return false;
    }
    std::vector<std::pair<std::string, std::string>> helpLines() override
    {
        return {
            { "Every attack", "grabs a slice of TIME and repeats it until the next attack" },
            { "S / T", "sync, tail" },
        };
    }
    std::string footerInfo() override
    {
        return value(kBypass) >= 0.5f && value(kTail) >= 0.5f ? "BYPASSED: TAIL RINGS OUT" : "ATTACK HOLD DELAY";
    }

private:
    static constexpr int kWave = 16384;
    PluginCatch* plug = nullptr;
    Rect dispR, loopPanel, trigPanel, outPanel;
    float wave[kWave] = {}, waveScale = 1.0f, phase = -1.0f, loopSec = 0.0f, flash = 0.0f;
    uint32_t lastOnsets = 0;
    Button *syncBtn, *tailBtn;
    Dial *timeDial, *dutyDial, *decayDial, *senseDial, *mixDial, *outDial;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UICatch)
};

UI* createUI() { return new UICatch(); }

END_NAMESPACE_DISTRHO
