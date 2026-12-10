// pump ZIP: interface. LOOP: the newest voice's looped chunk as one thin line (its edge crossfade shaded, the seam at
// both ends) with its length and rate; SPECTRUM: that loop's spectrum (a comb at the loop's rate). Below, in three
// rows: the frame (source, load, and the controls that make the spectra), the loop (pitch mode, refresh, loop length and
// start, crossfade, edge, grit, spread, and the filter) and the voice, then a keyboard.
#include "ui/PumpUI.hpp"
#include "ui/KeyboardUI.hpp"
#include "PluginZip.hpp"

START_NAMESPACE_DISTRHO

using namespace pump::zip;

class UIZip : public PumpUI {
public:
    UIZip() : PumpUI(params().data(), kNumParams, &presets(), pump::accents::zip(), "ZIP", 900, 480, -1)
    {
        auto dial = [&](int p, const char* l, bool bi = false, const char* tip = nullptr) { Dial* d = addDial(p, l, Dial::Small, bi); if (tip) d->tip = tip; return d; };
        srcM = addMenu(kSource, "");
        loadB = addButton("LOAD", [this] { FileBrowserOptions op; op.title = "Load a sound to freeze (.wav, up to 20 s)"; openFileBrowser(op); });
        loadB->tip = "Load a .wav of your own (then SOURCE: File)";
        posD = dial(kPosition, "POSITION", false, "Where in the sound the frames are made from");
        speedD = dial(kSpeed, "SPEED", true, "How fast the position moves on at each refresh (0: frozen)");
        sprayD = dial(kSpray, "SPRAY", false, "How far around the position the grains are picked");
        grainsD = dial(kGrains, "GRAINS", false, "How many spectra each frame averages");
        blurD = dial(kBlur, "BLUR", false, "Smears each frame into the last");
        rootD = dial(kRoot, "ROOT", false, "Your own file's note (the built-in sounds know theirs)");
        trackD = dial(kTrack, "TRACK", false, "How much the key moves the frame's spectrum (BOTH: always fully)");
        tiltD = dial(kTilt, "TILT", true); shimD = dial(kShimmer, "SHIMMER", false, "Each bin's level jitters: sparkle");
        lowD = dial(kLow, "LOW"); highD = dial(kHigh, "HIGH");
        phaseD = dial(kPhase, "PHASE", false, "0: fresh random phases every frame (the wash) - 100: steady, tonal phases");
        widthD = dial(kWidth, "WIDTH", false, "How differently the right channel's phases are drawn");
        pitchSeg = addSegmented(kPitchMode, { "STUCK", "NOTE", "BOTH" });
        pitchSeg->tip = "STUCK: the loop plays at its own rate - NOTE: it repeats at the note's pitch - BOTH: own rate, spectrum follows the key";
        refreshSeg = addSegmented(kRefresh, { "NEVER", "HOPS", "SYNC" });
        refreshSeg->tip = "When the loop grabs a new frame: never, every N hops (1024 samples), or on a division of the host tempo";
        loopD = dial(kLoop, "LOOP", false, "The looped chunk's length in samples (1024 at 48 kHz: a 46.9 Hz buzz)");
        startD = dial(kLoopStart, "START", false, "Where in the frame the chunk starts, in samples");
        ratioD = dial(kRatio, "RATIO", false, "NOTE: loop repeats per note period");
        hopsD = dial(kRefreshHops, "HOPS", false, "REFRESH HOPS: a new frame every this many hops");
        noteD = dial(kRefreshNote, "SYNC", false, "REFRESH SYNC: a new frame on this division of the host tempo");
        xfadeD = dial(kXfade, "XFADE", false, "0: a hard switch to the new loop (extra ticks) - up: a crossfade over the refresh interval");
        edgeD = dial(kEdge, "EDGE", false, "0: the loop's seam as it falls (the zipper) - up: the seam is crossfaded");
        gritD = dial(kGrit, "GRIT", false, "Emphasises the seam click, and crushes the bits a little");
        spreadD = dial(kSpread, "SPREAD", false, "The right channel's loop starts later: stereo");
        cutD = dial(kCutoff, "CUTOFF"); resoD = dial(kReso, "RESO"); fenvD = dial(kEnvAmt, "FILT ENV", true, "How far the amp envelope opens (or closes) the cutoff");
        const char* adsr[4] = { "A", "D", "S", "R" };
        for (int k = 0; k < 4; ++k) envD[k] = dial(kAttack + k, adsr[k]);
        velD = dial(kVelocity, "VELOCITY"); voicesD = dial(kVoices, "VOICES"); glideD = dial(kGlide, "GLIDE");
        octD = dial(kOctave, "OCTAVE", true); tuneD = dial(kTune, "TUNE", true, "Semitones (resamples the loop in STUCK and BOTH)"); volD = dial(kVolume, "VOLUME", true);
        vmodeSeg = addSegmented(kVoiceMode, { "POLY", "MONO", "LEGATO" });
        keyboard.lowNote = 36;
        keyboard.send = [this](int note, int vel) { if (plug) plug->keys.push((uint8_t)note, (uint8_t)vel); };
        if (auto* p = static_cast<PluginZip*>(pluginPtr())) plug = p;
    }
    ~UIZip() override { keyboard.mouseUp(); }

protected:
    void uiFileBrowserSelected(const char* filename) override
    {
        if (!filename) return;
        setState("file", filename);
        setParamGesture(kSource, 0.0f);
    }
    std::string formatParam(int i, float v) const override
    {
        char b[32];
        if (i == kOctave) { if (std::fabs(v) < 0.5f) return "0"; std::snprintf(b, sizeof b, "%+.0f", v); return b; }
        if (i == kTune) { std::snprintf(b, sizeof b, "%+.2f st", v); return b; }
        if (i == kSpeed && std::fabs(v) < 0.5f) return "FROZEN";
        if (i == kGlide && v < 0.5f) return "OFF";
        if (i == kCutoff && v >= 19900.0f) return "OPEN";
        if (i == kLoop || i == kLoopStart) { std::snprintf(b, sizeof b, "%.0f", v); return b; }
        if (i == kRoot)
        {
            static const char* const nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int n = (int)std::lround(v); std::snprintf(b, sizeof b, "%s%d", nn[((n % 12) + 12) % 12], n / 12 - 1); return b;
        }
        if (i == kSource) { std::string s = pump::freeze::kSourceNames[pump::clampv((int)v, 0, kNumSources - 1)]; for (char& c : s) c = (char)std::toupper((unsigned char)c); return s; }
        return PumpUI::formatParam(i, v);
    }

