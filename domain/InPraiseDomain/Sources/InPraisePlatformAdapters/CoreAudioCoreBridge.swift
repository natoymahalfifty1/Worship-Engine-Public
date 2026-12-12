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
        activeNoteCount: UInt32 = 0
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
    }
}

public typealias AudioCoreOpaqueHandle = OpaquePointer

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
public final class CoreAudioCoreBridge: MidiEventOutput {
    private let cabi: AudioCoreCABIProviding
    private let handle: AudioCoreOpaqueHandle
    private let stateLock = NSLock()
    private let producerQueue: DispatchQueue

    private var isTornDown = false
    private var currentSessionGeneration: UInt64 = 0
    private var droppedOnEnqueue: UInt64 = 0
    private var droppedArpCommandsOnEnqueue: UInt64 = 0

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

    /// Waits on the control thread for active RT callbacks to drain, drains the serial MIDI producer queue,
    /// and destroys the owned `WKAudioCore` handle.
    public func teardown() {
        stateLock.lock()
        if isTornDown {
            stateLock.unlock()
            return
        }
        isTornDown = true
        stateLock.unlock()

        cabi.beginStop(handle)
        while cabi.activeCallbacks(handle) > 0 {
            Thread.sleep(forTimeInterval: 0.0005)
        }
        producerQueue.sync {}
        cabi.destroy(handle)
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
}
