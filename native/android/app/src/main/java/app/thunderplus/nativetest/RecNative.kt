package app.thunderplus.nativetest

/** REC (c): the JNI of the audio input (rec_jni.cpp). One process-wide capture; every call is thread-safe (the capture's own mutex) and returns small JSON texts or float arrays. Never on an audio thread. */
object RecNative {
    init { System.loadLibrary("thunder_android") }
    /** Opens AND starts the input: {ok, info:{channels, sr, buf, latIn, name, id}} or {ok:false, err}. [sr] / [buf] 0 = the device's own. */
    external fun nativeRecOpen(inId: String, sr: Int, buf: Int): String
    external fun nativeRecClose()
    /** {open, lost, recording, armed, dropped, info?} */
    external fun nativeRecInfo(): String
    external fun nativeRecArm(ins: IntArray): String
    /** {ok, hostNs} (CLOCK_MONOTONIC) or {ok:false, err}. */
    external fun nativeRecStart(): String
    /** {ok, take, frames, sr, nch, hostNs0, latencyFrames, gaps, full, dropped} or {ok:false, err}. */
    external fun nativeRecStop(): String
    external fun nativeTakeMeta(take: Int): String
    /** [n] floats of channel [ch] from frame [off], or null for no such take / channel / range. */
    external fun nativeTakeData(take: Int, ch: Int, off: Long, n: Int): FloatArray?
    external fun nativeTakeFree(take: Int)
    external fun nativeRecPeaks(): FloatArray?
    /** The capture's `rec` events since the last call, one JSON object per line. */
    external fun nativeRecDrainEvents(): String
    /** dev.list rows for what miniaudio enumerates on AAudio (the system default input only), as a JSON array. */
    external fun nativeRecDevices(): String
}
