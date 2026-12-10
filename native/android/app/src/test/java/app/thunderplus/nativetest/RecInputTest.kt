package app.thunderplus.nativetest

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

// REC (c): the pure parts of the Android audio input: the microphone-permission decision (MicPolicy.kt) and the device ids / rows (RecDevices.kt).
class RecInputTest {
    @Test fun grantedGoes() { assertEquals(MicAsk.GO, MicPolicy.decide(true, false, 0, 1)); assertEquals(MicAsk.GO, MicPolicy.decide(true, true, 0, 1)) }

    @Test fun firstUseAsksAndTheRetryWaitsWhileThePromptIsUp() {
        assertEquals(MicAsk.ASK, MicPolicy.decide(false, false, 0, 1000))
        assertEquals(MicAsk.WAIT, MicPolicy.decide(false, true, 1000, 2000))
        assertEquals(MicAsk.ASK, MicPolicy.decide(false, true, 1000, 1000 + MicPolicy.STALE_MS))   // a request nobody answered is asked again
        assertEquals(MicAsk.ASK, MicPolicy.decide(false, true, 5000, 1000))   // a clock that went backwards: not trusted
    }

    @Test fun everyRefusalSaysWhereToAllowIt() {
        for (a in listOf(MicAsk.ASK, MicAsk.WAIT)) assertTrue(MicPolicy.text(a).startsWith("Allow the microphone in Android Settings > Apps > Thunder Plus > Permissions"))
        assertEquals("", MicPolicy.text(MicAsk.GO))
    }

    @Test fun idsAreTheDesktopsHexOfTheRawBytes() {
        assertEquals("in:00", RecDevices.idOf(0))          // the system default (AAUDIO_UNSPECIFIED)
        assertEquals("in:25", RecDevices.idOf(37))          // trailing zero bytes dropped
        assertEquals("in:0001", RecDevices.idOf(256))
        assertEquals("in:78563412", RecDevices.idOf(0x12345678))
        for (v in listOf(0, 1, 37, 255, 256, 65536, 0x12345678, -1, Int.MIN_VALUE)) assertEquals(v, RecDevices.parseId(RecDevices.idOf(v)))
        for (bad in listOf("", "in:", "in:0", "in:zz", "out:25", "in:0102030405", "25", "in:2G")) assertNull(bad, RecDevices.parseId(bad))
    }

    @Test fun rowsHaveTheDesktopsShape() {
        val o = RecDevices.rowJson(RecDevices.Row(37, "USB audio device (Scarlett)", 8, listOf(48000, 44100, 48000), false))
        assertEquals("in:25", o.getString("id")); assertEquals("in:25", o.getString("inId")); assertTrue(o.isNull("outId"))
        assertEquals(8, o.getInt("inputs")); assertEquals(8, o.getInt("ins")); assertEquals(0, o.getInt("outputs")); assertEquals(0, o.getInt("outs"))
        assertEquals("[44100,48000]", o.getJSONArray("rates").toString()); assertFalse(o.getBoolean("isDefaultIn")); assertFalse(o.getBoolean("exclusive"))
        assertEquals(2, RecDevices.rowJson(RecDevices.Row(1, "x", 0, emptyList(), false)).getInt("inputs"))   // an unknown channel count is 2, the desktop's rule
    }

    @Test fun theListKeepsMiniaudiosDefaultFirstAndDropsDuplicates() {
        val dflt = JSONArray().put(JSONObject().put("id", "in:00").put("name", "Default Capture Device").put("isDefaultIn", true))
        val l = RecDevices.list(dflt, listOf(RecDevices.Row(0, "dup of the default", 1, emptyList(), false), RecDevices.Row(37, "usb", 2, emptyList(), false), RecDevices.Row(37, "usb again", 2, emptyList(), false)))
        assertEquals(2, l.length()); assertEquals("in:00", l.getJSONObject(0).getString("id")); assertEquals("in:25", l.getJSONObject(1).getString("id"))
    }

    @Test fun hotPlugRuleAndServiceType() {
        val ids = setOf("in:00", "in:25")
        assertFalse(RecDevices.gone("in:00", setOf("in:25")))   // the system default is never "gone"
        assertFalse(RecDevices.gone("", ids)); assertFalse(RecDevices.gone("junk", ids))
        assertFalse(RecDevices.gone("in:25", ids)); assertTrue(RecDevices.gone("in:26", ids))
        assertEquals(setOf("in:00", "in:25"), RecDevices.idsOf(JSONArray().put(JSONObject().put("id", "in:00")).put(JSONObject().put("id", "in:25")).put(JSONObject())))
        assertTrue(MicPolicy.fgsMic(true, true, 34)); assertFalse(MicPolicy.fgsMic(false, true, 34)); assertFalse(MicPolicy.fgsMic(true, false, 34)); assertFalse(MicPolicy.fgsMic(true, true, 29))
    }
}
