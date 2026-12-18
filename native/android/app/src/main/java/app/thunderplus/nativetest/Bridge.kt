package app.thunderplus.nativetest

import android.app.Activity
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Base64
import android.webkit.WebView
import androidx.webkit.JavaScriptReplyProxy
import androidx.webkit.WebMessageCompat
import androidx.webkit.WebMessagePortCompat
import androidx.webkit.WebViewCompat
import androidx.webkit.WebViewFeature
import org.json.JSONObject
import java.io.File
import java.io.RandomAccessFile

/**
 * A4: `window.thunderCore` for the page (CORE-BRIDGE section 2). The shim (res/raw/thunder_bridge.js) is injected at
 * document start. send / on / ask go over a WebMessagePort pair (strings, JSON). put has two candidate paths:
 *   (a) ArrayBuffer messages on the same port (needs WEB_MESSAGE_ARRAY_BUFFER), a header string then the bytes;
 *   (b) base64 chunks through addWebMessageListener ("thunderFile"), appended to a file in cacheDir, which is then read
 *       into the core in 1 MB pieces.
 * N0 test code: JSON strings, no versioning.
 */
class Bridge(private val activity: Activity, private val webView: WebView) {
    private val main = Handler(Looper.getMainLooper())
    private val origin = Uri.parse("https://appassets.androidplatform.net")
    private var port: WebMessagePortCompat? = null
    private var header: JSONObject? = null
    private var putStartNs = 0L
    private var file: RandomAccessFile? = null
    private var fileStartNs = 0L
    private var fileId = -1
    private val forward: (String) -> Unit = { s -> sendToPage(s) }

