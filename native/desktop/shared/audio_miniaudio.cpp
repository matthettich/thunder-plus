// H6 / H7: the shell's real audio over miniaudio (CoreAudio on the Mac, WASAPI on Windows): the device list (AudioEnumerator), the stereo output (AudioOut) with a chosen device, rate and buffer, and the
// capture side (AudioIn) with EVERY channel of one device. Ids are "out:" / "in:" + the raw ma_device_id bytes in hex (the Electron helper's scheme: io/README.md), so a saved choice survives a restart.
// Ported from io/src/thunder_io.cc (the Electron helper's addon): the device records, DeviceObject / CurrentBufferFrames / InputLatencyFrames (CoreAudio), the lost-device rule.
// AUDIO THREAD: MaOut::data (hostNowNs, then the engine's callback), MaIn::data (hostNowNs, then InputCapture::onCapture's ring push). Nothing else runs there.
// UNVERIFIED without hardware: all of it (CI compiles it on the Mac runner; the null device is what the runner has).
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include "audio_devices.h"
#include "audio_in.h"
#include "audio_out.h"
#include "host_clock.h"
#include "miniaudio.h"
#if defined(__APPLE__)
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#endif
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>   // IAudioClient::GetStreamLatency (miniaudio keeps the client as a ma_ptr in ma_device::wasapi; its own COM wrappers are private to miniaudio_impl.c)
#endif

