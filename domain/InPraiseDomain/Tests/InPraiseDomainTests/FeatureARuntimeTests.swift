import XCTest
@testable import InPraiseDomain

private final class ManualFadeClock: FadeClock {
    var currentProgress: Double = 0.0
    let msPerProgress: Double

    init(msPerProgress: Double = 400.0) {
        self.msPerProgress = msPerProgress
    }

    func progress() -> Double { currentProgress }
    func millisPerProgress() -> Double { msPerProgress }
}

private final class ManualTransitionToken: ArpClockCancellation {
    var cancelled = false
    func cancel() { cancelled = true }
}

private final class ManualTransitionScheduler: TransitionScheduling {
    struct Frame {
        let delay: TimeInterval
        let token: ManualTransitionToken
        let handler: () -> Void
    }
    var frames: [Frame] = []

    func scheduleAfter(delay: TimeInterval, handler: @escaping () -> Void) -> ArpClockCancellation {
        let token = ManualTransitionToken()
        frames.append(Frame(delay: delay, token: token, handler: handler))
        return token
    }
}

private final class MockBeatTransport: BeatTransportProviding {
    var currentBeat: Double
    var beatsPerBar: Double
    var bpm: Double

    init(currentBeat: Double = 0.0, beatsPerBar: Double = 4.0, bpm: Double = 120.0) {
        self.currentBeat = currentBeat
        self.beatsPerBar = beatsPerBar
        self.bpm = bpm
    }
}

