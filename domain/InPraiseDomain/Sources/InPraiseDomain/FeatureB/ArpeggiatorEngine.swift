import Foundation

public protocol ArpClockCancellation: AnyObject {
    func cancel()
}

public protocol ArpScheduling: AnyObject {
    func scheduleStep(
        afterBeats: Double,
        clockID: UInt64,
        handler: @escaping () -> Void
    ) -> ArpClockCancellation
}

public protocol ArpRandomGenerating: AnyObject {
    func nextInt(upperBound: Int) -> Int
}

public final class SystemArpRandomGenerator: ArpRandomGenerating {
    private var rng = SystemRandomNumberGenerator()
    public init() {}
    public func nextInt(upperBound: Int) -> Int {
        guard upperBound > 1 else { return 0 }
        return Int.random(in: 0..<upperBound, using: &rng)
    }
}

/// Exact Kotlin `kotlin.random.XorWowRandom` port matching `MidiEffectProcessor.randomStep`
/// when `arpBus != nil`.
public struct KotlinXorWowRandom {
    private var x: Int32
    private var y: Int32
    private var z: Int32
    private var w: Int32
    private var v: Int32
    private var addend: Int32

    public init(seed1: Int32, seed2: Int32) {
        self.x = seed1
        self.y = seed2
        self.z = 0
        self.w = 0
        self.v = ~seed1
        let shifted = Int32(bitPattern: UInt32(bitPattern: seed2) >> 4)
        self.addend = (seed1 &<< 10) ^ shifted
        for _ in 0..<64 {
            _ = nextBits32()
        }
    }

    public mutating func nextBits32() -> UInt32 {
        var t = x
        t ^= Int32(bitPattern: UInt32(bitPattern: t) >> 2)
        x = y
        y = z
        z = w
        let v0 = v
        w = v0
        t = (t ^ (t &<< 1)) ^ v0 ^ (v0 &<< 4)
        v = t
        addend = addend &+ 362437
        return UInt32(bitPattern: t &+ addend)
    }

    public mutating func nextInt(upperBound: Int) -> Int {
        guard upperBound > 1 else { return 0 }
        let n = UInt32(upperBound)
        if (n & (0 &- n)) == n {
            let bitCount = n.trailingZeroBitCount
            return Int(nextBits32() >> (32 - bitCount))
        }
        while true {
            let bits = nextBits32() >> 1
            let val = bits % n
            if Int32(bitPattern: bits) &- Int32(bitPattern: val) &+ Int32(bitPattern: n &- 1) >= 0 {
                return Int(val)
            }
        }
    }
}

private extension String {
    var javaHashCode: Int32 {
        var h: Int32 = 0
        for codeUnit in utf16 {
            h = h &* 31 &+ Int32(codeUnit)
        }
        return h
    }
}

public struct ArpInputKey: Hashable, Sendable {
    public let sourceId: Int
    public let channel: Int
    public let note: Int

    public init(sourceId: Int = 0, channel: Int = 0, note: Int) {
        self.sourceId = sourceId
        self.channel = min(max(channel, 0), 15)
        self.note = note
    }
}

public struct ArpNoteVelocity: Equatable, Sendable {
    public let note: Int
    public let velocity: Int

    public init(note: Int, velocity: Int) {
        self.note = note
        self.velocity = velocity
    }
}

public struct HeldArpInput: Equatable, Sendable {
    public let order: UInt64
    public var notes: [ArpNoteVelocity]
    public var deferredRelease: Bool

    public init(order: UInt64, notes: [ArpNoteVelocity], deferredRelease: Bool = false) {
        self.order = order
        self.notes = notes
        self.deferredRelease = deferredRelease
    }
}

public enum ArpOutputEvent: Equatable, Sendable {
    case noteOn(note: Int, velocity: Int)
    case noteOff(note: Int)
}

