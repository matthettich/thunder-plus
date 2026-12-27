package app.thunderplus.nativetest

import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject

// RULE: a new bridge message is added to both shells (this file and desktop/shared/bridge_translator.cpp) or marked in the message-support table, docs/port/CORE-BRIDGE.md section 9.
// N2 H1b: the PURE translation of the page's CORE-BRIDGE v1 messages (docs/port/CORE-BRIDGE.md section 3) into thunder_live_* calls. No android.* import: LiveBridgeTest runs it on the JVM.
// THE SHELL'S READING OF THE CONTRACT (where CORE-BRIDGE gives only a message name and a field list; the page-client designer (docs/port/N2-PAGE-CLIENT.md) and this file must agree):
//   * `at` (any command): a HOST frame (a number), absent or null = NOW (-1). `play.at` is play's t0.
//   * song.load {S, vars, rev}   -> the raw message goes to the core (the S text is cut out of it unparsed): thunder_live_song_publish.
//   * kit.load {kit, rev}        -> raw message to the core: the pads it can render are rendered and published; the answer event `kit` lists the `empty` slots the page must put.
//   * song.patch, kit.patch      -> NOT supported by the live host (ruling D3: whole text only): err event, the page sends song.load / kit.load.
//   * play {mode:'song'|'sect'|'phrase'|0|1|2, row, track?, sect?, phrase?, loop?:{y0,y1}, seed?, pdc?:0|1|2 (default 1), only?:[tracks], at?} -> thunder_live_play.
//   * stop {at?}, hold {at?}, loop {has?, y0, y1, at?}, bpm {bpm|v, at?}, lead {s|v, at?}, perf {what, i, v, at?} -> thunder_live_stop / hold / loop / bpm / lead / perf.
//   * mix.set {tr: 0..31 | 'm', k: 'vol'|'trim'|'pan'|'mute'|'solo'|'out', v, ramp?, at?} -> thunder_live_mix_set (tr 'm' = 32). k 'send' has no live call: err event.
//   * CORE-BRIDGE section 7 (the lead's additions, 24 Nov): fx.plan {tr, slots, bpm} -> thunder_live_fx_plan then fx_commit at NOW; fx.set {tr, slot, p:[12 numbers], at?} -> thunder_live_fx_param (G5a: the vector form;
//     the old single-parameter form {tr, slot, p:n, v} is refused with a message); fx.commit {tr, at?} and fx.param (the same as fx.set with a vector) are kept; master.config {mst, safety?} -> master_config (G5b);
//     chain.edit {ops, at?} (G5c); pdc.set {mode} (G8); lowlat.set {on} (low latency, live pads); pads.commit {n} -> pads_publish (G3); pad.chop {pad, loopSecs, slices:[frames], n?} -> pad_chop + pad_hits (G4); engine.reset {} (G13);
//     song.load may be an ask: reply {ok, rev, reasons, warn} from SongFit (G14).
//   * chain.edit {ops: [..], at?} -> thunder_live_chain_edit (needs the chains host).
//   * waves.edit {ed: {op, ...}, doc?: {modules, cables, ...}} -> thunder_live_waves_edit (n1/waves-live-edits: the waves screen's edit heard while playing; doc, the patch after the edit, is needed for a structural op).
//   * meters.want {rate} -> thunder_live_meters_want (rate 0: off; > 30 is clamped to 30).
//   * M4: meters.want {rate, fx:[tracks], dyn:[tracks], chains?, master?, trim?} (any of fx / dyn / chains / master / trim / notes present) -> thunder_live_meters_set, a REPLACEMENT state: rate_hz as above, ONE fx_tracks mask (the union of the
//     fx and dyn lists: tracks 0..31, 32 or "m" = the master's effects), kinds FXLVL (1) if `fx` is non-empty, FXDYN (2) if `dyn` is non-empty. The page sends one track per list. A track outside 0..32 refuses the message.
//     N1: `notes:true` -> kind NOTES (16: the NOTES records for the page's pad flashes; no mask; false / null: off; any other type refuses the message).
//     M3: `chains:[tracks]` (0..31; 32 / "m" refuse the message) -> kind CHLVL (4) if non-empty and its OWN mask (chains_tracks: the chains screen's track need not be the FX bar's); a bare `chains:true` / `false` (the page's
//     M5 first half sends a boolean) names no track: ignored. M2: `master:true` -> kind MASTERM (8) (the mastering processor's meters; no mask: the master is one; `false` / null: off; any other type refuses the message). trim is read and ignored until M7. The core has no cap on watched tracks (METERS-DESIGN 5a ruling 3), so the shell adds none.
//   * M4 (PP): fx.values {tr, slot, kind:'pump'|'mod', v:[numbers], at?} -> thunder_live_fx_values (the whole value list of a pump or a modular slot, instant). With an id (an ask, PC6) the reply is {ok:true} / {ok:false, busy:true} / {ok:false, error}; without one a refusal is an err event.
//   * put (header + ArrayBuffer messages, see PutStore) then buf.use {id, pad, layer, kind:'pad'|'var', ii, vk: 'm3' | 'g1' (kind letter + number: the page's key, G4)} -> thunder_live_pad_take / thunder_live_var_set; pads become audible at pads.commit (no automatic publish). buf.free {id}.
//     kinds 'sample', 'ir', 'wt', 'sf': err event (they are inputs of the core's pad render, which the page does not ask for here; 'sf' is E_UNSUPPORTED).
//   * hello (ask) {live:true} -> the live engine starts (if it did not) and the reply carries caps; without `live` the N0 test core answers as before (Bridge.kt).
//   * REC (c) (REC-NATIVE.md 2 (c)): dev.list, dev.open (the input `in` and, n1/android-devices, the output `out`: "" / missing = the system default / unchanged), rec.arm {ins}, rec.start, rec.stop, take {take, ch?, off?, n?}, take.free {take}
//     -> RecInput.kt (the AAudio input, rec_jni.cpp). Arguments are checked as the desktop's bridge_translator.cpp does.
//   * n1/note-on-bridge: note.on {track, pad, note?, vel?, pan?, col?, flags?, at?} and note.off {track, cols?, at?} -> thunder_live_note_on / note_off (docs/port/NOTE-ON-BRIDGE.md; no reply, a refusal is an err event).
//   * N3: dry.live {pad, voice?, waves?, bpm?} -> thunder_live_dry_pad_live / _clear (voice absent: clear; pad -1: all); always answered by one `dry.live` {pad, rc, pads} event.
//   * N4: player.open / data / close / play / stop -> thunder_live_player_* (NOTE-ON-BRIDGE.md "The buffer player"); a bad open / data / play is a call with `bad` set, so it is still answered by its own event.
//   * N5: font.open / data / close -> OwnFonts (own_fonts.h; docs/port/OWN-FONTS.md): a bad open / data is a call with `bad` set, answered by its own `font` event; fit {} -> the `fit` event again.
//   * n1/native-render: render.start (ask) {rid, what, stems?, names?, bits, norm, tail, pdc, sr, name} and render.cancel {rid?} -> LiveBridge.renderStart / nativeRenderStart (the export on the core; CORE-BRIDGE 7.4).
//   * not on the live host (live.h NOT IN THIS API / later stages): link.set, song.patch, kit.patch: an err event (`ask`: an error reply).
object BridgeTranslator {
    const val NOW = -1L
    const val MK_FXLVL = 1
    const val MK_FXDYN = 2
    const val MK_CHLVL = 4
    const val MK_MASTERM = 8
    const val MK_NOTES = 16
    const val FXV_PUMP = 1
    const val FXV_MOD = 2
    /** The most values one fx.values may carry (a pump plugin's parameter list or a module's controls: far below this; the core checks the exact count). */
    const val FXV_MAX = 512   // a pump slot carries up to 280 (live_host.h); the core checks the exact planned count

