cmake_minimum_required(VERSION 3.20)
# The oldest macOS the Mac builds run on (must be set before project()). Without it the binary's minimum is the CI runner's own SDK (macOS 26 on macos-latest, 30 Nov):
# the owner's Mac refused the test build ("You can't use this version of the application ... with this version of macOS"). 13.3: the shell guards its newer calls with @available
# (11.0, 13.3); 13.3 because the core's jsmath.cpp uses std::to_chars for doubles (introduced in macOS 13.3). Ignored on other platforms. A -D on the command line still wins.
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum macOS version")
project(thunder_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(THUNDER_BUILD_TESTS "Build and register the C++ tests" ON)
# H6: the desktop shell library's own tests (native/desktop/tests), so that a shell job can run them without building every core test. Follows THUNDER_BUILD_TESTS unless set.
option(THUNDER_BUILD_DESKTOP_TESTS "Build and register the desktop shell library's tests" ${THUNDER_BUILD_TESTS})
# The LXR drum-synth module (U04) is GPL-3.0-only: ON for the owner's own builds, OFF for a closed build (nothing of it is configured, compiled or linked; the core does not
# mention it: core/include/thunder/lxr_seam.h). See native/lxr/LICENSES.md. Not on MSVC (the firmware is GNU C): there the module is simply absent, as in a closed build.
option(THUNDER_WITH_LXR "Build the optional LXR module (GPL-3.0-only; ON for the owner's own builds, OFF for a closed build)" ON)

# Sanitizer run (CI's second Linux build): every target, tests included, under AddressSanitizer + UBSan, with UB fatal.
option(THUNDER_SANITIZE "Build with -fsanitize=address,undefined,float-cast-overflow (GCC / clang only; off by default)" OFF)
if(THUNDER_SANITIZE)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # shift-base is off: a left shift of a NEGATIVE value is undefined in C++17 only (defined in C++20, and arithmetic on GCC / clang); the
    # vendored DaisySP decimator does it. The shift-EXPONENT check (a shift by the type's width: review C1) stays on.
    # float-cast-overflow is listed on its own: GCC's `undefined` group does not include it (review NAT-019: a JSON 1e30 cast to int went unreported). It reports but does not stop the run yet: make it fatal once a full CI sanitizer run is clean of it.
    add_compile_options(-fsanitize=address,undefined,float-cast-overflow -fno-sanitize=shift-base -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=undefined)
  else()
    message(FATAL_ERROR "THUNDER_SANITIZE needs GCC or clang")
  endif()
endif()

# FX1 (render_api_oom on macOS arm64): clang's Darwin driver emits NO unwind tables for a file built -fno-exceptions (or for C) on arm64 (Darwin::IsUnwindTablesDefault: only x86_64 is
# exempt), so a std::bad_alloc thrown from operator new cannot pass through any frame of such a file (or a linker-picked copy of an inline function made there): the unwinder finds no
# entry and calls terminate. Linux / GCC / clang always emit .eh_frame. This only adds the metadata (no code change, no audio change); the -fno-exceptions / -fexceptions choices stay.
if(APPLE)
  add_compile_options(-funwind-tables)
endif()

# CHIP LAYERS: the Nuked chip cores are SHARED libraries (LGPL-2.1+, replaceable; core/chips/CMakeLists.txt). Linux and macOS find them through the build tree's RPATH (the macOS shell also copies them into its bundle's
# Contents/Frameworks, desktop/CMakeLists.txt); Android's Gradle packages every shared library target of the CMake project. Windows finds a DLL only beside the .exe (or on PATH): every executable of this build gets
# the three DLLs copied next to it after it is linked (and is built after them), tests and the shell alike. (CMake's own add_executable stays reachable as _add_executable.)
if(WIN32 AND NOT THUNDER_CHIPS_STATIC)
  function(add_executable name)
    _add_executable(${ARGV})
    if(NOT ARGV1 STREQUAL "IMPORTED" AND NOT ARGV1 STREQUAL "ALIAS")
      add_dependencies(${name} nuked_opl3 nuked_opn2 nuked_opm)
      add_custom_command(TARGET ${name} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:nuked_opl3> $<TARGET_FILE:nuked_opn2> $<TARGET_FILE:nuked_opm> $<TARGET_FILE_DIR:${name}> VERBATIM)
    endif()
  endfunction()
endif()
add_subdirectory(core)
# W-LXR (overnight 1 Dec): the Windows desktop shell is built with cl.exe, which cannot compile the GNU C firmware, so ELECTRO's drum pads (lxsnare) made the whole song fall back to the page's engine there
# (test_desktop_song_corpus showed it). As for the effects (W-TFX) and pump (W-PUMP): a clang-cl configure builds the module when asked (THUNDER_LXR_CLANGCL=ON; off by default, so the Core clang-cl job is
# unchanged), and the cl.exe shell links that library (THUNDER_LXR_PREBUILT_DIR=<clang-cl build>\lxr\Release).
# W-LXR parity (2 Dec): ON by default in a clang-cl configure (the Core clang-cl job builds the module and runs test_lxr, its cross-platform check against the Linux render, on Windows); OFF in a cl.exe configure.
if(MSVC AND CMAKE_C_COMPILER_ID STREQUAL "Clang")
  set(_LXR_CLANGCL_DEFAULT ON)
else()
  set(_LXR_CLANGCL_DEFAULT OFF)
endif()
option(THUNDER_LXR_CLANGCL "W-LXR: build the LXR module with clang-cl (-T ClangCL) for the Windows desktop shell" ${_LXR_CLANGCL_DEFAULT})
set(THUNDER_LXR_PREBUILT_DIR "" CACHE PATH "W-LXR: a clang-cl build's lxr\\Release folder holding thunder_lxr.lib (the cl.exe desktop shell links it)")
if(THUNDER_WITH_LXR AND (NOT MSVC OR (THUNDER_LXR_CLANGCL AND CMAKE_C_COMPILER_ID STREQUAL "Clang") OR THUNDER_LXR_PREBUILT_DIR))
  add_subdirectory(lxr)
endif()
add_subdirectory(tools/thunder-render)   # U09: the offline song renderer

if(THUNDER_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
# (not for the wasm build: build-wasm.sh configures this file with wasi-sdk, which has no threads; the shells are for desktop systems only)
if(CMAKE_SYSTEM_NAME MATCHES "^(Windows|Darwin|Linux)$")
  if(THUNDER_BUILD_DESKTOP_TESTS)
    enable_testing()
  endif()
  add_subdirectory(desktop)   # H6: the desktop shells (WebView2 / WKWebView): a platform-neutral library and its tests everywhere; the shell executables only with -DTHUNDER_DESKTOP_SHELL=ON
endif()