public struct ArpeggiatorRuntimeState {
    public var arp: ArpeggiatorParams
    public var arpInputs: [ArpInputKey: HeldArpInput] = [:]
    public var orderCounter: UInt64 = 0
    public var clock: ArpClockCancellation?
    public var clockID: UInt64 = 0
    public var runStage: Int = 0
    public var sequenceIndex: Int = 0
    public var pulseIndex: Int = 0
    public var pulseNotes: [Int] = []
    public var arpBus: String? = nil
    public var gridEpoch: Int = 0
    public var currentBeat: Double = 0.0

    public init(arp: ArpeggiatorParams = ArpeggiatorParams()) {
        self.arp = arp
    }
}

/// Pure deterministic state machine for Feature B (`MidiEffectProcessor` ARP Continuous vs Restart).
public final class ArpeggiatorStateMachine {
    public private(set) var runtime: ArpeggiatorRuntimeState
    public private(set) var emittedEvents: [ArpOutputEvent] = []
    private let scheduler: ArpScheduling?
    private let randomGenerator: ArpRandomGenerating

    public init(
        params: ArpeggiatorParams = ArpeggiatorParams(),
        scheduler: ArpScheduling? = nil,
        randomGenerator: ArpRandomGenerating = SystemArpRandomGenerator()
    ) {
        self.runtime = ArpeggiatorRuntimeState(arp: params)
        self.scheduler = scheduler
        self.randomGenerator = randomGenerator
    }

    public func setGridContext(arpBus: String?, gridEpoch: Int = 0, currentBeat: Double = 0.0) {
        runtime.arpBus = arpBus
        runtime.gridEpoch = gridEpoch
        runtime.currentBeat = currentBeat
    }

    public func updateParams(_ params: ArpeggiatorParams) {
        let wasEnabled = runtime.arp.enabled
        let wasLatch = runtime.arp.latch
        runtime.arp = params
        if wasLatch && !params.latch {
            releaseLatched()
        }
        if wasEnabled && !params.enabled {
            setEnabled(false)
        } else if !wasEnabled && params.enabled {
            setEnabled(true)
        } else if !params.continuous && runtime.arpInputs.isEmpty && runtime.clock != nil {
            stopArpIfEmpty()
        }
    }

    public func setEnabled(_ enabled: Bool) {
        runtime.arp.enabled = enabled
        if !enabled {
            runtime.runStage = -1
            cancelClock()
            releasePulse()
            resetCounters()
        } else {
            runtime.runStage = 0
            if !runtime.arpInputs.isEmpty {
                startArp()
            }
        }
    }

    public func noteOn(key: ArpInputKey, velocity: Int, replacesChord: Bool = false) {
        if replacesChord || (runtime.arp.latch && runtime.arpInputs.values.allSatisfy(\.deferredRelease)) {
            runtime.arpInputs.removeAll()
            if !(runtime.arp.continuous && runtime.clock != nil) {
                resetCounters()
            }
        }

        runtime.orderCounter += 1
        let held = HeldArpInput(
            order: runtime.orderCounter,
            notes: [ArpNoteVelocity(note: key.note, velocity: velocity)],
            deferredRelease: false
        )
        runtime.arpInputs[key] = held

        if !(runtime.arp.continuous && runtime.clock != nil) {
            resetCounters()
        }

        if runtime.arp.enabled && runtime.runStage >= 0 {
            startArp()
        }
    }

    public func noteOff(key: ArpInputKey) {
        guard var held = runtime.arpInputs[key] else {
            return
        }
        if runtime.arp.latch {
            held.deferredRelease = true
            runtime.arpInputs[key] = held
            return
        }
        runtime.arpInputs.removeValue(forKey: key)
        if !runtime.arp.continuous {
            resetCounters()
        }
        stopArpIfEmpty()
    }

    public func releaseLatched() {
        let latchedKeys = runtime.arpInputs.filter { $0.value.deferredRelease }.map(\.key)
        for key in latchedKeys {
            runtime.arpInputs.removeValue(forKey: key)
        }
        if !runtime.arp.continuous {
            resetCounters()
        }
        stopArpIfEmpty()
    }

