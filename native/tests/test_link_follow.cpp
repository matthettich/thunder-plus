// n1/link-engine (ctest `link_follow`): Ableton Link drives the native engine (live.h section 13, THUNDER_LIVE_CAP_LINK_FOLLOW; docs/port/LINK-FOLLOW-NOTES.md).
//   1. the pure parts (link_follow.h) against an INDEPENDENT copy of the page's code (index.html lkDrift / lkNextBar, beta ~18900-18975).
//   2. the API: the cap bit, bad samples, nothing done while follow is off.
//   3. through a LiveHost driven by a FAKE Link timeline (beat at a heard host frame, tempo, isPlaying, peers; the requests the core makes are applied to it as Link would): the start lands on the bar line
//      (peers) or moves Link's bar to it (alone); a tempo change is followed within one quantum (one bar); over 60 s with Link's clock 150 ppm off the sound card's the beat stays within 1 ms; our STOP stops
//      the session, a peer's STOP stops us, a peer's START plays us from its bar; a MIDI clock that plays us comes first; a stale timeline is not followed.
// Every error figure here is measured by the TEST from the fake timeline and the Seq's booked beat (status seq_beat / seq_beat_frame), not taken from the core's own err_ms.
#include "live_common.h"

#include "live/link_follow.h"

using namespace lt;

// ---- the page's code, as written there --------------------------------------------------------------------------------------------------------------------------------------------------------------------
static double jsClamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
struct JsDrift { double r = 0, i = 0;
  void step(double ms, double spb) {
    if (std::fabs(ms) > spb / 8) r = jsClamp(ms / 1000, -0.04, 0.04);
    else { if (std::fabs(ms) <= 4) i = jsClamp(i + 0.3 * ms / 1000, -0.005, 0.005);
      r = jsClamp(i + (std::fabs(ms) < 0.5 ? 0 : 0.7 * ms / 1000), -0.005, 0.005); } } };
static double jsRound(double x) { return std::floor(x + 0.5); }   // Math.round
static double jsWrap(double err, double LQ) { err -= LQ * jsRound(err / LQ); return err; }

static uint64_t g_rng = 0x2545F4914F6CDD1Dull;
static double rnd() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 7; g_rng ^= g_rng << 17; return (double)(g_rng >> 11) / 9007199254740992.0; }

static void unit() {
  { LinkDrift d; JsDrift js; int agree = 0;
    for (int k = 0; k < 5000; k++) { const double spb = 60000.0 / (60 + rnd() * 140); const double ms = (rnd() - 0.5) * (k % 7 == 0 ? spb : 12);
      d.step(ms, spb); js.step(ms, spb); if (d.r == js.r && d.i == js.i) agree++; }
    CHECK(agree == 5000, "LinkDrift is bit-equal to the page's lkDrift over 5000 steps (%d)", agree); }
  CHECK(link_next_bar(8, 4) == 8 && link_next_bar(8.0000000001, 4) == 8 && link_next_bar(8.01, 4) == 12 && link_next_bar(-3, 4) == 0 && link_next_bar(37.3, 4) == 40, "next bar (the page's 1e-9 slack)");
  for (int k = 0; k < 1000; k++) { const double e = (rnd() - 0.5) * 20; CHECK(link_wrap(e, 4) == jsWrap(e, 4), "wrap %g", e); }
  CHECK(link_wrap(2, 4) == -2 && link_wrap(-2, 4) == -2 && link_wrap(6, 4) == -2, "halves go up, as Math.round");
}

