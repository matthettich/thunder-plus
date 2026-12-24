// PER-PAD LIVE UPDATE (pad.set): LiveHost::padSet and the pad_filler pieces it is made of (renderOnePad, kitWithVoice, publishOnePad), on the bundled sounds/ELECTRO.thunder with a hand-driven output.
//   1. kitWithVoice: only the one voice changes (every other member of the kit comes back as it was); refusals (a slot that is not a voice, not a voice object, an unreadable kit).
//   2. renderOnePad(slot) is bit for bit what renderPads gives for that slot (all slots), and renders ONLY that slot.
//   3. pad.set against a full kit.load of the changed kit: after the same play the audio is the same (the changed pad equals a full-kit render, the other pads were not touched), for a plain pad and for live-engine pads
//      turned into plain ones (the per-slot live clear: the live node of THAT slot goes, the others keep playing).
//   4. The pads' memory: a pad.set moves the held bytes by exactly the one pad's change; a failed render removes the slot (and says so in `empty`); a following kit.load puts it back.
//   6. NAT-020 / 021 / 022: the cached song / kit move only after a CONFIRMED publish: a kit that is valid JSON but no kit (no voices array) is refused and leaves the pads and the cached kit alone; a load dropped
//      at its timeout before it started (-1000: kit.load and pad.set) leaves the cache and the pads alone; a song / kit that timed out while RUNNING (-1001) reaches the cache once it has published.
//   5. The refusals the page answers with kit.load: no kit yet, a slot out of range, a slot beyond the voice list, a voice that is not an object, no engine.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include "check.h"
#include "live_host.h"
#include "pad_filler.h"
#include "rt/json.h"
#include "test_audio.h"

static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

struct H {
  ManualOut* mo = nullptr; std::unique_ptr<tpd::LiveHost> host;
  H() { host.reset(new tpd::LiveHost([this] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); })); std::string err; host->start(true, &err); }
};
static std::string kitMsg(const std::string& kit, int rev) { return "{\"t\":\"kit.load\",\"kit\":" + kit + ",\"rev\":" + std::to_string(rev) + "}"; }
static std::string padMsg(int slot, const std::string& voice, int rev) { return "{\"t\":\"pad.set\",\"slot\":" + std::to_string(slot) + ",\"voice\":" + voice + ",\"rev\":" + std::to_string(rev) + "}"; }
static std::string voiceText(const std::string& kit, size_t i) { thunder::JsonDoc d; d.parse(kit); return thunder::json_write(d.root().arr("voices").at(i)); }
static thunder_live_stats statsOf(H& h) { thunder_live_stats s; std::memset(&s, 0, sizeof s); s.size = sizeof s; h.host->call([&](thunder_live* L) { return thunder_live_stats_get(L, &s); }); return s; }
static void collect(H& h) { for (int i = 0; i < 3; i++) { h.host->call([](thunder_live* L) { return thunder_live_collect(L); }); h.mo->tick(480); } }

