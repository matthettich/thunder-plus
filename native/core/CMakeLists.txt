# thunder_core: the one C++ engine library (N0: a test core only; it is thrown away in N1).
add_library(thunder_core STATIC src/core.cpp src/rt/auto.cpp src/rt/jsmath.cpp src/rt/fdlibm.cpp src/rt/json.cpp src/song/song.cpp src/seq/seq.cpp src/seq/session.cpp src/voice/voice.cpp src/mix/mix.cpp src/mix/pdc.cpp src/mix/delay.cpp src/mix/beat.cpp src/master/master.cpp src/master/eq.cpp src/master/chain.cpp src/meter/meter.cpp src/fx/fxhost.cpp src/fx/clkcores.cpp src/fx/idmcores.cpp src/fx/stemcore.cpp src/modfx/modfx.cpp src/modfx/mod_stereo.cpp src/modfx/mod_reverbs.cpp src/modfx/mod_cv.cpp src/modfx/mod_filters.cpp src/modfx/mod_delays.cpp src/modfx/mod_misc.cpp src/modfx/mod_clk.cpp src/modfx/mod_basic.cpp src/modfx/mod_voice.cpp src/modfx/mod_gen.cpp src/waves/wmods.cpp src/waves/engine.cpp src/waves/live.cpp src/chains/cmods.cpp src/chains/cmods2.cpp src/chains/cengine.cpp src/chains/clive.cpp src/chains/chost.cpp src/chains/cdiff.cpp src/modfx/bbexpr.cpp src/fx/fxmap.cpp src/fx/fxbank.cpp src/fx/fxpump.cpp src/fx/fxsong.cpp src/render/render.cpp src/render/players.cpp src/render/render_api.cpp src/fx/u17cores.cpp src/engine/engine.cpp src/engine/env_lines.cpp src/engine/engine_json.cpp src/engine/pumpsynth.cpp)
target_include_directories(thunder_core PUBLIC include)
# U34a (verification D3, D5): a failed allocation is a std::bad_alloc that render_api.cpp catches (E_MEMORY). So that what a failed thunder_render_create has already built
# (the Song, the sequencer, the voices, the mixer's delay lines, the effects, the master chain) is freed on the way out, the files that make those objects are built WITH
# exceptions (their constructors get the cleanup an exception needs); nothing throws on the audio path and the audio code is the same. The rest of the core, and the wasm
# build (which has its own script and keeps -fno-exceptions), are not changed. MSVC has exceptions on already. RENDER-SF: the SoundFont pool (its constructor) and the font parser / decoder (add_font, set_pad_sf) too.
# MAC-EH (8 Dec): on Apple, a file built -fexceptions -fno-rtti emits its own copy of the typeinfo of every exception type it names (typeinfo for std::exception, std::bad_alloc...),
# and the linker binds the WHOLE executable to that copy instead of libc++'s. On arm64 libc++abi compares such a copy by address with the one the library's exceptions point to, so no
# catch (const std::exception&) anywhere in a binary that links the core matched (desktop_start_rollback aborted on macOS only; a plain throw / catch in main aborted once json.cpp.o was linked).
# Those files are built with RTTI on Apple, so they refer to libc++'s typeinfo. RTTI only adds read-only type data; no dynamic_cast / typeid is used and the audio code is the same.
if(APPLE)
  set(THUNDER_EXC_OPTS "-fexceptions;-frtti")
else()
  set(THUNDER_EXC_OPTS "-fexceptions")
