#!/bin/sh
# ThreadSanitizer run of the engine / live host / desktop session tests (not a CI job: see docs/port/TSAN-TEARDOWN-NOTES.md).
# Usage: native/tools/tsan.sh [BUILD_DIR]   (default /tmp/thunder-tsan)   Env: TSAN_TARGETS (override the list), CXX/CC (default g++/gcc).
# GCC's libtsan is used by default: the Ubuntu clang package ships no libclang_rt.tsan. Needs ~10 min to build on 2 cores, -O1 -g.
# Prints the number of UNIQUE reports (by the pair of top frames) and the per-test exit codes (66 = TSan reported). Reports are in BUILD_DIR/logs.
set -e
H=$(cd "$(dirname "$0")/.." && pwd)
B=$(realpath -m "${1:-/tmp/thunder-tsan}")
T=${TSAN_TARGETS:-"test_desktop_live_host test_desktop_audio_session test_desktop_session test_desktop_start_rollback test_desktop_desktop_api test_desktop_thread_guard test_desktop_input_capture test_desktop_midi_manager test_desktop_pump test_chains_host test_chains_threads test_live_threads test_live_chains_threads test_live_capi test_live_capi_dead test_live_free test_live_pool test_live_reset test_live_events test_live_idle test_live_midi test_live_transport test_live_waves_nan test_midi_api test_midiport"}
F="-fsanitize=thread -g -O1 -fno-omit-frame-pointer"
cmake -G Ninja -S "$H" -B "$B" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="${CC:-gcc}" -DCMAKE_CXX_COMPILER="${CXX:-g++}" \
  -DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread" -DCMAKE_CXX_FLAGS_RELEASE="-O1 -g" -DCMAKE_C_FLAGS_RELEASE="-O1 -g" >/dev/null
# shellcheck disable=SC2086
ninja -C "$B" -j2 $T
mkdir -p "$B/logs"; rm -f "$B"/logs/*
for t in $T; do
  exe=$(find "$B" -name "$t" -type f -perm -u+x | head -1)
  ( cd "$(dirname "$exe")" && TSAN_OPTIONS="halt_on_error=0 log_path=$B/logs/$t" timeout 600 "./$t" >"$B/logs/$t.out" 2>&1; echo "$t rc=$?" ) || true
done
python3 - "$B/logs" <<'PY'
import sys, glob, re
seen = {}
for f in glob.glob(sys.argv[1] + '/*.[0-9]*'):
    for rep in open(f).read().split('==================\n'):
        if 'WARNING: ThreadSanitizer' not in rep: continue
        kind = rep.split('\n')[0].split(': ')[-1].split(' (')[0]
        sides = []
        for blk in re.split(r'\n\n', rep):
            m = re.search(r'#\d+ (\S.*?) (\S+/native/\S+?):(\d+)', blk)
            if m and re.search(r'^\s*(Write|Read|Previous|Atomic)', blk, re.M): sides.append('%s:%s' % (m.group(2).split('/native/')[1], m.group(3)))
        seen.setdefault((kind,) + tuple(sorted(sides[:2])), f)
print('unique reports:', len(seen))
for k in sorted(seen): print('  ', ' <-> '.join(k))
PY
