// n1/clock-follow (ctest `clock_follow`): MIDI clock follow in the core (live.h section 10, THUNDER_LIVE_CAP_CLOCK_FOLLOW; docs/port/CLOCK-FOLLOW-NOTES.md).
//   1. the pure parts against an INDEPENDENT copy of the page's code (index.html clkIn, beta ~18819): the tempo of a steady 24 ppqn stream at 90 / 120 / 174 BPM, jittered ticks, the 25-stamp rule, the 49 window, the
//      1000 ms restart, the 20 .. 400 range; songRowAt; the phase nudge; clkFrom.
//   2. the API: the cap bit, bad arguments, the ring while follow is off.
//   3. through a LiveHost: tempo while a song plays (every 6th tick once a Start runs), Start / Stop / Continue with a Song Position Pointer (the row the play lands on), a second source, STOP while a play is
//      still on its way.
//   4. EQUALITY: the audio of a play started by a clock at a steady 125 BPM is bit-equal to a normal play at 125 BPM (see the comment there for why 125, and the measured result at 120).
#include "live_common.h"

#include "live/clock_follow.h"

using namespace lt;

// ---- the page's code, as written there (ms timestamps; a JS array's push / shift) -------------------------------------------------------------------------------------------------------------------------------
struct JsClock {
  std::vector<double> T; double ext = 0;
  // returns true when `mx.ext` was set by this tick (the page's `mx.ext = bpm` line)
  bool tick(double ts, double* bpmOut) {
    if (!T.empty() && ts - T.back() > 1000) T.clear();
    T.push_back(ts); if (T.size() > 49) T.erase(T.begin());
    if (T.size() < 25) return false;
    const double bpm = 60000 / (24 * (T.back() - T.front()) / (double)(T.size() - 1));
    if (!(bpm >= 20 && bpm <= 400)) return false;
    ext = bpm; *bpmOut = bpm; return true;
  }
};
static double jsClamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static double jsPhase(double bpm, double err) { double target = bpm; const double lim = std::fabs(err) > 0.05 ? 0.08 : 0.03; if (std::fabs(err) < 2) target = bpm * (1 + jsClamp(err / 2, -lim, lim)); return target; }

static uint64_t g_rng = 0x9E3779B97F4A7C15ull;
static double rnd() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 7; g_rng ^= g_rng << 17; return (double)(g_rng >> 11) / 9007199254740992.0; }

static void unitTempo() {
  const double bpms[] = {90, 120, 174};
  for (double B : bpms) {
    ClockEstimator e; JsClock js; double got = 0, ref = 0; int valid = 0, agree = 0;
    const double iv = 60000.0 / (B * 24);   // ms between ticks
    for (int k = 0; k < 120; k++) {
      const double ts = 5000.0 + k * iv;
      const bool a = e.push(ts, &got), b = js.tick(ts, &ref);
      CHECK(a == b, "%g bpm tick %d: valid %d vs the page's %d", B, k, a, b);
      if (a && b) { valid++; if (got == ref) agree++; }
      if (k < 24) CHECK(!a, "%g bpm: no tempo before 25 stamps (tick %d)", B, k);
    }
    CHECK(valid == 120 - 24 && agree == valid, "%g bpm: %d estimates, %d bit-equal to the page's", B, valid, agree);
    CHECK(std::fabs(got - B) < 1e-9 * B, "%g bpm: estimate %.12f", B, got);
  }
  // jittered ticks (+-2 ms), a window longer than 49 (the oldest stamps leave), a changed tempo: every estimate equal to the page's
  { ClockEstimator e; JsClock js; double got = 0, ref = 0; int n = 0, agree = 0; double t = 1000;
    for (int k = 0; k < 600; k++) { const double B = k < 300 ? 120 : 150; t += 60000.0 / (B * 24); const double ts = t + (rnd() - 0.5) * 4;
      const bool a = e.push(ts, &got), b = js.tick(ts, &ref); CHECK(a == b, "jitter tick %d: valid %d vs %d", k, a, b); if (a && b) { n++; if (got == ref) agree++; } }
    CHECK(n > 500 && agree == n, "jittered, a tempo change at tick 300: %d estimates, %d bit-equal to the page's", n, agree);
    CHECK(std::fabs(got - 150) < 3.0, "after the change the estimate is near 150: %.3f", got); }
  // a gap over 1000 ms starts again (25 stamps needed again); exactly 1000 ms does not; out of range is no estimate
  { ClockEstimator e; JsClock js; double g = 0, r = 0; double t = 0; for (int k = 0; k < 40; k++) { t += 20.0; e.push(t, &g); js.tick(t, &r); }
    t += 1000; bool a = e.push(t, &g), b = js.tick(t, &r); CHECK(a == b && a, "a gap of exactly 1000 ms keeps the window");
    t += 1000.5; a = e.push(t, &g); b = js.tick(t, &r); CHECK(!a && !b && e.count() == 1, "a gap over 1000 ms restarts (count %d)", e.count());
    ClockEstimator slow; double x = 0; bool any = false; for (int k = 0; k < 60; k++) any |= slow.push(k * 400.0, &x);   // 400 ms a tick = 6.25 BPM
    CHECK(!any, "below 20 BPM: no estimate");
    ClockEstimator fast; any = false; for (int k = 0; k < 60; k++) any |= fast.push(k * 4.0, &x);   // 4 ms a tick = 625 BPM
    CHECK(!any, "above 400 BPM: no estimate"); }
}

