import Foundation
import InPraiseDomain

/// Swift mirror of `WKAudioFormat` in `audio-core/include/inpraise_audio_core.h`.
public struct AudioCoreFormat: Equatable, Sendable {
    public var sampleRate: Double
    public var channelCount: UInt32
    public var maxFramesPerSlice: UInt32

    public init(sampleRate: Double = 48000.0, channelCount: UInt32 = 2, maxFramesPerSlice: UInt32 = 1024) {
        self.sampleRate = sampleRate
        self.channelCount = channelCount
        self.maxFramesPerSlice = maxFramesPerSlice
    }
}

/// Swift mirror of `WKAudioRenderBuffer` in `audio-core/include/inpraise_audio_core.h`.
public struct AudioCoreRenderBuffer {
    public var left: UnsafeMutablePointer<Float>?
    public var right: UnsafeMutablePointer<Float>?
    public var frameCount: UInt32
    public var sampleRate: Double
    public var sampleTime: UInt64

    public init(
        left: UnsafeMutablePointer<Float>?,
        right: UnsafeMutablePointer<Float>?,
        frameCount: UInt32,
        sampleRate: Double,
        sampleTime: UInt64
    ) {
        self.left = left
        self.right = right
        self.frameCount = frameCount
        self.sampleRate = sampleRate
        self.sampleTime = sampleTime
    }
}

/// Swift mirror of `WKAudioMidiEvent` in `audio-core/include/inpraise_audio_core.h`.
public struct AudioCoreMidiWireEvent: Equatable, Sendable {
    public var status: UInt8
    public var data1: UInt8
    public var data2: UInt8
    public var sampleOffset: UInt32

    public init(status: UInt8, data1: UInt8, data2: UInt8, sampleOffset: UInt32 = 0) {
        self.status = status
        self.data1 = data1
        self.data2 = data2
        self.sampleOffset = sampleOffset
    }
}

/// Swift mirror of `WKAudioArpCommandType` in `audio-core/include/inpraise_audio_core.h`.
public enum AudioCoreArpCommandType: UInt8, Sendable {
    case updateParams = 0
    case setEnabled = 1
    case noteOn = 2
    case noteOff = 3
    case releaseLatched = 4
    case disconnectSource = 5
    case panic = 6
    case updateGrid = 7
    case replaceRuntime = 8
    case setTransportBpm = 9
    case resetTransport = 10
}

/// Swift mirror of `WKAudioArpParams` + `WKAudioArpCommand`.
public struct AudioCoreArpCommand: Equatable, Sendable {
    public var type: AudioCoreArpCommandType
    public var runtimeId: UInt64
    public var sourceId: Int32
    public var channel: UInt8
    public var note: UInt8
    public var velocity: UInt8
    public var flag: Bool
    public var gridEpoch: Int32
    public var arpBusHash: Int32
    public var hasArpBus: Bool
    public var bpm: Double
    public var params: ArpeggiatorParams
    public var arpChannel: UInt8

    public init(
        type: AudioCoreArpCommandType,
        runtimeId: UInt64 = 1,
        sourceId: Int32 = 0,
        channel: UInt8 = 0,
        note: UInt8 = 0,
        velocity: UInt8 = 0,
        flag: Bool = false,
        gridEpoch: Int32 = 0,
        arpBusHash: Int32 = 0,
        hasArpBus: Bool = false,
        bpm: Double = 120.0,
        params: ArpeggiatorParams = ArpeggiatorParams(),
        arpChannel: UInt8 = 0
    ) {
        self.type = type
        self.runtimeId = runtimeId
        self.sourceId = sourceId
        self.channel = channel
        self.note = note
        self.velocity = velocity
        self.flag = flag
        self.gridEpoch = gridEpoch
        self.arpBusHash = arpBusHash
        self.hasArpBus = hasArpBus
        self.bpm = bpm
        self.params = params
        self.arpChannel = arpChannel
    }
}

/// Swift mirror of `WKAudioEngineMetrics` in `audio-core/include/inpraise_audio_core.h`.
public struct AudioCoreMetrics: Equatable, Sendable {
    public var sampleRate: Double
    public var channelCount: UInt32
    public var lastFrameCount: UInt32
    public var callbackCount: UInt64
    public var xrunCount: UInt64
    public var queuedMidiEvents: UInt64
    public var droppedMidiEvents: UInt64
    public var lastRenderNs: UInt64
    public var maxRenderNs: UInt64
    public var currentModWheel: UInt8
    public var appliedResetEpoch: UInt64
    public var currentBeat: Double
    public var currentBpm: Double
    public var transportSamples: UInt64
    public var transportDiscontinuities: UInt64
    public var invalidMidiOffsets: UInt64
    public var droppedArpCommands: UInt64
    public var dispatchedMidiEvents: UInt64
    public var arpClockId: UInt64
    public var arpSequenceIndex: UInt64
    public var arpPulseIndex: UInt64
    public var arpRejectedCallbacks: UInt64
    public var droppedBlockEvents: UInt64
    public var droppedTraceEvents: UInt64
    public var releaseReserveOverflows: UInt64
    public var panicRecoveryCount: UInt64
    public var activeNoteCount: UInt32
    public var appliedPatchEpoch: UInt64
    public var droppedPatchUpdates: UInt64
    public var droppedFadeUpdates: UInt64
    public var coalescedFadeUpdates: UInt64

    public init(
        sampleRate: Double = 0,
        channelCount: UInt32 = 2,
        lastFrameCount: UInt32 = 0,
        callbackCount: UInt64 = 0,
        xrunCount: UInt64 = 0,
        queuedMidiEvents: UInt64 = 0,
        droppedMidiEvents: UInt64 = 0,
        lastRenderNs: UInt64 = 0,
        maxRenderNs: UInt64 = 0,
        currentModWheel: UInt8 = 0,
        appliedResetEpoch: UInt64 = 0,
        currentBeat: Double = 0,
        currentBpm: Double = 120.0,
        transportSamples: UInt64 = 0,
        transportDiscontinuities: UInt64 = 0,
        invalidMidiOffsets: UInt64 = 0,
        droppedArpCommands: UInt64 = 0,
        dispatchedMidiEvents: UInt64 = 0,
        arpClockId: UInt64 = 0,
        arpSequenceIndex: UInt64 = 0,
        arpPulseIndex: UInt64 = 0,
        arpRejectedCallbacks: UInt64 = 0,
        droppedBlockEvents: UInt64 = 0,
        droppedTraceEvents: UInt64 = 0,
        releaseReserveOverflows: UInt64 = 0,
        panicRecoveryCount: UInt64 = 0,
        activeNoteCount: UInt32 = 0,
        appliedPatchEpoch: UInt64 = 0,
        droppedPatchUpdates: UInt64 = 0,
        droppedFadeUpdates: UInt64 = 0,
        coalescedFadeUpdates: UInt64 = 0
    ) {
        self.sampleRate = sampleRate
        self.channelCount = channelCount
        self.lastFrameCount = lastFrameCount
        self.callbackCount = callbackCount
        self.xrunCount = xrunCount
        self.queuedMidiEvents = queuedMidiEvents
        self.droppedMidiEvents = droppedMidiEvents
        self.lastRenderNs = lastRenderNs
        self.maxRenderNs = maxRenderNs
        self.currentModWheel = currentModWheel
        self.appliedResetEpoch = appliedResetEpoch
        self.currentBeat = currentBeat
        self.currentBpm = currentBpm
        self.transportSamples = transportSamples
        self.transportDiscontinuities = transportDiscontinuities
        self.invalidMidiOffsets = invalidMidiOffsets
        self.droppedArpCommands = droppedArpCommands
        self.dispatchedMidiEvents = dispatchedMidiEvents
        self.arpClockId = arpClockId
        self.arpSequenceIndex = arpSequenceIndex
        self.arpPulseIndex = arpPulseIndex
        self.arpRejectedCallbacks = arpRejectedCallbacks
        self.droppedBlockEvents = droppedBlockEvents
        self.droppedTraceEvents = droppedTraceEvents
        self.releaseReserveOverflows = releaseReserveOverflows
        self.panicRecoveryCount = panicRecoveryCount
        self.activeNoteCount = activeNoteCount
        self.appliedPatchEpoch = appliedPatchEpoch
        self.droppedPatchUpdates = droppedPatchUpdates
        self.droppedFadeUpdates = droppedFadeUpdates
        self.coalescedFadeUpdates = coalescedFadeUpdates
    }
}

public typealias AudioCoreOpaqueHandle = OpaquePointer

/// Swift mirror of `WKSf2Error` in `audio-core/include/inpraise_audio_core.h`.
public enum AudioCoreSf2Error: Error, Equatable, Sendable {
    case invalidArg
    case invalidSlot
    case fileNotFound
    case invalidSf2
    case budgetLimit
    case presetNotFound
    case queueFull
    case shutdown
    case cloneFailed
    case cancelledOnTeardown
    case unknown(UInt32)

    /// Returns `nil` when `cCode == 0` (`WK_SF2_OK`).
    public init?(cCode: UInt32) {
        switch cCode {
        case 0: return nil
        case 1: self = .invalidArg
        case 2: self = .invalidSlot
        case 3: self = .fileNotFound
        case 4: self = .invalidSf2
        case 5: self = .budgetLimit
        case 6: self = .presetNotFound
        case 7: self = .queueFull
        case 8: self = .shutdown
        case 9: self = .cloneFailed
        default: self = .unknown(cCode)
        }
    }
}

