// H7 (Windows): stable port keys over an OS that has none. WinMM numbers its devices 0..n-1 in an order that changes on every hot-plug, and the MidiRegistry (midi_registry.h) ties a port's token to its key for as
// long as the port stays listed, so a raw index as the key would hand a token to the wrong device the moment one was unplugged. This table makes the key instead: a port is the pair (name, occurrence of that
// name in the OS list), and a pair seen in the previous scan keeps its key; a new pair takes the next number (never reused in this process). Pure logic, no OS call: tested on every platform (test_midi_slots.cpp).
//   LIMIT  two identical devices (same name): unplugging the FIRST makes the second the first occurrence, so the registry sees the second go and the first stay (the open handle of the stay is the dead one).
//          WinMM gives nothing to tell them apart (names are cut to 31 characters and carry no serial number); documented in docs/port/WINMM-NOTES.md.
#ifndef TPD_MIDI_SLOTS_H
#define TPD_MIDI_SLOTS_H

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "midi_registry.h"

namespace tpd {

class MidiSlotTable {
 public:
  struct Row { int64_t key; int index; std::string name; };
  // `names`: the OS list in the OS's order (position = the OS's index). An empty-string entry is still a port (its index counts). Returns one row per entry, in the same order. Not thread safe: the caller locks.
  std::vector<Row> match(const std::vector<std::string>& names) {
    std::map<std::string, int> occ;
    std::map<std::pair<std::string, int>, int64_t> next;
    std::vector<Row> rows;
    for (size_t i = 0; i < names.size(); i++) {
      const int n = occ[names[i]]++;
      auto it = slots_.find({names[i], n});
      const int64_t key = it != slots_.end() ? it->second : nextKey_++;
      next[{names[i], n}] = key;
      rows.push_back({key, (int)i, names[i]});
    }
    slots_ = std::move(next);
    return rows;
  }
  static std::vector<MidiPortScan> scan(const std::vector<Row>& rows) {
    std::vector<MidiPortScan> v;
    for (const auto& r : rows) v.push_back({r.key, r.name});
    return v;
  }
  // The OS index of `key` in `rows`, or -1.
  static int indexOf(const std::vector<Row>& rows, int64_t key) {
    for (const auto& r : rows) if (r.key == key) return r.index;
    return -1;
  }
 private:
  std::map<std::pair<std::string, int>, int64_t> slots_;
  int64_t nextKey_ = 1;
};

}  // namespace tpd
#endif
