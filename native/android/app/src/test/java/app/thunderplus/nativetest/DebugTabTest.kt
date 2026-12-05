package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

// The debug panel tab: hidden by default, debug.tab persisted, debug.open expands, neither message reaches ThunderHost.command; the volume chord fallback.
class DebugTabTest {
    private class Fake(var v: Boolean? = null) : TabStore { override fun saved() = v; override fun save(show: Boolean) { v = show } }
    private fun src(name: String): String = listOf("src/main/java/app/thunderplus/nativetest/$name", "app/src/main/java/app/thunderplus/nativetest/$name").map { File(it) }.first { it.exists() }.readText()

    @Test fun hiddenByDefaultWithNoSavedValueAndNoMessage() {
        val s = DebugTabState(Fake())
        assertFalse(s.tabShown); assertFalse(s.open); assertFalse(s.overlayVisible)
    }

    @Test fun showTrueAndFalseArePersisted() {
        val f = Fake(); val s = DebugTabState(f)
        assertTrue(DebugTab.handle("""{"t":"debug.tab","show":true}""", s))
        assertTrue(s.tabShown); assertTrue(s.overlayVisible); assertEquals(true, f.v)
        assertTrue(DebugTab.handle("""{"t":"debug.tab","show":false}""", s))
        assertFalse(s.tabShown); assertFalse(s.overlayVisible); assertEquals(false, f.v)
    }

    @Test fun theSavedValueIsRightFromLaunch() {
        assertTrue(DebugTabState(Fake(true)).overlayVisible)
        assertFalse(DebugTabState(Fake(false)).overlayVisible)
    }

    @Test fun aMalformedTabMessageIsConsumedButChangesNothing() {
        val f = Fake(); val s = DebugTabState(f)
        assertTrue(DebugTab.handle("""{"t":"debug.tab"}""", s)); assertTrue(DebugTab.handle("""{"t":"debug.tab","show":"yes"}""", s)); assertTrue(DebugTab.handle("""{"t":"debug.tab","show":""", s))
        assertFalse(s.tabShown); assertNull(f.v)
    }

    @Test fun openExpandsEvenWithTheHandleHiddenAndCloseReturnsToHidden() {
        val s = DebugTabState(Fake())
        assertTrue(DebugTab.handle("""{"t":"debug.open"}""", s))
        assertTrue(s.open); assertTrue(s.overlayVisible)
        s.closePanel()
        assertFalse(s.open); assertFalse(s.overlayVisible)
    }

    @Test fun closeWithTheTickOnLeavesTheHandle() {
        val s = DebugTabState(Fake(true)); s.openPanel(); s.closePanel()
        assertTrue(s.overlayVisible)
    }

    @Test fun otherMessagesAreNotTouched() {
        val s = DebugTabState(Fake())
        assertFalse(DebugTab.handle("""{"t":"debug.other"}""", s)); assertFalse(DebugTab.handle("""{"t":"play"}""", s)); assertFalse(DebugTab.handle("not json", s))
    }

    @Test fun bothMessagesAreAnsweredBeforeAnythingReachesTheCore() {
        val b = src("Bridge.kt")
        val at = b.indexOf("DebugTab.handle(")
        assertTrue(at > 0)
        for (later in listOf("SongFiles.handle(", "LiveBridge.handle(", "ThunderHost.command(")) assertTrue("$later comes before DebugTab.handle", b.indexOf(later) > at)
    }

    @Test fun volumeChordUpUpDownDownWithinTheWindow() {
        val c = VolumeChord()
        assertFalse(c.onKey(true, 0)); assertFalse(c.onKey(true, 500)); assertFalse(c.onKey(false, 900)); assertTrue(c.onKey(false, 1200))
        assertFalse(c.onKey(false, 1300))   // the chord starts over
    }

    @Test fun volumeChordIgnoresSlowOrWrongSequences() {
        val c = VolumeChord()
        assertFalse(c.onKey(true, 0)); assertFalse(c.onKey(true, 1000)); assertFalse(c.onKey(false, 2000)); assertFalse(c.onKey(false, 3500))   // first press is older than the window
        val d = VolumeChord()
        for (i in 0 until 6) assertFalse(d.onKey(true, i * 100L))   // only Up
        val e = VolumeChord()
        assertFalse(e.onKey(false, 0)); assertFalse(e.onKey(true, 100)); assertFalse(e.onKey(false, 200)); assertFalse(e.onKey(true, 300))
    }
}
