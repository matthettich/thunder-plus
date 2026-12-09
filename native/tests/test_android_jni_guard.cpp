// NAT-002 / 013 / 017 / 029 / 042 (the host-testable part): the JNI boundary catch (jni_guard.h) and the owning handle for a pad's sample block (pad_block.h adoptPadBlock).
// No JNI, no Android: the macros are used in plain functions with the return types the JNI entry points have. Allocation failures are REAL: the global operator new is switched to throw
// std::bad_alloc after N allocations, so std::make_shared (the holder of the pad block) fails the way it would under memory pressure.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "jni_guard.h"
#include "pad_block.h"

static std::atomic<int> g_failAfter{-1};   // < 0: never fail; n: the (n+1)th plain operator new throws
static std::atomic<long> g_blocks{0};      // outstanding nothrow array blocks (what thunder_live_alloc makes)
void* operator new(std::size_t n) {
  int f = g_failAfter.load();
  if (f == 0) { g_failAfter.store(-1); throw std::bad_alloc(); }
  if (f > 0) g_failAfter.store(f - 1);
  void* p = std::malloc(n ? n : 1); if (!p) throw std::bad_alloc(); return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { void* p = std::malloc(n ? n : 1); if (p) g_blocks.fetch_add(1); return p; }
void operator delete[](void* p) noexcept { if (p) g_blocks.fetch_sub(1); std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { if (p) g_blocks.fetch_sub(1); std::free(p); }

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// The shapes of the real entry points: an int code, a bool, a void, a "string" (here a const char*), each with its own error return.
static int jintLike(int mode) { TPA_JNI_TRY
  if (mode == 1) throw std::bad_alloc();
  if (mode == 2) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
  if (mode == 3) throw 42;   // not even a std::exception
  if (mode == 4) { std::vector<char> v; volatile std::size_t n = v.max_size(); v.resize(n + 1); return v[0]; }   // a real std::length_error from a container (past max_size: thrown by contract; a huge-but-legal size could be elided by the optimiser, as GCC did)
  return 7;
  TPA_JNI_CATCH("jintLike", -5)
}
static bool boolLike(bool t) { TPA_JNI_TRY if (t) throw std::runtime_error("x"); return true; TPA_JNI_CATCH("boolLike", false) }
static int g_voidRan = 0;
static void voidLike(bool t) { TPA_JNI_TRY g_voidRan++; if (t) throw std::bad_alloc(); g_voidRan += 10; TPA_JNI_CATCH("voidLike", (void)0) }
static const char* strLike(bool t) { TPA_JNI_TRY if (t) throw std::bad_alloc(); return "ok"; TPA_JNI_CATCH("strLike", "{}") }

// An owner released by unwinding to the catch: the shape of nativeAttachIn / nativeStart's guards.
struct Res { int* live; explicit Res(int* l) : live(l) { ++*live; } ~Res() { --*live; } };
static int withRes(int* live, bool t) { TPA_JNI_TRY Res r(live); if (t) throw std::bad_alloc(); return 1; TPA_JNI_CATCH("withRes", -1) }

int main() {
  const unsigned c0 = tpa::jniCaughtCount().load();
  CHECK(jintLike(0) == 7);
  CHECK(jintLike(1) == -5);
  CHECK(jintLike(2) == -5);
  CHECK(jintLike(3) == -5);
  CHECK(jintLike(4) == -5);
  CHECK(tpa::jniCaughtCount().load() == c0 + 4);   // only the throwing calls count
  CHECK(boolLike(false) && !boolLike(true));
  voidLike(false); CHECK(g_voidRan == 11); voidLike(true); CHECK(g_voidRan == 12);
  CHECK(std::string(strLike(false)) == "ok" && std::string(strLike(true)) == "{}");
  int live = 0; CHECK(withRes(&live, false) == 1 && live == 0); CHECK(withRes(&live, true) == -1 && live == 0);   // the guard's destructor ran before the catch returned

  // NAT-013: the raw block's owner.
  // (a) the holder's allocation really fails: the block is freed once and the exception reaches the caller (the JNI catch)
  { float* b = thunder_live_alloc(1000); CHECK(b && g_blocks.load() == 1);
    g_failAfter.store(0);
    bool threw = false; std::shared_ptr<tpa::PadBlock> h;
    try { h = tpa::adoptPadBlock(b); } catch (const std::bad_alloc&) { threw = true; }
    g_failAfter.store(-1);
    CHECK(threw); CHECK(!h); CHECK(g_blocks.load() == 0); }
  // (b) a make function that throws something else
  { float* b = thunder_live_alloc(10); bool threw = false;
    try { tpa::adoptPadBlock(b, [](float*) -> std::shared_ptr<tpa::PadBlock> { throw std::runtime_error("x"); }); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw); CHECK(g_blocks.load() == 0); }
  // (c) success: the holder owns the block, frees it when the task is dropped (the timeout case)
  { float* b = thunder_live_alloc(10); auto h = tpa::adoptPadBlock(b); CHECK(h && h->p == b && h->owned && g_blocks.load() == 1); h.reset(); CHECK(g_blocks.load() == 0); }
  // (d) success, then the core took the block (owned = false): the holder must not free it (the core does); the test frees it
  { float* b = thunder_live_alloc(10); auto h = tpa::adoptPadBlock(b); h->owned = false; h.reset(); CHECK(g_blocks.load() == 1); thunder_live_free(b); CHECK(g_blocks.load() == 0); }
  // (e) a null block: nothing to own, nothing freed
  { auto h = tpa::adoptPadBlock(nullptr); CHECK(h && h->p == nullptr); }
  // the whole path in the JNI shape: alloc, adopt (fails), the boundary returns the error code and nothing leaks
  { auto padTakeLike = [](bool failAlloc) -> int { TPA_JNI_TRY
      float* b = thunder_live_alloc(256); if (!b) return -5;
      if (failAlloc) g_failAfter.store(0);
      auto blk = tpa::adoptPadBlock(b); g_failAfter.store(-1); (void)blk; return 0;
      TPA_JNI_CATCH("padTakeLike", -5) };
    CHECK(padTakeLike(false) == 0 && g_blocks.load() == 0);
    CHECK(padTakeLike(true) == -5 && g_blocks.load() == 0); }
  if (fails) { std::printf("test_android_jni_guard: %d FAILED\n", fails); return 1; }
  std::printf("test_android_jni_guard: ok\n");
  return 0;
}
