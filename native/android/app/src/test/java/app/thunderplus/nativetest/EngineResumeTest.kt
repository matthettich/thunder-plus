package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EngineResumeTest {
    @Test fun ownShutdownAfterHelloIsEligible() {
        val r = EngineResume()
        r.onHelloOk(); r.onShutdown("stream rebuild failed", 1000, own = true)
        assertTrue(r.eligible())
        assertEquals("last engine shutdown: stream rebuild failed, 106 min ago", r.shutdownLine(1000 + 106 * 60000L))
    }
    @Test fun needsAHelloThisLoad() {
        val r = EngineResume()
        r.onShutdown("service destroyed", 0, own = true)
        assertFalse(r.eligible())
        r.onHelloOk(); assertTrue(r.eligible())
        r.onPageStarted(); assertFalse(r.eligible())
    }
    @Test fun deliberateShutdownsNeverResume() {
        val r = EngineResume(); r.onHelloOk()
        r.onShutdown("service destroyed", 0, own = true)
        r.onShutdown("Quit native", 5, own = false)
        assertFalse(r.eligible())
        assertEquals("Quit native", r.lastShutdown?.reason)
    }
    @Test fun aStartClearsTheWish() {
        val r = EngineResume(); r.onHelloOk(); r.onShutdown("x", 0, own = true); r.onStarted()
        assertFalse(r.eligible())
    }
    @Test fun autoLine() {
        val r = EngineResume()
        assertEquals("auto restarts: 0", r.autoLine(0))
        r.onAuto(false, 1000); r.onAuto(true, 2000)
        assertEquals("auto restarts: 2 (last: ok, 1 min ago)".replace("1 min", "30 s"), r.autoLine(32000))
        assertEquals("", r.shutdownLine(0))
    }
}
