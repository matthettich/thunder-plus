// N2 H1a: the Android shell's side of the LIVE host (thunder_live_*), with no Android header in it so that a Linux test can run it (native/tests/test_android_live_engine.cpp).
//   AUDIO     LiveEngine::render: the body of the device callback. flush-to-zero, then thunder_live_process in pieces of at most max_block. No allocation, no lock, no log, no JNI.
//   CONTROL   ONE thread (the control thread) makes every CONTROL call of live.h: callers hand it a function with call() and wait for the result; it retries E_BUSY after the next audio
//             callback and runs thunder_live_collect every few ms (live.h: "a host that makes no call for a while must call it every few milliseconds").
//   POLLER    ONE thread calls thunder_live_poll and keeps the latest state for the UI; it also hands the host's latency and underrun counts to thunder_live_host_stats every 100 ms.
//   RENDERER  (F4d step 3, only with Config::renderAhead) ONE ordinary thread that makes every thunder_live_process call: whole 128-frame quanta into a lock-free ring (ahead_ring.h), kept `target` frames full.
//             render() then only COPIES out of the ring (zeros and a count when it is short; it never waits and never calls the core). Design: docs/port/SCREENOFF-NOTES.md, "the render-ahead thread".
// Threads: see docs/port/N2-PLAN.md section 5 and live.h THREAD LEGEND. Nothing here is on the audio thread but render().
#ifndef TPA_LIVE_ENGINE_H
#define TPA_LIVE_ENGINE_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

#include "ahead_ring.h"
#include "short_read_fade.h"
#include "thread_guard.h"
#include "live_events.h"
#include "own_fonts.h"
#include "pad_filler.h"   // SfHostState (n1/live-soundfont)
#include "thunder/live.h"

