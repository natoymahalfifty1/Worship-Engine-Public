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

/// Synchronous scheduling status returned by `PatchRuntimeOutput` before `producerQueue` executes.
public enum PatchDispatchStatus: Equatable, Sendable {
    case pendingAsync
    case rejectedInvalid
    case rejectedTornDown
}

/// Asynchronous C ABI enqueue outcome delivered when `producerQueue` executes the operation.
public enum PatchEnqueueResult: Equatable, Sendable {
    case enqueued
    case droppedByCore
    case cancelledOnTeardown
}

/// Bitmask matching `WKAudioPatchUpdateFlags` in `audio-core/include/inpraise_audio_core.h`.
public struct PatchUpdateFlags: OptionSet, Equatable, Sendable {
    public let rawValue: UInt32

    public init(rawValue: UInt32) {
        self.rawValue = rawValue
    }

    public static let levels = PatchUpdateFlags(rawValue: 1 << 0)
    public static let audioEffects = PatchUpdateFlags(rawValue: 1 << 1)
    public static let midi = PatchUpdateFlags(rawValue: 1 << 2)
    public static let solo = PatchUpdateFlags(rawValue: 1 << 3)
    public static let transpose = PatchUpdateFlags(rawValue: 1 << 4)
    public static let master = PatchUpdateFlags(rawValue: 1 << 5)
    public static let all: PatchUpdateFlags = [.levels, .audioEffects, .midi, .solo, .transpose, .master]

    public static func from(options: PresetStateOptions, includeMaster: Bool = false) -> PatchUpdateFlags {
        var flags: PatchUpdateFlags = []
        if options.recallLevels {
            flags.insert(.levels)
            flags.insert(.solo)
        }
        if options.recallAudioEffects {
            flags.insert(.audioEffects)
        }
        if options.recallMidi {
            flags.insert(.midi)
            flags.insert(.transpose)
        }
        if includeMaster {
            flags.insert(.master)
        }
        return flags
    }
}

/// Control-plane output boundary for submitting live patch updates to the audio core
/// without importing platform audio frameworks into `InPraiseDomain`.
public protocol PatchRuntimeOutput: AnyObject {
    @discardableResult
    func submitPatchUpdate(
        _ patch: LivePatchState,
        flags: PatchUpdateFlags,
        isFadeFrame: Bool,
        completion: ((PatchEnqueueResult) -> Void)?
    ) -> PatchDispatchStatus

    @discardableResult
    func setChannelMix(
        slotIndex: Int,
        mix: ChannelMix,
        completion: ((PatchEnqueueResult) -> Void)?
    ) -> PatchDispatchStatus

    @discardableResult
    func setBusMix(
        busIndex: Int,
        mix: BusMix,
        completion: ((PatchEnqueueResult) -> Void)?
    ) -> PatchDispatchStatus

    @discardableResult
    func setSoloSlots(
        _ soloSlots: Set<Int>,
        completion: ((PatchEnqueueResult) -> Void)?
    ) -> PatchDispatchStatus

    @discardableResult
    func setTranspose(
        globalTranspose: Int?,
        slotTransposes: [Int: Int],
        busTransposes: [Int: Int],
        completion: ((PatchEnqueueResult) -> Void)?
    ) -> PatchDispatchStatus

    func tryReadAppliedPatchEpoch() -> UInt64?
}

public extension PatchRuntimeOutput {
    @discardableResult
    func submitPatchUpdate(_ patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool) -> PatchDispatchStatus {
        submitPatchUpdate(patch, flags: flags, isFadeFrame: isFadeFrame, completion: nil)
    }

    @discardableResult
    func setChannelMix(slotIndex: Int, mix: ChannelMix) -> PatchDispatchStatus {
        setChannelMix(slotIndex: slotIndex, mix: mix, completion: nil)
    }

    @discardableResult
    func setBusMix(busIndex: Int, mix: BusMix) -> PatchDispatchStatus {
        setBusMix(busIndex: busIndex, mix: mix, completion: nil)
    }

    @discardableResult
    func setSoloSlots(_ soloSlots: Set<Int>) -> PatchDispatchStatus {
        setSoloSlots(soloSlots, completion: nil)
    }

