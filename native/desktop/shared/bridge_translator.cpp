// RULE: a new bridge message is added to both shells (this file and android/.../BridgeTranslator.kt) or marked in the message-support table, docs/port/CORE-BRIDGE.md section 9.
#include "bridge_translator.h"
#include "render_job.h"   // n1/native-render: renderSpecFromJson

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>

#include "rt/json.h"
#include "text_util.h"

namespace tpd {

using thunder::Json;

namespace {

const std::map<std::string, int>& mixKeys() { static const std::map<std::string, int> m = {{"vol", 0}, {"trim", 1}, {"pan", 2}, {"mute", 3}, {"solo", 4}, {"out", 6}}; return m; }

const std::map<std::string, std::string>& unsupported() {
  static const std::map<std::string, std::string> m = {
    {"song.patch", "the live host takes the whole song: send song.load"}, {"kit.patch", "the live host takes the whole kit: send kit.load"},
    {"link.set", "Link is not on the live host"}};   // (render.start / render.cancel: n1/native-render, below)
  return m;
}

// a double to an integer without undefined behaviour (NaN -> 0, out of range -> the nearest limit)
int64_t toI64(double d) { if (!(d == d)) return 0; if (d >= 9.2e18) return INT64_MAX; if (d <= -9.2e18) return INT64_MIN; return (int64_t)d; }
int toInt(double d) { if (!(d == d)) return 0; if (d >= 2147483647.0) return INT32_MAX; if (d <= -2147483648.0) return INT32_MIN; return (int)d; }
int64_t atOf(Json j) { Json a = j.get("at"); return a.isNum() ? toI64(a.asNum()) : kNow; }
int ival(Json j, const char* k, int def) { Json v = j.get(k); return v.isNum() ? toInt(v.asNum()) : def; }
bool has(Json j, const char* k) { Json v = j.get(k); return !v.missing() && !v.isNull(); }
// a number under the first of `keys` that is one
bool numOf(Json j, double* out, const char* a, const char* b = nullptr) {
  for (const char* k : {a, b}) { if (!k) continue; Json v = j.get(k); if (v.isNum() && !std::isnan(v.asNum())) { *out = v.asNum(); return true; } }
  return false;
}
// the page's track: 0..32 or "m" (the master, 32)
bool trackOf(Json v, int* out) {
  if (v.isNum()) { const int t = toInt(v.asNum()); if (t < 0 || t > 32) return false; *out = t; return true; }
  if (v.isStr() && v.asStr() == "m") { *out = 32; return true; }
  return false;
}
Translation refused(const std::string& where, const std::string& msg, int id) { Translation t; t.kind = Translation::kRefused; t.where = where; t.msg = msg; t.replyId = id; return t; }
Translation callOf(Call c) { Translation t; t.kind = Translation::kCall; t.call = std::move(c); return t; }
std::string text(Json v) { return thunder::json_write(v); }

}  // namespace

std::string typeOf(const std::string& raw) {
  const std::string head = raw.substr(0, 256);
  size_t p = 0;
  while ((p = head.find("\"t\"", p)) != std::string::npos) {
    size_t i = p + 3;
    while (i < head.size() && (head[i] == ' ' || head[i] == '\t' || head[i] == '\n' || head[i] == '\r')) i++;
    if (i < head.size() && head[i] == ':') {
      i++;
      while (i < head.size() && (head[i] == ' ' || head[i] == '\t' || head[i] == '\n' || head[i] == '\r')) i++;
      if (i < head.size() && head[i] == '"') { const size_t e = head.find('"', i + 1); if (e != std::string::npos) return head.substr(i + 1, e - i - 1); }
    }
    p += 3;
  }
  return "";
}

static bool tailNumber(const std::string& raw, const char* key, double* out) {
  const std::string tail = raw.size() > 200 ? raw.substr(raw.size() - 200) : raw;
  const std::string k = std::string("\"") + key + "\"";
  size_t at = std::string::npos, p = 0;
  while ((p = tail.find(k, p)) != std::string::npos) {
    size_t i = p + k.size();
    while (i < tail.size() && tail[i] == ' ') i++;
    if (i < tail.size() && tail[i] == ':') {
      i++; while (i < tail.size() && tail[i] == ' ') i++;
      const char* s = tail.c_str() + i; char* e = nullptr; const double v = std::strtod(s, &e);
      if (e != s) { at = i; *out = v; }
    }
    p += k.size();
  }
  return at != std::string::npos;
}
// NAT-019: strtod also reads inf / nan / 1e30: range-checked before the cast
int idOfTail(const std::string& raw) { double v; int64_t i; return tailNumber(raw, "id", &v) && safeInt(v, &i) && i >= 0 && i <= INT32_MAX ? (int)i : -1; }
int64_t revOfTail(const std::string& raw) { double v; int64_t i; return tailNumber(raw, "rev", &v) && safeInt(v, &i) ? i : 0; }

std::vector<std::string> engineList(bool hasLxr) {
  std::vector<std::string> v = {"layers", "tone", "modal", "swarm", "drift", "piano", "ep", "organ", "breath", "strings", "fmdrum", "wind", "phase", "partials", "skin", "chip", "table", "vector",
                                "scanned", "resynth", "bytebeat", "acid", "mach", "blip", "bass", "vox"};
  if (hasLxr) for (const char* s : {"lxdrum", "lxsnare", "lxcym", "lxhat"}) v.push_back(s);
  return v;
}

Translation translate(const std::string& raw) {
  const std::string t = typeOf(raw);
  Translation ign; ign.kind = Translation::kIgnored; ign.type = t;
  if (t.empty()) return ign;
  if (t == "song.load") { Call c; c.op = Op::SongLoad; c.raw = raw; return callOf(std::move(c)); }
  if (t == "kit.load") { Call c; c.op = Op::KitLoad; c.raw = raw; return callOf(std::move(c)); }
  if (t == "pad.set") { Call c; c.op = Op::PadSet; c.raw = raw; return callOf(std::move(c)); }   // {slot, voice, rev}: one pad's voice; passed whole like kit.load (the voice is a big object; the shell cuts it out)
  thunder::JsonDoc doc;
  if (!doc.parse(raw) || !doc.root().isObj()) return refused(t, "the message is not JSON", -1);
  const Json j = doc.root();
  // buf.use / buf.free carry the BUFFER's id in `id` and are sends: a refusal is an err event, never a reply (a reply with the buffer id could settle an unrelated ask; CORE-BRIDGE 9.4 item 3)
  const int id = (t == "buf.use" || t == "buf.free") ? -1 : ival(j, "id", -1);
  auto un = unsupported().find(t);
  if (un != unsupported().end()) return refused(t, un->second, id);
  auto refuse = [&](const std::string& m) { return refused(t, m, id); };
  Call c;
  if (t == "hello") { c.op = Op::Hello; c.id = id; c.live = j.boolean("live", false); return callOf(std::move(c)); }
  if (t == "play") {
    c.op = Op::Play;
    Json m = j.get("mode");
    if (m.isNum()) c.mode = toInt(m.asNum());
    else if (m.isStr()) { auto s = m.asStr(); if (s == "sect") c.mode = 1; else if (s == "phrase") c.mode = 2; else if (s == "song") c.mode = 0; else return refuse("unknown play mode " + std::string(s)); }
    else if (m.missing() || m.isNull()) c.mode = 0;
    else return refuse("unknown play mode");
    if (c.mode < 0 || c.mode > 2) return refuse("play mode out of range");
    Json loop = j.obj("loop");
    Json only = j.arr("only");
    if (!only.missing()) { c.hasOnly = 1; for (size_t i = 0; i < only.size(); i++) { Json e = only.at(i); const int tr = e.isNum() ? toInt(e.asNum()) : -1; if (tr >= 0 && tr <= 31) c.onlyBits |= (uint64_t)1 << tr; } }
    c.pdc = ival(j, "pdc", 1);
    if (c.pdc < 0 || c.pdc > 2) return refuse("pdc must be 0, 1 or 2");
    c.row = ival(j, "row", 0); c.track = ival(j, "track", 0); c.sect = ival(j, "sect", -1); c.phrase = ival(j, "phrase", -1);
    if (!loop.missing()) { c.hasLoop = 1; c.y0 = ival(loop, "y0", 0); c.y1 = ival(loop, "y1", 0); }
    c.at = atOf(j);
    if (has(j, "seed")) { c.hasSeed = 1; c.seed = (int)toI64(j.num("seed", 0)); }
    c.countIn = ival(j, "ci", 0);   // REC-NATIVE: the COUNT-IN in beats (live.h play_opts.count_in)
    if (c.countIn < 0 || c.countIn > 8) return refuse("ci (count-in beats) must be 0..8");
    return callOf(std::move(c));
  }
  if (t == "clock.follow") { c.op = Op::ClockFollow; Json on = j.get("on"); c.st = (on.isBool() && on.asBool()) ? 1 : 0; return callOf(std::move(c)); }   // n1/clock-follow: only the page that lets the native engine play the song sends it
  if (t == "link.follow") { c.op = Op::LinkFollow; Json on = j.get("on"); c.st = (on.isBool() && on.asBool()) ? 1 : 0; return callOf(std::move(c)); }   // n1/link-engine: Ableton Link drives the native engine (live.h section 13); only a page that lets the native engine play a song with Link on sends it
  if (t == "note.on") {   // n1/note-on-bridge (docs/port/NOTE-ON-BRIDGE.md): {track 0..31, pad 0..255, note? 0..127 (48), vel? 0..1 (1), pan? -1 | 0..255 (-1 = centre), col? -1 | 0..7 (-1), flags? 0..3 (0: bit0 poly, bit1 reverse), at?}
    // N1: track -1 = a DRY note ("Dry notes: `track` -1"): voice 0..31 required, flags only 1 (N3 poly) / 2 / 4 / 8, from? -1 | 0..127, glide? 0..60, release? 0..600; col is ignored
    c.op = Op::NoteOn;
    if (!j.get("track").isNum() || !j.get("pad").isNum()) return refuse("note.on needs track and pad");
    c.track = ival(j, "track", -2); c.pad = ival(j, "pad", -1);
    if (c.track < -1 || c.track > 31) return refuse("note.on: track must be 0..31");
    const bool dry = c.track == -1;
    if (dry) c.op = Op::NoteOnDry;
    if (c.pad < 0 || c.pad > 255) return refuse("note.on: pad must be 0..255");
    double nt = 48, vl = 1; numOf(j, &nt, "note"); numOf(j, &vl, "vel");
    if (!(nt >= 0 && nt <= 127)) return refuse("note.on: note must be 0..127");
    if (!(vl >= 0 && vl <= 1)) return refuse("note.on: vel must be 0..1");
    c.v = nt; c.vel = vl;
    c.n = ival(j, "pan", -1); if (c.n < -1 || c.n > 255) return refuse("note.on: pan must be -1 (centre) or 0..255"); if (c.n < 0) c.n = 128;
    if (!dry) {
      c.index = ival(j, "col", -1); if (c.index < -1 || c.index > 7) return refuse("note.on: col must be -1 (none) or 0..7");
      c.mode = ival(j, "flags", 0); if (c.mode < 0 || c.mode > 3) return refuse("note.on: flags must be 0..3 (bit 0 poly, bit 1 reverse)");
    } else {
      Json vc = j.get("voice"); const double d = vc.isNum() ? vc.asNum() : -1;
      if (!(d >= 0 && d <= 31) || d != (double)(int)d) return refuse("note.on: voice must be 0..31");
      c.voice = (int)d;
      c.mode = ival(j, "flags", 0); if (c.mode < 0 || (c.mode & ~31) != 0) return refuse("note.on: flags of a dry note must be a sum of 1 (poly), 2 (reverse), 4 (no limiter), 8 (tie) and 16 (the pad's SoundFont)");
      // absent or null: the default; anything else must be a number in the range
      const auto opt = [&](const char* k, double lo, double hi, double* out) { if (!has(j, k)) return true; Json v = j.get(k); if (!v.isNum()) return false; const double x = v.asNum(); if (!(x >= lo && x <= hi)) return false; *out = x; return true; };
      if (!opt("from", -1, 127, &c.from) || (c.from < 0 && c.from != -1)) return refuse("note.on: from must be -1 (none) or 0..127");
      if (!opt("glide", 0, 60, &c.glide)) return refuse("note.on: glide must be 0..60 seconds");
      if (!opt("release", 0, 600, &c.release)) return refuse("note.on: release must be 0..600 seconds");
    }
    // n1/note-on-chop (NOTE-ON-BRIDGE.md "The shape"): ofs?, ofsSec? + durSec?, rel?, st? -> thunder_live_note_on_x. Absent (or null): none of it, the note is the plain note.on above.
    {
      Call::NoteX& x = c.nx;
      const auto num = [&](Json o, const char* k, double lo, double hi, bool openLo, double* out) { Json v = o.get(k); if (!v.isNum()) return false; const double d = v.asNum(); if (!std::isfinite(d) || d < lo || d > hi || (openLo && !(d > lo))) return false; *out = d; return true; };
      const auto whole = [&](Json o, const char* k, int lo, int hi, int def, int* out) { Json v = o.get(k); if (v.missing() || v.isNull()) { *out = def; return true; } if (!v.isNum()) return false; const double d = v.asNum(); if (!(d >= lo && d <= hi) || d != (double)(int)d) return false; *out = (int)d; return true; };
      if (has(j, "ofs")) { if (!num(j, "ofs", 0, 255, false, &x.ofs)) return refuse("note.on: ofs must be 0..255"); x.has |= 1u; }
      if (has(j, "ofsSec") || has(j, "durSec")) {
        if (!num(j, "ofsSec", 0, 1e6, false, &x.ofsSec) || !num(j, "durSec", 0, 1e6, true, &x.durSec)) return refuse("note.on: ofsSec must be 0..1e6 and durSec above 0 up to 1e6 (both or neither)");
        x.has |= 2u;
      }
      if (has(j, "rel")) { if (!num(j, "rel", 0, 1e6, true, &x.rel)) return refuse("note.on: rel must be above 0 up to 1e6 seconds"); x.has |= 8u; }
      if (has(j, "st")) {
        Json st = j.get("st");
        if (!(x.has & 2u)) return refuse("note.on: st needs ofsSec and durSec");
        if (!whole(st, "mode", 2, 3, -1, &x.stMode) || x.stMode < 0) return refuse("note.on: st.mode must be 2 or 3");
        if (!num(st, "bpm", 0, 1e4, true, &x.stBpm) || !num(st, "beats", 0, 1e6, true, &x.stBeats)) return refuse("note.on: st.bpm must be above 0 up to 1e4 and st.beats above 0 up to 1e6");
        if (!whole(st, "grain", 0, 255, 1, &x.stGrain) || !whole(st, "sx", 0, 1, 0, &x.stSx)) return refuse("note.on: st.grain must be 0..255 and st.sx 0 or 1");
        if (x.stSx == 1) {
          if (!num(st, "gs", 0, 1e3, false, &x.stGs) || !whole(st, "rp", 0, 255, 0, &x.stRp) || !whole(st, "x", 0, 255, 0, &x.stX) || !whole(st, "pt", -128, 127, 0, &x.stPt)) return refuse("note.on: st.gs must be 0..1000, st.rp and st.x 0..255, st.pt -128..127");
        }
        x.has |= 4u;
      }
    }
    if (dry && (c.mode & 8) && c.nx.has) return refuse("note.on: a tie (flags 8) takes no shape");
    c.at = atOf(j);
    return callOf(std::move(c));
  }
  if (t == "note.off") {   // N1: track -1 = dry voices (below); else {track 0..31, cols? 0..255 (a mask, bit n = column n; 0 or absent = every voice of the track), at?}
    c.op = Op::NoteOff;
    if (!j.get("track").isNum()) return refuse("note.off needs track");
    c.track = ival(j, "track", -2); if (c.track < -1 || c.track > 31) return refuse("note.off: track must be 0..31");
    if (c.track == -1) {   // N1: {track -1, voices: mask 0..4294967295, cut?, at?}
      c.op = Op::NoteOffDry;
      Json vs = j.get("voices"); const double d = vs.isNum() ? vs.asNum() : -1;
      if (!(d >= 0 && d <= 4294967295.0) || d != (double)(uint64_t)d) return refuse("note.off: voices must be a mask 0..4294967295");
      c.voices = (uint32_t)d;
      if (has(j, "cut")) { Json cu = j.get("cut"); if (!cu.isBool()) return refuse("note.off: cut must be a boolean"); c.cut = cu.asBool(); }
      c.at = atOf(j);
      return callOf(std::move(c));
    }
    c.n = ival(j, "cols", 0); if (c.n < 0 || c.n > 255) return refuse("note.off: cols must be a mask 0..255");
    c.at = atOf(j);
    return callOf(std::move(c));
  }
  if (t == "dry.live") {   // N3: {pad 0..255, voice?: the pad's voice as in a kit, waves?: the kit's waves patch, bpm? 10..999 (120)}; voice absent or null: clear the pad's engine (pad -1: all)
    c.op = Op::DryLive;
    Json v = j.get("voice"), w = j.get("waves"), p = j.get("pad");
    if (!v.isObj() && !v.missing() && !v.isNull()) return refuse("dry.live: voice must be an object");
    const double pd = p.isNum() ? p.asNum() : -2;
    if (!(pd >= -1 && pd <= 255) || pd != (double)(int)pd) return refuse("dry.live: pad must be 0..255 (-1 with no voice: all)");
    c.pad = (int)pd;
    if (c.pad < 0 && v.isObj()) return refuse("dry.live: pad must be 0..255 (-1 with no voice: all)");
    if (!w.isObj() && !w.missing() && !w.isNull()) return refuse("dry.live: waves must be an object");
    if (has(j, "bpm")) { Json b = j.get("bpm"); const double x = b.isNum() ? b.asNum() : -1; if (!(x >= 10 && x <= 999)) return refuse("dry.live: bpm must be 10..999"); c.bpm = x; }
    if (v.isObj()) { c.raw = text(v); if (w.isObj()) c.raw2 = text(w); }
    return callOf(std::move(c));
  }
  if (t.compare(0, 7, "player.") == 0) {   // N4: the buffer player. Open / data / play are ALWAYS answered, so a bad field makes a call marked `bad`; close / stop are refused like any send
    Call::Player& p = c.pl;
    const auto whole = [&](const char* k, double lo, double hi, int64_t* out) { Json v = j.get(k); if (!v.isNum()) return false; const double d = v.asNum(); if (!(d >= lo && d <= hi) || d != std::floor(d)) return false; *out = (int64_t)d; return true; };
    const auto echo = [&](const char* k, int64_t def) { Json v = j.get(k); return v.isNum() ? toI64(v.asNum()) : def; };   // for the answer of a bad message
    const auto opt = [&](const char* k, double lo, double hi, double* out) { if (!has(j, k)) return true; Json v = j.get(k); if (!v.isNum()) return false; const double d = v.asNum(); if (!(d >= lo && d <= hi)) return false; *out = d; return true; };
    constexpr double kFrames = 67108864.0, kKey = 2147483647.0, kU32 = 4294967295.0;
    int64_t x = 0;
    if (t == "player.open") {
      c.op = Op::PlayerOpen; p.clip = (int)echo("clip", -1); p.key = echo("key", -1);
      p.bad = !whole("clip", 0, 7, &x) || !whole("key", 0, kKey, &x) || !whole("frames", 1, kFrames, &p.frames) || !opt("sr", 1000, 768000, &p.sr) || !has(j, "sr");
      if (whole("ch", 1, 2, &x)) p.ch = (int)x; else p.bad = true;
      return callOf(std::move(c));
    }
    if (t == "player.data") {
      c.op = Op::PlayerData; p.clip = (int)echo("clip", -1); p.key = echo("key", -1); p.off = echo("o", 0); p.n = echo("n", 0);
      p.bad = !whole("clip", 0, 7, &x) || !whole("key", 0, kKey, &x) || !whole("o", 0, kFrames, &x) || (x % 16384) != 0 || !whole("n", 1, 262144, &x);
      return callOf(std::move(c));
    }
    if (t == "player.play") {
      c.op = Op::PlayerPlay; p.voice = (int)echo("voice", -1); p.tag = (uint32_t)echo("tag", 0);
      p.bad = !whole("voice", 0, 15, &x) || !whole("tag", 0, kU32, &x) || !whole("from", 0, kFrames, &p.from) || !whole("to", 0, kFrames, &p.to) || !whole("pos", 0, kFrames, &p.pos) || !(p.from <= p.pos && p.pos < p.to) ||
              !opt("rate", 0.001, 256, &p.rate) || !opt("gain", 0, 4, &p.gain);
      if (whole("clip", 0, 7, &x)) p.clip = (int)x; else p.bad = true;
      if (has(j, "flags")) { if (whole("flags", 0, 3, &x)) p.flags = (uint32_t)x; else p.bad = true; }
      c.at = atOf(j);
      return callOf(std::move(c));
    }
    if (t == "player.close") {
      c.op = Op::PlayerClose;
      if (!whole("clip", -1, 7, &x)) return refuse("player.close: clip must be 0..7 or -1");
      p.clip = (int)x; return callOf(std::move(c));
    }
    if (t == "player.stop") {
      c.op = Op::PlayerStop;
      if (!whole("voices", 0, 65535, &x)) return refuse("player.stop: voices must be a mask 0..65535");
      p.voices = (uint32_t)x;
      if (!opt("fade", 0, 10, &p.fade)) return refuse("player.stop: fade must be 0..10 seconds");
      c.at = atOf(j);
      return callOf(std::move(c));
    }
  }
  if (t == "font.open" || t == "font.data" || t == "font.close") {   // N5: open and data are ALWAYS answered (a bad one is marked), close is refused like any send
    Call::Player& p = c.pl;
    const auto whole = [&](const char* k, double lo, double hi, int64_t* out) { Json v = j.get(k); if (!v.isNum()) return false; const double d = v.asNum(); if (!(d >= lo && d <= hi) || d != std::floor(d)) return false; *out = (int64_t)d; return true; };
    constexpr double kKey = 2147483647.0, kBytes = 1073741824.0;
    const bool key = whole("key", 0, kKey, &p.key);
    if (t == "font.close") { c.op = Op::FontClose; if (!key) return refuse("font.close: key must be 0..2147483647"); return callOf(std::move(c)); }
    if (t == "font.data") { c.op = Op::FontData; const bool o = whole("o", 0, kBytes, &p.off), n = whole("n", 1, 4194304, &p.n); p.bad = !key || !o || !n; return callOf(std::move(c)); }
    c.op = Op::FontOpen; const bool n = whole("n", 12, kBytes, &p.n), pc = !has(j, "pcm") || whole("pcm", 0, 4 * kBytes, &p.frames); Json nm = j.get("name");
    if (nm.isStr()) c.raw = std::string(nm.asStr());
    p.bad = !key || !n || !pc || c.raw.empty() || c.raw.size() > 512;
    return callOf(std::move(c));
  }
  if (t == "fit") { c.op = Op::Fit; return callOf(std::move(c)); }   // N5: no fields; answered by the `fit` event
  if (t == "live.ready") { c.op = Op::LiveReady; return callOf(std::move(c)); }   // n1/live-pad-note-on (caps.livePad): no fields; answered by the `live.ready` event
  if (t == "render.start") {   // n1/native-render (CORE-BRIDGE 7.4): an ask {rid, what:'song'|'stems', stems?, names?, bits, norm, tail, pdc, sr, name, path}; checked here (render_job.cpp renderSpecFromJson), run by the session
    c.op = Op::RenderStart; c.id = id;
    tpa::RenderSpec spec; const std::string why = tpa::renderSpecFromJson(raw, true, &spec);
    if (!why.empty()) return refuse(why);
    c.raw = raw; c.rid = spec.rid;
    return callOf(std::move(c));
  }
  if (t == "render.cancel") {   // {rid?}: absent = whatever render runs
    c.op = Op::RenderCancel; c.id = id;
    Json r = j.get("rid");
    if (!r.missing() && !r.isNull() && (!r.isNum() || !(r.asNum() >= 0))) return refuse("render.cancel: rid must be a number >= 0");
    c.rid = r.isNum() ? toI64(r.asNum()) : -1;
    return callOf(std::move(c));
  }
  if (t == "lxp") { c.op = Op::Lxp; c.st = ival(j, "st", 0); return callOf(std::move(c)); }
  if (t == "stop") { c.op = Op::Stop; c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "hold") { c.op = Op::Hold; c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "loop") { c.op = Op::Loop; c.y0 = ival(j, "y0", 0); c.y1 = ival(j, "y1", 0); c.hasLoop = j.boolean("has", !j.get("y0").missing()) ? 1 : 0; c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "bpm") { c.op = Op::Bpm; if (!numOf(j, &c.v, "bpm", "v")) return refuse("bpm without a number"); c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "lead") { c.op = Op::Lead; if (!numOf(j, &c.v, "s", "v")) return refuse("lead without a number"); c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "perf") { c.op = Op::Perf; c.what = ival(j, "what", -1); c.index = ival(j, "i", 0); if (!numOf(j, &c.v, "v")) return refuse("perf without v"); c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "mix.set") {
    c.op = Op::MixSet;
    if (!trackOf(j.get("tr"), &c.track)) return refuse("mix.set: tr must be 0..31 or 'm'");
    const std::string k(j.str("k"));
    if (k == "send") return refuse("mix.set send has no live call (the page folds sends into the song text)");
    auto mk = mixKeys().find(k);
    if (mk == mixKeys().end()) return refuse("mix.set: unknown key '" + k + "'");
    c.key = mk->second;
    if (!numOf(j, &c.v, "v")) return refuse("mix.set without v");
    double r; c.ramp = numOf(j, &r, "ramp") ? r : -1.0;
    c.at = atOf(j);
    return callOf(std::move(c));
  }
  if (t == "fx.plan") {
    c.op = Op::FxPlan;
    if (!trackOf(j.get("tr"), &c.track)) return refuse("fx.plan: bad tr");
    Json s = j.get("slots");
    if (s.isArr() || s.isObj()) c.raw = text(s); else if (s.isStr()) c.raw = std::string(s.asStr()); else return refuse("fx.plan without slots");
    double b; c.bpm = numOf(j, &b, "bpm") ? b : 120.0;
    return callOf(std::move(c));
  }
  if (t == "fx.set" || t == "fx.param") {
    c.op = Op::FxParam;
    if (!trackOf(j.get("tr"), &c.track)) return refuse(t + ": bad tr");
    Json p = j.arr("p");
    if (p.missing()) return refuse(t + " needs p: the slot's 12 values (a change of effect goes by fx.plan)");
    if (p.size() != 12) return refuse(t + " needs exactly 12 values");
    for (size_t i = 0; i < 12; i++) { Json e = p.at(i); const double d = e.isNum() ? e.asNum() : NAN; if (std::isnan(d) || std::isinf(d)) return refuse(t + ": a value is not a number"); c.p[i] = d; }
    c.slot = ival(j, "slot", -1); c.at = atOf(j);
    return callOf(std::move(c));
  }
  if (t == "midi.cfg") {
    c.op = Op::MidiCfg;
    Json outs = j.arr("outs"), clk = j.arr("clockOut"), gear = j.arr("gearDelay");
    if (!j.get("outs").missing() && outs.missing()) return refuse("midi.cfg: outs must be an array of four ids");
    for (size_t i = 0; i < 4; i++) {
      Json o = outs.at(i); c.outs.push_back(o.isStr() ? std::string(o.asStr()) : std::string());
      Json k = clk.at(i); c.clockOut[i] = (k.isBool() && k.asBool()) || (k.isNum() && k.asNum() != 0);
      Json g = gear.at(i); double d = g.isNum() ? g.asNum() : 0.0; d = d < -50 ? -50 : d > 200 ? 200 : d; c.gear[i] = std::round(d);
    }
    Json ci = j.get("clockIn"); c.clockIn = (ci.isBool() && ci.asBool()) || (ci.isStr() && !ci.asStr().empty());
    return callOf(std::move(c));
  }
  if (t == "pads.commit") { c.op = Op::PadsCommit; c.n = ival(j, "n", 0); return callOf(std::move(c)); }
  if (t == "pad.chop") {
    c.op = Op::PadChop;
    if (j.get("pad").missing()) return refuse("pad.chop needs pad");
    Json s = j.arr("slices");
    for (size_t i = 0; i < s.size() && i < 64; i++) { Json e = s.at(i);   // NAT-012: the core reads at most 64 points: the rest of a long array is not even copied
      const double d = e.isNum() ? e.asNum() : NAN; if (std::isnan(d) || d < 0) return refuse("pad.chop: a slice point is not a number"); c.pts.push_back(d); }
    int n = ival(j, "n", (int)(s.size() < 64 ? s.size() : 64)); n = n < 2 ? 2 : n > 64 ? 64 : n;
    c.n = n; c.pad = ival(j, "pad", 0); double ls; c.loopSecs = numOf(j, &ls, "loopSecs") ? ls : 0.0;
    return callOf(std::move(c));
  }
  if (t == "lowlat.set") { c.op = Op::LowLat; const Json v = j.get("on"); const double on = v.isNum() ? v.asNum() : -1; if (on != 0 && on != 1) return refuse("lowlat.set on must be 0 or 1"); c.mode = (int)on; return callOf(std::move(c)); }   // (exactly 0 or 1: 1.5 is refused, not truncated)   // LOW LATENCY (live pads): thunder_live_low_latency, taken at the next play
  if (t == "idlefade.set") { c.op = Op::IdleFade; const int s = ival(j, "s", -1); if (s < 0 || s > 3600) return refuse("idlefade.set s must be 0 .. 3600"); c.mode = s; return callOf(std::move(c)); }   // FADE OUT WHEN IDLE: seconds, 0 off; the same message again is the page's "the user did something" ping
  if (t == "pdc.set") { c.op = Op::PdcSet; const int m = ival(j, "mode", -1); if (m < 0 || m > 2) return refuse("pdc.set mode must be 0, 1 or 2"); c.mode = m; return callOf(std::move(c)); }
  if (t == "metro") {   // NC: the core-rendered click. {on: bool|0|1, lvl: 0..1 (the page's CLICK LEVEL / 100), every?: accent period in beats, default 4}
    c.op = Op::Metro; double lv = 0;
    if (!numOf(j, &lv, "lvl") || !(lv == lv)) return refuse("metro without lvl");
    c.mode = (j.boolean("on", false) || ival(j, "on", 0) != 0) ? 1 : 0; c.v = lv < 0 ? 0 : lv > 1 ? 1 : lv; c.index = std::max(0, std::min(64, ival(j, "every", 4)));
    return callOf(std::move(c));
  }
  if (t == "engine.reset") { c.op = Op::EngineReset; return callOf(std::move(c)); }
  if (t == "fx.commit") { c.op = Op::FxCommit; if (!trackOf(j.get("tr"), &c.track)) return refuse("fx.commit: bad tr"); c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "master.config") {
    c.op = Op::MasterConfig;
    Json m = j.get("mst");
    if (!m.isObj() && !m.isArr()) return refuse("master.config without mst");
    c.raw = text(m); c.safety = j.boolean("safety", true) ? 1 : 0;
    return callOf(std::move(c));
  }
  if (t == "waves.edit") {   // n1/waves-live-edits: {ed: the waves screen's op object, doc?: the patch after it (needed for a structural op)} -> thunder_live_waves_edit (live.h)
    c.op = Op::WavesEdit; Json e = j.get("ed"); if (!e.isObj()) return refuse("waves.edit without ed");
    c.raw = text(e); Json d = j.get("doc"); if (d.isObj()) c.raw2 = text(d); else if (!d.missing() && !d.isNull()) return refuse("waves.edit: doc must be an object");
    return callOf(std::move(c));
  }
  if (t == "chain.edit") { c.op = Op::ChainEdit; Json a = j.arr("ops"); if (a.missing()) return refuse("chain.edit without ops"); c.raw = text(a); c.at = atOf(j); return callOf(std::move(c)); }
  if (t == "scope.want") {   // n1/spectrum-tap (docs/port/SCOPE-TAP.md): the master's sample tap, a REPLACEMENT state like meters.want. on: boolean (required); hz: 0 (default 20) .. 30; frames: 0 (default 2048) or 128 .. 8192
    Json on = j.get("on"); if (!on.isBool()) return refuse("scope.want: on must be a boolean");
    double hz = 0; if (has(j, "hz")) { if (!numOf(j, &hz, "hz") || !(hz >= 0 && hz <= 30)) return refuse("scope.want: hz must be 0..30"); }
    // n1/track-analysers: `tr` absent / null / "m" = the master tap (the message above, unchanged); an integer 0..31 = that track's tap (frames 0 = 512, up to 4096)
    int tr = -1; if (has(j, "tr")) { Json v = j.get("tr"); if (v.isNum()) { const double d = v.asNum(); if (!(d >= 0 && d <= 31 && d == (double)(int)d)) return refuse("scope.want: tr must be an integer 0..31 or \"m\""); tr = (int)d; }
      else if (!v.isNull() && !(v.isStr() && v.asStr() == "m")) return refuse("scope.want: tr must be an integer 0..31 or \"m\""); }
    const int fr = ival(j, "frames", 0); const int frMax = tr >= 0 ? 4096 : 8192;
    if (fr != 0 && (fr < 128 || fr > frMax)) return refuse(tr >= 0 ? "scope.want: frames must be 0 or 128..4096 for a track" : "scope.want: frames must be 0 or 128..8192");
    c.scopeTr = tr; c.op = Op::ScopeWant; c.st = on.asBool() ? 1 : 0; c.hz = hz; c.frames = fr; return callOf(std::move(c));
  }
  if (t == "meters.want") {
    double r; if (!numOf(j, &r, "rate")) return refuse("meters.want without rate");
    const double hz = r < 0 ? 0.0 : r > 30 ? 30.0 : r;
    if (!(has(j, "fx") || has(j, "dyn") || has(j, "chains") || has(j, "master") || has(j, "trim") || has(j, "notes"))) { c.op = Op::MetersWant; c.hz = hz; return callOf(std::move(c)); }   // the rate-only form
    uint64_t mask = 0; int kinds = 0;   // M4: the effect lists (a REPLACEMENT state); chains / master / trim are read and ignored, as on Android
    for (const char* key : {"fx", "dyn"}) {
      if (!has(j, key)) continue;
      Json a = j.arr(key);
      if (a.missing()) return refuse(std::string("meters.want: ") + key + " must be an array of tracks");
      for (size_t i = 0; i < a.size(); i++) { int tr; if (!trackOf(a.at(i), &tr)) return refuse(std::string("meters.want: ") + key + " has a bad track (0..32 or 'm')"); mask |= (uint64_t)1 << tr; }
      if (a.size() > 0) kinds |= (key[0] == 'f') ? 1 : 2;
    }
    uint64_t chMask = 0;   // M3: chains:[tracks] (0..31) -> kind CHLVL with its OWN mask; a boolean names no track: ignored
    if (has(j, "chains")) {
      Json ca = j.get("chains");
      if (ca.isArr()) {
        for (size_t i = 0; i < ca.size(); i++) { int tr; if (!trackOf(ca.at(i), &tr) || tr > 31) return refuse("meters.want: chains has a bad track (0..31)"); chMask |= (uint64_t)1 << tr; }
        if (ca.size() > 0) kinds |= 4;
      } else if (!ca.isBool()) return refuse("meters.want: chains must be an array of tracks (or a boolean, ignored)");
    }
    if (has(j, "master")) {   // M2: master:true -> kind MASTERM (the mastering processor's meters; the master is one: no mask); false: off
      Json mv = j.get("master");
      if (!mv.isBool()) return refuse("meters.want: master must be a boolean");
      if (mv.asBool()) kinds |= 8;
    }
    if (has(j, "notes")) {   // N1: notes:true -> kind NOTES (16: the NOTES records of the pad flashes; no mask: the page filters); false: off
      Json nv = j.get("notes");
      if (!nv.isBool()) return refuse("meters.want: notes must be a boolean");
      if (nv.asBool()) kinds |= 16;
    }
    c.op = Op::MetersSet; c.hz = hz; c.kinds = kinds; c.fxTracks = mask; c.chainsTracks = chMask; return callOf(std::move(c));
  }
  if (t == "fx.values") {
    c.op = Op::FxValues; c.id = id;
    if (!trackOf(j.get("tr"), &c.track)) return refuse("fx.values: bad tr");
    c.slot = ival(j, "slot", -1); if (c.slot < 0 || c.slot > 7) return refuse("fx.values: slot must be 0..7");
    const std::string kind(j.str("kind"));
    if (kind == "pump") c.fxKind = 1; else if (kind == "mod") c.fxKind = 2; else return refuse("fx.values: kind must be 'pump' or 'mod'");
    Json a = j.arr("v");
    if (a.missing()) return refuse("fx.values needs v: the slot's value list");
    if (a.size() == 0 || a.size() > (size_t)kFxvMax) return refuse("fx.values: v must hold 1.." + std::to_string(kFxvMax) + " numbers");
    for (size_t i = 0; i < a.size(); i++) { Json e = a.at(i); const double d = e.isNum() ? e.asNum() : NAN; if (std::isnan(d) || std::isinf(d)) return refuse("fx.values: a value is not a number"); c.vals.push_back(d); }
    c.at = atOf(j);
    return callOf(std::move(c));
  }
  // ML (docs/port/MASTER-LEARN-NATIVE.md): a pump window's hold and its watching. fx.hold {tr, slot, type, kind 0..3, a?, b?, c?, d?}; fx.telOn {tr, slot, type, back? 0..32768, mask? 0..15}; fx.telOff {tr, slot}.
  if (t == "fx.hold" || t == "fx.telOn" || t == "fx.telOff") {
    c.op = t == "fx.hold" ? Op::FxHold : t == "fx.telOn" ? Op::FxTelOn : Op::FxTelOff;
    if (!trackOf(j.get("tr"), &c.track)) return refuse(t + ": bad tr");
    c.slot = ival(j, "slot", -1); if (c.slot < 0 || c.slot > 7) return refuse(t + ": slot must be 0..7");
    if (c.op == Op::FxTelOff) return callOf(std::move(c));
    c.kind = std::string(j.str("type")); if (c.kind.empty() || c.kind.size() > 15 || c.kind[0] != 'p') return refuse(t + ": type must be a pump effect's slot type (\"pmaster\")");
    if (c.op == Op::FxHold) {
      c.n = ival(j, "kind", -1); if (c.n < 0 || c.n > 3) return refuse("fx.hold: kind must be 0..3");
      for (const char* k : {"a", "b", "c", "d"}) { double d = 0; if (has(j, k)) { Json e = j.get(k); if (!e.isNum()) return refuse(std::string("fx.hold: ") + k + " must be a number"); d = e.asNum(); } if (!std::isfinite(d)) return refuse("fx.hold: a value is not a number"); c.vals.push_back(d); }
      return callOf(std::move(c));
    }
    c.frames = has(j, "back") ? ival(j, "back", -1) : 8192; if (c.frames < 0 || c.frames > 32768) return refuse("fx.telOn: back must be 0..32768");
    c.kinds = has(j, "mask") ? ival(j, "mask", -1) : 15; if (c.kinds < 0 || c.kinds > 15) return refuse("fx.telOn: mask must be 0..15");
    return callOf(std::move(c));
  }
  // n1/chains-readouts (docs/port/CHAINS-TELEMETRY.md): chains.tel {on: bool, track?: 0..31 (absent: every node), rate?: 0..30 a second (0 or absent: 16; clamped, as meters.want)}. n = on, track = the node (-1: every one), hz = the rate.
  if (t == "chains.tel") {
    c.op = Op::ChainsTel;
    Json on = j.get("on"); if (!on.isBool()) return refuse("chains.tel: on must be a boolean");
    c.n = on.asBool() ? 1 : 0; c.track = -1; c.hz = 0;
    if (has(j, "track")) { Json tv = j.get("track"); if (!tv.isNull()) { const double d = tv.isNum() ? tv.asNum() : NAN; if (!(d >= 0 && d <= 31 && d == std::floor(d))) return refuse("chains.tel: track must be 0..31"); c.track = (int)d; } }
    if (has(j, "rate")) { Json rv = j.get("rate"); if (!rv.isNull()) { if (!rv.isNum() || std::isnan(rv.asNum())) return refuse("chains.tel: rate must be a number"); const double r = rv.asNum(); c.hz = r < 0 ? 0.0 : r > 30 ? 30.0 : r; } }
    return callOf(std::move(c));
  }
  if (t == "recovery.put") {
    c.op = Op::RecoveryPut; Json p = j.get("project");
    if (!p.isStr() || p.asStr().empty() || p.asStr().size() > kRecoveryMaxChars) return ign;   // not stored: the older copy stays (the page's RCV_MAX)
    c.raw = std::string(p.asStr()); return callOf(std::move(c));
  }
  // H7: audio devices (CORE-BRIDGE 3: dev.list / dev.open are asks), the input and its takes (rec.arm / rec.start / rec.stop are asks here, take / take.free fetch and release the bulk result), the A5 logger.
  if (t == "dev.list") { c.op = Op::DevList; c.id = id; return callOf(std::move(c)); }
  if (t == "dev.open") {
    c.op = Op::DevOpen; c.id = id;
    Json o = j.get("out"), in = j.get("in");
    if (!o.missing() && !o.isNull() && !o.isStr()) return refuse("dev.open: out must be a device id string (\"\" = the system default)");
    if (!in.missing() && !in.isNull() && !in.isStr()) return refuse("dev.open: in must be a device id string");
    c.devOut = o.isStr() ? std::string(o.asStr()) : std::string(); c.hasIn = in.isStr(); c.devIn = in.isStr() ? std::string(in.asStr()) : std::string();
    Json sr = j.get("sr"), buf = j.get("buf");
    if ((!sr.missing() && !sr.isNull() && !sr.isNum()) || (!buf.missing() && !buf.isNull() && !buf.isNum())) return refuse("dev.open: sr and buf must be numbers");
    c.devSr = sr.isNum() ? toInt(sr.asNum()) : 0; c.devBuf = buf.isNum() ? toInt(buf.asNum()) : 0;
    Json ex = j.get("exclusive");   // N4: optional (an old page does not send it = false)
    if (!ex.missing() && !ex.isNull() && !ex.isBool()) return refuse("dev.open: exclusive must be true or false");
    c.devExclusive = ex.isBool() && ex.asBool();
    return callOf(std::move(c));
  }
  if (t == "rec.arm") {
    c.op = Op::RecArm; c.id = id;
    Json ins = j.arr("ins");
    if (ins.missing() || ins.size() == 0) return refuse("rec.arm: ins must list the input channels (0-based)");
    for (size_t i = 0; i < ins.size(); i++) { Json e = ins.at(i); if (!e.isNum()) return refuse("rec.arm: a channel is not a number"); c.ins.push_back(toInt(e.asNum())); }
    return callOf(std::move(c));
  }
  if (t == "rec.start") { c.op = Op::RecStart; c.id = id; return callOf(std::move(c)); }
  if (t == "rec.stop") { c.op = Op::RecStop; c.id = id; return callOf(std::move(c)); }
  if (t == "take") { c.op = Op::Take; c.id = id; c.bufId = ival(j, "take", ival(j, "tid", -1)); if (c.bufId < 0) return refuse("take: needs the take id as `take`"); c.takeCh = ival(j, "ch", -1); c.takeOff = has(j, "off") ? toI64(j.num("off", 0)) : -1; c.takeN = has(j, "n") ? toI64(j.num("n", 0)) : -1; return callOf(std::move(c)); }
  if (t == "take.free") { c.op = Op::TakeFree; c.bufId = ival(j, "take", ival(j, "tid", -1)); return callOf(std::move(c)); }
  if (t == "rt.reset") { c.op = Op::RtReset; return callOf(std::move(c)); }
  if (t == "rt.snapshot") { c.op = Op::RtSnapshot; c.id = id; return callOf(std::move(c)); }
  if (t == "recovery.get") { c.op = Op::RecoveryGet; c.id = id; return callOf(std::move(c)); }
  if (t == "recovery.drop") { c.op = Op::RecoveryDrop; c.id = id; return callOf(std::move(c)); }
  if (t == "buf.use") {
    c.op = Op::BufUse;
    const std::string kind = j.get("kind").isStr() ? std::string(j.str("kind")) : "pad";
    if (kind != "pad" && kind != "var") return refuse("buf.use kind '" + kind + "' is not an input of the live host");
    if (j.get("id").missing() || j.get("pad").missing()) return refuse("buf.use needs id and pad");
    const std::string vk(j.str("vk"));
    bool vkOk = vk.size() >= 2 && vk.size() <= 4 && (vk[0] == 'g' || vk[0] == 'm');
    for (size_t i = 1; i < vk.size() && vkOk; i++) if (vk[i] < '0' || vk[i] > '9') vkOk = false;
    if (kind == "var" && (j.get("ii").missing() || !vkOk)) return refuse("buf.use var needs ii and vk like 'm3' or 'g1'");
    c.kind = kind; c.bufId = ival(j, "id", -1); c.pad = ival(j, "pad", 0); c.layer = ival(j, "layer", 0); c.ii = ival(j, "ii", 0); c.frames = ival(j, "frames", -1);
    c.vk = vkOk ? vk[0] : 'g'; c.vkNum = vkOk ? std::atoi(vk.c_str() + 1) : 0;
    return callOf(std::move(c));
  }
  if (t == "buf.free") { c.op = Op::BufFree; c.bufId = ival(j, "id", -1); return callOf(std::move(c)); }
  ign.type = t;   // open, close, put.header, info (the N0 path's), and any type the page sends that the shell does not know
  return ign;
}

}  // namespace tpd