namespace tpa {

// The poller's STATE record carries THUNDER_LIVE_ST_* (1 playing, 2 stopped, 3 ended); everything above the poller (statusJson, LiveState.kt, the MIDI hook) speaks THUNDER_LIVE_STATE_* (0 idle, 1 playing, 2 ended, 3 held).
// ONE mapping, here (verify-n2 F3): STOPPED -> IDLE (a user Stop shows "stopped"), ENDED -> ENDED (a natural end shows "song ended"). The HELD record sets HELD directly.
inline int stateOfRecord(int st) { return st == THUNDER_LIVE_ST_PLAYING ? THUNDER_LIVE_STATE_PLAYING : st == THUNDER_LIVE_ST_ENDED ? THUNDER_LIVE_STATE_ENDED : THUNDER_LIVE_STATE_IDLE; }

void setFlushToZero();   // arm64 FPCR.FZ / x86 FTZ+DAZ for the calling thread (the audio thread is the system's: set at the top of every callback; cheap)

// F4d step 3: what the shell does ON the renderer thread (its priority, its ADPF session). Plain function pointers, called by that thread only: start once before its first quantum,
// work after every quantum (the time the quantum took, and the quantum's own length), stop once when it leaves. All optional.
struct RendererHooks {
  void* user = nullptr;
  void (*start)(void* user, int64_t quantumNs) = nullptr;
  void (*work)(void* user, int64_t workNs, int64_t quantumNs) = nullptr;
  void (*stop)(void* user) = nullptr;
  // 30 Nov (build 1010: a click switching apps at 70 % renderer load): CATCH-UP. Called (on the renderer thread, between quanta) when the renderer starts catching up to a raised
  // floor (on = true: the shell's floor put the target more than one ordinary target above the ring's fill: the app is leaving the screen, a PLAY, an unfold) and when it has
  // (on = false: the ring is within a quantum of the target again, or the floor was lifted). Only on those edges, never per quantum: a shell may make a binder call here (the
  // renderer's ADPF target is tightened while it catches up, so the governor gives it the clock to fill the ring before the busiest moment). Optional.
  void (*pace)(void* user, bool on, int64_t quantumNs) = nullptr;
};

// F4d step 3: the ring and the renderer as a status line needs them (LiveEngine::aheadStats). Any thread.
struct AheadStats {
  bool on = false, parked = false;
  int depth = 0, target = 0, fill = 0, fillMin = 0, cbMax = 0;   // quanta; frames; frames now; the lowest fill a callback met since the last read (-1: no callback since); the largest callback seen
  uint64_t shortReads = 0, shortFrames = 0, quanta = 0;          // since create
  double loadPeak = 0, loadAvg = 0;                               // the renderer's time for a quantum over the quantum's length (1 = real time)
  int64_t worstNs = 0;                                            // the slowest quantum since the last read
  int64_t wakeNs = 0;                                             // the longest WAIT since the last read: from the first callback that left the ring a quantum short of its target to the start of the renderer's next quantum
                                                                  // (the thread kept waiting, or still inside a slow quantum: either way how long the ring went unserved)
  int floor = 0;                                                  // the shell's floor on the depth, quanta (0: none): setAheadFloor
  int64_t wakeMaxNs = 0;                                          // the longest such wait since create (never reset: the status line is not read while the screen is off)
  int fillMinEver = -1;                                           // the lowest fill a callback met since create (after the first second's start-up)
  int catchups = 0;                                               // 30 Nov: how often the renderer caught up to a raised floor (RendererHooks::pace), since create
  int64_t catchupMaxNs = 0, catchupLastNs = 0;                    // the longest catch-up since create, and the last one (from the raise to the ring at the floor)
  bool catching = false;                                          // catching up now
  // 1 Dec: the screen-off diagnostics (LiveEngine::setHidden: the shell says the app is really hidden, onStop). Counted since create; never reset by a read.
  bool hidden = false;
  uint64_t hidShortReads = 0, hidShortFrames = 0;                 // short reads (and the frames they lacked) that happened while hidden; shown = shortReads - hidShortReads
  int64_t hidGapMaxNs = 0;                                        // the longest time between the STARTS of two renderer quanta while hidden, where the ring was still under its target after the first (so the renderer should have gone straight on): how long the system kept it off the CPU (includes the quantum's own work)
  // 1 Dec: the ADAPTIVE depth (LiveEngine::Config::adaptive). adapt: quanta the engine itself holds the ring at after short reads (0: nothing learned, the user's depth rules).
  bool adaptOn = false, adaptArmed = false, adaptEpisode = false; int adapt = 0, adaptCap = 0, adaptGrows = 0, adaptPeak = 0;   // grows: how often it was raised since create; peak: the highest it has been; armed: it is watching the short reads (the ring has been full since the start / the last park / the last larger callback's look); episode: a shortfall was learned from and the ring has not refilled to the target yet (more short reads of the same one only deepen it, see Config::adaptive)
};

class LiveEngine {
 public:
  static constexpr int kAheadMin = 2, kAheadMax = 64;   // quanta: the USER's depth and the learned (adaptive) one
  // 1 Dec: the shell's FLOOR may be deeper than the user's depth ever is: the real background (onStop) holds the ring at kHiddenQuanta (live_jni.cpp, 144 q = 384 ms at 48 kHz) so a renderer the system keeps
  // off the CPU for up to that long (the Fold, screen off, no wake lock: 48 short reads under a 128 ms floor) still has audio to hand over. 192 q = 512 ms (GUESS: headroom over 144; the ring below holds it).
  static constexpr int kFloorMax = 192;
  struct Config {
    double sampleRate = 48000;
    int maxBlock = 4096;                      // the most frames one render() piece passes to the core (render() splits a larger callback)
    uint64_t padBytes = (uint64_t)128 << 20;  // opts.max_pad_bytes: a phone host passes 128 MiB (live.h THUNDER_LIVE_DEFAULT_PAD_BYTES)
    uint64_t chainsBytes = (uint64_t)256 << 20;   // opts.chains_bytes, used only when the header has F_CHAINS (GUESS: 256 MiB on a phone; the lead decides in H1d)
    bool chains = true;                       // ask for F_CHAINS when the header has it
    // F4d step 3. false (the default: every host test of the direct path): render() calls the core itself, as before. true: the renderer thread does, render() copies.
    bool renderAhead = false;
    int aheadQuanta = 4;                      // the ring depth the renderer keeps, in quanta (kAheadMin .. kAheadMax); setAhead changes it while running
    int ringFrames = 32768;                   // the ring's size (a power of two; the target never passes it less one quantum). 1 Dec: 32768 (was 16384) so the hidden floor of 144 q = 18432 frames fits (256 KiB of floats, was 128 KiB)
    // 1 Dec (the Fold, ELECTRO on the phone's speaker: 79 short reads mid-song at depth 4, renderer avg 64 % / peak 88 %): the ADAPTIVE depth. false (the default: every host test
    // written before it): the ring is as deep as the user's depth and the shell's floor say. true: the renderer also LEARNS a depth of its own from the short reads (see adaptTick in
    // live_engine.cpp): up by kAdaptStep quanta (or by what the read was short of, plus two) per short read, never over adaptCapQuanta (the cost is pad latency: 128 frames a quantum);
    // back down one quantum at a time after adaptHoldSec of rendered audio without a short read, then one more every adaptDecaySec; a short read after a step down goes back to the
    // depth before that step (not past it) and doubles the hold
    // (to kAdaptHoldMaxSec at most), so a song that needs the depth keeps it. Never learned from: short reads while the renderer is parked or the ring has not yet been full since
    // (a start, a stream rebuild), a read by a callback LARGER than any before it (the target follows the callback's size: that read was short of frames nobody had asked for),
    // and short reads while the shell's floor is what sets the target (the background, a PLAY boost, a Bluetooth hold: deeper than the cap already).
    // One shortfall is ONE growth (3 Dec review): the short reads from the first one until the ring is back at its target are an episode; the step is worked out from the whole deficit of the
    // episode (as if it had been seen in one look), and the episode ends at the first look that sees no new short read and the ring refilled. The look that sees a LARGER callback than before
    // only disarms (it arms again at a later look, counting from there). What was learned, the doubled hold and the step-down memory are forgotten by discardRing and by an off -> on toggle
    // (setAdaptive): both only raise a flag that the renderer consumes at its next look. A short read at the learned depth restarts the hold on purpose (it was needed there), so a song that
    // keeps coming up short keeps its depth; the cost is bounded by the cap.
    bool adaptive = false;
    int adaptCapQuanta = 16;                  // GUESS: 42.7 ms at 48 kHz (the owner's hand setting that stopped the clicks was 8)
    double adaptHoldSec = 30, adaptDecaySec = 10;   // GUESSES (seconds of RENDERED audio, so a test can run them fast)
  };
  static constexpr int kAdaptStep = 4;        // quanta
  static constexpr double kAdaptHoldMaxSec = 600;