static void unitRowsPhaseSource() {
  // songRowAt: the highest beat <= P + 1e-6; equal beats: the higher row; none: null
  const ClockRow rows[] = {{0, 0, 0}, {1, 0, 4}, {2, 0, 8}, {3, 0, 8}, {4, 0, 12.5}};
  struct C { double P; int row; } cs[] = {{0, 0}, {3.9, 0}, {4, 1}, {7.999999999, 2 + 1}, {8, 3}, {8.4, 3}, {12.4999, 3}, {12.5, 4}, {99, 4}};
  for (auto& c : cs) { const int k = clock_row_at(rows, 5, c.P); CHECK(k >= 0 && rows[k].row == c.row, "songRowAt(%g): row %d, wanted %d", c.P, k >= 0 ? rows[k].row : -1, c.row); }
  const ClockRow late[] = {{5, 0, 2}, {6, 0, 4}};
  CHECK(clock_row_at(late, 2, 1.0) == -1 && clock_row_at(nullptr, 0, 5) == -1, "no row at or before P: null");
  CHECK(clock_row_at(late, 2, 4 - 1e-7) == 1 && clock_row_at(late, 2, 4 - 2e-6) == 0, "the 1e-6 tolerance");
  // the phase step against the page's line
  int diff = 0; for (int i = 0; i < 4000; i++) { const double bpm = 40 + rnd() * 300, err = (rnd() - 0.5) * 6; if (clock_phase(bpm, err) != jsPhase(bpm, err)) diff++; }
  CHECK(diff == 0, "clock_phase differs from the page's formula %d times in 4000", diff);
  CHECK(clock_phase(120, 0.04) == 120 * (1 + 0.04 / 2) && clock_phase(120, 0.2) == 120 * (1 + 0.08) && clock_phase(120, -3) == 120, "limits: small error 0.03 band, larger 0.08, beyond 2 beats none");
  // clkFrom
  ClockSource s; CHECK(s.from(7, 100) && s.from(7, 150) && !s.from(9, 160) && !s.from(9, 2149) && s.from(9, 2151), "the first source is kept until quiet for 2 s (then the other takes over)");
  CHECK(s.from(0, 2200) == false && s.from(9, 2300), "...and 9 is now the source");
}

// ---- a host ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
static int clk(LiveHost* h, uint64_t src, uint8_t st, int64_t frame, uint8_t d1 = 0, uint8_t d2 = 0, double rateFrames = SR) {
  const uint8_t b[3] = {st, d1, d2};
  return h->clockIn(src, b, st == 0xF2 ? 3 : 1, (int64_t)std::llround((double)frame / rateFrames * 1e9), frame);
}
static std::vector<thunder_live_ev_pos> posRecords(Host& H) { std::vector<thunder_live_ev_pos> v; for (auto& r : H.poll()) if (evType(r) == THUNDER_LIVE_EV_POS) v.push_back(evAs<thunder_live_ev_pos>(r)); return v; }
static double bpmNow(LiveHost* h) { thunder_live_clock_status s; std::memset(&s, 0, sizeof s); s.size = sizeof s; h->clockStatus(&s); return s.ext_bpm; }

