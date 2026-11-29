package app.thunderplus.nativetest

import android.content.Context
import android.util.Log

/** F4d: the render-ahead setting (ring depth in 128-frame quanta, ahead thread or direct render), kept in SharedPreferences and handed to the native engine just before each start. */
object AheadPrefs {
    private const val PREFS = "thunder_live"
    private const val KEY_AHEAD = "live_render_ahead"
    private const val KEY_QUANTA = "live_ahead_quanta"
    private const val TAG = "ThunderLive"
    const val MIN_QUANTA = 2
    const val MAX_QUANTA = 64
    const val DEFAULT_QUANTA = 4

    fun clampQuanta(q: Int) = q.coerceIn(MIN_QUANTA, MAX_QUANTA)

    /** On (the render-ahead thread) until the owner switches it off. */
    fun renderAhead(ctx: Context): Boolean = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY_AHEAD, true)
    fun setRenderAhead(ctx: Context, on: Boolean) { ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY_AHEAD, on).apply() }
    fun quanta(ctx: Context): Int = clampQuanta(ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getInt(KEY_QUANTA, DEFAULT_QUANTA))
    fun setQuanta(ctx: Context, q: Int) { ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putInt(KEY_QUANTA, clampQuanta(q)).apply() }

    /** Immediately before LiveNative.nativeStart: the stored path and depth go to the engine. A missing native function is logged, never thrown. */
    fun applyToNative(ctx: Context) {
        try { LiveNative.nativeSetRenderAhead(renderAhead(ctx)) } catch (e: Throwable) { Log.i(TAG, "render-ahead setting: n/a ($e)") }
        try { LiveNative.nativeSetAhead(quanta(ctx)) } catch (e: Throwable) { Log.i(TAG, "ahead depth: n/a ($e)") }
    }
}