  LiveEngine() = default;
  ~LiveEngine() { destroy(); }
  LiveEngine(const LiveEngine&) = delete;
  LiveEngine& operator=(const LiveEngine&) = delete;

  // CONTROL (once). F_EFFECTS | F_MASTER | F_METERS | F_MIDI, plus F_CHAINS when built against a header that has it. false: `err` says why.
  bool create(const Config& c, std::string* err);
  // Starts / stops the control and poller threads (create first; stopThreads before destroy).
  bool startThreads();   // false: a worker thread could not be created; the ones already started are joined and the engine is stopped (NAT-045)
  void stopThreads();
  // After the audio callback has stopped and the threads are joined.
  void destroy();
  bool created() const { return L_ != nullptr; }
  bool chainsOn() const { return chainsOn_; }   // the host was created with F_CHAINS
  const Config& config() const { return cfg_; }
  thunder_live* handle() const { return L_; }   // control-thread use only: the pointer is not protected against destroy()
  int64_t engineOffset();                       // ANY thread: host frame - engine frame, 0 when destroyed (guarded against destroy(), verify-n2 F10)

  // AUDIO. `out` is interleaved stereo, `frames` frames. Never allocates, never blocks. Silence when the engine is not created or the handle is dead.
  // With renderAhead it copies from the ring: what is missing is zeros, counted (shortReads / shortFrames); the host frame does not move over zeros. The cut is concealed
  // (short_read_fade.h: a 2.5 ms fade out before the gap, a hold-and-ramp tail where the ring left no room, a 2.5 ms fade in after it); full reads are untouched.
  void render(float* out, int frames, int64_t wallNs);