    sealed class LiveCall {
        class SongLoad(val raw: ByteArray) : LiveCall()
        class KitLoad(val raw: ByteArray) : LiveCall()
        class PadSet(val raw: ByteArray) : LiveCall()   // pad.set {slot, voice, rev}: one pad's voice (hello caps.padSet); passed whole like kit.load
        data class Play(val mode: Int, val row: Int, val track: Int, val sect: Int, val phrase: Int, val hasLoop: Int, val y0: Int, val y1: Int, val t0: Long,
                        val hasSeed: Int, val seed: Int, val pdc: Int, val onlyBits: Long, val hasOnly: Int, val countIn: Int = 0) : LiveCall()   // countIn: play's `ci` (REC-NATIVE)
        data class Stop(val at: Long) : LiveCall()
        data class Hold(val at: Long) : LiveCall()
        data class Bpm(val bpm: Double, val at: Long) : LiveCall()
        data class Loop(val has: Int, val y0: Int, val y1: Int, val at: Long) : LiveCall()
        data class Lead(val seconds: Double, val at: Long) : LiveCall()
        data class Perf(val what: Int, val index: Int, val v: Double, val at: Long) : LiveCall()
        data class MixSet(val track: Int, val key: Int, val value: Double, val ramp: Double, val at: Long) : LiveCall()
        class FxPlan(val track: Int, val slotsJson: ByteArray, val bpm: Double) : LiveCall()
        data class FxCommit(val track: Int, val at: Long) : LiveCall()
        class FxParam(val track: Int, val slot: Int, val p: DoubleArray, val at: Long) : LiveCall()
        class MasterConfig(val mstJson: ByteArray, val safety: Int) : LiveCall()
        class ChainEdit(val opsJson: ByteArray, val at: Long) : LiveCall()
        /** n1/waves-live-edits: [edJson] the waves screen's op object, [docJson] the patch after it (null: none). */
        class WavesEdit(val edJson: ByteArray, val docJson: ByteArray?) : LiveCall()
        data class MetersWant(val hz: Double) : LiveCall()
        /** M4: meters.want with effect lists. [kinds]: THUNDER_LIVE_MK_* bits ([MK_FXLVL], [MK_FXDYN], M3 [MK_CHLVL], M2 [MK_MASTERM], N1 [MK_NOTES]); [fxTracks]: bit t (0..31), bit 32 the master's. M3: [chainsTracks]: bit t (0..31) a track's chains in / out peaks (used with [MK_CHLVL]). */
        data class MetersSet(val hz: Double, val kinds: Int, val fxTracks: Long, val chainsTracks: Long = 0L) : LiveCall()
        /** M4 (PP): [kind] 1 = pump, 2 = mod (THUNDER_LIVE_FXV_*). */
        class FxValues(val track: Int, val slot: Int, val kind: Int, val v: DoubleArray, val at: Long, val id: Int = -1) : LiveCall() {
            override fun equals(other: Any?) = other is FxValues && track == other.track && slot == other.slot && kind == other.kind && v.contentEquals(other.v) && at == other.at && id == other.id
            override fun hashCode() = (((track * 31 + slot) * 31 + kind) * 31 + v.contentHashCode()) * 31 + at.hashCode()
        }
        /** ML (docs/port/MASTER-LEARN-NATIVE.md): a pump window's hold ([kind] 0..3; MASTER LEARN is kind 3, a = 1 start / 2 finish / 3 cancel) and its watching ([back] 0..32768 samples, [mask] the feeds 0..15). [type]: the page's slot type ("pmaster"). */
        data class FxHold(val track: Int, val slot: Int, val type: String, val kind: Int, val a: Double, val b: Double, val c: Double, val d: Double) : LiveCall()
        data class FxTelOn(val track: Int, val slot: Int, val type: String, val back: Int, val mask: Int) : LiveCall()
        data class FxTelOff(val track: Int, val slot: Int) : LiveCall()
        /** n1/chains-readouts (docs/port/CHAINS-TELEMETRY.md): chains.tel {on, track?, rate?}; [track] -1 watches every node. */
        data class ChainsTel(val on: Int, val track: Int, val rate: Double) : LiveCall()
        data class PadsCommit(val n: Int) : LiveCall()
        class PadChop(val pad: Int, val loopSecs: Double, val nSlices: Int, val slices: DoubleArray) : LiveCall()
        data class PdcSet(val mode: Int) : LiveCall()
        data class LowLat(val on: Int) : LiveCall()
        data class IdleFade(val s: Int) : LiveCall()   // FADE OUT WHEN IDLE (seconds, 0 off; sent again as the page's input ping)
        /** NC: the core-rendered metronome click. [on] 0 / 1, [level] 0..1 (the page's CLICK LEVEL / 100), [every] the accent period in beats (0: none). */
        data class Metro(val on: Int, val level: Double, val every: Int) : LiveCall()
        object EngineReset : LiveCall()
        data class BufUse(val id: Int, val pad: Int, val layer: Int, val kind: String, val ii: Int, val vk: Int, val num: Int, val frames: Int = -1) : LiveCall()
        data class BufFree(val id: Int) : LiveCall()
        data class Hello(val id: Int, val live: Boolean) : LiveCall()
        /** REC (c): dev.list (an ask). */
        data class DevList(val id: Int) : LiveCall()
        /** REC (c) + n1/android-devices: dev.open. [hasIn]: the message named an input (`in`, "" = close it); [hasOut]: it named an output (`out`, "" = the system default; a message without one leaves the output as it is); [sr] 0 = the device's own, else 8000..384000; [buf] 0 or 16..8192; [exclusive] is read and answered `shared` (Android has no exclusive mode). */
        data class DevOpen(val id: Int, val hasIn: Boolean, val inId: String, val sr: Int, val buf: Int, val exclusive: Boolean, val hasOut: Boolean = false, val outId: String = "") : LiveCall()
        /** REC (c): rec.arm {ins: [0-based channels]}. */
        class RecArm(val id: Int, val ins: IntArray) : LiveCall()
        data class RecStart(val id: Int) : LiveCall()
        data class RecStop(val id: Int) : LiveCall()
        /** REC (c): take {take, ch?, off?, n?}: -1 = not given (all channels / from 0 / to the end), as the desktop. */
        data class Take(val id: Int, val take: Int, val ch: Int, val off: Long, val n: Long) : LiveCall()
        data class TakeFree(val take: Int) : LiveCall()
        /** H2: midi.cfg {outs:[id x4], clockOut:[bool x4], gearDelay:[ms x4], clockIn}: the four letters (A..D), their clock boxes and Gear delays (-50..200 ms, whole ms). clockIn is read and ignored (clock follow is a fallback condition). */
        data class MidiCfg(val outs: List<String>, val clockOut: List<Boolean>, val gear: List<Double>, val clockIn: Boolean) : LiveCall()
        /** The page's live transpose (`lxp.st`, semitones; 0 is off): LiveBridge gives it to the engine (thunder_live_lxp, live.h THUNDER_LIVE_CAP_LXP: KEY FOLLOW instruments move from the next booked note) and to the SongFit flag (no `lxp` reason with the cap). */
        data class Lxp(val st: Int) : LiveCall()
        /** n1/clock-follow: `clock.follow {on}` (default off): the core follows the external MIDI clock and the MIDI reader stops sending clock bytes to the page. Only a page that lets the native engine play the song sends it. */
        data class ClockFollow(val on: Boolean) : LiveCall()
        /** n1/note-on-bridge (docs/port/NOTE-ON-BRIDGE.md): a hand-played note through the core (thunder_live_note_on). pan 0..255 (the centre, -1 on the wire, is already 128), col -1 none / 0..7, flags bit 0 poly, bit 1 reverse. */
        data class NoteOn(val track: Int, val pad: Int, val note: Double, val vel: Double, val pan: Int, val col: Int, val flags: Int, val at: Long, val x: List<Double>? = null) : LiveCall()   // x (n1/note-on-chop): the shape, [NX] layout; null = none (thunder_live_note_on)
        /** n1/note-on-bridge: thunder_live_note_off; [cols] a mask (bit n = column n), 0 = every voice of the track. */
        data class NoteOff(val track: Int, val cols: Int, val at: Long) : LiveCall()
        /** N1 (hello caps.noteDry, caps2 bit 6): note.on with track -1, a hand-played note with no track (thunder_live_note_on_dry). pan as [NoteOn]; flags 1 poly (N3), 2 reverse, 4 no limiter, 8 tie, 16 the pad's SoundFont (N5); from -1 = none; x as [NoteOn.x]. */
        data class NoteOnDry(val voice: Int, val pad: Int, val note: Double, val vel: Double, val pan: Int, val flags: Int, val from: Double, val glide: Double, val release: Double, val at: Long, val x: List<Double>? = null) : LiveCall()
        /** N1: note.off with track -1 (thunder_live_note_off_dry): [voices] a mask (bit = voice, 0..4294967295), [cut] in 4 ms. */
        data class NoteOffDry(val voices: Long, val cut: Boolean, val at: Long) : LiveCall()
        /** N3 (hello caps.dryLive, caps2 bit 7): dry.live: a live engine for a pad's dry notes. voiceJson null = clear (pad -1: every pad); wavesJson the kit's waves patch or null. */
        class DryLive(val pad: Int, val voiceJson: ByteArray?, val wavesJson: ByteArray?, val bpm: Double) : LiveCall()
        /** N4 (hello caps.player, caps2 bit 8): the buffer player. [bad]: a field was missing or out of range; LiveBridge still answers (rc -1), echoing what could be read. */
        data class PlayerOpen(val clip: Int, val key: Long, val ch: Int, val frames: Long, val sr: Double, val bad: Boolean = false) : LiveCall()
        /** N4: player.data's header; the bytes are the next ArrayBuffer. */
        data class PlayerData(val clip: Int, val key: Long, val off: Long, val n: Long, val bad: Boolean = false) : LiveCall()
        data class PlayerClose(val clip: Int) : LiveCall()
        data class PlayerPlay(val voice: Int, val clip: Int, val tag: Long, val from: Long, val to: Long, val pos: Long, val rate: Double, val gain: Double, val flags: Int, val at: Long, val bad: Boolean = false) : LiveCall()
        data class PlayerStop(val voices: Int, val fade: Double, val at: Long) : LiveCall()
        /** N5 (hello caps.fonts, caps2 bit 9): the owner's own fonts. [n] the file's bytes, [pcm] what it decodes to (0: not known). [bad]: a field was missing or out of range; LiveBridge still answers (rc -1). */
        data class FontOpen(val key: Long, val name: String, val n: Long, val pcm: Long, val bad: Boolean = false) : LiveCall()
        /** N5: font.data's header; the bytes are the next ArrayBuffer. */
        data class FontData(val key: Long, val off: Long, val n: Long, val bad: Boolean = false) : LiveCall()
        data class FontClose(val key: Long) : LiveCall()
        /** N5: `fit {}`: the shell emits its `fit` event again (a font arrived). */
        object Fit : LiveCall()
        /** n1/live-pad-note-on (hello caps.livePad, caps2 bit 1): `live.ready {}`: the engine sends its `live.ready` event (the live-engine pads a note.on plays, per track) at once, even if nothing changed. */
        object LiveReady : LiveCall()
        /** n1/native-render (CORE-BRIDGE 7.4): render.start, an ask. [raw] the whole message (the native side reads and checks every field: render_job.cpp renderSpecFromJson); [name] the file's name for the save
         *  dialog; [stems] what:'stems' (a zip). The shell picks where the file goes (the app's cache), then hands it to the save dialog. */
        data class RenderStart(val id: Int, val rid: Long, val stems: Boolean, val name: String, val raw: ByteArray) : LiveCall()
        /** render.cancel {rid?}: -1 = whatever runs. */
        data class RenderCancel(val id: Int, val rid: Long) : LiveCall()
        /** n1/spectrum-tap: `scope.want {on, hz?, frames?}` (a REPLACEMENT state): the master's sample tap, answered with `scope` events (docs/port/SCOPE-TAP.md). [hz] 0 (default 20) .. 30, [frames] 0 (default 2048) or 128 .. 8192. */
        data class ScopeWant(val on: Boolean, val hz: Double, val frames: Int, val tr: Int = -1) : LiveCall()   // tr (n1/track-analysers): -1 the master tap, 0..31 a track's tap (frames then 0 or 128 .. 4096)
    }

