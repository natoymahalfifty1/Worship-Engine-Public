import Foundation
import InPraiseDomain
#if canImport(CoreMIDI)
import CoreMIDI
#endif

public enum MidiInputMessage: Equatable, Sendable {
    case noteOn(sourceID: Int, channel: Int, note: Int, velocity: Int)
    case noteOff(sourceID: Int, channel: Int, note: Int)
    case modWheel(sourceID: Int, channel: Int, value: Int)
    case controlChange(sourceID: Int, channel: Int, controller: Int, value: Int)
}

/// Pure MIDI 1.0 byte-stream parser supporting multi-message packets, running status,
/// velocity-zero Note On -> Note Off, CC1 Mod Wheel, and channel preservation.
public struct CoreMIDIPacketParser {
    private var runningStatus: UInt8 = 0

    public init() {}

    public mutating func reset() {
        runningStatus = 0
    }

    public mutating func parse(bytes: [UInt8], sourceID: Int) -> [MidiInputMessage] {
        var messages: [MidiInputMessage] = []
        var idx = 0

        while idx < bytes.count {
            let byte = bytes[idx]

            // System Real-Time (0xF8...0xFF) does not affect running status.
            if byte >= 0xF8 {
                idx += 1
                continue
            }

            // System Common (0xF0...0xF7) cancels running status.
            if byte >= 0xF0 {
                runningStatus = 0
                if byte == 0xF0 {
                    while idx < bytes.count && bytes[idx] != 0xF7 {
                        idx += 1
                    }
                    idx += 1
                } else if byte == 0xF1 || byte == 0xF3 {
                    idx += 2
                } else if byte == 0xF2 {
                    idx += 3
                } else {
                    idx += 1
                }
                continue
            }

            let status: UInt8
            if byte >= 0x80 {
                status = byte
                runningStatus = byte
                idx += 1
            } else if runningStatus >= 0x80 {
                status = runningStatus
            } else {
                idx += 1
                continue
            }

            let messageType = status & 0xF0
            let channel = Int(status & 0x0F)

            switch messageType {
            case 0x80: // Note Off (2 data bytes)
                guard idx + 1 < bytes.count else { return messages }
                let note = Int(bytes[idx] & 0x7F)
                idx += 2
                messages.append(.noteOff(sourceID: sourceID, channel: channel, note: note))

            case 0x90: // Note On (2 data bytes; velocity 0 == Note Off)
                guard idx + 1 < bytes.count else { return messages }
                let note = Int(bytes[idx] & 0x7F)
                let velocity = Int(bytes[idx + 1] & 0x7F)
                idx += 2
                if velocity == 0 {
                    messages.append(.noteOff(sourceID: sourceID, channel: channel, note: note))
                } else {
                    messages.append(.noteOn(sourceID: sourceID, channel: channel, note: note, velocity: velocity))
                }

            case 0xB0: // Control Change (2 data bytes)
                guard idx + 1 < bytes.count else { return messages }
                let controller = Int(bytes[idx] & 0x7F)
                let value = Int(bytes[idx + 1] & 0x7F)
                idx += 2
                if controller == 1 {
                    messages.append(.modWheel(sourceID: sourceID, channel: channel, value: value))
                } else {
                    messages.append(.controlChange(sourceID: sourceID, channel: channel, controller: controller, value: value))
                }

            case 0xA0, 0xE0: // Poly Pressure / Pitch Bend (2 data bytes)
                guard idx + 1 < bytes.count else { return messages }
                idx += 2

            case 0xC0, 0xD0: // Program Change / Channel Pressure (1 data byte)
                guard idx < bytes.count else { return messages }
                idx += 1

            default:
                break
            }
        }

        return messages
    }
}

/// Routes Core MIDI input packets to Feature B (`FeatureBRuntimeController`) and Feature A (`FeatureARuntimeCoordinator`)
/// with source connection tracking and stale callback generation protection.
///
/// Synchronization & Real-Time Safety:
/// - `stateLock` (`NSLock`) protects short in-memory state reads/writes (`connectedSources`, `sourceGenerations`,
///   `parsersBySource`, `activeNotesBySource`, `sessionGeneration`, `isTornDown`) and is **never** held across
///   external controller callbacks (`featureBController`, `featureACoordinator`), preventing lock inversion.
/// - `dispatchQueue` (a dedicated serial `DispatchQueue`) serializes all controller dispatches (`noteOn`, `noteOff`,
///   `modWheel`) with `disconnectSource` / `teardown` cleanup. Inside `dispatchQueue.sync`, each message re-validates
///   both `sessionGeneration` and per-source `sourceGenerations[sourceID]` under `stateLock` so a disconnect,
///   reconnect, or teardown occurring after parsing cannot be bypassed by a delayed dispatch.
/// - **NOT called on the real-time audio render callback.**
public final class CoreMIDIInputAdapter {
    private let stateLock = NSLock()
    private let dispatchQueue = DispatchQueue(label: "com.inpraise.coremidi.input.dispatch", qos: .userInteractive)
    private var parsersBySource: [Int: CoreMIDIPacketParser] = [:]
    private var connectedSources: Set<Int> = []
    private var sourceGenerations: [Int: UInt64] = [:]
    private var activeNotesBySource: [Int: Set<ArpInputKey>] = [:]
    private var sessionGeneration: UInt64 = 1
    private var isTornDown = false

