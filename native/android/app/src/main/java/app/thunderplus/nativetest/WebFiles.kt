package app.thunderplus.nativetest

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.webkit.JavascriptInterface
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebView
import android.widget.Toast
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.lang.ref.WeakReference
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

/**
 * Open and Save in the WebView. The page does NOT use the shell's `file.*` messages on Android (CORE-BRIDGE 7.2); it uses the plain browser paths, which a WebView only has if the app implements them:
 *  - OPEN: an `<input type=file>` (project, samples, wavetables, imports). [chooseFiles] is the WebChromeClient.onShowFileChooser: the system picker (ACTION_OPEN_DOCUMENT; Google Drive is in it) and the answer
 *    goes back through the ValueCallback exactly once (null on cancel or on any failure; a second chooser cancels the first).
 *  - SAVE / EXPORT: `URL.createObjectURL(blob)` + an `<a download>` click. [onDownload] is the WebView's DownloadListener. A `blob:` URL cannot be fetched by Android's DownloadManager, so the shell asks the PAGE for
 *    the bytes: it runs a script that fetches the blob URL at once (the page revokes it after 5 s) and sends it back in base64 chunks of 768 KiB (about 1 MiB of text) to [Receiver] (the only object the page can call:
 *    `ThunderDl.chunk` / `ThunderDl.abort`). The chunks are appended to a file in the cache directory, never held in memory ([ChunkAssembler]: order, size limits). When the last one is in, the system "save as" picker
 *    (ACTION_CREATE_DOCUMENT) opens with the file's name; the temp file is copied to the chosen place on a background thread and deleted. The owner gets a Toast with the real outcome: "Saved <name>",
 *    "Couldn't save <name>: <reason>" or "Not saved". (The page's own toast "Saved ... to Downloads" comes first and says more than is true yet: the page is not changed by the shell.)
 * Safety, as SongFiles: every request catches Throwable (OutOfMemoryError too); nothing here runs on an audio thread; the main thread only starts pickers and shows toasts, all disk work is on the chunk caller's thread
 * (a WebView binder thread, not main) or the writer thread. UNVERIFIED on a device: CI compiles it.
 */
object WebFiles {
    private const val TAG = "ThunderWebFiles"
    const val REQ_SAVE = 7312
    private const val PREFIX = "webdl-"
    private const val MAX_OPEN = 3                      // transfers in flight (receiving or waiting for the save picker)
    private const val STALL_MS = 45_000L                // no chunk for this long while receiving: the transfer is dropped and the owner told
    private val main = Handler(Looper.getMainLooper())
    private val writer = Executors.newSingleThreadExecutor { Thread(it, "thunder-webfiles-write").also { t -> t.isDaemon = true } }
    private val ids = AtomicInteger(1)
    private val chooserSeq = AtomicInteger(0)
    private var act: WeakReference<Activity>? = null

    // ---- open: <input type=file> --------------------------------------------------------------------------------------------------------------------------------------------------
    private class Chooser(val code: Int, val cb: ValueCallback<Array<Uri>>, val params: WebChromeClient.FileChooserParams)
    private var chooser: Chooser? = null                // main thread only

    fun attach(a: Activity) { act = WeakReference(a); main.post { cleanStale() } }

    /** WebChromeClient.onShowFileChooser (main thread). Always returns true: the callback is answered here, once, whatever happens. */
    fun chooseFiles(a: Activity, cb: ValueCallback<Array<Uri>>, params: WebChromeClient.FileChooserParams): Boolean {
        chooser?.let { chooser = null; answer(it.cb, null) }   // a second chooser: the first one is cancelled
        try {
            val plan = ChooserRules.plan(params.acceptTypes, params.mode == WebChromeClient.FileChooserParams.MODE_OPEN_MULTIPLE)
            val i = Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(plan.type)
            if (plan.extraTypes.isNotEmpty()) i.putExtra(Intent.EXTRA_MIME_TYPES, plan.extraTypes.toTypedArray())
            if (plan.multiple) i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
            val c = Chooser(ChooserRules.codeFor(chooserSeq.getAndIncrement()), cb, params)
            chooser = c
            try { a.startActivityForResult(i, c.code) } catch (e: Exception) { chooser = null; Log.i(TAG, "no picker: $e"); answer(cb, null); Toast.makeText(a, "No file picker on this device", Toast.LENGTH_LONG).show() }
        } catch (t: Throwable) { chooser = null; Log.i(TAG, "chooser: $t"); answer(cb, null) }
        return true
    }