endif()
if(NOT MSVC)
  set_source_files_properties(
    src/render/render_api.cpp src/render/render.cpp src/render/players.cpp src/render/pads_snap.cpp src/live/live_host.cpp src/live/live_api.cpp src/engine/live_pool.cpp src/rt/json.cpp src/song/song.cpp src/seq/seq.cpp src/seq/session.cpp src/voice/voice.cpp src/mix/mix.cpp src/mix/pdc.cpp src/mix/delay.cpp src/mix/beat.cpp
    src/master/master.cpp src/master/eq.cpp src/master/chain.cpp src/fx/fxhost.cpp src/fx/clkcores.cpp src/fx/idmcores.cpp src/fx/stemcore.cpp src/fx/u17cores.cpp src/fx/fxmap.cpp src/fx/fxbank.cpp src/fx/fxpump.cpp src/fx/fxsong.cpp src/chains/chost.cpp
    src/sf/sf_live.cpp src/sf/sf_parse.cpp src/sf/sf_decode.cpp src/midi/midisched.cpp src/midi/midi_api.cpp src/midi/midi_spp.cpp src/chains/cdiff.cpp
    src/modfx/modfx.cpp src/modfx/mod_stereo.cpp src/modfx/mod_reverbs.cpp src/modfx/mod_cv.cpp src/modfx/mod_filters.cpp src/modfx/mod_delays.cpp src/modfx/mod_misc.cpp src/modfx/mod_clk.cpp src/modfx/mod_basic.cpp src/modfx/mod_voice.cpp src/modfx/mod_gen.cpp src/modfx/mod_spectral.cpp src/modfx/mod_convolve.cpp src/modfx/fftr.cpp   # FX1: the MODFX modules' constructors make several arrays: a failed one frees the ones it made (render_api_oom, ELECTRO)
    PROPERTIES COMPILE_OPTIONS "${THUNDER_EXC_OPTS}")
endif()
target_sources(thunder_core PRIVATE src/modfx/fftr.cpp src/modfx/mod_spectral.cpp src/modfx/mod_convolve.cpp)   # U20
target_sources(thunder_core PRIVATE src/engine/layer_u23.cpp src/engine/layer_click.cpp src/engine/layer_wavetable.cpp src/engine/layer_pd.cpp src/engine/layer_chip.cpp src/engine/layer_supersaw.cpp src/engine/layer_pwm.cpp src/engine/layer_sample.cpp src/engine/layer_vint.cpp src/engine/layer_grains.cpp)   # U23
target_sources(thunder_core PRIVATE src/engine/padfx.cpp src/engine/xeng_util.cpp src/engine/xeng_voice.cpp src/engine/xeng_tone.cpp src/engine/xeng_modal.cpp src/engine/xeng_swarm.cpp src/engine/xeng_drift.cpp src/engine/xeng_piano.cpp src/engine/xeng_ep.cpp src/engine/xeng_organ.cpp src/engine/xeng_breath.cpp src/engine/xeng_strings.cpp src/engine/xeng_fmdrum.cpp src/engine/xeng_wind.cpp src/engine/xeng_phase.cpp src/engine/xeng_partials.cpp src/engine/xeng_skin.cpp src/engine/xeng_chip.cpp)   # U28
target_sources(thunder_core PRIVATE src/engine/xeng_table.cpp src/engine/xeng_vector.cpp src/engine/xeng_scanned.cpp src/engine/xeng_resynth.cpp src/engine/xeng_bytebeat.cpp)   # U29
target_sources(thunder_core PRIVATE src/engine/xeng_live.cpp src/engine/xeng_blip.cpp)   # U27
target_sources(thunder_core PRIVATE src/engine/bass_core.cpp src/engine/vox_core.cpp src/engine/live_shell.cpp src/engine/live_pool.cpp)   # U26 / LIVE ROUTE
target_sources(thunder_core PRIVATE src/render/pads_snap.cpp)   # U37 P1: the pads-and-chop snapshot with deferred free
target_sources(thunder_core PRIVATE src/render/stretch.cpp)     # n1/live-stretch: the synced stretch (stretchData / oldschoolData), rendered on the control side
target_sources(thunder_core PRIVATE src/live/live_host.cpp src/live/live_api.cpp)    # U37 P2: the real-time song host (built WITH exceptions: the control side catches std::bad_alloc, see below); P5: its C API (thunder_live_*, include/thunder/live.h)
# The chip layers (nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm): the Nuked cores as SHARED libraries (LGPL-2.1+, replaceable), ymfm static (BSD-3); see chips/CMakeLists.txt
add_subdirectory(chips)
target_sources(thunder_core PRIVATE src/engine/layer_chips.cpp src/engine/chip_nuked.cpp src/engine/chip_ymfm.cpp)
target_link_libraries(thunder_core PUBLIC nuked_opl3 nuked_opn2 nuked_opm thunder_ymfm)
target_sources(thunder_core PRIVATE src/engine/layer_u24.cpp src/engine/layer_fm.cpp src/engine/layer_add.cpp src/engine/layer_karplus.cpp src/engine/layer_formant.cpp)   # U24: FM / additive / karplus / vosim / formant layers
# U32: the SoundFont / GM player (SF2 / SF3 parse, Vorbis decode through the pinned stb_vorbis, zones and modulators, the pad render and the live note)
add_subdirectory(sf)
target_sources(thunder_core PRIVATE src/sf/sf_math.cpp src/sf/sf_parse.cpp src/sf/sf_decode.cpp src/sf/sf_voice.cpp src/sf/sf_render.cpp src/sf/sf_live.cpp)
target_sources(thunder_core PRIVATE src/midi/midisched.cpp src/midi/midi_api.cpp src/midi/midi_spp.cpp src/midi/midiport.cpp)  # U35: MIDI scheduling; U36: the SPP helper, the port table and send queue
target_link_libraries(thunder_core PUBLIC thunder_stb_vorbis)
target_sources(thunder_core PRIVATE src/lxr/lxr_seam.cpp)   # U04: the LXR seam (a registry of one pointer; no LXR code: the optional module is native/lxr)
target_include_directories(thunder_core PRIVATE src)
target_include_directories(thunder_core SYSTEM PRIVATE third_party)
target_compile_features(thunder_core PUBLIC cxx_std_17)
# No exceptions or RTTI on the audio path (WORKPLAN section 3, rule 2).
if(MSVC)
  target_compile_options(thunder_core PRIVATE /W4 /GR-)
