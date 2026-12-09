// REC (c): the JNI of the Android audio INPUT (RecNative.kt). ONE process-wide tpd::InputCapture (desktop/shared/input_capture.h) over the AAudio capture device (audio_in_aaudio.cpp).
//   THREADS     the capture callback (AAudio's own thread): one ring push, nothing else (input_capture.cpp onCapture). The drain thread is InputCapture's own (it catches every exception itself, the same job guardedRun
//               does for the other shell threads); this file starts no thread. Every entry below is a JNI method on Kotlin's bridge worker: each runs inside TPA_JNI_TRY / TPA_JNI_CATCH (jni_guard.h).
//   EVENTS      the capture's `rec` meter event (~15 Hz, from the drain thread) is pushed into a queue of this file (the same tpa::EventQueue class the live engine uses) and Kotlin's event pump drains it
//               (nativeRecDrainEvents, next to LiveNative.nativeDrainEvents in LiveBridge.startPump), so it reaches the page the way every other native event does. It lives beside the engine's queue, not in
//               it: the input is process-wide and may be open while the engine is rebuilt.
//   REPLIES     small JSON texts ({"ok":true,...} / {"ok":false,"err":"..."}): Kotlin turns them into the bridge's replies (LiveBridge.kt, RecInput.kt). Bulk (a take's floats) goes as a float[] range.
#include <jni.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "audio_in_aaudio.h"
#include "host_clock.h"
#include "input_capture.h"
#include "jni_guard.h"
#include "live_events.h"

