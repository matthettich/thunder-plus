package app.thunderplus.nativetest

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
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
 * Since 1003: the File System Access pickers are hidden from the page at document start ([HIDE_FSA]), so the page never takes its `showSaveFilePicker` path here.
 * Safety, as SongFiles: every request catches Throwable (OutOfMemoryError too); nothing here runs on an audio thread; the main thread only starts pickers and shows toasts, all disk work is on the chunk caller's thread
 * (a WebView binder thread, not main) or the writer thread. UNVERIFIED on a device: CI compiles it.
 */
object WebFiles {
    private const val TAG = "ThunderWebFiles"
    const val REQ_SAVE = 7312
    private const val MODE_SAVE = 3                     // WebChromeClient.FileChooserParams.MODE_SAVE (File System Access save); never answered with an open picker
    private const val PREFIX = "webdl-"
    private const val K_SAVE_FILE = "webfiles.save.file"
    private const val K_SAVE_NAME = "webfiles.save.name"
    private const val K_SAVE_MIME = "webfiles.save.mime"
    private const val K_CHOOSER = "webfiles.chooser"
    private const val MAX_OPEN = 3                      // transfers in flight (receiving or waiting for the save picker)
    private val main = Handler(Looper.getMainLooper())
    private val writer = Executors.newSingleThreadExecutor { Thread(it, "thunder-webfiles-write").also { t -> t.isDaemon = true } }
    private val ids = AtomicInteger(1)
    private val chooserSeq = AtomicInteger(0)
    private var act: WeakReference<Activity>? = null
    private var webRef: WeakReference<WebView>? = null

    /**
     * The render-ahead floor while a save starts (the owner, beta 1271: a small stutter when saving while a song plays). The page's own work before the save dialog (the song to JSON, the chunks) runs
     * BEFORE the dialog takes the focus, which is what raises the floor; so the page (`ThunderDl.saveStarting()`) or [Receiver.begin] raises it at once. MainActivity sets [floorHook] (true = hold the deep ring).
     * Lifted when the save is reported ([postResult]) or [SAVE_FLOOR_MS] after the last start. Main thread only (posted).
     */
    @Volatile var floorHook: ((Boolean) -> Unit)? = null
    const val SAVE_FLOOR_MS = 10_000L
    private val liftSaveFloor = Runnable { try { floorHook?.invoke(false) } catch (t: Throwable) { Log.i(TAG, "save floor lift: $t") } }
    fun saveStarting() {
        main.post {
            try { floorHook?.invoke(true) } catch (t: Throwable) { Log.i(TAG, "save floor: $t") }
            main.removeCallbacks(liftSaveFloor); main.postDelayed(liftSaveFloor, SAVE_FLOOR_MS)
        }
    }

    /** The WebView the outcome of every save is reported to (see [postResult]); MainActivity calls it next to [attach]. */
    fun attachWeb(web: WebView) { webRef = WeakReference(web) }

    /**
     * Tells the page how a save ended: `window.__tpSaveDone(name, outcome, reason)` (outcome "saved", "cancelled" or "failed"). Always posted to the main thread (the WebView is never touched off it); an old page
     * without the hook is unharmed (the script guards it). Called only through a transfer's [SaveReporter], so one transfer reports once.
     */
    private fun postResult(name: String, outcome: SaveOutcome, reason: String) {
        main.post {
            main.removeCallbacks(liftSaveFloor); liftSaveFloor.run()   // the save is over: the floor goes back to what the focus / app state wants
            try {
                val w = webRef?.get() ?: return@post
                w.evaluateJavascript("try{window.__tpSaveDone&&window.__tpSaveDone(${JSONObject.quote(name)},${JSONObject.quote(outcome.wire)},${JSONObject.quote(reason)})}catch(e){}", null)
            } catch (t: Throwable) { Log.i(TAG, "report: $t") }
        }
    }

    // ---- open: <input type=file> --------------------------------------------------------------------------------------------------------------------------------------------------
    private class Chooser(val code: Int, val cb: ValueCallback<Array<Uri>>, val params: WebChromeClient.FileChooserParams)
    private var chooser: Chooser? = null                // main thread only

    fun attach(a: Activity) { act = WeakReference(a); main.post { cleanStale() } }

