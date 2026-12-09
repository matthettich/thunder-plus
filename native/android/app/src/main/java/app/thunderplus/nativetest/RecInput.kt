package app.thunderplus.nativetest

import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.util.Base64
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * REC (c): the page's audio input on Android (REC-NATIVE.md 2 (c)): dev.list / dev.open (input only) / rec.arm / rec.start / rec.stop / take / take.free, answered with the desktop shell's reply shapes
 * (bridge_session.cpp devList / devOpen / recOp / takeFetch) so the page code runs unchanged. The capture is one process-wide tpd::InputCapture over an AAudio capture device (rec_jni.cpp).
 * Every call here runs on the live bridge's ONE worker thread (LiveBridge.execute), never the UI thread and never an audio thread. A reply body is returned for LiveBridge to send; events (take.chunk,
 * rec.done) go through [emit]. The `rec` meter events are the capture's own: LiveBridge's event pump drains them ([drainEvents]).
 */
object RecInput {
    private const val TAG = "ThunderRec"
    const val REQ_MIC = 2   // MainActivity's requestCode for the microphone (1 is the notification permission)
    private const val CHUNK_FRAMES = 262144   // as the desktop's take.chunk: 1 MiB of floats per piece
    private const val MAX_TAKE_CALL_BYTES = 64L shl 20

    @Volatile private var pending = false
    @Volatile private var askedAt = 0L
    @Volatile private var wantedIn = ""
    private var inCfgKey = ""   // sr / buf / id of the open input: the same request does not reopen it (the desktop's `same`)
    /** True while the capture is open: LiveBridge's pump drains its events only then. */
    @Volatile var active = false; private set

    /** MainActivity.onRequestPermissionsResult: the answer to our request (the page retries on its own). */
    fun onPermissionResult(requestCode: Int) { if (requestCode == REQ_MIC) pending = false }

    private fun granted(ctx: Context) = ctx.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED

    /** null: the microphone is allowed. Otherwise the refusal text, after asking for it when it is not already being asked (Activity.requestPermissions on the UI thread: nothing here waits for the answer). */
    private fun micRefusal(ctx: Context): String? {
        val now = System.currentTimeMillis()
        val a = MicPolicy.decide(granted(ctx), pending, askedAt, now)
        if (a == MicAsk.GO) return null
        if (a == MicAsk.ASK) {
            pending = true; askedAt = now
            val act = ctx as? Activity
            if (act != null) act.runOnUiThread { try { act.requestPermissions(arrayOf(android.Manifest.permission.RECORD_AUDIO), REQ_MIC) } catch (e: Exception) { pending = false; Log.i(TAG, "requestPermissions: $e") } }
            else pending = false
        }
        return MicPolicy.text(a)
    }

    private fun failBody(m: String) = JSONObject().put("ok", false).put("error", m).put("err", m)
    private fun parse(s: String): JSONObject = try { JSONObject(s) } catch (e: Exception) { JSONObject().put("ok", false).put("err", "bad answer from the input: $e") }

    // ---- what is open now (every dev reply carries it) --------------------------------------------------------------------------------------------------------------------------------
    private fun audioBody(): JSONObject {
        val sr = LiveEngine.sampleRate
        val outLat = (FlatJson.num(LiveNative.nativeStatus(), "outLat") ?: 0.0).toInt()
        val audio = JSONObject().put("open", LiveEngine.active).put("name", "Android output").put("id", "").put("sr", sr).put("buf", 0).put("latOut", outLat).put("latHw", 0).put("exclusive", false).put("shared", false)
        val info = parse(RecNative.nativeRecInfo())
        val input = if (info.optBoolean("open", false) && !info.optBoolean("lost", false)) {
            val i = info.optJSONObject("info") ?: JSONObject()
            JSONObject().put("open", true).put("name", i.optString("name")).put("id", i.optString("id")).put("channels", i.optInt("channels")).put("sr", i.optLong("sr")).put("buf", i.optInt("buf")).put("latIn", i.optInt("latIn"))
        } else JSONObject().put("open", false)
        return JSONObject().put("audio", audio).put("input", input)
    }
    private fun withAudio(o: JSONObject): JSONObject { val a = audioBody(); o.put("audio", a.get("audio")).put("input", a.get("input")); return o }

