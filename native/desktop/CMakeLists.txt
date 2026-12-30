# H6: the desktop shells (WORKPLAN N4). Added from native/CMakeLists.txt after the core and the tests.
#   thunder_desktop_shared  the platform-neutral library: the app:// scheme mapping, the thunderCore message translator (a port of the Android BridgeTranslator.kt), the put store, the live host over
#                           the core's live.h (reuses the Android shell's plain-C++ LiveEngine / SongFit / PadFiller / event JSON sources by path), the 31 window.thunderDesktop channels, the audio-out
#                           interface and its null output. Builds and tests on every platform (the Linux CI jobs run the tests).
#   thunder_desktop_win     Windows: WebView2 in a Win32 window (needs the WebView2 SDK: -DTHUNDER_WEBVIEW2_DIR=<the Microsoft.Web.WebView2 NuGet package folder>, pinned in the workflow)
#   ThunderPlus (mac)       macOS: WKWebView in a minimal Cocoa app bundle (Objective-C++), unsigned
# The shells are built only with -DTHUNDER_DESKTOP_SHELL=ON (the native-desktop workflow); the existing core jobs build the library and its tests only.
option(THUNDER_DESKTOP_SHELL "Build the WebView2 (Windows) / WKWebView (Mac) shell executable" OFF)
set(THUNDER_WEBVIEW2_DIR "" CACHE PATH "The extracted Microsoft.Web.WebView2 NuGet package (the folder holding build/native)")
# n1/desktop-link: Ableton Link in the shells (parity 7). The SDK is GPL-2.0-or-later (link/NOTICE.md): ON for the owner's own builds, OFF (-DTHUNDER_WITH_LINK=OFF) for a closed build, as THUNDER_WITH_LXR.
option(THUNDER_WITH_LINK "Build Ableton Link into the desktop shell library (GPL-2.0-or-later SDK, fetched at the tag pinned in link/fetch-sdk.sh)" ON)
set(THUNDER_LINK_SDK_DIR "" CACHE PATH "An existing Ableton Link SDK checkout (with its asio submodule); empty: link/sdk if fetched there, else it is cloned into the build folder")
# n1/desktop-drive-oauth: the Google "Desktop app" OAuth client of the Drive sign-in (drive_auth.h). Empty = the shells say drive.auth false and the page keeps Drive hidden. Pass -DTHUNDER_DRIVE_CLIENT_ID=... -DTHUNDER_DRIVE_CLIENT_SECRET=... or set the
# environment variables of the same names at configure time (CI: repository secrets). A Desktop client's "secret" is not confidential (Google's installed-app docs), but keep it out of the repo anyway.
set(THUNDER_DRIVE_CLIENT_ID "$ENV{THUNDER_DRIVE_CLIENT_ID}" CACHE STRING "Google Desktop-app OAuth client ID for Drive sign-in on the desktop shells")
set(THUNDER_DRIVE_CLIENT_SECRET "$ENV{THUNDER_DRIVE_CLIENT_SECRET}" CACHE STRING "Google Desktop-app OAuth client secret for Drive sign-in on the desktop shells")
set(THUNDER_APP_VERSION "0.0.0-native" CACHE STRING "The version the shells report to the page (window.thunderDesktop.updates.state().version)")

get_filename_component(TPD_REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(TPA_CPP "${CMAKE_CURRENT_SOURCE_DIR}/../android/app/src/main/cpp")   # the Android shell's plain-C++ files (no android.h in them) are compiled in place, not copied

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_js.cmake)
set(TPD_GEN "${CMAKE_CURRENT_BINARY_DIR}/gen")
file(MAKE_DIRECTORY "${TPD_GEN}")
tpd_embed("${CMAKE_CURRENT_SOURCE_DIR}/js/desktop_bridge.js" "${TPD_GEN}/bootstrap_js.h" kBootstrapJs)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/js/desktop_bridge.js")
tpd_embed("${CMAKE_CURRENT_SOURCE_DIR}/js/wk_shims.js" "${TPD_GEN}/wk_shims_js.h" kWkShimsJs)   # H9: the Mac shell's feature-checked WKWebView shims (docs/port/H9-NOTES.md)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/js/wk_shims.js")

