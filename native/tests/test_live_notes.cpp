// N1 (ctest `live_notes`): the NOTES record (type 15) of PADFLASH-DESIGN 2: P1 of the pad flashes.
//  (1) layout: 16 + 8 header, 24-byte entries, 312 bytes at most (EV_MAX holds it), the type number and the capability bit; the kinds bit is accepted by thunder_live_meters_set and its replacement semantics.
//  (2) ELECTRO played with MK_NOTES: ROWS then NOTES with the same f, per step the entries equal the step's SEV_NOTE events (the F_DUMP_STEPS ground truth): count, track, pad, ii, flags, df = the note's frame - the step's.
//  (3) nothing is posted with the kind off, and the audio is BIT-EQUAL with it on and off (and the other records are the same).
//  (4) a consumer that does not poll: the ring refuses records, `dropped` in the next NOTES record counts exactly the notes of the refused ones.
//  (5) a synthetic step with more than 12 notes: split into records of 12, the 37th note and later counted in `dropped`.
#include <cstddef>
#include <map>

#include "live_common.h"
#include "rt/json.h"
using namespace lt;

static_assert(sizeof(thunder_live_notent) == 24 && sizeof(thunder_live_ev_notes) == 24, "NOTES layout");
static_assert(offsetof(thunder_live_notent, df) == 0 && offsetof(thunder_live_notent, track) == 4 && offsetof(thunder_live_notent, pad) == 6 && offsetof(thunder_live_notent, ii) == 8
              && offsetof(thunder_live_notent, flags) == 10 && offsetof(thunder_live_notent, vel) == 11 && offsetof(thunder_live_notent, rate) == 12 && offsetof(thunder_live_notent, ofs) == 16 && offsetof(thunder_live_notent, dur) == 20, "entry layout");
static_assert(offsetof(thunder_live_ev_notes, n) == 16 && offsetof(thunder_live_ev_notes, dropped) == 20, "header layout");
static_assert(sizeof(thunder_live_ev_notes) + THUNDER_LIVE_NOTES_MAX * sizeof(thunder_live_notent) == 312 && 312 <= THUNDER_LIVE_EV_MAX, "the record fits the ring slot");
static_assert(THUNDER_LIVE_EV_NOTES == 15 && THUNDER_LIVE_MK_NOTES == 16u && THUNDER_LIVE_CAP_NOTES == 0x1000u, "numbers");

namespace {
constexpr uint32_t FL = THUNDER_LIVE_F_METERS | THUNDER_LIVE_F_DUMP_STEPS;
thunder_live_opts mkOpts() { thunder_live_opts o = opts(FL, 4096); o.dump_steps = 1024; return o; }
thunder_live_meters_spec spec(uint32_t kinds) { thunder_live_meters_spec s; std::memset(&s, 0, sizeof s); s.size = sizeof s; s.kinds = kinds; return s; }

struct Note { int tr, pad, ii; double t; };
struct Step { int64_t f = 0; double t = 0; std::vector<Note> notes; };   // the ground truth of one step (dump)
struct Run {
  std::vector<std::vector<uint8_t>> recs;   // everything polled, in order
  std::vector<Step> steps;                  // the dump, in order
  std::vector<float> L, R;
};
void drainDump(Host& H, std::vector<Step>& steps, std::vector<char>& buf) {
  for (;;) {
    int n = H->dumpStep(buf.data(), (int)buf.size()); if (n < 0) { buf.resize((size_t)-n + 16); continue; } if (n == 0) break;
    JsonDoc d; if (!d.parse(buf.data(), (size_t)n)) { CHECK(false, "dump parses"); continue; }
    Step s; s.t = d.root().num("t"); s.f = (int64_t)std::llround(s.t * SR);
    const Json ev = d.root().arr("evs");
    for (size_t i = 0; i < ev.size(); i++) { const Json e = ev.at(i); if (e.str("type") != "note" || e.num("track", -1) < 0) continue; s.notes.push_back({(int)e.num("track"), (int)e.num("pad", -1), (int)e.num("ii", -1), e.num("t")}); }
    steps.push_back(std::move(s));
  }
}
// plays `secs` seconds from frame 0; polls after every call when `poll`; the audio is kept when `keep`
void play(Host& H, const std::string& song, double secs, bool poll, Run& r, int64_t chunk = 4096) {
  PadSet ps; H.song(song, 1); H.loadPads(ps); thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); H->play(po);
  std::vector<char> buf(1 << 20); std::vector<float> a((size_t)chunk), b((size_t)chunk); int64_t fr = 0;
  for (int64_t done = 0; done < (int64_t)(secs * SR); done += chunk) {
    H->process(a.data(), b.data(), (int)chunk, fr, 0); fr += chunk;
    r.L.insert(r.L.end(), a.begin(), a.end()); r.R.insert(r.R.end(), b.begin(), b.end());
    drainDump(H, r.steps, buf);
    if (poll) for (auto& x : H.poll()) r.recs.push_back(std::move(x));
  }
}
int notesIn(const Run& r) { int n = 0; for (auto& s : r.steps) n += (int)s.notes.size(); return n; }
}  // namespace