/// Swift mirror of `WKSf2RuntimeMetrics` in `audio-core/include/inpraise_audio_core.h`.
public struct AudioCoreSf2RuntimeMetrics: Equatable, Sendable {
    public var budgetLimitBytes: UInt64
    public var budgetUsedBytes: UInt64
    public var budgetPeakBytes: UInt64
    public var samplePoolEntryCount: UInt32
    public var activeVoiceCount: UInt32

    public init(
        budgetLimitBytes: UInt64 = 0,
        budgetUsedBytes: UInt64 = 0,
        budgetPeakBytes: UInt64 = 0,
        samplePoolEntryCount: UInt32 = 0,
        activeVoiceCount: UInt32 = 0
    ) {
        self.budgetLimitBytes = budgetLimitBytes
        self.budgetUsedBytes = budgetUsedBytes
        self.budgetPeakBytes = budgetPeakBytes
        self.samplePoolEntryCount = samplePoolEntryCount
        self.activeVoiceCount = activeVoiceCount
    }
}

/// Validated control-plane request for `wk_core_load_slot_sf2`.
public struct AudioCoreSf2LoadRequest: Equatable, Sendable {
    public static let maxSlots = 16
    public static let minMaxVoices = 1
    public static let maxAllowedVoices = 64

    public var slotIndex: Int
    public var utf8Path: String
    public var bank: Int
    public var preset: Int
    public var maxVoices: Int
    public var channelMask: UInt16
    public var transposeSemitones: Int

    public init(
        slotIndex: Int,
        utf8Path: String,
        bank: Int = 0,
        preset: Int = 0,
        maxVoices: Int = 16,
        channelMask: UInt16 = 0xFFFF,
        transposeSemitones: Int = 0
    ) {
        self.slotIndex = slotIndex
        self.utf8Path = utf8Path
        self.bank = bank
        self.preset = preset
        self.maxVoices = maxVoices
        self.channelMask = channelMask
        self.transposeSemitones = transposeSemitones
    }

    public func validate() -> AudioCoreSf2Error? {
        guard (0..<Self.maxSlots).contains(slotIndex) else {
            return .invalidSlot
        }
        guard !utf8Path.isEmpty, !utf8Path.utf8.contains(0) else {
            return .invalidArg
        }
        guard bank >= 0, bank <= Int(Int32.max),
              preset >= 0, preset <= Int(Int32.max) else {
            return .invalidArg
        }
        guard (Self.minMaxVoices...Self.maxAllowedVoices).contains(maxVoices) else {
            return .invalidArg
        }
        guard (Int(Int8.min)...Int(Int8.max)).contains(transposeSemitones) else {
            return .invalidArg
        }
        return nil
    }
}

/// Narrow C ABI facade matching `audio-core/include/inpraise_audio_core.h`.
/// Note: `wk_core_set_mod_wheel` is intentionally omitted here because bypassing `enqueueMidi`
/// allows Mod Wheel writes to overtake queued MIDI events in `SpscMidiRing`.
public protocol AudioCoreCABIProviding: AnyObject {
    func create(format: AudioCoreFormat) -> AudioCoreOpaqueHandle?
    func destroy(_ handle: AudioCoreOpaqueHandle)
    func atomicsLockFree(_ handle: AudioCoreOpaqueHandle) -> Bool
    func prepare(_ handle: AudioCoreOpaqueHandle, format: AudioCoreFormat) -> Bool
    func beginSession(_ handle: AudioCoreOpaqueHandle) -> UInt64
    func beginStop(_ handle: AudioCoreOpaqueHandle)
    func enterCallback(_ handle: AudioCoreOpaqueHandle, expectedGeneration: UInt64) -> Bool
    func leaveCallback(_ handle: AudioCoreOpaqueHandle)
    func activeCallbacks(_ handle: AudioCoreOpaqueHandle) -> UInt32
    func enqueueMidi(_ handle: AudioCoreOpaqueHandle, event: AudioCoreMidiWireEvent) -> Bool
    func enqueueArpCommand(_ handle: AudioCoreOpaqueHandle, command: AudioCoreArpCommand) -> Bool
    func popDispatchedMidi(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMidiWireEvent?
    func render(_ handle: AudioCoreOpaqueHandle, buffer: AudioCoreRenderBuffer, renderDurationNs: UInt64, hostDiscontinuity: Bool)
    func resetMetrics(_ handle: AudioCoreOpaqueHandle)
    func getMetrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMetrics
    func enqueuePatchUpdate(_ handle: AudioCoreOpaqueHandle, patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool) -> Bool
    func setChannelMix(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8, mix: ChannelMix) -> Bool
    func setBusMix(_ handle: AudioCoreOpaqueHandle, busIndex: UInt8, mix: BusMix) -> Bool
    func setSoloSlots(_ handle: AudioCoreOpaqueHandle, soloSlotMask: UInt16) -> Bool
    func setTranspose(
        _ handle: AudioCoreOpaqueHandle,
        globalTranspose: Int8,
        hasGlobalTranspose: Bool,
        slotTranspose: [Int8],
        slotMask: UInt16,
        busTranspose: [Int8],
        busMask: UInt8
    ) -> Bool
    func tryGetPatchSnapshot(_ handle: AudioCoreOpaqueHandle) -> (patch: LivePatchState, patchEpoch: UInt64)?
    func loadSlotSf2(_ handle: AudioCoreOpaqueHandle, request: AudioCoreSf2LoadRequest) -> AudioCoreSf2Error?
    func clearSlotInstrument(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8) -> Bool
    func collectRetired(_ handle: AudioCoreOpaqueHandle) -> Bool
    func evictUnusedSamples(_ handle: AudioCoreOpaqueHandle) -> Int
    func getSf2Metrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreSf2RuntimeMetrics?
}

public extension AudioCoreCABIProviding {
    func loadSlotSf2(_ handle: AudioCoreOpaqueHandle, request: AudioCoreSf2LoadRequest) -> AudioCoreSf2Error? { .shutdown }
    func clearSlotInstrument(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8) -> Bool { false }
    func collectRetired(_ handle: AudioCoreOpaqueHandle) -> Bool { false }
    func evictUnusedSamples(_ handle: AudioCoreOpaqueHandle) -> Int { 0 }
    func getSf2Metrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreSf2RuntimeMetrics? { nil }
    func enqueuePatchUpdate(_ handle: AudioCoreOpaqueHandle, patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool) -> Bool { false }
    func setChannelMix(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8, mix: ChannelMix) -> Bool { false }
    func setBusMix(_ handle: AudioCoreOpaqueHandle, busIndex: UInt8, mix: BusMix) -> Bool { false }
    func setSoloSlots(_ handle: AudioCoreOpaqueHandle, soloSlotMask: UInt16) -> Bool { false }
    func setTranspose(
        _ handle: AudioCoreOpaqueHandle,
        globalTranspose: Int8,
        hasGlobalTranspose: Bool,
        slotTranspose: [Int8],
        slotMask: UInt16,
        busTranspose: [Int8],
        busMask: UInt8
    ) -> Bool { false }
    func tryGetPatchSnapshot(_ handle: AudioCoreOpaqueHandle) -> (patch: LivePatchState, patchEpoch: UInt64)? { nil }
}

/// Safe Swift wrapper owning a `WKAudioCore` handle and bridging `MidiEventOutput` to the
/// C++17 SPSC MIDI ring buffer.
///
/// Threading & Ownership Contract:
/// - Control/lifecycle thread owns `init`, `prepare`, `beginSession`, `beginStop`, and `teardown`.
/// - All control-side `MidiEventOutput` callers (`send`, `sendBatch`) are serialized onto a single
///   dedicated serial `producerQueue` (`com.inpraise.audiocore.midi.producer`), guaranteeing the
///   C++ `SpscMidiRing<1024>` single-producer invariant even when Feature A and Feature B emit concurrently.
/// - `renderCallback(...)` runs on the real-time audio render thread: **zero allocations, zero `NSLock`,
///   zero `DispatchQueue.sync`, zero `CoreMIDIEventOutput` calls, and zero logging**.
/// - CC1 Mod Wheel is enqueued as a MIDI CC1 wire event (`0xB0 | ch, 1, value`) so it stays strictly
///   ordered with Note On/Off events.
public final class CoreAudioCoreBridge: MidiEventOutput, PatchRuntimeOutput {
    private enum LifecycleState {
        case active
        case tearingDown
        case destroyed
    }

    enum TeardownObserverEvent {
        case enteredTearingDown
        case waitingForExistingTeardown
        case finishedDestroyed
    }

    private let cabi: AudioCoreCABIProviding
    private let handle: AudioCoreOpaqueHandle
    private let stateLock = NSCondition()
    private let producerQueue: DispatchQueue

    private var lifecycleState: LifecycleState = .active
    private var isTornDown = false
    private var activeControlReads = 0
    var teardownObserverForTest: ((TeardownObserverEvent) -> Void)?
    private var currentSessionGeneration: UInt64 = 0
    private var droppedOnEnqueue: UInt64 = 0
    private var droppedArpCommandsOnEnqueue: UInt64 = 0
    private var droppedPatchUpdatesOnEnqueue: UInt64 = 0

    public init?(
        format: AudioCoreFormat = AudioCoreFormat(),
        cabi: AudioCoreCABIProviding,
        producerQueue: DispatchQueue = DispatchQueue(label: "com.inpraise.audiocore.midi.producer", qos: .userInteractive)
    ) {
        guard let created = cabi.create(format: format) else {
            return nil
        }
        self.cabi = cabi
        self.handle = created
        self.producerQueue = producerQueue
    }

    deinit {
        teardown()
    }

    public var atomicsLockFree: Bool {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return false }
        return cabi.atomicsLockFree(handle)
    }

    public var sessionGeneration: UInt64 {
        stateLock.lock()
        defer { stateLock.unlock() }
        return currentSessionGeneration
    }