find_package(Threads REQUIRED)
add_library(thunder_desktop_shared STATIC
  shared/link_session.cpp shared/link_backend.cpp
  shared/app_scheme.cpp shared/put_store.cpp shared/bridge_translator.cpp shared/live_host.cpp shared/bridge_session.cpp shared/desktop_api.cpp shared/text_util.cpp shared/audio_null.cpp shared/shell_core.cpp shared/recovery_store.cpp
  shared/audio_devices.cpp shared/input_capture.cpp shared/midi_registry.cpp shared/launch_args.cpp shared/file_assoc.cpp shared/update_check.cpp shared/window_state.cpp shared/drive_auth.cpp
  ${TPA_CPP}/live_engine.cpp ${TPA_CPP}/live_events.cpp ${TPA_CPP}/songfit.cpp ${TPA_CPP}/pad_filler.cpp ${TPA_CPP}/render_job.cpp)   # render_job: n1/native-render
# UBSan's vptr check cannot work across the -fno-rtti core: the shared_ptr control blocks the core makes (Song, SeqSession) are released in code built WITH rtti (this library, its tests), and the check calls them
# "not a _Sp_counted_base" (a false positive: the Core (Linux, sanitizers) job, desktop_live_host and desktop_session). Off for this library and its tests, as for test_seq_takeover and the other tests that hold a Seq.
if(THUNDER_SANITIZE)
  target_compile_options(thunder_desktop_shared PRIVATE -fno-sanitize=vptr)
endif()
target_include_directories(thunder_desktop_shared PUBLIC shared ${TPA_CPP} ${CMAKE_CURRENT_SOURCE_DIR}/../core/src)
target_link_libraries(thunder_desktop_shared PUBLIC thunder_core Threads::Threads)
if(WIN32)
  target_link_libraries(thunder_desktop_shared PUBLIC ws2_32)   # n1/desktop-drive-oauth: the loopback listener (Winsock)
endif()
target_compile_features(thunder_desktop_shared PUBLIC cxx_std_17)
if(TARGET thunder_lxr)
  target_link_libraries(thunder_desktop_shared PUBLIC thunder_lxr)
endif()
if(THUNDER_WITH_LINK)
  # The pinned tag and commit are read from link/fetch-sdk.sh (one place: the Electron addon uses the same). Cloned with git (every CI runner has it) into the build folder, the commit checked.
  file(STRINGS "${TPD_REPO}/link/fetch-sdk.sh" _link_tag_l REGEX "^LINK_TAG=")
  file(STRINGS "${TPD_REPO}/link/fetch-sdk.sh" _link_sha_l REGEX "^LINK_SHA=")
  string(REGEX REPLACE "^LINK_TAG=" "" TPD_LINK_TAG "${_link_tag_l}")
  string(REGEX REPLACE "^LINK_SHA=" "" TPD_LINK_SHA "${_link_sha_l}")
  if(NOT TPD_LINK_TAG OR NOT TPD_LINK_SHA)
    message(FATAL_ERROR "THUNDER_WITH_LINK: LINK_TAG / LINK_SHA not found in link/fetch-sdk.sh")
  endif()
  set(_link_dir "${THUNDER_LINK_SDK_DIR}")
  if(NOT _link_dir AND EXISTS "${TPD_REPO}/link/sdk/.thunder-sha")
    file(READ "${TPD_REPO}/link/sdk/.thunder-sha" _have_sha)
    string(STRIP "${_have_sha}" _have_sha)
    if(_have_sha STREQUAL TPD_LINK_SHA)
      set(_link_dir "${TPD_REPO}/link/sdk")
    endif()
  endif()
  if(NOT _link_dir)
    set(_link_dir "${CMAKE_BINARY_DIR}/link-sdk")
    if(NOT EXISTS "${_link_dir}/.thunder-sha")
      find_package(Git REQUIRED)
      file(REMOVE_RECURSE "${_link_dir}")
      message(STATUS "Link: cloning Ableton/link ${TPD_LINK_TAG} into ${_link_dir}")
      execute_process(COMMAND "${GIT_EXECUTABLE}" clone --quiet --depth 1 --branch "${TPD_LINK_TAG}" --recurse-submodules --shallow-submodules https://github.com/Ableton/link.git "${_link_dir}" RESULT_VARIABLE _rc ERROR_VARIABLE _err)
      if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "THUNDER_WITH_LINK: could not clone the Ableton Link SDK (${_err}). Pass -DTHUNDER_LINK_SDK_DIR=<a checkout> or -DTHUNDER_WITH_LINK=OFF.")
      endif()
      execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${_link_dir}" rev-parse HEAD OUTPUT_VARIABLE _got OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(NOT _got STREQUAL TPD_LINK_SHA)
        file(REMOVE_RECURSE "${_link_dir}")
        message(FATAL_ERROR "THUNDER_WITH_LINK: ${TPD_LINK_TAG} is ${_got}, expected ${TPD_LINK_SHA}: not building against it")
      endif()
      file(WRITE "${_link_dir}/.thunder-sha" "${TPD_LINK_SHA}\n")
    endif()
  endif()
  if(NOT EXISTS "${_link_dir}/AbletonLinkConfig.cmake")
    message(FATAL_ERROR "THUNDER_WITH_LINK: no Link SDK in ${_link_dir}")
  endif()
  include("${_link_dir}/AbletonLinkConfig.cmake")   # defines Ableton::Link (headers, platform defines, the bundled asio)
  # Link's headers are only included by shared/link_backend.cpp. NOMINMAX / WIN32_LEAN_AND_MEAN (PUBLIC, MSVC) are what asio expects too; Link pins _WIN32_WINNT itself.
  set_source_files_properties(shared/link_backend.cpp PROPERTIES COMPILE_DEFINITIONS THUNDER_HAVE_LINK=1)
  target_link_libraries(thunder_desktop_shared PRIVATE Ableton::Link)
  if(WIN32)
    target_link_libraries(thunder_desktop_shared PUBLIC ws2_32 iphlpapi)
  endif()
  message(STATUS "Link: Ableton Link ${TPD_LINK_TAG} built into the desktop shell library (${_link_dir})")
