// N2 H1b: the live host's event records (live.h section 8) as the bridge's JSON events (CORE-BRIDGE section 4), and a bounded queue the shell drains. No Android header.
//   CLOCK  -> {t:"clock", f, wallNs, sr, outLat, under, voices, dropped, fxLat}  (fxLat: frames, the core's latency_frames; CORE-BRIDGE 4: clock {f, wallNs, sr, outLat, under})
//   POS    -> {t:"pos", f, row, step, cr, bpm}                                 (CORE-BRIDGE 4: pos {f, row, pat, step}: the record has no `pat`; `cr` is the chain row, bpm the sequencer's)
//   ROWS / HELD -> {t:"rows"|"held", f, evs:[{tr,row,cr,step,phrase}]}         (rows {f, evs}; held is an ADDITION: the exact-stop report)
//   METERS -> {t:"meters", seq, at, a:[70 floats]}                              (CORE-BRIDGE 6.8, as fixed by U13)
//   FXLVL  -> {t:"fx.lvl", seq, f, tr, a:[8]} (M4: linear peaks);  FXDYN -> {t:"fx.dyn", seq, f, tr, d:[[slot, "type", red, in, out], ...]} (M4: dB as the core gives them, -180 = silence; type = thunder_fx_type_name)
//   CHLVL  -> {t:"ch.lvl", seq, f, tr, in:[l,r], out:[l,r]} (M3: linear peaks of the track's chains node, before and after it)
//   SONG   -> {t:"song", rev, f}                                                (CORE-BRIDGE 6.3: the audio thread reads snapshot `rev` from frame f)
//   ERROR  -> {t:"err", where, msg, code, fatal, value, f}                      (CORE-BRIDGE 4: err {where, msg, fatal})
//   ADDITIONS the page may ignore (unknown types are ignored: CORE-BRIDGE 2): STATE -> {t:"state", state:"playing"|"stopped"|"ended", arg, f}; PADS -> {t:"pads", id, f}; LATE -> {t:"late", ...}; fit -> songfit.h.
//   ML: fx.tel {t:"fx.tel", tr, slot, pt, seq, sr, lat, lost, t64, rings:[{k, pos, d64}]}: one report of a watched pump slot (thunder_live_fx_tel_poll, not a live record): t64 / d64 are the float32
//   ML-3d: fx.state {t:"fx.state", tr, slot, pt, key:"analysis", text}: what pump MASTER learned (thunder_live_fx_state_poll), for the song's pst.
//   snapshot and the feed's new samples as base64 (little-endian float32, exact); the page decodes them (docs/port/MASTER-LEARN-NATIVE.md).
//   SCOPE  -> {t:"scope", seq, f, sr, n, lapped, b} (n1/spectrum-tap: thunder_live_scope_poll, not a live record; b = base64 float32 mono window; docs/port/SCOPE-TAP.md)
//   n1/chains-readouts: chains.tel {t:"chains.tel", seq, tr, nodes, dropped, mismatch, mods:[[id, param, value]], shows:[[id, [values]]], jacks:[[id, "out"|"in", port, peak]], byp:[id]}: one frame of the chains screen's live read-outs (thunder_live_chains_tel_poll, not a live record; docs/port/CHAINS-TELEMETRY.md).
//   C4: chains.resample.chunk {t, rid, c, off, n, b} then chains.resample {t, rid, tr, id, n, sr, bars, tempo, pad, slices, dropped}: one Resample take (thunder_live_resample_poll; see resampleToJson).
// `f` is a HOST frame (live.h TIME); the page maps it to its clock with the CLOCK events.
#ifndef TPA_LIVE_EVENTS_H
#define TPA_LIVE_EVENTS_H

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace tpa {

// One record (`bytes` long, starting at its thunder_live_ev_head) as JSON; false for a record this version does not forward (an unknown type, a short record).
bool eventToJson(const unsigned char* rec, int bytes, std::string* out);

// ML: one pump-window report as the fx.tel event (`t`: h.n_t floats, `rings`: the feeds' samples one after another, h.ring_n[k] each).
std::string fxTelToJson(const void* hdr /* thunder_live_fx_tel */, const float* t, const float* rings);
// ML-3d: what pump MASTER learned, as {t:"fx.state", tr, slot, pt, key, text} (thunder_live_fx_state_poll; the text JSON-escaped).
std::string fxStateToJson(const void* hdr /* thunder_live_fx_state */, const char* text);
// n1/spectrum-tap (live.h 11): one master window (thunder_live_scope_poll) as {t:"scope", seq, f, sr, n, lapped, b} (b: base64 of n little-endian float32, mono (L + R) / 2, oldest first). Non-critical.
std::string scopeToJson(const void* hdr /* thunder_live_scope */, const float* mono);
// n1/track-analysers (live.h 11b): one track window (thunder_live_track_scope_poll) as {t:"scope", tr, seq, f, sr, n, lapped, b}: the master event with `tr` (the track, 0..31) added.
std::string trackScopeToJson(const void* hdr /* thunder_live_tscope */, const float* mono);
// n1/chains-readouts: one chains telemetry frame (live.h section 11) as the chains.tel event: the worklet's {mods, shows, jacks, byp} in its shapes (docs/port/CHAINS-TELEMETRY.md).
std::string chainsTelToJson(const void* frame /* thunder_live_chtel_frame */);
// C4 (live.h 6c): one Resample take (thunder_live_resample_poll) as the events the page needs to rebuild the worklet's {op:'resample', value}: first the audio, `chains.resample.chunk`
// {rid, c (0 Left, 1 Right), off, n, b (base64 of little-endian float32, exact)} in pieces of kResampleChunk frames (as take.chunk: 1 MiB of floats), Left's then Right's; then `chains.resample`
// {rid, tr, id, n, sr, bars, tempo, pad, slices, dropped}, which closes the take: the page builds value = {id, L, R, sr, bars, tempo, pad, slices, track: tr} and calls resampleIn(value). All of them critical.
constexpr int kResampleChunk = 262144;
void resampleToJson(const void* hdr /* thunder_live_resample */, const float* L, const float* R, int64_t rid, std::vector<std::string>* out);

class EventQueue {
 public:
  explicit EventQueue(size_t cap = 512) : cap_(cap) {}
  // Pushes one JSON object. A full queue drops the oldest NON-critical entry (clock, pos, rows, meters, late); a critical one (state, held, song, pads, err) is dropped only when the queue holds nothing else.
  void push(std::string json, bool critical);
  // Everything queued as JSON objects joined by newlines ("a\nb\nc"), or "" when empty. Counts what was dropped.
  std::string drain();
  size_t dropped() const { std::lock_guard<std::mutex> g(m_); return dropped_; }
 private:
  struct E { std::string s; bool crit; };
  mutable std::mutex m_;
  std::deque<E> q_;
  size_t cap_, dropped_ = 0;
};

bool eventIsCritical(int type);
// N4: the same for a whole record: the player's depends on its state.
bool recordIsCritical(const unsigned char* r, int bytes);

}  // namespace tpa
#endif
