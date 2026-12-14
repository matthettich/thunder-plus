package app.thunderplus.nativetest

import android.app.Activity
import android.webkit.WebView
import androidx.core.util.Consumer
import androidx.window.layout.FoldingFeature
import androidx.window.layout.WindowInfoTracker
import androidx.window.layout.WindowLayoutInfo
import androidx.window.java.layout.WindowInfoTrackerCallbackAdapter
import java.util.Locale

/** The geometry and JSON for the page's `window.tpSetFold(...)` (the web app's "Flex with Arrange" layout). Pure, so the JVM tests can run it. */
object FoldPosture {
    /** The argument of `tpSetFold`: `{posture,orientation,top,bottom}` or `null`. [topPx] / [bottomPx] are the hinge band in WINDOW pixels; [webViewTopInWindowPx] is the WebView's top
     *  in the same window (getLocationInWindow), [density] is the display density (CSS px = device px / density; the WebView's CSS px follow the system density here). */
    fun json(half: Boolean?, horizontal: Boolean, topPx: Int, bottomPx: Int, webViewTopInWindowPx: Int, density: Float): String {
        if (half == null) return "null"
        val d = if (density > 0f) density else 1f
        fun css(px: Int) = String.format(Locale.ROOT, "%.1f", (px - webViewTopInWindowPx) / d)
        return "{\"posture\":\"${if (half) "half" else "flat"}\",\"orientation\":\"${if (horizontal) "horizontal" else "vertical"}\",\"top\":${css(topPx)},\"bottom\":${css(bottomPx)}}"
    }

    /** The first FoldingFeature of [info] as the page's JSON; "null" if there is none. */
    fun jsonFor(info: WindowLayoutInfo, webView: WebView): String {
        val f = info.displayFeatures.filterIsInstance<FoldingFeature>().firstOrNull() ?: return "null"
        val loc = IntArray(2)
        webView.getLocationInWindow(loc)
        val half = f.state == FoldingFeature.State.HALF_OPENED
        val horizontal = f.orientation == FoldingFeature.Orientation.HORIZONTAL
        return json(half, horizontal, f.bounds.top, f.bounds.bottom, loc[1], webView.resources.displayMetrics.density)
    }

    private fun send(webView: WebView, json: String) = webView.evaluateJavascript("window.tpSetFold&&window.tpSetFold($json)", null)

    /** Follows the fold for the Activity's whole life (it is not re-created on a fold, android:configChanges). Call [resend] from onPageFinished; [stop] from onDestroy. */
    class Tracker(private val activity: Activity, private val webView: WebView) {
        private val adapter = WindowInfoTrackerCallbackAdapter(WindowInfoTracker.getOrCreate(activity))
        private var last: WindowLayoutInfo? = null
        private val listener = Consumer<WindowLayoutInfo> { info -> last = info; resend() }

        fun start() = adapter.addWindowLayoutInfoListener(activity, { it.run() }, listener)   // the callback is delivered on the main thread (the executor runs it inline)
        fun stop() = adapter.removeWindowLayoutInfoListener(listener)

        /** Sends the last known state (the page may finish loading after the first event). Nothing yet = nothing sent: the page's own default is "no fold". */
        fun resend() { last?.let { send(webView, jsonFor(it, webView)) } }
    }
}