    /// Removes all held/latched notes belonging to `sourceId`, releases any pulse notes
    /// no longer held by remaining sources, and stops/resets if empty in Restart mode.
    public func disconnectSource(sourceId: Int) {
        let keysToRemove = runtime.arpInputs.keys.filter { $0.sourceId == sourceId }
        guard !keysToRemove.isEmpty else {
            return
        }
        var removedNotes: Set<Int> = []
        for key in keysToRemove {
            if let removed = runtime.arpInputs.removeValue(forKey: key) {
                for nv in removed.notes {
                    removedNotes.insert(nv.note)
                }
            }
        }
        if !runtime.arp.continuous {
            resetCounters()
        }
        if runtime.arpInputs.isEmpty {
            stopArpIfEmpty()
        } else {
            let remainingNotes = Set(runtime.arpInputs.values.flatMap(\.notes).map(\.note))
            var keptPulseNotes: [Int] = []
            for pNote in runtime.pulseNotes {
                if removedNotes.contains(pNote) && !remainingNotes.contains(pNote) {
                    emittedEvents.append(.noteOff(note: pNote))
                } else {
                    keptPulseNotes.append(pNote)
                }
            }
            runtime.pulseNotes = keptPulseNotes
        }
    }

    public func stopArpIfEmpty() {
        guard runtime.arpInputs.isEmpty else {
            return
        }
        if runtime.arp.continuous && runtime.runStage >= 0 {
            // Continuous mode preserves clock and counters across empty note gaps.
            releasePulse()
        } else {
            cancelClock()
            releasePulse()
            resetCounters()
        }
    }

    /// Executes a scheduled step if `expectedClockID` matches the active clock generation.
    @discardableResult
    public func handleScheduledTick(expectedClockID: UInt64) -> Bool {
        guard runtime.clockID == expectedClockID, runtime.clock != nil else {
            return false
        }
        runtime.clock = nil
        runtime.currentBeat += runtime.arp.rate.beats
        let keepGoing = playStep(stepBeat: runtime.currentBeat)
        if keepGoing {
            scheduleNextStep()
        }
        return keepGoing
    }

    /// Mirrors `MidiEffectProcessor.playStep`. Returns `true` if clock should continue scheduling.
    @discardableResult
    public func playStep(stepBeat: Double? = nil) -> Bool {
        let beat = stepBeat ?? runtime.currentBeat
        if runtime.arpInputs.isEmpty {
            if runtime.arp.continuous && runtime.runStage >= 0 {
                releasePulse()
                runtime.sequenceIndex += 1
                let len = ArpeggiatorParams.clampPatternLength(runtime.arp.patternLength)
                let cur = (runtime.pulseIndex >= 0 && runtime.pulseIndex < len) ? runtime.pulseIndex : 0
                runtime.pulseIndex = (cur + 1) % len
                return true
            } else {
                cancelClock()
                releasePulse()
                return false
            }
        }

        releasePulse()
        if runtime.runStage < 0 {
            cancelClock()
            return false
        }

        let seq = sequence()
        if seq.isEmpty {
            cancelClock()
            return false
        }

        let picked: ArpNoteVelocity
        if runtime.arp.direction == .random {
            let idx = randomStep(stepBeat: beat, upperBound: seq.count)
            picked = seq[idx]
        } else {
            let stepIdx = runtime.sequenceIndex % seq.count
            picked = seq[stepIdx]
            runtime.sequenceIndex = (runtime.sequenceIndex + 1) % seq.count
        }

        let len = ArpeggiatorParams.clampPatternLength(runtime.arp.patternLength)
        let pIdx = (runtime.pulseIndex >= 0 && runtime.pulseIndex < len) ? runtime.pulseIndex : 0
        runtime.pulseIndex = (pIdx + 1) % len

        let outVel: Int
        if !runtime.arp.velocitySteps.isEmpty {
            let vStep = runtime.arp.velocitySteps[pIdx % runtime.arp.velocitySteps.count]
            if vStep <= 0 {
                // Rest step in Android (`if-gtz v4` skips NoteOn, keeps clock running).
                return true
            }
            outVel = min(max(vStep, 1), 127)
        } else {
            outVel = min(max(picked.velocity, 1), 127)
        }

        runtime.pulseNotes.append(picked.note)
        emittedEvents.append(.noteOn(note: picked.note, velocity: outVel))
        return true
    }

