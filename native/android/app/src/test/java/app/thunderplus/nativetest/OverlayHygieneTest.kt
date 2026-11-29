package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

// Review package 6: P2-5 (a thrown overlay action is reported), P3-2 (the panel is its own view, no getChildAt), P3-3 (service mode + request codes), P3-4 (transport failure text).
class OverlayHygieneTest {
    private fun src(name: String): String = listOf("src/main/java/app/thunderplus/nativetest/$name", "app/src/main/java/app/thunderplus/nativetest/$name").map { File(it) }.first { it.exists() }.readText()

    @Test fun aThrowIsReportedNotSwallowed() {
        val r = OverlayWork.attempt("MIDI out test") { throw IllegalStateException("no port") }
        assertTrue(r is WorkResult.Failed)
        assertEquals("MIDI out test failed: IllegalStateException: no port", (r as WorkResult.Failed).message)
    }

    @Test fun anErrorIsCaughtToo() {
        val r = OverlayWork.attempt("pad render") { throw OutOfMemoryError("heap") }
        assertTrue(r is WorkResult.Failed)
        assertTrue((r as WorkResult.Failed).cause is OutOfMemoryError)
    }

    @Test fun successPassesTheValueThrough() {
        assertEquals(WorkResult.Done(true), OverlayWork.attempt("x") { true })
        assertEquals(WorkResult.Done(false), OverlayWork.attempt("x") { false })   // false is a result, not a failure
    }

    @Test fun theMessageIsShortAndOneLine() {
        val m = OverlayWork.describe("run", RuntimeException("first\nsecond " + "x".repeat(500)))
        assertTrue(m.length <= OverlayWork.MAX_TOAST)
        assertFalse(m.contains('\n'))
        assertEquals("run failed: RuntimeException", OverlayWork.describe("run", RuntimeException()))
    }

    @Test fun modeComesFromTheExtraAndFallsBackToTheEngineState() {
        assertEquals(ServiceMode.LIVE, ServiceMode.resolve("test", true))    // a stale N0 intent while the live engine is up must not take the N0 path (its stopService would end the live engine)
        assertEquals(ServiceMode.LIVE, ServiceMode.resolve("live", false))
        assertEquals(ServiceMode.LIVE, ServiceMode.resolve(null, true))
        assertEquals(ServiceMode.TEST, ServiceMode.resolve(null, false))
        assertEquals(ServiceMode.TEST, ServiceMode.resolve("garbage", false))
    }

    @Test fun requestCodesAreDistinct() {
        assertEquals(RequestCodes.all.size, RequestCodes.all.toSet().size)
    }

    @Test fun transportFailureWords() {
        assertNull(TransportFailure.describe("Play", 0))
        assertTrue(TransportFailure.describe("Play", -3)!!.contains("audio focus refused"))
        assertTrue(TransportFailure.describe("Play", -2)!!.contains("no song loaded"))
        assertTrue(TransportFailure.describe("Stop", -7)!!.contains("rc -7"))
    }

    @Test fun theOverlayIsItsOwnViewAndCollapseUsesNoChildIndex() {
        val activity = src("MainActivity.kt")
        val overlay = src("DebugOverlay.kt")
        assertFalse("buildOverlay must be gone from MainActivity", activity.contains("buildOverlay"))
        assertFalse("collapse must not ask the layout for a child by index", overlay.contains("getChildAt"))
        assertTrue(overlay.contains("COPY RESULTS"))   // the owner's results button stays in every build
    }

    @Test fun everyServiceIntentCarriesItsMode() {
        val svc = src("ThunderService.kt")
        assertFalse("a hard-coded request code", Regex("PendingIntent\\.get(Service|Activity)\\(this, \\d").containsMatchIn(svc))
        assertTrue(src("LiveEngine.kt").contains("ServiceMode.EXTRA"))
        assertTrue(src("ThunderHost.kt").contains("ServiceMode.EXTRA"))
    }
}
