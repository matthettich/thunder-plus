package app.thunderplus.nativetest

import android.content.Context
import android.util.Log
import org.json.JSONObject
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/**
 * N2 H1b: the shell side of CORE-BRIDGE v1 on the LIVE host. Bridge.kt hands every page message here once the page said `hello {live:true}`; [BridgeTranslator] says what each one means (pure, JVM-tested);
 * this object runs the calls on ONE worker thread, in the order the page sent them (the core's control calls are serial anyway), and sends the answers and the core's events back through
 * [ThunderHost.listeners] (Bridge.kt forwards them to the page). Nothing here is on the audio thread. UNVERIFIED on a device (CI compiles it).
 */
object LiveBridge {
    private const val TAG = "ThunderLiveBridge"
    private const val MAX_SONG_BYTES = 16 * 1048576   // = hello's maxSongBytes and the desktop's kMaxSongBytes
    @Volatile private var worker: Thread? = null
    private val exec = Executors.newSingleThreadExecutor { Thread(it, "thunder-live-bridge").also { t -> worker = t } }
    private val timers = Executors.newSingleThreadScheduledExecutor { Thread(it, "thunder-live-timers").also { t -> t.isDaemon = true } }
    private val puts = PutStore()
    // N4: the buffer player. The key and channel count of each open clip, and the player.data header waiting for its ArrayBuffer. Bridge worker only.
    private val clipKeys = LongArray(8) { -1L }
    private val clipCh = IntArray(8)
    private var playerHdr: BridgeTranslator.LiveCall.PlayerData? = null
    private var fontHdr: BridgeTranslator.LiveCall.FontData? = null   // N5: the font.data header waiting for its ArrayBuffer (at most one of this and playerHdr). Bridge worker only.
    private fun playerForget() { clipKeys.fill(-1L); clipCh.fill(0) }
    private val ingress = IngressBudget()
    @Volatile private var flag = false
    /** True from the page's hello {live:true} until a hello without live (verify-n2 F16): it survives engine.reset and a failed stream reopen, so a page that talks to the live host never falls through to the N0 test core while the engine is down. */
    @Volatile private var session = false
    val liveSession: Boolean get() = session
    fun endSession() { session = false }
    /** What only the page knows and SongFit needs (songfit.h FitContext): bit 0 live transpose on (lxp st != 0), bit 1 external MIDI clock follow (midi.cfg clockIn; set by H2's MIDI handling). */
    @Volatile private var lxpActive = false
    @Volatile var clockFollow = false
    @Volatile private var followOn = false   // n1/clock-follow: `clock.follow {on}`; bit 2 of the fit flags (without it SongFit keeps `clock-follow`)
    private fun fitFlags(): Int = (if (lxpActive) 1 else 0) or (if (clockFollow) 2 else 0) or (if (followOn) 4 else 0)
    /** The fit event again (a condition the verdict depends on changed). */
    fun refit() { if (LiveEngine.active) emit(LiveNative.nativeFit(lastRev, fitFlags())) }
    private val pump = PumpScheduler { r -> val f = timers.scheduleWithFixedDelay(r, 20, 20, TimeUnit.MILLISECONDS); { f.cancel(false); Unit } }   // P2-3: owns the future behind its own lock
    @Volatile private var lastRev = 0L

    /** True once the page said hello {live:true} and while the live engine runs. */
    val liveMode: Boolean get() = flag && LiveEngine.active

    /** Events and replies go to every listener (ThunderHost.listeners: the bridge's forward). */
    private fun emit(json: String) { for (l in ThunderHost.listeners) l(json) }
    /** 1 Dec (double play): a Play that arrives while the engine still plays (the shell resumed itself after a transient focus loss and the page, told "stopped", pressed PLAY; or a page that thought the engine lost) must not
     *  layer: live.h says a running Seq is dropped but its voices are NOT cut, "the page stops first". Stop the old run, then play. Not verified on a device. */
    private fun stopIfSounding() {
        try { val st = LiveEngine.status().state; if (st == LiveState.PLAYING || st == LiveState.HELD) LiveNative.nativeTransportStop(-1L) } catch (e: Throwable) { }
    }

    /** N4: the page's renderer process died (MainActivity). Nothing is left to send STOP or note.off, so the run ends here (the core sends the MIDI notes off with it), with the dry notes, the buffer player's clips and an open
     *  input. The reloaded page says hello as on a normal start. */
    fun pageLost() {
        exec.execute {
            try {
                LiveEngine.stop()   // transport stop + focus given up + a remembered resume dropped (nothing with the engine off)
                if (LiveEngine.active) {
                    LiveNative.nativeNoteOffDry(0xFFFFFFFFL, true, BridgeTranslator.NOW)   // a stop leaves dry notes alone: a held one would sound for ever
                    if ((LiveNative.caps2() and 0x100) != 0) LiveNative.nativePlayerClose(-1)
                }
                playerForget(); playerHdr = null; fontHdr = null; puts.clear()
                RecInput.closeAll()
            } catch (e: Throwable) { Log.i(TAG, "page lost: $e") }
        }
    }

    /** H1c: the shell's own events (device change, focus) to the page. */
    fun send(json: String) = emit(json)
    private fun err(where: String, msg: String) = emit(JSONObject().put("t", "err").put("where", where).put("msg", msg).put("fatal", false).toString())
    private fun reply(id: Int, body: JSONObject) { if (id >= 0) emit(body.put("t", "reply").put("id", id).toString()) }

