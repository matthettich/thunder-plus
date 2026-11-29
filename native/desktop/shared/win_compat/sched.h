// MSVC only: midi_out.cpp (the Android shell's file, compiled in place) includes <sched.h>, which Windows lacks. sched_yield() itself comes from win_midi_shim.h (force-included); this stub only lets the include resolve.
// Put on the include path for that one file (native/desktop/CMakeLists.txt) and nowhere else.
#pragma once
