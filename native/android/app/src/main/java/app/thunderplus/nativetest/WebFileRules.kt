package app.thunderplus.nativetest

import java.io.IOException
import java.util.Base64

// N2 (Open / Save in the WebView): the PURE parts of WebFiles.kt (no android.* import: the JVM tests in app/src/test run them).
// WHY: the page uses the plain browser paths on Android (an <input type=file> to open; an <a download> on a blob: URL to save). A WebView supports neither unless the app implements them:
// WebFiles.kt does (onShowFileChooser, a DownloadListener, a chunk receiver); the rules below decide what the system picker is asked for, what a saved file is called and whether a chunk is accepted.

/** What the system file picker is asked for, from the `accept` of a page's file input. */
object ChooserRules {
    /** [type] goes to Intent.setType; [extraTypes] (2 or more specific types) go to EXTRA_MIME_TYPES with the any-type wildcard as the type. */
    data class Plan(val type: String, val extraTypes: List<String>, val multiple: Boolean)

    private val MIME = Regex("^[a-z0-9][a-z0-9!#\\$&^_.+-]*/(\\*|[a-z0-9][a-z0-9!#\\$&^_.+-]*)\\z")

    /**
     * [accept]: FileChooserParams.acceptTypes (each entry may itself be a comma list; null / empty / blank = no filter). Only a list of real MIME types narrows the picker; as soon as one entry is an
     * extension (".thunder": Android knows no type for it, and a custom file often arrives as application/octet-stream) or is not a MIME type at all, the filter is dropped and every file is shown:
     * the page checks what it is given (the page says the same in a comment in openProj).
     */
    fun plan(accept: Array<String>?, multiple: Boolean): Plan {
        val all = ArrayList<String>()
        for (e in accept ?: emptyArray()) for (p in e.split(',')) { val t = p.trim().lowercase(); if (t.isNotEmpty()) all.add(t) }
        val any = Plan("*/*", emptyList(), multiple)
        if (all.isEmpty() || all.any { it == "*/*" || it == "*" || !MIME.matches(it) }) return any
        val types = all.distinct()
        return if (types.size == 1) Plan(types[0], emptyList(), multiple) else Plan("*/*", types, multiple)
    }

    /** One request code per chooser (a rotating range): the result of a chooser that was cancelled by a newer one is recognised by its code and dropped. */
    const val CODE_BASE = 7320
    const val CODE_COUNT = 8
    fun codeFor(seq: Int): Int = CODE_BASE + Math.floorMod(seq, CODE_COUNT)
    fun isChooserCode(code: Int): Boolean = code >= CODE_BASE && code < CODE_BASE + CODE_COUNT
}

/** The name and type of a file the page saved. */
object SaveNames {
    const val DEFAULT_MIME = "application/octet-stream"
    private val DISP_STAR = Regex("filename\\*\\s*=\\s*([A-Za-z0-9-]*)'[^']*'([^;]+)", RegexOption.IGNORE_CASE)
    private val DISP_PLAIN = Regex("filename\\s*=\\s*(\"([^\"]*)\"|[^;]+)", RegexOption.IGNORE_CASE)

    /** The file name in a Content-Disposition header (RFC 6266: filename*= first, then filename=), or null. Not sanitised: [clean] does that. */
    fun fromDisposition(cd: String?): String? {
        if (cd.isNullOrBlank()) return null
        DISP_STAR.find(cd)?.let { m ->
            val v = percentDecode(m.groupValues[2].trim(), m.groupValues[1])
            if (v.isNotBlank()) return v
        }
        DISP_PLAIN.find(cd)?.let { m -> val v = (if (m.groupValues[2].isNotEmpty()) m.groupValues[2] else m.groupValues[1]).trim().trim('"'); if (v.isNotBlank()) return v }
        return null
    }

    private fun percentDecode(s: String, charset: String): String {
        val out = java.io.ByteArrayOutputStream()
        var i = 0
        while (i < s.length) {
            val c = s[i]
            if (c == '%' && i + 2 < s.length && s.substring(i + 1, i + 3).all { it.isDigit() || it.lowercaseChar() in 'a'..'f' }) { out.write(s.substring(i + 1, i + 3).toInt(16)); i += 3 }
            else { out.write(c.toString().toByteArray(Charsets.UTF_8)); i++ }
        }
        return try { String(out.toByteArray(), charset(charset.ifBlank { "UTF-8" })) } catch (e: Exception) { String(out.toByteArray(), Charsets.UTF_8) }
    }

