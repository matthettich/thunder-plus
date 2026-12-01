#include "text_util.h"

#include <cstdio>

namespace tpd {

static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64Encode(const uint8_t* p, size_t n) {
  std::string o; o.reserve((n + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < n; i += 3) {
    const uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8 | p[i + 2];
    o += kB64[v >> 18 & 63]; o += kB64[v >> 12 & 63]; o += kB64[v >> 6 & 63]; o += kB64[v & 63];
  }
  if (i + 1 == n) { const uint32_t v = (uint32_t)p[i] << 16; o += kB64[v >> 18 & 63]; o += kB64[v >> 12 & 63]; o += "=="; }
  else if (i + 2 == n) { const uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8; o += kB64[v >> 18 & 63]; o += kB64[v >> 12 & 63]; o += kB64[v >> 6 & 63]; o += '='; }
  return o;
}

bool base64Decode(const std::string& s, std::string* out) {
  out->clear(); out->reserve(s.size() / 4 * 3);
  uint32_t acc = 0; int bits = 0;
  for (char c : s) {
    int v;
    if (c >= 'A' && c <= 'Z') v = c - 'A'; else if (c >= 'a' && c <= 'z') v = c - 'a' + 26; else if (c >= '0' && c <= '9') v = c - '0' + 52;
    else if (c == '+') v = 62; else if (c == '/') v = 63; else if (c == '=' || c == ' ' || c == '\n' || c == '\r' || c == '\t') continue; else return false;
    acc = acc << 6 | (uint32_t)v; bits += 6;
    if (bits >= 8) { bits -= 8; out->push_back((char)(acc >> bits & 0xff)); }
  }
  return true;
}

std::string jsonQuote(const std::string& s) {
  std::string o; o.reserve(s.size() + 2); o += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
      default: if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += (char)c;
    }
  }
  o += '"'; return o;
}

std::string textAsWebReads(const std::string& in) {
  size_t i = (in.size() >= 3 && (unsigned char)in[0] == 0xEF && (unsigned char)in[1] == 0xBB && (unsigned char)in[2] == 0xBF) ? 3 : 0;
  const size_t start = i, n = in.size();
  // fast path: valid UTF-8 (the normal case) is returned as it is, minus the BOM
  { size_t k = i; bool ok = true;
    while (k < n) {
      const unsigned char b = (unsigned char)in[k];
      if (b < 0x80) { k++; continue; }
      int need; unsigned char lo = 0x80, hi = 0xBF;
      if (b >= 0xC2 && b <= 0xDF) need = 1;
      else if (b >= 0xE0 && b <= 0xEF) { need = 2; if (b == 0xE0) lo = 0xA0; if (b == 0xED) hi = 0x9F; }
      else if (b >= 0xF0 && b <= 0xF4) { need = 3; if (b == 0xF0) lo = 0x90; if (b == 0xF4) hi = 0x8F; }
      else { ok = false; break; }
      if (k + (size_t)need >= n) { ok = false; break; }   // the sequence runs past the end
      const unsigned char c1 = (unsigned char)in[k + 1]; if (c1 < lo || c1 > hi) { ok = false; break; }
      for (int j = 2; j <= need; j++) { const unsigned char c = (unsigned char)in[k + (size_t)j]; if (c < 0x80 || c > 0xBF) { ok = false; break; } }
      if (!ok) break;
      k += (size_t)need + 1;
    }
    if (ok) return start ? in.substr(start) : in; }
  // the WHATWG decoder (Encoding standard, "UTF-8 decoder"), copying the bytes of each valid sequence and writing EF BF BD for each error
  static const char kRep[] = "\xEF\xBF\xBD";
  std::string o; o.reserve(n - start + 16);
  int needed = 0, seen = 0; unsigned char lower = 0x80, upper = 0xBF; size_t seqStart = 0;
  while (i < n) {
    const unsigned char b = (unsigned char)in[i];
    if (needed == 0) {
      if (b < 0x80) o.push_back((char)b);
      else if (b >= 0xC2 && b <= 0xDF) { needed = 1; seqStart = i; }
      else if (b >= 0xE0 && b <= 0xEF) { if (b == 0xE0) lower = 0xA0; if (b == 0xED) upper = 0x9F; needed = 2; seqStart = i; }
      else if (b >= 0xF0 && b <= 0xF4) { if (b == 0xF0) lower = 0x90; if (b == 0xF4) upper = 0x8F; needed = 3; seqStart = i; }
      else o.append(kRep, 3);
      i++; continue;
    }
    if (b < lower || b > upper) { needed = seen = 0; lower = 0x80; upper = 0xBF; o.append(kRep, 3); continue; }   // the byte is read again as the start of something new
    lower = 0x80; upper = 0xBF; seen++; i++;
    if (seen == needed) { o.append(in, seqStart, i - seqStart); needed = seen = 0; }
  }
  if (needed) o.append(kRep, 3);
  return o;
}

std::string utf8AsWebWrites(const std::string& s) {
  size_t k = s.find('\xED');
  if (k == std::string::npos) return s;
  std::string o; o.reserve(s.size());
  size_t from = 0;
  for (; k != std::string::npos; k = s.find('\xED', k + 1)) {
    if (k + 2 < s.size() && (unsigned char)s[k + 1] >= 0xA0 && (unsigned char)s[k + 1] <= 0xBF && (unsigned char)s[k + 2] >= 0x80 && (unsigned char)s[k + 2] <= 0xBF) {
      o.append(s, from, k - from); o.append("\xEF\xBF\xBD", 3); from = k + 3; k += 2;
    }
  }
  o.append(s, from, std::string::npos);
  return o;
}

}  // namespace tpd
