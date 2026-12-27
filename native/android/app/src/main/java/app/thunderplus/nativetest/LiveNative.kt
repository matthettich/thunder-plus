package app.thunderplus.nativetest

/** N2 H1a: the JNI face of the LIVE host (live_jni.cpp, thunder_live_*). Beside [NativeEngine] (the N0 test core): the two never run together, [LiveEngine] and [ThunderHost] stop one before starting the other. */
object LiveNative {
    init { System.loadLibrary("thunder_android") }

    /** thunder_live_caps(): the optional parts of this build (THUNDER_LIVE_CAP_* bits). */
    external fun nativeCaps(): Int
    /** n1/caps2: thunder_live_caps2(), the SECOND caps word (THUNDER_LIVE_CAP2_* bits; live.h CAPS2). Use [caps2], which reads a library without the call as 0. */
    external fun nativeCaps2(): Int
    /** The second caps word, 0 where the native library has no nativeCaps2 (an old core: none of the caps2 parts). */
    fun caps2(): Int = try { nativeCaps2() } catch (e: UnsatisfiedLinkError) { 0 }
    /** Opens the output, creates the live host (F_EFFECTS | F_MASTER | F_METERS | F_MIDI, plus F_CHAINS when the build has it and [chains] is true) and starts its threads and the stream. The sample rate, or a negative code. */
    external fun nativeStart(chains: Boolean): Int
    /** n1/live-soundfont: the app's AssetManager, once, before [nativeStart]: the native side reads sounds/FluidR3Mono_GM.sf3 from it when a kit has a SoundFont pad. */
    external fun nativeSetAssets(am: android.content.res.AssetManager)
    /** stop, two callbacks, stream off, threads joined, destroy. Safe when not started. */
    external fun nativeShutdown()
    /** A .thunder project's bytes: renders the pads with the core, publishes the song and the pads. Blocks (seconds): call it from a worker thread. A JSON object, see [LoadResult.parse]. */
    external fun nativeLoadProject(bytes: ByteArray): String
    external fun nativePlay(row: Int): Int
    /** `at` in these calls is a HOST frame, or -1 (THUNDER_LIVE_NOW). */
    external fun nativeTransportStop(at: Long): Int
    external fun nativeBpm(bpm: Double, at: Long): Int
    external fun nativeLoop(has: Int, y0: Int, y1: Int, at: Long): Int
    external fun nativeMixSet(track: Int, key: Int, value: Double, ramp: Double, at: Long): Int
    /** The poller's latest state (JSON, see [LiveStatus.parse]). */
    external fun nativeStatus(): String
    external fun nativeStats(): String
    /** A5's clock-drift logger on the live callback (same JSON as [NativeEngine.nativeRtSnapshot]). */
    external fun nativeRtReset()
    external fun nativeRtSnapshot(): String

