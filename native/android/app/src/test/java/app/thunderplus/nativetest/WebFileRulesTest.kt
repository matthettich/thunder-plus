package app.thunderplus.nativetest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.util.Base64

// N2: Open / Save in the WebView (WebFileRules.kt): what the picker is asked for, the saved file's name, the chunk receiver's order and limits.
class WebFileRulesTest {
    private fun plan(vararg a: String, multi: Boolean = false) = ChooserRules.plan(arrayOf(*a), multi)

    // ---- the picker ----
    @Test fun noAcceptTypesShowsEveryFile() {
        assertEquals("*/*", ChooserRules.plan(null, false).type)
        assertEquals("*/*", plan().type)
        assertEquals("*/*", plan("").type)
        assertEquals("*/*", plan("  ", ",").type)
    }
    @Test fun aThunderExtensionShowsEveryFile() {   // .thunder has no MIME type Android knows
        assertEquals(Pair("*/*", emptyList<String>()), plan(".thunder").let { it.type to it.extraTypes })
        assertEquals("*/*", plan(".thunder,.json").type)
        assertEquals("*/*", plan("audio/*", ".wav").type)   // one extension in the list drops the filter
    }
    @Test fun oneSpecificMimeNarrowsThePicker() {
        assertEquals("audio/wav", plan("audio/wav").type)
        assertEquals("audio/*", plan("audio/*").type)
        assertEquals("audio/wav", plan("AUDIO/WAV").type)
    }
    @Test fun severalMimeTypesGoToExtraMimeTypes() {
        val p = plan("audio/wav,audio/mpeg")   // one entry holding a comma list
        assertEquals("*/*", p.type); assertEquals(listOf("audio/wav", "audio/mpeg"), p.extraTypes)
        assertEquals(listOf("audio/wav", "audio/mpeg"), plan("audio/wav", "audio/mpeg", "audio/wav").extraTypes)
    }
    @Test fun anAnyTypeOrAJunkEntryShowsEveryFile() {
        assertEquals("*/*", plan("*/*").type); assertTrue(plan("*/*", "audio/wav").extraTypes.isEmpty())
        assertEquals("*/*", plan("audio").type)
        assertEquals("*/*", plan("not a type").type)
    }
    @Test fun multipleIsKept() { assertTrue(plan("audio/wav", multi = true).multiple); assertFalse(plan("audio/wav").multiple) }
    @Test fun requestCodesRotateInTheirOwnRangeAndDoNotClashWithSongFiles() {
        val codes = (0 until 20).map { ChooserRules.codeFor(it) }
        assertTrue(codes.all { ChooserRules.isChooserCode(it) })
        assertEquals(ChooserRules.CODE_COUNT, codes.distinct().size)
        assertNotEquals(ChooserRules.codeFor(0), ChooserRules.codeFor(1))   // a newer chooser never has the code of the one it cancelled
        for (c in listOf(SongFiles_TREE, SongFiles_CREATE, SongFiles_OPEN, 7312)) assertFalse(ChooserRules.isChooserCode(c))
        assertTrue(ChooserRules.codeFor(-1) in ChooserRules.CODE_BASE until ChooserRules.CODE_BASE + ChooserRules.CODE_COUNT)
    }
    private fun assertNotEquals(a: Int, b: Int) = assertTrue("$a == $b", a != b)
    private val SongFiles_TREE = 7301; private val SongFiles_CREATE = 7302; private val SongFiles_OPEN = 7303

