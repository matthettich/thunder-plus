// A layer's sample as a saved project carries it (index.html smpToJSON / smpFromJSON): {sr, b64[, b64r]}, b64 = base64 of 16-bit little-endian PCM, b64r the right channel of a stereo sample.
// The decode is the page's smpUnB64 (value / 32767, as float32). Strict and bounded: only what btoa writes is taken (padded, no white space, zero spare bits), an even number of bytes, at most
// kMaxSampleFrames a side; the size is checked before anything is allocated. Header only: the pad filler is compiled by hosts that list their own sources.
#ifndef THUNDER_ENGINE_SAMPLE_B64_H
#define THUNDER_ENGINE_SAMPLE_B64_H
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <string_view>
#include <vector>

#include "rt/json.h"

namespace thunder {

constexpr size_t kMaxSampleFrames = 300u * 96000u;   // index.html SMP_MAX (300 s) at 96 kHz

struct SavedSample { std::vector<float> l, r; double sr = 48000; };   // l empty: there is no sample here; r empty: mono

// nullptr and `out` filled, or why the text is refused (`out` then empty). An empty text is refused.
inline const char* sample_b64_decode(std::string_view s, std::vector<float>& out, size_t maxFrames = kMaxSampleFrames) {
  out.clear();
  const size_t n = s.size();
  if (n == 0 || n % 4 != 0) return "not base64";
  const size_t pad = s[n - 1] != '=' ? 0 : s[n - 2] != '=' ? 1 : 2;
  const size_t bytes = n / 4 * 3 - pad;
  if (bytes / 2 > maxFrames) return "too long";
  if (bytes % 2 != 0) return "not 16-bit audio (an odd number of bytes)";
  try { out.resize(bytes / 2); } catch (const std::bad_alloc&) { return "out of memory"; }
  uint32_t acc = 0; int bits = 0; size_t k = 0; unsigned lo = 0;
  for (size_t i = 0; i < n - pad; i++) {
    const char c = s[i];
    const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) { out.clear(); return "not base64"; }
    acc = (acc << 6) | (uint32_t)v; bits += 6;
    if (bits >= 8) {
      bits -= 8; const unsigned byte = (acc >> bits) & 0xFFu;
      if ((k & 1u) == 0) lo = byte;
      else { const unsigned u = lo | (byte << 8); const int x = u >= 0x8000u ? (int)u - 0x10000 : (int)u; out[k / 2] = (float)((double)x / 32767.0); }
      k++;
    }
  }
  if (acc & ((1u << bits) - 1u)) { out.clear(); return "not base64"; }
  return nullptr;
}

// The `sample` member of a layer. nullptr: `out` holds the sound, or is empty because there is none (no object, or no b64: the page's smpFromJSON). Else why it is refused (`out` empty).
// sr: absent / null / 0 is 48000, as the page's `j.sr || 48000`.
inline const char* saved_sample_read(Json sm, SavedSample& out, size_t maxFrames = kMaxSampleFrames) {
  out = SavedSample();
  if (!sm.isObj()) return nullptr;
  auto none = [](Json v) { return v.missing() || v.isNull() || (v.isStr() && v.asStr().empty()) || (v.isBool() && !v.asBool()); };
  const Json b = sm.get("b64"), br = sm.get("b64r"), sr = sm.get("sr");
  if (none(b)) return nullptr;
  if (!b.isStr() || !(none(br) || br.isStr())) return "not base64";
  if (!(none(sr) || (sr.isNum() && sr.asNum() == 0))) {
    if (!(sr.isNum() && std::isfinite(sr.asNum()) && sr.asNum() > 0 && sr.asNum() <= 1e7)) return "bad sample rate";
    out.sr = sr.asNum();
  }
  const char* e = sample_b64_decode(b.asStr(), out.l, maxFrames);
  if (!e && !none(br)) e = sample_b64_decode(br.asStr(), out.r, maxFrames);
  if (e) out = SavedSample();
  return e;
}

}  // namespace thunder
#endif
