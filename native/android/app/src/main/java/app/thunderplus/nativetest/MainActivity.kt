package app.thunderplus.nativetest

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Intent
import android.content.res.Configuration
import android.content.pm.ApplicationInfo
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.Gravity
import android.view.ViewGroup
import android.webkit.RenderProcessGoneDetail
import android.net.Uri
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.FrameLayout
import android.widget.Toast
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.webkit.WebViewAssetLoader

/** One activity: the real index.html in a WebView, and a native overlay with Play / Stop / Copy and the clock log. */
class MainActivity : Activity() {
    private val kFrontGraceMs = 4000L   // F4d: how long the background ring depth is kept after the app is visible again (GUESS)
    private lateinit var webView: WebView
    private var webGone = false   // N4: the renderer died and webView is destroyed: nothing may touch it (recreate() builds the next one)
    private lateinit var bridge: Bridge
    private lateinit var fold: FoldPosture.Tracker   // fold posture -> window.tpSetFold (FoldPosture.kt)
    private val ui = Handler(Looper.getMainLooper())
    private val base = "https://appassets.androidplatform.net/"

    private lateinit var overlay: DebugOverlay
    private lateinit var root: FrameLayout

    private companion object { val rendererDeaths = RendererDeaths(10_000L) }   // N4: process-wide, so it survives recreate()

    private val refresh = object : Runnable {
        override fun run() {
            overlay.render()
            ui.postDelayed(this, 500)
        }
    }

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (Build.VERSION.SDK_INT >= 33) requestPermissions(arrayOf("android.permission.POST_NOTIFICATIONS"), 1)
        if (applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE != 0) WebView.setWebContentsDebuggingEnabled(true)

