package app.thunderplus.nativetest

/** Wording of two debug-panel lines (30 Nov), pure so it is JVM-tested (PanelTextTest). Text only: nothing here changes behaviour. */
object PanelText {
    const val DEFAULT_TITLE = "Thunder Plus"

    /**
     * The song part of the "live <sr> Hz  ..." line. [summary] is the shell's own bundled-song field (null when the shell loaded nothing); the page's song does not set it,
     * so a page that drives the engine is told from the title the page published, or from the engine playing / holding voices.
     */
    fun liveSong(summary: String?, projectName: String, songTitle: String, playing: Boolean, voices: Int): String = when {
        summary != null -> "$projectName: $summary"
        songTitle.isNotEmpty() && songTitle != DEFAULT_TITLE -> "song from the page: $songTitle"
        playing || voices > 0 -> "song from the page"
        else -> "no song loaded"
    }

    /** The "audio:" line: the N0 clock test's rate when that test ran, else the live engine's rate, else a plain statement. */
    fun audio(clockSr: Int, liveSr: Int, liveActive: Boolean, info: String): String = when {
        clockSr > 0 -> "audio: sr $clockSr  $info"
        liveActive && liveSr > 0 -> "audio: sr $liveSr (live engine)  clock test not run"
        else -> "audio: clock test not run"
    }
}
