import XCTest
@testable import InPraiseDomain

private final class MockArpToken: ArpClockCancellation {
    var cancelled = false
    func cancel() { cancelled = true }
}

private final class MockArpRandomGenerator: ArpRandomGenerating {
    var queue: [Int]
    init(_ values: [Int]) {
        self.queue = values
    }
    func nextInt(upperBound: Int) -> Int {
        guard !queue.isEmpty else { return 0 }
        let next = queue.removeFirst()
        return upperBound > 0 ? (next % upperBound) : 0
    }
}

private final class MockArpScheduler: ArpScheduling {
    struct ScheduledItem {
        let afterBeats: Double
        let clockID: UInt64
        let token: MockArpToken
        let handler: () -> Void
    }

    var items: [ScheduledItem] = []

    func scheduleStep(afterBeats: Double, clockID: UInt64, handler: @escaping () -> Void) -> ArpClockCancellation {
        let token = MockArpToken()
        items.append(ScheduledItem(afterBeats: afterBeats, clockID: clockID, token: token, handler: handler))
        return token
    }
}

final class FeatureBDomainTests: XCTestCase {
    func testLegacyArpJsonWithoutContinuousDecodesAsFalseAndClampsPatternLength() throws {
        let url = try XCTUnwrap(Bundle.module.url(forResource: "legacy_arpeggiator_params", withExtension: "json", subdirectory: "Fixtures"))
        let data = try Data(contentsOf: url)
        let params = try JSONDecoder().decode(ArpeggiatorParams.self, from: data)
        XCTAssertFalse(params.continuous)
        XCTAssertEqual(params.direction, .up)
        XCTAssertEqual(params.rate, .sixteenth)
        XCTAssertEqual(params.patternLength, 8)
        XCTAssertEqual(ArpeggiatorParams.clampPatternLength(0), 1)
        XCTAssertEqual(ArpeggiatorParams.clampPatternLength(99), 16)

        let fbUrl = try XCTUnwrap(Bundle.module.url(forResource: "feature_b_arpeggiator_params", withExtension: "json", subdirectory: "Fixtures"))
        let fbData = try Data(contentsOf: fbUrl)
        let fbParams = try JSONDecoder().decode(ArpeggiatorParams.self, from: fbData)
        XCTAssertTrue(fbParams.continuous)
        XCTAssertEqual(fbParams.direction, .asPlayed)
        XCTAssertEqual(fbParams.rate.beats, 1.0 / 3.0, accuracy: 1e-9)
        let reencoded = try JSONEncoder().encode(fbParams)
        let roundTripped = try JSONDecoder().decode(ArpeggiatorParams.self, from: reencoded)
        XCTAssertEqual(roundTripped, fbParams)
    }

