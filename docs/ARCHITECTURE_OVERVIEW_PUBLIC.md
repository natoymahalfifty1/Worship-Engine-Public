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
   - **CoreAudioCoreBridge:** Wraps the opaque C ABI handle (`WKAudioCore`), serializes control-plane MIDI and arpeggiator commands onto a dedicated serial `DispatchQueue`, and exposes a lock-free `renderCallback` entry point.
   - **AudioCoreHostAdapter:** Coordinates `RemoteIO` or `AVAudioEngine` host backends with session-generation gating and callback quiescence on stop/teardown.
   - **CoreMIDI & Persistence:** `CoreMIDIInputAdapter`, `CoreMIDIEventOutput`, `TransportBeatAdapter`, and `PersistentPresetStateStorage`.

3. **Portable C++17 Audio Core (`audio-core/`)**
   - **Lifecycle & Session Gate:** Generation-gated `enterCallback` / `leaveCallback` tracking and quiescent `prepare` / `shutdown` reclamation.
   - **Lock-Free Control-to-RT Queues:** Preallocated single-producer / single-consumer rings (`SpscMidiRing<1024>`, `SpscRing<ArpCommand, 512>`) merge-drained in producer `enqueueSeq` order inside `AudioCore::render()`.
   - **Sample-Accurate Transport & Arpeggiator (`TransportAndArp`):** Advances beat position and generates sample-offset-ordered MIDI events within each render quantum.
   - **SoundFont Boundary (`Sf2InputValidator`, `ImmutableSf2Input`, `Sf2MemoryBudget`, `TsfSf2Loader`):** Validates SF2 structure against an immutable source snapshot and enforces a caller-injected allocation budget around TinySoundFont v0.9 (MIT).
   - **Metrics Publication:** Single-writer seqlock (`CoreMetricsSnapshot`) for lock-free control-thread telemetry.

---

## 2. Real-Time Safety & Threading Invariants

- **Audio Render Thread:** Zero heap allocations, zero mutexes, zero blocking I/O, and zero Objective-C/Swift runtime calls inside `wk_core_render` and `CoreAudioCoreBridge.renderCallback`.
- **Control Plane:** Serializes producer writes via `producerQueue` (Swift) and `producerMutex_` (C++), keeping locks strictly off the audio thread.
- **Current Scope Note:** The C++17 core currently implements lifecycle, transport, arpeggiator scheduling, and SF2 input/budget boundaries; multi-channel mixing, DSP effects, and voice synthesis are planned subsequent stages.
