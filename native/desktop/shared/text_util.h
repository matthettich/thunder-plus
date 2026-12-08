// H6: small text helpers shared by the shell library: base64 (the desktop `put` and file bytes cross the web view as text), and JSON string escaping for the replies and events the shell writes.
#ifndef TPD_TEXT_UTIL_H
#define TPD_TEXT_UTIL_H

#include <cmath>
#include <cstdint>
#include <string>

namespace tpd {

std::string base64Encode(const uint8_t* p, size_t n);
// Lenient: whitespace skipped, padding optional. false on a character that is not base64.
bool base64Decode(const std::string& s, std::string* out);
// A JSON string literal (quotes included) for UTF-8 text: ", \, control characters escaped; bytes >= 0x80 pass through.
std::string jsonQuote(const std::string& s);
inline std::string jsonQuote(const char* s) { return jsonQuote(std::string(s)); }
// SAME FILES ON EVERY BUILD (the owner's gate, 30 Nov). The web app reads a picked file with File.text(): the WHATWG UTF-8 decode, which drops a leading byte-order mark and turns every invalid sequence into U+FFFD.
// The shells read files as bytes, so a .thunder with a BOM failed JSON.parse in the page ("Not a Thunder project") and one with a bad byte could not even cross into the page on the Mac (NSString from invalid UTF-8 is nil).
// textAsWebReads: the exact text File.text() would give (unchanged bytes when the file is valid UTF-8 with no BOM).
std::string textAsWebReads(const std::string& bytes);
// The other direction: the page's text reaches the shell as JSON, whose parser writes a lone surrogate (\ud800 with no partner) as WTF-8 (ED A0..BF xx). A browser writing the same string to a file (Blob) writes
// U+FFFD for it. utf8AsWebWrites replaces each such 3-byte group with EF BF BD; everything else is copied as it is.
std::string utf8AsWebWrites(const std::string& wtf8);
// NAT-019: a JSON / page number as an integer only when it is finite, integral and a safe JS integer (|d| <= 2^53 - 1), so the cast
// can never be undefined behaviour (NaN, inf and 1e30 are refused, not cast). Callers check their own narrower range after it.
inline bool safeInt(double d, int64_t* out) {
  if (!std::isfinite(d) || d != std::trunc(d) || d < -9007199254740991.0 || d > 9007199254740991.0) return false;
  *out = (int64_t)d; return true;
}

}  // namespace tpd
#endif
