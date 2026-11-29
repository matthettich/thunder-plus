package app.thunderplus.nativetest

import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Review package 7 (P2-7, P3-5, P3-6): small pure decisions, no android.* imports, JVM-tested (FileBookkeepingTest).
 */

/**
 * P2-7: `recovery.put` is skipped when its text (length + 64-bit hash), title and file equal the last SUCCESSFUL write. Forgotten ([reset]) whenever the copy on disk is deleted or a write fails,
 * so a later identical put after a clear is written again. Thread-safe (the recovery thread writes; the same thread drops, but the tracker may call from elsewhere).
 */
class PutDedupe {
    class Sig(val length: Int, val hash: Long, val title: String, val file: String?) {
        override fun equals(other: Any?) = other is Sig && other.length == length && other.hash == hash && other.title == title && other.file == file
        override fun hashCode() = (hash xor (hash ushr 32)).toInt() * 31 + length
    }

    private var last: Sig? = null

    /** FNV-1a 64 over the UTF-16 chars (no 24 MB byte copy is needed to decide). */
    fun sign(text: String, title: String, file: String?): Sig {
        var h = -0x340d631b7bdddcdbL   // 0xcbf29ce484222325
        for (i in text.indices) { h = (h xor text[i].code.toLong()) * 0x100000001b3L }
        return Sig(text.length, h, title, file)
    }

    /** true when [s] is what the last successful write stored. */
    @Synchronized fun isDuplicate(s: Sig): Boolean = last == s
    /** Call after a write that succeeded. */
    @Synchronized fun wrote(s: Sig) { last = s }
    /** Call when the copy is deleted, cleared, restored or a write failed (the disk no longer matches). */
    @Synchronized fun reset() { last = null }
}

/** P3-5: a bounded, access-ordered map (least recently used out first). An in-flight open/save holds its own reference and re-inserts at its end, so an eviction cannot break one. */
class LruMap<K, V>(private val max: Int) {
    private val m = object : LinkedHashMap<K, V>(16, 0.75f, true) { override fun removeEldestEntry(e: MutableMap.MutableEntry<K, V>?) = size > max }
    @Synchronized operator fun get(k: K): V? = m[k]
    @Synchronized operator fun set(k: K, v: V) { m[k] = v }
    @Synchronized fun remove(k: K): V? = m.remove(k)
    @Synchronized fun size(): Int = m.size
    @Synchronized fun keys(): List<K> = m.keys.toList()
}

/** P3-5: names of the private backup slot of a file. */
object BackupNames {
    /** The slot name before package 7: collision-prone (two URIs with one hashCode shared a slot). Backups already on the phone are under this name. */
    fun legacyTag(key: String): String = Integer.toHexString(key.hashCode())
    /** 16 hex chars (64 bits) of SHA-256 of the key. */
    fun tag(key: String): String = MessageDigest.getInstance("SHA-256").digest(key.toByteArray(Charsets.UTF_8)).take(8).joinToString("") { "%02x".format(it) }
}

/** P3-6: one at a time. [tryEnter] is true for the first caller only, until [leave]. */
class OneAtATime {
    private val busy = AtomicBoolean(false)
    fun tryEnter(): Boolean = busy.compareAndSet(false, true)
    fun leave() { busy.set(false) }
}