    /** A page message (JSON text) or put header. Returns at once; the work runs on the worker thread in order. */
    fun handle(ctx: Context, raw: String) {
        // NAT-027: a bounded queue. A small non-put message (stop, reset, hello...) may use the reserve; anything refused is answered at once, never dropped silently.
        val control = raw.length < 4096 && BridgeTranslator.typeOf(raw) != "put.header"
        val n = raw.length.toLong() * 2   // a Java String holds up to 2 bytes a char
        if (!ingress.tryAcquire(n, control)) {
            val type = BridgeTranslator.typeOf(raw) ?: "?"
            err(type, "bridge busy: the queue is full, message refused")
            BridgeTranslator.idOf(raw)?.let { reply(it, JSONObject().put("err", "bridge busy").put("ok", false).put("error", "bridge busy")) }
            return
        }
        exec.execute { try { runMessage(ctx, raw) } catch (e: Exception) { Log.i(TAG, "handle: $e"); err(BridgeTranslator.typeOf(raw) ?: "?", "shell error: $e") } finally { ingress.release(n) } }
    }
    fun onBytes(bytes: ByteArray) {
        val n = bytes.size.toLong()
        if (!ingress.tryAcquire(n)) {
            // the chunk is gone, so the header waiting for it must not take the next one: a reserved task drops it and tells the page
            if (ingress.tryAcquire(0, control = true)) exec.execute { try { val f = fontHdr; if (f != null) { fontHdr = null; emit(fontEvent(f.key, -8, f.off, f.n)); return@execute }; val h = playerHdr; if (h != null) { playerHdr = null; emit(playerClipEvent(h.clip, h.key, -8, h.off, h.n)); return@execute }; val pid = puts.abandonCurrent(); err("put", "bridge busy: chunk refused, transfer dropped"); if (pid >= 0) emit(JSONObject().put("t", "put.done").put("pid", pid).put("ok", false).put("info", "bridge busy").toString()) } finally { ingress.release(0) } }
            return
        }
        exec.execute { try { onChunk(bytes) } catch (e: Exception) { Log.i(TAG, "bytes: $e") } finally { ingress.release(n) } }
    }

    private fun onChunk(bytes: ByteArray) {
        val f = fontHdr
        if (f != null) { fontHdr = null; fontBytes(f, bytes); return }   // N5: the last header was a font.data
        val h = playerHdr
        if (h != null) { playerHdr = null; playerBytes(h, bytes); return }   // N4: the last header was a player.data
        val (e, done) = puts.chunk(bytes)
        val pid = puts.lastPid
        if (e != null) { err("put", e); emit(JSONObject().put("t", "put.done").put("pid", pid).put("ok", false).put("info", e).toString()); return }
        if (done >= 0) { val b = puts.take(done); emit(JSONObject().put("t", "put.done").put("pid", pid).put("ok", true).put("info", "${b?.frames} frames x ${b?.ch}").toString()) }
    }

    private fun runMessage(ctx: Context, raw: String) {
        val type = BridgeTranslator.typeOf(raw)
        if (type == "put.header") { playerDrop(); puts.header(raw)?.let { err("put", it) }; return }
        when (val tr = BridgeTranslator.translate(raw)) {
            is BridgeTranslator.Translation.Ignored -> if (tr.type.isNotEmpty()) Log.i(TAG, "ignored ${tr.type}")
            is BridgeTranslator.Translation.Refused -> { err(tr.where, tr.msg); reply(tr.replyId, JSONObject().put("err", tr.msg).put("ok", false).put("error", tr.msg)) }
            is BridgeTranslator.Translation.Call -> execute(ctx, tr.call, type ?: "?")
        }
    }

    // ---- N4: the buffer player (NOTE-ON-BRIDGE.md "The buffer player"): open / data / play are always answered ----------------------------------------------------------------------
    private fun playerClipEvent(clip: Int, key: Long, rc: Int, off: Long? = null, n: Long? = null): String =
        "{\"t\":\"player.clip\",\"clip\":$clip,\"key\":$key,\"rc\":$rc" + (if (off != null) ",\"o\":$off,\"n\":$n" else "") + "}"
    private fun playerRefused(c: BridgeTranslator.LiveCall.PlayerPlay, rc: Int) = emit("{\"t\":\"player.pos\",\"voice\":${c.voice},\"tag\":${c.tag},\"st\":-1,\"rc\":$rc}")
    /** Another header came: the waiting player.data or font.data is answered rc -1. */
    private fun playerDrop() {
        fontHdr?.let { fontHdr = null; emit(fontEvent(it.key, -1, it.off, it.n)) }
        val h = playerHdr ?: return; playerHdr = null; emit(playerClipEvent(h.clip, h.key, -1, h.off, h.n))
    }
    private fun playerBytes(h: BridgeTranslator.LiveCall.PlayerData, bytes: ByteArray) {
        var rc = -1
        if (!h.bad && !LiveEngine.active) rc = -2
        else if (!h.bad && clipKeys[h.clip] == h.key && bytes.size.toLong() == h.n * 4 * clipCh[h.clip]) rc = LiveNative.nativePlayerData(h.clip, h.off, clipCh[h.clip], h.n.toInt(), bytes)
        emit(playerClipEvent(h.clip, h.key, rc, h.off, h.n))
    }
    private fun playerOpen(c: BridgeTranslator.LiveCall.PlayerOpen) {
        var rc = -1
        if (!c.bad) {
            rc = if (!LiveEngine.active) -2 else LiveNative.nativePlayerOpen(c.clip, c.ch, c.frames, c.sr)
            clipKeys[c.clip] = if (rc == 0) c.key else -1L
            clipCh[c.clip] = if (rc == 0) c.ch else 0
        }
        emit(playerClipEvent(c.clip, c.key, rc))
    }
    private fun playerPlay(c: BridgeTranslator.LiveCall.PlayerPlay) {
        val rc = if (c.bad) -1 else if (!LiveEngine.active) -2 else LiveNative.nativePlayerPlay(c.voice, c.clip, c.flags, c.tag, c.from, c.to, c.pos, c.rate, c.gain, c.at)
        if (rc != 0) playerRefused(c, rc)   // else the core's player.pos events answer
    }