    func testRestartModeResetsCountersOnNoteChangesAndStop() {
        let scheduler = MockArpScheduler()
        let params = ArpeggiatorParams(enabled: true, direction: .up, patternLength: 8, continuous: false)
        let arp = ArpeggiatorStateMachine(params: params, scheduler: scheduler)

        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 100)
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 1)
        XCTAssertEqual(arp.runtime.pulseIndex, 1)

        // Adding a note in Restart mode resets counters to 0.
        arp.noteOn(key: ArpInputKey(note: 67), velocity: 100)
        XCTAssertEqual(arp.runtime.sequenceIndex, 0)
        XCTAssertEqual(arp.runtime.pulseIndex, 0)

        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 1)
        arp.noteOff(key: ArpInputKey(note: 67))
        XCTAssertEqual(arp.runtime.sequenceIndex, 0)
        XCTAssertEqual(arp.runtime.pulseIndex, 0)
    }

    func testContinuousModePreservesCountersOnNoteChangesAndAdvancesAcrossEmptyGaps() {
        let scheduler = MockArpScheduler()
        let params = ArpeggiatorParams(enabled: true, direction: .up, patternLength: 4, continuous: true)
        let arp = ArpeggiatorStateMachine(params: params, scheduler: scheduler)

        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 100)
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 1)
        XCTAssertEqual(arp.runtime.pulseIndex, 1)

        // Adding note in Continuous mode with active clock preserves counters.
        arp.noteOn(key: ArpInputKey(note: 67), velocity: 100)
        XCTAssertEqual(arp.runtime.sequenceIndex, 1)
        XCTAssertEqual(arp.runtime.pulseIndex, 1)

        // Release all notes: clock stays alive, pulseNotes released, counters preserved.
        arp.noteOff(key: ArpInputKey(note: 60))
        arp.noteOff(key: ArpInputKey(note: 64))
        arp.noteOff(key: ArpInputKey(note: 67))
        XCTAssertNotNil(arp.runtime.clock)
        XCTAssertTrue(arp.runtime.pulseNotes.isEmpty)
        XCTAssertEqual(arp.runtime.sequenceIndex, 1)
        XCTAssertEqual(arp.runtime.pulseIndex, 1)

        // Empty-note clock ticks advance sequenceIndex and wrap pulseIndex modulo patternLength.
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 2)
        XCTAssertEqual(arp.runtime.pulseIndex, 2)
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 3)
        XCTAssertEqual(arp.runtime.pulseIndex, 3)
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 4)
        XCTAssertEqual(arp.runtime.pulseIndex, 0)
    }

    func testExplicitDisableCancelsClockAndReleasesActiveNotes() {
        let scheduler = MockArpScheduler()
        let params = ArpeggiatorParams(enabled: true, direction: .up, continuous: true)
        let arp = ArpeggiatorStateMachine(params: params, scheduler: scheduler)

        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.pulseNotes, [60])
        let token = scheduler.items.last?.token

        arp.setEnabled(false)
        XCTAssertEqual(arp.runtime.runStage, -1)
        XCTAssertNil(arp.runtime.clock)
        XCTAssertTrue(token?.cancelled ?? false)
        XCTAssertTrue(arp.runtime.pulseNotes.isEmpty)
        XCTAssertEqual(arp.emittedEvents.last, .noteOff(note: 60))
    }

    func testClockGenerationGuardRejectsStaleCallbacks() {
        let scheduler = MockArpScheduler()
        let arp = ArpeggiatorStateMachine(params: ArpeggiatorParams(enabled: true, continuous: true), scheduler: scheduler)
        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        let staleClockID = scheduler.items[0].clockID

        arp.cancelClock()
        XCTAssertFalse(arp.handleScheduledTick(expectedClockID: staleClockID))
        XCTAssertEqual(arp.runtime.sequenceIndex, 0)
    }

    func testAsPlayedPreservesInsertionOrder() {
        let arp = ArpeggiatorStateMachine(params: ArpeggiatorParams(enabled: true, direction: .asPlayed))
        arp.noteOn(key: ArpInputKey(note: 67), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 100)

        let seq = arp.sequence().map(\.note)
        XCTAssertEqual(seq, [67, 60, 64])
    }

    func testRandomDirectionUsesRandomStepWithoutAdvancingSequenceIndex() {
        let rng = MockArpRandomGenerator([2, 0, 1])
        let params = ArpeggiatorParams(enabled: true, direction: .random, velocitySteps: [100, 100, 100], patternLength: 3)
        let arp = ArpeggiatorStateMachine(params: params, randomGenerator: rng)
        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 67), velocity: 100)

        XCTAssertTrue(arp.playStep())
        XCTAssertTrue(arp.playStep())
        XCTAssertTrue(arp.playStep())
        XCTAssertEqual(arp.runtime.sequenceIndex, 0)

        let noteOns = arp.emittedEvents.compactMap { event -> Int? in
            if case let .noteOn(note, _) = event { return note }
            return nil
        }
        XCTAssertEqual(noteOns, [67, 60, 64])
    }

    func testBusSyncedRandomStepIsDeterministicAcrossInstances() {
        let params = ArpeggiatorParams(enabled: true, direction: .random)
        let arp1 = ArpeggiatorStateMachine(params: params)
        let arp2 = ArpeggiatorStateMachine(params: params)
        arp1.setGridContext(arpBus: "bus-A", gridEpoch: 2, currentBeat: 1.5)
        arp2.setGridContext(arpBus: "bus-A", gridEpoch: 2, currentBeat: 1.5)

        let pick1 = arp1.randomStep(stepBeat: 1.5, upperBound: 12)
        let pick2 = arp2.randomStep(stepBeat: 1.5, upperBound: 12)
        XCTAssertEqual(pick1, pick2)
        XCTAssertTrue((0..<12).contains(pick1))

        let pow2A = arp1.randomStep(stepBeat: 2.0, upperBound: 8)
        let pow2B = arp2.randomStep(stepBeat: 2.0, upperBound: 8)
        XCTAssertEqual(pow2A, pow2B)
        XCTAssertTrue((0..<8).contains(pow2A))
    }

    func testAllDirectionsOctavesAndVariations() {
        let base = ArpeggiatorParams(enabled: true, direction: .up, octaves: 2, variation: 1)
        let arp = ArpeggiatorStateMachine(params: base)
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 100)
        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)

        XCTAssertEqual(arp.sequence().map(\.note), [60, 64, 72, 76])

        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .down, octaves: 1, variation: 1))
        XCTAssertEqual(arp.sequence().map(\.note), [64, 60])

        arp.noteOn(key: ArpInputKey(note: 67), velocity: 100)
        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .upDown, octaves: 1, variation: 1))
        XCTAssertEqual(arp.sequence().map(\.note), [60, 64, 67, 64])

        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .outsideIn, octaves: 1, variation: 1))
        XCTAssertEqual(arp.sequence().map(\.note), [60, 67, 64])

        // Variation 2: rotate left by 1; Variation 3: pairwise swap; Variation 4: reversed.
        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .up, octaves: 1, variation: 2))
        XCTAssertEqual(arp.sequence().map(\.note), [64, 67, 60])

        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .up, octaves: 1, variation: 3))
        XCTAssertEqual(arp.sequence().map(\.note), [64, 60, 67])

        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .up, octaves: 1, variation: 4))
        XCTAssertEqual(arp.sequence().map(\.note), [67, 64, 60])
    }

    func testVelocityStepsZeroIsRestAndPositiveIsDirectMidiVelocity() {
        let params = ArpeggiatorParams(enabled: true, direction: .up, velocitySteps: [110, 0, 65], patternLength: 3)
        let arp = ArpeggiatorStateMachine(params: params)
        arp.noteOn(key: ArpInputKey(note: 60), velocity: 40)
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 40)
        arp.noteOn(key: ArpInputKey(note: 67), velocity: 40)

        XCTAssertTrue(arp.playStep())
        XCTAssertTrue(arp.playStep()) // rest step (0)
        XCTAssertTrue(arp.playStep())

        let noteOns = arp.emittedEvents.compactMap { event -> (Int, Int)? in
            if case let .noteOn(note, vel) = event { return (note, vel) }
            return nil
        }
        XCTAssertEqual(noteOns.count, 2)
        XCTAssertEqual(noteOns[0].0, 60)
        XCTAssertEqual(noteOns[0].1, 110)
        XCTAssertEqual(noteOns[1].0, 67)
        XCTAssertEqual(noteOns[1].1, 65)
    }

    func testLatchDeferredReleaseChordReplacementAndParamUpdatePurge() {
        let scheduler = MockArpScheduler()
        let params = ArpeggiatorParams(enabled: true, direction: .up, latch: true, continuous: false)
        let arp = ArpeggiatorStateMachine(params: params, scheduler: scheduler)

        arp.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        arp.noteOff(key: ArpInputKey(note: 60))
        XCTAssertEqual(arp.runtime.arpInputs.count, 1)
        XCTAssertTrue(arp.runtime.arpInputs[ArpInputKey(note: 60)]?.deferredRelease ?? false)

        // New note while all held notes are deferred replaces chord.
        arp.noteOn(key: ArpInputKey(note: 64), velocity: 100)
        XCTAssertEqual(arp.sequence().map(\.note), [64])

        arp.noteOff(key: ArpInputKey(note: 64))
        // Disabling latch via updateParams purges deferredRelease entries and stops clock.
        arp.updateParams(ArpeggiatorParams(enabled: true, direction: .up, latch: false, continuous: false))
        XCTAssertTrue(arp.runtime.arpInputs.isEmpty)
        XCTAssertNil(arp.runtime.clock)
    }

    func testDuplicatePitchDeduplicationAcrossSources() {
        let arp = ArpeggiatorStateMachine(params: ArpeggiatorParams(enabled: true, direction: .asPlayed))
        arp.noteOn(key: ArpInputKey(sourceId: 0, note: 60), velocity: 100)
        arp.noteOn(key: ArpInputKey(sourceId: 1, note: 60), velocity: 90)
        arp.noteOn(key: ArpInputKey(sourceId: 0, note: 64), velocity: 100)

        XCTAssertEqual(arp.sequence().map(\.note), [60, 64])
    }
}
