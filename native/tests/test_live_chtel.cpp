// n1/chains-readouts (ctest `live_chtel`, docs/port/CHAINS-TELEMETRY.md): thunder_live_chains_tel / chains_tel_poll, the chains screen's live read-outs.
//  (1) the call: E_STATE without F_CHAINS, E_ARG (on, track, rate, a poll with a wrong size), a re-sent identical request is a no-op, the cap bit 29.
//  (2) the values against a known patch (chtel_common.h): the modulated Utility gain (-10 dB + 0.1 x 84 = -1.6 dB), the Meter's and the Limiter's displays, the jack peaks, the bypassed module.
//  (3) off: no frame before the call, none after chains_tel(0); nothing is handed out for an earlier watching; the audio is bit-equal watched or not.
//  (4) the merge over two nodes (track -1) against one node (track 0 / 1), a track with no node (5) gives nothing, the rate.
//  (5) n1/chains-show: every other module type with a show() (chtelShowSong): each display's length and values against the worklet's show(), and the audio bit-equal watched or not.
//      n1/chains-scope: the Scope pictures of that patch (a sweeping one: a new picture each frame; a frozen one: at the first frame, then every 16).
//  (6) n1/chains-scope: the native Scope driven directly with scope-dump.mjs's signal and scenario: every picture value, the sweep number, B patched and the Time against the worklet's show().
#include <cstddef>
#include <cstdlib>

#include "chtel_common.h"
using namespace lt;

static_assert(sizeof(thunder_live_chtel_mod) == 44 && sizeof(thunder_live_chtel_par) == 40 && sizeof(thunder_live_chtel_show) == 44 && sizeof(thunder_live_chtel_jack) == 24, "the frame's entries (live.h section 11)");
static_assert(offsetof(thunder_live_chtel_frame, mods) == 48, "the frame's header is 48 bytes");
static_assert(THUNDER_LIVE_CAP_CHAINS_TEL == (1u << 29), "bit 29");
static_assert(sizeof(thunder_live_chtel_scope) == 2064 && offsetof(thunder_live_chtel_frame, n_scopes) == 60208 && offsetof(thunder_live_chtel_frame, scopes) == 60216 && sizeof(thunder_live_chtel_frame) == 76728, "n1/chains-scope: the pictures after the jacks (the frame grew: live.h)");

#include "chains/chains.h"
#include "golden/scope_golden.inc"   // node native/tools/scope-dump.mjs: the worklet's Scope show() for the scenario of section (6)

