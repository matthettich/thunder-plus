// H7: the audio device model (audio_devices.h): merging, the dev.list JSON, dev.open validation, the output / input choice with the fall-back, the saved settings.
#include <filesystem>
#include "audio_devices.h"
#include "audio_out.h"
#include "check.h"
#include "rt/json.h"

using namespace tpd;
static AudioEndpoint ep(bool in, const char* raw, const char* name, int ch, std::vector<int> rates, bool def = false) { AudioEndpoint e; e.input = in; e.raw = raw; e.name = name; e.backend = "Core Audio"; e.channels = ch; e.rates = rates; e.isDefault = def; return e; }

int main() {
  // merge: the same name AND raw id becomes one record; different raw ids stay apart; 0 channels = 2
  auto devs = mergeAudioEndpoints({ep(false, "aa", "MacBook Speakers", 2, {44100, 48000}, true), ep(false, "bb", "500R8", 2, {44100, 48000, 96000}), ep(true, "bb", "500R8", 28, {48000, 96000}), ep(true, "cc", "MacBook Mic", 0, {48000}, true),
                                    ep(true, "dd", "Same name", 2, {48000}), ep(false, "ee", "Same name", 2, {48000})});
  CHECK(devs.size() == 5, "five records: %zu", devs.size());
  CHECK(devs[0].name == "MacBook Speakers" && devs[0].outId == "out:aa" && devs[0].inId.empty() && devs[0].isDefaultOut && devs[0].outputs == 2 && devs[0].id == "out:aa", "speakers: out only");
  CHECK(devs[1].name == "500R8" && devs[1].outId == "out:bb" && devs[1].inId == "in:bb" && devs[1].inputs == 28 && devs[1].outputs == 2 && devs[1].id == "in:bb", "the interface is ONE record, 28 inputs");
  CHECK((devs[1].rates == std::vector<int>{44100, 48000, 96000}), "rates merged, sorted, unique");
  CHECK(devs[2].inputs == 2 && devs[2].isDefaultIn, "an unknown channel count is 2, the default input is marked");
  CHECK(devs[3].inId == "in:dd" && devs[4].outId == "out:ee" && devs[3].outId.empty(), "same name, different raw id: two records");

  thunder::JsonDoc d;
  CHECK(d.parse(audioDevicesJson(devs)) && d.root().isArr() && d.root().size() == 5, "the list is a JSON array");
  { auto r = d.root().at(1); CHECK(r.str("inId") == "in:bb" && r.num("ins") == 28 && r.num("outs") == 2 && r.num("inputs") == 28 && r.arr("rates").size() == 3, "record fields");
    auto s0 = d.root().at(0); CHECK(s0.get("inId").isNull() && s0.boolean("isDefaultOut"), "no capture side is null"); }

  std::string e; DevOpenRequest r;
  CHECK(validateDevOpen(r, &e), "the defaults are valid");
  r.sr = 48000; r.buf = 128; CHECK(validateDevOpen(r, &e), "48000 / 128 is valid");
  r.sr = 7; CHECK(!validateDevOpen(r, &e) && e.find("sr") != std::string::npos, "a bad rate is refused, not clamped");
  r.sr = 0; r.buf = 99999; CHECK(!validateDevOpen(r, &e), "a bad buffer is refused");
  r.buf = 0; r.out = std::string(600, 'x'); CHECK(!validateDevOpen(r, &e), "a long id is refused");

  auto c = chooseOutput(devs, "");
  CHECK(c.id.empty() && !c.fellBack && c.name == "MacBook Speakers", "the default output: id empty, named");
  c = chooseOutput(devs, "out:bb"); CHECK(c.id == "out:bb" && !c.fellBack && c.name == "500R8", "a listed output");
  c = chooseOutput(devs, "out:zz"); CHECK(c.id.empty() && c.fellBack && c.name == "MacBook Speakers", "an unlisted output falls back to the default and says so");
  c = chooseOutput(devs, "out:cc"); CHECK(c.fellBack, "an input-only device is not an output");
  c = chooseInput(devs, "in:bb"); CHECK(c.id == "in:bb" && !c.fellBack, "a listed input");
  c = chooseInput(devs, "in:gone"); CHECK(c.id.empty() && c.fellBack, "a gone input: no input, reported");
  c = chooseInput(devs, ""); CHECK(c.id.empty() && !c.fellBack, "no input wanted");

  // N4: exclusive mode. The list says per device whether it is possible (the backend's endpoints), the open falls back to shared with a reason.
  { std::vector<AudioEndpoint> eps; AudioEndpoint o; o.raw = "aa"; o.name = "Speakers"; o.backend = "wasapi"; o.channels = 2; o.canExclusive = true; AudioEndpoint i = o; i.input = true;
    eps.push_back(o); eps.push_back(i); AudioEndpoint m; m.raw = "bb"; m.name = "Mac"; m.backend = "coreaudio"; m.channels = 2; eps.push_back(m);
    auto d = mergeAudioEndpoints(eps); const std::string js = audioDevicesJson(d);
    CHECK(d.size() == 2 && d[0].exclusive && !d[1].exclusive && js.find("\"exclusive\":true") != std::string::npos && js.find("\"exclusive\":false") != std::string::npos, "N4 dev.list: exclusive per device (wasapi true, coreaudio false)");
    thunder::JsonDoc jd; CHECK(jd.parse(js) && jd.root().size() == 2, "N4 the device list is still valid JSON"); }
  { std::vector<bool> tries;
    auto run = [&](bool want, bool sup, bool excOk, bool shOk) { tries.clear(); return openMaybeExclusive(want, sup, "no exclusive on this platform", [&](bool ex, std::string* e) { tries.push_back(ex); const bool ok = ex ? excOk : shOk; if (!ok && e) *e = ex ? "busy" : "gone"; return ok; }); };
    auto r = run(false, true, true, true); CHECK(r.ok && !r.exclusive && !r.fellBack && r.why.empty() && tries == std::vector<bool>{false}, "N4 not asked: one shared attempt, nothing to report");
    r = run(true, true, true, true); CHECK(r.ok && r.exclusive && !r.fellBack && tries == std::vector<bool>{true}, "N4 asked and granted: exclusive");
    r = run(true, true, false, true); CHECK(r.ok && !r.exclusive && r.fellBack && r.why.find("busy") != std::string::npos && tries == std::vector<bool>({true, false}), "N4 exclusive refused: shared opens, the reason is kept: %s", r.why.c_str());
    r = run(true, false, true, true); CHECK(r.ok && !r.exclusive && r.fellBack && r.why == "no exclusive on this platform" && tries == std::vector<bool>{false}, "N4 not supported (Mac): one shared attempt, the reason says why");
    r = run(true, true, false, false); CHECK(!r.ok && r.err.find("busy") != std::string::npos && r.err.find("gone") != std::string::npos, "N4 both fail: the error has both reasons: %s", r.err.c_str()); }
  namespace fs = std::filesystem;
  const std::string dir = (fs::temp_directory_path() / "tpd-audio-settings-test").string();
  fs::remove_all(dir);
  AudioSettingsStore st(dir);
  CHECK(st.load() == AudioSettings(), "no file: defaults");
  AudioSettings a; a.out = "out:bb"; a.in = "in:bb"; a.sr = 96000; a.buf = 128;
  CHECK(st.save(a) && st.load() == a && !st.load().exclusive, "saved and read back");
  a.exclusive = true; CHECK(st.save(a) && st.load() == a && st.load().exclusive, "N4 exclusive is saved and read back"); a.exclusive = false; st.save(a);
  { FILE* f = std::fopen((dir + "/audio.json").c_str(), "wb"); std::fputs("{\"out\":\"out:x\"}", f); std::fclose(f); CHECK(!st.load().exclusive, "N4 an audio.json from before N4: exclusive false"); }
  st.save(a);
  { FILE* f = std::fopen((dir + "/audio.json").c_str(), "wb"); std::fputs("{\"out\":\"out:x\",\"sr\":7,\"buf\":3}", f); std::fclose(f); }
  { AudioSettings b = st.load(); CHECK(b.out == "out:x" && b.sr == 0 && b.buf == 0, "a bad rate / buffer in the file is dropped, the id kept"); }
  { FILE* f = std::fopen((dir + "/audio.json").c_str(), "wb"); std::fputs("not json", f); std::fclose(f); CHECK(st.load() == AudioSettings(), "a damaged file: defaults"); }
  CHECK(!AudioSettingsStore("").save(a) && AudioSettingsStore("").load() == AudioSettings(), "no folder: nothing is kept");
  fs::remove_all(dir);
  auto ne = makeNullEnumerator()->list(); CHECK(ne.size() == 1 && ne[0].isDefaultOut && ne[0].inputs == 2, "the null enumerator");
  // the device-detail cache: an entry not seen for 10 consecutive scans is evicted; a seen one stays; a re-plugged one is asked for again
  { DeviceDetailCache c(10); DeviceDetail d; d.channels = 28;
    c.beginScan(); c.put("oA", d); c.put("iA", d); c.put("oB", d); c.endScan();
    CHECK(c.size() == 3, "three devices cached");
    for (int s = 0; s < 9; s++) { c.beginScan(); CHECK(c.find("oA") && c.find("iA"), "A seen"); c.endScan(); }   // B unseen for 9 scans
    CHECK(c.size() == 3, "an entry unseen for 9 scans stays");
    c.beginScan(); CHECK(c.find("oA") != nullptr, "A seen"); c.endScan();   // B unseen for 10
    CHECK(c.size() == 2 && c.find("oB") == nullptr, "an entry unseen for 10 scans is evicted: %zu", c.size());
    for (int s = 0; s < 40; s++) { c.beginScan(); c.put("tmp" + std::to_string(s), d); c.endScan(); }   // a stream of one-off devices stays bounded
    CHECK(c.size() <= 11, "the cache is bounded: %zu", c.size());
    CHECK(c.find("oA") == nullptr && c.find("iA") == nullptr, "A, no longer seen, is gone too"); }

  // one open per output object: the second is refused with a reason and the first keeps running; after close it opens again
  { auto o = makeNullAudioOut(48000, 128); double sr = 0; std::string er; static std::atomic<int> calls{0};
    auto cb = [](void*, float*, int, int64_t) { calls++; };
    CHECK(o->open(cb, nullptr, &sr, &er) && sr == 48000, "first open");
    CHECK(o->start(&er) && o->state() == 3, "started");
    double sr2 = 0; er.clear();
    CHECK(!o->open(cb, nullptr, &sr2, &er) && !er.empty() && sr2 == 0, "a second open while open is refused, with a reason");
    CHECK(o->state() == 3, "the first output is still running");
    o->close();
    CHECK(o->open(cb, nullptr, &sr2, &er) && sr2 == 48000, "after close it opens again"); o->close(); }
  DONE("audio_devices");
}
