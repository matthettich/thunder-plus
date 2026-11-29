package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Review P2-3: start -> reset -> start leaves one live schedule; a stale tick cannot cancel the new one. */
class PumpSchedulerTest {
    private class Fake { val tasks = ArrayList<Runnable>(); val cancelled = ArrayList<Boolean>()
        fun schedule(r: Runnable): () -> Unit { val i = tasks.size; tasks.add(r); cancelled.add(false); return { cancelled[i] = true } }
        fun live() = cancelled.count { !it } }

    @Test fun startIsIdempotent() {
        val f = Fake(); val p = PumpScheduler(f::schedule)
        p.start { true }; p.start { true }
        assertEquals(1, f.tasks.size)
    }

    @Test fun startResetStartLeavesExactlyOneLiveSchedule() {
        val f = Fake(); val p = PumpScheduler(f::schedule)
        p.start { true }
        p.stop()
        p.start { true }
        assertEquals(2, f.tasks.size)
        assertEquals(1, f.live())
        assertTrue(p.isScheduled)
    }

    @Test fun staleTickCannotCancelTheNewSchedule() {
        val f = Fake(); val p = PumpScheduler(f::schedule)
        var oldRan = false
        p.start { oldRan = true; false }          // would end itself if it ran
        p.stop()
        p.start { true }
        f.tasks[0].run()                           // the old timer fires once more after the reset
        assertFalse(oldRan)
        assertEquals(1, f.live())
        assertFalse(f.cancelled[1])
        assertTrue(p.isScheduled)
    }

    @Test fun aTickThatReturnsFalseEndsItsOwnScheduleAndAllowsARestart() {
        val f = Fake(); val p = PumpScheduler(f::schedule)
        p.start { false }
        f.tasks[0].run()
        assertFalse(p.isScheduled)
        assertEquals(0, f.live())
        p.start { true }
        assertEquals(1, f.live())
    }
}