  // F4d step 3 (all no-ops / zeros without renderAhead).
  bool renderAhead() const { return cfg_.renderAhead; }
  void setRendererHooks(const RendererHooks& h) { hooks_ = h; }   // before startThreads
  int setAhead(int quanta);                                       // ANY thread, while running too: the depth it kept (clamped). The renderer fills up to it / lets the callback drain down to it
  int ahead() const { return depth_.load(std::memory_order_relaxed); }
  // ANY thread. A floor under the depth for as long as the shell says so (0: none; the screen is off / the app is not in front: nobody plays pads, so latency is free and a deep ring
  // rides out a renderer the system keeps waiting). The user's depth is not touched: floor 0 and the ring drains back to it by itself (the renderer waits while the callback reads).
  void setAheadFloor(int quanta);                                 // clamped to kAheadMin .. kFloorMax
  // ANY thread. The shell says the app is REALLY hidden (onStop; not the short busy / focus floors): only the diagnostics change (hidden short reads, the renderer's longest gap), nothing else.
  void setHidden(bool on) { hidden_.store(on, std::memory_order_relaxed); }
  bool aheadFull() const;                                         // ANY thread: the ring is within a quantum of its target (or there is no ring): what a shell waits for after raising the floor
  int aheadTarget() const;                                        // frames: max(max(depth, floor) x 128, the largest callback seen rounded up to quanta + 2 quanta), at most the ring less one quantum
  int aheadTargetNoFloor() const;                                 // frames: the same without the shell's floor (what the ring holds on screen: the user's depth or the adaptive one, whichever is deeper)
  // ANY thread, while running too. The adaptive depth on / off and its cap in quanta (clamped to kAdaptStep .. kAheadMax; 0 keeps the cap). Off drops what was learned at the renderer's next look.
  void setAdaptive(bool on, int capQuanta = 0);
  int adaptive() const { return adapt_.load(std::memory_order_relaxed); }   // quanta now (0: nothing learned)
  // CONTROL side (one caller at a time: the shell holds g_life). park: returns when the renderer has finished its quantum and waits: no process call runs until unpark. Also returns when the threads are stopped.
  void parkRenderer();
  void unparkRenderer();
  // Parked AND no callback running (the stream is stopped): drops the ring's content and forgets the old stream's callback size. Returns the frames dropped.
  int discardRing();
  AheadStats aheadStats(bool resetWindow);
  int ringFill() const { return ring_.ready() ? ring_.fill() : 0; }   // ANY: frames in the ring now (a status figure; the callback's own view is aheadStats().fill)
  uint64_t shortReads() const { return shortReads_.load(std::memory_order_relaxed); }
  double rendererLoad() const { return rLoadPeak_.load(std::memory_order_relaxed); }       // the PEAK hold
  double rendererLoadAvg() const { return rLoadAvg_.load(std::memory_order_relaxed); }     // the ~1 s average
  // process calls so far, by whoever makes them (the callback, or the renderer): what empties the core's command and song rings. audioCalls() stays the count of DEVICE callbacks.
  int64_t engineCalls() const { return procCalls_.load(std::memory_order_relaxed); }

  // H2: the host frame the LAST callback started at, and when (CLOCK_MONOTONIC): the shell's estimate of "now" on the host's frame count (a MIDI-in message's `f`). hostFrameAt(ns) = that frame plus the time since
  // at the stream's rate. 0 before the first callback. Any thread.
  int64_t hostFrameAt(int64_t ns) const {
    const int64_t f = cbFrame_.load(std::memory_order_relaxed), t = cbNs_.load(std::memory_order_relaxed);
    if (t <= 0) return 0;
    const int64_t d = ns <= 0 ? 0 : ns - t;
    return f + (int64_t)((double)d * 1e-9 * cfg_.sampleRate);
  }
  // The host frame the NEXT callback will start at (audio thread, or any after it stopped). With offset(), what the MIDI clock map needs.
  // With renderAhead: the ring's read position (the renderer counts the host's frames; the callback's place on that count is what it has read).
  int64_t hostFrameNow() const { return cfg_.renderAhead ? (int64_t)ring_.readPos() : frame0_; }
  // The engine offset (host frame - engine frame), thunder_live_engine_offset: wait-free, any thread. 0 when no host.
  int64_t engineOffsetRT() const { int64_t o = 0; if (L_) thunder_live_engine_offset(L_, &o); return o; }   // AUDIO thread only (no lock: the stream is stopped before destroy()); every other thread uses engineOffset()
  // n1/clock-follow: one clock / transport message (F8 FA FB FC, F2) of a MIDI input to the core (thunder_live_clock_in; live.h section 10). The MIDI reader thread only (one at a time); wait-free in the core,
  // no allocation. true = the core took it (the shell then does NOT send it to the page); false = follow is off, no host, or the ring was full (the shell sends it on as a `midi.in` event as before).
  bool clockIn(uint64_t token, const uint8_t* bytes, int n, int64_t ns);
  // A bridge event made by the shell itself (midi.in, midi.ports ...): goes out with the core's, in the same drained list. Any thread.
  void pushEvent(std::string json, bool critical) { events_.push(std::move(json), critical); }
  // Called by the poller thread for every STATE record (state 0 stopped, 1 playing, 2 ended, 3 held). Set before startThreads.
  // B1: run by the poller thread about every 100 ms (never by a caller thread): work that waits for the control thread, such as the MIDI clock map's latency floor, belongs here, not on main.
  void setTickHook(std::function<void()> f) { tickHook_ = std::move(f); }
  void setStateHook(std::function<void(int)> f) { stateHook_ = std::move(f); }

