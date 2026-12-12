// ctest `live_render` (n1/native-render; live.h OFFLINE RENDER FROM THE LIVE HOST, core/src/render/render_snap.h; caps2 bit 2 THUNDER_LIVE_CAP2_RENDER).
//   1. caps2 has bit 2; a snapshot before any song is E_STATE.
//   2. ELECTRO with made-up pads (a stereo pad, a MUT variation, chop data on a pad) in a live host: the render from its snapshot EQUALS a render made with the public C API from the same data,
//      bit for bit and to the same length (the mix, and every stem), with flags 0 and with the effects + master chain on;
//   3. the snapshot is isolated: the live host replaces a pad, publishes, collects, and is DESTROYED; a render from the snapshot made before is unchanged;
//   4. two threads render one snapshot at once: the same samples;
//   5. without master processing the stems of every track sum to the mix (within float rounding), as the page's stems do;
//   6. thunder_live_render_snap_opts follows the host's flags.
#include "live_common.h"

#include <thread>

#include "thunder/render.h"

using namespace lt;

namespace {

struct Out { std::vector<float> l, r; int64_t len = -1; };

Out readAll(thunder_render* r) {
  Out o; if (!r) return o;
  std::vector<float> a(777), b(777);   // an odd block: the samples must not depend on it
  for (;;) { const int64_t k = thunder_render_read(r, a.data(), b.data(), 777); if (k <= 0) break; o.l.insert(o.l.end(), a.begin(), a.begin() + k); o.r.insert(o.r.end(), b.begin(), b.begin() + k); }
  o.len = thunder_render_length(r); thunder_render_free(r); return o;
}

size_t diff(const Out& a, const Out& b) {
  if (a.l.size() != b.l.size()) return (size_t)-1;
  size_t d = 0; for (size_t i = 0; i < a.l.size(); i++) if (std::memcmp(&a.l[i], &b.l[i], 4) || std::memcmp(&a.r[i], &b.r[i], 4)) d++;
  return d;
}

// the test's own pad data: PadSet's mono pads, pad 1 stereo, a variation of pad 0, pad 2 chopped
struct Data {
  PadSet ps; std::vector<float> r1, var0;
  Data() : r1(PadSet::NS), var0(12000) { for (int i = 0; i < PadSet::NS; i++) r1[(size_t)i] = -0.5f * ps.pad(1)[i]; for (size_t i = 0; i < var0.size(); i++) var0[i] = (float)std::sin(0.02 * (double)i) * 0.25f; }
};
const double kHits[4] = {0.0, 0.1, 0.2, 0.31};

int loadLive(thunder_live* L, const Data& D, const std::string& song) {
  char e[256]; int rc = thunder_live_song_publish(L, (const uint8_t*)song.data(), song.size(), nullptr, 0, 1, e, sizeof e); if (rc) return rc;
  for (int p = 0; p < PadSet::PN; p++) {
    rc = thunder_live_pad_set(L, p, D.ps.pad(p), p == 1 ? D.r1.data() : nullptr, PadSet::NS, SR); if (rc) return rc;
    rc = thunder_live_pad_kit(L, p, PadSet::choke(p), PadSet::syn(p) ? 1 : 0, PadSet::rel(p)); if (rc) return rc;
  }
  rc = thunder_live_var_set(L, 0, 'm', 3, 0, D.var0.data(), (int64_t)D.var0.size(), SR); if (rc) return rc;
  rc = thunder_live_pad_chop(L, 2, 0.4); if (rc) return rc;
  rc = thunder_live_pad_hits(L, 2, 4, kHits, 4); if (rc) return rc;
  return thunder_live_pads_publish(L);
}

thunder_render* direct(const Data& D, const std::string& song, const thunder_render_opts& o) {
  char e[256]; thunder_render* r = thunder_render_create((const uint8_t*)song.data(), song.size(), &o, e, sizeof e);
  if (!r) { std::printf("direct create: %s\n", e); return nullptr; }
  for (int p = 0; p < PadSet::PN; p++) {
    if (thunder_render_set_pad(r, p, D.ps.pad(p), p == 1 ? D.r1.data() : nullptr, PadSet::NS, SR) || thunder_render_set_pad_kit(r, p, PadSet::choke(p), PadSet::syn(p) ? 1 : 0, PadSet::rel(p))) { thunder_render_free(r); return nullptr; }
  }
  if (thunder_render_set_variation(r, 0, 'm', 3, 0, D.var0.data(), (int64_t)D.var0.size(), SR) || thunder_render_set_pad_chop(r, 2, 0.4) || thunder_render_set_pad_hits(r, 2, 4, kHits, 4)) { thunder_render_free(r); return nullptr; }
  return r;
}

thunder_live* make(uint32_t flags) { thunder_live_opts o = opts(flags, 4096); char e[256]; thunder_live* L = thunder_live_create(&o, e, sizeof e); if (!L) std::printf("create: %s\n", e); return L; }

}  // namespace