    public var overflowDropCount: UInt64 {
        stateLock.lock()
        defer { stateLock.unlock() }
        return droppedOnEnqueue
    }

    public var arpCommandOverflowDropCount: UInt64 {
        stateLock.lock()
        defer { stateLock.unlock() }
        return droppedArpCommandsOnEnqueue
    }

    public var patchUpdateOverflowDropCount: UInt64 {
        stateLock.lock()
        defer { stateLock.unlock() }
        return droppedPatchUpdatesOnEnqueue
    }

    public func prepare(format: AudioCoreFormat) -> Bool {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return false }
        return cabi.prepare(handle, format: format)
    }

    @discardableResult
    public func beginSession() -> UInt64 {
        stateLock.lock()
        guard !isTornDown else {
            stateLock.unlock()
            return 0
        }
        let gen = cabi.beginSession(handle)
        currentSessionGeneration = gen
        stateLock.unlock()
        return gen
    }

    public func beginStop() {
        stateLock.lock()
        guard !isTornDown else {
            stateLock.unlock()
            return
        }
        stateLock.unlock()
        cabi.beginStop(handle)
    }

    public func activeCallbackCount() -> UInt32 {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return 0 }
        return cabi.activeCallbacks(handle)
    }

    /// Control/lifecycle thread only. Must NOT be called from `renderCallback(...)` or `producerQueue`.
    /// Closes admission immediately, waits on `stateLock` (NSCondition) for all admitted control-plane
    /// calls to exit, drains active RT callbacks and `producerQueue`, calls `cabi.destroy(handle)`
    /// **exactly once**, and guarantees every concurrent `teardown()` caller returns only after
    /// `cabi.destroy(handle)` has completed.
    public func teardown() {
        var finishedObserver: ((TeardownObserverEvent) -> Void)?
        stateLock.lock()
        switch lifecycleState {
        case .destroyed:
            stateLock.unlock()
            return
        case .tearingDown:
            let observer = teardownObserverForTest
            if let observer {
                stateLock.unlock()
                observer(.waitingForExistingTeardown)
                stateLock.lock()
            }
            while lifecycleState != .destroyed {
                stateLock.wait()
            }
            stateLock.unlock()
            return
        case .active:
            lifecycleState = .tearingDown
            isTornDown = true
            let observer = teardownObserverForTest
            finishedObserver = observer
            if let observer {
                stateLock.unlock()
                observer(.enteredTearingDown)
                stateLock.lock()
            }
        }

        while activeControlReads > 0 {
            stateLock.wait()
        }
        stateLock.unlock()

        cabi.beginStop(handle)
        while cabi.activeCallbacks(handle) > 0 {
            Thread.sleep(forTimeInterval: 0.0005)
        }
        producerQueue.sync {}
        cabi.destroy(handle)

        stateLock.lock()
        lifecycleState = .destroyed
        stateLock.broadcast()
        stateLock.unlock()
        finishedObserver?(.finishedDestroyed)
    }

    private func beginControlRead() -> Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        guard lifecycleState == .active, !isTornDown else {
            return false
        }
        activeControlReads += 1
        return true
    }

    private func endControlRead() {
        stateLock.lock()
        activeControlReads -= 1
        if activeControlReads == 0 && lifecycleState == .tearingDown {
            stateLock.broadcast()
        }
        stateLock.unlock()
    }

    // MARK: - MidiEventOutput (Control-Side Serialized Single Producer)

    public func send(_ event: MidiEvent) {
        sendBatch([event])
    }

    public func sendBatch(_ events: [MidiEvent]) {
        guard !events.isEmpty else { return }
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return }

        producerQueue.async { [weak self] in
            guard let self else { return }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else { return }

            for event in events {
                let bytes = CoreMIDIPacketEncoder.encode(event)
                let wire = AudioCoreMidiWireEvent(
                    status: bytes[0],
                    data1: bytes[1],
                    data2: bytes[2],
                    sampleOffset: 0
                )
                if !self.cabi.enqueueMidi(self.handle, event: wire) {
                    self.stateLock.lock()
                    self.droppedOnEnqueue += 1
                    self.stateLock.unlock()
                }
            }
        }
    }

    /// Drains the dedicated single-producer queue synchronously (for deterministic tests and stop synchronization).
    public func flushMidiProducerSync() {
        producerQueue.sync {}
    }

    /// Enqueues an arpeggiator or transport command onto the dedicated serial `producerQueue`
    /// so `SpscArpCommandRing` maintains a single-producer invariant without blocking the RT thread.
    public func sendArpCommand(_ command: AudioCoreArpCommand) {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return }

        producerQueue.async { [weak self] in
            guard let self else { return }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else { return }

            if !self.cabi.enqueueArpCommand(self.handle, command: command) {
                self.stateLock.lock()
                self.droppedArpCommandsOnEnqueue += 1
                self.stateLock.unlock()
            }
        }
    }

    public func popDispatchedMidi() -> AudioCoreMidiWireEvent? {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return nil }
        return cabi.popDispatchedMidi(handle)
    }

    // MARK: - Real-Time Audio Render Thread Entry Point

    /// Real-time safe render entry point. Must NOT allocate, lock, log, or call `CoreMIDIEventOutput`.
    @discardableResult
    public func renderCallback(
        expectedGeneration: UInt64,
        buffer: AudioCoreRenderBuffer,
        renderDurationNs: UInt64 = 0,
        hostDiscontinuity: Bool = false
    ) -> Bool {
        guard cabi.enterCallback(handle, expectedGeneration: expectedGeneration) else {
            return false
        }
        cabi.render(handle, buffer: buffer, renderDurationNs: renderDurationNs, hostDiscontinuity: hostDiscontinuity)
        cabi.leaveCallback(handle)
        return true
    }

    public func resetMetrics() {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return }
        cabi.resetMetrics(handle)
    }

    public func metrics() -> AudioCoreMetrics {
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return AudioCoreMetrics() }
        return cabi.getMetrics(handle)
    }

    // MARK: - PatchRuntimeOutput (Control-Side Validated & Serialized)

    @discardableResult
    public func submitPatchUpdate(
        _ patch: LivePatchState,
        flags: PatchUpdateFlags,
        isFadeFrame: Bool,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard Self.isValidPatch(patch, flags: flags) else {
            return .rejectedInvalid
        }
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return .rejectedTornDown }

        producerQueue.async { [weak self] in
            guard let self else {
                completion?(.cancelledOnTeardown)
                return
            }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else {
                completion?(.cancelledOnTeardown)
                return
            }

            let ok = self.cabi.enqueuePatchUpdate(self.handle, patch: patch, flags: flags, isFadeFrame: isFadeFrame)
            if !ok {
                self.stateLock.lock()
                self.droppedPatchUpdatesOnEnqueue += 1
                self.stateLock.unlock()
            }
            completion?(ok ? .enqueued : .droppedByCore)
        }
        return .pendingAsync
    }

    @discardableResult
    public func setChannelMix(
        slotIndex: Int,
        mix: ChannelMix,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard (0..<LivePatchState.maxSlots).contains(slotIndex), Self.isValidChannelMix(mix) else {
            return .rejectedInvalid
        }
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return .rejectedTornDown }

        let idx = UInt8(slotIndex)
        producerQueue.async { [weak self] in
            guard let self else {
                completion?(.cancelledOnTeardown)
                return
            }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else {
                completion?(.cancelledOnTeardown)
                return
            }

            let ok = self.cabi.setChannelMix(self.handle, slotIndex: idx, mix: mix)
            if !ok {
                self.stateLock.lock()
                self.droppedPatchUpdatesOnEnqueue += 1
                self.stateLock.unlock()
            }
            completion?(ok ? .enqueued : .droppedByCore)
        }
        return .pendingAsync
    }

    @discardableResult
    public func setBusMix(
        busIndex: Int,
        mix: BusMix,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        guard (0..<LivePatchState.maxBuses).contains(busIndex), Self.isValidBusMix(mix) else {
            return .rejectedInvalid
        }
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return .rejectedTornDown }

        let idx = UInt8(busIndex)
        producerQueue.async { [weak self] in
            guard let self else {
                completion?(.cancelledOnTeardown)
                return
            }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else {
                completion?(.cancelledOnTeardown)
                return
            }

            let ok = self.cabi.setBusMix(self.handle, busIndex: idx, mix: mix)
            if !ok {
                self.stateLock.lock()
                self.droppedPatchUpdatesOnEnqueue += 1
                self.stateLock.unlock()
            }
            completion?(ok ? .enqueued : .droppedByCore)
        }
        return .pendingAsync
    }

    @discardableResult
    public func setSoloSlots(
        _ soloSlots: Set<Int>,
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        var mask: UInt16 = 0
        for idx in soloSlots {
            guard (0..<LivePatchState.maxSlots).contains(idx) else {
                return .rejectedInvalid
            }
            mask |= UInt16(1 << idx)
        }
        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return .rejectedTornDown }

        producerQueue.async { [weak self] in
            guard let self else {
                completion?(.cancelledOnTeardown)
                return
            }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else {
                completion?(.cancelledOnTeardown)
                return
            }

            let ok = self.cabi.setSoloSlots(self.handle, soloSlotMask: mask)
            if !ok {
                self.stateLock.lock()
                self.droppedPatchUpdatesOnEnqueue += 1
                self.stateLock.unlock()
            }
            completion?(ok ? .enqueued : .droppedByCore)
        }
        return .pendingAsync
    }

    @discardableResult
    public func setTranspose(
        globalTranspose: Int?,
        slotTransposes: [Int: Int],
        busTransposes: [Int: Int],
        completion: ((PatchEnqueueResult) -> Void)? = nil
    ) -> PatchDispatchStatus {
        if let g = globalTranspose, !(-128...127).contains(g) {
            return .rejectedInvalid
        }
        var slotArray = [Int8](repeating: 0, count: LivePatchState.maxSlots)
        var slotMask: UInt16 = 0
        for (idx, val) in slotTransposes {
            guard (0..<LivePatchState.maxSlots).contains(idx), (-128...127).contains(val) else {
                return .rejectedInvalid
            }
            slotArray[idx] = Int8(val)
            slotMask |= UInt16(1 << idx)
        }
        var busArray = [Int8](repeating: 0, count: LivePatchState.maxBuses)
        var busMask: UInt8 = 0
        for (idx, val) in busTransposes {
            guard (0..<LivePatchState.maxBuses).contains(idx), (-128...127).contains(val) else {
                return .rejectedInvalid
            }
            busArray[idx] = Int8(val)
            busMask |= UInt8(1 << idx)
        }

        stateLock.lock()
        let tornDown = isTornDown
        stateLock.unlock()
        guard !tornDown else { return .rejectedTornDown }

        let gVal = Int8(globalTranspose ?? 0)
        let hasG = globalTranspose != nil
        producerQueue.async { [weak self] in
            guard let self else {
                completion?(.cancelledOnTeardown)
                return
            }
            self.stateLock.lock()
            let stillDown = self.isTornDown
            self.stateLock.unlock()
            guard !stillDown else {
                completion?(.cancelledOnTeardown)
                return
            }

            let ok = self.cabi.setTranspose(
                self.handle,
                globalTranspose: gVal,
                hasGlobalTranspose: hasG,
                slotTranspose: slotArray,
                slotMask: slotMask,
                busTranspose: busArray,
                busMask: busMask
            )
            if !ok {
                self.stateLock.lock()
                self.droppedPatchUpdatesOnEnqueue += 1
                self.stateLock.unlock()
            }
            completion?(ok ? .enqueued : .droppedByCore)
        }
        return .pendingAsync
    }

    public func tryReadAppliedPatchEpoch() -> UInt64? {
        guard beginControlRead() else { return nil }
        defer { endControlRead() }
        return cabi.getMetrics(handle).appliedPatchEpoch
    }

    public func tryGetPatchSnapshot() -> (patch: LivePatchState, patchEpoch: UInt64)? {
        guard beginControlRead() else { return nil }
        defer { endControlRead() }
        return cabi.tryGetPatchSnapshot(handle)
    }

    // MARK: - SF2 Control-Plane Contract (M3-3A1; off-RT, non-UI only)

    /// Control-plane wrapper for `wk_core_load_slot_sf2`.
    /// Must NOT be called from the main UI thread or `renderCallback(...)`.
    /// Async background loader queueing is scoped to M3-3A2.
    public func loadSlotSf2ControlPlane(_ request: AudioCoreSf2LoadRequest) -> AudioCoreSf2Error? {
        if let validationError = request.validate() {
            return validationError
        }
        guard beginControlRead() else {
            return .cancelledOnTeardown
        }
        defer { endControlRead() }
        return cabi.loadSlotSf2(handle, request: request)
    }

    /// Control-plane wrapper for `wk_core_clear_slot_instrument`.
    public func clearSlotInstrument(slotIndex: Int) -> Bool {
        guard (0..<AudioCoreSf2LoadRequest.maxSlots).contains(slotIndex) else {
            return false
        }
        guard beginControlRead() else {
            return false
        }
        defer { endControlRead() }
        return cabi.clearSlotInstrument(handle, slotIndex: UInt8(slotIndex))
    }

    /// Control-plane wrapper for `wk_core_collect_retired`.
    /// Periodic off-RT retirement pumping is scoped to M3-3A3.
    @discardableResult
    public func collectRetiredInstrument() -> Bool {
        guard beginControlRead() else {
            return false
        }
        defer { endControlRead() }
        return cabi.collectRetired(handle)
    }

    /// Control-plane wrapper for `wk_core_evict_unused_samples`.
    @discardableResult
    public func evictUnusedSamples() -> Int {
        guard beginControlRead() else {
            return 0
        }
        defer { endControlRead() }
        return cabi.evictUnusedSamples(handle)
    }

    /// Control-plane snapshot wrapper for `wk_core_get_sf2_metrics`.
    public func tryGetSf2Metrics() -> AudioCoreSf2RuntimeMetrics? {
        guard beginControlRead() else {
            return nil
        }
        defer { endControlRead() }
        return cabi.getSf2Metrics(handle)
    }

    // MARK: - Pre-ABI Validation Helpers

    public static func isValidChannelMix(_ mix: ChannelMix) -> Bool {
        mix.volume.isFinite && mix.gain.isFinite && mix.pan.isFinite
    }

    public static func isValidBusMix(_ mix: BusMix) -> Bool {
        mix.volume.isFinite && mix.gain.isFinite && mix.pan.isFinite
    }

    public static func isValidBigReverbStyle(_ style: String?) -> Bool {
        style == nil || style == "Shimmer"
    }

    private static func isValidInt32(_ value: Int) -> Bool {
        value >= Int(Int32.min) && value <= Int(Int32.max)
    }

    public static func isValidChannelEQ(_ eq: ChannelEQParams) -> Bool {
        let bands = [eq.highPass, eq.lowShelf, eq.highShelf, eq.lowPass] + eq.parametricBands
        return eq.outputGain.isFinite && bands.allSatisfy {
            $0.frequency.isFinite && $0.gainDb.isFinite && $0.q.isFinite
        }
    }

    public static func isValidToneParams(_ t: ToneParams) -> Bool {
        guard t.eq.low.isFinite, t.eq.mid.isFinite, t.eq.high.isFinite,
              t.eq.cutOff.isFinite, t.eq.highPass.isFinite,
              isValidChannelEQ(t.channelEQ),
              t.additionalChannelEQs.allSatisfy(isValidChannelEQ),
              t.compressor.threshold.isFinite, t.compressor.ratio.isFinite, t.compressor.mix.isFinite,
              t.compressor.inputGain.isFinite, t.compressor.outputGain.isFinite,
              t.vintageCompress.threshold.isFinite, t.vintageCompress.ratio.isFinite,
              t.vintageCompress.attack.isFinite, t.vintageCompress.release.isFinite,
              t.vintageCompress.knee.isFinite, t.vintageCompress.makeup.isFinite,
              t.vintageCompress.mix.isFinite, t.vintageCompress.color.isFinite,
              t.gain.gainDb.isFinite,
              isValidInt32(t.bitCrusher.resolution), isValidInt32(t.bitCrusher.downsampling),
              t.bitCrusher.drive.isFinite, t.bitCrusher.clipLevel.isFinite, t.bitCrusher.mix.isFinite,
              t.pitchShifter.semitones.isFinite, t.pitchShifter.cents.isFinite, t.pitchShifter.mix.isFinite,
              t.chorus.rate.isFinite, t.chorus.depth.isFinite, t.chorus.dry.isFinite, t.chorus.wet.isFinite,
              t.tremolo.depth.isFinite, t.tremolo.mix.isFinite,
              isValidInt32(t.pulse.filterSlope),
              t.pulse.amount.isFinite, t.pulse.rate.isFinite, t.pulse.phase.isFinite, t.pulse.spin.isFinite,
              t.pulse.offset.isFinite, t.pulse.shape.isFinite, t.pulse.width.isFinite, t.pulse.cutoff.isFinite,
              t.pulse.resonance.isFinite, t.pulse.noiseLevel.isFinite, t.pulse.noisePitch.isFinite, t.pulse.noisePan.isFinite,
              t.echoDelay.feedback.isFinite, t.echoDelay.color.isFinite, t.echoDelay.dry.isFinite, t.echoDelay.wet.isFinite,
              t.reverb.loCut.isFinite, t.reverb.size.isFinite, t.reverb.reflectivity.isFinite, t.reverb.dry.isFinite, t.reverb.wet.isFinite,
              isValidBigReverbStyle(t.bigReverb.style),
              t.bigReverb.size.isFinite, t.bigReverb.decay.isFinite, t.bigReverb.preDelay.isFinite,
              t.bigReverb.tone.isFinite, t.bigReverb.diffusion.isFinite, t.bigReverb.lowEnd.isFinite,
              t.bigReverb.loCut.isFinite, t.bigReverb.dry.isFinite, t.bigReverb.wet.isFinite,
              t.bigReverb.shimmerAmount.isFinite, t.bigReverb.shimmerRegeneration.isFinite,
              t.shimmerVerb.preDelay.isFinite, t.shimmerVerb.loCut.isFinite, t.shimmerVerb.shimmer.isFinite,
              t.shimmerVerb.dry.isFinite, t.shimmerVerb.wet.isFinite,
              t.ambientVerb.decay.isFinite, t.ambientVerb.size.isFinite, t.ambientVerb.preDelay.isFinite,
              t.ambientVerb.modulation.isFinite, t.ambientVerb.diffusion.isFinite, t.ambientVerb.tone.isFinite,
              t.ambientVerb.loCut.isFinite, t.ambientVerb.dry.isFinite, t.ambientVerb.wet.isFinite else {
            return false
        }
        return true
    }

    public static func isValidArpParams(_ arp: ArpeggiatorParams) -> Bool {
        arp.gate.isFinite && arp.swing.isFinite
            && (1...4).contains(arp.octaves)
            && (1...16).contains(arp.patternLength)
            && arp.velocitySteps.allSatisfy(isValidInt32)
    }

    public static func isValidPatch(_ patch: LivePatchState, flags: PatchUpdateFlags) -> Bool {
        if flags.contains(.master), !patch.masterVolume.isFinite {
            return false
        }
        if flags.contains(.transpose), let g = patch.globalTranspose, !(-128...127).contains(g) {
            return false
        }
        for idx in patch.soloSlots where !(0..<LivePatchState.maxSlots).contains(idx) {
            return false
        }
        for slot in patch.slots.prefix(LivePatchState.maxSlots) {
            if flags.contains(.levels), !isValidChannelMix(slot.mix) {
                return false
            }
            if flags.contains(.audioEffects), !isValidToneParams(slot.tone) {
                return false
            }
            if flags.contains(.midi), let arp = slot.arpeggiator, !isValidArpParams(arp) {
                return false
            }
            if flags.contains(.transpose) || flags.contains(.midi), let t = slot.transpose, !(-128...127).contains(t) {
                return false
            }
        }
        for bus in patch.buses.prefix(LivePatchState.maxBuses) {
            if flags.contains(.levels), !isValidBusMix(bus.mix) {
                return false
            }
            if flags.contains(.audioEffects), !isValidToneParams(bus.tone) {
                return false
            }
            if flags.contains(.midi), let arp = bus.arpeggiator, !isValidArpParams(arp) {
                return false
            }
            if flags.contains(.transpose) || flags.contains(.midi), let t = bus.transpose, !(-128...127).contains(t) {
                return false
            }
        }
        return true
    }
}

