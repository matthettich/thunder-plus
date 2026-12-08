package app.thunderplus.nativetest

/**
 * NAT-027: back-pressure for what the page sends to [LiveBridge] while its one worker is busy (a song load can block it for ~20 s). Same numbers as the desktop's bridge_session.h: 8192 messages and 256 MiB
 * queued, and one message at most [maxMsgBytes]. [tryAcquire] before the task is queued, [release] when it has run (or was never queued). A control message (stop, reset, small) may use the [reserve]
 * beyond the cap, so Stop still gets through a full queue. Thread-safe; no allocation after construction.
 */
class IngressBudget(private val maxMsgs: Int = 8192, private val maxBytes: Long = 256L shl 20, private val maxMsgBytes: Long = (16L shl 20) + 65536, private val reserve: Int = 64) {
    private var msgs = 0
    private var bytes = 0L
    @Synchronized fun tryAcquire(size: Long, control: Boolean = false): Boolean {
        if (size < 0 || size > maxMsgBytes) return false
        val extra = if (control) reserve else 0
        if (msgs + 1 > maxMsgs + extra) return false
        if (!control && bytes + size > maxBytes) return false
        msgs++; bytes += size
        return true
    }
    @Synchronized fun release(size: Long) { if (msgs > 0) msgs--; bytes = maxOf(0L, bytes - size) }
    val queuedMsgs: Int @Synchronized get() = msgs
    val queuedBytes: Long @Synchronized get() = bytes
}

/** NAT-028: the base64 fallback file message "pid|id|offsetBytes|totalBytes|last|base64". Parsing never throws: a bad number is a null (the caller answers file.done {ok:false}). */
class FilePutMsg(val pid: Int, val id: Int, val off: Long, val total: Long, val last: Boolean, val b64: String) {
    companion object {
        /** null when the message is not even six fields (ignored, as before). [pidOf] gives the pid to answer a refusal with (-1 when unreadable). */
        fun split(msg: String): List<String>? { val p = msg.split('|', limit = 6); return if (p.size < 6) null else p }
        fun pidOf(parts: List<String>): Int = parts[0].toIntOrNull() ?: -1
        fun parse(parts: List<String>): FilePutMsg? {
            val pid = parts[0].toIntOrNull() ?: return null
            val id = parts[1].toIntOrNull() ?: return null
            val off = parts[2].toLongOrNull() ?: return null
            val total = parts[3].toLongOrNull() ?: return null
            return FilePutMsg(pid, id, off, total, parts[4] == "1", parts[5])
        }
    }
}