namespace {

std::mutex g_recM;   // the singleton's creation
// R2 (Fable review of #708): InputCapture's open / close are for ONE control thread (close joins the drain thread outside its own mutex, open assigns it). Here they come from two: the bridge worker and the
// main thread (ThunderService.onDestroy -> RecInput.closeAll). Every control entry takes this first. Never taken by the capture or the drain thread (the drain's emit uses the EventQueue's own lock), so a
// close() that joins the drain thread under it cannot deadlock.
std::mutex g_ctlM;
tpa::EventQueue& events() { static tpa::EventQueue* q = new tpa::EventQueue(64); return *q; }   // leaked on purpose: the drain thread may emit while the process ends
std::shared_ptr<tpd::InputCapture> capture() {
  static std::shared_ptr<tpd::InputCapture>* c = new std::shared_ptr<tpd::InputCapture>();
  std::lock_guard<std::mutex> g(g_recM);
  if (!*c) *c = std::make_shared<tpd::InputCapture>([] { return tpd::makeAAudioIn(); }, [](const std::string& js) { events().push(js, false); });   // `rec` is a meter: the queue may drop the oldest
  return *c;
}

std::string q(const std::string& s) {   // a JSON string literal, ASCII only (the text goes through NewStringUTF)
  std::string o = "\"";
  for (char ch : s) {
    const unsigned char u = (unsigned char)ch;
    if (u == '"' || u == '\\') { o += '\\'; o += ch; }
    else if (u < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", u); o += b; }
    else if (u >= 0x7f) o += '?';
    else o += ch;
  }
  return o + "\"";
}
std::string fail(const std::string& m) { return "{\"ok\":false,\"err\":" + q(m) + "}"; }
jstring js(JNIEnv* env, const std::string& s) { return env->NewStringUTF(s.c_str()); }
std::string infoJson(const tpd::AudioInInfo& i) {
  return "{\"channels\":" + std::to_string(i.channels) + ",\"sr\":" + std::to_string((long long)i.sampleRate) + ",\"buf\":" + std::to_string(i.periodFrames) + ",\"latIn\":" + std::to_string(i.latencyFrames) +
         ",\"name\":" + q(i.name) + ",\"id\":" + q(i.id) + "}";
}

}  // namespace

extern "C" {

// open(inId, sr, buf): opens AND starts the input (InputCapture::open does both). {ok, info:{channels, sr, buf, latIn, name, id}} or {ok:false, err}. sr 0 = the device's own; buf 0 = the device's.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecOpen(JNIEnv* env, jobject, jstring inId, jint sr, jint buf) { TPA_JNI_TRY std::lock_guard<std::mutex> ctl(g_ctlM);
  std::string id;
  if (inId) { const char* c = env->GetStringUTFChars(inId, nullptr); if (c) { id = c; env->ReleaseStringUTFChars(inId, c); } }
  tpd::AudioInConfig cfg; cfg.inId = id; cfg.sampleRate = sr; cfg.bufferFrames = buf;
  auto cap = capture(); std::string err;
  if (!cap->open(cfg, &err)) return js(env, fail(err.empty() ? "the input did not open" : err));
  return js(env, "{\"ok\":true,\"info\":" + infoJson(cap->info()) + "}");
TPA_JNI_CATCH("nativeRecOpen", js(env, fail("exception in nativeRecOpen"))) }

JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecClose(JNIEnv*, jobject) { TPA_JNI_TRY std::lock_guard<std::mutex> ctl(g_ctlM); capture()->close(); TPA_JNI_CATCH("nativeRecClose", (void)0) }

// {open, lost, recording, armed, dropped, + the info fields when open}
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecInfo(JNIEnv* env, jobject) { TPA_JNI_TRY
  auto cap = capture();
  std::string o = std::string("{\"open\":") + (cap->isOpen() ? "true" : "false") + ",\"lost\":" + (cap->lost() ? "true" : "false") + ",\"recording\":" + (cap->recording() ? "true" : "false") +
                  ",\"armed\":" + (cap->armed() ? "true" : "false") + ",\"dropped\":" + std::to_string((unsigned long long)cap->dropped());
  if (cap->isOpen()) o += ",\"info\":" + infoJson(cap->info());
  return js(env, o + "}");
TPA_JNI_CATCH("nativeRecInfo", js(env, "{\"open\":false}")) }

JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecArm(JNIEnv* env, jobject, jintArray ins) { TPA_JNI_TRY std::lock_guard<std::mutex> ctl(g_ctlM);
  std::vector<int> ch;
  if (ins) { const jsize n = env->GetArrayLength(ins); ch.resize((size_t)n); if (n > 0) env->GetIntArrayRegion(ins, 0, n, ch.data()); }
  std::string err;
  if (!capture()->arm(ch, &err)) return js(env, fail(err));
  return js(env, "{\"ok\":true,\"info\":" + infoJson(capture()->info()) + "}");
TPA_JNI_CATCH("nativeRecArm", js(env, fail("exception in nativeRecArm"))) }

// {ok, hostNs}: hostNs = host_clock.h now (CLOCK_MONOTONIC on Android: the clock of the `clock` events' nowNs / wallNs), as the desktop's reply.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecStart(JNIEnv* env, jobject) { TPA_JNI_TRY std::lock_guard<std::mutex> ctl(g_ctlM);
  std::string err;
  if (!capture()->start(&err)) return js(env, fail(err));
  return js(env, "{\"ok\":true,\"hostNs\":" + std::to_string((long long)tpd::hostNowNs()) + "}");
TPA_JNI_CATCH("nativeRecStart", js(env, fail("exception in nativeRecStart"))) }

// {ok, take, frames, sr, nch, hostNs0, latencyFrames, gaps, full, dropped}
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecStop(JNIEnv* env, jobject) { TPA_JNI_TRY std::lock_guard<std::mutex> ctl(g_ctlM);
  auto cap = capture(); std::string err;
  const int tid = cap->stop(&err);
  if (tid < 0) return js(env, fail(err));
  auto t = cap->take(tid);
  return js(env, "{\"ok\":true,\"take\":" + std::to_string(tid) + ",\"frames\":" + std::to_string((long long)(t ? t->frames : 0)) + ",\"sr\":" + std::to_string((long long)(t ? t->sr : 0)) + ",\"nch\":" + std::to_string(t ? t->channels : 0) +
                 ",\"hostNs0\":" + std::to_string((long long)(t ? t->hostNs0 : 0)) + ",\"latencyFrames\":" + std::to_string(t ? t->latencyFrames : 0) + ",\"gaps\":" + std::to_string((long long)(t ? t->gaps : 0)) +
                 ",\"full\":" + ((t && t->full) ? "true" : "false") + ",\"dropped\":" + std::to_string((unsigned long long)cap->dropped()) + "}");
TPA_JNI_CATCH("nativeRecStop", js(env, fail("exception in nativeRecStop"))) }

