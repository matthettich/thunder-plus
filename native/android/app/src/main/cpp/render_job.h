// n1/native-render: THE APP'S EXPORT ON THE NATIVE CORE, the shells' half (both shells: the Android JNI and the desktop session compile this file; no Android header).
// `render.start` (page -> shell, an ask) runs RENDER SONG / RENDER STEMS as the page's renderOut does, but on the core's offline renderer over the live host's own song and pads
// (live.h "OFFLINE RENDER FROM THE LIVE HOST", core/src/render/render_snap.h), and WRITES THE FILE ITSELF (a stereo WAV, or a zip of WAVs for stems): nothing but small JSON crosses the bridge.
//
// THREADS. RenderJobs::start takes a snapshot the caller made on the live host's CONTROL thread (inside LiveEngine::call: thunder_live_render_snap_make) and runs ONE worker thread per job.
// The worker never touches the live host: it reads the snapshot (immutable) and its own render handles. The live audio thread, the control thread and the UI are never blocked by it.
// Events go into a small locked queue; the shell's pump takes them with poll() (every 20 ms, as the core's events). One job at a time (a second start while one runs: "busy").
//
// WHAT IS WRITTEN (the page's renderOut, index.html, line for line where it decides a sample):
//   1. the MIX (stem 0) is rendered from RENDER FROM until the song is over and every voice has ended (the render handle's own end test: the sequencer at its end, no voice sounding, the audio clock past
//      the sequencer's end), plus 0.05 s (the page's `end + 0.05`), plus 8 s when `tail` (the page's hasTailAny / chainsFeed: effect tails), into a float32 temp file beside the output;
//   2. with `tail`: the silence after the last sample above max(peak * 1e-4, 1e-6) is cut (50 ms kept) and the last 20 ms faded, as the page's `cut`;
//   3. the gain: normalise to 0.966 / peak (`norm`, which the page sends already false when the mastering limiter is on), else 0.999 / peak above full scale; float32 products as the page's Float32Array;
//   4. 16 or 24-bit PCM WAV (the page's wavN: clamp to -1..1, Math.round of s * 32767 / 8388607);
//   5. stems: each track as the page's pass(evs, {t}, N, ..., false, false) (render.h opts.stem), the mix's length, cut and gain, one WAV each, stored (no compression) in a zip after the mix, as zipBlob.
// The file is written as `<out>.part` and renamed to `out` when complete; a cancel or a failure deletes what was written. The page's own render is unchanged and is the fallback.
#ifndef TPA_RENDER_JOB_H
#define TPA_RENDER_JOB_H

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "thunder/live.h"

namespace tpa {

struct RenderSpec {
  int64_t rid = 0;                   // the page's render id (events carry it)
  bool stems = false;                // false: the mix as one WAV; true: a zip holding the mix and one WAV per stem track
  std::vector<int> stemTracks;       // stems: the tracks 1..32 (the page's keepT minus the sources heard through their bus), in the order the zip holds them
  std::vector<std::string> names;    // the file names inside the zip: [0] the mix, then one per stem track (stems only; checked: no path separators)
  int bits = 24;                     // 16 or 24
  bool norm = true;                  // normalise (the page sends ex.norm && !mastered)
  bool tail = false;                 // the song has effect tails (8 s more, then the silence is trimmed)
  int pdc = 1;                       // PDC mode 0 off / 1 auto / 2 on (the page's pdcMode)
  double maxSecs = 1200;             // the page's render limit (seq.time < 1200)
  double sampleRate = 0;             // the rate the page asked for (ex.sr); must equal the live host's (0: the live host's)
  bool hasSeed = false; uint32_t seed = 0;   // n1/render-seed (caps2 bit 3): render.start `seed` (0..4294967295), sent as thunder_render_opts.has_seed / seed on every pass; absent = as before
  std::string out;                   // the file the shell writes (the person's chosen path on a computer, the shell's cache on Android)
  std::string tmpDir;                // where the mix's float32 temp file goes (the system temp folder on a computer, the app's cache on Android)
  std::string name;                  // the file's name for the save dialog (Android) and the events (informational)
};

// Reads a render.start message into `out`. "" or why it is refused (the shell sends it as the err / error reply). `out.out` is not read from the message (the shell decides where the file goes) unless
// allowPath: the desktop takes the page's `path` (the Save dialog's answer) there.
std::string renderSpecFromJson(std::string_view json, bool allowPath, RenderSpec* out);

struct RenderJobState;

class RenderJobs {
 public:
  RenderJobs() = default;
  ~RenderJobs();
  RenderJobs(const RenderJobs&) = delete;
  RenderJobs& operator=(const RenderJobs&) = delete;
  // Starts a job over `snap` (taken over: freed by the job). "" started; else why not (another job runs, the rate differs, a bad spec): `snap` is freed then too.
  std::string start(thunder_live_render_snap* snap, const RenderSpec& spec);
  // Cancels the running job if its id is `rid` (-1: whatever runs). false: none such. The job ends at its next block (a few ms) with a `cancelled` event.
  bool cancel(int64_t rid);
  // The events waiting ("\n"-joined JSON objects; "" none). Any thread.
  std::string poll();
  bool busy() const { return running_.load(); }
  // Cancels a running job and joins its thread (the shell closing). Nothing starts after it.
  void shutdown();
  // Called on the job's thread after its last event was queued (ok: the file is complete at spec.out). Android: hands the file to the save dialog. Set before start.
  std::function<void(const RenderSpec& spec, bool ok, const std::string& json)> onDone;
  // Test seams: the read block (frames; default 512) and a hook called after every block of the mix pass (pos) so a test can cancel at a known point.
  int blockFrames = 512;
  std::function<void(int64_t pos)> testHook;

 private:
  void run(std::shared_ptr<RenderJobState> st);
  void push(const std::string& line, bool force = false);
  std::mutex m_, tm_;   // tm_: th_ and closed_ (start / shutdown)
  bool closed_ = false;
  std::deque<std::string> q_;
  std::thread th_;
  std::atomic<bool> running_{false};
  std::shared_ptr<RenderJobState> cur_;
};

}  // namespace tpa
#endif