// ---- a fake Link session: beat at a HEARD host frame, a straight line between tempo changes; the clock may run `rate` off the sound card ----------------------------------------------------------------
struct FakeLink {
  double f0 = 0, b0 = 37.3, tempo = 120, rate = 1, playBeat = 0; int peers = 1; bool playing = false, sync = true;
  int starts = 0, stops = 0, startPlays = 0; int64_t lastStartF = -1, lastStopF = -1;
  double beatAt(double f) const { return b0 + (f - f0) / SR * tempo / 60.0 * rate; }
  void setTempo(double f, double t) { b0 = beatAt(f); f0 = f; tempo = t; }
  thunder_live_link_tl tl(int64_t f) const { thunder_live_link_tl t; std::memset(&t, 0, sizeof t); t.size = sizeof t; t.frame = f; t.beat = beatAt((double)f); t.tempo = tempo; t.quantum = 4; t.play_beat = playBeat; t.peers = peers; t.sync = sync ? 1 : 0; t.playing = playing ? 1 : 0; return t; }
  // the shell's part: AbletonBackend::start / stop
  void apply(const thunder_live_link_req& r) {
    if (r.kind == 1) { starts++; lastStartF = r.frame; if (peers == 0) { b0 -= beatAt((double)r.frame); } if (r.play) { startPlays++; if (!playing) playBeat = beatAt((double)r.frame); playing = true; } }
    if (r.kind == 2) { stops++; lastStopF = r.frame; if (playing) playBeat = beatAt((double)r.frame); playing = false; }
  }
};

struct Rig {
  Host H; FakeLink L; int64_t fr = 0; std::vector<float> l, r; bool feed = true;
  double worstMs = 0; int measured = 0;
  Rig() : H(opts(0, 128)), l(128), r(128) {}
  bool init() { PadSet ps; return H.h && H.song(electro(), 1) == 0 && H.loadPads(ps) == 0 && H->linkEnable(true) == 0; }
  thunder_live_link_status st() { thunder_live_link_status s; std::memset(&s, 0, sizeof s); s.size = sizeof s; H->linkStatus(&s); return s; }
  // the error by the TEST: Link's beat where our newest booked beat sounds, less that beat, in the bar, ms
  double errMs() { const thunder_live_link_status s = st(); return jsWrap(L.beatAt(s.seq_beat_frame) - s.seq_beat, 4) * 60000.0 / L.tempo; }
  void quanta(int n, bool measure = false) {
    for (int i = 0; i < n; i++) {
      if (feed) { thunder_live_link_tl t = L.tl(fr); if (H->linkAudio(t) != 0) { std::printf("linkAudio refused\n"); std::exit(1); } }
      if (H->process(l.data(), r.data(), 128, fr, 0)) { std::printf("process failed\n"); std::exit(1); }
      fr += 128;
      thunder_live_link_req q; std::memset(&q, 0, sizeof q); q.size = sizeof q; while (H->linkTake(&q) == 1) { L.apply(q); std::memset(&q, 0, sizeof q); q.size = sizeof q; }
      H->collect();
      if (measure && st().seq_beat_frame > 0) { const double e = std::fabs(errMs()); if (e > worstMs) worstMs = e; measured++; }
    }
  }
  int state() { return stats(H.h).state; }
};

static void api() {
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_LINK_FOLLOW) != 0 && THUNDER_LIVE_CAP_LINK_FOLLOW == (1u << 31), "CAP_LINK_FOLLOW (bit 31) is set in every build");
  Host H(opts(0, 128)); if (!H.h) return;
  FakeLink L; thunder_live_link_tl t = L.tl(0);
  CHECK(H->linkAudio(t) == 0, "a good sample");
  { thunder_live_link_tl b = t; b.tempo = 10; CHECK(H->linkAudio(b) == THUNDER_LIVE_E_ARG, "tempo below 20"); b.tempo = 1000; CHECK(H->linkAudio(b) == THUNDER_LIVE_E_ARG, "tempo above 999"); }
  { thunder_live_link_tl b = t; b.beat = NAN; CHECK(H->linkAudio(b) == THUNDER_LIVE_E_ARG, "NaN beat"); b = t; b.quantum = 17; CHECK(H->linkAudio(b) == THUNDER_LIVE_E_ARG, "quantum 17"); b = t; b.frame = -2; CHECK(H->linkAudio(b) == THUNDER_LIVE_E_ARG, "negative frame"); }
  { thunder_live_link_tl b = t; b.quantum = 0; CHECK(H->linkAudio(b) == 0, "quantum 0 means 4"); }
  thunder_live_link_status s; std::memset(&s, 0, sizeof s); s.size = sizeof s; CHECK(H->linkStatus(&s) == 0 && s.on == 0 && s.live == 0, "off at the start");
  thunder_live_link_req q; std::memset(&q, 0, sizeof q); q.size = sizeof q; CHECK(H->linkTake(&q) == 0, "no request");
  // the C API's own checks
  char err[256]; thunder_live_opts o = opts(0, 128); thunder_live* C = thunder_live_create(&o, err, sizeof err);
  CHECK(C != nullptr, "create"); if (!C) return;
  CHECK(thunder_live_link_audio(C, nullptr) == THUNDER_LIVE_E_ARG && thunder_live_link_audio(nullptr, &t) == THUNDER_LIVE_E_ARG, "NULLs");
  { struct Big { thunder_live_link_tl t; uint32_t extra; } big; std::memset(&big, 0, sizeof big); big.t = t; big.t.size = sizeof big; CHECK(thunder_live_link_audio(C, &big.t) == 0, "a larger struct with zeros past ours"); big.extra = 1; CHECK(thunder_live_link_audio(C, &big.t) == THUNDER_LIVE_E_ARG, "a non-zero field past ours"); }
  CHECK(thunder_live_link_enable(C, 1) == 0 && thunder_live_link_take(C, &q) == 0, "enable; take");
  thunder_live_link_status s2; std::memset(&s2, 0, sizeof s2); s2.size = 8; CHECK(thunder_live_link_status_get(C, &s2) == 0 && s2.size == 8, "status with a short size");
  thunder_live_destroy(C);
}

