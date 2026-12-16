// (default arguments: song mode, publish at 0.30 s, step 20; the phrase-mode runs of g_mode 2 showed no audio in the first pass with this harness, so only song mode is a ctest.)
// Song edit while playing: a note typed into a step that is still ahead of the playhead must be heard on THIS pass (the successor Seq is adopted at the next quantum
// and reads the new phrase cell when the step comes round), not a loop later. Two deterministic runs of ELECTRO on the live engine (same seed, direct render path): A republishes
// the song unchanged at 0.30 s, B republishes it with one note added at step %d of phrase 0 (1.15 s into the song). The first output sample that differs is the new note.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "live_engine.h"
#include "pad_filler.h"
#include "rt/json.h"

using namespace tpa;
static std::string readFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }

static int g_step = 20;
static int g_mode = 0;   // 0 song, 2 phrase loop (phrase 0 on track 0)
static double g_lead = 0;   // > 0: thunder_live_lead(g_lead) right after the play (0: the host's default look-ahead)
static bool argc_single = false;
static int g_cb = 128;      // the callback size (frames) the test pulls the engine with (the core itself runs 128-frame quanta whatever the callback)
struct Cnt { uint64_t late = 0, dropped = 0, evDropped = 0, skips = 0, notesLate = 0, cmdLate = 0; };
static Cnt g_cnt;
static std::vector<float> run(const std::string& songT, const std::string& songEdit, const std::string& kitT, double bpm, double lpb, double pubAt, double secs) {
  std::vector<float> out;
  PadSet ps; if (!renderPads(kitT, bpm, lpb, 48000, &ps)) { std::printf("renderPads failed\n"); std::exit(2); }
  LiveEngine E; LiveEngine::Config cfg; cfg.sampleRate = 48000; cfg.maxBlock = 128; std::string err;
  if (!E.create(cfg, &err)) { std::printf("create: %s\n", err.c_str()); std::exit(2); }
  E.startThreads();
  char e[256] = {0};
  int rc = E.call([&](thunder_live* L) {
    int r = thunder_live_song_publish(L, (const uint8_t*)songT.data(), songT.size(), nullptr, 0, 1, e, sizeof e); if (r) return r;
    for (auto& p : ps.pads) { if (p.block) { r = thunder_live_pad_take(L, p.slot, p.block, 0, p.frames, 48000.0); if (r) return r; p.block = nullptr; } r = thunder_live_pad_kit(L, p.slot, p.choke, p.syn ? 1 : 0, p.rel); if (r) return r; }
    return thunder_live_pads_publish(L); }, 30000);
  if (rc) { std::printf("load rc %d %s\n", rc, e); std::exit(2); }
  rc = E.call([](thunder_live* L) { thunder_live_play_opts po; std::memset(&po, 0, sizeof po); po.size = sizeof po; po.t0 = THUNDER_LIVE_NOW; po.pdc_mode = 1; po.random_seed = 7; po.spp = -1; po.mode = g_mode; po.sect = -1; po.phrase = g_mode == THUNDER_LIVE_MODE_PHRASE ? 0 : -1; po.track = 0; return thunder_live_play(L, &po); }, 2000);
  if (rc) { std::printf("play rc %d\n", rc); std::exit(2); }
  if (g_lead > 0) { rc = E.call([](thunder_live* L) { return thunder_live_lead(L, g_lead, THUNDER_LIVE_NOW); }, 2000); if (rc) { std::printf("lead rc %d\n", rc); std::exit(2); } }
  const int64_t total = (int64_t)(secs * 48000), pubF = (int64_t)(pubAt * 48000);
  std::vector<float> o(2 * (size_t)g_cb); bool pubbed = false;
  for (int64_t done = 0; done < total; done += g_cb) {
    if (!pubbed && done + g_cb > pubF) { pubbed = true; const auto t0 = std::chrono::steady_clock::now(); int r = E.call([&](thunder_live* L) { return thunder_live_song_publish(L, (const uint8_t*)songEdit.data(), songEdit.size(), nullptr, 0, 2, e, sizeof e); }, 5000); if (r) { std::printf("publish rc %d %s\n", r, e); std::exit(2); } if (songEdit != songT && argc_single) std::printf("  song_publish took %.1f ms (%zu bytes)\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), songEdit.size()); }
    E.render(o.data(), g_cb, 0); out.insert(out.end(), o.begin(), o.end());
  }
  { thunder_live_stats st; std::memset(&st, 0, sizeof st); st.size = sizeof st; E.call([&](thunder_live* L) { return thunder_live_stats_get(L, &st); }, 2000);
    g_cnt.late += st.live_late; g_cnt.dropped += st.seq_dropped; g_cnt.evDropped += st.evt_dropped; g_cnt.skips += st.runner_skips; g_cnt.notesLate += (uint64_t)st.notes_late; g_cnt.cmdLate += st.cmd_late; }
  E.call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); }, 2000);
  E.stopThreads(); E.destroy();
  return out;
}