    private var staleRejections: Int = 0
    private var unhandledMessagesStorage: [MidiInputMessage] = []

    /// Deterministic test-only seam invoked after parsing/initial validation and before entering `dispatchQueue.sync`.
    public var onBeforeControllerDispatchForTesting: ((MidiInputMessage) -> Void)?

    private weak var featureACoordinator: FeatureARuntimeCoordinator?
    private weak var featureBController: FeatureBRuntimeController?

    public init(
        featureACoordinator: FeatureARuntimeCoordinator? = nil,
        featureBController: FeatureBRuntimeController? = nil
    ) {
        self.featureACoordinator = featureACoordinator
        self.featureBController = featureBController
    }

    public var staleCallbackRejectionCount: Int {
        stateLock.lock()
        defer { stateLock.unlock() }
        return staleRejections
    }

    public var lastUnhandledMessages: [MidiInputMessage] {
        stateLock.lock()
        defer { stateLock.unlock() }
        return unhandledMessagesStorage
    }

    public var currentGeneration: UInt64 {
        stateLock.lock()
        defer { stateLock.unlock() }
        return sessionGeneration
    }

    public func currentSourceGeneration(for sourceID: Int) -> UInt64? {
        stateLock.lock()
        defer { stateLock.unlock() }
        return sourceGenerations[sourceID]
    }

    public var activeSourceIDs: Set<Int> {
        stateLock.lock()
        defer { stateLock.unlock() }
        return connectedSources
    }

    public func connectSource(sourceID: Int) {
        stateLock.lock()
        guard !isTornDown else {
            stateLock.unlock()
            return
        }
        connectedSources.insert(sourceID)
        sourceGenerations[sourceID] = (sourceGenerations[sourceID] ?? 0) &+ 1
        if parsersBySource[sourceID] == nil {
            parsersBySource[sourceID] = CoreMIDIPacketParser()
        }
        stateLock.unlock()
    }

    public func disconnectSource(sourceID: Int) {
        dispatchQueue.sync {
            stateLock.lock()
            connectedSources.remove(sourceID)
            sourceGenerations[sourceID] = (sourceGenerations[sourceID] ?? 0) &+ 1
            parsersBySource.removeValue(forKey: sourceID)
            activeNotesBySource.removeValue(forKey: sourceID)
            sessionGeneration &+= 1
            stateLock.unlock()

            featureBController?.disconnectSource(sourceId: sourceID)
        }
    }

    public func teardown() {
        dispatchQueue.sync {
            stateLock.lock()
            isTornDown = true
            let sourcesToClean = Array(connectedSources.union(activeNotesBySource.keys))
            connectedSources.removeAll()
            for sourceID in sourcesToClean {
                sourceGenerations[sourceID] = (sourceGenerations[sourceID] ?? 0) &+ 1
            }
            parsersBySource.removeAll()
            activeNotesBySource.removeAll()
            sessionGeneration &+= 1
            stateLock.unlock()

            for sourceID in sourcesToClean {
                featureBController?.disconnectSource(sourceId: sourceID)
            }
        }
    }

    @discardableResult
    public func handleIncomingBytes(_ bytes: [UInt8], sourceID: Int, expectedGeneration: UInt64) -> [MidiInputMessage] {
        stateLock.lock()
        guard !isTornDown,
              expectedGeneration == sessionGeneration,
              connectedSources.contains(sourceID),
              let capturedSourceGen = sourceGenerations[sourceID] else {
            staleRejections += 1
            stateLock.unlock()
            return []
        }
        var parser = parsersBySource[sourceID] ?? CoreMIDIPacketParser()
        let parsed = parser.parse(bytes: bytes, sourceID: sourceID)
        parsersBySource[sourceID] = parser
        let hook = onBeforeControllerDispatchForTesting
        stateLock.unlock()

        for msg in parsed {
            hook?(msg)
            dispatchMessage(msg, sourceID: sourceID, expectedSessionGen: expectedGeneration, expectedSourceGen: capturedSourceGen)
        }
        return parsed
    }

    private func dispatchMessage(
        _ msg: MidiInputMessage,
        sourceID: Int,
        expectedSessionGen: UInt64,
        expectedSourceGen: UInt64
    ) {
        dispatchQueue.sync {
            stateLock.lock()
            guard !isTornDown,
                  expectedSessionGen == sessionGeneration,
                  connectedSources.contains(sourceID),
                  sourceGenerations[sourceID] == expectedSourceGen else {
                staleRejections += 1
                stateLock.unlock()
                return
            }

            switch msg {
            case let .noteOn(srcID, channel, note, velocity):
                let key = ArpInputKey(sourceId: srcID, channel: channel, note: note)
                activeNotesBySource[srcID, default: []].insert(key)
                stateLock.unlock()
                featureBController?.noteOn(key: key, velocity: velocity)
            case let .noteOff(srcID, channel, note):
                let key = ArpInputKey(sourceId: srcID, channel: channel, note: note)
                activeNotesBySource[srcID]?.remove(key)
                stateLock.unlock()
                featureBController?.noteOff(key: key)
            case let .modWheel(_, channel, value):
                stateLock.unlock()
                try? featureACoordinator?.handleModWheelInput(value, channel: channel)
            case .controlChange:
                unhandledMessagesStorage.append(msg)
                stateLock.unlock()
            }
        }
    }
}
