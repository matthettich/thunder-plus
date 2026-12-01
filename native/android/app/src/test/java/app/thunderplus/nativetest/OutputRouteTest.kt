package app.thunderplus.nativetest

import android.media.AudioDeviceInfo
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

// 30 Nov: the deep ring is held while the output is Bluetooth (OutputRoute.kt); wired / speaker / USB behave as before.
class OutputRouteTest {
    @After fun reset() { OutputRoute.bluetooth = false; OutputRoute.label = "unknown" }

    @Test fun bluetoothTypesAreRecognisedByTheirNumbers() {
        for (t in listOf(8, 26, 27, 30, 23)) assertTrue("type $t", OutputRoute.isBluetoothType(t))   // A2DP, BLE headset, BLE speaker, BLE broadcast, hearing aid
        assertTrue(OutputRoute.isBluetoothType(AudioDeviceInfo.TYPE_BLUETOOTH_A2DP))
        assertTrue(OutputRoute.isBluetoothType(AudioDeviceInfo.TYPE_HEARING_AID))
    }

    @Test fun otherOutputsAreNotBluetooth() {
        for (t in listOf(AudioDeviceInfo.TYPE_BUILTIN_SPEAKER, AudioDeviceInfo.TYPE_WIRED_HEADPHONES, AudioDeviceInfo.TYPE_WIRED_HEADSET, AudioDeviceInfo.TYPE_USB_DEVICE,
            AudioDeviceInfo.TYPE_USB_HEADSET, AudioDeviceInfo.TYPE_HDMI, AudioDeviceInfo.TYPE_BLUETOOTH_SCO, 0, -1)) assertFalse("type $t", OutputRoute.isBluetoothType(t))
    }

    @Test fun nonBluetoothFloorIsAsBefore() {
        assertTrue(OutputRoute.floorOn(shown = false, liftPending = false, bluetooth = false))   // in the background: deep
        assertTrue(OutputRoute.floorOn(shown = true, liftPending = true, bluetooth = false))    // a hold / grace / focus loss still pending: deep
        assertFalse(OutputRoute.floorOn(shown = true, liftPending = false, bluetooth = false))  // shown, nothing pending: lifted
    }

    @Test fun bluetoothKeepsTheFloorOnInEveryState() {
        for (shown in listOf(true, false)) for (pending in listOf(true, false)) assertTrue(OutputRoute.floorOn(shown, pending, bluetooth = true))
    }

    @Test fun updateReportsOnlyARealChange() {
        assertFalse(OutputRoute.update(false, "speaker"))
        assertEquals("output: speaker", OutputRoute.line())
        assertTrue(OutputRoute.update(true, "Bluetooth"))
        assertTrue(OutputRoute.bluetooth)
        assertEquals("output: Bluetooth (deep ring held)", OutputRoute.line())
        assertFalse(OutputRoute.update(true, "Bluetooth"))
        assertTrue(OutputRoute.update(false, "wired headphones"))
        assertFalse(OutputRoute.floorOn(shown = true, liftPending = false, bluetooth = OutputRoute.bluetooth))   // leaving Bluetooth lifts the floor again at once
    }

    @Test fun typeNames() {
        assertEquals("speaker", OutputRoute.typeName(AudioDeviceInfo.TYPE_BUILTIN_SPEAKER))
        assertEquals("Bluetooth", OutputRoute.typeName(8))
        assertEquals("type 999", OutputRoute.typeName(999))
    }
}
