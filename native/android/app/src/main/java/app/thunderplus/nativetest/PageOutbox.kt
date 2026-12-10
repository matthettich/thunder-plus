package app.thunderplus.nativetest

/**
 * REC (c): back-pressure for what goes to the page, the desktop's rule (shell_core.cpp toPage / waitDrained, P2-6) on the Android bridge. The desktop has NO page ack: the shell counts the bytes it has handed to the UI
 * thread and not yet delivered, and a take fetch waits (on the bridge worker, between two `take.chunk` pieces) until the queue is back under half of its cap. This is the same: [Bridge.sendToPage] calls [queued] when it
 * posts a line to the main thread and [delivered] when the main thread has handed it to the web view's port, so [pending] is the bytes in flight. Same numbers as the desktop (cap 8 MiB, resume at half), same text on refusal.
 * Never on an audio or capture thread: [queued] / [delivered] run on whatever thread emits (the bridge worker, the event pump) and the main thread; [waitDrained] only on the bridge worker. A chunk is never dropped
 * here: the sender waits, or gives the take up and says so.
 */
class PageOutbox(private val maxBytes: Long = 8L shl 20) {
    private val lock = Object()
    private var bytes = 0L
    @Volatile private var up = false

    /** Bytes handed to the main thread and not yet delivered to the port. */
    val pending: Long get() = synchronized(lock) { bytes }

    /** Is there a page to read? False after [Bridge.close] / before the first attach: a take fetch gives up at once (the reader went away). */
    var reachable: Boolean
        get() = up
        set(v) { up = v; synchronized(lock) { lock.notifyAll() } }   // a waiting fetch wakes and sees the reader gone

    fun queued(n: Int) { synchronized(lock) { bytes += n } }
    fun delivered(n: Int) { synchronized(lock) { bytes = maxOf(0L, bytes - n); lock.notifyAll() } }

    /** Waits up to [ms] for the queue to drop to half the cap. True: send the next piece. False: the page is not listening (queue still full after [ms]) or is gone. */
    fun waitDrained(ms: Int): Boolean {
        val end = System.nanoTime() + ms * 1_000_000L
        synchronized(lock) {
            while (true) {
                if (!up) return false
                if (bytes <= maxBytes / 2) return true
                val left = (end - System.nanoTime()) / 1_000_000L
                if (left <= 0L) return false
                try { lock.wait(left) } catch (e: InterruptedException) { Thread.currentThread().interrupt(); return false }
            }
        }
    }

    companion object { val shared = PageOutbox() }
}