// {ok, sr, nch, frames, hostNs0, latencyFrames} of a take, or {ok:false, err}.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeTakeMeta(JNIEnv* env, jobject, jint id) { TPA_JNI_TRY
  auto t = capture()->take(id);
  if (!t) return js(env, fail("no take with id " + std::to_string(id)));
  return js(env, "{\"ok\":true,\"sr\":" + std::to_string((long long)t->sr) + ",\"nch\":" + std::to_string(t->channels) + ",\"frames\":" + std::to_string((long long)t->frames) + ",\"hostNs0\":" + std::to_string((long long)t->hostNs0) +
                 ",\"latencyFrames\":" + std::to_string(t->latencyFrames) + "}");
TPA_JNI_CATCH("nativeTakeMeta", js(env, fail("exception in nativeTakeMeta"))) }

// `n` floats of channel `ch` of a take from frame `off`, or null (no such take / channel / range). The caller keeps n small (a few hundred thousand): one Java array per call.
JNIEXPORT jfloatArray JNICALL Java_app_thunderplus_nativetest_RecNative_nativeTakeData(JNIEnv* env, jobject, jint id, jint ch, jlong off, jint n) { TPA_JNI_TRY
  auto t = capture()->take(id);
  if (!t || ch < 0 || ch >= t->channels || (size_t)ch >= t->data.size() || off < 0 || n < 0) return nullptr;
  const std::vector<float>& d = t->data[(size_t)ch];
  if ((uint64_t)off + (uint64_t)n > (uint64_t)d.size()) return nullptr;
  jfloatArray a = env->NewFloatArray(n);
  if (!a) return nullptr;
  if (n > 0) env->SetFloatArrayRegion(a, 0, n, d.data() + off);
  return a;
TPA_JNI_CATCH("nativeTakeData", nullptr) }

JNIEXPORT void JNICALL Java_app_thunderplus_nativetest_RecNative_nativeTakeFree(JNIEnv*, jobject, jint id) { TPA_JNI_TRY capture()->freeTake(id); TPA_JNI_CATCH("nativeTakeFree", (void)0) }

// The meter peaks since the last call (one per armed channel); empty when none.
JNIEXPORT jfloatArray JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecPeaks(JNIEnv* env, jobject) { TPA_JNI_TRY
  const std::vector<float> p = capture()->readPeaks();
  jfloatArray a = env->NewFloatArray((jsize)p.size());
  if (a && !p.empty()) env->SetFloatArrayRegion(a, 0, (jsize)p.size(), p.data());
  return a;
TPA_JNI_CATCH("nativeRecPeaks", nullptr) }

// The capture's events since the last call (the `rec` meter), one JSON object per line ("" when none): drained by LiveBridge's event pump beside nativeDrainEvents.
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecDrainEvents(JNIEnv* env, jobject) { TPA_JNI_TRY return js(env, events().drain()); TPA_JNI_CATCH("nativeRecDrainEvents", js(env, "")) }

// dev.list rows for what miniaudio enumerates on AAudio: the system default input only (audio_in_aaudio.h).
JNIEXPORT jstring JNICALL Java_app_thunderplus_nativetest_RecNative_nativeRecDevices(JNIEnv* env, jobject) { TPA_JNI_TRY return js(env, tpd::aaudioInputDevicesJson()); TPA_JNI_CATCH("nativeRecDevices", js(env, "[]")) }

}  // extern "C"