namespace {
constexpr uint32_t CF = THUNDER_LIVE_F_CHAINS | THUNDER_LIVE_F_METERS | THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER;
typedef std::unique_ptr<thunder_live_chtel_frame> FramePtr;
FramePtr newFrame() { FramePtr f(new thunder_live_chtel_frame()); std::memset(f.get(), 0, sizeof *f); f->size = (uint32_t)sizeof *f; return f; }
int findMod(const thunder_live_chtel_frame& f, const char* id) { for (int i = 0; i < f.n_mods; i++) if (!std::strcmp(f.mods[i].id, id)) return i; return -1; }
const thunder_live_chtel_par* findPar(const thunder_live_chtel_frame& f, const char* id, const char* name) { const int m = findMod(f, id); if (m < 0) return nullptr; for (int i = 0; i < f.n_pars; i++) if (f.pars[i].mod == m && !std::strcmp(f.pars[i].name, name)) return &f.pars[i]; return nullptr; }
const thunder_live_chtel_show* findShow(const thunder_live_chtel_frame& f, const char* id) { const int m = findMod(f, id); if (m < 0) return nullptr; for (int i = 0; i < f.n_shows; i++) if (f.shows[i].mod == m) return &f.shows[i]; return nullptr; }
const thunder_live_chtel_jack* findJack(const thunder_live_chtel_frame& f, const char* id, int dir, const char* port) { const int m = findMod(f, id); if (m < 0) return nullptr; for (int i = 0; i < f.n_jacks; i++) if (f.jacks[i].mod == m && f.jacks[i].dir == dir && !std::strcmp(f.jacks[i].port, port)) return &f.jacks[i]; return nullptr; }
bool byp(const thunder_live_chtel_frame& f, const char* id) { const int m = findMod(f, id); return m >= 0 && (f.mods[m].flags & 1u); }
size_t ndiff(const std::vector<float>& a, const std::vector<float>& b) { if (a.size() != b.size()) return a.size() + b.size() + 1; size_t bad = 0; for (size_t i = 0; i < a.size(); i++) if (std::memcmp(&a[i], &b[i], 4) != 0) bad++; return bad; }

struct Run { std::vector<float> l, r; std::vector<thunder_live_chtel_frame> frames; int polled = 0; std::vector<uint32_t> seqs; ChTap tap; };
// quanta; watch: -2 never ask, else the track for chains_tel(1, track, hz); offAt: quantum at which chains_tel(0) is sent (-1: never)
bool go(Run& o, int quanta, int watch, double hz = 0, int offAt = -1, bool keepFrames = false, const std::string& song = chtelSong()) {
  Host H(opts(CF, 4096)); if (!H.h) { CHECK(false, "create"); return false; }
  CHECK(H.song(song) == 0, "song");
  H->setTestTap(chTapFn, &o.tap);
  CHECK(H->play(playOpts(THUNDER_LIVE_NOW)) == 0, "play");
  int64_t fr = 0; int done = 0; FramePtr f = newFrame();
  if (watch != -2) CHECK(H->chainsTel(1, watch, hz) == 0, "chains_tel on");
  while (done < quanta) {
    int step = std::min(8, quanta - done); if (offAt >= 0 && done < offAt) step = std::min(step, offAt - done);
    H.run(o.l, o.r, 128 * step, 128, fr); done += step;
    for (;;) { const int rc = H->chainsTelPoll(f.get()); if (rc != 1) { CHECK(rc == 0, "poll rc %d", rc); break; } o.polled++; o.seqs.push_back(f->seq); if (keepFrames) o.frames.push_back(*f); else if (o.frames.empty()) o.frames.push_back(*f); else o.frames.back() = *f; f->size = (uint32_t)sizeof *f; }
    if (offAt >= 0 && done == offAt) CHECK(H->chainsTel(0, -1, 0) == 0, "chains_tel off");
  }
  CHECK(stats(H.h).chains_failed_blocks == 0 && stats(H.h).chains_nodes == 2, "two nodes, no failed block");
  H->setTestTap(nullptr, nullptr);
  return true;
}
}  // namespace