    // ---- names ----
    @Test fun dispositionNames() {
        assertEquals("My Song.thunder", SaveNames.fromDisposition("attachment; filename=\"My Song.thunder\""))
        assertEquals("a.wav", SaveNames.fromDisposition("attachment; filename=a.wav; size=3"))
        assertEquals("Näme é.wav", SaveNames.fromDisposition("attachment; filename=\"x.wav\"; filename*=UTF-8''N%C3%A4me%20%C3%A9.wav"))
        assertNull(SaveNames.fromDisposition(""))
        assertNull(SaveNames.fromDisposition(null))
        assertNull(SaveNames.fromDisposition("inline"))
    }
    @Test fun cleanNames() {
        assertEquals("evil.wav", SaveNames.clean("../../evil.wav"))
        assertEquals("a.wav", SaveNames.clean("C:\\x\\a.wav"))
        assertEquals("song.thunder", SaveNames.clean("  .song.thunder "))
        assertEquals("ab.wav", SaveNames.clean("a\u0000b?.wav"))
        assertNull(SaveNames.clean("")); assertNull(SaveNames.clean("...")); assertNull(SaveNames.clean(null))
        val long = SaveNames.clean("x".repeat(300) + ".wav")!!
        assertTrue(long.length <= 120 && long.endsWith(".wav"))
    }
    @Test fun nameChoiceOrder() {
        assertEquals("h.wav", SaveNames.choose("attachment; filename=\"h.wav\"", "page.wav", "audio/wav"))   // the header first
        assertEquals("page.thunder", SaveNames.choose("", "page.thunder", "application/json"))               // then the link's download attribute
        assertEquals("page.thunder", SaveNames.choose(null, "../page.thunder", null))
        assertEquals("thunder-export.wav", SaveNames.choose(null, null, "audio/wav; codecs=1"))              // then a made-up name, with the extension of the type
        assertEquals("thunder-export.bin", SaveNames.choose(null, "", ""))
    }
    @Test fun mimeForTheSavePicker() {
        assertEquals("audio/wav", SaveNames.mimeFor("audio/wav", "x.wav"))
        assertEquals("application/octet-stream", SaveNames.mimeFor("", "song.thunder"))
        assertEquals("application/octet-stream", SaveNames.mimeFor("application/json", "x.thunder"))
        assertEquals("application/octet-stream", SaveNames.mimeFor("application/json", "X.THUNDER"))
        assertEquals("application/json", SaveNames.mimeFor("application/json", "data.json"))
        assertEquals("application/octet-stream", SaveNames.mimeFor(null, "x.bin"))
        assertEquals("application/octet-stream", SaveNames.mimeFor("*/*", "x"))
        assertEquals("application/zip", SaveNames.mimeFor("Application/Zip; charset=x", "x.zip"))
    }

    // ---- chunks ----
    private class MemSink : ChunkSink {
        val out = ByteArrayOutputStream(); var closed = false; var discarded = false; var failWrites = false
        override fun append(bytes: ByteArray, len: Int) { if (failWrites) throw IOException("disk full"); out.write(bytes, 0, len) }
        override fun close() { closed = true }
        override fun discard() { discarded = true }
    }
    private fun b64(s: String) = Base64.getEncoder().encodeToString(s.toByteArray())

