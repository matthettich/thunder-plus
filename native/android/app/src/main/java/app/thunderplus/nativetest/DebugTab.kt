package app.thunderplus.nativetest

import android.content.Context
import org.json.JSONObject

/** Where the last `debug.tab` value is kept (SharedPreferences in the app, a fake in the JVM tests). null = never saved. */
interface TabStore { fun saved(): Boolean?; fun save(show: Boolean) }

/**
 * The debug panel's collapsed handle ("≡", always on top of the page) is HIDDEN unless the owner turns it on: the page's Settings > App > Diagnostics tick sends {t:'debug.tab', show}, and its
 * "Open debug panel" row sends {t:'debug.open'}. Both are shell-only messages: [handle] consumes them in Bridge.onPageMessage BEFORE anything else, so they never reach ThunderHost.command (no "unknown command" log, nothing for the core).
 * The last tick value is persisted so the handle is right from launch, before the page loads; no saved value and no message = HIDDEN (an old page that never sends debug.tab keeps it hidden; [VolumeChord] is the way in then).
 * Pure state, no Android types: DebugTabTest runs it on the JVM. Main thread only.
 */
class DebugTabState(private val store: TabStore) {
    /** The tick: the collapsed handle is shown. */
    var tabShown: Boolean = store.saved() ?: false
        private set
    /** The panel is expanded (by the handle, debug.open or the volume chord). */
    var open: Boolean = false
        private set

    fun setShow(show: Boolean) { tabShown = show; store.save(show) }
    fun openPanel() { open = true }
    /** Closing returns to the tick's state: the handle is back when ticked, gone when not. */
    fun closePanel() { open = false }
    fun toggle() { open = !open }
    /** Collapsed and not ticked: the overlay is not on screen at all. */
    val overlayVisible: Boolean get() = open || tabShown
}

object DebugTab {
    const val TYPE_TAB = "debug.tab"
    const val TYPE_OPEN = "debug.open"
    private const val PREFS = "thunder_shell"
    private const val KEY = "debug_tab_shown"

    @Volatile private var st: DebugTabState? = null
    /** The overlay sets this: called on the main thread after a message changed the state. */
    @Volatile var onChange: (() -> Unit)? = null

    fun state(ctx: Context): DebugTabState = st ?: synchronized(this) {
        st ?: DebugTabState(object : TabStore {
            private val p = ctx.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            override fun saved(): Boolean? = if (p.contains(KEY)) p.getBoolean(KEY, false) else null
            override fun save(show: Boolean) { p.edit().putBoolean(KEY, show).apply() }
        }).also { st = it }
    }

    /** True when [raw] is one of the two shell messages (it has been applied to [s] and must go no further). A debug.tab without a boolean `show` is consumed and ignored. */
    fun handle(raw: String, s: DebugTabState): Boolean {
        when (BridgeTranslator.typeOf(raw)) {
            TYPE_TAB -> { val j = try { JSONObject(raw) } catch (e: Exception) { null }; if (j != null && j.opt("show") is Boolean) s.setShow(j.getBoolean("show")) }
            TYPE_OPEN -> s.openPanel()
            else -> return false
        }
        return true
    }
}

/**
 * The way in that needs no page support and cannot be hit by accident: the volume keys pressed Up, Up, Down, Down within [WINDOW_MS] (the keys still change the volume as usual; the chord only toggles the panel).
 * Pure: MainActivity feeds it key-down events with their uptime.
 */
class VolumeChord {
    private val times = ArrayList<Long>(); private val keys = ArrayList<Boolean>()   // true = up
    /** A volume key went down; true when this key completes the chord. */
    fun onKey(up: Boolean, nowMs: Long): Boolean {
        while (times.isNotEmpty() && nowMs - times[0] > WINDOW_MS) { times.removeAt(0); keys.removeAt(0) }
        times.add(nowMs); keys.add(up)
        if (keys.size > PATTERN.size) { times.removeAt(0); keys.removeAt(0) }
        if (keys == PATTERN) { times.clear(); keys.clear(); return true }
        return false
    }
    companion object { const val WINDOW_MS = 3000L; val PATTERN = listOf(true, true, false, false) }
}
