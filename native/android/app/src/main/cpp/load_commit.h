// NAT-020 / 021 / 022: what a song / kit / pad.set load remembers for SongFit and the next load (the cached song, kit and slot list) is committed only after the core CONFIRMED the publish.
//   rc == 0      : the task returned 0 on the control thread: commit now.
//   rc == -1000  : the task was dropped before it started (LiveEngine::call): nothing changed, commit nothing.
//   rc == -1001  : the wait timed out while the task was RUNNING: it may still succeed. The load keeps a PendingLoad; the task itself sets `published` (an atomic: the control thread takes NO lock) when its
//                  work returned 0, and the shell promotes the pending state the next time it reads the cache (fit / the next load, under its life lock).
//   anything else: the publish failed: commit nothing.
// Plain C++ (no Android header): shared by the Android JNI shell and the desktop LiveHost.
#ifndef TPA_LOAD_COMMIT_H
#define TPA_LOAD_COMMIT_H

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "rt/json.h"

namespace tpa {

struct PendingLoad {
  std::atomic<bool> published{false};                 // set by the control-thread task when its work returned 0 (no lock, no allocation)
  std::shared_ptr<std::string> songText; double bpm = 120, lpb = 4;   // a song load
  bool vtrk = false;                                  // a song load: its vars.vtrk
  std::shared_ptr<std::string> kitText; std::shared_ptr<thunder::JsonDoc> kitDoc;   // a kit load or pad.set
  std::vector<int> slots;                             // kit.load: the pads the load filled
  int padSlot = -1; bool rendered = false;            // pad.set: the slot, and whether the core rendered it (else its pad was removed)
};

// The slot list after a pad.set of `slot` (rendered: the pad is in; else removed when the publish worked). `ok` false: the call failed, it may have put the pad in.
inline void padSlotUpdate(std::vector<int>& lastSlots, int slot, bool rendered, bool ok) {
  const bool have = std::find(lastSlots.begin(), lastSlots.end(), slot) != lastSlots.end();
  if (rendered) { if (!have) lastSlots.push_back(slot); }
  else if (ok && have) lastSlots.erase(std::remove(lastSlots.begin(), lastSlots.end(), slot), lastSlots.end());
}

}  // namespace tpa
#endif