    sealed class Translation {
        class Call(val call: LiveCall) : Translation()
        /** An error event for the page (`err {where, msg, fatal:false}`); [replyId] >= 0: the message was an `ask`, so an error reply carries it too. */
        data class Refused(val where: String, val msg: String, val replyId: Int = -1) : Translation()
        /** Nothing to do (a message of the N0 path, or one the page sends that the shell does not know). */
        data class Ignored(val type: String) : Translation()
    }

    private val MIX_KEYS = mapOf("vol" to 0, "trim" to 1, "pan" to 2, "mute" to 3, "solo" to 4, "out" to 6)
    private val UNSUPPORTED = mapOf(
        "song.patch" to "the live host takes the whole song: send song.load",
        "kit.patch" to "the live host takes the whole kit: send kit.load",
        "link.set" to "Link is not on the live host")   // (render.start / render.cancel: n1/native-render, below)

    /** The engines the core's pad renderer has (xeng.h and the layer stack; GUESS: kept by hand, a mismatch costs a fit reason, never a wrong sound) and the effect families (GUESS).
     *  The optional drum module's engines are listed only when the build has it (LiveNative.nativeHasLxr: thunder_lxr_api() != null), so the page never counts on renders the core cannot make (verify-n2 F13). */
    private val CORE_ENGINES = listOf("layers", "tone", "modal", "swarm", "drift", "piano", "ep", "organ", "breath", "strings", "fmdrum", "wind", "phase", "partials", "skin", "chip", "table", "vector", "scanned", "resynth", "bytebeat", "acid", "mach", "blip", "bass", "vox")
    private val VK_RE = Regex("^([gm])([0-9]{1,3})$")
    private val LXR_ENGINES = listOf("lxdrum", "lxsnare", "lxcym", "lxhat")
    fun engineList(hasLxr: Boolean): List<String> = if (hasLxr) CORE_ENGINES + LXR_ENGINES else CORE_ENGINES

    /** The message's type without parsing the whole text (a song.load is a megabyte): the "t" member near the front, which JSON.stringify of {t: ..} writes first. */
    private val TYPE_RE = Regex("\"t\"\\s*:\\s*\"([^\"]*)\"")   // P3-1: compiled once
    private val ID_RE = Regex("\"id\"\\s*:\\s*(\\d{1,9})\\b")
    /** The request id of a page message (for a refusal's reply), or null. Looks at the first 256 chars only. */
    fun idOf(raw: String): Int? = ID_RE.find(raw.take(256))?.groupValues?.get(1)?.toIntOrNull()
    fun typeOf(raw: String): String? = TYPE_RE.find(raw.take(256))?.groupValues?.get(1)

    /** The reply body to an fx.values ASK (PC6): {ok:true}; {ok:false, busy:true, error:'busy'} for E_BUSY (-8); {ok:false, error:'rc N ...'} for anything else. */
    fun fxValuesReply(rc: Int): JSONObject = when (rc) {
        0 -> JSONObject().put("ok", true)
        -8 -> JSONObject().put("ok", false).put("busy", true).put("error", "busy")
        else -> JSONObject().put("ok", false).put("error", "rc $rc" + when (rc) { -1 -> " (refused: not a hosted slot of that kind, a wrong value count, or a value the core keeps in the song)"; -2 -> " (not allowed now)"; -9 -> " (not supported by this build)"; else -> "" })
    }

    /** n1/note-on-chop: the length of [LiveCall.NoteOn.x]: [has, ofs, ofsSec, durSec, rel, stMode, stBpm, stBeats, stGrain, stSx, stGs, stRp, stX, stPt] (live_jni.cpp nativeNoteOnX reads it in this order; has: live.h THUNDER_LIVE_NX_* bits). */
    const val NX_LEN = 14
    private fun at(j: JSONObject): Long = if (j.has("at") && !j.isNull("at")) j.optDouble("at", -1.0).toLong() else NOW
    private fun num(j: JSONObject, vararg keys: String): Double? { for (k in keys) if (j.has(k) && !j.isNull(k)) { val v = j.optDouble(k, Double.NaN); if (!v.isNaN()) return v } ; return null }
    private fun intOf(j: JSONObject, k: String): Int? = if (j.has(k) && !j.isNull(k)) (j.opt(k) as? Number)?.toDouble()?.toInt() else null   // Double.toInt() saturates and maps NaN to 0, as the desktop's toInt
    /** N4: a whole number in [lo]..[hi], or null. */
    private fun whole(j: JSONObject, k: String, lo: Long, hi: Long): Long? { val d = (j.opt(k) as? Number)?.toDouble() ?: return null; return if (d >= lo.toDouble() && d <= hi.toDouble() && d == Math.floor(d)) d.toLong() else null }
    /** N4: absent or null: [def]; else a number in [lo]..[hi], or null. */
    private fun opt(j: JSONObject, k: String, lo: Double, hi: Double, def: Double): Double? { if (!j.has(k) || j.isNull(k)) return def; val d = (j.opt(k) as? Number)?.toDouble() ?: return null; return if (d >= lo && d <= hi) d else null }
    /** N4: what a bad message's answer echoes. */
    private fun echo(j: JSONObject, k: String, def: Long): Long = (j.opt(k) as? Number)?.toDouble()?.toLong() ?: def
    private const val PLAYER_FRAMES = 67108864L
    private const val FONT_BYTES = 1073741824L

    private fun track(v: Any?): Int? = when (v) { is Number -> v.toInt().takeIf { it in 0..32 }; is String -> if (v == "m") 32 else null; else -> null }