    /** No path, no control characters, no leading dots, at most 120 characters (the extension is kept). Empty after cleaning = null. */
    fun clean(name: String?): String? {
        if (name == null) return null
        var n = name.substringAfterLast('/').substringAfterLast('\\')
        n = n.filter { it.code >= 32 && it.code != 127 && it !in "<>:\"|?*" }.trim().trimStart('.').trim()
        if (n.length > 120) { val dot = n.lastIndexOf('.'); n = if (dot > 0 && n.length - dot <= 12) n.take(120 - (n.length - dot)) + n.substring(dot) else n.take(120) }
        return n.ifEmpty { null }
    }

    private val EXT = mapOf("audio/wav" to "wav", "audio/x-wav" to "wav", "audio/wave" to "wav", "application/zip" to "zip", "audio/midi" to "mid", "audio/mid" to "mid", "audio/mpeg" to "mp3", "audio/flac" to "flac",
        "audio/ogg" to "ogg", "application/json" to "thunder", "text/plain" to "txt", "text/csv" to "csv", "image/png" to "png")
    fun extFor(mime: String?): String = EXT[mimeOnly(mime)] ?: "bin"
    fun mimeOnly(mime: String?): String = (mime ?: "").substringBefore(';').trim().lowercase()

    /** The suggested name: the header's, else the page's (the `download` attribute of the link that was clicked), else `thunder-export.<ext>`. */
    fun choose(disposition: String?, pageName: String?, mime: String?): String =
        clean(fromDisposition(disposition)) ?: clean(pageName) ?: ("thunder-export." + extFor(mime))

    /** What a finished save is REPORTED to the page as: the name the provider shows for the file the owner picked in the save dialog ([shown], DISPLAY_NAME: a rename in the dialog), else [choose] (the name asked for). */
    fun reported(shown: String?, disposition: String?, pageName: String?, mime: String?): String = clean(shown) ?: choose(disposition, pageName, mime)

    /** The file the open picker returned, as JSON for the page (`ThunderDl.pickedName()`): the provider's DISPLAY_NAME (cleaned) and SIZE (-1: unknown). Empty when there is no usable name. */
    fun pickedJson(displayName: String?, size: Long?): String {
        val n = clean(displayName) ?: return ""
        return "{\"name\":" + org.json.JSONObject.quote(n) + ",\"size\":" + (if (size != null && size >= 0) size else -1L) + "}"
    }

    /** The type the save picker is given: octet-stream for a project file (`.thunder`: a JSON type makes the picker append `.json`, giving song.thunder.json), else the blob's type, else octet-stream. The picker only uses it to suggest an extension; a type it does not know is fine. */
    fun mimeFor(blobMime: String?, name: String): String {
        if (name.endsWith(".thunder", true)) return DEFAULT_MIME
        val m = mimeOnly(blobMime)
        if (m.isNotEmpty() && m.contains('/') && m != "*/*") return m
        return if (name.endsWith(".thunder", true) || name.endsWith(".json", true)) "application/json" else DEFAULT_MIME
    }
}

/** Where a received chunk goes (a cache file in WebFiles; memory in the JVM test). */
interface ChunkSink {
    @Throws(IOException::class) fun append(bytes: ByteArray, len: Int)
    @Throws(IOException::class) fun close()
    fun discard()
}

/**
 * Chunks of one file from the page, in order: base64 text, each at most [maxChunkChars], [maxTotal] decoded bytes in all. Any wrong chunk (out of order, a repeat, too big, not base64, over the total,
 * a failed write, anything after the end) ends the transfer: the sink is discarded and every later call is refused. Never throws.
 */
class ChunkAssembler(private val sink: ChunkSink, private val maxTotal: Long = MAX_TOTAL, private val maxChunkChars: Int = MAX_CHUNK_CHARS) {
    companion object {
        const val MAX_CHUNK_CHARS = 2 * 1024 * 1024        // the page sends ~1 MiB of base64 (768 KiB of bytes); twice that is the most one call may carry
        const val MAX_TOTAL = 768L * 1024 * 1024           // decoded bytes in one file (a rendered stem set as a zip is the largest thing the page makes)
    }
    sealed class Result {
        object More : Result()
        data class Done(val bytes: Long) : Result()
        data class Refused(val why: String) : Result()
    }
    private var nextSeq = 0
    private var total = 0L
    private var finished = false
    private var failed: String? = null
    val bytes: Long get() = total
    val isOpen: Boolean get() = !finished && failed == null

