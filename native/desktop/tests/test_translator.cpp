// H6: the page's messages to calls (bridge_translator.h), message for message as the Android LiveBridgeTest reads the contract.
#include <cmath>
#include "bridge_translator.h"
#include "check.h"
using namespace tpd;
static Translation T(const char* s) { return translate(s); }
static bool isCall(const Translation& t, Op op) { return t.kind == Translation::kCall && t.call.op == op; }
static bool refusedWith(const Translation& t, const char* part) { return t.kind == Translation::kRefused && t.msg.find(part) != std::string::npos; }
int main() {
  CHECK(typeOf("{\"t\":\"song.load\",\"S\":{}}") == "song.load" && typeOf("{ \"t\" : \"play\" }") == "play" && typeOf("{\"x\":1}") == "" && typeOf("not json") == "", "typeOf");
  CHECK(idOfTail("{\"t\":\"song.load\",\"S\":{\"id\":3},\"rev\":12,\"id\":9}") == 9 && revOfTail("{\"t\":\"song.load\",\"S\":{},\"rev\":12,\"id\":9}") == 12 && idOfTail("{\"t\":\"x\"}") == -1, "id and rev at the tail");
  CHECK(idOfTail("{\"t\":\"x\",\"id\":1e30}") == -1 && idOfTail("{\"t\":\"x\",\"id\":inf}") == -1 && idOfTail("{\"t\":\"x\",\"id\":3000000000}") == -1 && idOfTail("{\"t\":\"x\",\"id\":1.5}") == -1 && revOfTail("{\"t\":\"x\",\"rev\":-1e30}") == 0 && revOfTail("{\"t\":\"x\",\"rev\":nan}") == 0, "NAT-019: an id / rev that is not a safe integer is refused, never cast");
  { auto t = T("{\"t\":\"song.load\",\"title\":\"x\",\"S\":{\"bpm\":1},\"vars\":null,\"rev\":1,\"id\":2}"); CHECK(isCall(t, Op::SongLoad) && t.call.raw.size() > 10, "song.load goes whole"); }
  CHECK(isCall(T("{\"t\":\"kit.load\",\"kit\":{},\"rev\":1}"), Op::KitLoad), "kit.load goes whole");
  CHECK(isCall(T("{\"t\":\"pad.set\",\"slot\":2,\"voice\":{\"engine\":\"mach\"},\"rev\":2}"), Op::PadSet), "pad.set goes whole (per-pad live update)");
  { auto t = T("{\"t\":\"hello\",\"v\":1,\"live\":true,\"app\":\"x\",\"id\":4}"); CHECK(isCall(t, Op::Hello) && t.call.live && t.call.id == 4, "hello live"); }
  CHECK(!T("{\"t\":\"hello\",\"v\":1,\"id\":4}").call.live, "hello without live");
  { auto t = T("{\"t\":\"play\",\"mode\":\"sect\",\"row\":8,\"loop\":{\"y0\":2,\"y1\":6},\"only\":[0,3,40],\"seed\":5,\"at\":96000}");
    const Call& c = t.call; CHECK(isCall(t, Op::Play) && c.mode == 1 && c.row == 8 && c.hasLoop && c.y0 == 2 && c.y1 == 6 && c.hasOnly && c.onlyBits == 9 && c.hasSeed && c.seed == 5 && c.at == 96000 && c.pdc == 1, "play fields"); }
  { auto t = T("{\"t\":\"play\"}"); CHECK(isCall(t, Op::Play) && t.call.mode == 0 && t.call.at == kNow && !t.call.hasLoop && !t.call.hasOnly && !t.call.hasSeed, "play defaults"); }
  { auto t = T("{\"t\":\"play\"}"), a = T("{\"t\":\"play\",\"ci\":8}"); CHECK(t.call.countIn == 0 && isCall(a, Op::Play) && a.call.countIn == 8 && refusedWith(T("{\"t\":\"play\",\"ci\":9}"), "ci") && refusedWith(T("{\"t\":\"play\",\"ci\":-1}"), "ci"), "play ci: the count-in beats 0..8 (REC-NATIVE)"); }
  CHECK(refusedWith(T("{\"t\":\"play\",\"mode\":\"weird\"}"), "unknown play mode") && refusedWith(T("{\"t\":\"play\",\"mode\":7}"), "out of range") && refusedWith(T("{\"t\":\"play\",\"pdc\":3}"), "pdc"), "play refusals");
  CHECK(isCall(T("{\"t\":\"stop\"}"), Op::Stop) && T("{\"t\":\"stop\",\"at\":null}").call.at == kNow && T("{\"t\":\"stop\",\"at\":480}").call.at == 480, "stop and its at");
  CHECK(T("{\"t\":\"bpm\",\"v\":140.5}").call.v == 140.5 && T("{\"t\":\"bpm\",\"bpm\":90}").call.v == 90 && refusedWith(T("{\"t\":\"bpm\"}"), "bpm without"), "bpm");
  { auto t = T("{\"t\":\"loop\",\"y0\":4,\"y1\":8}"); CHECK(isCall(t, Op::Loop) && t.call.hasLoop == 1 && t.call.y0 == 4, "loop with y0 has a loop"); CHECK(T("{\"t\":\"loop\",\"has\":false}").call.hasLoop == 0, "loop has:false"); }
  CHECK(T("{\"t\":\"lead\",\"s\":0.2}").call.v == 0.2, "lead");
  { auto t = T("{\"t\":\"perf\",\"what\":2,\"i\":3,\"v\":0.5}"); CHECK(isCall(t, Op::Perf) && t.call.what == 2 && t.call.index == 3 && t.call.v == 0.5, "perf"); }
  { auto t = T("{\"t\":\"mix.set\",\"tr\":\"m\",\"k\":\"vol\",\"v\":0.7,\"ramp\":480}"); CHECK(isCall(t, Op::MixSet) && t.call.track == 32 && t.call.key == 0 && t.call.v == 0.7 && t.call.ramp == 480, "mix.set master"); }
  CHECK(T("{\"t\":\"mix.set\",\"tr\":3,\"k\":\"mute\",\"v\":1}").call.key == 3 && T("{\"t\":\"mix.set\",\"tr\":3,\"k\":\"out\",\"v\":1}").call.key == 6 && T("{\"t\":\"mix.set\",\"tr\":3,\"k\":\"vol\",\"v\":1}").call.ramp == -1, "mix keys");
  CHECK(refusedWith(T("{\"t\":\"mix.set\",\"tr\":3,\"k\":\"send\",\"v\":1}"), "send") && refusedWith(T("{\"t\":\"mix.set\",\"tr\":40,\"k\":\"vol\",\"v\":1}"), "tr must") && refusedWith(T("{\"t\":\"mix.set\",\"tr\":3,\"k\":\"zzz\",\"v\":1}"), "unknown key"), "mix.set refusals");
  { auto t = T("{\"t\":\"fx.set\",\"tr\":1,\"slot\":2,\"p\":[1,2,3,4,5,6,7,8,9,10,11,12]}"); CHECK(isCall(t, Op::FxParam) && t.call.slot == 2 && t.call.p[11] == 12, "fx.set vector"); }
  CHECK(refusedWith(T("{\"t\":\"fx.set\",\"tr\":1,\"slot\":2,\"p\":3,\"v\":1}"), "12 values") && refusedWith(T("{\"t\":\"fx.set\",\"tr\":1,\"slot\":2,\"p\":[1,2]}"), "exactly 12"), "fx.set single-value form refused");
  { auto t = T("{\"t\":\"fx.plan\",\"tr\":\"m\",\"slots\":[{\"k\":\"eq\"},null],\"bpm\":128}"); CHECK(isCall(t, Op::FxPlan) && t.call.track == 32 && t.call.bpm == 128 && t.call.raw == "[{\"k\":\"eq\"},null]", "fx.plan: slots JSON passed on (%s)", t.call.raw.c_str()); }
  { auto t = T("{\"t\":\"master.config\",\"mst\":{\"a\":1},\"safety\":false}"); CHECK(isCall(t, Op::MasterConfig) && t.call.raw == "{\"a\":1}" && t.call.safety == 0, "master.config"); }
  CHECK(isCall(T("{\"t\":\"chain.edit\",\"ops\":[{\"op\":\"param\"}]}"), Op::ChainEdit) && refusedWith(T("{\"t\":\"chain.edit\"}"), "without ops"), "chain.edit");
  CHECK(isCall(T("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"param\",\"id\":\"f\",\"name\":\"cutoff\",\"value\":0.3}}"), Op::WavesEdit) && isCall(T("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"remove\",\"id\":\"f\"},\"doc\":{\"modules\":[]}}"), Op::WavesEdit)
        && refusedWith(T("{\"t\":\"waves.edit\"}"), "without ed") && refusedWith(T("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"add\"},\"doc\":5}"), "doc must be an object"), "waves.edit (n1/waves-live-edits)");
  { const auto r = T("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"batch\",\"list\":[{\"op\":\"rename\",\"from\":\"f\",\"to\":\"xA/c0\"}]},\"doc\":{\"modules\":[]}}"); CHECK(r.kind == Translation::kCall && r.call.raw == "{\"op\":\"batch\",\"list\":[{\"op\":\"rename\",\"from\":\"f\",\"to\":\"xA/c0\"}]}" && r.call.raw2 == "{\"modules\":[]}", "waves.edit carries a batch and its doc as they are (macros M1)"); }
  { const auto r = T("{\"t\":\"waves.edit\",\"ed\":{\"op\":\"remove\",\"id\":\"f\"},\"doc\":{\"modules\":[]}}"); CHECK(r.kind == Translation::kCall && r.call.raw == "{\"op\":\"remove\",\"id\":\"f\"}" && r.call.raw2 == "{\"modules\":[]}", "waves.edit carries ed and doc as text"); }
  CHECK(T("{\"t\":\"meters.want\",\"rate\":100}").call.hz == 30 && T("{\"t\":\"meters.want\",\"rate\":-1}").call.hz == 0, "meters.want clamps");
  { auto t = T("{\"t\":\"pad.chop\",\"pad\":3,\"loopSecs\":2.5,\"slices\":[0,100,200,300]}"); CHECK(isCall(t, Op::PadChop) && t.call.pad == 3 && t.call.n == 4 && t.call.pts.size() == 4 && t.call.loopSecs == 2.5, "pad.chop"); }
  { std::string a; for (int i = 0; i < 5000; i++) { if (i) a += ","; a += std::to_string(i * 10); }   // NAT-012: the core reads at most 64 points: a long array is cut to 64, n stays 64
    auto t = T(("{\"t\":\"pad.chop\",\"pad\":1,\"slices\":[" + a + "]}").c_str()); CHECK(isCall(t, Op::PadChop) && t.call.pts.size() == 64 && t.call.n == 64 && t.call.pts[63] == 630, "pad.chop: only the first 64 points are kept"); }
  CHECK(refusedWith(T("{\"t\":\"pad.chop\",\"pad\":3,\"slices\":[0,-1]}"), "slice point") && refusedWith(T("{\"t\":\"pad.chop\",\"slices\":[]}"), "needs pad"), "pad.chop refusals");
  CHECK(T("{\"t\":\"lowlat.set\",\"on\":1}").call.op == Op::LowLat && T("{\"t\":\"lowlat.set\",\"on\":0}").call.mode == 0 && refusedWith(T("{\"t\":\"lowlat.set\",\"on\":2}"), "lowlat") && refusedWith(T("{\"t\":\"lowlat.set\",\"on\":1.5}"), "lowlat") && refusedWith(T("{\"t\":\"lowlat.set\"}"), "lowlat"), "lowlat.set");
  CHECK(T("{\"t\":\"idlefade.set\",\"s\":60}").call.op == Op::IdleFade && T("{\"t\":\"idlefade.set\",\"s\":60}").call.mode == 60 && T("{\"t\":\"idlefade.set\",\"s\":0}").call.mode == 0 && refusedWith(T("{\"t\":\"idlefade.set\",\"s\":-1}"), "idlefade") && refusedWith(T("{\"t\":\"idlefade.set\",\"s\":4000}"), "idlefade") && refusedWith(T("{\"t\":\"idlefade.set\"}"), "idlefade"), "idlefade.set");
  CHECK(T("{\"t\":\"pdc.set\",\"mode\":2}").call.mode == 2 && refusedWith(T("{\"t\":\"pdc.set\",\"mode\":5}"), "mode"), "pdc.set");
  { auto a = T("{\"t\":\"metro\",\"on\":true,\"lvl\":0.6}"), b = T("{\"t\":\"metro\",\"on\":0,\"lvl\":3,\"every\":9}"), c = T("{\"t\":\"metro\",\"on\":1,\"lvl\":-1,\"every\":0}");
    CHECK(isCall(a, Op::Metro) && a.call.mode == 1 && a.call.v == 0.6 && a.call.index == 4 && isCall(b, Op::Metro) && b.call.mode == 0 && b.call.v == 1 && b.call.index == 9 && c.call.mode == 1 && c.call.v == 0 && c.call.index == 0 && refusedWith(T("{\"t\":\"metro\",\"on\":true}"), "lvl"), "metro"); }
  CHECK(isCall(T("{\"t\":\"engine.reset\"}"), Op::EngineReset) && isCall(T("{\"t\":\"pads.commit\",\"n\":3}"), Op::PadsCommit) && isCall(T("{\"t\":\"lxp\",\"st\":2}"), Op::Lxp) && T("{\"t\":\"lxp\",\"st\":2}").call.st == 2, "small commands");
  { auto t = T("{\"t\":\"buf.use\",\"id\":3,\"pad\":9,\"layer\":1,\"kind\":\"var\",\"ii\":4,\"vk\":\"m12\"}"); CHECK(isCall(t, Op::BufUse) && t.call.kind == "var" && t.call.vk == 'm' && t.call.vkNum == 12 && t.call.ii == 4 && t.call.frames == -1, "buf.use var"); }
  { auto t = T("{\"t\":\"buf.use\",\"id\":-1,\"pad\":9,\"layer\":0,\"kind\":\"pad\",\"frames\":0}"); CHECK(isCall(t, Op::BufUse) && t.call.frames == 0 && t.call.kind == "pad", "buf.use pad removal"); }
  CHECK(refusedWith(T("{\"t\":\"buf.use\",\"id\":1,\"pad\":1,\"kind\":\"sf\"}"), "not an input") && refusedWith(T("{\"t\":\"buf.use\",\"id\":1,\"pad\":1,\"kind\":\"var\",\"ii\":1}"), "vk") && refusedWith(T("{\"t\":\"buf.use\",\"pad\":1}"), "needs id"), "buf.use refusals");
  { auto t = T("{\"t\":\"buf.use\",\"id\":7,\"pad\":1,\"kind\":\"sf\"}"); CHECK(t.kind == Translation::kRefused && t.replyId == -1, "a refused buf.use has no reply id: its id is the buffer's (9.4 item 3): %d", t.replyId); }
  { auto t = T("{\"t\":\"fx.set\",\"id\":7}"); CHECK(t.kind == Translation::kRefused && t.replyId == 7, "other refusals keep the ask's id"); }
  CHECK(isCall(T("{\"t\":\"buf.free\",\"id\":3}"), Op::BufFree), "buf.free");
  { auto t = T("{\"t\":\"midi.cfg\",\"outs\":[\"a\",\"\",\"c\"],\"clockOut\":[true,0,1],\"gearDelay\":[500,-99,12.4],\"clockIn\":\"x\"}"); const Call& c = t.call;
    CHECK(isCall(t, Op::MidiCfg) && c.outs.size() == 4 && c.outs[0] == "a" && c.outs[3] == "" && c.clockOut[0] && !c.clockOut[1] && c.clockOut[2] && c.gear[0] == 200 && c.gear[1] == -50 && c.gear[2] == 12 && c.clockIn, "midi.cfg"); }
  // H7: devices and the recorder
  CHECK(isCall(T("{\"t\":\"dev.list\",\"id\":11}"), Op::DevList), "dev.list");
  { auto t = T("{\"t\":\"dev.open\",\"id\":12,\"out\":\"out:ab\",\"in\":\"in:cd\",\"sr\":96000,\"buf\":128}"); CHECK(isCall(t, Op::DevOpen) && t.call.devOut == "out:ab" && t.call.devIn == "in:cd" && t.call.hasIn && t.call.devSr == 96000 && t.call.devBuf == 128, "dev.open fields"); }
  { auto a = T("{\"t\":\"dev.open\",\"id\":12,\"out\":\"out:ab\"}"), b = T("{\"t\":\"dev.open\",\"id\":12,\"out\":\"out:ab\",\"exclusive\":true}"), c = T("{\"t\":\"dev.open\",\"id\":12,\"exclusive\":false}");   // N4
    CHECK(isCall(a, Op::DevOpen) && !a.call.devExclusive && isCall(b, Op::DevOpen) && b.call.devExclusive && isCall(c, Op::DevOpen) && !c.call.devExclusive && refusedWith(T("{\"t\":\"dev.open\",\"id\":12,\"exclusive\":1}"), "exclusive") && refusedWith(T("{\"t\":\"dev.open\",\"id\":12,\"exclusive\":\"yes\"}"), "exclusive"), "dev.open exclusive: absent = false, true / false parsed, a non-boolean refused"); }
  { auto t = T("{\"t\":\"rec.arm\",\"id\":13,\"ins\":[0,5,27]}"); CHECK(isCall(t, Op::RecArm) && t.call.ins.size() == 3 && t.call.ins[2] == 27, "rec.arm"); }
  CHECK(refusedWith(T("{\"t\":\"rec.arm\",\"id\":13}"), "ins"), "rec.arm needs ins");
  { auto t = T("{\"t\":\"take\",\"id\":14,\"take\":2,\"ch\":1,\"off\":100,\"n\":300}"); CHECK(isCall(t, Op::Take) && t.call.takeCh == 1 && t.call.takeOff == 100 && t.call.takeN == 300, "take"); }
  CHECK(isCall(T("{\"t\":\"rec.start\",\"id\":15}"), Op::RecStart) && isCall(T("{\"t\":\"rec.stop\",\"id\":16}"), Op::RecStop) && isCall(T("{\"t\":\"rt.snapshot\",\"id\":17}"), Op::RtSnapshot), "rec.start, rec.stop, rt.snapshot");
  // the messages the live host does not take: refused, and an ask carries its id so an error reply can follow
  { auto t = T("{\"t\":\"song.patch\",\"id\":11}"); CHECK(t.kind == Translation::kRefused && t.replyId == 11, "song.patch: refused with the ask's id"); }
  for (const char* m : {"link.set", "song.patch", "kit.patch"}) {
    const std::string s = std::string("{\"t\":\"") + m + "\"}"; CHECK(translate(s).kind == Translation::kRefused, "%s refused", m);
  }
  // n1/native-render: render.start / render.cancel (CORE-BRIDGE 7.4)
  { auto t = T("{\"t\":\"render.start\",\"id\":50,\"rid\":3,\"what\":\"song\",\"bits\":16,\"norm\":false,\"tail\":true,\"pdc\":2,\"sr\":48000,\"path\":\"/tmp/a.wav\"}");
    CHECK(isCall(t, Op::RenderStart) && t.call.id == 50 && t.call.rid == 3 && !t.call.raw.empty(), "render.start: a call with the ask's id and the render id");
    t = T("{\"t\":\"render.start\",\"id\":51,\"rid\":4,\"what\":\"stems\",\"stems\":[1,5],\"names\":[\"m.wav\",\"a.wav\",\"b.wav\"],\"path\":\"/tmp/s.zip\"}");
    CHECK(isCall(t, Op::RenderStart) && t.call.rid == 4, "render.start stems");
    for (const char* bad : {"{\"t\":\"render.start\",\"id\":52,\"rid\":1}", "{\"t\":\"render.start\",\"id\":52,\"path\":\"x\"}", "{\"t\":\"render.start\",\"id\":52,\"rid\":-1,\"path\":\"x\"}",
                            "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"bits\":8,\"path\":\"x\"}", "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"pdc\":3,\"path\":\"x\"}", "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"norm\":1,\"path\":\"x\"}",
                            "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"what\":\"stems\",\"stems\":[1],\"names\":[\"a\"],\"path\":\"x\"}", "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"what\":\"stems\",\"stems\":[33],\"names\":[\"a\",\"b\"],\"path\":\"x\"}",
                            "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"what\":\"stems\",\"stems\":[2,2],\"names\":[\"a\",\"b\",\"c\"],\"path\":\"x\"}", "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"what\":\"stems\",\"stems\":[2],\"names\":[\"a\",\"../b\"],\"path\":\"x\"}",
                            "{\"t\":\"render.start\",\"id\":52,\"rid\":1,\"sr\":100,\"path\":\"x\"}"}) {
      const auto b = translate(bad); CHECK(b.kind == Translation::kRefused && b.where == "render.start" && b.replyId == 52, "render.start refused: %s", bad);
    }
    t = T("{\"t\":\"render.cancel\",\"rid\":3}"); CHECK(isCall(t, Op::RenderCancel) && t.call.rid == 3, "render.cancel {rid}");
    t = T("{\"t\":\"render.cancel\"}"); CHECK(isCall(t, Op::RenderCancel) && t.call.rid == -1, "render.cancel without rid: any");
    CHECK(translate("{\"t\":\"render.cancel\",\"rid\":\"x\"}").kind == Translation::kRefused, "render.cancel with a bad rid: refused"); }
  // n1/note-on-bridge: note.on / note.off (docs/port/NOTE-ON-BRIDGE.md)
  { auto t = T("{\"t\":\"note.on\",\"track\":3,\"pad\":17}");
    CHECK(isCall(t, Op::NoteOn) && t.call.track == 3 && t.call.pad == 17 && t.call.v == 48 && t.call.vel == 1 && t.call.n == 128 && t.call.index == -1 && t.call.mode == 0 && t.call.at == kNow, "note.on defaults: note 48, vel 1, pan centre (128), col none, flags 0, at now");
    t = T("{\"t\":\"note.on\",\"track\":31,\"pad\":255,\"note\":60.5,\"vel\":0.25,\"pan\":0,\"col\":7,\"flags\":3,\"at\":96000}");
    CHECK(isCall(t, Op::NoteOn) && t.call.track == 31 && t.call.pad == 255 && t.call.v == 60.5 && t.call.vel == 0.25 && t.call.n == 0 && t.call.index == 7 && t.call.mode == 3 && t.call.at == 96000, "note.on: every field");
    t = T("{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"pan\":-1,\"col\":-1,\"at\":null}"); CHECK(isCall(t, Op::NoteOn) && t.call.n == 128 && t.call.index == -1 && t.call.at == kNow, "note.on: pan -1 is the centre, col -1 none, at null = now");
    for (const char* bad : {"{\"t\":\"note.on\",\"pad\":1}", "{\"t\":\"note.on\",\"track\":1}", "{\"t\":\"note.on\",\"track\":32,\"pad\":1}", "{\"t\":\"note.on\",\"track\":-1,\"pad\":1}", "{\"t\":\"note.on\",\"track\":0,\"pad\":256}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"note\":128}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"note\":-1}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"vel\":1.5}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"vel\":-0.1}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"pan\":256}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"pan\":-2}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"col\":8}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"flags\":4}", "{\"t\":\"note.on\",\"track\":\"1\",\"pad\":0}"})
      CHECK(translate(bad).kind == Translation::kRefused && translate(bad).where == "note.on", "refused: %s", bad);
    t = T("{\"t\":\"note.on\",\"id\":5}"); CHECK(t.kind == Translation::kRefused && t.replyId == 5, "a refused note.on with an id carries it");
    // n1/note-on-chop: the shape (ofs, ofsSec + durSec, rel, st) -> nx; absent: has 0 (the plain note.on)
    t = T("{\"t\":\"note.on\",\"track\":1,\"pad\":2}"); CHECK(isCall(t, Op::NoteOn) && t.call.nx.has == 0, "note.on with no shape: nx.has 0");
    t = T("{\"t\":\"note.on\",\"track\":1,\"pad\":2,\"ofs\":64,\"ofsSec\":0.25,\"durSec\":0.125,\"rel\":0.45,\"st\":{\"mode\":3,\"bpm\":123.45,\"beats\":2.5,\"grain\":2,\"sx\":1,\"gs\":0.05,\"rp\":2,\"x\":1,\"pt\":-3}}");
    CHECK(isCall(t, Op::NoteOn) && t.call.nx.has == 15 && t.call.nx.ofs == 64 && t.call.nx.ofsSec == 0.25 && t.call.nx.durSec == 0.125 && t.call.nx.rel == 0.45 && t.call.nx.stMode == 3 && t.call.nx.stBpm == 123.45
          && t.call.nx.stBeats == 2.5 && t.call.nx.stGrain == 2 && t.call.nx.stSx == 1 && t.call.nx.stGs == 0.05 && t.call.nx.stRp == 2 && t.call.nx.stX == 1 && t.call.nx.stPt == -3, "note.on: every shape field (has %u)", t.call.nx.has);
    t = T("{\"t\":\"note.on\",\"track\":1,\"pad\":2,\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2}}");
    CHECK(isCall(t, Op::NoteOn) && t.call.nx.has == 6 && t.call.nx.stGrain == 1 && t.call.nx.stSx == 0, "note.on st: grain defaults to 1, sx to 0");
    t = T("{\"t\":\"note.on\",\"track\":1,\"pad\":2,\"ofs\":null,\"rel\":null}"); CHECK(isCall(t, Op::NoteOn) && t.call.nx.has == 0, "null shape fields are absent");
    for (const char* bad : {"{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofs\":256}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofs\":\"1\"}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0.1}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"durSec\":0.1}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0,\"durSec\":0}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":-1,\"durSec\":1}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"rel\":0}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2}}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":1,\"bpm\":100,\"beats\":2}}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":2,\"bpm\":0,\"beats\":2}}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2,\"grain\":1.5}}", "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0,\"durSec\":1,\"st\":{\"mode\":3,\"bpm\":100,\"beats\":2,\"sx\":1,\"pt\":200}}",
                            "{\"t\":\"note.on\",\"track\":0,\"pad\":0,\"ofsSec\":0,\"durSec\":1,\"st\":7}"})
      CHECK(translate(bad).kind == Translation::kRefused && translate(bad).where == "note.on", "refused: %s", bad);
    // n1/live-pad-note-on: live.ready {} (hello caps.livePad): no fields, extra ones ignored
    CHECK(isCall(T("{\"t\":\"live.ready\"}"), Op::LiveReady) && isCall(T("{\"t\":\"live.ready\",\"id\":3,\"x\":1}"), Op::LiveReady), "live.ready is a call");
    t = T("{\"t\":\"note.off\",\"track\":4}"); CHECK(isCall(t, Op::NoteOff) && t.call.track == 4 && t.call.n == 0 && t.call.at == kNow, "note.off defaults: every voice, now");
    t = T("{\"t\":\"note.off\",\"track\":4,\"cols\":129,\"at\":5000}"); CHECK(isCall(t, Op::NoteOff) && t.call.n == 129 && t.call.at == 5000, "note.off: cols mask, at");
    for (const char* bad : {"{\"t\":\"note.off\"}", "{\"t\":\"note.off\",\"track\":32}", "{\"t\":\"note.off\",\"track\":0,\"cols\":256}", "{\"t\":\"note.off\",\"track\":0,\"cols\":-1}"})
      CHECK(translate(bad).kind == Translation::kRefused && translate(bad).where == "note.off", "refused: %s", bad); }
  // N3: a dry note may be POLY (1); dry.live
  { auto t = T("{\"t\":\"note.on\",\"track\":-1,\"pad\":1,\"voice\":0,\"flags\":1}"); CHECK(isCall(t, Op::NoteOnDry) && t.call.mode == 1, "dry note.on: poly passed through");
    t = T("{\"t\":\"note.on\",\"track\":-1,\"pad\":1,\"voice\":0,\"flags\":15}"); CHECK(isCall(t, Op::NoteOnDry) && t.call.mode == 15, "dry note.on: every flag");
    t = T("{\"t\":\"dry.live\",\"pad\":255,\"voice\":{\"engine\":\"wavesl\",\"level\":0},\"waves\":{\"modules\":[]},\"bpm\":10}");
    CHECK(isCall(t, Op::DryLive) && t.call.pad == 255 && t.call.raw == "{\"engine\":\"wavesl\",\"level\":0}" && t.call.raw2 == "{\"modules\":[]}" && t.call.bpm == 10, "dry.live: every field");
    t = T("{\"t\":\"dry.live\",\"pad\":0,\"voice\":{\"engine\":\"bass\"}}"); CHECK(isCall(t, Op::DryLive) && t.call.raw2.empty() && t.call.bpm == 120, "dry.live defaults: no patch, 120 bpm");
    t = T("{\"t\":\"dry.live\",\"pad\":3,\"voice\":null,\"waves\":null,\"bpm\":null}"); CHECK(isCall(t, Op::DryLive) && t.call.pad == 3 && t.call.raw.empty() && t.call.bpm == 120, "dry.live: a null voice clears");
    t = T("{\"t\":\"dry.live\",\"pad\":-1}"); CHECK(isCall(t, Op::DryLive) && t.call.pad == -1 && t.call.raw.empty(), "dry.live: pad -1 clears all");
    for (const char* bad : {"", ",\"pad\":256", ",\"pad\":-2", ",\"pad\":1.5", ",\"pad\":\"1\"", ",\"pad\":-1,\"voice\":{}", ",\"pad\":1,\"voice\":5", ",\"pad\":1,\"voice\":[]", ",\"pad\":1,\"waves\":5",
                            ",\"pad\":1,\"bpm\":9", ",\"pad\":1,\"bpm\":1000", ",\"pad\":1,\"bpm\":\"120\""}) {
      const std::string m = std::string("{\"t\":\"dry.live\"") + bad + "}"; CHECK(translate(m).kind == Translation::kRefused && translate(m).where == "dry.live", "refused: %s", m.c_str()); } }
  // N5: the owner's own fonts (hello caps.fonts; the same table as BridgeTranslatorTest.fonts)
  { auto t = T("{\"t\":\"font.open\",\"key\":2147483647,\"name\":\"f1|0|19\",\"n\":1073741824,\"pcm\":4294967296}");
    CHECK(isCall(t, Op::FontOpen) && !t.call.pl.bad && t.call.pl.key == 2147483647 && t.call.raw == "f1|0|19" && t.call.pl.n == 1073741824 && t.call.pl.frames == 4294967296ll, "font.open: every field");
    t = T("{\"t\":\"font.open\",\"key\":0,\"name\":\"a\",\"n\":12}"); CHECK(isCall(t, Op::FontOpen) && !t.call.pl.bad && t.call.pl.frames == 0, "font.open: the low ends, no pcm");
    for (const char* b : {"\"name\":\"a\",\"n\":12", "\"key\":-1,\"name\":\"a\",\"n\":12", "\"key\":1.5,\"name\":\"a\",\"n\":12", "\"key\":1,\"n\":12", "\"key\":1,\"name\":\"\",\"n\":12", "\"key\":1,\"name\":5,\"n\":12", "\"key\":1,\"name\":\"a\"", "\"key\":1,\"name\":\"a\",\"n\":11", "\"key\":1,\"name\":\"a\",\"n\":1073741825", "\"key\":1,\"name\":\"a\",\"n\":12,\"pcm\":-1"}) {
      t = translate(std::string("{\"t\":\"font.open\",") + b + "}"); CHECK(isCall(t, Op::FontOpen) && t.call.pl.bad, "font.open marked bad: %s", b); }
    t = T("{\"t\":\"font.data\",\"key\":3,\"o\":1048576,\"n\":4194304}"); CHECK(isCall(t, Op::FontData) && !t.call.pl.bad && t.call.pl.key == 3 && t.call.pl.off == 1048576 && t.call.pl.n == 4194304, "font.data: every field");
    for (const char* b : {"\"key\":3,\"o\":0", "\"key\":3,\"n\":5", "\"o\":0,\"n\":5", "\"key\":3,\"o\":-1,\"n\":5", "\"key\":3,\"o\":0,\"n\":0", "\"key\":3,\"o\":0,\"n\":4194305"}) { t = translate(std::string("{\"t\":\"font.data\",") + b + "}"); CHECK(isCall(t, Op::FontData) && t.call.pl.bad, "font.data marked bad: %s", b); }
    t = T("{\"t\":\"font.close\",\"key\":3}"); CHECK(isCall(t, Op::FontClose) && t.call.pl.key == 3, "font.close");
    CHECK(translate("{\"t\":\"font.close\"}").kind == Translation::kRefused && translate("{\"t\":\"font.close\",\"key\":-1}").kind == Translation::kRefused, "font.close without a key: refused");
    CHECK(isCall(T("{\"t\":\"fit\"}"), Op::Fit), "fit"); }
  // N4: the buffer player (hello caps.player; the same table as BridgeTranslatorTest.player)
  { auto t = T("{\"t\":\"player.open\",\"clip\":7,\"key\":2147483647,\"ch\":2,\"frames\":67108864,\"sr\":768000}");
    CHECK(isCall(t, Op::PlayerOpen) && !t.call.pl.bad && t.call.pl.clip == 7 && t.call.pl.key == 2147483647 && t.call.pl.ch == 2 && t.call.pl.frames == 67108864 && t.call.pl.sr == 768000, "player.open: every field");
    t = T("{\"t\":\"player.open\",\"clip\":0,\"key\":0,\"ch\":1,\"frames\":1,\"sr\":1000}"); CHECK(isCall(t, Op::PlayerOpen) && !t.call.pl.bad, "player.open: the low ends");
    const std::vector<std::pair<std::string, std::string>> open = {{"clip", "1"}, {"key", "5"}, {"ch", "1"}, {"frames", "10"}, {"sr", "48000"}};
    const auto msg = [](const std::string& type, const std::vector<std::pair<std::string, std::string>>& f, const std::string& k, const char* v) {   // the fields, `k` replaced by v (null: left out)
      std::string m = "{\"t\":\"" + type + "\""; for (auto& kv : f) { if (kv.first == k && !v) continue; m += ",\"" + kv.first + "\":" + (kv.first == k ? std::string(v) : kv.second); }
      bool has = false; for (auto& kv : f) has = has || kv.first == k; if (!has && !k.empty() && v) m += ",\"" + k + "\":" + v;   // an optional field
      return m + "}"; };
    const auto bad = [&](const std::string& m, Op op) { auto r = translate(m); CHECK(isCall(r, op) && r.call.pl.bad, "marked bad: %s", m.c_str()); };
    for (auto& b : std::vector<std::pair<const char*, const char*>>{{"clip", "8"}, {"clip", "-1"}, {"clip", "1.5"}, {"key", "-1"}, {"key", "2147483648"}, {"ch", "0"}, {"ch", "3"}, {"frames", "0"}, {"frames", "67108865"}, {"sr", "999"}, {"sr", "768001"}, {"sr", "\"48000\""}}) bad(msg("player.open", open, b.first, b.second), Op::PlayerOpen);
    for (auto& kv : open) bad(msg("player.open", open, kv.first, nullptr), Op::PlayerOpen);
    t = translate(msg("player.open", open, "ch", "3")); CHECK(t.call.pl.clip == 1 && t.call.pl.key == 5, "a bad open keeps what its answer echoes");

    t = T("{\"t\":\"player.data\",\"clip\":3,\"key\":9,\"o\":32768,\"n\":262144}");
    CHECK(isCall(t, Op::PlayerData) && !t.call.pl.bad && t.call.pl.clip == 3 && t.call.pl.key == 9 && t.call.pl.off == 32768 && t.call.pl.n == 262144, "player.data: every field");
    const std::vector<std::pair<std::string, std::string>> data = {{"clip", "1"}, {"key", "5"}, {"o", "0"}, {"n", "16384"}};
    for (auto& b : std::vector<std::pair<const char*, const char*>>{{"clip", "8"}, {"key", "-1"}, {"o", "-16384"}, {"o", "100"}, {"o", "1.5"}, {"n", "0"}, {"n", "262145"}, {"n", "\"4\""}}) bad(msg("player.data", data, b.first, b.second), Op::PlayerData);
    for (auto& kv : data) bad(msg("player.data", data, kv.first, nullptr), Op::PlayerData);

    const std::vector<std::pair<std::string, std::string>> play = {{"voice", "2"}, {"clip", "1"}, {"tag", "4294967295"}, {"from", "10"}, {"to", "100"}, {"pos", "10"}};
    t = translate(msg("player.play", play, "", nullptr));
    CHECK(isCall(t, Op::PlayerPlay) && !t.call.pl.bad && t.call.pl.voice == 2 && t.call.pl.clip == 1 && t.call.pl.tag == 4294967295u && t.call.pl.from == 10 && t.call.pl.to == 100 && t.call.pl.pos == 10 && t.call.pl.rate == 1 && t.call.pl.gain == 1 && t.call.pl.flags == 0 && t.call.at == kNow, "player.play: defaults");
    t = T("{\"t\":\"player.play\",\"voice\":15,\"clip\":7,\"tag\":0,\"from\":0,\"to\":67108864,\"pos\":67108863,\"rate\":256,\"gain\":4,\"flags\":3,\"at\":96000}");
    CHECK(isCall(t, Op::PlayerPlay) && !t.call.pl.bad && t.call.pl.voice == 15 && t.call.pl.pos == 67108863 && t.call.pl.to == 67108864 && t.call.pl.rate == 256 && t.call.pl.gain == 4 && t.call.pl.flags == 3 && t.call.at == 96000, "player.play: every field");
    for (auto& b : std::vector<std::pair<const char*, const char*>>{{"voice", "16"}, {"clip", "8"}, {"tag", "-1"}, {"tag", "4294967296"}, {"from", "-1"}, {"from", "11"}, {"pos", "100"}, {"to", "10"}, {"pos", "10.5"}, {"rate", "0"}, {"rate", "257"}, {"gain", "-0.1"}, {"gain", "4.1"}, {"flags", "\"1\""}}) bad(msg("player.play", play, b.first, b.second), Op::PlayerPlay);
    bad("{\"t\":\"player.play\",\"voice\":2,\"clip\":1,\"tag\":1,\"from\":0,\"to\":9,\"pos\":0,\"flags\":4}", Op::PlayerPlay);
    for (auto& kv : play) bad(msg("player.play", play, kv.first, nullptr), Op::PlayerPlay);

    t = T("{\"t\":\"player.close\",\"clip\":-1}"); CHECK(isCall(t, Op::PlayerClose) && t.call.pl.clip == -1, "player.close: all");
    t = T("{\"t\":\"player.close\",\"clip\":7}"); CHECK(isCall(t, Op::PlayerClose) && t.call.pl.clip == 7, "player.close: one");
    for (const char* b : {"", ",\"clip\":8", ",\"clip\":-2", ",\"clip\":\"1\""}) { const std::string m = std::string("{\"t\":\"player.close\"") + b + "}"; CHECK(translate(m).kind == Translation::kRefused && translate(m).where == "player.close", "refused: %s", m.c_str()); }
    t = T("{\"t\":\"player.stop\",\"voices\":65535}"); CHECK(isCall(t, Op::PlayerStop) && t.call.pl.voices == 65535 && t.call.pl.fade == 0.005 && t.call.at == kNow, "player.stop: defaults");
    t = T("{\"t\":\"player.stop\",\"voices\":0,\"fade\":10,\"at\":7}"); CHECK(isCall(t, Op::PlayerStop) && t.call.pl.fade == 10 && t.call.at == 7, "player.stop: every field");
    for (const char* b : {"", ",\"voices\":65536", ",\"voices\":-1", ",\"voices\":1,\"fade\":11", ",\"voices\":1,\"fade\":-1", ",\"voices\":1,\"fade\":\"0\""}) { const std::string m = std::string("{\"t\":\"player.stop\"") + b + "}"; CHECK(translate(m).kind == Translation::kRefused && translate(m).where == "player.stop", "refused: %s", m.c_str()); } }
  // N1: note.on / note.off with track -1: a note with no track (NOTE-ON-BRIDGE.md "Dry notes")
  { auto t = T("{\"t\":\"note.on\",\"track\":-1,\"pad\":17,\"voice\":0}");
    CHECK(isCall(t, Op::NoteOnDry) && t.call.pad == 17 && t.call.voice == 0 && t.call.v == 48 && t.call.vel == 1 && t.call.n == 128 && t.call.mode == 0 && t.call.from == -1 && t.call.glide == 0 && t.call.release == 0 && t.call.at == kNow && t.call.nx.has == 0, "dry note.on defaults");
    t = T("{\"t\":\"note.on\",\"track\":-1,\"pad\":255,\"voice\":31,\"note\":60.5,\"vel\":0.25,\"pan\":0,\"flags\":14,\"from\":36.5,\"glide\":60,\"release\":600,\"at\":96000,\"col\":99}");
    CHECK(isCall(t, Op::NoteOnDry) && t.call.pad == 255 && t.call.voice == 31 && t.call.v == 60.5 && t.call.vel == 0.25 && t.call.n == 0 && t.call.mode == 14 && t.call.from == 36.5 && t.call.glide == 60 && t.call.release == 600 && t.call.at == 96000, "dry note.on: every field, col ignored");
    t = T("{\"t\":\"note.on\",\"track\":-1,\"pad\":2,\"voice\":3,\"glide\":null,\"release\":null,\"flags\":null,\"from\":-1}"); CHECK(isCall(t, Op::NoteOnDry) && t.call.from == -1 && t.call.glide == 0 && t.call.release == 0 && t.call.mode == 0, "dry note.on: null is absent, from -1 none");
    t = T("{\"t\":\"note.on\",\"track\":-1,\"pad\":2,\"voice\":1,\"flags\":6,\"ofs\":64,\"ofsSec\":0.25,\"durSec\":0.125,\"rel\":0.45,\"st\":{\"mode\":2,\"bpm\":100,\"beats\":2}}");
    CHECK(isCall(t, Op::NoteOnDry) && t.call.nx.has == 15 && t.call.nx.ofs == 64 && t.call.nx.ofsSec == 0.25 && t.call.nx.durSec == 0.125 && t.call.nx.rel == 0.45 && t.call.nx.stMode == 2, "dry note.on with a shape");
    for (const char* bad : {"\"pad\":1", "\"pad\":1,\"voice\":32", "\"pad\":1,\"voice\":-1", "\"pad\":1,\"voice\":1.5", "\"pad\":1,\"voice\":\"1\"", "\"voice\":0", "\"pad\":256,\"voice\":0", "\"pad\":0,\"voice\":0,\"note\":128", "\"pad\":0,\"voice\":0,\"vel\":1.5",
                            "\"pad\":0,\"voice\":0,\"pan\":256", "\"pad\":0,\"voice\":0,\"flags\":32", "\"pad\":0,\"voice\":0,\"flags\":-2", "\"pad\":0,\"voice\":0,\"from\":-0.5", "\"pad\":0,\"voice\":0,\"from\":128",
                            "\"pad\":0,\"voice\":0,\"from\":\"3\"", "\"pad\":0,\"voice\":0,\"glide\":61", "\"pad\":0,\"voice\":0,\"glide\":-1", "\"pad\":0,\"voice\":0,\"release\":601", "\"pad\":0,\"voice\":0,\"release\":-1", "\"pad\":0,\"voice\":0,\"flags\":8,\"ofs\":1", "\"pad\":0,\"voice\":0,\"ofsSec\":1"}) {
      const std::string m = std::string("{\"t\":\"note.on\",\"track\":-1,") + bad + "}"; CHECK(translate(m).kind == Translation::kRefused && translate(m).where == "note.on", "refused: %s", m.c_str()); }
    CHECK(T("{\"t\":\"note.on\",\"track\":-2,\"pad\":1,\"voice\":0}").msg == "note.on: track must be 0..31" && T("{\"t\":\"note.on\",\"track\":32,\"pad\":1}").msg == "note.on: track must be 0..31", "track outside -1..31: the old text");
    CHECK(T("{\"t\":\"note.on\",\"track\":0,\"pad\":1,\"flags\":4}").msg == "note.on: flags must be 0..3 (bit 0 poly, bit 1 reverse)", "a track's flags unchanged");
    t = T("{\"t\":\"note.off\",\"track\":-1,\"voices\":0}"); CHECK(isCall(t, Op::NoteOffDry) && t.call.voices == 0 && !t.call.cut && t.call.at == kNow, "dry note.off defaults");
    t = T("{\"t\":\"note.off\",\"track\":-1,\"voices\":4294967295,\"cut\":true,\"at\":5000,\"cols\":999}"); CHECK(isCall(t, Op::NoteOffDry) && t.call.voices == 4294967295u && t.call.cut && t.call.at == 5000, "dry note.off: every field");
    for (const char* bad : {"", ",\"voices\":-1", ",\"voices\":4294967296", ",\"voices\":1.5", ",\"voices\":\"1\"", ",\"voices\":1,\"cut\":1"}) {
      const std::string m = std::string("{\"t\":\"note.off\",\"track\":-1") + bad + "}"; CHECK(translate(m).kind == Translation::kRefused && translate(m).where == "note.off", "refused: %s", m.c_str()); }
    CHECK(T("{\"t\":\"note.off\",\"track\":-2}").msg == "note.off: track must be 0..31", "note.off track -2: the old text"); }
  CHECK(T("{\"t\":\"put.header\"}").kind == Translation::kIgnored && T("{\"t\":\"zzz\"}").kind == Translation::kIgnored && T("garbage").kind == Translation::kIgnored && T("{\"t\":\"play\" ").kind == Translation::kRefused, "ignored, and not JSON");
  CHECK(engineList(false).size() == 26 && engineList(true).size() == 30, "engine list");
  // n1/spectrum-tap: scope.want {on, hz?, frames?} -> ScopeWant (a replacement state)
  { auto t = T("{\"t\":\"scope.want\",\"on\":true,\"hz\":30,\"frames\":4096}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::ScopeWant && t.call.st == 1 && t.call.hz == 30 && t.call.frames == 4096, "scope.want on");
    t = T("{\"t\":\"scope.want\",\"on\":false}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::ScopeWant && t.call.st == 0 && t.call.hz == 0 && t.call.frames == 0, "scope.want off, defaults 0");
    t = T("{\"t\":\"scope.want\",\"hz\":10}"); CHECK(t.kind == Translation::kRefused, "no `on` refuses");
    t = T("{\"t\":\"scope.want\",\"on\":1}"); CHECK(t.kind == Translation::kRefused, "`on` must be a boolean");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"hz\":31}"); CHECK(t.kind == Translation::kRefused, "hz above 30 refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"hz\":-1}"); CHECK(t.kind == Translation::kRefused, "negative hz refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"frames\":64}"); CHECK(t.kind == Translation::kRefused, "frames below 128 refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"frames\":9000}"); CHECK(t.kind == Translation::kRefused, "frames above 8192 refuses"); }
  // n1/track-analysers: scope.want {tr} -> the same op with scopeTr (the old message keeps scopeTr -1)
  { auto t = T("{\"t\":\"scope.want\",\"on\":true,\"hz\":30,\"frames\":512}"); CHECK(t.kind == Translation::kCall && t.call.scopeTr == -1, "no tr: the master tap");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":\"m\"}"); CHECK(t.kind == Translation::kCall && t.call.scopeTr == -1, "tr \"m\": the master tap");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":3,\"hz\":20,\"frames\":4096}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::ScopeWant && t.call.scopeTr == 3 && t.call.frames == 4096 && t.call.st == 1, "tr 3");
    t = T("{\"t\":\"scope.want\",\"on\":false,\"tr\":31}"); CHECK(t.kind == Translation::kCall && t.call.scopeTr == 31 && t.call.st == 0, "tr 31 off");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":32}"); CHECK(t.kind == Translation::kRefused, "tr 32 refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":-1}"); CHECK(t.kind == Translation::kRefused, "tr -1 refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":1.5}"); CHECK(t.kind == Translation::kRefused, "tr 1.5 refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":\"x\"}"); CHECK(t.kind == Translation::kRefused, "tr \"x\" refuses");
    t = T("{\"t\":\"scope.want\",\"on\":true,\"tr\":2,\"frames\":8192}"); CHECK(t.kind == Translation::kRefused, "a track window above 4096 refuses"); }
  // M4: meters.want with the effect lists (a replacement state), fx.values (an ask), recovery.*
  { auto t = T("{\"t\":\"meters.want\",\"rate\":10}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::MetersWant && t.call.hz == 10, "rate-only meters.want stays MetersWant");
    t = T("{\"t\":\"meters.want\",\"rate\":99,\"fx\":[3,\"m\"],\"dyn\":[5]}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::MetersSet && t.call.hz == 30 && t.call.kinds == 3 && t.call.fxTracks == (((uint64_t)1 << 3) | ((uint64_t)1 << 32) | ((uint64_t)1 << 5)), "lists: union mask, both kinds, master as bit 32, rate clamped");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"fx\":[],\"dyn\":[]}"); CHECK(t.call.op == Op::MetersSet && t.call.kinds == 0 && t.call.fxTracks == 0, "all off is MetersSet(rate, 0, 0)");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"fx\":[40]}"); CHECK(t.kind == Translation::kRefused, "a bad track refuses");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"fx\":\"x\"}"); CHECK(t.kind == Translation::kRefused, "a non-array list refuses");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"chains\":[1,4],\"master\":true,\"fx\":[2]}"); CHECK(t.call.op == Op::MetersSet && t.call.kinds == (1 | 4 | 8) && t.call.chainsTracks == ((1u << 1) | (1u << 4)) && t.call.fxTracks == (1u << 2), "M3 / M2: chains list -> CHLVL with its own mask, master:true -> MASTERM");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"chains\":true,\"master\":false,\"trim\":1}"); CHECK(t.call.op == Op::MetersSet && t.call.kinds == 0 && t.call.chainsTracks == 0, "a boolean chains names no track; master:false is off; trim is ignored");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"notes\":true}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::MetersSet && t.call.kinds == 16 && t.call.fxTracks == 0, "N1: notes:true alone -> MetersSet with kind NOTES (16)");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"fx\":[2],\"master\":true,\"notes\":true}"); CHECK(t.call.op == Op::MetersSet && t.call.kinds == (1 | 8 | 16), "N1: notes ORs into the other kinds");
    t = T("{\"t\":\"meters.want\",\"rate\":5,\"notes\":false}"); CHECK(t.call.op == Op::MetersSet && t.call.kinds == 0, "N1: notes:false is a replacement state with the kind off");
    CHECK(T("{\"t\":\"meters.want\",\"rate\":5,\"notes\":1}").kind == Translation::kRefused && T("{\"t\":\"meters.want\",\"rate\":5,\"notes\":\"x\"}").kind == Translation::kRefused, "N1: notes must be a boolean");
    CHECK(T("{\"t\":\"meters.want\",\"rate\":5,\"chains\":[32]}").kind == Translation::kRefused && T("{\"t\":\"meters.want\",\"rate\":5,\"chains\":[\"m\"]}").kind == Translation::kRefused && T("{\"t\":\"meters.want\",\"rate\":5,\"master\":1}").kind == Translation::kRefused && T("{\"t\":\"meters.want\",\"rate\":5,\"chains\":\"x\"}").kind == Translation::kRefused, "chains 32 / 'm', master not boolean, chains a string: refused"); }
  { auto t = T("{\"t\":\"fx.values\",\"tr\":\"m\",\"slot\":2,\"kind\":\"mod\",\"v\":[0.5,1],\"at\":480,\"id\":7}");
    CHECK(t.kind == Translation::kCall && t.call.op == Op::FxValues && t.call.track == 32 && t.call.slot == 2 && t.call.fxKind == 2 && t.call.vals.size() == 2 && t.call.at == 480 && t.call.id == 7, "fx.values: track, slot, kind, values, at, id");
    for (const char* bad : {"{\"t\":\"fx.values\",\"tr\":0,\"slot\":8,\"kind\":\"pump\",\"v\":[1],\"id\":1}", "{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"x\",\"v\":[1],\"id\":1}", "{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"pump\",\"v\":[],\"id\":1}",
                            "{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"pump\",\"v\":[\"a\"],\"id\":1}", "{\"t\":\"fx.values\",\"tr\":33,\"slot\":0,\"kind\":\"pump\",\"v\":[1],\"id\":1}", "{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"pump\",\"id\":1}"}) {
      auto r = T(bad); CHECK(r.kind == Translation::kRefused && r.replyId == 1, "fx.values refused with the ask's id: %s", bad); }
    std::string many = "{\"t\":\"fx.values\",\"tr\":0,\"slot\":0,\"kind\":\"pump\",\"v\":["; for (int i = 0; i < 513; i++) many += i ? ",0" : "0"; many += "],\"id\":2}"; CHECK(translate(many).kind == Translation::kRefused, "513 values: refused"); }
  CHECK(T("{\"t\":\"recovery.put\",\"project\":\"x\"}").call.op == Op::RecoveryPut && T("{\"t\":\"recovery.put\",\"project\":\"\"}").kind == Translation::kIgnored && T("{\"t\":\"recovery.put\",\"project\":3}").kind == Translation::kIgnored, "recovery.put: a non-empty string only");
  CHECK(T("{\"t\":\"recovery.get\",\"id\":4}").call.op == Op::RecoveryGet && T("{\"t\":\"recovery.drop\",\"id\":5}").call.id == 5, "recovery.get / drop carry the id");
  // ML: fx.hold / fx.telOn / fx.telOff (docs/port/MASTER-LEARN-NATIVE.md)
  { auto t = T("{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"pmaster\",\"kind\":3,\"a\":1}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::FxHold && t.call.track == 32 && t.call.slot == 0 && t.call.kind == "pmaster" && t.call.n == 3 && t.call.vals.size() == 4 && t.call.vals[0] == 1 && t.call.vals[3] == 0, "fx.hold: a missing b..d is 0");
    CHECK(T("{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"pmaster\",\"kind\":4}").kind == Translation::kRefused && T("{\"t\":\"fx.hold\",\"tr\":32,\"slot\":8,\"type\":\"pmaster\",\"kind\":3}").kind == Translation::kRefused && T("{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"tape\",\"kind\":3}").kind == Translation::kRefused && T("{\"t\":\"fx.hold\",\"tr\":32,\"slot\":0,\"type\":\"pmaster\",\"kind\":3,\"a\":\"x\"}").kind == Translation::kRefused, "fx.hold refusals: kind, slot, type, a non-number");
    t = T("{\"t\":\"fx.telOn\",\"tr\":\"m\",\"slot\":2,\"type\":\"pmaster\",\"back\":0,\"mask\":2}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::FxTelOn && t.call.track == 32 && t.call.slot == 2 && t.call.frames == 0 && t.call.kinds == 2, "fx.telOn: back, mask, the master as 'm'");
    t = T("{\"t\":\"fx.telOn\",\"tr\":3,\"slot\":0,\"type\":\"peq\"}"); CHECK(t.call.op == Op::FxTelOn && t.call.frames == 8192 && t.call.kinds == 15, "fx.telOn defaults: back 8192, every feed");
    CHECK(T("{\"t\":\"fx.telOn\",\"tr\":3,\"slot\":0,\"type\":\"peq\",\"back\":40000}").kind == Translation::kRefused && T("{\"t\":\"fx.telOn\",\"tr\":3,\"slot\":0,\"type\":\"peq\",\"mask\":16}").kind == Translation::kRefused, "fx.telOn refusals");
    t = T("{\"t\":\"fx.telOff\",\"tr\":3,\"slot\":1}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::FxTelOff && t.call.track == 3 && t.call.slot == 1, "fx.telOff"); }
  // n1/chains-readouts: chains.tel {on, track?, rate?} (docs/port/CHAINS-TELEMETRY.md)
  { auto t = T("{\"t\":\"chains.tel\",\"on\":true}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::ChainsTel && t.call.n == 1 && t.call.track == -1 && t.call.hz == 0, "chains.tel on: every node, the default rate");
    t = T("{\"t\":\"chains.tel\",\"on\":true,\"track\":3,\"rate\":16}"); CHECK(t.kind == Translation::kCall && t.call.n == 1 && t.call.track == 3 && t.call.hz == 16, "chains.tel track 3 at 16");
    t = T("{\"t\":\"chains.tel\",\"on\":true,\"rate\":99}"); CHECK(t.call.hz == 30, "chains.tel: a rate above 30 is clamped, as meters.want");
    t = T("{\"t\":\"chains.tel\",\"on\":false}"); CHECK(t.kind == Translation::kCall && t.call.op == Op::ChainsTel && t.call.n == 0, "chains.tel off");
    CHECK(T("{\"t\":\"chains.tel\"}").kind == Translation::kRefused && T("{\"t\":\"chains.tel\",\"on\":1}").kind == Translation::kRefused && T("{\"t\":\"chains.tel\",\"on\":true,\"track\":32}").kind == Translation::kRefused
          && T("{\"t\":\"chains.tel\",\"on\":true,\"track\":1.5}").kind == Translation::kRefused && T("{\"t\":\"chains.tel\",\"on\":true,\"track\":\"m\"}").kind == Translation::kRefused && T("{\"t\":\"chains.tel\",\"on\":true,\"rate\":\"x\"}").kind == Translation::kRefused, "chains.tel refusals"); }
  // L-5: a number outside the int range is clamped, never undefined behaviour
  { auto t = T("{\"t\":\"play\",\"mode\":\"song\",\"row\":1e30,\"track\":-1e30,\"at\":1e300}"); CHECK(t.kind == Translation::kCall && t.call.row == INT32_MAX && t.call.track == INT32_MIN && t.call.at == INT64_MAX, "huge numbers clamp");
    t = T("{\"t\":\"mix.set\",\"tr\":1e30,\"k\":\"vol\",\"v\":1}"); CHECK(t.kind == Translation::kRefused, "a track outside the range is refused, not wrapped"); }
  DONE("test_desktop_translator");
}