    @Test fun chunksInOrderAssembleTheFile() {
        val s = MemSink(); val a = ChunkAssembler(s)
        assertEquals(ChunkAssembler.Result.More, a.accept(0, false, b64("hel")))
        assertEquals(ChunkAssembler.Result.More, a.accept(1, false, b64("lo ")))
        assertEquals(ChunkAssembler.Result.Done(9), a.accept(2, true, b64("wor")))
        assertEquals("hello wor", s.out.toString()); assertTrue(s.closed); assertFalse(s.discarded)
    }
    @Test fun anEmptyFileIsOneEmptyLastChunk() {
        val s = MemSink(); val a = ChunkAssembler(s)
        assertEquals(ChunkAssembler.Result.Done(0), a.accept(0, true, ""))
        assertTrue(s.closed); assertEquals(0, s.out.size())
    }
    @Test fun aSkippedOrRepeatedChunkEndsTheTransfer() {
        for (bad in listOf(1, 2)) {
            val s = MemSink(); val a = ChunkAssembler(s)
            a.accept(0, false, b64("a")); a.accept(1, false, b64("b"))
            assertTrue(a.accept(if (bad == 1) 3 else 1, false, b64("c")) is ChunkAssembler.Result.Refused)
            assertTrue(s.discarded); assertFalse(a.isOpen)
            assertTrue("nothing is accepted after a failure", a.accept(2, true, b64("d")) is ChunkAssembler.Result.Refused)
        }
    }
    @Test fun theFirstChunkMustBeNumberZero() { assertTrue(ChunkAssembler(MemSink()).accept(1, true, b64("a")) is ChunkAssembler.Result.Refused) }
    @Test fun nothingAfterTheLastChunk() {
        val s = MemSink(); val a = ChunkAssembler(s)
        assertTrue(a.accept(0, true, b64("a")) is ChunkAssembler.Result.Done)
        assertTrue(a.accept(1, false, b64("b")) is ChunkAssembler.Result.Refused)
        assertEquals("a", s.out.toString())
    }
    @Test fun notBase64IsRefused() {
        val s = MemSink(); val a = ChunkAssembler(s)
        assertTrue(a.accept(0, false, "***not base64***") is ChunkAssembler.Result.Refused); assertTrue(s.discarded)
    }
    @Test fun aChunkOverTheLimitIsRefused() {
        val s = MemSink(); val a = ChunkAssembler(s, maxChunkChars = 8)
        assertTrue(a.accept(0, false, "AAAAAAAAAAAA") is ChunkAssembler.Result.Refused); assertEquals(0, s.out.size()); assertTrue(s.discarded)
    }
    @Test fun theTotalLimitIsCountedInDecodedBytes() {
        val s = MemSink(); val a = ChunkAssembler(s, maxTotal = 10)
        assertEquals(ChunkAssembler.Result.More, a.accept(0, false, b64("123456")))
        assertTrue(a.accept(1, false, b64("78901")) is ChunkAssembler.Result.Refused)   // 11 > 10
        assertTrue(s.discarded)
        val s2 = MemSink(); val a2 = ChunkAssembler(s2, maxTotal = 10)
        a2.accept(0, false, b64("123456")); assertEquals(ChunkAssembler.Result.Done(10), a2.accept(1, true, b64("7890")))   // exactly the limit is fine
    }
    @Test fun aFailedWriteEndsTheTransferWithTheReason() {
        val s = MemSink().also { it.failWrites = true }; val a = ChunkAssembler(s)
        val r = a.accept(0, false, b64("a"))
        assertTrue(r is ChunkAssembler.Result.Refused && (r as ChunkAssembler.Result.Refused).why.contains("disk full")); assertTrue(s.discarded)
    }
    @Test fun abortDiscardsOnceAndIsSafeToRepeat() {
        val s = MemSink(); val a = ChunkAssembler(s)
        a.accept(0, false, b64("a"))
        assertTrue(a.abort("page stopped")); assertTrue(s.discarded); assertFalse(a.abort("again"))
        assertEquals("page stopped", a.failure)
        val s2 = MemSink(); val a2 = ChunkAssembler(s2); a2.accept(0, true, b64("a")); assertFalse("a finished file is not aborted", a2.abort("late")); assertFalse(s2.discarded)
    }
    @Test fun aNullChunkTextIsEmptyNotACrash() { assertTrue(ChunkAssembler(MemSink()).accept(0, true, null) is ChunkAssembler.Result.Done) }

    // ---- the words of the toast ----
    @Test fun messages() {
        assertEquals("Saved a.wav", SaveMessages.saved("a.wav"))
        assertEquals("Not saved", SaveMessages.notSaved())
        assertEquals("Couldn't save a.wav: disk full", SaveMessages.failed("a.wav", "disk full"))
        assertEquals("out of memory", SaveMessages.reason(OutOfMemoryError()))
        assertEquals("IllegalStateException", SaveMessages.reason(IllegalStateException()))
    }

    // ---- the save intercept ----
    @Test fun aUrlTakenByTheInterceptIsNotSavedAgainByTheListener() {
        val t = TakenUrls()
        assertFalse(t.wasTaken("blob:https://x/1"))
        t.take("blob:https://x/1")
        assertTrue(t.wasTaken("blob:https://x/1")); assertFalse(t.wasTaken("blob:https://x/2"))
    }
    @Test fun takenUrlsAreBounded() {
        val t = TakenUrls(3)
        for (i in 1..5) t.take("u$i")
        assertFalse(t.wasTaken("u1")); assertFalse(t.wasTaken("u2")); assertTrue(t.wasTaken("u3")); assertTrue(t.wasTaken("u5"))
        t.take("u5"); assertTrue(t.wasTaken("u3"))   // taking one twice does not push another out
    }
    @Test fun noChunkWithinFiveSecondsIsTheSilentFailureTheOwnerIsToldAbout() {
        assertEquals(SaveWatch.Verdict.WAIT, SaveWatch.verdict(false, 4_999, 4_999))
        assertEquals(SaveWatch.Verdict.NO_FILE, SaveWatch.verdict(false, 5_000, 5_000))
        assertEquals("Couldn't save a.thunder: the page did not hand over the file", SaveMessages.failed("a.thunder", "the page did not hand over the file"))
    }
    @Test fun aTransferThatStartedSendingIsOnlyDroppedWhenItStalls() {
        assertEquals(SaveWatch.Verdict.WAIT, SaveWatch.verdict(true, 60_000, 1_000))   // a long render being sent is fine
        assertEquals(SaveWatch.Verdict.WAIT, SaveWatch.verdict(true, 60_000, SaveWatch.STALL_MS - 1))
        assertEquals(SaveWatch.Verdict.STALLED, SaveWatch.verdict(true, 60_000, SaveWatch.STALL_MS))
    }

