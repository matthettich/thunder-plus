package app.thunderplus.nativetest

/** REC (c): what to do when the page needs the microphone (RecInput.kt). Pure, so the JVM tests run it. */
enum class MicAsk { GO, ASK, WAIT }

object MicPolicy {
    const val MIC_TEXT = "Allow the microphone in Android Settings > Apps > Thunder Plus > Permissions"
    /** A request older than this is taken as gone (the dialog was dismissed without an answer reaching us). */
    const val STALE_MS = 30_000L

    /** [granted] the permission now; [pending] a request is on screen; [askedAtMs] / [nowMs] the clock. Never waits: the page retries. */
    fun decide(granted: Boolean, pending: Boolean, askedAtMs: Long, nowMs: Long): MicAsk =
        if (granted) MicAsk.GO else if (pending && nowMs - askedAtMs in 0 until STALE_MS) MicAsk.WAIT else MicAsk.ASK

    /** True when the foreground service may carry the microphone type: an input is open (or opening), the permission is granted, Android 11+ (the type's constant exists from API 30; 14+ also needs the app in the foreground, which the caller's try/catch covers). */
    fun fgsMic(inputOpen: Boolean, granted: Boolean, sdk: Int): Boolean = inputOpen && granted && sdk >= 30

    /** The refusal text for an ask that did not go. ASK: the prompt was just shown (or the system will not show it again: the text then says where to allow it). */
    fun text(a: MicAsk): String = when (a) {
        MicAsk.GO -> ""
        MicAsk.ASK -> "$MIC_TEXT (a permission prompt was just shown: allow it, then try again)"
        MicAsk.WAIT -> "$MIC_TEXT (waiting for your answer to the microphone prompt)"
    }
}
