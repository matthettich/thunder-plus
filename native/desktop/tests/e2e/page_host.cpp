#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <mutex>
#include <thread>
#include "bridge_session.h"
#include "test_audio.h"
int main() {
  std::ios::sync_with_stdio(false);
  std::atomic<ManualOut*> mo{nullptr}; std::atomic<bool> run{true}; std::atomic<float> peak{0.f};
  tpd::LiveHost host([&] { auto o = std::unique_ptr<ManualOut>(new ManualOut(48000)); mo = o.get(); return std::unique_ptr<tpd::AudioOut>(std::move(o)); });
  std::mutex m; auto put = [&](const std::string& l) { std::lock_guard<std::mutex> g(m); std::cout << l << "\n"; std::cout.flush(); };
  std::thread dev([&] { auto t = std::chrono::steady_clock::now(); int k = 0; while (run) { ManualOut* o = mo; if (o && host.active()) for (float v : o->tick(480)) { const float a = std::fabs(v); if (a > peak.load()) peak = a; }
    if (++k % 10 == 0) put("{\"t\":\"zz.peak\",\"pk\":" + std::to_string(peak.exchange(0.f)) + "}"); t += std::chrono::milliseconds(10); std::this_thread::sleep_until(t); } });
  { tpd::SessionIo io; io.devWatchMs = 0; tpd::BridgeSession s(host, put, nullptr, io); std::string l; while (std::getline(std::cin, l)) if (l.compare(0, 2, "D:")) s.post(l); }
  run = false; dev.join(); return 0;
}