#if canImport(InPraiseCore)
import InPraiseCore

/// Concrete C ABI provider backed directly by `audio-core/include/inpraise_audio_core.h`.
public final class LiveInPraiseCoreCABI: AudioCoreCABIProviding {
    public init() {}

    public func create(format: AudioCoreFormat) -> AudioCoreOpaqueHandle? {
        var fmt = WKAudioFormat(
            sampleRate: format.sampleRate,
            channelCount: format.channelCount,
            maxFramesPerSlice: format.maxFramesPerSlice
        )
        return wk_core_create(&fmt)
    }

    public func destroy(_ handle: AudioCoreOpaqueHandle) {
        wk_core_destroy(handle)
    }

    public func atomicsLockFree(_ handle: AudioCoreOpaqueHandle) -> Bool {
        wk_core_atomics_lock_free(handle)
    }

    public func prepare(_ handle: AudioCoreOpaqueHandle, format: AudioCoreFormat) -> Bool {
        var fmt = WKAudioFormat(
            sampleRate: format.sampleRate,
            channelCount: format.channelCount,
            maxFramesPerSlice: format.maxFramesPerSlice
        )
        return wk_core_prepare(handle, &fmt)
    }

    public func beginSession(_ handle: AudioCoreOpaqueHandle) -> UInt64 {
        wk_core_begin_session(handle)
    }

