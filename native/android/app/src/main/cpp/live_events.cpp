// N2 H1b: see live_events.h.
#include "live_events.h"

#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "thunder/live.h"

namespace tpa {

namespace {
void ap(std::string* o, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void ap(std::string* o, const char* fmt, ...) {
  char b[256]; va_list a; va_start(a, fmt); int n = std::vsnprintf(b, sizeof b, fmt, a); va_end(a);
  if (n > 0) o->append(b, (size_t)(n < (int)sizeof b ? n : (int)sizeof b - 1));
}
const char* whereName(int w) {
  switch (w) { case THUNDER_LIVE_WHERE_CMD: return "cmd"; case THUNDER_LIVE_WHERE_SESSION: return "session"; case THUNDER_LIVE_WHERE_REANCHOR: return "reanchor";
    case THUNDER_LIVE_WHERE_MIDI: return "midi"; case THUNDER_LIVE_WHERE_VOICES: return "voices"; case THUNDER_LIVE_WHERE_FATAL: return "fatal"; default: return "unknown"; }
}
template <class T> bool take(const unsigned char* r, int bytes, T* out) { if (bytes < (int)sizeof(T)) return false; std::memcpy(out, r, sizeof(T)); return true; }
}  // namespace

namespace {
void b64(std::string* o, const float* f, int n) {   // little-endian float32 bytes (every shell's target is little-endian), RFC 4648 with padding
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const unsigned char* b = reinterpret_cast<const unsigned char*>(f); const size_t len = (size_t)(n > 0 ? n : 0) * 4; o->reserve(o->size() + (len + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 3 <= len; i += 3) { const unsigned v = (unsigned)b[i] << 16 | (unsigned)b[i + 1] << 8 | b[i + 2]; o->push_back(A[v >> 18]); o->push_back(A[(v >> 12) & 63]); o->push_back(A[(v >> 6) & 63]); o->push_back(A[v & 63]); }
  if (len - i == 1) { const unsigned v = (unsigned)b[i] << 16; o->push_back(A[v >> 18]); o->push_back(A[(v >> 12) & 63]); o->append("=="); }
  else if (len - i == 2) { const unsigned v = (unsigned)b[i] << 16 | (unsigned)b[i + 1] << 8; o->push_back(A[v >> 18]); o->push_back(A[(v >> 12) & 63]); o->push_back(A[(v >> 6) & 63]); o->push_back('='); }
}
}  // namespace

std::string fxTelToJson(const void* hp, const float* t, const float* rings) {
  thunder_live_fx_tel h; std::memcpy(&h, hp, sizeof h);
  std::string o; o.reserve(256 + (size_t)h.n_t * 6);
  ap(&o, "{\"t\":\"fx.tel\",\"tr\":%d,\"slot\":%d,\"pt\":%d,\"seq\":%u,\"sr\":%.17g,\"lat\":%d,\"lost\":%u,\"t64\":\"", h.track, h.slot, h.pump_type, h.seq, h.sr, h.lat, h.ring_lost);
  b64(&o, t, h.n_t); o += "\",\"rings\":[";
  int at = 0; bool first = true;
  for (int k = 0; k < THUNDER_LIVE_FXTEL_RINGS && k < h.n_rings; k++) {
    if (!first) o += ','; first = false;
    ap(&o, "{\"k\":%d,\"pos\":%u,\"d64\":\"", k, h.ring_pos[k]); b64(&o, rings + at, h.ring_n[k]); o += "\"}"; at += h.ring_n[k];
  }
  o += "]}";
  return o;
}

std::string scopeToJson(const void* hp, const float* mono) {   // n1/spectrum-tap: {t:"scope", seq, f, sr, n, lapped, b}: b = base64 of n little-endian float32, the master's mono mix, oldest first (docs/port/SCOPE-TAP.md)
  thunder_live_scope h; std::memcpy(&h, hp, sizeof h);
  const int n = h.frames < 0 ? 0 : h.frames > THUNDER_LIVE_SCOPE_MAX_FRAMES ? THUNDER_LIVE_SCOPE_MAX_FRAMES : h.frames;
  std::string o; o.reserve(160 + (size_t)n * 6);
  ap(&o, "{\"t\":\"scope\",\"seq\":%u,\"f\":%lld,\"sr\":%d,\"n\":%d,\"lapped\":%u,\"b\":\"", h.seq, (long long)h.f, h.sr, n, h.lapped);
  b64(&o, mono, n); o += "\"}";
  return o;
}

std::string trackScopeToJson(const void* hp, const float* mono) {   // n1/track-analysers: {t:"scope", tr, seq, f, sr, n, lapped, b}
  thunder_live_tscope h; std::memcpy(&h, hp, sizeof h);
  const int n = h.frames < 0 ? 0 : h.frames > THUNDER_LIVE_TSCOPE_MAX_FRAMES ? THUNDER_LIVE_TSCOPE_MAX_FRAMES : h.frames;
  std::string o; o.reserve(180 + (size_t)n * 6);
  ap(&o, "{\"t\":\"scope\",\"tr\":%d,\"seq\":%u,\"f\":%lld,\"sr\":%d,\"n\":%d,\"lapped\":%u,\"b\":\"", h.track, h.seq, (long long)h.f, h.sr, n, h.lapped);
  b64(&o, mono, n); o += "\"}";
  return o;
}

void resampleToJson(const void* hp, const float* L, const float* R, int64_t rid, std::vector<std::string>* out) {
  thunder_live_resample h; std::memcpy(&h, hp, sizeof h); h.id[sizeof h.id - 1] = 0;
  const int n = h.frames > 0 ? h.frames : 0;
  for (int c = 0; c < 2; c++)
    for (int off = 0; off < n; off += kResampleChunk) {
      const int k = n - off < kResampleChunk ? n - off : kResampleChunk;
      std::string o; o.reserve(96 + (size_t)k * 16 / 3);
      ap(&o, "{\"t\":\"chains.resample.chunk\",\"rid\":%lld,\"c\":%d,\"off\":%d,\"n\":%d,\"b\":\"", (long long)rid, c, off, k); b64(&o, (c ? R : L) + off, k); o += "\"}";
      out->push_back(std::move(o));
    }
  std::string o; o.reserve(256);
  ap(&o, "{\"t\":\"chains.resample\",\"rid\":%lld,\"tr\":%d,\"id\":\"", (long long)rid, h.track);
  for (const char* c = h.id; *c; c++) { const unsigned char u = (unsigned char)*c; if (u == '"' || u == '\\') { o += '\\'; o += (char)u; } else if (u < 0x20 || u > 0x7e) ap(&o, "\\u%04x", u); else o += (char)u; }
  ap(&o, "\",\"n\":%d,\"sr\":%.17g,\"bars\":%d,\"tempo\":%.17g,\"pad\":%d,\"slices\":%d,\"dropped\":%u}", n, h.sr, h.bars, h.tempo, h.pad, h.slices, h.dropped);
  out->push_back(std::move(o));
}

std::string fxStateToJson(const void* hp, const char* text) {
  thunder_live_fx_state h; std::memcpy(&h, hp, sizeof h); h.key[sizeof h.key - 1] = 0;
  std::string o; o.reserve(96 + (size_t)(h.len > 0 ? h.len : 0));
  ap(&o, "{\"t\":\"fx.state\",\"tr\":%d,\"slot\":%d,\"pt\":%d,\"key\":\"", h.track, h.slot, h.pump_type);
  for (const char* c = h.key; *c; c++) if (std::isalnum((unsigned char)*c)) o += *c;
  o += "\",\"text\":\"";
  for (int i = 0; i < h.len && text[i]; i++) { const unsigned char c = (unsigned char)text[i]; if (c == '"' || c == '\\') { o += '\\'; o += (char)c; } else if (c < 0x20 || c > 0x7e) ap(&o, "\\u%04x", c); else o += (char)c; }
  o += "\"}";
  return o;
}

// n1/chains-scope: one value of a Scope picture as the worklet's show() writes it: v === v && v > -1e6 && v < 1e6 ? Math.round(v * 1000) / 1000 : 0, printed as JSON.stringify prints that number
// (a multiple of 0.001 below 1e6 prints as its decimal, trailing zeros dropped; -0 prints 0).
static void apThousandths(std::string* o, float f) {
  const double v = f;
  long long k = 0;
  if (v == v && v > -1e6 && v < 1e6) { const double x = v * 1000; double r = std::floor(x); if (x - r >= 0.5) r += 1; k = (long long)r; }   // Math.round: halves go up
  if (k == 0) { *o += '0'; return; }
  const unsigned long long a = (unsigned long long)(k < 0 ? -k : k); const unsigned long long ip = a / 1000, fp = a % 1000;
  if (!fp) { ap(o, "%s%llu", k < 0 ? "-" : "", ip); return; }
  char d[4] = {(char)('0' + fp / 100), (char)('0' + fp / 10 % 10), (char)('0' + fp % 10), 0}; if (d[2] == '0') { d[2] = 0; if (d[1] == '0') d[1] = 0; }
  ap(o, "%s%llu.%s", k < 0 ? "-" : "", ip, d);
}
// The shortest of %.15g / %.16g / %.17g that reads back as the same double (JSON.stringify's digits for the Time the worklet sends: 0.02, not 0.02000000000000000042).
static void apShortest(std::string* o, double v) {
  if (!std::isfinite(v)) { *o += '0'; return; }
  char b[40];
  for (int p = 15; p <= 17; p++) { std::snprintf(b, sizeof b, "%.*g", p, v); if (p == 17 || std::strtod(b, nullptr) == v) break; }
  *o += b;
}

std::string chainsTelToJson(const void* hp) {
  const thunder_live_chtel_frame& f = *static_cast<const thunder_live_chtel_frame*>(hp);
  auto esc = [](std::string* o, const char* c) { *o += '"'; for (; *c; c++) { const unsigned char u = (unsigned char)*c; if (u == '"' || u == '\\') { *o += '\\'; *o += (char)u; } else if (u < 0x20 || u > 0x7e) ap(o, "\\u%04x", u); else *o += (char)u; } *o += '"'; };
  auto fin = [](double x) { return std::isfinite(x) ? x : 0.0; };
  const int nm = f.n_mods < 0 ? 0 : f.n_mods > THUNDER_LIVE_CHTEL_MODS ? THUNDER_LIVE_CHTEL_MODS : f.n_mods;
  std::string o; o.reserve(256 + (size_t)f.n_pars * 48 + (size_t)f.n_shows * 64 + (size_t)(f.n_scopes > 0 ? f.n_scopes : 0) * 3200 + (size_t)f.n_jacks * 48 + (size_t)nm * 8);
  ap(&o, "{\"t\":\"chains.tel\",\"seq\":%u,\"tr\":%d,\"nodes\":%d,\"dropped\":%u,\"mismatch\":%u,\"mods\":[", f.seq, f.track, f.nodes, f.dropped, f.mismatch);
  bool first = true;
  for (int i = 0; i < f.n_pars && i < THUNDER_LIVE_CHTEL_PARS; i++) {
    const thunder_live_chtel_par& e = f.pars[i]; if (e.mod >= nm) continue;
    char nameBuf[sizeof e.name]; std::memcpy(nameBuf, e.name, sizeof nameBuf); nameBuf[sizeof nameBuf - 1] = 0;
    if (!first) o += ','; first = false;
    o += '['; esc(&o, f.mods[e.mod].id); o += ','; esc(&o, nameBuf); ap(&o, ",%.17g]", fin(e.v));
  }
  o += "],\"shows\":["; first = true;
  for (int i = 0; i < f.n_shows && i < THUNDER_LIVE_CHTEL_SHOWS; i++) {
    const thunder_live_chtel_show& e = f.shows[i]; if (e.mod >= nm) continue;
    if (!first) o += ','; first = false;
    o += '['; esc(&o, f.mods[e.mod].id); o += ",[";
    for (int k = 0; k < e.n && k < THUNDER_LIVE_CHTEL_SHOWV; k++) ap(&o, "%s%.9g", k ? "," : "", fin(e.v[k]));
    o += "]]";
  }
  // n1/chains-scope: the Scope pictures, after the other displays, in the worklet's show() shape [seq, hasB, lowA, highA, lowB, highB x 128, shown] (the page's paintShows draws a new seq only)
  for (int i = 0; i < f.n_scopes && i < THUNDER_LIVE_CHTEL_SCOPES; i++) {
    const thunder_live_chtel_scope& e = f.scopes[i]; if (e.mod >= nm) continue;
    if (!first) o += ',';
    first = false;
    o += '['; esc(&o, f.mods[e.mod].id); ap(&o, ",[%u,%d", e.seq, e.has_b ? 1 : 0);
    for (int k = 0; k < THUNDER_LIVE_CHTEL_SCOPEW * 4; k++) { o += ','; apThousandths(&o, e.v[k]); }
    o += ','; apShortest(&o, e.shown); o += "]]";
  }
  o += "],\"jacks\":["; first = true;
  for (int i = 0; i < f.n_jacks && i < THUNDER_LIVE_CHTEL_JACKS; i++) {
    const thunder_live_chtel_jack& e = f.jacks[i]; if (e.mod >= nm) continue;
    char portBuf[sizeof e.port]; std::memcpy(portBuf, e.port, sizeof portBuf); portBuf[sizeof portBuf - 1] = 0;
    if (!first) o += ','; first = false;
    o += '['; esc(&o, f.mods[e.mod].id); o += e.dir ? ",\"in\"," : ",\"out\","; esc(&o, portBuf); ap(&o, ",%.9g]", fin(e.peak));
  }
  o += "],\"byp\":["; first = true;
  for (int i = 0; i < nm; i++) { if (!(f.mods[i].flags & 1u) || !f.mods[i].id[0]) continue; if (!first) o += ','; first = false; esc(&o, f.mods[i].id); }
  o += "]}";
  return o;
}

bool eventIsCritical(int type) {
  return type == THUNDER_LIVE_EV_STATE || type == THUNDER_LIVE_EV_HELD || type == THUNDER_LIVE_EV_SONG || type == THUNDER_LIVE_EV_PADS || type == THUNDER_LIVE_EV_ERROR;
}

bool recordIsCritical(const unsigned char* r, int bytes) {   // N4: as eventIsCritical, and a player voice that ended, waits or was refused (its "playing" positions may be dropped: the next one follows)
  thunder_live_ev_head h;
  if (!take(r, bytes, &h)) return false;
  if (h.type != THUNDER_LIVE_EV_PLAYER) return eventIsCritical(h.type);
  thunder_live_ev_player p;
  return take(r, bytes, &p) && p.state != THUNDER_LIVE_PLAYER_PLAYING;
}

bool eventToJson(const unsigned char* r, int bytes, std::string* out) {
  thunder_live_ev_head h;
  if (!take(r, bytes, &h) || h.bytes > bytes) return false;
  out->clear();
  switch (h.type) {
    case THUNDER_LIVE_EV_CLOCK: { thunder_live_ev_clock c; if (!take(r, bytes, &c)) return false;
      ap(out, "{\"t\":\"clock\",\"f\":%lld,\"wallNs\":%lld,\"sr\":%d,\"outLat\":%d,\"under\":%u,\"voices\":%d,\"dropped\":%u,\"fxLat\":%d}", (long long)c.h.f, (long long)c.wall_ns, c.sr, c.out_lat, c.under, c.voices, c.evt_dropped, c.fx_lat); return true; }
    case THUNDER_LIVE_EV_POS: { thunder_live_ev_pos p; if (!take(r, bytes, &p)) return false;
      ap(out, "{\"t\":\"pos\",\"f\":%lld,\"row\":%d,\"step\":%d,\"cr\":%d,\"bpm\":%.1f}", (long long)p.h.f, p.row, p.step, p.cr, p.bpm10 / 10.0); return true; }
    case THUNDER_LIVE_EV_ROWS: case THUNDER_LIVE_EV_HELD: {
      thunder_live_ev_rows w; if (!take(r, bytes, &w)) return false;
      ap(out, "{\"t\":\"%s\",\"f\":%lld,\"evs\":[", h.type == THUNDER_LIVE_EV_ROWS ? "rows" : "held", (long long)w.h.f);
      int off = (int)sizeof w, first = 1;
      for (int t = 0; t < 33; t++) {
        if (!((w.valid >> t) & 1u)) continue;
        thunder_live_ev_rowent e; if (off + (int)sizeof e > bytes) return false;
        std::memcpy(&e, r + off, sizeof e); off += (int)sizeof e;
        ap(out, "%s{\"tr\":%d,\"row\":%d,\"cr\":%d,\"step\":%d,\"phrase\":%d}", first ? "" : ",", t, e.row, e.cr, e.step, e.phrase); first = 0;
      }
      out->append("]}"); return true; }
    case THUNDER_LIVE_EV_METERS: { thunder_live_ev_meters m; if (!take(r, bytes, &m)) return false;
      uint32_t cnt; std::memcpy(&cnt, &m.reserved[0], sizeof cnt);
      ap(out, "{\"t\":\"meters\",\"seq\":%u,\"at\":%lld,\"a\":[", cnt, (long long)m.h.f);
      for (int i = 0; i < THUNDER_LIVE_METER_FLOATS; i++) ap(out, "%s%.5g", i ? "," : "", (double)m.a[i]);
      out->append("]}"); return true; }
    case THUNDER_LIVE_EV_FXLVL: { thunder_live_ev_fxlvl v; if (!take(r, bytes, &v)) return false;   // M4: {t:"fx.lvl", seq, f, tr, a:[8]} (METERS-DESIGN 4.4; the page's onFxLvl): linear peaks, 0 for a slot that did not report
      if (v.track < 0 || v.track > 32) return false;
      ap(out, "{\"t\":\"fx.lvl\",\"seq\":%u,\"f\":%lld,\"tr\":%d,\"a\":[", v.h.seq, (long long)v.h.f, v.track);
      for (int k = 0; k < 8; k++) { double x = (double)v.lvl[k]; if (!(x > 0.0) || x > 1e30) x = 0.0; ap(out, "%s%.5g", k ? "," : "", x); }
      out->append("]}"); return true; }
    case THUNDER_LIVE_EV_CHLVL: { thunder_live_ev_chlvl v; if (!take(r, bytes, &v)) return false;   // M3: {t:"ch.lvl", seq, f, tr, in:[l,r], out:[l,r]}: linear peaks of the track's chains node, in = what goes in (after TRIM), out = what comes out
      if (v.track < 0 || v.track > 31) return false;
      auto pk = [](float x) { return (std::isfinite(x) && x > 0.f && x < 1e30f) ? (double)x : 0.0; };
      ap(out, "{\"t\":\"ch.lvl\",\"seq\":%u,\"f\":%lld,\"tr\":%d,\"in\":[%.5g,%.5g],\"out\":[%.5g,%.5g]}", v.h.seq, (long long)v.h.f, v.track, pk(v.in[0]), pk(v.in[1]), pk(v.out[0]), pk(v.out[1])); return true; }
    case THUNDER_LIVE_EV_MASTERM: { thunder_live_ev_masterm v; if (!take(r, bytes, &v)) return false;   // M2: {t:"master.lvl", seq, f, inPk, outPk, tp, inLu, outLu, comp, compIn, lim, load, sup:[48] | null}: the page's mstMeter object (same field names); peaks linear, the rest dB as the master worklet gives them (loudness -180 = none)
      auto lin = [](float x) { return (std::isfinite(x) && x > 0.f && x < 1e30f) ? (double)x : 0.0; };
      auto db = [](float x, double dflt) { return (std::isfinite(x) && x > -1000.f && x < 1000.f) ? (double)x : dflt; };
      ap(out, "{\"t\":\"master.lvl\",\"seq\":%u,\"f\":%lld,\"inPk\":%.5g,\"outPk\":%.5g,\"tp\":%.5g,", v.h.seq, (long long)v.h.f, lin(v.in_pk), lin(v.out_pk), lin(v.tp));   // (ap's buffer is 256 bytes: two calls)
      ap(out, "\"inLu\":%.3f,\"outLu\":%.3f,\"comp\":%.3f,\"compIn\":%.3f,\"lim\":%.3f,\"load\":%.4g,\"sup\":", db(v.in_lu, -180.0), db(v.out_lu, -180.0), db(v.comp, 0.0), db(v.comp_in, -200.0), db(v.lim, 0.0), lin(v.load));
      if (v.flags & 1u) { out->push_back('['); for (int b = 0; b < 48; b++) ap(out, "%s%.3f", b ? "," : "", db(v.sup[b], 0.0)); out->push_back(']'); } else out->append("null");
      out->push_back('}'); return true; }
    case THUNDER_LIVE_EV_NOTES: { thunder_live_ev_notes w; if (!take(r, bytes, &w)) return false;   // N1: {t:"notes", f, n, dropped, ev:[{df, tr, pad, ii, fl, v, rate, ofs, dur}]} (PADFLASH-DESIGN 3.1): one step's notes; df = the note's frame minus f; fl = THUNDER_LIVE_NF_* bits
      const int cnt = w.n > THUNDER_LIVE_NOTES_MAX ? THUNDER_LIVE_NOTES_MAX : w.n;
      auto fl = [](float x) { return std::isfinite(x) ? (double)x : 0.0; };
      ap(out, "{\"t\":\"notes\",\"f\":%lld,\"n\":%d,\"dropped\":%u,\"ev\":[", (long long)w.h.f, cnt, w.dropped);
      int off = (int)sizeof w;
      for (int i = 0; i < cnt; i++) {
        thunder_live_notent e; if (off + (int)sizeof e > bytes) return false;
        std::memcpy(&e, r + off, sizeof e); off += (int)sizeof e;
        ap(out, "%s{\"df\":%d,\"tr\":%d,\"pad\":%d,\"ii\":%d,\"fl\":%u,\"v\":%u,\"rate\":%.5g,\"ofs\":%.5g,\"dur\":%.5g}", i ? "," : "", e.df, e.track, e.pad, e.ii, (unsigned)e.flags, (unsigned)e.vel, fl(e.rate), fl(e.ofs), fl(e.dur));
      }
      out->append("]}"); return true; }
    case THUNDER_LIVE_EV_FXDYN: { thunder_live_ev_fxdyn v; if (!take(r, bytes, &v)) return false;   // M4: {t:"fx.dyn", seq, f, tr, d:[[slot, "type", red, in, out], ...]}: dB as the core gives them (-180 = silence); the type is the page's string
      if (v.track < 0 || v.track > 32) return false;
      ap(out, "{\"t\":\"fx.dyn\",\"seq\":%u,\"f\":%lld,\"tr\":%d,\"d\":[", v.h.seq, (long long)v.h.f, v.track);
      int n = v.n < 0 ? 0 : v.n > 8 ? 8 : v.n, first = 1;
      for (int i = 0; i < n; i++) {
        const thunder_live_ev_fxdyn_ent& e = v.ent[i];
        const char* nm = thunder_fx_type_name(e.type);
        if (e.slot < 0 || e.slot > 7 || !nm) continue;   // an entry the page could not match to a slot would be dropped by it anyway
        auto db = [](float x, double dflt) { return (std::isfinite(x) && x > -1000.f && x < 1000.f) ? (double)x : dflt; };
        ap(out, "%s[%d,\"%s\",%.3f,%.3f,%.3f]", first ? "" : ",", e.slot, nm, db(e.red_db, 0.0), db(e.in_db, -180.0), db(e.out_db, -180.0)); first = 0;
      }
      out->append("]}"); return true; }
    case THUNDER_LIVE_EV_STATE: { thunder_live_ev_state s; if (!take(r, bytes, &s)) return false;
      const char* n = s.state == THUNDER_LIVE_ST_PLAYING ? "playing" : s.state == THUNDER_LIVE_ST_STOPPED ? "stopped" : s.state == THUNDER_LIVE_ST_ENDED ? "ended" : "unknown";
      ap(out, "{\"t\":\"state\",\"state\":\"%s\",\"arg\":%d,\"f\":%lld}", n, s.arg, (long long)s.h.f); return true; }
    case THUNDER_LIVE_EV_SONG: { thunder_live_ev_song s; if (!take(r, bytes, &s)) return false; ap(out, "{\"t\":\"song\",\"rev\":%lld,\"f\":%lld}", (long long)s.rev, (long long)s.h.f); return true; }
    case THUNDER_LIVE_EV_PADS: { thunder_live_ev_pads s; if (!take(r, bytes, &s)) return false; ap(out, "{\"t\":\"pads\",\"id\":%lld,\"f\":%lld}", (long long)s.id, (long long)s.h.f); return true; }
    case THUNDER_LIVE_EV_ERROR: { thunder_live_ev_error e; if (!take(r, bytes, &e)) return false;
      ap(out, "{\"t\":\"err\",\"where\":\"%s\",\"msg\":\"%s code %d value %d\",\"code\":%d,\"fatal\":%s,\"value\":%d,\"f\":%lld}", whereName(e.where), whereName(e.where), e.code, e.value, e.code, e.fatal ? "true" : "false", e.value, (long long)e.h.f); return true; }
    case THUNDER_LIVE_EV_PLAYER: { thunder_live_ev_player p; if (!take(r, bytes, &p)) return false;   // N4: {t:"player.pos", voice, tag, st, f, pos, inc} (NOTE-ON-BRIDGE.md "The buffer player"); %.12g keeps a fraction at frame 28800000
      ap(out, "{\"t\":\"player.pos\",\"voice\":%d,\"tag\":%u,\"st\":%d,\"f\":%lld,\"pos\":%.12g,\"inc\":%.12g}", p.voice, p.tag, p.state, (long long)p.h.f, std::isfinite(p.pos) ? p.pos : 0.0, std::isfinite(p.inc) ? p.inc : 0.0); return true; }
    case THUNDER_LIVE_EV_DRYLVL: { thunder_live_ev_drylvl d; if (!take(r, bytes, &d)) return false;   // N1: {t:"dry.lvl", f, pk, voices, notes, noPad}
      ap(out, "{\"t\":\"dry.lvl\",\"f\":%lld,\"pk\":%.6g,\"voices\":%d,\"notes\":%u,\"noPad\":%u}", (long long)d.h.f, (double)(std::isfinite(d.pk) ? d.pk : 0.f), d.voices, d.notes, d.no_pad); return true; }
    case THUNDER_LIVE_EV_LATE: { thunder_live_ev_late l; if (!take(r, bytes, &l)) return false;
      ap(out, "{\"t\":\"late\",\"notesLate\":%u,\"midiLateNotes\":%u,\"midiLateTicks\":%u,\"runnerSkips\":%u,\"fxRemakes\":%u,\"f\":%lld}", l.notes_late, l.midi_late_notes, l.midi_late_ticks, l.runner_skips, l.fx_remakes, (long long)l.h.f); return true; }
    default: return false;
  }
}

void EventQueue::push(std::string json, bool critical) {
  std::lock_guard<std::mutex> g(m_);
  if (q_.size() >= cap_) {
    size_t i = 0; while (i < q_.size() && q_[i].crit) i++;
    if (i < q_.size()) { q_.erase(q_.begin() + (long)i); dropped_++; }
    else { dropped_++; return; }
  }
  q_.push_back({std::move(json), critical});
}

std::string EventQueue::drain() {
  std::lock_guard<std::mutex> g(m_);
  if (q_.empty()) return std::string();
  std::string o;   // one event per line: a JSON object never contains a raw newline (strings are escaped), so the shell splits on '\n' without parsing
  for (size_t i = 0; i < q_.size(); i++) { if (i) o += '\n'; o += q_[i].s; }
  q_.clear();
  return o;
}

}  // namespace tpa
