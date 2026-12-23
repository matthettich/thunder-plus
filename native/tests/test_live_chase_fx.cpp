// ctest `live_chase_fx`: a PLAY from a middle song row chases the effect commands of the rows above it (the page's chaseFx / chaseEvs, index.html ~25650).
// One track with a Flex effect; 16-step phrases at 120 bpm / 4 lpb (2 s a song row); FLX is command 30. The master phrase is not used.
//   A. FLX 05 on row 0, nothing on row 1: a PLAY from row 2 has the flx lane at 5 from the start;
//   B. FLX 05 on row 0, FLX 09 on row 1: from row 2 the later command wins (9); from row 1 row 1's own command (its first step) overrides the chased 05; from row 0 the Seq plays row 0's own;
//   C. a PLAY from row 0 is unchanged: the lane reads -1 (the slot's own setting) before any command is reached (B's row 1 command is two seconds away);
//   E. (22 Dec) FXS 12 + FXV 80 on row 0: a PLAY from row 2 (a fresh host) has the Flex slot's second setting moved as a PLAY from row 0 moves it (the bank's FXV overrides);
//   D. a PLAY from row 2 after a PLAY that had set the lane from row 0..1 starts from the chase, not from what the first play left (resetFxLanes, then the chase).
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
constexpr int FLX = 30;

static std::string phrase(int cmd, int val) {   // 16 steps; step 0 carries the command (cmd < 0: none)
  std::string s = "[";
  for (int y = 0; y < 16; y++) { s += y ? "," : ""; s += y == 0 && cmd >= 0 ? "[60,-1,-1,-1,-1,0," + std::to_string(cmd) + "," + std::to_string(val) + ",-1,-1,-1,-1]" : "[-1,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]"; }
  return s + "]";
}
static std::string songText(int v0, int v1) {   // v0 / v1: FLX value on row 0 / 1 (< 0: none)
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":2,\"song\":[[0,-1],[1,-1],[2,-1],[2,-1]],\"chains\":[[[0,0]],[[1,0]],[[2,0]]],\"plen\":[16,16,16],\"tfx\":[[{\"type\":\"flex\",\"on\":true}]],\"phrases\":[";
  s += phrase(v0 >= 0 ? FLX : -1, v0) + "," + phrase(v1 >= 0 ? FLX : -1, v1) + "," + phrase(-1, 0) + "]}";
  return s;
}

// plays `text` from `row`, runs `quanta`, returns track 0's flx lane read `ahead` seconds after the host's clock
static double laneAfter(Host& H, const std::string& text, int row, int quanta, double ahead, int64_t& fr, bool song = true) {
  if (song) { CHECK(H.song(text) == 0, "song_publish"); }
  thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); po.row = row; CHECK(H->play(po) == 0, "play from row %d", row);
  H.run((int64_t)Q * quanta, Q, fr);
  return H.h->fxBank_->host(0).lanes_[8]->at(H.h->mix_->now() + ahead);
}

