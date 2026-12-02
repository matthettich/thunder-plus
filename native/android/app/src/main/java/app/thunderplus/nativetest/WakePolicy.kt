package app.thunderplus.nativetest

/**
 * 1 Dec: when the partial wake lock "ThunderPlus:play" is taken and let go (LiveSession.updateWake applies it). Pure (no android.* import): a JVM test runs it, as for OutputRoute.
 *
 * Why a lock at all (GUESS, not measured): the Fold (SM-F956U1, Android 17, ELECTRO on the speaker, screen off) ran its render-ahead ring dry 48 times under a 128 ms floor with only a mediaPlayback foreground service.
 * The service keeps the process alive and its audio running but does not keep the CPU out of its idle states or the renderer thread on the big cores; a partial wake lock is the documented way to ask for the CPU while the
 * screen is off. Whether it helps is for the owner's COPY RESULTS to say (the screen-off line shows the lock and the hidden short reads).
 *
 * Rules: held exactly while the transport plays (PLAYING or HELD) AND the live engine is up. A lock taken with a timeout is re-armed (acquire again) once it is [REARM_AFTER_MS] old, so a lock that outlives its
 * caller (a killed ticker, a service that died without detach) ends by itself after [TIMEOUT_MS] and can never leak.
 */
object WakePolicy {
    /** The timeout every acquire carries (GUESS: two minutes, four times the 30 s re-arm below, so one missed tick never lets it lapse under a playing song). */
    const val TIMEOUT_MS = 120_000L
    /** How old a held lock may get before the next decision re-arms it (GUESS). */
    const val REARM_AFTER_MS = 30_000L
    const val TAG = "ThunderPlus:play"

    enum class Act { NONE, ACQUIRE, REARM, RELEASE }

    /** [nowMs] / [heldSinceMs]: a monotonic clock in ms (SystemClock.elapsedRealtime). A clock that went backwards re-arms (never leaves a lock unexpired by mistake). */
    fun decide(playing: Boolean, engineActive: Boolean, held: Boolean, heldSinceMs: Long, nowMs: Long): Act {
        val want = playing && engineActive
        return when {
            want && !held -> Act.ACQUIRE
            want && (nowMs - heldSinceMs >= REARM_AFTER_MS || nowMs < heldSinceMs) -> Act.REARM
            !want && held -> Act.RELEASE
            else -> Act.NONE
        }
    }
}
