import XCTest
@testable import InPraiseDomain

private final class ManualBeatToken: ArpClockCancellation {
    var cancelled = false
    func cancel() { cancelled = true }
}

private final class ManualBeatScheduler: ArpBeatScheduling {
    struct ScheduledItem {
        let context: ArpCallbackContext
        let afterBeats: Double
        let bpm: Double
        let token: ManualBeatToken
        let handler: (ArpCallbackContext) -> Void
    }

    var items: [ScheduledItem] = []

    func schedule(
        context: ArpCallbackContext,
        afterBeats: Double,
        bpm: Double,
        handler: @escaping (ArpCallbackContext) -> Void
    ) -> ArpClockCancellation {
        let token = ManualBeatToken()
        items.append(ScheduledItem(context: context, afterBeats: afterBeats, bpm: bpm, token: token, handler: handler))
        return token
    }

    func fireLast() {
        guard let last = items.last else { return }
        last.handler(last.context)
    }
}

final class FeatureBRuntimeTests: XCTestCase {
    func testContinuousRestartLatchDisableAndMidiEventOrdering() {
        let sched = ManualBeatScheduler()
        let midi = RecordingMidiEventOutput()
        let params = ArpeggiatorParams(enabled: true, direction: .up, velocitySteps: [100, 90, 80, 70], patternLength: 4, continuous: true)
        let ctrl = FeatureBRuntimeController(params: params, channel: 2, beatScheduler: sched, midiOutput: midi)

        ctrl.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        ctrl.noteOn(key: ArpInputKey(note: 64), velocity: 100)
        sched.fireLast()
        XCTAssertEqual(midi.events, [.noteOn(channel: 2, note: 60, velocity: 100)])

        // Next step emits noteOff(60) BEFORE noteOn(64)
        sched.fireLast()
        XCTAssertEqual(midi.events, [
            .noteOn(channel: 2, note: 60, velocity: 100),
            .noteOff(channel: 2, note: 60),
            .noteOn(channel: 2, note: 64, velocity: 90)
        ])

        // Empty gap in Continuous mode releases pulse and advances phase
        ctrl.noteOff(key: ArpInputKey(note: 60))
        ctrl.noteOff(key: ArpInputKey(note: 64))
        XCTAssertEqual(midi.events.last, .noteOff(channel: 2, note: 64))
        sched.fireLast()
        XCTAssertEqual(ctrl.engine.runtime.pulseIndex, 3)

        // Explicit disable cancels clock
        ctrl.setEnabled(false)
        XCTAssertEqual(ctrl.engine.runtime.runStage, -1)
        XCTAssertNil(ctrl.engine.runtime.clock)
    }

    func testStaleRuntimeClockGridEpochAndSchedulerSessionRejections() {
        let sched1 = ManualBeatScheduler()
        let midi = RecordingMidiEventOutput()
        let ctrl = FeatureBRuntimeController(
            params: ArpeggiatorParams(enabled: true, continuous: true),
            gridState: ArpGridState(arpBus: "bus-1", gridEpoch: 1, bpm: 120.0),
            runtimeID: 10,
            beatScheduler: sched1,
            midiOutput: midi
        )

        ctrl.noteOn(key: ArpInputKey(note: 60), velocity: 100)
        let initialCtx = sched1.items[0].context

        // 1. Old clockID rejection
        let oldClockCtx = ArpCallbackContext(
            runtimeID: initialCtx.runtimeID,
            clockID: initialCtx.clockID &+ 99,
            gridEpoch: initialCtx.gridEpoch,
            schedulerSessionID: initialCtx.schedulerSessionID,
            targetBeat: initialCtx.targetBeat
        )
        XCTAssertFalse(ctrl.receiveScheduledCallback(oldClockCtx))
        XCTAssertTrue(midi.events.isEmpty)

        // 2. Old gridEpoch rejection
        ctrl.updateGrid(ArpGridState(arpBus: "bus-1", gridEpoch: 2, bpm: 120.0))
        XCTAssertFalse(ctrl.receiveScheduledCallback(initialCtx))
        XCTAssertTrue(midi.events.isEmpty)

        // 3. Cancelled scheduler session rejection
        let sched2 = ManualBeatScheduler()
        ctrl.replaceScheduler(sched2)
        let staleSessionCtx = ArpCallbackContext(
            runtimeID: ctrl.runtimeID,
            clockID: ctrl.engine.runtime.clockID,
            gridEpoch: ctrl.gridState.gridEpoch,
            schedulerSessionID: initialCtx.schedulerSessionID,
            targetBeat: 0.25
        )
        XCTAssertFalse(ctrl.receiveScheduledCallback(staleSessionCtx))

        // 4. Old runtimeID rejection
        let validBeforeReplace = sched2.items.last!.context
        ctrl.replaceRuntime(newRuntimeID: 20)
        XCTAssertFalse(ctrl.receiveScheduledCallback(validBeforeReplace))
        XCTAssertEqual(ctrl.staleCallbackRejectionCount, 4)
    }

