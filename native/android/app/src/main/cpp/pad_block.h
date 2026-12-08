// N2 (verify-n2 F9): a pad's sample block from thunder_live_alloc, owned by a holder the control TASK shares. A task the caller abandoned at a timeout (or the control thread never ran) is destroyed with its
// captures, and the holder then frees the block; once thunder_live_pad_take succeeded the block belongs to the core (owned = false). No Android, no JNI: test_android_live_stress.cpp uses it too.
#ifndef TPA_PAD_BLOCK_H
#define TPA_PAD_BLOCK_H
#include <memory>

#include "thunder/live.h"

namespace tpa {
struct PadBlock {
  float* p;
  bool owned = true;   // written by the control thread only (after a successful pad_take); read by the destructor after the task is gone
  explicit PadBlock(float* q) : p(q) {}
  PadBlock(const PadBlock&) = delete;
  PadBlock& operator=(const PadBlock&) = delete;
  ~PadBlock() { if (owned && p) thunder_live_free(p); }
};

// NAT-013: `b` (a block from thunder_live_alloc, or null) gets its owner BEFORE anything can throw. make_shared allocates the holder and its control block; if that throws (std::bad_alloc) no PadBlock
// exists yet, so the raw block is held meanwhile by a guard that frees it, and handed to the holder only once the holder exists. Returns null for a null `b`. `Alloc` is for the test only: it
// stands in for the make_shared that may throw.
struct PadBlockFree { void operator()(float* q) const { if (q) thunder_live_free(q); } };
template <class Make>
std::shared_ptr<PadBlock> adoptPadBlock(float* b, Make make) {
  std::unique_ptr<float, PadBlockFree> guard(b);
  std::shared_ptr<PadBlock> holder = make(b);   // may throw: `guard` frees the block on the way out
  guard.release();                                // the holder owns it now (its destructor frees it unless the core took it)
  return holder;
}
inline std::shared_ptr<PadBlock> adoptPadBlock(float* b) {
  return adoptPadBlock(b, [](float* q) { return std::make_shared<PadBlock>(q); });
}
}  // namespace tpa
#endif
