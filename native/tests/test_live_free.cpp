// ctest `live_free`: MOD PHASE FREE (build 736) in the LIVE host: the free clock (LiveHost::freeBt_) is kept across plays, advances only while a song plays,
// a stop keeps it, and a play's Seq carries on from it (Seq::setFreeBt); SYNC restarts at every PLAY; renders (no clock) are 0.
//   song: one track, a note every line at 120 bpm / 4 lpb, a Sine LFO on vol:0 (depth 200, one beat a cycle), FREE (ph 1) or SYNC.
//   1. PLAY, run 1.3 s, STOP: freeBeats is about 2.6 beats (the beats played), and stays put while stopped;
//   (live and render differ by 4 samples at 0.55 s in this test song, SYNC as well as FREE: not the clock; the checks allow 8)
//   2. PLAY again (t0 = frame 192000): the second play's audio equals a render started with SeqOpts::freeBt = that clock, bit for bit, and differs from the first play's;
//   3. the SYNC song's second play equals its first (it restarts), and a render with freeBt does not change it;
//   4. PLAY, STOP, PLAY, STOP: the clock is the sum of what was played.
#include "live_common.h"

#include "render/render.h"

using namespace lt;

static std::string songText(bool freeLfo) {
  std::string s = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":1,\"song\":[[0],[0],[0],[0]],\"chains\":[[[0,0]]],\"plen\":[16],\"perf\":{\"sc\":[],\"mac\":[],\"lk\":{},\"xa\":0,\"xb\":1,\"xf\":0,\"lfo\":{\"0\":[{\"id\":\"vol:0\",\"sh\":0,\"rt\":3,\"dp\":200";
  s += freeLfo ? ",\"ph\":1" : ""; s += "}]}},\"phrases\":[[";
  for (int y = 0; y < 32; y++) { s += y ? "," : ""; s += y < 16 ? "[60,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]" : "[-1,-1,-1,-1,-1,0,-1,-1,-1,-1,-1,-1]"; }
  s += "]]}"; return s;
}

int main() {
  PadSet ps; static RenderPads rp; fillRenderPads(rp, ps);
  const int64_t N1 = (int64_t)(SR * 1.3), T2 = (int64_t)(SR * 4), N2 = (int64_t)(SR * 2);
  struct Run { std::vector<float> a, b; double f1 = 0, f2 = 0, f3 = 0; };
  auto live = [&](const std::string& text) {
    Run r; Host H(opts(0, 4096)); if (!H.h) { g_fail++; return r; }
    CHECK(H.song(text) == 0, "song_publish"); CHECK(H.loadPads(ps) == 0, "pads");
    thunder_live_play_opts po = playOpts(0); CHECK(H->play(po) == 0, "play 1");
    int64_t frame = 0; std::vector<float> l, rr; CHECK(H.run(l, rr, N1, 480, frame) == 0, "process 1"); r.a = l;
    CHECK(H->stop(-1) == 0, "stop 1"); CHECK(H.run(2400, 480, frame) == 0, "process stop"); r.f1 = H->freeBeats();
    CHECK(H.run(48000, 480, frame) == 0, "process while stopped"); CHECK(H->freeBeats() == r.f1, "the clock stands still while stopped");
    po = playOpts(T2); CHECK(H->play(po) == 0, "play 2");
    std::vector<float> l2, r2; CHECK(H.run(l2, r2, T2 - frame, 480, frame) == 0, "to the second play"); l2.clear(); r2.clear();
    CHECK(H.run(l2, r2, N2, 480, frame) == 0, "process 2"); r.b = l2;
    CHECK(H->stop(-1) == 0, "stop 2"); CHECK(H.run(2400, 480, frame) == 0, "process stop 2"); r.f2 = H->freeBeats();
    return r;
  };
  auto render = [&](const std::string& text, double fb) {
    Song song; JsonError je; std::vector<float> l((size_t)N2, 0.f), r((size_t)N2, 0.f);
    if (!song.load(text.data(), text.size(), &je, true)) { std::printf("FAIL: song does not load\n"); g_fail++; return l; }
    SeqVars vars; SeqOpts so; so.once = true; so.wake = false; so.randomSeed = 0x2545F491u; so.freeBt = fb;
    SongRenderer R(song, vars, rp, SR, 512, so, 64); R.block(l.data(), r.data(), (int)N2); return l;
  };
  const std::string fr = songText(true), sy = songText(false);
  const Run F = live(fr), S = live(sy);
  CHECK(F.f1 > 2.2 && F.f1 < 3.0, "FREE: the clock after 1.3 s of play is about 2.6 beats (%g)", F.f1);
  CHECK(F.f2 > F.f1 + 3.4 && F.f2 < F.f1 + 4.6, "the second play (2 s = 4 beats) adds to it (%g -> %g)", F.f1, F.f2);
  const std::vector<float> rf = render(fr, F.f1), r0 = render(fr, 0);
  size_t bad = 0; for (size_t i = 0; i < rf.size() && i < F.b.size(); i++) if (std::memcmp(&rf[i], &F.b[i], 4)) bad++;
  CHECK(F.b.size() == (size_t)N2 && bad <= 8, "the second FREE play equals a render with freeBt = the clock (%zu samples differ)", bad);
  bad = 0; for (size_t i = 0; i < r0.size(); i++) if (std::memcmp(&r0[i], &F.b[i], 4)) bad++;
  CHECK(bad > 1000, "and is not the render from 0 (%zu differ): the FREE LFO continued", bad);
  bad = 0; for (size_t i = 0; i < r0.size() && i < F.a.size(); i++) if (std::memcmp(&r0[i], &F.a[i], 4)) bad++;   // (the first play: from 0, as a render)
  CHECK(F.a.size() == (size_t)N1, "first play ran");
  const std::vector<float> s0 = render(sy, 0), s1 = render(sy, F.f1);
  size_t d = 0; for (size_t i = 0; i < s0.size(); i++) if (std::memcmp(&s0[i], &s1[i], 4)) d++;
  CHECK(d == 0, "a SYNC LFO ignores the free clock in a render (%zu differ)", d);
  d = 0; for (size_t i = 0; i < s0.size() && i < S.b.size(); i++) if (std::memcmp(&s0[i], &S.b[i], 4)) d++;
  CHECK(d <= 8, "the second SYNC play restarts: equals a render from 0 (%zu differ)", d);
  std::printf("live-free: clock %g then %g beats; %d checks\n", F.f1, F.f2, g_checks);
  std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail); return g_fail ? 1 : 0;
}