final class FeatureARuntimeTests: XCTestCase {
    func testSaveAndRestoreSceneModWheelAcrossSessionReconstruction() throws {
        let suiteName = "com.inpraise.tests.\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: suiteName))
        defer { defaults.removePersistentDomain(forName: suiteName) }

        let store = UserDefaultsPresetStateStore(userDefaults: defaults, key: "test.session")
        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 10))
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 100))

        let session1 = PresetStateSession(states: [sA, sB], activeId: "A", autoSave: false)
        session1.apply(state: sA)
        let coord1 = try FeatureARuntimeCoordinator(session: session1, store: store)
        try coord1.handleModWheelInput(66, channel: 0)
        try coord1.selectScene(id: "B", animated: false)
        try coord1.handleModWheelInput(111, channel: 0)

        // Reconstruct fresh session & coordinator from persisted UserDefaults
        let store2 = UserDefaultsPresetStateStore(userDefaults: defaults, key: "test.session")
        let coord2 = try FeatureARuntimeCoordinator(session: PresetStateSession(), store: store2)
        XCTAssertEqual(coord2.session.activeId, "B")
        XCTAssertEqual(coord2.session.currentModWheel, 111)
        XCTAssertEqual(coord2.session.states.first(where: { $0.id == "A" })?.snapshot.modWheel, 66)
        XCTAssertEqual(coord2.session.states.first(where: { $0.id == "B" })?.snapshot.modWheel, 111)
    }

    func testAutoSaveOnOffSceneAToBToAAndLegacyNull() throws {
        let sA = PresetState(id: "A", name: "A", snapshot: PresetStateSnapshot(modWheel: 25))
        let sB = PresetState(id: "B", name: "B", snapshot: PresetStateSnapshot(modWheel: 90))
        let sLegacy = PresetState(id: "L", name: "Legacy", snapshot: PresetStateSnapshot(modWheel: nil))
        let midi = RecordingMidiEventOutput()
        let session = PresetStateSession(states: [sA, sB, sLegacy], activeId: "A", autoSave: false)
        session.apply(state: sA)

        let coord = try FeatureARuntimeCoordinator(session: session, midiOutput: midi)
        try coord.handleModWheelInput(33, channel: 1)
        XCTAssertEqual(coord.session.overwriteCount, 0) // autoSave off, but active modWheel saved
        XCTAssertEqual(coord.session.states[0].snapshot.modWheel, 33)

        let notifBeforeRecall = coord.session.modWheelNotificationCount
        try coord.selectScene(id: "B", animated: false, channel: 1)
        XCTAssertEqual(coord.session.currentModWheel, 90)
        XCTAssertEqual(coord.session.modWheelNotificationCount, notifBeforeRecall)

        try coord.selectScene(id: "A", animated: false, channel: 1)
        XCTAssertEqual(coord.session.currentModWheel, 33)

        // Legacy nil recalls 0
        try coord.selectScene(id: "L", animated: false, channel: 1)
        XCTAssertEqual(coord.session.currentModWheel, 0)
        XCTAssertEqual(midi.events.last, .modWheel(channel: 1, value: 0))

        // AutoSave on overwrites dirty active state on scene switch
        coord.session.autoSave = true
        coord.session.markActiveStateDirty()
        try coord.selectScene(id: "B", animated: false, channel: 1)
        XCTAssertEqual(coord.session.overwriteCount, 1)
    }

    func testKeepCurrentModWheelSkipsSaveAndRecallOverwrite() throws {
        let sA = PresetState(id: "A", name: "A", snapshot: PresetStateSnapshot(modWheel: 12))
        let sB = PresetState(id: "B", name: "B", snapshot: PresetStateSnapshot(modWheel: 120))
        let midi = RecordingMidiEventOutput()
        let session = PresetStateSession(states: [sA, sB], activeId: "A", keepCurrentModWheel: true)
        session.apply(state: sA)

        let coord = try FeatureARuntimeCoordinator(session: session, midiOutput: midi)
        try coord.handleModWheelInput(77)
        XCTAssertEqual(coord.session.states[0].snapshot.modWheel, 12)
        try coord.selectScene(id: "B", animated: false)
        XCTAssertEqual(coord.session.currentModWheel, 77)
        XCTAssertEqual(coord.session.activeId, "B")
    }

    func testTransitionCompletionAndCancellationBeforeAndAfterFrames() throws {
        let sA = PresetState(id: "A", name: "A", snapshot: PresetStateSnapshot(modWheel: 0))
        let sB = PresetState(id: "B", name: "B", snapshot: PresetStateSnapshot(modWheel: 100))
        let midi = RecordingMidiEventOutput()
        let scheduler = ManualTransitionScheduler()
        let clock = ManualFadeClock(msPerProgress: 400.0)
        let session = PresetStateSession(states: [sA, sB], activeId: "A", transitionDurationSec: 0.4, transitionCurve: .linear)
        session.apply(state: sA)

        let coord = try FeatureARuntimeCoordinator(
            session: session,
            midiOutput: midi,
            transitionScheduler: scheduler,
            secondsClockFactory: { _ in clock }
        )

        // 1. Normal transition completion + duplicate completion callback rejection
        try coord.selectScene(id: "B", animated: true)
        XCTAssertTrue(coord.session.transitioning)
        clock.currentProgress = 0.5
        scheduler.frames[0].handler()
        XCTAssertEqual(coord.session.currentModWheel, 50)
        XCTAssertTrue(coord.session.transitioning)

        clock.currentProgress = 1.0
        let completionFrame = scheduler.frames[1]
        completionFrame.handler()
        XCTAssertFalse(coord.session.transitioning)
        XCTAssertEqual(coord.session.activeId, "B")
        XCTAssertEqual(coord.session.currentModWheel, 100)

        let eventsAtCompletion = midi.events.count
        completionFrame.handler() // duplicate completion delivery must be ignored
        XCTAssertEqual(midi.events.count, eventsAtCompletion)
        XCTAssertEqual(coord.session.currentModWheel, 100)

        // 2. Cancellation before the next frame
        try coord.selectScene(id: "A", animated: false)
        clock.currentProgress = 0.0
        try coord.selectScene(id: "B", animated: true)
        let pendingFirstFrame = scheduler.frames.last!
        coord.cancelTransition()
        XCTAssertTrue(pendingFirstFrame.token.cancelled)
        XCTAssertFalse(coord.session.transitioning)
        clock.currentProgress = 1.0
        pendingFirstFrame.handler()
        XCTAssertEqual(coord.session.activeId, "A")
        XCTAssertEqual(coord.session.currentModWheel, 0)

        // 3. Cancellation after one or more frames
        clock.currentProgress = 0.0
        try coord.selectScene(id: "B", animated: true)
        clock.currentProgress = 0.5
        scheduler.frames.last!.handler()
        XCTAssertEqual(coord.session.currentModWheel, 50)
        let frameBeforeCancel = scheduler.frames.last!
        coord.cancelTransition()
        XCTAssertTrue(frameBeforeCancel.token.cancelled)
        XCTAssertFalse(coord.session.transitioning)
        clock.currentProgress = 1.0
        frameBeforeCancel.handler()
        XCTAssertEqual(coord.session.activeId, "A")
        XCTAssertEqual(coord.session.currentModWheel, 50)
    }

    func testTransitionReplacementStaleDeliveryAndRapidReplacement() throws {
        let sA = PresetState(id: "A", name: "A", snapshot: PresetStateSnapshot(modWheel: 0))
        let sB = PresetState(id: "B", name: "B", snapshot: PresetStateSnapshot(modWheel: 100))
        let sC = PresetState(id: "C", name: "C", snapshot: PresetStateSnapshot(modWheel: 50))
        let midi = RecordingMidiEventOutput()
        let scheduler = ManualTransitionScheduler()
        let clock = ManualFadeClock(msPerProgress: 400.0)
        let session = PresetStateSession(states: [sA, sB, sC], activeId: "A", transitionDurationSec: 0.4, transitionCurve: .linear)
        session.apply(state: sA)

        let coord = try FeatureARuntimeCoordinator(
            session: session,
            midiOutput: midi,
            transitionScheduler: scheduler,
            secondsClockFactory: { _ in clock }
        )

        // 4 & 5. Replace active A(0) -> B(100) at 0.4 (wheel=40) with C(50), then fire stale B callback
        try coord.selectScene(id: "B", animated: true)
        clock.currentProgress = 0.4
        scheduler.frames.last!.handler()
        XCTAssertEqual(coord.session.currentModWheel, 40)
        let staleBFrame = scheduler.frames.last!

        clock.currentProgress = 0.0
        try coord.selectScene(id: "C", animated: true)
        XCTAssertTrue(staleBFrame.token.cancelled)

        // Deliver stale B callback at progress=1.0 after replacement
        clock.currentProgress = 1.0
        staleBFrame.handler()
        XCTAssertEqual(coord.session.activeId, "A")
        XCTAssertEqual(coord.session.currentModWheel, 40)

        // Complete C transition
        scheduler.frames.last!.handler()
        XCTAssertFalse(coord.session.transitioning)
        XCTAssertEqual(coord.session.activeId, "C")
        XCTAssertEqual(coord.session.currentModWheel, 50)

        // 7. Rapid successive transition replacement with out-of-order stale frame delivery
        var staleFrames: [ManualTransitionScheduler.Frame] = []
        let targets = ["A", "B", "C", "A", "B", "C", "A", "B"]
        for (idx, targetId) in targets.enumerated() {
            clock.currentProgress = 0.0
            try coord.selectScene(id: targetId, animated: true)
            if idx < targets.count - 1 {
                staleFrames.append(scheduler.frames.last!)
            }
        }
        clock.currentProgress = 1.0
        for stale in staleFrames {
            XCTAssertTrue(stale.token.cancelled)
            stale.handler()
        }
        XCTAssertTrue(coord.session.transitioning)
        scheduler.frames.last!.handler()
        XCTAssertFalse(coord.session.transitioning)
        XCTAssertEqual(coord.session.activeId, "B")
        XCTAssertEqual(coord.session.currentModWheel, 100)
    }

    func testBarsTimingAndAllSixCurvesInRuntimeCoordinator() throws {
        let transport = MockBeatTransport(currentBeat: 1.0, beatsPerBar: 4.0, bpm: 120.0)
        let timing = PresetStateBarTiming(enabled: true, bars: 1, startOnBar: true)
        let barsClock = BarsFadeClock(transport: transport, timing: timing)
        // startOnBar aligns beat 1.0 -> beat 4.0
        XCTAssertEqual(barsClock.progress(), 0.0, accuracy: 1e-9)
        transport.currentBeat = 6.0
        XCTAssertEqual(barsClock.progress(), 0.5, accuracy: 1e-9)
        transport.currentBeat = 8.0
        XCTAssertEqual(barsClock.progress(), 1.0, accuracy: 1e-9)

        for curve in PresetStateTransitionCurve.allCases {
            let sA = PresetState(id: "A", name: "A", snapshot: PresetStateSnapshot(modWheel: 0))
            let sB = PresetState(id: "B", name: "B", snapshot: PresetStateSnapshot(modWheel: 100))
            let t = MockBeatTransport(currentBeat: 0.0, beatsPerBar: 4.0, bpm: 120.0)
            let sched = ManualTransitionScheduler()
            let session = PresetStateSession(
                states: [sA, sB],
                activeId: "A",
                barTiming: PresetStateBarTiming(enabled: true, bars: 1, startOnBar: false),
                transitionCurve: curve
            )
            session.apply(state: sA)
            let coord = try FeatureARuntimeCoordinator(session: session, transitionScheduler: sched, beatTransport: t)
            try coord.selectScene(id: "B", animated: true)
            t.currentBeat = 2.0 // 0.5 progress
            sched.frames.last!.handler()
            let expectedMid = ModWheelUtilities.clamp(Int((100.0 * curve.value(at: 0.5)).rounded()))
            XCTAssertEqual(coord.session.currentModWheel, expectedMid)
            t.currentBeat = 4.0
            sched.frames.last!.handler()
            XCTAssertEqual(coord.session.currentModWheel, 100)
            XCTAssertFalse(coord.session.transitioning)
        }
    }
}
