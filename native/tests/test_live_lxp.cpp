// n1/live-lxp (ctest `live_lxp`): LIVE TRANSPOSE through the live host (live.h thunder_live_lxp, THUNDER_LIVE_CAP_LXP).
//   1. the API: the cap is set, the bounds (-128 .. 127; beyond: E_ARG), a NULL handle, the call needs no song.
//   2. the three LXP goldens of tools/seq-golden-web.mjs (native/tests/golden/seq-electro-live-lxp.json, -lxp0.json, seq-electro-cmds-live-lxp-scale.json: the page's own
//      makeSeq with `lxp.st` set before PLAY (`lx0`) and after step N (`lxp` ops)) played by a LiveHost with the step dump (F_DUMP_STEPS): `lx0` is sent while the host is
//      IDLE (before the song is even published: the page's "Live transpose +n (the next PLAY)"), each op after the golden's step N has been dumped (it lands at the next quantum
//      top, before step N + 1, as the JS's `lxp.st = d.st | 0` between two seq.step() calls). EVERY row (events and the clock) must hash equal to the golden, and the sha256.
//      The host runs 128 frames at a time with the look-ahead at its minimum (0.05 s), so two steps never share a quantum (as test_live_step_dump).
//   3. the transpose is a HOST state: it survives STOP and PLAY (a second play starts transposed as the first), a value sent while stopped is the next play's, a song_publish's
//      successor Seq keeps it, and a PLAY in the same quantum as an lxp gets it whatever their ring order. Compared as the notes' MIDI numbers (`mn`), track and instrument
//      ii, in order (the times differ between plays).
#include "live_common.h"

#include "rt/json.h"
#include "seq_plain.h"
#include "sha256.h"

using namespace lt;

// tools/seq-golden.mjs's withCommands (as test_seq.cpp / test_live_step_dump.cpp)
static std::string withCommands(const std::string& text) {
  static const int CMDS[16][2] = {{0, 0x37}, {11, 0x24}, {3, 0x03}, {43, 0x80}, {42, 0x41}, {2, 0x80}, {13, 0x24}, {20, 0x05}, {22, 0x0C}, {21, 0x90}, {26, 0x40}, {10, 0x02}, {8, 0x04}, {9, 0x06}, {27, 0x03}, {14, 0x13}};
  JsonDoc d; if (!d.parse(text)) return text;
  const Json root = d.root(); std::string o = "{";
  for (size_t i = 0; i < root.size(); i++) { if (i) o += ','; o += '"'; o += root.keyAt(i); o += "\":";
    if (root.keyAt(i) != "song") { json_write(root.valAt(i), o); continue; }
    const Json S = root.valAt(i); o += '{';
    for (size_t j = 0; j < S.size(); j++) { if (j) o += ','; o += '"'; o += S.keyAt(j); o += "\":";
      if (S.keyAt(j) != "phrases") { json_write(S.valAt(j), o); continue; }
      const Json P = S.valAt(j); o += '[';
      for (size_t p = 0; p < P.size(); p++) { if (p) o += ','; const Json ph = P.at(p); if (!ph.isArr()) { json_write(ph, o); continue; }
        o += '[';
        for (size_t y = 0; y < ph.size(); y++) { if (y) o += ','; const Json r = ph.at(y);
          if (!r.isArr() || r.size() < 12 || r.at(0).asNum() < 0 || r.at(10).asNum() >= 0) { json_write(r, o); continue; }
          const int* cv = CMDS[(p * 7 + y) % 16]; o += '[';
          for (size_t k = 0; k < r.size(); k++) { if (k) o += ','; if (k == 10) o += std::to_string(cv[0]); else if (k == 11) o += std::to_string(cv[1]); else json_write(r.at(k), o); }
          o += ']'; }
        o += ']'; }
      o += ']'; }
    o += '}'; }
  o += '}'; return o;
}
// The golden's `set` ({scale, sroot}: the JS did Object.assign(j.song, set)): the song object's members replaced (or added), the rest written back as it was.
static std::string withSet(const std::string& text, Json set) {
  if (!set.isObj() || !set.size()) return text;
  JsonDoc d; if (!d.parse(text)) return text;
  const Json root = d.root(); std::string o = "{";
  for (size_t i = 0; i < root.size(); i++) { if (i) o += ','; o += '"'; o += root.keyAt(i); o += "\":";
    if (root.keyAt(i) != "song") { json_write(root.valAt(i), o); continue; }
    const Json S = root.valAt(i); o += '{'; bool first = true;
    for (size_t j = 0; j < S.size(); j++) { bool mine = false; for (size_t q = 0; q < set.size(); q++) if (set.keyAt(q) == S.keyAt(j)) mine = true; if (mine) continue; if (!first) o += ','; first = false; o += '"'; o += S.keyAt(j); o += "\":"; json_write(S.valAt(j), o); }
    for (size_t j = 0; j < set.size(); j++) { if (!first) o += ','; first = false; o += '"'; o += set.keyAt(j); o += "\":"; json_write(set.valAt(j), o); }
    o += '}'; }
  return o + "}";
}
// One dumped line {"t":T,"bpm0":B,"tks":K,"evs":[..],"clk":{..}} -> the golden's row {t, evs, clk} (as test_live_step_dump's rowOf)
static std::string rowOf(const std::string& line) {
  const size_t b = line.find(",\"bpm0\":"), e = line.find(",\"evs\":");
  return b == std::string::npos || e == std::string::npos ? std::string() : line.substr(0, b) + line.substr(e);
}

