import XCTest
@testable import InPraiseDomain

final class FeatureADomainTests: XCTestCase {
    func testModWheelClampingAndBoundsZeroAnd127() {
        let state = PresetState(id: "s1", name: "S1", snapshot: PresetStateSnapshot(modWheel: 0))
        let session = PresetStateSession(states: [state], activeId: "s1", autoSave: false)

        session.setModWheel(-10, notify: true)
        XCTAssertEqual(session.currentModWheel, 0)
        XCTAssertEqual(session.states[0].snapshot.modWheel, 0)

        session.setModWheel(200, notify: true)
        XCTAssertEqual(session.currentModWheel, 127)
        XCTAssertEqual(session.states[0].snapshot.modWheel, 127)
    }

    func testAutoSaveOffStillPersistsActiveSceneModWheel() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 10))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 100))
        let session = PresetStateSession(states: [sA, sB], activeId: "A", autoSave: false)
        session.apply(state: sA)

        let beforeNotify = session.modWheelNotificationCount
        session.setModWheel(42, notify: true)
        XCTAssertEqual(session.modWheelNotificationCount, beforeNotify + 1)
        XCTAssertEqual(session.states.first(where: { $0.id == "A" })?.snapshot.modWheel, 42)
        XCTAssertEqual(session.overwriteCount, 0)
    }

    func testSceneAToBToARecallAndNotifyFalse() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 25))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 110))
        let session = PresetStateSession(states: [sA, sB], activeId: "A", autoSave: false)

        session.apply(state: sA)
        XCTAssertEqual(session.currentModWheel, 25)
        let notifAfterA = session.modWheelNotificationCount

        session.select(state: session.states[1])
        XCTAssertEqual(session.activeId, "B")
        XCTAssertEqual(session.currentModWheel, 110)
        XCTAssertEqual(session.modWheelNotificationCount, notifAfterA) // notify=false on recall

        session.select(state: session.states[0])
        XCTAssertEqual(session.activeId, "A")
        XCTAssertEqual(session.currentModWheel, 25)
        XCTAssertEqual(session.modWheelNotificationCount, notifAfterA)
    }

    func testLegacyNullModWheelRecallDefaultsToZero() {
        let legacy = PresetState(id: "legacy", name: "Legacy", snapshot: PresetStateSnapshot(modWheel: nil))
        let session = PresetStateSession(states: [legacy], activeId: "legacy", keepCurrentModWheel: false)
        session.setModWheel(88, notify: false)
        XCTAssertEqual(session.currentModWheel, 88)

        session.apply(state: legacy)
        XCTAssertEqual(session.currentModWheel, 0)
    }

    func testKeepCurrentModWheelPreservesLiveWheelAndSkipsSave() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 15))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 120))
        let session = PresetStateSession(states: [sA, sB], activeId: "A", keepCurrentModWheel: true)
        session.setModWheel(77, notify: true)

        // With keepCurrentModWheel=true, saveActiveModWheel must NOT overwrite Scene A's saved value.
        XCTAssertEqual(session.states[0].snapshot.modWheel, 15)

        session.apply(state: sB)
        XCTAssertEqual(session.currentModWheel, 77)
        XCTAssertEqual(session.activeId, "B")
    }

    func testAllSixTransitionCurves() {
        XCTAssertEqual(PresetStateTransitionCurve.linear.value(at: 0.25), 0.25, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.easeIn.value(at: 0.5), 0.25, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.easeOut.value(at: 0.5), 0.75, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.easeInOut.value(at: 0.25), 0.125, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.easeInOut.value(at: 0.75), 0.875, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.exponentialIn.value(at: 0.0), 0.0, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.exponentialIn.value(at: 0.5), pow(2.0, -5.0), accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.exponentialOut.value(at: 1.0), 1.0, accuracy: 1e-9)
        XCTAssertEqual(PresetStateTransitionCurve.exponentialOut.value(at: 0.5), 1.0 - pow(2.0, -5.0), accuracy: 1e-9)
    }

    func testGuardsWhileApplyingOrTransitioningBlockSaveActiveModWheel() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 20))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 100))
        let session = PresetStateSession(states: [sA, sB], activeId: "A")
        session.apply(state: sA)

        session.withApplyingStateGuardForTesting {
            session.saveActiveModWheel(99)
        }
        XCTAssertEqual(session.states[0].snapshot.modWheel, 20)

        session.startTransition(to: sB)
        XCTAssertTrue(session.transitioning)
        session.saveActiveModWheel(88)
        XCTAssertEqual(session.states[0].snapshot.modWheel, 20)

        session.stepTransition(rawProgress: 0.5)
        XCTAssertEqual(session.currentModWheel, 60)
        session.stepTransition(rawProgress: 1.0)
        XCTAssertFalse(session.transitioning)
        XCTAssertEqual(session.activeId, "B")
        XCTAssertEqual(session.currentModWheel, 100)
    }

    func testFeatureAJsonFixturesRoundTrip() throws {
        let legacyURL = try XCTUnwrap(Bundle.module.url(forResource: "legacy_preset_state", withExtension: "json", subdirectory: "Fixtures"))
        let legacyData = try Data(contentsOf: legacyURL)
        let decodedLegacy = try JSONDecoder().decode(PresetState.self, from: legacyData)
        XCTAssertEqual(decodedLegacy.id, "legacy-state-1")
        XCTAssertNil(decodedLegacy.snapshot.modWheel)

        let faURL = try XCTUnwrap(Bundle.module.url(forResource: "feature_a_preset_state", withExtension: "json", subdirectory: "Fixtures"))
        let faData = try Data(contentsOf: faURL)
        let decodedFA = try JSONDecoder().decode(PresetState.self, from: faData)
        XCTAssertEqual(decodedFA.snapshot.modWheel, 96)
        XCTAssertEqual(decodedFA.snapshot.slots.first?.slotID, "slot-0")
        XCTAssertEqual(decodedFA.snapshot.buses.first?.id, "bus-1")

        let reencoded = try JSONEncoder().encode(decodedFA)
        let roundTripped = try JSONDecoder().decode(PresetState.self, from: reencoded)
        XCTAssertEqual(roundTripped, decodedFA)
    }

    func testSelectResolvesLatestSavedModWheelFromSessionStates() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 10))
        let staleB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 20))
        let session = PresetStateSession(states: [sA, staleB], activeId: "B", autoSave: false)
        session.apply(state: staleB)
        session.setModWheel(99, notify: true)
        XCTAssertEqual(session.states.first(where: { $0.id == "B" })?.snapshot.modWheel, 99)

        session.select(state: sA)
        XCTAssertEqual(session.currentModWheel, 10)

        // Passing staleB must still recall 99 from session.states.
        session.select(state: staleB)
        XCTAssertEqual(session.currentModWheel, 99)
    }

    func testAutoSaveTrueOverwritesActiveOnlyWhenDirtyAndNotTransitioning() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 15))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 80))
        let session = PresetStateSession(states: [sA, sB], activeId: "A", autoSave: true)
        session.apply(state: sA)

        // Not dirty -> select(B) should not overwrite.
        session.select(state: sB)
        XCTAssertEqual(session.overwriteCount, 0)

        // Dirty -> select(A) should overwrite B first.
        session.markActiveStateDirty()
        session.select(state: sA)
        XCTAssertEqual(session.overwriteCount, 1)
        XCTAssertFalse(session.activeStateDirty)
    }

    func testTransitionCancellationPreservesCurrentModWheelAndActiveId() {
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 20))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 100))
        let session = PresetStateSession(states: [sA, sB], activeId: "A", transitionCurve: .linear)
        session.apply(state: sA)

        session.startTransition(to: sB)
        session.stepTransition(rawProgress: 0.5)
        XCTAssertEqual(session.currentModWheel, 60)

        session.cancelTransition()
        XCTAssertFalse(session.transitioning)
        XCTAssertNil(session.transitionTarget)
        XCTAssertEqual(session.activeId, "A")
        XCTAssertEqual(session.currentModWheel, 60)
    }

    func testAndroidCanonicalCodingKeysSlotIDAndId() throws {
        let state = PresetState(
            id: "s1",
            name: "Main",
            snapshot: PresetStateSnapshot(
                soloSlots: [1],
                slots: [PresetStateSlotSnapshot(slotID: "slot-1", mix: ChannelMix(volume: 50.0), engineType: .sf2)],
                buses: [PresetStateBusSnapshot(id: "bus-1", mix: BusMix(volume: 80.0))],
                modWheel: 64
            )
        )
        let data = try JSONEncoder().encode(state)
        let jsonString = try XCTUnwrap(String(data: data, encoding: .utf8))
        XCTAssertTrue(jsonString.contains("\"slotID\""))
        XCTAssertTrue(jsonString.contains("\"id\":\"bus-1\""))
        XCTAssertFalse(jsonString.contains("\"slotId\""))
        XCTAssertFalse(jsonString.contains("\"busId\""))
    }

    func testAndroidFullPresetStateFixtureRoundTrip() throws {
        let url = try XCTUnwrap(Bundle.module.url(forResource: "android_full_preset_state", withExtension: "json", subdirectory: "Fixtures"))
        let data = try Data(contentsOf: url)
        let decoded = try JSONDecoder().decode(PresetState.self, from: data)

        XCTAssertEqual(decoded.id, "android-v141-state-1")
        XCTAssertEqual(decoded.snapshot.modWheel, 84)
        XCTAssertEqual(decoded.snapshot.soloSlots, [0])

        let slot = try XCTUnwrap(decoded.snapshot.slots.first)
        XCTAssertEqual(slot.slotID, "slot-0")
        XCTAssertEqual(slot.mix.volume, 75.0)
        XCTAssertEqual(slot.transpose, 12)
        XCTAssertEqual(slot.engineType, .sampler)
        XCTAssertEqual(slot.arpeggiator?.continuous, true)
        XCTAssertEqual(slot.arpeggiator?.swing, 12.0)
        XCTAssertEqual(slot.chordTrigger?.assignments[48], [60, 64, 67])
        XCTAssertEqual(slot.midiTransposer?.enabled, true)

        XCTAssertEqual(slot.tone.channelEQ.highPassSlope, .db24)
        XCTAssertEqual(slot.tone.channelEQ.highPass.gainDb, 0.0)
        XCTAssertEqual(slot.tone.velocity.calibration.completed, true)
        XCTAssertEqual(slot.tone.velocity.calibration.soft, 18)
        XCTAssertEqual(slot.tone.bigReverb.size, 62.0)
        XCTAssertEqual(slot.tone.bitCrusher.clipMode, .fold)

        let bus = try XCTUnwrap(decoded.snapshot.buses.first)
        XCTAssertEqual(bus.id, "bus-0")
        XCTAssertEqual(bus.mix.volume, 95.0)
        XCTAssertEqual(bus.midi?.transpose, -12)
        XCTAssertEqual(bus.midi?.midiTransposer?.enabled, false)

        let reencoded = try JSONEncoder().encode(decoded)
        let roundTripped = try JSONDecoder().decode(PresetState.self, from: reencoded)
        XCTAssertEqual(roundTripped, decoded)
    }

    func testPartialAndNullFieldsDecodeExactSmaliDefaults() throws {
        let url = try XCTUnwrap(Bundle.module.url(forResource: "partial_tone_preset_state", withExtension: "json", subdirectory: "Fixtures"))
        let data = try Data(contentsOf: url)
        let decoded = try JSONDecoder().decode(PresetState.self, from: data)

        XCTAssertNil(decoded.snapshot.modWheel)
        let slot = try XCTUnwrap(decoded.snapshot.slots.first)
        XCTAssertNil(slot.arpeggiator)
        XCTAssertNil(slot.transpose)
        XCTAssertNil(slot.engineType)
        XCTAssertEqual(slot.mix, ChannelMix())
        XCTAssertEqual(slot.chordTrigger, ChordTriggerParams())
        XCTAssertEqual(slot.midiTransposer, MidiTransposerParams(enabled: true))

        // Verify Smali-backed ToneParams defaults when `{}` is decoded
        XCTAssertEqual(slot.tone.eq, EQParams(enabled: true, low: 50.0, mid: 50.0, high: 50.0, cutOff: 100.0, highPass: 0.0))
        XCTAssertNil(slot.tone.velocity.profile)
        XCTAssertNil(slot.tone.velocity.customCurvePoints)
        XCTAssertEqual(slot.tone.velocity.floor, VelocityPoint(input: 42, output: 42))
        XCTAssertEqual(slot.tone.velocity.shoulder, VelocityPoint(input: 85, output: 85))
        XCTAssertEqual(slot.tone.channelEQ.parametricBands.count, 4)
        XCTAssertEqual(slot.tone.channelEQ.highPass.frequency, 30.0)
        XCTAssertEqual(slot.tone.compressor.threshold, 55.0)
        XCTAssertEqual(slot.tone.vintageCompress.autoGain, true)
        XCTAssertEqual(slot.tone.bitCrusher.drive, 3.0)
        XCTAssertEqual(slot.tone.bitCrusher.resolution, 8)
        XCTAssertEqual(slot.tone.pitchShifter.latencyComp, false)
        XCTAssertEqual(slot.tone.chorus.rate, 22.0)
        XCTAssertEqual(slot.tone.tremolo.depth, 55.0)
        XCTAssertEqual(slot.tone.pulse.waveform, .sawDown)
        XCTAssertEqual(slot.tone.pulse.filterSlope, 12)
        XCTAssertEqual(slot.tone.echoDelay.dry, 80.0)
        XCTAssertEqual(slot.tone.reverb, ReverbParams(enabled: true, loCut: 37.5, size: 55.0, reflectivity: 20.0, dry: 90.0, wet: 24.0))
        XCTAssertEqual(slot.tone.bigReverb.shimmerAmount, 38.0)
        XCTAssertEqual(slot.tone.shimmerVerb.shimmer, 15.0)
        XCTAssertEqual(slot.tone.ambientVerb.style, .Cathedral)
    }

    func testVelocityPointRequiresBothInputAndOutput() throws {
        let incomplete = Data("{\"input\": 10}".utf8)
        XCTAssertThrowsError(try JSONDecoder().decode(VelocityPoint.self, from: incomplete))
        let missingInput = Data("{\"output\": 10}".utf8)
        XCTAssertThrowsError(try JSONDecoder().decode(VelocityPoint.self, from: missingInput))
    }

    func testExplicitNullsAndOmittedOptionalEncodingMatchesKotlinx() throws {
        let slot = PresetStateSlotSnapshot(slotID: "slot-0")
        let bus = PresetStateBusSnapshot(id: "bus-0", midi: nil)
        let snapshot = PresetStateSnapshot(soloSlots: [], slots: [slot], buses: [bus], modWheel: nil)
        let state = PresetState(id: "s-null", name: "Nulls", snapshot: snapshot)

        let stateData = try JSONEncoder().encode(state)
        let stateObj = try XCTUnwrap(try JSONSerialization.jsonObject(with: stateData) as? [String: Any])
        let snapObj = try XCTUnwrap(stateObj["snapshot"] as? [String: Any])
        XCTAssertTrue(snapObj["modWheel"] is NSNull)

        let slotObj = try XCTUnwrap((snapObj["slots"] as? [[String: Any]])?.first)
        XCTAssertTrue(slotObj["arpeggiator"] is NSNull)
        XCTAssertTrue(slotObj["chordTrigger"] is NSNull)
        XCTAssertTrue(slotObj["midiTransposer"] is NSNull)
        XCTAssertTrue(slotObj["transpose"] is NSNull)
        XCTAssertNil(slotObj["engineType"])

        let toneObj = try XCTUnwrap(slotObj["tone"] as? [String: Any])
        let velObj = try XCTUnwrap(toneObj["velocity"] as? [String: Any])
        XCTAssertTrue(velObj["profile"] is NSNull)
        XCTAssertTrue(velObj["customCurvePoints"] is NSNull)
        let bigRevObj = try XCTUnwrap(toneObj["bigReverb"] as? [String: Any])
        XCTAssertTrue(bigRevObj["style"] is NSNull)

        let busObj = try XCTUnwrap((snapObj["buses"] as? [[String: Any]])?.first)
        XCTAssertNil(busObj["midi"])

        let busMidiData = try JSONEncoder().encode(PresetStateBusMidi())
        let busMidiObj = try XCTUnwrap(try JSONSerialization.jsonObject(with: busMidiData) as? [String: Any])
        XCTAssertTrue(busMidiObj["arpeggiator"] is NSNull)
        XCTAssertTrue(busMidiObj["chordTrigger"] is NSNull)
        XCTAssertTrue(busMidiObj["midiTransposer"] is NSNull)
        XCTAssertTrue(busMidiObj["transpose"] is NSNull)

        let optsData = try JSONEncoder().encode(PresetStateOptions())
        let optsObj = try XCTUnwrap(try JSONSerialization.jsonObject(with: optsData) as? [String: Any])
        XCTAssertTrue(optsObj["startingStateID"] is NSNull)
    }
}