  // H1c: the SHELL's output gain (audio-focus ducking), applied after the core's master and safety limiter, so the page's master volume is never touched. Any thread; the audio thread ramps to it
  // over 150 ms (no click). 1 = unity.
  void setDuck(float g) { duckTarget_.store(g < 0.f ? 0.f : (g > 1.f ? 1.f : g), std::memory_order_relaxed); }
  float duck() const { return duckTarget_.load(std::memory_order_relaxed); }

  // CONTROL from any thread, one at a time or many: `fn` runs on the control thread. E_BUSY (-8) is retried after the next audio callback until timeoutMs; the result is fn's last return.
  // Returns -1000 when the control thread is not running, or the wait timed out BEFORE the control thread started `fn` (the task is dropped: it never runs, nothing changed).
  // Returns -1001 when the wait timed out while `fn` was already RUNNING (or its E_BUSY retries were): UNKNOWN, the work may still be applied (a load may be half or fully in). The caller must not assume "nothing changed".
  int call(std::function<int(thunder_live*)> fn, int timeoutMs = 5000);
  bool threadFailed() const { return fault_.failed(); }              // NAT-006: a worker (control, poller, renderer) threw and ended; or a control task threw (it completed with E_INTERNAL)
  const char* threadFaultText() const { return fault_.what(); }      // the first failure's text; threadFaultWhere() names the thread
  const char* threadFaultWhere() const { return fault_.where(); }
  bool running() const { return run_.load(); }   // the control thread is up: a -1000 from call() with running() true was a TIMEOUT, not "no control thread"

  // The host's output latency (frames) and xrun count as the stream knows them; the poller passes them to thunder_live_host_stats.
  void setHostStats(int outLatencyFrames, int underruns) { outLat_.store(outLatencyFrames, std::memory_order_relaxed); under_.store(underruns, std::memory_order_relaxed); }

  // The latest state the poller has seen, as one JSON object (state, row, step, bpm, frames, voices, meters, errors since create, the last records). Any thread.
  std::string statusJson();
  // thunder_live_stats as JSON (control side may call: stats_get is ANY).
  std::string statsJson();
  // The records the poller saw since the last call, as the bridge's JSON events, one per line ("" when none): live_events.h. Any thread.
  std::string drainEvents() { return events_.drain(); }
  size_t eventsDropped() const { return events_.dropped(); }
  int64_t audioCalls() const { return calls_.load(std::memory_order_relaxed); }
  // n1/live-soundfont: this engine's SoundFont state (pad_filler.h applySfPads): written inside call() tasks (the control thread), its refused bits read by SongFit from any thread (atomics).
  SfHostState& sfState() { return sf_; }
  const SfHostState& sfState() const { return sf_; }
  // N5: the owner's own fonts on their way to this engine (own_fonts.h). The bridges' worker threads.
  uint64_t padRoom();   // what max_pad_bytes leaves now. Any thread
  OwnFonts& fonts() { return fonts_; }
  // n1/live-pad-masks: this engine's live-pad track masks (pad_filler.h LiveMaskState): CONTROL THREAD only (inside call() tasks), its counters any thread.
  LiveMaskState& maskState() { return masks_; }
  const LiveMaskState& maskState() const { return masks_; }
  // "A kit slot per track" and the page's own pads (pad_filler.h KitSlotState): CONTROL THREAD only (inside call() tasks).
  KitSlotState& kitSlots() { return kitSlots_; }
  // n1/live-pad-note-on (live.h thunder_live_live_ready, caps2 THUNDER_LIVE_CAP2_LIVE_PAD): the CONTROL thread asks the core after every task and every idle collect (a few relaxed loads when nothing moved) and,
  // when the report's gen moved or a resend was asked, pushes ONE critical event {t:"live.ready", gen, pads:[[pad, mask], ...]}: mask = bits 0 .. 31 (the tracks note.on can name) of the tracks a hand-played
  // note.on plays that live-engine pad's ENGINE on now; a pad not listed plays no engine by hand (the page plays the key itself). resendReady (ANY thread): the next check sends the report even if nothing moved
  // (the bridges call it at every hello: a new page knows nothing). With a core header without caps2 bit 1: never sends.
  void resendReady() { readyResend_.store(true, std::memory_order_relaxed); }
  uint32_t readySent() const { return readySent_.load(std::memory_order_relaxed); }   // events sent (tests)