    // ---- N6: a picker whose Activity is gone when it answers ----------------------------------------------------------------------------------------------------------------------
    private var lostChooser = -1                        // main thread: request code of an open picker asked for by an earlier Activity (its page callback is gone)
    private var lostSave: String? = null                // main thread: name of a save whose temp file did not survive

    fun saveState(out: Bundle) {
        val code = chooser?.code ?: lostChooser
        if (code >= 0) out.putInt(K_CHOOSER, code)
        val s = saving ?: return
        out.putString(K_SAVE_FILE, s.file.absolutePath); out.putString(K_SAVE_NAME, nameOf(s)); out.putString(K_SAVE_MIME, s.mime)
    }

    /** MainActivity.onCreate, after [attach] and before the posted cache clean: a save dialog that is still open gets its transfer back (the bytes are in the cache file). */
    fun restoreState(st: Bundle?) {
        lostChooser = st?.getInt(K_CHOOSER, -1) ?: -1
        lostSave = null
        val path = st?.getString(K_SAVE_FILE)
        val old = saving
        if (old != null && old.file.absolutePath == path) return   // same process: onActivityDestroyed kept it
        if (old != null) { saving = null; old.reporter.report(SaveOutcome.FAILED, "the app was closed"); drop(old.id) }
        if (st == null || path == null) return
        val name = st.getString(K_SAVE_NAME) ?: "the file"
        val f = File(path)
        if (!f.isFile) { lostSave = name; return }
        // a new process counts from 1 again: the next save must not take this file's name
        if (f.name.startsWith(PREFIX)) f.name.filter { it.isDigit() }.toIntOrNull()?.let { n -> ids.updateAndGet { maxOf(it, n + 1) } }
        val t = Transfer("k" + ids.getAndIncrement(), f, ChunkAssembler(FileSink(f)), null)
        t.name = name; t.mime = st.getString(K_SAVE_MIME) ?: ""; t.gotChunk = true; t.done = true
        transfers[t.id] = t
        saving = t
    }