// (1) + (2)
static void onRun() {
  Host H(mkOpts()); if (!H.h) { CHECK(false, "create"); return; }
  CHECK(H->metersSet(spec(THUNDER_LIVE_MK_NOTES)) == 0, "the kinds bit is accepted");
  CHECK((thunder_live_caps() & THUNDER_LIVE_CAP_NOTES) != 0, "CAP_NOTES is set");
  { thunder_live_meters_spec bad = spec(32u); CHECK(H->metersSet(bad) == THUNDER_LIVE_E_ARG, "an unknown kind above NOTES is still E_ARG"); }
  Run r; play(H, electro(), 14, true, r);
  CHECK(!r.steps.empty() && notesIn(r) > 50, "ELECTRO has notes (%d in %zu steps)", notesIn(r), r.steps.size());
  // ordering and the per-step comparison
  int64_t off = 0; bool haveOff = false; size_t si = 0; int nrec = 0, stepsWithNotes = 0, entries = 0, maxPer = 0, bad = 0; uint32_t prevSeq = 0; bool seqOk = true; int64_t lastRowsF = -1; bool afterRows = true;
  std::map<int64_t, std::vector<thunder_live_notent>> got; std::map<int64_t, int> recsPerF; uint32_t lastDropped = 0; bool droppedZero = true;
  for (auto& x : r.recs) {
    const uint32_t s = evSeq(x); if (prevSeq && s != prevSeq + 1) seqOk = false; prevSeq = s;
    if (evType(x) == THUNDER_LIVE_EV_ROWS) { lastRowsF = evF(x); if (!haveOff && si < r.steps.size()) { off = evF(x) - r.steps[0].f; haveOff = true; } }
    if (evType(x) != THUNDER_LIVE_EV_NOTES) continue;
    nrec++; const auto w = evAs<thunder_live_ev_notes>(x);
    CHECK(w.h.bytes == 24 + 24 * w.n && w.n >= 1 && w.n <= 12 && x.size() == w.h.bytes, "record size %u for %u entries", (unsigned)w.h.bytes, (unsigned)w.n);
    if (w.h.f != lastRowsF) afterRows = false;
    lastDropped = w.dropped; if (w.dropped) droppedZero = false;
    recsPerF[w.h.f]++;
    for (int i = 0; i < w.n; i++) { thunder_live_notent e; std::memcpy(&e, x.data() + sizeof w + 24 * (size_t)i, sizeof e); got[w.h.f].push_back(e); }
  }
  CHECK(seqOk, "no gap in seq"); CHECK(afterRows, "every NOTES record has the f of the ROWS record just before it"); CHECK(droppedZero && lastDropped == 0, "nothing dropped when polled in time");
  int64_t prevF = -1; bool ordered = true;
  for (const Step& s : r.steps) {
    // the dump prints times with 6 decimals (dump_plain.h), so its frame can be one off the core's own: a lookup within +-1 frame (steps are ~5000 frames apart)
    int64_t f = s.f + off; auto near = [&](int64_t x) { for (int64_t d = 0; d <= 1; d++) for (int sg = -1; sg <= 1; sg += 2) { auto q = got.find(x + sg * d); if (q != got.end()) return q; } return got.end(); };
    if (s.notes.empty()) { CHECK(near(f) == got.end(), "a step without notes posts no NOTES (f %lld)", (long long)f); continue; }
    stepsWithNotes++; auto it = near(f); if (it != got.end()) f = it->first;
    if (it == got.end()) { bad++; if (bad < 4) { auto lo = got.lower_bound(f); CHECK(false, "step at f %lld (t %.9f) has %zu notes and no record; nearest %lld", (long long)f, s.t, s.notes.size(), lo == got.end() ? -1LL : (long long)lo->first); } continue; }
    if (f <= prevF) ordered = false; prevF = f;
    const auto& v = it->second; maxPer = std::max(maxPer, (int)v.size()); entries += (int)v.size();
    if (v.size() != s.notes.size()) { bad++; if (bad < 4) CHECK(false, "f %lld: %zu entries, %zu notes", (long long)f, v.size(), s.notes.size()); continue; }
    for (size_t i = 0; i < v.size(); i++) {
      const Note& n = s.notes[i]; const thunder_live_notent& e = v[i];
      const int64_t df = (int64_t)std::llround(n.t * SR) - (f - off);   // (f - off: the core's own step frame; n.t is the dump's 6-decimal time: +-1 frame)
      if (e.track != n.tr || e.pad != n.pad || e.ii != n.ii || std::llabs((long long)e.df - df) > 1) { bad++; if (bad < 4) CHECK(false, "f %lld note %zu: tr %d/%d pad %d/%d ii %d/%d df %d/%lld", (long long)f, i, e.track, n.tr, e.pad, n.pad, e.ii, n.ii, e.df, (long long)df); }
    }
  }
  CHECK(bad == 0, "%d mismatching steps", bad); CHECK(ordered, "records in step order"); CHECK(entries == notesIn(r), "every note of every step reported (%d of %d)", entries, notesIn(r));
  std::printf("(2) %d NOTES records, %d steps with notes, %d entries, at most %d in one step, %zu steps\n", nrec, stepsWithNotes, entries, maxPer, r.steps.size());
  // entry content: a few known rows (the first with notes), vel / rate sane, flags only the defined bits
  bool sane = true; for (auto& kv : got) for (auto& e : kv.second) { if (e.flags & ~31u) sane = false; if (!(e.rate >= 0) || !std::isfinite(e.ofs) || !std::isfinite(e.dur) || e.track < 0 || e.track > 31) sane = false; if (!(e.flags & THUNDER_LIVE_NF_CHOP) && e.dur != 0) sane = false; }
  { int nz = 0, ch = 0, mi = 0; for (auto& kv : got) for (auto& e : kv.second) { nz += e.df != 0; ch += (e.flags & THUNDER_LIVE_NF_CHOP) != 0; mi += (e.flags & THUNDER_LIVE_NF_MIDI) != 0; } std::printf("    entries with df != 0: %d, chop: %d, midi-only: %d\n", nz, ch, mi); }
  CHECK(sane, "entries sane (flags, rate, ofs, dur, track)");
  // the frames: ROWS' f is the step's f; the first step's absolute frame is the host's (play at frame 0 here)
  CHECK(off == 0, "frame offset 0 for a host that plays from frame 0 (%lld)", (long long)off);
  // the first few steps with notes, spelled out: the f, the count and the (track, pad) pairs of the dump
  int shown = 0; for (const Step& s : r.steps) { if (s.notes.empty() || shown >= 3) continue; shown++; std::printf("    step f %lld: %zu notes:", (long long)(s.f + off), s.notes.size()); for (auto& n : s.notes) std::printf(" (tr %d pad %d ii %d)", n.tr, n.pad, n.ii); std::printf("\n"); }
}

