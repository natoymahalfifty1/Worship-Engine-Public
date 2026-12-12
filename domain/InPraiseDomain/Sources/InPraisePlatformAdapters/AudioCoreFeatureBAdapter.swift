import Foundation
import InPraiseDomain

/// Control-plane adapter that transfers Feature B (`ArpeggiatorParams`, notes, disconnect cleanup,
/// panic, grid/runtime updates) and transport BPM updates to the audio-thread-owned C++ scheduler
/// through `CoreAudioCoreBridge`'s single-producer command queue.
///
/// Real-time safety contract:
/// - Never calls `FeatureBRuntimeController` (`NSRecursiveLock`) from the audio render callback.
/// - Precomputes `javaHashCode` for `arpBus` on the control plane so zero strings/heap allocations
///   cross into the audio-thread scheduler.
public final class AudioCoreFeatureBAdapter: BeatTransportProviding {
    private let bridge: CoreAudioCoreBridge
    private let lock = NSLock()

    public private(set) var params: ArpeggiatorParams
    public private(set) var gridState: ArpGridState
    public private(set) var runtimeID: UInt64
    public var channel: Int
    public var beatsPerBar: Double

    public init(
        bridge: CoreAudioCoreBridge,
        params: ArpeggiatorParams = ArpeggiatorParams(),
        gridState: ArpGridState = ArpGridState(),
        channel: Int = 0,
        runtimeID: UInt64 = 1,
        beatsPerBar: Double = 4.0
    ) {
        self.bridge = bridge
        self.params = params
        self.gridState = gridState
        self.channel = min(max(channel, 0), 15)
        self.runtimeID = runtimeID
        self.beatsPerBar = max(beatsPerBar, 1.0)
        syncAllToAudioCore()
    }

    // MARK: - BeatTransportProviding (Snapshot Read from Audio Core Seqlock)

    public var currentBeat: Double {
        bridge.metrics().currentBeat
    }

    public var bpm: Double {
        bridge.metrics().currentBpm
    }

    // MARK: - Control-Plane Feature B & Transport Operations

    public func syncAllToAudioCore() {
        lock.lock()
        let p = params
        let g = gridState
        let rid = runtimeID
        let ch = UInt8(min(max(channel, 0), 15))
        lock.unlock()

        bridge.sendArpCommand(AudioCoreArpCommand(type: .replaceRuntime, runtimeId: rid))
        bridge.sendArpCommand(AudioCoreArpCommand(
            type: .updateGrid,
            gridEpoch: Int32(g.gridEpoch),
            arpBusHash: g.arpBus.map(Self.javaHashCode) ?? 0,
            hasArpBus: g.arpBus != nil
        ))
        bridge.sendArpCommand(AudioCoreArpCommand(type: .setTransportBpm, bpm: g.bpm))
        bridge.sendArpCommand(AudioCoreArpCommand(type: .updateParams, params: p, arpChannel: ch))
    }

    public func updateParams(_ newParams: ArpeggiatorParams) {
        lock.lock()
        params = newParams
        let ch = UInt8(min(max(channel, 0), 15))
        lock.unlock()
        bridge.sendArpCommand(AudioCoreArpCommand(type: .updateParams, params: newParams, arpChannel: ch))
    }

    public func setEnabled(_ enabled: Bool) {
        lock.lock()
        params.enabled = enabled
        lock.unlock()
        bridge.sendArpCommand(AudioCoreArpCommand(type: .setEnabled, flag: enabled))
    }

    public func noteOn(key: ArpInputKey, velocity: Int, replacesChord: Bool = false) {
        let clampedNote = UInt8(min(max(key.note, 0), 127))
        let clampedVel = UInt8(min(max(velocity, 0), 127))
        bridge.sendArpCommand(AudioCoreArpCommand(
            type: .noteOn,
            sourceId: Int32(key.sourceId),
            channel: UInt8(key.channel),
            note: clampedNote,
            velocity: clampedVel,
            flag: replacesChord
        ))
    }

    public func noteOff(key: ArpInputKey) {
        let clampedNote = UInt8(min(max(key.note, 0), 127))
        bridge.sendArpCommand(AudioCoreArpCommand(
            type: .noteOff,
            sourceId: Int32(key.sourceId),
            channel: UInt8(key.channel),
            note: clampedNote
        ))
    }

    public func releaseLatched() {
        bridge.sendArpCommand(AudioCoreArpCommand(type: .releaseLatched))
    }

    public func disconnectSource(sourceId: Int) {
        bridge.sendArpCommand(AudioCoreArpCommand(type: .disconnectSource, sourceId: Int32(sourceId)))
    }

    public func panic() {
        bridge.sendArpCommand(AudioCoreArpCommand(type: .panic))
    }

    public func updateGrid(_ newGrid: ArpGridState) {
        lock.lock()
        gridState = newGrid
        lock.unlock()
        bridge.sendArpCommand(AudioCoreArpCommand(
            type: .updateGrid,
            gridEpoch: Int32(newGrid.gridEpoch),
            arpBusHash: newGrid.arpBus.map(Self.javaHashCode) ?? 0,
            hasArpBus: newGrid.arpBus != nil
        ))
        bridge.sendArpCommand(AudioCoreArpCommand(type: .setTransportBpm, bpm: newGrid.bpm))
    }

    public func replaceRuntime(newRuntimeID: UInt64) {
        lock.lock()
        runtimeID = newRuntimeID
        lock.unlock()
        bridge.sendArpCommand(AudioCoreArpCommand(type: .replaceRuntime, runtimeId: newRuntimeID))
    }

    public func resetTransport(beat: Double = 0.0) {
        bridge.sendArpCommand(AudioCoreArpCommand(type: .resetTransport, bpm: beat))
    }

    private static func javaHashCode(_ s: String) -> Int32 {
        var h: Int32 = 0
        for codeUnit in s.utf16 {
            h = h &* 31 &+ Int32(codeUnit)
        }
        return h
    }
}
