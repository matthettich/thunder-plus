// H7 (Windows backend's logic, runs everywhere): midi_slots.h makes stable keys from (name, occurrence) over an OS list whose indices move, and the registry keeps tokens on them.
#include "check.h"
#include "midi_registry.h"
#include "midi_slots.h"

using namespace tpd;
using Rows = std::vector<MidiSlotTable::Row>;

static int64_t keyOf(const Rows& r, const std::string& name, int nth = 0) { for (const auto& x : r) if (x.name == name && nth-- == 0) return x.key; return -1; }

int main() {
  MidiSlotTable t;
  Rows r1 = t.match({"Synth A", "Pad", "Synth A"});
  CHECK(r1.size() == 3 && r1[0].index == 0 && r1[1].index == 1 && r1[2].index == 2, "rows follow the OS order");
  CHECK(r1[0].key != r1[1].key && r1[0].key != r1[2].key && r1[1].key != r1[2].key, "three distinct keys");
  const int64_t a1 = keyOf(r1, "Synth A", 0), a2 = keyOf(r1, "Synth A", 1), pad = keyOf(r1, "Pad");

  Rows r2 = t.match({"Synth A", "Pad", "Synth A"});
  CHECK(keyOf(r2, "Synth A", 0) == a1 && keyOf(r2, "Synth A", 1) == a2 && keyOf(r2, "Pad") == pad, "a second scan of the same list keeps every key");

  // a different device unplugged from the front: indices move, keys do not
  Rows r3 = t.match({"Pad", "Synth A", "Synth A"});
  CHECK(keyOf(r3, "Pad") == pad && r3[0].index == 0, "Pad keeps its key at a new index");
  CHECK(keyOf(r3, "Synth A", 0) == a1 && keyOf(r3, "Synth A", 1) == a2, "the two Synth A keep theirs");
  CHECK(MidiSlotTable::indexOf(r3, a2) == 2 && MidiSlotTable::indexOf(r3, 9999) == -1, "indexOf finds the index now, -1 for an unknown key");

  // a new device: a new key, never one used before; the gone one's key is not reused when it comes back
  Rows r4 = t.match({"Pad", "Synth A", "Keys"});
  const int64_t keys = keyOf(r4, "Keys");
  CHECK(keys != a1 && keys != a2 && keys != pad && keyOf(r4, "Synth A", 1) == -1, "Keys is new; the second Synth A is gone");
  Rows r5 = t.match({"Pad", "Synth A", "Synth A", "Keys"});
  CHECK(keyOf(r5, "Synth A", 1) != a2 && keyOf(r5, "Synth A", 1) > keys, "a returning port gets a NEW key (its token is not recycled)");

  // duplicates: when the count of a name changes (either way), EVERY key of that name is new, so no dead handle is kept; other names are untouched
  { MidiSlotTable d;
    Rows x1 = d.match({"Pad", "Synth A", "Synth A"});
    const int64_t p0 = keyOf(x1, "Pad"), s0 = keyOf(x1, "Synth A", 0), s1 = keyOf(x1, "Synth A", 1);
    Rows x2 = d.match({"Pad", "Synth A"});   // the first Synth A unplugged
    CHECK(keyOf(x2, "Synth A") != s0 && keyOf(x2, "Synth A") != s1, "2 -> 1: the survivor gets a new key (its old handle may be the dead one)");
    CHECK(keyOf(x2, "Pad") == p0, "Pad is untouched");
    const int64_t s2 = keyOf(x2, "Synth A");
    Rows x3 = d.match({"Pad", "Synth A", "Synth A"});   // plugged back
    CHECK(keyOf(x3, "Synth A", 0) != s2 && keyOf(x3, "Synth A", 1) != s2 && keyOf(x3, "Synth A", 0) != keyOf(x3, "Synth A", 1), "1 -> 2: both get new keys");
    Rows x4 = d.match({"Pad", "Synth A", "Synth A"});
    CHECK(keyOf(x4, "Synth A", 0) == keyOf(x3, "Synth A", 0) && keyOf(x4, "Synth A", 1) == keyOf(x3, "Synth A", 1), "an unchanged count keeps the keys");
    Rows x5 = d.match({"Synth A", "Synth A", "Synth A"});   // a third arrives and Pad leaves
    CHECK(keyOf(x5, "Synth A", 0) != keyOf(x4, "Synth A", 0) && keyOf(x5, "Synth A", 1) != keyOf(x4, "Synth A", 1), "2 -> 3: all new");
    MidiSlotTable u; Rows y1 = u.match({"Keys"}), y2 = u.match({"Keys", "Pad"});
    CHECK(keyOf(y1, "Keys") == keyOf(y2, "Keys"), "a single port of its name keeps its key when another port appears");
    // through the registry: the whole group goes and comes back (the manager closes and reopens every one)
    MidiSlotTable t3; MidiRegistry reg3;
    reg3.update(MidiSlotTable::scan(t3.match({"Synth A", "Synth A"})));
    MidiDiff dd = reg3.update(MidiSlotTable::scan(t3.match({"Synth A"})));
    CHECK(dd.removed.size() == 2 && dd.added.size() == 1, "registry: both old ports removed, the survivor added anew (%d removed, %d added)", (int)dd.removed.size(), (int)dd.added.size());
  }

  // through the registry: tokens follow keys, ids carry the " #2"
  MidiSlotTable t2; MidiRegistry reg;
  MidiDiff d1 = reg.update(MidiSlotTable::scan(t2.match({"Synth A", "Pad", "Synth A"})));
  CHECK(d1.added.size() == 3, "three ports added");
  uint64_t padTok = 0; std::string id2;
  for (const auto& e : reg.entries()) { if (e.name == "Pad") padTok = e.token; if (e.name == "Synth A #2") id2 = e.id; }
  CHECK(id2 == "n:Synth A #2", "the second Synth A is 'n:Synth A #2' (%s)", id2.c_str());
  MidiDiff d2 = reg.update(MidiSlotTable::scan(t2.match({"Pad", "Synth A", "Synth A"})));
  CHECK(d2.empty() && d2.kept.size() == 3, "the same ports at new indices: nothing added, removed or changed");
  uint64_t padTok2 = 0; for (const auto& e : reg.entries()) if (e.name == "Pad") padTok2 = e.token;
  CHECK(padTok != 0 && padTok == padTok2, "Pad keeps its token");
  MidiDiff d3 = reg.update(MidiSlotTable::scan(t2.match({"Synth A", "Synth A"})));
  CHECK(d3.removed.size() == 1 && d3.removed[0].name == "Pad" && d3.added.empty(), "unplugging Pad removes exactly Pad");

  // an empty name still takes an index
  Rows r6 = MidiSlotTable().match({"", "X"});
  CHECK(r6.size() == 2 && r6[1].index == 1, "empty name keeps its place");
  DONE("test_midi_slots");
}