    @Synchronized fun accept(seq: Int, last: Boolean, b64: String?): Result {
        failed?.let { return Result.Refused(it) }
        if (finished) return fail("a chunk after the last one")
        if (seq != nextSeq) return fail("chunk $seq arrived when $nextSeq was expected")
        val text = b64 ?: ""
        if (text.length > maxChunkChars) return fail("chunk $seq is too big (${text.length} characters)")
        val raw = try { if (text.isEmpty()) ByteArray(0) else Base64.getDecoder().decode(text) } catch (e: IllegalArgumentException) { return fail("chunk $seq is not valid base64") }
        if (raw.size > maxTotal - total) return fail("the file is over ${maxTotal / (1024 * 1024)} MB")
        try { if (raw.isNotEmpty()) sink.append(raw, raw.size) } catch (e: IOException) { return fail("could not write: " + (e.message ?: "disk error")) }
        catch (e: Throwable) { return fail("could not write: " + (e.message ?: e.javaClass.simpleName)) }
        total += raw.size; nextSeq++
        if (!last) return Result.More
        try { sink.close() } catch (e: Throwable) { return fail("could not finish the file: " + (e.message ?: "disk error")) }
        finished = true
        return Result.Done(total)
    }

    /** The page gave up (or the shell did): drop what was written. Safe to call at any time, any number of times. */
    @Synchronized fun abort(why: String): Boolean { if (finished || failed != null) return false; fail(why); return true }
    val failure: String? @Synchronized get() = failed

    private fun fail(why: String): Result.Refused { failed = why; try { sink.discard() } catch (e: Throwable) { } ; return Result.Refused(why) }
}

/** The words of the toast: the real outcome of a save, never more than what happened. */
object SaveMessages {
    fun saved(name: String): String = "Saved $name"
    fun notSaved(): String = "Not saved"
    fun failed(name: String, reason: String): String = "Couldn't save $name: $reason"
    fun reason(t: Throwable): String = when (t) {
        is OutOfMemoryError -> "out of memory"
        is java.io.FileNotFoundException -> "the location could not be opened"
        else -> (t.message?.takeIf { it.isNotBlank() } ?: t.javaClass.simpleName).take(120)
    }
}

/** The system "save as" picker returns a document it made (empty) or, when the owner picks an existing file, that file with its content. The app is the one that writes over it, so it asks first (`Replace <name>?`). */
object ReplaceRules {
    /** [sizeBytes]: the chosen document's size as its provider reports it (null / negative = unknown). Only a document that visibly holds data counts as "existing": a fresh one is empty, and an unknown size must not nag on every save. */
    fun needsAsk(sizeBytes: Long?): Boolean = sizeBytes != null && sizeBytes > 0
    /** The system picker (ACTION_CREATE_DOCUMENT) already asks "replace?" itself when the typed name exists, so the shell asks only for a write that did NOT go through a system save dialog. */
    fun shouldAsk(viaSystemPicker: Boolean, sizeBytes: Long?): Boolean = !viaSystemPicker && needsAsk(sizeBytes)
    fun title(name: String): String = "Replace ${name.take(80)}?"
    const val BODY = "A file with this name is already there. Saving puts this one over it."
}

/** Runs an action at most once, however many paths (button, back, outside tap, activity destroyed) try to. */
class OnceGate {
    private val done = java.util.concurrent.atomic.AtomicBoolean(false)
    /** True for the first caller only. */
    fun first(): Boolean = done.compareAndSet(false, true)
}

/** Blob URLs the page-side intercept already took (the last [max]): the DownloadListener must not handle the same save again. */
class TakenUrls(private val max: Int = 20) {
    private val urls = ArrayDeque<String>()
    @Synchronized fun take(url: String) { if (!urls.contains(url)) { urls.addLast(url); while (urls.size > max) urls.removeFirst() } }
    @Synchronized fun wasTaken(url: String): Boolean = urls.contains(url)
}

/** When a transfer that gets no data is given up (and the owner is told). */
object SaveWatch {
    const val FIRST_CHUNK_MS = 5_000L
    const val STALL_MS = 45_000L
    const val POLL_MS = 1_000L
    enum class Verdict { WAIT, NO_FILE, STALLED }
    /** [ageMs] since the transfer began, [sinceChunkMs] since the last chunk (or since the start). */
    fun verdict(gotChunk: Boolean, ageMs: Long, sinceChunkMs: Long): Verdict = when {
        !gotChunk -> if (ageMs >= FIRST_CHUNK_MS) Verdict.NO_FILE else Verdict.WAIT
        sinceChunkMs >= STALL_MS -> Verdict.STALLED
        else -> Verdict.WAIT
    }
}

/** How a save ended, as the page hears it (`window.__tpSaveDone(name, wire, reason)`). */
enum class SaveOutcome(val wire: String) { SAVED("saved"), CANCELLED("cancelled"), FAILED("failed") }

/** Delivers one transfer's outcome once: the first [report] calls [sink], every later one is ignored (returns false). Thread-safe. */
class SaveReporter(private val sink: (SaveOutcome, String) -> Unit) {
    private val fired = java.util.concurrent.atomic.AtomicBoolean(false)
    fun report(outcome: SaveOutcome, reason: String): Boolean {
        if (!fired.compareAndSet(false, true)) return false
        try { sink(outcome, reason) } catch (e: Throwable) { }
        return true
    }
}
