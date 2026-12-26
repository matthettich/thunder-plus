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
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
