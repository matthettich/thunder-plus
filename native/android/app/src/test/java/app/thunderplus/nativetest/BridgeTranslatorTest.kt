package app.thunderplus.nativetest

import app.thunderplus.nativetest.BridgeTranslator.LiveCall
import app.thunderplus.nativetest.BridgeTranslator.Translation
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

// N2 H1b: the translation of CORE-BRIDGE v1 messages into live calls (BridgeTranslator.kt) and the put assembly (PutStore).
class BridgeTranslatorTest {
    private fun call(raw: String): LiveCall { val t = BridgeTranslator.translate(raw); assertTrue("not a call: $t", t is Translation.Call); return (t as Translation.Call).call }
    private fun refused(raw: String): Translation.Refused { val t = BridgeTranslator.translate(raw); assertTrue("not refused: $t", t is Translation.Refused); return t as Translation.Refused }

    @Test fun typeIsReadFromTheFront() {
        assertEquals("play", BridgeTranslator.typeOf("{\"t\":\"play\",\"row\":0}"))
        assertEquals("song.load", BridgeTranslator.typeOf("{ \"t\" : \"song.load\", \"S\": {\"t\":\"x\"}}"))
        assertNull(BridgeTranslator.typeOf("{\"row\":0}"))
    }

    @Test fun bigMessagesPassThroughUnparsed() {
        val msg = "{\"t\":\"song.load\",\"S\":{\"name\":\"x\",\"bpm\":131},\"vars\":null,\"rev\":4}"
        val c = call(msg) as LiveCall.SongLoad
        assertEquals(msg, String(c.raw, Charsets.UTF_8))
        assertTrue(call("{\"t\":\"kit.load\",\"kit\":{\"voices\":[]},\"rev\":1}") is LiveCall.KitLoad)
        assertTrue(call("{\"t\":\"pad.set\",\"slot\":3,\"voice\":{\"engine\":\"mach\"},\"rev\":2}") is LiveCall.PadSet)
    }

    @Test fun playFields() {
        assertEquals(LiveCall.Play(0, 0, 0, -1, -1, 0, 0, 0, -1, 0, 0, 1, 0, 0), call("{\"t\":\"play\"}"))
        val p = call("{\"t\":\"play\",\"mode\":\"sect\",\"row\":5,\"track\":2,\"sect\":3,\"loop\":{\"y0\":4,\"y1\":8},\"seed\":99,\"pdc\":2,\"only\":[0,3],\"at\":48000}") as LiveCall.Play
        assertEquals(LiveCall.Play(1, 5, 2, 3, -1, 1, 4, 8, 48000, 1, 99, 2, 0b1001, 1), p)
        assertEquals(2, (call("{\"t\":\"play\",\"mode\":2}") as LiveCall.Play).mode)
        assertTrue(refused("{\"t\":\"play\",\"mode\":\"weird\"}").msg.contains("unknown play mode"))
        assertTrue(refused("{\"t\":\"play\",\"pdc\":5}").msg.contains("pdc"))
        // REC-NATIVE: ci, the count-in beats (0 .. 8; default 0)
        assertEquals(0, (call("{\"t\":\"play\"}") as LiveCall.Play).countIn)
        assertEquals(4, (call("{\"t\":\"play\",\"ci\":4}") as LiveCall.Play).countIn)
        assertTrue(refused("{\"t\":\"play\",\"ci\":9}").msg.contains("ci"))
        assertTrue(refused("{\"t\":\"play\",\"ci\":-1}").msg.contains("ci"))
    }

    @Test fun transportCommands() {
        assertEquals(LiveCall.Stop(-1), call("{\"t\":\"stop\"}"))
        assertEquals(LiveCall.Stop(960), call("{\"t\":\"stop\",\"at\":960}"))
        assertEquals(LiveCall.Hold(-1), call("{\"t\":\"hold\",\"at\":null}"))
        assertEquals(LiveCall.Bpm(140.5, -1), call("{\"t\":\"bpm\",\"bpm\":140.5}"))
        assertEquals(LiveCall.Bpm(90.0, 7), call("{\"t\":\"bpm\",\"v\":90,\"at\":7}"))
        assertEquals(LiveCall.Loop(1, 2, 6, -1), call("{\"t\":\"loop\",\"y0\":2,\"y1\":6}"))
        assertEquals(LiveCall.Loop(0, 0, 0, -1), call("{\"t\":\"loop\",\"has\":false}"))
        assertEquals(LiveCall.Lead(0.25, -1), call("{\"t\":\"lead\",\"s\":0.25}"))
        assertEquals(LiveCall.Perf(3, 1, 0.5, -1), call("{\"t\":\"perf\",\"what\":3,\"i\":1,\"v\":0.5}"))
        assertTrue(refused("{\"t\":\"bpm\"}").msg.contains("bpm"))
    }

    @Test fun mixSet() {
        assertEquals(LiveCall.MixSet(3, 0, 200.0, -1.0, -1), call("{\"t\":\"mix.set\",\"tr\":3,\"k\":\"vol\",\"v\":200}"))
        assertEquals(LiveCall.MixSet(32, 6, 255.0, 0.0, 10), call("{\"t\":\"mix.set\",\"tr\":\"m\",\"k\":\"out\",\"v\":255,\"ramp\":0,\"at\":10}"))
        assertEquals(LiveCall.MixSet(5, 3, 1.0, 512.0, -1), call("{\"t\":\"mix.set\",\"tr\":5,\"k\":\"mute\",\"v\":1,\"ramp\":512}"))
        assertTrue(refused("{\"t\":\"mix.set\",\"tr\":1,\"k\":\"send\",\"i\":0,\"v\":3}").msg.contains("send"))
        assertTrue(refused("{\"t\":\"mix.set\",\"tr\":99,\"k\":\"vol\",\"v\":1}").msg.contains("tr"))
        assertTrue(refused("{\"t\":\"mix.set\",\"tr\":1,\"k\":\"zzz\",\"v\":1}").msg.contains("zzz"))
    }

    @Test fun effectsAndMaster() {
        val plan = call("{\"t\":\"fx.plan\",\"tr\":2,\"slots\":[{\"type\":\"glue\"},null],\"bpm\":131}") as LiveCall.FxPlan
        assertEquals(2, plan.track); assertEquals(131.0, plan.bpm, 0.0); assertTrue(String(plan.slotsJson).startsWith("[{\"type\":\"glue\"}"))
        assertEquals(LiveCall.FxCommit(2, 100), call("{\"t\":\"fx.commit\",\"tr\":2,\"at\":100}"))
        val fp = call("{\"t\":\"fx.param\",\"tr\":\"m\",\"slot\":1,\"p\":[1,2,3,4,5,6,7,8,9,10,11,12.5]}") as LiveCall.FxParam
        assertEquals(32, fp.track); assertEquals(1, fp.slot); assertEquals(12.5, fp.p[11], 0.0)
        assertTrue(refused("{\"t\":\"fx.param\",\"tr\":1,\"slot\":0,\"p\":[1,2]}").msg.contains("12"))
        val mc = call("{\"t\":\"master.config\",\"mst\":{\"limiter\":true},\"safety\":false}") as LiveCall.MasterConfig
        assertEquals(0, mc.safety); assertEquals("{\"limiter\":true}", String(mc.mstJson))
        val ce = call("{\"t\":\"chain.edit\",\"ops\":[{\"op\":\"param\",\"id\":\"a\",\"name\":\"b\",\"value\":1}]}") as LiveCall.ChainEdit
        assertTrue(String(ce.opsJson).contains("\"op\":\"param\""))
        val we = call("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"remove\",\"id\":\"f\"},\"doc\":{\"modules\":[]}}") as LiveCall.WavesEdit   // n1/waves-live-edits
        assertTrue(String(we.edJson).contains("\"remove\"")); assertEquals("{\"modules\":[]}", String(we.docJson!!))
        assertNull((call("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"param\",\"id\":\"f\",\"name\":\"cutoff\",\"value\":0.3}}") as LiveCall.WavesEdit).docJson)
        assertTrue(refused("{\"t\":\"waves.edit\"}").msg.contains("without ed"))
    }

