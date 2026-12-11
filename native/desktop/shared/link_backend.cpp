// n1/desktop-link: the Ableton Link SDK behind ILinkBackend (link_session.h). Compiled only with THUNDER_WITH_LINK; the SDK (GPL-2.0-or-later) is fetched at the tag pinned in link/fetch-sdk.sh (see native/desktop/CMakeLists.txt).
// Link's rules: the app thread (every call here) uses captureAppSessionState / commitAppSessionState; only an audio callback would use the Audio* variants, and this process has none for Link: the page owns the audio.
// Link is made on first use (a Link that is not enabled sends nothing on the network). This is the only file that includes Link's headers.
#include "link_session.h"

#ifdef THUNDER_HAVE_LINK
#include <ableton/Link.hpp>
#include <chrono>
#include <cmath>
#include <memory>

namespace tpd {
namespace {
using micros = std::chrono::microseconds;
class AbletonBackend : public ILinkBackend {
 public:
  ~AbletonBackend() override { if (l_) l_->enable(false); }
  void enable(bool on) override { L().enable(on); }
  void startStopSync(bool on) override { L().enableStartStopSync(on); }
  double nowUs() override { return double(L().clock().micros().count()); }
  LinkSnap snapshot(double q) override {
    auto& l = L(); const auto s = l.captureAppSessionState(); const auto t = l.clock().micros();
    LinkSnap o; o.enabled = l.isEnabled(); o.sync = l.isStartStopSyncEnabled(); o.peers = int(l.numPeers()); o.tempo = s.tempo();
    o.beat = s.beatAtTime(t, q); o.phase = s.phaseAtTime(t, q); o.playing = s.isPlaying(); o.playAtUs = double(s.timeForIsPlaying().count()); o.nowUs = double(t.count());
    return o;
  }
  bool setTempo(double bpm) override {
    if (!(bpm >= 20 && bpm <= 999)) return false;
    auto& l = L(); auto s = l.captureAppSessionState(); s.setTempo(bpm, l.clock().micros()); l.commitAppSessionState(s); return true;
  }
  // As link/src/thunder_link.cc: alone, Link's beat 0 moves to our start (a peer joining later lines its bars up with our song); with peers the timeline is never moved.
  void start(double atUs, double q, bool play) override {
    auto& l = L(); auto s = l.captureAppSessionState(); const micros t(static_cast<long long>(atUs));
    if (l.numPeers() == 0) s.requestBeatAtTime(0, t, q);
    if (play) s.setIsPlaying(true, t);
    l.commitAppSessionState(s);
  }
  void stop() override { auto& l = L(); auto s = l.captureAppSessionState(); s.setIsPlaying(false, l.clock().micros()); l.commitAppSessionState(s); }
 private:
  ableton::Link& L() { if (!l_) l_.reset(new ableton::Link(120.0)); return *l_; }
  std::unique_ptr<ableton::Link> l_;
};
}  // namespace
bool linkBuiltIn() { return true; }
std::unique_ptr<ILinkBackend> defaultLinkBackend() { return std::unique_ptr<ILinkBackend>(new AbletonBackend()); }
}  // namespace tpd
#else
namespace tpd {
bool linkBuiltIn() { return false; }
std::unique_ptr<ILinkBackend> defaultLinkBackend() { return nullptr; }
}  // namespace tpd
#endif