struct LxOp { int after; int st; };
// Publishes the song (unless empty), plays `po`, runs 128-frame quanta until `target` steps are dumped or the play ends; after the op's step has been dumped its lxp is sent.
static bool drive(Host& H, const std::string& song, const thunder_live_play_opts& po, int target, const std::vector<LxOp>& ops, std::vector<std::string>& lines, int64_t& frame, const char* tag) {
  if (!song.empty() && H.song(song) != 0) { CHECK(false, "%s: song_publish", tag); return false; }
  H->lead(0.05, -1);
  if (H->play(po) != 0) { CHECK(false, "%s: play", tag); return false; }
  std::vector<float> a(128), b(128); std::vector<char> buf(1 << 22); std::vector<bool> done(ops.size(), false); const size_t base = lines.size();
  for (int64_t q = 0; (int)(lines.size() - base) < target && q < 2000000; q++) {
    if (H->process(a.data(), b.data(), 128, frame, 0)) { CHECK(false, "%s: process", tag); return false; }
    frame += 128;
    for (;;) { int n = H->dumpStep(buf.data(), (int)buf.size()); if (n < 0) { buf.resize((size_t)-n + 16); continue; } if (n == 0) break; lines.emplace_back(buf.data(), (size_t)n); }
    const int got = (int)(lines.size() - base);
    for (size_t i = 0; i < ops.size(); i++) {
      if (done[i] || got < ops[i].after) continue;
      CHECK(got == ops[i].after, "%s: the op after step %d is late (%d steps dumped): two steps shared a quantum", tag, ops[i].after, got);
      done[i] = true;
      const int rc = H->lxp(ops[i].st); CHECK(rc == 0, "%s: lxp(%d) after step %d: %d", tag, ops[i].st, ops[i].after, rc);
    }
    const int st = stats(H.h).state; if (st == THUNDER_LIVE_STATE_IDLE || st == THUNDER_LIVE_STATE_ENDED) break;
  }
  return true;
}
static void stopAndRun(Host& H, int64_t& frame) { H->stop(-1); std::vector<float> a(128), b(128); std::vector<char> buf(1 << 22); for (int q = 0; q < 8; q++) { H->process(a.data(), b.data(), 128, frame, 0); frame += 128; } while (H->dumpStep(buf.data(), (int)buf.size()) > 0) {} }

// ---- 2. the goldens ----
static bool goldenCase(const std::string& root, const std::string& id, const std::string& electroT, const std::string& cmdsT) {
  const std::string gt = readFile(root + "/native/tests/golden/seq-" + id + ".json"); JsonDoc gd; if (!gd.parse(gt)) { CHECK(false, "%s: no golden", id.c_str()); return false; }
  const Json G = gd.root(), L = G.obj("live"), RH = G.arr("rowHashes"); const int rows = (int)G.num("rows");
  std::vector<LxOp> ops; for (size_t i = 0; i < L.arr("ops").size(); i++) { const Json o = L.arr("ops").at(i); if (o.get("lxp").isNum()) ops.push_back({(int)o.num("after"), (int)o.num("lxp")}); }
  CHECK(!ops.empty() || L.get("lx0").isNum(), "%s: an LXP golden has lx0 or lxp ops", id.c_str());
  const std::string song = withSet(id.rfind("electro-cmds", 0) == 0 ? cmdsT : electroT, G.obj("set"));
  Host H(opts(THUNDER_LIVE_F_DUMP_STEPS, 128)); if (!H.h) return false;
  if (L.get("lx0").isNum()) { const int rc = H->lxp((int)L.num("lx0")); CHECK(rc == 0, "%s: lxp before the song: %d", id.c_str(), rc); }   // IDLE, no song yet: kept for the next play
  thunder_live_play_opts po = playOpts(0); po.test_once = 1; po.test_sim = 1;   // the golden's options (once, sim: test-only fields)
  std::vector<std::string> lines; int64_t frame = 0;
  if (!drive(H, song, po, rows, ops, lines, frame, id.c_str())) return false;
  int firstBad = -1; Sha256 all; std::string mine;
  for (int i = 0; i < (int)lines.size(); i++) { std::string row = rowOf(lines[(size_t)i]); if (firstBad < 0 && (i >= (int)RH.size() || sha256_hex(row).substr(0, 12) != RH.at((size_t)i).asStr())) { firstBad = i; mine = row; } row += '\n'; all.add(row); }
  const thunder_live_stats s = stats(H.h);
  const bool ok = firstBad < 0 && (int)lines.size() == rows && all.hex() == G.str("sha256") && s.dump_dropped == 0 && s.seq_dropped == 0;
  CHECK(ok, "%s: %zu rows (golden %d), first differing row %d, sha %s, dropped %llu / %llu\n  live row: %.600s", id.c_str(), lines.size(), rows, firstBad, all.hex() == G.str("sha256") ? "equal" : "DIFFERENT",
        (unsigned long long)s.dump_dropped, (unsigned long long)s.seq_dropped, mine.c_str());
  std::printf("  %-30s %5zu rows: %s\n", id.c_str(), lines.size(), ok ? "every row hash and the sha256 equal to the JS's" : "DIFFERENT");
  return ok;
}

