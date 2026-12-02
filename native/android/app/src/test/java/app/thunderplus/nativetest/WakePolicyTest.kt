package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

private typealias A = WakePolicy.Act

// 1 Dec: the partial wake lock while a song plays (WakePolicy.kt), the permission and the hidden-floor wiring.
class WakePolicyTest {
    private fun src(name: String): String = listOf("src/main/$name", "app/src/main/$name").map { File(it) }.first { it.exists() }.readText()

    @Test fun takenWhenAPlayStartsAndTheEngineIsUp() {
        assertEquals(A.ACQUIRE, WakePolicy.decide(playing = true, engineActive = true, held = false, heldSinceMs = 0, nowMs = 1000))
    }

    @Test fun notTakenForAStoppedTransportOrADownEngine() {
        assertEquals(A.NONE, WakePolicy.decide(playing = false, engineActive = true, held = false, heldSinceMs = 0, nowMs = 1000))
        assertEquals(A.NONE, WakePolicy.decide(playing = true, engineActive = false, held = false, heldSinceMs = 0, nowMs = 1000))
        assertEquals(A.NONE, WakePolicy.decide(playing = false, engineActive = false, held = false, heldSinceMs = 0, nowMs = 1000))
    }

    @Test fun releasedWhenItStopsOrTheEngineGoesDown() {
        assertEquals(A.RELEASE, WakePolicy.decide(playing = false, engineActive = true, held = true, heldSinceMs = 500, nowMs = 1000))   // Stop, a song that ended
        assertEquals(A.RELEASE, WakePolicy.decide(playing = true, engineActive = false, held = true, heldSinceMs = 500, nowMs = 1000))   // engine stop / service destroy
        assertEquals(A.RELEASE, WakePolicy.decide(playing = false, engineActive = false, held = true, heldSinceMs = 500, nowMs = 1000))
    }

    @Test fun heldAndPlayingKeepsItUntilItIsOldThenRearms() {
        assertEquals(A.NONE, WakePolicy.decide(true, true, true, heldSinceMs = 1000, nowMs = 1000 + WakePolicy.REARM_AFTER_MS - 1))
        assertEquals(A.REARM, WakePolicy.decide(true, true, true, heldSinceMs = 1000, nowMs = 1000 + WakePolicy.REARM_AFTER_MS))
        assertEquals(A.REARM, WakePolicy.decide(true, true, true, heldSinceMs = 5000, nowMs = 4000))   // a clock that went backwards
    }

    @Test fun theRearmIsWellInsideTheTimeoutSoAMissedTickNeverLapsesIt() {
        assertTrue(WakePolicy.TIMEOUT_MS >= 2 * WakePolicy.REARM_AFTER_MS)
        // a lock nobody re-arms any more (the ticker died): it is still bounded by the timeout the acquire carries
        assertTrue(WakePolicy.TIMEOUT_MS in 1..600_000L)
    }

    @Test fun aWholePlayStopCycle() {
        var held = false; var since = 0L; var now = 0L; val log = ArrayList<WakePolicy.Act>()
        fun step(playing: Boolean, active: Boolean = true) {
            val a = WakePolicy.decide(playing, active, held, since, now); log.add(a)
            if (a == A.ACQUIRE || a == A.REARM) { held = true; since = now } else if (a == A.RELEASE) held = false
        }
        step(false); now += 500; step(true); now += 500; step(true); now += 31_000; step(true); now += 500; step(true); now += 500; step(false); now += 500; step(false)
        assertEquals(listOf(A.NONE, A.ACQUIRE, A.NONE, A.REARM, A.NONE, A.RELEASE, A.NONE), log)
    }

    @Test fun theManifestAsksForIt() {
        val m = src("AndroidManifest.xml")
        assertTrue(m.contains("<uses-permission android:name=\"android.permission.WAKE_LOCK\""))
        assertTrue("the old 'No WAKE_LOCK' comment must be corrected", !m.contains("No WAKE_LOCK"))
    }

    @Test fun theLockIsTakenUnderItsTagAndEveryEndReleasesIt() {
        val s = src("java/app/thunderplus/nativetest/LiveSession.kt")
        assertTrue(s.contains("WakePolicy.TAG") && s.contains("PARTIAL_WAKE_LOCK") && s.contains("WakePolicy.TIMEOUT_MS"))
        assertEquals("ThunderPlus:play", WakePolicy.TAG)
        assertTrue("the ticker decides", s.contains("updateWake("))
        assertTrue("detach (service destroy) releases it", Regex("fun detach\\(\\)[\\s\\S]{0,400}releaseWake\\(\\)").containsMatchIn(s))
        assertTrue("the engine's shutdown releases it", src("java/app/thunderplus/nativetest/LiveEngine.kt").contains("LiveSession.releaseWake()"))
    }

    @Test fun thePagesPlayAsksForTheMetersRecord() {   // 2 Dec (owner, beta 1099: no meters): both PLAY entries ask the core for the 70-float record
        val c = src("cpp/live_jni.cpp")
        assertTrue(Regex("LiveNative_nativePlayEx\\([\\s\\S]{0,1600}thunder_live_meters_want\\(L, 30\\.0\\)[\\s\\S]{0,700}thunder_live_play\\(L, &po\\)").containsMatchIn(c))
    }

    @Test fun aConfigChangeWhileHiddenStartsNoRefreshLoop() {
        val a = src("java/app/thunderplus/nativetest/MainActivity.kt")
        assertTrue(Regex("override fun onConfigurationChanged[\\s\\S]{0,700}if \\(shown\\) \\{ ui\\.removeCallbacks\\(refresh\\); ui\\.post\\(refresh\\) \\}").containsMatchIn(a))
    }

    @Test fun theActivityTellsTheEngineWhenItIsReallyHidden() {
        val a = src("java/app/thunderplus/nativetest/MainActivity.kt")
        assertTrue(Regex("override fun onStop\\(\\)[^\\n]*setHidden\\(true\\)").containsMatchIn(a))
        assertTrue(Regex("override fun onStart\\(\\)[^\\n]*setHidden\\(false\\)").containsMatchIn(a))
    }
}
