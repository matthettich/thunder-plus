#include "put_store.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "rt/json.h"
#include "text_util.h"

namespace tpd {

PutStore::PutStore(int64_t maxBytes, int64_t staleMs, std::function<int64_t()> clockMs) : maxBytes_(maxBytes), staleMs_(staleMs), clock_(std::move(clockMs)) {
  if (!clock_) clock_ = [] { return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
}

std::string PutStore::header(const std::string& text) {
  // NAT-023: a header that is refused for any reason arms nothing, so an earlier armed header cannot take the next ArrayBuffer.
  thunder::JsonDoc d;
  if (!d.parse(text) || !d.root().isObj()) { cur_ = Hdr(); return "put.header is not JSON"; }
  sweep();
  const bool stale = cur_.valid;
  Hdr h; h.valid = true;
  thunder::Json j = d.root();
  // NAT-019: every integer field is range-checked as a double BEFORE any cast (1e30 would be undefined behaviour). An absent key keeps its default; a present one must be whole and in range.
  auto bad = [&](const char* field) { cur_ = Hdr(); return std::string("put.header: ") + field + " is not a whole number in range"; };
  auto readInt = [&](const char* key, int64_t def, int64_t lo, int64_t hi, int64_t* out) {
    thunder::Json v = j.get(key);
    if (!v.isNum()) { *out = def; return true; }
    int64_t x;
    if (!safeInt(v.asNum(), &x) || x < lo || x > hi) return false;
    *out = x; return true;
  };
  int64_t pid, id, c, n, ch, frames;
  if (!readInt("pid", -1, INT32_MIN, INT32_MAX, &pid)) return bad("pid");
  if (!readInt("id", -1, INT32_MIN, INT32_MAX, &id)) return bad("id");
  if (!readInt("c", 0, INT32_MIN, INT32_MAX, &c)) return bad("c");
  if (!readInt("n", 0, -9007199254740991LL, 9007199254740991LL, &n)) return bad("n");
  if (!readInt("ch", 1, INT32_MIN, INT32_MAX, &ch)) return bad("ch");
  h.hasFrames = j.get("frames").isNum();
  if (!readInt("frames", n, -9007199254740991LL, 9007199254740991LL, &frames)) return bad("frames");
  h.pid = (int)pid; h.id = (int)id; h.c = (int)c; h.n = n; h.ch = (int)ch; h.frames = frames;
  h.o = j.num("o", 0);
  h.last = j.boolean("last", false); h.sr = j.num("sr", -1);
  cur_ = h;
  return stale ? "put.header while a chunk is still expected (the earlier header is dropped)" : "";
}

std::pair<std::string, int> PutStore::chunk(const uint8_t* bytes, size_t nb) {
  if (!cur_.valid) return {"an ArrayBuffer without a put.header", -1};
  const Hdr h = cur_; cur_ = Hdr();
  sweep();
  lastPid_ = h.pid;
  if (h.id < 0 || h.pid < 0) return {"put.header without id / pid", -1};
  auto fail = [&](const char* m) { dropPid(h.pid); return std::make_pair(std::string(m), -1); };
  if ((nb & 3) != 0) return fail("put chunk is not whole floats");
  auto it = parts_.find(h.pid);
  if (it == parts_.end()) {
    if (h.ch < 1 || h.ch > 2) return {"put: ch must be 1 or 2", -1};
    if (!(h.sr >= 1 && h.sr <= 1e6)) return {"put.header without a sample rate (sr)", -1};
    if (h.n <= 0 || h.n > 0x7fffffff / 4) return {"put.header n out of range", -1};
    if (h.frames != h.n) return {"put: frames and n disagree", -1};
    const int64_t need = h.n * 4 * h.ch;
    if (held_ + need > maxBytes_) return {"put: too much audio held", -1};
    Pending p; p.pid = h.pid; p.id = h.id; p.ch = h.ch; p.frames = (int)h.n; p.sr = h.sr; p.born = clock_();
    p.data.assign((size_t)h.ch, std::vector<uint8_t>((size_t)h.n * 4));
    p.got.assign((size_t)h.ch, std::map<int64_t, int64_t>());
    it = parts_.emplace(h.pid, std::move(p)).first; held_ += need;
  } else if (it->second.id != h.id) return fail("put: pid was started for another id");
  Pending& p = it->second;
  if (h.c < 0 || h.c >= p.ch) return fail("put: channel out of range");
  // NAT-043/024: the offset is page-supplied. Validate it as a double (NaN, inf, negative and fractional values are refused) and compare in FLOAT units
  // against the frame count BEFORE any multiply, so nothing can wrap; the byte offset is computed only once the range is proven.
  if (!(h.o >= 0 && h.o <= (double)p.frames && h.o == std::floor(h.o))) return fail("put: chunk offset out of range");
  const int64_t off = (int64_t)h.o, nf = (int64_t)(nb / 4);
  if (off > (int64_t)p.frames || nf > (int64_t)p.frames - off) return fail("put: chunk past the end of the buffer");
  if (nb) std::memcpy(p.data[(size_t)h.c].data() + (size_t)off * 4, bytes, nb);
  if (nb) addRange(p.got[(size_t)h.c], off, off + nf);
  if (h.last) {
    for (int k = 0; k < p.ch; k++) if (!(p.got[(size_t)k].size() == 1 && p.got[(size_t)k].begin()->first == 0 && p.got[(size_t)k].begin()->second == p.frames)) return fail("put: incomplete (a channel has missing floats)");
    Buf b; b.id = p.id; b.sr = p.sr; b.ch = p.ch; b.frames = p.frames; b.data = std::move(p.data);
    const int id = p.id;
    parts_.erase(it);
    free(id);   // a new put under the same id replaces the old
    done_[id] = std::move(b);
    return {"", id};
  }
  return {"", -1};
}

void PutStore::addRange(std::map<int64_t, int64_t>& r, int64_t a, int64_t b) {
  if (b <= a) return;
  auto it = r.upper_bound(a);                       // first interval starting after a
  if (it != r.begin()) { auto pv = std::prev(it); if (pv->second >= a) { a = pv->first; if (pv->second > b) b = pv->second; it = r.erase(pv); } }   // the one before touches or overlaps: absorb it
  while (it != r.end() && it->first <= b) { if (it->second > b) b = it->second; it = r.erase(it); }                                              // every later one that starts inside or touching
  r.emplace(a, b);
}

void PutStore::dropPid(int pid) { auto it = parts_.find(pid); if (it != parts_.end()) { held_ -= it->second.bytes(); parts_.erase(it); } }

int PutStore::sweep(bool force) {
  const int64_t now = clock_(); int n = 0;
  for (auto it = parts_.begin(); it != parts_.end();) {
    if (force || now - it->second.born > staleMs_) { held_ -= it->second.bytes(); it = parts_.erase(it); n++; } else ++it;
  }
  return n;
}

const PutStore::Buf* PutStore::take(int id) const { auto it = done_.find(id); return it == done_.end() ? nullptr : &it->second; }
void PutStore::free(int id) { auto it = done_.find(id); if (it != done_.end()) { held_ -= (int64_t)it->second.frames * 4 * it->second.ch; done_.erase(it); } }
void PutStore::clear() { cur_ = Hdr(); parts_.clear(); done_.clear(); held_ = 0; }

}  // namespace tpd