int main() {
  {   // ---- (1) the call ----
    CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_CHAINS_TEL) != 0, "the cap is set");
    Host N(opts(THUNDER_LIVE_F_METERS, 4096)); FramePtr f = newFrame();
    CHECK(N->chainsTel(1, -1, 0) == THUNDER_LIVE_E_STATE, "no F_CHAINS: E_STATE");
    CHECK(N->chainsTelPoll(f.get()) == THUNDER_LIVE_E_STATE, "poll without F_CHAINS: E_STATE");
    Host H(opts(CF, 4096)); if (!H.h) return 1;
    CHECK(H->chainsTel(2, -1, 0) == THUNDER_LIVE_E_ARG && H->chainsTel(-1, -1, 0) == THUNDER_LIVE_E_ARG, "on must be 0 or 1");
    CHECK(H->chainsTel(1, 32, 0) == THUNDER_LIVE_E_ARG && H->chainsTel(1, -2, 0) == THUNDER_LIVE_E_ARG, "track outside -1 .. 31: E_ARG");
    CHECK(H->chainsTel(1, -1, 31) == THUNDER_LIVE_E_ARG && H->chainsTel(1, -1, -1) == THUNDER_LIVE_E_ARG && H->chainsTel(1, -1, NAN) == THUNDER_LIVE_E_ARG, "rate above 30, negative, NaN: E_ARG");
    CHECK(H->chainsTel(1, -1, 30) == 0 && H->chainsTel(1, -1, 30) == 0 && H->chainsTel(1, 31, 0.2) == 0, "rate 30 is the top, an identical re-send is fine, a rate under 1 is taken as 1");
    CHECK(H->chainsTel(0, -1, 0) == 0 && H->chainsTel(0, -1, 0) == 0, "off, and off again");
    CHECK(H->chainsTelPoll(nullptr) == THUNDER_LIVE_E_ARG, "a NULL frame: E_ARG");
    f->size = 4; CHECK(H->chainsTelPoll(f.get()) == THUNDER_LIVE_E_ARG, "a frame whose size is not ours: E_ARG");
    f->size = (uint32_t)sizeof *f; CHECK(H->chainsTelPoll(f.get()) == 0, "nothing yet");
  }
  Run base; go(base, 400, -2);   // nothing asked for: the reference audio, and no frame
  CHECK(base.polled == 0, "nothing asked for: no frame");
  {   // ---- (2) the values, every node ----
    Run R; go(R, 400, -1, 16);
    CHECK(R.polled >= 8, "frames arrive (%d)", R.polled);
    const thunder_live_chtel_frame& F = R.frames.back();
    CHECK(F.size == sizeof F && F.track == -1 && F.nodes == 2 && F.mismatch == 0 && F.dropped == 0 && F.sr == 48000, "header: size %u track %d nodes %d mismatch %u dropped %u sr %g", F.size, F.track, F.nodes, F.mismatch, F.dropped, F.sr);
    CHECK(F.n_mods == 14 && findMod(F, "i1") == 0 && findMod(F, "o2") == 13, "the module table is the patch's, in order (%d modules)", F.n_mods);
    const thunder_live_chtel_par* g1 = findPar(F, "u1", "gain"); const thunder_live_chtel_par* g2 = findPar(F, "u2", "gain");
    CHECK(g1 && std::fabs(g1->v + 1.6) < 1e-6, "u1 gain = -10 + 0.1 x 84 = -1.6 (%g)", g1 ? g1->v : 99.0);
    CHECK(g2 && std::fabs(g2->v + 1.6) < 1e-6, "u2 gain: from the node that runs it (track 2), -1.6 (%g)", g2 ? g2->v : 99.0);
    CHECK(F.n_pars == 2 && !findPar(F, "u1", "pan") && !findPar(F, "b1", "gain"), "only the modulated parameters are reported (%d)", F.n_pars);
    const thunder_live_chtel_show* m1 = findShow(F, "m1"); const thunder_live_chtel_show* l1 = findShow(F, "l1"); const thunder_live_chtel_show* m2 = findShow(F, "m2");
    // Meter: [VU L, VU R, peak L, peak R] in dB. The pulse is 0.8 (L) / 0.3 (R) on track 0's input, through -1.6 dB: -3.54 and -12.06 dB. Track 1 (the second node) hears half of it: -9.56 / -18.08
    CHECK(m1 && m1->n == 4, "m1 shows 4 values");
    if (m1) { CHECK(std::fabs(m1->v[2] - (20 * std::log10(0.8) - 1.6)) < 0.05 && std::fabs(m1->v[3] - (20 * std::log10(0.3) - 1.6)) < 0.05, "m1 peaks %g %g", m1->v[2], m1->v[3]); CHECK(m1->v[0] < m1->v[2] && m1->v[0] > -80 && m1->v[1] < m1->v[3], "VU under the peak: %g %g", m1->v[0], m1->v[1]); }
    CHECK(m2 && m2->n == 4 && std::fabs(m2->v[2] - (20 * std::log10(0.4) - 1.6)) < 0.05, "m2 (node of track 2) peak L %g", m2 ? m2->v[2] : 99.0);
    // Limiter: [gain reduction dB, level in dB, peak out dB]: below its ceiling, so 0 dB of reduction
    CHECK(l1 && l1->n == 3 && std::fabs(l1->v[0]) < 1e-6 && std::fabs(l1->v[1] - (20 * std::log10(0.8) - 1.6)) < 0.05 && std::fabs(l1->v[2] - (20 * std::log10(0.8) - 1.6)) < 0.1, "l1: %g %g %g", l1 ? l1->v[0] : 99.0, l1 ? l1->v[1] : 99.0, l1 ? l1->v[2] : 99.0);
    CHECK(!findShow(F, "u1") && !findShow(F, "i1") && F.n_shows == 4, "only the modules with a display (%d)", F.n_shows);
    CHECK(byp(F, "b1") && byp(F, "b2") && !byp(F, "u1") && !byp(F, "m1"), "the bypassed modules (b1, b2) and no other");
    const thunder_live_chtel_jack* a = findJack(F, "i1", 0, "out"); const thunder_live_chtel_jack* b = findJack(F, "i1", 0, "outR");
    CHECK(a && b && std::fabs(a->peak - 0.8f) < 0.002f && std::fabs(b->peak - 0.3f) < 0.002f, "i1's out jacks 0.8 / 0.3 (%g %g)", a ? a->peak : -1.f, b ? b->peak : -1.f);
    const thunder_live_chtel_jack* u = findJack(F, "u1", 0, "out"); const thunder_live_chtel_jack* um = findJack(F, "m1", 1, "in"); const thunder_live_chtel_jack* ci = findJack(F, "c1", 0, "out");
    CHECK(u && std::fabs(u->peak - 0.8 * std::pow(10, -1.6 / 20)) < 0.01, "u1's out jack (%g)", u ? u->peak : -1.f);
    CHECK(um && std::fabs(um->peak - 0.8 * std::pow(10, -1.6 / 20)) < 0.01, "m1's patched in jack (%g)", um ? um->peak : -1.f);
    CHECK(ci && std::fabs(ci->peak - 0.1f) < 0.002f, "the Const's out jack is 0.1 (%g)", ci ? ci->peak : -1.f);
    const thunder_live_chtel_jack* o2 = findJack(F, "i2", 0, "out");
    CHECK(o2 && std::fabs(o2->peak - 0.4f) < 0.002f, "i2 (track 2's Track In) 0.4 (%g)", o2 ? o2->peak : -1.f);
    CHECK(!findJack(F, "i1", 1, "in") && !findJack(F, "u1", 0, "outX"), "no reading for an in jack nothing is patched to");
    for (int i = 0; i < F.n_jacks; i++) CHECK(F.jacks[i].peak > 1e-4f && F.jacks[i].peak <= 4.f, "jack %d in (1e-4, 4]", i);
    // the audio is what it is without watching
    CHECK(ndiff(R.l, base.l) == 0 && ndiff(R.r, base.r) == 0, "the audio is bit-equal watched or not (%zu / %zu samples differ)", ndiff(R.l, base.l), ndiff(R.r, base.r));
    for (size_t i = 1; i < R.seqs.size(); i++) CHECK(R.seqs[i] > R.seqs[i - 1], "seq grows");
  }
  {   // ---- (4) one node, no node, the rate; (3) off ----
    Run A; go(A, 400, 0, 16); const thunder_live_chtel_frame& F = A.frames.back();
    CHECK(A.polled > 0 && F.track == 0 && F.nodes == 1, "track 0 alone: one node");
    CHECK(findPar(F, "u1", "gain") && !findPar(F, "u2", "gain") && findShow(F, "m1") && !findShow(F, "m2"), "only track 1's chain (the run list of that node) reports");
    CHECK(!findJack(F, "i2", 0, "out"), "no jack of the other chain");
    Run B; go(B, 400, 1, 16); CHECK(B.polled > 0 && B.frames.back().nodes == 1 && findShow(B.frames.back(), "m2") && !findShow(B.frames.back(), "m1"), "track 1 alone");
    Run N; go(N, 400, 5, 16); CHECK(N.polled == 0, "a track with no node: no frame (%d)", N.polled);
    Run Hz; go(Hz, 3000, -1, 30); Run Lo; go(Lo, 3000, -1, 4);
    CHECK(Hz.polled >= 28 * 8 && Hz.polled <= 31 * 8, "30 a second over 8 s of audio (%d frames)", Hz.polled);
    CHECK(Lo.polled >= 3 * 8 && Lo.polled <= 5 * 8, "4 a second (%d frames)", Lo.polled);
    Run O; go(O, 600, -1, 16, 200); int after = 0; for (uint32_t s : O.seqs) (void)s; after = O.polled;
    CHECK(after > 0 && after < 10, "off at quantum 200 (about 1.3 s: %d frames, none after)", after);
  }

  {   // ---- (5) n1/chains-show: the other displays, each the worklet's show() shape ----
    const std::string song = chtelShowSong();
    Run S0; go(S0, 400, -2, 0, -1, false, song);
    Run S; go(S, 400, -1, 16, -1, true, song);
    CHECK(S.polled >= 8, "show patch: frames arrive (%d)", S.polled);
    CHECK(ndiff(S.l, S0.l) == 0 && ndiff(S.r, S0.r) == 0, "show patch: the audio is bit-equal watched or not (%zu / %zu samples differ)", ndiff(S.l, S0.l), ndiff(S.r, S0.r));
    const thunder_live_chtel_frame& F = S.frames.back();
    CHECK(F.dropped == 0 && F.mismatch == 0 && F.n_mods == 20, "show patch: header (dropped %u, %d modules)", F.dropped, F.n_mods);
    auto sh = [&](const char* id, int n) -> const thunder_live_chtel_show* { const thunder_live_chtel_show* e = findShow(F, id); CHECK(e && e->n == n, "%s shows %d values (%d)", id, n, e ? (int)e->n : -1); for (int k = 0; e && k < e->n; k++) CHECK(std::isfinite(e->v[k]), "%s value %d finite", id, k); return e && e->n == n ? e : nullptr; };
    const double pk1 = 0.8 * 0.8;   // the pulse (0.8) at the Mixer's default level 0.8
    // Mixer / Stereo mixer / Sidechain Out: OUT METER [peak dB]
    if (const auto* e = sh("x1", 1)) CHECK(std::fabs(e->v[0] - 20 * std::log10(pk1)) < 0.05, "x1 (mixer) peak %g dB, %g expected", e->v[0], 20 * std::log10(pk1));
    if (const auto* e = sh("s1", 1)) CHECK(std::fabs(e->v[0] - 20 * std::log10(pk1 * 0.8)) < 0.05, "s1 (smixer) louder side's peak %g dB", e->v[0]);
    if (const auto* e = sh("so1", 1)) CHECK(std::fabs(e->v[0] - 20 * std::log10((0.8 + 0.3) / 2)) < 0.05, "so1 (scout) peak %g dB", e->v[0]);
    if (const auto* e = sh("x2", 1)) CHECK(e->v[0] > -40 && e->v[0] < 20, "x2 (mixer) peak %g dB", e->v[0]);
    // Sidechain In: [peak dB of its Source, the envelope's highest 0..1]
    if (const auto* e = sh("n1", 2)) CHECK(e->v[0] > -30 && e->v[0] < 1 && e->v[1] > 0 && e->v[1] <= 1, "n1 (scin) %g dB, env %g", e->v[0], e->v[1]);
    // Sidechain Comp: [linDb(lowest gain) <= 0, linDb(highest envelope), linDb(peak out)]
    const auto* k1 = sh("k1", 3); if (k1) CHECK(k1->v[0] <= 0 && k1->v[1] > -40 && k1->v[2] > -40, "k1 (sccomp) %g %g %g", k1->v[0], k1->v[1], k1->v[2]);
    // comp (Pressure), transient, ott: withLevels [0, peak in dB, peak out dB]; each one's peak in is the one before's peak out (same samples, same frame)
    const auto* p1 = sh("p1", 3); const auto* t1 = sh("t1", 3); const auto* q1 = sh("q1", 3);
    if (p1 && k1) CHECK(p1->v[0] == 0 && std::fabs(p1->v[1] - k1->v[2]) < 1e-4, "p1 (comp) [0, in %g = k1's out %g, out %g]", p1->v[1], k1->v[2], p1->v[2]);
    if (t1 && p1) CHECK(t1->v[0] == 0 && t1->v[1] == p1->v[2], "t1 (transient) in %g = p1's out %g", t1->v[1], p1->v[2]);
    if (q1 && t1) CHECK(q1->v[0] == 0 && q1->v[1] == t1->v[2] && q1->v[2] > -180, "q1 (ott) in %g = t1's out %g, out %g", q1->v[1], t1->v[2], q1->v[2]);
    // Morph: [frame size, freeze]
    if (const auto* e = sh("v1", 2)) CHECK(e->v[0] == 1024 && e->v[1] == 0, "v1 (morph) [%g, %g]", e->v[0], e->v[1]);
    // Expression: [err, pos]: 0 0 for a text that compiles, an error code and its place for one that does not
    if (const auto* e = sh("e1", 2)) CHECK(e->v[0] == 0 && e->v[1] == 0, "e1 (expr) [%g, %g]", e->v[0], e->v[1]);
    if (const auto* e = sh("e2", 2)) CHECK(e->v[0] > 0 && e->v[1] > 0, "e2 (expr, bad text) [%g, %g]", e->v[0], e->v[1]);
    // Life: [x, gen, 8 rows]; Blip drum: 8 values 0..1, a voice its gates hit lights up
    if (const auto* e = sh("f1", 10)) { CHECK(e->v[0] >= -1 && e->v[0] <= 15 && e->v[1] >= 0 && e->v[1] <= 8, "f1 (life) x %g gen %g", e->v[0], e->v[1]); for (int y = 0; y < 8; y++) CHECK(e->v[2 + y] >= 0 && e->v[2 + y] <= 65535 && e->v[2 + y] == std::floor(e->v[2 + y]), "f1 row %d = %g", y, e->v[2 + y]); }
    if (sh("b1", 8)) { float most = 0; bool rng = true; for (const auto& fr : S.frames) { const thunder_live_chtel_show* e = findShow(fr, "b1"); for (int k = 0; e && k < e->n; k++) { if (e->v[k] > most) most = e->v[k]; if (e->v[k] < 0 || e->v[k] > 1) rng = false; } } CHECK(rng && most > 0.05f, "b1 (blipdrum) values in 0..1, a hit shows (%g)", most); }
    { bool glider = false; for (const auto& fr : S.frames) { const thunder_live_chtel_show* e = findShow(fr, "f1"); if (e && e->n == 10 && e->v[1] == 0 && e->v[4] == 2 && e->v[5] == 4 && e->v[6] == 7) glider = true; } CHECK(glider, "f1: generation 0 is the drawn glider (rows 2, 4, 7)"); }
    CHECK(F.n_shows == 14, "14 displays: every module of the patch with a show() (%d)", F.n_shows);    // n1/chains-scope: the pictures
    auto pic = [&](const thunder_live_chtel_frame& fr, const char* id) -> const thunder_live_chtel_scope* { const int m = findMod(fr, id); for (int i = 0; m >= 0 && i < fr.n_scopes; i++) if (fr.scopes[i].mod == m) return &fr.scopes[i]; return nullptr; };
    int n1 = 0, n2 = 0; uint32_t last = 0; bool rising = true, shape = true, moving = false, frozenOk = true;
    for (const auto& fr : S.frames) {
      CHECK(fr.n_scopes <= 2, "at most the two Scopes (%d)", fr.n_scopes);
      if (const auto* e = pic(fr, "sc1")) {
        if (n1 && e->seq <= last) rising = false;
        last = e->seq; n1++;
        if (e->has_b != 1 || (e->seq > 0 && e->shown != 0.02) || (e->seq == 0 && e->shown != 0)) shape = false;   // (seq 0: no sweep yet, the empty picture taken at Time 0, as the worklet)
        for (int k = 0; k < 512; k++) { if (!std::isfinite(e->v[k]) || std::fabs(e->v[k]) > 2) shape = false; if (std::fabs(e->v[k]) > 0.05f) moving = true; }
        for (int c = 0; c < 128; c++) if (e->v[c * 4] > e->v[c * 4 + 1] || e->v[c * 4 + 2] > e->v[c * 4 + 3]) shape = false;   // low <= high in every column
      }
      if (const auto* e = pic(fr, "sc2")) { n2++; if (e->seq != 0 || e->has_b != 0 || (fr.seq - 1) % 16 != 0) frozenOk = false; for (int k = 0; k < 512; k++) if (e->v[k] != 0) frozenOk = false; }
    }
    const int nf = (int)S.frames.size();
    CHECK(n1 == nf && rising, "sc1 (Free, 20 ms): a new picture in every frame (%d of %d), the sweep number rising", n1, nf);
    CHECK(shape && moving, "sc1: B patched, Time 0.02, finite values, low <= high, the signal shows");
    CHECK(frozenOk && n2 == (nf + 15) / 16, "sc2 (frozen from the start): the empty picture at frame 1 and every 16 frames (%d of %d frames)", n2, nf);
  }
  {   // ---- (6) n1/chains-scope: the Scope against the worklet's show() (scope-dump.mjs; keep SCENARIO / SIZES / the signal in step with it) ----
    const modfx::Def* d = chains::cdef("scope"); CHECK(d != nullptr, "the scope def");
    modfx::SeedCounter seeds; std::unique_ptr<modfx::Module> M = d ? d->make(48000, seeds) : nullptr;
    if (M) {
      static const double SC[][6] = {{0, .02, 1, 0, 0, 1}, {200, .005, 0, 0, 0, 1}, {320, .01, 2, 0, 0, 0}, {450, .01, 2, 0, 1, 0}, {520, .001, 1, 2, 0, 1}, {600, .3, 0, 0, 0, 1}, {640, .02, 0, 0, 0, 1}, {700, .5, 1, .25, 0, 1}};
      static const int SIZES[] = {128, 128, 64, 128, 37, 128, 1, 91};
      static float A[128], B[128], T[128], Z[128]; double P[5]; long long g = 0; int ck = 0, bad = 0, worst = 0;
      for (int b = 0; b < 900; b++) {
        const double* sc = SC[0]; for (const auto& s : SC) if (b >= s[0]) sc = s;
        const int n = SIZES[b % 8];
        std::memset(A, 0, sizeof A); std::memset(B, 0, sizeof B); std::memset(T, 0, sizeof T);
        for (int i = 0; i < n; i++) { const long long x = g + i; A[i] = (float)((double)(x % 97) / 48.5 - 1); B[i] = sc[5] != 0 ? (float)((double)((x % 61) - 30) / 40) : 0.f; T[i] = (x % 1000) < 10 ? 1.f : 0.f; }
        g += n;
        P[0] = sc[1]; P[1] = sc[2]; P[2] = sc[3]; P[3] = sc[4]; P[4] = 1;
        modfx::IO io; io.in[0] = A; io.in[1] = sc[5] != 0 ? B : Z; io.in[2] = T; io.linked[0] = true; io.linked[1] = sc[5] != 0; io.linked[2] = true; io.p = P;
        modfx::Ctx c; c.sr = 48000; c.block = n; M->run(io, c);
        if (ck < 10 && b == kScopeChecks[ck]) {
          uint32_t seq = 0; int hb = 0; double shown = 0; const float* v = M->picture(&seq, &hb, &shown);
          CHECK(v != nullptr, "a picture");
          if (!v) break;
          CHECK(seq == kScopeHead[ck][0] && hb == kScopeHead[ck][1] && shown == kScopeHead[ck][2], "block %d: seq %u hasB %d shown %g, the worklet's %g %g %g", b, seq, hb, shown, kScopeHead[ck][0], kScopeHead[ck][1], kScopeHead[ck][2]);
          for (int k = 0; k < 512; k++) {
            const double vv = v[k]; long long q = 0;
            if (vv == vv && vv > -1e6 && vv < 1e6) { const double x = vv * 1000; double r = std::floor(x); if (x - r >= 0.5) r += 1; q = (long long)r; }
            if (q != kScopePic[ck][k]) { if (!bad) std::printf("  first difference: block %d value %d: %lld, the worklet's %d\n", b, k, q, kScopePic[ck][k]); bad++; const int dd = (int)std::llabs(q - kScopePic[ck][k]); if (dd > worst) worst = dd; }
          }
          ck++;
        }
      }
      CHECK(ck == 10 && bad == 0, "the Scope's pictures at %d checkpoints equal the worklet's show() value for value (%d differ, worst %d thousandths)", ck, bad, worst);
      uint32_t s0; int h0; double t0; float tmp[1];
      CHECK(M->show(tmp, 1) == 0 && M->picture(&s0, &h0, &t0) != nullptr, "the Scope has no display entry, only a picture");
    }
  }
  std::printf("live_chtel: %d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
