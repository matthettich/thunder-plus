// n1/desktop-link: see link_session.h.
#include "link_session.h"

#include <chrono>
#include <cmath>
#include <algorithm>
#include <cstdio>

namespace tpd {

namespace {
std::string num(double v) { if (!std::isfinite(v)) return "0"; char b[40]; std::snprintf(b, sizeof b, "%.17g", v); return b; }
const char* tf(bool b) { return b ? "true" : "false"; }
double epochMs() { return std::chrono::duration<double, std::milli>(std::chrono::system_clock::now().time_since_epoch()).count(); }
std::string stateJson(bool enabled, const LinkSnap& s) {
  return std::string("{\"available\":true,\"enabled\":") + tf(enabled) + ",\"sync\":" + tf(s.sync) + ",\"peers\":" + std::to_string(s.peers) + ",\"tempo\":" + num(s.tempo) + ",\"playing\":" + tf(s.playing) + ",\"playAt\":" + num(s.playAtUs) + "}";
}
}  // namespace

LinkSession::LinkSession(std::unique_ptr<ILinkBackend> be, Push push, int pollMs, std::function<double()> hostNowMs)
    : be_(std::move(be)), push_(std::move(push)), pollMs_(pollMs), hostNowMs_(hostNowMs ? std::move(hostNowMs) : std::function<double()>(epochMs)) {
  if (pollMs_ > 0) poll_ = std::thread([this] { pollLoop(); });
}

LinkSession::~LinkSession() {
  { std::lock_guard<std::mutex> g(pm_); stop_ = true; }
  pcv_.notify_all();
  if (poll_.joinable()) poll_.join();
  std::lock_guard<std::mutex> g(m_);
  if (on_) { be_->enable(false); on_ = false; }   // joins Link's threads before the process goes
}

void LinkSession::pollLoop() {
  for (;;) {
    { std::unique_lock<std::mutex> lk(pm_); if (pcv_.wait_for(lk, std::chrono::milliseconds(pollMs_), [&] { return stop_; })) return; }
    tick();
  }
}

void LinkSession::tick() { std::lock_guard<std::mutex> g(m_); tickLocked(); }

void LinkSession::tickLocked() {
  if (!on_) return;
  LinkSnap s;
  try { s = be_->snapshot(kLinkQuantum); } catch (...) { return; }
  push_("thunder:link-time", "{\"beat\":" + num(s.beat) + ",\"phase\":" + num(s.phase) + ",\"tempo\":" + num(s.tempo) + ",\"at\":" + num(s.nowUs) + ",\"hostNow\":" + num(hostNowMs_()) + "}");
  peersA_.store(s.peers, std::memory_order_relaxed); syncA_.store(s.sync, std::memory_order_relaxed);   // n1/link-engine: for the audio side
  // n1/link-tempo-reapply: a just-enabled Link can put its first session's tempo back (macOS CI saw setTempo(111) read 97.5). Alone, within the first second after enable, if the session's tempo is not the one
  // the app last set, commit it once more. With peers, Link's session tempo wins (as under Electron): the pending re-apply is dropped. Control thread only (the poll thread / the page's calls, under m_).
  if (reapply_) {
    if (s.peers > 0 || s.nowUs - enableUs_ > kReapplyWindowUs) reapply_ = false;
    else if (wantTempo_ >= 20 && std::fabs(s.tempo - wantTempo_) > 0.01) {
      reapply_ = false;
      if (be_->setTempo(wantTempo_)) { try { s = be_->snapshot(kLinkQuantum); } catch (...) {} }
    }
  }
  if (!haveLast_ || s.peers != last_.peers || s.playing != last_.playing || s.playAtUs != last_.playAtUs || s.sync != last_.sync || std::fabs(s.tempo - last_.tempo) > 1e-6) {
    last_ = s; haveLast_ = true; push_("thunder:link-state", stateJson(true, s));
  }
}

bool LinkSession::enable(bool on, double bpm) {
  std::lock_guard<std::mutex> g(m_);
  on_ = on; haveLast_ = false; onA_.store(on, std::memory_order_release);
  wantTempo_ = 0; reapply_ = false;
  if (on && bpm >= 20 && be_->setTempo(bpm)) wantTempo_ = bpm;
  be_->enable(on);
  if (on) { if (wantTempo_ >= 20) { reapply_ = true; enableUs_ = be_->nowUs(); } tickLocked(); }
  else { LinkSnap z; push_("thunder:link-state", stateJson(false, z)); }
  return on_;
}

bool LinkSession::sync(bool on) { std::lock_guard<std::mutex> g(m_); be_->startStopSync(on); syncA_.store(on, std::memory_order_relaxed); if (on_) tickLocked(); return on; }
bool LinkSession::setTempo(double bpm) {
  std::lock_guard<std::mutex> g(m_);
  if (!std::isfinite(bpm)) return false;
  const bool ok = be_->setTempo(bpm);
  if (ok) wantTempo_ = bpm;   // n1/link-tempo-reapply: the tempo the app last set
  return ok;
}
double LinkSession::start(double atUs, bool sync) {
  std::lock_guard<std::mutex> g(m_);
  // D-07: a finite but huge time is a float->int64 cast UB in the backend; 9e15 us (~285 years) is the clamp
  const double t = std::isfinite(atUs) && atUs > 0 ? std::min(atUs, 9e15) : be_->nowUs() + 100000;
  be_->start(t, kLinkQuantum, sync);
  if (on_) tickLocked();
  return t;
}
bool LinkSession::stop() { std::lock_guard<std::mutex> g(m_); be_->stop(); if (on_) tickLocked(); return true; }
double LinkSession::now() { std::lock_guard<std::mutex> g(m_); return be_->nowUs(); }
void LinkSession::off() { bool wasOn; { std::lock_guard<std::mutex> g(m_); wasOn = on_; } if (wasOn) enable(false, 0); }
bool LinkSession::enabled() const { std::lock_guard<std::mutex> g(m_); return on_; }

// n1/link-engine: AUDIO. Link's beat at the moment `frame` is heard: Link's clock now (the callback's), through the filter, plus the output latency (Link's own rule for an audio callback).
bool LinkSession::audioSample(int64_t frame, double latencyUs, LinkAudioSample* out) {
  if (!onA_.load(std::memory_order_acquire)) { filt_.reset(); return false; }
  const double now = be_->audioNowUs();
  if (!(now > 0)) return false;
  filt_.add(frame, now);
  const double at = filt_.usAt(frame) + (latencyUs > 0 ? latencyUs : 0);
  double tempo = 0, beat = 0, playBeat = 0; bool playing = false;
  if (!be_->audioCapture(at, kLinkQuantum, &tempo, &beat, &playing, &playBeat)) return false;
  if (!std::isfinite(beat) || !std::isfinite(playBeat) || !(tempo >= 20 && tempo <= 999)) return false;
  out->frame = frame; out->beat = beat; out->tempo = tempo; out->playBeat = playBeat; out->playing = playing;
  out->peers = peersA_.load(std::memory_order_relaxed); out->sync = syncA_.load(std::memory_order_relaxed);
  return true;
}

void LinkSession::audioRequest(int kind, int64_t frame, bool play, double latencyUs) {
  if (!onA_.load(std::memory_order_acquire) || !filt_.ready()) return;
  const double at = filt_.usAt(frame) + (latencyUs > 0 ? latencyUs : 0);
  if (kind == 1) be_->audioStart(at, kLinkQuantum, peersA_.load(std::memory_order_relaxed) == 0, play);
  else if (kind == 2) be_->audioStop(at);
}

}  // namespace tpd