    void layout() override
    {
        const float x0 = 12, x1 = 888, top = 54, sh = 112, rowH = 78, gap = 6;
        wavR = Rect(x0, top, 462, sh);
        specR = Rect(x0 + 462 + 12, top, 376, sh);
        meterL = Rect(x1 - 17, top, 7, sh - 8); meterR = Rect(x1 - 8, top, 7, sh - 8);
        const float cell = 14;   // the vertical captions' strip
        auto rowOf = [&](float x, float y, float w, Dial** d, int n) {
            const float cw = w / n;
            for (int k = 0; k < n; ++k) d[k]->r = Rect(x + k * cw, y + 4, cw, Dial::heightFor(Dial::Small));
        };
        // FRAME: source and load, thirteen dials
        const float y1 = top + sh + gap;
        row1 = Rect(x0, y1, x1 - x0, rowH);
        srcM->r = Rect(x0 + cell + 4, y1 + 12, 140, 24); loadB->r = Rect(x0 + cell + 4, y1 + 42, 140, 24);
        Dial* fd[13] = { posD, speedD, sprayD, grainsD, blurD, rootD, trackD, tiltD, shimD, lowD, highD, phaseD, widthD };
        rowOf(x0 + cell + 148, y1, x1 - (x0 + cell + 148), fd, 13);
        // LOOP: the two segmented switches, nine dials, the filter
        const float y2 = y1 + rowH + gap;
        row2 = Rect(x0, y2, x1 - x0, rowH);
        pitchSeg->r = Rect(x0 + cell + 4, y2 + 12, 140, 24); refreshSeg->r = Rect(x0 + cell + 4, y2 + 42, 140, 24);
        Dial* ld[12] = { loopD, startD, ratioD, hopsD, noteD, xfadeD, edgeD, gritD, spreadD, cutD, resoD, fenvD };
        rowOf(x0 + cell + 148, y2, x1 - (x0 + cell + 148), ld, 12);
        // VOICE: the mode, ADSR and six dials
        const float y3 = y2 + rowH + gap;
        row3 = Rect(x0, y3, x1 - x0, rowH);
        vmodeSeg->r = Rect(x0 + cell + 4, y3 + 27, 140, 24);
        Dial* vd[10] = { envD[0], envD[1], envD[2], envD[3], velD, voicesD, glideD, octD, tuneD, volD };
        rowOf(x0 + cell + 148, y3, x1 - (x0 + cell + 148), vd, 10);
        keyboard.r = Rect(x0, y3 + rowH + 6, x1 - x0 - 4, 28);
    }