    fun translate(raw: String): Translation {
        val t = typeOf(raw) ?: return Translation.Ignored("")
        // the two big messages are passed whole
        if (t == "song.load") return Translation.Call(LiveCall.SongLoad(raw.toByteArray(Charsets.UTF_8)))
        if (t == "kit.load") return Translation.Call(LiveCall.KitLoad(raw.toByteArray(Charsets.UTF_8)))
        if (t == "pad.set") return Translation.Call(LiveCall.PadSet(raw.toByteArray(Charsets.UTF_8)))
        val j = try { JSONObject(raw) } catch (e: JSONException) { return Translation.Refused(t, "the message is not JSON") }
        // buf.use / buf.free carry the BUFFER's id in `id` and are sends: a refusal is an err event, never a reply (a reply with the buffer id could settle an unrelated ask; CORE-BRIDGE 9.4 item 3)
        val id = if (t == "buf.use" || t == "buf.free") -1 else if (j.has("id")) j.optInt("id", -1) else -1
        UNSUPPORTED[t]?.let { return Translation.Refused(t, it, id) }
        fun refuse(msg: String) = Translation.Refused(t, msg, id)
        fun call(c: LiveCall) = Translation.Call(c)
        return when (t) {
            "hello" -> call(LiveCall.Hello(id, j.optBoolean("live", false)))
            "play" -> {
                val mode = when (val m = j.opt("mode")) { is Number -> m.toInt(); "sect" -> 1; "phrase" -> 2; null, "song" -> 0; else -> return refuse("unknown play mode $m") }
                if (mode !in 0..2) return refuse("play mode out of range")
                val loop = j.optJSONObject("loop")
                var only = 0L; var hasOnly = 0
                j.optJSONArray("only")?.let { a -> hasOnly = 1; for (i in 0 until a.length()) { val tr = a.optInt(i, -1); if (tr in 0..31) only = only or (1L shl tr) } }
                val pdc = j.optInt("pdc", 1)
                if (pdc !in 0..2) return refuse("pdc must be 0, 1 or 2")
                val ci = j.optInt("ci", 0)   // REC-NATIVE: the COUNT-IN in beats (live.h play_opts.count_in)
                if (ci !in 0..8) return refuse("ci (count-in beats) must be 0..8")
                call(LiveCall.Play(mode, j.optInt("row", 0), j.optInt("track", 0), j.optInt("sect", -1), j.optInt("phrase", -1),
                    if (loop != null) 1 else 0, loop?.optInt("y0", 0) ?: 0, loop?.optInt("y1", 0) ?: 0, at(j),
                    if (j.has("seed") && !j.isNull("seed")) 1 else 0, j.optLong("seed", 0).toInt(), pdc, only, hasOnly, ci))
            }
            "dev.list" -> call(LiveCall.DevList(id))
            "dev.open" -> {   // REC (c) + n1/android-devices: the input and the output; the checks are the desktop's (bridge_translator.cpp dev.open, audio_devices.cpp validateDevOpen)
                val o = j.opt("out"); val inV = j.opt("in")
                val hasOut = j.has("out") && !j.isNull("out")
                if (hasOut && o !is String) return refuse("dev.open: out must be a device id string (\"\" = the system default)")
                if (j.has("in") && !j.isNull("in") && inV !is String) return refuse("dev.open: in must be a device id string")
                val srV = j.opt("sr"); val bufV = j.opt("buf")
                if ((j.has("sr") && !j.isNull("sr") && srV !is Number) || (j.has("buf") && !j.isNull("buf") && bufV !is Number)) return refuse("dev.open: sr and buf must be numbers")
                val exV = j.opt("exclusive")
                if (j.has("exclusive") && !j.isNull("exclusive") && exV !is Boolean) return refuse("dev.open: exclusive must be true or false")
                val sr = (srV as? Number)?.toDouble()?.toInt() ?: 0
                val buf = (bufV as? Number)?.toDouble()?.toInt() ?: 0
                if (sr != 0 && (sr < 8000 || sr > 384000)) return refuse("dev.open: sr must be 0 (the device's own) or 8000..384000")
                if (buf != 0 && (buf < 16 || buf > 8192)) return refuse("dev.open: buf must be 0 (leave the device as it is) or 16..8192 frames")
                if (((o as? String)?.length ?: 0) > 512 || ((inV as? String)?.length ?: 0) > 512) return refuse("dev.open: an id is too long")
                call(LiveCall.DevOpen(id, inV is String, (inV as? String) ?: "", sr, buf, exV == true, hasOut, (o as? String) ?: ""))
            }
            "rec.arm" -> {
                val ins = j.optJSONArray("ins")
                if (ins == null || ins.length() == 0) return refuse("rec.arm: ins must list the input channels (0-based)")
                val chs = IntArray(ins.length()) { val e = ins.opt(it); if (e !is Number) return refuse("rec.arm: a channel is not a number"); e.toDouble().toInt() }
                call(LiveCall.RecArm(id, chs))
            }
            "rec.start" -> call(LiveCall.RecStart(id))
            "rec.stop" -> call(LiveCall.RecStop(id))
            "take", "take.free" -> {
                val tk = intOf(j, "take") ?: intOf(j, "tid") ?: -1
                if (t == "take.free") return call(LiveCall.TakeFree(tk))
                if (tk < 0) return refuse("take: needs the take id as `take`")
                call(LiveCall.Take(id, tk, intOf(j, "ch") ?: -1, if (j.has("off")) (num(j, "off") ?: 0.0).toLong() else -1L, if (j.has("n")) (num(j, "n") ?: 0.0).toLong() else -1L))
            }
            "lxp" -> call(LiveCall.Lxp(j.optInt("st", 0)))
            "render.start" -> {   // n1/native-render: the shape is checked here (as the desktop's first checks), every field again natively (renderSpecFromJson)
                val rid = j.opt("rid") as? Number ?: return refuse("render.start needs rid (a whole number >= 0)")
                val r = rid.toDouble(); if (!(r >= 0.0) || r != Math.floor(r) || r > 9e15) return refuse("render.start needs rid (a whole number >= 0)")
                val what = if (j.has("what") && !j.isNull("what")) j.opt("what") else "song"
                if (what != "song" && what != "stems") return refuse("render.start: what must be 'song' or 'stems'")
                val stems = what == "stems"
                if (stems && (j.optJSONArray("stems") == null || j.optJSONArray("names") == null)) return refuse("render.start stems needs stems and names")
                val name = j.optString("name", "").ifEmpty { if (stems) "Song stems.zip" else "Song mix.wav" }
                if (name.contains('/') || name.contains('\\')) return refuse("render.start: name must be a file name")
                call(LiveCall.RenderStart(id, r.toLong(), stems, name, raw.toByteArray(Charsets.UTF_8)))
            }
            "render.cancel" -> {
                val rv = if (j.has("rid") && !j.isNull("rid")) (j.opt("rid") as? Number)?.toDouble() ?: return refuse("render.cancel: rid must be a number >= 0") else -1.0
                if (j.has("rid") && !j.isNull("rid") && !(rv >= 0.0)) return refuse("render.cancel: rid must be a number >= 0")
                call(LiveCall.RenderCancel(id, rv.toLong()))
            }
            "note.on" -> {   // n1/note-on-bridge: the checks are the desktop's (bridge_translator.cpp note.on)
                if (intOf(j, "track") == null || intOf(j, "pad") == null) return refuse("note.on needs track and pad")
                val tr = intOf(j, "track")!!; val pd = intOf(j, "pad")!!
                if (tr !in -1..31) return refuse("note.on: track must be 0..31")
                val dry = tr == -1   // N1: NOTE-ON-BRIDGE.md "Dry notes: `track` -1"
                if (pd !in 0..255) return refuse("note.on: pad must be 0..255")
                val nt = num(j, "note") ?: 48.0; val vl = num(j, "vel") ?: 1.0
                if (!(nt >= 0.0 && nt <= 127.0)) return refuse("note.on: note must be 0..127")
                if (!(vl >= 0.0 && vl <= 1.0)) return refuse("note.on: vel must be 0..1")
                var pan = intOf(j, "pan") ?: -1
                if (pan < -1 || pan > 255) return refuse("note.on: pan must be -1 (centre) or 0..255")
                if (pan < 0) pan = 128
                var col = -1; var fl = 0; var voice = 0; var from = -1.0; var glide = 0.0; var release = 0.0
                if (!dry) {
                    col = intOf(j, "col") ?: -1
                    if (col < -1 || col > 7) return refuse("note.on: col must be -1 (none) or 0..7")
                    fl = intOf(j, "flags") ?: 0
                    if (fl < 0 || fl > 3) return refuse("note.on: flags must be 0..3 (bit 0 poly, bit 1 reverse)")
                } else {
                    val vc = (j.opt("voice") as? Number)?.toDouble() ?: -1.0
                    if (!(vc >= 0.0 && vc <= 31.0) || vc != vc.toInt().toDouble()) return refuse("note.on: voice must be 0..31")
                    voice = vc.toInt()
                    fl = intOf(j, "flags") ?: 0
                    if (fl < 0 || (fl and 31.inv()) != 0) return refuse("note.on: flags of a dry note must be a sum of 1 (poly), 2 (reverse), 4 (no limiter), 8 (tie) and 16 (the pad's SoundFont)")
                    // absent or null: the default; anything else must be a number in the range
                    fun opt(k: String, lo: Double, hi: Double, def: Double): Double? { if (!j.has(k) || j.isNull(k)) return def; val v = (j.opt(k) as? Number)?.toDouble() ?: return null; return if (v >= lo && v <= hi) v else null }
                    val fm = opt("from", -1.0, 127.0, -1.0)
                    if (fm == null || (fm < 0.0 && fm != -1.0)) return refuse("note.on: from must be -1 (none) or 0..127")
                    from = fm
                    glide = opt("glide", 0.0, 60.0, 0.0) ?: return refuse("note.on: glide must be 0..60 seconds")
                    release = opt("release", 0.0, 600.0, 0.0) ?: return refuse("note.on: release must be 0..600 seconds")
                }
                // n1/note-on-chop (NOTE-ON-BRIDGE.md "The shape"): ofs?, ofsSec? + durSec?, rel?, st?: the desktop's checks (bridge_translator.cpp note.on), the same messages
                val x = DoubleArray(NX_LEN); var has = 0
                fun fin(o: JSONObject, k: String, lo: Double, hi: Double, openLo: Boolean): Double? { if (!o.has(k) || o.isNull(k)) return null; val v = (o.opt(k) as? Number)?.toDouble() ?: return null; return if (v.isFinite() && v >= lo && v <= hi && (!openLo || v > lo)) v else null }
                fun whole(o: JSONObject, k: String, lo: Int, hi: Int, def: Int): Int? { if (!o.has(k) || o.isNull(k)) return def; val v = (o.opt(k) as? Number)?.toDouble() ?: return null; return if (v >= lo && v <= hi && v == v.toInt().toDouble()) v.toInt() else null }
                fun present(k: String) = j.has(k) && !j.isNull(k)
                if (present("ofs")) { x[1] = fin(j, "ofs", 0.0, 255.0, false) ?: return refuse("note.on: ofs must be 0..255"); has = has or 1 }
                if (present("ofsSec") || present("durSec")) {
                    val o = fin(j, "ofsSec", 0.0, 1e6, false); val d = fin(j, "durSec", 0.0, 1e6, true)
                    if (o == null || d == null) return refuse("note.on: ofsSec must be 0..1e6 and durSec above 0 up to 1e6 (both or neither)")
                    x[2] = o; x[3] = d; has = has or 2
                }
                if (present("rel")) { x[4] = fin(j, "rel", 0.0, 1e6, true) ?: return refuse("note.on: rel must be above 0 up to 1e6 seconds"); has = has or 8 }
                if (present("st")) {
                    val st = j.optJSONObject("st") ?: JSONObject()
                    if ((has and 2) == 0) return refuse("note.on: st needs ofsSec and durSec")
                    val md = whole(st, "mode", 2, 3, -1); if (md == null || md < 0) return refuse("note.on: st.mode must be 2 or 3")
                    val bp = fin(st, "bpm", 0.0, 1e4, true); val bt = fin(st, "beats", 0.0, 1e6, true)
                    if (bp == null || bt == null) return refuse("note.on: st.bpm must be above 0 up to 1e4 and st.beats above 0 up to 1e6")
                    val gr = whole(st, "grain", 0, 255, 1); val sx = whole(st, "sx", 0, 1, 0)
                    if (gr == null || sx == null) return refuse("note.on: st.grain must be 0..255 and st.sx 0 or 1")
                    x[5] = md.toDouble(); x[6] = bp; x[7] = bt; x[8] = gr.toDouble(); x[9] = sx.toDouble()
                    if (sx == 1) {
                        val gs = fin(st, "gs", 0.0, 1e3, false); val rp = whole(st, "rp", 0, 255, 0); val xx = whole(st, "x", 0, 255, 0); val pt = whole(st, "pt", -128, 127, 0)
                        if (gs == null || rp == null || xx == null || pt == null) return refuse("note.on: st.gs must be 0..1000, st.rp and st.x 0..255, st.pt -128..127")
                        x[10] = gs; x[11] = rp.toDouble(); x[12] = xx.toDouble(); x[13] = pt.toDouble()
                    }
                    has = has or 4
                }
                x[0] = has.toDouble()
                if (dry) {
                    if ((fl and 8) != 0 && has != 0) return refuse("note.on: a tie (flags 8) takes no shape")
                    call(LiveCall.NoteOnDry(voice, pd, nt, vl, pan, fl, from, glide, release, at(j), if (has != 0) x.toList() else null))
                } else call(LiveCall.NoteOn(tr, pd, nt, vl, pan, col, fl, at(j), if (has != 0) x.toList() else null))
            }
            "dry.live" -> {   // N3: the desktop's checks (bridge_translator.cpp dry.live), the same messages
                val v = if (j.isNull("voice")) null else (j.optJSONObject("voice") ?: return refuse("dry.live: voice must be an object"))
                val pd = (j.opt("pad") as? Number)?.toDouble() ?: -2.0
                if (!(pd >= -1.0 && pd <= 255.0) || pd != Math.floor(pd) || (pd < 0.0 && v != null)) return refuse("dry.live: pad must be 0..255 (-1 with no voice: all)")
                val w = if (j.isNull("waves")) null else (j.optJSONObject("waves") ?: return refuse("dry.live: waves must be an object"))
                var bpm = 120.0
                if (j.has("bpm") && !j.isNull("bpm")) { bpm = (j.opt("bpm") as? Number)?.toDouble() ?: -1.0; if (!(bpm >= 10.0 && bpm <= 999.0)) return refuse("dry.live: bpm must be 10..999") }
                call(LiveCall.DryLive(pd.toInt(), v?.toString()?.toByteArray(Charsets.UTF_8), if (v == null) null else w?.toString()?.toByteArray(Charsets.UTF_8), bpm))
            }
            "player.open" -> {   // N4: the desktop's checks (bridge_translator.cpp player.*)
                val clip = whole(j, "clip", 0, 7); val key = whole(j, "key", 0, Int.MAX_VALUE.toLong()); val ch = whole(j, "ch", 1, 2)
                val frames = whole(j, "frames", 1, PLAYER_FRAMES); val sr = if (j.has("sr") && !j.isNull("sr")) opt(j, "sr", 1000.0, 768000.0, 0.0) else null
                call(LiveCall.PlayerOpen((clip ?: echo(j, "clip", -1)).toInt(), key ?: echo(j, "key", -1), (ch ?: 0L).toInt(), frames ?: 0L, sr ?: 0.0,
                    clip == null || key == null || ch == null || frames == null || sr == null))
            }
            "player.data" -> {
                val clip = whole(j, "clip", 0, 7); val key = whole(j, "key", 0, Int.MAX_VALUE.toLong()); val o = whole(j, "o", 0, PLAYER_FRAMES); val n = whole(j, "n", 1, 262144)
                call(LiveCall.PlayerData((clip ?: echo(j, "clip", -1)).toInt(), key ?: echo(j, "key", -1), o ?: echo(j, "o", 0), n ?: echo(j, "n", 0),
                    clip == null || key == null || o == null || o % 16384L != 0L || n == null))
            }
            "player.play" -> {
                val voice = whole(j, "voice", 0, 15); val clip = whole(j, "clip", 0, 7); val tag = whole(j, "tag", 0, 4294967295L)
                val from = whole(j, "from", 0, PLAYER_FRAMES); val to = whole(j, "to", 0, PLAYER_FRAMES); val pos = whole(j, "pos", 0, PLAYER_FRAMES)
                val rate = opt(j, "rate", 0.001, 256.0, 1.0); val gain = opt(j, "gain", 0.0, 4.0, 1.0)
                val flags = if (j.has("flags") && !j.isNull("flags")) whole(j, "flags", 0, 3) else 0L
                val bad = voice == null || clip == null || tag == null || from == null || to == null || pos == null || rate == null || gain == null || flags == null || !(from <= pos && pos < to)
                call(LiveCall.PlayerPlay((voice ?: echo(j, "voice", -1)).toInt(), (clip ?: -1L).toInt(), tag ?: (echo(j, "tag", 0) and 0xFFFFFFFFL), from ?: 0L, to ?: 0L, pos ?: 0L, rate ?: 1.0, gain ?: 1.0, (flags ?: 0L).toInt(), at(j), bad))
            }
            "player.close" -> call(LiveCall.PlayerClose((whole(j, "clip", -1, 7) ?: return refuse("player.close: clip must be 0..7 or -1")).toInt()))
            "player.stop" -> {
                val voices = whole(j, "voices", 0, 65535) ?: return refuse("player.stop: voices must be a mask 0..65535")
                val fade = opt(j, "fade", 0.0, 10.0, 0.005) ?: return refuse("player.stop: fade must be 0..10 seconds")
                call(LiveCall.PlayerStop(voices.toInt(), fade, at(j)))
            }
            "font.open" -> {   // N5: the desktop's checks (bridge_translator.cpp font.*)
                val key = whole(j, "key", 0, Int.MAX_VALUE.toLong()); val n = whole(j, "n", 12, FONT_BYTES)
                val pcm = if (j.has("pcm") && !j.isNull("pcm")) whole(j, "pcm", 0, 4 * FONT_BYTES) else 0L
                val name = (j.opt("name") as? String).orEmpty()
                call(LiveCall.FontOpen(key ?: -1L, name, n ?: 0L, pcm ?: 0L, key == null || n == null || pcm == null || name.isEmpty() || name.toByteArray(Charsets.UTF_8).size > 512))
            }
            "font.data" -> {
                val key = whole(j, "key", 0, Int.MAX_VALUE.toLong()); val o = whole(j, "o", 0, FONT_BYTES); val n = whole(j, "n", 1, 4194304)
                call(LiveCall.FontData(key ?: -1L, o ?: 0L, n ?: 0L, key == null || o == null || n == null))
            }
            "font.close" -> call(LiveCall.FontClose(whole(j, "key", 0, Int.MAX_VALUE.toLong()) ?: return refuse("font.close: key must be 0..2147483647")))
            "fit" -> call(LiveCall.Fit)   // N5: no fields
            "live.ready" -> call(LiveCall.LiveReady)   // n1/live-pad-note-on: no fields
            "note.off" -> {
                val tr = intOf(j, "track") ?: return refuse("note.off needs track")
                if (tr !in -1..31) return refuse("note.off: track must be 0..31")
                if (tr == -1) {   // N1: {track -1, voices: mask, cut?, at?}
                    val vs = (j.opt("voices") as? Number)?.toDouble() ?: -1.0
                    if (!(vs >= 0.0 && vs <= 4294967295.0) || vs != Math.floor(vs)) return refuse("note.off: voices must be a mask 0..4294967295")
                    var cut = false
                    if (j.has("cut") && !j.isNull("cut")) cut = j.opt("cut") as? Boolean ?: return refuse("note.off: cut must be a boolean")
                    return call(LiveCall.NoteOffDry(vs.toLong(), cut, at(j)))
                }
                val cols = intOf(j, "cols") ?: 0
                if (cols < 0 || cols > 255) return refuse("note.off: cols must be a mask 0..255")
                call(LiveCall.NoteOff(tr, cols, at(j)))
            }
            "clock.follow" -> call(LiveCall.ClockFollow(j.optBoolean("on", false)))
            "scope.want" -> {   // n1/spectrum-tap (as the desktop's translator: on is a required boolean)
                val on = j.opt("on") as? Boolean ?: return refuse("scope.want: on must be a boolean")
                val hz = if (j.has("hz") && !j.isNull("hz")) (num(j, "hz") ?: return refuse("scope.want: hz must be 0..30")) else 0.0
                if (!(hz >= 0.0 && hz <= 30.0)) return refuse("scope.want: hz must be 0..30")
                // n1/track-analysers: tr absent / null / "m" = the master tap; an integer 0..31 = that track's tap
                var tr = -1
                if (j.has("tr") && !j.isNull("tr")) {
                    val v = j.opt("tr")
                    if (v is Number && v.toDouble() == Math.floor(v.toDouble()) && v.toDouble() >= 0.0 && v.toDouble() <= 31.0) tr = v.toInt()
                    else if (v != "m") return refuse("scope.want: tr must be an integer 0..31 or \"m\"")
                }
                val fr = intOf(j, "frames") ?: 0
                if (fr != 0 && (fr < 128 || fr > (if (tr >= 0) 4096 else 8192))) return refuse(if (tr >= 0) "scope.want: frames must be 0 or 128..4096 for a track" else "scope.want: frames must be 0 or 128..8192")
                call(LiveCall.ScopeWant(on, hz, fr, tr))
            }
            "stop" -> call(LiveCall.Stop(at(j)))
            "hold" -> call(LiveCall.Hold(at(j)))
            "loop" -> { val y0 = j.optInt("y0", 0); val y1 = j.optInt("y1", 0); call(LiveCall.Loop(if (j.optBoolean("has", j.has("y0"))) 1 else 0, y0, y1, at(j))) }
            "bpm" -> call(LiveCall.Bpm(num(j, "bpm", "v") ?: return refuse("bpm without a number"), at(j)))
            "lead" -> call(LiveCall.Lead(num(j, "s", "v") ?: return refuse("lead without a number"), at(j)))
            "perf" -> call(LiveCall.Perf(j.optInt("what", -1), j.optInt("i", 0), num(j, "v") ?: return refuse("perf without v"), at(j)))
            "mix.set" -> {
                val tr = track(j.opt("tr")) ?: return refuse("mix.set: tr must be 0..31 or 'm'")
                val k = j.optString("k")
                if (k == "send") return refuse("mix.set send has no live call (the page folds sends into the song text)")
                val key = MIX_KEYS[k] ?: return refuse("mix.set: unknown key '$k'")
                call(LiveCall.MixSet(tr, key, num(j, "v") ?: return refuse("mix.set without v"), num(j, "ramp") ?: -1.0, at(j)))
            }
            "fx.plan" -> {
                val tr = track(j.opt("tr")) ?: return refuse("fx.plan: bad tr")
                val slots = j.opt("slots")
                val text = when (slots) { is JSONArray -> slots.toString(); is JSONObject -> slots.toString(); is String -> slots; else -> return refuse("fx.plan without slots") }
                call(LiveCall.FxPlan(tr, text.toByteArray(Charsets.UTF_8), num(j, "bpm") ?: 120.0))
            }
            "fx.set", "fx.param" -> {
                val tr = track(j.opt("tr")) ?: return refuse("$t: bad tr")
                val p = j.optJSONArray("p") ?: return refuse("$t needs p: the slot's 12 values (a change of effect goes by fx.plan)")
                if (p.length() != 12) return refuse("$t needs exactly 12 values")
                val d = DoubleArray(12) { p.optDouble(it, Double.NaN) }
                if (d.any { it.isNaN() || it.isInfinite() }) return refuse("$t: a value is not a number")
                call(LiveCall.FxParam(tr, j.optInt("slot", -1), d, at(j)))
            }
            "midi.cfg" -> {
                val outs = j.optJSONArray("outs"); val clk = j.optJSONArray("clockOut"); val gear = j.optJSONArray("gearDelay")
                if (j.has("outs") && outs == null) return refuse("midi.cfg: outs must be an array of four ids")
                call(LiveCall.MidiCfg(
                    List(4) { i -> val v = outs?.opt(i); if (v is String) v else "" },
                    List(4) { i -> val v = clk?.opt(i); v == true || (v is Number && v.toInt() != 0) },
                    List(4) { i -> val v = gear?.opt(i); Math.round(((v as? Number)?.toDouble() ?: 0.0).coerceIn(-50.0, 200.0)).toDouble() },
                    j.opt("clockIn").let { it == true || (it is String && it.isNotEmpty()) }))
            }
            "pads.commit" -> call(LiveCall.PadsCommit(j.optInt("n", 0)))
            "pad.chop" -> {
                if (!j.has("pad")) return refuse("pad.chop needs pad")
                val s = j.optJSONArray("slices")
                val pts = DoubleArray(minOf(s?.length() ?: 0, 64)) { s!!.optDouble(it, Double.NaN) }   // NAT-012: the core reads at most 64 points: a longer array is not even materialized
                if (pts.any { it.isNaN() || it < 0 }) return refuse("pad.chop: a slice point is not a number")
                val n = j.optInt("n", pts.size).coerceIn(2, 64)
                call(LiveCall.PadChop(j.optInt("pad"), num(j, "loopSecs") ?: 0.0, n, pts))
            }
            "lowlat.set" -> { val d = j.optDouble("on", Double.NaN); if (d != 0.0 && d != 1.0) return refuse("lowlat.set on must be 0 or 1"); call(LiveCall.LowLat(d.toInt())) }   // (exactly 0 or 1: 1.5 is refused, not truncated)
            "idlefade.set" -> { val s = j.optInt("s", -1); if (s !in 0..3600) return refuse("idlefade.set s must be 0 .. 3600"); call(LiveCall.IdleFade(s)) }
            "pdc.set" -> { val m = j.optInt("mode", -1); if (m !in 0..2) return refuse("pdc.set mode must be 0, 1 or 2"); call(LiveCall.PdcSet(m)) }
            "metro" -> {   // NC: {on: bool|0|1, lvl: 0..1, every?: 4}
                val lv = j.optDouble("lvl", Double.NaN); if (lv.isNaN()) return refuse("metro without lvl")
                val onV = j.opt("on"); val on = if (onV is Boolean) onV else (j.optInt("on", 0) != 0)
                call(LiveCall.Metro(if (on) 1 else 0, lv.coerceIn(0.0, 1.0), j.optInt("every", 4).coerceIn(0, 64)))
            }
            "engine.reset" -> call(LiveCall.EngineReset)
            "fx.commit" -> call(LiveCall.FxCommit(track(j.opt("tr")) ?: return refuse("fx.commit: bad tr"), at(j)))
            "master.config" -> {
                val m = j.opt("mst")
                val text = when (m) { is JSONObject -> m.toString(); is JSONArray -> m.toString(); else -> return refuse("master.config without mst") }
                call(LiveCall.MasterConfig(text.toByteArray(Charsets.UTF_8), if (j.optBoolean("safety", true)) 1 else 0))
            }
            "waves.edit" -> {
                val e = j.optJSONObject("ed") ?: return refuse("waves.edit without ed")
                val d = if (j.isNull("doc")) null else (j.optJSONObject("doc") ?: return refuse("waves.edit: doc must be an object"))
                call(LiveCall.WavesEdit(e.toString().toByteArray(Charsets.UTF_8), d?.toString()?.toByteArray(Charsets.UTF_8)))
            }
            "chain.edit" -> { val a = j.optJSONArray("ops") ?: return refuse("chain.edit without ops"); call(LiveCall.ChainEdit(a.toString().toByteArray(Charsets.UTF_8), at(j))) }
            "meters.want" -> {
                val r = num(j, "rate") ?: return refuse("meters.want without rate")
                val hz = if (r < 0) 0.0 else if (r > 30) 30.0 else r
                if (!(j.has("fx") || j.has("dyn") || j.has("chains") || j.has("master") || j.has("trim") || j.has("notes"))) return call(LiveCall.MetersWant(hz))   // the rate-only form (the shell's own, and the old page's)
                var mask = 0L; var kinds = 0
                for ((key, kind) in listOf("fx" to MK_FXLVL, "dyn" to MK_FXDYN)) {
                    if (!j.has(key) || j.isNull(key)) continue
                    val a = j.optJSONArray(key) ?: return refuse("meters.want: $key must be an array of tracks")
                    for (i in 0 until a.length()) { val tr = track(a.opt(i)) ?: return refuse("meters.want: $key has a bad track (0..32 or 'm')"); mask = mask or (1L shl tr) }
                    if (a.length() > 0) kinds = kinds or kind
                }
                var chMask = 0L
                if (j.has("chains") && !j.isNull("chains")) {
                    val ca = j.opt("chains")
                    if (ca is JSONArray) {
                        for (i in 0 until ca.length()) { val tr = track(ca.opt(i)) ?: return refuse("meters.want: chains has a bad track (0..31)"); if (tr > 31) return refuse("meters.want: chains has a bad track (0..31)"); chMask = chMask or (1L shl tr) }
                        if (ca.length() > 0) kinds = kinds or MK_CHLVL
                    } else if (ca !is Boolean) return refuse("meters.want: chains must be an array of tracks (or a boolean, ignored)")
                }
                if (j.has("master") && !j.isNull("master")) {
                    val mv = j.opt("master")
                    if (mv !is Boolean) return refuse("meters.want: master must be a boolean")
                    if (mv) kinds = kinds or MK_MASTERM
                }
                if (j.has("notes") && !j.isNull("notes")) {   // N1: notes:true -> kind NOTES (the NOTES records of the pad flashes; no mask: the page filters); false: off
                    val nv = j.opt("notes")
                    if (nv !is Boolean) return refuse("meters.want: notes must be a boolean")
                    if (nv) kinds = kinds or MK_NOTES
                }
                call(LiveCall.MetersSet(hz, kinds, mask, chMask))
            }
            "fx.values" -> {
                val tr = track(j.opt("tr")) ?: return refuse("fx.values: bad tr")
                val slot = j.optInt("slot", -1); if (slot !in 0..7) return refuse("fx.values: slot must be 0..7")
                val kind = when (j.optString("kind", "")) { "pump" -> FXV_PUMP; "mod" -> FXV_MOD; else -> return refuse("fx.values: kind must be 'pump' or 'mod'") }
                val a = j.optJSONArray("v") ?: return refuse("fx.values needs v: the slot's value list")
                if (a.length() == 0 || a.length() > FXV_MAX) return refuse("fx.values: v must hold 1..$FXV_MAX numbers")
                val d = DoubleArray(a.length()) { val x = a.opt(it); if (x is Number) x.toDouble() else Double.NaN }
                if (d.any { it.isNaN() || it.isInfinite() }) return refuse("fx.values: a value is not a number")
                call(LiveCall.FxValues(tr, slot, kind, d, at(j), id))
            }
            "fx.hold", "fx.telOn", "fx.telOff" -> {   // ML: fx.hold {tr, slot, type, kind, a?..d?}; fx.telOn {tr, slot, type, back?, mask?}; fx.telOff {tr, slot}
                val tr = track(j.opt("tr")) ?: return refuse("$t: bad tr")
                val slot = j.optInt("slot", -1); if (slot !in 0..7) return refuse("$t: slot must be 0..7")
                if (t == "fx.telOff") return call(LiveCall.FxTelOff(tr, slot))
                val type = j.optString("type", ""); if (type.isEmpty() || type.length > 15 || type[0] != 'p') return refuse("$t: type must be a pump effect's slot type (\"pmaster\")")
                if (t == "fx.hold") {
                    val kind = j.optInt("kind", -1); if (kind !in 0..3) return refuse("fx.hold: kind must be 0..3")
                    val v = DoubleArray(4); val names = arrayOf("a", "b", "c", "d")
                    for (i in 0..3) { if (j.has(names[i]) && !j.isNull(names[i])) { val x = j.opt(names[i]); if (x !is Number) return refuse("fx.hold: ${names[i]} must be a number"); v[i] = x.toDouble() }; if (v[i].isNaN() || v[i].isInfinite()) return refuse("fx.hold: a value is not a number") }
                    call(LiveCall.FxHold(tr, slot, type, kind, v[0], v[1], v[2], v[3]))
                } else {
                    val back = if (j.has("back")) j.optInt("back", -1) else 8192; if (back !in 0..32768) return refuse("fx.telOn: back must be 0..32768")
                    val mask = if (j.has("mask")) j.optInt("mask", -1) else 15; if (mask !in 0..15) return refuse("fx.telOn: mask must be 0..15")
                    call(LiveCall.FxTelOn(tr, slot, type, back, mask))
                }
            }
            "chains.tel" -> {   // n1/chains-readouts: {on: bool, track?: 0..31 (absent: every node), rate?: 0..30 a second (0 or absent: 16; clamped, as meters.want)}
                val on = j.opt("on"); if (on !is Boolean) return refuse("chains.tel: on must be a boolean")
                var track = -1
                if (j.has("track") && !j.isNull("track")) { val x = j.opt("track"); if (x !is Number || x.toDouble() != Math.floor(x.toDouble()) || x.toDouble() < 0 || x.toDouble() > 31) return refuse("chains.tel: track must be 0..31"); track = x.toInt() }
                var rate = 0.0
                if (j.has("rate") && !j.isNull("rate")) { val x = j.opt("rate"); if (x !is Number || x.toDouble().isNaN()) return refuse("chains.tel: rate must be a number"); rate = Math.min(30.0, Math.max(0.0, x.toDouble())) }
                call(LiveCall.ChainsTel(if (on) 1 else 0, track, rate))
            }
            "buf.use" -> {
                val kind = j.optString("kind", "pad")
                if (kind != "pad" && kind != "var") return refuse("buf.use kind '$kind' is not an input of the live host")
                if (!j.has("id") || !j.has("pad")) return refuse("buf.use needs id and pad")
                // the page's variation key (G4): vk 'm3' = a MUT variation number 3, 'g1' = GEN number 1; `ii` the instrument
                val vk = j.optString("vk", "")
                val m = VK_RE.find(vk)
                if (kind == "var" && (!j.has("ii") || m == null)) return refuse("buf.use var needs ii and vk like 'm3' or 'g1'")
                call(LiveCall.BufUse(j.optInt("id"), j.optInt("pad"), j.optInt("layer", 0), kind, j.optInt("ii", 0), m?.groupValues?.get(1)?.get(0)?.code ?: 'g'.code, m?.groupValues?.get(2)?.toInt() ?: 0, j.optInt("frames", -1)))
            }
            "buf.free" -> call(LiveCall.BufFree(j.optInt("id", -1)))
            "open", "close", "put.header", "info" -> Translation.Ignored(t)   // the N0 path's messages (Bridge.kt)
            else -> Translation.Ignored(t)
        }
    }
}