int main() {
  PadSet ps;
  auto mk = [&](Host& H, int64_t& fr) { H.loadPads(ps); fr = 0; };
  { Host H(opts(THUNDER_LIVE_F_EFFECTS)); if (!H.h) return 1; int64_t fr; mk(H, fr);
    CHECK(H.song(songText(5, -1)) == 0, "A: song"); H.run(Q, Q, fr);
    const double v = laneAfter(H, "", 2, 8, 0.2, fr, false);
    CHECK(v == 5, "A: PLAY from row 2: FLX 05 of row 0 is in effect (lane %g)", v); }
  { Host H(opts(THUNDER_LIVE_F_EFFECTS)); if (!H.h) return 1; int64_t fr; mk(H, fr);
    CHECK(H.song(songText(5, 9)) == 0, "B: song"); H.run(Q, Q, fr);
    const double v2 = laneAfter(H, "", 2, 8, 0.2, fr, false);
    CHECK(v2 == 9, "B: PLAY from row 2: the later FLX 09 of row 1 wins (lane %g)", v2);
    H->stop(THUNDER_LIVE_NOW); H.run((int64_t)Q * 8, Q, fr);
    const double v1 = laneAfter(H, "", 1, 8, 0.2, fr, false);
    CHECK(v1 == 9, "B: PLAY from row 1: row 1's own FLX 09 (its first step) overrides the chased 05 (lane %g)", v1);
    H->stop(THUNDER_LIVE_NOW); H.run((int64_t)Q * 8, Q, fr);
    const double v0 = laneAfter(H, "", 0, 8, 0.3, fr, false);
    CHECK(v0 == 5, "B: PLAY from row 0: row 0's own FLX 05 is played by the Seq, row 1's 09 is 2 s away (lane %g)", v0);
    // D: PLAY from row 2 straight after, with no Stop between (PLAY on PLAY): the lane is the chase's, whatever the playing left
    H.run((int64_t)Q * 100, Q, fr);   // ~0.27 s more
    const double vd = laneAfter(H, "", 2, 8, 0.2, fr, false);
    CHECK(vd == 9, "D: PLAY from row 2 over a running play: lane %g (chase 9)", vd); }
  { Host H(opts(THUNDER_LIVE_F_EFFECTS)); if (!H.h) return 1; int64_t fr; mk(H, fr);
    CHECK(H.song(songText(-1, 9)) == 0, "C: song"); H.run(Q, Q, fr);
    const double v = laneAfter(H, "", 0, 8, 0.2, fr, false);
    CHECK(v == -1, "C: PLAY from row 0 is unchanged: no command reached yet, lane %g (-1: the slot's own setting)", v);
    H->stop(THUNDER_LIVE_NOW); H.run((int64_t)Q * 8, Q, fr);
    const double v3 = laneAfter(H, "", 3, 8, 0.2, fr, false);
    CHECK(v3 == 9, "C: PLAY from row 3: FLX 09 of row 1 chased (lane %g)", v3); }
  { // E: FXS (44) 12 + FXV (45) 80 on row 0's first step. Two hosts: the bank's FXV overrides are per host, so the second one's can only come from the chase
    std::string text = songText(-1, -1); const std::string plain = "[-1,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]", cmd = "[60,-1,-1,-1,-1,0,44,18,45,128,-1,-1]"; const size_t at = text.find(plain);
    CHECK(at != std::string::npos, "E: the song text"); if (at != std::string::npos) text.replace(at, plain.size(), cmd);
    unsigned mask[2] = {0, 0}; double val[2] = {0, 0};
    for (int k = 0; k < 2; k++) { Host H(opts(THUNDER_LIVE_F_EFFECTS)); if (!H.h) return 1; int64_t fr; mk(H, fr);
      CHECK(H.song(text) == 0, "E: song"); H.run(Q, Q, fr);
      CHECK(H.h->fxBank_->ov_[0][0].mask == 0u, "E: nothing moved before PLAY");
      thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); po.row = k ? 2 : 0; CHECK(H->play(po) == 0, "E: play from row %d", po.row); H.run((int64_t)Q * 8, Q, fr);
      mask[k] = H.h->fxBank_->ov_[0][0].mask; val[k] = H.h->fxBank_->ov_[0][0].v[1]; }
    CHECK(mask[0] == 2u, "E: from row 0 the FXV moves the slot's second setting (mask %u)", mask[0]);
    CHECK(mask[1] == 2u && val[1] == val[0], "E: PLAY from row 2: the FXV of row 0 is in force (mask %u, value %g, from the top %g)", mask[1], val[1], val[0]); }
  { // F (review of #980): a seeded play rolls the chances of the rows above as a play from the top with that seed: FXV 80 with CHA (2) 80 on row 0's first step
    std::string text = songText(-1, -1); const std::string plain = "[-1,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]", cmd = "[60,-1,-1,-1,-1,0,44,18,45,128,2,128]"; const size_t at = text.find(plain); if (at != std::string::npos) text.replace(at, plain.size(), cmd);
    int ran = 0, differ = 0;
    for (uint32_t seed = 1; seed <= 8; seed++) { unsigned mask[2] = {0, 0};
      for (int k = 0; k < 2; k++) { Host H(opts(THUNDER_LIVE_F_EFFECTS)); if (!H.h) return 1; int64_t fr; mk(H, fr); CHECK(H.song(text) == 0, "F: song"); H.run(Q, Q, fr);
        thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); po.row = k ? 2 : 0; po.has_seed = 1; po.seed = seed; CHECK(H->play(po) == 0, "F: play"); H.run((int64_t)Q * 8, Q, fr); mask[k] = H.h->fxBank_->ov_[0][0].mask; }
      ran += mask[0] != 0; differ += mask[0] != mask[1]; }
    CHECK(ran > 0 && ran < 8, "F: the chance falls both ways over the seeds (%d of 8)", ran); CHECK(differ == 0, "F: PLAY from row 2 has the FXV exactly when a play from the top has it (%d seeds differ)", differ); }
  std::printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
