import Foundation

public struct PresetStateStorePayload: Codable, Equatable, Sendable {
    public var states: [PresetState]
    public var activeId: String?
    public var autoSave: Bool
    public var keepCurrentModWheel: Bool
    public var options: PresetStateOptions
    public var barTiming: PresetStateBarTiming
    public var transitionDurationSec: Double
    public var transitionCurve: PresetStateTransitionCurve

    public init(
        states: [PresetState],
        activeId: String?,
        autoSave: Bool,
        keepCurrentModWheel: Bool,
        options: PresetStateOptions,
        barTiming: PresetStateBarTiming,
        transitionDurationSec: Double,
        transitionCurve: PresetStateTransitionCurve
    ) {
        self.states = states
        self.activeId = activeId
        self.autoSave = autoSave
        self.keepCurrentModWheel = keepCurrentModWheel
        self.options = options
        self.barTiming = barTiming
        self.transitionDurationSec = transitionDurationSec
        self.transitionCurve = transitionCurve
    }
}

public protocol PresetStateStore: AnyObject {
    func load() throws -> PresetStateStorePayload?
    func save(_ payload: PresetStateStorePayload) throws
}

public final class InMemoryPresetStateStore: PresetStateStore {
    private var payload: PresetStateStorePayload?

    public init(initialPayload: PresetStateStorePayload? = nil) {
        self.payload = initialPayload
    }

    public func load() throws -> PresetStateStorePayload? {
        payload
    }

    public func save(_ payload: PresetStateStorePayload) throws {
        self.payload = payload
    }
}

/// Foundation `UserDefaults` persistence adapter matching Android `SharedPreferences` + Kotlinx JSON.
public final class UserDefaultsPresetStateStore: PresetStateStore {
    private let userDefaults: UserDefaults
    private let key: String
    private let encoder: JSONEncoder
    private let decoder: JSONDecoder

    public init(userDefaults: UserDefaults = .standard, key: String = "inpraise.preset_state_session.v1") {
        self.userDefaults = userDefaults
        self.key = key
        self.encoder = JSONEncoder()
        self.decoder = JSONDecoder()
    }

    public func load() throws -> PresetStateStorePayload? {
        guard let data = userDefaults.data(forKey: key) else {
            return nil
        }
        return try decoder.decode(PresetStateStorePayload.self, from: data)
    }

    public func save(_ payload: PresetStateStorePayload) throws {
        let data = try encoder.encode(payload)
        userDefaults.set(data, forKey: key)
    }
}

public protocol BeatTransportProviding: AnyObject {
    var currentBeat: Double { get }
    var beatsPerBar: Double { get }
    var bpm: Double { get }
}

public protocol FadeClock: AnyObject {
    func progress() -> Double
    func millisPerProgress() -> Double
    func delayUntil(nextProgress: Double, currentProgress: Double) -> TimeInterval
}

public extension FadeClock {
    func delayUntil(nextProgress: Double, currentProgress: Double) -> TimeInterval {
        let rawMs = (nextProgress - currentProgress) * millisPerProgress()
        let clampedMs = min(max(rawMs, 1.0), 16.0)
        return clampedMs / 1000.0
    }
}

public final class SecondsFadeClock: FadeClock {
    private let durationSec: Double
    private let nowSec: () -> TimeInterval
    private let startSec: TimeInterval

    public init(durationSec: Double, nowSec: @escaping () -> TimeInterval = { ProcessInfo.processInfo.systemUptime }) {
        self.durationSec = max(durationSec, 0.001)
        self.nowSec = nowSec
        self.startSec = nowSec()
    }

    public func progress() -> Double {
        let elapsed = max(0.0, nowSec() - startSec)
        return min(max(elapsed / durationSec, 0.0), 1.0)
    }

    public func millisPerProgress() -> Double {
        durationSec * 1000.0
    }
}

/// Bars-based transition clock matching Android `BarClock` + `PresetStateBarTiming`.
public final class BarsFadeClock: FadeClock {
    private let transport: BeatTransportProviding
    private let startBeat: Double
    private let lengthBeats: Double

    public init(transport: BeatTransportProviding, timing: PresetStateBarTiming) {
        self.transport = transport
        let bpb = max(transport.beatsPerBar, 1.0)
        let nowBeat = transport.currentBeat
        if timing.startOnBar {
            let barIndex = ceil(nowBeat / bpb - 1e-9)
            self.startBeat = max(barIndex * bpb, nowBeat)
        } else {
            self.startBeat = nowBeat
        }
        let clampedBars = min(max(timing.bars, PresetStateBarTiming.barCounts.lowerBound), PresetStateBarTiming.barCounts.upperBound)
        self.lengthBeats = max(Double(clampedBars) * bpb, 0.001)
    }

    public func progress() -> Double {
        let nowBeat = transport.currentBeat
        if nowBeat <= startBeat {
            return 0.0
        }
        return min(max((nowBeat - startBeat) / lengthBeats, 0.0), 1.0)
    }

    public func millisPerProgress() -> Double {
        let bpm = max(transport.bpm, 20.0)
        let msPerBeat = 60_000.0 / bpm
        return lengthBeats * msPerBeat
    }
}

public protocol TransitionScheduling: AnyObject {
    func scheduleAfter(delay: TimeInterval, handler: @escaping () -> Void) -> ArpClockCancellation
}

private final class DispatchTransitionToken: ArpClockCancellation {
    private let workItem: DispatchWorkItem
    init(_ workItem: DispatchWorkItem) {
        self.workItem = workItem
    }
    func cancel() {
        workItem.cancel()
    }
}

/// Non-sample-accurate control-rate transition frame scheduler (`DispatchQueue` equivalent of Android `Handler`).
public final class DispatchTransitionScheduler: TransitionScheduling {
    private let queue: DispatchQueue

