# Worship-Engine — Public Architecture Overview

*Independently authored high-level architectural overview of the iPadOS / macOS audio engine and domain modules. This document contains no binary offsets, disassembly addresses, Smali identifiers, or third-party UI captures.*

---

## 1. High-Level Layers

Worship-Engine separates pure domain logic, Apple platform adapters, and portable real-time C++17 audio scheduling into three distinct layers:

1. **Pure Swift Domain (`domain/InPraiseDomain/Sources/InPraiseDomain/`)**
   - **Scene & Patch State (`FeatureA/`):** Models per-scene snapshots (`PresetState`, `PresetStateSnapshot`), live patch state (`LivePatchState`, 16 channel slots, 8 audio buses, solo mask, master/preset mix, transpose, Mod Wheel mappings), deterministic recall filtering (`PresetStateRecall`: independent `recallLevels`, `recallAudioEffects`, and `recallMidi` flags), and timed transition curves (`PresetStateSession`).
   - **Arpeggiator (`FeatureB/`):** Models rate, direction, octave range, gate, swing, latch, velocity pattern steps, and continuous-vs-restart step phase (`ArpeggiatorEngine`, `ArpeggiatorModels`).
   - **Runtime Coordinators (`Runtime/`):** Connects domain state machines to abstract `MidiEventOutput`, `PresetStateStore`, and `FadeClock` interfaces without importing Apple audio frameworks.

2. **Apple Platform Adapters (`domain/InPraiseDomain/Sources/InPraisePlatformAdapters/`)**
   - **CoreAudioCoreBridge:** Wraps the opaque C ABI handle (WKAudioCore), serializes control-plane MIDI and arpeggiator commands onto a dedicated serial queue, exposes a lock-free renderCallback entry point, and provides off-real-time SF2 load/clear/retire/evict/metrics operations. Teardown uses explicit lifecycle state and condition-variable coordination so in-flight control reads drain before the C ABI handle is destroyed exactly once.
   - **AudioCoreHostAdapter:** Coordinates `RemoteIO` or `AVAudioEngine` host backends with session-generation gating and callback quiescence on stop/teardown.
   - **CoreMIDI & Persistence:** `CoreMIDIInputAdapter`, `CoreMIDIEventOutput`, `TransportBeatAdapter`, and `PersistentPresetStateStorage`.

3. **Portable C++17 Audio Core (`audio-core/`)**
   - **Lifecycle & Session Gate:** Generation-gated `enterCallback` / `leaveCallback` tracking and quiescent `prepare` / `shutdown` reclamation.
   - **Lock-Free Control-to-RT Queues:** Preallocated single-producer / single-consumer rings (`SpscMidiRing<1024>`, `SpscRing<ArpCommand, 512>`) merge-drained in producer `enqueueSeq` order inside `AudioCore::render()`.
   - **Sample-Accurate Transport & Arpeggiator (`TransportAndArp`):** Advances beat position and generates sample-offset-ordered MIDI events within each render quantum.
   - **SoundFont & Slot Runtime:** Validates SF2 structure against an immutable source snapshot, enforces a caller-injected allocation budget, owns the sample pool and slot-synth resources, and exposes bounded control-plane lifecycle operations.
   - **Metrics Publication:** Single-writer seqlock (`CoreMetricsSnapshot`) for lock-free control-thread telemetry.

---

## 2. Real-Time Safety & Threading Invariants

- **Audio Render Thread:** Zero heap allocations, zero mutexes, zero blocking I/O, and zero Objective-C/Swift runtime calls inside `wk_core_render` and `CoreAudioCoreBridge.renderCallback`.
- **Control Plane:** Serializes producer writes via `producerQueue` (Swift) and `producerMutex_` (C++), keeping locks strictly off the audio thread.
- **Current Scope Note:** The portable core includes lifecycle, transport and arpeggiator scheduling, SF2 memory/ownership boundaries, slot-synthesis integration, and mixer/control-plane functionality. Physical iPad host performance, thermal behavior, and hardware MIDI validation remain separate product gates.


## 3. SF2 Control Plane & Bridge Lifecycle (M3-3A1)

- The Swift bridge exposes typed SF2 errors, runtime metrics, and a validated load request.
- The control-plane API maps to the existing C ABI for loading a SoundFont into a slot, clearing a slot, collecting retired instruments, evicting unused samples, and reading runtime metrics.
- These operations are control-plane only and are not called from the real-time render callback.
- Teardown closes new control-read admission, waits for admitted control calls to finish, drains callback/producer work, and destroys the underlying handle once. Concurrent teardown callers wait for the destroyed state.
- M3-3A1 passed static review and exact-head public macOS Swift CI on commit 54a37398d545c3841224ec6a04bff406a56b465c (run 49460866934): RT-safety checks passed, 105 Swift tests passed with zero failures, and the iOS Simulator SDK build succeeded.
