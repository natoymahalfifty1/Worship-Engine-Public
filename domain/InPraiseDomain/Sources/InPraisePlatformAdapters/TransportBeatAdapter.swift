import Foundation
import InPraiseDomain

/// Control-plane musical transport adapter conforming to `BeatTransportProviding`.
///
/// Threading & Real-Time Safety:
/// - Protected by `NSLock` using monotonic `nowSec` clock (`ProcessInfo.systemUptime` by default).
/// - **NOT a sample-accurate audio clock**; the eventual RemoteIO/AUv3 audio engine will provide
///   authoritative sample-counted beat timing through `BeatTransportProviding`.
public final class MusicalTransportAdapter: BeatTransportProviding {
    private let lock = NSLock()
    private let nowSec: () -> TimeInterval

    private var isRunning: Bool = false
    private var anchorBeat: Double = 0.0
    private var anchorTimeSec: TimeInterval
    private var storedBpm: Double = 120.0
    private var storedBeatsPerBar: Double = 4.0
    private var generation: UInt64 = 1

    public private(set) var staleCallbackRejectionCount: Int = 0

    public init(
        bpm: Double = 120.0,
        beatsPerBar: Double = 4.0,
        initialBeat: Double = 0.0,
        nowSec: @escaping () -> TimeInterval = { ProcessInfo.processInfo.systemUptime }
    ) {
        self.nowSec = nowSec
        self.storedBpm = max(bpm, 20.0)
        self.storedBeatsPerBar = max(beatsPerBar, 1.0)
        self.anchorBeat = initialBeat
        self.anchorTimeSec = nowSec()
    }

    public var currentBeat: Double {
        lock.lock()
        defer { lock.unlock() }
        return currentBeatLocked(at: nowSec())
    }

    public var beatsPerBar: Double {
        lock.lock()
        defer { lock.unlock() }
        return storedBeatsPerBar
    }

    public var bpm: Double {
        lock.lock()
        defer { lock.unlock() }
        return storedBpm
    }

    public var transportGeneration: UInt64 {
        lock.lock()
        defer { lock.unlock() }
        return generation
    }

    public func start(atBeat: Double? = nil) {
        lock.lock()
        let now = nowSec()
        if let atBeat {
            anchorBeat = atBeat
        } else {
            anchorBeat = currentBeatLocked(at: now)
        }
        anchorTimeSec = now
        isRunning = true
        generation &+= 1
        lock.unlock()
    }

    public func stop() {
        lock.lock()
        let now = nowSec()
        anchorBeat = currentBeatLocked(at: now)
        anchorTimeSec = now
        isRunning = false
        generation &+= 1
        lock.unlock()
    }

    public func restart() {
        start(atBeat: 0.0)
    }

    public func setTempo(_ newBpm: Double) {
        lock.lock()
        let now = nowSec()
        anchorBeat = currentBeatLocked(at: now)
        anchorTimeSec = now
        storedBpm = max(newBpm, 20.0)
        lock.unlock()
    }

    public func setBeatsPerBar(_ newBeatsPerBar: Double) {
        lock.lock()
        storedBeatsPerBar = max(newBeatsPerBar, 1.0)
        lock.unlock()
    }

    public func setPosition(beat: Double) {
        lock.lock()
        anchorBeat = beat
        anchorTimeSec = nowSec()
        generation &+= 1
        lock.unlock()
    }

    /// Validates that a transport callback belongs to the active `transportGeneration` before running `body`.
    @discardableResult
    public func performIfCurrentGeneration(_ expectedGeneration: UInt64, _ body: (Double) -> Void) -> Bool {
        lock.lock()
        guard expectedGeneration == generation else {
            staleCallbackRejectionCount += 1
            lock.unlock()
            return false
        }
        let beat = currentBeatLocked(at: nowSec())
        lock.unlock()
        body(beat)
        return true
    }

    private func currentBeatLocked(at timeSec: TimeInterval) -> Double {
        guard isRunning else { return anchorBeat }
        let elapsedSec = max(0.0, timeSec - anchorTimeSec)
        return anchorBeat + elapsedSec * (storedBpm / 60.0)
    }
}