 private:
  SfHostState sf_;
  OwnFonts fonts_;
  LiveMaskState masks_;
  KitSlotState kitSlots_;
  struct Task {
    std::function<int(thunder_live*)> fn;
    std::mutex m; std::condition_variable cv; bool done = false; bool abandoned = false; bool started = false; int rc = 0;   // started / abandoned: under m
    int64_t deadlineNs = 0;
  };
  void controlLoop();
  void readyTick();                           // CONTROL thread (n1/live-pad-note-on)
  uint32_t readyGen_ = 0; bool readyHave_ = false;   // CONTROL: the gen last sent
  std::atomic<bool> readyResend_{false};
  std::atomic<uint32_t> readySent_{0};
  void pollLoop();
  void renderLoop();                          // the RENDERER thread
  void renderFromRing(float* out, int frames, int64_t wallNs);   // AUDIO, renderAhead
  void applyDuck(float* out, int frames);     // AUDIO
  void outPeak(const float* out, int frames); // AUDIO
  void wakeRenderer();                        // ANY (the callback: one atomic add, and a futex wake only when the renderer sleeps)
  int64_t wallOfFrame(int64_t f) const;       // RENDERER: when the callback will reach host frame f (0: no callback yet)
  int targetOf(int depthOrFloor) const;       // ANY: aheadTarget() for a given max(depth, floor)
  void pace(int fill, int target, int64_t quantumNs);   // RENDERER: the catch-up edges (RendererHooks::pace)
  void adaptResetLearned();                   // RENDERER (adaptTick): forget the learned depth, the doubled hold and the step-down memory
  void adaptTick();                           // RENDERER, between quanta: the adaptive depth (a few relaxed loads when nothing happened; it reads the fill and the target itself, at its own look)
  void drainQueue();   // completes every queued task with -1000
  static int64_t monoNs();

  thunder_live* L_ = nullptr;
  std::shared_mutex lifeM_;                   // destroy() takes it exclusively to free the host; the ANY-thread getters (statsJson) take it shared (verify-n2 F10)
  Config cfg_;
  bool chainsOn_ = false;
  std::vector<float> l_, r_;                  // the audio thread's de-interleave scratch (max_block each), made at create
  int64_t frame0_ = 0;                        // the running host frame: the audio thread's alone
  std::atomic<float> outPk_[2] = {{0.f}, {0.f}};   // F4d: the output peak of the last callbacks (audio thread writes, statusJson reads)
  std::atomic<int64_t> calls_{0};
  std::atomic<float> duckTarget_{1.f};
  std::atomic<int64_t> cbFrame_{0}, cbNs_{0};
  std::function<void(int)> stateHook_;
  std::function<void()> tickHook_;
  float duckCur_ = 1.f;                       // the audio thread's alone
  std::atomic<int> outLat_{0}, under_{0};

  std::mutex qm_;
  std::condition_variable qcv_;
  std::deque<std::shared_ptr<Task>> q_;
  std::atomic<bool> run_{false};
  bool controlDead_ = false;                  // qm_: the control thread ended by an exception: call() answers -1000
  ThreadFault fault_;
  std::thread control_, poller_;

