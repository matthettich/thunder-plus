// N5: THE OWNER'S OWN SOUNDFONTS in the shells (both: the desktop compiles this file too). docs/port/OWN-FONTS.md has the messages, the costs and the reasons.
//
// The page cuts the ONE preset a pad plays out of the font (a small SoundFont file of its own) and sends it in pieces: open() makes one block of that size, data() copies each piece from the message straight to its place, and when the last
// byte is there a WORKER thread parses and decodes it (thunder_live_font_make: neither the bridge's thread, which must go on answering, nor the control thread, which must go on collecting, waits for that), frees the block and hands the
// finished font to the engine (thunder_live_font_take, a control call), which gives it to every pad of the kit that names it. Every answer goes to the page as a `font` event.
//
// WHO FREES IT: the page says which fonts the kit uses (close() for one it does not any more); the engine frees the samples when the last voice that reads them has ended. An engine that is rebuilt has none.
// THREADS: open / data / close / reset from one thread at a time (the bridge's worker; a lock all the same), run() on the worker. No audio thread here.
#ifndef TPA_OWN_FONTS_H
#define TPA_OWN_FONTS_H
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <utility>

#include "pad_filler.h"
#include "thread_guard.h"
#include "thunder/live.h"

namespace tpa {

class OwnFonts {
 public:
  using Call = std::function<int(std::function<int(thunder_live*)>, int timeoutMs)>;   // LiveEngine::call
  using Event = std::function<void(std::string)>;                                        // LiveEngine::pushEvent
  static constexpr int kLimit = THUNDER_LIVE_E_LIMIT, kMemory = THUNDER_LIVE_E_MEMORY, kArg = THUNDER_LIVE_E_ARG;

  ~OwnFonts() { stop(); }
  // Before the first open. `room`: what the engine's budget leaves now (any thread).
  void bind(Call call, Event event, std::function<uint64_t()> room, SfHostState* st) { call_ = std::move(call); event_ = std::move(event); room_ = std::move(room); st_ = st; std::lock_guard<std::mutex> g(m_); stop_ = false; }
  // The engine goes: no more work, the worker is joined (it may be inside a decode: up to a few seconds).
  void stop() {
    { std::lock_guard<std::mutex> g(m_); stop_ = true; in_.clear(); q_.clear(); }
    cv_.notify_all(); if (t_.joinable()) t_.join();
  }

  // A preset font of `n` bytes is coming, for the pads whose voice says `name` (ownFontName). `pcm`: what the page knows it decodes to, in bytes (0: not known): refused here rather than after the transfer.
  int open(int64_t key, const std::string& name, int64_t n, int64_t pcm) {
    if (key < 0 || name.empty() || n < 12 || n > (int64_t)1 << 30 || pcm < 0) return kArg;
    const uint64_t room = room_ ? room_() : 0;
    if ((uint64_t)pcm > room || (uint64_t)n > room) {
      SfHostState* st = st_; return call_ && call_([st, name](thunder_live* L) { return ownFontMakeRoom(L, *st, name) ? 1 : 0; }, 5000) == 1 ? THUNDER_LIVE_E_BUSY : kLimit;
    }                         // (a file of PCM decodes to twice its size: `pcm` says so)
    std::lock_guard<std::mutex> g(m_);
    if (stop_) return THUNDER_LIVE_E_STATE;
    uint64_t held = 0; for (auto& e : in_) held += e.second.n; for (auto& j : q_) held += j.in.n;
    if (held + (uint64_t)n > room) return THUNDER_LIVE_E_BUSY;                             // (the ones before it first: the page asks again)
    In f; f.name = name; f.n = (uint64_t)n; f.block.reset(new (std::nothrow) uint8_t[(size_t)n]); if (!f.block) return kMemory;
    in_[key] = std::move(f);
    return 0;
  }
  // Bytes [off, off + n), in order. The last ones start the decode; its result comes as an event.
  int data(int64_t key, int64_t off, const uint8_t* bytes, int64_t n) {
    std::unique_lock<std::mutex> g(m_);
    auto it = in_.find(key); if (it == in_.end() || !bytes || n <= 0 || off < 0 || (uint64_t)off != it->second.got || (uint64_t)n > it->second.n - it->second.got) return kArg;
    std::memcpy(it->second.block.get() + off, bytes, (size_t)n); it->second.got += (uint64_t)n;
    if (it->second.got < it->second.n) return 0;
    q_.push_back(Job{key, std::move(it->second)}); in_.erase(it);
    if (!t_.joinable()) t_ = std::thread([this] { guardedRun("own fonts", &fault_, [this] { run(); }); });
    g.unlock(); cv_.notify_all();
    return 0;
  }
  // No voice of the page's kit uses it any more (or its transfer is given up).
  int close(int64_t key) {
    std::string name;
    { std::lock_guard<std::mutex> g(m_); in_.erase(key); for (size_t i = 0; i < q_.size();) if (q_[i].key == key) q_.erase(q_.begin() + (std::ptrdiff_t)i); else i++; if (now_ == key) drop_ = true; }
    SfHostState* st = st_; return call_([st, key](thunder_live* L) { ownFontClose(L, *st, key); return 0; }, 5000);
  }
  // A new page said hello: it knows none of these. The pads that play one keep it until the page's kit says otherwise or its own copy arrives.
  void reset() {
    { std::lock_guard<std::mutex> g(m_); in_.clear(); q_.clear(); if (now_ >= 0) drop_ = true; }
    SfHostState* st = st_; if (call_) call_([st](thunder_live* L) { ownFontClose(L, *st, -1); return 0; }, 5000);
  }
  uint64_t room() const { return room_ ? room_() : 0; }   // what the engine's budget leaves now (a refusal for want of it says so)
  bool threadFailed() const { return fault_.failed(); }