int main() {
  CHECK((thunder_live_caps2() & THUNDER_LIVE_CAP2_RENDER) == 4u, "caps2 bit 2 is THUNDER_LIVE_CAP2_RENDER and is set");
  const Data D; const std::string song = electro();
  CHECK(!song.empty(), "ELECTRO read");
  { thunder_live* L = make(0); int rc = 0; thunder_live_render_snap* s = thunder_live_render_snap_make(L, &rc);
    CHECK(!s && rc == THUNDER_LIVE_E_STATE, "no song yet: E_STATE (%d)", rc); thunder_live_destroy(L);
    CHECK(!thunder_live_render_snap_make(nullptr, &rc) && rc == THUNDER_LIVE_E_ARG, "NULL handle: E_ARG"); }

  for (uint32_t flags : {0u, (uint32_t)(THUNDER_LIVE_F_EFFECTS | THUNDER_LIVE_F_MASTER)}) {
    thunder_live* L = make(flags); if (!L) { g_fail++; continue; }
    CHECK(loadLive(L, D, song) == 0, "live: song and pads loaded (flags %u)", flags);
    int rc = -99; thunder_live_render_snap* snap = thunder_live_render_snap_make(L, &rc);
    CHECK(snap && rc == 0, "snapshot made (%d)", rc);
    CHECK(thunder_live_render_snap_bytes(snap) >= (int64_t)(PadSet::PN * PadSet::NS * 4), "the snapshot holds the pads' copy (%lld bytes)", (long long)thunder_live_render_snap_bytes(snap));
    thunder_render_opts o; thunder_live_render_snap_opts(snap, &o);
    CHECK(o.sample_rate == SR && o.effects == ((flags & THUNDER_LIVE_F_EFFECTS) ? 1 : 0) && o.master_chain == ((flags & THUNDER_LIVE_F_MASTER) ? 1 : 0) && o.chains == 0 && o.page_timing == 0, "snap_opts follows the host's flags");
    o.pdc_mode = 1;
    char e[256];
    const Out ref = readAll(direct(D, song, o));
    const Out got = readAll(thunder_live_render_snap_render(snap, &o, e, sizeof e));
    double pk = 0; for (float x : ref.l) pk = std::max(pk, (double)std::fabs(x));
    CHECK(ref.l.size() > (size_t)SR && pk > 0.01, "the reference render has sound (%zu frames, peak %.3f)", ref.l.size(), pk);
    CHECK(got.l.size() == ref.l.size() && got.len == ref.len && diff(got, ref) == 0, "flags %u: the snapshot's render equals the direct render bit for bit (%zu vs %zu frames, %zu differ)", flags, got.l.size(), ref.l.size(), diff(got, ref));
    // 3. isolation: the live host changes pad 0 and goes away; the snapshot does not change
    std::vector<float> z(PadSet::NS, 0.f);
    CHECK(thunder_live_pad_set(L, 0, z.data(), nullptr, PadSet::NS, SR) == 0 && thunder_live_pads_publish(L) == 0 && thunder_live_collect(L) >= 0, "the live host replaces pad 0");
    thunder_live_destroy(L); L = nullptr;
    const Out after = readAll(thunder_live_render_snap_render(snap, &o, e, sizeof e));
    CHECK(diff(after, ref) == 0, "flags %u: after the live host changed a pad and was destroyed, the snapshot renders the same (%zu differ)", flags, diff(after, ref));
    // 4. two threads at once
    Out t1, t2; std::thread a([&] { char e1[256]; t1 = readAll(thunder_live_render_snap_render(snap, &o, e1, sizeof e1)); }), b([&] { char e2[256]; t2 = readAll(thunder_live_render_snap_render(snap, &o, e2, sizeof e2)); });
    a.join(); b.join();
    CHECK(diff(t1, ref) == 0 && diff(t2, ref) == 0, "two threads render one snapshot: both equal the reference");
    // stems: each equals the direct stem render; 5. without master processing they sum to the mix
    int32_t tr[32]; thunder_render* probe = direct(D, song, o); const int ns = thunder_render_stem_tracks(probe, tr, 32); thunder_render_free(probe);
    CHECK(ns > 1, "ELECTRO has stems (%d)", ns);
    std::vector<double> sl(ref.l.size(), 0.0), srr(ref.l.size(), 0.0); size_t stemBad = 0;
    for (int i = 0; i < ns; i++) {
      thunder_render_opts so = o; so.stem = tr[i]; so.use_frames = 1; so.frames = (int64_t)ref.l.size();
      const Out sd = readAll(direct(D, song, so)), sg = readAll(thunder_live_render_snap_render(snap, &so, e, sizeof e));
      if (diff(sd, sg) != 0) { stemBad++; std::printf("stem %d differs (%zu)\n", tr[i], diff(sd, sg)); }
      for (size_t k = 0; k < sg.l.size() && k < sl.size(); k++) { sl[k] += sg.l[k]; srr[k] += sg.r[k]; }
    }
    CHECK(stemBad == 0, "flags %u: every stem from the snapshot equals the direct stem render", flags);
    if (flags == 0) {
      double md = 0; for (size_t k = 0; k < sl.size(); k++) md = std::max(md, std::max(std::fabs(sl[k] - ref.l[k]), std::fabs(srr[k] - ref.r[k])));
      CHECK(md < 1e-4, "no master processing: the stems sum to the mix (max difference %.3g)", md);
    }
    // a bad option is the render's refusal, not a crash
    thunder_render_opts bad = o; bad.stem = 99;
    CHECK(!thunder_live_render_snap_render(snap, &bad, e, sizeof e) && std::strlen(e) > 0, "a bad stem is refused with a reason (%s)", e);
    thunder_live_render_snap_free(snap);
  }
  // 7. (Fable review, 11 Dec) THE LIVE PADS' TRACKS ARE THE CALLER'S. The live host's masks follow its last PLAY (a phrase audition leaves a pad on one track): the snapshot carries them, and
  //    thunder_live_render_snap_live_masks replaces them for the renders made after it. Pad 0 as a live bass parked on NO track: the render plays none of its notes; with the masks set to "all tracks": it does.
  {
    thunder_live* L = make(0); if (!L) return 1;
    CHECK(loadLive(L, D, song) == 0, "live: song and pads loaded (live pad)");
    static const char* kBass = "{\"engine\":\"bass\",\"level\":0,\"tune\":0,\"drive\":0,\"bass\":{\"cut\":600}}";
    thunder_render_live_params q; std::memset(&q, 0, sizeof q); q.size = (uint32_t)sizeof q; q.track_mask = THUNDER_RENDER_LIVE_NO_TRACKS;
    CHECK(thunder_live_pad_live(L, 0, THUNDER_RENDER_LIVE_BASS, (const uint8_t*)kBass, std::strlen(kBass), &q) == 0, "pad 0 is a live bass with no track");
    int rc = -99; thunder_live_render_snap* snap = thunder_live_render_snap_make(L, &rc);
    CHECK(snap && rc == 0, "snapshot with a live pad (%d)", rc);
    thunder_live_destroy(L);
    const uint8_t* sj = nullptr; const uint8_t* vj = (const uint8_t*)"x"; size_t sn = 0, vn = 9;
    CHECK(thunder_live_render_snap_texts(snap, &sj, &sn, &vj, &vn) == 0 && sn == song.size() && sj && std::memcmp(sj, song.data(), sn) == 0 && vj == nullptr && vn == 0, "snap_texts gives the published song (and no vars)");
    CHECK(thunder_live_render_snap_texts(nullptr, &sj, &sn, &vj, &vn) == THUNDER_LIVE_E_ARG, "snap_texts: NULL is E_ARG");
    thunder_render_opts o; thunder_live_render_snap_opts(snap, &o);
    auto played = [&](int* all) { char e[256] = {0}; thunder_render* r = thunder_live_render_snap_render(snap, &o, e, sizeof e); if (!r) { std::printf("render: %s\n", e); *all = -1; return -1; }
      std::vector<float> a(4096), b(4096); while (thunder_render_read(r, a.data(), b.data(), 4096) > 0) {}
      thunder_render_stats st; std::memset(&st, 0, sizeof st); st.size = (uint32_t)sizeof st; thunder_render_stats_get(r, &st); thunder_render_free(r); *all = (int)st.notes_live; return (int)st.notes_live_played; };
    int all0 = 0, all1 = 0; const int p0 = played(&all0);
    CHECK(all0 > 0 && p0 == 0, "the host's mask (no track): pad 0's %d notes are live notes and none sounds (%d)", all0, p0);
    std::vector<uint64_t> m((size_t)THUNDER_LIVE_PADS, 0);
    CHECK(thunder_live_render_snap_live_masks(snap, m.data(), THUNDER_LIVE_PADS - 1) == THUNDER_LIVE_E_ARG && thunder_live_render_snap_live_masks(nullptr, m.data(), THUNDER_LIVE_PADS) == THUNDER_LIVE_E_ARG, "snap_live_masks: a short table / NULL is E_ARG");
    m[3] = (uint64_t)1 << 40; CHECK(thunder_live_render_snap_live_masks(snap, m.data(), THUNDER_LIVE_PADS) == THUNDER_LIVE_E_ARG, "snap_live_masks: a bad entry is E_ARG"); m[3] = 0;
    { int a2 = 0; CHECK(played(&a2) == 0, "a refused table changed nothing"); }
    CHECK(thunder_live_render_snap_live_masks(snap, m.data(), THUNDER_LIVE_PADS) == 0, "snap_live_masks: all tracks");
    const int p1 = played(&all1);
    CHECK(all1 == all0 && p1 == all1, "the caller's masks: every live note of pad 0 sounds (%d of %d)", p1, all1);
    thunder_live_render_snap_free(snap);
  }
  thunder_live_render_snap_free(nullptr);
  std::printf("live-render: %d checks\n", g_checks);
  std::printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail); return g_fail ? 1 : 0;
}
