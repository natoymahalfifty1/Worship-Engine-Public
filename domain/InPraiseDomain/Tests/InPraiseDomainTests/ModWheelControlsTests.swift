import XCTest
@testable import InPraiseDomain

private final class RecordingPatchRuntimeOutput: PatchRuntimeOutput {
    struct Submission {
        let patch: LivePatchState
        let flags: PatchUpdateFlags
        let isFadeFrame: Bool
    }

    var submissions: [Submission] = []

    func submitPatchUpdate(
        _ patch: LivePatchState,
        flags: PatchUpdateFlags,
        isFadeFrame: Bool,
        completion: ((PatchEnqueueResult) -> Void)?
    ) -> PatchDispatchStatus {
        submissions.append(Submission(patch: patch, flags: flags, isFadeFrame: isFadeFrame))
        completion?(.enqueued)
        return .pendingAsync
    }

    func setChannelMix(slotIndex: Int, mix: ChannelMix, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.enqueued)
        return .pendingAsync
    }

    func setBusMix(busIndex: Int, mix: BusMix, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.enqueued)
        return .pendingAsync
    }

    func setSoloSlots(_ soloSlots: Set<Int>, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.enqueued)
        return .pendingAsync
    }

    func setTranspose(globalTranspose: Int?, slotTransposes: [Int: Int], busTransposes: [Int: Int], completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.enqueued)
        return .pendingAsync
    }

    func tryReadAppliedPatchEpoch() -> UInt64? {
        UInt64(submissions.count)
    }
}

final class ModWheelControlsTests: XCTestCase {

    // MARK: - LogicFaderMapping

    func testLogicFaderMappingBoundariesAndIntermediateValues() {
        XCTAssertEqual(LogicFaderMapping.volume(-0.5), 0.0, accuracy: 1e-9)
        XCTAssertEqual(LogicFaderMapping.volume(0.0), 0.0, accuracy: 1e-9)
        XCTAssertEqual(LogicFaderMapping.volume(0.002), 0.0, accuracy: 1e-9)

        // Just above 0.002: db = -60 + (0.1 / 0.2) * 40 = -40 dB -> 1.0
        XCTAssertEqual(LogicFaderMapping.volume(0.1), 1.0, accuracy: 1e-4)

        // Knee at 0.2: db = -20 dB -> 10.0
        XCTAssertEqual(LogicFaderMapping.volume(0.2), 10.0, accuracy: 1e-4)

        // Upper segment midpoint 0.6: db = -20 + (0.4 / 0.8) * 26 = -7.0 dB -> 44.668359...
        let expected06 = pow(10.0, -7.0 / 20.0) * 100.0
        XCTAssertEqual(LogicFaderMapping.volume(0.6), expected06, accuracy: 1e-4)

        // Full scale 1.0: db = +6.0 dB -> 199.526231...
        let expected10 = pow(10.0, 6.0 / 20.0) * 100.0
        XCTAssertEqual(LogicFaderMapping.volume(1.0), expected10, accuracy: 1e-4)
        XCTAssertEqual(LogicFaderMapping.volume(1.5), expected10, accuracy: 1e-4)
    }

    func testLogicFaderMappingNonFiniteInputs() {
        XCTAssertEqual(LogicFaderMapping.volume(.nan), 0.0, accuracy: 1e-9)
        XCTAssertEqual(LogicFaderMapping.volume(-.infinity), 0.0, accuracy: 1e-9)
        let expectedMax = pow(10.0, 6.0 / 20.0) * 100.0
        XCTAssertEqual(LogicFaderMapping.volume(.infinity), expectedMax, accuracy: 1e-4)
    }

    // MARK: - ChannelQuickControlParameter Eligibility

