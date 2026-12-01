package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Test

class PanelTextTest {
    @Test fun bundledSongKeepsItsSummary() = assertEquals("electo.thunder: 3 pads", PanelText.liveSong("3 pads", "electo.thunder", "Thunder Plus", false, 0))
    @Test fun pageTitleIsShown() = assertEquals("song from the page: My Song", PanelText.liveSong(null, "", "My Song", true, 4))
    @Test fun playingWithoutATitle() { assertEquals("song from the page", PanelText.liveSong(null, "", "Thunder Plus", true, 0)); assertEquals("song from the page", PanelText.liveSong(null, "", "Thunder Plus", false, 3)) }
    @Test fun nothingLoaded() = assertEquals("no song loaded", PanelText.liveSong(null, "", "Thunder Plus", false, 0))
    @Test fun audioLine() {
        assertEquals("audio: sr 48000  info", PanelText.audio(48000, 44100, true, "info"))
        assertEquals("audio: sr 44100 (live engine)  clock test not run", PanelText.audio(0, 44100, true, "info"))
        assertEquals("audio: clock test not run", PanelText.audio(0, 0, false, "info"))
    }
}