    /** WebChromeClient.onShowFileChooser (main thread). Always returns true: the callback is answered here, once, whatever happens. */
    fun chooseFiles(a: Activity, cb: ValueCallback<Array<Uri>>, params: WebChromeClient.FileChooserParams): Boolean {
        chooser?.let { chooser = null; answer(it.cb, null) }   // a second chooser: the first one is cancelled
        if (params.mode == MODE_SAVE) { Log.i(TAG, "a File System Access save picker reached the shell (hidden at document start?): refused, the page falls back to a download"); answer(cb, null); return true }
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

    /**
     * The name of the file the owner picked, for the page (`ThunderDl.pickedName()`). The WebView gives the page a File named from the content:// URI by its own rules, which the 5 Dec test on the Fold
     * suggests is not always the name the picker showed (Save then suggested "Song 1"). The shell asks the provider (DISPLAY_NAME, SIZE) on its own thread, so a slow cloud provider never holds the main thread;
     * the page's call waits for it a moment. One pick = one answer (taken once); more than one file picked = none.
     */
    @Volatile private var pickedLookup: java.util.concurrent.Future<String>? = null
    private val lookup = Executors.newSingleThreadExecutor { Thread(it, "thunder-webfiles-name").also { t -> t.isDaemon = true } }

    private fun notePicked(uris: Array<Uri>?) {
        pickedLookup = null
        val app = act?.get()?.applicationContext ?: return
        if (uris == null || uris.size != 1) return
        val u = uris[0]
        try { pickedLookup = lookup.submit(java.util.concurrent.Callable { describe(app, u) }) } catch (t: Throwable) { Log.i(TAG, "picked name: $t") }
    }

    private fun describe(ctx: Context, uri: Uri): String = try {
        var n: String? = null; var sz: Long? = null
        ctx.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME, android.provider.OpenableColumns.SIZE), null, null, null)?.use { c ->
            if (c.moveToFirst()) { if (!c.isNull(0)) n = c.getString(0); if (!c.isNull(1)) sz = c.getLong(1) }
        }
        SaveNames.pickedJson(n, sz)
    } catch (t: Throwable) { Log.i(TAG, "describe: $t"); "" }

    private fun answer(cb: ValueCallback<Array<Uri>>, uris: Array<Uri>?) { try { cb.onReceiveValue(uris) } catch (t: Throwable) { Log.i(TAG, "chooser answer: $t") } }

    /** MainActivity.onActivityResult, before SongFiles. Returns true when the request code was ours. */
    fun onResult(req: Int, resultCode: Int, data: Intent?): Boolean {
        if (req == REQ_SAVE) { savePicked(if (resultCode == Activity.RESULT_OK) data?.data else null); return true }
        if (!ChooserRules.isChooserCode(req)) return false
        val c = chooser
        if (c == null || c.code != req) {                 // the result of a chooser that a newer one cancelled: already answered, dropped
            if (req == lostChooser) {                     // N6: asked for before a restart: the new page cannot take the file
                lostChooser = -1
                val a = act?.get()
                if (a != null && resultCode == Activity.RESULT_OK) toast(a, "The app restarted while the file picker was open: pick the file again.")
            }
            return true
        }
        chooser = null
        val uris = try { if (resultCode == Activity.RESULT_OK) WebChromeClient.FileChooserParams.parseResult(resultCode, data) else null } catch (t: Throwable) { Log.i(TAG, "parse: $t"); null }
        notePicked(if (uris == null || uris.isEmpty()) null else uris)   // before the answer: the page asks for the name as the file arrives
        answer(c.cb, if (uris == null || uris.isEmpty()) null else uris)
        return true
    }

    // ---- save: a download of a blob: URL ---------------------------------------------------------------------------------------------------------------------------------------

    private class Transfer(val id: String, val file: File, val asm: ChunkAssembler, val disposition: String?) {
        @Volatile var name: String = ""
        @Volatile var mime: String = ""
        @Volatile var lastChunkAt = System.currentTimeMillis()
        @Volatile var done = false
        @Volatile var gotChunk = false
        /** The name the provider shows for the file picked in the save dialog (DISPLAY_NAME), set once the picker answered: a rename in the dialog is what the page is told. */
        @Volatile var shown: String? = null
        val startedAt = System.currentTimeMillis()
        /** The one report of how this transfer ended (saved / cancelled / failed) to the page. */
        val reporter = SaveReporter { o, r -> postResult(SaveNames.reported(shown, disposition, name, mime), o, r) }
    }
    private val transfers = java.util.concurrent.ConcurrentHashMap<String, Transfer>()
    private val ready = ArrayDeque<Transfer>()          // main thread only: received, waiting for the save picker
    private var saving: Transfer? = null                // main thread only: its save picker is open

    private val taken = TakenUrls()                 // blob URLs the page-side intercept already took: the DownloadListener must not save them a second time

    private fun newTransfer(ctx: Context, disposition: String?, name: String?, mime: String?): Transfer? {
        if (transfers.size >= MAX_OPEN) { val nm = SaveNames.choose(disposition, name, mime); toast(ctx, SaveMessages.failed(nm, "too many saves at once")); postResult(nm, SaveOutcome.FAILED, "too many saves at once"); return null }
        val id = "d" + ids.getAndIncrement()
        val f = File(ctx.cacheDir, "$PREFIX$id.part")
        val t = Transfer(id, f, ChunkAssembler(FileSink(f)), disposition)
        t.mime = mime ?: ""; if (!name.isNullOrBlank()) t.name = name
        transfers[id] = t
        watch(t)
        return t
    }

    /** DownloadListener.onDownloadStart (main thread): the FALLBACK for a blob download that does reach the listener (the page-side intercept below normally takes the click first). Only `blob:` URLs; one save is never handled twice. */
    fun onDownload(a: Activity, web: WebView, url: String?, contentDisposition: String?, mimeType: String?) {
        if (url == null || !url.startsWith("blob:")) return
        if (taken.wasTaken(url)) { Log.i(TAG, "download listener: $url was taken by the page intercept, ignored"); return }
        taken.take(url)
        Stats.listener++
        Log.i(TAG, "download listener fallback took a blob download")
        var id: String? = null
        try {
            val t = newTransfer(a, contentDisposition, null, mimeType) ?: return
            id = t.id
            web.evaluateJavascript(script(url, t.id, SaveNames.fromDisposition(contentDisposition)), null)   // fetches the blob NOW (the page revokes it after 5 s); the answer is the chunks
        } catch (t: Throwable) { Log.i(TAG, "download: $t"); id?.let { i -> transfers[i]?.reporter?.report(SaveOutcome.FAILED, SaveMessages.reason(t)); drop(i) }; toast(a, SaveMessages.failed("the file", SaveMessages.reason(t))) }
    }

    /**
     * n1/native-render: a file the SHELL wrote (the native export: LiveBridge.renderPump), saved exactly as a page download is once its last chunk is in: the system "save as" dialog with [name], the copy
     * to the chosen place on the writer thread, the Toast with the real outcome and `window.__tpSaveDone(name, outcome, reason)` for the page. The file (in the app's cache) is deleted when the save ends
     * whichever way. Any thread.
     */
    fun saveFile(file: java.io.File, name: String, mime: String) {
        main.post {
            val a = act?.get()
            if (a == null) { postResult(name, SaveOutcome.FAILED, "the app was closed"); try { file.delete() } catch (e: Throwable) { }; return@post }
            if (transfers.size >= MAX_OPEN) { toast(a, SaveMessages.failed(name, "too many saves at once")); postResult(name, SaveOutcome.FAILED, "too many saves at once"); try { file.delete() } catch (e: Throwable) { }; return@post }
            val t = Transfer("r" + ids.getAndIncrement(), file, ChunkAssembler(FileSink(file)), null)
            t.name = name; t.mime = mime; t.gotChunk = true; t.done = true
            transfers[t.id] = t
            Log.i(TAG, "native render ${file.length()} bytes: save dialog for $name")
            received(t)
        }
    }

    /** Before the first page load: the tracker runs at document start in every load of the app's page (when the WebView supports it). */
    fun installDocumentStart(web: WebView) {
        try {
            if (androidx.webkit.WebViewFeature.isFeatureSupported(androidx.webkit.WebViewFeature.DOCUMENT_START_SCRIPT)) {
                androidx.webkit.WebViewCompat.addDocumentStartJavaScript(web, TRACKER, setOf("https://appassets.androidplatform.net"))
                Log.i(TAG, "save intercept: document-start script added")
            } else Log.i(TAG, "save intercept: no document-start scripts on this WebView (page callbacks only)")
        } catch (t: Throwable) { Log.i(TAG, "save intercept doc-start: $t") }
    }

    /** Installs the save intercept in the page again (idempotent in the page: a flag). Called from onPageStarted / onPageFinished / onPageCommitVisible, besides the document-start script. */
    fun injectTracker(web: WebView, why: String) {
        try { web.evaluateJavascript(TRACKER, null); Log.i(TAG, "save intercept injected ($why)") } catch (t: Throwable) { Log.i(TAG, "tracker: $t") }
    }

    /**
     * The page's save path (WebView 158 on the Fold: the DownloadListener does NOT fire for the page's programmatic `a.click()` on a blob link). A capture-phase click listener: on an `a[download]` with a `blob:` href it
     * asks the shell for a transfer (`ThunderDl.begin(name, mime, url)`), cancels the click (preventDefault + stopImmediatePropagation: the WebView does nothing else with it) and at once (the page revokes the URL after 5 s)
     * fetches the blob and sends it in 192 KiB chunks (a multiple of 3, so only the last base64 piece is padded) (FileReader.readAsDataURL, a yield between chunks). No `ThunderDl` (or no `begin`): the click is left alone. Every `a[download]` click is remembered by name (fallback names for the listener path).
     */
    /**
     * The File System Access pickers are hidden from the page (1002 on the Fold: Save did nothing). The page prefers `showSaveFilePicker` when it exists (it never checks for Android there), but this app targets
     * SDK 35, where the WebView keeps File System Access OFF (`ENABLE_FILE_SYSTEM_ACCESS` is enabled only after VANILLA_ICE_CREAM): the method can exist and reject at once, often as an AbortError, which the page reads as
     * "the user cancelled" and silently stops. With the methods gone, `canFS` is false and every save takes the `<a download>` path the intercept below handles. Runs before the page's own scripts (document start).
     */
    private const val HIDE_FSA = "['showSaveFilePicker','showOpenFilePicker','showDirectoryPicker'].forEach(function(n){try{Object.defineProperty(window,n,{value:undefined,writable:true,configurable:true});}catch(x){try{window[n]=undefined;}catch(y){}}});"

    /**
     * "Show chains on Mobile" is ON by default in this app (the page's own default is off, and this origin has its own localStorage). The page reads `thunderplus-mobile-chains-v1` ('1' on, '0' off) when it loads:
     * seeded to '1' only while unset (null), so a user who turned it off ('0') stays off. Runs at document start, before the page's scripts; wrapped in try/catch (storage can throw).
     */
    private const val SEED_CHAINS = "try{if(window.localStorage.getItem('thunderplus-mobile-chains-v1')===null)window.localStorage.setItem('thunderplus-mobile-chains-v1','1');}catch(x){}"

    /** Save counters for COPY RESULTS (the owner's only window into a save that "did nothing"). */
    object Stats {
        @Volatile var pings = 0; @Volatile var intercepted = 0; @Volatile var listener = 0; @Volatile var pickers = 0; @Volatile var saved = 0; @Volatile var cancelled = 0; @Volatile var failed = 0
        @Volatile var last = "none"
        fun line(): String = "saves: page intercept installed ${pings}x, saves started $intercepted (+$listener by the download listener), save dialogs $pickers, saved $saved, not saved $cancelled, failed $failed; last: $last"
    }

    private const val TRACKER = "(function(){" +
        HIDE_FSA + SEED_CHAINS + "if(window.__tpDlTrack)return;window.__tpDlTrack=1;var m=window.__tpDlNames={},k=[];" +
        "function ping(){try{if(!window.__tpPing&&window.ThunderDl&&ThunderDl.ping){window.__tpPing=1;ThunderDl.ping();}}catch(x){}}ping();document.addEventListener('DOMContentLoaded',ping);" +
        "document.addEventListener('click',function(e){var a=null;try{a=e.target&&e.target.closest&&e.target.closest('a[download]');}catch(x){}" +
        "if(!a||!a.href||a.href.indexOf('blob:')!==0)return;var u=a.href,n=a.getAttribute('download')||'';" +
        "if(!(u in m))k.push(u);m[u]=n;while(k.length>20)delete m[k.shift()];" +
        "var T=window.ThunderDl;if(!T||!T.begin)return;var id='';try{id=T.begin(n,'',u);}catch(x){id='';}" +
        "e.preventDefault();e.stopImmediatePropagation();if(!id)return;" +
        "(async function(){try{var b=await (await fetch(u)).blob();var CH=196608,c=Math.max(1,Math.ceil(b.size/CH));" +
        "for(var i=0;i<c;i++){var d=await new Promise(function(ok,no){var r=new FileReader();r.onload=function(){ok(String(r.result));};r.onerror=function(){no(r.error||new Error('read failed'));};r.readAsDataURL(b.slice(i*CH,Math.min(b.size,(i+1)*CH)));});" +
        "d=d.slice(d.indexOf(',')+1);if(T.chunk(id,i,i===c-1,n,b.type||'',d)!=='ok')return;await new Promise(function(r){setTimeout(r,0);});}}" +