    void tick(float dt) override
    {
        voicesD->enabled = (int)value(kVoiceMode) == 0;
        rootD->enabled = (int)value(kSource) == 0;
        const int pm = (int)value(kPitchMode), rf = (int)value(kRefresh);
        ratioD->enabled = pm == 1;
        trackD->enabled = pm != 2;
        hopsD->enabled = rf == 1;
        noteD->enabled = rf == 2;
        if (!plug) return;
        for (int c = 0; c < 2; ++c) outMeter.tickDb(c, pump::gainToDbF(plug->outPeak[c].exchange(0.0f)), dt);
        for (int n = 0; n < 128; ++n) keyboard.lit[n] = plug->engine.noteLit(n);
        for (int k = 0; k < 256; ++k) spec[k] = plug->engine.spectrumAt(k);
        wavN = plug->engine.wavCount();
        for (int i = 0; i < wavN && i < Engine::kWavPoints; ++i) wav[i] = plug->engine.wavAt(i);
        loopLen = plug->engine.loopLenNow(); edgeLen = plug->engine.edgeNow();
        playing = plug->engine.voicesNow() > 0;
        const uint32_t g = plug->engine.grabCount();
        if (g != lastGrab) { lastGrab = g; flash = 1.0f; }
        flash = std::max(0.0f, flash - dt * 4.0f);
    }

