package app.thunderplus.nativetest

import android.content.Context
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject

/**
 * n1/android-devices: the page's audio OUTPUT on Android, answered with the desktop shell's shapes (bridge_session.cpp devList / devOpen / devFallback / devEvents, audio_devices.cpp audioDevicesJson) so the page code
 * runs unchanged. The list is AudioManager.getDevices(GET_DEVICES_OUTPUTS) (AAudio has no enumeration API); AudioDeviceInfo.id IS the id AAudioStreamBuilder_setDeviceId takes. Ids are "out:" + the int32's
 * little-endian bytes in hex (RecDevices' scheme); "out:00" is AAUDIO_UNSPECIFIED, the system default ("" from the page means the same). The choice (out, buf, sr) is kept in SharedPreferences, as the desktop keeps audio.json.
 *
 * What a dev.open does: another device or callback size rebuilds only the STREAM (LiveEngine.reopenStream: the host, song and pads stay; the transport stops and the page gets `device {stopped}`); another RATE rebuilds the whole
 * engine (the host is made for one rate: LiveBridge.engineReset, the page re-sends everything on `engine up`). A wanted device that is gone (or does not open) falls back to the default and the page is told, as on the desktop.
 * The pure parts (ids, rows, the plan, the fall-back rule) have no android.* beyond constants and are JVM-tested (OutDevicesTest); [fromAudioManager] and the native calls are the only parts that need a device.
 * Every stateful call runs on the live bridge's ONE worker thread (LiveBridge.execute), except [applyToNative] (the life worker, before nativeStart). Never an audio thread.
 */
object OutDevices {
    private const val TAG = "ThunderOut"
    private const val PREFS = "thunder_live"
    private const val K_OUT = "out_id"; private const val K_BUF = "out_buf"; private const val K_SR = "out_sr"
    const val DEFAULT_ID = "out:00"
    /** The rates offered for a device that says "any" (an empty AudioDeviceInfo.sampleRates): Android's mixer converts either. */
    val COMMON_RATES = listOf(44100, 48000)

    /** The page's saved choice (audio.json's out / buf / sr). [out] "" = the system default. */
    data class Choice(val out: String = "", val buf: Int = 0, val sr: Int = 0)

    // ---- ids ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
    fun idOf(v: Int): String = "out:" + RecDevices.idOf(v).removePrefix("in:")

    /** The id back to the int32 (0 = the default), or null when it is not an id of that form. "" is the default (0). */
    fun parseId(s: String): Int? = if (s.isEmpty()) 0 else if (!s.startsWith("out:")) null else RecDevices.parseId("in:" + s.removePrefix("out:"))

    // ---- rows -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------
    /** What AudioManager says about one output (a plain copy, so the rows can be built and tested without a device). */
    class Raw(val id: Int, val type: Int, val product: String, val channels: Int, val rates: List<Int>)

    // AudioDeviceInfo.TYPE_*, inlined (the numbers are the platform's): TELEPHONY 18 (call audio), FM 14, REMOTE_SUBMIX 25, ECHO_REFERENCE 28 are not places music is sent to.
    private val SKIP = setOf(18, 14, 25, 28)
    fun listable(type: Int) = type !in SKIP

    fun kind(type: Int): String = when (type) {
        2, 24 -> "Phone speaker"   // TYPE_BUILTIN_SPEAKER, BUILTIN_SPEAKER_SAFE
        1 -> "Phone earpiece"
        3 -> "Wired headset"
        4 -> "Wired headphones"
        11, 12, 22 -> "USB audio device"   // USB_DEVICE, USB_ACCESSORY, USB_HEADSET
        9, 10, 29 -> "HDMI"                // HDMI, HDMI_ARC, HDMI_EARC
        5, 19 -> "Line out"                // LINE_ANALOG, AUX_LINE
        6 -> "Line out (digital)"
        13, 31 -> "Dock"
        7 -> "Bluetooth headset (calls)"   // SCO
        8 -> "Bluetooth"                   // A2DP
        26, 27, 30 -> "Bluetooth LE"       // BLE_HEADSET, BLE_SPEAKER, BLE_BROADCAST
        23 -> "Hearing aid"
        else -> "Output $type"
    }

