// NAT-002 / 013 / 017 / 029 / 042: the one exception boundary of every JNI entry point (live_jni.cpp, midi_jni.cpp, jni.cpp).
// A C++ exception (std::bad_alloc, std::system_error from a thread or a mutex, anything a std:: container throws) that leaves a JNI method finds no handler and ends in std::terminate: the
// process aborts. Each entry point therefore wraps its whole body:
//     JNIEXPORT jint JNICALL Java_..._nativeX(JNIEnv* env, jobject) { TPA_JNI_TRY ... TPA_JNI_CATCH("nativeX", <the method's own error return>) }
// The catch logs (no allocation: a fixed log call) and returns the error value the method already uses for a refusal, so the Java caller sees a failure code, never a dead process.
// Resources acquired inside the body are owned by RAII objects (unique_ptr / the guards in pad_block.h and midi_jni.cpp), so unwinding to this catch releases them.
// No JNI, no Android here beyond the log call: a Linux test includes it (test_android_jni_guard.cpp). Never used on the audio thread (no entry point there is a JNI method).
#ifndef TPA_JNI_GUARD_H
#define TPA_JNI_GUARD_H
#include <atomic>
#include <cstdio>
#include <exception>
#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace tpa {
inline std::atomic<unsigned>& jniCaughtCount() { static std::atomic<unsigned> n{0}; return n; }   // how many exceptions the boundary has turned into an error return (tests, diagnostics)
inline void jniCaught(const char* where, const char* what) noexcept {
  jniCaughtCount().fetch_add(1, std::memory_order_relaxed);
#ifdef __ANDROID__
  __android_log_print(ANDROID_LOG_ERROR, "ThunderJni", "%s: C++ exception caught at the JNI boundary: %s", where, what ? what : "?");
#else
  std::fprintf(stderr, "ThunderJni %s: C++ exception caught at the JNI boundary: %s\n", where, what ? what : "?");
#endif
}
}  // namespace tpa

#define TPA_JNI_TRY try {
#define TPA_JNI_CATCH(where, onError)                                                      \
  } catch (const std::exception& tpaJniE_) { ::tpa::jniCaught(where, tpaJniE_.what()); return onError; } \
  catch (...) { ::tpa::jniCaught(where, "unknown exception"); return onError; }
#endif