    func testAll87ParametersCountAndEligibility() {
        let all = ChannelQuickControlParameter.allCases
        XCTAssertEqual(all.count, 87)

        let channelOnly = all.filter { $0.isChannelOnly }
        XCTAssertEqual(channelOnly.count, 14) // 5 ShimmerVerb + 9 AmbientVerb

        let busEligible = all.filter { $0.isBusParameter }
        XCTAssertEqual(busEligible.count, 71) // 87 - 14 - 2 (channelGain, channelPan)

        XCTAssertFalse(ChannelQuickControlParameter.channelGain.isBusParameter)
        XCTAssertFalse(ChannelQuickControlParameter.channelPan.isBusParameter)
        XCTAssertFalse(ChannelQuickControlParameter.shimmerVerbWet.isBusParameter)
        XCTAssertFalse(ChannelQuickControlParameter.ambientVerbDecay.isBusParameter)
        XCTAssertTrue(ChannelQuickControlParameter.toneCutoff.isBusParameter)
        XCTAssertTrue(ChannelQuickControlParameter.bigReverbWet.isBusParameter)
        XCTAssertTrue(ChannelQuickControlParameter.pulseNoisePan.isBusParameter)
    }

    func testAll87ParametersApplyToChannelSlotWithoutCrash() {
        for param in ChannelQuickControlParameter.allCases {
            var patch = LivePatchState()
            let target = ModWheelTargetID.channelParameter(0, param)
            let outcome = ModWheelControls.applyWithOutcome(to: &patch, targetID: target, value: 0.5)
            guard case .applied(let flags) = outcome else {
                XCTFail("Expected .applied for \(param.rawValue), got \(outcome)")
                continue
            }
            XCTAssertEqual(flags.slots, [0])
        }
    }

    // MARK: - Five Verified Target-ID Forms

    func testMasterVolumeTarget() {
        var patch = LivePatchState()
        let outcome = ModWheelControls.applyWithOutcome(to: &patch, targetID: ModWheelTargetID.masterVolume, value: 0.2)
        XCTAssertEqual(outcome, .applied(ModWheelControlFlags(master: true)))
        XCTAssertEqual(patch.masterVolume, 10.0, accuracy: 1e-4)
    }

    func testAllChannelsVolumeTarget() {
        var patch = LivePatchState()
        let outcome = ModWheelControls.applyWithOutcome(to: &patch, targetID: ModWheelTargetID.allChannelsVolume, value: 0.2)
        XCTAssertEqual(outcome, .applied(ModWheelControlFlags(slots: Set(0..<16))))
        for slot in patch.slots {
            XCTAssertEqual(slot.mix.volume, 10.0, accuracy: 1e-4)
        }
    }

    func testAllChannelsParameterTargetPreservesEQEnabled() {
        var patch = LivePatchState()
        patch.slots[0].tone.eq.enabled = false
        patch.slots[1].tone.eq.enabled = true

        let outcome = ModWheelControls.applyWithOutcome(
            to: &patch,
            targetID: ModWheelTargetID.allChannelsParameter(.toneCutoff),
            value: 0.75
        )
        XCTAssertEqual(outcome, .applied(ModWheelControlFlags(slots: Set(0..<16))))
        XCTAssertFalse(patch.slots[0].tone.eq.enabled)
        XCTAssertTrue(patch.slots[1].tone.eq.enabled)
        XCTAssertEqual(patch.slots[0].tone.eq.cutOff, 75.0, accuracy: 1e-9)
        XCTAssertEqual(patch.slots[1].tone.eq.cutOff, 75.0, accuracy: 1e-9)
    }

    func testChannelVolumeAndParameterIsolation() {
        var patch = LivePatchState()
        let volBefore = patch.slots[1].mix.volume
        let cutBefore = patch.slots[1].tone.eq.cutOff

        let volOutcome = ModWheelControls.applyWithOutcome(to: &patch, targetID: ModWheelTargetID.channelVolume(2), value: 0.2)
        XCTAssertEqual(volOutcome, .applied(ModWheelControlFlags(slots: [2])))
        XCTAssertEqual(patch.slots[2].mix.volume, 10.0, accuracy: 1e-4)
        XCTAssertEqual(patch.slots[1].mix.volume, volBefore, accuracy: 1e-9)

        patch.slots[2].tone.eq.enabled = false
        let paramOutcome = ModWheelControls.applyWithOutcome(
            to: &patch,
            targetID: ModWheelTargetID.channelParameter(2, .toneCutoff),
            value: 0.42
        )
        XCTAssertEqual(paramOutcome, .applied(ModWheelControlFlags(slots: [2])))
        XCTAssertEqual(patch.slots[2].tone.eq.cutOff, 42.0, accuracy: 1e-9)
        XCTAssertFalse(patch.slots[2].tone.eq.enabled)
        XCTAssertEqual(patch.slots[1].tone.eq.cutOff, cutBefore, accuracy: 1e-9)
    }