    func testStressRapidNoteChangesCancellationAndSchedulerReplacement() {
        var sched = ManualBeatScheduler()
        let midi = RecordingMidiEventOutput()
        let ctrl = FeatureBRuntimeController(
            params: ArpeggiatorParams(enabled: true, direction: .upDown, latch: true, continuous: true),
            beatScheduler: sched,
            midiOutput: midi
        )

        for i in 0..<120 {
            let note = 48 + (i % 12)
            ctrl.noteOn(key: ArpInputKey(note: note), velocity: 100)
            if i % 3 == 0 {
                sched.fireLast()
            }
            if i % 5 == 0 {
                ctrl.noteOff(key: ArpInputKey(note: note))
            }
            if i % 10 == 0 {
                let stale = sched.items.first!.context
                ctrl.updateGrid(ArpGridState(arpBus: "bus-1", gridEpoch: i + 1, bpm: 120.0))
                XCTAssertFalse(ctrl.receiveScheduledCallback(stale))
            }
            if i % 15 == 0 {
                let oldCtx = sched.items.last?.context
                sched = ManualBeatScheduler()
                ctrl.replaceScheduler(sched)
                if let oldCtx {
                    XCTAssertFalse(ctrl.receiveScheduledCallback(oldCtx))
                }
            }
        }

        ctrl.panic()
        XCTAssertEqual(midi.events.last, .allNotesOff(channel: 0))
        XCTAssertTrue(ctrl.engine.runtime.pulseNotes.isEmpty)
        XCTAssertNil(ctrl.engine.runtime.clock)
    }

    func testDispatchArpBeatSchedulerMeasuresJitterWithoutAssumingSampleAccuracy() {
        let scheduler = DispatchArpBeatScheduler()
        let tracker = ArpJitterTracker()
        let exp = expectation(description: "5 timer ticks")
        exp.expectedFulfillmentCount = 5

        let bpm = 120.0
        let beats = 0.05 // 25 ms at 120 BPM
        let expectedDelay = beats * (60.0 / bpm)
        var tokens: [ArpClockCancellation] = []

        for i in 0..<5 {
            let start = ProcessInfo.processInfo.systemUptime
            let ctx = ArpCallbackContext(runtimeID: 1, clockID: UInt64(i + 1), gridEpoch: 0, schedulerSessionID: 1, targetBeat: Double(i + 1) * beats)
            let tok = scheduler.schedule(context: ctx, afterBeats: beats, bpm: bpm) { _ in
                let elapsed = ProcessInfo.processInfo.systemUptime - start
                tracker.record(expectedDelaySec: expectedDelay, actualElapsedSec: elapsed)
                exp.fulfill()
            }
            tokens.append(tok)
        }

        wait(for: [exp], timeout: 5.0)
        _ = tokens
        let stats = tracker.summary()
        XCTAssertEqual(stats.sampleCount, 5)
        XCTAssertGreaterThanOrEqual(stats.minAbsJitterMs, 0.0)
        XCTAssertGreaterThanOrEqual(stats.maxAbsJitterMs, stats.minAbsJitterMs)
    }
}
