cmake_minimum_required(VERSION 3.20)
project(OpenOrpheus LANGUAGES C CXX)

# On Windows this is the build and the test rig. Built 32-bit (cmake --preset
# x86) it makes everything: the harness and oo_hybrid.dll load the original
# 32-bit A3s.dll to compare against. Built 64-bit (cmake --preset x64) it makes
# the native 64-bit engine, OpenOrpheus.dll, for 64-bit programs, with the
# tools that need no original. On Linux (cmake --preset linux) it makes the
# same engine as libopenorpheus.so and as Speech Dispatcher's output module
# (platform/linux, docs/linux.md). The engine sources in src/ are portable C
# and do not depend on either (their floating point goes through the software
# x87 model in src/fp).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(OO_LINUX ON)
elseif(NOT MSVC)
    message(FATAL_ERROR "On Windows, OpenOrpheus's build needs MSVC (or clang-cl); elsewhere there is one for Linux.")
endif()
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(OO_X86 ON)
else()
    set(OO_X86 OFF)
    # Link-time optimisation for the engine's release build: the formant
    # voices spend nearly all their time in the x87 model's operations, which
    # only the linker can inline into the filters of other files. It changes
    # no sample (the model is integer arithmetic). Not for the 32-bit build on
    # Windows, whose hybrid patches decompiled functions into the original.
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The C runtime linked in, not VCRUNTIME140.dll: OpenOrpheus.dll and its SAPI
# server load in any program on any machine, which may not have Microsoft's
# redistributable (docs/sapi.md).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Shared settings for every target. Link this to every target.
add_library(oo_build_settings INTERFACE)
if(OO_LINUX)
    # everything is in one library or program: only its API is seen outside
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    target_compile_options(oo_build_settings INTERFACE -Wall -Wextra -fvisibility=hidden)
    target_compile_definitions(oo_build_settings INTERFACE _FILE_OFFSET_BITS=64) # large disks, in 32 bits
else()
target_compile_options(oo_build_settings INTERFACE
    $<$<BOOL:${OO_X86}>:/arch:IA32>  # x87 floating point, as in the original
    /fp:precise     # VC8 default
    /utf-8
    /W3
)
target_compile_definitions(oo_build_settings INTERFACE
    UNICODE _UNICODE
    _CRT_SECURE_NO_WARNINGS
)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# The decompiled engine: portable C99/C11, no platform dependencies.
set(OO_CORE_SOURCES
    src/fp/x87.c
    src/fp/crtmath.c
    src/common/crtrand.c
    src/common/buffer.c
    src/common/crt.c
    src/audio/biquad.c
    src/audio/fade.c
    src/audio/g722.c
    src/audio/resample.c
    src/audio/tone.c
    src/audio/upsample.c
    src/engine/api.c
    src/engine/output.c
    src/engine/doubled.c
    src/engine/pump.c
    src/engine/block.c
    src/engine/device.c
    src/engine/data.c
    src/engine/engine.c
    src/engine/install.c
    src/engine/prompts.c
    src/engine/settings.c
    src/engine/state.c
    src/engine/sfx.c
    src/engine/voicedata.c
    src/engine/voicefile.c
    src/engine/lifecycle.c
    src/engine/params.c
    src/synth/analysis.c
    src/synth/compact.c
    src/synth/hmm.c
    src/synth/hmmtab.c
    src/synth/hmmvoc.c
    src/synth/lpc.c
    src/synth/parametric.c
    src/synth/cursor.c
    src/synth/formant.c
    src/synth/fsynth.c
    src/synth/lunt.c
    src/synth/prosody.c
    src/synth/select.c
    src/synth/timing.c
    src/synth/accents.c
    src/synth/tones.c
    src/synth/smooth.c
    src/synth/ending.c
    src/synth/units.c
    src/synth/utterance.c
    src/synth/words.c
    src/synth/synth.c
    src/text/classes.c
    src/text/input.c
    src/text/queue.c
    src/text/rules.c
    src/text/symbols.c
)
# The exp/cos ports need real IEEE double arithmetic, not x87 (see crtmath.c);
# x64 has no x87 code at all.
if(OO_X86)
    set_source_files_properties(src/fp/crtmath.c PROPERTIES COMPILE_OPTIONS "/arch:SSE2")
endif()
add_library(oo_core STATIC ${OO_CORE_SOURCES})
target_include_directories(oo_core PUBLIC src)
target_link_libraries(oo_core PRIVATE oo_build_settings)

# Host services for builds without an audio device (src/platform.h).
if(NOT OO_LINUX)
add_library(oo_platform_null STATIC platform/null.c)
endif()

