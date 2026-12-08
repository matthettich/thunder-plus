// H6: the put store (a port of PutStore in BridgeTranslator.kt): chunks, stereo, errors, stale sweep, replacement, the budget.
#include <cstring>
#include "check.h"
#include "put_store.h"
using tpd::PutStore;
static std::string hdr(int pid, int id, int c, long o, long n, bool last, double sr = 48000, int ch = 1) {
  char b[256]; std::snprintf(b, sizeof b, "{\"t\":\"put.header\",\"pid\":%d,\"id\":%d,\"c\":%d,\"o\":%ld,\"n\":%ld,\"last\":%s,\"sr\":%.0f,\"ch\":%d,\"frames\":%ld}", pid, id, c, o, n, last ? "true" : "false", sr, ch, n); return b;
}
static std::vector<float> ramp(int n, float k) { std::vector<float> v((size_t)n); for (int i = 0; i < n; i++) v[(size_t)i] = k + (float)i; return v; }
int main() {
  { PutStore s;   // mono, two chunks
    auto a = ramp(100, 0), b = ramp(100, 100);
    CHECK(s.header(hdr(1, 5, 0, 0, 200, false)).empty(), "header");
    auto r1 = s.chunk((const uint8_t*)a.data(), 400); CHECK(r1.first.empty() && r1.second == -1, "first chunk: more to come");
    CHECK(s.header(hdr(1, 5, 0, 100, 200, true)).empty(), "header 2");
    auto r2 = s.chunk((const uint8_t*)b.data(), 400); CHECK(r2.first.empty() && r2.second == 5, "last chunk completes id 5: '%s'", r2.first.c_str());
    const PutStore::Buf* bf = s.take(5); CHECK(bf && bf->frames == 200 && bf->ch == 1 && bf->sr == 48000, "buffer shape");
    float f[200]; std::memcpy(f, bf->data[0].data(), 800); CHECK(f[0] == 0 && f[150] == 150 && f[199] == 199, "the floats are in order");
    CHECK(s.held() == 800 && s.inFlight() == 0, "held 800 bytes");
    s.free(5); CHECK(!s.take(5) && s.held() == 0, "free releases");
  }
  { PutStore s;   // stereo
    auto l = ramp(10, 0), r = ramp(10, 50);
    s.header(hdr(2, 7, 0, 0, 10, false, 44100, 2)); auto x = s.chunk((const uint8_t*)l.data(), 40); CHECK(x.second == -1 && x.first.empty(), "left channel");
    s.header(hdr(2, 7, 1, 0, 10, true, 44100, 2)); x = s.chunk((const uint8_t*)r.data(), 40); CHECK(x.second == 7, "right channel completes: '%s'", x.first.c_str());
    const PutStore::Buf* bf = s.take(7); float f; std::memcpy(&f, bf->data[1].data() + 4, 4); CHECK(bf->ch == 2 && f == 51, "stereo data");
  }
  { PutStore s;   // an incomplete transfer is an error, never silence
    auto l = ramp(10, 0);
    s.header(hdr(3, 8, 0, 0, 20, true)); auto x = s.chunk((const uint8_t*)l.data(), 40); CHECK(!x.first.empty() && x.second == -1 && !s.take(8), "incomplete: refused");
    CHECK(s.held() == 0, "its memory is released");
  }
  { PutStore s; auto l = ramp(10, 0);   // errors
    CHECK(s.chunk((const uint8_t*)l.data(), 40).first.find("without a put.header") != std::string::npos, "bytes without a header");
    CHECK(!s.header("{not json").empty(), "bad header JSON");
    s.header(hdr(4, 9, 0, 0, 10, true)); CHECK(!s.chunk((const uint8_t*)l.data(), 39).first.empty(), "not whole floats");
    s.header(hdr(5, 9, 0, 5, 10, true)); CHECK(!s.chunk((const uint8_t*)l.data(), 40).first.empty(), "past the end");
    s.header(hdr(6, 9, 0, 0, 10, true, 0)); CHECK(!s.chunk((const uint8_t*)l.data(), 40).first.empty(), "no sample rate");
    s.header(hdr(7, 9, 0, 0, 10, true, 48000, 3)); CHECK(!s.chunk((const uint8_t*)l.data(), 40).first.empty(), "ch 3");
    CHECK(!s.header(hdr(8, 1, 0, 0, 10, false)).empty() == false, "first header fine");
    CHECK(!s.header(hdr(8, 1, 0, 0, 10, false)).empty(), "a second header before the bytes replaces the first and says so");
  }
  { int64_t now = 0; PutStore s(1 << 20, 30000, [&] { return now; });   // stale sweep and budget
    auto l = ramp(10, 0);
    s.header(hdr(10, 1, 0, 0, 20, false)); s.chunk((const uint8_t*)l.data(), 40); CHECK(s.inFlight() == 1, "in flight");
    now = 31000; CHECK(s.sweep() == 1 && s.inFlight() == 0 && s.held() == 0, "stale transfer released");
    s.header(hdr(11, 2, 0, 0, 20, false)); s.chunk((const uint8_t*)l.data(), 40); CHECK(s.sweep(true) == 1, "force: pads.commit releases all");
    s.header(hdr(12, 3, 0, 0, 300000, false)); CHECK(!s.chunk((const uint8_t*)l.data(), 40).first.empty(), "over the budget");
  }
  { PutStore s; auto l = ramp(4, 0), m = ramp(4, 9);   // same id replaces
    s.header(hdr(20, 4, 0, 0, 4, true)); s.chunk((const uint8_t*)l.data(), 16);
    s.header(hdr(21, 4, 0, 0, 4, true)); s.chunk((const uint8_t*)m.data(), 16);
    float f; std::memcpy(&f, s.take(4)->data[0].data(), 4); CHECK(f == 9 && s.held() == 16, "a new put under the same id replaces the old");
  }
  { PutStore s;   // P3-8: overlapping, repeated and out-of-order chunks: complete only when every float has arrived
    auto a = ramp(60, 0), b = ramp(60, 40), c = ramp(30, 0);   // [0,60) [40,100) and a repeat of [0,30)
    s.header(hdr(30, 6, 0, 0, 100, false)); CHECK(s.chunk((const uint8_t*)a.data(), 240).second == -1, "first range");
    s.header(hdr(30, 6, 0, 0, 100, false)); CHECK(s.chunk((const uint8_t*)c.data(), 120).first.empty(), "a repeated chunk is fine");
    s.header(hdr(30, 6, 0, 40, 100, true)); CHECK(s.chunk((const uint8_t*)b.data(), 240).second == 6, "an overlapping last chunk completes it");
    float f; std::memcpy(&f, s.take(6)->data[0].data() + 99 * 4, 4); CHECK(f == 99 && s.held() == 400, "the data is intact");
  }
  { PutStore s;   // a gap stays a gap even when the last chunk overlaps what came before
    auto a = ramp(30, 0), b = ramp(30, 60);
    s.header(hdr(31, 7, 0, 0, 100, false)); s.chunk((const uint8_t*)a.data(), 120);
    s.header(hdr(31, 7, 0, 70, 100, true)); auto x = s.chunk((const uint8_t*)b.data(), 120); CHECK(!x.first.empty() && x.second == -1 && !s.take(7), "[0,30) + [70,100) is incomplete");
    PutStore s2; auto p = ramp(50, 0), q = ramp(50, 50), r = ramp(10, 45);
    s2.header(hdr(32, 8, 0, 50, 100, false)); s2.chunk((const uint8_t*)q.data(), 200);
    s2.header(hdr(32, 8, 0, 45, 100, false)); s2.chunk((const uint8_t*)r.data(), 40);
    s2.header(hdr(32, 8, 0, 0, 100, true)); CHECK(s2.chunk((const uint8_t*)p.data(), 200).second == 8, "out-of-order ranges that tile [0,100) complete");
  }
  { // NAT-043 / NAT-024: a page-supplied offset must never wrap, write outside the buffer or complete a transfer
    auto rawHdr = [](int pid, const char* o, bool last) { char b[256]; std::snprintf(b, sizeof b, "{\"t\":\"put.header\",\"pid\":%d,\"id\":1,\"c\":0,\"o\":%s,\"n\":4,\"last\":%s,\"sr\":48000,\"ch\":1,\"frames\":4}", pid, o, last ? "true" : "false"); return std::string(b); };
    std::vector<uint8_t> big(4100, 0xAB); auto one = ramp(1, 7);
    const char* bad[] = {"9223372036854774784", "9223372036854775807", "4611686018427387904", "4611686018427387905", "1e30", "-1", "-4", "1.5", "5", "1e400", "-1e400"};
    int pid = 100;
    for (const char* o : bad) {
      PutStore s; s.header(rawHdr(pid++, "0", false)); s.chunk((const uint8_t*)one.data(), 4);   // start the transfer (4 frames, 16 bytes) with a valid chunk
      s.header(rawHdr(pid - 1, o, false)); auto x = s.chunk(big.data(), 4100); CHECK(!x.first.empty() && x.second == -1 && s.inFlight() == 0 && s.held() == 0, "offset %s refused, its memory released", o);
      PutStore t; t.header(rawHdr(pid++, o, true)); auto y = t.chunk((const uint8_t*)one.data(), 4); CHECK(!y.first.empty() && y.second == -1 && !t.take(1) && t.held() == 0, "first chunk with offset %s refused", o);
    }
    { PutStore s; auto a = ramp(4, 0);   // offset + length: 3 + 2 floats runs one past the end; 4 + 0 bytes at exactly the end is fine; 3 + 1 completes
      s.header(rawHdr(200, "0", false)); s.chunk((const uint8_t*)a.data(), 12);
      s.header(rawHdr(200, "3", true)); CHECK(!s.chunk((const uint8_t*)a.data(), 8).first.empty(), "3 + 2 floats past the end");
      PutStore e; e.header(rawHdr(201, "0", false)); e.chunk((const uint8_t*)a.data(), 12);
      e.header(rawHdr(201, "4", false)); CHECK(e.chunk((const uint8_t*)a.data(), 0).first.empty(), "offset exactly at the end with no bytes is not an error");
      e.header(rawHdr(201, "4", false)); CHECK(!e.chunk((const uint8_t*)a.data(), 4).first.empty(), "offset at the end with a float is past the end");
      PutStore f; f.header(rawHdr(202, "0", false)); f.chunk((const uint8_t*)a.data(), 12);
      f.header(rawHdr(202, "3", true)); CHECK(f.chunk((const uint8_t*)a.data(), 4).second == 1, "the largest valid offset (3 + 1 float) completes");
    }
  }
  { // NAT-019 / NAT-023 (F4): a header number that is not a whole number in range is refused before any cast, and a refused header arms nothing.
    const char* fields[] = {"pid", "id", "c", "n", "ch", "frames"};
    auto mk = [](const char* field, const char* val) {
      std::string o = "{\"t\":\"put.header\",\"pid\":1,\"id\":1,\"c\":0,\"o\":0,\"n\":4,\"last\":true,\"sr\":48000,\"ch\":1,\"frames\":4}";
      const std::string key = std::string("\"") + field + "\":";
      size_t p = o.find(key) + key.size(), e = o.find_first_of(",}", p);
      return o.substr(0, p) + val + o.substr(e);
    };
    std::vector<float> one = ramp(4, 0);
    for (const char* f : fields) {
      const bool isInt = std::strcmp(f, "n") != 0 && std::strcmp(f, "frames") != 0;
      std::vector<const char*> vals = {"1e30", "-1e30", "1.5"};
      if (isInt) vals.push_back("3000000000");
      for (const char* v : vals) {
        PutStore s;
        std::string err = s.header(mk(f, v));
        CHECK(!err.empty() && err.find(f) != std::string::npos, "%s=%s refused: '%s'", f, v, err.c_str());
        auto x = s.chunk((const uint8_t*)one.data(), 16);
        CHECK(x.first == "an ArrayBuffer without a put.header" && x.second == -1 && s.inFlight() == 0 && s.held() == 0, "%s=%s arms nothing", f, v);
      }
    }
    { PutStore s;   // NAT-023: a valid header, then a malformed one, then bytes: the bytes are refused
      CHECK(s.header(mk("pid", "1")).empty(), "valid header");
      CHECK(!s.header("{").empty(), "malformed header refused");
      auto x = s.chunk((const uint8_t*)one.data(), 16);
      CHECK(x.first == "an ArrayBuffer without a put.header" && s.inFlight() == 0 && s.held() == 0, "the earlier header was disarmed");
      CHECK(s.header(mk("pid", "1")).empty(), "valid header again");
      CHECK(!s.header("[1]").empty(), "non-object header refused");
      CHECK(s.chunk((const uint8_t*)one.data(), 16).first == "an ArrayBuffer without a put.header", "disarmed by a non-object header too");
      CHECK(s.header(mk("pid", "1")).empty(), "valid header");
      CHECK(!s.header(mk("id", "1e30")).empty(), "bad number refused");
      CHECK(s.chunk((const uint8_t*)one.data(), 16).first == "an ArrayBuffer without a put.header", "disarmed by a bad number too");
    }
    { PutStore s;   // an ordinary transfer still completes
      CHECK(s.header(mk("pid", "1")).empty(), "ordinary header");
      auto x = s.chunk((const uint8_t*)one.data(), 16);
      CHECK(x.first.empty() && x.second == 1 && s.take(1) && s.take(1)->frames == 4, "ordinary transfer completes");
    }
  }
  DONE("test_desktop_put_store");
}