else()
  target_compile_options(thunder_core PRIVATE -Wall -Wextra -fno-exceptions -fno-rtti)
  # chip_ymfm.cpp instantiates ymfm's polymorphic classes (fm_engine_base<...>, ymfm_interface) and its COMDAT vtables / constructors can be the copies the linker keeps over the RTTI-built ones in thunder_ymfm. Built -fno-rtti
  # those vtables have no typeinfo and UBSan's vptr check reported "object has invalid vptr" in fm_engine_base's constructor (ymfm_fm.ipp:1181, test engine_chip, "Core (Linux, sanitizers)"). RTTI on in this one file (same as thunder_ymfm); no audio change.
  set_source_files_properties(src/engine/chip_ymfm.cpp PROPERTIES COMPILE_OPTIONS "-frtti")
  # U31: the patch-preparation boundary of the …chains engine catches std::bad_alloc (a patch that cannot be built is refused, the process goes on): this one file has exceptions. The throw comes from operator new
  # in the other (-fno-exceptions) code, which has unwind tables; a half-made patch is simply dropped (its memory leaks on that path, which is already the failure path).
  set_source_files_properties(src/chains/cengine.cpp PROPERTIES COMPILE_OPTIONS "${THUNDER_EXC_OPTS}")
  # PFX: the pad effects allocate (whole-pad vectors, Rings / Clouds objects) and a std::bad_alloc is caught in padfx.cpp and in the two pad render loops (kEngNoMemory)
  set_source_files_properties(src/engine/padfx.cpp src/engine/engine.cpp src/engine/xeng_voice.cpp PROPERTIES COMPILE_OPTIONS "${THUNDER_EXC_OPTS}")
endif()

# U02: the existing C++ DSP as static libraries (see dsp/CMakeLists.txt, third_party/PINS.md)
option(THUNDER_WITH_DSP "Build the existing C++ DSP (tfx, thunder-dsp, mods) from pinned upstreams (needs git + network at configure)" ON)
if(THUNDER_WITH_DSP)
  add_subdirectory(dsp)
endif()
# U14: the track-effect host links the tfx effects directly (make_* of dsp/tfx/tfx.h), no wasm
if(TARGET thunder_dsp_tfx)
  target_link_libraries(thunder_core PUBLIC thunder_dsp_tfx)
  target_include_directories(thunder_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../dsp/tfx ${CMAKE_CURRENT_SOURCE_DIR}/dsp)
  target_compile_definitions(thunder_core PUBLIC THUNDER_HAVE_TFX=1)
