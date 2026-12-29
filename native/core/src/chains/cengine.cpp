// U31: the …chains engine: ChainsEngine (chains/chains-worklet.js lines 5784 to 6077: the patch of one track's chain run as a graph, with the buses, sends, sources, bypass and the focus run list),
// ChainsProcessor's mix-down, ThunderChains' per-track wrapper (ChainsNode). The graph itself is U30's (waves/graph.h). docs/port/U31-NOTES.md lists what is decided differently and why.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdexcept>

#include "chains/chains.h"
#include "modfx/bfutil.h"
#include "modfx/util.h"
#include "waves/graph.h"

namespace thunder {
namespace chains {

using modfx::clamp;
using modfx::i32;
using modfx::IO;
using waves::ModNode;
using waves::PatchImpl;
using waves::Slot;

// ---- Resample's takes: a ring from the audio thread to the control thread ---------------------------------------------------------------------------------
struct ChainsEngine::TakeQ {
  static constexpr unsigned N = 16;
  ResampleTake t[N]; std::atomic<unsigned> head{0}, tail{0};
  bool push(const ResampleTake& x) { const unsigned h = head.load(std::memory_order_relaxed), tl = tail.load(std::memory_order_acquire); if (h - tl >= N) return false; t[h % N] = x; head.store(h + 1, std::memory_order_release); return true; }
  bool pop(ResampleTake* o) { const unsigned tl = tail.load(std::memory_order_relaxed), h = head.load(std::memory_order_acquire); if (h == tl) return false; *o = t[tl % N]; tail.store(tl + 1, std::memory_order_release); return true; }
};

static bool srOk(double sr) { return sr == sr && sr >= 8000 && sr <= 384000; }
static PatchImpl* newPatch(double sr, Host* h) { PatchImpl* P = new PatchImpl(nullptr, sr, 1, h, &chainsTable()); P->chains = true; P->rawParams = true; return P; }
void chains_free_patch(PatchImpl* p) { delete p; }

ChainsEngine::ChainsEngine(double sampleRate, const EngineOptions& o, Host* host)
    : sr_(sampleRate), valid_(srOk(sampleRate)), host_(host), transport_(o.transport), quality_(o.quality), focus_(o.focus), songTempo_(o.songTempo) {
  if (!host_) { ownHost_.reset(new Host()); host_ = ownHost_.get(); }
  busesL_.reset(new float[(size_t)kChannels * kBlock]()); busesR_.reset(new float[(size_t)kChannels * kBlock]());
  for (double& b : bsw_) b = -1;
  for (float& k : knobs_) k = -1.f;
  busMap_.reserve(kMaxFeeds);   // C1: setBusMap is called from the audio side by ChainsHost::commit: it must never allocate (and never holds more than kMaxFeeds: the node reads no more)
  for (int16_t& t : tapMap_) t = -1;
  takes_.reset(new TakeQ());
  p_.reset(newPatch(valid_ ? sr_ : 48000, host_)); curA_.store(p_.get(), std::memory_order_release);
  bindCtx();
}
ChainsEngine::~ChainsEngine() { p_.reset(); for (Remake& r : remakes_) { delete r.fresh; delete r.old; r.fresh = r.old = nullptr; } }
void ChainsEngine::bindCtx() {
  CCtx& c = ctx_;
  c.sr = valid_ ? sr_ : 48000; c.key = &ChainsEngine::keyCb; c.keyUser = this; c.host = host_;
  c.busesL = busesL_.get(); c.busesR = busesR_.get(); c.bw = bw_; c.bwl = bwl_; c.nbw = &nbw_;
  for (int n = 0; n < kSends; n++) c.sendOut[n] = sendOut_ + (size_t)n * kBlock;
  c.zero = zero_; c.takeUser = this; c.knobs = knobs_;
  c.onTake = [](void* user, const ResampleTake& t) { ChainsEngine* e = static_cast<ChainsEngine*>(user); if (!e->takes_->push(t)) { e->stats_.droppedTakes++; resample_release(t); } };   /* queue full: the buffers are marked free in place (Resample::release only clears a flag): nothing is freed here */
}
void ChainsEngine::dispose() { drainTakes(); /* C4: no take may outlive the patch freed here */ p_.reset(newPatch(valid_ ? sr_ : 48000, host_)); curA_.store(p_.get(), std::memory_order_release); }

// ctx.key (SOURCE): 0 Self -> none; 1 to 8 a send; 9 and up a track's own sound (input 2, through tapMap)
const float* ChainsEngine::keyCb(void* user, double sck) {
  const ChainsEngine* e = static_cast<const ChainsEngine*>(user);
  double v = js_round(sck); if (v != v) v = 0;
  if (v <= 0) return nullptr;
  if (v > kSends + kChannels) return e->zero_;
  const int iv = (int)v;
  if (iv <= kSends) { const int n = iv - 1; if (e->sendInSet_) return e->sendInExt_[n] ? e->sendInExt_[n] : e->zero_; if (e->standalone_) return e->sendPrev_ + (size_t)n * kBlock; return e->zero_; }
  const int k = iv - kSends - 1; const int c = e->hasTapMap_ ? e->tapMap_[k] : k;
  return (c >= 0 && c < e->nTaps_ && e->taps_[c]) ? e->taps_[c] : e->zero_;
}

// ---- the run list and the bypass numbers (_active, _bnMap): functions of the graph and the parameters, worked out on the control thread, allocation-free once compile() sized the scratch ----
// a Chain Out's or a Track In's track, from 0
static int trackOf(const ModNode& m) { const int k = waves::wparam(*m.wi, "track"); const double v = k >= 0 ? m.base[(size_t)k] : 0; return (int)clamp(((double)i32(v) - 1), 0, kChannels - 1); }
void ChainsEngine::prepareDerived(PatchImpl& P) const {
  const size_t n = P.mods.size();
  if (P.act.size() != n || P.actTel.size() != n || P.bn.size() != n || P.seen.size() != n || P.stk.size() < 2 * n + 2 || P.cmp.size() != n || P.cmpLow.size() != n + 1 || P.cmpUp.size() != n || P.uaS.size() != n + 1 || P.fwS.size() != n + 1) return;
  // bypass numbers: a module's own _bn, else the lowest free one, in patch order
  { bool used[16] = {}; for (size_t i = 0; i < n; i++) { ModNode& m = *P.mods[i]; P.bn[i] = 0; if (!m.bypOk) continue; const int v = i32(m.bnP); if (v >= 1 && v <= 15 && !used[v]) { used[v] = true; P.bn[i] = v; } }
    int k = 1; for (size_t i = 0; i < n; i++) { ModNode& m = *P.mods[i]; if (!m.bypOk || P.bn[i]) continue; while (k <= 15 && used[k]) k++; if (k > 15) break; used[k] = true; P.bn[i] = k; } }
  P.hasAct = focus_ >= 0;
  for (int tel = 0; tel < 2; tel++) {
    std::vector<char>& act = tel ? P.actTel : P.act; std::fill(act.begin(), act.end(), (char)0);
    int* q = P.stk.data(); int nq = 0; int* w = P.stk.data() + n + 1;
    if (focus_ < 0) { std::fill(act.begin(), act.end(), (char)1); continue; }
    // the active set grows upstream from what is in q (every cable of `inc`, into a setting or not)
    const auto grow = [&]() { while (nq) { const int k = q[--nq]; for (const waves::detail::GCable& c : P.mods[(size_t)k]->inc) if (c.src && !act[(size_t)c.src->idx]) { act[(size_t)c.src->idx] = 1; q[nq++] = c.src->idx; } } };
    bool anyScout = false, anyResample = false;
    for (auto& up : P.mods) { ModNode& m = *up; const std::string_view t = m.wi->type; if (t == "scout") anyScout = true; if (t == "resample") anyResample = true; if (t == "chainOut" && trackOf(m) == focus_) { act[(size_t)m.idx] = 1; q[nq++] = m.idx; } }
    // SENDS: a Sidechain Out runs in one node only: the node of the lowest track a Chain Out in its chain (the modules joined to it by cables, either way) goes to
    if (anyScout) {
      // the connected components of the graph (cables either way), by index: the lowest track of a Chain Out in a scout's component decides whether this node runs it. One pass over the modules and the cables
      // (O(modules + cables) whatever the number of scouts), no lookups by name, nothing allocated: setParam of `track` / `_bn` runs this on the audio thread
      for (size_t i = 0; i < n; i++) P.cmp[i] = -1;
      int ncomp = 0;
      for (size_t i0 = 0; i0 < n; i0++) {
        if (P.cmp[i0] >= 0) continue;
        int nw = 0; w[nw++] = (int)i0; P.cmp[i0] = ncomp; P.cmpLow[(size_t)ncomp] = kChannels;
        while (nw) { const int cur = w[--nw]; for (int e = P.uaS[(size_t)cur]; e < P.uaS[(size_t)cur + 1]; e++) { const int y = P.uaL[(size_t)e]; if (P.cmp[(size_t)y] < 0) { P.cmp[(size_t)y] = ncomp; w[nw++] = y; } } }
        ncomp++;
      }
      for (auto& up : P.mods) { const ModNode& x = *up; if (std::string_view(x.wi->type) == "chainOut") { int& lo = P.cmpLow[(size_t)P.cmp[(size_t)x.idx]]; lo = std::min(lo, trackOf(x)); } }
      // SEND / RECEIVE (web audit M2): a Sidechain Out whose DRAWN cables reach no Chain Out ran nowhere: it looks again with the pairs as cables. The drawn answer stands where there is one, so a patch that played keeps its node.
      // Joining the pairs' cables to the drawn ones joins whole components, so the walk is a union of component numbers over the resolved cables (`inc`): the lowest track of a joined set is the lowest of its parts.
      bool alone = false; std::fill(P.seen.begin(), P.seen.end(), (char)0);   // seen: the scouts that look again
      for (auto& up : P.mods) {
        ModNode& m = *up; if (std::string_view(m.wi->type) != "scout" || act[(size_t)m.idx]) continue;
        const int lo = P.cmpLow[(size_t)P.cmp[(size_t)m.idx]];
        if (lo >= kChannels) { P.seen[(size_t)m.idx] = 1; alone = true; } else if (lo == focus_) { act[(size_t)m.idx] = 1; q[nq++] = m.idx; }
      }
      if (alone) {
        int* const U = P.cmpUp.data(); for (int i = 0; i < ncomp; i++) U[i] = i;
        const auto root = [U](int i) { while (U[i] != i) { U[i] = U[U[i]]; i = U[i]; } return i; };
        for (auto& up : P.mods) for (const waves::detail::GCable& c : up->inc) if (c.src) {
          const int a = root(P.cmp[(size_t)c.src->idx]), b = root(P.cmp[(size_t)up->idx]); if (a == b) continue;
          const int r = std::min(a, b), o = std::max(a, b); U[o] = r; P.cmpLow[(size_t)r] = std::min(P.cmpLow[(size_t)r], P.cmpLow[(size_t)o]);
        }
        for (size_t i = 0; i < n; i++) if (P.seen[i] && P.cmpLow[(size_t)root(P.cmp[i])] == focus_) { act[i] = 1; q[nq++] = (int)i; }
      }
    }
    if (tel) for (auto& up : P.mods) { ModNode& m = *up; if ((std::string_view(m.wi->type) == "scin" || (m.wi->flags & waves::kWF_Probe)) && !act[(size_t)m.idx]) { act[(size_t)m.idx] = 1; q[nq++] = m.idx; } }
    grow();
    // RESAMPLE as a side tap (web audit M2: inputs patched, outputs going nowhere): it runs where its audio does, that is when something that already runs here, or this track's own Track In, is upstream of its inputs
    // (cables into its settings, or into the settings of what feeds it, do not count). In patch order, each on the active set the ones before it left, as the JS. (Its take buffers are the module's own, made with it.)
    // The JS walks upstream from each Resample. The same question asked from the other end: `seen` is everything downstream of what runs and of the own Track In, over the cables into inputs (fwS / fwL); the active set only
    // grows, so `seen` only grows with it: one pass over the modules and the cables whatever the number of Resamples, and a look through the modules for each that runs (this runs on the audio thread: setParam of `track`).
    if (anyResample) {
      int nw = 0;   // (w: a module goes on it once, when it is first seen)
      const auto flood = [&]() { while (nw) { const int k = w[--nw]; for (int e = P.fwS[(size_t)k]; e < P.fwS[(size_t)k + 1]; e++) { const int y = P.fwL[(size_t)e]; if (!P.seen[(size_t)y]) { P.seen[(size_t)y] = 1; w[nw++] = y; } } } };
      for (size_t i = 0; i < n; i++) { const ModNode& x = *P.mods[i]; P.seen[i] = act[i] || (std::string_view(x.wi->type) == "trackIn" && trackOf(x) == focus_) ? 1 : 0; if (P.seen[i]) w[nw++] = (int)i; }
      flood();
      for (size_t i = 0; i < n; i++) {
        if (act[i] || !P.seen[i] || std::string_view(P.mods[i]->wi->type) != "resample") continue;
        act[i] = 1; q[nq++] = (int)i; grow();
        for (size_t k = 0; k < n; k++) if (act[k] && !P.seen[k]) { P.seen[k] = 1; w[nw++] = (int)k; }
        flood();
      }
    }
  }
}

static std::string mib(double b) { char s[40]; std::snprintf(s, sizeof s, "%.1f MiB", b / 1048576.0); return s; }
// the heap the modules of a patch will hold, counted from their types (before any is made)
static double patchBytes(const PatchImpl& P, double sr) { double b = 0; for (const auto& m : P.mods) b += chains_module_bytes(m->wi->type, sr); return b; }
// ---- the JS's methods ---------------------------------------------------------------------------------------------------------------------------------------
bool ChainsEngine::addModule(std::string_view id, std::string_view type, Json o) {
  if (!valid_) return false;
  const WInfo* wi = cinfo(type); if (!wi) return true;
  if ((int)p_->mods.size() >= waves::kMaxModules) { stats_.refusedCalls++; return false; }
  if (patchBytes(*p_, sr_) + chains_module_bytes(wi->type, sr_) > (double)memBudget_) { stats_.refusedCalls++; lastError_ = "the module would take the patch over the memory budget of " + mib((double)memBudget_); return false; }
#if defined(__cpp_exceptions)
  try {
#endif
    if (!p_->addNode(id, type, o)) { stats_.refusedCalls++; return false; }
    p_->sync(true); prepareDerived(*p_); sizeTel(*p_); return true;
#if defined(__cpp_exceptions)
  } catch (const std::bad_alloc&) { stats_.refusedCalls++; lastError_ = "out of memory while the module was being made"; p_->removeNode(std::string(id)); p_->sync(true); prepareDerived(*p_); sizeTel(*p_); return false; }
#endif
}
void ChainsEngine::removeModule(std::string_view id) { p_->removeNode(std::string(id)); p_->sync(true); prepareDerived(*p_); sizeTel(*p_); }
void ChainsEngine::connect(std::string_view aId, std::string_view aPort, std::string_view bId, std::string_view bPort, bool fb) {
  if ((int)p_->cables.size() >= waves::kMaxCables) { stats_.refusedCalls++; return; }
  waves::detail::CableRec c; c.a0 = aId; c.a1 = aPort; c.b0 = bId; c.b1 = bPort; p_->addCable(c, fb); p_->sync(true); prepareDerived(*p_);
}
void ChainsEngine::disconnect(std::string_view aId, std::string_view aPort, std::string_view bId, std::string_view bPort) {
  const std::string a0(aId), a1(aPort), b0(bId), b1(bPort);
  auto& cs = p_->cables; cs.erase(std::remove_if(cs.begin(), cs.end(), [&](const waves::detail::CableRec& c) { return c.a0 == a0 && c.a1 == a1 && c.b0 == b0 && c.b1 == b1; }), cs.end());
  p_->compile(); p_->sync(true); prepareDerived(*p_);
}
bool ChainsEngine::paramNeedsRecompile(std::string_view id, std::string_view name) const {
  if (name != "lab") return false; for (auto& up : p_->mods) if (up->id == id) { const std::string_view t = up->wi->type; return t == "send" || t == "recv"; }
  return false;
}
void ChainsEngine::setParam(std::string_view id, std::string_view name, double v, bool rt) {
  if (rt && paramNeedsRecompile(id, name)) return;
  ModNode* m = nullptr; for (auto& up : p_->mods) if (up->id == id) { m = up.get(); break; }   // (a linear search: no std::string made, so this allocates nothing on the audio thread)
  if (!m) return;
  const int k = waves::wparam(*m->wi, name); if (k >= 0) { m->base[(size_t)k] = v; waves::detail::repin(*m); }
  if (name == "lab" && (m->wi->type == std::string_view("send") || m->wi->type == std::string_view("recv"))) { p_->compile(); p_->sync(true); prepareDerived(*p_); }   // SEND / RECEIVE: another label, another cable set (the JS recompiles; this allocates on the calling thread)
  if (name == "_byp") m->bypP = v;
  else if (name == "_bn") { m->bnP = v; prepareDerived(*p_); }
  else if (name == "track") prepareDerived(*p_);
}
void ChainsEngine::setText(std::string_view id, std::string_view text) {
  ModNode* m = p_->find(std::string(id)); if (!m || !(m->wi->flags & waves::kWF_Text)) return;
  m->text.resize(waves::kMaxText); const int n = waves::detail::toU16(text, m->text.data(), waves::kMaxText); m->text.resize((size_t)n); m->textLen = n;
  if (m->wi->type == std::string_view("send") || m->wi->type == std::string_view("recv")) { p_->compile(); p_->sync(true); prepareDerived(*p_); }   // SEND / RECEIVE: the text is the label (lab 0)
}
void ChainsEngine::setTransport(const Transport& t) { const bool was = transport_.playing; transport_ = t; if (!was && transport_.playing) transport_.startN = (transport_.startN != transport_.startN || transport_.startN == 0 ? 0 : transport_.startN) + 1; }
void ChainsEngine::setTelemetry(bool on) { telemetryOn_ = on; }
void ChainsEngine::setFocus(int track) { focus_ = track; prepareDerived(*p_); }
void ChainsEngine::setTapMap(const int* tracks, int n) { for (int16_t& t : tapMap_) t = -1; for (int i = 0; i < n; i++) { const int t = tracks[i]; if (t >= 0 && t < kChannels) tapMap_[t] = (int16_t)i; } hasTapMap_ = true; }
void ChainsEngine::setBusMap(const int* tracks, int n) { busMap_.clear(); for (int i = 0; i < n && (int)busMap_.size() < kMaxFeeds; i++) if (tracks[i] >= 0 && tracks[i] < kChannels) busMap_.push_back(tracks[i]); }

bool ChainsEngine::handleMessage(Json m) {
  if (!m.isObj()) { stats_.droppedEvents++; return false; }
  const std::string_view op = m.str("op");
  if (op == "patch") return loadPatch(m.get("value"));
  if (op == "add") { Json id = m.get("id"), t = m.get("type"); if (!t.isStr()) return true; return addModule(waves::detail::jsKey(id), t.asStr(), m); }
  if (op == "remove") { Json id = m.get("id"); if (id.isStr()) removeModule(id.asStr()); return true; }
  if (op == "connect" || op == "disconnect") {
    Json a = m.get("a"), b = m.get("b"); if (!a.isArr() || !b.isArr()) { stats_.droppedEvents++; return false; }
    const std::string a0 = waves::detail::jsKey(a.at(0)), b0 = waves::detail::jsKey(b.at(0)), a1 = waves::detail::portText(a.at(1)), b1 = waves::detail::portText(b.at(1));
    if (op == "connect") connect(a0, a1, b0, b1, m.get("fb").isBool() && m.get("fb").asBool()); else disconnect(a0, a1, b0, b1);
    return true;
  }
  if (op == "param") { Json v = m.get("value"); if (m.get("id").isStr() && m.get("name").isStr() && v.isNum()) setParam(m.get("id").asStr(), m.get("name").asStr(), v.asNum()); return true; }
  if (op == "text") { if (m.get("id").isStr() && m.get("value").isStr()) setText(m.get("id").asStr(), m.get("value").asStr()); return true; }
  if (op == "params") {
    Json l = m.get("list"); if (!l.isArr()) { stats_.droppedEvents++; return false; }
    for (size_t i = 0; i < l.size(); i++) { Json e = l.at(i); if (e.isArr() && e.at(0).isStr() && e.at(1).isStr() && e.at(2).isNum()) setParam(e.at(0).asStr(), e.at(1).asStr(), e.at(2).asNum()); }
    return true;
  }
  if (op == "quality") { std::string_view q = m.str("value"); quality_ = q == "full" ? Quality::Full : q == "draft" ? Quality::Draft : Quality::Other; return true; }
  if (op == "transport") {
    Json v = m.get("value"); if (!v.isObj()) return true;
    Transport t = transport_;
    auto num = [&](const char* k, double& d) { Json x = v.get(k); if (x.isNum()) d = x.asNum(); };
    num("tempo", t.tempo); num("lpb", t.lpb); num("ticks", t.ticks); num("ppq", t.ppq); num("startN", t.startN);
    Json pl = v.get("playing"); if (pl.isBool()) t.playing = pl.asBool();
    setTransport(t); return true;
  }
  if (op == "telemetry") { Json v = m.get("value"); telemetryOn_ = waves::detail::truthyJ(v) && !(v.isStr() && v.asStr() == "load"); return true; }   // true: meters and displays; 'load' and false: no run list change
  if (op == "tapmap") {
    Json v = m.get("value"); int t[kChannels * 4]; int n = 0;
    if (v.isArr()) for (size_t i = 0; i < v.size() && n < (int)(sizeof t / sizeof t[0]); i++) { Json e = v.at(i); t[n++] = e.isNum() && e.asNum() == std::floor(e.asNum()) && e.asNum() >= 0 && e.asNum() < kChannels ? (int)e.asNum() : -1; }
    // (channel i carries track t[i]: an entry that is not a track number keeps its channel and carries none)
    for (int16_t& x : tapMap_) x = -1;
    for (int i = 0; i < n; i++) if (t[i] >= 0) tapMap_[t[i]] = (int16_t)i;
    hasTapMap_ = true; return true;
  }
  if (op == "busmap") {
    Json v = m.get("value"); busMap_.clear();
    if (v.isArr()) for (size_t i = 0; i < v.size() && (int)busMap_.size() < kMaxFeeds; i++) { Json e = v.at(i); if (e.isNum() && e.asNum() >= 0 && e.asNum() < kChannels) busMap_.push_back((int)e.asNum()); }   // (a fraction is cut: the JS addresses by it)
    return true;
  }
  return true;
}

// ---- patches --------------------------------------------------------------------------------------------------------------------------------------------------
PatchImpl* ChainsEngine::preparePatch(Json doc) const {
  if (!valid_) return nullptr;
  lastError_.clear();
#if defined(__cpp_exceptions)
  try {
#endif
    std::unique_ptr<PatchImpl> P(newPatch(sr_, host_));
    if (!waves::readPatchDoc(doc, *P, true)) { lastError_ = "the patch document was refused"; return nullptr; }
    const double need = patchBytes(*P, sr_);
    if (need > (double)memBudget_) { lastError_ = "the patch needs about " + mib(need) + " for its modules; the memory budget is " + mib((double)memBudget_); return nullptr; }
    if (!P->sync(false)) { lastError_ = "the patch could not be built"; return nullptr; }
    prepareDerived(*P); sizeTel(*P);
    return P.release();
#if defined(__cpp_exceptions)
  } catch (const std::bad_alloc&) { lastError_ = "out of memory while the patch was being prepared (the memory budget allows more than this machine has free)"; return nullptr; }
  catch (const std::length_error&) { lastError_ = "a buffer of the patch is too large"; return nullptr; }
#endif
}
PatchImpl* ChainsEngine::swapPatch(PatchImpl* n) {
  PatchImpl* old = p_.release();
  if (old) old->letGo();
  p_.reset(n); curA_.store(n, std::memory_order_release);
  if (p_->hasT) {   // setTransport(doc.transport): Object.assign of the keys it has, then startN + 1 when it starts playing
    Transport t = transport_;
    if (p_->tTempo && !songTempo_) t.tempo = p_->tpart.tempo;   // F4 (EngineOptions::songTempo): under a host the song's tempo stays
    if (p_->tLpb) t.lpb = p_->tpart.lpb;
    if (p_->tTicks) t.ticks = p_->tpart.ticks;
    if (p_->tPpq) t.ppq = p_->tpart.ppq;
    if (p_->tStart) t.startN = p_->tpart.startN;
    if (p_->tPlaying) t.playing = p_->tpart.playing;
    setTransport(t);
  }
  return old;
}
bool ChainsEngine::loadPatch(Json doc) {
  PatchImpl* n = preparePatch(doc);
  if (!n) { stats_.refusedPatches++; return false; }
  PatchImpl* old = swapPatch(n);
  drainTakes();   // C4: a take of the old patch's Resample points into it: out of the queue before the patch is freed
  chains_free_patch(old);
  return true;
}
int ChainsEngine::patchModules() const { return p_->nMods; }
int ChainsEngine::patchCables() const { return p_->nCables; }

void ChainsEngine::serviceSparesOf(PatchImpl* p) { serviceRemakes(p); if (!p) return; for (auto& m : p->mods) for (Slot& s : m->slots) if (s.mod) s.mod->service(); }
// Audit W-3, the control thread's half (live only; offline the audio thread remakes at once): make the fresh objects asked for, free the old ones handed back.
// An ask for a patch that is no longer the running one is dropped (its ModNode may be gone).
void ChainsEngine::serviceRemakes(PatchImpl* p) {
  for (Remake& r : remakes_) {
    const int st = r.st.load(std::memory_order_acquire);
    if (st == 3) { drainTakes(); delete r.old; r.old = nullptr; r.st.store(0, std::memory_order_release); continue; }   // C4: the old object may be a Resample whose take is still queued (pushed before the hand-back, so visible after the acquire above): drained before it is freed
    if (st == 2 && r.p != p) { int e = 2; if (r.st.compare_exchange_strong(e, 4, std::memory_order_acq_rel)) { delete r.fresh; r.fresh = nullptr; r.st.store(0, std::memory_order_release); } continue; }
    if (st != 1) continue;
    if (r.p != p || !p) { r.st.store(0, std::memory_order_release); continue; }
    ModNode& m = *r.m; Slot& s = m.slots[0];
    // (p->seeds: made unarmed, so nothing is drawn from the host here; a module may keep a reference to it, as at build. Its drawn counter is the
    //  audio thread's too: the count may be off by a concurrent draw, which only changes how many seeds the new object's arm mirrors, live only.)
    p->seeds.armed = false; const uint32_t d0 = p->seeds.drawn; std::unique_ptr<modfx::Module> f = m.def->make(p->sr, p->seeds); r.drawn = p->seeds.drawn - d0; p->seeds.armed = true;
    if (f) { f->prepare(s.p); if (m.wi->flags & waves::kWF_Text) f->prepareText(m.text.data(), m.textLen); }
    r.fresh = f.release(); r.st.store(2, std::memory_order_release);
  }
}
// Audit W-3, the audio thread's half, at module m's turn. Offline: remake in place (the JS's _state() makes a new state at this point). Live: swap
// in a fresh object if the control thread has one ready, else stay silent this block (outputs zero, the module does not run).
bool ChainsEngine::remakeNow(ModNode& m) {
  if (!m.nanDead) return true;
  Slot& s = m.slots[0]; PatchImpl& G = *p_;
  if (inlineService_) {
    dropTakesInline();   // C4: the object about to be destroyed may hold a queued take's buffers (offline: one thread, see chains.h)
    G.destroySlot(m, s);
    G.seeds.armed = false; const uint32_t d0 = G.seeds.drawn; s.mod = m.def->make(G.sr, G.seeds); s.drawn = G.seeds.drawn - d0; G.seeds.armed = true;
    if (s.mod) { s.mod->prepare(s.p); if (m.wi->flags & waves::kWF_Text) s.mod->prepareText(m.text.data(), m.textLen); }
    m.nanDead = false; nanRemakes_++; return true;
  }
  for (Remake& r : remakes_) {
    const int st = r.st.load(std::memory_order_acquire); if (st != 1 && st != 2) continue;   // (r.p / r.m are written by this thread only, before st 1 is published)
    if (r.m != &m || r.p != &G) continue;
    int e = 2;
    if (st == 2 && r.st.compare_exchange_strong(e, 5, std::memory_order_acq_rel)) {   // 5: the audio thread is swapping
      G.destroySlot(m, s); r.old = s.mod.release(); s.mod.reset(r.fresh); r.fresh = nullptr; s.drawn = r.drawn; s.armed = false;
      r.st.store(3, std::memory_order_release); m.nanDead = false; nanRemakes_++; return true;
    }
    return false;   // asked, not ready yet
  }
  for (Remake& r : remakes_) { int e = 0; if (r.st.load(std::memory_order_relaxed) == 0 && r.st.compare_exchange_strong(e, 6, std::memory_order_acq_rel)) { r.p = &G; r.m = &m; r.st.store(1, std::memory_order_release); return false; } }   // 6: being filled
  return false;   // every place busy: ask again next block
}
void ChainsEngine::serviceSpares() { serviceSparesOf(p_.get()); }

// ---- the inputs the host sets (setTrackInputs is inline) --------------------------------------------------------------------------------------------------------
void ChainsEngine::setSidechain(const float* L, const float* R, int n) {
  n = std::min(kBlock, n ? n : kBlock); if (n < 0) n = 0;
  std::memset(scL_, 0, sizeof scL_); std::memset(scR_, 0, sizeof scR_);
  if (L) std::memcpy(scL_, L, sizeof(float) * (size_t)n);
  if (R) std::memcpy(scR_, R, sizeof(float) * (size_t)n); else if (L) std::memcpy(scR_, L, sizeof(float) * (size_t)n);
  scOn_ = L != nullptr;
}
void ChainsEngine::setTaps(const float* const* taps, int n) { nTaps_ = 0; if (!taps) return; n = std::min(n, kMaxTaps); for (int i = 0; i < n; i++) taps_[i] = taps[i]; nTaps_ = n; }
void ChainsEngine::setSendIn(const float* const* sends, int n) { for (int k = 0; k < kSends; k++) sendInExt_[k] = (sends && k < n) ? sends[k] : nullptr; sendInSet_ = true; }
void ChainsEngine::endStandaloneBlock() { std::memcpy(sendPrev_, sendOut_, sizeof sendPrev_); standalone_ = true; }

// ---- _render --------------------------------------------------------------------------------------------------------------------------------------------------
bool ChainsEngine::render(int frames) {
  PatchImpl& G = *p_; CCtx& ctx = ctx_;
  ctx.sr = sr_; ctx.block = frames; ctx.full = quality_ == Quality::Full; ctx.draft = quality_ == Quality::Draft;
  ctx.tempo = transport_.tempo != transport_.tempo ? 120 : transport_.tempo < -1e5 ? -1e5 : transport_.tempo > 1e5 ? 1e5 : transport_.tempo;   // hostile tempo held to +-1e5 BPM (as the waves engine does)
  ctx.lpb = transport_.lpb; ctx.ticks = transport_.ticks; ctx.playing = transport_.playing; ctx.startN = transport_.startN; ctx.fail = false; ctx.irs = irs_;
  ctx.inL = trackL_; ctx.inR = trackR_; ctx.inChans = trackChans_;
  const bool tel = telemetryOn_ || telRt_.load(std::memory_order_relaxed);   // n1/chains-readouts: the worklet's `meter` (telemetry === true): the telemetry run list, the jack peaks
  const int64_t blk = ++blk_;
  const char* act = nullptr; if (focus_ >= 0) act = (tel ? G.actTel : G.act).data();
  for (ModNode* mp : G.order) {
    ModNode& m = *mp; if (act && !act[(size_t)m.idx]) continue;
    Slot& s = m.slots[0];
    // review (beta #910): a module that is non-finite block after block rests for a second (silent, not remade every 2.9 ms); the bypass path of the worklet still runs (and remakes) its state, also while a crossfade cut by an event goes on (carry, below)
    bool resting = m.nanHold > blk;
    if (resting && m.bypOk) { const int bn = G.bn[(size_t)m.idx]; const double sw = bn ? bsw_[bn] : -1; const bool own = m.bypP >= .5; if (m.bypassed || (carryFade_ && m.fade > 0) || (sw < -.5 ? own : sw >= 1.5 ? !own : sw >= .5)) resting = false; }
    if (m.nanDead && !resting && !remakeNow(m)) { m.nanAt = blk; for (int k = 0; k < m.wi->nout; k++) std::memset(s.out[k], 0, sizeof(float) * kBlock); continue; }   // W-3: live, waiting for its fresh state: silent. nanAt: it did not run, so the wait is no good block and does not end the run of bad ones (else the rest below never starts live)
    G.gather(m, s, -1); G.arm(s);
    if (!s.mod) continue;
    IO io; for (int k = 0; k < m.wi->nin; k++) { io.in[k] = s.in[k]; io.linked[k] = m.linked[k]; } for (int k = 0; k < m.wi->nout; k++) io.out[k] = s.out[k]; io.p = s.p;
    ctx.text = m.text.data(); ctx.textLen = m.textLen; ctx.voice = 0; ctx.curId = m.id.c_str();
    if (m.bypOk) {   // BYPASS: the patch's own setting, or the tracker's switch for this module's number
      const int n = G.bn[(size_t)m.idx]; const double sw = n ? bsw_[n] : -1; const bool own = m.bypP >= .5;
      const bool carry = carryFade_ && m.fade > 0;   // a crossfade begun in an earlier (cut) segment goes on to its target whatever the switches say now: the 128-sample ramp is the same whatever the cuts
      const bool want = carry ? m.fadeTo : sw < -.5 ? own : sw >= 1.5 ? !own : sw >= .5;
      if (want || m.bypassed || carry) {
        const bool was = m.bypassed; float* dL = m.dry.data(); float* dR = dL + kBlock;
        const float* inL = s.in[m.pIn]; const float* inR = (m.pInR >= 0 && m.linked[m.pInR]) ? s.in[m.pInR] : inL;
        std::memcpy(dL, inL, sizeof(float) * kBlock); std::memcpy(dR, inR, sizeof(float) * kBlock);
        if (want && was) { std::memset(s.in[m.pIn], 0, sizeof(float) * kBlock); if (m.pInR >= 0) std::memset(s.in[m.pInR], 0, sizeof(float) * kBlock); }   // settled in bypass: it runs on silence
        s.mod->run(io, ctx);
        if (ctx.fail) { stats_.failedBlocks++; std::memset(busesL_.get(), 0, sizeof(float) * kChannels * kBlock); std::memset(busesR_.get(), 0, sizeof(float) * kChannels * kBlock); return false; }
        float* oL = s.out[m.pOut]; float* oR = m.pOutR >= 0 ? s.out[m.pOutR] : nullptr;
        const int f0 = carry ? m.fade : 0;   // (a full 128 block with no fade in progress: f0 = 0, the same numbers as before)
        if (want != was) for (int i = 0; i < kBlock; i++) { const double ph = std::min(1.0, (double)(f0 + i + 1) / kBlock); const double g = want ? ph : 1 - ph; oL[i] = (float)((double)oL[i] + ((double)dL[i] - (double)oL[i]) * g); if (oR) oR[i] = (float)((double)oR[i] + ((double)dR[i] - (double)oR[i]) * g); }
        else { std::memcpy(oL, dL, sizeof(float) * kBlock); if (oR) std::memcpy(oR, dR, sizeof(float) * kBlock); }
        if (want != was && carryFade_ && f0 + frames < kBlock) { m.fade = f0 + frames; m.fadeTo = want; }   // the segment was cut short: the ramp goes on in the next one
        else { m.fade = 0; m.bypassed = want; }
        if (tel) telJacks(G, m, s, frames, false);   // (the worklet: _jackPeaks only in the bypass branch, no Source bus)
        continue;
      }
    }
    if (m.nanHold > blk) { for (int k = 0; k < m.wi->nout; k++) std::memset(s.out[k], 0, sizeof(float) * kBlock); continue; }   // NaN every block: silent for a second, not rebuilt every block (JS: io.nanHold > blk)
    s.mod->run(io, ctx);
    if (ctx.fail) { stats_.failedBlocks++; std::memset(busesL_.get(), 0, sizeof(float) * kChannels * kBlock); std::memset(busesR_.get(), 0, sizeof(float) * kChannels * kBlock); return false; }
    // W-3 (chains-worklet.js _scrub): any non-finite sample in its outputs (first `frames`) zeroes all of them and marks the module for a fresh state
    { const int no = m.wi->nout; bool bad = false; for (int k = 0; k < no && !bad; k++) { const float* o = s.out[k]; for (int i = 0; i < frames; i++) { const float a = o[i]; if (a - a != 0) { bad = true; break; } } }
      if (bad) { for (int k = 0; k < no; k++) std::memset(s.out[k], 0, sizeof(float) * kBlock); m.nanDead = true; stats_.nanScrubs++;
        m.nanN = m.nanAt >= blk - 1 ? m.nanN + 1 : 1; m.nanAt = blk; if (m.nanN > 3) { m.nanHold = blk + (int64_t)std::ceil(sr_ / kBlock); m.nanN = 0; } } }
    if (tel) telJacks(G, m, s, frames, true);
  }
  return true;
}
// ---- TELEMETRY (n1/chains-readouts; chains.h TELEMETRY; docs/port/CHAINS-TELEMETRY.md) -------------------------------------------------------------------------------------------------
// The jack places of a patch (control thread): per module its out ports, its in ports, then one for the Source bus ('scbus': a module with an `sc` input and a `sck` parameter). Only the first kTelMods modules, and while
// the total stays within kTelDense, have places (tOff -1: no jack meters). Called wherever the module list changes (addModule, removeModule, preparePatch).
void ChainsEngine::sizeTel(PatchImpl& P) {
  int off = 0; const size_t n = P.mods.size();
  for (size_t i = 0; i < n; i++) {
    ModNode& m = *P.mods[i]; const int need = m.wi->nout + m.wi->nin + 1;
    m.tSck = m.tScIn = -1; { const int sp = waves::wparam(*m.wi, "sck"), pi = waves::wport_in(*m.wi, "sc"); if (sp >= 0 && pi >= 0) { m.tSck = sp; m.tScIn = pi; } }
    if (i < (size_t)kTelMods && off + need <= kTelDense) { m.tOff = off; off += need; } else m.tOff = -1;
  }
  P.tpk.assign((size_t)off, 0.f);
}
void ChainsEngine::setTelRt(bool on) {
  if (on && !telRt_.load(std::memory_order_relaxed)) { PatchImpl& G = *p_; if (!G.tpk.empty()) std::memset(G.tpk.data(), 0, sizeof(float) * G.tpk.size()); }   // a watching starts from silence
  telRt_.store(on, std::memory_order_relaxed);
}
// AUDIO, after a module ran (worklet: _jackPeaks, and _scPeak for a module with an `sc` input in the normal branch): the loudest sample of each out port, of each patched in port and of the Source bus since the last read.
void ChainsEngine::telJacks(PatchImpl& G, ModNode& m, Slot& s, int frames, bool sc) {
  if (m.tOff < 0 || (size_t)m.tOff >= G.tpk.size()) return;
  float* pk = G.tpk.data() + m.tOff; const int no = m.wi->nout, ni = m.wi->nin;
  for (int k = 0; k < no; k++) { const float* b = s.out[k]; float x = pk[k]; for (int i = 0; i < frames; i++) { const float a = b[i] < 0 ? -b[i] : b[i]; if (a > x) x = a; } pk[k] = x; }
  for (int k = 0; k < ni; k++) { if (!m.linked[k]) continue; const float* b = s.in[k]; float x = pk[no + k]; for (int i = 0; i < frames; i++) { const float a = b[i] < 0 ? -b[i] : b[i]; if (a > x) x = a; } pk[no + k] = x; }
  if (sc && m.tSck >= 0 && !m.linked[m.tScIn] && s.p[m.tSck] > 0) {
    const float* K = keyCb(this, s.p[m.tSck]);
    if (K) { float x = pk[no + ni]; for (int i = 0; i < frames; i++) { const float a = K[i] < 0 ? -K[i] : K[i]; if (a > x) x = a; } pk[no + ni] = x; }
  }
}
void telBegin(TelMerge& M, thunder_live_chtel_frame* F, double sr, int track) {
  M.F = F; M.have = false; M.nodes = 0; M.ref = nullptr; M.refMods = 0; M.refDense = 0;
  std::memset(M.seenPar, 0, sizeof M.seenPar); std::memset(M.seenShow, 0, sizeof M.seenShow);
  F->size = (uint32_t)sizeof *F; F->track = track; F->nodes = 0; F->n_mods = F->n_pars = F->n_shows = F->n_jacks = 0; F->n_scopes = 0; F->scopes_pad = 0; F->dropped = 0; F->mismatch = 0; F->sr = sr;
}
static inline void copyName(char* dst, size_t cap, const char* src) { size_t n = std::strlen(src); if (n >= cap) n = cap - 1; std::memcpy(dst, src, n); dst[n] = 0; }
// AUDIO: this node's readings. The FIRST node read gives the module table (ids in patch order); a later node adds to it only when its patch has the same modules in the same order (the nodes of a host hold one patch
// document, so this holds except while a swap is in flight). mods (parameters) and shows come from the first node that RAN the module (the worklet: "the first track engine that has each one"), jacks are the
// loudest reading across the nodes, bypass the union. A module the node's run list does not run is not read for mods / shows (the worklet's io does not exist for it).
bool ChainsEngine::telCollect(TelMerge& M) {
  PatchImpl& G = *p_; thunder_live_chtel_frame& F = *M.F;
  const int n = (int)G.mods.size(), nm = n < kTelMods ? n : kTelMods;
  if (!M.have) {
    M.have = true; M.ref = &G; M.refMods = n; M.refDense = (int)G.tpk.size(); F.n_mods = nm;
    for (int i = 0; i < nm; i++) {
      const std::string& id = G.mods[(size_t)i]->id; F.mods[i].flags = 0;
      if (id.size() >= (size_t)THUNDER_LIVE_CHTEL_ID) { F.mods[i].id[0] = 0; F.dropped++; } else { std::memcpy(F.mods[i].id, id.c_str(), id.size() + 1); }
    }
    if (n > nm) F.dropped += (uint32_t)(n - nm);
  } else {
    bool same = n == M.refMods && (int)G.tpk.size() == M.refDense;
    for (int i = 0; same && i < nm; i++) { const std::string& id = G.mods[(size_t)i]->id; if (F.mods[i].id[0] && id != F.mods[i].id) same = false; }
    if (!same) { F.mismatch++; if (!G.tpk.empty()) std::memset(G.tpk.data(), 0, sizeof(float) * G.tpk.size()); return false; }
  }
  M.nodes++; F.nodes = M.nodes;
  const char* act = focus_ >= 0 ? G.actTel.data() : nullptr;
  for (int i = 0; i < nm; i++) {
    ModNode& m = *G.mods[(size_t)i]; if (!F.mods[i].id[0] || m.slots.empty()) continue;
    Slot& s = m.slots[0];
    if (m.bypassed) F.mods[i].flags |= 1u;
    const bool ran = !act || act[(size_t)m.idx];
    if (ran && !M.seenPar[i] && !s.pm.empty() && s.p == s.pm.data()) {
      bool any = false;
      for (int k = 0; k < m.wi->np; k++) {
        if (!s.inMo[(size_t)k]) continue;
        any = true;
        if (F.n_pars >= THUNDER_LIVE_CHTEL_PARS) { F.dropped++; continue; }
        thunder_live_chtel_par& e = F.pars[F.n_pars++]; e.mod = (uint16_t)i; e.pad0 = 0; e.pad1 = 0; copyName(e.name, sizeof e.name, m.wi->params[k].name); e.v = s.pm[(size_t)k];
      }
      if (any) M.seenPar[i] = 1;
    }
    if (ran && (m.wi->flags & waves::kWF_Show) && s.mod) {   // (every node's display is read, as the worklet does: reading starts the module's accumulators over)
      float v[THUNDER_LIVE_CHTEL_SHOWV]; const int c = s.mod->show(v, THUNDER_LIVE_CHTEL_SHOWV);
      if (c > 0 && !M.seenShow[i]) {
        M.seenShow[i] = 1;
        if (F.n_shows >= THUNDER_LIVE_CHTEL_SHOWS) F.dropped++;
        else { thunder_live_chtel_show& e = F.shows[F.n_shows++]; e.mod = (uint16_t)i; e.n = (uint16_t)c; std::memset(e.v, 0, sizeof e.v); std::memcpy(e.v, v, sizeof(float) * (size_t)c); }
      }
      // n1/chains-scope: the Scope's picture (from the first node that ran it), into its own slot, only when it is new since the last one sent (a whole sweep finished), for a new watching, or every
      // kTelPicRefresh frames: one 2 KB copy then, nothing otherwise
      uint32_t pseq = 0; int phb = 0; double pshown = 0; const float* pic = M.seenShow[i] ? nullptr : s.mod->picture(&pseq, &phb, &pshown);
      if (pic) {
        M.seenShow[i] = 1;
        if (m.tPicGen != M.gen || m.tPicSeq != pseq || M.fseq - m.tPicAt >= kTelPicRefresh) {
          if (F.n_scopes >= THUNDER_LIVE_CHTEL_SCOPES) F.dropped++;
          else {
            thunder_live_chtel_scope& e = F.scopes[F.n_scopes++]; e.mod = (uint16_t)i; e.has_b = (uint16_t)phb; e.seq = pseq; e.shown = pshown; std::memcpy(e.v, pic, sizeof e.v);
            m.tPicGen = M.gen; m.tPicSeq = pseq; m.tPicAt = M.fseq;
          }
        }
      }
    }
    if (m.tOff >= 0 && (size_t)m.tOff < G.tpk.size()) {
      float* pk = G.tpk.data() + m.tOff; float* d = M.dense + m.tOff; const int span = m.wi->nout + m.wi->nin + 1;
      for (int j = 0; j < span; j++) { if (pk[j] > d[j]) d[j] = pk[j]; pk[j] = 0.f; }
    }
  }
  return true;
}
// AUDIO: after the last node: the jacks (out ports, then in ports, then the Source bus, per module; a reading over 1e-4, held to 4 and rounded to 0.001: the worklet's).
void telEnd(TelMerge& M) {
  if (!M.have || !M.ref) return;
  thunder_live_chtel_frame& F = *M.F;
  for (int i = 0; i < F.n_mods; i++) {
    const waves::detail::ModNode& m = *M.ref->mods[(size_t)i]; if (!F.mods[i].id[0] || m.tOff < 0) continue;
    const float* d = M.dense + m.tOff; const WInfo& wi = *m.wi;
    auto add = [&](int dir, const char* name, float v) {
      if (!(v > 1e-4f)) return;
      if (F.n_jacks >= THUNDER_LIVE_CHTEL_JACKS) { F.dropped++; return; }
      thunder_live_chtel_jack& e = F.jacks[F.n_jacks++]; e.mod = (uint16_t)i; e.dir = (uint8_t)dir; e.pad = 0; copyName(e.port, sizeof e.port, name);
      const double q = std::floor((double)(v < 4.f ? v : 4.f) * 1000.0 + 0.5) / 1000.0; e.peak = (float)q;
    };
    for (int k = 0; k < wi.nout; k++) add(0, wi.out[k].name, d[k]);
    for (int k = 0; k < wi.nin; k++) add(1, wi.in[k].name, d[wi.nout + k]);
    add(1, "scbus", d[wi.nout + wi.nin]);
  }
  if (M.refDense > 0) std::memset(M.dense, 0, sizeof(float) * (size_t)M.refDense);
}

bool ChainsEngine::process(int frames) {
  if (!valid_ || frames < 0 || frames > kBlock) { stats_.refusedCalls++; return false; }
  for (int j = 0; j < nbw_; j++) { const int k = bwl_[j]; std::memset(busesL_.get() + (size_t)k * kBlock, 0, sizeof(float) * kBlock); std::memset(busesR_.get() + (size_t)k * kBlock, 0, sizeof(float) * kBlock); bw_[k] = 0; }
  nbw_ = 0; std::memset(sendOut_, 0, sizeof sendOut_);
  if (inlineService_) serviceSparesOf(p_.get());
  const bool ok = render(frames); stats_.blocks++; lastFailed_ = !ok;
  return ok;
}
bool ChainsEngine::popTake(ResampleTake* t) { return takes_->pop(t); }
void ChainsEngine::releaseTake(const ResampleTake& t) { resample_release(t); }
// C4: see chains.h (THE LIFETIME RULE OF A TAKE). Control thread (the queue's one consumer). The sink copies; the buffers go back to their module at once (Resample::release clears its lent flag).
int ChainsEngine::drainTakes() {
  int n = 0; ResampleTake t;
  while (takes_->pop(&t)) { if (sink_) sink_(sinkUser_, focus_, t); resample_release(t); n++; }
  return n;
}
// Offline only: the render thread is the one thread (inlineService_), so it may consume the queue itself. The takes are released unread (an offline render has no consumer of takes: SongRenderer never reads them).
void ChainsEngine::dropTakesInline() { ResampleTake t; while (takes_->pop(&t)) resample_release(t); }

// ---- inspection -----------------------------------------------------------------------------------------------------------------------------------------------
std::vector<std::string> ChainsEngine::order() const { std::vector<std::string> r; for (ModNode* m : p_->order) r.push_back(m->id); return r; }
std::vector<waves::Cable> ChainsEngine::cables() const { std::vector<waves::Cable> r; for (const auto& c : p_->cables) r.push_back(waves::Cable{c.a0, c.a1, c.b0, c.b1, c.fb}); return r; }
uint32_t ChainsEngine::graphVer() const { return p_->ver; }
int ChainsEngine::instances() const { return p_->instances; }
bool ChainsEngine::isActive(std::string_view id) const { ModNode* m = p_->find(std::string(id)); if (!m) return false; if (focus_ < 0) return true; return (telemetryOn_ ? p_->actTel : p_->act)[(size_t)m->idx] != 0; }
bool ChainsEngine::isBypassed(std::string_view id) const { ModNode* m = p_->find(std::string(id)); return m && m->bypassed; }
int ChainsEngine::bypassNumber(std::string_view id) const { ModNode* m = p_->find(std::string(id)); return m ? p_->bn[(size_t)m->idx] : 0; }
double ChainsEngine::param(std::string_view id, std::string_view name) const {
  ModNode* m = p_->find(std::string(id)); if (!m) return NAN; const int k = waves::wparam(*m->wi, name); return k < 0 ? NAN : m->base[(size_t)k];
}
float* ChainsEngine::outBuf(std::string_view id, std::string_view port) { ModNode* m = p_->find(std::string(id)); if (!m || m->slots.empty()) return nullptr; const int k = waves::wport_out(*m->wi, port); return k < 0 ? nullptr : m->slots[0].out[k]; }
float* ChainsEngine::inBuf(std::string_view id, std::string_view port) { ModNode* m = p_->find(std::string(id)); if (!m || m->slots.empty()) return nullptr; const int k = waves::wport_in(*m->wi, port); return k < 0 ? nullptr : m->slots[0].in[k]; }

// ---- ChainsProcessor's mix-down -------------------------------------------------------------------------------------------------------------------------------
void chains_mixdown(const ChainsEngine& e, float* L, float* R, int n) {
  for (int i = 0; i < n; i++) { L[i] = 0; R[i] = 0; }
  int nb = 0; const int* l = e.writtenBuses(&nb);
  for (int j = 0; j < nb; j++) {
    const float* bl = e.bus(l[j] + 1); const float* br = e.busR(l[j] + 1);
    for (int i = 0; i < n; i++) { L[i] = (float)((double)L[i] + (double)bl[i]); R[i] = (float)((double)R[i] + (double)br[i]); }
  }
  for (int i = 0; i < n; i++) { L[i] = (float)modfx::soft((double)L[i]); R[i] = (float)modfx::soft((double)R[i]); }
  for (int i = 0; i < n; i++) { if (L[i] - L[i] != 0) L[i] = 0; if (R[i] - R[i] != 0) R[i] = 0; }   // W-3: the standalone output's guard (const engine: not counted)
}
void ChainsEngine::scrubOut(float* L, float* R, int n) {
  if (L) for (int i = 0; i < n; i++) if (L[i] - L[i] != 0) { L[i] = 0; stats_.nanScrubs++; }
  if (R) for (int i = 0; i < n; i++) if (R[i] - R[i] != 0) { R[i] = 0; stats_.nanScrubs++; }
}

// ---- ThunderChains: one node per track ------------------------------------------------------------------------------------------------------------------------
static EngineOptions withFocus(EngineOptions o, int track) { o.focus = track; return o; }
ChainsNode::ChainsNode(double sr, int track, const EngineOptions& o, Host* host)
    : eng_(sr, withFocus(o, std::max(0, std::min(kChannels - 1, track))), host), track_(std::max(0, std::min(kChannels - 1, track))) {
  tmpL_.reset(new float[(size_t)kChannels * kBlock]()); tmpR_.reset(new float[(size_t)kChannels * kBlock]());
}
bool ChainsNode::process(const NodeIn& in, NodeOut& out, int n) {
  if (n > 4096) {   // tcChunks: fails soft, silence
    if (out.L) std::memset(out.L, 0, sizeof(float) * (size_t)n); if (out.R) std::memset(out.R, 0, sizeof(float) * (size_t)n);
    for (int k = 0; k < out.nSends; k++) if (out.sends && out.sends[k]) std::memset(out.sends[k], 0, sizeof(float) * (size_t)n);
    failedLong_++; return true;
  }
  if (n <= kBlock) return p1(in, out, n, 0, n);
  bool ok = true;
  for (int a = 0; a < n && ok; a += kBlock) ok = p1(in, out, n, a, std::min(kBlock, n - a));
  return ok;
}
bool ChainsNode::p1(const NodeIn& in, NodeOut& out, int /*n*/, int a, int len) {
  ChainsEngine& e = eng_;
  auto off = [&](const float* p) -> const float* { return p ? p + a : nullptr; };
  if (in.byp) for (int k = 1; k <= kBypSwitches; k++) e.setBypassSwitch(k, in.byp[k - 1]);
  if (in.kn) for (int k = 1; k <= kKnobs; k++) e.setBypassSwitch(kBypSwitches + k, in.kn[k - 1]);   // PATCH KNOBS: KN1-KN8 (the node's k1..k8, read each block)
  // this track's input into the engine's per-track buffers (the slots filled last block are cleared first)
  for (int j = 0; j < ntw_; j++) { std::memset(tmpL_.get() + (size_t)tw_[j] * kBlock, 0, sizeof(float) * kBlock); std::memset(tmpR_.get() + (size_t)tw_[j] * kBlock, 0, sizeof(float) * kBlock); }
  ntw_ = 0;
  if (in.inL) { std::memcpy(tmpL_.get() + (size_t)track_ * kBlock, in.inL + a, sizeof(float) * (size_t)len); std::memcpy(tmpR_.get() + (size_t)track_ * kBlock, (in.inR ? in.inR : in.inL) + a, sizeof(float) * (size_t)len); tw_[ntw_++] = track_; }
  // BUS FEEDS: the other tracks this node takes in, as stereo pairs, in busMap's order
  const std::vector<int>& bm = e.busMap();
  for (int j = 0; j < (int)bm.size() && j < kMaxFeeds; j++) {
    const int t = bm[(size_t)j]; if (t == track_ || 2 * j >= in.nFeeds * 2 || !in.feeds || !in.feeds[2 * j]) continue;
    if (j >= in.nFeeds) continue;
    std::memcpy(tmpL_.get() + (size_t)t * kBlock, in.feeds[2 * j] + a, sizeof(float) * (size_t)len);
    std::memcpy(tmpR_.get() + (size_t)t * kBlock, (in.feeds[2 * j + 1] ? in.feeds[2 * j + 1] : in.feeds[2 * j]) + a, sizeof(float) * (size_t)len);
    bool seen = false; for (int q = 0; q < ntw_; q++) if (tw_[q] == t) seen = true; if (!seen) tw_[ntw_++] = t;
  }
  e.setTrackInputs(tmpL_.get(), tmpR_.get(), kChannels);
  e.setSidechain(off(in.scL), off(in.scR ? in.scR : in.scL), len);
  const float* tp[kMaxTaps]; int nt = 0; if (in.taps && in.nTaps > 0) { nt = std::min(in.nTaps, kMaxTaps); for (int k = 0; k < nt; k++) tp[k] = off(in.taps[k]); }
  e.setTaps(nt ? tp : nullptr, nt);
  const float* sp[kSends]; for (int k = 0; k < kSends; k++) sp[k] = (in.sends && k < in.nSends) ? off(in.sends[k]) : nullptr;
  e.setSendIn(sp, kSends);
  e.process(len);   // (a failed block clears the buses: the output below is silence)
  const float* bl = e.bus(track_ + 1); const float* br = e.busR(track_ + 1);
  if (out.L) std::memcpy(out.L + a, bl, sizeof(float) * (size_t)len);
  if (out.R && out.R != out.L) std::memcpy(out.R + a, br, sizeof(float) * (size_t)len);
  e.scrubOut(out.L ? out.L + a : nullptr, (out.R && out.R != out.L) ? out.R + a : nullptr, len);   // W-3 scrubOut: a non-finite sample never leaves the node
  if (out.sends) for (int k = 0; k < out.nSends && k < kSends; k++) if (out.sends[k]) std::memcpy(out.sends[k] + a, e.sendOut(k), sizeof(float) * (size_t)len);
  return true;
}

}  // namespace chains
}  // namespace thunder
