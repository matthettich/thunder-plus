// Force-included (-include) into the Android shell's live_engine.cpp when it is compiled for macOS (the Android file is not edited).
// That file reads CLOCK_MONOTONIC (LiveEngine::monoNs): its load timing, its waits, and the `nowNs` it adds to every clock event. On macOS CLOCK_MONOTONIC keeps counting while the Mac sleeps;
// the shell's one clock, hostNowNs() (host_clock.h: CLOCK_UPTIME_RAW), which stamps the same event's `wallNs` on the audio callback, does not. The page's playhead map (thunder-core-client.js phClock)
// takes its offset from nowNs and its frame times from wallNs, so the two must be ONE clock: after any sleep since boot they differed by the whole time asleep, and every playhead on the page was
// drawn that far from the sound (owner, 5 Dec: the Mac app's Pattern view seconds away from the audio). Here the name CLOCK_MONOTONIC means the shell's clock, as apple_shim.h does for midi_out.cpp's sleeps.
#ifndef TPD_APPLE_CLOCK_SHIM_H
#define TPD_APPLE_CLOCK_SHIM_H
#ifdef __APPLE__
#include <time.h>
#undef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC CLOCK_UPTIME_RAW
#endif
#endif
