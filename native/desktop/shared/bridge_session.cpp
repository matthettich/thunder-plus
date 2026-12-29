#include "bridge_session.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "host_clock.h"
#include "rt/json.h"
#include "text_util.h"

namespace tpd {

namespace {
// The reply body to an fx.values ASK (PC6): {ok:true}; {ok:false, busy:true, error:'busy'} for E_BUSY (-8); {ok:false, error:'rc N (...)'} otherwise: the Android shell's fxValuesReply.
std::string fxValuesBody(int rc) {
  if (rc == 0) return "\"ok\":true";
  if (rc == -8) return "\"ok\":false,\"busy\":true,\"error\":\"busy\"";
  std::string m = "rc " + std::to_string(rc);
  if (rc == -1) m += " (refused: not a hosted slot of that kind, a wrong value count, or a value the core keeps in the song)"; else if (rc == -2) m += " (not allowed now)"; else if (rc == -9) m += " (not supported by this build)";
  return "\"ok\":false,\"error\":" + jsonQuote(m);
}
std::string num(double v) { char b[64]; std::snprintf(b, sizeof b, "%.3f", v); return b; }
std::string strList(const std::vector<std::string>& v) { std::string o = "["; for (size_t i = 0; i < v.size(); i++) { if (i) o += ","; o += jsonQuote(v[i]); } return o + "]"; }
}  // namespace

BridgeSession::BridgeSession(LiveHost& host, Emit emit, RecoveryStore* recovery, SessionIo io) : host_(host), io_(std::move(io)), emit_(std::move(emit)), rec_(recovery) { worker_ = std::thread([this] { worker(); }); }
BridgeSession::~BridgeSession() { if (abandoned_) { if (worker_.joinable()) worker_.detach(); } else shutdown(); }

bool BridgeSession::shutdown(int timeoutMs) {
  renders_.shutdown();   // n1/native-render: a running export is cancelled and joined (its partial file is deleted)
  { std::lock_guard<std::mutex> g(wm_); watchStop_ = true; }
  wcv_.notify_all();
  if (watch_.joinable()) watch_.join();
  std::thread p;
  { std::lock_guard<std::mutex> g(pm_); closing_ = true; pumpStop_ = true; p = std::move(pump_); }   // L-1: no late hello can start a pump after this
  pcv_.notify_all();
  if (p.joinable()) p.join();
  { std::lock_guard<std::mutex> g(qm_); stop_ = true; }
  qcv_.notify_all();
  if (timeoutMs >= 0) {
    std::unique_lock<std::mutex> lk(qm_);
    if (!doneCv_.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&] { return workerDone_; })) { abandoned_ = true; return false; }
  }
  if (worker_.joinable()) worker_.join();
  return true;
}

bool BridgeSession::post(const std::string& msg) {
  const char* why = nullptr;
  if (msg.size() >= 2 && msg[0] == 'B' && msg[1] == ':') { if (msg.size() - 2 > kMaxPutChars) why = "a put chunk over 24 M characters"; }
  else { const bool song = typeOf(msg) == "song.load"; if (msg.size() > (song ? kMaxSongBytes : kMaxOtherBytes)) why = song ? "a song.load over 16 MiB (maxSongBytes)" : "a message over 64 MiB"; }
  if (!why) {
    std::lock_guard<std::mutex> g(qm_);
    if (q_.size() >= kMaxQueueMsgs || qBytes_ + msg.size() > kMaxQueueBytes) why = "the shell's message queue is full";
    else { q_.push_back(msg); qBytes_ += msg.size(); }
  }
  if (why) {   // refused: told at once, never queued (an ask gets an error reply, so the page does not wait for it)
    const std::string t = (msg.size() >= 2 && msg[0] == 'B' && msg[1] == ':') ? std::string("put") : typeOf(msg);
    const std::string m = std::string("refused: ") + why;
    err(t.empty() ? "message" : t, m);
    if (t != "put") reply(idOfTail(msg), "\"ok\":false,\"error\":" + jsonQuote(m) + ",\"err\":" + jsonQuote(m));
    return false;
  }
  qcv_.notify_one();
  return true;
}

void BridgeSession::drain() { std::unique_lock<std::mutex> lk(qm_); idleCv_.wait(lk, [&] { return (q_.empty() && !busy_) || stop_; }); }

void BridgeSession::worker() {
  for (;;) {
    std::string m;
    { std::unique_lock<std::mutex> lk(qm_);
      qcv_.wait(lk, [&] { return !q_.empty() || stop_; });
      if (q_.empty() && stop_) { workerDone_ = true; doneCv_.notify_all(); return; }
      m = std::move(q_.front()); q_.pop_front(); qBytes_ -= m.size(); busy_ = true; }
    run(m);
    { std::lock_guard<std::mutex> g(qm_); busy_ = false; }
    idleCv_.notify_all();
  }
}

void BridgeSession::err(const std::string& where, const std::string& msg, bool fatal) { emit("{\"t\":\"err\",\"where\":" + jsonQuote(where) + ",\"msg\":" + jsonQuote(msg) + ",\"fatal\":" + (fatal ? "true" : "false") + "}"); }

void BridgeSession::reply(int id, const std::string& fields) { if (id >= 0) emit("{\"t\":\"reply\",\"id\":" + std::to_string(id) + (fields.empty() ? "" : "," + fields) + "}"); }

void BridgeSession::check(const std::string& where, int rc) {
  if (rc == 0) return;
  std::string m = "rc " + std::to_string(rc);
  if (rc == -9) m += " (not supported by this build)"; else if (rc == -2) m += std::string(" (not allowed now: ") + (host_.active() ? "state" : "engine off") + ")";
  err(where, m);
}

void BridgeSession::run(const std::string& raw) {
  try {
    if (phdr_.armed && raw.size() >= 2 && raw[0] == 'B' && raw[1] == ':') { if (phdr_.font) fontBytes(raw); else playerBytes(raw); return; }   // N4: the last header was a player.data
    if (raw.size() >= 2 && raw[0] == 'B' && raw[1] == ':') {   // the bytes of the put chunk whose header came just before
      std::string bytes;
      if (!base64Decode(raw.substr(2), &bytes)) { err("put", "the put chunk is not base64"); emit("{\"t\":\"put.done\",\"pid\":" + std::to_string(puts_.lastPid()) + ",\"ok\":false,\"info\":\"not base64\"}"); return; }
      auto r = puts_.chunk((const uint8_t*)bytes.data(), bytes.size());
      const int pid = puts_.lastPid();
      if (!r.first.empty()) { err("put", r.first); emit("{\"t\":\"put.done\",\"pid\":" + std::to_string(pid) + ",\"ok\":false,\"info\":" + jsonQuote(r.first) + "}"); return; }
      if (r.second >= 0) { const PutStore::Buf* b = puts_.take(r.second); emit("{\"t\":\"put.done\",\"pid\":" + std::to_string(pid) + ",\"ok\":true,\"info\":\"" + std::to_string(b ? b->frames : 0) + " frames x " + std::to_string(b ? b->ch : 0) + "\"}"); }
      return;
    }
    const std::string type = typeOf(raw);
    if (type == "dev.rebuild") { devRebuild(raw.find("\"wake") != std::string::npos ? "wake" : raw.find("\"stall") != std::string::npos ? "stall" : "default"); return; }   // internal (wake / the default output changed): a page can only cause a rebuild, which engine.reset does anyway
    if (type == "dev.fallback") { devFallback(); return; }   // the hot-plug watcher's request (internal; harmless from a page: it acts only on a device that is really gone)
    if (type == "put.header") { playerDrop(); const std::string e = puts_.header(raw); if (!e.empty()) err("put", e); return; }
    Translation tr = translate(raw);
    switch (tr.kind) {
      case Translation::kIgnored: break;
      case Translation::kRefused: err(tr.where, tr.msg); reply(tr.replyId, "\"err\":" + jsonQuote(tr.msg) + ",\"ok\":false,\"error\":" + jsonQuote(tr.msg)); break;
      case Translation::kCall: execute(tr.call, type); break;
    }
  } catch (const std::exception& e) { err(typeOf(raw), std::string("shell error: ") + e.what()); }
}

// N4 (NOTE-ON-BRIDGE.md "The buffer player"): rc of a dropped or timed-out control task is "busy, ask again"
static int playerRc(int rc) { return rc <= -1000 ? THUNDER_LIVE_E_BUSY : rc; }