    fun nameOf(r: Raw): String { val k = kind(r.type); return if (r.product.isEmpty() || r.product == k) k else "$k (${r.product})" }

    /** One row in dev.list's shape: an output-only device (inId null, inputs 0). */
    fun rowJson(id: String, name: String, channels: Int, rates: List<Int>, isDefault: Boolean): JSONObject {
        val ch = if (channels > 0) channels else 2
        return JSONObject().put("id", id).put("inId", JSONObject.NULL).put("outId", id).put("name", name).put("backend", "aaudio")
            .put("inputs", 0).put("outputs", ch).put("ins", 0).put("outs", ch).put("rates", JSONArray(rates.sorted().distinct()))
            .put("isDefaultIn", false).put("isDefaultOut", isDefault).put("exclusive", false)
    }

    /** The output rows: the system default first (the page's `out` "" lands on it: its rates are the phone speaker's, else the common ones), then every listable device; a duplicate id is dropped. */
    fun rows(raws: List<Raw>): JSONArray {
        val out = JSONArray(); val seen = HashSet<String>()
        val ok = raws.filter { listable(it.type) }
        val spk = ok.firstOrNull { it.type == 2 }
        val defRates = (spk?.rates ?: emptyList()).ifEmpty { COMMON_RATES }
        out.put(rowJson(DEFAULT_ID, "System default output", spk?.channels ?: 2, defRates, true)); seen.add(DEFAULT_ID)
        for (r in ok) { val id = idOf(r.id); if (seen.add(id)) out.put(rowJson(id, nameOf(r), r.channels, r.rates.filter { it > 0 }.ifEmpty { COMMON_RATES }, false)) }
        return out
    }

    /** True when the open output [openId] (a device id, 0 = the default) has gone from the listed ids (rows' ids): the default never counts as gone (the desktop's hasOut rule). */
    fun gone(openId: Int, listedIds: Set<String>): Boolean = openId != 0 && !listedIds.contains(idOf(openId))

    // ---- the plan of one dev.open (pure) -----------------------------------------------------------------------------------------------------------------------------------------------
    enum class How { NONE, STREAM, ENGINE }
    /** [id] the device to open (0 = default; already the default when the wanted one is not listed), [fell] the wanted one was not available, [how] what has to be rebuilt. */
    class Plan(val id: Int, val fell: Boolean, val how: How)

    /**
     * [wantOut] the page's `out` ("" = default; unparsable = not available), [listed] the ids of the listed outputs, the run* values what plays now (runId 0 = default). A rate asked that is not the engine's rebuilds the
     * engine; a different device or callback size rebuilds the stream; the same device, size and rate (or sr 0 = keep the engine's) rebuilds nothing (the desktop's `host_.audioConfig() == want`).
     */
    fun plan(wantOut: String, buf: Int, sr: Int, listed: Set<String>, runId: Int, runBuf: Int, runSr: Int): Plan {
        val parsed = parseId(wantOut)
        val avail = parsed != null && (parsed == 0 || listed.contains(idOf(parsed)))
        val id = if (avail) parsed!! else 0
        val fell = !avail
        val b = if (buf in 16..8192) buf else 0
        val how = when {
            sr != 0 && sr != runSr -> How.ENGINE
            id != runId || b != (if (runBuf in 16..8192) runBuf else 0) -> How.STREAM
            else -> How.NONE
        }
        return Plan(id, fell, how)
    }

    // ---- the saved choice (audio.json) --------------------------------------------------------------------------------------------------------------------------------------------------
    @Volatile private var choice = Choice()
    @Volatile private var loaded = false
    @Volatile private var startFell = false      // applyToNative found the saved device missing: hello says so once
    @Volatile private var wantedBackSent = false
    private var lastOpenBuf = 0                  // the buf the running stream was asked for (worker thread)