    // ---- H1b: the CORE-BRIDGE v1 messages (see BridgeTranslator.kt for what each page message becomes) ----
    /** song.load: the page's whole message as UTF-8 bytes. A JSON object {ok, rc, err}. */
    external fun nativeSongLoad(msg: ByteArray): String
    /** kit.load: the core renders the pads it can and publishes them. {ok, rc, err, pads, skipped, dry, renderMs, empty:[slots the page must put]}. */
    external fun nativeKitLoad(msg: ByteArray): String
    /** pad.set {slot, voice, rev}: ONE pad's voice re-rendered and published (the kit's voice list unchanged); same answer shape as [nativeKitLoad]. rc -3: the page must send kit.load. */
    external fun nativePadSet(msg: ByteArray): String
    /** SongFit over the last song and kit: the `fit` event JSON. */
    external fun nativeFit(rev: Long, flags: Int): String
    external fun nativeHasLxr(): Boolean
    /** put + buf.use 'pad': little-endian float32 channels; r is null for a mono pad. */
    external fun nativePadTake(pad: Int, l: ByteArray, r: ByteArray?, frames: Int, rate: Double): Int
    external fun nativePadRemove(pad: Int): Int   // pad_set with 0 frames: the pad is gone (audible at the next pads.commit)
    external fun nativePadsPublish(): Int
    external fun nativeVarSet(ii: Int, kind: Int, num: Int, pad: Int, l: ByteArray, frames: Int, rate: Double): Int
    external fun nativePlayEx(mode: Int, row: Int, track: Int, sect: Int, phrase: Int, hasLoop: Int, y0: Int, y1: Int, t0: Long, hasSeed: Int, seed: Int, pdc: Int, onlyBits: Long, hasOnly: Int, countIn: Int): Int
    external fun nativeHold(at: Long): Int
    external fun nativeLead(seconds: Double, at: Long): Int
    external fun nativePerf(what: Int, index: Int, v: Double, at: Long): Int
    /** n1/clock-follow: the page's midi.clkIn (midi.cfg clockIn): thunder_live_clock_enable, and the MIDI reader sends clock bytes to the core, not the page. 0 applied; -2 no engine (kept for the next); -3 a core without THUNDER_LIVE_CAP_CLOCK_FOLLOW. */
    external fun nativeClockFollow(on: Boolean): Int
    /** n1/live-lxp: thunder_live_lxp (live transpose, semitones -128..127; applied at the next quantum, no `at`). -2: no engine. */
    external fun nativeLxp(st: Int): Int
    /** n1/note-on-bridge: thunder_live_note_on / note_off (a hand-played note through the core). at = THUNDER_LIVE_NOW (-1) or a host frame; -2 no engine. */
    external fun nativeNoteOn(track: Int, pad: Int, note: Double, vel: Double, pan: Int, col: Int, flags: Int, at: Long): Int
    /** n1/note-on-chop: thunder_live_note_on_x (caps2 THUNDER_LIVE_CAP2_NOTE_CHOP): [x] is [BridgeTranslator.NX_LEN] doubles in that order. -2 no engine, -1 (E_ARG) a short array. */
    external fun nativeNoteOnX(track: Int, pad: Int, note: Double, vel: Double, pan: Int, col: Int, flags: Int, at: Long, x: DoubleArray): Int
    external fun nativeNoteOff(track: Int, cols: Int, at: Long): Int
    /** N1: thunder_live_note_on_dry (caps2 THUNDER_LIVE_CAP2_DRY): a hand-played note with no track; [x] the shape as [nativeNoteOnX], or null. -2 no engine, -1 (E_ARG) a short array. */
    external fun nativeNoteOnDry(voice: Int, pad: Int, note: Double, vel: Double, pan: Int, flags: Int, from: Double, glide: Double, release: Double, at: Long, x: DoubleArray?): Int
    /** N3: a live engine for a pad's dry notes (thunder_live_dry_pad_live; [voiceJson] null: clear, [pad] -1: all). Returns the `dry.live` event {t, pad, rc, pads}; rc -2 no engine; "" only when the native side threw. */
    external fun nativeDryLive(pad: Int, voiceJson: ByteArray?, wavesJson: ByteArray?, bpm: Double): String
    /** N1: thunder_live_note_off_dry: [voices] a mask (bit = voice, the low 32 bits), [cut] in 4 ms. */
    external fun nativeNoteOffDry(voices: Long, cut: Boolean, at: Long): Int
    /** N4: the buffer player (caps2 THUNDER_LIVE_CAP2_PLAYER). 0 or the core's code; -2 no engine; -8 the call was dropped or timed out (ask again). */
    external fun nativePlayerOpen(clip: Int, ch: Int, frames: Long, rate: Double): Int
    /** N4: [bytes] is [n] little-endian floats of L, then [n] of R when [ch] is 2 (copied once; -1 a wrong size). */
    external fun nativePlayerData(clip: Int, off: Long, ch: Int, n: Int, bytes: ByteArray): Int
    external fun nativePlayerClose(clip: Int): Int
    external fun nativePlayerPlay(voice: Int, clip: Int, flags: Int, tag: Long, from: Long, to: Long, pos: Long, rate: Double, gain: Double, at: Long): Int
    external fun nativePlayerStop(voices: Int, fade: Double, at: Long): Int
    /** N5: the owner's own fonts (caps2 THUNDER_LIVE_CAP2_FONT_MAKE; own_fonts.h). 0 or the core's code; -2 no engine. [name] is UTF-8 (the kit JSON's bytes; JNI's own string form differs past the BMP). */
    external fun nativeFontOpen(key: Long, name: ByteArray, n: Long, pcm: Long): Int
    /** N5: bytes [off, off + bytes.size) of the font, in order. */
    external fun nativeFontData(key: Long, off: Long, bytes: ByteArray): Int
    external fun nativeFontClose(key: Long): Int
    /** N5: what the engine's pad budget leaves now, in bytes (0: no engine). */
    external fun nativeFontRoom(): Long
    /** N5: a new page: every font goes. No engine: nothing. */
    external fun nativeFontReset()
    /** n1/live-pad-note-on: LiveEngine::resendReady (the `live.ready` event at the control thread's next look). No engine: nothing. */
    external fun nativeLiveReadyResend()
    /** n1/native-render (CORE-BRIDGE 7.4; render_job.h): the export on the core. [msg] the page's render.start (UTF-8), [outPath] the file the job writes, [tmpDir] its temp folder (the app's cache).
     *  Returns UTF-8 bytes: empty = started, else why not. The job's events come from [nativeRenderPoll]. */
    external fun nativeRenderStart(msg: ByteArray, outPath: ByteArray, tmpDir: ByteArray): ByteArray?
    external fun nativeRenderCancel(rid: Long): Boolean
    /** The render job's waiting events ("\n"-joined JSON, UTF-8; empty: none). */
    external fun nativeRenderPoll(): ByteArray?
    external fun nativeRenderBusy(): Boolean
    external fun nativeMetersWant(hz: Double): Int
    /** n1/spectrum-tap: thunder_live_scope_set (a replacement state). The windows come back as `scope` events from the engine's poller (no call here). E_ARG: a bad hz / frames; E_STATE: no engine. */
    external fun nativeScopeSet(on: Boolean, hz: Double, frames: Int): Int
    /** n1/track-analysers: thunder_live_track_scope_set (a replacement state per track, 0..31; at most 4 tracks at once: E_LIMIT for a fifth). The windows come back as `scope` events with `tr`. */
    external fun nativeTrackScopeSet(track: Int, on: Boolean, hz: Double, frames: Int): Int
    /** M4: thunder_live_meters_set. kinds: THUNDER_LIVE_MK_* (1 FXLVL, 2 FXDYN, 4 CHLVL); fxTracks: bit t (0..31) a track's effects, bit 32 the master's; M3 chainsTracks: bit t (0..31) a track's chains in / out peaks. A replacement state. */
    external fun nativeMetersSet(hz: Double, kinds: Int, fxTracks: Long, chainsTracks: Long): Int
    /** M4 (PP): thunder_live_fx_values; kind 1 = pump, 2 = mod. A refusal is a negative code (-1 E_ARG, -2 E_STATE, -8 E_BUSY, -9 unsupported). */
    external fun nativeFxValues(track: Int, slot: Int, kind: Int, v: DoubleArray, at: Long): Int
    /** ML: thunder_live_fx_hold / fx_tel_on / fx_tel_off (docs/port/MASTER-LEARN-NATIVE.md). A refusal is a negative code (-1 E_ARG, -2 E_STATE, -8 E_BUSY). */
    external fun nativeFxHold(track: Int, slot: Int, type: String, kind: Int, a: Double, b: Double, c: Double, d: Double): Int
    external fun nativeFxTelOn(track: Int, slot: Int, type: String, back: Int, mask: Int): Int
    external fun nativeFxTelOff(track: Int, slot: Int): Int
    /** n1/chains-readouts: thunder_live_chains_tel (docs/port/CHAINS-TELEMETRY.md): on 0 / 1, track -1 (every node) or 0..31, rate 0 (16) .. 30 a second. A refusal is a negative code (-1 E_ARG, -2 E_STATE, -8 E_BUSY). The frames come back as chains.tel events. */
    external fun nativeChainsTel(on: Int, track: Int, rate: Double): Int
    external fun nativeFxPlan(track: Int, slotsJson: ByteArray, bpm: Double): Int
    external fun nativeFxCommit(track: Int, at: Long): Int
    external fun nativeFxParam(track: Int, slot: Int, p: DoubleArray, at: Long): Int
    external fun nativeMasterConfig(mstJson: ByteArray, safety: Int): Int
    external fun nativeChainEdit(opsJson: ByteArray, at: Long): Int
    /** n1/waves-live-edits: thunder_live_waves_edit, then the stored kit's waves patch edited the same way (rc 0 only); -2: engine not started. */
    external fun nativeWavesEdit(edJson: ByteArray, docJson: ByteArray?): Int
    external fun nativeChainsOn(): Boolean
    /** The events the poller saw since the last call, one JSON object per line ("" when none). */
    external fun nativeDrainEvents(): String
    external fun nativeEngineOffset(): Long
    external fun nativePdcSet(mode: Int): Int
    external fun nativeIdleFade(seconds: Int): Int   // FADE OUT WHEN IDLE: thunder_live_idle_fade
    external fun nativeLowLat(on: Int): Int   // LOW LATENCY (live pads): thunder_live_low_latency, taken at the next play
    external fun nativeMetro(on: Int, level: Float, every: Int): Int
    /** pad.chop: slice points in FRAMES (divided by the engine rate in C++); nSlices 2..64. */
    external fun nativePadChop(pad: Int, loopSecs: Double, nSlices: Int, pointsFrames: DoubleArray): Int
    /** The callback's time over its period, peak-held (CORE-BRIDGE 7 G9). */
    external fun nativeLoad(): Double
    /** The same load as a ~1 s average (the page's header meter). nativeLoad stays the peak hold. */
    external fun nativeLoadAvg(): Double
    /** F4: the output buffer tuner's line (buffer, start, cap, burst, grows, xruns, callback load). */
    external fun nativeTune(): String
    /** F4d: which path the NEXT engine start uses: true = render-ahead thread (default), false = direct render in the audio callback. Does not change a running engine. */
    external fun nativeSetRenderAhead(on: Boolean)
    /** F4d: the render-ahead setting for the next start. */
    external fun nativeRenderAhead(): Boolean
    /** F4d: the ring depth in 128-frame quanta (2..64); takes effect at once on a running engine and is kept for the next start. Returns the value it kept. */
    external fun nativeSetAhead(quanta: Int): Int
    /** F4d: the ring depth in force, in 128-frame quanta. */
    external fun nativeAhead(): Int
    /** F4d: the app left the front (true: the activity paused, screen off or another app) or came back (false). In the background the render-ahead ring runs deeper; the stored depth is not changed. */
    external fun nativeSetBackground(on: Boolean)
    /** 1 Dec: the app is REALLY hidden (MainActivity.onStop: true) or seen again (onStart: false). While hidden the ring's floor is 144 quanta (384 ms), deeper than the on-screen floors; also starts the hidden diagnostics of the status line. */
    external fun nativeSetHidden(on: Boolean)
    /** 1 Dec: the partial wake lock is held (true) or not (false): for the screen-off line of the status text only. */
    external fun nativeSetWakeLock(held: Boolean)