# A standalone engine's state (src/engine/globals.c): the accessors of
# src/engine/pending.h over C storage. Only OpenOrpheus.dll links it; the
# hybrid gives the same accessors the original's memory.
add_library(oo_standalone_state STATIC src/engine/globals.c src/engine/openorpheus.c)
target_include_directories(oo_standalone_state PUBLIC src)
target_link_libraries(oo_standalone_state PUBLIC oo_core PRIVATE oo_build_settings)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB_RECURSE OO_DATA_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/data/* ${CMAKE_SOURCE_DIR}/languages/*)
list(APPEND OO_DATA_FILES ${CMAKE_SOURCE_DIR}/tools/langsrc.py ${CMAKE_SOURCE_DIR}/tools/v1voices.py
     ${CMAKE_SOURCE_DIR}/tools/v2voices.py ${CMAKE_SOURCE_DIR}/tools/vcx.py)

if(OO_LINUX)
    enable_testing()
    add_subdirectory(platform/linux)
    return()
endif()

# The standalone engine: the same API as the original, without A3s.dll or
# DNA.dll (platform/windows), under OpenOrpheus's own names.
add_library(OpenOrpheus SHARED platform/windows/windows.c platform/windows/win32.c platform/windows/audio.c
            platform/windows/devicelist.c
            platform/windows/dllmain.c
            platform/windows/exports.c platform/windows/exports.def platform/windows/OpenOrpheus.rc)
target_include_directories(OpenOrpheus PRIVATE src platform/windows)
target_link_libraries(OpenOrpheus PRIVATE oo_standalone_state oo_core oo_build_settings comctl32 shell32 advapi32
                      user32 ole32)
# Its data beside it, as the original's are beside A3s.dll: Orpheus 3.06's
# language data and voices (data/NOTICE), but each language's rule file built
# from its source in languages/ (docs/languages.md), and Orpheus 1's other
# voices made from each language's two formant voices (tools/v1voices.py),
# whenever a file of either folder changes.
set(OO_DATA_STAMP ${CMAKE_CURRENT_BINARY_DIR}/data_$<CONFIG>.stamp)
add_custom_command(OUTPUT ${OO_DATA_STAMP}
                   COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/langsrc.py install ${CMAKE_SOURCE_DIR}/data
                           ${CMAKE_SOURCE_DIR}/languages $<TARGET_FILE_DIR:OpenOrpheus>
                   COMMAND ${CMAKE_COMMAND} -E touch ${OO_DATA_STAMP}
                   DEPENDS ${OO_DATA_FILES}
                   COMMENT "Building the languages' rule files and copying the voices beside OpenOrpheus.dll")
add_custom_target(OpenOrpheusData ALL DEPENDS ${OO_DATA_STAMP})
add_dependencies(OpenOrpheus OpenOrpheusData)
# OpenOrpheus's configuration program, a port of the original's Oconfig.exe
# (platform/windows/openoconfig): beside OpenOrpheus.dll, which it loads. Both
# widths, but the SAPI 5 installer and the NVDA add-on both carry the 32-bit
# one, which every Windows runs.
# Like the original, it carries the engine's code for the languages and the
# voice lists (src/engine/voicedata.c, from oo_core), with a state of its own.
add_executable(OpenOConfig WIN32 platform/windows/openoconfig/main.c platform/windows/openoconfig/pages.c
               platform/windows/openoconfig/voices.c platform/windows/openoconfig/state.c
               platform/windows/devicelist.c platform/windows/win32.c src/engine/openorpheus.c
               platform/windows/openoconfig/OpenOConfig.rc platform/windows/openoconfig/OpenOConfig.manifest)
target_include_directories(OpenOConfig PRIVATE src platform/windows platform/windows/openoconfig)
target_link_libraries(OpenOConfig PRIVATE oo_core oo_build_settings comctl32 shell32 advapi32 user32 ole32)
# OpenOrpheus's exceptions editor, a port of the original's OrpExn.dll
# (platform/windows/openoexn), which OpenOConfig loads: beside OpenOrpheus.dll,
# which it loads in turn.
add_library(OpenOExn SHARED platform/windows/openoexn/main.c platform/windows/openoexn/rules.c
            platform/windows/openoexn/dialogs.c platform/windows/openoexn/speech.c platform/windows/openoexn/prompts.c
            platform/windows/openoexn/OpenOExn.def platform/windows/openoexn/OpenOExn.rc
            platform/windows/openoexn/OpenOExn.manifest)
target_include_directories(OpenOExn PRIVATE src platform/windows/openoexn)
target_link_libraries(OpenOExn PRIVATE oo_build_settings comctl32 comdlg32 shell32 user32 gdi32)
target_link_libraries(oo_platform_null PUBLIC oo_core PRIVATE oo_build_settings)

# OpenOrpheus as a SAPI 5 voice (platform/sapi, docs/sapi.md): a COM server of
# each width, beside OpenOrpheus.dll, which it loads, and its test.
add_library(OpenOrpheusSAPI5 SHARED platform/sapi/oosapi.cpp platform/sapi/orpheus.cpp platform/sapi/register.cpp
            platform/sapi/oosapi.def platform/sapi/OpenOrpheusSAPI5.rc)
target_link_libraries(OpenOrpheusSAPI5 PRIVATE oo_build_settings sapi ole32 oleaut32 advapi32 shell32 user32)
add_dependencies(OpenOrpheusSAPI5 OpenOrpheus)
add_executable(sapi_test platform/sapi/test/sapi_test.cpp)
target_link_libraries(sapi_test PRIVATE oo_build_settings sapi ole32 advapi32 shell32)

if(OO_X86)
# Hybrid: the decompiled functions patched into the running original
# (Windows x86 only). Same sources, x87 state taken from the real FPU.
add_library(oo_hybrid SHARED hybrid/hybrid.c ${OO_CORE_SOURCES})
target_include_directories(oo_hybrid PRIVATE src)
target_compile_definitions(oo_hybrid PRIVATE OO_HYBRID OO_X87_HARDWARE_STATE OO_COVERAGE)
target_link_libraries(oo_hybrid PRIVATE oo_build_settings advapi32)
endif()

# Loads a TTS DLL (the original or ours) and captures its PCM output.
add_subdirectory(tools/harness)

# Decodes a natural voice's recorded speech into a WAV file (portable C).
add_executable(oo_extract tools/extract/extract.c)
target_link_libraries(oo_extract PRIVATE oo_core oo_build_settings)

# Gives a natural voice Orpheus 2's recordings of it at 22050 Hz (portable C;
# made data/'s natural voices from orig_v2/, see docs/languages.md).
add_executable(oo_v2audio tools/v2audio/v2audio.c)
target_link_libraries(oo_v2audio PRIVATE oo_core oo_build_settings)


enable_testing()
if(OO_X86)
# Checks the software x87 against the real FPU (MSVC x86 inline assembly).
add_executable(x87_hw_test tests/unit/x87_hw_test.c)
target_link_libraries(x87_hw_test PRIVATE oo_core oo_build_settings)
add_test(NAME x87_hw_test COMMAND x87_hw_test 300000)

# Compares the exp/cos ports with the original's routines (needs orig/A3s.dll).
add_executable(crt_compare tests/unit/crt_compare.c)
target_link_libraries(crt_compare PRIVATE oo_core oo_build_settings)

# Runs decompiled functions and the original's side by side on random inputs
# (needs orig/A3s.dll). Compiles the code under test itself, with coverage marks.
add_executable(orig_compare tests/unit/orig_compare.c src/audio/resample.c src/engine/sfx.c src/audio/fade.c
               src/audio/g722.c src/synth/units.c src/synth/smooth.c src/synth/ending.c src/synth/prosody.c src/synth/formant.c src/audio/biquad.c
               src/synth/fsynth.c src/common/crtrand.c src/fp/x87.c
               src/fp/crtmath.c src/common/buffer.c src/common/crt.c src/engine/voicedata.c src/engine/voicefile.c src/engine/settings.c src/engine/state.c src/engine/data.c src/engine/device.c src/engine/engine.c src/engine/install.c src/engine/prompts.c src/synth/analysis.c src/synth/lpc.c src/synth/parametric.c
               src/engine/api.c src/engine/lifecycle.c src/engine/output.c src/engine/doubled.c src/audio/upsample.c
               src/synth/synth.c src/synth/lunt.c src/synth/cursor.c src/synth/words.c src/synth/utterance.c src/synth/accents.c src/synth/tones.c src/synth/select.c src/synth/compact.c src/synth/hmm.c src/synth/hmmvoc.c src/synth/hmmtab.c src/text/classes.c src/text/input.c src/text/queue.c src/text/rules.c src/text/symbols.c src/engine/params.c src/audio/tone.c)
target_include_directories(orig_compare PRIVATE src)
target_compile_definitions(orig_compare PRIVATE OO_COVERAGE)
target_link_libraries(orig_compare PRIVATE oo_build_settings)
endif()

# Portable: prints a hash that every build of the x87 model must reproduce.
add_executable(x87_vectors tests/unit/x87_vectors.c)
target_link_libraries(x87_vectors PRIVATE oo_core oo_build_settings)