    fun load(ctx: Context): Choice {
        if (!loaded) {
            val p = ctx.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            choice = Choice(p.getString(K_OUT, "") ?: "", p.getInt(K_BUF, 0), p.getInt(K_SR, 0)); loaded = true
        }
        return choice
    }
    private fun save(ctx: Context, c: Choice) {
        choice = c; loaded = true
        ctx.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putString(K_OUT, c.out).putInt(K_BUF, c.buf).putInt(K_SR, c.sr).apply()
    }
    /** What dev.list says is wanted (`out`): the saved choice, whether or not the device is there now. */
    fun wantedOut(ctx: Context): String = load(ctx).out

    fun fromAudioManager(ctx: Context): List<Raw> {
        val am = ctx.getSystemService(Context.AUDIO_SERVICE) as? android.media.AudioManager ?: return emptyList()
        return am.getDevices(android.media.AudioManager.GET_DEVICES_OUTPUTS).map { d -> Raw(d.id, d.type, d.productName?.toString().orEmpty(), d.channelCounts.maxOrNull() ?: 2, d.sampleRates.toList()) }
    }
    fun deviceRows(ctx: Context): JSONArray = try { rows(fromAudioManager(ctx)) } catch (e: Exception) { Log.i(TAG, "AudioManager: $e"); JSONArray() }
    private fun listedIds(ctx: Context): Set<String> = RecDevices.idsOf(deviceRows(ctx))

    // ---- before every start: the saved choice goes to the native side --------------------------------------------------------------------------------------------------------------
    /** Immediately before LiveNative.nativeStart (LiveEngine.startOnWorker): the saved device (the default when it is not there now: [startFell] says so), callback size and rate. Never throws. */
    fun applyToNative(ctx: Context) {
        try {
            val c = load(ctx); val p = plan(c.out, c.buf, c.sr, listedIds(ctx), 0, 0, 0)
            startFell = p.fell && c.out.isNotEmpty()
            lastOpenBuf = if (c.buf in 16..8192) c.buf else 0
            LiveNative.nativeSetOutput(p.id, c.buf, c.sr)
        } catch (e: Throwable) { Log.i(TAG, "applyToNative: $e") }
    }

    private fun state(take: Boolean = false): JSONObject = try { JSONObject(LiveNative.nativeOutState(take)) } catch (e: Exception) { JSONObject() }

    /** The device that plays now, as the page's `audio.id` ("" = the default) and `audio.name`. */
    fun openId(): Int = if (LiveEngine.active) state().optInt("id", 0) else 0
    fun audioId(): String = openId().let { if (it == 0) "" else idOf(it) }
    fun audioName(ctx: Context): String {
        val id = openId()
        if (id == 0) return "System default output"
        val r = try { fromAudioManager(ctx).firstOrNull { it.id == id } } catch (e: Exception) { null }
        return if (r != null) nameOf(r) else "Android output"
    }
    /** The `buf` of the audio body: the callback size asked, else the size the last callback had. */
    fun audioBuf(): Int { val s = state(); val b = lastOpenBuf; return if (b > 0) b else s.optInt("cb", 0) }

    // ---- dev.open (the output part) ------------------------------------------------------------------------------------------------------------------------------------------------
    class Result(val ok: Boolean, val error: String = "", val rebuilt: Boolean = false, val fellBack: Boolean = false, val requested: String = "")