namespace tpd {
namespace {

const char* kHex = "0123456789abcdef";

std::string idHex(const ma_device_id* id) {
  const uint8_t* b = (const uint8_t*)id;
  size_t n = sizeof(ma_device_id);
  while (n > 1 && b[n - 1] == 0) n--;
  std::string s;
  for (size_t i = 0; i < n; i++) { s += kHex[b[i] >> 4]; s += kHex[b[i] & 15]; }
  return s;
}

// "out:<hex>" / "in:<hex>" back to a device id; false for anything else (the caller reports a bad id: never a guess).
bool parseId(const std::string& s, const char* prefix, ma_device_id* id) {
  std::memset(id, 0, sizeof *id);
  const size_t pl = std::strlen(prefix);
  if (s.size() < pl + 2 || s.compare(0, pl, prefix) != 0) return false;
  const size_t hn = s.size() - pl;
  if (hn % 2 || hn / 2 > sizeof(*id)) return false;
  uint8_t* b = (uint8_t*)id;
  for (size_t i = 0; i < hn / 2; i++) {
    int v = 0;
    for (int k = 0; k < 2; k++) { const char c = s[pl + i * 2 + (size_t)k]; v <<= 4; if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else return false; }
    b[i] = (uint8_t)v;
  }
  return true;
}

// ---- the shared context (enumeration and device init; miniaudio keeps it for the life of the process) ------------------------------------------------------------------------------------------------
std::mutex g_ctxM;
ma_context g_ctx;
bool g_ctxUp = false;
ma_result sharedContext() {   // g_ctxM held
  if (g_ctxUp) return MA_SUCCESS;
  const ma_result r = ma_context_init(nullptr, 0, nullptr, &g_ctx);
  if (r == MA_SUCCESS) g_ctxUp = true;
  return r;
}

#if defined(__APPLE__)
// LEAVE THE INTERFACE AS IT IS (owner, 7 Nov: "the audio interface gets reset"): miniaudio sets the device's I/O buffer size (kAudioDevicePropertyBufferFrameSize) to the period it asks for, and on CoreAudio that is
// the whole device's setting. Asking for the size it already has makes that a no-op. 0 when it cannot tell (then the system picks).
AudioObjectID deviceObject(const ma_device_id* id, bool input) {
  AudioObjectID dev = kAudioObjectUnknown;
  UInt32 sz = sizeof(dev);
  if (id) {
    CFStringRef uid = CFStringCreateWithCString(nullptr, id->coreaudio, kCFStringEncodingUTF8);
    if (!uid) return kAudioObjectUnknown;
    AudioValueTranslation t = {&uid, sizeof(uid), &dev, sizeof(dev)};
    AudioObjectPropertyAddress a = {kAudioHardwarePropertyDeviceForUID, kAudioObjectPropertyScopeGlobal, 0};
    sz = sizeof(t);
    const OSStatus st = AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &sz, &t);
    CFRelease(uid);
    if (st != noErr) return kAudioObjectUnknown;
  } else {
    AudioObjectPropertyAddress a = {input ? kAudioHardwarePropertyDefaultInputDevice : kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, 0};
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &sz, &dev) != noErr) return kAudioObjectUnknown;
  }
  return dev;
}
unsigned currentBufferFrames(const ma_device_id* id, bool input) {
  const AudioObjectID dev = deviceObject(id, input);
  if (dev == kAudioObjectUnknown) return 0;
  UInt32 frames = 0, sz = sizeof(frames);
  AudioObjectPropertyAddress b = {kAudioDevicePropertyBufferFrameSize, input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput, 0};
  if (AudioObjectGetPropertyData(dev, &b, 0, nullptr, &sz, &frames) != noErr) return 0;
  return frames;
}
// The device's own delay beyond the callback's buffer, in its frames: device latency + safety offset + the first stream's latency (the scope's side). 0 when the device does not say.
unsigned hardwareLatencyFrames(const ma_device_id* id, bool input) {
  const AudioObjectID dev = deviceObject(id, input);
  if (dev == kAudioObjectUnknown) return 0;
  const AudioObjectPropertyScope scope = input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput;
  unsigned total = 0; UInt32 v = 0, sz = sizeof(v);
  AudioObjectPropertyAddress a = {kAudioDevicePropertyLatency, scope, 0};
  if (AudioObjectGetPropertyData(dev, &a, 0, nullptr, &sz, &v) == noErr) total += v;
  a.mSelector = kAudioDevicePropertySafetyOffset; v = 0; sz = sizeof(v);
  if (AudioObjectGetPropertyData(dev, &a, 0, nullptr, &sz, &v) == noErr) total += v;
  a.mSelector = kAudioDevicePropertyStreams; sz = 0;
  if (AudioObjectGetPropertyDataSize(dev, &a, 0, nullptr, &sz) == noErr && sz >= sizeof(AudioStreamID)) {
    AudioStreamID streams[64]; if (sz > sizeof(streams)) sz = sizeof(streams);
    if (AudioObjectGetPropertyData(dev, &a, 0, nullptr, &sz, streams) == noErr) {
      AudioObjectPropertyAddress l = {kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal, 0};
      v = 0; UInt32 s2 = sizeof(v); if (AudioObjectGetPropertyData(streams[0], &l, 0, nullptr, &s2, &v) == noErr) total += v;
    }
  }
  return total < 48000 ? total : 0;   // a nonsense figure is ignored
}
#else
unsigned currentBufferFrames(const ma_device_id*, bool) { return 0; }
unsigned hardwareLatencyFrames(const ma_device_id*, bool) { return 0; }
#endif

// N4: the output's delay on Windows. CONTROL THREAD (open / start) or the POLLER (onReroute); never the audio callback: it makes a COM call (a direct call on miniaudio's IAudioClient: no thread here initialises COM for it,
// as open / start never did).
// WASAPI says it in IAudioClient::GetStreamLatency (the pipeline's delay beyond the frames the client has handed over: in shared mode the audio engine's period plus the endpoint's, in exclusive mode the device's own buffering);
// miniaudio keeps the client in ma_device::wasapi.pAudioClientPlayback. Returns DEVICE frames; 0 when it cannot tell (not WASAPI, the call failed, a figure over one second is nonsense).
#if defined(_WIN32) && defined(MA_SUPPORT_WASAPI)
unsigned wasapiOutputLatencyFrames(ma_device* d) {
  if (!d || !d->pContext || d->pContext->backend != ma_backend_wasapi) return 0;
  IAudioClient* c = static_cast<IAudioClient*>(d->wasapi.pAudioClientPlayback);
  if (!c) return 0;
  REFERENCE_TIME t = 0;   // 100 ns units
  if (FAILED(c->GetStreamLatency(&t)) || t <= 0) return 0;
  const double rate = d->playback.internalSampleRate > 0 ? (double)d->playback.internalSampleRate : (double)d->sampleRate;
  const double frames = (double)t * 1e-7 * rate;
  return (frames > 0 && frames < rate) ? (unsigned)(frames + 0.5) : 0;
}
// The frames the engine's buffer holds before the device: miniaudio's period x periods, or the endpoint buffer WASAPI actually granted when that is larger (low-latency shared mode: internalPeriodSizeInFrames is not the real buffer size).
unsigned wasapiQueuedFrames(const ma_device* d) {
  const unsigned viaPeriods = d->playback.internalPeriodSizeInFrames * (d->playback.internalPeriods ? d->playback.internalPeriods : 1);
  const unsigned actual = d->wasapi.actualBufferSizeInFramesPlayback;
  return actual > viaPeriods ? actual : viaPeriods;
}
#endif