void BridgeSession::playerClipEvent(const Call::Player& p, int rc, bool data) {
  std::string s = "{\"t\":\"player.clip\",\"clip\":" + std::to_string(p.clip) + ",\"key\":" + std::to_string((long long)p.key) + ",\"rc\":" + std::to_string(rc);
  if (data) s += ",\"o\":" + std::to_string((long long)p.off) + ",\"n\":" + std::to_string((long long)p.n);
  emit(s + "}");
}
void BridgeSession::playerRefused(const Call::Player& p, int rc) {
  emit("{\"t\":\"player.pos\",\"voice\":" + std::to_string(p.voice) + ",\"tag\":" + std::to_string(p.tag) + ",\"st\":-1,\"rc\":" + std::to_string(rc) + "}");
}
void BridgeSession::playerDrop() {
  if (!phdr_.armed) return;
  phdr_.armed = false;
  if (phdr_.font) fontEvent(phdr_.p, THUNDER_LIVE_E_ARG, true); else playerClipEvent(phdr_.p, THUNDER_LIVE_E_ARG, true);
}
// N5: THE OWNER'S OWN FONTS (own_fonts.h; docs/port/OWN-FONTS.md)
void BridgeSession::fontEvent(const Call::Player& p, int rc, bool data) {
  std::string s = "{\"t\":\"font\",\"key\":" + std::to_string((long long)p.key) + ",\"rc\":" + std::to_string(rc);
  if (data) s += ",\"o\":" + std::to_string((long long)p.off) + ",\"n\":" + std::to_string((long long)p.n);
  if (rc == THUNDER_LIVE_E_LIMIT) if (auto eng = host_.engine()) s += ",\"room\":" + std::to_string((unsigned long long)eng->fonts().room());
  emit(s + "}");
}
void BridgeSession::fontBytes(const std::string& raw) {
  const Call::Player p = phdr_.p; phdr_.armed = false;
  int rc = THUNDER_LIVE_E_ARG; std::string bytes; auto eng = host_.engine();
  if (!p.bad && !eng) rc = THUNDER_LIVE_E_STATE;
  else if (!p.bad && base64Decode(raw.substr(2), &bytes) && bytes.size() == (size_t)p.n) rc = eng->fonts().data(p.key, p.off, (const uint8_t*)bytes.data(), p.n);
  fontEvent(p, rc, true);
}
void BridgeSession::playerBytes(const std::string& raw) {
  const Call::Player p = phdr_.p; phdr_.armed = false;
  int rc = THUNDER_LIVE_E_ARG;
  if (!p.bad && !host_.active()) rc = THUNDER_LIVE_E_STATE;
  else if (!p.bad && clips_[p.clip].key == p.key) {
    auto bytes = std::make_shared<std::string>();   // shared: a task that times out may still run later
    const int ch = clips_[p.clip].ch;
    if (base64Decode(raw.substr(2), bytes.get()) && bytes->size() == (size_t)p.n * 4 * (size_t)ch) {
      const int clip = p.clip; const int64_t off = p.off, n = p.n;
      rc = playerRc(host_.call([=](thunder_live* L) { const char* l = bytes->data(); return thunder_live_player_data(L, clip, off, l, ch == 2 ? l + n * 4 : nullptr, n); }));
    }
  }
  playerClipEvent(p, rc, true);
}

// The translator's shape as the core takes it (note_on_x and the dry note's `x`).
static thunder_live_note_x noteXOf(const Call::NoteX& n) {
  thunder_live_note_x x; std::memset(&x, 0, sizeof x);
  x.has = n.has; x.ofs = n.ofs; x.ofs_sec = n.ofsSec; x.dur_sec = n.durSec; x.rel = n.rel;
  x.st_mode = n.stMode; x.st_bpm = n.stBpm; x.st_beats = n.stBeats; x.st_grain = n.stGrain; x.st_sx = n.stSx; x.st_gs = n.stGs; x.st_rp = n.stRp; x.st_x = n.stX; x.st_pt = n.stPt;
  return x;
}

