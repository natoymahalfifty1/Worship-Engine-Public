import Foundation

public struct ArpGridState: Equatable, Sendable {
    public var arpBus: String?
    public var gridEpoch: Int
    public var bpm: Double

    public init(arpBus: String? = nil, gridEpoch: Int = 0, bpm: Double = 120.0) {
        self.arpBus = arpBus
        self.gridEpoch = gridEpoch
        self.bpm = max(bpm, 20.0)
    }
}

public struct ArpCallbackContext: Equatable, Sendable {
    public let runtimeID: UInt64
    public let clockID: UInt64
    public let gridEpoch: Int
    public let schedulerSessionID: UInt64
    public let targetBeat: Double

    public init(
        runtimeID: UInt64,
        clockID: UInt64,
        gridEpoch: Int,
        schedulerSessionID: UInt64,
        targetBeat: Double
    ) {
        self.runtimeID = runtimeID
        self.clockID = clockID
        self.gridEpoch = gridEpoch
        self.schedulerSessionID = schedulerSessionID
        self.targetBeat = targetBeat
    }
}

public protocol ArpBeatScheduling: AnyObject {
    func schedule(
        context: ArpCallbackContext,
        afterBeats: Double,
        bpm: Double,
        handler: @escaping (ArpCallbackContext) -> Void
    ) -> ArpClockCancellation
}

private final class DispatchArpWorkToken: ArpClockCancellation {
    private let workItem: DispatchWorkItem
    init(_ workItem: DispatchWorkItem) {
        self.workItem = workItem
    }
    func cancel() {
        workItem.cancel()
    }
}

/// Non-sample-accurate Foundation `DispatchQueue` scheduler adapter for Feature B.
/// Isolated behind `ArpBeatScheduling` so the future RemoteIO/AUv3 audio-thread scheduler
/// can provide sample-accurate timing without changing domain or runtime logic.
public final class DispatchArpBeatScheduler: ArpBeatScheduling {
    private let queue: DispatchQueue

    public init(queue: DispatchQueue = DispatchQueue(label: "com.inpraise.arp.scheduler", qos: .userInteractive)) {
        self.queue = queue
    }

    public func schedule(
        context: ArpCallbackContext,
        afterBeats: Double,
        bpm: Double,
        handler: @escaping (ArpCallbackContext) -> Void
    ) -> ArpClockCancellation {
        let secondsPerBeat = 60.0 / max(bpm, 20.0)
        let delaySec = max(afterBeats, 0.0) * secondsPerBeat
        let item = DispatchWorkItem {
            handler(context)
        }
        queue.asyncAfter(deadline: .now() + delaySec, execute: item)
        return DispatchArpWorkToken(item)
    }
}

public struct ArpJitterMeasurement: Equatable, Sendable {
    public let sampleCount: Int
    public let minAbsJitterMs: Double
    public let maxAbsJitterMs: Double
    public let meanAbsJitterMs: Double
}

public final class ArpJitterTracker {
    private let lock = NSLock()
    private var absJitterMs: [Double] = []

    public init() {}

    public func record(expectedDelaySec: TimeInterval, actualElapsedSec: TimeInterval) {
        let jitterMs = abs(actualElapsedSec - expectedDelaySec) * 1000.0
        lock.lock()
        absJitterMs.append(jitterMs)
        lock.unlock()
    }

    public func summary() -> ArpJitterMeasurement {
        lock.lock()
        let samples = absJitterMs
        lock.unlock()
        guard !samples.isEmpty else {
            return ArpJitterMeasurement(sampleCount: 0, minAbsJitterMs: 0, maxAbsJitterMs: 0, meanAbsJitterMs: 0)
        }
        let minV = samples.min() ?? 0
        let maxV = samples.max() ?? 0
        let meanV = samples.reduce(0.0, +) / Double(samples.count)
        return ArpJitterMeasurement(
            sampleCount: samples.count,
            minAbsJitterMs: minV,
            maxAbsJitterMs: maxV,
            meanAbsJitterMs: meanV
        )
    }
}

/// Bridges `ArpeggiatorStateMachine` to `ArpBeatScheduling` and `MidiEventOutput`
/// with Android `MidiEffectProcessor`-equivalent runtime, clockID, gridEpoch, and
/// scheduler-session guards.
public final class FeatureBRuntimeController: ArpScheduling {
    private let lock = NSRecursiveLock()
    public let engine: ArpeggiatorStateMachine
    private let midiOutput: MidiEventOutput

    public private(set) var runtimeID: UInt64
    public private(set) var gridState: ArpGridState
    public private(set) var schedulerSessionID: UInt64 = 1
    public var channel: Int

    private var beatScheduler: ArpBeatScheduling
    private var forwardedEventCount: Int = 0
    private var rejectedCallbackCount: Int = 0

    public init(
        params: ArpeggiatorParams = ArpeggiatorParams(),
        gridState: ArpGridState = ArpGridState(),
        channel: Int = 0,
        runtimeID: UInt64 = 1,
        beatScheduler: ArpBeatScheduling = DispatchArpBeatScheduler(),
        midiOutput: MidiEventOutput = RecordingMidiEventOutput(),
        randomGenerator: ArpRandomGenerating = SystemArpRandomGenerator()
    ) {
        self.runtimeID = runtimeID
        self.gridState = gridState
        self.channel = min(max(channel, 0), 15)
        self.beatScheduler = beatScheduler
        self.midiOutput = midiOutput
        // Construct engine with `nil` first, then wire `self`? We use an internal proxy so
        // `ArpeggiatorStateMachine` delegates scheduling to `FeatureBRuntimeController`.
        let proxy = WeakArpSchedulingProxy()
        self.engine = ArpeggiatorStateMachine(params: params, scheduler: proxy, randomGenerator: randomGenerator)
        self.engine.setGridContext(arpBus: gridState.arpBus, gridEpoch: gridState.gridEpoch, currentBeat: 0.0)
        proxy.target = self
    }