  // F4d step 3
  RendererHooks hooks_;
  AheadRing ring_;
  ShortReadFade fade_;                        // the audio thread's alone (made at create)
  std::vector<float> ql_, qr_;                // the renderer's quantum (128 each), made at create
  std::thread renderer_;
  std::atomic<int64_t> procCalls_{0};
  std::atomic<int> depth_{4}, floor_{0};
  std::atomic<bool> hidden_{false};           // 1 Dec: see setHidden
  std::atomic<uint64_t> hidShortReads_{0}, hidShortFrames_{0};
  std::atomic<int64_t> hidGapMaxNs_{0};
  std::atomic<int64_t> rWakeNs_{0}, rWakeMaxNs_{0};
  std::atomic<int64_t> askNs_{0};             // the callback: when it FIRST found the ring a quantum short (0: nothing outstanding). The renderer takes it at the start of its next quantum
  std::atomic<int> fillMinEver_{-1};
  bool catching_ = false; int64_t catchT0_ = 0;   // the renderer's alone
  std::atomic<int> catchups_{0}; std::atomic<int64_t> catchMaxNs_{0}, catchLastNs_{0}; std::atomic<bool> catchingPub_{false};
  // 1 Dec: the adaptive depth. adapt_ is read by anyone (the target); everything named ad* is the renderer's alone.
  std::atomic<bool> adaptOn_{false}, adArmedPub_{false}, adEpisodePub_{false}, adReset_{false};   // adReset_: set by discardRing / setAdaptive(off -> on) from any thread, consumed by the renderer's next look (the ad* fields are its alone)
  std::atomic<int> adapt_{0}, adaptCap_{16}, adaptGrows_{0}, adaptPeak_{0};
  bool adArmed_ = false, adDecayed_ = false, adEpisode_ = false, adEpGrew_ = false, adEpDecayed_ = false;   // episode: see Config::adaptive (base: the depth at its start; lost: frames short since; decayed: it began after a step down)
  uint64_t adEpLost_ = 0; int adEpBase_ = 0;
   // armed: the ring has been full since create / the last park (short reads before that are the ring filling, not a late renderer)
  uint64_t adSeenShort_ = 0, adSeenFrames_ = 0, adNextDecayAt_ = 0, adHoldFrames_ = 0; int adSeenCb_ = 0, adLastGood_ = 0;   // lastGood: the depth before the last step down (what a short read after it goes back to)   // (frames RENDERED: ring_.written())
  std::atomic<int> cbMaxSeen_{0};             // callback writes (frames), the renderer's target reads
  std::atomic<uint32_t> wakeWord_{0};         // the futex word: bumped by every callback (and by park / stop / setAhead)
  std::atomic<bool> rSleeping_{false};        // the renderer is in (or about to enter) its futex wait
  std::atomic<uint32_t> cbSeq_{0};            // seqlock over (cbFrame_, cbNs_) for wallOfFrame: the callback is the one writer
  std::atomic<uint64_t> shortReads_{0}, shortFrames_{0}, rQuanta_{0};
  std::atomic<int> fillLast_{0}, fillMin_{-1};
  std::atomic<double> rLoadPeak_{0.0}, rLoadAvg_{0.0};
  std::atomic<int64_t> rWorstNs_{0};
  std::mutex pm_; std::condition_variable pcv_;
  std::atomic<bool> parkWant_{false};         // written under pm_
  bool parked_ = false;                       // under pm_
  std::atomic<bool> parkedPub_{false};

  EventQueue events_;
  std::vector<float> telT_, telR_;
  std::vector<float> tscopeM_;   // n1/track-analysers: the poller's scratch for thunder_live_track_scope_poll (THUNDER_LIVE_TSCOPE_MAX_FRAMES floats)
  std::vector<float> scopeM_;   // n1/spectrum-tap: the poller's scratch for thunder_live_scope_poll (THUNDER_LIVE_SCOPE_MAX_FRAMES floats)
  std::unique_ptr<thunder_live_chtel_frame> chTelF_;   // n1/chains-readouts: the poller's scratch for thunder_live_chains_tel_poll (made at create, ~77 KB)
  std::vector<float> rsL_, rsR_; int64_t rsRid_ = 0;   // C4: the poller's scratch for thunder_live_resample_poll (grown to the take's length on E_LIMIT) and the take numbers of chains.resample events
  std::vector<char> stateTxt_;                // ML-3d: the poller's scratch for thunder_live_fx_state_poll            // ML: the poller's scratch for thunder_live_fx_tel_poll (made at create)
  std::mutex sm_;                             // the status (poller writes, anyone reads)
  struct Status {
    int state = 0; int row = 0, step = 0; double bpm = 0; int64_t clockF = 0; int voices = 0; uint32_t under = 0; int outLat = 0;
    int64_t songRev = -1, padsId = -1; uint32_t lastSeq = 0; uint64_t records = 0, gaps = 0;
    float masterPk[2] = {0, 0};   // the meter bank's master peak (kept for the tests that read the record; the status JSON's pkL / pkR are outPk_)
    int errors = 0, fatal = 0; std::string lastError;
    uint32_t notesLate = 0, runnerSkips = 0;
  } st_;
};

}  // namespace tpa
#endif