/**
 * `put` (CORE-BRIDGE section 2) on the live host. The page sends, per chunk of at most 1 MB, a header message and then an ArrayBuffer:
 *   {t:'put.header', pid, id, c: channel (0 default), o: float offset in that channel, n: floats in that channel, last: true on the very last chunk of the very last channel, sr, ch, frames}
 * (`sr`, `ch`, `frames` on every header or at least the first; N0's header had only pid, id, o, n, last: the live host needs sr, and `ch` defaults to 1). The store assembles little-endian float32
 * channels; buf.use takes them out. Pure: no Android type.
 */
class PutStore(private val maxBytes: Long = 256L shl 20, private val staleMs: Long = 30_000L, private val clockMs: () -> Long = { System.nanoTime() / 1_000_000L }) {
    class Buf(val id: Int, val sr: Double, val ch: Int, val frames: Int, val data: Array<ByteArray>)
    /** One transfer in flight: `got[c]` marks which floats of channel c have arrived (a chunk gap is an error, not silence). */
    private class Pending(val pid: Int, val id: Int, val sr: Double, val ch: Int, val frames: Int, val data: Array<ByteArray>, val born: Long) {
        val got = Array(ch) { java.util.BitSet(frames) }
        val bytes: Long get() = frames.toLong() * 4 * ch
    }
    private var cur: JSONObject? = null
    private val parts = HashMap<Int, Pending>()   // by pid
    private val done = HashMap<Int, Buf>()        // by id
    var held = 0L; private set
    /** The pid of the chunk just handled (so the shell can answer `put.done {pid}` whether it worked or not). */
    var lastPid = -1; private set
    /** Transfers still in flight (tests, the status line). */
    val inFlight: Int get() = parts.size

