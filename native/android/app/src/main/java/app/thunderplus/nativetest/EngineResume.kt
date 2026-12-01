package app.thunderplus.nativetest

/**
 * Engine-resume (29 Nov): pure state, no Android types, JVM-tested (EngineResumeTest).
 * [lastShutdown]: why the live engine last went down and when (the debug panel says it).
 * [wantResume]: the engine went down ON ITS OWN (a failed stream rebuild, the service destroyed under a loaded page), so the next visible moment may bring it back.
 * A user's "Quit native", a task removal, the N0 test core taking over and engine.reset (which restarts itself) never set it.
 * [helloOk]: a page hello succeeded in THIS page load; a new page load clears it (a new page says hello itself).
 * Every method is synchronized: callers are the main thread, the bridge worker, the session worker and the life worker.
 */
class EngineResume {
    data class Shutdown(val reason: String, val atMs: Long)

    @Volatile var lastShutdown: Shutdown? = null
        private set
    private var want = false
    private var hello = false
    @Volatile var autoCount = 0
        private set
    @Volatile var lastAutoOk: Boolean? = null
        private set
    @Volatile var lastAutoAtMs = 0L
        private set

    /** The engine went down. [own]: on its own (see above); false clears any earlier wish (a later deliberate shutdown wins). */
    @Synchronized fun onShutdown(reason: String, nowMs: Long, own: Boolean) { lastShutdown = Shutdown(reason, nowMs); want = own }
    /** The engine was FOUND down (or ended in a way [onShutdown] did not see) and nothing recorded why: keeps an earlier real reason, else records [reason]; never changes the resume wish. */
    @Synchronized fun noteFoundDown(reason: String, nowMs: Long) { if (lastShutdown == null) lastShutdown = Shutdown(reason, nowMs) }
    /** The engine is up (any start): nothing left to resume. */
    @Synchronized fun onStarted() { want = false }
    @Synchronized fun onHelloOk() { hello = true }
    @Synchronized fun onPageStarted() { hello = false }
    /** true: an automatic start may be tried now (the caller still checks that the engine is really down). */
    @Synchronized fun eligible(): Boolean = want && hello
    @Synchronized fun onAuto(ok: Boolean, nowMs: Long) { autoCount++; lastAutoOk = ok; lastAutoAtMs = nowMs }

    /** "last engine shutdown: <reason>, <N> min ago", or "" when none yet. */
    fun shutdownLine(nowMs: Long): String { val s = lastShutdown ?: return ""; return "last engine shutdown: ${s.reason}, ${HelloLog.ago(nowMs - s.atMs)} ago" }
    fun autoLine(nowMs: Long): String {
        val ok = lastAutoOk ?: return "auto restarts: 0"
        return "auto restarts: $autoCount (last: ${if (ok) "ok" else "failed"}, ${HelloLog.ago(nowMs - lastAutoAtMs)} ago)"
    }

    companion object { val state = EngineResume() }
}
