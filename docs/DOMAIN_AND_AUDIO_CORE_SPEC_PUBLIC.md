# Worship-Engine — Domain & AudioCore Specification (Public)

*Independently authored public specification covering the Swift domain layer (`InPraiseDomain`), platform adapters (`InPraisePlatformAdapters`), and portable C++17 audio core (`audio-core/`). Contains no reverse-engineered binary offsets, disassembly addresses, Smali identifiers, or third-party UI captures.*

---

## 1. `InPraiseDomain` Architecture

- **Scene & Patch Models (`FeatureA/`):**
  - `PresetState` / `PresetStateSnapshot`: Per-scene snapshots of channel slots, bus mixes, solo slots, and Mod Wheel value (`0...127`).
  - `LivePatchState`: Fixed-topology control-plane patch state with 16 `LivePatchSlot` entries, 8 `LivePatchBus` entries, `soloSlots`, `masterVolume`, `presetVolume`, `presetMuted`, `globalTranspose`, `modWheel`, and `modWheelMappingState`.
  - `PresetStateRecall`: Deterministic recall engine honoring independent `recallLevels`, `recallAudioEffects`, and `recallMidi` flags, slot ID and empty/non-empty compatibility, `soloSlots` validation, and `wouldChange` diffing.
  - `PresetStateSession`: Manages active scene selection, `applyingState` autosave guards, and timed transition interpolation (`PresetStateTransitionCurve`).
- **Arpeggiator (`FeatureB/`):**
  - `ArpeggiatorParams` & `ArpeggiatorEngine`: Rate, direction, octaves, gate, swing, latch, velocity steps, and continuous vs. restart step-phase modes.

---

## 2. `audio-core` C ABI & Real-Time Safety

- **Header:** `audio-core/include/inpraise_audio_core.h` (`WKAudioCore` opaque handle).
- **Lifecycle:** `wk_core_create`, `wk_core_prepare` (quiescent-only), `wk_core_begin_session`, `wk_core_begin_stop`, `wk_core_enter_callback` / `wk_core_leave_callback`, `wk_core_destroy`.
- **Control-to-RT Queues:** Single-producer / single-consumer lock-free rings (`SpscMidiRing<1024>`, `SpscRing<ArpCommand, 512>`) merge-drained in producer `enqueueSeq` order inside `wk_core_render`.
- **SoundFont Input & Memory Budget:** `Sf2InputValidator`, `ImmutableSf2Input`, `Sf2MemoryBudget`, and `TsfSf2Loader` bind validation and TinySoundFont v0.9 (MIT) parsing to an immutable byte snapshot and a caller-injected allocation budget.
- **Metrics:** Lock-free seqlock-protected `WKAudioEngineMetrics` (`wk_core_get_metrics`, `wk_core_try_get_metrics`).

---

## 3. Apple Platform Adapters (`InPraisePlatformAdapters`)

- `CoreAudioCoreBridge`: Serializes control-plane MIDI and arpeggiator commands onto a dedicated serial `DispatchQueue` and exposes a lock-free `renderCallback` for `RemoteIO` or `AVAudioEngine` via `AudioCoreHostAdapter`.
- `scripts/check_rt_safety.py`: Static checker verifying zero forbidden platform imports in `InPraiseDomain` and zero locks/blocking calls in the audio render path.
