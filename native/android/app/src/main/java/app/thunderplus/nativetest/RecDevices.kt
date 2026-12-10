package app.thunderplus.nativetest

import org.json.JSONArray
import org.json.JSONObject

/**
 * REC (c): the input devices of dev.list, in the desktop's row shape (audio_devices.cpp audioDevicesJson). AAudio has no enumeration API and miniaudio reports only the system default input, so the NAMED devices
 * (the phone's mic, a USB interface, a headset) come from AudioManager.getDevices(GET_DEVICES_INPUTS): its AudioDeviceInfo.id IS the id AAudioStreamBuilder_setDeviceId takes (and miniaudio's ma_device_id.aaudio).
 * Ids are "in:" + the int32's little-endian bytes in hex with trailing zero bytes dropped (at least one byte): the desktop's "raw bytes in hex" scheme, the same text audio_in_aaudio.cpp makes and parses.
 * Pure (no android.* import) except [fromAudioManager], which is the only part that needs a device.
 */
object RecDevices {
    class Row(val aaudioId: Int, val name: String, val channels: Int, val rates: List<Int>, val isDefault: Boolean)

    fun idOf(v: Int): String {
        val b = intArrayOf(v and 0xff, (v ushr 8) and 0xff, (v ushr 16) and 0xff, (v ushr 24) and 0xff)
        var n = 4; while (n > 1 && b[n - 1] == 0) n--
        val sb = StringBuilder("in:"); for (i in 0 until n) sb.append("0123456789abcdef"[b[i] shr 4]).append("0123456789abcdef"[b[i] and 15])
        return sb.toString()
    }

    /** The id back to the int32, or null when it is not an id of that form (audio_in_aaudio.cpp aaudioParseInId). */
    fun parseId(s: String): Int? {
        if (s.length < 5 || !s.startsWith("in:")) return null
        val hex = s.substring(3)
        if (hex.length % 2 != 0 || hex.length / 2 > 4) return null
        var u = 0L
        for (i in 0 until hex.length / 2) {
            val v = hex.substring(i * 2, i * 2 + 2)
            if (!v.all { it in '0'..'9' || it in 'a'..'f' }) return null
            u = u or (v.toLong(16) shl (8 * i))
        }
        return u.toInt()
    }

    /** One row in dev.list's shape: an input-only device (outId null, outputs 0). */
    fun rowJson(r: Row): JSONObject {
        val id = idOf(r.aaudioId); val ch = if (r.channels > 0) r.channels else 2
        return JSONObject().put("id", id).put("inId", id).put("outId", JSONObject.NULL).put("name", r.name).put("backend", "aaudio")
            .put("inputs", ch).put("outputs", 0).put("ins", ch).put("outs", 0).put("rates", JSONArray(r.rates.sorted().distinct()))
            .put("isDefaultIn", r.isDefault).put("isDefaultOut", false).put("exclusive", false)
    }

    /** The list: the rows miniaudio gave first (the system default), then the named ones; a named row whose id is already listed is dropped. */
    fun list(fromMiniaudio: JSONArray, named: List<Row>): JSONArray {
        val out = JSONArray(); val seen = HashSet<String>()
        for (i in 0 until fromMiniaudio.length()) { val o = fromMiniaudio.optJSONObject(i) ?: continue; if (seen.add(o.optString("id"))) out.put(o) }
        for (r in named) if (seen.add(idOf(r.aaudioId))) out.put(rowJson(r))
        return out
    }

    /** True when the open input [openId] has gone from the device list [listedIds]: the system default ("in:00", AAUDIO_UNSPECIFIED) and an unparsable id never count as gone (the desktop's hasIn rule). */
    fun gone(openId: String, listedIds: Set<String>): Boolean = openId.isNotEmpty() && parseId(openId).let { it != null && it != 0 } && !listedIds.contains(openId)

    /** The ids of a dev.list rows array. */
    fun idsOf(rows: JSONArray): Set<String> { val s = HashSet<String>(); for (i in 0 until rows.length()) rows.optJSONObject(i)?.optString("id")?.let { if (it.isNotEmpty()) s.add(it) }; return s }

    /** The input devices AudioManager knows (the phone's mic, a USB interface, a headset). Needs no permission. */
    fun fromAudioManager(ctx: android.content.Context): List<Row> {
        val am = ctx.getSystemService(android.content.Context.AUDIO_SERVICE) as? android.media.AudioManager ?: return emptyList()
        return am.getDevices(android.media.AudioManager.GET_DEVICES_INPUTS).map { d ->
            val kind = typeName(d.type)
            val product = d.productName?.toString().orEmpty()
            val name = if (product.isEmpty() || product == kind) kind else "$kind ($product)"
            Row(d.id, name, d.channelCounts.maxOrNull() ?: 2, d.sampleRates.toList().filter { it > 0 }, false)
        }
    }

    private fun typeName(t: Int): String = when (t) {
        android.media.AudioDeviceInfo.TYPE_BUILTIN_MIC -> "Phone microphone"
        android.media.AudioDeviceInfo.TYPE_USB_DEVICE -> "USB audio device"
        android.media.AudioDeviceInfo.TYPE_USB_HEADSET -> "USB headset"
        android.media.AudioDeviceInfo.TYPE_WIRED_HEADSET -> "Wired headset"
        android.media.AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> "Bluetooth headset"
        android.media.AudioDeviceInfo.TYPE_TELEPHONY -> "Telephony"
        else -> "Input $t"
    }
}
