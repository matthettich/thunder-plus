#include "window_state.h"

#include <cstdio>
#include <sstream>

namespace tpd {

WindowTitle windowTitleFromPage(const std::string& in, bool keepDot) {
  WindowTitle r; std::string t = in;
  // trim ASCII white space
  size_t a = 0, b = t.size(); while (a < b && (t[a] == ' ' || t[a] == '\t' || t[a] == '\n' || t[a] == '\r')) a++; while (b > a && (t[b - 1] == ' ' || t[b - 1] == '\t' || t[b - 1] == '\n' || t[b - 1] == '\r')) b--;
  t = t.substr(a, b - a);
  static const std::string kDot = "\xE2\x80\xA2";   // U+2022, the page's unsaved mark
  if (t.compare(0, kDot.size(), kDot) == 0) {
    r.edited = true;
    if (!keepDot) { t.erase(0, kDot.size()); size_t k = 0; while (k < t.size() && t[k] == ' ') k++; t.erase(0, k); }
  }
  for (auto& c : t) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
  if (t.empty() || (keepDot && r.edited && t.find_first_not_of(" ", kDot.size()) == std::string::npos)) t = r.edited && keepDot ? kDot + " Thunder Plus" : "Thunder Plus";
  if (t.size() > 256) { size_t n = 256; while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) n--; t.resize(n); }
  r.text = t;
  return r;
}

std::string boundsEncode(const WindowBounds& b) {
  char s[96]; std::snprintf(s, sizeof s, "%d %d %d %d %d\n", b.x, b.y, b.w, b.h, b.maximized ? 1 : 0); return s;
}

bool boundsDecode(const std::string& text, WindowBounds* out) {
  std::istringstream in(text); long long x, y, w, h, m;
  if (!(in >> x >> y >> w >> h >> m)) return false;
  std::string rest; if (in >> rest) return false;
  if (w < 380 || h < 500 || w > 32000 || h > 32000 || x < -32000 || y < -32000 || x > 32000 || y > 32000 || (m != 0 && m != 1)) return false;
  if (out) { out->x = (int)x; out->y = (int)y; out->w = (int)w; out->h = (int)h; out->maximized = m == 1; }
  return true;
}

}  // namespace tpd