    func testBusTargetsCaseInsensitiveAndPanFormula() {
        var patch = LivePatchState()
        patch.buses[0].id = "ReverbBus"

        // Volume (case-insensitive)
        let volOutcome = ModWheelControls.applyWithOutcome(to: &patch, targetID: "modWheel.bus.reverbbus.volume", value: 0.2)
        XCTAssertEqual(volOutcome, .applied(ModWheelControlFlags(busMix: true, buses: true)))
        XCTAssertEqual(patch.buses[0].mix.volume, 10.0, accuracy: 1e-4)

        // Pan formula: v * 100.0 - 50.0
        XCTAssertEqual(ModWheelControls.applyWithOutcome(to: &patch, targetID: "modWheel.bus.REVERBBUS.pan", value: 0.0),
                       .applied(ModWheelControlFlags(busMix: true, buses: true)))
        XCTAssertEqual(patch.buses[0].mix.pan, -50.0, accuracy: 1e-9)

        _ = ModWheelControls.applyWithOutcome(to: &patch, targetID: "modWheel.bus.reverbbus.pan", value: 0.5)
        XCTAssertEqual(patch.buses[0].mix.pan, 0.0, accuracy: 1e-9)

        _ = ModWheelControls.applyWithOutcome(to: &patch, targetID: "modWheel.bus.reverbbus.pan", value: 1.0)
        XCTAssertEqual(patch.buses[0].mix.pan, 50.0, accuracy: 1e-9)

        // Bus-eligible parameter
        patch.buses[0].tone.eq.enabled = false
        let fxOutcome = ModWheelControls.applyWithOutcome(
            to: &patch,
            targetID: ModWheelTargetID.busParameter("reverbbus", .bigReverbWet),
            value: 0.63
        )
        XCTAssertEqual(fxOutcome, .applied(ModWheelControlFlags(buses: true, busEffects: [0])))
        XCTAssertEqual(patch.buses[0].tone.bigReverb.wet, 63.0, accuracy: 1e-9)
        XCTAssertFalse(patch.buses[0].tone.eq.enabled)
    }

    func testBusRejectsChannelOnlyAndMixParameters() {
        var patch = LivePatchState()
        let before = patch
        let excluded: [ChannelQuickControlParameter] = [
            .channelGain, .channelPan,
            .shimmerVerbPreDelay, .shimmerVerbLoCut, .shimmerVerbShimmer, .shimmerVerbDry, .shimmerVerbWet,
            .ambientVerbPreDelay, .ambientVerbDecay, .ambientVerbSize, .ambientVerbModulation,
            .ambientVerbDiffusion, .ambientVerbTone, .ambientVerbLoCut, .ambientVerbDry, .ambientVerbWet,
        ]
        for param in excluded {
            let outcome = ModWheelControls.applyWithOutcome(
                to: &patch,
                targetID: ModWheelTargetID.busParameter("bus-1", param),
                value: 0.8
            )
            XCTAssertEqual(outcome, .invalidOrUnknownTarget, "Expected bus rejection for \(param.rawValue)")
        }
        XCTAssertEqual(patch, before)
    }

    // MARK: - Special Parameter Transforms

