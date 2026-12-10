package app.thunderplus.nativetest

import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** REC (c): the page's outbound back-pressure (the desktop's ShellCore::waitDrained rule): wait for half the cap, give up when the page is not listening or gone. */
class PageOutboxTest {
    private fun box(cap: Long = 1000L) = PageOutbox(cap).also { it.reachable = true }

    @Test fun anEmptyQueueIsDrained() { assertTrue(box().waitDrained(10)) }

    @Test fun belowHalfTheCapIsDrainedAboveIsNot() {
        val b = box()
        b.queued(500); assertTrue("exactly half: go on", b.waitDrained(10))
        b.queued(1); assertFalse("over half: wait, then refuse after the timeout", b.waitDrained(30))
    }

    @Test fun deliveryReleasesAWaiter() {
        val b = box(); b.queued(900)
        val ok = booleanArrayOf(false); val done = CountDownLatch(1)
        Thread { ok[0] = b.waitDrained(5000); done.countDown() }.start()
        Thread.sleep(50); assertEquals(1L, done.count)
        b.delivered(500)
        assertTrue(done.await(2, TimeUnit.SECONDS)); assertTrue(ok[0])
        assertEquals(400L, b.pending)
    }

    @Test fun aPageThatIsNotListeningTimesOut() {
        val b = box(); b.queued(2000)
        val t0 = System.nanoTime()
        assertFalse(b.waitDrained(80))
        assertTrue("it waited the time given", (System.nanoTime() - t0) / 1_000_000 >= 70)
    }

    @Test fun aReaderThatWentAwayEndsTheWaitAtOnce() {
        val b = box(); b.queued(2000)
        val ok = booleanArrayOf(true); val done = CountDownLatch(1)
        Thread { ok[0] = b.waitDrained(5000); done.countDown() }.start()
        Thread.sleep(50); b.reachable = false
        assertTrue("woken by the page going away, not by the 5 s timeout", done.await(2, TimeUnit.SECONDS)); assertFalse(ok[0])
        assertFalse("and a new fetch is refused without waiting", PageOutbox(1000).waitDrained(1000))   // never attached: not reachable
    }

    @Test fun deliveredNeverGoesNegative() { val b = box(); b.delivered(50); assertEquals(0L, b.pending) }

    @Test fun aPacedSenderNeverHasMoreThanTheCapInFlight() {
        // a slow "page" (delivers one piece per 2 ms) and a sender of 40 pieces of 300: the queue never passes cap + one piece, and every piece arrives (none dropped)
        val b = box(1000); var maxSeen = 0L; var sent = 0; var got = 0
        val q = java.util.concurrent.LinkedBlockingQueue<Int>()
        val pager = Thread { while (true) { val n = q.poll(2, TimeUnit.SECONDS) ?: break; Thread.sleep(2); synchronized(b) { got++ }; b.delivered(n) } }
        pager.start()
        for (i in 0 until 40) { assertTrue(b.waitDrained(5000)); b.queued(300); maxSeen = maxOf(maxSeen, b.pending); sent++; q.add(300) }
        pager.join(5000)
        assertEquals(40, sent); assertEquals(40, got)
        assertTrue("in flight at most half the cap + one piece, saw $maxSeen", maxSeen <= 500 + 300)
    }
}
