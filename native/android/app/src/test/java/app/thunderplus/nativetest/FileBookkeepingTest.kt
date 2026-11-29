package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

// Review package 7: put de-duplication (P2-7), bounded sessions and backup slot names (P3-5), one update check at a time (P3-6). No Android.
class FileBookkeepingTest {
    /** The Recovery.put decision with a counting writer, as Recovery.put uses PutDedupe. */
    private class Sim(var diskOk: Boolean = true) {
        val d = PutDedupe(); var writes = 0; var failNext = false
        fun put(text: String, title: String = "t", file: String? = null) {
            val sig = d.sign(text, title, file)
            if (d.isDuplicate(sig) && diskOk) return
            if (!failNext) { writes++; d.wrote(sig) } else { failNext = false; d.reset() }
        }
    }

    @Test fun sameTextTwiceIsOneWrite() { val s = Sim(); s.put("abc"); s.put("abc"); assertEquals(1, s.writes) }
    @Test fun changedTextIsWritten() { val s = Sim(); s.put("abc"); s.put("abd"); s.put("abd"); s.put("abc"); assertEquals(3, s.writes) }
    @Test fun sameLengthDifferentTextIsWritten() { val s = Sim(); s.put("ab"); s.put("ba"); assertEquals(2, s.writes) }
    @Test fun titleOrFileChangeIsWritten() { val s = Sim(); s.put("x", "a"); s.put("x", "b"); s.put("x", "b", "f"); assertEquals(3, s.writes) }
    @Test fun afterClearTheSameTextIsWrittenAgain() { val s = Sim(); s.put("abc"); s.d.reset(); s.put("abc"); assertEquals(2, s.writes) }
    @Test fun afterFailedWriteTheSameTextIsWrittenAgain() { val s = Sim(); s.put("a"); s.failNext = true; s.put("b"); s.put("b"); s.put("b"); assertEquals(2, s.writes) }   // a, (failed b is not counted), b once more, then the duplicate is skipped
    @Test fun missingFileOnDiskIsWrittenAgain() { val s = Sim(); s.put("a"); s.diskOk = false; s.put("a"); assertEquals(2, s.writes) }
    @Test fun emptyAndLongTextsSign() { val d = PutDedupe(); assertNotEquals(d.sign("", "", null), d.sign("\u0000", "", null)); assertEquals(d.sign("x".repeat(100000), "", null), d.sign("x".repeat(100000), "", null)) }

    @Test fun lruKeepsTheNewestAndTouchedEntries() {
        val m = LruMap<String, Int>(3)
        m["a"] = 1; m["b"] = 2; m["c"] = 3
        assertEquals(1, m["a"])          // a is now the most recently used
        m["d"] = 4                       // b (the least recently used) goes
        assertNull(m["b"]); assertEquals(3, m.size())
        assertEquals(listOf("c", "a", "d"), m.keys())
        m["a"] = 10; assertEquals(10, m["a"]); assertEquals(3, m.size())
        for (i in 0 until 100) m["k$i"] = i
        assertEquals(3, m.size())
    }

    @Test fun backupTagIsA16CharDigestAndDistinguishesCollidingKeys() {
        assertEquals("Aa".hashCode(), "BB".hashCode())      // a real hashCode collision
        assertEquals(BackupNames.legacyTag("Aa"), BackupNames.legacyTag("BB"))
        assertNotEquals(BackupNames.tag("Aa"), BackupNames.tag("BB"))
        val t = BackupNames.tag("content://x/y"); assertEquals(16, t.length); assertTrue(t.all { it in "0123456789abcdef" })
        assertEquals("e3b0c44298fc1c14", BackupNames.tag(""))   // SHA-256("") starts e3b0c44298fc1c14
    }

    @Test fun oldBackupsAreKeptAndCountedAfterTheRename() {
        val d = File.createTempFile("bkp", "").let { it.delete(); it.mkdirs(); it }
        val key = "content://doc/1"; val legacy = BackupNames.legacyTag(key); val tag = BackupNames.tag(key)
        for (i in 1..3) { assertTrue(Backups.make(d, legacy, ByteArray(5) { 1 }, 3, 1000L + i)); File(d, "$legacy-${1000L + i}.bak").setLastModified(1000L + i) }
        assertTrue(Backups.make(d, tag, ByteArray(7) { 2 }, 3, 2000, listOf(legacy)))
        assertTrue(File(d, "$tag-2000.bak").isFile)
        assertEquals(listOf("$legacy-1002.bak", "$legacy-1003.bak", "$tag-2000.bak").sorted(), d.listFiles()!!.map { it.name }.sorted())   // nothing lost beyond the usual newest-3 rule
        d.deleteRecursively()
    }

    @Test fun secondUpdateCheckIsRefusedUntilTheFirstLeaves() {
        val g = OneAtATime()
        assertTrue(g.tryEnter()); assertFalse(g.tryEnter()); assertFalse(g.tryEnter())
        g.leave(); assertTrue(g.tryEnter())
    }
}
