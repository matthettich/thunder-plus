package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Test

// F4d: the pure part of AheadPrefs (the depth clamp); the SharedPreferences and native calls are not run on the JVM.
class AheadPrefsTest {
    @Test fun depthIsClampedToTwoThroughSixtyFour() {
        assertEquals(2, AheadPrefs.clampQuanta(Int.MIN_VALUE)); assertEquals(2, AheadPrefs.clampQuanta(-5)); assertEquals(2, AheadPrefs.clampQuanta(0)); assertEquals(2, AheadPrefs.clampQuanta(1))
        assertEquals(2, AheadPrefs.clampQuanta(2)); assertEquals(4, AheadPrefs.clampQuanta(4)); assertEquals(64, AheadPrefs.clampQuanta(64))
        assertEquals(64, AheadPrefs.clampQuanta(65)); assertEquals(64, AheadPrefs.clampQuanta(Int.MAX_VALUE))
    }

    @Test fun theDefaultIsInRange() {
        assertEquals(AheadPrefs.DEFAULT_QUANTA, AheadPrefs.clampQuanta(AheadPrefs.DEFAULT_QUANTA))
    }
}