void BridgeSession::execute(const Call& c, const std::string& type) {
  // The engine is down (engine.reset in progress): the page gets an error and, for an ask, an error reply
  if (!host_.active() && c.op != Op::RecoveryPut && c.op != Op::RecoveryGet && c.op != Op::RecoveryDrop && c.op != Op::ClockFollow && c.op != Op::LinkFollow && c.op != Op::Hello && c.op != Op::EngineReset && c.op != Op::BufFree && c.op != Op::Lxp && c.op != Op::MidiCfg && c.op != Op::DevList && c.op != Op::DevOpen && c.op != Op::RtReset && c.op != Op::RtSnapshot &&
      c.op != Op::RecArm && c.op != Op::RecStart && c.op != Op::RecStop && c.op != Op::Take && c.op != Op::TakeFree && c.op != Op::RenderCancel && c.op != Op::DryLive &&
      c.op != Op::PlayerOpen && c.op != Op::PlayerData && c.op != Op::PlayerPlay && c.op != Op::FontOpen && c.op != Op::FontData && c.op != Op::FontClose) {   // (DryLive and the player answer rc -2 in their own events)
    const std::string msg = "the live engine is down; the page re-sends its state after {t:'engine',up:true}";
    err(type, msg);
    if (c.op == Op::SongLoad) reply(idOfTail(c.raw), "\"ok\":false,\"err\":" + jsonQuote(msg));
    if (c.op == Op::FxValues) reply(c.id, "\"ok\":false,\"error\":\"engine down\"");
    return;
  }
  const int64_t at = c.at;
  switch (c.op) {
    case Op::Hello: hello(c); break;
    case Op::MidiCfg:
      if (io_.midi) { const std::string bad = io_.midi->applyCfg(c.outs, c.clockOut, c.gear); if (!bad.empty()) err("midi.cfg", bad); }
      else err("midi.cfg", "this shell has no MIDI (hello.caps.midi is false)");
      if (c.clockIn != clockFollow_.load()) { clockFollow_ = c.clockIn;   // midi.clkIn: a fit flag only; the core follows the clock only after `clock.follow` (below)
         if (host_.active()) { tpa::FitResult fr; std::string j; host_.fit(lastRev_, fitFlags(), &fr, &j); emit(j); } }
      break;
    case Op::LinkFollow: {   // n1/link-engine: `link.follow {on}` (default off): the core follows the shell's Ableton Link session (start on the bar, tempo, drift, start / stop sync). Kept and given again at every hello.
      linkOn_ = c.st != 0; applyLinkFollow(); break;
    }
    case Op::ClockFollow: {   // n1/clock-follow: `clock.follow {on}` (default off): the core follows the external MIDI clock and the reader stops sending the clock bytes to the page. Only a page that lets the native engine play the song sends it.
      const bool on = c.st != 0; if (on != followOn_.load()) { followOn_ = on; applyClockFollow(); if (host_.active()) { tpa::FitResult fr; std::string j; host_.fit(lastRev_, fitFlags(), &fr, &j); emit(j); } }
      break; }
    case Op::SongLoad: {
      const int id = idOfTail(c.raw); lastRev_ = revOfTail(c.raw);
      const LoadResult r = host_.songLoad(c.raw);
      tpa::FitResult fr; std::string fitJson;
      const bool published = r.ok;
      if (published) host_.fit(lastRev_, fitFlags(), &fr, &fitJson);
      std::vector<std::string> reasons, warn;
      if (published) { for (auto& x : fr.reasons) reasons.push_back(x.text); warn = fr.warns; }
      else { reasons.push_back(r.err.empty() ? "the native engine refused the song (rc " + std::to_string(r.rc) + ")" : r.err); err("song.load", reasons[0]); }
      if (!fitJson.empty()) emit(fitJson);
      // pending: no kit.load has reached the shell yet, so this is NOT a verdict; the `fit` event after kit.load carries it
      reply(id, std::string("\"ok\":") + (published && fr.ok ? "true" : "false") + ",\"pending\":" + (published && fr.pending ? "true" : "false") + ",\"rev\":" + std::to_string((long long)lastRev_.load()) +
                    ",\"reasons\":" + strList(reasons) + ",\"warn\":" + strList(warn));
      break;
    }
    case Op::KitLoad: {
      const LoadResult r = host_.kitLoad(c.raw);
      if (!r.ok) { err("kit.load", r.err.empty() ? "rc " + std::to_string(r.rc) : r.err); return; }
      char b[320]; std::snprintf(b, sizeof b, "{\"t\":\"kit\",\"ok\":true,\"rc\":0,\"err\":\"\",\"pads\":%d,\"skipped\":%d,\"dry\":%d,\"renderMs\":%.0f,\"empty\":[%s]}", r.pads, r.skipped, r.dry, r.renderMs, r.empty.c_str());
      emit(b);
      tpa::FitResult fr; std::string j; host_.fit(lastRev_, fitFlags(), &fr, &j); emit(j);
      break;
    }
    case Op::PadSet: {   // per-pad live update (hello caps.padSet): the answer is the same `kit` event (pads 1 or 0, empty [slot] when the core could not render it) and a new verdict
      const LoadResult r = host_.padSet(c.raw);
      if (!r.ok) { err("pad.set", r.err.empty() ? "rc " + std::to_string(r.rc) : r.err); return; }
      char b[320]; std::snprintf(b, sizeof b, "{\"t\":\"kit\",\"ok\":true,\"rc\":0,\"err\":\"\",\"pads\":%d,\"skipped\":%d,\"dry\":%d,\"renderMs\":%.0f,\"empty\":[%s],\"padSet\":true}", r.pads, r.skipped, r.dry, r.renderMs, r.empty.c_str());
      emit(b);
      tpa::FitResult fr; std::string j; host_.fit(lastRev_, fitFlags(), &fr, &j); emit(j);
      break;
    }
    case Op::PadsCommit: puts_.sweep(true); check("pads.commit", host_.padsPublish()); break;   // transfers still open at the commit never finished: released
    case Op::NoteOn: {   // n1/note-on-bridge: a hand-played note through the core (IDLE or PLAYING; no reply; a refusal is an err event)
      const int tr = c.track, pd = c.pad, pn = c.n, cl = c.index, fl = c.mode; const double nt = c.v, vl = c.vel;
      if (c.nx.has == 0) { check(type, host_.call([=](thunder_live* L) { return thunder_live_note_on(L, tr, pd, nt, vl, pn, cl, fl, at); })); break; }
      // n1/note-on-chop: the shape (a slice, a sync'd stretch, a start offset, a gate): thunder_live_note_on_x (caps2 THUNDER_LIVE_CAP2_NOTE_CHOP, hello caps.noteChop)
      const thunder_live_note_x x = noteXOf(c.nx);
      check(type, host_.call([=](thunder_live* L) { return thunder_live_note_on_x(L, tr, pd, nt, vl, pn, cl, fl, at, &x); })); break; }
    case Op::NoteOnDry: {   // N1: a hand-played note with no track (thunder_live_note_on_dry, caps2 THUNDER_LIVE_CAP2_DRY, hello caps.noteDry); no reply; a refusal is an err event
      thunder_live_dry_note d; std::memset(&d, 0, sizeof d);
      d.size = sizeof d; d.voice = c.voice; d.pad = c.pad; d.pan = c.n; d.flags = (uint32_t)c.mode; d.note = c.v; d.vel = c.vel; d.from = c.from; d.glide = c.glide; d.release = c.release; d.at = at;
      thunder_live_note_x x; std::memset(&x, 0, sizeof x); if (c.nx.has) x = noteXOf(c.nx);
      check(type, host_.call([=](thunder_live* L) { thunder_live_dry_note n = d; n.x = x.has ? &x : nullptr; return thunder_live_note_on_dry(L, &n); })); break; }
    case Op::DryLive: {   // N3: a live engine for a pad's dry notes (caps2 THUNDER_LIVE_CAP2_DRY_LIVE, hello caps.dryLive). ONE control call, so a note.on sent next runs after it. Always answered by one `dry.live` event, never an err.
      const int pd = c.pad; const bool hadVoice = !c.raw.empty(); const double bpm = c.bpm;
      auto text = std::make_shared<std::string>(); const int kind = hadVoice ? tpa::dryLiveVoice(c.raw, c.raw2, text.get()) : 0;   // parsed outside every lock
      auto res = std::make_shared<tpa::DryLiveRes>();
      const int rc = host_.call([=](thunder_live* L) { return tpa::dryLiveApply(L, pd, hadVoice, kind, *text, bpm, res.get()); }, 10000);
      emit(tpa::dryLiveEvent(pd, rc, rc > -1000 ? *res : tpa::DryLiveRes()));   // (-1000 dropped, -1001 timed out: the task may still be writing res)
      break; }
    case Op::NoteOffDry: { const uint32_t vs = c.voices; const int cut = c.cut ? 1 : 0; check(type, host_.call([=](thunder_live* L) { return thunder_live_note_off_dry(L, vs, cut, at); })); break; }
    case Op::PlayerOpen: {   // N4: always answered by one player.clip
      const Call::Player& p = c.pl; int rc = THUNDER_LIVE_E_ARG;
      if (!p.bad) {
        const int clip = p.clip, ch = p.ch; const int64_t frames = p.frames; const double sr = p.sr;
        rc = !host_.active() ? THUNDER_LIVE_E_STATE : playerRc(host_.call([=](thunder_live* L) { return thunder_live_player_open(L, clip, ch, frames, sr); }, 10000));
        clips_[clip] = rc == 0 ? PlayerClip{p.key, ch} : PlayerClip();
      }
      playerClipEvent(p, rc, false); break; }
    case Op::PlayerData: {   // N4: the header only; answered when its binary message comes (playerBytes)
      playerDrop();
      if (puts_.disarm()) err("put", "player.data while a put chunk is expected (the put header is dropped)");
      phdr_.p = c.pl; phdr_.armed = true; phdr_.font = false; break; }
    case Op::FontOpen: { auto eng = host_.engine(); fontEvent(c.pl, c.pl.bad ? THUNDER_LIVE_E_ARG : !eng ? THUNDER_LIVE_E_STATE : eng->fonts().open(c.pl.key, c.raw, c.pl.n, c.pl.frames), false); break; }   // N5
    case Op::FontData: {   // N5: the header only; answered when its binary message comes (fontBytes)
      playerDrop();
      if (puts_.disarm()) err("put", "font.data while a put chunk is expected (the put header is dropped)");
      phdr_.p = c.pl; phdr_.armed = true; phdr_.font = true; break; }
    case Op::FontClose: { if (auto eng = host_.engine()) check(type, eng->fonts().close(c.pl.key)); break; }
    case Op::Fit: { tpa::FitResult fr; std::string j; host_.fit(lastRev_, fitFlags(), &fr, &j); emit(j); break; }
    case Op::PlayerClose: {
      const int clip = c.pl.clip; if (clip < 0) playerForget(); else clips_[clip] = PlayerClip();
      check(type, host_.call([=](thunder_live* L) { return thunder_live_player_close(L, clip); })); break; }
    case Op::PlayerPlay: {   // N4: the player.pos events come from the core; only a refusal is answered here
      int rc = THUNDER_LIVE_E_ARG;
      if (!c.pl.bad) {
        thunder_live_player_note n; std::memset(&n, 0, sizeof n);
        n.size = sizeof n; n.voice = c.pl.voice; n.clip = c.pl.clip; n.flags = c.pl.flags; n.tag = c.pl.tag; n.from = c.pl.from; n.to = c.pl.to; n.pos = c.pl.pos; n.rate = c.pl.rate; n.gain = c.pl.gain; n.at = at;
        rc = !host_.active() ? THUNDER_LIVE_E_STATE : playerRc(host_.call([=](thunder_live* L) { return thunder_live_player_play(L, &n); }));
      }
      if (rc != 0) playerRefused(c.pl, rc);
      break; }
    case Op::PlayerStop: { const uint32_t vs = c.pl.voices; const double fd = c.pl.fade; check(type, host_.call([=](thunder_live* L) { return thunder_live_player_stop(L, vs, fd, at); })); break; }
    case Op::LiveReady: { if (auto eng = host_.engine()) eng->resendReady(); break; }   // n1/live-pad-note-on: the control thread sends the report within a few ms (the `live.ready` event)
    case Op::NoteOff: { const int tr = c.track, mk = c.n; check(type, host_.call([=](thunder_live* L) { return thunder_live_note_off(L, tr, mk, at); })); break; }
    case Op::Lxp: {   // n1/live-lxp: the engine transposes the KEY FOLLOW instruments (thunder_live_lxp, live.h CAP_LXP); the flag still goes to SongFit (with the cap it gives no `lxp` reason).
      // While the engine is down the value cannot reach it: the page re-sends it after {t:'engine', up:true} (thunder-core-client.js resets lxpSent there), so nothing is kept here for a rebuilt host.
      const int st = c.st; if (host_.active()) check(type, host_.call([=](thunder_live* L) { return thunder_live_lxp(L, st); }));
      const bool on = st != 0; if (on != lxpActive_.load()) { lxpActive_ = on; if (host_.active()) { tpa::FitResult fr; std::string j; host_.fit(lastRev_, fitFlags(), &fr, &j); emit(j); } } break; }
    case Op::PadChop: check("pad.chop", host_.padChop(c.pad, c.loopSecs, c.n, c.pts)); break;
    case Op::LowLat: { const int on = c.mode; check("lowlat.set", host_.call([=](thunder_live* L) { return thunder_live_low_latency(L, on); }, 10000)); break; }
    case Op::IdleFade: { const int s = c.mode; check("idlefade.set", host_.call([=](thunder_live* L) { return thunder_live_idle_fade(L, s); }, 10000)); break; }
    case Op::PdcSet: { const int m = c.mode; check("pdc.set", host_.call([=](thunder_live* L) { return thunder_live_pdc_set(L, m); }, 10000)); break; }
    case Op::Metro: { thunder_live_metro_spec sp; std::memset(&sp, 0, sizeof sp); sp.size = sizeof sp; sp.mode = (uint32_t)c.mode; sp.level = (float)c.v; sp.accent_every = (uint32_t)c.index; check("metro", host_.call([=](thunder_live* L) { return thunder_live_metro(L, &sp); }, 10000)); break; }
    case Op::EngineReset: engineReset(); break;
    case Op::RenderStart: renderStart(c); break;   // n1/native-render
    case Op::RenderCancel: { const bool ok = renders_.cancel(c.rid); reply(c.id, ok ? std::string("\"ok\":true") : std::string("\"ok\":false,\"error\":\"no such render\"")); break; }
    case Op::Play: check(type, host_.play(c.mode, c.row, c.track, c.sect, c.phrase, c.hasLoop, c.y0, c.y1, at, c.hasSeed, c.seed, c.pdc, c.onlyBits, c.hasOnly, c.countIn)); break;
    case Op::Stop: check(type, host_.stop(at)); break;   // H7: also the MIDI clock boxes' transport flag
    case Op::Hold: check(type, host_.call([=](thunder_live* L) { return thunder_live_hold(L, at); })); break;
    case Op::Bpm: { const double v = c.v; check(type, host_.call([=](thunder_live* L) { return thunder_live_bpm(L, v, at); })); break; }
    case Op::Loop: { const int h = c.hasLoop, a = c.y0, b = c.y1; check(type, host_.call([=](thunder_live* L) { return thunder_live_loop(L, h, a, b, at); })); break; }
    case Op::Lead: { const double v = c.v; check(type, host_.call([=](thunder_live* L) { return thunder_live_lead(L, v, at); })); break; }
    case Op::Perf: { const int w = c.what, i = c.index; const double v = c.v; check(type, host_.call([=](thunder_live* L) { return thunder_live_perf(L, w, i, v, at); })); break; }
    case Op::MixSet: { const int t = c.track, k = c.key; const double v = c.v, r = c.ramp; check(type, host_.call([=](thunder_live* L) { return thunder_live_mix_set(L, t, k, v, r, at); })); break; }
    case Op::FxPlan: {   // G5a: plan, then commit at NOW
      auto b = std::make_shared<std::string>(c.raw); const int t = c.track; const double bpm = c.bpm;
      const int rc = host_.call([=](thunder_live* L) { return thunder_live_fx_plan(L, t, b->empty() ? nullptr : (const uint8_t*)b->data(), b->size(), bpm); }, 10000);
      check(type, rc);
      if (rc == 0) check("fx.commit", host_.call([=](thunder_live* L) { return thunder_live_fx_commit(L, t, kNow); }));
      break;
    }
    case Op::FxCommit: { const int t = c.track; check(type, host_.call([=](thunder_live* L) { return thunder_live_fx_commit(L, t, at); })); break; }
    case Op::FxParam: { auto p = std::make_shared<std::array<double, 12>>(); for (int i = 0; i < 12; i++) (*p)[(size_t)i] = c.p[i]; const int t = c.track, s = c.slot; check(type, host_.call([=](thunder_live* L) { return thunder_live_fx_param(L, t, s, p->data(), at); })); break; }
    case Op::MasterConfig: { auto b = std::make_shared<std::string>(c.raw); const int sf = c.safety; check(type, host_.call([=](thunder_live* L) { return thunder_live_master_config(L, b->empty() ? nullptr : (const uint8_t*)b->data(), b->size(), sf); }, 10000)); break; }
    case Op::ChainEdit: {
#ifdef THUNDER_LIVE_F_CHAINS
      auto b = std::make_shared<std::string>(c.raw); check(type, host_.call([=](thunder_live* L) { return thunder_live_chain_edit(L, b->empty() ? nullptr : (const uint8_t*)b->data(), b->size(), at); }));
#else
      check(type, THUNDER_LIVE_E_UNSUPPORTED);
#endif
      break;
    }
    case Op::WavesEdit: { check(type, host_.wavesEdit(c.raw, c.raw2)); break; }   // n1/waves-live-edits (also keeps the stored kit's waves patch in step: LiveHost::wavesEdit)
    case Op::MetersWant: { const double hz = c.hz; check(type, host_.call([=](thunder_live* L) { return thunder_live_meters_want(L, hz); })); break; }
    case Op::ScopeWant: {   // n1/spectrum-tap: a REPLACEMENT state (the page re-sends it after {t:'engine',up:true}); the windows come back as `scope` events (live_events.cpp scopeToJson)
      thunder_live_scope_spec sp; std::memset(&sp, 0, sizeof sp); sp.size = sizeof sp; sp.on = c.st ? 1 : 0; sp.hz = c.hz; sp.frames = c.frames;
      if (!(host_.liveCaps() & THUNDER_LIVE_CAP_SCOPE)) { err(type, "scope.want: this engine has no sample tap (THUNDER_LIVE_CAP_SCOPE)"); break; }
      if (c.scopeTr >= 0) {   // n1/track-analysers: a track's tap (a replacement state per track; E_LIMIT when four other tracks are watched)
        thunder_live_tscope_spec ts; std::memset(&ts, 0, sizeof ts); ts.size = sizeof ts; ts.track = c.scopeTr; ts.on = sp.on; ts.hz = sp.hz; ts.frames = sp.frames;
        check(type, host_.call([=](thunder_live* L) { return thunder_live_track_scope_set(L, &ts); })); break; }
      check(type, host_.call([=](thunder_live* L) { return thunder_live_scope_set(L, &sp); })); break; }
    case Op::MetersSet: {   // M4: a REPLACEMENT state (rate, which records, whose effects); E_BUSY is reported, the page re-sends its state on its next change
      thunder_live_meters_spec sp; std::memset(&sp, 0, sizeof sp);
      sp.size = sizeof sp; sp.kinds = (uint32_t)c.kinds; sp.rate_hz = c.hz; sp.fx_tracks = c.fxTracks; sp.chains_hz = 0; sp.chains_tracks = c.chainsTracks;   // chains_hz 0 = the core's 16 a second
      check(type, host_.call([=](thunder_live* L) { return thunder_live_meters_set(L, &sp); }));
      break;
    }
    case Op::FxValues: {   // M4 (PP): the whole value list of a pump or modular slot, at once. An ask (id) is answered either way; without an id a refusal is an err event
      auto v = std::make_shared<std::vector<double>>(c.vals); const int t = c.track, s = c.slot, k = c.fxKind;
      const int rc = host_.call([=](thunder_live* L) { return thunder_live_fx_values(L, t, s, k, v->data(), (int)v->size(), at); });
      if (c.id >= 0) reply(c.id, fxValuesBody(rc)); else check(type, rc);
      break;
    }
    case Op::FxHold: {   // ML: a pump window's hold (MASTER LEARN, listen band, audition, LIMIT reset); a refusal is an err event
      const int t = c.track, sl = c.slot, k = c.n; const std::string ty = c.kind; const double a = c.vals[0], b = c.vals[1], cc = c.vals[2], d = c.vals[3];
      check(type, host_.call([=](thunder_live* L) { return thunder_live_fx_hold(L, t, sl, ty.c_str(), k, a, b, cc, d); }));
      break;
    }
    case Op::FxTelOn: { const int t = c.track, sl = c.slot, bk = c.frames; const uint32_t m = (uint32_t)c.kinds; const std::string ty = c.kind; check(type, host_.call([=](thunder_live* L) { return thunder_live_fx_tel_on(L, t, sl, ty.c_str(), bk, m); })); break; }   // ML: the reports come as fx.tel events (the poller)
    case Op::FxTelOff: { const int t = c.track, sl = c.slot; check(type, host_.call([=](thunder_live* L) { return thunder_live_fx_tel_off(L, t, sl); })); break; }
    case Op::ChainsTel: { const int on = c.n, t = c.track; const double hz = c.hz; check(type, host_.call([=](thunder_live* L) { return thunder_live_chains_tel(L, on, t, hz); })); break; }   // n1/chains-readouts: the frames come back as chains.tel events from the poller
    case Op::DevList: devList(c.id); break;
    case Op::DevOpen: devOpen(c); break;
    case Op::RecArm: case Op::RecStart: case Op::RecStop: recOp(c); break;
    case Op::Take: takeFetch(c); break;
    case Op::TakeFree: if (io_.input) io_.input->freeTake(c.bufId); break;
    case Op::RtReset: host_.rtReset(); break;
    case Op::RtSnapshot: reply(c.id, "\"ok\":true," + host_.rtSnapshotJson()); break;
    case Op::RecoveryPut: if (rec_) rec_->put(c.raw, (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()); break;   // no reply
    case Op::RecoveryGet: reply(c.id, rec_ ? rec_->getBody() : std::string("\"ok\":false,\"error\":\"there is no recovery copy\"")); break;
    case Op::RecoveryDrop: if (rec_) rec_->drop(); reply(c.id, "\"ok\":true"); break;
    case Op::BufFree: puts_.free(c.bufId); break;
    case Op::BufUse: {
      if (c.kind == "pad" && c.frames == 0) { check("buf.use", host_.padRemove(c.pad)); return; }   // the page's removal: no put, zero frames
      const PutStore::Buf* b = puts_.take(c.bufId);
      if (!b) { err("buf.use", "no put with id " + std::to_string(c.bufId)); return; }
      if (c.kind == "var") { check("buf.use", host_.varSet(c.ii, c.vk, c.vkNum, c.pad, b->data[0].data(), b->frames, b->sr)); return; }
      check("buf.use", host_.padTake(c.pad, b->data[0].data(), b->ch > 1 ? b->data[1].data() : nullptr, b->frames, b->sr));   // audible at the page's pads.commit
      break;
    }
  }
}

// n1/clock-follow: the page's `midi.clkIn` (midi.cfg clockIn) to the core (thunder_live_clock_enable) and to the MIDI reader (clock bytes go to the core, not the page). Called on the session's thread: from midi.cfg,
// from the hello and from rebuild() (a new engine starts with follow off). Without the cap (an old core) nothing changes: the bytes keep going to the page, which follows (SongFit gives `clock-follow` then).
void BridgeSession::applyClockFollow() {
  const bool on = followOn_.load();
  const bool capOk = host_.active() && (host_.liveCaps() & THUNDER_LIVE_CAP_CLOCK_FOLLOW) != 0;
  if (capOk) { const int rc = host_.call([=](thunder_live* L) { return thunder_live_clock_enable(L, on ? 1 : 0); }); if (rc != 0) { err("midi.cfg", "clock follow: the engine refused (" + std::to_string(rc) + ")"); if (io_.midi) io_.midi->setClockIn(false); return; } }
  if (io_.midi) io_.midi->setClockIn(on && capOk);
}

// n1/link-engine: `link.follow` to the live host (the core's thunder_live_link_enable and the audio callback's feed). Without the cap or a Link session in this shell: nothing (the page keeps Link on its own engine).
void BridgeSession::applyLinkFollow() {
  const bool on = linkOn_.load();
  if (!host_.active() || (host_.liveCaps() & THUNDER_LIVE_CAP_LINK_FOLLOW) == 0 || !host_.hasLink()) return;
  const int rc = host_.setLinkFollow(on);
  if (rc != 0) err("link.follow", "the engine refused (" + std::to_string(rc) + ")");
}

void BridgeSession::hello(const Call& h) {
  session_ = h.live;
  // A page saying hello knows of no run: on an engine that was already up (a reload, a web process that died) a song may still play under it. STOP ends it and the MIDI notes (harmless when idle), as the Android shell does.
  if (host_.active()) (void)host_.stop(THUNDER_LIVE_NOW);
  if (!h.live) {   // no N0 test core on the desktop: a hello without `live` is answered without starting anything, and the caps say there is no native audio
    reply(h.id, "\"v\":1,\"core\":\"h6-desktop\",\"host\":\"desktop\",\"caps\":{\"nativeAudio\":false,\"midi\":false,\"link\":false,\"plugins\":false,\"inputs\":false,\"render\":false,\"files\":false,\"engines\":[],\"fx\":[]}");
    announce();
    return;
  }
  std::string e;
  if (!host_.active()) {   // H7: the saved choice (audio.json) is the first output; the page's own dev.open follows after hello and rebuilds only when it differs
    if (io_.settings) { const AudioSettings sv = io_.settings->load(); AudioConfig c; c.outId = sv.out; c.sampleRate = sv.sr; c.bufferFrames = sv.buf; c.exclusive = sv.exclusive; host_.setAudioConfig(c); setWantedOut(sv.out); wantedIn_ = sv.in; }
    else setWantedOut(host_.audioConfig().outId);
  }
  lifeGen_.fetch_add(1);
  if (host_.start(true, &e) < 0) { err("hello", "the live engine did not start: " + e); reply(h.id, "\"err\":" + jsonQuote("live engine did not start: " + e)); return; }
  flag_ = true; lifeGen_.fetch_add(1);
  startPump();
  if (io_.input && !io_.input->isOpen() && !wantedIn_.empty()) { AudioInConfig ic; ic.inId = wantedIn_; ic.sampleRate = (int)host_.sampleRate(); std::string ie; if (io_.input->open(ic, &ie)) setInCfg(ic); }
  const uint32_t caps = host_.liveCaps();
  const uint32_t caps2 = host_.liveCaps2();   // n1/caps2 (live.h CAPS2): each bit becomes a named boolean in `caps` below (bit 0 NOTE_CHOP: noteChop, bit 1 LIVE_PAD: livePad, bit 6 DRY: noteDry, bit 7 DRY_LIVE: dryLive); the raw word is `liveCaps2`
  applyClockFollow();   // a rebuilt engine starts with follow off: the page's setting (`clock.follow`, kept in followOn_) is given to it again
  applyLinkFollow();    // n1/link-engine: the same for `link.follow`
  playerForget(); phdr_.armed = false;   // N4: a new page knows no clip: whatever an earlier one left open goes (its sounds fade out, its memory is freed)
  if (auto eng = host_.engine()) eng->fonts().reset();   // N5: nor any font: they go once the new page's kit plays none of them
  if (caps2 & THUNDER_LIVE_CAP2_PLAYER) host_.call([](thunder_live* L) { return thunder_live_player_close(L, -1); });
  int outLat = 0; long long padBudget = (long long)128 << 20;
  { thunder::JsonDoc d; const std::string st = host_.statusJson(); if (d.parse(st)) outLat = (int)d.root().num("outLat", 0); }
  { thunder::JsonDoc d; const std::string st = host_.statsJson(); if (d.parse(st)) padBudget = (long long)d.root().num("padBudget", (double)padBudget); }
  const double sr = host_.sampleRate();
  char b[512];
  std::snprintf(b, sizeof b, "\"v\":1,\"core\":\"h6-live\",\"sampleRate\":%.0f,\"sr\":%.0f,\"outLat\":%d,\"host\":\"desktop\",\"maxPadBytes\":%lld,\"maxSongBytes\":%lld,\"live\":true,", sr, sr, outLat, padBudget, (long long)16 << 20);
  std::string body = b;
  body += std::string("\"caps\":{\"nativeAudio\":true,\"midi\":") + ((io_.midi && io_.midi->running()) ? "true" : "false") + ",\"link\":false,\"plugins\":false,\"inputs\":" + (io_.input ? "true" : "false") + ",\"devices\":true,\"trackMove\":true,\"rt\":true,\"render\":false,\"files\":false,\"live\":true,\"meters2\":" + ((caps & 0x400) ? "true" : "false") + ",\"notes\":" + ((caps & 0x1000) ? "true" : "false") + ",\"metro\":" + ((caps & 0x2000) ? "true" : "false") + ",\"countIn\":" + ((caps & 0x8000) ? "true" : "false") + ",\"idleFade\":true,\"lowLat\":" + ((caps & 0x100000) ? "true" : "false") + ",\"fxValues\":" + ((caps & 0x800) ? "true" : "false") + ",\"fxHold\":" + ((caps & 0x4000) ? "true" : "false") + ",\"fxState\":" + ((caps & 0x10000) ? "true" : "false") + ",\"clockFollow\":" + ((caps & THUNDER_LIVE_CAP_CLOCK_FOLLOW) ? "true" : "false") + ",\"scope\":" + ((caps & THUNDER_LIVE_CAP_SCOPE) ? "true" : "false") + ",\"scopeTracks\":" + ((caps & THUNDER_LIVE_CAP_SCOPE) ? std::to_string(THUNDER_LIVE_TSCOPE_SLOTS) : std::string("0")) + ",\"padSet\":" + ((caps & THUNDER_LIVE_CAP_PADSET) ? "true" : "false") + ",\"noteOn\":" + ((caps & THUNDER_LIVE_CAP_NOTE_ON) ? "true" : "false") + ",\"noteChop\":" + ((caps2 & 1u) ? "true" : "false") + ",\"livePad\":" + ((caps2 & 2u) ? "true" : "false") + ",\"noteDry\":" + ((caps2 & 64u) ? "true" : "false") + ",\"dryLive\":" + ((caps2 & THUNDER_LIVE_CAP2_DRY_LIVE) ? "true" : "false") + ",\"player\":" + ((caps2 & THUNDER_LIVE_CAP2_PLAYER) ? "true" : "false") + ",\"fonts\":" + ((caps2 & THUNDER_LIVE_CAP2_FONT_MAKE) ? "true" : "false") + ",\"dryFont\":" + ((caps2 & THUNDER_LIVE_CAP2_DRY_SF) ? "true" : "false") + ",\"nativeRender\":" + ((caps2 & THUNDER_LIVE_CAP2_RENDER) ? "true" : "false") + ",\"renderSeed\":" + ((caps2 & THUNDER_LIVE_CAP2_RENDER_SEED) ? "true" : "false") + ",\"wavesEdit\":" + ((caps & THUNDER_LIVE_CAP_WAVES_EDIT) ? "true" : "false") + ",\"chainsTel\":" + ((caps & THUNDER_LIVE_CAP_CHAINS_TEL) ? "true" : "false") + ",\"linkFollow\":" + (((caps & THUNDER_LIVE_CAP_LINK_FOLLOW) && host_.hasLink()) ? "true" : "false") +
          ",\"recoveryPut\":" + (rec_ && rec_->enabled() ? "true" : "false") + ",\"chains\":" + (host_.chainsOn() ? "true" : "false") +
          ",\"stem\":" + ((caps2 & 32) ? "true" : "false") + ",\"sf\":" + ((caps & 8) ? "true" : "false") + ",\"engines\":" + strList(engineList(LiveHost::hasLxr())) + ",\"fx\":[\"tfx\",\"pump\",\"modfx\",\"master\"],\"abi\":1,\"liveCaps\":" + std::to_string(caps) + ",\"liveCaps2\":" + std::to_string(caps2) + "}";
  body += "," + audioBody();
  reply(h.id, body);
  announce();
  if (io_.midi) io_.midi->publish();   // the page learns the MIDI ports right after the hello (the Android shell does the same)
  devEvents(true);
  if (io_.devices && io_.devWatchMs > 0) { std::lock_guard<std::mutex> g(wm_); if (!watch_.joinable() && !watchStop_) watch_ = std::thread([this] {
    // NAT-018: a watcher that throws stops watching (the stream keeps playing); the page is told once, best effort (emit is the host's callback and may throw too)
    if (!tpa::guardedRun("device watcher", &fault_, [this] { devWatch(); })) tpa::guardedRun("device watcher report", nullptr, [this] { err("device watch", fault_.what(), false); });
  }); }
}

// after hello: a recovery copy from last time is announced once (the page asks "Restore unsaved changes?")
void BridgeSession::announce() { if (!rec_) return; const std::string e = rec_->announceEvent(); if (!e.empty()) emit(e); }

void BridgeSession::startPump() {
  std::lock_guard<std::mutex> g(pm_);
  if (pumpRun_ || closing_) return;
  pumpRun_ = true; pumpStop_ = false;
  pump_ = std::thread([this] {
    // NAT-018: a pump that throws ends event delivery: said to the page as a fatal `err` (best effort), not left looking connected
    if (!tpa::guardedRun("event pump", &fault_, [this] { pump(); })) tpa::guardedRun("event pump report", nullptr, [this] { err("event pump", fault_.what(), true); });
  });
}

void BridgeSession::pump() {
  for (;;) {
    { std::unique_lock<std::mutex> lk(pm_); if (pcv_.wait_for(lk, std::chrono::milliseconds(20), [&] { return pumpStop_; })) return; }
    { const std::string rv = renders_.poll(); if (!rv.empty()) emit(rv); }   // n1/native-render: the render job's events (its own thread; the engine may be down)
    if (!host_.active()) continue;
    const std::string ev = host_.drainEvents();
    if (ev.empty()) continue;
    const std::string ld = num(host_.load()), la = num(host_.loadAvg());
    std::string out; size_t i = 0;
    while (i < ev.size()) {
      size_t j = ev.find('\n', i); if (j == std::string::npos) j = ev.size();
      std::string line = ev.substr(i, j - i); i = j + 1;
      if (line.empty()) continue;
      if (line.compare(0, 12, "{\"t\":\"clock\"") == 0 && line.back() == '}') { line.pop_back(); line += ",\"load\":" + ld + ",\"loadAvg\":" + la + "}"; }   // CORE-BRIDGE 7 G9
      if (!out.empty()) out += '\n';
      out += line;
    }
    if (!out.empty()) emit(out);
  }
}

// n1/native-render (CORE-BRIDGE 7.4; render_job.h): the snapshot is made on the engine's control thread (a copy of the pads: a few ms to ~100 ms for a big kit), then the job runs on its own thread.
// The reply says only whether it started; the `render` events carry progress and the end. The file goes to the page's `path` (the Save dialog's answer).
void BridgeSession::renderStart(const Call& c) {
  tpa::RenderSpec spec; const std::string why = tpa::renderSpecFromJson(c.raw, true, &spec);
  auto fail = [&](const std::string& m) { err("render.start", m); reply(c.id, "\"ok\":false,\"rid\":" + std::to_string(c.rid) + ",\"error\":" + jsonQuote(m)); };
  if (!why.empty()) return fail(why);
  if (renders_.busy()) return fail("busy: another render is running");
  struct Box { thunder_live_render_snap* s = nullptr; ~Box() { thunder_live_render_snap_free(s); } };
  auto box = std::make_shared<Box>();   // (shared: a call that times out may still run the task later)
  const int rc = host_.call([box](thunder_live* L) { int r = 0; thunder_live_render_snap* s = thunder_live_render_snap_make(L, &r); thunder_live_render_snap_free(box->s); box->s = s; return r; }, 20000);
  if (rc != 0 || !box->s) return fail("the engine could not snapshot the song (rc " + std::to_string(rc) + (rc == THUNDER_LIVE_E_STATE ? ": no song loaded" : "") + ")");
  thunder_live_render_snap* snap = box->s; box->s = nullptr;
  const std::string e = renders_.start(snap, spec);
  if (!e.empty()) return fail(e);
  reply(c.id, "\"ok\":true,\"rid\":" + std::to_string(spec.rid));
}

// CORE-BRIDGE 7 G13: stop, destroy, create. The page re-sends song, kit and pads when it sees {t:'engine', up:true}.
void BridgeSession::engineReset() { std::string e; rebuild(host_.audioConfig(), &e); }

// H7: the same with another output (dev.open, a lost device): the audio configuration is set between the destroy and the create.
bool BridgeSession::rebuild(const AudioConfig& cfg, std::string* errOut) {
  emit("{\"t\":\"engine\",\"up\":false}");
  const bool was = flag_.load();
  lifeGen_.fetch_add(1);   // the watcher's stall rule: the callbacks stop here on purpose
  host_.shutdown();
  puts_.clear();
  playerForget();   // N4: a new engine has no clips
  host_.setAudioConfig(cfg);
  std::string e;
  if (host_.start(true, &e) < 0) {   // C-2: a definite answer: the engine is down for good until the next reset / hello; the page falls back to its own engine and says so
    const std::string m = "the live engine did not restart: " + e;
    emit("{\"t\":\"engine\",\"up\":false,\"error\":" + jsonQuote(m) + "}");
    err("engine.reset", m, true);
    if (errOut) *errOut = m;
    return false;
  }
  flag_ = was; lifeGen_.fetch_add(1);
  applyClockFollow();   // a new engine starts with follow off, and the page's own `clock.follow` after `engine up` is no change to us (followOn_): given here, as at hello
  applyLinkFollow();
  emit("{\"t\":\"engine\",\"up\":true,\"sr\":" + std::to_string((long long)host_.sampleRate()) + "}");
  return true;
}

// The computer woke: CoreAudio can leave a running stream bound to a route that no longer reaches what is heard (callbacks keep running, the clock advances, nothing is audible: owner, 1 Dec).
// Rebuild the output on the current device, as Settings > Reset audio engine does. Once more after 3 s (the watcher), for an interface that comes back late.
void BridgeSession::noteWake() {
  wakeSecondNs_.store(hostNowNs() + 3000000000LL);
  post("{\"t\":\"dev.rebuild\",\"why\":\"wake\"}");
}

// On the worker: rebuild the output with the configured device (a saved id that is not there falls back to the default inside start()). The page gets the engine events and re-sends song, kit and pads.
void BridgeSession::devRebuild(const std::string& why) {
  if (!session_.load() || !flag_.load()) return;   // no live page yet: hello opens the output
  if (why == "stall" && (host_.callbacks() != stallCb_.load() || lifeGen_.load() != stallGen_.load())) return;   // the callbacks came back, or the output was rebuilt, while this waited: nothing to do
  emit("{\"t\":\"device\",\"reason\":" + jsonQuote(why) + ",\"stopped\":true}");
  std::string e;
  if (rebuild(host_.audioConfig(), &e)) { const LiveHost::AudioInfo b = host_.audioInfo(); emit("{\"t\":\"dev\",\"kind\":\"reopened\",\"which\":\"out\",\"why\":" + jsonQuote(why) + ",\"name\":" + jsonQuote(b.name) + ",\"sr\":" + std::to_string((long long)b.sampleRate) + ",\"buf\":" + std::to_string(b.periodFrames) + "}"); }
}

// ---- H7: audio devices, the input, takes ------------------------------------------------------------------------------------------------------------------------------------------------------------

// The fields every dev reply carries: what is open now.
std::string BridgeSession::audioBody() {
  const LiveHost::AudioInfo a = host_.audioInfo();
  const double sr = a.sampleRate;
  char b[160];
  std::snprintf(b, sizeof b, "\"sr\":%.0f,\"buf\":%d,\"latOut\":%d,\"latHw\":%d", sr, a.periodFrames, a.latencyFrames, a.hardwareLatencyFrames);
  // N4: `exclusive` = what runs; `shared` = exclusive was asked for and is NOT what runs, `why` says why (never silent)
  const bool fell = a.open && a.exclusiveWanted && !a.exclusive;
  std::string o = std::string("\"audio\":{\"open\":") + (a.open ? "true" : "false") + ",\"name\":" + jsonQuote(a.name) + ",\"id\":" + jsonQuote(a.id) + "," + (a.open ? b : "\"sr\":0,\"buf\":0,\"latOut\":0,\"latHw\":0") +
                  ",\"exclusive\":" + ((a.open && a.exclusive) ? "true" : "false") + ",\"shared\":" + (fell ? "true" : "false") + (fell ? ",\"why\":" + jsonQuote(a.why.empty() ? std::string("exclusive mode was not granted") : a.why) : std::string()) + "}";
  if (io_.input && io_.input->isOpen()) {
    const AudioInInfo i = io_.input->info();
    o += ",\"input\":{\"open\":true,\"name\":" + jsonQuote(i.name) + ",\"id\":" + jsonQuote(i.id) + ",\"channels\":" + std::to_string(i.channels) + ",\"sr\":" + std::to_string((long long)i.sampleRate) + ",\"buf\":" + std::to_string(i.periodFrames) + ",\"latIn\":" + std::to_string(i.latencyFrames) + "}";
  } else o += ",\"input\":{\"open\":false}";
  return o;
}

void BridgeSession::devList(int id) {
  const auto devs = io_.devices ? io_.devices->list() : makeNullEnumerator()->list();
  const AudioConfig c = host_.audioConfig();
  reply(id, "\"ok\":true,\"devices\":" + audioDevicesJson(devs) + ",\"out\":" + jsonQuote(wantedOut_.empty() ? c.outId : wantedOut_) + ",\"in\":" + jsonQuote(wantedIn_) + "," + audioBody());
}

// An open input that goes away (or is replaced) while a take runs: the take is ended and kept (the page gets a `rec.done` event with the partial take), then the input closes.
void BridgeSession::closeInputKeepTake(const char* why) {
  if (!io_.input) return;
  if (io_.input->recording()) {
    std::string e; const int tid = io_.input->stop(&e);
    if (tid >= 0) { auto t = io_.input->take(tid); if (t) emit("{\"t\":\"rec.done\",\"take\":" + std::to_string(tid) + ",\"partial\":true,\"why\":" + jsonQuote(why) + ",\"frames\":" + std::to_string((long long)t->frames) + ",\"sr\":" + std::to_string((long long)t->sr) + ",\"nch\":" + std::to_string(t->channels) + "}"); }
  }
  io_.input->close();
}

void BridgeSession::devOpen(const Call& c) {
  auto fail = [&](const std::string& m) { err("dev.open", m); reply(c.id, "\"ok\":false,\"error\":" + jsonQuote(m) + ",\"err\":" + jsonQuote(m)); };
  DevOpenRequest r; r.out = c.devOut; r.in = c.devIn; r.hasIn = c.hasIn; r.sr = c.devSr; r.buf = c.devBuf; r.exclusive = c.devExclusive;
  std::string e;
  if (!validateDevOpen(r, &e)) { fail(e); return; }
  AudioConfig want; want.outId = r.out; want.sampleRate = r.sr; want.bufferFrames = r.buf; want.exclusive = r.exclusive;
  bool rebuilt = false;
  if (!(host_.active() && host_.audioConfig() == want)) {
    if (!rebuild(want, &e)) { reply(c.id, "\"ok\":false,\"error\":" + jsonQuote(e) + ",\"err\":" + jsonQuote(e)); return; }
    rebuilt = true;
  }
  setWantedOut(r.out);
  const LiveHost::OpenNote note = host_.openNote();
  std::string inErr;
  if (io_.input && c.hasIn) {
    wantedIn_ = r.in;
    if (r.in.empty()) { closeInputKeepTake("the input was closed"); setInCfg(AudioInConfig()); }
    else {
      AudioInConfig ic; ic.inId = r.in; ic.sampleRate = (int)host_.sampleRate(); ic.bufferFrames = r.buf;
      const bool same = io_.input->isOpen() && inCfg_.inId == ic.inId && inCfg_.sampleRate == ic.sampleRate && inCfg_.bufferFrames == ic.bufferFrames && !io_.input->lost();
      if (!same) { closeInputKeepTake("the input changed"); if (io_.input->open(ic, &inErr)) setInCfg(ic); else { setInCfg(AudioInConfig()); err("dev.open", "the input did not open: " + inErr); } }
    }
  }   // an input is only opened when the page names one
  if (io_.settings) { AudioSettings sv; sv.out = r.out; sv.in = wantedIn_; sv.sr = r.sr; sv.buf = r.buf; sv.exclusive = r.exclusive; io_.settings->save(sv); }
  std::string body = std::string("\"ok\":true,\"rebuilt\":") + (rebuilt ? "true" : "false") + ",\"fellBack\":" + (note.fellBack ? "true" : "false") + ",\"requested\":" + jsonQuote(note.requested) + "," + audioBody();
  { const LiveHost::AudioInfo ai = host_.audioInfo(); const bool fell = ai.open && ai.exclusiveWanted && !ai.exclusive;   // N4: the same three fields at the top, where the page reads the open result
    body += std::string(",\"exclusive\":") + ((ai.open && ai.exclusive) ? "true" : "false") + ",\"shared\":" + (fell ? "true" : "false");
    if (fell) body += ",\"why\":" + jsonQuote(ai.why.empty() ? std::string("exclusive mode was not granted") : ai.why); }
  if (!inErr.empty()) body += ",\"inError\":" + jsonQuote(inErr);
  reply(c.id, body);
}

void BridgeSession::recOp(const Call& c) {
  auto fail = [&](const std::string& m) { reply(c.id, "\"ok\":false,\"error\":" + jsonQuote(m) + ",\"err\":" + jsonQuote(m)); };
  if (!io_.input) { fail("this shell has no audio input (hello.caps.inputs is false)"); return; }
  std::string e;
  if (c.op == Op::RecArm) {
    if (!io_.input->arm(c.ins, &e)) { fail(e); return; }
    const AudioInInfo i = io_.input->info();
    reply(c.id, "\"ok\":true,\"nch\":" + std::to_string(c.ins.size()) + ",\"inputs\":" + std::to_string(i.channels) + ",\"sr\":" + std::to_string((long long)i.sampleRate) + ",\"latIn\":" + std::to_string(i.latencyFrames));
  } else if (c.op == Op::RecStart) {
    if (!io_.input->start(&e)) { fail(e); return; }
    reply(c.id, "\"ok\":true,\"hostNs\":" + std::to_string((long long)hostNowNs()));
  } else {
    const int tid = io_.input->stop(&e);
    if (tid < 0) { fail(e); return; }
    auto t = io_.input->take(tid);
    reply(c.id, "\"ok\":true,\"take\":" + std::to_string(tid) + ",\"frames\":" + std::to_string((long long)(t ? t->frames : 0)) + ",\"sr\":" + std::to_string((long long)(t ? t->sr : 0)) + ",\"nch\":" + std::to_string(t ? t->channels : 0) +
                 ",\"hostNs0\":" + std::to_string((long long)(t ? t->hostNs0 : 0)) + ",\"latencyFrames\":" + std::to_string(t ? t->latencyFrames : 0) + ",\"gaps\":" + std::to_string((long long)(t ? t->gaps : 0)) + ",\"full\":" + ((t && t->full) ? "true" : "false") + ",\"dropped\":" + std::to_string((unsigned long long)io_.input->dropped()));
  }
}

// `take {take, ch?, off?, n?}`: chunks of base64 float32 as `take.chunk` events {rid, c, off, b}, then the reply {ok, sr, nch, frames, hostNs0, latencyFrames}. At most 64 MiB per call.
void BridgeSession::takeFetch(const Call& c) {
  auto fail = [&](const std::string& m) { reply(c.id, "\"ok\":false,\"error\":" + jsonQuote(m) + ",\"err\":" + jsonQuote(m)); };
  if (!io_.input) { fail("this shell has no audio input"); return; }
  auto t = io_.input->take(c.bufId);
  if (!t) { fail("no take with id " + std::to_string(c.bufId)); return; }
  int c0 = 0, c1 = t->channels;
  c0 = c.takeCh >= 0 ? c.takeCh : 0; c1 = c.takeCh >= 0 ? c.takeCh + 1 : t->channels;
  if (c0 >= t->channels) { fail("take: the take has " + std::to_string(t->channels) + " channels"); return; }
  const int64_t off = c.takeOff < 0 ? 0 : c.takeOff, total = t->frames;
  if (off > total) { fail("take: off is past the end"); return; }
  // D-01: compare against what is left, never add first (takeN can be INT64_MAX: off + takeN would overflow and defeat the guard).
  const int64_t avail = total - off;
  const int64_t n = (c.takeN < 0 || c.takeN > avail) ? avail : c.takeN;
  if (n > ((int64_t)64 << 20) / 4 / (c1 - c0)) { fail("take: at most 64 MiB per call: ask one channel (ch) or a range (off, n)"); return; }
  const int64_t piece = 262144;
  for (int ch = c0; ch < c1; ch++) {
    const std::vector<float>& d = t->data[(size_t)ch];
    for (int64_t o = 0; o < n; o += piece) {
      if (io_.waitDrained && !io_.waitDrained(5000)) { fail("take: the page is not listening (the shell's outbound queue is full)"); return; }   // P2-6: back-pressure on the worker
      const int64_t m = std::min<int64_t>(piece, n - o);
      std::string b64 = base64Encode(reinterpret_cast<const uint8_t*>(d.data() + off + o), (size_t)m * 4);
      emit("{\"t\":\"take.chunk\",\"rid\":" + std::to_string(c.id) + ",\"c\":" + std::to_string(ch - c0) + ",\"off\":" + std::to_string((long long)o) + ",\"b\":\"" + b64 + "\"}");
    }
  }
  reply(c.id, "\"ok\":true,\"sr\":" + std::to_string((long long)t->sr) + ",\"nch\":" + std::to_string(c1 - c0) + ",\"frames\":" + std::to_string((long long)n) + ",\"hostNs0\":" + std::to_string((long long)t->hostNs0) + ",\"latencyFrames\":" + std::to_string(t->latencyFrames));
}

// After hello: what the saved choice could not give. A device that is gone is said once; the default plays and the page decides whether to forget the choice.
void BridgeSession::devEvents(bool initial) {
  (void)initial;
  const LiveHost::OpenNote n = host_.openNote();
  if (n.fellBack) emit("{\"t\":\"dev\",\"kind\":\"lost\",\"which\":\"out\",\"id\":" + jsonQuote(n.requested) + ",\"fellBack\":true,\"name\":" + jsonQuote(n.actualName) + "}");
  if (io_.input && !wantedIn_.empty() && !io_.input->isOpen()) emit("{\"t\":\"dev\",\"kind\":\"lost\",\"which\":\"in\",\"id\":" + jsonQuote(wantedIn_) + "}");
}

// Hot-plug, the page's way of life: the watcher (its own thread) lists the devices, tells the page when the list changed and asks the worker (a `dev.fallback` message) to act when the open output or input is gone.
void BridgeSession::devWatch() {
  bool first = true; bool wantedBackSent = false; std::string lastDefOut;
  // STALL (owner, 1 Dec, MacBook: closing the lid on power stops the stream, no `stopped` notification, the Mac stays awake, so neither the lost-device rule nor the wake rebuild acts):
  // an output that is open and not lost, has run since the watcher began, and whose callback count has not moved for stallMs is rebuilt, as Reset audio engine does. A rebuild that does not
  // bring the callbacks back is tried again after 5, 10, 15 s... (at most 6 times; a callback seen resets it).
  uint64_t cbLast = host_.callbacks(); bool cbSeen = false; int64_t cbAtNs = hostNowNs(), tickAtNs = cbAtNs, stallNextNs = 0; int stallTries = 0; uint32_t genLast = lifeGen_.load();
  for (;;) {
    { std::unique_lock<std::mutex> lk(wm_); if (wcv_.wait_for(lk, std::chrono::milliseconds(io_.devWatchMs), [&] { return watchStop_; })) return; }
    if (!io_.devices) continue;
    const auto devs = io_.devices->list();
    const std::string js = audioDevicesJson(devs);
    if (js != lastDevList_) { if (!first) emit("{\"t\":\"dev\",\"kind\":\"changed\",\"devices\":" + js + "}"); lastDevList_ = js; }
    first = false;
    const int64_t wokeNs = hostNowNs();   // from here on only the host's lock can make this round wait (the device list above may be slow by itself: that is not a reason to skip the stall rule)
    // the system default output changed while the app follows it: the stream is rebuilt on the new one (miniaudio's own re-route has not been enough: owner, 1 Dec). Also the wake's second pass.
    { std::string defOut; for (const auto& d : devs) if (d.isDefaultOut && !d.outId.empty()) { defOut = d.outId; break; }
      const bool follows = host_.audioConfig().outId.empty() && host_.active() && flag_.load();
      if (follows && !lastDefOut.empty() && !defOut.empty() && defOut != lastDefOut) post("{\"t\":\"dev.rebuild\",\"why\":\"default\"}");
      if (!defOut.empty()) lastDefOut = defOut;
      const int64_t due = wakeSecondNs_.load();
      if (due && hostNowNs() >= due) { wakeSecondNs_.store(0); if (host_.active() && flag_.load()) post("{\"t\":\"dev.rebuild\",\"why\":\"wake\"}"); } }
    const LiveHost::AudioInfo a = host_.audioInfo();
    if (io_.stallMs > 0) {
      const int64_t now = hostNowNs(); const uint64_t cb = host_.callbacks(); const uint32_t gen = lifeGen_.load();
      // not a stall: the watcher itself did not run (the computer slept: the wake rebuild acts), this round waited on a lock for over 0.5 s (a rebuild holds the host), or the output was opened or rebuilt since the last look
      const bool skip = now - tickAtNs > ((int64_t)io_.devWatchMs + 2000) * 1000000LL || now - wokeNs > 500000000LL || gen != genLast; tickAtNs = now; genLast = gen;
      const bool on = flag_.load() && host_.active() && a.open && !a.lost;
      if (cb != cbLast) { cbLast = cb; cbAtNs = now; if (on) { cbSeen = true; stallTries = 0; stallNextNs = 0; } }
      else if (!on || skip) cbAtNs = now;
      else if (cbSeen && stallTries < 6 && now >= stallNextNs && now - cbAtNs >= (int64_t)io_.stallMs * 1000000LL) {
        stallTries++; stallNextNs = now + (int64_t)stallTries * 5000000000LL; cbAtNs = now;
        stallCb_.store(cb); stallGen_.store(gen);   // the worker rebuilds only if nothing moved while the request waited in its queue
        post("{\"t\":\"dev.rebuild\",\"why\":\"stall\"}");
      }
    }
    bool gone = false;
    auto hasOut = [&](const std::string& id) { for (const auto& d : devs) if (d.outId == id && d.outputs > 0) return true; return false; };
    auto hasIn = [&](const std::string& id) { for (const auto& d : devs) if (d.inId == id && d.inputs > 0) return true; return false; };
    if (flag_.load() && a.open && (a.lost || (!a.id.empty() && !hasOut(a.id)))) gone = true;
    std::string wantOut, inId;   // NAT-035: one snapshot of the worker-owned selection per round
    { std::lock_guard<std::mutex> g(selM_); wantOut = wantedOut_; inId = inCfg_.inId; }
    if (io_.input && io_.input->isOpen() && (io_.input->lost() || (!inId.empty() && !hasIn(inId)))) gone = true;
    if (gone) { std::string m = "{\"t\":\"dev.fallback\"}"; post(m); }
    // the wanted output came back while another plays: said once, never switched (a switch would stop the music)
    const bool backNow = a.open && !wantOut.empty() && a.id != wantOut && hasOut(wantOut);
    if (backNow && !wantedBackSent) { emit("{\"t\":\"dev\",\"kind\":\"changed\",\"wantedBack\":\"out\",\"id\":" + jsonQuote(wantOut) + "}"); wantedBackSent = true; }
    if (!backNow) wantedBackSent = false;
  }
}

// On the worker: act on a lost output or input. The output falls back to the system default (the page is told: `dev` lost, `device` stream stopped, then the engine events of the rebuild, then `dev` reopened);
// the input is closed (a running take ends and is kept).
void BridgeSession::devFallback() {
  const auto devs = io_.devices ? io_.devices->list() : makeNullEnumerator()->list();
  auto hasOut = [&](const std::string& id) { for (const auto& d : devs) if (d.outId == id && d.outputs > 0) return true; return false; };
  auto hasIn = [&](const std::string& id) { for (const auto& d : devs) if (d.inId == id && d.inputs > 0) return true; return false; };
  if (io_.input && io_.input->isOpen() && (io_.input->lost() || (!inCfg_.inId.empty() && !hasIn(inCfg_.inId)))) {
    const std::string id = inCfg_.inId;
    closeInputKeepTake("the input device went away");
    emit("{\"t\":\"dev\",\"kind\":\"lost\",\"which\":\"in\",\"id\":" + jsonQuote(id) + "}");
  }
  const LiveHost::AudioInfo a = host_.audioInfo();
  if (flag_.load() && a.open && (a.lost || (!a.id.empty() && !hasOut(a.id)))) {
    emit("{\"t\":\"dev\",\"kind\":\"lost\",\"which\":\"out\",\"id\":" + jsonQuote(a.id) + ",\"name\":" + jsonQuote(a.name) + "}");
    AudioConfig c = host_.audioConfig(); c.outId.clear(); c.bufferFrames = 0;   // the system default; the old rate is asked again (converted if the new device runs at another)
    emit("{\"t\":\"device\",\"reason\":\"stream\",\"stopped\":true}");
    std::string e;
    if (rebuild(c, &e)) { const LiveHost::AudioInfo b = host_.audioInfo(); emit("{\"t\":\"dev\",\"kind\":\"reopened\",\"which\":\"out\",\"name\":" + jsonQuote(b.name) + ",\"sr\":" + std::to_string((long long)b.sampleRate) + ",\"buf\":" + std::to_string(b.periodFrames) + ",\"fellBack\":true}"); }
  }
}

}  // namespace tpd