// ---- 3. the notes of a run: (track, ii, mn) in order ----
struct NoteKey { int track, ii; double mn; bool operator==(const NoteKey& o) const { return track == o.track && ii == o.ii && std::fabs(mn - o.mn) < 1e-9; } };
static std::vector<NoteKey> notesOf(const std::vector<std::string>& lines, size_t from, size_t to) {
  std::vector<NoteKey> v;
  for (size_t i = from; i < to && i < lines.size(); i++) { JsonDoc d; if (!d.parse(lines[i])) continue; const Json evs = d.root().arr("evs");
    for (size_t k = 0; k < evs.size(); k++) { const Json e = evs.at(k); if (e.str("type") != "note") continue; v.push_back({(int)e.num("track"), (int)e.num("ii"), e.num("mn")}); } }
  return v;
}
// how many notes of `a` and `b` (same length, same order) differ, and whether every difference is exactly `st` semitones on a KEY FOLLOW instrument (ELECTRO: 08 and up)
static int diffCount(const std::vector<NoteKey>& a, const std::vector<NoteKey>& b, int st, bool* allExact) {
  int d = 0; *allExact = a.size() == b.size();
  for (size_t i = 0; i < a.size() && i < b.size(); i++) { if (a[i] == b[i]) continue; d++; if (a[i].track != b[i].track || a[i].ii != b[i].ii || std::fabs(b[i].mn - a[i].mn - st) > 1e-9 || a[i].ii < 8) *allExact = false; }
  return d;
}

