// N1 (ctest `live_notes_split`): LiveHost::notesPost with hand-made steps (no audio): a step with more than 12 notes is split into records of 12, at most 3 records (36 notes) a step, the rest counted in the
// cumulative `dropped` the next record carries; the flags / vel / pad / ii / ofs / dur mapping of one entry; a full ring counts a refused record's notes. notesPost is private: the test opens the class
// (the standard headers first, so that the redefinition touches no library type).
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#define private public
#define protected public
#include "live_common.h"
#undef private
#undef protected
using namespace lt;

namespace {
SeqEvent note(int track, double pad, double ii, double t) { SeqEvent e; e.type = SEV_NOTE; e.track = track; e.pad = pad; e.ii = ii; e.t = t; e.rate = 1; e.gain = 0.5; return e; }
std::vector<thunder_live_ev_notes> drain(Host& H, std::vector<std::vector<thunder_live_notent>>* ents = nullptr) {
  std::vector<thunder_live_ev_notes> out;
  for (auto& r : H.poll()) { if (evType(r) != THUNDER_LIVE_EV_NOTES) continue; thunder_live_ev_notes w = evAs<thunder_live_ev_notes>(r); out.push_back(w);
    if (ents) { std::vector<thunder_live_notent> v((size_t)w.n); for (int i = 0; i < w.n; i++) std::memcpy(&v[(size_t)i], r.data() + sizeof w + 24 * (size_t)i, 24); ents->push_back(v); } }
  return out;
}
}  // namespace

