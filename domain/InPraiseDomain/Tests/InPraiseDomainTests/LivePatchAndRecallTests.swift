import XCTest
@testable import InPraiseDomain

final class LivePatchAndRecallTests: XCTestCase {
    private func makeLivePatch() -> LivePatchState {
        var slots = LivePatchState.defaultSlots(count: 16)
        slots[0] = LivePatchSlot(
            id: "slot-1",
            engineType: .sf2,
            mix: ChannelMix(enabled: true, muted: false, volume: 70.0, gain: 50.0, pan: 0.0),
            tone: ToneParams(
                eq: EQParams(enabled: true, low: 50.0, mid: 50.0, high: 50.0, cutOff: 100.0, highPass: 0.0),
                velocity: VelocityParams(enabled: true, amount: 100.0),
                additionalChannelEQs: [ChannelEQParams(enabled: true, outputGain: 1.5)]
            ),
            arpeggiator: ArpeggiatorParams(enabled: false, direction: .up),
            chordTrigger: ChordTriggerParams(enabled: false, mode: .single),
            midiTransposer: MidiTransposerParams(enabled: false),
            transpose: 0,
            busSends: [10.0, 20.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
        )
        slots[1] = LivePatchSlot(
            id: "slot-2",
            engineType: .sampler,
            mix: ChannelMix(enabled: false, muted: false, volume: 60.0, gain: 50.0, pan: -0.2),
            tone: ToneParams()
        )
        // slots[2] remains .empty with id "slot-3"

        var buses = LivePatchState.defaultBuses(count: 8)
        buses[0] = LivePatchBus(
            id: "bus-1",
            mix: BusMix(enabled: true, volume: 90.0, pan: 0.0, solo: false, gain: 50.0),
            tone: ToneParams(velocity: VelocityParams(enabled: true, amount: 85.0)),
            transpose: 0,
            sends: [0.0, 15.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
        )

        return LivePatchState(
            slots: slots,
            buses: buses,
            soloSlots: [],
            masterVolume: 100.0,
            globalTranspose: 0,
            modWheel: 0
        )
    }

    private func makeSceneSnapshot(
        slot1EngineType: ChannelEngineType? = .sf2,
        slot3EngineType: ChannelEngineType? = .empty
    ) -> PresetStateSnapshot {
        let recalledTone = ToneParams(
            eq: EQParams(enabled: true, low: 65.0, mid: 40.0, high: 75.0, cutOff: 80.0, highPass: 12.0),
            velocity: VelocityParams(enabled: false, amount: 55.0),
            additionalChannelEQs: [ChannelEQParams(enabled: true, outputGain: -2.0)],
            reverb: ReverbParams(enabled: true, dry: 80.0, wet: 45.0)
        )
        let busTone = ToneParams(
            velocity: VelocityParams(enabled: false, amount: 40.0),
            chorus: ChorusParams(enabled: true)
        )

        return PresetStateSnapshot(
            soloSlots: [0, 2, 99], // 0 valid (.sf2), 2 invalid (.empty), 99 out of bounds
            slots: [
                PresetStateSlotSnapshot(
                    slotID: "slot-1",
                    mix: ChannelMix(enabled: false, muted: true, volume: 88.0, gain: 62.0, pan: 0.35),
                    tone: recalledTone,
                    arpeggiator: ArpeggiatorParams(enabled: true, direction: .down),
                    chordTrigger: ChordTriggerParams(enabled: true, mode: .multi),
                    midiTransposer: MidiTransposerParams(enabled: true),
                    transpose: 5,
                    engineType: slot1EngineType
                ),
                PresetStateSlotSnapshot(
                    slotID: "slot-2",
                    mix: ChannelMix(enabled: false, muted: false, volume: 75.0, gain: 50.0, pan: 0.0),
                    tone: ToneParams(),
                    engineType: .sampler
                ),
                PresetStateSlotSnapshot(
                    slotID: "slot-3",
                    mix: ChannelMix(),
                    tone: ToneParams(),
                    engineType: slot3EngineType
                ),
                PresetStateSlotSnapshot(
                    slotID: "unknown-slot",
                    mix: ChannelMix(volume: 10.0),
                    tone: ToneParams(),
                    engineType: .sf2
                ),
            ],
            buses: [
                PresetStateBusSnapshot(
                    id: "bus-1",
                    mix: BusMix(enabled: true, volume: 77.0, pan: -0.25, solo: true, gain: 55.0),
                    tone: busTone,
                    midi: PresetStateBusMidi(
                        arpeggiator: ArpeggiatorParams(enabled: true, direction: .upDown),
                        chordTrigger: ChordTriggerParams(enabled: true, mode: .single),
                        midiTransposer: MidiTransposerParams(enabled: true),
                        transpose: -3
                    )
                )
            ],
            modWheel: 64
        )
    }

    func testRecallLevelsOnlyPreservesAudioEffectsAndMidiIncludingVelocity() {
        var patch = makeLivePatch()
        let snap = makeSceneSnapshot()
        let originalSlotTone = patch.slots[0].tone
        let originalArp = patch.slots[0].arpeggiator
        let originalBusTranspose = patch.buses[0].transpose

        PresetStateRecall.applyToPatch(
            snap,
            patch: &patch,
            modWheel: 64,
            options: PresetStateOptions(recallLevels: true, recallAudioEffects: false, recallMidi: false)
        )

        // forChannel forces enabled=true on non-empty slots even if snapshot mix.enabled == false
        XCTAssertTrue(patch.slots[0].mix.enabled)
        XCTAssertTrue(patch.slots[0].mix.muted)
        XCTAssertEqual(patch.slots[0].mix.volume, 88.0)
        XCTAssertEqual(patch.soloSlots, [0])

        // Audio effects, velocity, and MIDI must remain unchanged
        XCTAssertEqual(patch.slots[0].tone, originalSlotTone)
        XCTAssertEqual(patch.slots[0].arpeggiator, originalArp)
        XCTAssertEqual(patch.slots[0].transpose, 0)
        XCTAssertEqual(patch.buses[0].mix.volume, 77.0)
        XCTAssertEqual(patch.buses[0].transpose, originalBusTranspose)
    }

    func testRecallAudioEffectsOnlyPreservesVelocityAndLevelsAndMidi() {
        var patch = makeLivePatch()
        let snap = makeSceneSnapshot()
        let originalMix = patch.slots[0].mix
        let originalVelocity = patch.slots[0].tone.velocity
        let originalBusVelocity = patch.buses[0].tone.velocity

        PresetStateRecall.applyToPatch(
            snap,
            patch: &patch,
            modWheel: 64,
            options: PresetStateOptions(recallLevels: false, recallAudioEffects: true, recallMidi: false)
        )

        XCTAssertEqual(patch.slots[0].mix, originalMix)
        XCTAssertEqual(patch.slots[0].tone.eq.low, 65.0)
        XCTAssertEqual(patch.slots[0].tone.reverb.enabled, true)
        XCTAssertEqual(patch.slots[0].tone.additionalChannelEQs, [ChannelEQParams(enabled: true, outputGain: -2.0)])
        // VelocityParams is governed by recallMidi, so live velocity is preserved
        XCTAssertEqual(patch.slots[0].tone.velocity, originalVelocity)
        XCTAssertEqual(patch.buses[0].tone.chorus.enabled, true)
        XCTAssertEqual(patch.buses[0].tone.velocity, originalBusVelocity)
        XCTAssertEqual(patch.slots[0].transpose, 0)
    }

    func testRecallMidiOnlyUpdatesVelocityAndMidiProcessorsAndTranspose() {
        var patch = makeLivePatch()
        let snap = makeSceneSnapshot()
        let originalEQ = patch.slots[0].tone.eq
        let originalAdditionalEQs = patch.slots[0].tone.additionalChannelEQs

        PresetStateRecall.applyToPatch(
            snap,
            patch: &patch,
            modWheel: nil,
            options: PresetStateOptions(recallLevels: false, recallAudioEffects: false, recallMidi: true)
        )

        XCTAssertEqual(patch.slots[0].tone.eq, originalEQ)
        XCTAssertEqual(patch.slots[0].tone.additionalChannelEQs, originalAdditionalEQs)
        XCTAssertEqual(patch.slots[0].tone.velocity.amount, 55.0)
        XCTAssertEqual(patch.slots[0].arpeggiator?.enabled, true)
        XCTAssertEqual(patch.slots[0].chordTrigger?.enabled, true)
        XCTAssertEqual(patch.slots[0].midiTransposer?.enabled, true)
        XCTAssertEqual(patch.slots[0].transpose, 5)
        XCTAssertEqual(patch.buses[0].tone.velocity.amount, 40.0)
        XCTAssertEqual(patch.buses[0].transpose, -3)
    }

    func testBusSendsAndSlotBusSendsArePreservedAcrossRecall() {
        var patch = makeLivePatch()
        let snap = makeSceneSnapshot()

        PresetStateRecall.applyToPatch(
            snap,
            patch: &patch,
            modWheel: 64,
            options: PresetStateOptions(recallLevels: true, recallAudioEffects: true, recallMidi: true)
        )

        XCTAssertEqual(patch.slots[0].busSends, [10.0, 20.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0])
        XCTAssertEqual(patch.buses[0].sends, [0.0, 15.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0])
    }

    func testCompatibilityExplicitAndLegacyEngineTypeDetection() {
        let patch = makeLivePatch()
        let emptyTones = PresetStateRecall.emptyTones(of: patch.slots)

        // Mismatched slot ID is incompatible
        let wrongID = PresetStateSlotSnapshot(slotID: "other", engineType: .sf2)
        XCTAssertFalse(PresetStateRecall.isCompatible(wrongID, with: patch.slots[0], emptyTones: emptyTones))

        // Explicit .empty vs non-empty .sf2 is incompatible
        let explicitEmpty = PresetStateSlotSnapshot(slotID: "slot-1", engineType: .empty)
        XCTAssertFalse(PresetStateRecall.isCompatible(explicitEmpty, with: patch.slots[0], emptyTones: emptyTones))

        // Legacy nil engineType that looks empty is incompatible with non-empty slot-1, compatible with empty slot-3
        let legacyEmpty = PresetStateSlotSnapshot(slotID: "slot-1", mix: ChannelMix(), tone: ToneParams(), engineType: nil)
        XCTAssertEqual(PresetStateRecall.savedEmpty(legacyEmpty, emptyTones: emptyTones), true)
        XCTAssertFalse(PresetStateRecall.isCompatible(legacyEmpty, with: patch.slots[0], emptyTones: emptyTones))

        let legacyEmptyForSlot3 = PresetStateSlotSnapshot(slotID: "slot-3", mix: ChannelMix(), tone: ToneParams(), engineType: nil)
        XCTAssertTrue(PresetStateRecall.isCompatible(legacyEmptyForSlot3, with: patch.slots[2], emptyTones: emptyTones))

        // Legacy nil engineType with non-empty tone returns nil from savedEmpty and is compatible with non-empty slot
        let legacyActive = PresetStateSlotSnapshot(
            slotID: "slot-1",
            mix: ChannelMix(volume: 85.0),
            tone: ToneParams(reverb: ReverbParams(enabled: true)),
            engineType: nil
        )
        XCTAssertNil(PresetStateRecall.savedEmpty(legacyActive, emptyTones: emptyTones))
        XCTAssertTrue(PresetStateRecall.isCompatible(legacyActive, with: patch.slots[0], emptyTones: emptyTones))
    }

    func testCopyForModWheelPreservesVelocityAndAdditionalChannelEQs() {
        let tone = ToneParams(
            eq: EQParams(enabled: true, low: 70.0),
            velocity: VelocityParams(enabled: false, amount: 42.0),
            additionalChannelEQs: [ChannelEQParams(enabled: true, outputGain: 3.0)],
            reverb: ReverbParams(enabled: true, wet: 55.0)
        )
        let copied = PresetStateRecall.copyForModWheel(tone)
        XCTAssertEqual(copied, tone)
        XCTAssertEqual(copied.velocity.amount, 42.0)
        XCTAssertEqual(copied.additionalChannelEQs.count, 1)
    }

    func testApplyingStatePreventsAutosaveFeedbackLoops() {
        let initialPatch = makeLivePatch()
        let s1 = PresetState(id: "s1", name: "S1", snapshot: PresetStateSnapshot(modWheel: 20))
        let s2 = PresetState(id: "s2", name: "S2", snapshot: makeSceneSnapshot())
        let session = PresetStateSession(
            states: [s1, s2],
            activeId: "s1",
            patchState: initialPatch,
            autoSave: true
        )

        session.apply(state: s2)
        XCTAssertEqual(session.activeId, "s2")
        XCTAssertEqual(session.currentModWheel, 64)
        XCTAssertEqual(session.patchState?.slots[0].transpose, 5)
        XCTAssertFalse(session.activeStateDirty)
        XCTAssertEqual(session.overwriteCount, 0)

        // Calling markActiveStateDirty inside applyingState guard must not dirty the active scene
        session.withApplyingStateGuardForTesting {
            session.markActiveStateDirty()
            session.saveActiveModWheel(120)
        }
        XCTAssertFalse(session.activeStateDirty)
        XCTAssertEqual(session.states[1].snapshot.modWheel, 64)
    }

    func testWouldChangeDetectsPatchAndModWheelDifferences() {
        var patch = makeLivePatch()
        let snap = makeSceneSnapshot()
        let options = PresetStateOptions()

        XCTAssertTrue(PresetStateRecall.wouldChange(snap, live: patch, currentModWheel: 0, applyModWheel: true, options: options))

        PresetStateRecall.applyToPatch(snap, patch: &patch, modWheel: 64, options: options)
        XCTAssertFalse(PresetStateRecall.wouldChange(snap, live: patch, currentModWheel: 64, applyModWheel: true, options: options))
    }

    // MARK: - FIX 1 / FIX 2 / FIX 3 / FIX 4 Coverage

    func testAllFalsePresetStateOptionsLeavesPatchUnchanged() {
        var patch = makeLivePatch()
        let before = patch
        let snap = makeSceneSnapshot()

        PresetStateRecall.applyToPatch(
            snap,
            patch: &patch,
            modWheel: nil,
            options: PresetStateOptions(recallLevels: false, recallAudioEffects: false, recallMidi: false)
        )

        XCTAssertEqual(patch, before)
    }

    func testForChannelDoesNotEnableEmptySlot() {
        let emptySlot = LivePatchSlot.empty(id: "slot-empty")
        let disabledMix = ChannelMix(enabled: false, muted: false, volume: 0.0)
        let result = PresetStateRecall.forChannel(disabledMix, slot: emptySlot)
        XCTAssertFalse(result.enabled)
    }

    func testZeroVolumeMixInLooksLikeEmptyChannel() {
        let patch = makeLivePatch()
        let emptyTones = PresetStateRecall.emptyTones(of: patch.slots)

        let zeroVolEmpty = PresetStateSlotSnapshot(
            slotID: "slot-1",
            mix: ChannelMix(enabled: true, muted: false, volume: 0.0, gain: 50.0, pan: 0.0),
            tone: ToneParams(),
            engineType: nil
        )
        XCTAssertTrue(PresetStateRecall.looksLikeEmptyChannel(zeroVolEmpty, emptyTones: emptyTones))
        XCTAssertEqual(PresetStateRecall.savedEmpty(zeroVolEmpty, emptyTones: emptyTones), true)
        XCTAssertFalse(PresetStateRecall.isCompatible(zeroVolEmpty, with: patch.slots[0], emptyTones: emptyTones))

        // Non-zero transpose disqualifies empty detection
        let transposed = PresetStateSlotSnapshot(
            slotID: "slot-1",
            mix: ChannelMix(enabled: true, muted: false, volume: 0.0, gain: 50.0, pan: 0.0),
            tone: ToneParams(),
            transpose: 2,
            engineType: nil
        )
        XCTAssertFalse(PresetStateRecall.looksLikeEmptyChannel(transposed, emptyTones: emptyTones))
        XCTAssertNil(PresetStateRecall.savedEmpty(transposed, emptyTones: emptyTones))
    }

    func testSoloSlotsClearingAndPreservation() {
        var patch = makeLivePatch()
        patch.soloSlots = [0, 1]

        let emptySoloSnap = PresetStateSnapshot(soloSlots: [], slots: makeSceneSnapshot().slots)
        PresetStateRecall.applyToPatch(
            emptySoloSnap,
            patch: &patch,
            modWheel: nil,
            options: PresetStateOptions(recallLevels: false, recallAudioEffects: false, recallMidi: false)
        )
        XCTAssertEqual(patch.soloSlots, [0, 1]) // Preserved when recallLevels == false

        PresetStateRecall.applyToPatch(
            emptySoloSnap,
            patch: &patch,
            modWheel: nil,
            options: PresetStateOptions(recallLevels: true, recallAudioEffects: false, recallMidi: false)
        )
        XCTAssertTrue(patch.soloSlots.isEmpty) // Cleared when recallLevels == true
    }

    func testLivePatchStateCodableRoundTripAndMalformedNormalization() throws {
        let patch = makeLivePatch()
        let encoded = try JSONEncoder().encode(patch)
        let decoded = try JSONDecoder().decode(LivePatchState.self, from: encoded)
        XCTAssertEqual(decoded, patch)
        XCTAssertEqual(decoded.slots.count, 16)
        XCTAssertEqual(decoded.buses.count, 8)

        // Malformed JSON: out-of-bounds modWheel, 20 slots, 10 buses, 2 busSends, 12 bus sends
        let malformedSlots = (0..<20).map { i in
            LivePatchSlot(id: "m-slot-\(i)", busSends: [1.0, 2.0])
        }
        let malformedBuses = (0..<10).map { i in
            LivePatchBus(id: "m-bus-\(i)", sends: Array(repeating: 5.0, count: 12))
        }
        let payload: [String: Any] = [
            "slots": try JSONSerialization.jsonObject(with: JSONEncoder().encode(malformedSlots)),
            "buses": try JSONSerialization.jsonObject(with: JSONEncoder().encode(malformedBuses)),
            "modWheel": 999
        ]
        let malformedData = try JSONSerialization.data(withJSONObject: payload)
        let normalized = try JSONDecoder().decode(LivePatchState.self, from: malformedData)

        XCTAssertEqual(normalized.modWheel, 127)
        XCTAssertEqual(normalized.slots.count, 16)
        XCTAssertEqual(normalized.buses.count, 8)
        XCTAssertEqual(normalized.slots[0].busSends, [1.0, 2.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0])
        XCTAssertEqual(normalized.buses[0].sends.count, 8)

        // Under-sized JSON pads to 16 slots and 8 buses
        let emptyJson = Data("{}".utf8)
        let padded = try JSONDecoder().decode(LivePatchState.self, from: emptyJson)
        XCTAssertEqual(padded.slots.count, 16)
        XCTAssertEqual(padded.buses.count, 8)
        XCTAssertEqual(padded.modWheel, 0)
    }

    func testSelectStateWithAutoSaveAndPatchState() {
        let s1 = PresetState(id: "s1", name: "S1", snapshot: PresetStateSnapshot(modWheel: 10))
        let s2 = PresetState(id: "s2", name: "S2", snapshot: makeSceneSnapshot())
        let session = PresetStateSession(
            states: [s1, s2],
            activeId: "s1",
            patchState: makeLivePatch(),
            autoSave: true
        )

        session.apply(state: s1)
        session.markActiveStateDirty()
        XCTAssertTrue(session.activeStateDirty)

        session.select(state: s2, animated: false)
        XCTAssertEqual(session.overwriteCount, 1)
        XCTAssertEqual(session.activeId, "s2")
        XCTAssertFalse(session.activeStateDirty)
        XCTAssertEqual(session.patchState?.slots[0].transpose, 5)
    }

    func testWouldChangeFalseWhenDifferingCategoryDisabled() {
        let patch = makeLivePatch()
        var snap = makeSceneSnapshot()
        // Only mix differs from patch, everything else matches patch[0]
        snap.slots = [
            PresetStateSlotSnapshot(
                slotID: "slot-1",
                mix: ChannelMix(volume: 12.0),
                tone: patch.slots[0].tone,
                arpeggiator: patch.slots[0].arpeggiator,
                chordTrigger: patch.slots[0].chordTrigger,
                midiTransposer: patch.slots[0].midiTransposer,
                transpose: patch.slots[0].transpose,
                engineType: .sf2
            )
        ]
        snap.buses = []
        snap.soloSlots = []

        let disabledLevels = PresetStateOptions(recallLevels: false, recallAudioEffects: true, recallMidi: true)
        XCTAssertFalse(PresetStateRecall.wouldChange(snap, live: patch, currentModWheel: 0, applyModWheel: false, options: disabledLevels))
    }

    func testStepTransitionCompletionAppliesFullPatchOnce() {
        let s1 = PresetState(id: "s1", name: "S1", snapshot: PresetStateSnapshot(modWheel: 0))
        let s2 = PresetState(id: "s2", name: "S2", snapshot: makeSceneSnapshot())
        let session = PresetStateSession(
            states: [s1, s2],
            activeId: "s1",
            patchState: makeLivePatch(),
            autoSave: true
        )

        session.startTransition(to: s2)
        session.stepTransition(rawProgress: 0.5)
        XCTAssertTrue(session.transitioning)
        XCTAssertEqual(session.patchState?.slots[0].transpose, 0) // Not yet completed

        session.stepTransition(rawProgress: 1.0)
        XCTAssertFalse(session.transitioning)
        XCTAssertEqual(session.activeId, "s2")
        XCTAssertEqual(session.patchState?.slots[0].transpose, 5)
        XCTAssertEqual(session.patchState?.soloSlots, [0])
        XCTAssertFalse(session.activeStateDirty)
        XCTAssertEqual(session.overwriteCount, 0)

        // Second step after completion is a no-op
        session.stepTransition(rawProgress: 1.0)
        XCTAssertEqual(session.overwriteCount, 0)
    }

    func testModWheelMappingEvaluationAndApplierHook() {
        let linear = ModWheelMapping(targetID: "t1", minimum: 0.2, maximum: 0.8, rangeMode: nil)
        XCTAssertEqual(linear.value(at: 0.5), 0.5, accuracy: 1e-9)

        let inverted = ModWheelMapping(targetID: "t2", minimum: 0.2, maximum: 0.8, rangeMode: "inverted")
        XCTAssertEqual(inverted.value(at: 0.25), 0.65, accuracy: 1e-9)

        let dec = ModWheelMapping(targetID: "t3", minimum: 0.1, maximum: 0.9, savedValue: 0.7, rangeMode: "decreaseValue")
        XCTAssertEqual(dec.value(at: 0.5), 0.4, accuracy: 1e-9)

        let inc = ModWheelMapping(targetID: "t4", minimum: 0.1, maximum: 0.9, savedValue: 0.3, rangeMode: "increaseValue")
        XCTAssertEqual(inc.value(at: 0.5), 0.6, accuracy: 1e-9)

        var patch = makeLivePatch()
        patch.modWheelMappingState = ModWheelMappingState(mappings: [linear])
        var applied: [(String, Double)] = []

        PresetStateRecall.applyToPatch(
            makeSceneSnapshot(),
            patch: &patch,
            modWheel: 127,
            options: PresetStateOptions(),
            modWheelControlApplier: { _, targetID, value in
                applied.append((targetID, value))
            }
        )

        XCTAssertEqual(applied.count, 1)
        XCTAssertEqual(applied[0].0, "t1")
        XCTAssertEqual(applied[0].1, 0.8, accuracy: 1e-9)
    }

    func testModWheelMappingOutputClampedToUnitRange() {
        let mapping = ModWheelMapping(targetID: "clamp", minimum: 0.2, maximum: 0.8, rangeMode: nil)
        // Boundary values
        XCTAssertEqual(mapping.value(at: 0.0), 0.2, accuracy: 1e-9)
        XCTAssertEqual(mapping.value(at: 1.0), 0.8, accuracy: 1e-9)
        // Inside range
        XCTAssertEqual(mapping.value(at: 0.5), 0.5, accuracy: 1e-9)
        // Below 0.0 (e.g. negative normalized input or out-of-range savedValue)
        XCTAssertEqual(mapping.value(at: -1.0), 0.0, accuracy: 1e-9)
        let negativeSaved = ModWheelMapping(targetID: "neg", minimum: 0.1, maximum: 0.9, savedValue: -0.5, rangeMode: "decreaseValue")
        XCTAssertEqual(negativeSaved.value(at: 0.0), 0.0, accuracy: 1e-9)
        // Above 1.0 (e.g. > 1.0 normalized input or out-of-range savedValue)
        XCTAssertEqual(mapping.value(at: 2.0), 1.0, accuracy: 1e-9)
        let highSaved = ModWheelMapping(targetID: "high", minimum: 0.1, maximum: 0.9, savedValue: 1.5, rangeMode: "increaseValue")
        XCTAssertEqual(highSaved.value(at: 0.0), 1.0, accuracy: 1e-9)
    }
}