    private fun answer(cb: ValueCallback<Array<Uri>>, uris: Array<Uri>?) { try { cb.onReceiveValue(uris) } catch (t: Throwable) { Log.i(TAG, "chooser answer: $t") } }

    /** MainActivity.onActivityResult, before SongFiles. Returns true when the request code was ours. */
    fun onResult(req: Int, resultCode: Int, data: Intent?): Boolean {
        if (req == REQ_SAVE) { savePicked(if (resultCode == Activity.RESULT_OK) data?.data else null); return true }
        if (!ChooserRules.isChooserCode(req)) return false
        val c = chooser
        if (c == null || c.code != req) return true       // the result of a chooser that a newer one cancelled: already answered, dropped
        chooser = null
        val uris = try { if (resultCode == Activity.RESULT_OK) WebChromeClient.FileChooserParams.parseResult(resultCode, data) else null } catch (t: Throwable) { Log.i(TAG, "parse: $t"); null }
        answer(c.cb, if (uris == null || uris.isEmpty()) null else uris)
        return true
    }

    // ---- save: a download of a blob: URL ---------------------------------------------------------------------------------------------------------------------------------------

    private class Transfer(val id: String, val file: File, val asm: ChunkAssembler, val disposition: String?) {
        @Volatile var name: String = ""
        @Volatile var mime: String = ""
        @Volatile var lastChunkAt = System.currentTimeMillis()
        @Volatile var done = false
    }
    private val transfers = java.util.concurrent.ConcurrentHashMap<String, Transfer>()
    private val ready = ArrayDeque<Transfer>()          // main thread only: received, waiting for the save picker
    private var saving: Transfer? = null                // main thread only: its save picker is open

    /** DownloadListener.onDownloadStart (main thread). Only `blob:` URLs are taken; anything else is none of the shell's business (as before). */
    fun onDownload(a: Activity, web: WebView, url: String?, contentDisposition: String?, mimeType: String?) {
        if (url == null || !url.startsWith("blob:")) return
        val id = "d" + ids.getAndIncrement()
        try {
            if (transfers.size >= MAX_OPEN) { toast(a, SaveMessages.failed(SaveNames.choose(contentDisposition, null, mimeType), "too many saves at once")); return }
            val f = File(a.cacheDir, "$PREFIX$id.part")
            val t = Transfer(id, f, ChunkAssembler(FileSink(f)), contentDisposition)
            t.mime = mimeType ?: ""
            transfers[id] = t
            val cdName = SaveNames.fromDisposition(contentDisposition)
            web.evaluateJavascript(script(url, id, cdName), null)   // fetches the blob NOW (the page revokes it after 5 s); the answer is the chunks
            watch(a, t)
        } catch (t: Throwable) { Log.i(TAG, "download: $t"); drop(id); toast(a, SaveMessages.failed("the file", SaveMessages.reason(t))) }
    }

    /** Installs the `<a download>` name tracker in the page (the page removes the link at once after the click, so the name is gone when the download starts). Call from onPageFinished. */
    fun injectNameTracker(web: WebView) {
        try { web.evaluateJavascript(NAME_TRACKER, null) } catch (t: Throwable) { Log.i(TAG, "tracker: $t") }
    }