    // ---- N5: the owner's own fonts (own_fonts.h; docs/port/OWN-FONTS.md): open / data are always answered; the last `font` event (st 2) comes from the engine -------------------------
    private fun fontEvent(key: Long, rc: Int, off: Long? = null, n: Long? = null): String =
        "{\"t\":\"font\",\"key\":$key,\"rc\":$rc" + (if (off != null) ",\"o\":$off,\"n\":$n" else "") + (if (rc == -4) ",\"room\":${LiveNative.nativeFontRoom()}" else "") + "}"
    private fun fontOpen(c: BridgeTranslator.LiveCall.FontOpen) {
        val rc = if (c.bad) -1 else if (!LiveEngine.active) -2 else LiveNative.nativeFontOpen(c.key, c.name.toByteArray(Charsets.UTF_8), c.n, c.pcm)
        emit(fontEvent(c.key, rc))
    }
    private fun fontBytes(h: BridgeTranslator.LiveCall.FontData, bytes: ByteArray) {
        var rc = -1
        if (!h.bad && !LiveEngine.active) rc = -2
        else if (!h.bad && bytes.size.toLong() == h.n) rc = LiveNative.nativeFontData(h.key, h.off, bytes)
        emit(fontEvent(h.key, rc, h.off, h.n))
    }

    private fun dryLiveFail(pad: Int, rc: Int) = JSONObject().put("t", "dry.live").put("pad", pad).put("rc", rc).put("pads", org.json.JSONArray()).toString()

    private fun check(where: String, rc: Int) { if (rc != 0) err(where, "rc $rc" + (if (rc == -9) " (not supported by this build)" else if (rc == -2) " (not allowed now: " + (if (!LiveEngine.active) "engine off" else "state") + ")" else "")) }

