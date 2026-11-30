package app.thunderplus.nativetest

import android.content.Context
import android.content.Intent
import android.os.Handler
import android.os.Looper
import org.json.JSONObject
import java.util.concurrent.CopyOnWriteArrayList

/**
 * Process-wide owner of the native engine, its poller thread and the overlay's clock log.
 * Play starts the engine and the foreground service; Stop (or the notification's Stop) ends both.
 */
object ThunderHost {
    val clock = ClockLog()
    val listeners = CopyOnWriteArrayList<(String) -> Unit>()   // every core event, as JSON text
    @Volatile var sampleRate = 0
        private set
    // N1 review A4 / review P1-2 (UNVERIFIED at run time: no Android here). The core must never be destroyed while the poller may be inside it.
    // shutdown() waits for the poller; if a listener keeps it longer, the core is left alone and the poller itself ends ITS generation
    // when it leaves its loop; a new start is refused (startLocked -> -1) until then. See EngineCoordinator (JVM-tested).
    private val engine = EngineCoordinator({ NativeEngine.nativeStop() })
    private val running: Boolean get() = engine.isRunning
    private val main = Handler(Looper.getMainLooper())

    // ---- the owner's three 5-minute runs (A6) -------------------------------------------------------------------------
    const val RUN_SECONDS = 300
    val RUN_LABELS = listOf("SCREEN ON", "SCREEN OFF", "BACKGROUND")
    val results = java.util.concurrent.ConcurrentHashMap<String, RunResult>()
    @Volatile var activeRun: String? = null
        private set
    @Volatile var lastFinished: String? = null
        private set
    @Volatile private var appCtx: Context? = null
    private var lastRtPush = 0L

    /** Resets the logger and the clock cross-check, starts the pattern and times 5 minutes by AUDIO FRAMES (so a locked screen cannot stop the timer). */
    fun startRun(ctx: Context, label: String): Boolean {   // may wait for the live engine's shutdown: call it OFF the main thread (MainActivity does)
        if (!ensureRunning(ctx)) return false
        NativeEngine.nativeRtReset(); clock.reset()
        activeRun = label; results.remove(label); lastFinished = null
        synchronized(this) { NativeEngine.nativePost("{\"t\":\"play\"}") }   // N1 A4: one producer at a time (command() is @Synchronized too)
        return true
    }

    /** RESET: ends the current run without keeping it, stops the sound, clears the logger. */
    fun resetRun(ctx: Context) {
        activeRun = null; lastFinished = null
        if (running) command(ctx, "{\"t\":\"stop\"}")
        NativeEngine.nativeRtReset(); clock.reset()
    }

    private fun checkRun() {
        val label = activeRun ?: return
        val rt = Rt.now()
        if (rt.pending || rt.elapsedS < RUN_SECONDS) return
        results[label] = RunResult(label, rt.pass, rt.numbers(), clock.lastLine())
        lastFinished = label; activeRun = null
        appCtx?.let { c -> main.post { command(c, "{\"t\":\"stop\"}") } }
    }

    /** NOT on the main thread when the live engine may be up: the live engine's nativeShutdown can wait behind a project load. It is awaited HERE, before ThunderHost's lock is taken (the worker needs that lock to start).
     *  A4 (verifier): a live start can slip in between that wait and the lock: then the lock is released and the wait is done again (3 rounds at most), so the N0 core never opens the output beside the live one. */
    fun ensureRunning(ctx: Context): Boolean {
        for (round in 0 until 3) {
            if (!running) LiveEngine.shutdownAndWait()   // N2 H1a: the live host and the N0 test core would both open the output
            if (!running) engine.awaitSettled(300)       // P1-2: an abandoned poller still owes its stop (outside the lock; it never needs ours)
            when (startLocked(ctx)) { 1 -> return true; 0 -> return false }
        }
        return false
    }

    private fun ensureRunningLocked(ctx: Context): Boolean = startLocked(ctx) == 1

    /** 1: running; 0: the core did not start; -1: the live engine is (being) started again, or an abandoned poller has not stopped its core yet: the caller waits OUTSIDE this lock and retries. */
    @Synchronized private fun startLocked(ctx: Context): Int {
        if (running) return 1
        if (LiveEngine.isUpOrStarting()) { LiveEngine.shutdown("N0 test core took over"); return -1 }
        val r = engine.begin("thunder-poller", {
            val sr = NativeEngine.nativeStart()
            if (sr <= 0) false else { sampleRate = sr; appCtx = ctx.applicationContext; clock.reset(); true }
        }, { gen -> pollLoop(gen) })
        when (r) {
            EngineCoordinator.Begin.BUSY -> return -1
            EngineCoordinator.Begin.FAILED -> return 0
            else -> {}
        }
        try { ctx.startForegroundService(Intent(ctx, ThunderService::class.java).putExtra(ServiceMode.EXTRA, ServiceMode.TEST.extra)) } catch (e: Exception) { /* engine still runs; the owner is told by the overlay */ }
        return 1
    }

    private fun pollLoop(gen: Long) {
        while (engine.isActive(gen)) {
            var any = false
            while (engine.isActive(gen)) {
                val s = NativeEngine.nativePoll() ?: break
                any = true
                clock.onEvent(s)
                for (l in listeners) l(s)
            }
            val now = System.nanoTime()
            if (now - lastRtPush > 250_000_000L) {
                lastRtPush = now
                checkRun()
                val snap = NativeEngine.nativeRtSnapshot()
                if (snap.isNotEmpty()) { val ev = snap.replaceFirst("{", "{\"t\":\"rtlog\","); for (l in listeners) l(ev) }   // the bridge's view of the logger
            }
            if (!any) try { Thread.sleep(5) } catch (e: InterruptedException) { }
        }
        // the generation's stop (if shutdown() abandoned it) is done by EngineCoordinator when this returns
    }

    /** Ends the engine. Safe to call twice. */
    @Synchronized fun shutdown() = engine.shutdown()   // same lock as startLocked / commandLocked, as before

    /** Stops the foreground service, whose onDestroy ends the engine. */
    fun stop(ctx: Context) {
        ctx.stopService(Intent(ctx, ThunderService::class.java))
        shutdown()
    }

    val isRunning: Boolean get() = engine.isRunning

    /** A command from the page or the overlay (JSON text). `open` / `close` / `play` / `stop` also manage the engine and service. */
    fun command(ctx: Context, json: String): Boolean {
        if (!running) {   // A8 (verifier): the parsed `t`, not a substring of the payload (a name or title that contains "play" must not end the live engine)
            val t = try { JSONObject(json).optString("t") } catch (e: Exception) { "" }
            if ((t == "open" || t == "play") && !ensureRunning(ctx)) return false   // waits for the live shutdown before the lock, see ensureRunning
        }
        return commandLocked(ctx, json)
    }

    @Synchronized private fun commandLocked(ctx: Context, json: String): Boolean {
        val t = try { JSONObject(json).optString("t") } catch (e: Exception) { return false }
        return when (t) {
            "open" -> ensureRunningLocked(ctx)
            "close" -> { main.post { stop(ctx) }; true }
            "play" -> ensureRunningLocked(ctx) && NativeEngine.nativePost(json)
            "stop" -> { NativeEngine.nativePost(json); main.postDelayed({ stop(ctx) }, 150); true }
            else -> running && NativeEngine.nativePost(json)
        }
    }
}