// ---- the device list -------------------------------------------------------------------------------------------------------------------------------------------------------------------------
class MaEnum : public AudioEnumerator {
 public:
  std::vector<AudioDevice> list() override {
    std::lock_guard<std::mutex> g(g_ctxM);
    if (sharedContext() != MA_SUCCESS) return {};
    ma_device_info *pPlay = nullptr, *pCap = nullptr; ma_uint32 nPlay = 0, nCap = 0;
    if (ma_context_get_devices(&g_ctx, &pPlay, &nPlay, &pCap, &nCap) != MA_SUCCESS) return {};
    const char* be = ma_get_backend_name(g_ctx.backend);
    const bool canExcl = g_ctx.backend == ma_backend_wasapi;   // N4: WASAPI has an exclusive mode for its devices; CoreAudio and the rest do not
    std::vector<AudioEndpoint> eps;
    auto side = [&](const ma_device_info* arr, ma_uint32 n, bool input) {
      for (ma_uint32 i = 0; i < n; i++) {
        AudioEndpoint e; e.input = input; e.raw = idHex(&arr[i].id); e.name = arr[i].name; e.backend = be ? be : ""; e.isDefault = arr[i].isDefault != 0; e.canExclusive = canExcl;
        const std::string key = (input ? "i" : "o") + e.raw;
        const DeviceDetail* cached = cache_.find(key);
        if (!cached) {   // the details (channels, rates) once per device id: asking a driver every second is not free
          ma_device_info info; std::memset(&info, 0, sizeof info);
          DeviceDetail d; bool any = false;
          if (ma_context_get_device_info(&g_ctx, input ? ma_device_type_capture : ma_device_type_playback, &arr[i].id, &info) == MA_SUCCESS) {
            for (ma_uint32 k = 0; k < info.nativeDataFormatCount && k < 64; k++) {
              const ma_uint32 c = info.nativeDataFormats[k].channels;
              if (c == 0) any = true; else if ((int)c > d.channels) d.channels = (int)c;
              const ma_uint32 r = info.nativeDataFormats[k].sampleRate; if (r) d.rates.push_back((int)r);
            }
          }
          if (d.channels == 0 && (any || info.nativeDataFormatCount == 0)) d.channels = 2;   // unknown is reported as 2 (the helper's rule)
          cached = &cache_.put(key, std::move(d));
        }
        e.channels = cached->channels; e.rates = cached->rates;
        eps.push_back(std::move(e));
      }
    };
    cache_.beginScan();
    side(pPlay, nPlay, false);
    side(pCap, nCap, true);
    cache_.endScan();   // devices not seen for 10 scans are forgotten
    return mergeAudioEndpoints(eps);
  }
 private:
  DeviceDetailCache cache_;   // only list() touches it, and only under g_ctxM
};