    private fun execute(ctx: Context, c: BridgeTranslator.LiveCall, type: String) {
        // N4: the player's open / data / play are answered in their own events, engine up or down
        if (c is BridgeTranslator.LiveCall.PlayerOpen) { playerOpen(c); return }
        if (c is BridgeTranslator.LiveCall.PlayerData) { playerDrop(); if (puts.disarm()) err("put", "player.data while a put chunk is expected (the put header is dropped)"); playerHdr = c; return }
        if (c is BridgeTranslator.LiveCall.PlayerPlay) { playerPlay(c); return }
        // N5: the same for font.open / data; font.close with no engine is silent (a new engine has no fonts)
        if (c is BridgeTranslator.LiveCall.FontOpen) { fontOpen(c); return }
        if (c is BridgeTranslator.LiveCall.FontData) { playerDrop(); if (puts.disarm()) err("put", "font.data while a put chunk is expected (the put header is dropped)"); fontHdr = c; return }
        if (c is BridgeTranslator.LiveCall.FontClose) { if (LiveEngine.active) check(type, LiveNative.nativeFontClose(c.key)); return }
        // The engine is down (engine.reset in progress, or a stream reopen failed and the page was told engine up:false): nothing goes to the N0 test core; the page gets an error and, for an ask, an error reply (F16)
        if (!LiveEngine.active && c is BridgeTranslator.LiveCall.DryLive) { emit(dryLiveFail(c.pad, -2)); return }   // N3: dry.live is answered in its own event only
        if (!LiveEngine.active && c !is BridgeTranslator.LiveCall.Hello && c !is BridgeTranslator.LiveCall.EngineReset && c !is BridgeTranslator.LiveCall.RenderCancel) {
            val msg = "the live engine is down; the page re-sends its state after {t:'engine',up:true}"
            err(type, msg)
            if (c is BridgeTranslator.LiveCall.FxValues && c.id >= 0) reply(c.id, JSONObject().put("ok", false).put("error", "engine down"))
            if (c is BridgeTranslator.LiveCall.SongLoad) reply(idOf(String(c.raw, Charsets.UTF_8)), JSONObject().put("ok", false).put("err", msg))
            return
        }
        when (c) {
            is BridgeTranslator.LiveCall.Hello -> hello(ctx, c)
            // REC (c): the audio input (RecInput.kt). Each is an ask: the reply carries the desktop's fields; a refusal is {ok:false, error, err}.
            is BridgeTranslator.LiveCall.DevList -> reply(c.id, RecInput.devList(ctx))
            is BridgeTranslator.LiveCall.DevOpen -> reply(c.id, RecInput.devOpen(ctx, c, ::emit, ::err) { engineReset(ctx) })
            is BridgeTranslator.LiveCall.RecArm -> reply(c.id, RecInput.recArm(ctx, c))
            is BridgeTranslator.LiveCall.RecStart -> reply(c.id, RecInput.recStart())
            is BridgeTranslator.LiveCall.RecStop -> reply(c.id, RecInput.recStop())
            is BridgeTranslator.LiveCall.Take -> reply(c.id, RecInput.take(c, ::emit, PageOutbox.shared::waitDrained))
            is BridgeTranslator.LiveCall.TakeFree -> RecInput.takeFree(c.take)
            is BridgeTranslator.LiveCall.MidiCfg -> {
                LiveMidi.apply(ctx, c).let { if (it.isNotEmpty()) err("midi.cfg", it) }
                if (c.clockIn != clockFollow) { clockFollow = c.clockIn; refit() }   // midi.clkIn: a fit flag only; the core follows the clock after `clock.follow`
                  // clock follow is a fallback condition (SongFit clock-follow, F6)
            }
            is BridgeTranslator.LiveCall.SongLoad -> {
                // CORE-BRIDGE 7 G14: sent as an ask, the reply is {ok, rev, reasons, warn}; ok:false is the fallback verdict (the core refused the song, or SongFit says it cannot play natively)
                val text = String(c.raw, Charsets.UTF_8)
                val id = idOf(text)
                // CORE-BRIDGE 9.4 item 6: hello tells the page maxSongBytes (16 MiB); the desktop refuses a bigger song.load (bridge_session.cpp post), now Android does too (same words)
                if (c.raw.size > MAX_SONG_BYTES) { val why = "refused: a song.load over 16 MiB (maxSongBytes)"; err("song.load", why); reply(id, JSONObject().put("ok", false).put("err", why)); return }
                lastRev = revOf(text)
                Recovery.tracker.onSongLoad(c.raw, SongTitle.fromMessage(text, LiveEngine.projectFile))   // H5-1: what a swipe-away from recents keeps if it was not saved
                val r = LiveNative.nativeSongLoad(c.raw)
                val published = FlatJson.bool(r, "ok") ?: false
                if (published) { LiveEngine.songTitle = SongTitle.fromMessage(text, LiveEngine.projectFile); LiveSession.refresh() }   // H1c: the notification and the media session say this name
                val fit = if (published) LiveNative.nativeFit(lastRev, fitFlags()) else ""
                val fitOk = published && (FlatJson.bool(fit, "ok") ?: false)
                val reasons = if (published) FlatJson.stringArray(fit, "reasonTexts") else listOf(FlatJson.str(r, "err").orEmpty().ifEmpty { "the native engine refused the song (rc " + FlatJson.num(r, "rc") + ")" })
                val warn = if (published) FlatJson.stringArray(fit, "warn") else emptyList()
                if (!published) err("song.load", reasons[0])
                if (fit.isNotEmpty()) emit(fit)
                // pending: no kit.load has reached the shell yet, so this is NOT a verdict (ok:false only because none can be given); the `fit` event after kit.load carries it (verify-n2 F6)
                reply(id, JSONObject().put("ok", fitOk).put("pending", FlatJson.bool(fit, "pending") ?: false).put("rev", lastRev).put("reasons", org.json.JSONArray(reasons)).put("warn", org.json.JSONArray(warn)))
            }
            is BridgeTranslator.LiveCall.PadsCommit -> { puts.sweep(force = true); check("pads.commit", LiveNative.nativePadsPublish()) }   // transfers still open at the commit never finished: released (F5)
            is BridgeTranslator.LiveCall.ClockFollow -> { if (c.on != followOn) { followOn = c.on; LiveNative.nativeClockFollow(c.on); refit() } }   // n1/clock-follow (-2 no engine: kept for the next one, jni re-applies at engine start)
            is BridgeTranslator.LiveCall.NoteOn -> check(type, if (c.x == null) LiveNative.nativeNoteOn(c.track, c.pad, c.note, c.vel, c.pan, c.col, c.flags, c.at)   // n1/note-on-bridge: no reply; a refusal is an err event
                else LiveNative.nativeNoteOnX(c.track, c.pad, c.note, c.vel, c.pan, c.col, c.flags, c.at, c.x.toDoubleArray()))   // n1/note-on-chop: the shape (caps.noteChop)
            is BridgeTranslator.LiveCall.NoteOff -> check(type, LiveNative.nativeNoteOff(c.track, c.cols, c.at))
            is BridgeTranslator.LiveCall.NoteOnDry -> check(type, LiveNative.nativeNoteOnDry(c.voice, c.pad, c.note, c.vel, c.pan, c.flags, c.from, c.glide, c.release, c.at, c.x?.toDoubleArray()))   // N1: a hand-played note with no track (caps.noteDry)
            is BridgeTranslator.LiveCall.DryLive -> emit(LiveNative.nativeDryLive(c.pad, c.voiceJson, c.wavesJson, c.bpm).ifEmpty { dryLiveFail(c.pad, -5) })   // N3 (caps.dryLive): one `dry.live` event, never an err
            is BridgeTranslator.LiveCall.NoteOffDry -> check(type, LiveNative.nativeNoteOffDry(c.voices, c.cut, c.at))
            is BridgeTranslator.LiveCall.PlayerOpen -> playerOpen(c)
            is BridgeTranslator.LiveCall.PlayerData -> Unit   // handled above
            is BridgeTranslator.LiveCall.PlayerPlay -> playerPlay(c)
            is BridgeTranslator.LiveCall.PlayerClose -> { if (c.clip < 0) playerForget() else { clipKeys[c.clip] = -1L; clipCh[c.clip] = 0 }; check(type, LiveNative.nativePlayerClose(c.clip)) }
            is BridgeTranslator.LiveCall.PlayerStop -> check(type, LiveNative.nativePlayerStop(c.voices, c.fade, c.at))
            is BridgeTranslator.LiveCall.FontOpen, is BridgeTranslator.LiveCall.FontData, is BridgeTranslator.LiveCall.FontClose -> Unit   // handled above
            is BridgeTranslator.LiveCall.Fit -> refit()   // N5
            is BridgeTranslator.LiveCall.LiveReady -> try { LiveNative.nativeLiveReadyResend() } catch (e: UnsatisfiedLinkError) { }   // n1/live-pad-note-on: the control thread sends the `live.ready` event within a few ms (no engine: nothing)
            is BridgeTranslator.LiveCall.RenderStart -> renderStart(ctx, c)   // n1/native-render
            is BridgeTranslator.LiveCall.RenderCancel -> { val ok = try { LiveNative.nativeRenderCancel(c.rid) } catch (e: UnsatisfiedLinkError) { false }; reply(c.id, if (ok) JSONObject().put("ok", true) else JSONObject().put("ok", false).put("error", "no such render")) }
            is BridgeTranslator.LiveCall.Lxp -> { check(type, LiveNative.nativeLxp(c.st)); val on = c.st != 0; if (on != lxpActive) { lxpActive = on; refit() } }   // n1/live-lxp: the engine transposes the KEY FOLLOW instruments (live.h thunder_live_lxp); the flag is SongFit's (no `lxp` reason with CAP_LXP)
            is BridgeTranslator.LiveCall.PadChop -> check("pad.chop", LiveNative.nativePadChop(c.pad, c.loopSecs, c.nSlices, c.slices))
            is BridgeTranslator.LiveCall.PdcSet -> check("pdc.set", LiveNative.nativePdcSet(c.mode))
            is BridgeTranslator.LiveCall.IdleFade -> check("idlefade.set", LiveNative.nativeIdleFade(c.s))
            is BridgeTranslator.LiveCall.LowLat -> check("lowlat.set", LiveNative.nativeLowLat(c.on))
            is BridgeTranslator.LiveCall.Metro -> check("metro", LiveNative.nativeMetro(c.on, c.level.toFloat(), c.every))
            is BridgeTranslator.LiveCall.EngineReset -> { engineReset(ctx) }
            is BridgeTranslator.LiveCall.KitLoad -> {
                val r = LiveNative.nativeKitLoad(c.raw)
                if (!(FlatJson.bool(r, "ok") ?: false)) { err("kit.load", FlatJson.str(r, "err").orEmpty().ifEmpty { "rc " + FlatJson.num(r, "rc") }); return }
                emit("{\"t\":\"kit\"," + r.substring(1))   // {ok, rc, err, pads, skipped, dry, renderMs, empty:[the slots the page must put]}
                emit(LiveNative.nativeFit(lastRev, fitFlags()))
            }
            is BridgeTranslator.LiveCall.PadSet -> {   // per-pad live update: the same `kit` event (pads 1 or 0, empty [slot] when the core could not render it) and a new verdict
                val r = LiveNative.nativePadSet(c.raw)
                if (!(FlatJson.bool(r, "ok") ?: false)) { err("pad.set", FlatJson.str(r, "err").orEmpty().ifEmpty { "rc " + FlatJson.num(r, "rc") }); return }
                emit("{\"t\":\"kit\"," + r.substring(1))
                emit(LiveNative.nativeFit(lastRev, fitFlags()))
            }
            is BridgeTranslator.LiveCall.Play -> if (!LiveSession.beforePlay()) err(type, "audio focus refused (a call or another app holds the audio)") else { stopIfSounding(); check(type, LiveNative.nativePlayEx(c.mode, c.row, c.track, c.sect, c.phrase, c.hasLoop, c.y0, c.y1, c.t0, c.hasSeed, c.seed, c.pdc, c.onlyBits, c.hasOnly, c.countIn)) }
            is BridgeTranslator.LiveCall.Stop -> { LiveSession.noteStop(); check(type, LiveNative.nativeTransportStop(c.at)); LiveSession.afterUserStop() }
            is BridgeTranslator.LiveCall.Hold -> check(type, LiveNative.nativeHold(c.at))
            is BridgeTranslator.LiveCall.Bpm -> check(type, LiveNative.nativeBpm(c.bpm, c.at))
            is BridgeTranslator.LiveCall.Loop -> check(type, LiveNative.nativeLoop(c.has, c.y0, c.y1, c.at))
            is BridgeTranslator.LiveCall.Lead -> check(type, LiveNative.nativeLead(c.seconds, c.at))
            is BridgeTranslator.LiveCall.Perf -> check(type, LiveNative.nativePerf(c.what, c.index, c.v, c.at))
            is BridgeTranslator.LiveCall.MixSet -> check(type, LiveNative.nativeMixSet(c.track, c.key, c.value, c.ramp, c.at))
            is BridgeTranslator.LiveCall.FxPlan -> {   // G5a: plan, then commit at NOW
                val rc = LiveNative.nativeFxPlan(c.track, c.slotsJson, c.bpm)
                check(type, rc)
                if (rc == 0) check("fx.commit", LiveNative.nativeFxCommit(c.track, BridgeTranslator.NOW))
            }
            is BridgeTranslator.LiveCall.FxCommit -> check(type, LiveNative.nativeFxCommit(c.track, c.at))
            is BridgeTranslator.LiveCall.FxParam -> check(type, LiveNative.nativeFxParam(c.track, c.slot, c.p, c.at))
            is BridgeTranslator.LiveCall.MasterConfig -> check(type, LiveNative.nativeMasterConfig(c.mstJson, c.safety))
            is BridgeTranslator.LiveCall.ChainEdit -> check(type, LiveNative.nativeChainEdit(c.opsJson, c.at))
            is BridgeTranslator.LiveCall.WavesEdit -> check(type, LiveNative.nativeWavesEdit(c.edJson, c.docJson))   // n1/waves-live-edits (the stored kit's waves patch kept in step: live_jni.cpp)
            is BridgeTranslator.LiveCall.MetersWant -> check(type, LiveNative.nativeMetersWant(c.hz))
            is BridgeTranslator.LiveCall.ScopeWant -> check(type, if (c.tr >= 0) LiveNative.nativeTrackScopeSet(c.tr, c.on, c.hz, c.frames) else LiveNative.nativeScopeSet(c.on, c.hz, c.frames))   // n1/spectrum-tap
            is BridgeTranslator.LiveCall.MetersSet -> check(type, LiveNative.nativeMetersSet(c.hz, c.kinds, c.fxTracks, c.chainsTracks))   // E_ARG: a bad rate / track bit, E_STATE: no meters in this build, E_BUSY: ring full (the page re-sends its whole state on its next change)
            is BridgeTranslator.LiveCall.FxValues -> LiveNative.nativeFxValues(c.track, c.slot, c.kind, c.v, c.at).let { rc ->
                // the core refuses the EQ's phase / lin_quality and a linear-phase EQ (they ride in the song), a wrong value count, an empty or non-hosted slot; the audio is untouched.
                // An ask (id) is answered either way; without an id a refusal is an err event.
                if (c.id >= 0) reply(c.id, BridgeTranslator.fxValuesReply(rc))
                else if (rc != 0) err(type, "rc $rc" + when (rc) { -1 -> " (refused: not a hosted slot of that kind, a wrong value count, or a value the core keeps in the song)"; -2 -> " (not allowed now)"; -8 -> " (busy, not applied)"; -9 -> " (not supported by this build)"; else -> "" })
            }
            is BridgeTranslator.LiveCall.FxHold -> check(type, LiveNative.nativeFxHold(c.track, c.slot, c.type, c.kind, c.a, c.b, c.c, c.d))   // ML: the reports of a watched slot come as fx.tel events (the poller)
            is BridgeTranslator.LiveCall.FxTelOn -> check(type, LiveNative.nativeFxTelOn(c.track, c.slot, c.type, c.back, c.mask))
            is BridgeTranslator.LiveCall.ChainsTel -> check(type, LiveNative.nativeChainsTel(c.on, c.track, c.rate))   // n1/chains-readouts: the frames come back as chains.tel events from the poller
            is BridgeTranslator.LiveCall.FxTelOff -> check(type, LiveNative.nativeFxTelOff(c.track, c.slot))
            is BridgeTranslator.LiveCall.BufFree -> puts.free(c.id)
            is BridgeTranslator.LiveCall.BufUse -> {
                if (c.kind == "pad" && c.frames == 0) { check("buf.use", LiveNative.nativePadRemove(c.pad)); return }   // the page's removal: no put, zero frames (live.h pad_set: frames == 0 removes)
                val b = puts.take(c.id) ?: run { err("buf.use", "no put with id ${c.id}"); return }
                if (c.kind == "var") { check("buf.use", LiveNative.nativeVarSet(c.ii, c.vk, c.num, c.pad, b.data[0], b.frames, b.sr)); return }
                check("buf.use", LiveNative.nativePadTake(c.pad, b.data[0], if (b.ch > 1) b.data[1] else null, b.frames, b.sr))   // audible at the page's pads.commit
            }
        }
    }