// quanta with a tick stream at `bpm` (24 ppqn): ticks whose frame falls before the quantum's end are pushed first. `next` = the frame of the next tick; `iv` = frames between ticks.
struct Stream {
  double bpm = 120, next = 0, iv = 0; int64_t k = 0; uint64_t src = 1; double jitter = 0;
  void init(double b, double first) { bpm = b; iv = SR * 60.0 / (b * 24.0); next = first; k = 0; }
  void feed(LiveHost* h, int64_t upTo) { while (next < (double)upTo) { clk(h, src, 0xF8, (int64_t)std::llround(next + jitter * (rnd() - 0.5))); next += iv; k++; } }
};

static void api() {
  CHECK(THUNDER_LIVE_CAP_CLOCK_FOLLOW == 0x2000000u && (thunder_live_caps() & THUNDER_LIVE_CAP_CLOCK_FOLLOW) == 0x2000000u, "bit 25 is in every build's caps");
  CHECK(thunder_live_clock_enable(nullptr, 1) == THUNDER_LIVE_E_ARG && thunder_live_clock_in(nullptr, 0, nullptr, 0, 0, 0) == THUNDER_LIVE_E_ARG && thunder_live_clock_plan(nullptr, nullptr, nullptr, 0) == THUNDER_LIVE_E_ARG, "NULL handle");
  Host H(opts(0, 128)); if (!H.h) return;
  const uint8_t f8 = 0xF8;
  CHECK(H->clockIn(1, &f8, 1, 1000, 100) == THUNDER_LIVE_E_STATE, "follow off: E_STATE");
  CHECK(H->clockEnable(true) == 0, "enable");
  CHECK(H->clockIn(1, &f8, 1, 1000, 100) == 0, "on: queued");
  CHECK(H->clockIn(1, nullptr, 1, 1000, 100) == THUNDER_LIVE_E_ARG && H->clockIn(1, &f8, 0, 1000, 100) == THUNDER_LIVE_E_ARG && H->clockIn(1, &f8, 4, 1000, 100) == THUNDER_LIVE_E_ARG
        && H->clockIn(1, &f8, 1, -1, 100) == THUNDER_LIVE_E_ARG && H->clockIn(1, &f8, 1, 1000, -2) == THUNDER_LIVE_E_ARG, "bad arguments");
  const uint8_t on[3] = {0x90, 60, 100}, spp2[2] = {0xF2, 5};
  CHECK(H->clockIn(1, on, 3, 1000, 100) == 0 && H->clockIn(1, spp2, 2, 1000, 100) == 0, "a note, or an F2 without its data bytes, is ignored (0)");
  // the ring: 1024 records, the newest are dropped and counted
  int busy = 0; for (int i = 0; i < 1100; i++) if (H->clockIn(1, &f8, 1, 2000 + i, 100) == THUNDER_LIVE_E_BUSY) busy++;
  thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; CHECK(H->clockStatus(&st) == 0, "status");
  CHECK(busy > 0 && st.dropped == (uint64_t)busy && st.on == 1, "a full ring answers E_BUSY (%d) and counts it (%llu)", busy, (unsigned long long)st.dropped);
  CHECK(thunder_live_clock_status_get(H.h == nullptr ? nullptr : nullptr, &st) == THUNDER_LIVE_E_ARG, "status_get NULL handle");
  // plan arguments
  thunder_live_play_opts po = playOpts(-1); thunder_live_clock_row rows[2] = {{0, 0, 0}, {1, 0, 4}};
  CHECK(H->clockPlan(&po, rows, 2) == 0 && H->clockPlan(nullptr, nullptr, 0) == 0, "plan, and plan cleared");
  thunder_live_clock_row bad = {300, 0, 1}, bad2 = {1, 0, -1}, bad3 = {1, 1, 0}; po.mode = 9;
  CHECK(H->clockPlan(&po, rows, 2) == THUNDER_LIVE_E_ARG, "bad play options"); po.mode = 0;
  CHECK(H->clockPlan(&po, &bad, 1) == THUNDER_LIVE_E_ARG && H->clockPlan(&po, &bad2, 1) == THUNDER_LIVE_E_ARG && H->clockPlan(&po, &bad3, 1) == THUNDER_LIVE_E_ARG && H->clockPlan(&po, nullptr, 1) == THUNDER_LIVE_E_ARG
        && H->clockPlan(&po, rows, THUNDER_LIVE_CLOCK_ROWS_MAX + 1) == THUNDER_LIVE_E_ARG, "bad rows");
  CHECK(H->clockEnable(false) == 0 && H->clockIn(1, &f8, 1, 1000, 100) == THUNDER_LIVE_E_STATE, "off again");
}

