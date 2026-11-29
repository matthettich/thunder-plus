package app.thunderplus.nativetest

// P3-3 (review package 6): ThunderService serves two notifications (the N0 test core and the live engine). Every Intent / PendingIntent now names its mode in an extra, and the two modes use
// DIFFERENT PendingIntent request codes (PendingIntent identity ignores extras, so equal codes made the two modes' Stop collide). Pure, no android.* import.

enum class ServiceMode(val extra: String) {
    TEST("test"), LIVE("live");
    companion object {
        const val EXTRA = "app.thunderplus.nativetest.MODE"
        /** The mode an Intent asks for. While the live engine is up, LIVE always wins: a stale N0 (TEST) Stop must never take the test path, whose stopService would end the live engine.
         *  Otherwise the extra decides (a LIVE intent after the live engine ended still gets the live handling); without it, TEST, as before. */
        fun resolve(extra: String?, liveActive: Boolean): ServiceMode =
            if (liveActive) LIVE else entries.firstOrNull { it.extra == extra } ?: TEST
    }
}

/** PendingIntent request codes: unique per (mode, button). */
object RequestCodes {
    const val TEST_OPEN = 10
    const val TEST_STOP = 11
    const val LIVE_OPEN = 20
    const val LIVE_STOP = 21
    const val LIVE_PLAY = 22
    val all = listOf(TEST_OPEN, TEST_STOP, LIVE_OPEN, LIVE_STOP, LIVE_PLAY)
}