    // ---- n1/native-render (CORE-BRIDGE 7.4; native render_job.h) ------------------------------------------------------------------------------------------------------------------------------
    /** The renders started and not yet handed to the save dialog: rid -> (the file in the cache, the name for the dialog, its MIME type). Bridge worker and pump threads. */
    private class RenderOut(val file: java.io.File, val name: String, val mime: String)
    private val renders = java.util.concurrent.ConcurrentHashMap<Long, RenderOut>()
    private const val RENDER_PREFIX = "tp-render-"

    /** render.start: the job writes the WAV / zip into the app's cache (never through the bridge); when it ends ok the file goes to the same save dialog as a page download (WebFiles.saveFile), which tells the
     *  page how the save ended (window.__tpSaveDone) and deletes the cache copy. The reply says only whether the job started; the `render` events carry progress and the end. */
    private fun renderStart(ctx: Context, c: BridgeTranslator.LiveCall.RenderStart) {
        fun fail(why: String) { err("render.start", why); reply(c.id, JSONObject().put("ok", false).put("rid", c.rid).put("error", why)) }
        if ((LiveNative.caps2() and 4) == 0) return fail("this engine has no native render (caps2 bit 2)")
        val busy = try { LiveNative.nativeRenderBusy() } catch (e: UnsatisfiedLinkError) { return fail("this engine has no native render") }
        if (busy) return fail("busy: another render is running")
        // the cache files of renders that ended without reaching the dialog (the app was closed): gone before a new one is written
        try { if (renders.isEmpty()) ctx.cacheDir.listFiles { f -> f.name.startsWith(RENDER_PREFIX) }?.forEach { it.delete() } } catch (e: Throwable) { }
        val ext = if (c.stems) "zip" else "wav"
        val out = java.io.File(ctx.cacheDir, "$RENDER_PREFIX${c.rid}.$ext")
        renders[c.rid] = RenderOut(out, c.name, if (c.stems) "application/zip" else "audio/wav")
        val e = try { String(LiveNative.nativeRenderStart(c.raw, out.absolutePath.toByteArray(Charsets.UTF_8), ctx.cacheDir.absolutePath.toByteArray(Charsets.UTF_8)) ?: ByteArray(0), Charsets.UTF_8) } catch (t: Throwable) { "native render: $t" }
        if (e.isNotEmpty()) { renders.remove(c.rid); return fail(e) }
        reply(c.id, JSONObject().put("ok", true).put("rid", c.rid))
    }

