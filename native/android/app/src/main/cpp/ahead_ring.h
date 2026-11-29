// F4d step 3 (29 Nov, docs/port/SCREENOFF-NOTES.md "the render-ahead thread"): the ring between the RENDERER thread (the one writer) and the audio CALLBACK (the one reader).
// Interleaved stereo float frames, a power-of-two capacity, two 64-bit positions that only grow (frames written, frames read): fill = written - read, and the read position is the
// callback's place on the host's frame count. Wait-free on both sides: no lock, no allocation after init(), no syscall. No Android: test_android_render_ahead.cpp runs it.
//   WRITER  push()                      (the renderer thread)
//   READER  pop(), avail()              (the audio callback; a NEW callback thread after a re-route is fine: the old one has ended before the new one starts)
//   ANY     written(), readPos(), fill() (fill() is exact for the writer, a lower bound of what the reader will find; from a third thread it is a figure for a status line)
//   QUIET   init(), release(), discard() (no push and no pop may run: the renderer is parked or not started, the stream is stopped)
#ifndef TPA_AHEAD_RING_H
#define TPA_AHEAD_RING_H

#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace tpa {

class AheadRing {
 public:
  // QUIET. `frames` is rounded up to a power of two (at least 256).
  void init(int frames) {
    uint64_t c = 256; while (c < (uint64_t)(frames > 0 ? frames : 0)) c <<= 1;
    cap_ = c; mask_ = c - 1;
    buf_.assign((size_t)(2 * c), 0.f);
    w_.store(0, std::memory_order_relaxed); r_.store(0, std::memory_order_relaxed);
  }
  void release() { buf_.clear(); buf_.shrink_to_fit(); cap_ = 0; mask_ = 0; }
  bool ready() const { return cap_ != 0; }
  int capacity() const { return (int)cap_; }

  uint64_t written() const { return w_.load(std::memory_order_acquire); }
  uint64_t readPos() const { return r_.load(std::memory_order_acquire); }
  // read FIRST, then written: the answer is never negative (read only grows towards written); a third thread may see it a little high, so it is clamped to the capacity
  int fill() const { const uint64_t r = r_.load(std::memory_order_acquire), w = w_.load(std::memory_order_acquire); const uint64_t f = w - r; return (int)(f > cap_ ? cap_ : f); }

  // WRITER. n frames from two planes. false (nothing written) when there is no room for all of them: the renderer checks fill() first, so this is a guard, not a path.
  bool push(const float* l, const float* r, int n) {
    if (n <= 0) return true;
    const uint64_t w = w_.load(std::memory_order_relaxed);
    if (w + (uint64_t)n - r_.load(std::memory_order_acquire) > cap_) return false;
    float* const b = buf_.data();
    for (int i = 0; i < n; i++) { const size_t at = (size_t)((w + (uint64_t)i) & mask_) * 2; b[at] = l[i]; b[at + 1] = r[i]; }
    w_.store(w + (uint64_t)n, std::memory_order_release);
    return true;
  }

  // READER. The frames that can be read now.
  int avail() const { const uint64_t f = w_.load(std::memory_order_acquire) - r_.load(std::memory_order_relaxed); return (int)(f > cap_ ? cap_ : f); }
  // READER. Copies up to n frames (interleaved) and returns how many: the caller zero-fills the rest. Never waits.
  int pop(float* out, int n) {
    if (n <= 0) return 0;
    const uint64_t r = r_.load(std::memory_order_relaxed);
    const uint64_t have = w_.load(std::memory_order_acquire) - r;
    const uint64_t take = have < (uint64_t)n ? have : (uint64_t)n;
    if (take == 0) return 0;
    const uint64_t at = r & mask_, first = take < cap_ - at ? take : cap_ - at;
    std::memcpy(out, buf_.data() + 2 * at, sizeof(float) * 2 * (size_t)first);
    if (first < take) std::memcpy(out + 2 * first, buf_.data(), sizeof(float) * 2 * (size_t)(take - first));
    r_.store(r + take, std::memory_order_release);
    return (int)take;
  }

  // QUIET. Drops what is in the ring: the read position jumps to the write position (the host's frame count skips those frames; both positions keep growing). Returns the frames dropped.
  int discard() { const uint64_t w = w_.load(std::memory_order_relaxed), r = r_.load(std::memory_order_relaxed); r_.store(w, std::memory_order_release); return (int)(w - r); }

 private:
  std::vector<float> buf_;
  uint64_t cap_ = 0, mask_ = 0;
  alignas(64) std::atomic<uint64_t> w_{0};   // their own cache lines: the two threads do not bounce one line between them
  alignas(64) std::atomic<uint64_t> r_{0};
};

}  // namespace tpa
#endif