    @Test fun fxSetIsTheVectorForm() {   // CORE-BRIDGE 7 G5a
        val c = call("{\"t\":\"fx.set\",\"tr\":3,\"slot\":2,\"p\":[0,1,2,3,4,5,6,7,8,9,10,11],\"at\":5}") as LiveCall.FxParam
        assertEquals(3, c.track); assertEquals(2, c.slot); assertEquals(11.0, c.p[11], 0.0); assertEquals(5L, c.at)
        val r = refused("{\"t\":\"fx.set\",\"tr\":1,\"slot\":0,\"p\":2,\"v\":0.5,\"id\":9}")   // the old single-parameter form
        assertEquals("fx.set", r.where); assertTrue(r.msg.contains("p")); assertEquals(9, r.replyId)
    }

    @Test fun section7Additions() {
        assertEquals(LiveCall.PadsCommit(40), call("{\"t\":\"pads.commit\",\"n\":40}"))
        val pc = call("{\"t\":\"pad.chop\",\"pad\":4,\"loopSecs\":1.5,\"slices\":[0,12000,24000,36000]}") as LiveCall.PadChop
        assertEquals(4, pc.pad); assertEquals(1.5, pc.loopSecs, 0.0); assertEquals(4, pc.nSlices); assertArrayEquals(doubleArrayOf(0.0, 12000.0, 24000.0, 36000.0), pc.slices, 0.0)
        val none = call("{\"t\":\"pad.chop\",\"pad\":4,\"loopSecs\":0}") as LiveCall.PadChop
        assertEquals(0, none.slices.size); assertEquals(2, none.nSlices)
        assertTrue(refused("{\"t\":\"pad.chop\",\"pad\":4,\"slices\":[-1]}").msg.contains("slice"))
        assertEquals(LiveCall.PdcSet(2), call("{\"t\":\"pdc.set\",\"mode\":2}"))
        assertEquals(LiveCall.LowLat(1), call("{\"t\":\"lowlat.set\",\"on\":1}"))
        assertEquals(LiveCall.LowLat(0), call("{\"t\":\"lowlat.set\",\"on\":0}"))
        assertTrue(refused("{\"t\":\"lowlat.set\",\"on\":2}").msg.contains("lowlat"))
        assertTrue(refused("{\"t\":\"lowlat.set\",\"on\":1.5}").msg.contains("lowlat"))
        assertEquals(LiveCall.IdleFade(60), call("{\"t\":\"idlefade.set\",\"s\":60}"))
        assertEquals(LiveCall.IdleFade(0), call("{\"t\":\"idlefade.set\",\"s\":0}"))
        assertTrue(refused("{\"t\":\"idlefade.set\",\"s\":-1}").msg.contains("idlefade"))
        assertTrue(refused("{\"t\":\"idlefade.set\"}").msg.contains("idlefade"))
        assertEquals(LiveCall.Metro(1, 0.6, 4), call("{\"t\":\"metro\",\"on\":true,\"lvl\":0.6}"))
        assertEquals(LiveCall.Metro(0, 1.0, 9), call("{\"t\":\"metro\",\"on\":0,\"lvl\":3,\"every\":9}"))
        assertEquals(LiveCall.Metro(1, 0.0, 0), call("{\"t\":\"metro\",\"on\":1,\"lvl\":-1,\"every\":0}"))
        assertTrue(refused("{\"t\":\"metro\",\"on\":true}").msg.contains("lvl"))
        assertTrue(refused("{\"t\":\"pdc.set\",\"mode\":3}").msg.contains("pdc"))
        assertTrue(call("{\"t\":\"engine.reset\"}") === LiveCall.EngineReset)
    }

    @Test fun midiCfgIsFourLetters() {   // CORE-BRIDGE 3 midi.cfg (H2)
        val c = call("{\"t\":\"midi.cfg\",\"outs\":[\"n:Synth\",\"\",\"n:Drums / A\"],\"clockOut\":[true,0,1],\"gearDelay\":[12.4,-80,500,3],\"clockIn\":\"n:Keys\"}") as LiveCall.MidiCfg
        assertEquals(listOf("n:Synth", "", "n:Drums / A", ""), c.outs)
        assertEquals(listOf(true, false, true, false), c.clockOut)
        assertEquals(listOf(12.0, -50.0, 200.0, 3.0), c.gear)   // whole ms, clamped to -50..200
        assertTrue(c.clockIn)
        val e = call("{\"t\":\"midi.cfg\"}") as LiveCall.MidiCfg   // nothing given: four empty letters, no clocks, no delay
        assertEquals(listOf("", "", "", ""), e.outs); assertEquals(listOf(false, false, false, false), e.clockOut); assertEquals(listOf(0.0, 0.0, 0.0, 0.0), e.gear)
        assertEquals("midi.cfg", refused("{\"t\":\"midi.cfg\",\"outs\":\"n:x\"}").where)
    }

    @Test fun metersClamp() {
        assertEquals(LiveCall.MetersWant(30.0), call("{\"t\":\"meters.want\",\"rate\":60}"))
        assertEquals(LiveCall.MetersWant(0.0), call("{\"t\":\"meters.want\",\"rate\":-1}"))
        assertEquals(LiveCall.MetersWant(10.0), call("{\"t\":\"meters.want\",\"rate\":10,\"tracks\":[0]}"))
    }

    @Test fun scopeWant() {   // n1/spectrum-tap
        assertEquals(LiveCall.ScopeWant(true, 30.0, 4096), call("{\"t\":\"scope.want\",\"on\":true,\"hz\":30,\"frames\":4096}"))
        assertEquals(LiveCall.ScopeWant(false, 0.0, 0), call("{\"t\":\"scope.want\",\"on\":false}"))
        assertTrue(refused("{\"t\":\"scope.want\",\"hz\":10}").msg.contains("on must be a boolean"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":1}").msg.contains("on must be a boolean"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"hz\":31}").msg.contains("hz"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"hz\":-1}").msg.contains("hz"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"frames\":64}").msg.contains("frames"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"frames\":9000}").msg.contains("frames"))
        // n1/track-analysers: tr 0..31 = that track's tap (frames up to 4096); absent / "m" = the master
        assertEquals(LiveCall.ScopeWant(true, 20.0, 512, 3), call("{\"t\":\"scope.want\",\"on\":true,\"tr\":3,\"hz\":20,\"frames\":512}"))
        assertEquals(LiveCall.ScopeWant(true, 0.0, 0, -1), call("{\"t\":\"scope.want\",\"on\":true,\"tr\":\"m\"}"))
        assertEquals(LiveCall.ScopeWant(false, 0.0, 0, 31), call("{\"t\":\"scope.want\",\"on\":false,\"tr\":31}"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"tr\":32}").msg.contains("tr"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"tr\":\"x\"}").msg.contains("tr"))
        assertTrue(refused("{\"t\":\"scope.want\",\"on\":true,\"tr\":2,\"frames\":8192}").msg.contains("frames"))
    }