// the first POS record at or after the play's start, its row
static int firstRow(Host& H, std::vector<float>& l, std::vector<float>& r, int64_t& fr, int quanta) {
  for (int q = 0; q < quanta; q++) { l.assign(128, 0); r.assign(128, 0); if (H->process(l.data(), r.data(), 128, fr, 0)) return -9; fr += 128; auto p = posRecords(H); if (!p.empty()) return p[0].row; }
  return -1;
}

static void transport(const std::string& song) {
  Host H(opts(0, 128)); if (!H.h) return; int64_t fr = 0;
  PadSet ps; CHECK(H.song(song, 1) == 0 && H.loadPads(ps) == 0, "song + pads");
  CHECK(H->clockEnable(true) == 0, "enable");
  std::vector<float> l(128), r(128);
  auto quanta = [&](int n, Stream* s) { for (int i = 0; i < n; i++) { if (s) s->feed(H.h, fr + 128); H->process(l.data(), r.data(), 128, fr, 0); fr += 128; H->collect(); } };
  // a free-running clock at 100 BPM (no Start): 30 ticks, then the tempo is known
  Stream S; S.init(100, 0); quanta(320, &S);
  thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; H->clockStatus(&st);
  CHECK(st.ticks >= 30 && std::fabs(st.ext_bpm - 100) < 0.01 && !st.running && !st.slave, "free-running 100 BPM: %llu ticks, estimate %.4f", (unsigned long long)st.ticks, st.ext_bpm);
  CHECK(stats(H.h).state == THUNDER_LIVE_STATE_IDLE, "no Start: nothing plays");
  // START: from the plan's row 1 (SONG mode)
  { thunder_live_play_opts po = playOpts(-1); po.row = 1; CHECK(H->clockPlan(&po, nullptr, 0) == 0, "plan row 1"); }
  CHECK(clk(H.h, 1, 0xFA, fr + 10) == 0, "FA");
  quanta(6, &S);
  CHECK(stats(H.h).state == THUNDER_LIVE_STATE_PLAYING, "Start: the song plays (state %d)", stats(H.h).state);
  H->clockStatus(&st); CHECK(st.running && st.slave && st.starts == 1, "running, slave, 1 start");
  { H.poll(); int row = firstRow(H, l, r, fr, 400); CHECK(row == 1, "the Start played from the plan's row 1 (POS row %d)", row); }
  // the tempo of the playing song is the clock's (100), not the song's (131): POS carries bpm x 10
  for (int i = 0; i < 400; i++) { S.feed(H.h, fr + 128); H->process(l.data(), r.data(), 128, fr, 0); fr += 128; H->collect(); }
  { auto p = posRecords(H); if (std::getenv("CF_DEBUG")) for (auto& q : p) std::printf("   pos f=%lld row %d step %d bpm10 %d\n", (long long)q.h.f, q.row, q.step, q.bpm10); CHECK(!p.empty() && std::abs(p.back().bpm10 - 1000) <= 40, "the song runs at the clock's tempo: bpm10 %d (the nudge keeps it within 8 %%)", p.empty() ? -1 : p.back().bpm10); }
  // STOP
  CHECK(clk(H.h, 1, 0xFC, fr + 1) == 0, "FC"); quanta(2, &S);
  CHECK(stats(H.h).state == THUNDER_LIVE_STATE_IDLE, "Stop: the song stopped at that quantum (state %d)", stats(H.h).state);
  H->clockStatus(&st); CHECK(!st.running && !st.slave && st.stops == 1, "not running, not slave");
  // CONTINUE with a Song Position Pointer: the table is the page's block table; P = 9 beats (SPP 36) -> the row at beat 8 (row 2), 1 beat in
  { thunder_live_play_opts po = playOpts(-1); thunder_live_clock_row rows[4] = {{0, 0, 0}, {1, 0, 4}, {2, 0, 8}, {3, 0, 12}}; CHECK(H->clockPlan(&po, rows, 4) == 0, "plan with a table"); }
  H.poll(); CHECK(clk(H.h, 1, 0xF2, fr, 36 & 127, 36 >> 7) == 0 && clk(H.h, 1, 0xFB, fr + 1) == 0, "F2 36, FB"); quanta(6, &S);
  CHECK(stats(H.h).state == THUNDER_LIVE_STATE_PLAYING, "Continue: plays");
  { H.poll(); int row = firstRow(H, l, r, fr, 400); CHECK(row == 2, "SPP 36 (9 beats) landed on row 2, the row at beat 8 (POS row %d)", row); }
  // the pointer counts once: a second Continue with no new F2 plays from the plan's row (0 here: the plan has no row), and the pointer is cleared
  CHECK(clk(H.h, 1, 0xFC, fr) == 0, "FC"); quanta(2, &S);
  CHECK(clk(H.h, 1, 0xFB, fr + 1) == 0, "FB with no pointer"); quanta(6, &S); { H.poll(); int row = firstRow(H, l, r, fr, 400); CHECK(row == 0, "a Continue with no pointer plays from the plan's row (POS row %d)", row); }
  // START while playing: the song is stopped and started again (still one play)
  const uint64_t st0 = stats(H.h).calls; (void)st0;
  CHECK(clk(H.h, 1, 0xFA, fr + 1) == 0, "FA while playing"); quanta(8, &S);
  CHECK(stats(H.h).state == THUNDER_LIVE_STATE_PLAYING, "restarted"); H->clockStatus(&st); CHECK(st.starts == 2 && st.continues == 2, "counters: %llu starts, %llu continues", (unsigned long long)st.starts, (unsigned long long)st.continues);
  // a second source is ignored while the first is alive
  { const uint64_t ig = st.ignored; CHECK(clk(H.h, 2, 0xF8, fr) == 0 && clk(H.h, 2, 0xFC, fr) == 0, "src 2"); quanta(2, &S); H->clockStatus(&st); CHECK(st.ignored == ig + 2 && stats(H.h).state == THUNDER_LIVE_STATE_PLAYING, "another source's Stop is ignored (%llu)", (unsigned long long)st.ignored); }
  // STOP before the play has started: FA and FC in one quantum -> the play is cancelled
  CHECK(clk(H.h, 1, 0xFC, fr) == 0, "FC"); quanta(3, &S);
  { CHECK(clk(H.h, 1, 0xFA, fr) == 0 && clk(H.h, 1, 0xFC, fr + 1) == 0, "FA + FC in one quantum"); quanta(1, &S); H->collect(); quanta(6, &S);
    CHECK(stats(H.h).state == THUNDER_LIVE_STATE_IDLE, "FA then FC at once: the play that was on its way is stopped (state %d)", stats(H.h).state); }
  // follow off: the state is dropped, the ring closed
  CHECK(H->clockEnable(false) == 0, "off"); quanta(2, nullptr); H->clockStatus(&st); CHECK(!st.on && !st.running && !st.slave, "off: nothing running");
  CHECK(stats(H.h).cmds_applied > 0, "commands were applied");
}