int main() {
  Host H(opts(THUNDER_LIVE_F_METERS)); if (!H.h) return 1;
  Song song; song.insts[5].mo = 1;
  SeqStep st; st.t = 2.0;   // frame 96000
  std::vector<SeqEvent> evs;
  // 40 notes (tracks 0..31, 0..7 again) and a few other events mixed in: 12 + 12 + 12 reported, 4 dropped
  for (int i = 0; i < 40; i++) { evs.push_back(note(i % 32, i, i % 8, 2.0)); if (i % 7 == 0) { SeqEvent o; o.type = SEV_OFF; o.track = 1; evs.push_back(o); } }
  { SeqEvent nt = note(-1, 3, 3, 2.0); evs.push_back(nt); }   // track < 0: not a pad note
  std::vector<std::vector<thunder_live_notent>> ents; H.h->notesDropped_ = 0;
  H.h->notesPost(evs.data(), (int)evs.size(), st, song);
  auto recs = drain(H, &ents);
  CHECK(recs.size() == 3 && recs[0].n == 12 && recs[1].n == 12 && recs[2].n == 12, "40 notes: three records of 12 (%zu records)", recs.size());
  CHECK(recs.size() == 3 && recs[0].h.f == 96000 && recs[1].h.f == 96000 && recs[2].h.f == 96000 && recs[0].h.type == THUNDER_LIVE_EV_NOTES && recs[0].h.bytes == 312, "one f, 312 bytes");
  CHECK(H.h->notesDropped_ == 4, "4 notes beyond 36 counted (%u)", H.h->notesDropped_);
  CHECK(recs.size() == 3 && recs[0].dropped == 0 && recs[2].dropped == 0, "the records of this step carry the count from before it");
  bool order = recs.size() == 3; for (size_t r = 0; order && r < ents.size(); r++) for (size_t i = 0; i < ents[r].size(); i++) if (ents[r][i].pad != (int)(r * 12 + i)) order = false;
  CHECK(order, "entries in event order (pad 0 .. 35)");
  // the next step: the carried count
  SeqStep st2; st2.t = 2.5; std::vector<SeqEvent> e2 = {note(3, 7, 2, 2.5)};
  H.h->notesPost(e2.data(), 1, st2, song); recs = drain(H);
  CHECK(recs.size() == 1 && recs[0].n == 1 && recs[0].dropped == 4 && recs[0].h.f == 120000, "the next step's record carries dropped = 4 (%zu recs)", recs.size());
  // exactly 12 and 36 notes: no empty record, nothing dropped
  { H.h->notesDropped_ = 0; std::vector<SeqEvent> v; for (int i = 0; i < 12; i++) v.push_back(note(0, i, 0, 2.0)); H.h->notesPost(v.data(), 12, st, song); recs = drain(H); CHECK(recs.size() == 1 && recs[0].n == 12 && H.h->notesDropped_ == 0, "12 notes: one record");
    v.clear(); for (int i = 0; i < 36; i++) v.push_back(note(0, i, 0, 2.0)); H.h->notesPost(v.data(), 36, st, song); recs = drain(H); CHECK(recs.size() == 3 && H.h->notesDropped_ == 0, "36 notes: three records, none dropped (%zu)", recs.size());
    v.clear(); H.h->notesPost(v.data(), 0, st, song); SeqEvent o; o.type = SEV_OFF; o.track = 0; H.h->notesPost(&o, 1, st, song); recs = drain(H); CHECK(recs.empty(), "no notes: no record"); }
  // one entry's mapping
  { SeqEvent a = note(5, 9, 5, 2.0 + 3.5 / SR); a.rev = true; a.poly = true; a.acc = true; a.gain = 2.0; a.rate = 1.25; a.ofs = 64;   // ii 5 is MIDI-only; gain above 1 clamps; df = 4 frames
    SeqEvent b = note(6, NAN, NAN, 2.0 - 3.0 / SR); b.gain = -1; b.ofs = NAN; b.rate = INFINITY;
    SeqEvent c = note(7, 100000, 70, 2.0); c.has |= SH_CHOP; c.ofsSec = 0.125; c.durSec = 0.5; c.ofs = 200; c.gain = 0.5;
    SeqEvent d = note(8, 2, 1, 2.0); d.has |= SH_CHOP; d.ofsSec = NAN; d.durSec = 1; d.ofs = 10;   // a non-finite chop falls back to the STA form, as the voice does
    SeqEvent v[4] = {a, b, c, d}; ents.clear(); H.h->notesPost(v, 4, st, song); recs = drain(H, &ents);
    CHECK(recs.size() == 1 && recs[0].n == 4, "four entries");
    if (recs.size() == 1 && recs[0].n == 4) { const auto& e = ents[0];
      CHECK(e[0].df == 4 && e[0].track == 5 && e[0].pad == 9 && e[0].ii == 5 && e[0].flags == (THUNDER_LIVE_NF_REV | THUNDER_LIVE_NF_POLY | THUNDER_LIVE_NF_ACC | THUNDER_LIVE_NF_MIDI) && e[0].vel == 255 && e[0].rate == 1.25f && e[0].ofs == 64.f && e[0].dur == 0.f,
            "entry a: df %d flags %u vel %u rate %g ofs %g dur %g", e[0].df, e[0].flags, e[0].vel, e[0].rate, e[0].ofs, e[0].dur);   // (a is 3.5 frames after the step: llround(96003.5) - 96000 = 4)
      CHECK(e[1].df == -3 && e[1].pad == -1 && e[1].ii == -1 && e[1].flags == 0 && e[1].vel == 0 && e[1].rate == 0.f && e[1].ofs == 0.f && e[1].dur == 0.f, "entry b (NaN pad / ii / ofs, infinite rate, negative gain): df %d pad %d ii %d vel %u rate %g", e[1].df, e[1].pad, e[1].ii, e[1].vel, e[1].rate);
      CHECK(e[2].pad == -1 && e[2].ii == -1 && e[2].flags == THUNDER_LIVE_NF_CHOP && e[2].vel == 127 && e[2].ofs == 0.125f && e[2].dur == 0.5f, "entry c (pad out of int16 range, ii past the table, chop): pad %d ii %d flags %u vel %u ofs %g dur %g", e[2].pad, e[2].ii, e[2].flags, e[2].vel, e[2].ofs, e[2].dur);
      CHECK(e[3].flags == 0 && e[3].ofs == 10.f && e[3].dur == 0.f, "entry d (non-finite chop: the STA form): flags %u ofs %g dur %g", e[3].flags, e[3].ofs, e[3].dur); } }
  // a full ring: the refused record's notes are counted, and the next record that gets in says so
  { H.h->notesDropped_ = 0; const uint32_t d0 = H.h->evtDropped_; std::vector<SeqEvent> v; for (int i = 0; i < 5; i++) v.push_back(note(1, i, 0, 2.0));
    for (int i = 0; i < 1100; i++) H.h->notesPost(v.data(), 5, st, song);   // 1024 records fit, then every record is refused (never polled)
    const uint32_t refused = H.h->evtDropped_ - d0; CHECK(refused == 1100 - 1024 && H.h->notesDropped_ == refused * 5, "refused records %u, notes counted %u", refused, H.h->notesDropped_);
    auto all = drain(H); CHECK(all.size() == 1024, "the ring held 1024 records (%zu)", all.size());
    H.h->notesPost(v.data(), 5, st, song); auto nx = drain(H); CHECK(nx.size() == 1 && nx[0].dropped == refused * 5, "the next record carries dropped = %u (%u)", refused * 5, nx.empty() ? 0 : nx[0].dropped); }
  std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