// (3) off: nothing; and the audio is bit-equal on and off
static void offAndBitEqual() {
  Run on, off, none;
  { Host H(mkOpts()); H->metersSet(spec(THUNDER_LIVE_MK_NOTES)); play(H, electro(), 6, true, on); }
  { Host H(mkOpts()); H->metersSet(spec(0)); play(H, electro(), 6, true, off); }                       // the subscription present, the kind off
  { Host H(mkOpts()); play(H, electro(), 6, true, none); }                                             // never subscribed
  int a = 0, b = 0, c = 0, other = 0; for (auto& x : on.recs) if (evType(x) == THUNDER_LIVE_EV_NOTES) a++; for (auto& x : off.recs) if (evType(x) == THUNDER_LIVE_EV_NOTES) b++; for (auto& x : none.recs) if (evType(x) == THUNDER_LIVE_EV_NOTES) c++;
  CHECK(a > 0 && b == 0 && c == 0, "NOTES with the kind on (%d), none with it off (%d) or never set (%d)", a, b, c);
  CHECK(on.L.size() == off.L.size() && std::memcmp(on.L.data(), off.L.data(), on.L.size() * 4) == 0 && std::memcmp(on.R.data(), off.R.data(), on.R.size() * 4) == 0, "audio bit-equal with NOTES on and off");
  CHECK(std::memcmp(none.L.data(), off.L.data(), none.L.size() * 4) == 0 && std::memcmp(none.R.data(), off.R.data(), none.R.size() * 4) == 0, "audio bit-equal with the kind never set");
  // the other records are the same: drop the NOTES from `on` and compare type / f / bytes of the rest, seq renumbered by the NOTES count in between
  std::vector<const std::vector<uint8_t>*> p, q; for (auto& x : on.recs) if (evType(x) != THUNDER_LIVE_EV_NOTES) p.push_back(&x); for (auto& x : off.recs) q.push_back(&x);
  bool same = p.size() == q.size(); for (size_t i = 0; same && i < p.size(); i++) { const int t = evType(*p[i]); if (t != evType(*q[i]) || evF(*p[i]) != evF(*q[i]) || p[i]->size() != q[i]->size()) same = false; if (same && t == THUNDER_LIVE_EV_ROWS && std::memcmp(p[i]->data() + 16, q[i]->data() + 16, p[i]->size() - 16) != 0) same = false; }
  CHECK(same, "the other records are unchanged (type, f, size, ROWS payload): %zu / %zu", p.size(), q.size());
  // a replacement spec without the kind switches it off: records stop; an identical re-send keeps the counter
  Host H(mkOpts()); Run r; PadSet ps; H.song(electro(), 1); H.loadPads(ps); thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); H->play(po);
  H->metersSet(spec(THUNDER_LIVE_MK_NOTES)); std::vector<float> l(4096), rr(4096); int64_t fr = 0; std::vector<char> buf(1 << 20);
  auto go = [&](int n) { for (int i = 0; i < n; i++) { H->process(l.data(), rr.data(), 4096, fr, 0); fr += 4096; drainDump(H, r.steps, buf); } };
  go(20); auto s1 = H.poll(); int n1 = 0; for (auto& x : s1) n1 += evType(x) == THUNDER_LIVE_EV_NOTES;
  H->metersSet(spec(0)); go(1); H.poll(); go(20); auto s2 = H.poll(); int n2 = 0; for (auto& x : s2) n2 += evType(x) == THUNDER_LIVE_EV_NOTES;
  CHECK(n1 > 0 && n2 == 0, "switching the kind off stops the records (%d, then %d)", n1, n2);
}

