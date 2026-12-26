// INVESTIGATION (3 Dec, owner's "FLX persists after Stop"): the FLX / GAT / RTG / FXO lanes of the effect hosts after a STOP and a new PLAY from the top.
// Expected (the web's resetSeq, index.html:24325: every FXP param setValueAtTime(-1) at STOP; owner: "playing from the top starts with effect switches
// at rest"): after STOP every lane reads -1 (the slot's own setting), and a PLAY from the top, before any command has been reached, reads -1 too.
// FAILS today: LiveHost's Stop (live_host.cpp ~975) never calls FxBank::reset / FxHost::reset (which nothing in the live path calls), so the lanes hold.
// Peeks into private members (#define private public) because no public accessor reports a lane; investigation only.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#define private public
#define protected public
#include "live/live_host.h"
#include "fx/fxbank.h"
#include "fx/fxhost.h"
#undef private
#undef protected
#include "live_common.h"
using namespace lt;

constexpr int Q = THUNDER_LIVE_QUANTUM;

// FXV ACROSS STOP (review of #1044). The sequencer's FXV values wait in the host's pset queue until their time; a commit does not clear that queue.
static std::string odSong(int drive) {
  std::string rows, sng = "[", tfx = "[", mix = "[";
  for (int r = 0; r < 32; r++) rows += std::string(r ? "," : "") + "[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]";
  for (int y = 0; y < 4; y++) { sng += y ? ",[" : "["; for (int t = 0; t <= 32; t++) sng += std::string(t ? "," : "") + (t == 0 ? "0" : "-1"); sng += "]"; }
  for (int t = 0; t < 32; t++) {
    tfx += std::string(t ? "," : "") + (t == 0 ? "[{\"type\":\"odrive\",\"on\":true,\"drive\":" + std::to_string(drive) + ",\"tone\":100,\"out\":40,\"mix\":255}]" : std::string("[]"));
    mix += std::string(t ? "," : "") + "{\"vol\":224,\"trim\":128,\"pan\":128}";
  }
  return "{\"v\":9,\"bpm\":120,\"swing\":50,\"ntr\":16,\"lpb\":8,\"ticks\":6,\"dlen\":32,\"limiter\":false,\"phrases\":[[" + rows + "]],\"chains\":[[[0,0]]],\"song\":" + sng + "],\"tfx\":" + tfx + "],\"mix\":" + mix + "],\"plen\":[32]}";
}
using Params = std::array<double, 12>;
static Params slotP(Host& H) { Params p; for (int k = 0; k < 12; k++) p[(size_t)k] = H.h->fxBank_->host(0).chain_[0].p[k]; return p; }
static void fxvEvent(Host& H, double ahead) {   // FXV 00 on track 0, slot 0, the first parameter (drive)
  SeqEvent e; e.type = SEV_FXP; e.track = 0; e.slot = 0; e.pi = 0; e.v = 0; e.t = H.h->mix_->now() + ahead;
  CHECK(H.h->fxBank_->event(e, H.h->mix_->now(), *H.h->mix_), "the FXV event is taken");
}
static void fxvAcrossStop() {
  PadSet ps;
  auto start = [&](Host& H, int64_t& f, int drive) { CHECK(!H.song(odSong(drive)) && !H.loadPads(ps) && !H->play(playOpts(THUNDER_LIVE_NOW)), "FXV: play"); H.run(48000 / 5, Q, f); };
  Params as120, as200;
  { Host R(opts(THUNDER_LIVE_F_EFFECTS)); int64_t f = 0; start(R, f, 120); as120 = slotP(R); }
  { Host R(opts(THUNDER_LIVE_F_EFFECTS)); int64_t f = 0; start(R, f, 200); as200 = slotP(R); }
  CHECK(as120 != as200, "FXV: the two songs' slots differ");
  { Host H(opts(THUNDER_LIVE_F_EFFECTS)); int64_t f = 0; start(H, f, 120);   // STOP, another song and PLAY in one quantum
    fxvEvent(H, 0); H.run(Q * 8, Q, f); CHECK(slotP(H) != as120, "FXV: the value is in force while playing");
    CHECK(!H->stop(THUNDER_LIVE_NOW) && !H.song(odSong(200), 2) && !H->play(playOpts(THUNDER_LIVE_NOW)), "FXV: stop, song, play");
    H.run(48000 / 5, Q, f); CHECK(slotP(H) == as200, "FXV: the next play has its own song's values, not what STOP restored (p0 %g, want %g)", slotP(H)[0], as200[0]); }
  { Host H(opts(THUNDER_LIVE_F_EFFECTS)); int64_t f = 0; start(H, f, 120);   // booked ahead of the STOP
    fxvEvent(H, 0.05); H.run(Q, Q, f); CHECK(!H->stop(THUNDER_LIVE_NOW), "FXV: stop"); H.run(48000 / 5, Q, f);
    CHECK(slotP(H) == as120, "FXV: a value booked ahead does not land after STOP (p0 %g, want %g)", slotP(H)[0], as120[0]); }
  { Host H(opts(THUNDER_LIVE_F_EFFECTS)); int64_t f = 0; start(H, f, 120);   // a knob's change waiting in the same queue stays
    H.h->fxBank_->host(0).psetAt(H.h->mix_->now() + 0.05, 0, as200.data()); CHECK(!H->stop(THUNDER_LIVE_NOW), "FXV: stop"); H.run(48000 / 5, Q, f);
    CHECK(slotP(H) == as200, "FXV: a knob change booked ahead survives STOP"); }
}