    // ---- the outcome report ----
    @Test fun aReporterFiresOnlyOnce() {
        val got = mutableListOf<Pair<SaveOutcome, String>>()
        val r = SaveReporter { o, why -> got.add(o to why) }
        assertTrue(r.report(SaveOutcome.CANCELLED, "dialog cancelled"))
        assertFalse(r.report(SaveOutcome.FAILED, "late"))
        assertFalse(r.report(SaveOutcome.SAVED, ""))
        assertEquals(listOf(SaveOutcome.CANCELLED to "dialog cancelled"), got)
    }
    @Test fun aThrowingSinkDoesNotEscapeAndStillCountsAsReported() {
        val r = SaveReporter { _, _ -> throw IllegalStateException("x") }
        assertTrue(r.report(SaveOutcome.FAILED, "a"))
        assertFalse(r.report(SaveOutcome.FAILED, "b"))
    }
    @Test fun theWordsThePageHears() {
        assertEquals(listOf("saved", "cancelled", "failed"), SaveOutcome.values().map { it.wire })
    }

    @Test fun aChosenFileThatHoldsDataNeedsAReplaceAnswer() {
        assertTrue(ReplaceRules.needsAsk(1))
        assertTrue(ReplaceRules.needsAsk(250_000))
    }
    @Test fun aFreshEmptyOrUnknownSizedFileDoesNotAsk() {
        assertFalse(ReplaceRules.needsAsk(0))
        assertFalse(ReplaceRules.needsAsk(null))
        assertFalse(ReplaceRules.needsAsk(-1))
    }
    @Test fun theReplaceQuestionNamesTheFileAndCapsALongName() {
        assertFalse(ReplaceRules.shouldAsk(true, 250_000))
        assertTrue(ReplaceRules.shouldAsk(false, 250_000))
        assertFalse(ReplaceRules.shouldAsk(false, 0))
        assertEquals("Replace song.thunder?", ReplaceRules.title("song.thunder"))
        assertEquals("Replace " + "x".repeat(80) + "?", ReplaceRules.title("x".repeat(200)))
    }
    @Test fun theOnceGateLetsOnlyTheFirstWayOutThrough() {
        val g = OnceGate()
        assertTrue(g.first())
        assertFalse(g.first())   // e.g. the dialog was destroyed, then a late button press
        assertFalse(g.first())
    }
    // ---- the names the page is told (5 Dec: Save suggested "Song 1" again after a rename in the picker, and after an open) ----
    @Test fun aSaveIsReportedUnderTheNameLeftInTheDialog() {
        assertEquals("acid.thunder", SaveNames.reported("acid.thunder", null, "Song 1.thunder", "application/json"))   // renamed in the picker: the new name
        assertEquals("Song 1.thunder", SaveNames.reported(null, null, "Song 1.thunder", "application/json"))        // the provider did not say: the name asked for
        assertEquals("Song 1.thunder", SaveNames.reported("  ", null, "Song 1.thunder", "application/json"))
        assertEquals("a b.thunder", SaveNames.reported("dir/a b.thunder", null, "x.thunder", ""))                   // cleaned like every other name
    }
    @Test fun thePickedFileIsDescribedForThePage() {
        assertEquals("{\"name\":\"acid.thunder\",\"size\":1234}", SaveNames.pickedJson("acid.thunder", 1234L))
        assertEquals("{\"name\":\"acid.thunder\",\"size\":-1}", SaveNames.pickedJson("acid.thunder", null))
        assertEquals("", SaveNames.pickedJson(null, 5L))
        assertEquals("", SaveNames.pickedJson("   ", 5L))
    }
}
