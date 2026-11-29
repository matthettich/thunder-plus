// F4d: adpf.h's session life with fake APerformanceHint functions (no Android): one session per callback thread, made by the
// poller and never on the audio thread, reports only for the thread it was made for, target updates, re-route (new thread) keeps
// the old session until reset, the cap, reset closes everything, and a missing manager leaves it off.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <set>
#include <thread>
#include <vector>
#include "adpf.h"
using namespace tpa;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
namespace {
int mgrTok, made = 0, closed = 0, updates = 0; std::atomic<int> reports{0}; int64_t lastTarget = 0, lastActual = 0; int32_t lastTid = 0; std::set<void*> open;
std::vector<int*> handles; std::thread::id audioThread; bool createdOnAudio = false;
void* fGet() { return &mgrTok; }
void* fCreate(void* m, const int32_t* t, size_t n, int64_t tg) { if (m != &mgrTok || n != 1) return nullptr; if (std::this_thread::get_id() == audioThread) createdOnAudio = true; made++; lastTid = t[0]; lastTarget = tg; int* h = new int(t[0]); handles.push_back(h); open.insert(h); return h; }
int fUpdate(void* s, int64_t tg) { if (!open.count(s)) return -1; updates++; lastTarget = tg; return 0; }
int fReport(void* s, int64_t a) { if (!open.count(s)) return -1; reports++; lastActual = a; return 0; }
void fClose(void* s) { if (open.erase(s)) closed++; }
AdpfFns fakes() { AdpfFns f; f.getManager = fGet; f.create = fCreate; f.update = fUpdate; f.report = fReport; f.close = fClose; return f; }
}
int main() {
  { Adpf a; AdpfFns f = fakes(); f.getManager = nullptr; a.init(f); CHECK(!a.available(), "no manager: off"); a.onCallback(5, 1000); a.tick(16000000); CHECK(made == 0 && reports == 0, "off does nothing"); CHECK(std::strstr(a.line().c_str(), "adpf off"), "line says off"); }
  Adpf a; a.init(fakes()); CHECK(a.available(), "available");
  a.tick(16000000); CHECK(made == 0, "no session before the callback has run (no thread known)");
  audioThread = std::this_thread::get_id();
  a.onCallback(101, 3000000); CHECK(reports == 0, "no report before the poller made the session");
  audioThread = std::thread::id(); a.tick(16000000); CHECK(made == 1 && lastTid == 101 && lastTarget == 16000000, "session for the callback's thread, target the period");
  a.onCallback(101, 3100000); CHECK(reports == 1 && lastActual == 3100000, "report the work");
  a.onCallback(101, 0); CHECK(reports == 1, "a zero time is not reported");
  a.tick(16000000); CHECK(updates == 0 && made == 1, "same period: nothing");
  a.tick(8000000); CHECK(updates == 1 && lastTarget == 8000000, "target follows the callback size");
  // re-route: a new callback thread
  a.onCallback(202, 2000000); CHECK(reports == 1, "a new thread is not reported on the old thread's session");
  a.tick(8000000); CHECK(made == 2 && lastTid == 202 && closed == 0, "a new session for the new thread; the old one stays open until reset");
  a.onCallback(202, 2500000); CHECK(reports == 2, "the new thread reports");
  for (int t = 300; t < 310; t++) { a.onCallback(t, 1000); a.tick(8000000); }
  CHECK(made == Adpf::kMax && a.sessions() == Adpf::kMax, "at most %d sessions a stream (made %d)", Adpf::kMax, made);
  CHECK(std::strstr(a.line().c_str(), "cap reached"), "line says the cap was reached: %s", a.line().c_str());
  a.reset(); CHECK(closed == Adpf::kMax && open.empty(), "reset closes every session (%d closed)", closed);
  const int r0 = reports; a.onCallback(400, 1000); CHECK(reports == r0, "no report after reset until a new session");
  a.tick(16000000); CHECK(made == Adpf::kMax + 1, "a new stream gets a new session after reset");
  a.onCallback(400, 5000); CHECK(reports == r0 + 1, "and reports");
  CHECK(!createdOnAudio, "no session was created on the audio thread");
  // the audio side alone on its own thread while the poller ticks (TSan by hand): no crash, reports land
  { std::atomic<bool> stop{false}; std::thread au([&] { while (!stop) a.onCallback(400, 4000); }); const int rb = reports; for (int i = 0; i < 1000 || (reports < rb + 1000 && i < 2000000); i++) a.tick(16000000 + (i % 2) * 1000); stop = true; au.join(); CHECK(reports >= rb + 1000, "reports while the poller ticks: %d", reports - rb); }
  a.reset();
  for (int* h : handles) delete h;
  std::printf("%s: adpf %d sessions made, %d closed, %d reports\n", fails ? "FAIL" : "PASS", made, closed, reports.load());
  return fails ? 1 : 0;
}