    // ---- dev.list --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
    fun devList(ctx: Context): JSONObject {
        val named = try { RecDevices.fromAudioManager(ctx) } catch (e: Exception) { Log.i(TAG, "AudioManager: $e"); emptyList() }
        val rows = RecDevices.list(try { JSONArray(RecNative.nativeRecDevices()) } catch (e: Exception) { JSONArray() }, named)
        return withAudio(JSONObject().put("ok", true).put("devices", rows).put("out", "").put("in", wantedIn))
    }

    // ---- dev.open (the input only; the output is the shell's own) ---------------------------------------------------------------------------------------------------------------
    /** An open input that goes away (or is replaced) while a take runs: the take is ended and kept (the page gets `rec.done` with the partial take), then the input closes. */
    private fun closeKeepTake(why: String, emit: (String) -> Unit) {
        val info = parse(RecNative.nativeRecInfo())
        if (info.optBoolean("recording", false)) {
            val r = parse(RecNative.nativeRecStop())
            if (r.optBoolean("ok", false)) emit(JSONObject().put("t", "rec.done").put("take", r.optInt("take")).put("partial", true).put("why", why).put("frames", r.optLong("frames")).put("sr", r.optLong("sr")).put("nch", r.optInt("nch")).toString())
        }
        RecNative.nativeRecClose(); active = false; inCfgKey = ""
    }

    fun devOpen(ctx: Context, c: BridgeTranslator.LiveCall.DevOpen, emit: (String) -> Unit, err: (String, String) -> Unit): JSONObject {
        var inErr = ""
        if (c.hasIn) {
            wantedIn = c.inId
            if (c.inId.isEmpty()) closeKeepTake("the input was closed", emit)
            else {
                val sr = LiveEngine.sampleRate   // the input runs at the engine's rate (the page lines takes up with the song by frames); miniaudio converts
                val key = "${c.inId}|$sr|${c.buf}"
                val open = parse(RecNative.nativeRecInfo()).let { it.optBoolean("open", false) && !it.optBoolean("lost", false) }
                if (!(open && key == inCfgKey)) {
                    val refusal = micRefusal(ctx)
                    if (refusal != null) { closeKeepTake("the input changed", emit); inErr = refusal }
                    else if (RecDevices.parseId(c.inId) == null) { closeKeepTake("the input changed", emit); inErr = "not a device id: ${c.inId}" }
                    else {
                        closeKeepTake("the input changed", emit)
                        val r = parse(RecNative.nativeRecOpen(c.inId, sr, c.buf))
                        if (r.optBoolean("ok", false)) { inCfgKey = key; active = true } else inErr = r.optString("err", "the input did not open")
                    }
                    if (inErr.isNotEmpty()) err("dev.open", "the input did not open: $inErr")
                }
            }
        }
        val body = withAudio(JSONObject().put("ok", true).put("rebuilt", false).put("fellBack", false).put("requested", "")
            .put("exclusive", false).put("shared", c.exclusive))
        if (c.exclusive) body.put("why", "exclusive mode is not available on Android")
        if (inErr.isNotEmpty()) body.put("inError", inErr)
        return body
    }

    // ---- rec.arm / rec.start / rec.stop ------------------------------------------------------------------------------------------------------------------------------------------
    fun recArm(ctx: Context, c: BridgeTranslator.LiveCall.RecArm): JSONObject {
        if (!parse(RecNative.nativeRecInfo()).optBoolean("open", false)) {   // not open, so the input has not been allowed yet either: ask now, refuse with the text when it is not
            val refusal = micRefusal(ctx)
            if (refusal != null) return failBody(refusal)
        }
        val r = parse(RecNative.nativeRecArm(c.ins))
        if (!r.optBoolean("ok", false)) return failBody(r.optString("err", "rec.arm failed"))
        val i = r.optJSONObject("info") ?: JSONObject()
        return JSONObject().put("ok", true).put("nch", c.ins.size).put("inputs", i.optInt("channels")).put("sr", i.optLong("sr")).put("latIn", i.optInt("latIn"))
    }