    public var staleCallbackRejectionCount: Int {
        lock.lock()
        defer { lock.unlock() }
        return rejectedCallbackCount
    }

    public func updateParams(_ params: ArpeggiatorParams) {
        lock.lock()
        defer { lock.unlock() }
        engine.updateParams(params)
        flushNewEventsLocked()
    }

    public func setEnabled(_ enabled: Bool) {
        lock.lock()
        defer { lock.unlock() }
        engine.setEnabled(enabled)
        flushNewEventsLocked()
    }

    public func noteOn(key: ArpInputKey, velocity: Int, replacesChord: Bool = false) {
        lock.lock()
        defer { lock.unlock() }
        engine.noteOn(key: key, velocity: velocity, replacesChord: replacesChord)
        flushNewEventsLocked()
    }

    public func noteOff(key: ArpInputKey) {
        lock.lock()
        defer { lock.unlock() }
        engine.noteOff(key: key)
        flushNewEventsLocked()
    }

    public func releaseLatched() {
        lock.lock()
        defer { lock.unlock() }
        engine.releaseLatched()
        flushNewEventsLocked()
    }

    public func disconnectSource(sourceId: Int) {
        lock.lock()
        defer { lock.unlock() }
        engine.disconnectSource(sourceId: sourceId)
        flushNewEventsLocked()
    }

    public func panic() {
        lock.lock()
        defer { lock.unlock() }
        engine.cancelClock()
        engine.releasePulse()
        engine.resetCounters()
        flushNewEventsLocked()
        midiOutput.send(.allNotesOff(channel: channel))
    }

    public func updateGrid(_ newGrid: ArpGridState) {
        lock.lock()
        defer { lock.unlock() }
        gridState = newGrid
        engine.setGridContext(arpBus: newGrid.arpBus, gridEpoch: newGrid.gridEpoch, currentBeat: engine.runtime.currentBeat)
    }

    public func replaceRuntime(newRuntimeID: UInt64) {
        lock.lock()
        defer { lock.unlock() }
        engine.cancelClock()
        engine.releasePulse()
        engine.resetCounters()
        runtimeID = newRuntimeID
        flushNewEventsLocked()
    }

    public func replaceScheduler(_ newScheduler: ArpBeatScheduling) {
        lock.lock()
        defer { lock.unlock() }
        engine.cancelClock()
        schedulerSessionID &+= 1
        beatScheduler = newScheduler
        if engine.runtime.arp.enabled && engine.runtime.runStage >= 0 && !engine.runtime.arpInputs.isEmpty {
            engine.cancelClock()
            // Re-arm on the new scheduler session by toggling clock through noteOn/start path if needed:
            let cid = engine.runtime.clockID &+ 1
            // `ArpeggiatorStateMachine` manages clockID; re-triggering via setEnabled(true) keeps inputs intact.
            _ = cid
            engine.setEnabled(true)
        }
        flushNewEventsLocked()
    }

    /// Directly validates and dispatches an `ArpCallbackContext` (used by `ArpBeatScheduling` and stale-callback tests).
    @discardableResult
    public func receiveScheduledCallback(_ context: ArpCallbackContext) -> Bool {
        lock.lock()
        defer { lock.unlock() }
        guard context.runtimeID == runtimeID,
              context.gridEpoch == gridState.gridEpoch,
              context.schedulerSessionID == schedulerSessionID else {
            rejectedCallbackCount += 1
            return false
        }
        let accepted = engine.handleScheduledTick(expectedClockID: context.clockID)
        if !accepted {
            rejectedCallbackCount += 1
            return false
        }
        flushNewEventsLocked()
        return true
    }

    // MARK: - ArpScheduling

    public func scheduleStep(
        afterBeats: Double,
        clockID: UInt64,
        handler: @escaping () -> Void
    ) -> ArpClockCancellation {
        // Ignore raw closure `handler`; route through `receiveScheduledCallback` with full runtime/epoch/session context.
        let context = ArpCallbackContext(
            runtimeID: runtimeID,
            clockID: clockID,
            gridEpoch: gridState.gridEpoch,
            schedulerSessionID: schedulerSessionID,
            targetBeat: engine.runtime.currentBeat + afterBeats
        )
        return beatScheduler.schedule(context: context, afterBeats: afterBeats, bpm: gridState.bpm) { [weak self] cbContext in
            self?.receiveScheduledCallback(cbContext)
        }
    }

    private func flushNewEventsLocked() {
        let all = engine.emittedEvents
        guard forwardedEventCount < all.count else { return }
        let delta = all[forwardedEventCount..<all.count]
        forwardedEventCount = all.count
        let midiEvents = delta.map { ev -> MidiEvent in
            switch ev {
            case let .noteOn(note, velocity):
                return .clampedNoteOn(channel: channel, note: note, velocity: velocity)
            case let .noteOff(note):
                return .clampedNoteOff(channel: channel, note: note)
            }
        }
        midiOutput.sendBatch(midiEvents)
    }
}

private final class WeakArpSchedulingProxy: ArpScheduling {
    weak var target: ArpScheduling?
    func scheduleStep(afterBeats: Double, clockID: UInt64, handler: @escaping () -> Void) -> ArpClockCancellation {
        guard let target else { return NoopArpCancellation() }
        return target.scheduleStep(afterBeats: afterBeats, clockID: clockID, handler: handler)
    }
}

private final class NoopArpCancellation: ArpClockCancellation {
    func cancel() {}
}
