package app.thunderplus.nativetest

// P2-5 (review package 6): the PURE half of MainActivity's / DebugOverlay's "run this off the main thread" helper (no android.* import: a JVM test runs it).
// The old helper caught Exception only and, on a throw, did nothing at all: no log, no toast, the button just seemed dead.

/** What one piece of overlay work came to. */
sealed class WorkResult<out T> {
    data class Done<T>(val value: T) : WorkResult<T>()
    /** [message] is short enough for a toast. */
    data class Failed(val message: String, val cause: Throwable) : WorkResult<Nothing>()
}

object OverlayWork {
    /**
     * Runs [work] and turns ANY Throwable (an OutOfMemoryError during a pad render too) into [WorkResult.Failed]. It does not rethrow: this runs on a background worker, where a rethrown Error would end the whole app.
     * The caller logs and toasts the failure.
     */
    fun <T> attempt(label: String, work: () -> T): WorkResult<T> =
        try { WorkResult.Done(work()) } catch (t: Throwable) { WorkResult.Failed(describe(label, t), t) }

    fun describe(label: String, t: Throwable): String {
        val why = t.message?.lineSequence()?.firstOrNull()?.trim().orEmpty()
        val s = "$label failed: " + t.javaClass.simpleName + (if (why.isEmpty()) "" else ": $why")
        return if (s.length <= MAX_TOAST) s else s.substring(0, MAX_TOAST - 1) + "…"
    }
    const val MAX_TOAST = 120
}

/** P3-4: the words for a transport call's return code (LiveEngine.play / stop). null: nothing to report. */
object TransportFailure {
    fun describe(what: String, rc: Int): String? = when (rc) {
        0 -> null
        -2 -> "$what: nothing to do (engine off or no song loaded)"
        -3 -> "$what: audio focus refused (a call or another app holds the audio)"
        else -> "$what failed (rc $rc)"
    }
}