    @discardableResult
    func setTranspose(globalTranspose: Int?, slotTransposes: [Int: Int], busTransposes: [Int: Int]) -> PatchDispatchStatus {
        setTranspose(globalTranspose: globalTranspose, slotTransposes: slotTransposes, busTransposes: busTransposes, completion: nil)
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

/// Runtime integration coordinator for Feature A (Per-Scene Mod Wheel & Live Patch Save/Recall).
public final class FeatureARuntimeCoordinator {
    public let session: PresetStateSession
    private let store: PresetStateStore
    private let midiOutput: MidiEventOutput
    private let patchOutput: PatchRuntimeOutput?
    private let transitionScheduler: TransitionScheduling
    private weak var beatTransport: BeatTransportProviding?
    private let secondsClockFactory: (Double) -> FadeClock

    private var transitionToken: UInt64 = 0
    private var scheduledFrame: ArpClockCancellation?
    public private(set) var lastObservedPatchEpoch: UInt64 = 0
    private let stateLock = NSLock()
    private var _isTornDown = false
    private var _pendingPatchUpdateCount = 0
    private var _confirmedPatchUpdateCount = 0
    private var _rejectedPatchUpdateCount = 0

    public var pendingPatchUpdateCount: Int {
        stateLock.lock()
        defer { stateLock.unlock() }
        return _pendingPatchUpdateCount
    }

    public var confirmedPatchUpdateCount: Int {
        stateLock.lock()
        defer { stateLock.unlock() }
        return _confirmedPatchUpdateCount
    }

    public var rejectedPatchUpdateCount: Int {
        stateLock.lock()
        defer { stateLock.unlock() }
        return _rejectedPatchUpdateCount
    }

    public init(
        session: PresetStateSession = PresetStateSession(),
        store: PresetStateStore = InMemoryPresetStateStore(),
        midiOutput: MidiEventOutput = RecordingMidiEventOutput(),
        patchOutput: PatchRuntimeOutput? = nil,
        transitionScheduler: TransitionScheduling = DispatchTransitionScheduler(),
        beatTransport: BeatTransportProviding? = nil,
        secondsClockFactory: @escaping (Double) -> FadeClock = { SecondsFadeClock(durationSec: $0) }
    ) throws {
        self.session = session
        self.store = store
        self.midiOutput = midiOutput
        self.patchOutput = patchOutput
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
            if let patch = session.patchState {
                submitPatchToOutput(patch, flags: PatchUpdateFlags.from(options: session.options, includeMaster: true), isFadeFrame: false)
            }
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

        if var patch = session.patchState {
            let beforeMasterVolume = patch.masterVolume
            let beforeSlotsMix = patch.slots.map(\.mix)
            let beforeSlotsTone = patch.slots.map(\.tone)
            let beforeBusesMix = patch.buses.map(\.mix)
            let beforeBusesTone = patch.buses.map(\.tone)
            let flags = ModWheelControls.apply(modWheelValue: clamped, to: &patch)
            if !flags.isEmpty {
                let masterChanged = patch.masterVolume != beforeMasterVolume
                let slotMixChanged = patch.slots.indices.contains { patch.slots[$0].mix != beforeSlotsMix[$0] }
                let slotToneChanged = patch.slots.indices.contains { patch.slots[$0].tone != beforeSlotsTone[$0] }
                let busMixChanged = patch.buses.indices.contains { patch.buses[$0].mix != beforeBusesMix[$0] }
                let busToneChanged = patch.buses.indices.contains { patch.buses[$0].tone != beforeBusesTone[$0] }
                var updateFlags: PatchUpdateFlags = []
                if flags.master && masterChanged {
                    updateFlags.insert(.master)
                }
                if (flags.busMix && busMixChanged) || (!flags.slots.isEmpty && slotMixChanged) {
                    updateFlags.insert(.levels)
                }
                if (!flags.busEffects.isEmpty && busToneChanged) || (!flags.slots.isEmpty && slotToneChanged) {
                    updateFlags.insert(.audioEffects)
                }
                session.patchState = patch
                if !updateFlags.isEmpty {
                    submitPatchToOutput(patch, flags: updateFlags, isFadeFrame: false)
                }
            }
        }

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
            if let patch = session.patchState {
                submitPatchToOutput(patch, flags: PatchUpdateFlags.from(options: session.options), isFadeFrame: false)
            }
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
            if let patch = session.patchState {
                submitPatchToOutput(patch, flags: PatchUpdateFlags.from(options: session.options), isFadeFrame: false)
            }
            scheduledFrame = nil
            try? persist()
            return
        }

        if let patch = session.patchState {
            submitPatchToOutput(patch, flags: PatchUpdateFlags.from(options: session.options), isFadeFrame: true)
        }

        let nextTarget = min(rawProgress + 1.0 / 60.0, 1.0)
        let delay = clock.delayUntil(nextProgress: nextTarget, currentProgress: rawProgress)
        scheduledFrame = transitionScheduler.scheduleAfter(delay: delay) { [weak self] in
            self?.runTransitionFrame(token: token, clock: clock, channel: channel)
        }
    }

    // MARK: - Live Patch Control-Plane Mutations & Epoch Reconciliation

    @discardableResult
    public func updateChannelMix(
        slotIndex: Int,
        mix: ChannelMix,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard var patch = session.patchState, patch.slots.indices.contains(slotIndex) else {
            recordImmediateRejection()
            completion?(.droppedByCore)
            return .rejectedInvalid
        }
        guard !isCoordinatorTornDown() else {
            recordImmediateRejection()
            completion?(.cancelledOnTeardown)
            return .rejectedTornDown
        }
        patch.slots[slotIndex].mix = mix
        session.patchState = patch
        session.markActiveStateDirty()
        return dispatchPatchOperation(completion: completion) { output, done in
            output.setChannelMix(slotIndex: slotIndex, mix: mix, completion: done)
        }
    }

    @discardableResult
    public func updateBusMix(
        busIndex: Int,
        mix: BusMix,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard var patch = session.patchState, patch.buses.indices.contains(busIndex) else {
            recordImmediateRejection()
            completion?(.droppedByCore)
            return .rejectedInvalid
        }
        guard !isCoordinatorTornDown() else {
            recordImmediateRejection()
            completion?(.cancelledOnTeardown)
            return .rejectedTornDown
        }
        patch.buses[busIndex].mix = mix
        session.patchState = patch
        session.markActiveStateDirty()
        return dispatchPatchOperation(completion: completion) { output, done in
            output.setBusMix(busIndex: busIndex, mix: mix, completion: done)
        }
    }

    @discardableResult
    public func updateSoloSlots(
        _ soloSlots: Set<Int>,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard var patch = session.patchState else {
            recordImmediateRejection()
            completion?(.droppedByCore)
            return .rejectedInvalid
        }
        guard !isCoordinatorTornDown() else {
            recordImmediateRejection()
            completion?(.cancelledOnTeardown)
            return .rejectedTornDown
        }
        patch.soloSlots = soloSlots
        session.patchState = patch
        session.markActiveStateDirty()
        return dispatchPatchOperation(completion: completion) { output, done in
            output.setSoloSlots(soloSlots, completion: done)
        }
    }

    @discardableResult
    public func updateTranspose(
        globalTranspose: Int? = nil,
        slotTransposes: [Int: Int] = [:],
        busTransposes: [Int: Int] = [:],
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard var patch = session.patchState else {
            recordImmediateRejection()
            completion?(.droppedByCore)
            return .rejectedInvalid
        }
        guard !isCoordinatorTornDown() else {
            recordImmediateRejection()
            completion?(.cancelledOnTeardown)
            return .rejectedTornDown
        }
        if let globalTranspose {
            patch.globalTranspose = globalTranspose
        }
        for (idx, val) in slotTransposes where patch.slots.indices.contains(idx) {
            patch.slots[idx].transpose = val
        }
        for (idx, val) in busTransposes where patch.buses.indices.contains(idx) {
            patch.buses[idx].transpose = val
        }
        session.patchState = patch
        session.markActiveStateDirty()
        return dispatchPatchOperation(completion: completion) { output, done in
            output.setTranspose(
                globalTranspose: globalTranspose,
                slotTransposes: slotTransposes,
                busTransposes: busTransposes,
                completion: done
            )
        }
    }

    @discardableResult
    public func updateMasterVolume(
        _ masterVolume: Double,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard masterVolume.isFinite, var patch = session.patchState else {
            recordImmediateRejection()
            completion?(.droppedByCore)
            return .rejectedInvalid
        }
        guard !isCoordinatorTornDown() else {
            recordImmediateRejection()
            completion?(.cancelledOnTeardown)
            return .rejectedTornDown
        }
        patch.masterVolume = masterVolume
        session.patchState = patch
        session.markActiveStateDirty()
        return submitPatchToOutput(patch, flags: [.master], isFadeFrame: false, completion: completion)
    }

    /// Reads the latest audio-core applied patch epoch on the control plane without mutating domain state
    /// or triggering autosave/dirty-state feedback loops.
    @discardableResult
    public func syncAppliedPatchEpoch() -> UInt64? {
        guard !isCoordinatorTornDown(),
              let epoch = patchOutput?.tryReadAppliedPatchEpoch() else {
            return nil
        }
        if epoch > lastObservedPatchEpoch {
            lastObservedPatchEpoch = epoch
        }
        return epoch
    }

    public func teardown() {
        stateLock.lock()
        _isTornDown = true
        stateLock.unlock()
        cancelTransition()
    }

    private func isCoordinatorTornDown() -> Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        return _isTornDown
    }