 private:
  struct In { std::string name; std::unique_ptr<uint8_t[]> block; uint64_t n = 0, got = 0; };
  struct Job { int64_t key = -1; In in; };
  struct Hold { thunder_live_font* f = nullptr; int id = -1; ~Hold() { thunder_live_font_free(f); } };   // a task that never runs frees the font with its closure
  void run() {
    for (;;) {
      Job j;
      { std::unique_lock<std::mutex> g(m_); cv_.wait(g, [this] { return stop_ || !q_.empty(); }); if (stop_) return; j = std::move(q_.front()); q_.pop_front(); now_ = j.key; drop_ = false; }
      try { one(j); } catch (...) { { std::lock_guard<std::mutex> g(m_); now_ = -1; drop_ = false; } event_("{\"t\":\"font\",\"key\":" + std::to_string((long long)j.key) + ",\"rc\":" + std::to_string(kMemory) + ",\"st\":2,\"held\":0}"); }   // (no memory for one: the next may be smaller)
    }
  }
  void one(Job& j) {
      auto h = std::make_shared<Hold>(); uint64_t held = 0;
      int rc = thunder_live_font_make(j.in.block.get(), (size_t)j.in.n, room_ ? room_() : 0, &h->f, &held);
      j.in.block.reset();
      bool drop; { std::lock_guard<std::mutex> g(m_); if (stop_) return; drop = drop_; }
      if (rc == 0 && !drop) {
        SfHostState* st = st_; const std::string name = j.in.name; const int64_t key = j.key;
        rc = call_([h, st, name, key](thunder_live* L) {
          if (h->f) { const int id = thunder_live_font_take(L, h->f); if (id < 0) return id; h->f = nullptr; h->id = id; ownFontReady(L, *st, name, key, id); }   // (an E_BUSY retry of the publish does not take again)
          return thunder_live_pads_publish(L);
        }, 10000);
        if (rc == -1000) rc = THUNDER_LIVE_E_BUSY; else if (rc == -1001) rc = 0;            // (running: it will be in)
      }
      { std::lock_guard<std::mutex> g(m_); now_ = -1; if (drop_) { drop_ = false; if (!drop) drop = true; } }
      if (drop) { if (h->id >= 0 || rc == 0) { SfHostState* st = st_; const int64_t key = j.key; call_([st, key](thunder_live* L) { ownFontClose(L, *st, key); return 0; }, 5000); } return; }   // (closed meanwhile: the page does not wait for it)
      event_("{\"t\":\"font\",\"key\":" + std::to_string((long long)j.key) + ",\"rc\":" + std::to_string(rc) + ",\"st\":2,\"held\":" + std::to_string((unsigned long long)held) + (rc == kLimit ? ",\"room\":" + std::to_string((unsigned long long)room()) : std::string()) + "}");
  }

  Call call_; Event event_; std::function<uint64_t()> room_; SfHostState* st_ = nullptr;
  std::mutex m_; std::condition_variable cv_; std::thread t_; ThreadFault fault_;
  std::map<int64_t, In> in_; std::deque<Job> q_; int64_t now_ = -1; bool drop_ = false, stop_ = false;   // now_: the key being decoded; drop_: it was closed meanwhile
};

}  // namespace tpa
#endif