    /** The pump's share: the render job's events to the page; a finished render's file to the save dialog (a failed or cancelled one: the cache copy is deleted). */
    private fun renderPump() {
        val ev = try { LiveNative.nativeRenderPoll()?.let { String(it, Charsets.UTF_8) } ?: "" } catch (e: UnsatisfiedLinkError) { "" }
        if (ev.isEmpty()) return
        for (line in ev.split('\n')) {
            if (line.isEmpty()) continue
            emit(line)
            if (!line.contains("\"ok\":")) continue   // a progress event
            try {
                val j = JSONObject(line); val rid = j.optLong("rid", -1L); val r = renders.remove(rid) ?: continue
                if (j.optBoolean("ok", false)) WebFiles.saveFile(r.file, r.name, r.mime) else r.file.delete()
            } catch (e: Exception) { Log.i(TAG, "render event: $e") }
        }
    }

    private val ID_RE = Regex("\"id\"\\s*:\\s*([0-9]+)")   // P3-1: compiled once
    private fun idOf(raw: String): Int = ID_RE.findAll(raw.takeLast(200)).lastOrNull()?.groupValues?.get(1)?.toIntOrNull() ?: -1

    private val REV_RE = Regex("\"rev\"\\s*:\\s*(-?[0-9]+)")
    private fun revOf(raw: String): Long = REV_RE.findAll(raw.takeLast(200)).lastOrNull()?.groupValues?.get(1)?.toLongOrNull() ?: 0L