    public init(queue: DispatchQueue = .main) {
        self.queue = queue
    }

    public func scheduleAfter(delay: TimeInterval, handler: @escaping () -> Void) -> ArpClockCancellation {
        let item = DispatchWorkItem(block: handler)
        queue.asyncAfter(deadline: .now() + max(delay, 0.0), execute: item)
        return DispatchTransitionToken(item)
    }
}

/// Runtime integration coordinator for Feature A (Per-Scene Mod Wheel Save/Recall).
public final class FeatureARuntimeCoordinator {
    public let session: PresetStateSession
    private let store: PresetStateStore
    private let midiOutput: MidiEventOutput
    private let transitionScheduler: TransitionScheduling
    private weak var beatTransport: BeatTransportProviding?
    private let secondsClockFactory: (Double) -> FadeClock

    private var transitionToken: UInt64 = 0
    private var scheduledFrame: ArpClockCancellation?

    public init(
        session: PresetStateSession = PresetStateSession(),
        store: PresetStateStore = InMemoryPresetStateStore(),
        midiOutput: MidiEventOutput = RecordingMidiEventOutput(),
        transitionScheduler: TransitionScheduling = DispatchTransitionScheduler(),
        beatTransport: BeatTransportProviding? = nil,
        secondsClockFactory: @escaping (Double) -> FadeClock = { SecondsFadeClock(durationSec: $0) }
    ) throws {
        self.session = session
        self.store = store
        self.midiOutput = midiOutput
        self.transitionScheduler = transitionScheduler
        self.beatTransport = beatTransport
        self.secondsClockFactory = secondsClockFactory
        try restoreIfPresent()
    }

    @discardableResult
    public func restoreIfPresent() throws -> Bool {
        guard let payload = try store.load() else {
            return false
        }
        for state in payload.states {
            session.addOrReplaceState(state)
        }
        session.autoSave = payload.autoSave
        session.keepCurrentModWheel = payload.keepCurrentModWheel
        session.options = payload.options
        session.barTiming = payload.barTiming
        session.transitionDurationSec = payload.transitionDurationSec
        session.transitionCurve = payload.transitionCurve

        if let activeId = payload.activeId,
           let active = session.states.first(where: { $0.id == activeId }) {
            session.apply(state: active)
            midiOutput.send(.modWheel(value: session.currentModWheel))
        }
        return true
    }

    public func persist() throws {
        let payload = PresetStateStorePayload(
            states: session.states,
            activeId: session.activeId,
            autoSave: session.autoSave,
            keepCurrentModWheel: session.keepCurrentModWheel,
            options: session.options,
            barTiming: session.barTiming,
            transitionDurationSec: session.transitionDurationSec,
            transitionCurve: session.transitionCurve
        )
        try store.save(payload)
    }

    public func handleModWheelInput(_ rawValue: Int, channel: Int = 0) throws {
        let clamped = ModWheelUtilities.clamp(rawValue)
        let beforeStates = session.states
        session.setModWheel(clamped, notify: true)
        midiOutput.send(.modWheel(channel: channel, value: clamped))
        if session.states != beforeStates {
            try persist()
        }
    }

    public func selectScene(id: String, animated: Bool = true, channel: Int = 0) throws {
        guard let target = session.states.first(where: { $0.id == id }) else {
            return
        }
        if target.id == session.activeId && !session.transitioning {
            return
        }
        let wasTransitioning = session.transitioning
        cancelTransition()

        let shouldAnimate = animated && (
            (session.barTiming.enabled && beatTransport != nil) ||
            (!session.barTiming.enabled && session.transitionDurationSec > 0.0)
        )
        if !shouldAnimate {
            if session.autoSave && !wasTransitioning && session.activeStateDirty {
                session.overwriteActive()
            }
            let beforeWheel = session.currentModWheel
            session.apply(state: target)
            if !session.keepCurrentModWheel || session.currentModWheel != beforeWheel {
                midiOutput.send(.modWheel(channel: channel, value: session.currentModWheel))
            }
            try persist()
            return
        }

        if session.autoSave && !wasTransitioning && session.activeStateDirty {
            session.overwriteActive()
        }
        session.startTransition(to: target)

        let clock: FadeClock
        if session.barTiming.enabled, let transport = beatTransport {
            clock = BarsFadeClock(transport: transport, timing: session.barTiming)
        } else {
            clock = secondsClockFactory(session.transitionDurationSec)
        }

        transitionToken &+= 1
        let token = transitionToken
        runTransitionFrame(token: token, clock: clock, channel: channel)
    }

    public func cancelTransition() {
        transitionToken &+= 1
        scheduledFrame?.cancel()
        scheduledFrame = nil
        session.cancelTransition()
    }

    private func runTransitionFrame(token: UInt64, clock: FadeClock, channel: Int) {
        guard token == transitionToken, session.transitioning else {
            return
        }
        let rawProgress = clock.progress()
        let prevWheel = session.currentModWheel
        session.stepTransition(rawProgress: rawProgress)
        if !session.keepCurrentModWheel && (session.currentModWheel != prevWheel || rawProgress >= 1.0) {
            midiOutput.send(.modWheel(channel: channel, value: session.currentModWheel))
        }

        if rawProgress >= 1.0 || !session.transitioning {
            scheduledFrame = nil
            try? persist()
            return
        }

        let nextTarget = min(rawProgress + 1.0 / 60.0, 1.0)
        let delay = clock.delayUntil(nextProgress: nextTarget, currentProgress: rawProgress)
        scheduledFrame = transitionScheduler.scheduleAfter(delay: delay) { [weak self] in
            self?.runTransitionFrame(token: token, clock: clock, channel: channel)
        }
    }
}