    public func beginStop(_ handle: AudioCoreOpaqueHandle) {
        wk_core_begin_stop(handle)
    }

    public func enterCallback(_ handle: AudioCoreOpaqueHandle, expectedGeneration: UInt64) -> Bool {
        wk_core_enter_callback(handle, expectedGeneration)
    }

    public func leaveCallback(_ handle: AudioCoreOpaqueHandle) {
        wk_core_leave_callback(handle)
    }

    public func activeCallbacks(_ handle: AudioCoreOpaqueHandle) -> UInt32 {
        wk_core_active_callbacks(handle)
    }

    public func enqueueMidi(_ handle: AudioCoreOpaqueHandle, event: AudioCoreMidiWireEvent) -> Bool {
        var ev = WKAudioMidiEvent(
            status: event.status,
            data1: event.data1,
            data2: event.data2,
            sampleOffset: event.sampleOffset
        )
        return wk_core_enqueue_midi(handle, &ev)
    }

    public func enqueueArpCommand(_ handle: AudioCoreOpaqueHandle, command: AudioCoreArpCommand) -> Bool {
        var cmd = WKAudioArpCommand()
        cmd.type = command.type.rawValue
        cmd.runtimeId = command.runtimeId
        cmd.sourceId = command.sourceId
        cmd.channel = command.channel
        cmd.note = command.note
        cmd.velocity = command.velocity
        cmd.flag = command.flag
        cmd.gridEpoch = command.gridEpoch
        cmd.arpBusHash = command.arpBusHash
        cmd.hasArpBus = command.hasArpBus
        cmd.bpm = command.bpm
        cmd.params = Self.toCArpParams(command.params, channel: command.arpChannel)
        return wk_core_enqueue_arp_command(handle, &cmd)
    }

