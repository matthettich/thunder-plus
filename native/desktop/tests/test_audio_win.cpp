// N4 (Windows only): the miniaudio (WASAPI) device enumerator, capture and output against whatever the machine has. A CI runner usually has NO audio device: every check passes with zero devices.
// It runs the real enumeration call (twice: the second one answers from the detail cache) and the real open path with a missing / malformed device id (the "no device" error path), and, when the
// machine does have a default device, opens and closes it WITHOUT starting it (nothing is played, nothing is recorded). Nothing here must crash or hang.
#include <cstdio>
#include <string>
#include "audio_out.h"
#include "check.h"
#include "rt/json.h"

using namespace tpd;

static void outCb(void*, float*, int, int64_t) {}
static void inCb(void*, const float*, int, int, int64_t) {}

int main() {
  auto en = makeMiniaudioEnumerator();
  CHECK(en != nullptr, "the enumerator exists");
  if (!en) DONE("test_audio_win");
  const auto d1 = en->list(), d2 = en->list();
  std::printf("devices: %d\n", (int)d1.size());
  for (const auto& d : d1) std::printf("  '%s' [%s] in=%d out=%d in:%s out:%s\n", d.name.c_str(), d.backend.c_str(), d.inputs, d.outputs, d.inId.c_str(), d.outId.c_str());
  CHECK(d1.size() == d2.size(), "two scans see the same devices (%d, %d)", (int)d1.size(), (int)d2.size());
  for (const auto& d : d1) CHECK(!d.id.empty() && (d.inputs > 0 || d.outputs > 0) && (d.outId.empty() || d.outId.rfind("out:", 0) == 0) && (d.inId.empty() || d.inId.rfind("in:", 0) == 0), "device '%s' has sane ids and channels", d.name.c_str());
  thunder::JsonDoc doc;
  CHECK(doc.parse(audioDevicesJson(d1)) && doc.root().isArr() && (size_t)doc.root().size() == d1.size(), "the dev.list JSON parses (zero devices is the empty array)");

  // "no device": a malformed id and an id that names nothing. Both must be refused with a message, never crash.
  const char* bad[] = {"out:zz", "in:", "out:00112233445566778899aabbccddeeff", "nonsense"};
  for (const char* b : bad) {
    { auto o = makeMiniaudioOut(); AudioConfig c; c.outId = b; o->configure(c); double sr = 0; std::string err;
      const bool ok = o->open(&outCb, nullptr, &sr, &err);
      CHECK(!ok && !err.empty(), "output '%s' is refused with a message (%s)", b, err.c_str());
      o->close(); CHECK(o->state() == 0, "a closed output reports stopped"); }
    { auto i = makeMiniaudioIn(); AudioInConfig c; c.inId = b; AudioInInfo info; std::string err;
      const bool ok = i->open(c, &inCb, nullptr, &info, &err);
      CHECK(!ok && !err.empty(), "input '%s' is refused with a message (%s)", b, err.c_str());
      i->close(); }
  }

  // the default devices: with none present open fails with a message (fine); with one it opens, never started, and closes twice cleanly
  { auto o = makeMiniaudioOut(); double sr = 0; std::string err; const bool ok = o->open(&outCb, nullptr, &sr, &err);
    std::printf("default output: %s\n", ok ? "opened" : err.c_str());
    CHECK(ok ? sr > 0 : !err.empty(), "default output: rate %.0f / error '%s'", sr, err.c_str());
    if (ok) { CHECK(!o->lost(), "not lost"); std::string e2; CHECK(!o->open(&outCb, nullptr, &sr, &e2) && !e2.empty(), "a second open on one object is refused"); }
    o->close(); o->close(); }
  { auto i = makeMiniaudioIn(); AudioInConfig c; AudioInInfo info; std::string err; const bool ok = i->open(c, &inCb, nullptr, &info, &err);
    std::printf("default input: %s\n", ok ? "opened" : err.c_str());
    CHECK(ok ? info.channels > 0 : !err.empty(), "default input: %d channels / error '%s'", info.channels, err.c_str());
    if (ok) CHECK(!i->lost(), "not lost");
    i->close(); i->close(); }
  DONE("test_audio_win");
}