// ---- the output ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
class MaOut : public AudioOut {
 public:
  ~MaOut() override { close(); }
  void configure(const AudioConfig& c) override { want_ = c; }
  bool open(Callback cb, void* user, double* sampleRate, std::string* err) override {
    if (init_) { if (err) *err = "the output is already open (one open per object: close it first)"; return false; }   // the first stays as it was
    closing_ = false; lost_ = false; reroutes_ = 0; exclusive_ = false; why_.clear(); latency_ = 0; hw_ = 0;   // a reused object starts clean (no callback can be running: init_ is false)
    cb_ = cb; user_ = user;
    ma_device_id id; const bool haveId = !want_.outId.empty();
    if (haveId && !parseId(want_.outId, "out:", &id)) { if (err) *err = "not a device id: " + want_.outId; return false; }
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.pDeviceID = haveId ? &id : nullptr;
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 2;
    cfg.playback.shareMode = ma_share_mode_shared;
    cfg.sampleRate = (ma_uint32)want_.sampleRate;   // 0: the device's native rate
    cfg.periodSizeInFrames = (ma_uint32)want_.bufferFrames;
    if (want_.bufferFrames == 0) { const unsigned cur = currentBufferFrames(haveId ? &id : nullptr, false); if (cur) cfg.periodSizeInFrames = cur; }   // never resize the interface
    cfg.dataCallback = &MaOut::data;
    cfg.notificationCallback = &MaOut::notify;
    cfg.pUserData = this;
    cfg.performanceProfile = ma_performance_profile_low_latency;
    // N4: exclusive when asked for AND the platform has it (WASAPI); the shared retry and the reason are the result, not a silent change (audio_devices.h: openMaybeExclusive)
#if defined(_WIN32) && defined(MA_SUPPORT_WASAPI)
    const bool excSupported = true;
#else
    const bool excSupported = false;
#endif
    const ExclusiveOpen eo = openMaybeExclusive(want_.exclusive, excSupported, "exclusive mode exists only for WASAPI on Windows (CoreAudio has no such mode)", [&](bool exclusive, std::string* e) {
      cfg.playback.shareMode = exclusive ? ma_share_mode_exclusive : ma_share_mode_shared;
      ma_result r;
      { std::lock_guard<std::mutex> g(g_ctxM); r = sharedContext(); if (r == MA_SUCCESS) r = ma_device_init(&g_ctx, &cfg, &dev_); }
      if (r != MA_SUCCESS && e) *e = std::string("ma_device_init failed: ") + ma_result_description(r);
      return r == MA_SUCCESS;
    });
    if (!eo.ok) { if (err) *err = eo.err; return false; }
    exclusive_ = eo.exclusive; why_ = eo.why;
    init_ = true; id_ = want_.outId; *sampleRate = (double)dev_.sampleRate; { std::lock_guard<std::mutex> g(nameM_); name_ = dev_.playback.name; }
    period_.store((int)dev_.playback.internalPeriodSizeInFrames, std::memory_order_relaxed);
    haveId_ = haveId; if (haveId) id_ma_ = id;
    refreshLatency();
    return true;
  }
  bool start(std::string* err) override {
    const ma_result r = ma_device_start(&dev_);
    if (r != MA_SUCCESS) { if (err) *err = std::string("ma_device_start failed: ") + ma_result_description(r); return false; }
    refreshLatency();   // control thread: WASAPI's figures are settled once the stream runs
    return true;
  }
  void close() override { std::lock_guard<std::mutex> g(nameM_); if (init_) { closing_ = true; ma_device_uninit(&dev_); init_ = false; } }   // stops the callback. nameM_: onReroute (poller thread, still running during LiveHost::stop) never reads dev_ while it is uninitialised
  int state() const override { return init_ ? (int)ma_device_get_state(&dev_) : 0; }
  std::string name() const override { std::lock_guard<std::mutex> g(nameM_); return name_; }
  int periodFrames() const override { return period_.load(std::memory_order_relaxed); }
  int latencyFrames() const override { return latency_.load(std::memory_order_relaxed); }
  int hwLatencyFrames() const override { return hw_.load(std::memory_order_relaxed); }
  bool exclusive() const override { return exclusive_; }
  std::string sharedWhy() const override { return why_; }
  bool lost() const override { return lost_.load(std::memory_order_relaxed); }
  int reroutes() const override { return reroutes_.load(std::memory_order_relaxed); }
  std::string deviceId() const override { return id_; }
  // NAT-007: the tick thread, once per reroute the notification counted (never the audio callback, never miniaudio's notify thread): the new endpoint's name and latency figures.
  void onReroute() override {
    std::lock_guard<std::mutex> g(nameM_);   // held across the refresh: close() takes it too, so dev_ stays initialised while it is read
    if (!init_ || closing_.load()) return;
    // WHAT A REROUTE REWRITES (miniaudio 0.11, read 9 Dec): WASAPI's reinit rewrites playback.name, the internal rate / period / periods, the endpoint buffer size and the IAudioClient pointer, all BEFORE it sends the
    // notification that counted this reroute, so they are settled for THIS reroute when the tick gets here. A SECOND reroute may be rewriting them while this reads: the worst case is a figure mixed from two devices
    // (and a name cut between two), put right by the refresh that second reroute's own notification causes; the old IAudioClient is never released by miniaudio's reinit (its known leak), so a pointer read a moment
    // early is still a live object. CoreAudio's reinit rewrites the rate / period / periods but NOT playback.name: the name is asked for (the device the default-following stream is on now).
    period_.store((int)dev_.playback.internalPeriodSizeInFrames, std::memory_order_relaxed);   // the new device's period: periodFrames(), and the CoreAudio latency sum below
#if defined(__APPLE__)
    char nm[MA_MAX_DEVICE_NAME_LENGTH + 1] = {0};
    if (!haveId_ && ma_device_get_name(&dev_, ma_device_type_playback, nm, sizeof nm, nullptr) == MA_SUCCESS && nm[0]) name_ = nm;   // (only a stream opened on the default follows it; property reads, no g_ctx state)
#else
    name_ = dev_.playback.name;
#endif
    refreshLatency();
  }
 private:
  // CONTROL THREAD (open, start) and the POLLER (onReroute, under nameM_): what sits between the callback and the speaker, in the ENGINE's frames = the callback's buffer (as many periods as miniaudio keeps queued: UNVERIFIED on CoreAudio, where it is one;
  // on WASAPI the larger of period x periods and the endpoint buffer granted) plus the device's own delay (CoreAudio: the device / safety-offset / stream properties; WASAPI: GetStreamLatency). Stored in atomics the poller reads.
  void refreshLatency() {
    const double devRate = dev_.playback.internalSampleRate > 0 ? (double)dev_.playback.internalSampleRate : (double)dev_.sampleRate;
    double queued = (double)period_.load(std::memory_order_relaxed) * (double)(dev_.playback.internalPeriods ? dev_.playback.internalPeriods : 1);
    unsigned hw = 0;
#if defined(_WIN32) && defined(MA_SUPPORT_WASAPI)
    queued = (double)wasapiQueuedFrames(&dev_);
    hw = wasapiOutputLatencyFrames(&dev_);
#else
    hw = hardwareLatencyFrames(haveId_ ? &id_ma_ : nullptr, false);
#endif
    const double k = (double)dev_.sampleRate / devRate;
    hw_.store((int)((double)hw * k), std::memory_order_relaxed);
    latency_.store((int)((queued + (double)hw) * k), std::memory_order_relaxed);
  }
  // THE AUDIO THREAD: the clock read, then the engine's callback.
  static void data(ma_device* d, void* out, const void*, ma_uint32 frames) {
    MaOut* s = static_cast<MaOut*>(d->pUserData);
    s->cb_(s->user_, static_cast<float*>(out), (int)frames, hostNowNs());
  }
  // miniaudio's own thread: atomics only. `stopped` while we did not ask for it = the device went away; `rerouted` = the OS moved the stream (the default output changed): miniaudio keeps playing.
  static void notify(const ma_device_notification* n) {
    MaOut* s = static_cast<MaOut*>(n->pDevice->pUserData);
    if (n->type == ma_device_notification_type_stopped && !s->closing_.load()) s->lost_.store(true);
    else if (n->type == ma_device_notification_type_rerouted) s->reroutes_.fetch_add(1);
  }
  ma_device dev_{}; bool init_ = false; Callback cb_ = nullptr; void* user_ = nullptr; std::string name_, id_; AudioConfig want_;
  std::atomic<int> period_{0};   // written by open and onReroute (the poller), read by audioInfo: atomic
  bool exclusive_ = false, haveId_ = false; std::string why_; ma_device_id id_ma_{};
  std::atomic<int> latency_{0}, hw_{0};
  std::atomic<bool> lost_{false}, closing_{false};
  std::atomic<int> reroutes_{0};
  mutable std::mutex nameM_;   // name_ (open / onReroute write, name() reads) and dev_ between close() and onReroute(); never taken by the audio callback
};