    // ---- H1c ----
    /** Rebuilds the OUTPUT STREAM at the engine's rate and keeps the host (song, pads, rate). Stops the transport first and does not restart it. The rate, or a negative code (the host ended too when -1). */
    external fun nativeReopenStream(): Int
    /** n1/android-devices (dev.open): the output the NEXT [nativeStart] / [nativeReopenStream] opens: AAudio device id (AudioDeviceInfo.id; 0 = the system default), callback frames (0 = AAudio's burst; else 16..8192), rate (0 = the device's own; only a start uses it). */
    external fun nativeSetOutput(id: Int, buf: Int, sr: Int)
    /** What opened: {"id": the AAudio id (0 = default), "buf", "cb": the last callback's frames, "fell": the wanted device did not open and the default did (with [take] true the call clears it: one reader says it once), "from": that device's id}. */
    external fun nativeOutState(take: Boolean): String
    /** {"calls", "state" (miniaudio's, 3 = started), "sr", "duck"} or "{}" without a host. */
    external fun nativeStreamState(): String
    /** The shell's output gain, 0..1 (audio-focus ducking), ramped in 150 ms by the audio thread. */
    external fun nativeSetDuck(gain: Float)

    // ---- H2 ----
    /** true when the MIDI host runs on this engine (MIDI out and in work). */
    external fun nativeMidiOn(): Boolean
}