    @Test fun metersWantEffectLists() {
        // the page's exact messages (M5): one track per list
        assertEquals(LiveCall.MetersSet(10.0, 3, 1L shl 3), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[3],\"dyn\":[3],\"chains\":false,\"master\":false}"))
        assertEquals(LiveCall.MetersSet(10.0, 1, 1L shl 3), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[3],\"dyn\":[]}"))
        assertEquals(LiveCall.MetersSet(10.0, 2, 1L shl 5), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[],\"dyn\":[5]}"))
        // all off: a replacement state with no kinds and an empty mask (the core switches the effect records off)
        assertEquals(LiveCall.MetersSet(10.0, 0, 0L), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[],\"dyn\":[],\"chains\":false,\"master\":false}"))
        // the master's effects: 32 or "m"; different tracks in the two lists: one mask holds both
        assertEquals(LiveCall.MetersSet(10.0, 3, (1L shl 32) or (1L shl 2)), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[32],\"dyn\":[\"m\",2]}"))
        // the rate keeps its clamp; chains / master / trim are read and ignored for now
        assertEquals(LiveCall.MetersSet(30.0, 8, 0L), call("{\"t\":\"meters.want\",\"rate\":99,\"chains\":true,\"master\":true,\"trim\":true}"))
        assertEquals(LiveCall.MetersSet(0.0, 1, 1L), call("{\"t\":\"meters.want\",\"rate\":0,\"fx\":[0]}"))
        // M3: chains:[tracks] -> kind CHLVL (4) and its OWN mask; a boolean names no track and is ignored; chains tracks are 0..31
        assertEquals(LiveCall.MetersSet(10.0, 4, 0L, 1L shl 2), call("{\"t\":\"meters.want\",\"rate\":10,\"chains\":[2]}"))
        assertEquals(LiveCall.MetersSet(10.0, 5, 1L shl 3, 1L shl 9), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[3],\"chains\":[9]}"))
        assertEquals(LiveCall.MetersSet(10.0, 7, 1L shl 3, (1L shl 9) or (1L shl 31)), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[3],\"dyn\":[3],\"chains\":[9,31,9]}"))
        assertEquals(LiveCall.MetersSet(10.0, 0, 0L, 0L), call("{\"t\":\"meters.want\",\"rate\":10,\"chains\":[]}"))
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"chains\":[32]}").where)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"chains\":[\"m\"]}").where)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"chains\":[-1]}").where)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"chains\":3}").where)
        // M2: master:true -> kind MASTERM (8), no mask; false / null / absent: off; it combines with the other kinds; a non-boolean refuses the message
        assertEquals(LiveCall.MetersSet(10.0, 8, 0L), call("{\"t\":\"meters.want\",\"rate\":10,\"master\":true}"))
        assertEquals(LiveCall.MetersSet(10.0, 0, 0L), call("{\"t\":\"meters.want\",\"rate\":10,\"master\":false}"))
        assertEquals(LiveCall.MetersSet(10.0, 0, 0L), call("{\"t\":\"meters.want\",\"rate\":10,\"master\":null}"))
        assertEquals(LiveCall.MetersSet(10.0, 15, 1L shl 3, 1L shl 9), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[3],\"dyn\":[3],\"chains\":[9],\"master\":true}"))
        assertEquals(LiveCall.MetersSet(10.0, 9, 1L shl 3), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[3],\"master\":true}"))
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"master\":1}").where)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"master\":\"yes\"}").where)
        // a repeated track is one bit
        assertEquals(LiveCall.MetersSet(10.0, 1, 1L shl 7), call("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[7,7]}"))
        // refusals: a track out of range, not a number, a list that is not an array; no rate
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[33]}").where)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"dyn\":[-1]}").where)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"rate\":10,\"fx\":[\"x\"],\"id\":4}").where)
        assertEquals(4, refused("{\"t\":\"meters.want\",\"rate\":10,\"fx\":3,\"id\":4}").replyId)
        assertEquals("meters.want", refused("{\"t\":\"meters.want\",\"fx\":[1]}").where)
    }

    @Test fun fxValues() {
        assertEquals(LiveCall.FxValues(3, 2, 1, doubleArrayOf(0.5, 1.0, -2.0), -1L), call("{\"t\":\"fx.values\",\"tr\":3,\"slot\":2,\"kind\":\"pump\",\"v\":[0.5,1,-2]}"))
        assertEquals(LiveCall.FxValues(32, 0, 2, doubleArrayOf(0.0), 9000L), call("{\"t\":\"fx.values\",\"tr\":\"m\",\"slot\":0,\"kind\":\"mod\",\"v\":[0],\"at\":9000}"))
        for (bad in listOf(
            "{\"t\":\"fx.values\",\"tr\":40,\"slot\":0,\"kind\":\"pump\",\"v\":[1]}",     // track
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":8,\"kind\":\"pump\",\"v\":[1]}",      // slot
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":-1,\"kind\":\"pump\",\"v\":[1]}",
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"tfx\",\"v\":[1]}",       // kind
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"v\":[1]}",
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"mod\"}",                 // no v
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"mod\",\"v\":[]}",
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"mod\",\"v\":[1,\"x\"]}",   // not a number
            "{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"mod\",\"v\":[1,null]}",
        )) assertEquals(bad, "fx.values", refused(bad).where)
        val big = (0..512).joinToString(",")   // 513 values: over FXV_MAX
        assertEquals("fx.values", refused("{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"mod\",\"v\":[$big]}").where)
        val pump280 = (1..280).joinToString(",")   // a pump slot's longest value list must pass the shell (the core checks the exact count)
        val c = call("{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"pump\",\"v\":[$pump280]}") as LiveCall.FxValues
        assertEquals(280, c.v.size)
    }

    @Test fun fxHoldAndWatching() {   // ML (docs/port/MASTER-LEARN-NATIVE.md)
        assertEquals(LiveCall.FxHold(32, 0, "pmaster", 3, 1.0, 0.0, 0.0, 0.0), call("{\"t\":\"fx.hold\",\"tr\":\"m\",\"slot\":0,\"type\":\"pmaster\",\"kind\":3,\"a\":1}"))
        assertEquals(LiveCall.FxTelOn(32, 0, "pmaster", 0, 2), call("{\"t\":\"fx.telOn\",\"tr\":32,\"slot\":0,\"type\":\"pmaster\",\"back\":0,\"mask\":2}"))
        assertEquals(LiveCall.FxTelOn(3, 1, "peq", 8192, 15), call("{\"t\":\"fx.telOn\",\"tr\":3,\"slot\":1,\"type\":\"peq\"}"))
        assertEquals(LiveCall.FxTelOff(3, 1), call("{\"t\":\"fx.telOff\",\"tr\":3,\"slot\":1}"))
        for ((bad, where) in listOf(
            "{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"pmaster\",\"kind\":4}" to "fx.hold",
            "{\"t\":\"fx.hold\",\"tr\":32,\"slot\":8,\"type\":\"pmaster\",\"kind\":3}" to "fx.hold",
            "{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"tape\",\"kind\":3}" to "fx.hold",
            "{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"pmaster\",\"kind\":3,\"a\":\"x\"}" to "fx.hold",
            "{\"t\":\"fx.telOn\",\"tr\":3,\"slot\":0,\"type\":\"peq\",\"back\":40000}" to "fx.telOn",
            "{\"t\":\"fx.telOn\",\"tr\":3,\"slot\":0,\"type\":\"peq\",\"mask\":16}" to "fx.telOn",
            "{\"t\":\"fx.telOff\",\"tr\":40,\"slot\":0}" to "fx.telOff",
        )) assertEquals(bad, where, refused(bad).where)
    }

    @Test fun chainsTelWatching() {   // n1/chains-readouts (docs/port/CHAINS-TELEMETRY.md)
        assertEquals(LiveCall.ChainsTel(1, -1, 0.0), call("{\"t\":\"chains.tel\",\"on\":true}"))
        assertEquals(LiveCall.ChainsTel(1, 3, 16.0), call("{\"t\":\"chains.tel\",\"on\":true,\"track\":3,\"rate\":16}"))
        assertEquals(LiveCall.ChainsTel(1, -1, 30.0), call("{\"t\":\"chains.tel\",\"on\":true,\"rate\":99}"))   // clamped, as meters.want
        assertEquals(LiveCall.ChainsTel(0, -1, 0.0), call("{\"t\":\"chains.tel\",\"on\":false}"))
        for (bad in listOf("{\"t\":\"chains.tel\"}", "{\"t\":\"chains.tel\",\"on\":1}", "{\"t\":\"chains.tel\",\"on\":true,\"track\":32}", "{\"t\":\"chains.tel\",\"on\":true,\"track\":1.5}", "{\"t\":\"chains.tel\",\"on\":true,\"track\":\"m\"}", "{\"t\":\"chains.tel\",\"on\":true,\"rate\":\"x\"}"))
            assertEquals(bad, "chains.tel", refused(bad).where)
    }

    @Test fun fxValuesAskCarriesItsId() {
        assertEquals(LiveCall.FxValues(1, 0, 1, doubleArrayOf(1.0), -1L, 17), call("{\"t\":\"fx.values\",\"id\":17,\"tr\":1,\"slot\":0,\"kind\":\"pump\",\"v\":[1]}"))
        assertEquals(17, (call("{\"t\":\"fx.values\",\"id\":17,\"tr\":1,\"slot\":0,\"kind\":\"pump\",\"v\":[1]}") as LiveCall.FxValues).id)
        assertEquals(-1, (call("{\"t\":\"fx.values\",\"tr\":1,\"slot\":0,\"kind\":\"pump\",\"v\":[1]}") as LiveCall.FxValues).id)
        val big = (0 until 280).joinToString(",")
        assertTrue(call("{\"t\":\"fx.values\",\"id\":2,\"tr\":1,\"slot\":0,\"kind\":\"pump\",\"v\":[$big]}") is LiveCall.FxValues)
        assertEquals(2, refused("{\"t\":\"fx.values\",\"id\":2,\"tr\":1,\"slot\":9,\"kind\":\"pump\",\"v\":[1]}").replyId)   // a refusal of an ask carries its id
    }

    @Test fun fxValuesReplies() {
        assertEquals(true, BridgeTranslator.fxValuesReply(0).getBoolean("ok"))
        val busy = BridgeTranslator.fxValuesReply(-8)
        assertEquals(false, busy.getBoolean("ok")); assertEquals(true, busy.getBoolean("busy"))
        val arg = BridgeTranslator.fxValuesReply(-1)
        assertEquals(false, arg.getBoolean("ok")); assertTrue(arg.getString("error").startsWith("rc -1")); assertTrue(!arg.has("busy"))
        assertTrue(BridgeTranslator.fxValuesReply(-2).getString("error").startsWith("rc -2"))
        assertTrue(BridgeTranslator.fxValuesReply(-9).getString("error").startsWith("rc -9"))
    }

    @Test fun bufUse() {
        assertEquals(LiveCall.BufUse(4, 9, 0, "pad", 0, 'g'.code, 0), call("{\"t\":\"buf.use\",\"id\":4,\"pad\":9,\"kind\":\"pad\"}"))
        assertEquals(LiveCall.BufUse(-1, 9, 0, "pad", 0, 'g'.code, 0, 0), call("{\"t\":\"buf.use\",\"id\":-1,\"pad\":9,\"kind\":\"pad\",\"frames\":0}"))
        assertEquals(LiveCall.BufUse(5, 9, 0, "var", 3, 'm'.code, 7), call("{\"t\":\"buf.use\",\"id\":5,\"pad\":9,\"kind\":\"var\",\"ii\":3,\"vk\":\"m7\"}"))
        assertEquals(LiveCall.BufUse(6, 2, 0, "var", 0, 'g'.code, 1), call("{\"t\":\"buf.use\",\"id\":6,\"pad\":2,\"kind\":\"var\",\"ii\":0,\"vk\":\"g1\"}"))
        assertTrue(refused("{\"t\":\"buf.use\",\"id\":5,\"pad\":9,\"kind\":\"var\",\"ii\":3,\"vk\":\"x7\"}").msg.contains("vk"))
        assertEquals(-1, refused("{\"t\":\"buf.use\",\"id\":5,\"pad\":9,\"kind\":\"sf\"}").replyId)   // the buffer's id is not a reply id (CORE-BRIDGE 9.4 item 3)
        assertEquals(-1, refused("{\"t\":\"buf.use\",\"id\":5}").replyId)
        assertTrue(refused("{\"t\":\"buf.use\",\"id\":5,\"pad\":9,\"kind\":\"ir\"}").msg.contains("ir"))
        assertTrue(refused("{\"t\":\"buf.use\",\"id\":5,\"pad\":9,\"kind\":\"var\"}").msg.contains("ii"))
        assertEquals(LiveCall.BufFree(5), call("{\"t\":\"buf.free\",\"id\":5}"))
    }

    @Test fun lxpOnlyChangesTheVerdict() {   // verify-n2 F6: the page's live transpose is a SongFit condition (G11), not an error
        assertEquals(LiveCall.Lxp(5), call("{\"t\":\"lxp\",\"st\":5}"))
        assertEquals(LiveCall.Lxp(0), call("{\"t\":\"lxp\"}"))
    }

    @Test fun fonts() {   // N5: the same table as the desktop's test_translator.cpp
        assertEquals(LiveCall.FontOpen(2147483647L, "f1|0|19", 1073741824L, 4294967296L), call("{\"t\":\"font.open\",\"key\":2147483647,\"name\":\"f1|0|19\",\"n\":1073741824,\"pcm\":4294967296}"))
        assertEquals(LiveCall.FontOpen(0L, "a", 12L, 0L), call("{\"t\":\"font.open\",\"key\":0,\"name\":\"a\",\"n\":12}"))
        for (b in listOf("\"name\":\"a\",\"n\":12", "\"key\":-1,\"name\":\"a\",\"n\":12", "\"key\":1.5,\"name\":\"a\",\"n\":12", "\"key\":1,\"n\":12", "\"key\":1,\"name\":\"\",\"n\":12", "\"key\":1,\"name\":5,\"n\":12", "\"key\":1,\"name\":\"a\"", "\"key\":1,\"name\":\"a\",\"n\":11", "\"key\":1,\"name\":\"a\",\"n\":1073741825", "\"key\":1,\"name\":\"a\",\"n\":12,\"pcm\":-1"))
            assertTrue(b, (call("{\"t\":\"font.open\",$b}") as LiveCall.FontOpen).bad)
        assertEquals(LiveCall.FontData(3L, 1048576L, 4194304L), call("{\"t\":\"font.data\",\"key\":3,\"o\":1048576,\"n\":4194304}"))
        for (b in listOf("\"key\":3,\"o\":0", "\"key\":3,\"n\":5", "\"o\":0,\"n\":5", "\"key\":3,\"o\":-1,\"n\":5", "\"key\":3,\"o\":0,\"n\":0", "\"key\":3,\"o\":0,\"n\":4194305"))
            assertTrue(b, (call("{\"t\":\"font.data\",$b}") as LiveCall.FontData).bad)
        assertEquals(LiveCall.FontClose(3L), call("{\"t\":\"font.close\",\"key\":3}"))
        for (bad in listOf("", ",\"key\":-1")) assertEquals("font.close", refused("{\"t\":\"font.close\"$bad}").where)
        assertEquals(LiveCall.Fit, call("{\"t\":\"fit\"}"))
    }

    @Test fun player() {   // N4: the same table as the desktop's test_translator.cpp
        assertEquals(LiveCall.PlayerOpen(7, 2147483647L, 2, 67108864L, 768000.0), call("{\"t\":\"player.open\",\"clip\":7,\"key\":2147483647,\"ch\":2,\"frames\":67108864,\"sr\":768000}"))
        assertEquals(LiveCall.PlayerOpen(0, 0L, 1, 1L, 1000.0), call("{\"t\":\"player.open\",\"clip\":0,\"key\":0,\"ch\":1,\"frames\":1,\"sr\":1000}"))
        val open = linkedMapOf("clip" to "1", "key" to "5", "ch" to "1", "frames" to "10", "sr" to "48000")
        fun msg(t: String, m: Map<String, String>) = "{\"t\":\"$t\"" + m.entries.joinToString("") { ",\"${it.key}\":${it.value}" } + "}"
        for ((k, v) in listOf("clip" to "8", "clip" to "-1", "clip" to "1.5", "key" to "-1", "key" to "2147483648", "ch" to "0", "ch" to "3", "frames" to "0", "frames" to "67108865", "sr" to "999", "sr" to "768001", "sr" to "\"48000\""))
            assertTrue("$k=$v", (call(msg("player.open", open + (k to v))) as LiveCall.PlayerOpen).bad)
        for (k in open.keys) assertTrue("no $k", (call(msg("player.open", open - k)) as LiveCall.PlayerOpen).bad)
        val b = call(msg("player.open", open + ("ch" to "3"))) as LiveCall.PlayerOpen; assertEquals(1, b.clip); assertEquals(5L, b.key)

        assertEquals(LiveCall.PlayerData(3, 9L, 32768L, 262144L), call("{\"t\":\"player.data\",\"clip\":3,\"key\":9,\"o\":32768,\"n\":262144}"))
        val data = linkedMapOf("clip" to "1", "key" to "5", "o" to "0", "n" to "16384")
        for ((k, v) in listOf("clip" to "8", "key" to "-1", "o" to "-16384", "o" to "100", "o" to "1.5", "n" to "0", "n" to "262145", "n" to "\"4\""))
            assertTrue("$k=$v", (call(msg("player.data", data + (k to v))) as LiveCall.PlayerData).bad)
        for (k in data.keys) assertTrue("no $k", (call(msg("player.data", data - k)) as LiveCall.PlayerData).bad)

        val play = linkedMapOf("voice" to "2", "clip" to "1", "tag" to "4294967295", "from" to "10", "to" to "100", "pos" to "10")
        assertEquals(LiveCall.PlayerPlay(2, 1, 4294967295L, 10L, 100L, 10L, 1.0, 1.0, 0, -1L), call(msg("player.play", play)))
        assertEquals(LiveCall.PlayerPlay(15, 7, 0L, 0L, 67108864L, 67108863L, 256.0, 4.0, 3, 96000L),
            call("{\"t\":\"player.play\",\"voice\":15,\"clip\":7,\"tag\":0,\"from\":0,\"to\":67108864,\"pos\":67108863,\"rate\":256,\"gain\":4,\"flags\":3,\"at\":96000}"))
        for ((k, v) in listOf("voice" to "16", "clip" to "8", "tag" to "-1", "tag" to "4294967296", "from" to "-1", "from" to "11", "pos" to "100", "to" to "10", "pos" to "10.5", "rate" to "0", "rate" to "257", "gain" to "-0.1", "gain" to "4.1", "flags" to "4", "flags" to "\"1\""))
            assertTrue("$k=$v", (call(msg("player.play", play + (k to v))) as LiveCall.PlayerPlay).bad)
        for (k in play.keys) assertTrue("no $k", (call(msg("player.play", play - k)) as LiveCall.PlayerPlay).bad)

        assertEquals(LiveCall.PlayerClose(-1), call("{\"t\":\"player.close\",\"clip\":-1}"))
        assertEquals(LiveCall.PlayerClose(7), call("{\"t\":\"player.close\",\"clip\":7}"))
        for (bad in listOf("", ",\"clip\":8", ",\"clip\":-2", ",\"clip\":\"1\"")) assertEquals("player.close", refused("{\"t\":\"player.close\"$bad}").where)
        assertEquals(LiveCall.PlayerStop(65535, 0.005, -1L), call("{\"t\":\"player.stop\",\"voices\":65535}"))
        assertEquals(LiveCall.PlayerStop(0, 10.0, 7L), call("{\"t\":\"player.stop\",\"voices\":0,\"fade\":10,\"at\":7}"))
        for (bad in listOf("", ",\"voices\":65536", ",\"voices\":-1", ",\"voices\":1,\"fade\":11", ",\"voices\":1,\"fade\":-1", ",\"voices\":1,\"fade\":\"0\""))
            assertEquals("player.stop", refused("{\"t\":\"player.stop\"$bad}").where)
    }

    @Test fun dryLive() {   // N3: the same rules as the desktop's test_translator.cpp
        fun dl(f: String) = call("{\"t\":\"dry.live\"$f}") as LiveCall.DryLive
        val a = dl(",\"pad\":255,\"voice\":{\"engine\":\"wavesl\"},\"waves\":{\"modules\":[]},\"bpm\":10")
        assertEquals(255, a.pad); assertEquals(10.0, a.bpm, 0.0)
        assertEquals("{\"engine\":\"wavesl\"}", String(a.voiceJson!!, Charsets.UTF_8)); assertEquals("{\"modules\":[]}", String(a.wavesJson!!, Charsets.UTF_8))
        val b = dl(",\"pad\":0,\"voice\":{\"engine\":\"bass\"}"); assertNull(b.wavesJson); assertEquals(120.0, b.bpm, 0.0)
        val c = dl(",\"pad\":3,\"voice\":null,\"waves\":null,\"bpm\":null"); assertEquals(3, c.pad); assertNull(c.voiceJson); assertEquals(120.0, c.bpm, 0.0)
        val d = dl(",\"pad\":-1"); assertEquals(-1, d.pad); assertNull(d.voiceJson)
        for (bad in listOf("", ",\"pad\":256", ",\"pad\":-2", ",\"pad\":1.5", ",\"pad\":\"1\"", ",\"pad\":-1,\"voice\":{}", ",\"pad\":1,\"voice\":5", ",\"pad\":1,\"voice\":[]", ",\"pad\":1,\"waves\":5",
                           ",\"pad\":1,\"bpm\":9", ",\"pad\":1,\"bpm\":1000", ",\"pad\":1,\"bpm\":\"120\""))
            assertEquals(bad, "dry.live", refused("{\"t\":\"dry.live\"$bad}").where)
    }

    @Test fun noteOnAndOff() {   // n1/note-on-bridge: the same rules as the desktop's test_translator.cpp
        assertEquals(LiveCall.NoteOn(3, 17, 48.0, 1.0, 128, -1, 0, -1L), call("{\"t\":\"note.on\",\"track\":3,\"pad\":17}"))
        assertEquals(LiveCall.NoteOn(31, 255, 60.5, 0.25, 0, 7, 3, 96000L), call("{\"t\":\"note.on\",\"track\":31,\"pad\":255,\"note\":60.5,\"vel\":0.25,\"pan\":0,\"col\":7,\"flags\":3,\"at\":96000}"))
        assertEquals(LiveCall.NoteOn(0, 0, 48.0, 1.0, 128, -1, 0, -1L), call("{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"pan\":-1,\"col\":-1,\"at\":null}"))
        for (bad in listOf("\"pad\":1", "\"track\":1", "\"track\":32,\"pad\":1", "\"track\":0,\"pad\":256", "\"track\":0,\"pad\":0,\"note\":128", "\"track\":0,\"pad\":0,\"vel\":1.5", "\"track\":0,\"pad\":0,\"pan\":256", "\"track\":0,\"pad\":0,\"col\":8", "\"track\":0,\"pad\":0,\"flags\":4"))
            assertEquals("note.on", refused("{\"t\":\"note.on\",$bad}").where)
        // n1/note-on-chop: the shape (ofs, ofsSec + durSec, rel, st) in BridgeTranslator.NX_LEN doubles; none: x null (the plain note)
        assertEquals(LiveCall.NoteOn(1, 2, 48.0, 1.0, 128, -1, 0, -1L, null), call("{\"t\":\"note.on\",\"track\":1,\"pad\":2,\"ofs\":null,\"rel\":null}"))
        assertEquals(LiveCall.NoteOn(1, 2, 48.0, 1.0, 128, -1, 0, -1L, listOf(15.0, 64.0, 0.25, 0.125, 0.45, 3.0, 123.45, 2.5, 2.0, 1.0, 0.05, 2.0, 1.0, -3.0)),
            call("{\"t\":\"note.on\",\"track\":1,\"pad\":2,\"ofs\":64,\"ofsSec\":0.25,\"durSec\":0.125,\"rel\":0.45,\"st\":{\"mode\":3,\"bpm\":123.45,\"beats\":2.5,\"grain\":2,\"sx\":1,\"gs\":0.05,\"rp\":2,\"x\":1,\"pt\":-3}}"))
        assertEquals(LiveCall.NoteOn(1, 2, 48.0, 1.0, 128, -1, 0, -1L, listOf(6.0, 0.0, 0.0, 1.0, 0.0, 2.0, 100.0, 2.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0)),
            call("{\"t\":\"note.on\",\"track\":1,\"pad\":2,\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2}}"))
        for (bad in listOf("\"ofs\":256", "\"ofs\":\"1\"", "\"ofsSec\":0.1", "\"durSec\":0.1", "\"ofsSec\":0,\"durSec\":0", "\"ofsSec\":-1,\"durSec\":1", "\"rel\":0",
                            "\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2}", "\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":1,\"bpm\":100,\"beats\":2}", "\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":2,\"bpm\":0,\"beats\":2}",
                            "\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2,\"grain\":1.5}", "\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":3,\"bpm\":100,\"beats\":2,\"sx\":1,\"pt\":200}", "\"ofsSec\":0,\"durSec\":1,\"st\":7"))
            assertEquals("note.on", refused("{\"t\":\"note.on\",\"track\":0,\"pad\":0,$bad}").where)
        // n1/live-pad-note-on: live.ready {} (hello caps.livePad) asks the engine for its live.ready event; extra fields are ignored
        assertEquals(LiveCall.LiveReady, call("{\"t\":\"live.ready\"}"))
        assertEquals(LiveCall.LiveReady, call("{\"t\":\"live.ready\",\"id\":3,\"x\":1}"))
        assertEquals(LiveCall.NoteOff(4, 0, -1L), call("{\"t\":\"note.off\",\"track\":4}"))
        assertEquals(LiveCall.NoteOff(4, 129, 5000L), call("{\"t\":\"note.off\",\"track\":4,\"cols\":129,\"at\":5000}"))
        for (bad in listOf("", "\"track\":32", "\"track\":0,\"cols\":256", "\"track\":0,\"cols\":-1"))
            assertEquals("note.off", refused("{\"t\":\"note.off\"" + (if (bad.isEmpty()) "" else ",$bad") + "}").where)
    }

    @Test fun dryNoteOnAndOff() {   // N1: track -1, a note with no track (NOTE-ON-BRIDGE.md "Dry notes"); the same rules as the desktop's test_translator.cpp
        fun on(f: String) = "{\"t\":\"note.on\",\"track\":-1,$f}"
        assertEquals(LiveCall.NoteOnDry(0, 17, 48.0, 1.0, 128, 0, -1.0, 0.0, 0.0, -1L), call(on("\"pad\":17,\"voice\":0")))
        assertEquals(LiveCall.NoteOnDry(31, 255, 60.5, 0.25, 0, 14, 36.5, 60.0, 600.0, 96000L),
            call(on("\"pad\":255,\"voice\":31,\"note\":60.5,\"vel\":0.25,\"pan\":0,\"flags\":14,\"from\":36.5,\"glide\":60,\"release\":600,\"at\":96000,\"col\":99")))
        assertEquals(LiveCall.NoteOnDry(3, 2, 48.0, 1.0, 128, 0, -1.0, 0.0, 0.0, -1L), call(on("\"pad\":2,\"voice\":3,\"from\":-1,\"glide\":null,\"release\":null,\"flags\":null")))
        assertEquals(LiveCall.NoteOnDry(1, 2, 48.0, 1.0, 128, 6, -1.0, 0.0, 0.0, -1L, listOf(15.0, 64.0, 0.25, 0.125, 0.45, 2.0, 100.0, 2.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0)),
            call(on("\"pad\":2,\"voice\":1,\"flags\":6,\"ofs\":64,\"ofsSec\":0.25,\"durSec\":0.125,\"rel\":0.45,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2}")))
        for (bad in listOf("\"pad\":1", "\"pad\":1,\"voice\":32", "\"pad\":1,\"voice\":-1", "\"pad\":1,\"voice\":1.5", "\"pad\":1,\"voice\":\"1\"", "\"voice\":0", "\"pad\":256,\"voice\":0", "\"pad\":0,\"voice\":0,\"note\":128",
                           "\"pad\":0,\"voice\":0,\"vel\":1.5", "\"pad\":0,\"voice\":0,\"pan\":256", "\"pad\":0,\"voice\":0,\"flags\":32", "\"pad\":0,\"voice\":0,\"flags\":-2",
                           "\"pad\":0,\"voice\":0,\"from\":-0.5", "\"pad\":0,\"voice\":0,\"from\":128", "\"pad\":0,\"voice\":0,\"from\":\"3\"", "\"pad\":0,\"voice\":0,\"glide\":61", "\"pad\":0,\"voice\":0,\"glide\":-1",
                           "\"pad\":0,\"voice\":0,\"release\":601", "\"pad\":0,\"voice\":0,\"release\":-1", "\"pad\":0,\"voice\":0,\"flags\":8,\"ofs\":1", "\"pad\":0,\"voice\":0,\"ofsSec\":1"))
            assertEquals(bad, "note.on", refused(on(bad)).where)
        // N3: a dry note may be POLY (1)
        assertEquals(1, (call(on("\"pad\":1,\"voice\":0,\"flags\":1")) as LiveCall.NoteOnDry).flags)
        assertEquals(15, (call(on("\"pad\":1,\"voice\":0,\"flags\":15")) as LiveCall.NoteOnDry).flags)
        assertEquals(16, (call(on("\"pad\":1,\"voice\":0,\"flags\":16")) as LiveCall.NoteOnDry).flags)   // N5: the pad's SoundFont
        assertEquals("note.on: track must be 0..31", refused("{\"t\":\"note.on\",\"track\":-2,\"pad\":1,\"voice\":0}").msg)
        assertEquals("note.on: flags must be 0..3 (bit 0 poly, bit 1 reverse)", refused("{\"t\":\"note.on\",\"track\":0,\"pad\":1,\"flags\":4}").msg)
        assertEquals(LiveCall.NoteOffDry(0L, false, -1L), call("{\"t\":\"note.off\",\"track\":-1,\"voices\":0}"))
        assertEquals(LiveCall.NoteOffDry(4294967295L, true, 5000L), call("{\"t\":\"note.off\",\"track\":-1,\"voices\":4294967295,\"cut\":true,\"at\":5000,\"cols\":999}"))
        for (bad in listOf("", ",\"voices\":-1", ",\"voices\":4294967296", ",\"voices\":1.5", ",\"voices\":\"1\"", ",\"voices\":1,\"cut\":1"))
            assertEquals(bad, "note.off", refused("{\"t\":\"note.off\",\"track\":-1$bad}").where)
        assertEquals("note.off: track must be 0..31", refused("{\"t\":\"note.off\",\"track\":-2}").msg)
    }

    @Test fun helloAndNotOnTheLiveHost() {
        assertEquals(LiveCall.Hello(3, true), call("{\"t\":\"hello\",\"id\":3,\"v\":1,\"app\":\"thunder\",\"live\":true}"))
        for (t in listOf("song.patch", "kit.patch", "link.set")) {
            val r = refused("{\"t\":\"$t\",\"id\":1}")
            assertEquals(t, r.where); assertEquals(1, r.replyId)
        }
        assertTrue(BridgeTranslator.translate("{\"t\":\"something.new\"}") is Translation.Ignored)
        assertTrue(BridgeTranslator.translate("{\"t\":\"play\",") is Translation.Refused)
        assertTrue(BridgeTranslator.translate("garbage") is Translation.Ignored)
    }

    // ---- n1/native-render: render.start / render.cancel route (CORE-BRIDGE 7.4); the native side checks every field again (render_job.cpp) ----
    @Test fun renderStartAndCancel() {
        val c = call("{\"t\":\"render.start\",\"id\":9,\"rid\":4,\"what\":\"song\",\"bits\":24,\"name\":\"Song mix.wav\"}") as LiveCall.RenderStart
        assertEquals(9, c.id); assertEquals(4L, c.rid); assertEquals(false, c.stems); assertEquals("Song mix.wav", c.name); assertTrue(c.raw.isNotEmpty())
        val s = call("{\"t\":\"render.start\",\"id\":10,\"rid\":5,\"what\":\"stems\",\"stems\":[1,2],\"names\":[\"m.wav\",\"a.wav\",\"b.wav\"],\"name\":\"Song stems.zip\"}") as LiveCall.RenderStart
        assertEquals(true, s.stems); assertEquals("Song stems.zip", s.name)
        for (bad in listOf("\"id\":1", "\"id\":1,\"rid\":-1", "\"id\":1,\"rid\":1.5", "\"id\":1,\"rid\":1,\"what\":\"mix\"", "\"id\":1,\"rid\":1,\"what\":\"stems\"", "\"id\":1,\"rid\":1,\"name\":\"a/b.wav\"")) {
            val r = refused("{\"t\":\"render.start\",$bad}"); assertEquals("render.start", r.where); assertEquals(1, r.replyId)
        }
        assertEquals(LiveCall.RenderCancel(3, 4L), call("{\"t\":\"render.cancel\",\"id\":3,\"rid\":4}"))
        assertEquals(LiveCall.RenderCancel(-1, -1L), call("{\"t\":\"render.cancel\"}"))
        assertEquals("render.cancel", refused("{\"t\":\"render.cancel\",\"rid\":\"x\"}").where)
    }

    // ---- REC (c): the audio input routes instead of refusing; the arguments are checked as the desktop's bridge_translator.cpp does ----
    @Test fun recMessagesRouteInsteadOfRefusing() {
        assertEquals(LiveCall.DevList(4), call("{\"t\":\"dev.list\",\"id\":4}"))
        assertEquals(LiveCall.RecStart(6), call("{\"t\":\"rec.start\",\"id\":6}"))
        assertEquals(LiveCall.RecStop(7), call("{\"t\":\"rec.stop\",\"id\":7}"))
        val a = call("{\"t\":\"rec.arm\",\"id\":5,\"ins\":[0,2,3]}") as LiveCall.RecArm
        assertEquals(5, a.id); assertArrayEquals(intArrayOf(0, 2, 3), a.ins)
        assertEquals(LiveCall.TakeFree(9), call("{\"t\":\"take.free\",\"take\":9}"))
        assertEquals(LiveCall.TakeFree(9), call("{\"t\":\"take.free\",\"tid\":9}"))
        assertEquals(LiveCall.Take(8, 3, -1, -1L, -1L), call("{\"t\":\"take\",\"id\":8,\"take\":3}"))
        assertEquals(LiveCall.Take(8, 3, 1, 100L, 5000L), call("{\"t\":\"take\",\"id\":8,\"take\":3,\"ch\":1,\"off\":100,\"n\":5000}"))
    }

    @Test fun recBadArgumentsAreRefusedLikeTheDesktop() {
        assertEquals("rec.arm: ins must list the input channels (0-based)", refused("{\"t\":\"rec.arm\",\"id\":1}").msg)
        assertEquals("rec.arm: ins must list the input channels (0-based)", refused("{\"t\":\"rec.arm\",\"id\":1,\"ins\":[]}").msg)
        assertEquals("rec.arm: a channel is not a number", refused("{\"t\":\"rec.arm\",\"id\":1,\"ins\":[0,\"x\"]}").msg)
        val r = refused("{\"t\":\"take\",\"id\":2}")
        assertEquals("take: needs the take id as `take`", r.msg); assertEquals(2, r.replyId)
    }

    @Test fun devOpenCarriesTheInputAndTheOutput() {
        // null / missing out: the output is left as it is (hasOut false); "" out is the system default (hasOut true); `in` "" closes the input; sr / buf / exclusive are read
        assertEquals(LiveCall.DevOpen(1, true, "in:25", 48000, 128, false), call("{\"t\":\"dev.open\",\"id\":1,\"in\":\"in:25\",\"sr\":48000,\"buf\":128}"))
        assertEquals(LiveCall.DevOpen(1, true, "in:25", 0, 0, false), call("{\"t\":\"dev.open\",\"id\":1,\"out\":null,\"in\":\"in:25\"}"))
        assertEquals(LiveCall.DevOpen(1, true, "", 0, 0, false, true, ""), call("{\"t\":\"dev.open\",\"id\":1,\"out\":\"\",\"in\":\"\"}"))
        assertEquals(LiveCall.DevOpen(1, false, "", 0, 0, true), call("{\"t\":\"dev.open\",\"id\":1,\"exclusive\":true}"))
        // n1/android-devices: a named output is a real request now (it was refused while the output was the shell's own)
        assertEquals(LiveCall.DevOpen(7, true, "in:25", 0, 0, false, true, "out:0a"), call("{\"t\":\"dev.open\",\"id\":7,\"out\":\"out:0a\",\"in\":\"in:25\"}"))
        assertEquals(LiveCall.DevOpen(8, false, "", 44100, 256, false, true, "out:25"), call("{\"t\":\"dev.open\",\"id\":8,\"out\":\"out:25\",\"sr\":44100,\"buf\":256}"))
    }

    @Test fun devOpenValidatesLikeTheDesktop() {
        assertEquals("dev.open: out must be a device id string (\"\" = the system default)", refused("{\"t\":\"dev.open\",\"id\":1,\"out\":5}").msg)
        assertEquals("dev.open: in must be a device id string", refused("{\"t\":\"dev.open\",\"id\":1,\"in\":5}").msg)
        assertEquals("dev.open: sr and buf must be numbers", refused("{\"t\":\"dev.open\",\"id\":1,\"sr\":\"48000\"}").msg)
        assertEquals("dev.open: exclusive must be true or false", refused("{\"t\":\"dev.open\",\"id\":1,\"exclusive\":1}").msg)
        assertTrue(refused("{\"t\":\"dev.open\",\"id\":1,\"sr\":7999}").msg.startsWith("dev.open: sr must be"))
        assertTrue(refused("{\"t\":\"dev.open\",\"id\":1,\"sr\":384001}").msg.startsWith("dev.open: sr must be"))
        assertTrue(refused("{\"t\":\"dev.open\",\"id\":1,\"buf\":8}").msg.startsWith("dev.open: buf must be"))
        assertTrue(refused("{\"t\":\"dev.open\",\"id\":1,\"buf\":9000}").msg.startsWith("dev.open: buf must be"))
        assertEquals("dev.open: an id is too long", refused("{\"t\":\"dev.open\",\"id\":1,\"in\":\"" + "a".repeat(513) + "\"}").msg)
        assertTrue(call("{\"t\":\"dev.open\",\"id\":1,\"sr\":0,\"buf\":0}") is LiveCall.DevOpen)
    }

    // ---- PutStore ----
    private fun floats(vararg f: Float): ByteArray { val b = ByteBuffer.allocate(f.size * 4).order(ByteOrder.LITTLE_ENDIAN); f.forEach { b.putFloat(it) }; return b.array() }

    @Test fun putAssemblesChunksInTwoChannels() {
        val s = PutStore()
        fun send(h: String, bytes: ByteArray) = run { assertNull(s.header(h)); s.chunk(bytes) }
        var r = send("{\"pid\":7,\"id\":11,\"c\":0,\"o\":0,\"n\":4,\"last\":false,\"sr\":44100,\"ch\":2,\"frames\":4}", floats(1f, 2f))
        assertNull(r.first); assertEquals(-1, r.second)
        r = send("{\"pid\":7,\"id\":11,\"c\":0,\"o\":2,\"n\":4,\"last\":false}", floats(3f, 4f)); assertEquals(-1, r.second)
        r = send("{\"pid\":7,\"id\":11,\"c\":1,\"o\":0,\"n\":4,\"last\":true}", floats(5f, 6f, 7f, 8f))
        assertNull(r.first); assertEquals(11, r.second); assertEquals(7, s.lastPid)
        val b = s.take(11)!!
        assertEquals(2, b.ch); assertEquals(4, b.frames); assertEquals(44100.0, b.sr, 0.0)
        assertArrayEquals(floats(1f, 2f, 3f, 4f), b.data[0]); assertArrayEquals(floats(5f, 6f, 7f, 8f), b.data[1])
        assertEquals(32L, s.held); s.free(11); assertEquals(0L, s.held); assertNull(s.take(11))
    }

    @Test fun putRefusals() {
        val s = PutStore(maxBytes = 64)
        assertNull(s.header("{\"pid\":1,\"id\":1,\"o\":0,\"n\":4,\"last\":true}"))
        assertTrue(s.chunk(floats(1f, 2f, 3f, 4f)).first!!.contains("sample rate"))
        assertNull(s.header("{\"pid\":2,\"id\":2,\"o\":0,\"n\":4,\"last\":true,\"sr\":48000}"))
        assertTrue(s.chunk(ByteArray(7)).first!!.contains("whole floats"))
        assertNull(s.header("{\"pid\":3,\"id\":3,\"o\":2,\"n\":4,\"last\":true,\"sr\":48000}"))
        assertTrue(s.chunk(floats(1f, 2f, 3f)).first!!.contains("past the end"))
        assertTrue(s.chunk(floats(1f)).first!!.contains("without a put.header"))
        assertNull(s.header("{\"pid\":4,\"id\":4,\"o\":0,\"n\":100,\"last\":false,\"sr\":48000}"))
        assertTrue(s.chunk(floats(1f)).first!!.contains("too much"))
        assertNull(s.header("{\"pid\":5,\"id\":5,\"o\":0,\"n\":1,\"sr\":48000}"))
        assertTrue(s.header("{\"pid\":5}")!!.contains("still expected"))
        assertTrue(PutStore().header("not json")!!.contains("not JSON"))
    }

    /** NAT-023: a header that does not parse arms nothing, so an earlier armed header cannot take the next ArrayBuffer. */
    @Test fun putRejectedHeaderDisarmsTheEarlierOne() {
        val s = PutStore()
        assertNull(s.header("{\"pid\":1,\"id\":1,\"o\":0,\"n\":4,\"last\":true,\"sr\":48000}"))
        assertTrue(s.header("{")!!.contains("not JSON"))
        assertTrue(s.chunk(floats(1f)).first!!.contains("without a put.header"))
        assertEquals(0, s.inFlight)
        assertEquals(0L, s.held)
    }

    /** NAT-043 / NAT-024: a page-supplied offset never wraps, never throws, and a rejected chunk releases its memory. */
    @Test fun putOffsetsAreBoundsCheckedBeforeAnyMultiply() {
        for (o in listOf("9223372036854775807", "9223372036854774784", "2305843009213693952", "4611686018427387904", "-1", "-4", "1.5", "5", "1e30", "\"x\"")) {
            val s = PutStore(maxBytes = 1024)
            assertNull(s.header("{\"pid\":1,\"id\":1,\"o\":0,\"n\":4,\"last\":false,\"sr\":48000}")); assertNull(s.chunk(floats(1f)).first)
            assertNull(s.header("{\"pid\":1,\"id\":1,\"o\":$o,\"n\":4,\"last\":false}"))
            val r = s.chunk(floats(1f)); assertNotNull("offset $o", r.first); assertEquals(-1, r.second); assertEquals(0, s.inFlight); assertEquals(0L, s.held)
            val t = PutStore(maxBytes = 1024)   // the one-frame false completion from the review
            assertNull(t.header("{\"pid\":2,\"id\":2,\"o\":$o,\"n\":1,\"last\":true,\"sr\":48000}"))
            val q = t.chunk(floats(1f)); assertNotNull("offset $o", q.first); assertNull(t.take(2)); assertEquals(0L, t.held)
        }
        val e = PutStore(maxBytes = 1024)   // exactly at the end: the last float completes, one more is past the end
        assertNull(e.header("{\"pid\":3,\"id\":3,\"o\":0,\"n\":4,\"last\":false,\"sr\":48000}")); assertNull(e.chunk(floats(1f, 2f, 3f)).first)
        assertNull(e.header("{\"pid\":3,\"id\":3,\"o\":3,\"n\":4,\"last\":true}")); assertEquals(3, e.chunk(floats(4f)).second)
        val f = PutStore(maxBytes = 1024)
        assertNull(f.header("{\"pid\":4,\"id\":4,\"o\":4,\"n\":4,\"last\":false,\"sr\":48000}")); assertNotNull(f.chunk(floats(1f)).first)
    }

    @Test fun aNewPutUnderTheSameIdReplacesTheOld() {
        val s = PutStore()
        assertNull(s.header("{\"pid\":1,\"id\":1,\"o\":0,\"n\":2,\"last\":true,\"sr\":48000}")); s.chunk(floats(1f, 2f))
        assertNull(s.header("{\"pid\":2,\"id\":1,\"o\":0,\"n\":2,\"last\":true,\"sr\":48000}")); s.chunk(floats(9f, 9f))
        assertArrayEquals(floats(9f, 9f), s.take(1)!!.data[0]); assertEquals(8L, s.held)
    }

    // ---- verify-n2 F5: a missing chunk is an error, abandoned transfers are released ----
    @Test fun aMissingChunkIsAnErrorNotSilence() {
        val s = PutStore()
        assertNull(s.header("{\"pid\":1,\"id\":1,\"c\":0,\"o\":0,\"n\":4,\"last\":false,\"sr\":48000,\"ch\":1}")); assertNull(s.chunk(floats(1f, 2f)).first)
        // the chunk for floats 2..3 never arrives; `last` comes with an empty chunk
        assertNull(s.header("{\"pid\":1,\"id\":1,\"c\":0,\"o\":4,\"n\":4,\"last\":true}"))
        val r = s.chunk(ByteArray(0))
        assertTrue(r.first!!.contains("incomplete")); assertEquals(-1, r.second)
        assertNull(s.take(1)); assertEquals(0, s.inFlight); assertEquals(0L, s.held)   // dropped at once, memory released
    }

    @Test fun aStereoPutWithoutItsRightChannelIsAnError() {
        val s = PutStore()
        assertNull(s.header("{\"pid\":2,\"id\":2,\"c\":0,\"o\":0,\"n\":2,\"last\":true,\"sr\":48000,\"ch\":2}"))
        assertTrue(s.chunk(floats(1f, 2f)).first!!.contains("channel 1"))
        assertNull(s.take(2)); assertEquals(0L, s.held)
    }

    @Test fun aPidIsNotReusedForAnotherId() {
        val s = PutStore()
        assertNull(s.header("{\"pid\":3,\"id\":3,\"o\":0,\"n\":4,\"last\":false,\"sr\":48000}")); s.chunk(floats(1f, 2f))
        assertNull(s.header("{\"pid\":3,\"id\":9,\"o\":2,\"n\":4,\"last\":true}"))
        assertTrue(s.chunk(floats(3f, 4f)).first!!.contains("not 9")); assertEquals(0, s.inFlight); assertEquals(0L, s.held)
    }

    @Test fun aSecondHeaderReplacesTheStaleOne() {
        val s = PutStore()
        assertNull(s.header("{\"pid\":4,\"id\":4,\"o\":0,\"n\":1,\"last\":true,\"sr\":48000}"))
        assertTrue(s.header("{\"pid\":5,\"id\":5,\"o\":0,\"n\":1,\"last\":true,\"sr\":48000}")!!.contains("dropped"))
        val r = s.chunk(floats(7f)); assertNull(r.first); assertEquals(5, r.second); assertEquals(5, s.lastPid)   // the bytes belong to the NEW header
    }

    @Test fun abandonedTransfersAreReleasedByTimeoutAndByCommit() {
        var now = 0L
        val s = PutStore(staleMs = 1000, clockMs = { now })
        assertNull(s.header("{\"pid\":6,\"id\":6,\"o\":0,\"n\":100,\"last\":false,\"sr\":48000}")); s.chunk(floats(1f))
        assertEquals(1, s.inFlight); assertEquals(400L, s.held)
        now = 500; assertEquals(0, s.sweep()); assertEquals(1, s.inFlight)
        now = 1500; assertEquals(1, s.sweep()); assertEquals(0, s.inFlight); assertEquals(0L, s.held)
        // a later header sweeps too
        now = 2000; assertNull(s.header("{\"pid\":7,\"id\":7,\"o\":0,\"n\":100,\"last\":false,\"sr\":48000}")); s.chunk(floats(1f))
        now = 4000; assertNull(s.header("{\"pid\":8,\"id\":8,\"o\":0,\"n\":100,\"last\":false,\"sr\":48000}")); assertEquals(0, s.inFlight)
        s.chunk(floats(1f)); assertEquals(1, s.inFlight)
        assertEquals(1, s.sweep(force = true)); assertEquals(0L, s.held)   // pads.commit
    }

    @Test fun theDrumModuleEnginesAreListedOnlyWhenTheBuildHasThem() {   // verify-n2 F13
        assertTrue(BridgeTranslator.engineList(true).containsAll(listOf("lxdrum", "lxsnare", "lxcym", "lxhat")))
        assertTrue(BridgeTranslator.engineList(false).none { it.startsWith("lx") })
        assertTrue(BridgeTranslator.engineList(false).containsAll(listOf("layers", "blip", "bass", "vox")))
    }
}