static void hostState(const std::string& electroT) {
  constexpr int N = 160;   // steps a play (10 song rows of ELECTRO's 16-step phrases)
  thunder_live_play_opts po = playOpts(-1);   // a product's play: loops, no sim
  std::vector<std::string> plain, L; int64_t f0 = 0, f1 = 0;
  { Host P(opts(THUNDER_LIVE_F_DUMP_STEPS, 128)); if (!P.h) return; std::vector<LxOp> none; drive(P, electroT, po, N, none, plain, f0, "plain"); }
  const std::vector<NoteKey> n0 = notesOf(plain, 0, N);
  Host H(opts(THUNDER_LIVE_F_DUMP_STEPS, 128)); if (!H.h) return;
  std::vector<LxOp> none;
  CHECK(H->lxp(7) == 0, "lxp while idle");
  drive(H, electroT, po, N, none, L, f1, "play 1"); const size_t e1 = L.size(); stopAndRun(H, f1);
  drive(H, "", po, N, none, L, f1, "play 2 (after a stop)"); const size_t e2 = L.size(); stopAndRun(H, f1);
  CHECK(H->lxp(-3) == 0, "lxp while stopped");
  drive(H, "", po, N, none, L, f1, "play 3 (lxp -3 sent while stopped)"); const size_t e3 = L.size();
  CHECK(H.song(electroT, 7) == 0, "song_publish while playing (the successor Seq)");
  { std::vector<float> a(128), b(128); std::vector<char> buf(1 << 22); for (int q = 0; (int)(L.size() - e3) < N && q < 200000; q++) { H->process(a.data(), b.data(), 128, f1, 0); f1 += 128; for (int n; (n = H->dumpStep(buf.data(), (int)buf.size())) > 0;) L.emplace_back(buf.data(), (size_t)n); } }
  const size_t e4 = L.size(); stopAndRun(H, f1);
  // a PLAY and an lxp in the same quantum, the lxp sent AFTER the play: applied before the first step all the same (commands come before the steps)
  { H->lead(0.05, -1); CHECK(H->play(po) == 0, "play 5"); CHECK(H->lxp(2) == 0, "lxp right after play"); std::vector<float> a(128), b(128); std::vector<char> buf(1 << 22);
    for (int q = 0; (int)(L.size() - e4) < N && q < 200000; q++) { H->process(a.data(), b.data(), 128, f1, 0); f1 += 128; for (int n; (n = H->dumpStep(buf.data(), (int)buf.size())) > 0;) L.emplace_back(buf.data(), (size_t)n); } }
  const size_t e5 = L.size();
  const std::vector<NoteKey> n1 = notesOf(L, 0, e1), n2 = notesOf(L, e1, e2), n3 = notesOf(L, e2, e3), n4 = notesOf(L, e3, e4), n5 = notesOf(L, e4, e5);
  bool ex1, ex3, ex5; const int d1 = diffCount(n0, n1, 7, &ex1), d3 = diffCount(n0, n3, -3, &ex3), d5 = diffCount(n0, n5, 2, &ex5);
  CHECK(d1 > 0 && ex1, "play 1 (lxp 7 sent while idle, before the song): %d notes moved, all KEY FOLLOW and by exactly +7: %d (%zu / %zu notes)", d1, ex1, n0.size(), n1.size());
  CHECK(n2 == n1, "play 2 after a STOP keeps +7 (%zu / %zu notes)", n1.size(), n2.size());
  CHECK(d3 > 0 && ex3, "play 3: the -3 sent while stopped: %d notes moved, exactly: %d", d3, ex3);
  bool moved4 = false; for (const NoteKey& k : n4) if (k.ii >= 8) moved4 = true;
  { // play 3 continued after the song_publish: every KEY FOLLOW note -3 from the plain run's same position. The plain host ran N steps only, so run a plain reference of 2N steps.
    Host P(opts(THUNDER_LIVE_F_DUMP_STEPS, 128)); std::vector<std::string> p2; int64_t fp = 0; drive(P, electroT, po, 2 * N, none, p2, fp, "plain 2N");
    const std::vector<NoteKey> ref = notesOf(p2, (size_t)N, (size_t)(2 * N)); bool ex; const int d = diffCount(ref, n4, -3, &ex);
    CHECK(moved4 && d > 0 && ex, "after a song_publish the successor Seq keeps -3: %d notes moved, exactly: %d (%zu / %zu notes)", d, ex, ref.size(), n4.size()); }
  CHECK(d5 > 0 && ex5, "play then lxp(2) in the same quantum: the play's first notes are transposed: %d moved, exactly: %d", d5, ex5);
  const thunder_live_stats s = stats(H.h); CHECK(s.cmds_no_seq == 0, "lxp with no sequencer is kept, never counted as dropped (%u)", s.cmds_no_seq);
  std::printf("  host state: +7 set before the song, kept over STOP / PLAY; -3 sent while stopped; kept by a song_publish's successor; play + lxp in one quantum: %s\n", g_fail ? "FAILED" : "all as the page");
}

int main() {
  const std::string root = THUNDER_ROOT;
  const std::string electroT = electro(); if (electroT.empty()) { std::printf("FAIL: cannot read ELECTRO\n"); return 1; }
  const std::string cmdsT = withCommands(electroT);
  { // 1. the API
    CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_LXP) != 0, "THUNDER_LIVE_CAP_LXP is set");
    CHECK(thunder_live_lxp(nullptr, 0) == THUNDER_LIVE_E_ARG, "NULL handle");
    Host H(opts()); if (!H.h) return 1;
    CHECK(H->lxp(128) == THUNDER_LIVE_E_ARG && H->lxp(-129) == THUNDER_LIVE_E_ARG && H->lxp(1 << 30) == THUNDER_LIVE_E_ARG, "beyond -128 .. 127: E_ARG");
    CHECK(H->lxp(127) == 0 && H->lxp(-128) == 0 && H->lxp(0) == 0, "the bounds themselves, with no song published");
  }
  int good = 0; const char* ids[] = {"electro-live-lxp", "electro-live-lxp0", "electro-cmds-live-lxp-scale"};
  for (const char* id : ids) good += goldenCase(root, id, electroT, cmdsT) ? 1 : 0;
  hostState(electroT);
  std::printf("live_lxp: %d of 3 goldens equal; %d checks, %d failed\n", good, g_checks, g_fail);
  return g_fail ? 1 : 0;
}