// ---- 3. through a host ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
static void startWithPeers() {
  Rig R; if (!R.init()) { CHECK(false, "rig"); return; }
  R.L.peers = 1; R.L.b0 = 37.3;
  R.quanta(20);
  CHECK(R.st().on == 1 && R.st().live == 1, "following (on %d, live %d)", R.st().on, R.st().live);
  const int64_t playAt = R.fr;
  CHECK(R.H->play(playOpts(-1)) == 0, "play"); R.quanta(1);
  thunder_live_link_status s = R.st();
  CHECK(s.starts == 1, "a Link start (%llu)", (unsigned long long)s.starts);
  const double startBeat = R.L.beatAt(s.start_frame);
  CHECK(std::fabs(startBeat - 4 * jsRound(startBeat / 4)) < 1e-6, "with peers the song starts on a bar line: Link beat %.9f there", startBeat);
  CHECK(s.start_frame >= (double)playAt + 0.1 * SR - 1 && s.start_frame <= (double)playAt + 0.1 * SR + 2 * 4 * 60 / 120.0 * SR, "the bar at least 100 ms ahead and the first such bar (start %.1f, play %lld)", s.start_frame, (long long)playAt);
  CHECK(startBeat == 40 || startBeat == 44 || std::fabs(startBeat - 40) < 1e-6 || std::fabs(startBeat - 44) < 1e-6, "the next bar after 37.3 + 0.2 beats: %.6f", startBeat);
  CHECK(R.L.starts == 1 && R.L.startPlays == 1 && R.L.playing, "start/stop sync: the session is told to play (%d, %d)", R.L.starts, R.L.startPlays);
  CHECK(std::fabs(R.L.b0 - 37.3) < 1e-12, "with peers Link's timeline is not moved");
  R.quanta(1200, true);
  s = R.st();
  CHECK(s.seq_beat > 2 && R.worstMs < 0.05, "the booked beats sit on Link's (worst %.4f ms over %d quanta, seq beat %.3f)", R.worstMs, R.measured, s.seq_beat);
  CHECK(std::fabs(s.seq_bpm - 120) < 1e-6, "the Seq runs at Link's tempo (%.6f)", s.seq_bpm);
  // TEMPO: 120 -> 140 at the current frame; followed within one quantum (a bar of 4 beats at 140 = 1.71 s)
  R.L.setTempo((double)R.fr, 140);
  R.quanta(2);
  s = R.st();
  CHECK(s.tempo_follows >= 1 && std::fabs(s.seq_bpm - 140) <= 140 * 0.04 + 1e-9, "the new tempo is applied at once, with at most the 4 %% catch-up for the steps booked at the old one (seq bpm %.4f, follows %llu)", s.seq_bpm, (unsigned long long)s.tempo_follows);
  R.worstMs = 0; R.quanta((int)std::ceil(4 * 60 / 140.0 * SR / 128), true);
  const double afterBar = std::fabs(R.errMs());
  CHECK(std::fabs(R.st().seq_bpm - 140) < 140 * 0.005 + 1e-9, "after the bar the catch-up is over: %.4f", R.st().seq_bpm);
  CHECK(afterBar < 1.0, "one bar after the tempo change the beat is within 1 ms of Link's (%.4f ms; worst during the bar %.3f ms)", afterBar, R.worstMs);
  // OUR STOP: the session is told (start/stop sync)
  CHECK(R.H->stop(-1) == 0, "stop"); R.quanta(2);
  CHECK(R.state() == THUNDER_LIVE_STATE_IDLE && R.L.stops == 1 && !R.L.playing && R.st().stop_reqs == 1, "our STOP stops the session (stops %d)", R.L.stops);
  R.quanta(10);
  CHECK(R.state() == THUNDER_LIVE_STATE_IDLE, "and stays stopped (no peer start from our own stop)");
}

