package app.thunderplus.nativetest

/**
 * Review P2-3: owns the LiveBridge event-pump schedule. One lock guards the handle; every schedule has an id, and a tick may
 * cancel only the schedule it belongs to, so a stale tick (from before reset()) can never cancel the schedule started after it.
 * [schedule] starts the periodic task and returns its cancel action.
 */
class PumpScheduler(private val schedule: (Runnable) -> () -> Unit) {
    private val lock = Any()
    private var cancel: (() -> Unit)? = null
    private var id = 0L

    val isScheduled: Boolean get() = synchronized(lock) { cancel != null }

    /** Starts the schedule unless one is live. [tick] returns false when the pump is no longer needed (it then ends ITS schedule). */
    fun start(tick: () -> Boolean) {
        synchronized(lock) {
            if (cancel != null) return
            val mine = ++id
            cancel = schedule(Runnable {
                if (!isCurrent(mine)) return@Runnable
                if (!tick()) stopIf(mine)
            })
        }
    }

    /** Ends the live schedule, if any. */
    fun stop() { synchronized(lock) { cancel?.invoke(); cancel = null; id++ } }

    private fun isCurrent(mine: Long) = synchronized(lock) { id == mine && cancel != null }

    private fun stopIf(mine: Long) { synchronized(lock) { if (id == mine) { cancel?.invoke(); cancel = null } } }
}