    func testSpecialParameterTransforms() {
        var patch = LivePatchState()

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .chorusMix), value: 0.5)
        XCTAssertEqual(patch.slots[0].tone.chorus.dry, cos(.pi / 4.0) * 100.0, accuracy: 1e-6)
        XCTAssertEqual(patch.slots[0].tone.chorus.wet, sin(.pi / 4.0) * 100.0, accuracy: 1e-6)

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .echoDelayFeedback), value: 1.0)
        XCTAssertEqual(patch.slots[0].tone.echoDelay.feedback, 95.0, accuracy: 1e-9)

        patch.slots[0].tone.shimmerVerb.preDelay = 42.0
        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .shimmerVerbPreDelay), value: 0.9)
        XCTAssertEqual(patch.slots[0].tone.shimmerVerb.preDelay, 0.0, accuracy: 1e-9)

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulsePhase), value: 0.5)
        XCTAssertEqual(patch.slots[0].tone.pulse.phase, 180.0, accuracy: 1e-9)

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseSpin), value: 0.5)
        XCTAssertEqual(patch.slots[0].tone.pulse.spin, 25.0, accuracy: 1e-9)

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseOffset), value: 0.25)
        XCTAssertEqual(patch.slots[0].tone.pulse.offset, 90.0, accuracy: 1e-9)

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseNoisePan), value: 0.0)
        XCTAssertEqual(patch.slots[0].tone.pulse.noisePan, -100.0, accuracy: 1e-9)
        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseNoisePan), value: 1.0)
        XCTAssertEqual(patch.slots[0].tone.pulse.noisePan, 100.0, accuracy: 1e-9)

        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .channelEQHighPass), value: 0.5)
        XCTAssertTrue(patch.slots[0].tone.channelEQ.highPass.enabled)
        XCTAssertEqual(patch.slots[0].tone.channelEQ.highPass.frequency, 20.0 * pow(1000.0, 0.5), accuracy: 1e-4)
    }

    // MARK: - Unsupported Synth Targets & Invalid IDs

    func testUnsupportedSynthTargetsReturnExplicitOutcome() {
        var patch = LivePatchState()
        let before = patch
        for suffix in ["synthVolume", "lfoDepth", "lfoMix", "lfoPitch", "lfoFilter"] {
            let outcome = ModWheelControls.applyWithOutcome(
                to: &patch,
                targetID: ModWheelTargetID.synthParameter(0, suffix),
                value: 0.7
            )
            XCTAssertEqual(outcome, .unsupportedSynthTarget(suffix: suffix))
        }
        XCTAssertEqual(patch, before)
    }

    func testInvalidUnknownOutOfBoundsAndNaN() {
        var patch = LivePatchState()
        let before = patch
        let invalidIDs = [
            "",
            "unknown.target",
            "modWheel.channel.-1.volume",
            "modWheel.channel.16.volume",
            "modWheel.channel.abc.volume",
            "modWheel.channel.0",
            "modWheel.channel.0.parameter.nonExistent",
            "modWheel.channel.0.synth.unknownSynth",
            "modWheel.allChannels.parameter.nonExistent",
            "modWheel.bus.missing.volume",
            "modWheel.bus.bus-1",
            "modWheel.bus.bus-1.unknown",
        ]
        for id in invalidIDs {
            XCTAssertEqual(ModWheelControls.applyWithOutcome(to: &patch, targetID: id, value: 0.5), .invalidOrUnknownTarget)
        }
        XCTAssertEqual(ModWheelControls.applyWithOutcome(to: &patch, targetID: ModWheelTargetID.masterVolume, value: .nan), .invalidOrUnknownTarget)
        XCTAssertEqual(patch, before)

        // Out-of-range values clamp cleanly
        _ = ModWheelControls.applyWithOutcome(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .toneCutoff), value: -5.0)
        XCTAssertEqual(patch.slots[0].tone.eq.cutOff, 0.0, accuracy: 1e-9)
        _ = ModWheelControls.applyWithOutcome(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .toneCutoff), value: 5.0)
        XCTAssertEqual(patch.slots[0].tone.eq.cutOff, 100.0, accuracy: 1e-9)
    }

    // MARK: - PresetStateSession keepCurrentModWheel Regression Tests

    func testKeepCurrentModWheelPreservesAndAppliesInApplyAndTransition() {
        var patch = LivePatchState(
            modWheel: 127,
            modWheelMappingState: ModWheelMappingState(mappings: [
                ModWheelMapping(targetID: ModWheelTargetID.channelParameter(0, .toneCutoff), minimum: 0.0, maximum: 1.0)
            ])
        )
        patch.slots[0].engineType = .sf2
        patch.slots[0].tone.eq.cutOff = 10.0

        let snapSlot = PresetStateSlotSnapshot(
            slotID: patch.slots[0].id,
            mix: ChannelMix(),
            tone: ToneParams(),
            engineType: .sf2
        )
        let targetState = PresetState(
            id: "s2",
            name: "Scene 2",
            snapshot: PresetStateSnapshot(soloSlots: [], slots: [snapSlot], buses: [], modWheel: 0)
        )

        let session = PresetStateSession(
            states: [targetState],
            activeId: nil,
            patchState: patch,
            autoSave: false,
            keepCurrentModWheel: true
        )
        session.setModWheel(127, notify: false)

        // apply(state:) must preserve currentModWheel == 127 AND apply mappings using 127
        session.apply(state: targetState)
        XCTAssertEqual(session.currentModWheel, 127)
        XCTAssertEqual(session.patchState?.modWheel, 127)
        XCTAssertEqual(session.patchState?.slots[0].tone.eq.cutOff ?? -1, 100.0, accuracy: 1e-4)

        // stepTransition(rawProgress: 1.0) must also preserve currentModWheel == 127 AND apply mappings using 127
        session.patchState?.slots[0].tone.eq.cutOff = 5.0
        session.startTransition(to: targetState)
        session.stepTransition(rawProgress: 1.0)
        XCTAssertEqual(session.currentModWheel, 127)
        XCTAssertEqual(session.patchState?.modWheel, 127)
        XCTAssertEqual(session.patchState?.slots[0].tone.eq.cutOff ?? -1, 100.0, accuracy: 1e-4)
        XCTAssertFalse(session.activeStateDirty)
    }

    // MARK: - FeatureARuntimeCoordinator Integration

    func testCoordinatorHandleModWheelInputPropagatesMinimalFlagsAndAvoidsDuplicates() throws {
        var patch = LivePatchState(
            modWheelMappingState: ModWheelMappingState(mappings: [
                ModWheelMapping(targetID: ModWheelTargetID.channelParameter(0, .toneCutoff), minimum: 0.0, maximum: 1.0)
            ])
        )
        patch.slots[0].tone.eq.enabled = false
        patch.slots[0].tone.eq.cutOff = 0.0

        let session = PresetStateSession(patchState: patch)
        let spy = RecordingPatchRuntimeOutput()
        let coordinator = try FeatureARuntimeCoordinator(session: session, patchOutput: spy)

        try coordinator.handleModWheelInput(127, channel: 0)
        XCTAssertEqual(coordinator.session.patchState?.slots[0].tone.eq.cutOff ?? -1, 100.0, accuracy: 1e-4)
        XCTAssertFalse(coordinator.session.patchState?.slots[0].tone.eq.enabled ?? true)
        XCTAssertEqual(spy.submissions.count, 1)
        XCTAssertEqual(spy.submissions[0].flags, [.audioEffects])
        XCTAssertFalse(spy.submissions[0].isFadeFrame)
        XCTAssertFalse(coordinator.session.activeStateDirty)

        // Repeating the exact same value produces no duplicate submission
        try coordinator.handleModWheelInput(127, channel: 0)
        XCTAssertEqual(spy.submissions.count, 1)
    }

    func testPulseRateSyncRoundingAndUnsyncContinuous() {
        var patch = LivePatchState()
        let notes = PulseNote.allCases
        XCTAssertEqual(notes.count, 21)

        // sync == true: uses rounded(.toNearestOrEven), matching Kotlin Math.rint()
        patch.slots[0].tone.pulse.sync = true
        patch.slots[0].tone.pulse.rate = 33.0

        // 0.04 * 20 = 0.8 -> nearest 1 (.thirtySecond), NOT truncation 0
        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseRate), value: 0.04)
        XCTAssertEqual(patch.slots[0].tone.pulse.note, notes[1])
        XCTAssertEqual(patch.slots[0].tone.pulse.rate, 33.0, accuracy: 1e-9)

        // 0.125 * 20 = 2.5 (exact IEEE 754 tie) -> ties-to-even 2 (.sixteenthTriplet), NOT half-away-from-zero 3
        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseRate), value: 0.125)
        XCTAssertEqual(patch.slots[0].tone.pulse.note, notes[2])

        // 0.375 * 20 = 7.5 (exact IEEE 754 tie) -> ties-to-even 8 (.quarter), NOT truncation 7
        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseRate), value: 0.375)
        XCTAssertEqual(patch.slots[0].tone.pulse.note, notes[8])

        // sync == false: continuous percentage (0...100), does not alter note
        patch.slots[0].tone.pulse.sync = false
        let preservedNote = patch.slots[0].tone.pulse.note
        _ = ModWheelControls.apply(to: &patch, targetID: ModWheelTargetID.channelParameter(0, .pulseRate), value: 0.625)
        XCTAssertEqual(patch.slots[0].tone.pulse.rate, 62.5, accuracy: 1e-9)
        XCTAssertEqual(patch.slots[0].tone.pulse.note, preservedNote)
    }

    func testCoordinatorMasterAndBusDuplicateSuppressionAndLegitimateUpdates() throws {
        let patch = LivePatchState(
            masterVolume: 50.0,
            modWheelMappingState: ModWheelMappingState(mappings: [
                ModWheelMapping(targetID: ModWheelTargetID.masterVolume, minimum: 0.0, maximum: 1.0),
                ModWheelMapping(targetID: ModWheelTargetID.busPan("bus-1"), minimum: 0.0, maximum: 1.0),
                ModWheelMapping(targetID: ModWheelTargetID.busParameter("bus-1", .bigReverbWet), minimum: 0.0, maximum: 1.0),
            ])
        )
        let session = PresetStateSession(patchState: patch)
        let spy = RecordingPatchRuntimeOutput()
        let coordinator = try FeatureARuntimeCoordinator(session: session, patchOutput: spy)

        // First update changes master, bus mix (pan), and bus tone (bigReverb.wet)
        try coordinator.handleModWheelInput(127, channel: 0)
        XCTAssertEqual(spy.submissions.count, 1)
        XCTAssertEqual(spy.submissions[0].flags, [.master, .levels, .audioEffects])

        // Repeating the exact same value produces NO duplicate submission
        try coordinator.handleModWheelInput(127, channel: 0)
        XCTAssertEqual(spy.submissions.count, 1)

        // Legitimate change to a new value submits again
        try coordinator.handleModWheelInput(0, channel: 0)
        XCTAssertEqual(spy.submissions.count, 2)
        XCTAssertEqual(spy.submissions[1].flags, [.master, .levels, .audioEffects])
    }

    func testNilAndEmptyMappingStateProduceNoSubmissions() throws {
        // nil mapping state
        let nilSession = PresetStateSession(patchState: LivePatchState(modWheelMappingState: nil))
        let nilSpy = RecordingPatchRuntimeOutput()
        let nilCoord = try FeatureARuntimeCoordinator(session: nilSession, patchOutput: nilSpy)
        try nilCoord.handleModWheelInput(64, channel: 0)
        XCTAssertTrue(nilSpy.submissions.isEmpty)

        var directNil = LivePatchState(modWheelMappingState: nil)
        XCTAssertTrue(ModWheelControls.apply(modWheelValue: 64, to: &directNil).isEmpty)

        // empty mapping state
        let emptySession = PresetStateSession(patchState: LivePatchState(modWheelMappingState: ModWheelMappingState(mappings: [])))
        let emptySpy = RecordingPatchRuntimeOutput()
        let emptyCoord = try FeatureARuntimeCoordinator(session: emptySession, patchOutput: emptySpy)
        try emptyCoord.handleModWheelInput(100, channel: 0)
        XCTAssertTrue(emptySpy.submissions.isEmpty)

        var directEmpty = LivePatchState(modWheelMappingState: ModWheelMappingState(mappings: []))
        XCTAssertTrue(ModWheelControls.apply(modWheelValue: 100, to: &directEmpty).isEmpty)
    }
}