    private fun hello(ctx: Context, h: BridgeTranslator.LiveCall.Hello) {
        HelloDiag.hello.began(System.currentTimeMillis())
        try { helloBody(ctx, h); if (HelloDiag.hello.lastResult == "running") { HelloDiag.hello.ok(); if (session) EngineResume.state.onHelloOk() } }
        catch (e: Throwable) { Log.i(TAG, "hello: $e"); val why = "live engine did not start: exception: $e"; HelloDiag.hello.failed(why); err("hello", why); reply(h.id, JSONObject().put("t", "reply").put("v", 1).put("err", why).put("ok", false)) }
    }

    private fun helloBody(ctx: Context, h: BridgeTranslator.LiveCall.Hello) {
        session = h.live
        Recovery.tracker.onHello()   // a new page session
        if (!bringUp(ctx, h.live)) {
            val why = "live engine did not start: " + LiveEngine.lastStartError.ifEmpty { "unknown (up but not active)" }
            HelloDiag.hello.failed(why); err("hello", why); reply(h.id, JSONObject().put("v", 1).put("err", why).put("ok", false)); return
        }
        // 1 Dec: a NEW page knows nothing of a run the engine still plays (the screen was closed and opened again while a song played): its PLAY would layer over it. The run ends and a remembered resume is dropped.
        LiveSession.disarm(); stopIfSounding()
        val appCtx = ctx.applicationContext   // A-03: the callback outlives the Activity (it is registered once for the service's life): never capture the Activity
        RecInput.watch(appCtx) { exec.execute { try { RecInput.devChanged(appCtx, ::emit); OutDevices.devChanged(appCtx, ::emit) } catch (e: Throwable) { Log.i(TAG, "devChanged: $e") } } }   // REC (c): hot-plug `dev` events (idempotent)
        RecInput.closeAll()   // REC (c): a new page session: an input the old page left open is closed (the page sends dev.open again)
        OutDevices.resetSession(); OutDevices.afterStart(ctx, ::emit)   // n1/android-devices: a saved output that was not there (the default plays) is said once, as the desktop's devEvents
        val caps = LiveNative.nativeCaps()
        val caps2 = LiveNative.caps2()   // n1/caps2 (live.h CAPS2): each bit becomes a named boolean in `caps` (bit 0 NOTE_CHOP: noteChop, bit 1 LIVE_PAD: livePad, bit 6 DRY: noteDry, bit 7 DRY_LIVE: dryLive, bit 8 PLAYER: player, bit 9 FONT_MAKE: fonts, bit 10 DRY_SF: dryFont); the raw word is `liveCaps2`
        playerForget(); playerHdr = null   // N4: a new page knows no clip: whatever an earlier one left open goes (its sounds fade out, its memory is freed)
        if ((caps2 and 0x100) != 0) LiveNative.nativePlayerClose(-1)
        fontHdr = null; if ((caps2 and 0x200) != 0) LiveNative.nativeFontReset()   // N5: nor any font: they go once the new page's kit plays none of them
        val engines = org.json.JSONArray(); BridgeTranslator.engineList(LiveNative.nativeHasLxr()).forEach { engines.put(it) }
        val stats = LiveNative.nativeStats()
        val body = JSONObject().put("v", 1).put("core", "n2-live").put("sampleRate", LiveEngine.sampleRate)
            .put("sr", LiveEngine.sampleRate).put("outLat", (FlatJson.num(LiveNative.nativeStatus(), "outLat") ?: 0.0).toInt()).put("host", "android")   // CORE-BRIDGE 7 G1
            .put("maxPadBytes", (FlatJson.num(stats, "padBudget") ?: (128.0 * 1048576)).toLong()).put("maxSongBytes", 16L * 1048576)
            // REC (c): `inDevs`, not `devices`: the page reads caps.devices as "the desktop shell" (its MIDI path, Settings > Audio outputs); inDevs = dev.list / dev.open for the INPUT only (page client NC.inOn).
            .put("caps", JSONObject().put("nativeAudio", true).put("midi", LiveNative.nativeMidiOn()).put("link", false).put("plugins", false).put("inputs", true).put("inDevs", true).put("outDevs", true).put("render", false).put("files", true).put("quickSave", true)
                .put("live", true).put("trackMove", true).put("meters2", (caps and 0x400) != 0).put("notes", (caps and 0x1000) != 0).put("metro", (caps and 0x2000) != 0).put("countIn", (caps and 0x8000) != 0).put("clockFollow", (caps and 0x4000000) != 0).put("scope", (caps and 0x8000000) != 0).put("scopeTracks", if ((caps and 0x8000000) != 0) 4 else 0).put("lowLat", (caps and 0x100000) != 0).put("idleFade", true).put("fxValues", (caps and 0x800) != 0).put("fxHold", (caps and 0x4000) != 0).put("fxState", (caps and 0x10000) != 0).put("padSet", (caps and 0x40000) != 0).put("noteOn", (caps and 0x2000000) != 0).put("noteChop", (caps2 and 1) != 0).put("livePad", (caps2 and 2) != 0).put("noteDry", (caps2 and 64) != 0).put("dryLive", (caps2 and 128) != 0).put("player", (caps2 and 0x100) != 0).put("fonts", (caps2 and 0x200) != 0).put("dryFont", (caps2 and 0x400) != 0).put("nativeRender", (caps2 and 4) != 0).put("renderSeed", (caps2 and 8) != 0).put("stem", (caps2 and 32) != 0).put("wavesEdit", (caps and 0x40000000) != 0).put("chainsTel", (caps and 0x20000000) != 0).put("recoveryPut", true).put("chains", LiveNative.nativeChainsOn()).put("sf", (caps and 8) != 0).put("engines", engines)
                .put("fx", org.json.JSONArray(listOf("tfx", "pump", "modfx", "master"))).put("abi", 1).put("liveCaps", caps.toLong() and 0xFFFFFFFFL).put("liveCaps2", caps2.toLong() and 0xFFFFFFFFL))   // n1/link-engine: bit 31 (LINK_FOLLOW) is set: unsigned, as the desktop sends it
        reply(h.id, body)
        LiveMidi.publish(ctx)   // H2: the page learns the ports (midi.ports) right after the hello
        Recovery.announce(ctx)  // H5-1: {t:'recovery', ...} when a swipe-away left an unsaved copy
    }