    void drawWave()
    {
        const Rect& r = wavR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "LOOP");
        const Rect p(r.x + 10, r.y + 26, r.w - 20, r.h - 36);
        for (int k = 1; k < 4; ++k) line(p.x, p.y + p.h * k / 4.0f, p.r(), p.y + p.h * k / 4.0f, k == 2 ? withAlpha2(theme.ink, 0.25f) : theme.grid, 1.0f);
        strokeRect(p, theme.dim, 1.0f);
        const int len = std::max(1, loopLen);
        char b[96];
        const int pm = (int)value(kPitchMode);
        if (pm == 1) std::snprintf(b, sizeof b, "%d SAMPLES   REPEATS AT THE NOTE   EDGE %d", len, edgeLen);
        else std::snprintf(b, sizeof b, "%d SAMPLES   %.1f HZ   EDGE %d", len, 48000.0 / len * std::exp2(12.0 * value(kOctave) / 12.0 + value(kTune) / 12.0), edgeLen);
        textAt(r.r() - 10, r.y + 14, b, kLabel, 9.5f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE, 0.6f);
        if (!playing || wavN < 2) { textAt(p.cx(), p.cy(), "PLAY A NOTE", kLabel, 10.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 1.0f); return; }
        // the edge crossfade, at the start of the loop
        if (edgeLen > 0) { const float ew = p.w * (float)edgeLen / (float)len; fillRect(Rect(p.x, p.y, std::min(ew, p.w), p.h), withAlpha2(theme.neon, theme.dark ? 0.22f : 0.40f)); }
        // the loop: one thin line, in the contrasting colour
        float peak = 0.05f; for (int i = 0; i < wavN; ++i) peak = std::max(peak, std::fabs(wav[i]));
        const float sc = 0.46f * p.h / peak;
        beginPath();
        for (int i = 0; i < wavN; ++i) { const float x = p.x + p.w * i / (float)(wavN - 1), y = p.cy() - wav[i] * sc; if (!i) moveTo(x, y); else lineTo(x, y); }
        strokeColor(theme.second); strokeWidth(1.2f); stroke();
        // the seam, where the loop's end meets its start
        line(p.x, p.y, p.x, p.b(), theme.ink, 1.5f); line(p.r(), p.y, p.r(), p.b(), theme.ink, 1.5f);
        if (flash > 0.0f) fillRect(Rect(p.x, p.b() - 3, p.w, 3), withAlpha2(theme.neon, flash));   // a new frame was grabbed
    }
    void drawSpec()
    {
        const Rect& r = specR;
        screenBox(r);
        caption(r.x + 10, r.y + 14, "SPECTRUM");
        const Rect p(r.x + 10, r.y + 26, r.w - 20, r.h - 36);
        for (float f : { 100.0f, 1000.0f, 10000.0f }) { const float x = p.x + p.w * std::log(f / 20.0f) / std::log(1000.0f); line(x, p.y, x, p.b(), theme.grid, 1.0f); }
        textAt(p.x + 3, p.b() - 7, "20", kMono, 8.0f, theme.ink2, ALIGN_LEFT | ALIGN_MIDDLE);
        textAt(p.r() - 3, p.b() - 7, "20k", kMono, 8.0f, theme.ink2, ALIGN_RIGHT | ALIGN_MIDDLE);
        if (!playing) { textAt(p.cx(), p.cy(), "PLAY A NOTE", kLabel, 10.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 1.0f); return; }
        beginPath();
        moveTo(p.x, p.b());
        for (int k = 0; k < 256; ++k) lineTo(p.x + p.w * k / 255.0f, p.b() - spec[k] * p.h);
        lineTo(p.r(), p.b()); closePath();
        const Color c = pump::mixColor(theme.neon, theme.ink, theme.dark ? 0.0f : 0.4f);
        fillColor(withAlpha2(c, 0.5f)); fill();
        strokeColor(c); strokeWidth(1.4f); stroke();
    }
    void tag(const Rect& row, const char* s)
    {
        save(); translate(row.x + 8.0f, row.cy()); rotate(-1.5707963f);
        textAt(0.0f, 0.0f, s, kLabel, 10.0f, theme.ink2, ALIGN_CENTER | ALIGN_MIDDLE, 1.2f);
        restore();
        strokeRect(row, theme.dim, 1.0f);
    }

    void drawBody() override
    {
        drawWave(); drawSpec();
        drawOutMeter(outMeter, meterL, meterR);
        tag(row1, "FRAME"); tag(row2, "LOOP"); tag(row3, "VOICE");
        keyboard.draw(*this);
    }

    bool bodyMouseDown(float x, float y, int button, uint, bool) override
    {
        if (button != kMouseButtonLeft) return false;
        if (keyboard.mouseDown(x, y)) { kbDown = true; return true; }
        return false;
    }
    void bodyMouseDrag(float x, float y, uint) override { if (kbDown) keyboard.mouseDrag(x, y); }
    void bodyMouseUp(float, float) override { if (kbDown) { keyboard.mouseUp(); kbDown = false; } }
    void bodyHover(float x, float y) override
    {
        if (wavR.contains(x, y)) setStatus("The newest voice's loop: the line is the looped chunk, the shaded start its edge crossfade");
        else if (specR.contains(x, y)) setStatus("The loop's spectrum: a comb at the loop's rate");
        else if (keyboard.r.contains(x, y)) setStatus("Play ZIP");
    }
    std::vector<std::pair<std::string, std::string>> helpLines() override
    {
        return { { "LOOP / START", "the chunk of each frame that loops, in samples" }, { "PITCH", "STUCK own rate - NOTE at the key - BOTH" },
                 { "REFRESH", "NEVER: stuck - HOPS or SYNC: a new frame" }, { "EDGE / GRIT", "soften the seam - or bite" } };
    }
    std::string footerInfo() override
    {
        static const char* const pm[3] = { "STUCK", "NOTE", "BOTH" };
        static const char* const rf[3] = { "NEVER", "HOPS", "SYNC" };
        char b[96]; std::snprintf(b, sizeof b, "%s   REFRESH %s   %d VOICES", pm[pump::clampv((int)value(kPitchMode), 0, 2)], rf[pump::clampv((int)value(kRefresh), 0, 2)], plug ? plug->engine.voicesNow() : 0);
        return b;
    }

private:
    PluginZip* plug = nullptr;
    Rect wavR, specR, meterL, meterR, row1, row2, row3;
    MenuButton* srcM;
    Button* loadB;
    Segmented *pitchSeg, *refreshSeg, *vmodeSeg;
    Dial *posD, *speedD, *sprayD, *grainsD, *blurD, *rootD, *trackD, *tiltD, *shimD, *lowD, *highD, *phaseD, *widthD;
    Dial *loopD, *startD, *ratioD, *hopsD, *noteD, *xfadeD, *edgeD, *gritD, *spreadD, *cutD, *resoD, *fenvD;
    Dial *envD[4], *velD, *voicesD, *glideD, *octD, *tuneD, *volD;
    KeyboardUI keyboard;
    bool kbDown = false, playing = false;
    float spec[256] = {}, wav[Engine::kWavPoints] = {}, flash = 0.0f;
    int wavN = 0, loopLen = 1024, edgeLen = 0;
    uint32_t lastGrab = 0;
    OutMeter outMeter;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIZip)
};

UI* createUI() { return new UIZip(); }

END_NAMESPACE_DISTRHO