endif()
# U25: the Plaits / Elements layer types host the strict upstream build (thunder_dsp_pe, dsp/pe_host.h) directly. layer_pe.cpp is always built (without the library the two types are simply not supported).
target_sources(thunder_core PRIVATE src/engine/layer_pe.cpp)
if(TARGET thunder_dsp_pe)
  target_link_libraries(thunder_core PUBLIC thunder_dsp_pe)
  target_include_directories(thunder_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/dsp)
  target_compile_definitions(thunder_core PUBLIC THUNDER_ENGINE_PE=1)
endif()
# U21: the Random / Function generators (Marbles, Tides) host the mods C++ directly (make_marbles / make_tides of dsp/mods/mods.h), no wasm.
# OFF by default: not bit-exact with the wasm-derived golden (see docs/port/U21-NOTES.md), so they are not in the registry and not gated.
option(THUNDER_MODFX_MODS "Register the Marbles / Tides MODFX modules (hosted mods C++, built strict; gated at -100 dB against the JS wasm and by committed native hashes)" ON)
if(THUNDER_MODFX_MODS AND TARGET thunder_dsp_mods)
  target_sources(thunder_core PRIVATE src/modfx/mod_mods.cpp)
  target_link_libraries(thunder_core PUBLIC thunder_dsp_mods)
  target_include_directories(thunder_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../dsp/mods)
  target_compile_definitions(thunder_core PUBLIC THUNDER_MODFX_MODS=1)
endif()
# U03: the pump DSP (owner's repo matthettich/pump, pinned; plugins/machine (GPL) is never fetched or built; see pump/CMakeLists.txt)
option(THUNDER_WITH_PUMP "Build the pump effects and synths (thunder_pump, thunder_pump_synth) from the pinned matthettich/pump checkout (needs git + network at configure)" ON)
if(THUNDER_WITH_PUMP)
  add_subdirectory(pump)
endif()
# W-PUMP: clang-cl's /EHsc includes /EHc ("extern "C" functions do not throw": clang -fexternc-nounwind). The two files that call pump's extern "C" entry points (pump_new, psyn_new, ...) hold a CtlGate / destructors
# across those calls, and pump (built with exceptions, see pump/CMakeLists.txt) throws std::bad_alloc out of them when memory runs out: with the assumption the caller's cleanup is skipped, g_ctlMu stays locked and every later
# create fails ("internal error" in render_api_oom on Windows, round 2). /EHc- turns the assumption off for these two files only (clang-cl; cl.exe is not touched).
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND TARGET thunder_pump)
  set_source_files_properties(src/fx/fxpump.cpp src/engine/pumpsynth.cpp PROPERTIES COMPILE_OPTIONS "/EHc-")
endif()
# U18: the track-effect host calls pump's pump_* entry points directly (fx/fxpump.cpp), no wasm. (MSVC: pump is not built, so a pump slot is left out of the chain.)
if(TARGET thunder_pump)
  target_link_libraries(thunder_core PUBLIC thunder_pump thunder_pump_synth)   # U33: the synths' psyn_* (engine/pumpsynth.cpp)
  target_compile_definitions(thunder_core PUBLIC THUNDER_HAVE_PUMP=1)
endif()
# SAME BITS AS THE WEB COPY (U05): no fused multiply-add. JavaScript never fuses a * b + c; GCC and clang do by default
# where the CPU has the instruction (every arm64 phone and Mac), which changes the last bit of sums like the automation
# ramps and the sequencer's times, and the goldens are compared exactly. PUBLIC so the tests' own reference code is built
# the same way. MSVC: /fp:precise does not contract.
if(MSVC)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # clang-cl (W-TFX): /fp:precise is its default model and leaves contraction on; the goldens need it off. Passing both makes clang warn "overriding -ffp-model=precise" (an error in the C tests under /WX),
    # so only the explicit flag goes in (no /fp:fast, no /fp:strict: the model stays the default precise one).
    target_compile_options(thunder_core PUBLIC /clang:-ffp-contract=off)
  else()
    target_compile_options(thunder_core PUBLIC /fp:precise)
  endif()
else()
  target_compile_options(thunder_core PUBLIC -ffp-contract=off)
endif()