struct Played { std::vector<float> audio; int notesLive = 0, notesPlayed = 0; };
static Played play(H& h, int ticks) {
  Played p;
  CHECK(h.host->play(0, 0, 0, -1, -1, 0, 0, 0, -1, 0, 0, 1, 0, 0) == 0, "play");
  for (int i = 0; i < ticks; i++) { auto b = h.mo->tick(480); p.audio.insert(p.audio.end(), b.begin(), b.end()); if (i % 25 == 24) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
  const thunder_live_stats s = statsOf(h); p.notesLive = s.notes_live; p.notesPlayed = s.notes_played;
  h.host->call([](thunder_live* L) { return thunder_live_stop(L, THUNDER_LIVE_NOW); });
  for (int i = 0; i < 6; i++) h.mo->tick(480);
  return p;
}
static double rms(const std::vector<float>& a) { double s = 0; for (float f : a) s += (double)f * f; return a.empty() ? 0 : std::sqrt(s / (double)a.size()); }
static bool sameAudio(const std::vector<float>& a, const std::vector<float>& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0; }

int main() {
  const std::string file = slurp(std::string(TPD_REPO) + "/sounds/ELECTRO.thunder");
  CHECK(file.size() > 1000, "fixture present");
  const std::string S(tpa::extractMember(file, "song")), K(tpa::extractMember(file, "kit"));
  thunder::JsonDoc kd; CHECK(kd.parse(K), "the kit parses");
  const thunder::Json voices = kd.root().arr("voices");
  size_t liveSlot = 1000, lastLive = 1000, plainSlot = 1000, plainSlot2 = 1000;
  for (size_t i = 0; i < voices.size() && i < (size_t)THUNDER_LIVE_PADS; i++) {
    const thunder::Json v = voices.at(i); if (!v.isObj()) continue;
    if (tpa::liveKindOf(v.str("engine"))) { if (liveSlot == 1000) liveSlot = i; lastLive = i; }
    if (!tpa::liveKindOf(v.str("engine")) && tpa::padFxApplies(v.str("engine"))) { if (plainSlot == 1000) plainSlot = i; else if (plainSlot2 == 1000 && voiceText(K, i) != voiceText(K, plainSlot)) plainSlot2 = i; }
  }
  CHECK(liveSlot < lastLive && lastLive < 1000 && plainSlot < 1000 && plainSlot2 < 1000, "ELECTRO has a live-engine pad (%zu) and two different plain pads (%zu, %zu)", liveSlot, plainSlot, plainSlot2);
  const std::string plainV = voiceText(K, plainSlot2);   // the replacement voice: another plain pad's

  // ---- 1. kitWithVoice
  {
    std::string out;
    CHECK(tpa::kitWithVoice(K, plainSlot, plainV, &out), "kitWithVoice");
    thunder::JsonDoc od; CHECK(od.parse(out), "the new kit parses");
    const thunder::Json ov = od.root().arr("voices");
    CHECK(ov.size() == voices.size(), "same voice count");
    bool others = true; for (size_t i = 0; i < voices.size(); i++) { const bool same = thunder::json_write(voices.at(i)) == thunder::json_write(ov.at(i)); if (i == plainSlot ? same != (voiceText(K, plainSlot) == plainV) : !same) others = false; }
    CHECK(others, "only the one voice changed");
    CHECK(od.root().size() == kd.root().size(), "the same members");
    bool members = true; for (size_t m = 0; m < kd.root().size(); m++) { if (kd.root().keyAt(m) == "voices") continue; if (kd.root().keyAt(m) != od.root().keyAt(m) || thunder::json_write(kd.root().valAt(m)) != thunder::json_write(od.root().valAt(m))) members = false; }
    CHECK(members, "every other member of the kit is unchanged");
    CHECK(tpa::kitWithVoice(K, plainSlot, voiceText(K, plainSlot), &out) && out == thunder::json_write(kd.root()), "the same voice back: the same text");
    CHECK(!tpa::kitWithVoice(K, voices.size(), plainV, &out), "a slot past the voice list is refused");
    CHECK(!tpa::kitWithVoice(K, plainSlot, "[1]", &out) && !tpa::kitWithVoice(K, plainSlot, "{", &out) && !tpa::kitWithVoice("{", plainSlot, plainV, &out), "a voice that is not an object / an unreadable text");
    CHECK(!tpa::kitWithVoice("{\"voices\":[null,{}]}", 0, "{}", &out) && tpa::kitWithVoice("{\"voices\":[null,{}]}", 1, "{\"a\":1}", &out) && out == "{\"voices\":[null,{\"a\":1}]}", "a null slot is refused, an object slot is replaced: %s", out.c_str());
  }
  // ---- 2. renderOnePad == renderPads' slot
  {
    tpa::PadSet all; CHECK(tpa::renderPads(K, 120, 4, 48000, &all), "renderPads");
    int compared = 0, bad = 0;
    for (auto& p : all.pads) {
      tpa::PadSet one; CHECK(tpa::renderOnePad(K, (size_t)p.slot, 120, 4, 48000, &one), "renderOnePad %d", p.slot);
      if (one.pads.size() != 1 || one.pads[0].slot != p.slot || one.pads[0].frames != p.frames || std::memcmp(one.pads[0].block, p.block, sizeof(float) * (size_t)p.frames) != 0 ||
          one.pads[0].choke != p.choke || one.pads[0].syn != p.syn || one.pads[0].rel != p.rel) { bad++; std::printf("  slot %d differs\n", p.slot); }
      compared++;
    }
    CHECK(compared > 8 && bad == 0, "renderOnePad equals renderPads for every pad: %d compared, %d differ", compared, bad);
    tpa::PadSet one; tpa::renderOnePad(K, plainSlot, 120, 4, 48000, &one);
    CHECK(one.pads.size() == 1 && one.live.empty(), "one slot: one pad, no live entry for a plain pad");
    tpa::PadSet lv; tpa::renderOnePad(K, liveSlot, 120, 4, 48000, &lv);
    CHECK(lv.live.size() == 1 && lv.live[0].slot == (int)liveSlot, "a live-engine pad: its live entry (and its twin)");
    tpa::PadSet bad1; CHECK(!tpa::renderOnePad(K, voices.size(), 120, 4, 48000, &bad1) && !tpa::renderOnePad("{", 0, 120, 4, 48000, &bad1), "a slot past the list / an unreadable kit: false");
  }
  // ---- 5 (first half). refusals with no kit
  {
    H h; CHECK(h.host->padSet(padMsg(1, plainV, 1)).rc == -3, "pad.set before any kit.load: rc -3 (the page sends kit.load)");
    tpd::LiveHost cold([] { return std::unique_ptr<tpd::AudioOut>(new ManualOut(48000)); });
    CHECK(cold.padSet(padMsg(1, plainV, 1)).rc == -2, "no engine: rc -2");
  }
  // ---- 3. pad.set == a full kit.load of the changed kit (audio), for a plain pad and for a live pad turned plain
  const int TICKS = 500;
  struct Case { const char* name; size_t slot; std::string voice; } cases[] = {{"a plain pad", plainSlot, plainV}, {"the live pad that plays notes, made plain (its live node goes)", liveSlot, plainV}, {"another live pad made plain (the first one keeps playing)", lastLive, plainV}};
  for (const Case& c : cases) {
    std::string kitB; tpa::kitWithVoice(K, c.slot, c.voice, &kitB);
    H a1, a2, b, orig;
    for (H* h : {&a1, &a2, &b, &orig}) CHECK(h->host->songLoad("{\"t\":\"song.load\",\"S\":" + S + ",\"vars\":null,\"rev\":1}").ok, "song.load");
    CHECK(a1.host->kitLoad(kitMsg(kitB, 1)).ok && a2.host->kitLoad(kitMsg(kitB, 1)).ok, "full kit.load of the changed kit");
    CHECK(orig.host->kitLoad(kitMsg(K, 1)).ok && b.host->kitLoad(kitMsg(K, 1)).ok, "kit.load of the old kit");
    const tpd::LoadResult r = b.host->padSet(padMsg((int)c.slot, c.voice, 2));
    CHECK(r.ok && r.pads == 1 && r.empty.empty(), "%s: pad.set: rc %d, %d pads, empty '%s'", c.name, r.rc, r.pads, r.empty.c_str());
    tpa::FitResult fr; std::string fj; CHECK(b.host->fit(1, 0, &fr, &fj) && !fr.pending, "the verdict follows the patched kit");
    const Played pa1 = play(a1, TICKS), pa2 = play(a2, TICKS), pb = play(b, TICKS), po = play(orig, TICKS);
    CHECK(rms(pa1.audio) > 1e-4, "%s: the full load is not silent (rms %.5f)", c.name, rms(pa1.audio));
    const bool deterministic = sameAudio(pa1.audio, pa2.audio);
    std::printf("  %s: two full loads %s; notes live full %d / pad.set %d / old kit %d, played %d / %d / %d\n", c.name, deterministic ? "are bit-identical" : "differ", pa1.notesLive, pb.notesLive, po.notesLive, pa1.notesPlayed, pb.notesPlayed, po.notesPlayed);
    if (deterministic) CHECK(sameAudio(pa1.audio, pb.audio), "%s: pad.set sounds bit for bit as a full kit.load of the changed kit (rms %.5f vs %.5f)", c.name, rms(pa1.audio), rms(pb.audio));
    else CHECK(std::fabs(rms(pa1.audio) - rms(pb.audio)) < 0.02 * rms(pa1.audio), "%s: pad.set sounds as a full load (rms %.5f vs %.5f)", c.name, rms(pa1.audio), rms(pb.audio));
    CHECK(pb.notesLive == pa1.notesLive, "%s: the live notes are those of the full load (%d vs %d)", c.name, pb.notesLive, pa1.notesLive);
    if (c.slot == liveSlot) CHECK(pb.notesLive < po.notesLive, "the changed live pad no longer plays live (%d of %d)", pb.notesLive, po.notesLive);
    else CHECK(po.notesLive > 0 && pb.notesLive == po.notesLive, "only THAT slot's live node went: the live pad that plays still plays (%d vs %d)", pb.notesLive, po.notesLive);
  }
  // ---- 4. memory arithmetic, a failed render, the next kit.load
  {
    H h; CHECK(h.host->songLoad("{\"t\":\"song.load\",\"S\":" + S + ",\"vars\":null,\"rev\":1}").ok, "song.load");
    CHECK(h.host->kitLoad(kitMsg(K, 1)).ok, "kit.load"); collect(h);
    const thunder_live_stats s0 = statsOf(h);
    tpa::PadSet oldP, newP; tpa::renderOnePad(K, plainSlot, 120, 4, 48000, &oldP);
    std::string kitB; tpa::kitWithVoice(K, plainSlot, plainV, &kitB); tpa::renderOnePad(kitB, plainSlot, 120, 4, 48000, &newP);
    CHECK(oldP.pads.size() == 1 && newP.pads.size() == 1 && oldP.pads[0].frames != newP.pads[0].frames, "the two voices render to different lengths (%lld / %lld)", (long long)(oldP.pads.empty() ? 0 : oldP.pads[0].frames), (long long)(newP.pads.empty() ? 0 : newP.pads[0].frames));
    CHECK(h.host->padSet(padMsg((int)plainSlot, plainV, 2)).ok, "pad.set"); collect(h);
    const thunder_live_stats s1 = statsOf(h);
    const long long d = (long long)s1.pad_bytes_held - (long long)s0.pad_bytes_held, want = (newP.pads[0].frames - oldP.pads[0].frames) * 4;
    CHECK(d == want, "the held bytes moved by exactly the one pad's change: %lld, want %lld", d, want);
    CHECK(s1.pad_buffers == s0.pad_buffers, "the same number of pad buffers (%d vs %d)", s1.pad_buffers, s0.pad_buffers);
    // pad.set with the same voice again: nothing moves
    CHECK(h.host->padSet(padMsg((int)plainSlot, plainV, 3)).ok, "the same voice again"); collect(h);
    CHECK(statsOf(h).pad_bytes_held == s1.pad_bytes_held, "the same voice again: no change in the held bytes");
    // a voice the core cannot render: the slot's pad is removed, `empty` says so
    const std::string bad = "{\"name\":\"zz\",\"engine\":\"wavesl\"}";   // (n1/live-soundfont: "sf" was used here; an sf voice now plays live from the font instead of being skipped)
    const tpd::LoadResult r = h.host->padSet(padMsg((int)plainSlot, bad, 4));
    CHECK(r.ok && r.pads == 0 && r.skipped == 1 && r.empty == std::to_string(plainSlot), "a failed render: ok, 0 pads, empty [%s] (got '%s', %d skipped, rc %d)", std::to_string(plainSlot).c_str(), r.empty.c_str(), r.skipped, r.rc); collect(h);
    const thunder_live_stats s2 = statsOf(h);
    CHECK(s2.pad_buffers == s1.pad_buffers - 1 && (long long)s2.pad_bytes_held == (long long)s1.pad_bytes_held - newP.pads[0].frames * 4, "a failed render removes exactly that slot (buffers %d -> %d, bytes %llu -> %llu)", s1.pad_buffers, s2.pad_buffers, (unsigned long long)s1.pad_bytes_held, (unsigned long long)s2.pad_bytes_held);
    // a later pad.set that renders puts it back; and a kit.load of the original kit makes the whole kit as it was
    CHECK(h.host->padSet(padMsg((int)plainSlot, voiceText(K, plainSlot), 5)).ok, "the original voice back"); collect(h);
    CHECK(statsOf(h).pad_bytes_held == s0.pad_bytes_held && statsOf(h).pad_buffers == s0.pad_buffers, "the original voice back: the kit is as it was (%llu bytes)", (unsigned long long)statsOf(h).pad_bytes_held);
    CHECK(h.host->padSet(padMsg((int)plainSlot, bad, 6)).ok, "failed again"); CHECK(h.host->kitLoad(kitMsg(K, 2)).ok, "kit.load again"); collect(h);
    CHECK(statsOf(h).pad_bytes_held == s0.pad_bytes_held && statsOf(h).pad_buffers == s0.pad_buffers, "a kit.load after a removed slot restores it (the shell's slot list followed the removal)");
    // 5. the refusals the page answers with kit.load
    CHECK(h.host->padSet(padMsg(THUNDER_LIVE_PADS, plainV, 7)).rc == -3 && h.host->padSet(padMsg(-1, plainV, 7)).rc == -3, "a slot out of range: rc -3");
    CHECK(h.host->padSet(padMsg((int)voices.size() + 1, plainV, 7)).rc == -3, "a slot past the voice list: rc -3 (a longer voice list goes by kit.load)");
    CHECK(h.host->padSet("{\"t\":\"pad.set\",\"slot\":1,\"rev\":1}").rc == -3 && h.host->padSet("{\"t\":\"pad.set\",\"voice\":{},\"rev\":1}").rc == -3, "no voice / no slot: rc -3");
    CHECK(h.host->padSet(padMsg((int)plainSlot, "[1]", 7)).rc == -3 && h.host->padSet(padMsg((int)plainSlot, "7", 7)).rc == -3, "a voice that is not an object: rc -3");
    CHECK(statsOf(h).pad_bytes_held == s0.pad_bytes_held, "the refusals changed nothing");
  }

  // ---- 6. NAT-020 / 021 / 022
  {
    H h; const std::string S2 = S;   // the song text the host holds
    CHECK(h.host->songLoad("{\"t\":\"song.load\",\"S\":" + S + ",\"vars\":null,\"rev\":1}").ok, "song.load");
    CHECK(h.host->kitLoad(kitMsg(K, 1)).ok, "kit.load"); collect(h);
    std::mutex fm; std::string seenSong, seenKit;
    h.host->setFitHook([&](std::string_view song, std::string_view kit, uint32_t caps, uint64_t mx, bool lxr, const tpa::FitContext& ctx) {
      { std::lock_guard<std::mutex> g(fm); seenSong.assign(song); seenKit.assign(kit); }
      return tpa::songFit(song, kit, caps, mx, lxr, ctx); });
    auto cached = [&](std::string* song, std::string* kit) { h.host->fit(1, 0, nullptr, nullptr); std::lock_guard<std::mutex> g(fm); *song = seenSong; *kit = seenKit; };
    auto sameState = [&](const thunder_live_stats& a, const thunder_live_stats& b) { return a.pad_buffers == b.pad_buffers && a.pad_bytes_held == b.pad_bytes_held; };
    std::string cs, ck; cached(&cs, &ck);
    CHECK(ck == K && cs == S, "the host caches the song and the kit it was given");
    const thunder_live_stats s0 = statsOf(h);
    // NAT-020: valid JSON that is no kit: refused, nothing removed, nothing cached
    const char* notKits[] = { "{\"x\":1}", "{\"voices\":5}", "{\"voices\":{}}", "[1,2]", "7" };
    for (const char* nk : notKits) {
      const tpd::LoadResult r = h.host->kitLoad(kitMsg(nk, 2)); collect(h);
      CHECK(!r.ok && r.rc == -3, "kit.load of %s is refused (rc %d)", nk, r.rc);
      cached(&cs, &ck);
      CHECK(ck == K && sameState(statsOf(h), s0), "a refused kit.load (%s) leaves the cached kit and the pads as they were", nk);
    }
    { const tpd::LoadResult r = h.host->kitLoad(kitMsg("{\"voices\":[", 2)); CHECK(!r.ok && r.rc == -3, "an unparsable kit is refused"); cached(&cs, &ck); CHECK(ck == K && sameState(statsOf(h), s0), "an unparsable kit leaves the cache and the pads as they were"); }
    // -1000 / -1001: hold the control thread
    std::string kitB; CHECK(tpa::kitWithVoice(K, plainSlot, plainV, &kitB), "the changed kit");
    std::mutex gm; std::condition_variable gcv; bool open = true; std::atomic<int> entered{0};
    auto gate = [&] { entered++; std::unique_lock<std::mutex> lk(gm); gcv.wait(lk, [&] { return open; }); };
    auto close = [&] { std::lock_guard<std::mutex> lk(gm); open = false; entered = 0; };
    auto release = [&] { { std::lock_guard<std::mutex> lk(gm); open = true; } gcv.notify_all(); };
    auto waitEntered = [&] { for (int i = 0; i < 500 && entered.load() == 0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10)); return entered.load() > 0; };
    h.host->setLoadTimeoutMs(300);
    // -1000: the control thread is busy with another task, the load's wait ends before its task starts: dropped, nothing changed
    close();
    std::thread blocker([&] { h.host->call([&](thunder_live*) { gate(); return 0; }, 60000); });
    CHECK(waitEntered(), "the control thread is held");
    const tpd::LoadResult dk = h.host->kitLoad(kitMsg(kitB, 3));
    CHECK(!dk.ok && dk.rc == -1000, "a kit.load that never started: -1000 (got %d)", dk.rc);
    const tpd::LoadResult dp = h.host->padSet(padMsg((int)plainSlot, plainV, 4));
    CHECK(!dp.ok && dp.rc == -1000, "a pad.set that never started: -1000 (got %d)", dp.rc);
    release(); blocker.join(); collect(h);
    cached(&cs, &ck);
    CHECK(ck == K && sameState(statsOf(h), s0), "-1000: the cached kit is still the published one, the pads did not move");
    // -1001: the task is RUNNING when the wait ends; it publishes afterwards: the cache follows
    h.host->setLoadTaskHook([&] { gate(); });
    close();
    const tpd::LoadResult lp = h.host->padSet(padMsg((int)plainSlot, plainV, 6));
    CHECK(!lp.ok && lp.rc == -1001, "a pad.set that was running at the timeout: -1001 (got %d)", lp.rc);
    cached(&cs, &ck);
    CHECK(ck == K, "while it runs the cached kit is still the old one");
    release();
    bool follows = false; for (int i = 0; i < 300 && !follows; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); cached(&cs, &ck); follows = ck == kitB; }
    CHECK(follows, "-1001 then published: the cached kit becomes the patched kit");
    close();
    std::string S3 = S; { const size_t at = S3.find("\"bpm\":131"); CHECK(at != std::string::npos, "the song has bpm 131"); S3.replace(at, 9, "\"bpm\":97 "); }
    const tpd::LoadResult ls = h.host->songLoad("{\"t\":\"song.load\",\"S\":" + S3 + ",\"vars\":null,\"rev\":9}");
    CHECK(!ls.ok && ls.rc == -1001, "a song.load that was running at the timeout: -1001 (got %d)", ls.rc);
    cached(&cs, &ck); CHECK(cs == S, "while it runs the cached song is still the old one");
    release(); h.host->setLoadTaskHook(nullptr);
    CHECK(h.host->call([](thunder_live*) { return 0; }, 20000) == 0, "the control thread is free again (the held song publish is done)");
    cached(&cs, &ck);
    CHECK(cs == S3 && ck == kitB, "-1001 then published: the cached song is the new one, the kit the patched one");
  }
  // ---- 7. "a kit slot per track" (vars.vtrk) arrives with the song, after the kit: the slots whose kind follows it are filled again; unchanged, nothing is
  {
    const std::string body = "\"layers\":[{\"type\":\"sine\",\"on\":true,\"level\":1,\"mode\":\"ADSR\",\"atk\":1,\"dec\":400,\"sus\":0.7,\"rel\":50}]}";
    std::string K2 = "{\"voices\":[", held = "\"held\":[";
    for (int i = 0; i < 20; i++) { K2 += (i ? "," : "") + std::string("{\"len\":") + (i == 9 ? "1.0" : "0.5") + "," + body; held += std::string(i ? "," : "") + (i == 2 || (i >= 8 && i != 9) ? "true" : "false"); }
    K2 += "]," + held + "]}";
    // track t plays chain t = phrase t: a note on every other row, OFF between (so a held pad is let go and a one-shot rings on). Instrument 0 is on pad 2, instrument 1 on pad 9; with a slot per track, track t plays pad 8 + t.
    std::string rows0, rows1;
    for (int y = 0; y < 8; y++) for (int t = 0; t < 2; t++) (t ? rows1 : rows0) += std::string(y ? "," : "") + (y % 2 ? "[200,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]" : "[48,-1,-1,-1,-1," + std::to_string(t) + ",-1,-1,-1,-1,-1,-1]");
    const std::string tune = "{\"v\":6,\"bpm\":120,\"lpb\":4,\"ntr\":16,\"song\":[[0,1]],\"chains\":[[[0,0]],[[1,0]]],\"plen\":[8,8],\"insts\":[{\"pad\":2,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0},{\"pad\":9,\"tsp\":0,\"slc\":0,\"sync\":0,\"mo\":0}],\"phrases\":[[" + rows0 + "],[" + rows1 + "]]}";
    auto song = [&](H& h, const char* vars) { return h.host->songLoad("{\"t\":\"song.load\",\"S\":" + tune + ",\"vars\":" + vars + ",\"rev\":1}").ok; };
    const char *on = "{\"vtrk\":true}", *off = "{\"vtrk\":false}";
    for (const bool first : {true, false}) {   // the setting the song brings: on, then (from on) off
      H late, early;
      CHECK(song(late, first ? off : on) && late.host->kitLoad(kitMsg(K2, 1)).ok, "the kit under the other setting");
      CHECK(song(early, first ? on : off) && early.host->kitLoad(kitMsg(K2, 1)).ok, "the kit under the wanted setting");
      CHECK(song(late, first ? on : off), "the song with the other setting"); collect(late); collect(early);
      const thunder_live_stats a = statsOf(late), b = statsOf(early);
      CHECK(a.pad_bytes_held == b.pad_bytes_held && a.pad_buffers == b.pad_buffers, "vtrk %d after the kit: the pads are those of a kit loaded under it (%llu / %llu bytes)", (int)first, (unsigned long long)a.pad_bytes_held, (unsigned long long)b.pad_bytes_held);
      const Played pa = play(late, TICKS), pb = play(early, TICKS);
      CHECK(rms(pb.audio) > 1e-4 && sameAudio(pa.audio, pb.audio), "vtrk %d after the kit: sounds as a kit loaded under it (rms %.5f vs %.5f)", (int)first, rms(pa.audio), rms(pb.audio));
      collect(late);
      const thunder_live_stats s0 = statsOf(late);
      CHECK(song(late, first ? on : off), "the same setting again");
      const thunder_live_stats s1 = statsOf(late);
      CHECK(s1.pad_buffers == s0.pad_buffers && s1.pad_bytes_held == s0.pad_bytes_held, "an unchanged setting fills nothing (%d -> %d buffers)", s0.pad_buffers, s1.pad_buffers);
      CHECK(song(late, first ? off : on), "changed back");
      CHECK(statsOf(late).pad_buffers == s1.pad_buffers + 2, "a changed setting fills slots 02 and 09 only (%d -> %d buffers, the old ones not yet collected)", s1.pad_buffers, statsOf(late).pad_buffers);
    }
    // the page's own pads are not overwritten by the shell's render, and a pad it removed stays removed; their kit entries still follow
    std::vector<float> mine(24000); for (size_t i = 0; i < mine.size(); i++) mine[i] = 0.5f * (float)std::sin((double)i * 0.03);
    H late, early;
    CHECK(late.host->kitLoad(kitMsg(K2, 1)).ok && song(early, on) && early.host->kitLoad(kitMsg(K2, 1)).ok, "kit.load, with and without a song");
    for (H* h : {&late, &early}) CHECK(h->host->padTake(9, reinterpret_cast<const uint8_t*>(mine.data()), nullptr, (int)mine.size(), 48000) == 0 && h->host->padRemove(2) == 0 && h->host->padsPublish() == 0, "the page puts slot 09 and removes slot 02");
    CHECK(song(late, on), "then the setting arrives"); collect(late); collect(early);
    CHECK(statsOf(late).pad_bytes_held == statsOf(early).pad_bytes_held && statsOf(late).pad_buffers == statsOf(early).pad_buffers, "the page's pads are left as the page made them (%d / %d buffers)", statsOf(late).pad_buffers, statsOf(early).pad_buffers);
    const Played pa = play(late, TICKS), pb = play(early, TICKS);
    CHECK(rms(pb.audio) > 1e-4 && sameAudio(pa.audio, pb.audio), "the page's pad has the new kit entry (rms %.5f vs %.5f)", rms(pa.audio), rms(pb.audio));
  }
  DONE("pad_set");
}
