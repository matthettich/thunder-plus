#!/bin/sh
# U33: the copy of the pinned pump checkout that HOST builds compile (core/pump/CMakeLists.txt). Any patch here is a read or write outside a table found by AddressSanitizer in the fuzz of the
# synths (tests/test_pumpsynth_fuzz.cpp), minimal, and commented with the file, the line, the table's size and what triggers it. The owner's code is not copied into the repo: this makes
# a copy in the build folder. The wasm builds (build-wasm.sh, the web app's pump.wasm / pump-synth.wasm) are NOT patched: their bytes stay what the pin builds (third_party/PINS.md).
# Since pump e43ee10 (pump PR #6, fix/synth-table-reads; the pin moved past it to a4635be on 29 Nov) the four patches this script carried (WOB sub phase wrap, BandWaves::read, GLOSS DigiWaves::read, the SynthBase::run insertion sort)
# are upstream and are GONE from here (docs/port/REPIN-NATIVE-NOTES.md). (1 Dec: the PS block at the END of this script adds the pump_prepare / pump_adopt API and two thread-safety changes, host builds only.) No bug-fix patch is left: f4 aligned(16) is upstream since 59d7ea5. Instead the script FAILS when the checkout does not hold those fixes (a pin moved back to an older commit would silently
# reintroduce the over-reads and the per-block allocation).
# Usage: prepare-pump.sh PUMP_PIN_DIR OUT      (OUT gets common/ wasm/ plugins/)
set -e
P=$1; O=$2
[ -n "$P" ] && [ -n "$O" ] || { echo "usage: prepare-pump.sh PUMP_DIR OUT" >&2; exit 2; }
# the tree is a copy of the pin (common/ wasm/ plugins/); until 6 Dec it had two files of c034b67 laid over it (the old TUNE / STUTTER overlay, gone since the page ships a pump.wasm built from the pin)
rm -rf "$O"; mkdir -p "$O"
for d in common wasm plugins; do cp -r "$P/$d" "$O/$d"; done
[ ! -d "$O/plugins/machine" ] || { echo "prepare-pump.sh: plugins/machine (GPL) is in the checkout" >&2; exit 1; }
# The upstream fixes this script used to patch in (each must be there exactly once):
need() { [ "$(grep -cF -- "$2" "$O/$1")" -eq 1 ] || { echo "prepare-pump.sh: $1 does not hold the upstream fix (expected once: $2): the pin is older than it must be" >&2; exit 1; }; }
need plugins/wob/WobEngine.hpp 'if (subPh >= 1.0) subPh -= std::floor(subPh);'
need common/dsp/Synth.hpp 'if (i >= n) { x -= n; i = 0; }'
need plugins/gloss/GlossEngine.hpp 'if (i >= kN) { x -= kN; i = 0; }'
need wasm/pump_synth.cpp 'while (j > 0 && m.offset < q[j - 1].offset)'
! grep -q 'std::stable_sort(' "$O/wasm/pump_synth.cpp" || { echo "prepare-pump.sh: pump_synth.cpp still calls std::stable_sort" >&2; exit 1; }
# W-PUMP: `aligned(16)` on SPRING's f4 vector type (BOING crashed on Windows without it: under the Microsoft ABI the MSVC STL's `#pragma pack(8)` capped the type's natural alignment inside std::array). A patch here
# until pump 59d7ea5 (pump PR #9), upstream since: checked like the others.
need plugins/spring/SpringEngine.hpp 'typedef float f4 __attribute__((vector_size(16), aligned(16)));'

