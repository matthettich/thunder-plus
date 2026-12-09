// REC (c): the audio INPUT of the Android shell. A miniaudio capture device on AAudio (the build compiles miniaudio with AAudio only, miniaudio_impl.c) behind the shell library's tpd::AudioIn
// (desktop/shared/audio_in.h), so the platform-neutral InputCapture (input_capture.h: ring, takes, meters) runs here unchanged. The desktop's version is MaIn in audio_miniaudio.cpp.
// Ids are "in:" + the raw ma_device_id bytes in hex, as the desktop's: for AAudio the id is the AudioDeviceInfo id (an int32) that AAudioStreamBuilder_setDeviceId takes, 0 = the system default.
#ifndef TPA_AUDIO_IN_AAUDIO_H
#define TPA_AUDIO_IN_AAUDIO_H

#include <memory>
#include <string>

#include "audio_in.h"

namespace tpd {

std::unique_ptr<AudioIn> makeAAudioIn();

// The `devices` rows (dev.list's shape, audio_devices.cpp audioDevicesJson) for what miniaudio can enumerate on AAudio. AAudio has no enumeration API: miniaudio reports ONE capture row, the system default
// (and only when a stream can be made). Kotlin adds the named devices from AudioManager (RecDevices.kt), whose ids are the same numbers. "[]" when none.
std::string aaudioInputDevicesJson();

// "in:<hex>" <-> the id's int32 (little-endian bytes, trailing zero bytes dropped, at least one byte). false: not an id of that form. Pure: a Linux test could run them.
std::string aaudioInIdOf(int32_t aaudioId);
bool aaudioParseInId(const std::string& id, int32_t* aaudioId);

}  // namespace tpd
#endif
