package app.thunderplus.nativetest

import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.graphics.Color
import android.graphics.Rect
import android.graphics.Typeface
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.webkit.WebViewCompat
import java.util.concurrent.Executors

/**
 * P3-2 (review package 6): the dark debug / test panel, moved out of MainActivity into its own view. It is NOT debug-only: the owner reads test results off it on release and beta APKs (COPY RESULTS), so it is built in every
 * build, looks and behaves as before. What changed: collapse hides an explicit list of views ([panel]) instead of asking the layout for a child by index.
 *
 * [loadPage] opens a page of the bundled assets in the WebView; [checkUpdate] runs the "new build" check (both stay in the activity, which owns the WebView).
 */
class DebugOverlay(private val act: Activity, private val loadPage: (String) -> Unit, private val checkUpdate: (Boolean) -> Unit) : LinearLayout(act) {
    private val ui = Handler(Looper.getMainLooper())
    private val green = Color.rgb(40, 200, 90)
    private val red = Color.rgb(235, 60, 60)

    private val verdict: TextView
    private val readout: TextView
    private val runLines: TextView
    private val resultsBox: TextView
    private val midiLine: TextView   // U36 T9: debug MIDI out
    private val liveLine: TextView   // N2 H1a: the live engine's status
    private val handle: Button
    /** Everything the handle shows and hides: the explicit list collapse works on (P3-2). */
    private val panel = ArrayList<View>()
    private var collapsed = true
    private val tab = DebugTab.state(act)

    /** P2-5: one worker for the overlay's slow button actions (a tap used to start a new Thread). */
    private val worker = Executors.newSingleThreadExecutor { Thread(it, "thunder-overlay-work").also { t -> t.isDaemon = true } }

    private fun mmss(s: Double): String { val t = s.toInt(); return String.format(java.util.Locale.US, "%d:%02d", t / 60, t % 60) }

