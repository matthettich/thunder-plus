package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** NAT-026/027/028/037: the pure parts of the bridge fixes. */
class BridgeIngressTest {
    // NAT-027
    @Test fun messageCountIsBounded() {
        val b = IngressBudget(maxMsgs = 3, maxBytes = 1000, reserve = 2)
        repeat(3) { assertTrue(b.tryAcquire(1)) }
        assertFalse(b.tryAcquire(1))
        assertEquals(3, b.queuedMsgs)
    }
    @Test fun byteBudgetIsBoundedAndReleased() {
        val b = IngressBudget(maxMsgs = 100, maxBytes = 100, maxMsgBytes = 80)
        assertTrue(b.tryAcquire(60)); assertFalse(b.tryAcquire(60))
        assertFalse(b.tryAcquire(81))   // one message over its own limit
        b.release(60)
        assertTrue(b.tryAcquire(60)); assertEquals(60L, b.queuedBytes)
    }
    @Test fun controlUsesTheReserveWhenFull() {
        val b = IngressBudget(maxMsgs = 2, maxBytes = 10, reserve = 1)
        assertTrue(b.tryAcquire(5)); assertTrue(b.tryAcquire(5)); assertFalse(b.tryAcquire(1))
        assertTrue(b.tryAcquire(1, control = true))
        assertFalse(b.tryAcquire(1, control = true))
    }
    @Test fun releaseNeverGoesNegative() {
        val b = IngressBudget(); b.release(10); assertEquals(0, b.queuedMsgs); assertEquals(0L, b.queuedBytes)
    }
    @Test fun abandonCurrentDropsTheHeaderAndItsTransfer() {
        val s = PutStore()
        assertNull(s.header("""{"t":"put.header","pid":7,"id":1,"n":4,"ch":1,"sr":48000}"""))
        assertEquals(7, s.abandonCurrent())
        assertEquals(-1, s.abandonCurrent())
        assertEquals("an ArrayBuffer without a put.header", s.chunk(ByteArray(16)).first)
    }
    @Test fun idOfReadsTheRequestId() {
        assertEquals(12, BridgeTranslator.idOf("""{"t":"play","id":12}"""))
        assertNull(BridgeTranslator.idOf("""{"t":"play"}"""))
        assertNull(BridgeTranslator.idOf("""{"t":"play","id":99999999999}"""))
    }

    // NAT-028
    @Test fun goodFileMessageParses() {
        val m = FilePutMsg.parse(FilePutMsg.split("3|4|8|64|1|AAAA")!!)
        assertNotNull(m); assertEquals(3, m!!.pid); assertEquals(4, m.id); assertEquals(8L, m.off); assertEquals(64L, m.total); assertTrue(m.last); assertEquals("AAAA", m.b64)
    }
    @Test fun badNumbersNeverThrow() {
        for (bad in listOf("x|1|0|4|1|A", "1|99999999999|0|4|1|A", "1|2||4|1|A", "1|2|0|zz|1|A", "1|2|0|99999999999999999999|1|A")) {
            assertNull(bad, FilePutMsg.parse(FilePutMsg.split(bad)!!))
        }
        assertEquals(-1, FilePutMsg.pidOf(FilePutMsg.split("x|1|0|4|1|A")!!))
        assertEquals(5, FilePutMsg.pidOf(FilePutMsg.split("5|99999999999|0|4|1|A")!!))
        assertNull(FilePutMsg.split("1|2|3"))
    }

    // NAT-037
    @Test fun aStopAfterTheDecisionVoidsTheResume() {
        val g = ResumeGen()
        val decided = g.current()
        assertTrue(g.valid(decided))
        g.invalidate()   // explicit Stop
        assertFalse(g.valid(decided))
        assertTrue(g.valid(g.current()))   // a later decision is fresh
    }
}