// The audio of a play started by a clock equals a normal play. `bpm` is the clock; the song is published with its own tempo (ELECTRO 131), so the clock's tempo must reach the Seq: (B) via the Start's
// bpm(ext) and the every-6th-tick nudges, (A) via thunder_live_bpm(ext) at the same quantum. FA is stamped at the frame the play starts at, so the page's phase compare (clock beats since Start against ours) is zero.
static bool equalRun(double bpm, double* maxDiff, int* nudgeDiffQuanta, bool tempoOfClock = false) {
  double aTempo = bpm;   // the tempo the normal play is given (tempoOfClock: the estimate the clock run ended with)
  const int Q = 5200;   // ~14 s
  std::vector<float> aL, aR, bL, bR;
  const int64_t qStartPlay = 300;   // quantum index at which the Start / the normal play is made
  auto runB = [&](Host& H, bool clock) {
    PadSet ps; H.song(electro(), 1); H.loadPads(ps); int64_t fr = 0; std::vector<float> l(128), r(128);
    if (clock) H->clockEnable(true);
    const double iv = SR * 60.0 / (bpm * 24.0); const double t0 = (double)(qStartPlay + 1) * 128 + 0.08 * SR;   // the first quantum after the Start's own, and the page's 0.08 s
    // 30 ticks before the Start (the tempo is known when it comes), the Start itself on t0, and the clock goes on
    std::vector<std::pair<double, int>> ev; for (int k = 30; k >= 1; k--) ev.push_back({t0 - k * iv, 0xF8}); ev.push_back({t0, 0xFA}); for (int k = 0; k < 9000; k++) ev.push_back({t0 + k * iv, 0xF8});
    size_t next = 30;
    for (int q = 0; q < Q; q++) {
      if (clock) {
        if (q == 0) for (size_t i = 0; i < 30; i++) clk(H.h, 1, 0xF8, (int64_t)std::llround(ev[i].first));
        // the Start comes in the quantum before the play's first (so collect() after it makes the play, applied at the next quantum); the clock after it a little ahead of its stamp
        if (q == (int)qStartPlay) { clk(H.h, 1, 0xFA, (int64_t)std::llround(ev[30].first)); next = 31; }
        if (q > (int)qStartPlay) while (next < ev.size() && ev[next].first < (double)(q + 1) * 128 + 2000) { clk(H.h, 1, 0xF8, (int64_t)std::llround(ev[next].first)); next++; }
      }
      H->process(l.data(), r.data(), 128, fr, 0); fr += 128;
      if (q == (int)qStartPlay) { if (clock) H->collect(); else { H->play(playOpts(-1)); H->bpm(aTempo, -1); } }
      if (std::getenv("CF_DEBUG")) for (auto& rr : H.poll()) if (evType(rr) == THUNDER_LIVE_EV_POS) { auto pp = evAs<thunder_live_ev_pos>(rr); std::printf("   %s pos f=%lld row %d step %d bpm10 %d\n", clock ? "B" : "A", (long long)pp.h.f, pp.row, pp.step, pp.bpm10); }
      auto& oL = clock ? bL : aL; auto& oR = clock ? bR : aR; oL.insert(oL.end(), l.begin(), l.end()); oR.insert(oR.end(), r.begin(), r.end());
    }
  };
  { Host B(opts(0, 128)); if (!B.h) return false; runB(B, true);
    thunder_live_clock_status st; std::memset(&st, 0, sizeof st); st.size = sizeof st; B->clockStatus(&st); CHECK(st.starts == 1 && st.slave, "equality run: the clock started the play (starts %llu)", (unsigned long long)st.starts);
    if (tempoOfClock) aTempo = st.ext_bpm; }
  { Host A(opts(0, 128)); if (!A.h) return false; runB(A, false); }
  double md = 0; size_t firstDiff = (size_t)-1; double energy = 0;
  for (size_t i = 0; i < aL.size(); i++) { const double d = std::max(std::fabs((double)aL[i] - bL[i]), std::fabs((double)aR[i] - bR[i])); if (d > md) md = d; if (d != 0 && firstDiff == (size_t)-1) firstDiff = i; energy += std::fabs(aL[i]); }
  *maxDiff = md; *nudgeDiffQuanta = firstDiff == (size_t)-1 ? -1 : (int)(firstDiff / 128);
  CHECK(energy > 1.0, "the play makes sound (sum |L| %.1f)", energy);
  return md == 0 && aL.size() == bL.size();
}