    /**
     * Bridge worker. [hasOut]/[out]: the message's `out` (a message without one leaves the device as it is, so an input-only dev.open never moves the output); [buf]/[sr]: dev.open's. Saves the choice, then rebuilds what
     * the plan says: [rebuildEngine] (LiveBridge.engineReset: for another rate) or a stream reopen (the page gets `device {stopped}`). An engine that cannot restart is the same reply the desktop gives: {ok:false, error}.
     */
    fun open(ctx: Context, hasOut: Boolean, out: String, buf: Int, sr: Int, rebuildEngine: () -> Boolean, emit: (String) -> Unit): Result {
        val prev = load(ctx)
        val wantOut = if (hasOut) out else prev.out
        val p = plan(wantOut, buf, sr, listedIds(ctx), openId(), lastOpenBuf, LiveEngine.sampleRate)
        save(ctx, Choice(wantOut, buf, sr))   // before the rebuild: an engine restart reads it back (applyToNative)
        wantedBackSent = false
        if (p.how == How.NONE) return Result(true, rebuilt = false, fellBack = p.fell && wantOut.isNotEmpty(), requested = if (p.fell) wantOut else "")
        try {
            LiveNative.nativeSetOutput(p.id, buf, if (p.how == How.ENGINE) sr else 0)
            lastOpenBuf = if (buf in 16..8192) buf else 0
            val ok: Boolean
            if (p.how == How.ENGINE) ok = rebuildEngine()
            else {
                ok = LiveEngine.reopenStream()
                if (ok) emit("{\"t\":\"device\",\"reason\":\"stream\",\"stopped\":true,\"sr\":" + LiveEngine.sampleRate + "}")
            }
            if (!ok) return Result(false, "the live engine did not restart: the output did not open")
        } catch (e: Throwable) { Log.i(TAG, "open: $e"); return Result(false, "the output did not open: $e") }
        val fellNative = state(true).optBoolean("fell", false)   // the device passed the list but AAudio would not open it
        val fell = (p.fell && wantOut.isNotEmpty()) || fellNative
        return Result(true, rebuilt = true, fellBack = fell, requested = if (fell) wantOut else "")
    }

    // ---- after hello: what the saved choice could not give (the desktop's devEvents) -------------------------------------------------------------------------------------------------
    fun afterStart(ctx: Context, emit: (String) -> Unit) {
        val fellNative = state(true).optBoolean("fell", false)
        if (startFell || fellNative) {
            startFell = false
            emit(JSONObject().put("t", "dev").put("kind", "lost").put("which", "out").put("id", load(ctx).out).put("fellBack", true).put("name", audioName(ctx)).toString())
        }
    }

    // ---- hot-plug (the desktop's devFallback): on the bridge worker after an AudioDeviceCallback ------------------------------------------------------------------------------------
    /** An open output that is gone from the list falls back to the system default: `dev lost out`, `device {stopped}`, the stream is rebuilt, `dev reopened {fellBack}`. The saved choice stays (the desktop's wantedOut_). Also says once when the wanted device is back. */
    fun devChanged(ctx: Context, emit: (String) -> Unit) {
        if (!LiveEngine.active) return
        val ids = listedIds(ctx)
        val st = state(true)
        if (st.optBoolean("fell", false)) {   // a stream reopen (the watchdog's) found the chosen device gone and played on the default: the page is told
            emit(JSONObject().put("t", "dev").put("kind", "lost").put("which", "out").put("id", idOf(st.optInt("from", 0))).put("fellBack", true).put("name", audioName(ctx)).toString())
            return
        }
        val id = st.optInt("id", 0)
        if (gone(id, ids)) {
            val name = audioName(ctx)
            emit(JSONObject().put("t", "dev").put("kind", "lost").put("which", "out").put("id", idOf(id)).put("name", name).toString())
            val c = load(ctx)
            LiveNative.nativeSetOutput(0, 0, 0); lastOpenBuf = 0   // the system default, the engine's rate; the saved choice stays
            emit("{\"t\":\"device\",\"reason\":\"stream\",\"stopped\":true}")
            if (LiveEngine.reopenStream()) {
                emit(JSONObject().put("t", "dev").put("kind", "reopened").put("which", "out").put("name", audioName(ctx)).put("sr", LiveEngine.sampleRate).put("buf", audioBuf()).put("fellBack", true).toString())
            }
            wantedBackSent = false
            Log.i(TAG, "output ${idOf(id)} went away (saved ${c.out}): the default plays")
            return
        }
        // the wanted output came back while another plays: said once, never switched (a switch would stop the music)
        val want = parseId(load(ctx).out) ?: 0
        val back = want != 0 && want != id && ids.contains(idOf(want))
        if (back && !wantedBackSent) { emit(JSONObject().put("t", "dev").put("kind", "changed").put("wantedBack", "out").put("id", load(ctx).out).toString()); wantedBackSent = true }
        if (!back) wantedBackSent = false
    }

    /** A new page session: forget what was said. */
    fun resetSession() { wantedBackSent = false }
}
