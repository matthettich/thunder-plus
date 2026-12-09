package app.thunderplus.nativetest

/**
 * Review P1-2: the engine generation + poller hand-over, as plain Kotlin (no android.*), so the JVM can test it.
 *
 * Every successful [begin] is one GENERATION: its poller thread is bound to that generation number. [shutdown] ends the
 * generation. If its poller is still inside a listener after [joinMs], the core is NOT destroyed under it: the generation is
 * marked ABANDONED and the poller itself calls `stopNative(gen)` when it leaves its loop. A poller can only ever stop its own
 * generation, and there is no `isAlive` re-check (the "has the poller finished" fact is [exitedGen], written under [state]).
 *
 * The rule for the single native core (N0 NativeEngine): while a generation is abandoned, [begin] returns [Begin.BUSY]
 * (the caller retries, ThunderHost.startLocked's -1), because a second poller on the same native instance would be destroyed
 * by the abandoned one's eventual stop. The abandoned poller stops its own generation, clears the mark, and starts proceed.
 *
 * Locks: [ops] serialises begin/shutdown (and may be held across the join); [state] guards the poller's bookkeeping and is
 * never held across a wait, so the exiting poller never waits behind a shutdown that is joining it.
 */
class EngineCoordinator(private val stopNative: (gen: Long) -> Unit, private val joinMs: Long = 2000L) {
    enum class Begin { STARTED, ALREADY, BUSY, FAILED }

    private val ops = Any()
    private val state = Object()
    @Volatile private var running = false
    @Volatile private var current = 0L
    private var poller: Thread? = null
    private var exitedGen = 0L      // state: highest generation whose poller has left its loop
    private var abandonedGen = 0L   // state: a generation whose stop is owed by its poller (0: none)

    val isRunning: Boolean get() = running
    val generation: Long get() = current

    /** Poller loop condition: still the live generation and not shut down. */
    fun isActive(gen: Long): Boolean = running && current == gen

    fun hasAbandoned(): Boolean = synchronized(state) { abandonedGen != 0L }

    /** Waits (up to [ms]) until no abandoned generation is pending. Call outside any lock the poller's listeners may need. */
    fun awaitSettled(ms: Long): Boolean {
        val end = System.nanoTime() + ms * 1_000_000L
        synchronized(state) {
            while (abandonedGen != 0L) {
                val left = (end - System.nanoTime()) / 1_000_000L
                if (left <= 0) return false
                try { state.wait(left) } catch (e: InterruptedException) { Thread.currentThread().interrupt(); return false }
            }
            return true
        }
    }

    /** [startNative] opens the core (true on success); [loop] is the poller body for the new generation. */
    fun begin(name: String, startNative: () -> Boolean, loop: (gen: Long) -> Unit): Begin = synchronized(ops) {
        if (running) return Begin.ALREADY
        synchronized(state) { if (abandonedGen != 0L) return Begin.BUSY }   // the old stop has not happened yet: never two pollers on one core
        if (!startNative()) return Begin.FAILED
        val gen = current + 1
        val t: Thread
        try {
            t = Thread({ try { loop(gen) } finally { onExit(gen) } }, name)
            current = gen
            running = true
            poller = t
            t.start()   // NAT-038: an OutOfMemoryError ("unable to create native thread") lands below
        } catch (e: Throwable) {
            // the poller never ran: undo the publication, close the core this call opened, and report a plain failure (never a half-started coordinator)
            running = false
            poller = null
            current = gen - 1
            try { stopNative(gen) } catch (e2: Throwable) { }
            return Begin.FAILED
        }
        Begin.STARTED
    }

    private fun onExit(gen: Long) {
        synchronized(state) {
            exitedGen = gen
            if (abandonedGen == gen) {   // shutdown() gave up waiting for this generation: the poller is out of the core now
                try { stopNative(gen) } finally { abandonedGen = 0L; state.notifyAll() }
            }
        }
    }

    /** Ends the current generation. Safe to call twice. */
    fun shutdown() = synchronized(ops) {
        if (!running) return
        running = false
        val gen = current
        val p = poller
        poller = null
        try { p?.join(joinMs) } catch (e: InterruptedException) { Thread.currentThread().interrupt() }
        synchronized(state) {
            if (exitedGen >= gen) stopNative(gen)   // the poller is out: nobody is inside the core
            else abandonedGen = gen                  // still inside a listener: it stops this generation itself when it leaves
        }
    }
}