    private const val NAME_TRACKER = "(function(){if(window.__tpDlNames)return;var m=window.__tpDlNames={},k=[];" +
        "document.addEventListener('click',function(e){try{var a=e.target&&e.target.closest&&e.target.closest('a[download]');" +
        "if(a&&a.href&&a.href.indexOf('blob:')===0){var n=a.getAttribute('download');if(!(a.href in m))k.push(a.href);m[a.href]=n;while(k.length>20)delete m[k.shift()];}}catch(x){}},true);})();"

    /** The script run in the page. [url] and the names are JSON strings (valid JavaScript literals). A refused chunk (the reply is not "ok") ends it: the shell has already failed the transfer. */
    private fun script(url: String, id: String, cdName: String?): String =
        "(async function(u,id,cn){var T=window.ThunderDl;if(!T)return;try{" +
        "var nm=cn||((window.__tpDlNames||{})[u])||'';var b=await (await fetch(u)).blob();var CH=786432,n=Math.max(1,Math.ceil(b.size/CH));" +
        "for(var i=0;i<n;i++){var u8=new Uint8Array(await b.slice(i*CH,Math.min(b.size,(i+1)*CH)).arrayBuffer()),s='';" +
        "for(var k=0;k<u8.length;k+=8192)s+=String.fromCharCode.apply(null,u8.subarray(k,k+8192));" +
        "if(T.chunk(id,i,i===n-1,nm,b.type||'',btoa(s))!=='ok')return;}" +
        "}catch(e){try{T.abort(id,String((e&&e.message)||e));}catch(x){}}})(${JSONObject.quote(url)},${JSONObject.quote(id)},${if (cdName == null) "null" else JSONObject.quote(cdName)})"

    /** The only object the page can call (addJavascriptInterface "ThunderDl"): it accepts chunks and an abort, nothing else. Called on a WebView binder thread. */
    class Receiver(private val ctx: Context) {
        @JavascriptInterface fun chunk(id: String?, seq: Int, last: Boolean, name: String?, mime: String?, b64: String?): String {
            return try {
                val t = transfers[id ?: ""] ?: return "unknown transfer"
                if (t.done) return "transfer finished"
                t.lastChunkAt = System.currentTimeMillis()
                if (seq == 0) { if (!name.isNullOrBlank()) t.name = name; if (!mime.isNullOrBlank()) t.mime = mime }
                when (val r = t.asm.accept(seq, last, b64)) {
                    is ChunkAssembler.Result.More -> "ok"
                    is ChunkAssembler.Result.Done -> { t.done = true; main.post { received(t) }; "ok" }
                    is ChunkAssembler.Result.Refused -> { fail(t, r.why); r.why }
                }
            } catch (e: Throwable) { Log.i(TAG, "chunk: $e"); try { transfers[id ?: ""]?.let { fail(it, SaveMessages.reason(e)) } } catch (x: Throwable) { }; "error" }
        }
        @JavascriptInterface fun abort(id: String?, why: String?) {
            try { val t = transfers[id ?: ""] ?: return; if (t.asm.abort(why ?: "the page stopped")) fail(t, (why ?: "the page stopped").take(120)) } catch (e: Throwable) { Log.i(TAG, "abort: $e") }
        }
    }

    private fun nameOf(t: Transfer): String = SaveNames.choose(t.disposition, t.name, t.mime)

    private fun fail(t: Transfer, why: String) {
        Log.i(TAG, "transfer ${t.id}: $why")
        val a = act?.get()
        if (transfers.remove(t.id) != null) { try { t.file.delete() } catch (e: Throwable) { }; main.post { if (a != null) toast(a, SaveMessages.failed(nameOf(t), why)) } }
    }

    private fun drop(id: String) { transfers.remove(id)?.let { t -> try { t.asm.abort("dropped") } catch (e: Throwable) { }; try { t.file.delete() } catch (e: Throwable) { } } }

