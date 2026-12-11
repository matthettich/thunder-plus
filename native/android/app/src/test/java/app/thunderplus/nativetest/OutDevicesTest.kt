package app.thunderplus.nativetest

import app.thunderplus.nativetest.OutDevices.How
import app.thunderplus.nativetest.OutDevices.Raw
import org.json.JSONArray
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

// n1/android-devices: the pure parts of the Android audio output (OutDevices.kt): ids, rows in the desktop's dev.list shape, the plan of a dev.open and the hot-plug rule.
class OutDevicesTest {
    private val spk = Raw(3, 2, "", 2, emptyList())
    private val usb = Raw(37, 11, "Cranborne 500R8", 8, listOf(96000, 48000, 44100))
    private val bt = Raw(41, 8, "WH-1000XM5", 2, listOf(48000))

    @Test fun idsRoundTripAndKeepTheDefaultAtZero() {
        assertEquals("out:03", OutDevices.idOf(3)); assertEquals("out:25", OutDevices.idOf(37)); assertEquals("out:00", OutDevices.idOf(0)); assertEquals("out:0001", OutDevices.idOf(256))
        for (v in listOf(0, 1, 3, 37, 255, 256, 65535, 70000, 16777216, 0x7fffffff)) assertEquals(v, OutDevices.parseId(OutDevices.idOf(v)))
        assertEquals(0, OutDevices.parseId(""))          // the page's "" is the default
        assertEquals(0, OutDevices.parseId("out:00"))
        assertNull(OutDevices.parseId("in:25")); assertNull(OutDevices.parseId("out:")); assertNull(OutDevices.parseId("out:2")); assertNull(OutDevices.parseId("out:zz")); assertNull(OutDevices.parseId("out:0000000000"))
    }

    @Test fun rowsAreTheDesktopsShape() {
        val rows = OutDevices.rows(listOf(spk, usb, bt))
        assertEquals(4, rows.length())
        val d = rows.getJSONObject(0)   // the system default comes first and is the row the page's out "" lands on
        assertEquals("out:00", d.getString("outId")); assertTrue(d.getBoolean("isDefaultOut")); assertEquals(listOf(44100, 48000), ints(d.getJSONArray("rates")))
        val u = rows.getJSONObject(2)
        assertEquals("out:25", u.getString("id")); assertEquals("out:25", u.getString("outId")); assertTrue(u.isNull("inId")); assertEquals("USB audio device (Cranborne 500R8)", u.getString("name"))
        assertEquals("aaudio", u.getString("backend")); assertEquals(8, u.getInt("outputs")); assertEquals(8, u.getInt("outs")); assertEquals(0, u.getInt("inputs")); assertEquals(0, u.getInt("ins"))
        assertEquals(listOf(44100, 48000, 96000), ints(u.getJSONArray("rates"))); assertFalse(u.getBoolean("isDefaultOut")); assertFalse(u.getBoolean("isDefaultIn")); assertFalse(u.getBoolean("exclusive"))
        assertEquals("Bluetooth (WH-1000XM5)", rows.getJSONObject(3).getString("name"))
        assertEquals("Phone speaker", rows.getJSONObject(1).getString("name"))
        // exactly the fields the desktop's audioDevicesJson writes
        assertEquals(setOf("id", "inId", "outId", "name", "backend", "inputs", "outputs", "ins", "outs", "rates", "isDefaultIn", "isDefaultOut", "exclusive"), u.keySet())
    }

    @Test fun callAudioAndLoopbacksAreNotListed() {
        val rows = OutDevices.rows(listOf(Raw(5, 18, "", 1, emptyList()), Raw(6, 25, "", 2, emptyList()), Raw(7, 28, "", 2, emptyList()), spk, spk))
        assertEquals(2, rows.length())   // the default and one speaker (the duplicate id is dropped)
    }

    @Test fun noDevicesStillOffersTheDefault() {
        val rows = OutDevices.rows(emptyList())
        assertEquals(1, rows.length()); assertEquals("out:00", rows.getJSONObject(0).getString("id"))
    }

    @Test fun planNothingToDoWhenItIsAlreadyOpen() {
        val ids = setOf("out:00", "out:03", "out:25")
        assertEquals(How.NONE, OutDevices.plan("", 0, 0, ids, 0, 0, 48000).how)
        assertEquals(How.NONE, OutDevices.plan("out:25", 256, 0, ids, 37, 256, 48000).how)      // sr 0 = keep the engine's
        assertEquals(How.NONE, OutDevices.plan("out:25", 256, 48000, ids, 37, 256, 48000).how)
        assertEquals(How.NONE, OutDevices.plan("", 9000, 0, ids, 0, 0, 48000).how)               // an out-of-range buf is 0
    }

    @Test fun planAnotherDeviceOrSizeRebuildsTheStreamAnotherRateTheEngine() {
        val ids = setOf("out:00", "out:03", "out:25")
        val a = OutDevices.plan("out:25", 0, 0, ids, 0, 0, 48000); assertEquals(How.STREAM, a.how); assertEquals(37, a.id); assertFalse(a.fell)
        assertEquals(How.STREAM, OutDevices.plan("", 0, 0, ids, 37, 0, 48000).how)          // back to the default
        assertEquals(How.STREAM, OutDevices.plan("out:25", 128, 0, ids, 37, 0, 48000).how)  // a callback size
        assertEquals(How.ENGINE, OutDevices.plan("out:25", 0, 44100, ids, 37, 0, 48000).how)
        assertEquals(How.ENGINE, OutDevices.plan("", 0, 96000, ids, 0, 0, 48000).how)
    }

    @Test fun planAWantedDeviceThatIsNotThereFallsBackToTheDefault() {
        val ids = setOf("out:00", "out:03")
        val p = OutDevices.plan("out:25", 0, 0, ids, 0, 0, 48000)
        assertEquals(0, p.id); assertTrue(p.fell); assertEquals(How.NONE, p.how)    // the default already plays: nothing to rebuild, but the page is told
        val q = OutDevices.plan("out:25", 0, 0, ids, 3, 0, 48000)
        assertEquals(0, q.id); assertTrue(q.fell); assertEquals(How.STREAM, q.how)  // another device plays: it goes to the default
        val r = OutDevices.plan("nonsense", 0, 0, ids, 0, 0, 48000)
        assertEquals(0, r.id); assertTrue(r.fell)
        assertFalse(OutDevices.plan("", 0, 0, ids, 0, 0, 48000).fell)
    }

    @Test fun hotPlugRule() {
        val ids = setOf("out:00", "out:03", "out:25")
        assertFalse(OutDevices.gone(0, ids)); assertFalse(OutDevices.gone(37, ids)); assertFalse(OutDevices.gone(3, ids))
        assertTrue(OutDevices.gone(37, setOf("out:00", "out:03")))
        assertFalse(OutDevices.gone(0, emptySet()))   // the system default never counts as gone
    }

    private fun ints(a: JSONArray) = (0 until a.length()).map { a.getInt(it) }
}