static void startAlone() {
  Rig R; if (!R.init()) { CHECK(false, "rig"); return; }
  R.L.peers = 0; R.L.b0 = 13.77;
  R.quanta(10);
  const int64_t playAt = R.fr;
  CHECK(R.H->play(playOpts(-1)) == 0, "play"); R.quanta(1);
  thunder_live_link_status s = R.st();
  CHECK(s.starts == 1 && R.L.starts == 1, "a Link start (%llu / %d)", (unsigned long long)s.starts, R.L.starts);
  CHECK(std::fabs(s.start_frame - ((double)playAt + 0.1 * SR)) <= 128, "alone the song starts 100 ms ahead (start %.1f, play %lld)", s.start_frame, (long long)playAt);
  CHECK(R.L.lastStartF == (int64_t)std::llround(s.start_frame), "the shell is asked to put Link's beat 0 on the start frame (%lld vs %.1f)", (long long)R.L.lastStartF, s.start_frame);
  CHECK(std::fabs(R.L.beatAt((double)R.L.lastStartF)) < 1e-9, "Link's bar moved to our start");
  R.quanta(800, true);
  CHECK(R.worstMs < 0.05, "on Link's beat after the move (worst %.4f ms)", R.worstMs);
  // count-in: the song's first beat on the bar after the clicks (peers now)
  R.H->stop(-1); R.quanta(5); R.L.peers = 2;
  thunder_live_play_opts po = playOpts(-1); po.count_in = 4;
  const int64_t at2 = R.fr; CHECK(R.H->play(po) == 0, "play with a count-in"); R.quanta(1);
  s = R.st(); const double sb = R.L.beatAt(s.start_frame);
  CHECK(s.starts == 2 && std::fabs(sb - 4 * jsRound(sb / 4)) < 1e-6 && s.start_frame >= (double)at2 + (0.1 + 4 * 0.5) * SR - 1, "count-in: the song's first beat is a bar line after the 4 clicks (beat %.6f, start %.1f)", sb, s.start_frame);
}

static void drift60() {
  Rig R; if (!R.init()) { CHECK(false, "rig"); return; }
  R.L.peers = 1; R.L.rate = 1.00015;   // Link's clock 150 ppm fast against the sound card's
  R.quanta(10);
  R.H->play(playOpts(-1)); R.quanta(1);
  const int q10 = (int)(10 * SR / 128), q50 = (int)(50 * SR / 128);
  R.quanta(q10, true); const double settle = R.worstMs;
  R.worstMs = 0; R.measured = 0; R.quanta(q50, true);
  const thunder_live_link_status s = R.st();
  std::printf("   drift: first 10 s worst %.4f ms, then 50 s worst %.4f ms (nudge %.6f, %llu steps)\n", settle, R.worstMs, s.nudge, (unsigned long long)s.drift_steps);
  CHECK(R.worstMs < 1.0, "60 s with Link 150 ppm fast: within 1 ms from 10 s on (worst %.4f ms; first 10 s %.4f ms; nudge %.6f; %llu drift steps)", R.worstMs, settle, s.nudge, (unsigned long long)s.drift_steps);
  CHECK(s.drift_steps >= 55, "the nudge ran once a second (%llu)", (unsigned long long)s.drift_steps);
  CHECK(std::fabs(s.nudge - 1.5e-4) < 1e-4, "the learnt rate is near the clocks' difference (%.6f)", s.nudge);
  CHECK(R.state() == THUNDER_LIVE_STATE_PLAYING, "still playing");
}