    /** A header message (JSON text). Returns an error text, or null. A second header before the bytes of the first REPLACES it (the stale one would take the next ArrayBuffer): the old one is reported. */
    fun header(text: String): String? {
        val j = try { JSONObject(text) } catch (e: JSONException) { cur = null; return "put.header is not JSON" }   // NAT-023: a refused header arms nothing
        sweep()
        val stale = cur != null
        cur = j
        return if (stale) "put.header while a chunk is still expected (the earlier header is dropped)" else null
    }

    /** The bytes that follow a header. Returns (error, completedId): an error text; completedId >= 0 when the last chunk finished the buffer. Any error drops the transfer's pid (its memory is released at once). */
    fun chunk(bytes: ByteArray): Pair<String?, Int> {
        val h = cur ?: return Pair("an ArrayBuffer without a put.header", -1)
        cur = null
        sweep()
        val pid = h.optInt("pid", -1); val id = h.optInt("id", -1)
        lastPid = pid
        val c = h.optInt("c", 0); val oRaw = h.opt("o"); val n = h.optLong("n", 0)
        if (id < 0 || pid < 0) return Pair("put.header without id / pid", -1)
        fun fail(msg: String): Pair<String?, Int> { dropPid(pid); return Pair(msg, -1) }
        if ((bytes.size and 3) != 0) return fail("put chunk is not whole floats")
        var p = parts[pid]
        if (p == null) {
            val ch = h.optInt("ch", 1); val sr = h.optDouble("sr", Double.NaN)
            if (ch !in 1..2) return Pair("put: ch must be 1 or 2", -1)
            if (sr.isNaN() || sr < 1 || sr > 1e6) return Pair("put.header without a sample rate (sr)", -1)
            if (n <= 0 || n > Int.MAX_VALUE / 4) return Pair("put.header n out of range", -1)
            val frames = h.optInt("frames", n.toInt())
            if (frames.toLong() != n) return Pair("put: frames and n disagree", -1)
            val need = n * 4 * ch
            if (held + need > maxBytes) return Pair("put: too much audio held", -1)
            p = Pending(pid, id, sr, ch, frames, Array(ch) { ByteArray((n * 4).toInt()) }, clockMs())
            parts[pid] = p; held += need
        } else if (p.id != id) return fail("put: pid $pid was started for id ${p.id}, not $id")
        if (c !in 0 until p.ch) return fail("put: channel $c out of range")
        // NAT-043/024: validate the page-supplied offset in float units BEFORE any multiply or narrowing (nothing can wrap); NaN / inf / negative / fractional values are refused
        val o = floatOffset(oRaw) ?: return fail("put: chunk offset out of range")
        val nf = bytes.size / 4
        if (o > p.frames || nf > p.frames - o) return fail("put: chunk past the end of the buffer")
        System.arraycopy(bytes, 0, p.data[c], o * 4, bytes.size)
        if (bytes.isNotEmpty()) p.got[c].set(o, o + nf)
        if (h.optBoolean("last", false)) {
            // every float of every channel must have arrived: a lost chunk, or a stereo put whose right channel never came, is an error, never a silent stretch
            for (k in 0 until p.ch) if (p.got[k].cardinality() != p.frames) return fail("put: incomplete (channel $k has ${p.got[k].cardinality()} of ${p.frames} floats)")
            parts.remove(pid)
            done.remove(p.id)?.let { held -= it.data.sumOf { d -> d.size.toLong() } }   // a new put under the same id replaces the old
            done[p.id] = Buf(p.id, p.sr, p.ch, p.frames, p.data)
            return Pair(null, p.id)
        }
        return Pair(null, -1)
    }

