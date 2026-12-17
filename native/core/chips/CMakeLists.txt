# The chip emulators of the chip layers (nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm; src/engine/layer_chips.cpp), compiled from the UNCHANGED upstream sources in third_party/ (pins: third_party/PINS.md).
#
# LICENSING (owner decision, 17 Dec 2026): the three Nuked cores are LGPL-2.1-or-later and must stay replaceable by the user, so each is its OWN SHARED LIBRARY, linked dynamically by thunder_core and packaged next to
# the program: Windows .dll beside the .exe (the add_executable wrapper in native/CMakeLists.txt and the shell's own copy steps), macOS .dylib in the app bundle's Contents/Frameworks, Android .so in the APK's lib/<abi>
# (every shared library target of the CMake project is packaged by Gradle), Linux .so beside the build's RPATH. Thunder Plus's own code (src/engine/chip_nuked.cpp, layer_chips.cpp) only calls their public C API.
# ymfm (Aaron Giles) is BSD-3-Clause: a static library. If a target cannot load shared libraries (iOS, the wasm core), build with -DTHUNDER_CHIPS_STATIC=ON: the Nuked cores are then static (an IF-SOLD.md CHANGE row).
option(THUNDER_CHIPS_STATIC "Build the Nuked chip cores (LGPL-2.1+) as static libraries instead of shared ones (targets that cannot load shared libraries; see docs/port/IF-SOLD.md)" OFF)
set(TPC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)
if(THUNDER_CHIPS_STATIC)
  set(_nk_kind STATIC)
else()
  set(_nk_kind SHARED)
endif()
function(thunder_nuked name dir src)
  add_library(${name} ${_nk_kind} ${TPC}/${dir}/${src})
  target_include_directories(${name} SYSTEM PUBLIC ${TPC}/${dir})
  set_target_properties(${name} PROPERTIES POSITION_INDEPENDENT_CODE ON WINDOWS_EXPORT_ALL_SYMBOLS ON C_VISIBILITY_PRESET default)
  if(NOT MSVC)
    target_compile_options(${name} PRIVATE -w -ffp-contract=off)   # unchanged upstream sources: their warnings are not ours to fix
  endif()
endfunction()
thunder_nuked(nuked_opl3 nuked-opl3 opl3.c)
thunder_nuked(nuked_opn2 nuked-opn2 ym3438.c)
thunder_nuked(nuked_opm nuked-opm opm.c)

# ymfm: FM parts only (the wrapper clocks the FM engines; the ADPCM / SSG code is compiled in because the chip classes hold it). inst_opl.cpp / inst_opn.cpp are the web build's own instantiation units (include ymfm_opl.cpp /
# ymfm_opn.cpp unchanged); ymfm_inst_opm.cpp / ymfm_inst_opz.cpp / ymfm_inst_opll.cpp are the same for OPM / OPZ / OPLL (ours: GCC leaves no out-of-line copy of the OPM / OPZ engine's clock / output otherwise); ymfm_pcm.cpp is linked because the
# YMF278B class in ymfm_opl.cpp refers to it (the wasm link drops that class with --gc-sections; never clocked). Otherwise the file list of dsp/ymfm/build.sh.
set(YM ${TPC}/ymfm)
add_library(thunder_ymfm STATIC ${YM}/inst_opl.cpp ${YM}/inst_opn.cpp ${CMAKE_CURRENT_SOURCE_DIR}/ymfm_inst_opm.cpp ${CMAKE_CURRENT_SOURCE_DIR}/ymfm_inst_opz.cpp ${CMAKE_CURRENT_SOURCE_DIR}/ymfm_inst_opll.cpp
  ${YM}/src/ymfm_adpcm.cpp ${YM}/src/ymfm_ssg.cpp ${YM}/src/ymfm_pcm.cpp)
target_include_directories(thunder_ymfm SYSTEM PUBLIC ${YM}/src)
# MSVC puts the access level into a member's mangled name. chip_ymfm.cpp reads the FM engines through `#define private public` /
# `protected public`, so on MSVC the ymfm units are compiled with the same view or the protected ym2151(intf, variant) constructor
# does not link (LNK2019). _ALLOW_KEYWORD_MACROS lets the MSVC STL accept the keyword macros. Clang / GCC (Itanium mangling) need nothing.
if(MSVC)
  target_compile_definitions(thunder_ymfm PRIVATE private=public protected=public _ALLOW_KEYWORD_MACROS)
endif()
target_compile_features(thunder_ymfm PUBLIC cxx_std_17)
set_target_properties(thunder_ymfm PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_options(thunder_ymfm PRIVATE /w)
else()
  target_compile_options(thunder_ymfm PRIVATE -w -ffp-contract=off)
endif()