    /** The start every path shares (hello, engine.reset's restart is the same two steps, the automatic resume): start the engine (and the foreground service), mark the session live, run the event pump. Bridge worker thread only. */
    private fun bringUp(ctx: Context, live: Boolean): Boolean {
        if (!LiveEngine.start(ctx)) return false
        flag = live
        startPump()
        return true
    }

    /**
     * Engine-resume: the engine went down on its own and the page is still loaded. Called from MainActivity.onStart (a visibility event) and once, 2 s after a failed stream rebuild (LiveSession's main handler).
     * Returns at once; the attempt runs on the bridge worker, the same ONE thread as hello / engine.reset / every page message, so it can never interleave with them or with itself (a second queued attempt finds the
     * engine up and does nothing). One call = at most one attempt: the caller decides how often to call. Never on the audio thread; LiveEngine.start waits on its own life worker exactly as hello does.
     */
    fun tryResume(ctx: Context, why: String) {
        exec.execute {
            try {
                if (LiveEngine.active || !session || !EngineResume.state.eligible()) return@execute
                EngineResume.state.noteFoundDown("found stopped at resume (no reason recorded)", System.currentTimeMillis())   // a no-op when a real reason was recorded
                val ok = bringUp(ctx, true)
                EngineResume.state.onAuto(ok, System.currentTimeMillis())
                Log.i(TAG, "auto restart ($why): " + (if (ok) "ok" else "failed: " + LiveEngine.lastStartError))   // a failure is in LiveEngine.lastStartError ("last engine start error" in the panel); the page hears nothing
                if (ok) emit("{\"t\":\"engine\",\"up\":true,\"sr\":" + LiveEngine.sampleRate + "}")
            } catch (e: Throwable) { Log.i(TAG, "auto restart: $e"); EngineResume.state.onAuto(false, System.currentTimeMillis()) }
        }
    }

    private fun startPump() = pump.start {
        try {
            renderPump()   // n1/native-render: its own thread's events (before the engine check: a render goes on while the engine restarts)
            if (!LiveEngine.active) return@start false
            val rec = RecInput.drainEvents()   // REC (c): the capture's `rec` meters, drained beside the engine's events
            if (rec.isNotEmpty()) for (line in rec.split('\n')) if (line.isNotEmpty()) emit(line)
            val ev = LiveNative.nativeDrainEvents()
            if (ev.isNotEmpty()) {
                val load = "%.3f".format(java.util.Locale.US, LiveNative.nativeLoad()) + ",\"loadAvg\":" + "%.3f".format(java.util.Locale.US, LiveNative.nativeLoadAvg())
                for (line in ev.split('\n')) if (line.isNotEmpty()) emit(if (line.startsWith("{\"t\":\"clock\"")) line.dropLast(1) + ",\"load\":" + load + "}" else line)   // CORE-BRIDGE 7 G9
            }
        } catch (e: Exception) { Log.i(TAG, "pump: $e") }
        true
    }

    /** CORE-BRIDGE 7 G13: stop, destroy, create. The page re-sends song, kit and pads when it sees {t:'engine', up:true}. */
    private fun engineReset(ctx: Context): Boolean {
        emit("{\"t\":\"engine\",\"up\":false}")
        val was = flag
        LiveEngine.shutdown("engine.reset from the page")   // restarts itself below: never an automatic resume
        puts.clear(); playerForget()   // N4: a new engine has no clips
        if (!bringUp(ctx, was)) { err("engine.reset", "the live engine did not restart"); return false }
        emit("{\"t\":\"engine\",\"up\":true,\"sr\":" + LiveEngine.sampleRate + "}")
        return true
    }

    /** Forgets what the page put (the engine was shut down or rebuilt). */
    fun reset() {
        flag = false; pump.stop()
        // NAT-026: PutStore is touched ONLY on the bridge worker. Called from the worker (engine.reset) the clear is inline; from any other thread (service shutdown) it is queued, so it runs after the work already queued and before anything the page sends next.
        if (Thread.currentThread() === worker) { puts.clear(); playerForget() } else exec.execute { try { puts.clear(); playerForget() } catch (e: Exception) { Log.i(TAG, "reset clear: $e") } }
    }
}
