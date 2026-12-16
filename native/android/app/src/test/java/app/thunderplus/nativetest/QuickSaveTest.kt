package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

// QUICK SAVE (build 836): the pure rules of a save that finds no session (after an app relaunch). No Android.
class QuickSaveTest {
    private val doc = "content://com.android.externalstorage.documents/document/primary%3ASongs%2Fa.thunder"
    private val tree = "content://com.android.externalstorage.documents/tree/primary%3ASongs"

    @Test fun aGrantCoversItsFileAndTheDocumentsOfAGrantedTree() {
        assertTrue(QuickSave.covers(doc, doc))
        assertTrue(QuickSave.covers(tree, "$tree/document/primary%3ASongs%2Fa.thunder"))
        assertFalse(QuickSave.covers(tree, doc))                                             // another file is not covered
        assertFalse(QuickSave.covers("$tree/document/x", "$tree/document/x/document/y"))     // only a tree grant covers below it
        assertFalse(QuickSave.covers(tree, "$tree-other/document/a"))
    }

    @Test fun noWriteGrantOrNoFileMeansNoLazySession() {
        assertEquals(LazyOpen.NO_GRANT, QuickSave.lazyOpen(false, Stamp(1, 1)))
        assertEquals(LazyOpen.NO_GRANT, QuickSave.lazyOpen(false, null))
        assertEquals(LazyOpen.GONE, QuickSave.lazyOpen(true, null))
        assertEquals(LazyOpen.OK, QuickSave.lazyOpen(true, Stamp(5, 9)))
    }

    @Test fun theLazySessionStartsFromWhatThePageLastSaw() {
        val now = Stamp(2000, 500)
        assertEquals(Stamp(1000, 400), QuickSave.lazyStamp(1000, 400, now))
        assertEquals(Stamp(0, 400), QuickSave.lazyStamp(0, 400, now))        // only the size known
        assertEquals(Stamp(1000, -1), QuickSave.lazyStamp(1000, -1, now))    // only the time known
        assertEquals(now, QuickSave.lazyStamp(0, -1, now))                   // nothing known: the file as it is now
    }

    @Test fun aFileChangedWhileTheAppWasClosedIsAConflictAndANormalOneIsNot() {
        val seen = QuickSave.lazyStamp(1000, 400, Stamp(2000, 500))
        assertEquals(Underneath.CHANGED, FileRules.underneath(seen, Stamp(2000, 500)))
        assertEquals(Underneath.SAME, FileRules.underneath(QuickSave.lazyStamp(2000, 500, Stamp(2000, 500)), Stamp(2000, 500)))
        assertEquals(Underneath.GONE, FileRules.underneath(seen, null))
    }

    @Test fun theCurrentSongsGrantIsNeverTrimmedEvenWhenItIsTheOldest() {
        val g = (1..12).map { Grant("f$it", it.toLong()) } + Grant("tree", 0)
        val keep = QuickSave.pinned(listOf("tree"), "f1")
        val gone = GrantRules.toRelease(g, keep, 8)
        assertFalse("f1" in gone); assertFalse("tree" in gone)
        assertEquals(listOf("f4", "f3", "f2"), gone)         // 8 newest (f5..f12) stay besides the pinned ones
        assertEquals(setOf("tree"), QuickSave.pinned(listOf("tree"), null))
        assertEquals(setOf("tree"), QuickSave.pinned(listOf("tree"), ""))
    }

    @Test fun bomIsDetected() {
        assertTrue(TextCodec.hasBom(byteArrayOf(0xEF.toByte(), 0xBB.toByte(), 0xBF.toByte(), 0x7B)))
        assertFalse(TextCodec.hasBom(byteArrayOf(0x7B, 0x7D)))
        assertFalse(TextCodec.hasBom(ByteArray(0)))
    }
}