    private func recordImmediateRejection() {
        stateLock.lock()
        _rejectedPatchUpdateCount += 1
        stateLock.unlock()
    }

    @discardableResult
    private func submitPatchToOutput(
        _ patch: LivePatchState,
        flags: PatchUpdateFlags,
        isFadeFrame: Bool,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard !isCoordinatorTornDown() else {
            recordImmediateRejection()
            completion?(.cancelledOnTeardown)
            return .rejectedTornDown
        }
        return dispatchPatchOperation(completion: completion) { output, done in
            output.submitPatchUpdate(patch, flags: flags, isFadeFrame: isFadeFrame, completion: done)
        }
    }

    private func dispatchPatchOperation(
        completion: ((PatchEnqueueResult) -> Void)?,
        _ body: (PatchRuntimeOutput, @escaping (PatchEnqueueResult) -> Void) -> PatchDispatchStatus
    ) -> PatchDispatchStatus {
        guard let output = patchOutput else {
            completion?(.enqueued)
            return .pendingAsync
        }

        let completionLock = NSLock()
        var completionInvoked = false
        let invokeCompletionOnce: (PatchEnqueueResult) -> Void = { result in
            completionLock.lock()
            let shouldInvoke = !completionInvoked
            completionInvoked = true
            completionLock.unlock()
            if shouldInvoke {
                completion?(result)
            }
        }

        stateLock.lock()
        _pendingPatchUpdateCount += 1
        stateLock.unlock()

        let status = body(output) { [weak self] result in
            guard let self else {
                invokeCompletionOnce(.cancelledOnTeardown)
                return
            }
            self.stateLock.lock()
            if self._pendingPatchUpdateCount > 0 {
                self._pendingPatchUpdateCount -= 1
            }
            let tornDown = self._isTornDown
            if !tornDown {
                switch result {
                case .enqueued:
                    self._confirmedPatchUpdateCount += 1
                case .droppedByCore:
                    self._rejectedPatchUpdateCount += 1
                case .cancelledOnTeardown:
                    break
                }
            }
            self.stateLock.unlock()
            invokeCompletionOnce(tornDown ? .cancelledOnTeardown : result)
        }

        if status != .pendingAsync {
            stateLock.lock()
            if _pendingPatchUpdateCount > 0 {
                _pendingPatchUpdateCount -= 1
            }
            if status == .rejectedInvalid {
                _rejectedPatchUpdateCount += 1
            }
            stateLock.unlock()
            invokeCompletionOnce(status == .rejectedTornDown ? .cancelledOnTeardown : .droppedByCore)
        }
        return status
    }
}
