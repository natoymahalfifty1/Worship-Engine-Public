# InPraise iPadOS Audio Host Evaluation Prototype

Isolated prototype module for evaluating **Option A (`RemoteIO` / Audio Unit)** vs **Option B (`AVAudioEngine` / `AVAudioSourceNode`)** behind a common `AudioHostControlling` protocol and a zero-allocation C++17 render bridge (`PrototypeAudioBridge`).

## Structure
- `CMakeLists.txt` — C++17 static library (`prototype_audio_bridge`) and unit test target (`prototype_bridge_tests`)
- `src/cpp/PrototypeAudioBridge.{hpp,cpp}` — RT-safe 440 Hz deterministic sine generator, preallocated lock-free `SpscInputRing`, epoch-based `resetMetrics()`, Dekker session generation gate, `static_assert(is_always_lock_free)`, and fenced C++17 atomic-payload seqlock snapshots
- `src/apple/PrototypeBridge.{h,mm}` — Pure C ABI + `mach_absolute_time()` wrapper (`wk_proto_atomics_lock_free`, `wk_proto_begin_session`, `wk_proto_begin_stop`, `wk_proto_enter_session_callback`, `wk_proto_render`, `wk_proto_record_timing`, `wk_proto_reset_metrics`, `wk_proto_input_ring_*`)
- `src/apple/AudioHostProtocol.swift` — Common `AudioHostControlling` protocol (`resetMetrics()`), configuration, metrics, and lifecycle events
- `src/apple/RemoteIOAudioHost.swift` — Option A (`kAudioUnitSubType_RemoteIO` behind injectable `RemoteIOAudioUnitBackend`, `AURenderCallback`, checked `OSStatus` cleanup, mono/stereo hardware input bus 1, `begin_stop -> quiesce -> dispose` ordering, immutable `RemoteIOCallbackTicket` + process-lifetime `RemoteIOProcessArena`)
- `src/apple/AVAudioEngineHost.swift` — Option B (`AVAudioEngine` behind injectable `AVAudioEngineBackend`, `AVAudioSourceNode`, `inputNode.installTap` -> `SpscInputRing`, full failure cleanup, `ProtoBridgeBox` ARC + generation gate + quiescence wait)
- `src/apple/BenchmarkRunner.swift` — Reproducible `BenchmarkRunSpec` / `BenchmarkRunResult` / `runCase` matrix (`44.1/48 kHz`, `128/256/512/system`, `.playback/.playAndRecord`, warm-up + reset + repetitions)
- `tests/PrototypeAudioBridgeTests.cpp` & `tests/AudioHostLifecycleTests.swift` — Release-safe (`CHECK` macro, zero `NDEBUG` side-effect stripping) C++17 coherence/stress/generation tests (CI run `46818784423` @ `6e17c367`: **`SUCCESS`, 5/5 passed** on `cpp-tests-macos`) and deterministic Swift XCTest RemoteIO/AVAudioEngine lifecycle & concurrency tests (`NOT EXECUTED` on Windows)

## Build & Run Notes
- On macOS with Xcode & iPadOS SDK: add `src/apple/*` and `src/cpp/*` to an isolated iPadOS test-harness target with `PrototypeBridge.h` as the Objective-C bridging header, link `AVFoundation.framework` and `AudioToolbox.framework`, and run `AudioHostBenchmarkMatrix.buildCases()` on a physical iPad.
- On the current Windows workstation (`clang++`, `g++`, `cl`, `swiftc`, `xcodebuild` absent), compilation and physical-device benchmarks are **PENDING**.