    private fun btn(label: String, onClick: (View) -> Unit) = Button(act).apply {
        text = label; isAllCaps = false; setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f); setPadding(12, 0, 12, 0); minHeight = 0; minimumHeight = 0
        setOnClickListener { onClick(it) }
        layoutParams = LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f)
    }

    /**
     * ANR fix (25 Nov): starting the N0 test core waits for the live engine's shutdown, which can sit behind a project load: [work] runs on the overlay's worker, [done] on the main thread.
     * P2-5: a throw (any Throwable) is logged and shown as a toast, never swallowed.
     */
    private fun <T> off(label: String, work: () -> T, done: (T) -> Unit) {
        worker.execute {
            when (val r = OverlayWork.attempt(label, work)) {
                is WorkResult.Done -> ui.post { done(r.value) }
                is WorkResult.Failed -> {
                    Log.i(TAG, r.message, r.cause)
                    ui.post { Toast.makeText(act, r.message, Toast.LENGTH_LONG).show() }
                }
            }
        }
    }

    private fun setCollapsed(c: Boolean) {
        collapsed = c
        for (v in panel) v.visibility = if (c) View.GONE else View.VISIBLE
        setBackgroundColor(if (c) Color.TRANSPARENT else Color.argb(235, 0, 0, 0)); handle.text = if (c) "≡" else "Hide panel"
        handle.setTextSize(TypedValue.COMPLEX_UNIT_SP, if (c) 18f else 10f)   // 1 Dec: the collapsed glyph was 10 sp on a 14 dp strip
        applyPlacement()
        applyVisibility()
    }

    /** The tick (DebugTab.kt): collapsed and not ticked, the overlay is not on screen at all; a debug.open or the volume chord expands it anyway, and closing it returns to the tick's state. */
    private fun applyVisibility() { tab.apply { if (collapsed) closePanel() else openPanel() }; visibility = if (tab.overlayVisible) View.VISIBLE else View.GONE }

    /** debug.tab / debug.open / the volume chord: main thread. */
    fun onDebugTabChanged() { if (tab.open == collapsed) setCollapsed(!tab.open) else applyVisibility() }
    /** The volume chord: expand when closed, close when open. */
    fun toggleFromChord() { setCollapsed(!collapsed) }

    /**
     * Collapsed: only a small tab (48dp x 48dp since 1 Dec, was 14dp x 56dp: the owner could not hit it on the Fold; 48 dp is the Material minimum for a touch target; a "≡" glyph, 18 sp, was 10 sp) on the LEFT edge, vertically centred, inside the content area (no negative margins, so nothing clips it), clear of the top tab row and of the pad EDIT button (bottom right).
     * It covers 34 dp more of the page's left edge than before and no more height (56 -> 48). The strip is also excluded from the system's BACK gesture (onLayout below): a 14 dp tab sat wholly inside the gesture zone at the screen edge.
     * Open: the full-width panel from the top, as before; Hide / the tab closes it.
     */
    private fun applyPlacement() {
        val c = collapsed; val d = act.resources.displayMetrics.density
        setPadding(if (c) 0 else 8, if (c) 0 else 4, if (c) 0 else 8, if (c) 0 else 4)
        (layoutParams as? FrameLayout.LayoutParams)?.let { lp ->
            lp.width = if (c) ViewGroup.LayoutParams.WRAP_CONTENT else ViewGroup.LayoutParams.MATCH_PARENT
            lp.height = ViewGroup.LayoutParams.WRAP_CONTENT
            lp.gravity = if (c) Gravity.START or Gravity.CENTER_VERTICAL else Gravity.TOP
            lp.topMargin = 0
            layoutParams = lp
        }
        (handle.layoutParams as? LayoutParams)?.let { hp ->
            hp.width = if (c) (48 * d).toInt() else ViewGroup.LayoutParams.WRAP_CONTENT
            hp.height = if (c) (48 * d).toInt() else ViewGroup.LayoutParams.WRAP_CONTENT
            handle.layoutParams = hp
        }
        handle.alpha = if (c) 0.6f else 0.55f
        handle.setPadding(if (c) 0 else 12, 0, if (c) 0 else 12, 0)
    }

    /** 1 Dec: while collapsed, the tab's whole rectangle is kept out of the system's back gesture (API 29+, the app's minSdk; the system allows at most 200 dp of height per edge: this is 48). Set in onLayout, as the platform documents. */
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        super.onLayout(changed, l, t, r, b)
        systemGestureExclusionRects = if (collapsed) listOf(Rect(0, 0, r - l, b - t)) else emptyList()
    }

    private fun row(vararg v: View) = LinearLayout(act).apply { orientation = HORIZONTAL; v.forEach { addView(it) } }

    init {
        orientation = VERTICAL; setBackgroundColor(Color.argb(235, 0, 0, 0)); setPadding(8, 4, 8, 4)
        // SCREENOFF-NOTES 3: the dark debug panel (its big "ready" line, the buttons) sat over the bottom of the page and over the keyboard's field. It now starts COLLAPSED to one small handle; the handle opens it, Hide closes it.
        handle = Button(act).apply { text = "≡"; isAllCaps = false; setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f); setPadding(0, 0, 0, 0); minHeight = 0; minimumHeight = 0; minWidth = 0; minimumWidth = 0; alpha = 0.6f
            layoutParams = LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { gravity = Gravity.CENTER_HORIZONTAL } }
        handle.setOnClickListener { setCollapsed(!collapsed) }
        val runRow = row(*ThunderHost.RUN_LABELS.map { l ->
            btn("$l 5 min") { off("$l run", { ThunderHost.startRun(act, l) }) { ok -> if (!ok) Toast.makeText(act, "Audio did not start", Toast.LENGTH_LONG).show() } }
        }.toTypedArray())
        val ctlRow = row(
            btn("RESET") { ThunderHost.resetRun(act); resultsBox.text = "" },
            btn("COPY RESULTS") { copyResults() },
            btn("Bridge test") { loadPage("bridge-test.html") },
            btn("App") { loadPage("index.html") },
            btn("Hide") { setCollapsed(true) })
        // U36 T9 DEBUG (no live song host yet): MIDI out test = two bars of notes + MIDI clock to port A through the real scheduler / pump / sink; "MIDI A: next" picks the device.
        val midiRow = row(
            btn("MIDI out test") { off("MIDI out test", { MidiPorts.get(act).runTest(act) }) { midiLine.text = it } },
            btn("MIDI A: next device") { midiLine.text = MidiPorts.get(act).cycleA() },
            btn("COPY MIDI") {
                val t = MidiPorts.get(act).statusText()
                try { (act.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("MIDI out", t)); Toast.makeText(act, "MIDI status copied", Toast.LENGTH_SHORT).show() }
                catch (e: Exception) { Toast.makeText(act, "The clipboard refused", Toast.LENGTH_LONG).show() }
            })
        // N2 H1a: the LIVE engine (thunder_live_*): the bundled ELECTRO, its pads rendered by the core, played through the foreground service. The N0 runs above are untouched.
        val liveRow = row(
            btn("Play bundled song natively (test path)") { playBundledNatively() },
            btn("Stop (native)") { LiveEngine.async { LiveEngine.stop() } },
            btn("A5 gate 10 min (native)") { startNativeGate() },
            btn("Quit native") { LiveEngine.async { LiveEngine.quit(act.applicationContext) } })
        // N2 H4: the owner's "new build" check (UpdateCheck.kt): ONE request, only on this button, or at start-up when the owner switched it on here (default off)
        val updRow = row(
            btn("Check for new build") { checkUpdate(true) },
            btn(if (UpdateCheck.checkOnStart(act)) "Check at start: ON" else "Check at start: off") { v ->
                val on = !UpdateCheck.checkOnStart(act); UpdateCheck.setCheckOnStart(act, on); (v as Button).text = if (on) "Check at start: ON" else "Check at start: off" })
        // F4d: the render-ahead depth (takes effect at once) and path (takes effect at the next engine start); both kept in AheadPrefs
        fun aheadStep(d: Int) { val q = AheadPrefs.clampQuanta(AheadPrefs.quanta(act) + d); AheadPrefs.setQuanta(act, q); try { LiveNative.nativeSetAhead(q) } catch (e: Throwable) { Log.i(TAG, "ahead depth: n/a ($e)") }; render() }
        fun renderLabel(on: Boolean) = if (on) "Render: ahead" else "Render: direct"   // after a tap: "(next start)", either way: a running engine keeps its path
        val aheadRow = row(
            btn("Ahead \u2212") { aheadStep(-1) },
            btn("Ahead +") { aheadStep(1) },
            btn(renderLabel(AheadPrefs.renderAhead(act))) { v ->
                val on = !AheadPrefs.renderAhead(act); AheadPrefs.setRenderAhead(act, on); try { LiveNative.nativeSetRenderAhead(on) } catch (e: Throwable) { Log.i(TAG, "render-ahead setting: n/a ($e)") }; (v as Button).text = renderLabel(on) + " (next start)" })
        liveLine = TextView(act).apply { setTextColor(Color.rgb(255, 200, 120)); typeface = Typeface.MONOSPACE; setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f); text = "native live engine: off" }
        midiLine = TextView(act).apply { setTextColor(Color.rgb(120, 220, 255)); typeface = Typeface.MONOSPACE; setTextSize(TypedValue.COMPLEX_UNIT_SP, 9f); text = "MIDI out: -" }
        verdict = TextView(act).apply { setTextColor(Color.WHITE); setTextSize(TypedValue.COMPLEX_UNIT_SP, 26f); typeface = Typeface.DEFAULT_BOLD; text = "ready" }
        readout = TextView(act).apply { setTextColor(Color.WHITE); typeface = Typeface.MONOSPACE; setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f) }
        runLines = TextView(act).apply { setTextColor(Color.LTGRAY); typeface = Typeface.MONOSPACE; setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f) }
        resultsBox = TextView(act).apply { setTextColor(Color.YELLOW); typeface = Typeface.MONOSPACE; setTextSize(TypedValue.COMPLEX_UNIT_SP, 9f); setTextIsSelectable(true); visibility = View.GONE }
        val results = ScrollView(act).apply { addView(resultsBox); layoutParams = LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, (120 * act.resources.displayMetrics.density).toInt()) }
        panel.addAll(listOf(verdict, readout, runLines, runRow, ctlRow, midiRow, midiLine, liveRow, liveLine, aheadRow, updRow, results))
        addView(handle); panel.forEach { addView(it) }
        DebugTab.onChange = { ui.post { onDebugTabChanged() } }
        setCollapsed(true)
    }

    /** The 500 ms refresh of the panel's texts (MainActivity's timer calls it). One engine status read per call (P2-9: [LiveEngine.statusText] reads the status once and the tuner once). */
    fun render() {
        val running = ThunderHost.isRunning
        val rt = Rt.now()
        val active = ThunderHost.activeRun
        val done = ThunderHost.lastFinished?.let { ThunderHost.results[it] }
        // the big line: a finished run's verdict stays until the next run or RESET
        if (active != null) {
            val live = !rt.pending && rt.elapsedS >= 2
            verdict.setTextColor(if (!live) Color.WHITE else if (rt.pass) green else red)
            verdict.text = "RUNNING $active  ${mmss(if (rt.pending) 0.0 else rt.elapsedS)} / ${mmss(ThunderHost.RUN_SECONDS.toDouble())}" + if (live) (if (rt.pass) "  (so far OK)" else "  (so far FAIL)") else ""
        } else if (done != null) {
            verdict.setTextColor(if (done.pass) green else red)
            verdict.text = "${done.label}: ${if (done.pass) "PASS" else "FAIL"}"
        } else {
            verdict.setTextColor(Color.WHITE)
            verdict.text = if (running) "PLAYING (free run)" else "ready"
        }
        val shown = done?.numbers ?: if (!rt.pending && rt.frames > 0) rt.numbers() else "-"
        readout.text = shown + "\ncross-check (core clock events): " + (done?.crossCheck ?: ThunderHost.clock.lastLine()) +
            (if (running) "\n" + PanelText.audio(ThunderHost.sampleRate, LiveEngine.sampleRate, LiveEngine.active, NativeEngine.nativeInfo()) + "  " + OutputRoute.line() else "")
        runLines.text = ThunderHost.RUN_LABELS.joinToString("\n") { l ->
            val r = ThunderHost.results[l]
            "$l: " + (if (r == null) (if (l == active) "running" else "not run yet") else (if (r.pass) "PASS" else "FAIL"))
        }
        liveLine.text = LiveEngine.statusText()
        if (midiLine.visibility == View.VISIBLE) midiLine.text = MidiPorts.get(act).statusText()
    }

    /** N2 H1a: start the live engine, render ELECTRO's pads with the core, publish, play. All on a worker thread (the pad render takes seconds). */
    private fun playBundledNatively() {
        val started = LiveEngine.async {
            val r = LiveEngine.loadAsset(act.applicationContext, LiveEngine.BUNDLED_SONG)
            val rc = if (r.ok) LiveEngine.play() else r.rc
            ui.post { Toast.makeText(act, if (r.ok && rc == 0) r.summary() else "native play failed: " + r.summary() + " play rc $rc", Toast.LENGTH_LONG).show() }
        }
        if (!started) Toast.makeText(act, "The native engine is busy loading", Toast.LENGTH_SHORT).show()
    }

    /** N2 H1c: the A5 timing gate on the live callback: WORKPLAN H1 "1.00 +- 0.1 % for 10 minutes". Loads the bundled song when nothing is loaded, plays it (again when it ends), judges after 600 s of AUDIO frames. */
    private fun startNativeGate() {
        val started = LiveEngine.async {
            if (LiveEngine.loaded == null) { val r = LiveEngine.loadAsset(act.applicationContext, LiveEngine.BUNDLED_SONG); if (!r.ok) { ui.post { Toast.makeText(act, "gate: " + r.summary(), Toast.LENGTH_LONG).show() }; return@async } }
            val rc = LiveEngine.startGate()
            ui.post { Toast.makeText(act, if (rc == 0) "A5 gate started: 10 minutes, any screen state" else "gate did not start (rc $rc)", Toast.LENGTH_LONG).show() }
        }
        if (!started) Toast.makeText(act, "The native engine is busy loading", Toast.LENGTH_SHORT).show()
    }

    /** All three runs as text: on the clipboard, and in the selectable box under the buttons in case the clipboard is refused. */
    private fun copyResults() {
        val wv = WebViewCompat.getCurrentWebViewPackage(act)
        val sb = StringBuilder("Thunder Plus native N0: clock test results\n")
        sb.append("app: ${BuildConfig.VERSION_NAME} (build ${BuildConfig.BUILD_NUMBER}, ${BuildConfig.CHANNEL})\n")
        sb.append("device: ${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT}), WebView ${wv?.versionName}\n")
        sb.append(PanelText.audio(ThunderHost.sampleRate, LiveEngine.sampleRate, LiveEngine.active, NativeEngine.nativeInfo())).append("  ").append(OutputRoute.line()).append('\n')
        sb.append(WebFiles.Stats.line()).append('\n')
        sb.append("PASS = ratio within +-1000 ppm (1.0000 +- 0.001 s per second), 0 underruns, 0 late callbacks; the first second of each run is left out.\n")
        for (l in ThunderHost.RUN_LABELS) {
            val r = ThunderHost.results[l]
            sb.append("\n$l 5 min: ").append(if (r == null) "NOT RUN" else if (r.pass) "PASS" else "FAIL").append('\n')
            if (r != null) sb.append("  ").append(r.numbers).append("\n  cross-check (core clock events): ").append(r.crossCheck).append('\n')
        }
        sb.append("\nnative live engine (H1c): ").append(LiveEngine.gate.line()).append('\n')
        sb.append("\n").append(LiveEngine.statusText()).append('\n')
        val text = sb.toString()
        resultsBox.text = text; resultsBox.visibility = View.VISIBLE
        try {
            (act.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("N0 results", text))
            Toast.makeText(act, "Copied. The same text is in the yellow box below.", Toast.LENGTH_LONG).show()
        } catch (e: Exception) {
            Toast.makeText(act, "The clipboard refused: select the yellow text and copy it by hand.", Toast.LENGTH_LONG).show()
        }
    }

    private companion object { const val TAG = "ThunderOverlay" }
}
