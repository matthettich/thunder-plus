// n1/android-devices: the output the page chose (dev.open `out`, `buf`), apart from AAudio so a host test can run it (test_android_out_select.cpp).
// The page's choice reaches the native side as three numbers (LiveNative.nativeSetOutput): the AAudio device id (AudioDeviceInfo.id; 0 = AAUDIO_UNSPECIFIED = the system default), the callback size in frames
// (0 = AAudio's own burst-sized callbacks, the F4d default) and the rate to open at (0 = the device's own; only nativeStart uses it: a stream reopen keeps the ENGINE's rate). No Android, no lock, no state.
#ifndef TPA_OUT_SELECT_H
#define TPA_OUT_SELECT_H
#include <cstdint>

namespace tpa {
// dev.open's range (audio_devices.cpp validateDevOpen): buf 0 or 16..8192 frames. Anything else is the default (0).
inline int outBufClamp(int buf) { return buf >= 16 && buf <= 8192 ? buf : 0; }

// The order the output is tried in: the wanted device, then (when that is not already the default) the system default. Returns how many ids were written (1 or 2).
// The desktop's chooseOutput rule: a wanted device that cannot open falls back to the default and says so (the caller sets `fellBack` when the SECOND try is the one that worked).
inline int outTries(int32_t wanted, int32_t ids[2]) {
  ids[0] = wanted; if (wanted == 0) return 1;
  ids[1] = 0; return 2;
}

// What the callback size asks of the stream. frames 0: nothing forced (AAudio's burst). Otherwise the period is `frames` and the stream holds `periods` of them (kForceCallback's own numbers, live_jni.cpp).
struct OutPeriod { uint32_t frames; uint32_t periods; bool forced; };
inline OutPeriod outPeriod(int buf) { const int b = outBufClamp(buf); return b > 0 ? OutPeriod{(uint32_t)b, 3u, true} : OutPeriod{0u, 0u, false}; }

}  // namespace tpa
#endif
