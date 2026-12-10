// REC (c): see audio_in_aaudio.h.
// THE CAPTURE THREAD (unchanged by the latency work: captureTimestamp below is control side): AAudio's own callback thread calls AAudioIn::data: one clock read (hostNowNs, CLOCK_MONOTONIC), then the forward to InputCapture::onCapture (ONE ring push). Nothing else runs there:
// no allocation, no lock, no log, no JNI, no system call beyond the clock.
#include "audio_in_aaudio.h"

#include <atomic>
#include <cstring>
#include <mutex>

#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <type_traits>

#include "host_clock.h"
#include "miniaudio.h"

namespace tpd {
namespace {

constexpr char kHex[] = "0123456789abcdef";

// One miniaudio context for the enumeration (capture devices are made from it too). Kept for the life of the process, like the desktop's g_ctx.
std::mutex g_ctxM;
ma_context g_ctx;
bool g_ctxUp = false;
ma_result sharedContext() {   // g_ctxM held
  if (g_ctxUp) return MA_SUCCESS;
  const ma_result r = ma_context_init(nullptr, 0, nullptr, &g_ctx);
  if (r == MA_SUCCESS) g_ctxUp = true;
  return r;
}

// AAudioStream_getTimestamp (API 26) through dlsym on libaaudio.so, as miniaudio itself loads AAudio: no link-time dependency, and a device without it just reports no timestamp. Looked up once (control side).
using GetTimestampFn = int32_t (*)(void* stream, clockid_t clockId, int64_t* framePosition, int64_t* timeNanoseconds);
GetTimestampFn getTimestampFn() {
  static GetTimestampFn fn = [] {
    void* h = dlopen("libaaudio.so", RTLD_NOW);
    return h ? reinterpret_cast<GetTimestampFn>(dlsym(h, "AAudioStream_getTimestamp")) : nullptr;
  }();
  return fn;
}

class AAudioIn : public AudioIn {
 public:
  ~AAudioIn() override { close(); }
  bool open(const AudioInConfig& c, Callback cb, void* user, AudioInInfo* info, std::string* err) override {
    if (init_) { if (err) *err = "the input is already open (one open per object: close it first)"; return false; }
    closing_ = false; lost_ = false;
    cb_ = cb; user_ = user;
    int32_t aid = 0; const bool haveId = !c.inId.empty();
    if (haveId && !aaudioParseInId(c.inId, &aid)) { if (err) *err = "not a device id: " + c.inId; return false; }
    ma_device_id id; std::memset(&id, 0, sizeof id); id.aaudio = aid;
    // First with the UNPROCESSED preset (no gain control, no noise suppression: a recorder wants the signal as it is); a device that refuses it gets the default preset.
    ma_result r = MA_ERROR;
    for (int attempt = 0; attempt < 2 && r != MA_SUCCESS; attempt++) {
      ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
      cfg.capture.pDeviceID = haveId ? &id : nullptr;
      cfg.capture.format = ma_format_f32;
      cfg.capture.channels = 0;                      // every channel the device gives
      cfg.capture.shareMode = ma_share_mode_shared;
      cfg.sampleRate = (ma_uint32)c.sampleRate;      // 0: the device's own; another rate is converted by miniaudio
      cfg.periodSizeInFrames = (ma_uint32)c.bufferFrames;
      cfg.performanceProfile = ma_performance_profile_low_latency;
      cfg.noFixedSizedCallback = MA_TRUE;            // the callback gets what AAudio hands over (as the output does, live_jni.cpp): no intermediary buffer; the ring takes any size
      cfg.aaudio.inputPreset = attempt == 0 ? ma_aaudio_input_preset_unprocessed : ma_aaudio_input_preset_default;
      cfg.aaudio.noAutoStartAfterReroute = MA_TRUE;   // R1 (Fable review of #708): miniaudio answers an AAudio stream error by reopening on the SYSTEM DEFAULT (also for a stream opened on a named device) and starting it again.
                                                       // That would record another device under the old name, and the frame counter would run on across the reroute's gap, so every later take's hostNs0 would be early by the gap. Not restarted: `lost` instead (notify), and the page opens the input again.
      cfg.dataCallback = &AAudioIn::data;
      cfg.notificationCallback = &AAudioIn::notify;
      cfg.pUserData = this;
      { std::lock_guard<std::mutex> g(g_ctxM); r = sharedContext(); if (r == MA_SUCCESS) r = ma_device_init(&g_ctx, &cfg, &dev_); }
    }
    if (r != MA_SUCCESS) { if (err) *err = std::string("ma_device_init failed: ") + ma_result_description(r); return false; }
    init_ = true;
    channels_ = (int)dev_.capture.channels;
    info->channels = channels_; info->sampleRate = (double)dev_.sampleRate;
    info->deviceRate = dev_.capture.internalSampleRate > 0 ? (double)dev_.capture.internalSampleRate : (double)dev_.sampleRate;
    info->periodFrames = (int)dev_.capture.internalPeriodSizeInFrames;
    // latencyFrames: 0 until the first good timestamp. miniaudio does not wrap AAudio's timestamps, so InputCapture's drain thread polls captureTimestamp() below about once a second and works the latency out
    // (input_latency.h); 0 stays when the device gives none (AAUDIO_ERROR_INVALID_STATE early in a stream, or a path without timestamps), and the page's EXTRA LATENCY (rcdSet.lat) takes up the rest.
    info->latencyFrames = 0;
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
  // CONTROL side (InputCapture's drain thread, under its mutex: close() takes the object out under that mutex before it uninitialises the device, so the device is alive here). NOT the capture callback.
  // THE REROUTE (lead review, 9 Dec): on a stream error (unplug) miniaudio's job thread CLOSES pStreamCapture and opens a new one inside `aaudio.rerouteLock`, and only after that sends the notification
  // that sets lost_, so lost_ alone does not keep us off a closed stream (a use-after-free in AAudioStream_getTimestamp). The stream is read and asked only while we hold that same lock, taken with
  // trylock (a reroute in progress: no figure this time; the drain thread never waits on miniaudio's job thread), and not while a reroute job is pending. CLOCK_MONOTONIC = host_clock.h's clock on Android.
  bool captureTimestamp(int64_t* framePos, int64_t* timeNs) override {
    static_assert(std::is_same<ma_mutex, pthread_mutex_t>::value, "miniaudio's ma_mutex is a pthread mutex on Android (trylock below)");
    if (!init_ || closing_.load() || lost_.load()) return false;
    GetTimestampFn fn = getTimestampFn();
    if (!fn) return false;
    if (__atomic_load_n(&dev_.aaudio.pendingReroutes, __ATOMIC_ACQUIRE) != 0) return false;
    pthread_mutex_t* rl = &dev_.aaudio.rerouteLock;
    if (pthread_mutex_trylock(rl) != 0) return false;
    bool ok = false; int64_t p = 0, t = 0;
    void* stream = dev_.aaudio.pStreamCapture;
    if (stream && !lost_.load() && __atomic_load_n(&dev_.aaudio.pendingReroutes, __ATOMIC_ACQUIRE) == 0) ok = fn(stream, CLOCK_MONOTONIC, &p, &t) == 0;   // AAUDIO_OK = 0; AAUDIO_ERROR_INVALID_STATE and the others: no figure this time
    pthread_mutex_unlock(rl);
    if (!ok) return false;
    *framePos = p; *timeNs = t;
    return true;
  }

 private:
  static void data(ma_device* d, void*, const void* in, ma_uint32 frames) {
    AAudioIn* s = static_cast<AAudioIn*>(d->pUserData);
    if (in && frames) s->cb_(s->user_, static_cast<const float*>(in), (int)frames, s->channels_, hostNowNs());
  }
  // miniaudio's own threads (the reroute job thread, or the caller of stop): atomics only. `stopped` while we did not ask for it, or `rerouted` (the stream was reopened on the system default after an
  // error: unplugged, or the default input changed) = this input is gone as it was opened. lost_ stays set until the next open().
  static void notify(const ma_device_notification* n) {
    AAudioIn* s = static_cast<AAudioIn*>(n->pDevice->pUserData);
    if ((n->type == ma_device_notification_type_stopped || n->type == ma_device_notification_type_rerouted) && !s->closing_.load()) s->lost_.store(true);
  }
  ma_device dev_{}; bool init_ = false; Callback cb_ = nullptr; void* user_ = nullptr; int channels_ = 0;
  std::atomic<bool> lost_{false}, closing_{false};
};

}  // namespace

std::string aaudioInIdOf(int32_t v) {
  const uint32_t u = (uint32_t)v;
  uint8_t b[4] = {(uint8_t)u, (uint8_t)(u >> 8), (uint8_t)(u >> 16), (uint8_t)(u >> 24)};
  size_t n = 4; while (n > 1 && b[n - 1] == 0) n--;
  std::string s = "in:";
  for (size_t i = 0; i < n; i++) { s += kHex[b[i] >> 4]; s += kHex[b[i] & 15]; }
  return s;
}

bool aaudioParseInId(const std::string& s, int32_t* out) {
  if (s.size() < 5 || s.compare(0, 3, "in:") != 0) return false;
  const size_t hn = s.size() - 3;
  if (hn % 2 || hn / 2 > 4) return false;
  uint32_t u = 0;
  for (size_t i = 0; i < hn / 2; i++) {
    int v = 0;
    for (int k = 0; k < 2; k++) { const char c = s[3 + i * 2 + (size_t)k]; v <<= 4; if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else return false; }
    u |= (uint32_t)v << (8 * i);
  }
  *out = (int32_t)u;
  return true;
}

std::unique_ptr<AudioIn> makeAAudioIn() { return std::unique_ptr<AudioIn>(new AAudioIn()); }

std::string aaudioInputDevicesJson() {
  std::lock_guard<std::mutex> g(g_ctxM);
  if (sharedContext() != MA_SUCCESS) return "[]";
  ma_device_info *pPlay = nullptr, *pCap = nullptr; ma_uint32 nPlay = 0, nCap = 0;
  if (ma_context_get_devices(&g_ctx, &pPlay, &nPlay, &pCap, &nCap) != MA_SUCCESS) return "[]";
  std::string s = "[";
  for (ma_uint32 i = 0; i < nCap; i++) {
    const std::string id = aaudioInIdOf(pCap[i].id.aaudio);
    std::string name;   // JSON-escaped by hand: no desktop text_util in this build
    for (const char* c = pCap[i].name; *c; c++) { const unsigned char u = (unsigned char)*c; if (u == '"' || u == '\\') { name += '\\'; name += (char)u; } else if (u >= 0x20 && u < 0x7f) name += (char)u; else if (u >= 0x80) name += '?'; }   // ASCII only: the text goes through NewStringUTF (modified UTF-8)
    if (i) s += ",";
    s += "{\"id\":\"" + id + "\",\"inId\":\"" + id + "\",\"outId\":null,\"name\":\"" + name + "\",\"backend\":\"aaudio\",\"inputs\":2,\"outputs\":0,\"ins\":2,\"outs\":0,\"rates\":[],\"isDefaultIn\":" +
         (pCap[i].isDefault ? "true" : "false") + ",\"isDefaultOut\":false,\"exclusive\":false}";
  }
  return s + "]";
}

}  // namespace tpd