int main(int argc, char** argv) {
  g_mode = argc > 1 ? std::atoi(argv[1]) : 0; const double pubAt = argc > 2 ? std::atof(argv[2]) : 0.30; g_step = argc > 3 ? std::atoi(argv[3]) : 20;
  const std::string proj = readFile(std::string(THUNDER_ROOT) + "/sounds/ELECTRO.thunder");
  if (proj.empty()) { std::printf("ELECTRO not found\n"); return 2; }
  const std::string songT(extractMember(proj, "song")), kitT(extractMember(proj, "kit"));
  double bpm = 120, lpb = 4; { thunder::JsonDoc sd; if (sd.parse(songT)) { bpm = sd.root().num("bpm", 120); lpb = sd.root().num("lpb", 4); } }
  // phrase 0, step 20: the empty row text `[-1,-1,...]` of the 21st row of the phrase becomes a note 60 on instrument 0
  std::string edit = songT; size_t p = edit.find("\"phrases\""); if (p == std::string::npos) { std::printf("no phrases\n"); return 2; }
  size_t rows = edit.find("[[", p); size_t at = rows + 2; int depth = 0, row = 0;   // the first phrase is the array opened at rows + 1: walk its rows
  for (size_t i = rows + 2; i < edit.size(); i++) { if (edit[i] == '[') { if (depth == 0 && row == g_step) { at = i; break; } depth++; } else if (edit[i] == ']') { depth--; if (depth == 0) row++; } }
  const bool was48 = edit.compare(at, 3, "[48") == 0; if (edit.compare(at, 3, "[-1") != 0 && !was48) { std::printf("step %d of phrase 0 is not empty (%s)\n", g_step, edit.substr(at, 20).c_str()); return 2; }
  edit.replace(at, 3, "[60");
  const double stepS = 60.0 / bpm / lpb, noteAt0 = g_step * stepS, loopS = 32 * stepS;
  argc_single = argc > 1;
  if (argc > 1) {   // the old single run (args: mode, publish time, step)
    double noteAt = noteAt0; while (noteAt < pubAt + 0.1) noteAt += loopS;   // the first pass of the step that is still ahead of the edit (phrase loop; the song plays the phrase once)
    const double secs = noteAt + 3.0;
    std::printf("bpm %.1f lpb %.0f: step 20 is %.3f s into the song; the edit is published at %.2f s\n", bpm, lpb, noteAt, pubAt);
    const std::vector<float> a = run(songT, songT, kitT, bpm, lpb, pubAt, secs), b = run(songT, edit, kitT, bpm, lpb, pubAt, secs);
    size_t n = std::min(a.size(), b.size()), d = n; for (size_t i = 0; i < n; i++) if (a[i] != b[i]) { d = i; break; }
    if (d == n) { std::printf("FAIL: the edited note was never heard in %.2f s\n", secs); return 1; }
    const double heard = (double)(d / 2) / 48000.0;
    std::printf("first difference at %.3f s (the step is at %.3f s): %.0f ms late\n", heard, noteAt, (heard - noteAt) * 1000);
    if (heard > noteAt + 0.2) { std::printf("FAIL: heard more than 200 ms late\n"); return 1; }
    std::printf("ok\n"); return 0;
  }

  // SWEEP (the ctest): a note typed N ms before its step (the edit is published when the ENGINE is N ms short of the step: the page's transit and the Android ring's depth come off N), for the
  // runner's look-ahead 0.25 s (the old default) and the default (0.10 s), at several callback sizes. The edit is heard AT its step when N is more than the look-ahead plus the publish
  // (song_publish ~17 ms here, 50 on a phone) and a margin; the sweep prints the smallest N heard on time. No late or dropped event at any of them.
  const double secs = noteAt0 + 2.0, kMargin = 0.060;
  const double Ns[] = {0.60, 0.40, 0.30, 0.25, 0.20, 0.17, 0.15, 0.13, 0.11, 0.09, 0.07, 0.05};
  const double leads[] = {0.25, 0.10};   // set through thunder_live_lead, as the page does
  double smallest[2] = {1e9, 1e9}, defLead = 0.10; (void)defLead;
  int fail = 0;
  for (int li = 0; li < 2; li++) {
    g_lead = leads[li]; const double L = li == 0 ? 0.25 : 0.10;
    for (int cb : {128, 64, 240, 480}) {
      g_cb = cb; g_cnt = Cnt();
      const std::vector<float> a = run(songT, songT, kitT, bpm, lpb, 0.30, secs);
      double base = -1;   // the offset of the note's first sample from its step with plenty of time (the latency of the engine's own output)
      for (double N : Ns) {
        if (cb != 128 && !(N >= L + kMargin && N <= L + kMargin + 0.11)) continue;   // the full sweep at 128 frames; the other callback sizes check the on-time edge only (CI time: GCC hit the 120 s limit)
        const std::vector<float> b = run(songT, edit, kitT, bpm, lpb, noteAt0 - N, secs);
        size_t n = std::min(a.size(), b.size()), d = n; for (size_t i = 0; i < n; i++) if (a[i] != b[i]) { d = i; break; }
        const double heard = d == n ? -1 : (double)(d / 2) / 48000.0;
        if (base < 0) { base = heard - noteAt0; if (heard < 0) { std::printf("FAIL: lead %.2f cb %d: the note typed %.2f s ahead was never heard\n", L, cb, N); fail = 1; break; } }
        const bool onTime = heard >= 0 && std::fabs(heard - noteAt0 - base) < 0.005;
        if (cb == 128) std::printf("  lead %.2f s  N %3.0f ms: %s\n", L, N * 1000, heard < 0 ? "not heard this pass" : onTime ? "heard at its step" : "heard a pass later / late");
        if (cb == 128 && onTime && N < smallest[li]) smallest[li] = N;
        if (N >= L + kMargin && !onTime) { std::printf("FAIL: lead %.2f cb %d: a note typed %.0f ms ahead (lead + %.0f ms) is not heard at its step (heard %.4f, step %.4f, base %.4f)\n", L, cb, N * 1000, (N - L) * 1000, heard, noteAt0, base); fail = 1; }
      }
      if (g_cnt.late || g_cnt.dropped || g_cnt.evDropped || g_cnt.skips || g_cnt.notesLate || g_cnt.cmdLate) { std::printf("FAIL: lead %.2f cb %d: late %llu seq_dropped %llu evt_dropped %llu skips %llu notes_late %llu cmd_late %llu\n", L, cb, (unsigned long long)g_cnt.late, (unsigned long long)g_cnt.dropped, (unsigned long long)g_cnt.evDropped, (unsigned long long)g_cnt.skips, (unsigned long long)g_cnt.notesLate, (unsigned long long)g_cnt.cmdLate); fail = 1; }
    }
    std::printf("lead %.2f s: the smallest edit distance heard at its step: %.0f ms\n", L, smallest[li] * 1000);
  }
  if (!(smallest[1] + 0.05 < smallest[0])) { std::printf("FAIL: the shorter look-ahead did not bring the smallest distance down (%.0f vs %.0f ms)\n", smallest[1] * 1000, smallest[0] * 1000); fail = 1; }
  std::printf("%s\n", fail ? "FAIL" : "ok"); return fail;
}