endif()
if(APPLE)
  # live_engine.cpp's clock (monoNs: the `nowNs` of every clock event) must be the shell's own (hostNowNs, CLOCK_UPTIME_RAW), which stamps `wallNs`: shared/apple_clock_shim.h. The Android file is not edited.
  set_source_files_properties(${TPA_CPP}/live_engine.cpp PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/shared/apple_clock_shim.h")
endif()
if(MSVC)
  # live_engine.cpp (the Android shell's file) uses clock_gettime: a force-included shim gives MSVC one (QueryPerformanceCounter); the Android file is not edited.
  set_source_files_properties(${TPA_CPP}/live_engine.cpp ${TPA_CPP}/live_events.cpp ${TPA_CPP}/songfit.cpp ${TPA_CPP}/pad_filler.cpp PROPERTIES COMPILE_OPTIONS "/FI${CMAKE_CURRENT_SOURCE_DIR}/shared/posix_shim.h")
  target_compile_definitions(thunder_desktop_shared PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_compile_options(thunder_desktop_shared PRIVATE /EHsc /utf-8)
endif()

# H7: desktop MIDI = the Android shell's plain-C++ MIDI host (midi_out.cpp / midi_in.cpp, compiled in place) behind shared/midi_manager.cpp. They use POSIX (sched.h, clock_nanosleep): shims are force-included
# into midi_out.cpp (the Android file is not edited): apple_shim.h on macOS, win_midi_shim.h (+ the stub <sched.h> in shared/win_compat) on MSVC. The OS side is the backend in the shell library:
# midi_coremidi.cpp (Mac), midi_winmm.cpp (Windows, plain WinMM).
target_sources(thunder_desktop_shared PRIVATE shared/midi_manager.cpp ${TPA_CPP}/midi_out.cpp ${TPA_CPP}/midi_in.cpp)
if(APPLE)   # midi_out.cpp sleeps with clock_nanosleep(TIMER_ABSTIME), which macOS lacks: shared/apple_shim.h supplies it on the host clock
  set_source_files_properties(${TPA_CPP}/midi_out.cpp PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/shared/apple_shim.h")
elseif(MSVC)
  set_source_files_properties(${TPA_CPP}/midi_out.cpp PROPERTIES COMPILE_OPTIONS "/FI${CMAKE_CURRENT_SOURCE_DIR}/shared/win_midi_shim.h;/I${CMAKE_CURRENT_SOURCE_DIR}/shared/win_compat")
endif()

if(THUNDER_BUILD_DESKTOP_TESTS)
  set(TPD_TESTS app_scheme translator put_store desktop_api out_write live_host session shell_core audio_devices midi_registry input_capture audio_session tfx pump launch_args update_check input_latency drive_auth)
  list(APPEND TPD_TESTS midi_manager midi_slots song_corpus window_state pad_set start_rollback cxx_eh thread_guard clock_follow_session note_on_session)
  list(APPEND TPD_TESTS link_session link_follow_session)   # link_follow_session: n1/link-engine
  list(APPEND TPD_TESTS render_session)   # n1/native-render: render.start / render.cancel through the session (the file, bit for bit; stems zip; cancel)
  foreach(t ${TPD_TESTS})
    add_executable(test_desktop_${t} tests/test_${t}.cpp)
    target_link_libraries(test_desktop_${t} PRIVATE thunder_desktop_shared)
    target_compile_definitions(test_desktop_${t} PRIVATE TPD_REPO="${TPD_REPO}")
    if(THUNDER_SANITIZE)
      target_compile_options(test_desktop_${t} PRIVATE -fno-sanitize=vptr)
    endif()
    add_test(NAME desktop_${t} COMMAND test_desktop_${t})
  endforeach()
  add_executable(page_host EXCLUDE_FROM_ALL tests/e2e/page_host.cpp)   # N3: the desktop session behind stdin / stdout, for the real page in a headless browser (tests/e2e/page.mjs); by hand, not in ctest
  target_link_libraries(page_host PRIVATE thunder_desktop_shared)
  target_include_directories(page_host PRIVATE tests)
  # The Windows / macOS CI jobs build their test targets BY NAME (native-desktop.yml): building desktop_api's test also builds the render-write test (P1-1), so ctest finds it there too
  add_dependencies(test_desktop_desktop_api test_desktop_out_write)
  add_dependencies(test_desktop_desktop_api test_desktop_song_corpus)   # the song-file gate (every bundled song plays natively, no fallback): built with desktop_api, so the Mac / Windows jobs run it too
  add_dependencies(test_desktop_desktop_api test_desktop_link_session)   # n1/desktop-link: built with desktop_api, so the Mac / Windows jobs run it too (the real Link SDK on their runners)
  add_dependencies(test_desktop_desktop_api test_desktop_link_follow_session)   # n1/link-engine: built with desktop_api, so the Mac / Windows jobs run it too
  add_dependencies(test_desktop_desktop_api test_desktop_window_state)   # built with desktop_api, so the Mac / Windows jobs (which build test targets by name) run it too
  add_dependencies(test_desktop_desktop_api test_desktop_note_on_session)   # n1/note-on-bridge: built with desktop_api, so the Mac / Windows jobs (which build test targets by name) run it too
  add_dependencies(test_desktop_desktop_api test_desktop_render_session)   # n1/native-render: built with desktop_api, so the Mac / Windows jobs (which build test targets by name) run it too
  # N1 dry_presets: a dry note against the same factory pad in a song (fixtures made from index.html by tools/dry-presets-dump.mjs). Linux only: it needs node and compares the core with itself.
  find_program(NODE_EXE node)
  if(NODE_EXE)   # the Mac shell's WKWebView shims (js/wk_shims.js): shim 2, the first worklet module never registers while its context runs (owner's first-open freeze, 30 Dec). Plain node, any OS.
    add_test(NAME desktop_wk_shims COMMAND ${NODE_EXE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_wk_shims.mjs)
  endif()
  if(NODE_EXE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(test_desktop_dry_presets tests/test_dry_presets.cpp)
    target_link_libraries(test_desktop_dry_presets PRIVATE thunder_desktop_shared)
    if(THUNDER_SANITIZE)
      target_compile_options(test_desktop_dry_presets PRIVATE -fno-sanitize=vptr)
    endif()
    add_test(NAME dry_presets_ref COMMAND ${NODE_EXE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/dry-presets-dump.mjs ${CMAKE_CURRENT_BINARY_DIR}/dry-presets-ref)
    set_tests_properties(dry_presets_ref PROPERTIES FIXTURES_SETUP dry_presets_ref)
    add_test(NAME desktop_dry_presets COMMAND test_desktop_dry_presets ${CMAKE_CURRENT_BINARY_DIR}/dry-presets-ref)
    set_tests_properties(desktop_dry_presets PROPERTIES FIXTURES_REQUIRED dry_presets_ref)
  endif()
  if(THUNDER_WITH_LINK)   # n1/desktop-link: the real-Link tests must run (not skip) in a build that has the SDK
    set_tests_properties(desktop_link_session PROPERTIES ENVIRONMENT THUNDER_EXPECT_LINK=1)
  endif()
  add_dependencies(test_desktop_desktop_api test_desktop_drive_auth)   # n1/desktop-drive-oauth: built with desktop_api, so the Mac / Windows jobs run it too (the socket flow is POSIX-only; the Windows run covers the pure parts)
  if(THUNDER_DSP_PREBUILT_DIR)   # W-TFX: the effects come from clang-cl-built libraries: the shell's test must see them
    set_tests_properties(desktop_tfx PROPERTIES ENVIRONMENT THUNDER_EXPECT_TFX=1)
  endif()
  if(THUNDER_PUMP_PREBUILT_DIR)   # W-PUMP: the same for pump (a cl.exe shell with no pump library must not pass quietly)
    set_tests_properties(desktop_pump PROPERTIES ENVIRONMENT THUNDER_EXPECT_PUMP=1)
  endif()
endif()

# ---- the shells -------------------------------------------------------------------------------------------------------------------------------------------------------------------------
if(THUNDER_DESKTOP_SHELL)
  set(MA_DIR "${TPD_REPO}/io/vendor/miniaudio")
  add_library(thunder_desktop_audio STATIC shared/audio_miniaudio.cpp shared/miniaudio_impl.c)
  if(WIN32)
    target_sources(thunder_desktop_audio PRIVATE shared/midi_winmm.cpp)
    target_link_libraries(thunder_desktop_audio PUBLIC winmm avrt)   # WinMM MIDI + timeBeginPeriod; avrt: MMCSS "Pro Audio" for the MIDI sender thread
    if(THUNDER_BUILD_DESKTOP_TESTS)   # the WinMM backend against whatever the machine has (the CI runner: the "Microsoft GS Wavetable Synth" output, no inputs)
      add_executable(test_desktop_midi_winmm tests/test_midi_winmm.cpp)
      target_link_libraries(test_desktop_midi_winmm PRIVATE thunder_desktop_audio)
      add_test(NAME desktop_midi_winmm COMMAND test_desktop_midi_winmm)
      add_executable(test_desktop_audio_win tests/test_audio_win.cpp)   # N4: the miniaudio (WASAPI) enumerator, capture and output on the runner; zero devices is a pass
      target_link_libraries(test_desktop_audio_win PRIVATE thunder_desktop_audio)
      add_test(NAME desktop_audio_win COMMAND test_desktop_audio_win)
      add_dependencies(test_desktop_midi_winmm test_desktop_audio_win)   # the CI job builds test targets by name: building the WinMM test builds this one too, so ctest -R desktop_ runs it
    endif()
  elseif(APPLE)
    target_sources(thunder_desktop_audio PRIVATE shared/midi_coremidi.cpp)
    target_compile_options(thunder_desktop_audio PRIVATE -Wno-deprecated-declarations)   # MIDIReadProc / MIDIInputPortCreate: the plain-C API (no blocks) is the one this file uses
    target_link_libraries(thunder_desktop_audio PUBLIC "-framework CoreMIDI")
  endif()
  target_include_directories(thunder_desktop_audio PUBLIC shared ${MA_DIR})
  target_link_libraries(thunder_desktop_audio PUBLIC thunder_desktop_shared)
  target_compile_definitions(thunder_desktop_audio PUBLIC MA_NO_DECODING MA_NO_ENCODING MA_NO_GENERATION MA_ENABLE_ONLY_SPECIFIC_BACKENDS)
  if(WIN32)
    target_compile_definitions(thunder_desktop_audio PUBLIC MA_ENABLE_WASAPI)
  elseif(APPLE)
    target_compile_definitions(thunder_desktop_audio PUBLIC MA_ENABLE_COREAUDIO)
    target_link_libraries(thunder_desktop_audio PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
  else()
    target_compile_definitions(thunder_desktop_audio PUBLIC MA_ENABLE_NULL)
  endif()

  # The app's files next to / inside the shell: the build step of docs/port/H6-NOTES.md ("bundled files from the repo root")
  function(tpd_bundle_web target dest_expr)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -DREPO=${TPD_REPO} -DDEST=${dest_expr} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_web.cmake
      COMMENT "Bundling the web app into ${target}")
  endfunction()

  if(WIN32)
    if(NOT THUNDER_WEBVIEW2_DIR OR NOT EXISTS "${THUNDER_WEBVIEW2_DIR}/build/native/include/WebView2.h")
      message(FATAL_ERROR "THUNDER_DESKTOP_SHELL on Windows needs -DTHUNDER_WEBVIEW2_DIR=<Microsoft.Web.WebView2 package folder> (build/native/include/WebView2.h)")
    endif()
    # the loader as a DLL (WebView2Loader.dll + its import library), copied next to the exe: the static loader is built /MT and the core libraries are /MD
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      set(WV2_ARCH x64)
    else()
      set(WV2_ARCH x86)
    endif()
    set(WV2_LIB "${THUNDER_WEBVIEW2_DIR}/build/native/${WV2_ARCH}/WebView2Loader.dll.lib")
    set(WV2_DLL "${THUNDER_WEBVIEW2_DIR}/build/native/${WV2_ARCH}/WebView2Loader.dll")
    # The app icon: icon.ico is built from the repo's icons/plus-icon-512.png by win/make_ico.ps1 (System.Drawing, nothing binary kept in the repo) at configure time, and compiled into the exe by an .rc (IDI_APPICON).
    set(APP_ICO "${CMAKE_CURRENT_BINARY_DIR}/app_icon.ico")
    execute_process(COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/win/make_ico.ps1" -Src "${TPD_REPO}/icons/plus-icon-512.png" -Out "${APP_ICO}" RESULT_VARIABLE ICO_RC OUTPUT_VARIABLE ICO_OUT ERROR_VARIABLE ICO_ERR)
    message(STATUS "${ICO_OUT}")
    if(NOT ICO_RC EQUAL 0 OR NOT EXISTS "${APP_ICO}")
      message(FATAL_ERROR "make_ico.ps1 failed (${ICO_RC}): ${ICO_ERR}")
    endif()
    configure_file(win/app_icon.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc" @ONLY)
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc" APPEND PROPERTY OBJECT_DEPENDS "${APP_ICO}")
    add_executable(thunder_desktop_win WIN32 win/main_win.cpp "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc")
    target_include_directories(thunder_desktop_win PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/win")
    target_include_directories(thunder_desktop_win PRIVATE "${THUNDER_WEBVIEW2_DIR}/build/native/include" ${TPD_GEN})
    target_link_libraries(thunder_desktop_win PRIVATE thunder_desktop_audio "${WV2_LIB}" user32 ole32 shell32 comdlg32 shlwapi advapi32 oleaut32 runtimeobject winhttp wtsapi32)
    target_compile_definitions(thunder_desktop_win PRIVATE THUNDER_APP_VERSION="${THUNDER_APP_VERSION}" THUNDER_DRIVE_CLIENT_ID="${THUNDER_DRIVE_CLIENT_ID}" THUNDER_DRIVE_CLIENT_SECRET="${THUNDER_DRIVE_CLIENT_SECRET}" UNICODE _UNICODE)
    target_compile_options(thunder_desktop_win PRIVATE /EHsc /utf-8 /W3)
    set_target_properties(thunder_desktop_win PROPERTIES OUTPUT_NAME "Thunder Plus")
    add_custom_command(TARGET thunder_desktop_win POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WV2_DLL}" "$<TARGET_FILE_DIR:thunder_desktop_win>" COMMENT "WebView2Loader.dll")
    tpd_bundle_web(thunder_desktop_win "$<TARGET_FILE_DIR:thunder_desktop_win>/web")
  elseif(APPLE)
    enable_language(OBJCXX)
    add_executable(ThunderPlus MACOSX_BUNDLE mac/main_mac.mm)
    target_include_directories(ThunderPlus PRIVATE ${TPD_GEN})
    target_link_libraries(ThunderPlus PRIVATE thunder_desktop_audio "-framework Cocoa" "-framework WebKit")
    target_compile_definitions(ThunderPlus PRIVATE THUNDER_APP_VERSION="${THUNDER_APP_VERSION}" THUNDER_DRIVE_CLIENT_ID="${THUNDER_DRIVE_CLIENT_ID}" THUNDER_DRIVE_CLIENT_SECRET="${THUNDER_DRIVE_CLIENT_SECRET}")
    target_compile_options(ThunderPlus PRIVATE -fobjc-arc)
    set_target_properties(ThunderPlus PROPERTIES OUTPUT_NAME "Thunder Plus" MACOSX_BUNDLE_BUNDLE_NAME "Thunder Plus" MACOSX_BUNDLE_ICON_FILE "AppIcon" MACOSX_BUNDLE_GUI_IDENTIFIER "com.matthettich.thunderplus.native"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${THUNDER_APP_VERSION}" MACOSX_BUNDLE_BUNDLE_VERSION "${THUNDER_APP_VERSION}" MACOSX_BUNDLE_INFO_STRING "Thunder Plus (native shell, unsigned)")
    tpd_bundle_web(ThunderPlus "$<TARGET_BUNDLE_CONTENT_DIR:ThunderPlus>/Resources/web")
    # The chip layers' LGPL cores (nuked_opl3 / nuked_opn2 / nuked_opm, docs/port/IF-SOLD.md) are dylibs inside the bundle: Contents/Frameworks, found through @executable_path/../Frameworks (the build tree's own RPATH entry stays, for a
    # run from the build folder). A user can swap one for a rebuilt copy (mac/Thunder.entitlements: library validation is off for that).
    if(NOT THUNDER_CHIPS_STATIC)
      set_property(TARGET ThunderPlus APPEND PROPERTY BUILD_RPATH "@executable_path/../Frameworks")
      add_custom_command(TARGET ThunderPlus POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:ThunderPlus>/Frameworks"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:nuked_opl3> $<TARGET_FILE:nuked_opn2> $<TARGET_FILE:nuked_opm> "$<TARGET_BUNDLE_CONTENT_DIR:ThunderPlus>/Frameworks"
        COMMENT "Frameworks: the Nuked chip cores" VERBATIM)
    endif()
    # H7: the audio input needs NSMicrophoneUsageDescription in Info.plist (macOS asks the person the first time an input opens; without the key the open is refused). PlistBuddy runs after the plist is written.
    add_custom_command(TARGET ThunderPlus POST_BUILD
      COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/mac/add_mic_key.sh" "$<TARGET_BUNDLE_CONTENT_DIR:ThunderPlus>"
      # H8: the .thunder document type + UTI (mac/Info-extra.plist). The hardened-runtime audio-input entitlement (mac/Thunder.entitlements) is applied at signing time by mac/sign.sh.
      COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/mac/plist_extras.sh" "$<TARGET_BUNDLE_CONTENT_DIR:ThunderPlus>" "${CMAKE_CURRENT_SOURCE_DIR}/mac/Info-extra.plist" "${CMAKE_OSX_DEPLOYMENT_TARGET}"
      # The app icon: AppIcon.icns built from the repo's icons/plus-icon-512.png (the standard icon: the native shell has no beta/stable channels; the Electron beta's swapped-dogs icon is not used here) + CFBundleIconFile.
      COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/mac/make_icns.sh" "$<TARGET_BUNDLE_CONTENT_DIR:ThunderPlus>" "${TPD_REPO}/icons/plus-icon-512.png"
      COMMENT "Info.plist: NSMicrophoneUsageDescription, .thunder document type; Resources/AppIcon.icns" VERBATIM)
  endif()
endif()