    /** The chunk offset as an Int, or null when it is not a non-negative whole number that fits (absent means 0). Never wraps. */
    private fun floatOffset(v: Any?): Int? {
        val l: Long = when (v) {
            null, JSONObject.NULL -> 0L
            is Int -> v.toLong()
            is Long -> v
            is Double -> if (v.isNaN() || v.isInfinite() || v != Math.floor(v) || Math.abs(v) >= 9.007199254740992E15) return null else v.toLong()
            is Float -> return floatOffset(v.toDouble())
            else -> return null
        }
        return if (l < 0 || l > Int.MAX_VALUE) null else l.toInt()
    }

    private fun dropPid(pid: Int) { parts.remove(pid)?.let { held -= it.bytes } }

    /** Releases transfers that never completed: older than [staleMs] (called on every header / chunk), or ALL of them (`force`: the page's pads.commit says the puts are over). Returns how many. */
    fun sweep(force: Boolean = false): Int {
        val now = clockMs(); var n = 0
        val it = parts.values.iterator()
        while (it.hasNext()) { val p = it.next(); if (force || now - p.born > staleMs) { held -= p.bytes; it.remove(); n++ } }
        return n
    }

    fun take(id: Int): Buf? = done[id]
    fun free(id: Int) { done.remove(id)?.let { held -= it.data.sumOf { d -> d.size.toLong() } } }
    fun clear() { cur = null; parts.clear(); done.clear(); held = 0 }
    /** N4: a player.data header took the next ArrayBuffer: the armed put header (if any) is gone; its transfer stays. True when one was armed. */
    fun disarm(): Boolean { val had = cur != null; cur = null; return had }
    /** NAT-027: the chunk that header was waiting for was refused. Drops the header and its transfer; returns the pid (or -1). */
    fun abandonCurrent(): Int { val pid = cur?.optInt("pid", -1) ?: -1; cur = null; if (pid >= 0) dropPid(pid); return pid }
}