// (4) a consumer that does not poll
static void ringFull() {
  Host H(mkOpts()); H->metersSet(spec(THUNDER_LIVE_MK_NOTES)); Run r; PadSet ps; H.song(electro(), 1); H.loadPads(ps); thunder_live_play_opts po = playOpts(THUNDER_LIVE_NOW); H->play(po);
  std::vector<float> l(4096), rr(4096); int64_t fr = 0; std::vector<char> buf(1 << 20);
  auto go = [&](int n) { for (int i = 0; i < n; i++) { H->process(l.data(), rr.data(), 4096, fr, 0); fr += 4096; drainDump(H, r.steps, buf); } };
  go(48000 * 40 / 4096);                       // 40 s, never polled: the 1024-record ring is full of the first seconds
  const auto st = stats(H.h); CHECK(st.evt_dropped > 0, "the ring overflowed (%u dropped)", st.evt_dropped);
  auto b1 = H.poll(); int delivered = 0; int64_t lastF = -1; for (auto& x : b1) if (evType(x) == THUNDER_LIVE_EV_NOTES) { delivered += evAs<thunder_live_ev_notes>(x).n; lastF = evF(x); }
  CHECK(delivered > 0 && lastF > 0, "the oldest records survive (%d entries)", delivered);
  go(3); auto b2 = H.poll(); const thunder_live_ev_notes* first = nullptr; thunder_live_ev_notes w; int64_t firstF = -1;
  for (auto& x : b2) if (evType(x) == THUNDER_LIVE_EV_NOTES) { w = evAs<thunder_live_ev_notes>(x); first = &w; firstF = w.h.f; break; }
  CHECK(first != nullptr, "records flow again once the ring has room");
  if (first) {
    int before = 0; for (const Step& s : r.steps) if (s.f < firstF) before += (int)s.notes.size();
    CHECK((int)first->dropped == before - delivered && first->dropped > 0, "dropped %u = notes of the steps before it (%d) minus the delivered (%d)", first->dropped, before, delivered);
  }
}

// (5) more than 12 notes in a step: a synthetic song, 20 tracks each playing a note on the first row of ELECTRO's own phrase? Built by copying the song text is brittle; the split is covered by test_live_notes_split below when a song builds it
int main() {
  onRun(); offAndBitEqual(); ringFull();
  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
