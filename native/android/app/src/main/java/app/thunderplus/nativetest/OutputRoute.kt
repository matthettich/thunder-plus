package app.thunderplus.nativetest

import android.media.AudioDeviceInfo

/**
 * 30 Nov: the current media output route, as far as the render-ahead floor cares. Bluetooth already adds 150+ ms, and on the heavy ELECTRO song the floor cannot fill fast enough when the owner switches
 * apps (a click), so while the output is Bluetooth the deep ring (LiveNative.nativeSetBackground(true)) stays on even with the app on screen. Wired / speaker / USB: unchanged.
 * Pure state + decisions (JVM-tested); the detection that feeds it is LiveSession.evalRoute, the one place that applies it is MainActivity.applyFloor.
 */
object OutputRoute {
    /** The media route is Bluetooth right now. Written on the main thread by LiveSession, read anywhere. */
    @Volatile var bluetooth = false
    /** Short name of the route for the panel: "Bluetooth", or the AudioDeviceInfo type name of the (first) output. */
    @Volatile var label = "unknown"
    /** Set by the live MainActivity (main thread): recompute and apply the floor now. null when no activity exists (then the app is not shown and the floor is already on). */
    @Volatile var floorListener: (() -> Unit)? = null

    /** A2DP, BLE headset / speaker / broadcast and hearing aids (the constants are inlined by the compiler, so older Android versions never load a missing field). */
    fun isBluetoothType(type: Int): Boolean = when (type) {
        AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, AudioDeviceInfo.TYPE_BLE_HEADSET, AudioDeviceInfo.TYPE_BLE_SPEAKER,
        AudioDeviceInfo.TYPE_BLE_BROADCAST, AudioDeviceInfo.TYPE_HEARING_AID -> true
        else -> false
    }

    /** Whether the deep ring is wanted: Bluetooth always; otherwise while the app is not shown, or while a lift is still pending (a hold, a grace, a focus loss). */
    fun floorOn(shown: Boolean, liftPending: Boolean, bluetooth: Boolean): Boolean = bluetooth || !shown || liftPending

    fun typeName(type: Int): String = when (type) {
        AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "speaker"
        AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> "earpiece"
        AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "wired headphones"
        AudioDeviceInfo.TYPE_WIRED_HEADSET -> "wired headset"
        AudioDeviceInfo.TYPE_USB_DEVICE, AudioDeviceInfo.TYPE_USB_HEADSET, AudioDeviceInfo.TYPE_USB_ACCESSORY -> "USB"
        AudioDeviceInfo.TYPE_HDMI -> "HDMI"
        AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> "Bluetooth SCO"
        else -> if (isBluetoothType(type)) "Bluetooth" else "type $type"
    }

    /** Takes a detection result; true when [bluetooth] changed. */
    fun update(isBluetooth: Boolean, newLabel: String): Boolean {
        label = newLabel
        if (isBluetooth == bluetooth) return false
        bluetooth = isBluetooth
        return true
    }

    /** The panel / COPY RESULTS text. */
    fun line(): String = if (bluetooth) "output: Bluetooth (deep ring held)" else "output: $label"
}