// ---- the input ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
class MaIn : public AudioIn {
 public:
  ~MaIn() override { close(); }
  bool open(const AudioInConfig& c, Callback cb, void* user, AudioInInfo* info, std::string* err) override {
    if (init_) { if (err) *err = "the input is already open (one open per object: close it first)"; return false; }
    closing_ = false; lost_ = false;
    cb_ = cb; user_ = user;
    ma_device_id id; const bool haveId = !c.inId.empty();
    if (haveId && !parseId(c.inId, "in:", &id)) { if (err) *err = "not a device id: " + c.inId; return false; }
    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    cfg.capture.pDeviceID = haveId ? &id : nullptr;
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 0;                      // every channel the device has
    cfg.capture.shareMode = ma_share_mode_shared;
    cfg.sampleRate = (ma_uint32)c.sampleRate;      // 0: the device's own; another rate is converted by miniaudio
    cfg.periodSizeInFrames = (ma_uint32)c.bufferFrames;
    if (c.bufferFrames == 0) { const unsigned cur = currentBufferFrames(haveId ? &id : nullptr, true); if (cur) cfg.periodSizeInFrames = cur; }   // never resize the interface
    cfg.performanceProfile = ma_performance_profile_low_latency;
    cfg.dataCallback = &MaIn::data;
    cfg.notificationCallback = &MaIn::notify;
    cfg.pUserData = this;
    ma_result r;
    { std::lock_guard<std::mutex> g(g_ctxM); r = sharedContext(); if (r == MA_SUCCESS) r = ma_device_init(&g_ctx, &cfg, &dev_); }
    if (r != MA_SUCCESS) { if (err) *err = std::string("ma_device_init failed: ") + ma_result_description(r); return false; }
    init_ = true;
    channels_ = (int)dev_.capture.channels;
    const double devRate = dev_.capture.internalSampleRate > 0 ? (double)dev_.capture.internalSampleRate : (double)dev_.sampleRate;
    const unsigned hw = hardwareLatencyFrames(haveId ? &id : nullptr, true);
    info->channels = channels_; info->sampleRate = (double)dev_.sampleRate; info->deviceRate = devRate; info->periodFrames = (int)dev_.capture.internalPeriodSizeInFrames;
    info->latencyFrames = (int)((double)hw * (double)dev_.sampleRate / devRate);   // the interface's own delay (the callback's buffer is not in it: the frames' times are taken at the callback)
    info->name = dev_.capture.name; info->id = c.inId;
    return true;
  }
  bool start(std::string* err) override {
    const ma_result r = ma_device_start(&dev_);
    if (r != MA_SUCCESS) { if (err) *err = std::string("ma_device_start failed: ") + ma_result_description(r); return false; }
    return true;
  }
  void close() override { if (init_) { closing_ = true; ma_device_uninit(&dev_); init_ = false; } }
  bool lost() const override { return lost_.load(std::memory_order_relaxed); }
 private:
  // THE CAPTURE THREAD: the clock read, then InputCapture::onCapture (one ring push).
  static void data(ma_device* d, void*, const void* in, ma_uint32 frames) {
    MaIn* s = static_cast<MaIn*>(d->pUserData);
    if (in) s->cb_(s->user_, static_cast<const float*>(in), (int)frames, s->channels_, hostNowNs());
  }
  static void notify(const ma_device_notification* n) {
    MaIn* s = static_cast<MaIn*>(n->pDevice->pUserData);
    if (n->type == ma_device_notification_type_stopped && !s->closing_.load()) s->lost_.store(true);
  }
  ma_device dev_{}; bool init_ = false; Callback cb_ = nullptr; void* user_ = nullptr; int channels_ = 0;
  std::atomic<bool> lost_{false}, closing_{false};
};

}  // namespace

std::unique_ptr<AudioOut> makeMiniaudioOut() { return std::unique_ptr<AudioOut>(new MaOut()); }
std::shared_ptr<AudioEnumerator> makeMiniaudioEnumerator() { return std::make_shared<MaEnum>(); }
std::unique_ptr<AudioIn> makeMiniaudioIn() { return std::unique_ptr<AudioIn>(new MaIn()); }

}  // namespace tpd
