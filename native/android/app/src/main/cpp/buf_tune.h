// F4d (29 Nov, docs/port/SCREENOFF-NOTES.md): the arithmetic of the live output buffer tuner, apart from AAudio so a host test can run it (test_android_buf_tune.cpp).
// What the Fold showed: buffer 1440 fr under a 1536 cap with `grew` still counting, and callbacks of 1536 fr. Two rules were wrong:
//  - AAudioStream_setBufferSizeInFrames never goes past capacity - ONE BURST (AudioStreamInternal::setBufferSize), and it answers with the size it kept, which is > 0 also when nothing grew.
//    So the ceiling is cap - burst, and a round counts as a grow only when the answer is bigger than before.
//  - "the buffer holds two callbacks" was judged with the burst, not with the callback size the stream really uses. The floor now takes the largest callback SEEN on this stream.
// No Android, no lock, no state: plain functions of the numbers nativeStatus reads.
#ifndef TPA_BUF_TUNE_H
#define TPA_BUF_TUNE_H
#include <algorithm>

namespace tpa {
inline int tuneRoundUp(int frames, int burst) { return burst > 0 ? (frames + burst - 1) / burst * burst : frames; }

// The largest buffer worth asking for: the time cap, and what AAudio can give (capacity - one burst; a capacity of 2 bursts or less is taken whole: there is nothing to keep back from).
inline int tuneCeil(int burst, int cap, int sr, double maxSeconds) {
  int lim = (int)(maxSeconds * sr);
  if (cap > 0) lim = std::min(lim, cap > 2 * burst ? cap - burst : cap);
  return std::max(lim, 2 * burst);
}

// The smallest buffer a stream should run with: two bursts, two of the largest callback seen (0 = none seen yet), and the start time, in whole bursts; never past the ceiling.
inline int tuneFloor(int burst, int cbMax, int sr, double startSeconds, int ceil) {
  const int want = std::max({2 * burst, tuneRoundUp(2 * cbMax, burst), tuneRoundUp((int)(startSeconds * sr), burst)});
  return std::min(want, ceil);
}

// One growth round after new xruns: +25 % in whole bursts, at least one burst, never past the ceiling.
inline int tuneGrow(int buf, int burst, int ceil) { return std::min(buf + std::max(burst, tuneRoundUp(buf / 4, burst)), ceil); }

// Whether the buffer can hold two callbacks of the size seen (the tune line says so when it cannot: then every late callback is an xrun and no size this stream allows will fix it).
inline bool tuneHoldsTwo(int buf, int cbMax) { return cbMax <= 0 || buf >= 2 * cbMax; }
}  // namespace tpa
#endif