    public func popDispatchedMidi(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMidiWireEvent? {
        var ev = WKAudioMidiEvent()
        guard wk_core_pop_dispatched_midi(handle, &ev) else {
            return nil
        }
        return AudioCoreMidiWireEvent(status: ev.status, data1: ev.data1, data2: ev.data2, sampleOffset: ev.sampleOffset)
    }

    public func render(_ handle: AudioCoreOpaqueHandle, buffer: AudioCoreRenderBuffer, renderDurationNs: UInt64, hostDiscontinuity: Bool) {
        var buf = WKAudioRenderBuffer(
            left: buffer.left,
            right: buffer.right,
            frameCount: buffer.frameCount,
            sampleRate: buffer.sampleRate,
            sampleTime: buffer.sampleTime
        )
        wk_core_render(handle, &buf, renderDurationNs, hostDiscontinuity)
    }

    public func resetMetrics(_ handle: AudioCoreOpaqueHandle) {
        wk_core_reset_metrics(handle)
    }

    public func getMetrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMetrics {
        let m = wk_core_get_metrics(handle)
        return AudioCoreMetrics(
            sampleRate: m.sampleRate,
            channelCount: m.channelCount,
            lastFrameCount: m.lastFrameCount,
            callbackCount: m.callbackCount,
            xrunCount: m.xrunCount,
            queuedMidiEvents: m.queuedMidiEvents,
            droppedMidiEvents: m.droppedMidiEvents,
            lastRenderNs: m.lastRenderNs,
            maxRenderNs: m.maxRenderNs,
            currentModWheel: m.currentModWheel,
            appliedResetEpoch: m.appliedResetEpoch,
            currentBeat: m.currentBeat,
            currentBpm: m.currentBpm,
            transportSamples: m.transportSamples,
            transportDiscontinuities: m.transportDiscontinuities,
            invalidMidiOffsets: m.invalidMidiOffsets,
            droppedArpCommands: m.droppedArpCommands,
            dispatchedMidiEvents: m.dispatchedMidiEvents,
            arpClockId: m.arpClockId,
            arpSequenceIndex: m.arpSequenceIndex,
            arpPulseIndex: m.arpPulseIndex,
            arpRejectedCallbacks: m.arpRejectedCallbacks,
            droppedBlockEvents: m.droppedBlockEvents,
            droppedTraceEvents: m.droppedTraceEvents,
            releaseReserveOverflows: m.releaseReserveOverflows,
            panicRecoveryCount: m.panicRecoveryCount,
            activeNoteCount: m.activeNoteCount,
            appliedPatchEpoch: m.appliedPatchEpoch,
            droppedPatchUpdates: m.droppedPatchUpdates,
            droppedFadeUpdates: m.droppedFadeUpdates,
            coalescedFadeUpdates: m.coalescedFadeUpdates
        )
    }

    public func enqueuePatchUpdate(_ handle: AudioCoreOpaqueHandle, patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool) -> Bool {
        var update = WKAudioPatchUpdate()
        update.abiVersion = WK_AUDIO_PATCH_ABI_VERSION
        update.updateFlags = flags.rawValue
        update.masterVolume = patch.masterVolume
        update.hasGlobalTranspose = patch.globalTranspose != nil
        update.globalTranspose = Int8(clamping: patch.globalTranspose ?? 0)
        var soloMask: UInt16 = 0
        for idx in patch.soloSlots where (0..<Int(WK_AUDIO_MAX_SLOTS)).contains(idx) {
            soloMask |= UInt16(1 << idx)
        }
        update.soloSlotMask = soloMask

        var slotMask: UInt16 = 0
        withUnsafeMutablePointer(to: &update.slots) { slotsPtr in
            slotsPtr.withMemoryRebound(to: WKAudioSlotPatchState.self, capacity: Int(WK_AUDIO_MAX_SLOTS)) { buf in
                for (i, slot) in patch.slots.prefix(Int(WK_AUDIO_MAX_SLOTS)).enumerated() {
                    slotMask |= UInt16(1 << i)
                    buf[i] = Self.toCSlotPatchState(slot, index: i)
                }
            }
        }
        update.slotMask = slotMask

        var busMask: UInt8 = 0
        withUnsafeMutablePointer(to: &update.buses) { busesPtr in
            busesPtr.withMemoryRebound(to: WKAudioBusPatchState.self, capacity: Int(WK_AUDIO_MAX_BUSES)) { buf in
                for (i, bus) in patch.buses.prefix(Int(WK_AUDIO_MAX_BUSES)).enumerated() {
                    busMask |= UInt8(1 << i)
                    buf[i] = Self.toCBusPatchState(bus)
                }
            }
        }
        update.busMask = busMask

        return wk_core_enqueue_patch_update(handle, &update, isFadeFrame)
    }

    public func setChannelMix(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8, mix: ChannelMix) -> Bool {
        var cMix = Self.toCChannelMix(mix)
        return wk_core_set_channel_mix(handle, slotIndex, &cMix)
    }

    public func setBusMix(_ handle: AudioCoreOpaqueHandle, busIndex: UInt8, mix: BusMix) -> Bool {
        var cMix = Self.toCBusMix(mix)
        return wk_core_set_bus_mix(handle, busIndex, &cMix)
    }

    public func setSoloSlots(_ handle: AudioCoreOpaqueHandle, soloSlotMask: UInt16) -> Bool {
        wk_core_set_solo_slots(handle, soloSlotMask)
    }

    public func setTranspose(
        _ handle: AudioCoreOpaqueHandle,
        globalTranspose: Int8,
        hasGlobalTranspose: Bool,
        slotTranspose: [Int8],
        slotMask: UInt16,
        busTranspose: [Int8],
        busMask: UInt8
    ) -> Bool {
        var slotsPadded = [Int8](repeating: 0, count: Int(WK_AUDIO_MAX_SLOTS))
        for (i, v) in slotTranspose.prefix(Int(WK_AUDIO_MAX_SLOTS)).enumerated() {
            slotsPadded[i] = v
        }
        var busesPadded = [Int8](repeating: 0, count: Int(WK_AUDIO_MAX_BUSES))
        for (i, v) in busTranspose.prefix(Int(WK_AUDIO_MAX_BUSES)).enumerated() {
            busesPadded[i] = v
        }
        return slotsPadded.withUnsafeBufferPointer { sPtr in
            busesPadded.withUnsafeBufferPointer { bPtr in
                wk_core_set_transpose(
                    handle,
                    globalTranspose,
                    hasGlobalTranspose,
                    sPtr.baseAddress,
                    slotMask,
                    bPtr.baseAddress,
                    busMask
                )
            }
        }
    }

    public func tryGetPatchSnapshot(_ handle: AudioCoreOpaqueHandle) -> (patch: LivePatchState, patchEpoch: UInt64)? {
        var snap = WKAudioPatchSnapshot()
        guard wk_core_try_get_patch_snapshot(handle, &snap) else {
            return nil
        }
        var soloSlots: Set<Int> = []
        for i in 0..<Int(WK_AUDIO_MAX_SLOTS) where (snap.soloSlotMask & UInt16(1 << i)) != 0 {
            soloSlots.insert(i)
        }
        var slots: [LivePatchSlot] = []
        slots.reserveCapacity(Int(WK_AUDIO_MAX_SLOTS))
        withUnsafePointer(to: &snap.slots) { slotsPtr in
            slotsPtr.withMemoryRebound(to: WKAudioSlotPatchState.self, capacity: Int(WK_AUDIO_MAX_SLOTS)) { buf in
                for i in 0..<Int(WK_AUDIO_MAX_SLOTS) {
                    slots.append(Self.fromCSlotPatchState(buf[i], index: i))
                }
            }
        }
        var buses: [LivePatchBus] = []
        buses.reserveCapacity(Int(WK_AUDIO_MAX_BUSES))
        withUnsafePointer(to: &snap.buses) { busesPtr in
            busesPtr.withMemoryRebound(to: WKAudioBusPatchState.self, capacity: Int(WK_AUDIO_MAX_BUSES)) { buf in
                for i in 0..<Int(WK_AUDIO_MAX_BUSES) {
                    buses.append(Self.fromCBusPatchState(buf[i], index: i))
                }
            }
        }
        let patch = LivePatchState(
            slots: slots,
            buses: buses,
            soloSlots: soloSlots,
            masterVolume: snap.masterVolume,
            globalTranspose: snap.hasGlobalTranspose ? Int(snap.globalTranspose) : nil
        )
        return (patch, snap.patchEpoch)
    }

    private static func toCChannelMix(_ mix: ChannelMix) -> WKAudioChannelMix {
        WKAudioChannelMix(enabled: mix.enabled, muted: mix.muted, volume: mix.volume, gain: mix.gain, pan: mix.pan)
    }

    private static func toCBusMix(_ mix: BusMix) -> WKAudioBusMix {
        WKAudioBusMix(enabled: mix.enabled, solo: mix.solo, volume: mix.volume, gain: mix.gain, pan: mix.pan)
    }

    private static func toCArpParams(_ p: ArpeggiatorParams, channel: UInt8 = 0) -> WKAudioArpParams {
        var out = WKAudioArpParams()
        out.enabled = p.enabled
        out.direction = UInt8(ArpeggiatorDirection.allCases.firstIndex(of: p.direction) ?? 0)
        out.rate = UInt8(ArpeggiatorRate.allCases.firstIndex(of: p.rate) ?? 5)
        out.octaves = UInt8(clamping: p.octaves)
        out.variation = UInt8(clamping: p.variation)
        out.gate = p.gate
        out.swing = p.swing
        out.latch = p.latch
        out.velocityStepCount = UInt8(min(p.velocitySteps.count, 16))
        withUnsafeMutablePointer(to: &out.velocitySteps) { ptr in
            ptr.withMemoryRebound(to: Int32.self, capacity: 16) { buf in
                for (i, v) in p.velocitySteps.prefix(16).enumerated() {
                    buf[i] = Int32(clamping: v)
                }
            }
        }
        out.patternLength = UInt8(clamping: p.patternLength)
        out.continuous = p.continuous
        out.channel = channel
        return out
    }

    private static func toCSlotPatchState(_ slot: LivePatchSlot, index: Int) -> WKAudioSlotPatchState {
        var out = WKAudioSlotPatchState()
        switch slot.engineType {
        case .sf2: out.engineType = UInt8(WK_ENGINE_SF2.rawValue)
        case .sampler: out.engineType = UInt8(WK_ENGINE_SAMPLER.rawValue)
        case .auv3: out.engineType = UInt8(WK_ENGINE_AUV3.rawValue)
        case .empty: out.engineType = UInt8(WK_ENGINE_EMPTY.rawValue)
        }
        out.hasTranspose = slot.transpose != nil
        out.transpose = Int8(clamping: slot.transpose ?? 0)
        out.hasArpeggiator = slot.arpeggiator != nil
        if let arp = slot.arpeggiator { out.arpeggiator = toCArpParams(arp, channel: UInt8(clamping: index)) }
        out.hasMidiTransposer = slot.midiTransposer != nil
        if let mt = slot.midiTransposer { out.midiTransposer = WKAudioMidiTransposerParams(enabled: mt.enabled) }
        out.mix = toCChannelMix(slot.mix)
        out.tone = toCToneParams(slot.tone)
        return out
    }

    private static func toCBusPatchState(_ bus: LivePatchBus) -> WKAudioBusPatchState {
        var out = WKAudioBusPatchState()
        out.hasTranspose = bus.transpose != nil
        out.transpose = Int8(clamping: bus.transpose ?? 0)
        out.hasArpeggiator = bus.arpeggiator != nil
        if let arp = bus.arpeggiator { out.arpeggiator = toCArpParams(arp) }
        out.hasMidiTransposer = bus.midiTransposer != nil
        if let mt = bus.midiTransposer { out.midiTransposer = WKAudioMidiTransposerParams(enabled: mt.enabled) }
        out.mix = toCBusMix(bus.mix)
        out.tone = toCToneParams(bus.tone)
        return out
    }

    private static func toCEQBand(_ b: ChannelEQBandParams) -> WKAudioEQBandParams {
        WKAudioEQBandParams(enabled: b.enabled, frequency: b.frequency, gainDb: b.gainDb, q: b.q)
    }

    private static func toCChannelEQ(_ eq: ChannelEQParams) -> WKAudioChannelEQParams {
        var out = WKAudioChannelEQParams()
        out.enabled = eq.enabled
        out.highPassSlope = UInt8(eq.highPassSlope.rawValue)
        out.lowPassSlope = UInt8(eq.lowPassSlope.rawValue)
        out.parametricBandCount = UInt8(min(eq.parametricBands.count, Int(WK_AUDIO_MAX_EQ_BANDS)))
        out.highPass = toCEQBand(eq.highPass)
        out.lowShelf = toCEQBand(eq.lowShelf)
        withUnsafeMutablePointer(to: &out.parametricBands) { ptr in
            ptr.withMemoryRebound(to: WKAudioEQBandParams.self, capacity: Int(WK_AUDIO_MAX_EQ_BANDS)) { buf in
                for (i, band) in eq.parametricBands.prefix(Int(WK_AUDIO_MAX_EQ_BANDS)).enumerated() {
                    buf[i] = toCEQBand(band)
                }
            }
        }
        out.highShelf = toCEQBand(eq.highShelf)
        out.lowPass = toCEQBand(eq.lowPass)
        out.outputGain = eq.outputGain
        return out
    }

    private static func toCToneParams(_ t: ToneParams) -> WKAudioToneParams {
        var out = WKAudioToneParams()
        out.eq = WKAudioEQParams(enabled: t.eq.enabled, low: t.eq.low, mid: t.eq.mid, high: t.eq.high, cutOff: t.eq.cutOff, highPass: t.eq.highPass)
        out.channelEQ = toCChannelEQ(t.channelEQ)
        out.additionalChannelEQCount = UInt8(min(t.additionalChannelEQs.count, Int(WK_AUDIO_MAX_EXTRA_EQS)))
        withUnsafeMutablePointer(to: &out.additionalChannelEQs) { ptr in
            ptr.withMemoryRebound(to: WKAudioChannelEQParams.self, capacity: Int(WK_AUDIO_MAX_EXTRA_EQS)) { buf in
                for (i, eq) in t.additionalChannelEQs.prefix(Int(WK_AUDIO_MAX_EXTRA_EQS)).enumerated() {
                    buf[i] = toCChannelEQ(eq)
                }
            }
        }
        out.compressor = WKAudioCompressorParams(enabled: t.compressor.enabled, threshold: t.compressor.threshold, ratio: t.compressor.ratio, mix: t.compressor.mix, inputGain: t.compressor.inputGain, outputGain: t.compressor.outputGain)
        out.vintageCompress = WKAudioVintageCompressParams(enabled: t.vintageCompress.enabled, autoGain: t.vintageCompress.autoGain, threshold: t.vintageCompress.threshold, ratio: t.vintageCompress.ratio, attack: t.vintageCompress.attack, release: t.vintageCompress.release, knee: t.vintageCompress.knee, makeup: t.vintageCompress.makeup, mix: t.vintageCompress.mix, color: t.vintageCompress.color)
        out.gain = WKAudioGainEffectParams(enabled: t.gain.enabled, gainDb: t.gain.gainDb)
        out.bitCrusher = WKAudioBitCrusherParams(enabled: t.bitCrusher.enabled, clipMode: UInt8(BitCrusherClipMode.allCases.firstIndex(of: t.bitCrusher.clipMode) ?? 0), resolution: Int32(clamping: t.bitCrusher.resolution), downsampling: Int32(clamping: t.bitCrusher.downsampling), drive: t.bitCrusher.drive, clipLevel: t.bitCrusher.clipLevel, mix: t.bitCrusher.mix)
        out.pitchShifter = WKAudioPitchShifterParams(enabled: t.pitchShifter.enabled, stereoLink: UInt8(PitchStereoLink.allCases.firstIndex(of: t.pitchShifter.stereoLink) ?? 0), latencyComp: t.pitchShifter.latencyComp, semitones: t.pitchShifter.semitones, cents: t.pitchShifter.cents, mix: t.pitchShifter.mix)
        out.chorus = WKAudioChorusParams(enabled: t.chorus.enabled, rate: t.chorus.rate, depth: t.chorus.depth, dry: t.chorus.dry, wet: t.chorus.wet)
        out.tremolo = WKAudioTremoloParams(enabled: t.tremolo.enabled, note: UInt8(NoteDivision.allCases.firstIndex(of: t.tremolo.note) ?? 5), shape: UInt8(TremoloShape.allCases.firstIndex(of: t.tremolo.shape) ?? 0), stereo: t.tremolo.stereo, depth: t.tremolo.depth, mix: t.tremolo.mix)
        out.pulse = WKAudioPulseParams(enabled: t.pulse.enabled, sync: t.pulse.sync, spinMode: t.pulse.spinMode, invert: t.pulse.invert, noise: t.pulse.noise, note: UInt8(PulseNote.allCases.firstIndex(of: t.pulse.note) ?? 3), waveform: UInt8(PulseWaveform.allCases.firstIndex(of: t.pulse.waveform) ?? 2), filterType: UInt8(SynthFilterType.allCases.firstIndex(of: t.pulse.filterType) ?? 0), noiseType: UInt8(NoiseType.allCases.firstIndex(of: t.pulse.noiseType) ?? 0), filterSlope: Int32(clamping: t.pulse.filterSlope), amount: t.pulse.amount, rate: t.pulse.rate, phase: t.pulse.phase, spin: t.pulse.spin, offset: t.pulse.offset, shape: t.pulse.shape, width: t.pulse.width, cutoff: t.pulse.cutoff, resonance: t.pulse.resonance, noiseLevel: t.pulse.noiseLevel, noisePitch: t.pulse.noisePitch, noisePan: t.pulse.noisePan)
        out.echoDelay = WKAudioEchoDelayParams(enabled: t.echoDelay.enabled, note: UInt8(NoteDivision.allCases.firstIndex(of: t.echoDelay.note) ?? 5), feedback: t.echoDelay.feedback, color: t.echoDelay.color, dry: t.echoDelay.dry, wet: t.echoDelay.wet)
        out.reverb = WKAudioReverbParams(enabled: t.reverb.enabled, loCut: t.reverb.loCut, size: t.reverb.size, reflectivity: t.reverb.reflectivity, dry: t.reverb.dry, wet: t.reverb.wet)
        out.bigReverb = WKAudioBigReverbParams(enabled: t.bigReverb.enabled, style: toCBigReverbStyle(t.bigReverb.style), size: t.bigReverb.size, decay: t.bigReverb.decay, preDelay: t.bigReverb.preDelay, tone: t.bigReverb.tone, diffusion: t.bigReverb.diffusion, lowEnd: t.bigReverb.lowEnd, loCut: t.bigReverb.loCut, dry: t.bigReverb.dry, wet: t.bigReverb.wet, shimmerAmount: t.bigReverb.shimmerAmount, shimmerRegeneration: t.bigReverb.shimmerRegeneration)
        out.shimmerVerb = WKAudioShimmerVerbParams(enabled: t.shimmerVerb.enabled, preDelay: t.shimmerVerb.preDelay, loCut: t.shimmerVerb.loCut, shimmer: t.shimmerVerb.shimmer, dry: t.shimmerVerb.dry, wet: t.shimmerVerb.wet)
        out.ambientVerb = WKAudioAmbientVerbParams(enabled: t.ambientVerb.enabled, style: UInt8(AmbientVerbStyle.allCases.firstIndex(of: t.ambientVerb.style) ?? 0), decay: t.ambientVerb.decay, size: t.ambientVerb.size, preDelay: t.ambientVerb.preDelay, modulation: t.ambientVerb.modulation, diffusion: t.ambientVerb.diffusion, tone: t.ambientVerb.tone, loCut: t.ambientVerb.loCut, dry: t.ambientVerb.dry, wet: t.ambientVerb.wet)
        return out
    }

    private static func toCBigReverbStyle(_ style: String?) -> UInt8 {
        switch style {
        case "Shimmer": return 1
        default: return 0
        }
    }

    private static func fromCBigReverbStyle(_ raw: UInt8) -> String? {
        switch raw {
        case 1: return "Shimmer"
        default: return nil
        }
    }

    private static func fromCEQBand(_ b: WKAudioEQBandParams) -> ChannelEQBandParams {
        ChannelEQBandParams(enabled: b.enabled, frequency: b.frequency, gainDb: b.gainDb, q: b.q)
    }

    private static func fromCChannelEQ(_ eq: WKAudioChannelEQParams) -> ChannelEQParams {
        var mutable = eq
        let count = min(Int(eq.parametricBandCount), Int(WK_AUDIO_MAX_EQ_BANDS))
        var bands: [ChannelEQBandParams] = []
        bands.reserveCapacity(count)
        withUnsafePointer(to: &mutable.parametricBands) { ptr in
            ptr.withMemoryRebound(to: WKAudioEQBandParams.self, capacity: Int(WK_AUDIO_MAX_EQ_BANDS)) { buf in
                for i in 0..<count {
                    bands.append(fromCEQBand(buf[i]))
                }
            }
        }
        return ChannelEQParams(
            enabled: eq.enabled,
            highPass: fromCEQBand(eq.highPass),
            highPassSlope: ChannelEQSlope(rawValue: Int(eq.highPassSlope)) ?? .db12,
            lowShelf: fromCEQBand(eq.lowShelf),
            parametricBands: bands,
            highShelf: fromCEQBand(eq.highShelf),
            lowPass: fromCEQBand(eq.lowPass),
            lowPassSlope: ChannelEQSlope(rawValue: Int(eq.lowPassSlope)) ?? .db12,
            outputGain: eq.outputGain
        )
    }

    private static func fromCToneParams(_ t: WKAudioToneParams) -> ToneParams {
        var mutable = t
        let extraCount = min(Int(t.additionalChannelEQCount), Int(WK_AUDIO_MAX_EXTRA_EQS))
        var extras: [ChannelEQParams] = []
        extras.reserveCapacity(extraCount)
        withUnsafePointer(to: &mutable.additionalChannelEQs) { ptr in
            ptr.withMemoryRebound(to: WKAudioChannelEQParams.self, capacity: Int(WK_AUDIO_MAX_EXTRA_EQS)) { buf in
                for i in 0..<extraCount {
                    extras.append(fromCChannelEQ(buf[i]))
                }
            }
        }

        let bitClipCases = BitCrusherClipMode.allCases
        let bitClip = Int(t.bitCrusher.clipMode) < bitClipCases.count ? bitClipCases[Int(t.bitCrusher.clipMode)] : .clip
        let stereoCases = PitchStereoLink.allCases
        let stereoLink = Int(t.pitchShifter.stereoLink) < stereoCases.count ? stereoCases[Int(t.pitchShifter.stereoLink)] : .normal
        let noteCases = NoteDivision.allCases
        let tremoloNote = Int(t.tremolo.note) < noteCases.count ? noteCases[Int(t.tremolo.note)] : .eighth
        let tremoloShapeCases = TremoloShape.allCases
        let tremoloShape = Int(t.tremolo.shape) < tremoloShapeCases.count ? tremoloShapeCases[Int(t.tremolo.shape)] : .sine
        let pulseNoteCases = PulseNote.allCases
        let pulseNote = Int(t.pulse.note) < pulseNoteCases.count ? pulseNoteCases[Int(t.pulse.note)] : .eighth
        let pulseWaveCases = PulseWaveform.allCases
        let pulseWave = Int(t.pulse.waveform) < pulseWaveCases.count ? pulseWaveCases[Int(t.pulse.waveform)] : .sawDown
        let pulseFilterCases = SynthFilterType.allCases
        let pulseFilter = Int(t.pulse.filterType) < pulseFilterCases.count ? pulseFilterCases[Int(t.pulse.filterType)] : .lowPass
        let pulseNoiseCases = NoiseType.allCases
        let pulseNoise = Int(t.pulse.noiseType) < pulseNoiseCases.count ? pulseNoiseCases[Int(t.pulse.noiseType)] : .white
        let echoNote = Int(t.echoDelay.note) < noteCases.count ? noteCases[Int(t.echoDelay.note)] : .eighth
        let ambientCases = AmbientVerbStyle.allCases
        let ambientStyle = Int(t.ambientVerb.style) < ambientCases.count ? ambientCases[Int(t.ambientVerb.style)] : .Cathedral

        return ToneParams(
            eq: EQParams(enabled: t.eq.enabled, low: t.eq.low, mid: t.eq.mid, high: t.eq.high, cutOff: t.eq.cutOff, highPass: t.eq.highPass),
            velocity: VelocityParams(), // Not represented in WKAudioToneParams
            channelEQ: fromCChannelEQ(t.channelEQ),
            additionalChannelEQs: extras,
            compressor: CompressorParams(enabled: t.compressor.enabled, threshold: t.compressor.threshold, ratio: t.compressor.ratio, mix: t.compressor.mix, inputGain: t.compressor.inputGain, outputGain: t.compressor.outputGain),
            vintageCompress: VintageCompressParams(enabled: t.vintageCompress.enabled, threshold: t.vintageCompress.threshold, ratio: t.vintageCompress.ratio, attack: t.vintageCompress.attack, release: t.vintageCompress.release, knee: t.vintageCompress.knee, makeup: t.vintageCompress.makeup, mix: t.vintageCompress.mix, color: t.vintageCompress.color, autoGain: t.vintageCompress.autoGain),
            gain: GainEffectParams(enabled: t.gain.enabled, gainDb: t.gain.gainDb),
            bitCrusher: BitCrusherParams(enabled: t.bitCrusher.enabled, drive: t.bitCrusher.drive, clipLevel: t.bitCrusher.clipLevel, clipMode: bitClip, resolution: Int(t.bitCrusher.resolution), downsampling: Int(t.bitCrusher.downsampling), mix: t.bitCrusher.mix),
            pitchShifter: PitchShifterParams(enabled: t.pitchShifter.enabled, semitones: t.pitchShifter.semitones, cents: t.pitchShifter.cents, mix: t.pitchShifter.mix, stereoLink: stereoLink, latencyComp: t.pitchShifter.latencyComp),
            chorus: ChorusParams(enabled: t.chorus.enabled, rate: t.chorus.rate, depth: t.chorus.depth, dry: t.chorus.dry, wet: t.chorus.wet),
            tremolo: TremoloParams(enabled: t.tremolo.enabled, note: tremoloNote, depth: t.tremolo.depth, shape: tremoloShape, stereo: t.tremolo.stereo, mix: t.tremolo.mix),
            pulse: PulseParams(enabled: t.pulse.enabled, amount: t.pulse.amount, sync: t.pulse.sync, rate: t.pulse.rate, note: pulseNote, phase: t.pulse.phase, spinMode: t.pulse.spinMode, spin: t.pulse.spin, offset: t.pulse.offset, shape: t.pulse.shape, waveform: pulseWave, invert: t.pulse.invert, width: t.pulse.width, cutoff: t.pulse.cutoff, filterType: pulseFilter, filterSlope: Int(t.pulse.filterSlope), resonance: t.pulse.resonance, noise: t.pulse.noise, noiseType: pulseNoise, noiseLevel: t.pulse.noiseLevel, noisePitch: t.pulse.noisePitch, noisePan: t.pulse.noisePan),
            echoDelay: EchoDelayParams(enabled: t.echoDelay.enabled, note: echoNote, feedback: t.echoDelay.feedback, color: t.echoDelay.color, dry: t.echoDelay.dry, wet: t.echoDelay.wet),
            reverb: ReverbParams(enabled: t.reverb.enabled, loCut: t.reverb.loCut, size: t.reverb.size, reflectivity: t.reverb.reflectivity, dry: t.reverb.dry, wet: t.reverb.wet),
            bigReverb: BigReverbParams(enabled: t.bigReverb.enabled, size: t.bigReverb.size, style: fromCBigReverbStyle(t.bigReverb.style), decay: t.bigReverb.decay, preDelay: t.bigReverb.preDelay, tone: t.bigReverb.tone, diffusion: t.bigReverb.diffusion, lowEnd: t.bigReverb.lowEnd, loCut: t.bigReverb.loCut, dry: t.bigReverb.dry, wet: t.bigReverb.wet, shimmerAmount: t.bigReverb.shimmerAmount, shimmerRegeneration: t.bigReverb.shimmerRegeneration),
            shimmerVerb: ShimmerVerbParams(enabled: t.shimmerVerb.enabled, preDelay: t.shimmerVerb.preDelay, loCut: t.shimmerVerb.loCut, shimmer: t.shimmerVerb.shimmer, dry: t.shimmerVerb.dry, wet: t.shimmerVerb.wet),
            ambientVerb: AmbientVerbParams(enabled: t.ambientVerb.enabled, style: ambientStyle, decay: t.ambientVerb.decay, size: t.ambientVerb.size, preDelay: t.ambientVerb.preDelay, modulation: t.ambientVerb.modulation, diffusion: t.ambientVerb.diffusion, tone: t.ambientVerb.tone, loCut: t.ambientVerb.loCut, dry: t.ambientVerb.dry, wet: t.ambientVerb.wet)
        )
    }

    private static func fromCArpParams(_ p: WKAudioArpParams) -> ArpeggiatorParams {
        var mutable = p
        let stepCount = min(Int(p.velocityStepCount), 16)
        var steps: [Int] = []
        steps.reserveCapacity(stepCount)
        withUnsafePointer(to: &mutable.velocitySteps) { ptr in
            ptr.withMemoryRebound(to: Int32.self, capacity: 16) { buf in
                for i in 0..<stepCount {
                    steps.append(Int(buf[i]))
                }
            }
        }
        let dirCases = ArpeggiatorDirection.allCases
        let dir = Int(p.direction) < dirCases.count ? dirCases[Int(p.direction)] : .up
        let rateCases = ArpeggiatorRate.allCases
        let rate = Int(p.rate) < rateCases.count ? rateCases[Int(p.rate)] : .sixteenth
        return ArpeggiatorParams(
            enabled: p.enabled,
            direction: dir,
            rate: rate,
            octaves: Int(p.octaves),
            variation: Int(p.variation),
            gate: p.gate,
            swing: p.swing,
            latch: p.latch,
            velocitySteps: steps.isEmpty ? ArpeggiatorParams.defaultVelocitySteps : steps,
            patternLength: Int(p.patternLength),
            continuous: p.continuous
        )
    }

    private static func fromCSlotPatchState(_ s: WKAudioSlotPatchState, index: Int) -> LivePatchSlot {
        let engineType: ChannelEngineType
        switch UInt32(s.engineType) {
        case WK_ENGINE_SF2.rawValue: engineType = .sf2
        case WK_ENGINE_SAMPLER.rawValue: engineType = .sampler
        case WK_ENGINE_AUV3.rawValue: engineType = .auv3
        default: engineType = .empty
        }
        return LivePatchSlot(
            id: "slot-\(index + 1)",
            engineType: engineType,
            mix: ChannelMix(enabled: s.mix.enabled, muted: s.mix.muted, volume: s.mix.volume, gain: s.mix.gain, pan: s.mix.pan),
            tone: fromCToneParams(s.tone),
            arpeggiator: s.hasArpeggiator ? fromCArpParams(s.arpeggiator) : nil,
            midiTransposer: s.hasMidiTransposer ? MidiTransposerParams(enabled: s.midiTransposer.enabled) : nil,
            transpose: s.hasTranspose ? Int(s.transpose) : nil
        )
    }

    private static func fromCBusPatchState(_ b: WKAudioBusPatchState, index: Int) -> LivePatchBus {
        LivePatchBus(
            id: "bus-\(index + 1)",
            mix: BusMix(enabled: b.mix.enabled, volume: b.mix.volume, pan: b.mix.pan, solo: b.mix.solo, gain: b.mix.gain),
            tone: fromCToneParams(b.tone),
            arpeggiator: b.hasArpeggiator ? fromCArpParams(b.arpeggiator) : nil,
            midiTransposer: b.hasMidiTransposer ? MidiTransposerParams(enabled: b.midiTransposer.enabled) : nil,
            transpose: b.hasTranspose ? Int(b.transpose) : nil
        )
    }

    public func loadSlotSf2(_ handle: AudioCoreOpaqueHandle, request: AudioCoreSf2LoadRequest) -> AudioCoreSf2Error? {
        if let validationError = request.validate() {
            return validationError
        }
        let code: WKSf2Error = request.utf8Path.withCString { cPath in
            wk_core_load_slot_sf2(
                handle,
                UInt8(request.slotIndex),
                cPath,
                Int32(request.bank),
                Int32(request.preset),
                Int32(request.maxVoices),
                request.channelMask,
                Int8(request.transposeSemitones)
            )
        }
        return AudioCoreSf2Error(cCode: code.rawValue)
    }

    public func clearSlotInstrument(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8) -> Bool {
        wk_core_clear_slot_instrument(handle, slotIndex)
    }

    public func collectRetired(_ handle: AudioCoreOpaqueHandle) -> Bool {
        wk_core_collect_retired(handle)
    }

    public func evictUnusedSamples(_ handle: AudioCoreOpaqueHandle) -> Int {
        Int(clamping: wk_core_evict_unused_samples(handle))
    }

    public func getSf2Metrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreSf2RuntimeMetrics? {
        var cMetrics = WKSf2RuntimeMetrics()
        guard wk_core_get_sf2_metrics(handle, &cMetrics) else {
            return nil
        }
        return AudioCoreSf2RuntimeMetrics(
            budgetLimitBytes: cMetrics.budgetLimitBytes,
            budgetUsedBytes: cMetrics.budgetUsedBytes,
            budgetPeakBytes: cMetrics.budgetPeakBytes,
            samplePoolEntryCount: cMetrics.samplePoolEntryCount,
            activeVoiceCount: cMetrics.activeVoiceCount
        )
    }
}
#endif
