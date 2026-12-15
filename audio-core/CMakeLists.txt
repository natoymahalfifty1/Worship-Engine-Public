cmake_minimum_required(VERSION 3.20)
project(InPraiseAudioCore LANGUAGES C CXX)

include(FetchContent)

FetchContent_Declare(
    tinysoundfont_source
    GIT_REPOSITORY https://github.com/schellingb/TinySoundFont.git
    GIT_TAG a3621a19c6504885cd9583e6e26c35bc954fc8ec
    GIT_SHALLOW FALSE
)
FetchContent_MakeAvailable(tinysoundfont_source)

# Keep the upstream v0.9 pin and license intact, while applying a narrowly
# scoped local fix so any failed stream skip aborts tsf_load immediately.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchPinnedTinySoundFont.cmake)
inpraise_patch_pinned_tsf("${tinysoundfont_source_SOURCE_DIR}/tsf.h")

# Keep an unmodified copy of the upstream license in the source tree and
# verify it against the exact pinned checkout at configure time.
file(READ "${tinysoundfont_source_SOURCE_DIR}/LICENSE" _tsf_upstream_license)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/licenses/tinysoundfont/LICENSE" _tsf_retained_license)
string(REPLACE "\r\n" "\n" _tsf_upstream_license "${_tsf_upstream_license}")
string(REPLACE "\r\n" "\n" _tsf_retained_license "${_tsf_retained_license}")
string(STRIP "${_tsf_upstream_license}" _tsf_upstream_license)
string(STRIP "${_tsf_retained_license}" _tsf_retained_license)
if(NOT "${_tsf_upstream_license}" STREQUAL "${_tsf_retained_license}")
    message(FATAL_ERROR "Retained TinySoundFont LICENSE does not match the pinned upstream source")
endif()
file(READ "${tinysoundfont_source_SOURCE_DIR}/tsf.h" _tsf_upstream_header)
foreach(_tsf_required_notice "TinySoundFont - v0.9" "Copyright (C) 2017-2025 Bernhard Schelling" "Permission is hereby granted")
    string(FIND "${_tsf_upstream_header}" "${_tsf_required_notice}" _tsf_notice_position)
    if(_tsf_notice_position EQUAL -1)
        message(FATAL_ERROR "Pinned TinySoundFont header is missing required notice: ${_tsf_required_notice}")
    endif()
endforeach()
message(STATUS "TinySoundFont source pin: a3621a19c6504885cd9583e6e26c35bc954fc8ec")
message(STATUS "TinySoundFont implementation TU: src/cpp/TinySoundFontImpl.cpp")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(inpraise_audio_core STATIC
    src/cpp/AudioCore.cpp
    src/cpp/AudioCoreCBridge.cpp
    src/cpp/AudioMixer.cpp
    src/cpp/TransportAndArp.cpp
    src/cpp/Sf2InputValidator.cpp
    src/cpp/Sf2MemoryBudget.cpp
    src/cpp/ImmutableSf2Input.cpp
    src/cpp/TsfSf2Loader.cpp
    src/cpp/Sf2FileSource.cpp
    src/cpp/TsfInstrumentBundle.cpp
    src/cpp/SamplePool.cpp
    src/cpp/SlotSynthHandle.cpp
    src/cpp/TinySoundFontImpl.cpp
)

target_include_directories(inpraise_audio_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src/cpp
)

