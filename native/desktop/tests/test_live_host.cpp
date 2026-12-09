// H6: the live host (live_host.h) with a hand-driven output: start, a real song and kit from sounds/ELECTRO.thunder, play, the audio callback runs, events come out, stop, shutdown, restart.
#include <cmath>
#include <fstream>
#include <sstream>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#include "check.h"
#include "live_host.h"
#include "host_clock.h"
#include <cstdlib>
#include "pad_filler.h"
#include "rt/json.h"
#include "test_audio.h"
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
int main() {
  ManualOut* mo = nullptr;
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  CHECK(!host.active() && host.sampleRate() == 0, "not started");
  CHECK(host.songLoad("{}").rc == -2, "a load without an engine says so");
  std::string err; const int sr = host.start(true, &err);
  CHECK(sr == 48000 && host.active() && mo && mo->started_, "start: %d %s", sr, err.c_str());
  CHECK(host.start(true, &err) == 48000, "a second start is a no-op");
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  CHECK(file.size() > 1000, "fixture present");
  const std::string_view S = tpa::extractMember(file, "song"), K = tpa::extractMember(file, "kit");
  auto r = host.songLoad("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + std::string(S) + ",\"vars\":null,\"rev\":3,\"id\":1}");
  CHECK(r.ok, "song.load: rc %d %s", r.rc, r.err.c_str());
  tpa::FitResult fr; std::string fj;
  CHECK(host.fit(3, 0, &fr, &fj) && fr.pending && !fr.ok, "before a kit there is no verdict (pending)");
  auto k = host.kitLoad("{\"t\":\"kit.load\",\"kit\":" + std::string(K) + ",\"rev\":1}");
  CHECK(k.ok && k.pads > 0, "kit.load: rc %d, %d pads rendered, %d skipped", k.rc, k.pads, k.skipped);
  CHECK(host.fit(3, 0, &fr, &fj) && !fr.pending, "after the kit there is a verdict: %s", fj.substr(0, 160).c_str());
  { // NAT-012: a pad / variation upload larger than the core's limits is refused BEFORE anything is allocated or copied (the buffers below are tiny: a bridge that copied `frames` floats would read far past them)
    const uint8_t tiny[16] = {0};
    CHECK(host.padTake(0, tiny, nullptr, (int)THUNDER_LIVE_MAX_PAD_FRAMES + 1, 48000) == THUNDER_LIVE_E_LIMIT, "padTake: more frames than the core's limit");
    CHECK(host.padTake(0, tiny, nullptr, (1 << 27) + 1, 48000) == THUNDER_LIVE_E_LIMIT, "padTake: a mono pad above the 512 MiB ceiling");
    CHECK(host.padTake(0, tiny, tiny, 1 << 27, 48000) == THUNDER_LIVE_E_LIMIT, "padTake: a stereo pad of 1 GiB");
    CHECK(host.varSet(0, 'g', 1, 0, tiny, (1 << 27) + 1, 48000) == THUNDER_LIVE_E_LIMIT, "varSet: a variation above the ceiling");
    CHECK(host.padTake(0, tiny, nullptr, 0, 48000) == -1 && host.varSet(0, 'g', 1, 0, tiny, 0, 48000) == -1, "zero frames keep their old answer"); }
  CHECK(host.play(0, 0, 0, -1, -1, 0, 0, 0, -1, 0, 0, 1, 0, 0) == 0, "play");
  // drive the callback in 480-frame blocks the way a device does, a little faster than real time
  double peak = 0; bool finite = true; std::string events;
  for (int i = 0; i < 300; i++) {
    auto b = mo->tick(480);
    for (float f : b) { if (!std::isfinite(f)) finite = false; peak = std::fmax(peak, std::fabs(f)); }
    if (i % 20 == 19) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); events += host.drainEvents(); }
  }
  CHECK(finite && peak > 0.001, "audio is finite and not silent (peak %.4f)", peak);
  CHECK(events.find("\"t\":\"clock\"") != std::string::npos, "the event list has clock events");
  // 5 Dec: a clock event's nowNs is on the SHELL's clock (hostNowNs), the one that stamps wallNs. On macOS the engine file's CLOCK_MONOTONIC counts the time asleep and hostNowNs does not:
  // apple_clock_shim.h makes them one (on a Mac that has slept since boot this check fails without it).
  { const size_t at = events.rfind("\"nowNs\":"); CHECK(at != std::string::npos, "clock events carry nowNs");
    if (at != std::string::npos) { const long long nn = std::atoll(events.c_str() + at + 8); const long long d = (long long)tpd::hostNowNs() - nn;
      CHECK(d >= 0 && d < 5000000000LL, "nowNs is the shell's clock (hostNowNs - nowNs = %lld ms)", d / 1000000); } }
  CHECK(events.find("\"t\":\"state\"") != std::string::npos || events.find("\"t\":\"pos\"") != std::string::npos, "the event list has state / pos events");
  CHECK(events.find("\"t\":\"meters\",") != std::string::npos, "a PLAY switches the 70-float meters record on (the page's track / master meters): no page call needed");
  CHECK(host.load() >= 0 && host.loadAvg() >= 0, "load figures (peak hold and average)");
  CHECK(host.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }) == 0, "stop");
  for (int i = 0; i < 4; i++) mo->tick(480);
  host.shutdown();
  CHECK(!host.active(), "shutdown closes the output");
  CHECK(host.start(true, &err) == 48000 && host.active(), "start again after a shutdown");
  // Review P2-2: a fit in flight must not hold the life lock. Hold a fit open inside the hook (a latch), then shutdown must return while it is still held.
  CHECK(host.songLoad("{\"t\":\"song.load\",\"title\":\"x\",\"S\":" + std::string(S) + ",\"vars\":null,\"rev\":4,\"id\":2}").ok, "song.load for the fit test");
  CHECK(host.kitLoad("{\"t\":\"kit.load\",\"kit\":" + std::string(K) + ",\"rev\":2}").ok, "kit.load for the fit test");
  std::mutex hm; std::condition_variable hcv; bool entered = false, release = false; size_t seenSong = 0, seenKit = 0; std::atomic<bool> fitDone{false};
  host.setFitHook([&](std::string_view song, std::string_view kit, uint32_t caps, uint64_t mx, bool lxr, const tpa::FitContext& ctx) {
    std::unique_lock<std::mutex> lk(hm); entered = true; hcv.notify_all();
    hcv.wait(lk, [&] { return release; });   // held open
    std::this_thread::sleep_for(std::chrono::milliseconds(50));   // the shutdown has torn the host down by now: the copied texts must still be alive
    seenSong = song.size(); seenKit = kit.size();
    return tpa::songFit(song, kit, caps, mx, lxr, ctx);
  });
  tpa::FitResult slow; std::string sj; bool fitOk = false;
  std::thread fitter([&] { fitOk = host.fit(5, 0, &slow, &sj); fitDone = true; });
  { std::unique_lock<std::mutex> lk(hm); CHECK(hcv.wait_for(lk, std::chrono::seconds(10), [&] { return entered; }), "the fit reached the hook"); }
  auto sd = std::async(std::launch::async, [&] { host.shutdown(); });
  const bool prompt = sd.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
  CHECK(prompt && !fitDone, "shutdown returns while the fit is still running (prompt %d, fit done %d)", (int)prompt, (int)fitDone);
  { std::lock_guard<std::mutex> lk(hm); release = true; } hcv.notify_all();
  fitter.join(); sd.wait();
  CHECK(fitOk && !sj.empty() && seenSong > 1000 && seenKit > 0, "the fit finishes on its own copies after the shutdown: ok %d, song %zu, kit %zu bytes", (int)fitOk, seenSong, seenKit);
  CHECK(!host.active(), "the host is down");
  host.setFitHook(nullptr);
  CHECK(!host.fit(6, 0, nullptr, &sj) && sj.find("no song loaded") != std::string::npos, "after the shutdown there is no song to fit");
  host.shutdown();
  DONE("test_desktop_live_host");
}
