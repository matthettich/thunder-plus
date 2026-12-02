// 1 Dec: the shell's ring FLOOR as one pure function (live_jni.cpp floorWanted applies it; native/tests/test_android_render_ahead.cpp checks it). The depths are in 128-frame quanta (2.667 ms at 48 kHz). No Android.
//   HIDDEN      the app is really hidden (MainActivity.onStop): kHiddenQuanta, the deepest. Nobody plays pads, so latency is free. It wins over everything below.
//   BACKGROUND  the on-screen floors (a busy moment, a focus loss, the grace after the app is seen again, a Bluetooth output): kBgQuanta.
//   PLAY BOOST  the first 1.5 s of a PLAY: kPlayQuanta.
//   else 0 (no floor: the user's depth).
#ifndef TPA_FLOOR_POLICY_H
#define TPA_FLOOR_POLICY_H
namespace tpa {
constexpr int kBgQuanta = 48;       // 128 ms at 48 kHz (GUESS. 24 was the first try: the Fold, 29 Nov 17:43, "screen off for a bit, stutter when it turned on": 218 short reads, 16160 frames)
constexpr int kPlayQuanta = 32;     // 85 ms at 48 kHz (GUESS)
constexpr int kHiddenQuanta = 144;  // 384 ms at 48 kHz (GUESS: about 3x the 128 ms that ran dry on the Fold, 1 Dec; no measurement of how long the system holds the renderer off)
inline int floorOf(bool hidden, bool background, bool playBoost) {
  if (hidden) return kHiddenQuanta;
  const int bg = background ? kBgQuanta : 0, pb = playBoost ? kPlayQuanta : 0;
  return bg > pb ? bg : pb;
}
}  // namespace tpa
#endif
