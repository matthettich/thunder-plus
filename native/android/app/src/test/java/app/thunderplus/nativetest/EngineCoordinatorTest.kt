package app.thunderplus.nativetest

import java.util.Collections
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Review P1-2: an abandoned poller may stop only its own generation, and a new start never overlaps it. */
class EngineCoordinatorTest {
    private val stops = Collections.synchronizedList(ArrayList<Long>())
    private fun coordinator(joinMs: Long = 50) = EngineCoordinator({ g -> stops.add(g) }, joinMs)

    @Test fun abandonedPollerStopsOnlyItsOwnGenerationAndNeverTheSecondEngine() {
        val c = coordinator()
        val inListener = CountDownLatch(1); val release = CountDownLatch(1)
        assertEquals(EngineCoordinator.Begin.STARTED, c.begin("p1", { true }) { g ->
            while (c.isActive(g)) { inListener.countDown(); release.await(5, TimeUnit.SECONDS) }   // a listener blocked past the join timeout
        })
        assertTrue(inListener.await(2, TimeUnit.SECONDS))
        c.shutdown()                                        // join times out: the generation is abandoned, the core is left alone
        assertTrue(stops.isEmpty())
        assertTrue(c.hasAbandoned())
        // a start now would put a second poller on the one native core: refused, and nothing was opened
        var opened = false
        assertEquals(EngineCoordinator.Begin.BUSY, c.begin("p2", { opened = true; true }) { })
        assertFalse(opened)
        release.countDown()                                 // the old poller leaves its listener
        assertTrue(c.awaitSettled(2000))
        assertEquals(listOf(1L), stops.toList())            // exactly one stop, for generation 1
        val second = CountDownLatch(1)
        assertEquals(EngineCoordinator.Begin.STARTED, c.begin("p2", { true }) { g -> second.countDown(); while (c.isActive(g)) Thread.sleep(1) })
        assertTrue(second.await(2, TimeUnit.SECONDS))
        Thread.sleep(100)
        assertEquals(listOf(1L), stops.toList())            // the second engine was not stopped by the first poller
        assertTrue(c.isRunning)
        assertEquals(2L, c.generation)
        c.shutdown()
        assertEquals(listOf(1L, 2L), stops.toList())
    }

    @Test fun fastPollerIsStoppedByShutdownItselfExactlyOnce() {
        val c = coordinator(2000)
        assertEquals(EngineCoordinator.Begin.STARTED, c.begin("p", { true }) { g -> while (c.isActive(g)) Thread.sleep(1) })
        c.shutdown(); c.shutdown()
        assertEquals(listOf(1L), stops.toList())
        assertFalse(c.hasAbandoned())
    }

    @Test fun failedNativeStartLeavesNothingRunning() {
        val c = coordinator()
        assertEquals(EngineCoordinator.Begin.FAILED, c.begin("p", { false }) { })
        assertFalse(c.isRunning)
        c.shutdown()
        assertTrue(stops.isEmpty())
    }

    @Test fun beginWhileRunningIsAlready() {
        val c = coordinator()
        c.begin("p", { true }) { g -> while (c.isActive(g)) Thread.sleep(1) }
        assertEquals(EngineCoordinator.Begin.ALREADY, c.begin("q", { true }) { })
        c.shutdown()
    }
}