    /** A transfer that stops sending (the page closed, the script failed to start) is dropped with a message instead of waiting for ever. */
    private fun watch(a: Activity, t: Transfer) {
        main.postDelayed({
            if (t.done || !transfers.containsKey(t.id)) return@postDelayed
            if (System.currentTimeMillis() - t.lastChunkAt >= STALL_MS) { if (t.asm.abort("no data from the page")) fail(t, "no data from the page") else drop(t.id) } else watch(a, t)
        }, STALL_MS / 3)
    }

    // main thread from here
    private fun received(t: Transfer) { ready.addLast(t); showNext() }

    private fun showNext() {
        if (saving != null) return
        val a = act?.get()
        while (true) {
            val t = ready.removeFirstOrNull() ?: return
            if (a == null || a.isFinishing || a.isDestroyed) { drop(t.id); continue }
            try {
                val name = nameOf(t)
                val i = Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(SaveNames.mimeFor(t.mime, name)).putExtra(Intent.EXTRA_TITLE, name)
                saving = t
                a.startActivityForResult(i, REQ_SAVE)
                return
            } catch (e: Throwable) { Log.i(TAG, "save picker: $e"); saving = null; drop(t.id); toast(a, SaveMessages.failed(nameOf(t), "no save dialog on this device")) }
        }
    }

    private fun savePicked(uri: Uri?) {
        val t = saving; saving = null
        val a = act?.get()
        if (t != null) {
            if (uri == null) { drop(t.id); if (a != null) toast(a, SaveMessages.notSaved()) }
            else if (a == null) drop(t.id)
            else {
                val app = a.applicationContext
                try {
                    writer.execute {
                        val name = nameOf(t)
                        val msg = try { copyOut(app, t.file, uri); SaveMessages.saved(name) } catch (e: Throwable) { Log.i(TAG, "write: $e"); SaveMessages.failed(name, SaveMessages.reason(e)) }
                        drop(t.id)
                        main.post { toast(app, msg) }
                    }
                } catch (e: Throwable) { drop(t.id); toast(a, SaveMessages.failed(nameOf(t), SaveMessages.reason(e))) }
            }
        }
        showNext()
    }

    /** temp file -> the chosen document, `"wt"` (truncate), flushed to the provider; the number of bytes written must equal the temp file's. */
    private fun copyOut(ctx: Context, src: File, uri: Uri) {
        val want = src.length()
        val pfd = ctx.contentResolver.openFileDescriptor(uri, "wt") ?: throw java.io.IOException("the location could not be opened")
        var got = 0L
        pfd.use { p ->
            FileOutputStream(p.fileDescriptor).use { out ->
                src.inputStream().use { inp ->
                    val buf = ByteArray(256 * 1024)
                    while (true) { val n = inp.read(buf); if (n < 0) break; out.write(buf, 0, n); got += n }
                }
                out.flush()
                try { out.fd.sync() } catch (e: Exception) { }   // a cloud provider's pipe cannot sync: not an error
            }
        }
        if (got != want) throw java.io.IOException("wrote $got of $want bytes")
    }

    private fun cleanStale() { try { if (transfers.isEmpty()) (act?.get()?.cacheDir ?: return).listFiles { f -> f.name.startsWith(PREFIX) }?.forEach { it.delete() } } catch (e: Throwable) { } }
    private fun toast(ctx: Context, msg: String) { try { Toast.makeText(ctx, msg, Toast.LENGTH_LONG).show() } catch (e: Throwable) { } }

    private class FileSink(private val f: File) : ChunkSink {
        private var out: FileOutputStream? = null
        override fun append(bytes: ByteArray, len: Int) { val o = out ?: FileOutputStream(f).also { out = it }; o.write(bytes, 0, len) }
        override fun close() { val o = out ?: FileOutputStream(f).also { out = it }; o.flush(); o.close(); out = null }
        override fun discard() { try { out?.close() } catch (e: Throwable) { }; out = null; try { f.delete() } catch (e: Throwable) { } }
    }
}