    fun recStart(): JSONObject {
        val info = parse(RecNative.nativeRecInfo())
        if (info.optBoolean("open", false) && info.optBoolean("lost", false)) return failBody("the input stopped (unplugged?): open it again")
        val r = parse(RecNative.nativeRecStart())
        return if (r.optBoolean("ok", false)) JSONObject().put("ok", true).put("hostNs", r.optLong("hostNs")) else failBody(r.optString("err", "rec.start failed"))
    }

    fun recStop(): JSONObject {
        val r = parse(RecNative.nativeRecStop())
        if (!r.optBoolean("ok", false)) return failBody(r.optString("err", "rec.stop failed"))
        return r   // {ok:true, take, frames, sr, nch, hostNs0, latencyFrames, gaps, full, dropped}: the desktop's rec.stop reply
    }

    // ---- take / take.free ------------------------------------------------------------------------------------------------------------------------------------------------------------
    /** `take {take, ch?, off?, n?}`: chunks of base64 float32 as `take.chunk` events {rid, c, off, b}, then the reply {ok, sr, nch, frames, hostNs0, latencyFrames}. At most 64 MiB per call. As the desktop's takeFetch. */
    fun take(c: BridgeTranslator.LiveCall.Take, emit: (String) -> Unit): JSONObject {
        val m = parse(RecNative.nativeTakeMeta(c.take))
        if (!m.optBoolean("ok", false)) return failBody("no take with id ${c.take}")
        val nch = m.optInt("nch"); val total = m.optLong("frames")
        val c0 = if (c.ch >= 0) c.ch else 0; val c1 = if (c.ch >= 0) c.ch + 1 else nch
        if (c0 >= nch) return failBody("take: the take has $nch channels")
        val off = if (c.off < 0) 0L else c.off
        if (off > total) return failBody("take: off is past the end")
        val n = if (c.n < 0 || c.n > total - off) total - off else c.n   // R3: not `off + c.n > total` (a huge n overflows)
        if ((c1 - c0).toLong() * n * 4 > MAX_TAKE_CALL_BYTES) return failBody("take: at most 64 MiB per call: ask one channel (ch) or a range (off, n)")
        for (ch in c0 until c1) {
            var o = 0L
            while (o < n) {
                val k = minOf(CHUNK_FRAMES.toLong(), n - o).toInt()
                val f = RecNative.nativeTakeData(c.take, ch, off + o, k) ?: return failBody("take: the take is gone")
                val bb = ByteBuffer.allocate(k * 4).order(ByteOrder.LITTLE_ENDIAN); bb.asFloatBuffer().put(f, 0, k)
                emit(JSONObject().put("t", "take.chunk").put("rid", c.id).put("c", ch - c0).put("off", o).put("b", Base64.encodeToString(bb.array(), Base64.NO_WRAP)).toString())
                o += k
            }
        }
        return JSONObject().put("ok", true).put("sr", m.optLong("sr")).put("nch", c1 - c0).put("frames", n).put("hostNs0", m.optLong("hostNs0")).put("latencyFrames", m.optInt("latencyFrames"))
    }

    fun takeFree(take: Int) { RecNative.nativeTakeFree(take) }

    // ---- the event pump and the session ends ----------------------------------------------------------------------------------------------------------------------------------
    /** The capture's `rec` meter events since the last call, one JSON object per line ("" when none or not open). */
    fun drainEvents(): String = if (active) RecNative.nativeRecDrainEvents() else ""

    /** A new page session (hello) or the service going down: the page re-sends dev.open itself, so nothing stays open for a page that is gone. */
    fun closeAll() {
        try { RecNative.nativeRecClose() } catch (e: Throwable) { Log.i(TAG, "close: $e") }
        active = false; inCfgKey = ""; wantedIn = ""
    }
}