int main() {
  const std::string song = electro(); PadSet ps;
  Host H(opts(THUNDER_LIVE_F_EFFECTS)); if (!H.h) return 1;
  // ELECTRO's master phrase on row 0 starts with FLX 00: the song is edited in memory by the caller of this test (see tests/native/flx-stop-song.json step in the notes);
  // here the lanes are simply read, so the song is used as is and the check is "after STOP every lane is -1", which holds whatever the song holds.
  H.song(song); H.loadPads(ps);
  int64_t fr = 0; H.run(Q, Q, fr);
  thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); H->play(po);
  FxBank* bank = H.h->fxBank_.get(); CHECK(bank != nullptr, "effects host has a bank");
  auto lanesNow = [&](int track, int k) { return bank->host(track).lanes_[k]->at(H.h->mix_->now() + 0.5); };
  double maxFlx = -1; int64_t n = 0;
  for (; n < 48000 * 30 / Q; n++) { H.run(Q, Q, fr); const double v = lanesNow(32, 8); if (v >= 1) { maxFlx = v; break; } }
  CHECK(maxFlx >= 1, "a master FLX command was reached while playing (lane 8 = %g after %lld quanta)", maxFlx, (long long)n);
  bank->ov_[0][0].mask = 5; bank->ov_[32][7].mask = 1;   // FXV overrides a song moved (resetSeq: fxOv.clear())
  H->stop(THUNDER_LIVE_NOW); H.run(Q * 8, Q, fr);
  { int m = 0; for (int t = 0; t <= 32; t++) for (int k = 0; k < kFxSlots; k++) m += bank->ov_[t][k].mask != 0; CHECK(m == 0, "after STOP the FXV override masks are cleared (%d slots still hold one)", m); }
  // TRACKS MOVED (FxBank::moveAudio): the FXV override masks go with their hosts, so that the next STOP gives the moved slot its own settings back
  { int from[33]; for (int t = 0; t <= 32; t++) from[t] = t; from[8] = 10; from[9] = 8; from[10] = 9;   // a 3-cycle
    bank->ov_[10][1].mask = 3; bank->ov_[8][2].mask = 4; bank->ov_[9][3].mask = 8;
    bank->moveAudio(from, *H.h->mix_);
    CHECK(bank->ov_[8][1].mask == 3 && bank->ov_[9][2].mask == 4 && bank->ov_[10][3].mask == 8 && !bank->ov_[10][1].mask && !bank->ov_[8][2].mask && !bank->ov_[9][3].mask, "FXV override masks move with their tracks");
    int back[33]; for (int t = 0; t <= 32; t++) back[from[t]] = t; bank->moveAudio(back, *H.h->mix_);
    CHECK(bank->ov_[10][1].mask == 3 && bank->ov_[8][2].mask == 4 && bank->ov_[9][3].mask == 8, "and back");
    bank->ov_[10][1].mask = bank->ov_[8][2].mask = bank->ov_[9][3].mask = 0; }
  int held = 0; for (int t = 0; t <= 32; t++) for (int k = 0; k < 11; k++) if (lanesNow(t, k) != -1) { held++; std::printf("  after STOP: track %d lane %d = %g\n", t, k, lanesNow(t, k)); }
  CHECK(held == 0, "after STOP every effect lane (sw0-7, flx, gat, rtg) is back to -1: %d lanes still hold a value", held);
  // a fresh host, same song, same point after PLAY: what "as if just loaded" reads (ELECTRO's master phrase starts FLX 00, so this is 0 there, not -1)
  Host F(opts(THUNDER_LIVE_F_EFFECTS)); F.song(song); F.loadPads(ps); int64_t ff = 0; F.run(Q, Q, ff); F->play(po); F.run(Q * 4, Q, ff);
  H->play(po); H.run(Q * 4, Q, fr);
  const double fresh = F.h->fxBank_->host(32).lanes_[8]->at(F.h->mix_->now() + 0.5);
  CHECK(lanesNow(32, 8) == fresh, "PLAY from the top after STOP: master FLX lane equals a fresh load's (%g vs %g)", lanesNow(32, 8), fresh);
#ifdef THUNDER_HAVE_TFX
  fxvAcrossStop();
#else
  (void)fxvAcrossStop; std::printf("live_stop_fxlanes: FXV across STOP SKIPPED: this build has no effects library, so the song's effect slot is empty\n");
#endif
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