    val arrayBufferSupported: Boolean get() = WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_ARRAY_BUFFER)

    /** Before the first page load. */
    fun install() {
        val rules = setOf("https://appassets.androidplatform.net")
        if (WebViewFeature.isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)) {
            val js = activity.resources.openRawResource(R.raw.thunder_bridge).bufferedReader().use { it.readText() }
            WebViewCompat.addDocumentStartJavaScript(webView, js, rules)
        }
        if (WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {
            WebViewCompat.addWebMessageListener(webView, "thunderFile", rules) { _, message, _, _, reply ->
                onFileMessage(message.data ?: "", reply)
            }
        }
        if (WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {
            // Hello fixes (26 Nov): the shim posts 'port' here once at document start: the port goes to the page as early as it can work (callback: main thread)
            WebViewCompat.addWebMessageListener(webView, "thunderPortAsk", rules) { _, _, _, isMainFrame, _ -> if (isMainFrame) attach("ask") }
        }
        sweepCache()
        ThunderHost.listeners.add(forward)
    }

    /** A new page load begins: the next attach counts as the first of this load. */
    fun pageStarted() { dropFile(); HelloDiag.port.onPageStarted(); EngineResume.state.onPageStarted() }

    fun close() { try { n0Cmds.shutdown() } catch (e: Throwable) { }; dropFile();   /* A-10: one idle thread per Activity otherwise; queued commands still run */ ThunderHost.listeners.remove(forward); PageOutbox.shared.reachable = false; port?.close(); port = null }

    /** A fresh channel; port 1 goes to the page. At most once per page load (the shim's ask or onPageFinished, whichever is first): a port the page already uses is never closed and replaced. [via]: "ask" or "pageFinished". Main thread. */
    fun attach(via: String) {
        if (!WebViewFeature.isFeatureSupported(WebViewFeature.CREATE_WEB_MESSAGE_CHANNEL) ||
            !WebViewFeature.isFeatureSupported(WebViewFeature.POST_WEB_MESSAGE)) return
        if (!HelloDiag.port.claim(via, System.currentTimeMillis())) return
        try { doAttach() } catch (e: Exception) { HelloDiag.port.release(); throw e }
    }

    private fun doAttach() {
        port?.close()
        SongFiles.pageAttached()
        val ports = WebViewCompat.createWebMessageChannel(webView)
        ports[0].setWebMessageCallback(object : WebMessagePortCompat.WebMessageCallbackCompat() {
            override fun onMessage(port: WebMessagePortCompat, message: WebMessageCompat?) {
                if (message != null) onPageMessage(message)
            }
        })
        WebViewCompat.postWebMessage(webView, WebMessageCompat("thunder-port", arrayOf(ports[1])), origin)
        port = ports[0]
        PageOutbox.shared.reachable = true
        val wv = WebViewCompat.getCurrentWebViewPackage(activity)
        val caps = JSONObject().put("t", "caps").put("arrayBuffer", arrayBufferSupported)
            .put("model", Build.MANUFACTURER + " " + Build.MODEL).put("android", Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")")
            .put("webview", (wv?.packageName ?: "?") + " " + (wv?.versionName ?: "?"))
            .put("running", ThunderHost.isRunning)
        sendToPage(caps.toString())
    }

    private val n0Cmds = java.util.concurrent.Executors.newSingleThreadExecutor { r -> Thread(r, "thunder-n0-cmd").also { it.isDaemon = true } }

    private fun sendToPage(s: String) {
        val n = s.length   // REC (c): bytes in flight (PageOutbox): a take fetch waits on it between its pieces (the desktop's waitDrained). An ASCII line: chars = bytes.
        PageOutbox.shared.queued(n)
        main.post { try { port?.postMessage(WebMessageCompat(s)) } catch (e: Exception) { PageOutbox.shared.reachable = false /* page gone: a take fetch gives up */ } finally { PageOutbox.shared.delivered(n) } }
    }

    private fun onPageMessage(m: WebMessageCompat) {
        if (m.type == WebMessageCompat.TYPE_ARRAY_BUFFER) { if (LiveBridge.liveSession) LiveBridge.onBytes(m.arrayBuffer) else onBytes(m.arrayBuffer); return }
        val s = m.data ?: return
        // debug panel tab (debug.tab / debug.open): shell-only, answered here before anything reaches the live host, the N0 core or ThunderHost.command (DebugTab.kt)
        if (DebugTab.handle(s, DebugTab.state(activity))) { DebugTab.onChange?.invoke(); return }
        // N2 H3: songs and samples (file.*) work in every mode: the live host, the N0 test core, no engine at all
        if (BridgeTranslator.typeOf(s)?.startsWith("file.") == true) { SongFiles.handle(activity, s); return }
        // N2 H5-1: the recovery copy of a swipe-away (recovery.get / recovery.drop)
        if (BridgeTranslator.typeOf(s)?.startsWith("recovery.") == true) { Recovery.handle(activity, s); return }
        // N2 H1b: a page that said hello {live:true} talks to the LIVE host (LiveBridge, BridgeTranslator.kt); the N0 test core's messages below are unchanged for every other page.
        if (BridgeTranslator.typeOf(s) == "hello" && s.length < 1024 && (try { JSONObject(s).optBoolean("live", false) } catch (e: Exception) { false })) { LiveBridge.handle(activity, s); return }
        // F16: also while the live engine is down: an error, never the N0 test core. A hello WITHOUT live is the exception (CORE-BRIDGE 9.4 item 1): a new page that is not the live client
        // ends the live session and gets the N0 core's answer below, as on the desktop (which starts nothing for it); before this, LiveBridge answered it as a live hello and started the engine.
        if (LiveBridge.liveSession && BridgeTranslator.typeOf(s) != "hello") { LiveBridge.handle(activity, s); return }
        val j = try { JSONObject(s) } catch (e: Exception) { return }
        when (j.optString("t")) {
            "hello" -> { LiveBridge.endSession(); Recovery.tracker.onHello(); Recovery.announce(activity); sendToPage(JSONObject().put("t", "reply").put("id", j.optInt("id")).put("v", 1).put("core", "n0-test")
                .put("caps", JSONObject().put("nativeAudio", true).put("midi", false).put("link", false).put("plugins", false)
                    .put("inputs", false).put("render", false).put("files", true).put("quickSave", true)).toString()) }
            "put.header" -> { header = j; if (j.optInt("o") == 0) putStartNs = System.nanoTime() }
            "info" -> sendToPage(JSONObject().put("t", "reply").put("id", j.optInt("id")).put("info", NativeEngine.nativeInfo()).toString())
            else -> try { n0Cmds.execute { try { ThunderHost.command(activity, s) } catch (e: Exception) { } } } catch (e: java.util.concurrent.RejectedExecutionException) { }   // ANR fix (25 Nov): "open" / "play" may wait for the live engine's shutdown: never on the main thread (one thread, so the order is kept)
        }
    }

    // ---- path (a): header string, then an ArrayBuffer (a chunk of floats) -------------------------------------------
    private fun onBytes(bytes: ByteArray) {
        val h = header ?: return
        header = null
        val id = h.optInt("id"); val o = h.optLong("o"); val total = h.optLong("n")
        val ok = NativeEngine.nativePutBytes(id, "{\"o\":$o,\"n\":$total}", bytes, 0, bytes.size)
        if (h.optBoolean("last")) {
            val info = NativeEngine.nativePutInfo(id)
            val ms = (System.nanoTime() - putStartNs) / 1e6
            sendToPage(JSONObject().put("t", "put.done").put("pid", h.optInt("pid")).put("ok", ok && info != null).put("info", info ?: "")
                .put("nativeMs", ms).toString())
        } else if (!ok) {
            sendToPage(JSONObject().put("t", "put.done").put("pid", h.optInt("pid")).put("ok", false).put("info", "chunk rejected").toString())
        }
    }

    // ---- path (b): "pid|id|offsetBytes|totalBytes|last|base64" strings through addWebMessageListener -----------------
    private fun onFileMessage(msg: String, reply: JavaScriptReplyProxy) {
        val parts = FilePutMsg.split(msg) ?: return
        val m = FilePutMsg.parse(parts)   // NAT-028: never throws; a bad number is refused below, not thrown out of the main-thread listener
        val pid = m?.pid ?: FilePutMsg.pidOf(parts); val id = m?.id ?: -1; val off = m?.off ?: 0L; val total = m?.total ?: 0L
        val last = m?.last ?: false
        fun fail(why: String) {   // P2-4: any failure ends the transfer: the handle is closed and the cache file is gone
            dropFile()
            reply.postMessage(JSONObject().put("t", "file.done").put("pid", pid).put("ok", false).put("info", why).toString())
        }
        if (m == null) { fail("put message has a bad number"); return }
        try {
            val data = Base64.decode(parts[5], Base64.DEFAULT)
            if ((data.size and 3) != 0) { fail("put chunk is not whole floats"); return }   // a short chunk is refused, never truncated
            if (off < 0 || (off and 3L) != 0L || (total and 3L) != 0L || off + data.size > total) { fail("put chunk out of range"); return }
            if (off == 0L) {
                dropFile()
                fileStartNs = System.nanoTime()
                val cache = File(activity.cacheDir, "put-$id.f32")
                fileId = id
                file = RandomAccessFile(cache, "rw").also { it.setLength(0) }
            }
            val f = file
            if (f == null || fileId != id) { fail("put chunk without its first chunk"); return }
            f.seek(off); f.write(data)
            if (!last) return
            val writeMs = (System.nanoTime() - fileStartNs) / 1e6
            f.close(); file = null
            // the core "reads the file": 1 MB at a time into thunder_put
            val t1 = System.nanoTime()
            var ok = true
            RandomAccessFile(File(activity.cacheDir, "put-$id.f32"), "r").use { r ->
                val buf = ByteArray(1 shl 20)
                var pos = 0L
                while (pos < total && ok) {
                    r.seek(pos)
                    val n = r.read(buf, 0, minOf(buf.size.toLong(), total - pos).toInt())
                    if (n <= 0 || (n and 3) != 0) { ok = false; break }
                    ok = NativeEngine.nativePutBytes(id, "{\"o\":${pos / 4},\"n\":${total / 4}}", buf, 0, n)
                    pos += n
                }
            }
            val coreMs = (System.nanoTime() - t1) / 1e6
            val info = NativeEngine.nativePutInfo(id)
            dropFile()   // the core has read it: the file is not needed any more
            reply.postMessage(JSONObject().put("t", "file.done").put("pid", pid).put("ok", ok && info != null).put("info", info ?: "")
                .put("writeMs", writeMs).put("coreMs", coreMs).toString())
        } catch (e: Exception) {
            fail("put failed: " + (e.message ?: e.javaClass.simpleName))
        }
    }

    /** P2-4: close the open transfer file (if any) and delete its cache file. Safe to call at any time, any number of times. */
    private fun dropFile() {
        val f = file; val id = fileId
        file = null; fileId = -1
        try { f?.close() } catch (e: Exception) { /* already closed */ }
        if (id >= 0) File(activity.cacheDir, "put-$id.f32").delete()
    }

    /** P2-4: leftovers of an earlier process (killed mid-transfer, or from before the files were deleted). */
    private fun sweepCache() {
        activity.cacheDir.listFiles { _, n -> n.startsWith("put-") && n.endsWith(".f32") }?.forEach { it.delete() }
    }
}
