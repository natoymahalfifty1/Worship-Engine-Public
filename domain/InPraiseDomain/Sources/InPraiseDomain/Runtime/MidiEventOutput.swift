import Foundation

/// Platform-independent MIDI event boundary decoupled from Core MIDI and UIKit.
public enum MidiEvent: Equatable, Sendable {
    case noteOn(channel: Int, note: Int, velocity: Int)
    case noteOff(channel: Int, note: Int)
    case allNotesOff(channel: Int)
    case controlChange(channel: Int, controller: Int, value: Int)

    public static func clampedNoteOn(channel: Int = 0, note: Int, velocity: Int) -> MidiEvent {
        .noteOn(
            channel: min(max(channel, 0), 15),
            note: min(max(note, 0), 127),
            velocity: min(max(velocity, 0), 127)
        )
    }

    public static func clampedNoteOff(channel: Int = 0, note: Int) -> MidiEvent {
        .noteOff(
            channel: min(max(channel, 0), 15),
            note: min(max(note, 0), 127)
        )
    }

    public static func modWheel(channel: Int = 0, value: Int) -> MidiEvent {
        .controlChange(
            channel: min(max(channel, 0), 15),
            controller: 1,
            value: ModWheelUtilities.clamp(value)
        )
    }
}

public protocol MidiEventOutput: AnyObject {
    func send(_ event: MidiEvent)
    func sendBatch(_ events: [MidiEvent])
}

public extension MidiEventOutput {
    func sendBatch(_ events: [MidiEvent]) {
        for event in events {
            send(event)
        }
    }
}

/// Thread-safe in-memory MIDI event sink for deterministic verification and diagnostics.
public final class RecordingMidiEventOutput: MidiEventOutput {
    private let lock = NSLock()
    private var storage: [MidiEvent] = []

    public init() {}

    public func send(_ event: MidiEvent) {
        lock.lock()
        storage.append(event)
        lock.unlock()
    }

    public var events: [MidiEvent] {
        lock.lock()
        defer { lock.unlock() }
        return storage
    }

    public func clear() {
        lock.lock()
        storage.removeAll()
        lock.unlock()
    }
}