"catch(err){try{T.abort(id,String((err&&err.message)||err));}catch(x){}}})();},true);})();"

    /** The script run in the page. [url] and the names are JSON strings (valid JavaScript literals). A refused chunk (the reply is not "ok") ends it: the shell has already failed the transfer. */
    private fun script(url: String, id: String, cdName: String?): String =
        "(async function(u,id,cn){var T=window.ThunderDl;if(!T)return;try{" +
        "var nm=cn||((window.__tpDlNames||{})[u])||'';var b=await (await fetch(u)).blob();var CH=196608,n=Math.max(1,Math.ceil(b.size/CH));" +
        "for(var i=0;i<n;i++){var d=await new Promise(function(ok,no){var r=new FileReader();r.onload=function(){ok(String(r.result));};r.onerror=function(){no(r.error||new Error('read failed'));};r.readAsDataURL(b.slice(i*CH,Math.min(b.size,(i+1)*CH)));});" +
        "d=d.slice(d.indexOf(',')+1);if(T.chunk(id,i,i===n-1,nm,b.type||'',d)!=='ok')return;await new Promise(function(r){setTimeout(r,0);});}" +
"}catch(e){try{T.abort(id,String((e&&e.message)||e));}catch(x){}}})(${JSONObject.quote(url)},${JSONObject.quote(id)},${if (cdName == null) "null" else JSONObject.quote(cdName)})"

    /** The only object the page can call (addJavascriptInterface "ThunderDl"): it accepts chunks and an abort, nothing else. Called on a WebView binder thread. */
    class Receiver(private val ctx: Context) {
        /** True: this shell tells the page how every intercepted save ended (`window.__tpSaveDone`), so the page may wait for it before it calls the song saved. Older shells have no such method. */
        @JavascriptInterface fun reportsResult(): Boolean = true

        /** The file the last open picker returned: `{"name":"acid.thunder","size":1234}` (the provider's DISPLAY_NAME and SIZE), or "" (none, several files, no name, or the provider did not answer in 2 s). Taken once per pick. */
        @JavascriptInterface fun pickedName(): String {
            return try { val f = pickedLookup ?: return ""; pickedLookup = null; f.get(2, java.util.concurrent.TimeUnit.SECONDS) } catch (e: Throwable) { Log.i(TAG, "pickedName: $e"); "" }
        }

        /** The page's Save was pressed (before it builds the file): raise the render-ahead floor now. Fire-and-forget; the shell lifts it when the save ends or after 10 s. */
        @JavascriptInterface fun saveStarting() { try { WebFiles.saveStarting() } catch (e: Throwable) { Log.i(TAG, "saveStarting: $e") } }

        /** The tracker says once per page load that it is installed (for logcat). */
        @JavascriptInterface fun ping() { Stats.pings++; Log.i(TAG, "save intercept installed in the page") }

        /** The page's click on a blob download link: a transfer id to send chunks to, or "" when refused (the owner has been told). [url] is remembered so the DownloadListener never saves it again. */
        @JavascriptInterface fun begin(name: String?, mime: String?, url: String?): String {
            return try {
                saveStarting()   // fallback for a page that does not call saveStarting() itself (idempotent)
                if (url != null && url.startsWith("blob:")) taken.take(url)
                Stats.intercepted++; Stats.last = "started ${(name ?: "").take(60)}"
                Log.i(TAG, "save intercepted: ${(name ?: "").take(60)}")
                newTransfer(ctx, null, name?.take(300), mime?.take(100))?.id ?: ""
            } catch (e: Throwable) { Log.i(TAG, "begin: $e"); postResult(SaveNames.choose(null, name, mime), SaveOutcome.FAILED, SaveMessages.reason(e)); main.post { toast(ctx, SaveMessages.failed(SaveNames.choose(null, name, mime), SaveMessages.reason(e))) }; "" }
        }

        @JavascriptInterface fun chunk(id: String?, seq: Int, last: Boolean, name: String?, mime: String?, b64: String?): String {
            return try {
                val t = transfers[id ?: ""] ?: return "unknown transfer"
                if (t.done) return "transfer finished"
                t.lastChunkAt = System.currentTimeMillis(); t.gotChunk = true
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

    private fun nameOf(t: Transfer): String = SaveNames.reported(t.shown, t.disposition, t.name, t.mime)

    private fun fail(t: Transfer, why: String) {
        Log.i(TAG, "transfer ${t.id}: $why"); Stats.failed++; Stats.last = "failed: ${why.take(80)}"
        val a = act?.get()
        t.reporter.report(SaveOutcome.FAILED, why.take(120))
        if (transfers.remove(t.id) != null) { try { t.file.delete() } catch (e: Throwable) { }; main.post { if (a != null) toast(a, SaveMessages.failed(nameOf(t), why)) } }
    }

    private fun drop(id: String) { transfers.remove(id)?.let { t -> try { t.asm.abort("dropped") } catch (e: Throwable) { }; try { t.file.delete() } catch (e: Throwable) { } } }

    /** A transfer that sends nothing for [SaveWatch.FIRST_CHUNK_MS] (the page did not hand over the file), or stops sending later (the page closed), is dropped with a message instead of waiting for ever. */
    private fun watch(t: Transfer) {
        main.postDelayed({
            if (t.done || !transfers.containsKey(t.id)) return@postDelayed
            val v = SaveWatch.verdict(t.gotChunk, System.currentTimeMillis() - t.startedAt, System.currentTimeMillis() - t.lastChunkAt)
            when (v) {
                SaveWatch.Verdict.NO_FILE -> { val why = "the page did not hand over the file"; if (t.asm.abort(why)) fail(t, why) else { t.reporter.report(SaveOutcome.FAILED, why); drop(t.id) } }
                SaveWatch.Verdict.STALLED -> { val why = "no data from the page"; if (t.asm.abort(why)) fail(t, why) else { t.reporter.report(SaveOutcome.FAILED, why); drop(t.id) } }
                SaveWatch.Verdict.WAIT -> watch(t)
            }
        }, SaveWatch.POLL_MS)
    }

    // main thread from here
    private fun received(t: Transfer) { ready.addLast(t); showNext() }

    private fun showNext() {
        if (saving != null) return
        val a = act?.get()
        while (true) {
            val t = ready.removeFirstOrNull() ?: return
            if (a == null || a.isFinishing || a.isDestroyed) { t.reporter.report(SaveOutcome.FAILED, "the app was closed"); drop(t.id); continue }
            try {
                val name = nameOf(t)
                val i = Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(SaveNames.mimeFor(t.mime, name)).putExtra(Intent.EXTRA_TITLE, name)
                saving = t
                a.startActivityForResult(i, REQ_SAVE)
                Stats.pickers++; Stats.last = "save dialog for $name"
                return
            } catch (e: Throwable) { Log.i(TAG, "save picker: $e"); Stats.failed++; Stats.last = "no save dialog: ${SaveMessages.reason(e)}"; saving = null; t.reporter.report(SaveOutcome.FAILED, "no save dialog on this device"); drop(t.id); toast(a, SaveMessages.failed(nameOf(t), "no save dialog on this device")) }
        }
    }

    private fun savePicked(uri: Uri?) {
        val t = saving; saving = null
        val a = act?.get()
        if (t != null) {
            if (uri == null) { Stats.cancelled++; Stats.last = "not saved (dialog cancelled)"; t.reporter.report(SaveOutcome.CANCELLED, "dialog cancelled"); drop(t.id); if (a != null) toast(a, SaveMessages.notSaved()) }
            else if (a == null) { t.reporter.report(SaveOutcome.FAILED, "the app was closed"); drop(t.id) }
            else {
                val app = a.applicationContext
                try {
                    writer.execute {
                        t.shown = try { shownName(app, uri, "").ifBlank { null } } catch (e: Throwable) { null }   // the name the owner left in the dialog (a rename sticks: reported to the page, shown in the toast)
                        val name = nameOf(t)
                        // the system save dialog already asked "replace?" when the name existed: no second prompt here (ReplaceRules.shouldAsk)
                        val had = try { sizeOf(app, uri) } catch (e: Throwable) { null }
                        if (ReplaceRules.shouldAsk(true, had)) { val shown = shownName(app, uri, name); main.post { askReplace(a, t, uri, shown) }; return@execute }
                        val msg = try { copyOut(app, t.file, uri); Stats.saved++; t.reporter.report(SaveOutcome.SAVED, ""); SaveMessages.saved(name) } catch (e: Throwable) { Log.i(TAG, "write: $e"); Stats.failed++; t.reporter.report(SaveOutcome.FAILED, SaveMessages.reason(e)); SaveMessages.failed(name, SaveMessages.reason(e)) }
                        Stats.last = msg.take(100)
                        drop(t.id)
                        main.post { toast(app, msg) }
                    }
                } catch (e: Throwable) { Stats.failed++; Stats.last = "failed: ${SaveMessages.reason(e)}"; t.reporter.report(SaveOutcome.FAILED, SaveMessages.reason(e)); drop(t.id); toast(a, SaveMessages.failed(nameOf(t), SaveMessages.reason(e))) }
            }
        } else if (uri != null) {   // N6: a place was picked and there is nothing to write into it
            val name = lostSave ?: "the file"
            lostSave = null
            postResult(name, SaveOutcome.FAILED, "the app restarted")
            if (a != null) toast(a, SaveMessages.failed(name, "the app restarted, save it again"))
        }
        showNext()
    }

    private fun sizeOf(ctx: Context, uri: Uri): Long? = ctx.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.SIZE), null, null, null)?.use { c -> if (c.moveToFirst() && !c.isNull(0)) c.getLong(0) else null }
    private fun shownName(ctx: Context, uri: Uri, fallback: String): String = try { ctx.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c -> if (c.moveToFirst() && !c.isNull(0)) c.getString(0) else null } } catch (e: Throwable) { null } ?: fallback

    /** The Replace dialog that is open (main thread only) and the way to end it as cancelled; null when none. */
    private var replaceOpen: Pair<android.app.AlertDialog, () -> Unit>? = null

    /** MainActivity.onDestroy (main thread): a Replace dialog still open is removed by Android without its cancel listener, so end it here as cancelled (the page is told, the transfer is dropped). */
    fun onActivityDestroyed(a: Activity? = null) {
        // A-02: a save picker (or chooser) the destroyed Activity owned never delivers its result; without this `saving` stays set and every later save queues behind it for the life of the process.
        // Only when the destroyed Activity is the attached one (a newer one may already own the pickers).
        if (a == null || act?.get() === a) {
            // N6: an Activity that is destroyed but not finishing is re-created and gets the picker's answer: its save waits for that ([restoreState])
            if (a == null || a.isFinishing) {
                val s = saving; saving = null
                if (s != null) { try { s.reporter.report(SaveOutcome.FAILED, "the app was closed") } catch (e: Throwable) { }; drop(s.id) }
            }
            while (true) { val t = ready.removeFirstOrNull() ?: break; try { t.reporter.report(SaveOutcome.FAILED, "the app was closed") } catch (e: Throwable) { }; drop(t.id) }
            chooser?.let { chooser = null; answer(it.cb, null) }
        }
        val r = replaceOpen ?: return
        replaceOpen = null
        try { r.first.dismiss() } catch (e: Throwable) { }
        r.second()
    }

    /** Main thread. "Replace <name>?" with Replace / Cancel. Cancel leaves the file untouched and tells the page "cancelled" (as a cancelled picker does). Every way out ends the transfer exactly once. */
    private fun askReplace(a: Activity, t: Transfer, uri: Uri, shown: String) {
        val app = a.applicationContext
        val gate = OnceGate()
        val cancel = { if (gate.first()) { replaceOpen = null; Stats.cancelled++; Stats.last = "not saved (replace refused)"; t.reporter.report(SaveOutcome.CANCELLED, "replace refused"); drop(t.id); toast(app, SaveMessages.notSaved()) } }
        if (a.isFinishing || a.isDestroyed) { cancel(); return }
        try {
            val d = android.app.AlertDialog.Builder(a).setTitle(ReplaceRules.title(shown)).setMessage(ReplaceRules.BODY)
                .setPositiveButton("Replace") { _, _ -> if (gate.first()) { replaceOpen = null; writeChosen(app, t, uri) } }
                .setNegativeButton("Cancel") { _, _ -> cancel() }
                .setOnCancelListener { cancel() }.create()
            replaceOpen = Pair(d, { cancel(); Unit })
            d.show()
        } catch (e: Throwable) { Log.i(TAG, "replace dialog: $e"); cancel() }   // no dialog, no overwrite
    }

    private fun writeChosen(app: Context, t: Transfer, uri: Uri) {
        try {
            writer.execute {
                val name = nameOf(t)
                val msg = try { copyOut(app, t.file, uri); Stats.saved++; t.reporter.report(SaveOutcome.SAVED, ""); SaveMessages.saved(name) } catch (e: Throwable) { Log.i(TAG, "write: $e"); Stats.failed++; t.reporter.report(SaveOutcome.FAILED, SaveMessages.reason(e)); SaveMessages.failed(name, SaveMessages.reason(e)) }
                Stats.last = msg.take(100)
                drop(t.id)
                main.post { toast(app, msg) }
            }
        } catch (e: Throwable) { Stats.failed++; t.reporter.report(SaveOutcome.FAILED, SaveMessages.reason(e)); drop(t.id); toast(app, SaveMessages.failed(nameOf(t), SaveMessages.reason(e))) }
    }

    /** temp file -> the chosen document, `"wt"` (truncate), flushed to the provider; the number of bytes written must equal the temp file's. */
    private fun copyOut(ctx: Context, src: File, uri: Uri) {
        val want = src.length()
        var got = 0L
        src.inputStream().use { inp ->   // opened BEFORE the document: "wt" empties it, so nothing is touched unless the new bytes are there to read
            val pfd = ctx.contentResolver.openFileDescriptor(uri, "wt") ?: throw java.io.IOException("the location could not be opened")
            pfd.use { p ->
                FileOutputStream(p.fileDescriptor).use { out ->
                    val buf = ByteArray(256 * 1024)
                    while (true) { val n = inp.read(buf); if (n < 0) break; out.write(buf, 0, n); got += n }
                    out.flush()
                    try { out.fd.sync() } catch (e: Exception) { }   // a cloud provider's pipe cannot sync: not an error
                }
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
