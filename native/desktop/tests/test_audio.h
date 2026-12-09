// A hand-driven AudioOut for tests: nothing runs until tick().
#ifndef TPD_TEST_AUDIO_H
#define TPD_TEST_AUDIO_H
#include <atomic>
#include <chrono>
#include <mutex>
#include "audio_devices.h"
#include "live_host.h"
class ManualOut : public tpd::AudioOut {
 public:
  explicit ManualOut(double sr = 48000) : sr_(sr) {}
  bool open(Callback cb, void* user, double* sr, std::string*) override { cb_ = cb; user_ = user; *sr = sr_; open_ = true; return true; }
  bool start(std::string*) override { started_ = true; return true; }
  // TSan triage: like a real backend (ma_device_uninit / the stream's stop join the audio thread) close() returns only when no callback is still inside tick(): cbm_ is held across the callback.
  void close() override { std::lock_guard<std::mutex> g(cbm_); started_ = false; open_ = false; }
  int state() const override { return started_ ? 3 : 0; }
  // one callback of `frames` frames; returns the interleaved block
  std::vector<float> tick(int frames) {
    std::vector<float> b((size_t)frames * 2, 0.f);
    std::lock_guard<std::mutex> g(cbm_);
    if (cb_ && started_) { const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); cb_(user_, b.data(), frames, ns); }
    return b;
  }
  std::atomic<bool> started_{false}, open_{false};
 private:
  std::mutex cbm_;
  double sr_; Callback cb_ = nullptr; void* user_ = nullptr;
};

// H7: a hand-driven output that records its configuration, can refuse a device id, report latency / period and be "lost" (as the OS does when a device is unplugged).
#include <atomic>
#include <mutex>
#include <thread>
#include <set>
struct ConfigCtl {
  std::mutex m; std::vector<tpd::AudioConfig> opened; std::set<std::string> missing;   // `missing`: out ids that will not open
  std::atomic<bool> lost{false}; std::atomic<int> reroutes{0};
  std::atomic<int> rerouteCalls{0}; std::atomic<size_t> audioTid{0}, rerouteTid{0}; std::atomic<int> extraLat{0};   // NAT-007: onReroute() calls, the threads of tick() / onReroute(), a latency the "new device" has
  double rate = 48000;
  bool canExclusive = false, exclusiveFails = false;   // N4: a Windows-like output (exclusive possible) / a device that refuses exclusive mode
  std::vector<bool> attempts;                          // N4: every open attempt's mode, in order (true = exclusive)
};
class ConfigOut : public tpd::AudioOut {
 public:
  explicit ConfigOut(ConfigCtl* c) : ctl_(c) {}
  void configure(const tpd::AudioConfig& c) override { cfg_ = c; }
  bool open(Callback cb, void* user, double* sr, std::string* err) override {
    { std::lock_guard<std::mutex> g(ctl_->m); ctl_->opened.push_back(cfg_); if (ctl_->missing.count(cfg_.outId)) { if (err) *err = "no such device"; return false; } }
    exc_ = false; why_.clear();
    const tpd::ExclusiveOpen eo = tpd::openMaybeExclusive(cfg_.exclusive, ctl_->canExclusive, "exclusive mode exists only for WASAPI on Windows", [&](bool ex, std::string* e) {
      std::lock_guard<std::mutex> g(ctl_->m); ctl_->attempts.push_back(ex);
      if (ex && ctl_->exclusiveFails) { if (e) *e = "AUDCLNT_E_DEVICE_IN_USE"; return false; }
      return true; });
    if (!eo.ok) { if (err) *err = eo.err; return false; }
    exc_ = eo.exclusive; why_ = eo.why;
    cb_ = cb; user_ = user; *sr = cfg_.sampleRate ? cfg_.sampleRate : ctl_->rate; sr_ = *sr; ctl_->lost = false; return true;
  }
  bool start(std::string*) override { started_ = true; return true; }
  void close() override { std::lock_guard<std::mutex> g(cbm_); started_ = false; }   // as ManualOut::close: waits for a callback still inside tick()
  int state() const override { return started_ ? 3 : 0; }
  std::string name() const override { return cfg_.outId.empty() ? "Default Out" : "Out " + cfg_.outId; }
  int periodFrames() const override { return cfg_.bufferFrames ? cfg_.bufferFrames : 256; }
  int latencyFrames() const override { return periodFrames() + 64 + ctl_->extraLat.load(); }
  int hwLatencyFrames() const override { return 64; }
  bool exclusive() const override { return exc_; }
  std::string sharedWhy() const override { return why_; }
  bool lost() const override { return ctl_->lost.load(); }
  int reroutes() const override { return ctl_->reroutes.load(); }
  void onReroute() override { ctl_->rerouteTid = std::hash<std::thread::id>()(std::this_thread::get_id()); ctl_->rerouteCalls++; }
  std::string deviceId() const override { return cfg_.outId; }
  std::vector<float> tick(int frames) {
    ctl_->audioTid = std::hash<std::thread::id>()(std::this_thread::get_id());
    std::vector<float> b((size_t)frames * 2, 0.f);
    std::lock_guard<std::mutex> g(cbm_);
    if (cb_ && started_) { const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); cb_(user_, b.data(), frames, ns); }
    return b;
  }
  std::atomic<bool> started_{false};
 private:
  std::mutex cbm_;
  bool exc_ = false; std::string why_;
  ConfigCtl* ctl_; tpd::AudioConfig cfg_; Callback cb_ = nullptr; void* user_ = nullptr; double sr_ = 48000;
};
#endif
