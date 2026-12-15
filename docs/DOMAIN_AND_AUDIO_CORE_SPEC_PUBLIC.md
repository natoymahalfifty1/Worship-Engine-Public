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


## 4. SF2 Control-Plane Contract & Swift Bridge

The C ABI exposes the engine-owned memory budget and sample pool through WKAudioCore. The control-plane operations include:

- Creation with an explicit SF2 budget through wk_core_create_with_budget.
- Slot SoundFont loading through wk_core_load_slot_sf2.
- Slot clearing and safe retired-resource collection.
- Eviction of unused sample-pool entries.
- Runtime budget, sample-pool, and active-voice metrics.

The Swift CoreAudioCoreBridge provides typed request validation and typed error/metrics values for these operations. It uses a lifecycle state guarded by NSCondition; admitted control reads are counted, new reads are rejected once teardown begins, and the C ABI handle is destroyed exactly once after the admitted operations and callbacks have drained. All SF2 management calls remain off the audio render thread.

## 5. Current Verification Boundary

M3-3A1 passed exact-head public macOS validation on commit 54a37398d545c3841224ec6a04bff406a56b465c, Domain Swift Tests run 49460866934: RT-safety checker passed, 105 Swift tests ran with zero failures, and the generic iOS Simulator SDK build succeeded. Physical iPad performance and hardware MIDI gates are not proven by simulator CI.