    /// Mirrors `MidiEffectProcessor.randomStep`.
    public func randomStep(stepBeat: Double, upperBound: Int) -> Int {
        guard upperBound > 1 else { return 0 }
        guard let bus = runtime.arpBus else {
            return randomGenerator.nextInt(upperBound: upperBound)
        }
        let busPart = Int64(bus.javaHashCode) &* 31
        let epochPart = Int64(runtime.gridEpoch) &* 131
        let beatBits = Int64(bitPattern: stepBeat.bitPattern)
        let seed = busPart &+ epochPart &+ beatBits
        let seed1 = Int32(truncatingIfNeeded: seed)
        let seed2 = Int32(truncatingIfNeeded: seed >> 32)
        var rng = KotlinXorWowRandom(seed1: seed1, seed2: seed2)
        return rng.nextInt(upperBound: upperBound)
    }

    public func resetCounters() {
        runtime.sequenceIndex = 0
        runtime.pulseIndex = 0
    }

    public func cancelClock() {
        runtime.clockID &+= 1
        runtime.clock?.cancel()
        runtime.clock = nil
    }

    public func releasePulse() {
        for note in runtime.pulseNotes {
            emittedEvents.append(.noteOff(note: note))
        }
        runtime.pulseNotes.removeAll()
    }

    /// Mirrors `MidiEffectProcessor.sequence()`: deduplicates by pitch in insertion order,
    /// expands across `octaves`, orders by `direction`, and applies `variation` (`1...4`).
    public func sequence() -> [ArpNoteVelocity] {
        let orderedInputs = runtime.arpInputs.values.sorted { $0.order < $1.order }
        var seenNotes: Set<Int> = []
        var baseNotes: [ArpNoteVelocity] = []
        for input in orderedInputs {
            for item in input.notes where seenNotes.insert(item.note).inserted {
                baseNotes.append(item)
            }
        }
        guard !baseNotes.isEmpty else { return [] }

        let octaves = min(max(runtime.arp.octaves, 1), 4)
        var expanded: [ArpNoteVelocity] = []
        for oct in 0..<octaves {
            let offset = oct * 12
            for item in baseNotes {
                let n = min(max(item.note + offset, 0), 127)
                expanded.append(ArpNoteVelocity(note: n, velocity: item.velocity))
            }
        }

        let directed: [ArpNoteVelocity]
        switch runtime.arp.direction {
        case .asPlayed, .random:
            directed = expanded
        case .up:
            directed = expanded.sorted { $0.note < $1.note }
        case .down:
            directed = expanded.sorted { $0.note > $1.note }
        case .upDown:
            let asc = expanded.sorted { $0.note < $1.note }
            if asc.count <= 2 {
                directed = asc
            } else {
                directed = asc + asc.dropFirst().dropLast().reversed()
            }
        case .outsideIn:
            let asc = expanded.sorted { $0.note < $1.note }
            var out: [ArpNoteVelocity] = []
            var lo = 0
            var hi = asc.count - 1
            while lo <= hi {
                out.append(asc[lo])
                if lo != hi { out.append(asc[hi]) }
                lo += 1
                hi -= 1
            }
            directed = out
        }

        guard directed.count > 1 else { return directed }
        let variation = min(max(runtime.arp.variation, 1), 4)
        switch variation {
        case 1:
            return directed
        case 2:
            return Array(directed.dropFirst()) + Array(directed.prefix(1))
        case 3:
            var swapped = directed
            var i = 0
            while i + 1 < swapped.count {
                swapped.swapAt(i, i + 1)
                i += 2
            }
            return swapped
        default:
            return directed.reversed()
        }
    }

    private func startArp() {
        if runtime.clock == nil {
            scheduleNextStep()
        }
    }

    private func scheduleNextStep() {
        guard let scheduler else { return }
        runtime.clockID &+= 1
        let cid = runtime.clockID
        runtime.clock = scheduler.scheduleStep(afterBeats: runtime.arp.rate.beats, clockID: cid) { [weak self] in
            self?.handleScheduledTick(expectedClockID: cid)
        }
    }
}