# TSF headers are private to the single implementation translation unit.
target_include_directories(inpraise_audio_core PRIVATE
    "${tinysoundfont_source_SOURCE_DIR}"
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(inpraise_audio_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()

add_executable(audio_core_tests
    tests/AudioCoreTests.cpp
)

target_link_libraries(audio_core_tests PRIVATE
    inpraise_audio_core
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(audio_core_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME audio_core_tests COMMAND audio_core_tests)

add_executable(audio_mixer_tests
    tests/AudioMixerTests.cpp
)
target_link_libraries(audio_mixer_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(audio_mixer_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME audio_mixer_tests COMMAND audio_mixer_tests)

add_executable(audio_core_mixer_integration_tests
    tests/AudioCoreMixerIntegrationTests.cpp
)
target_link_libraries(audio_core_mixer_integration_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(audio_core_mixer_integration_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME audio_core_mixer_integration_tests COMMAND audio_core_mixer_integration_tests)

# Defensive SF2 structural/index validation boundary. It is intentionally a
# separate component and does not call TinySoundFont or AudioCore::render().
add_executable(sf2_input_validation_tests
    tests/Sf2InputValidationTests.cpp
)
target_link_libraries(sf2_input_validation_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(sf2_input_validation_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME sf2_input_validation_tests COMMAND sf2_input_validation_tests)

# Worker-side immutable source capture, validation, TSF stream adapter, and
# aggregate allocation-budget boundary. This does not connect TSF to AudioCore.
add_executable(sf2_loader_boundary_tests
    tests/Sf2LoaderBoundaryTests.cpp
)
target_link_libraries(sf2_loader_boundary_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(sf2_loader_boundary_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME sf2_loader_boundary_tests COMMAND sf2_loader_boundary_tests)

# TASK 011-C M1: Bounded file InputSource adapter and LoadedSoundFont ->
# InstrumentBundle ownership wrapper tests (off-RT, no playback/synthesis).
add_executable(sf2_m1_bundle_tests
    tests/Sf2M1BundleTests.cpp
)
target_link_libraries(sf2_m1_bundle_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(sf2_m1_bundle_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME sf2_m1_bundle_tests COMMAND sf2_m1_bundle_tests)

# TASK 011-C M2: Shared SamplePool deduplication/refcount and bounded 16-slot
# AudioCore instrument publication/retirement tests (off-RT destruction only).
add_executable(sample_pool_and_slots_tests
    tests/SamplePoolAndSlotsTests.cpp
)
target_link_libraries(sample_pool_and_slots_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(sample_pool_and_slots_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME sample_pool_and_slots_tests COMMAND sample_pool_and_slots_tests)

# Isolated parser audit. This executable compiles the existing single TSF
# implementation source with test-only allocator hooks and does not link the
# production audio-core library, so it cannot affect AudioCore runtime behavior.
add_executable(tinysoundfont_parser_audit
    tests/TsfParserAudit.cpp
    src/cpp/TinySoundFontImpl.cpp
)
target_compile_definitions(tinysoundfont_parser_audit PRIVATE
    INPRAISE_TSF_AUDIT_ALLOCATOR=1
)
target_include_directories(tinysoundfont_parser_audit PRIVATE
    "${tinysoundfont_source_SOURCE_DIR}"
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(tinysoundfont_parser_audit PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME tinysoundfont_parser_audit COMMAND tinysoundfont_parser_audit)
set_tests_properties(tinysoundfont_parser_audit PROPERTIES LABELS "tsf-parser-audit")

# TASK 011-C M3-0: Isolated TinySoundFont v0.9 runtime feasibility spike.
# Measures malloc/realloc/free across tsf_copy, tsf_set_max_voices, note-on,
# polyphony fill, voice stealing, note-off, rendering, and shutdown.
add_executable(tsf_runtime_feasibility_spike
    tests/TsfRuntimeFeasibilitySpike.cpp
    src/cpp/TinySoundFontImpl.cpp
)
target_compile_definitions(tsf_runtime_feasibility_spike PRIVATE
    INPRAISE_TSF_AUDIT_ALLOCATOR=1
)
target_include_directories(tsf_runtime_feasibility_spike PRIVATE
    "${tinysoundfont_source_SOURCE_DIR}"
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(tsf_runtime_feasibility_spike PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME tsf_runtime_feasibility_spike COMMAND tsf_runtime_feasibility_spike)
set_tests_properties(tsf_runtime_feasibility_spike PROPERTIES LABELS "tsf-m3-0-spike")

# TASK 011-C M3-1A: Shared TSF lifecycle mutex, budgeted per-slot cloning,
# maxVoiceNum copy trap regression, and clone bundle destroyer checks.
add_executable(m3_1a_clone_lifecycle_tests
    tests/M3_1ACloneLifecycleTests.cpp
)
target_link_libraries(m3_1a_clone_lifecycle_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(m3_1a_clone_lifecycle_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME m3_1a_clone_lifecycle_tests COMMAND m3_1a_clone_lifecycle_tests)

# TASK 011-C M3-1B + M3-1C: SlotSynthHandle fixed-capacity voice engine and
# AudioCore sample-accurate MIDI -> synthesis -> AudioMixer integration tests.
add_executable(m3_1b_1c_synth_integration_tests
    tests/M3_1B_1CSynthIntegrationTests.cpp
)
target_link_libraries(m3_1b_1c_synth_integration_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(m3_1b_1c_synth_integration_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME m3_1b_1c_synth_integration_tests COMMAND m3_1b_1c_synth_integration_tests)

# TASK 011-C M3-1D: 44.1/48/96 kHz sample-rate validation, MIDI/render edge
# cases (LOW-03), and repeatable desktop performance/memory baseline.
add_executable(m3_1d_sample_rate_and_edge_tests
    tests/M3_1DSampleRateAndEdgeTests.cpp
)
target_link_libraries(m3_1d_sample_rate_and_edge_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(m3_1d_sample_rate_and_edge_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME m3_1d_sample_rate_and_edge_tests COMMAND m3_1d_sample_rate_and_edge_tests)

# TASK 011-C M3-2A: WKAudioCore host state (shared Sf2MemoryBudget + SamplePool
# + AudioCore), budget tiers, exhaustion rollback, and reverse destruction order.
add_executable(m3_2a_host_state_and_budget_tests
    tests/M3_2AHostStateAndBudgetTests.cpp
)
target_link_libraries(m3_2a_host_state_and_budget_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(m3_2a_host_state_and_budget_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME m3_2a_host_state_and_budget_tests COMMAND m3_2a_host_state_and_budget_tests)

# TASK 011-C M3-2B: Control-plane C ABI v2 (SF2 load/clear/collect/evict/metrics)
# plus M3-2A LOW-01/LOW-02 validation and rollback tests.
add_executable(m3_2b_control_plane_c_abi_tests
    tests/M3_2BControlPlaneCAbiTests.cpp
)
target_link_libraries(m3_2b_control_plane_c_abi_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(m3_2b_control_plane_c_abi_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME m3_2b_control_plane_c_abi_tests COMMAND m3_2b_control_plane_c_abi_tests)

# TASK 011-C M3-2C: Quiescent wk_core_prepare() SynthScratchBuffers rebuild,
# format validation, alloc-failure preservation, and concurrency tests.
add_executable(m3_2c_quiescent_prepare_tests
    tests/M3_2CQuiescentPrepareTests.cpp
)
target_link_libraries(m3_2c_quiescent_prepare_tests PRIVATE inpraise_audio_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(m3_2c_quiescent_prepare_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME m3_2c_quiescent_prepare_tests COMMAND m3_2c_quiescent_prepare_tests)

# Standalone pure-C public header self-containment test (M3-2D CI remediation).
add_executable(public_header_compile_test
    tests/PublicHeaderCompileTest.c
)
target_link_libraries(public_header_compile_test PRIVATE inpraise_audio_core)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(public_header_compile_test PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME public_header_compile_test COMMAND public_header_compile_test)