        OutputRoute.floorListener = routeListener
        MidiPorts.get(this).start()   // U36 T9: hot-plug callback + first scan
        root = FrameLayout(this)
        webView = WebView(this)
        root.addView(webView, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        overlay = DebugOverlay(this, { page -> if (!webGone) webView.loadUrl(base + page) }, { verbose -> runUpdateCheck(verbose) })
        root.addView(overlay, FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.START or Gravity.CENTER_VERTICAL))   // DebugOverlay switches width / gravity itself when opened
        androidx.core.view.WindowCompat.setDecorFitsSystemWindows(window, false)   // the insets above place the content (already so on Android 15)
        setContentView(root)
        ViewCompat.setOnApplyWindowInsetsListener(root) { v, insets ->
            // the keyboard too (N2 H5): with it open the page's window shrinks above it instead of being covered; a fold / unfold changes the bars and the cutout the same way
            val b = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout() or WindowInsetsCompat.Type.ime())
            v.setPadding(b.left, b.top, b.right, b.bottom)
            WindowInsetsCompat.CONSUMED
        }

        webView.settings.javaScriptEnabled = true
        webView.settings.domStorageEnabled = true
        webView.settings.mediaPlaybackRequiresUserGesture = false
        webView.settings.allowFileAccess = false
        webView.settings.textZoom = 100   // the page has its own Text size; the phone's font-size setting enlarged it a second time (owner, 23 Dec)
        val loader = WebViewAssetLoader.Builder().setDomain("appassets.androidplatform.net").addPathHandler("/", MimeAssets(this)).build()
        bridge = Bridge(this, webView)
        webView.webViewClient = object : WebViewClient() {
            // A-01: only the app's own origin loads in this WebView (the native JS interfaces are attached to it); anything else (a help link, a window.open) goes to the browser
            override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
                val u = request.url
                if ((u.scheme != "http" && u.scheme != "https") || u.host == "appassets.androidplatform.net") return false   // (blob: / data: / about: frames keep the default)
                try { startActivity(Intent(Intent.ACTION_VIEW, u).addCategory(Intent.CATEGORY_BROWSABLE).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) } catch (e: Exception) { }
                return true
            }
            // N4: without this Android kills the whole app (the sound too) when the page's renderer process dies
            override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean { rendererGone(view, detail.didCrash()); return true }
            override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? = loader.shouldInterceptRequest(request.url)
            override fun onPageStarted(view: WebView, url: String, favicon: android.graphics.Bitmap?) { bridge.pageStarted(); WebFiles.injectTracker(view, "pageStarted") }
            override fun onPageCommitVisible(view: WebView, url: String) { WebFiles.injectTracker(view, "commitVisible") }
            override fun onPageFinished(view: WebView, url: String) { bridge.attach("pageFinished"); WebFiles.injectTracker(view, "pageFinished"); fold.resend() }
        }
        // Open / Save in the page (WebFiles.kt): the page's <input type=file> and its blob: downloads need the app to implement them
        webView.webChromeClient = object : WebChromeClient() {
            override fun onShowFileChooser(view: WebView, cb: ValueCallback<Array<Uri>>, params: FileChooserParams): Boolean = WebFiles.chooseFiles(this@MainActivity, cb, params)
        }
        webView.setDownloadListener { url, _, contentDisposition, mimeType, _ -> WebFiles.onDownload(this, webView, url, contentDisposition, mimeType) }
        webView.addJavascriptInterface(WebFiles.Receiver(applicationContext), "ThunderDl")
        bridge.install()
        WebFiles.installDocumentStart(webView)
        WebFiles.attach(this)
        WebFiles.floorHook = { on -> saveHold = on; applyFloor() }   // main thread (WebFiles posts it)
        WebFiles.attachWeb(webView)
        SongFiles.attach(this)            // N2 H3: the folder pickers answer to this activity
        WebFiles.restoreState(savedInstanceState); SongFiles.restoreState(savedInstanceState)   // N6: a picker asked for before this Activity; its result comes after onStart
        DriveAuth.install(this, webView)  // n1/android-drive-oauth: only with a Drive client id (empty = nothing added)
        if (!DriveAuth.onIntent(intent)) SongFiles.onIntent(this, intent)  // a project opened from a file manager (VIEW / SEND); the Drive sign-in redirect is not one
        if (Build.VERSION.SDK_INT >= 33) registerBack()
        fold = FoldPosture.Tracker(this, webView); fold.start()
        webView.loadUrl(base + "index.html")
        if (UpdateCheck.startupDue(this)) runUpdateCheck(false)   // default on, at most once per 12 h, background thread, silent when offline
    }

    /** N4: the dead WebView cannot be used again. The run ends (no page is left to stop it), the view goes, and recreate() runs the normal start: a new WebView, the bridge and JS interfaces attached to it, the page's
     *  hello and its own stored song. A second death within 10 s shows a tap-to-load message instead (no reload loop). Main thread. */
    private fun rendererGone(view: WebView, crashed: Boolean) {
        if (webGone || view !== webView) return
        webGone = true
        android.util.Log.w("ThunderShell", "WebView renderer gone (" + (if (crashed) "crash" else "killed by the system") + ")")
        LiveBridge.pageLost()
        SongFiles.pageAttached()   // the dead page's file.ready no longer counts: a tapped file waits for the next page
        try { bridge.close() } catch (e: Throwable) { }
        try { fold.stop() } catch (e: Throwable) { }
        DriveAuth.detach()
        root.removeView(view)
        try { view.destroy() } catch (e: Throwable) { }
        if (isFinishing || isDestroyed) return
        if (rendererDeaths.reload(SystemClock.elapsedRealtime())) recreate() else showPageError()
    }

    private fun showPageError() {
        val t = android.widget.TextView(this).apply {
            text = "The screen stopped twice in a row. Tap to load it again."
            setTextColor(0xFFFFFFFF.toInt()); setBackgroundColor(0xFF111111.toInt()); textSize = 16f; gravity = Gravity.CENTER; setPadding(48, 48, 48, 48)
            setOnClickListener { recreate() }
        }
        root.addView(t, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
    }

    /** The "new build" check. [verbose]: say "up to date" too (the button); the start-up check speaks only when there IS a new build. A new build: a dialog that opens the release page in the browser. */
    private fun runUpdateCheck(verbose: Boolean) {
        UpdateCheck.check { v, text ->
            if (v != null) UpdateCheck.markChecked(applicationContext)   // a failed (offline) check does not use up the 12 h
            ui.post {
                if (isFinishing || isDestroyed) return@post   // H4-7: no dialog or toast on a finished activity (BadTokenException)
                if (v is ReleaseTags.Verdict.NewBuild) {
                    val open = { try { startActivity(Intent(Intent.ACTION_VIEW, android.net.Uri.parse(ReleaseTags.safePage(v.release.pageUrl)))) } catch (e: Exception) { Toast.makeText(this, "No browser found", Toast.LENGTH_LONG).show() } }
                    if (verbose) android.app.AlertDialog.Builder(this).setTitle("New build").setMessage(text + "\nSongs and settings stay when you install it over this one.")
                        .setPositiveButton("Open download page") { _, _ -> open() }.setNegativeButton("Later", null).show()
                    else showUpdateBanner("New ${BuildConfig.CHANNEL} build #${v.release.tag.number} is out. Tap to open the download page.", open)
                } else if (verbose) Toast.makeText(this, text, Toast.LENGTH_LONG).show()
            }
        }
    }

    private var updateBanner: android.view.View? = null
    /** A small non-blocking banner at the bottom: tap the text to open the release page, X to dismiss. Never installs anything. */
    private fun showUpdateBanner(msg: String, open: () -> Unit) {
        val root = findViewById<android.view.ViewGroup>(android.R.id.content) ?: return
        updateBanner?.let { root.removeView(it) }
        val d = resources.displayMetrics.density
        val row = android.widget.LinearLayout(this).apply {
            orientation = android.widget.LinearLayout.HORIZONTAL; gravity = android.view.Gravity.CENTER_VERTICAL
            setBackgroundColor(0xEE222222.toInt()); setPadding((12 * d).toInt(), (8 * d).toInt(), (4 * d).toInt(), (8 * d).toInt())
        }
        val text = android.widget.TextView(this).apply { this.text = msg; setTextColor(0xFFFFFFFF.toInt()); textSize = 14f; setOnClickListener { open(); root.removeView(row); updateBanner = null } }
        val x = android.widget.TextView(this).apply { this.text = "\u2715"; setTextColor(0xFFFFFFFF.toInt()); textSize = 18f; setPadding((14 * d).toInt(), (6 * d).toInt(), (14 * d).toInt(), (6 * d).toInt()); contentDescription = "Dismiss"; setOnClickListener { root.removeView(row); updateBanner = null } }
        row.addView(text, android.widget.LinearLayout.LayoutParams(0, android.view.ViewGroup.LayoutParams.WRAP_CONTENT, 1f)); row.addView(x)
        root.addView(row, android.widget.FrameLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT, android.view.Gravity.BOTTOM))
        updateBanner = row
    }

    override fun onNewIntent(intent: Intent) { super.onNewIntent(intent); setIntent(intent); if (!DriveAuth.onIntent(intent)) SongFiles.onIntent(this, intent) }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (WebFiles.onResult(requestCode, resultCode, data)) return
        SongFiles.onResult(applicationContext, requestCode, resultCode, data)
    }

    // N6: Android may kill the app (or re-create the Activity) behind a picker: what the picker was for has to survive that
    override fun onSaveInstanceState(outState: Bundle) { super.onSaveInstanceState(outState); WebFiles.saveState(outState); SongFiles.saveState(outState) }

    override fun onResume() { super.onResume(); ui.post(refresh) }
    // 30 Nov (build 600, the Fold): a small click switching apps (9 short reads after one PLAY, 6 under the background floor). onPause comes a few hundred ms before onStop, while the switch animation and the
    // other app's start keep the system busiest, so the deep ring is set here already ([busyFloor]); onStop keeps it, and a pause with no stop (the shade, a dialog, split screen) lifts it kFrontGraceMs later.
    override fun onPause() { ui.removeCallbacks(refresh); busyFloor(); super.onPause() }
    // F4d: not visible (screen off, another app over it) = a deeper render-ahead ring, nobody plays pads then; visible again = the owner's depth. onStart / onStop, not onResume / onPause:
    // in split screen the app is paused but still seen and played.
    // (29 Nov 17:43, the Fold: "stutter when it turned on": the screen coming on is when the system is busiest, so the deep ring stays for kFrontGraceMs after the app is seen again.)
    // 30 Nov: while the output is Bluetooth ([OutputRoute.bluetooth]) the lift never happens: Bluetooth already adds 150+ ms and the heavy ELECTRO song cannot refill the ring fast enough when the owner switches apps.
    // [applyFloor] is the ONE place that decides (OutputRoute.floorOn); LiveSession calls it through OutputRoute.floorListener when the route changes.
    private var liftPending = false     // a toFront is scheduled
    private val toFront = Runnable { liftPending = false; applyFloor() }
    private fun scheduleLift(delayMs: Long) { ui.removeCallbacks(toFront); liftPending = true; ui.postDelayed(toFront, delayMs) }
    private fun cancelLift() { ui.removeCallbacks(toFront); liftPending = false }
    private fun setFloor(on: Boolean) { try { LiveNative.nativeSetBackground(on) } catch (e: Throwable) { android.util.Log.i("ThunderLive", "background flag: n/a ($e)") } }
    /** 1 Dec: onStop / onStart only (the REAL background): a ring floor of 384 ms there (LiveNative.nativeSetHidden); the busy / focus / Bluetooth floors stay at 128 ms. */
    private fun setHidden(on: Boolean) { try { LiveNative.nativeSetHidden(on) } catch (e: Throwable) { android.util.Log.i("ThunderLive", "hidden flag: n/a ($e)") } }
    private var saveHold = false        // a save is starting (WebFiles.saveStarting): the deep ring is held until it ends or 10 s pass
    private fun applyFloor() { setFloor(saveHold || OutputRoute.floorOn(shown, liftPending, OutputRoute.bluetooth)) }
    private val routeListener: () -> Unit = { applyFloor() }
    private var shown = false   // between onStart and onStop
    /** REC (c): the answer to the microphone prompt RecInput put up (the page retries on its own; this only clears "a request is on screen"). */
    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        RecInput.onPermissionResult(requestCode)
    }

    override fun onStart() { super.onStart(); shown = true; setHidden(false); LiveBridge.tryResume(applicationContext, "app visible"); holdUntil = SystemClock.uptimeMillis() + kFrontGraceMs; scheduleLift(kFrontGraceMs); if (OutputRoute.bluetooth) applyFloor() }
    // 30 Nov (build 1010, ELECTRO: a click switching apps even with the floor raised at onPause: at 70 % renderer load the ring could not reach the floor before the busiest moment). Raise it EARLIER:
    // the window loses focus as soon as the recents / app-switch gesture or the shade takes over, and onUserLeaveHint comes just before onPause when the user leaves on purpose; both usually come
    // before onPause (not measured on the Fold). A focus loss that is not a switch (a dialog, the shade, the other app of a split screen) keeps the floor only until kFocusGraceMs after the focus is
    // back (not the full kFrontGraceMs), so pads are not left late for long; onStop in between hands it to the background floor as before.
    // (Review, 30 Nov.) The page's own dropdowns (a WebView shows a <select> as a dialog), its alerts and the "New build" dialog take the focus too, and the owner plays pads right after closing one:
    // 300 ms, not 1 s. Lifting the floor costs nothing if the app leaves after all (the ring keeps what it holds and only drains at playing speed, and onPause holds the floor by itself); every ms of
    // grace is 128 ms of pad lateness for a player who stayed. And the focus coming back never SHORTENS a floor that something else asked for (an unfold or a rotation reported while the focus was
    // away, onPause, onStart: holdUntil), so those keep their full kFrontGraceMs as before this change.
    private val kFocusGraceMs = 300L    // GUESS
    private var focusFloor = false      // the floor was raised by a focus loss while shown, and no onStop has come since
    private var holdUntil = 0L          // uptimeMillis: the floor is wanted at least until then by something other than a focus loss (busyFloor(hold = true), onStart)
    override fun onUserLeaveHint() { busyFloor(); super.onUserLeaveHint() }
    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus) { if (shown) { focusFloor = true; busyFloor(hold = false) } }
        else if (focusFloor && shown) { focusFloor = false; scheduleLift(maxOf(kFocusGraceMs, holdUntil - SystemClock.uptimeMillis())) }
    }
    override fun onStop() { shown = false; focusFloor = false; cancelLift(); setHidden(true); setFloor(true); super.onStop() }
    override fun onDestroy() {
        if (Build.VERSION.SDK_INT >= 33) unregisterBack()
        if (OutputRoute.floorListener === routeListener) OutputRoute.floorListener = null
        try { WebFiles.floorHook = null; WebFiles.onActivityDestroyed(this); SongFiles.onActivityDestroyed(this) } catch (e: Throwable) { }; try { bridge.close() } catch (e: Throwable) { }; try { fold.stop() } catch (e: Throwable) { }; DriveAuth.detach(); if (!webGone) webView.destroy(); super.onDestroy()   // the engine and the service are NOT touched: a song keeps playing when the screen is closed
    }

    /** N2 H5: fold / unfold, rotation, split screen, a keyboard attached, dark mode, font size: the Activity is NOT re-created (android:configChanges), the same WebView just resizes; the engine is not restarted, only its ring runs deeper for a few seconds ([busyFloor]). */
    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        ViewCompat.requestApplyInsets(root)   // new bars / cutout / hinge area: place the content again
        // 2 Dec: the 500 ms panel refresh is a self-posting chain that onPause removes and onResume starts. This post started it AGAIN (one more chain per fold / unfold) while the app was hidden: the owner's
        // 249-short-read run unfolded the phone with the screen off, and a hidden app then kept rendering the whole status text (a JNI status read, the tuner string, a TextView set) twice a second per chain. Only when shown, and never two chains.
        if (shown) { ui.removeCallbacks(refresh); ui.post(refresh) }
        busyFloor()
    }
    override fun onMultiWindowModeChanged(isInMultiWindowMode: Boolean, newConfig: Configuration) { super.onMultiWindowModeChanged(isInMultiWindowMode, newConfig); busyFloor() }

    /** 30 Nov, the Fold: "stutter and clicks when it is unfolded while playing". An unfold / rotation / split-screen change has no onStop / onStart, so the deep ring of F4d was never set while the WebView
     *  lays the whole page out again (the renderer waited up to 13 ms against a 10.7 ms ring). The same floor as the background's, lifted kFrontGraceMs later; only while the app is shown
     *  (not shown: onStop has set it already and onStart lifts it). It is set when the change is REPORTED, so the very first moment of an unfold is not covered. Not verified on a device. */
    private fun busyFloor(hold: Boolean = true) {
        if (!shown) return
        if (hold) holdUntil = SystemClock.uptimeMillis() + kFrontGraceMs
        setFloor(true)
        scheduleLift(kFrontGraceMs)
    }

    private val chord = VolumeChord()
    /** The debug panel's fallback way in (works with a page that never sends debug.tab): volume Up, Up, Down, Down within 3 s. The keys are NOT consumed: the volume still changes. */
    override fun onKeyDown(keyCode: Int, event: android.view.KeyEvent): Boolean {
        if (event.repeatCount == 0 && (keyCode == android.view.KeyEvent.KEYCODE_VOLUME_UP || keyCode == android.view.KeyEvent.KEYCODE_VOLUME_DOWN) &&
            chord.onKey(keyCode == android.view.KeyEvent.KEYCODE_VOLUME_UP, SystemClock.uptimeMillis())) overlay.toggleFromChord()
        return super.onKeyDown(keyCode, event)
    }

    /** N2 H5: Back (the gesture, the button, predictive back): the WebView's history first, otherwise the app goes to the background and KEEPS PLAYING; it never finishes the activity (ShellPolicy.back). */
    private var backCb: Any? = null   // an android.window.OnBackInvokedCallback (API 33): held as Any so that Android 10 to 12 never load the class
    @android.annotation.TargetApi(33) private fun registerBack() {
        val cb = android.window.OnBackInvokedCallback { handleBack() }; backCb = cb
        onBackInvokedDispatcher.registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, cb)
    }
    @android.annotation.TargetApi(33) private fun unregisterBack() { (backCb as? android.window.OnBackInvokedCallback)?.let { onBackInvokedDispatcher.unregisterOnBackInvokedCallback(it) }; backCb = null }
    private fun handleBack() { when (ShellPolicy.back(!webGone && webView.canGoBack())) { ShellPolicy.Back.WEB_BACK -> webView.goBack(); ShellPolicy.Back.TO_BACKGROUND -> moveTaskToBack(true) } }
    @Deprecated("Deprecated in Java")
    override fun onBackPressed() { handleBack() }   // Android 12 and older (and 13+ when the dispatcher is not used)
}