int main() {
  unitTempo();
  unitRowsPhaseSource();
  api();
  transport(electro());
  { double md = 0; int fd = 0;
    const bool eq125 = equalRun(125, &md, &fd);
    CHECK(eq125, "a clock-started play at a steady 125 BPM is bit-equal to a normal play at 125 BPM (max |diff| %.3g, first difference in quantum %d)", md, fd);
    std::printf("  125 BPM: %s (max |diff| %.3g)\n", eq125 ? "bit-equal" : "NOT equal", md);
    double md2 = 0; int fd2 = 0; const bool eq120 = equalRun(120, &md2, &fd2);
    std::printf("  120 BPM, normal play at exactly 120 (informational, not asserted: a 120 BPM tick is 20833333.33 ns, so the stamps are rounded to whole ns and the estimate is 120 +- 1e-8, while the host frames are exact: the phase compare then sees a 1e-8 drift (above its 1e-9 beat floor) and nudges, and at this tempo every event sits on a whole frame, where a nudge moves a sample): %s, max |diff| %.3g, first difference in quantum %d\n", eq120 ? "bit-equal" : "not bit-equal", md2, fd2);
    double md3 = 0; int fd3 = 0; const bool eq120b = equalRun(120, &md3, &fd3, true);
    std::printf("  120 BPM, normal play at the clock's own estimate (still nudged for the same reason): %s, max |diff| %.3g, first difference in quantum %d\n", eq120b ? "bit-equal" : "not bit-equal", md3, fd3);
  }
  std::printf("clock_follow: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