static void peers() {
  Rig R; if (!R.init()) { CHECK(false, "rig"); return; }
  R.L.peers = 1; R.L.b0 = 2.5;
  R.quanta(10);
  // a peer starts: isPlaying true from beat 5.2 (Link's time of the change); we play from the next bar (8)
  R.L.playing = true; R.L.playBeat = 5.2;
  R.quanta(3);
  CHECK(R.state() == THUNDER_LIVE_STATE_PLAYING && R.st().peer_starts == 1, "a peer's start plays us (state %d)", R.state());
  thunder_live_link_status s = R.st();
  CHECK(std::fabs(R.L.beatAt(s.start_frame) - 8) < 1e-6, "from the bar the peer starts on (beat %.6f)", R.L.beatAt(s.start_frame));
  CHECK(R.L.starts == 0, "a peer's start is not echoed to the session");
  R.quanta(1500, true); CHECK(R.worstMs < 0.05, "in time (worst %.4f ms)", R.worstMs);
  // the peer stops: we stop, nothing is sent back
  R.L.playing = false; R.quanta(2);
  CHECK(R.state() == THUNDER_LIVE_STATE_IDLE && R.st().peer_stops == 1 && R.L.stops == 0, "a peer's stop stops us, not echoed (state %d, stops sent %d)", R.state(), R.L.stops);
  // a peer's start whose bar has passed (the change was long ago): the next bar after now + 100 ms
  R.L.playBeat = R.L.beatAt((double)R.fr) - 6; R.L.playing = true; R.quanta(3);
  s = R.st(); { const double b = R.L.beatAt(s.start_frame); CHECK(R.state() == THUNDER_LIVE_STATE_PLAYING && std::fabs(b - 4 * jsRound(b / 4)) < 1e-6 && s.start_frame > (double)R.fr - 3 * 128 + 0.06 * SR, "a past bar: the next one ahead (beat %.4f)", b); }
  R.L.playing = false; R.quanta(2);
  // sync off: a peer's start does nothing
  R.L.sync = false; R.quanta(2); R.L.playing = true; R.quanta(5);
  CHECK(R.state() == THUNDER_LIVE_STATE_IDLE, "start/stop sync off: a peer's start is ignored");
  R.L.playing = false; R.L.sync = true; R.quanta(2);
  // STALE: the shell stops sending; follow is not live; a play is a plain one
  R.feed = false; R.quanta((int)(0.3 * SR / 128) + 2);
  CHECK(R.st().live == 0, "no sample for 0.3 s: not followed");
  const uint64_t st0 = R.st().starts; R.H->play(playOpts(-1)); R.quanta(2);
  CHECK(R.state() == THUNDER_LIVE_STATE_PLAYING && R.st().starts == st0, "a plain play while stale");
  R.H->stop(-1); R.quanta(2);
  // OFF: nothing followed
  R.feed = true; CHECK(R.H->linkEnable(false) == 0, "off"); R.quanta(3);
  CHECK(R.st().on == 0 && R.st().live == 0, "off");
  R.L.playing = false; R.quanta(2); R.L.playing = true; R.quanta(5); CHECK(R.state() == THUNDER_LIVE_STATE_IDLE, "off: a peer's start is ignored");
}

// a MIDI clock that plays us comes first (the page's lkLive: !mx.slave)
static void clockFirst() {
  Rig R; if (!R.init()) { CHECK(false, "rig"); return; }
  CHECK(R.H->clockEnable(true) == 0, "clock follow on");
  R.L.peers = 1; R.quanta(5);
  const uint8_t fa = 0xFA; CHECK(R.H->clockIn(1, &fa, 1, 1000000, R.fr) == 0, "FA");
  R.quanta(4);
  CHECK(R.state() == THUNDER_LIVE_STATE_PLAYING && R.st().live == 0, "a clock Start: we are the clock's slave, Link not followed (live %d)", R.st().live);
  CHECK(R.st().starts == 0, "no Link start for the clock's play");
  R.L.setTempo((double)R.fr, 150); R.quanta(3);
  CHECK(R.st().tempo_follows == 0, "Link's tempo is not applied while the clock plays us");
}

int main() {
  unit(); api(); startWithPeers(); startAlone(); drift60(); peers(); clockFirst();
  std::printf("link_follow: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
