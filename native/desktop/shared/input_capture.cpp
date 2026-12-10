#include "input_capture.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>

#include "host_clock.h"
#include "thread_fault.h"
#include "text_util.h"

namespace tpd {

// THE CAPTURE THREAD'S CALLBACK. A ring push and a counter: no lock, no allocation, no system call, no log (the clock is read by the OS layer before it calls).
// The stream's frame-0 time is the Electron helper's rule (io/src/thunder_io.cc OnCapture; F-review of H7): a callback at `hostNs` delivers frames that END there, so frame 0 was at
// hostNs - (f0 + frames) / rate if this callback was on time. A late callback only makes that figure later, so the LOWER envelope is kept, let up by 100 ppm of the elapsed time so it follows a
// device clock that runs slower than the host's. One buffer of bias and the long-take drift of a fixed start time are both gone.
void InputCapture::onCapture(void* user, const float* data, int frames, int channels, int64_t hostNs) {
  InputCapture* s = static_cast<InputCapture*>(user);
  const uint64_t f0 = s->frame_.load(std::memory_order_relaxed);
  if (frames > 0 && s->rate_ > 0) {
    const int64_t measured = hostNs - (int64_t)((double)(f0 + (uint64_t)frames) * 1e9 / s->rate_);
    if (!s->stamped_) { s->startNs_.store(measured, std::memory_order_release); s->stamped_ = true; }
    else { const int64_t est = s->startNs_.load(std::memory_order_relaxed) + (hostNs - s->lastNs_) / 10000; s->startNs_.store(measured < est ? measured : est, std::memory_order_release); }
    s->lastNs_ = hostNs;
  }
  if (channels == (int)s->ring_.channels()) { if (!s->ring_.put(f0, data, (uint32_t)frames)) s->dropped_.fetch_add((uint64_t)frames, std::memory_order_relaxed); }
  s->frame_.store(f0 + (uint64_t)frames, std::memory_order_relaxed);
}

bool InputCapture::open(const AudioInConfig& cfg, std::string* err) {
  close();
  std::lock_guard<std::mutex> g(m_);
  auto in = factory_ ? factory_() : nullptr;
  if (!in) { if (err) *err = "no audio input available"; return false; }
  AudioInInfo inf;
  frame_.store(0); startNs_.store(0); dropped_.store(0); nextFrame_ = 0;
  // the ring is made first with a channel count the open will confirm: open() tells the channels before the stream starts, the callback is only called after start()
  std::string e;
  if (!in->open(cfg, &InputCapture::onCapture, this, &inf, &e)) { if (err) *err = e.empty() ? "the input did not open" : e; return false; }
  if (inf.channels <= 0 || inf.sampleRate <= 0 || !ring_.init((uint32_t)inf.channels, (size_t)inf.sampleRate)) { in->close(); if (err) *err = "could not set up the input buffer"; return false; }
  rate_ = inf.sampleRate; stamped_ = false; lastNs_ = 0; lastLatPollNs_ = 0; latSmooth_.reset();   // read by the capture thread only, which starts below
  std::string se;
  if (!in->start(&se)) { in->close(); ring_.free_(); if (err) *err = se.empty() ? "the input did not start" : se; return false; }
  info_ = inf; in_ = std::move(in);
  chans_.clear(); peaks_.clear(); recording_ = false; cur_.reset(); drainFailed_ = false; drainError_.clear();
  run_ = true;
  try {   // NAT-030: the drain worker is part of the open; without it the stream is closed again and open() answers false, as for any other failure
    tpa::threadFaultPoint();
    th_ = std::thread([this] { try { drain(); } catch (...) { std::lock_guard<std::mutex> g(m_); failLocked("capture drain failed"); } });
  } catch (const std::exception& ex) {
    run_ = false;
    std::unique_ptr<AudioIn> dead = std::move(in_);
    if (dead) dead->close();   // no capture callback after this (the callback never takes m_)
    ring_.free_(); info_ = AudioInInfo(); chans_.clear(); peaks_.clear();
    if (err) *err = std::string("the input's drain worker could not start: ") + ex.what();
    return false;
  }
  return true;
}

void InputCapture::close() {
  std::unique_ptr<AudioIn> in;
  { std::lock_guard<std::mutex> g(m_); in = std::move(in_); }
  if (in) in->close();   // no capture callback after this
  run_ = false;
  if (th_.joinable()) th_.join();
  std::lock_guard<std::mutex> g(m_);
  ring_.free_(); recording_ = false; cur_.reset(); chans_.clear(); peaks_.clear(); info_ = AudioInInfo();
}

bool InputCapture::isOpen() const { std::lock_guard<std::mutex> g(m_); return in_ != nullptr; }
bool InputCapture::lost() const { std::lock_guard<std::mutex> g(m_); return in_ && in_->lost(); }
AudioInInfo InputCapture::info() const { std::lock_guard<std::mutex> g(m_); return info_; }
uint32_t InputCapture::availableFrames() const { std::lock_guard<std::mutex> g(m_); return in_ ? (uint32_t)ring_.framesWaiting() : 0; }
bool InputCapture::armed() const { std::lock_guard<std::mutex> g(m_); return !chans_.empty(); }
bool InputCapture::recording() const { std::lock_guard<std::mutex> g(m_); return recording_; }

bool InputCapture::arm(const std::vector<int>& chans, std::string* err) {
  std::lock_guard<std::mutex> g(m_);
  if (!in_) { if (err) *err = "no input is open (dev.open with an input first)"; return false; }
  if (chans.empty() || chans.size() > 64) { if (err) *err = "rec.arm: ins must list 1..64 channels"; return false; }
  for (int c : chans) if (c < 0 || c >= info_.channels) { if (err) *err = "rec.arm: the input has " + std::to_string(info_.channels) + " channels, not channel " + std::to_string(c); return false; }
  if (recording_) { if (err) *err = "a take is running"; return false; }
  chans_ = chans; peaks_.assign(chans.size(), 0.f);
  return true;
}

bool InputCapture::start(std::string* err) {
  std::lock_guard<std::mutex> g(m_);
  if (!in_ || chans_.empty()) { if (err) *err = "rec.start: arm first"; return false; }
  if (recording_) { if (err) *err = "a take is already running"; return false; }
  auto t = std::make_shared<Take>();
  t->id = nextId_++; t->sr = info_.sampleRate; t->channels = (int)chans_.size(); t->latencyFrames = info_.latencyFrames; t->data.assign(chans_.size(), std::vector<float>());
  cur_ = t; recording_ = true; takeFull_ = false;
  pollLatencyLocked(hostNowNs());   // REC (c): a fresh figure for this take (when the OS gives timestamps; otherwise the latency stays what open() said)
  t->latencyFrames = info_.latencyFrames;
  curFrame0_ = UINT64_MAX;   // the drain sets it at the first frame it sees
  return true;
}

int InputCapture::stop(std::string* err) {
  std::lock_guard<std::mutex> g(m_);
  if (!recording_ || !cur_) { if (err) *err = "rec.stop: no take is running"; return -1; }
  // frames the capture thread had already queued when the stop came belong to the take: take them here, under m_ (the drain thread cannot be taking meanwhile), up to the count queued now
  // (NAT-004). A failure in that drain marks the take failed; it is still published.
  if (!drainFailed_) {
    try { std::vector<float> buf; size_t left = ring_.framesWaiting(); while (left > 0) { const uint32_t n = drainLocked(buf, left); if (n == 0) break; left -= std::min<size_t>(left, n); } }
    catch (const std::exception& ex) { failLocked(ex.what()); }
    catch (...) { failLocked("capture drain failed"); }
  }
  recording_ = false;
  const int64_t startNs = curFrame0_ == UINT64_MAX ? startNs_.load(std::memory_order_acquire) : curStartNs_;   // the stream's frame-0 time as it stood when the take began
  const double lat = (double)cur_->latencyFrames;
  const uint64_t f0 = curFrame0_ == UINT64_MAX ? 0 : curFrame0_;
  cur_->hostNs0 = startNs + (int64_t)(((double)f0 - lat) * 1e9 / (info_.sampleRate > 0 ? info_.sampleRate : 48000.0));
  cur_->full = takeFull_;
  if (drainFailed_ && !cur_->failed) { cur_->failed = true; cur_->error = drainError_; }
  takes_[cur_->id] = cur_;
  const int id = cur_->id;
  cur_.reset();
  return id;
}

std::shared_ptr<const Take> InputCapture::take(int id) const { std::lock_guard<std::mutex> g(m_); auto it = takes_.find(id); return it == takes_.end() ? nullptr : it->second; }
void InputCapture::freeTake(int id) { std::lock_guard<std::mutex> g(m_); takes_.erase(id); }

std::vector<float> InputCapture::readPeaks() { std::lock_guard<std::mutex> g(m_); std::vector<float> p = peaks_; std::fill(peaks_.begin(), peaks_.end(), 0.f); return p; }

// One pass over what the ring holds now (m_ held by the caller): up to `maxFrames` frames, peaks, and the take. Returns the frames consumed. May throw (allocation): the callers catch.
uint32_t InputCapture::drainLocked(std::vector<float>& buf, size_t maxFrames) {
  const int ch = (int)ring_.channels();
  const size_t waiting = ring_.framesWaiting();
  if (waiting == 0 || maxFrames == 0) return 0;
  const uint32_t want = (uint32_t)std::min<size_t>(std::min<size_t>(waiting, maxFrames), 48000);
  buf.resize((size_t)want * (size_t)ch);
  uint64_t f0 = 0;
  const uint32_t got = ring_.take(buf.data(), want, &f0);
  if (got == 0) return 0;
  // a gap: the capture thread dropped callbacks between the last frame we saw and this one. A take is filled with silence for it, in place, but only if the silence fits under the take cap:
  // the cap is checked BEFORE anything grows (NAT-001), so a long stall cannot allocate past it. Omitted gap frames are already counted by dropped(), not again in `lost`.
  if (f0 > nextFrame_ && recording_ && cur_ && !takeFull_ && curFrame0_ != UINT64_MAX) {
    const uint64_t gap = f0 - nextFrame_;
    const uint64_t perFrame = (uint64_t)chans_.size() * 4u;
    const uint64_t used = (uint64_t)cur_->frames * perFrame;
    const uint64_t room = maxTakeBytes_ > 0 && (uint64_t)maxTakeBytes_ > used ? ((uint64_t)maxTakeBytes_ - used) / (perFrame ? perFrame : 1) : 0;
    cur_->gaps++;
    if (gap > room) { takeFull_ = true; cur_->full = true; }
    else {
      if (drainFault_) drainFault_();
      for (auto& d : cur_->data) d.insert(d.end(), (size_t)gap, 0.f);
      cur_->frames += (int64_t)gap;
    }
  }
  nextFrame_ = f0 + got;
  for (size_t k = 0; k < chans_.size(); k++) {
    const int c = chans_[k]; float pk = peaks_[k];
    for (uint32_t i = 0; i < got; i++) { const float v = std::fabs(buf[(size_t)i * (size_t)ch + (size_t)c]); if (v > pk) pk = v; }
    peaks_[k] = pk;
  }
  if (recording_ && cur_ && takeFull_) { cur_->lost += (int64_t)got; }   // a full take stops growing; the frames that no longer fit are counted
  else if (recording_ && cur_) {
    if (curFrame0_ == UINT64_MAX) { curFrame0_ = f0; curStartNs_ = startNs_.load(std::memory_order_acquire); }
    const int64_t bytes = (cur_->frames + (int64_t)got) * (int64_t)chans_.size() * 4;
    if (bytes > maxTakeBytes_) { takeFull_ = true; cur_->full = true; cur_->lost += (int64_t)got; }
    else {
      if (drainFault_) drainFault_();
      for (size_t k = 0; k < chans_.size(); k++) {
        auto& d = cur_->data[k]; const size_t o = d.size(); d.resize(o + got);
        const int c = chans_[k];
        for (uint32_t i = 0; i < got; i++) d[o + i] = buf[(size_t)i * (size_t)ch + (size_t)c];
      }
      cur_->frames += (int64_t)got;
    }
  }
  return got;
}

// A failure in the drain (an allocation, in practice): the take stops growing and is marked failed (it stays stop()-able with what it holds), the error is kept, the thread ends. m_ held.
void InputCapture::failLocked(const char* what) noexcept {
  drainFailed_ = true; takeFull_ = true;
  try { drainError_ = what ? what : "capture drain failed"; } catch (...) {}
  if (cur_) { cur_->full = true; cur_->failed = true; try { cur_->error = drainError_; } catch (...) {} }
}

void InputCapture::drain() {
  std::vector<float> buf;
  while (run_.load()) {
    uint32_t got = 0;
    {
      std::lock_guard<std::mutex> g(m_);
      if (!in_) break;
      try { got = drainLocked(buf, 48000); }
      catch (const std::exception& ex) { failLocked(ex.what()); return; }
      catch (...) { failLocked("capture drain failed"); return; }
    }
    if (got == 0) std::this_thread::sleep_for(std::chrono::milliseconds(4));
    try { std::lock_guard<std::mutex> g(m_); if (in_) { const int64_t now = hostNowNs(); if (now - lastLatPollNs_ >= 1000000000LL) pollLatencyLocked(now); } } catch (...) {}   // REC (c): about once a second, here on the drain thread, never on the capture callback
    try { emitRec(); } catch (...) {}   // a throwing host callback must not end the process either
  }
}

// REC (c): the input latency from the OS's capture timestamp (input_latency.h), smoothed (median of the last 5 polls) into info_.latencyFrames, which the dev / rec.arm replies and the next take read. m_ held.
// A device that gives no timestamp (AudioIn::captureTimestamp false, the default) or one the figures of which do not add up leaves the value as open() set it (0 on Android, the interface's own delay on the desktop).
void InputCapture::pollLatencyLocked(int64_t nowNs) {
  lastLatPollNs_ = nowNs;
  if (!in_) return;
  int64_t pos = 0, tns = 0;
  if (!in_->captureTimestamp(&pos, &tns)) return;
  const int v = inputLatencyFrames(startNs_.load(std::memory_order_acquire), nowNs, pos, tns, info_.deviceRate > 0 ? info_.deviceRate : info_.sampleRate, info_.sampleRate);
  if (v < 0) return;
  latSmooth_.push(v);
  info_.latencyFrames = latSmooth_.value();
}

// ~15 a second while armed: {t:'rec', pk:[per armed channel], frames:N (of the take so far), rec:bool, full:bool, dropped:N}
void InputCapture::emitRec() {
  if (!emit_) return;
  const int64_t now = hostNowNs();
  if (now - lastEmitNs_ < 66000000LL) return;
  std::string js;
  { std::lock_guard<std::mutex> g(m_);
    if (chans_.empty() || !in_) return;
    lastEmitNs_ = now;
    js = "{\"t\":\"rec\",\"pk\":[";
    for (size_t k = 0; k < peaks_.size(); k++) { char b[32]; std::snprintf(b, sizeof b, "%s%.4f", k ? "," : "", (double)peaks_[k]); js += b; peaks_[k] = 0.f; }
    js += std::string("],\"frames\":") + std::to_string(cur_ ? (long long)cur_->frames : 0LL) + ",\"rec\":" + (recording_ ? "true" : "false") + (drainFailed_ ? ",\"error\":true" : "") + ",\"full\":" + (takeFull_ ? "true" : "false") + ",\"dropped\":" + std::to_string((unsigned long long)dropped_.load()) + "}";
  }
  emit_(js);
}

}  // namespace tpd