# PS (1 Dec, the pump spare): the instance-in-advance API, for HOST builds only (the wasm builds use the pin as it is: pump.wasm stays byte-identical, PINS.md). A resting pump slot that wakes needs a FRESH instance
# (the JS makes one); making it (pump_new) allocates and writes the handle table, so natively it is made on the control thread beforehand and swapped in by the audio thread:
#   pump_prepare(type, sr, values, n)   what pump_new does with `values` (NaN = the default; n <= 512) on the stage, but WITHOUT the stage and WITHOUT the handle table: returns the instance (nullptr: refused). May allocate;
#                                       callable from a control thread with NO gate while the audio thread runs pump_process on other handles (docs/port/PP-NOTES.md, "Globals checked")
#   pump_prepare_state(inst, key, val)  pump_state_set on a prepared instance, with the texts as arguments (pump_text is shared: not touched)
#   pump_adopt(h, inst)                 audio thread, inside the host's gate: inst takes handle h's place in the table and what was there is returned, detached and NOT freed (h stale: inst is returned as it came). No allocation, no lock
#   pump_discard(inst)                  frees a prepared or detached instance; any thread but the audio thread, no gate (it never touches the table)
# Two statics that a constructor reads are not safe for a second thread making an instance at the same time, and are made so (same values, same bits):
#   shimRate() (DistrhoPlugin.hpp): written by every creative effect's constructor, read by its Plugin's: thread_local (write and read are one constructor call on one thread)
#   crush::dacErrors() (CrushEngine.hpp): a hand-rolled lazy init (`static bool`) read while running: initialised once at program start (static initialiser appended to wasm/fx/crush.cpp), before any thread runs
need wasm/shim/DistrhoPlugin.hpp 'inline double& shimRate() { static double r = 48000.0; return r; }'
sed -i.bak 's/inline double& shimRate() { static double r = 48000.0; return r; }/inline double\& shimRate() { static thread_local double r = 48000.0; return r; }/' "$O/wasm/shim/DistrhoPlugin.hpp"; rm -f "$O/wasm/shim/DistrhoPlugin.hpp.bak"
need wasm/shim/DistrhoPlugin.hpp 'static thread_local double r = 48000.0;'
need wasm/Handles.hpp '    void remove(int h)'
need wasm/pump_wasm.cpp 'PUMP_API void pump_state_set(int h)'
need wasm/fx/crush.cpp 'PUMP_RUNNER(crush, PluginCrush)'
cat >> "$O/wasm/fx/crush.cpp" <<'XEOF'

// PS (Thunder host builds, prepare-pump.sh): dacErrors()'s lazy table is built here, before main, so no two threads ever race to build it.
namespace { const bool pumpHostDacWarm = (pump::crush::dacErrors(), true); }
XEOF
# Handles.hpp: swapAt, public, next to remove(): the entry of handle h takes p and gives back what it held (no allocation: unique_ptr release / reset)
awk '/^    void remove\(int h\)$/ && !done { print "    // PS (Thunder host builds): p takes the entry of handle h, the instance that was there is returned detached (not freed). A stale handle: p is returned and nothing changes. Allocation-free."; print "    T* swapAt(int h, T* p)"; print "    {"; print "        if (!at(h)) return p;"; print "        std::unique_ptr<T>& e = objs[(size_t)h & (size_t)(kMaxSlots - 1)];"; print "        T* old = e.release(); e.reset(p); return old;"; print "    }"; done = 1 } { print }' "$O/wasm/Handles.hpp" > "$O/wasm/Handles.hpp.new" && mv "$O/wasm/Handles.hpp.new" "$O/wasm/Handles.hpp"
need wasm/Handles.hpp '    T* swapAt(int h, T* p)'
cat >> "$O/wasm/pump_wasm.cpp" <<'XEOF'

// ---- PS (Thunder host builds only: prepare-pump.sh; the wasm build never sees this). An instance made BEFORE it is needed, and swapped into a handle by the audio thread. ----
// pump_prepare is pump_new's body with the values handed in (NaN = default) instead of read from the stage, and with the result not entered in the handle table: it touches no pumpwasm global.
PUMP_API void* pump_prepare(int type, double sr, const float* values, int n)
{
    if (type < 0 || type >= kNumTypes || !(sr > 1000.0 && sr <= 768000.0)) return nullptr;
    try
    {
        std::unique_ptr<HostBase> s(make(type, sr));
        if (!s) return nullptr;
        for (int i = 0; i < s->numParams && i < kStage && i < n; ++i) if (values[i] == values[i]) s->requested[(size_t)i] = values[i];
        s->commit();
        s->activate();
        return s.release();
    }
    catch (...) { return nullptr; }
}
// pump_state_set with the key and the value as arguments (the caller applies pump_state_set's own limits)
PUMP_API void pump_prepare_state(void* inst, const char* key, const char* value) { if (inst) static_cast<HostBase*>(inst)->setState(key, value); }
PUMP_API void* pump_adopt(int h, void* inst) { return slots.swapAt(h, static_cast<HostBase*>(inst)); }
PUMP_API void pump_discard(void* inst) { delete static_cast<HostBase*>(inst); }
XEOF
need wasm/pump_wasm.cpp 'PUMP_API void* pump_prepare(int type, double sr, const float* values, int n)'
need wasm/pump_wasm.cpp 'PUMP_API void* pump_adopt(int h, void* inst)'

