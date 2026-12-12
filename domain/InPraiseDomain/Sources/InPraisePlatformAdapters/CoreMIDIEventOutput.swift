import Foundation
import InPraiseDomain
#if canImport(CoreMIDI)
import CoreMIDI
#endif

public struct CoreMIDIEndpointDescriptor: Hashable, Sendable {
    public let id: Int32
    public let name: String

    public init(id: Int32, name: String) {
        self.id = id
        self.name = name
    }
}

public protocol CoreMIDIPacketSending: AnyObject {
    func availableDestinations() -> [CoreMIDIEndpointDescriptor]
    @discardableResult
    func sendBytes(_ bytes: [UInt8], to destination: CoreMIDIEndpointDescriptor) -> Bool
}

public enum CoreMIDIPacketEncoder {
    /// Serializes a `MidiEvent` into exact MIDI 1.0 3-byte channel voice wire bytes.
    public static func encode(_ event: MidiEvent) -> [UInt8] {
        switch event {
        case let .noteOn(channel, note, velocity):
            let ch = UInt8(min(max(channel, 0), 15))
            let n = UInt8(min(max(note, 0), 127))
            let v = UInt8(min(max(velocity, 0), 127))
            return [0x90 | ch, n, v]
        case let .noteOff(channel, note):
            let ch = UInt8(min(max(channel, 0), 15))
            let n = UInt8(min(max(note, 0), 127))
            return [0x80 | ch, n, 0x00]
        case let .allNotesOff(channel):
            let ch = UInt8(min(max(channel, 0), 15))
            return [0xB0 | ch, 123, 0x00]
        case let .controlChange(channel, controller, value):
            let ch = UInt8(min(max(channel, 0), 15))
            let cc = UInt8(min(max(controller, 0), 127))
            let val = UInt8(min(max(value, 0), 127))
            return [0xB0 | ch, cc, val]
        }
    }
}

#if canImport(CoreMIDI)
public final class CoreMIDIClientTransport: CoreMIDIPacketSending {
    private var client = MIDIClientRef()
    private var outputPort = MIDIPortRef()
    private var isOpen = false
    private let onTopologyChanged: (() -> Void)?

    public init(clientName: String = "InPraiseCoreMIDIOutput", onTopologyChanged: (() -> Void)? = nil) {
        self.onTopologyChanged = onTopologyChanged
        let status = MIDIClientCreateWithBlock(clientName as CFString, &client) { [weak self] notification in
            let msgID = notification.pointee.messageID
            if msgID == .msgObjectAdded || msgID == .msgObjectRemoved || msgID == .msgSetupChanged {
                self?.onTopologyChanged?()
            }
        }
        guard status == noErr else { return }
        let portStatus = MIDIOutputPortCreate(client, "\(clientName).Out" as CFString, &outputPort)
        if portStatus == noErr {
            isOpen = true
        }
    }

    deinit {
        if isOpen {
            MIDIPortDispose(outputPort)
            MIDIClientDispose(client)
        }
    }

    public func availableDestinations() -> [CoreMIDIEndpointDescriptor] {
        let count = MIDIGetNumberOfDestinations()
        var result: [CoreMIDIEndpointDescriptor] = []
        result.reserveCapacity(count)
        for idx in 0..<count {
            let ep = MIDIGetDestination(idx)
            var uniqueID: Int32 = Int32(idx)
            MIDIObjectGetIntegerProperty(ep, kMIDIPropertyUniqueID, &uniqueID)
            var cfName: Unmanaged<CFString>?
            let nameStatus = MIDIObjectGetStringProperty(ep, kMIDIPropertyDisplayName, &cfName)
            let name = (nameStatus == noErr ? cfName?.takeRetainedValue() as String? : nil) ?? "MIDI Out \(idx)"
            result.append(CoreMIDIEndpointDescriptor(id: uniqueID, name: name))
        }
        return result
    }

    @discardableResult
    public func sendBytes(_ bytes: [UInt8], to destination: CoreMIDIEndpointDescriptor) -> Bool {
        guard isOpen, bytes.count == 3 else { return false }
        let count = MIDIGetNumberOfDestinations()
        for idx in 0..<count {
            let ep = MIDIGetDestination(idx)
            var uniqueID: Int32 = Int32(idx)
            MIDIObjectGetIntegerProperty(ep, kMIDIPropertyUniqueID, &uniqueID)
            if uniqueID == destination.id {
                var word: UInt32 = (0x2 << 28) | (0x0 << 24)
                    | (UInt32(bytes[0]) << 16)
                    | (UInt32(bytes[1]) << 8)
                    | UInt32(bytes[2])
                var eventList = MIDIEventList()
                let pkt = MIDIEventListInit(&eventList, ._1_0)
                let added = withUnsafePointer(to: &word) { ptr in
                    MIDIEventListAdd(&eventList, MemoryLayout<MIDIEventList>.size, pkt, 0, 1, ptr)
                }
                guard added != nil else { return false }
                return MIDISendEventList(outputPort, ep, &eventList) == noErr
            }
        }
        return false
    }
}
#endif

/// Bounded, ordered Core MIDI output adapter backed by a fixed-capacity FIFO ring buffer.
///
/// Threading & Real-Time Safety:
/// - `send(_:)` / `sendBatch(_:)` acquire a short `NSLock` to enqueue into a pre-allocated
///   bounded ring buffer (default capacity 1024; oldest dropped on overflow with `droppedEventCount`
///   incremented) and schedule asynchronous flush onto a dedicated serial `DispatchQueue`.
/// - **NOT audio-render-thread safe** (uses `NSLock` + `DispatchQueue`; not lock-free).
///   Audio-thread producers must bridge via a lock-free SPSC ring buffer first.
public final class CoreMIDIEventOutput: MidiEventOutput {
    private let lock = NSLock()
    private let outputQueue: DispatchQueue
    private let transport: CoreMIDIPacketSending
    private let maxQueueCapacity: Int

    private var ringBuffer: [MidiEvent?]
    private var headIndex: Int = 0
    private var tailIndex: Int = 0
    private var queuedCount: Int = 0
    private var activeDestinations: [CoreMIDIEndpointDescriptor] = []
    private var droppedEvents: Int = 0
    private var sendFailures: Int = 0
    private var isTornDown = false

    public init(
        transport: CoreMIDIPacketSending,
        maxQueueCapacity: Int = 1024,
        outputQueue: DispatchQueue = DispatchQueue(label: "com.inpraise.coremidi.output", qos: .userInteractive)
    ) {
        self.transport = transport
        let cap = max(maxQueueCapacity, 1)
        self.maxQueueCapacity = cap
        self.ringBuffer = Array(repeating: nil, count: cap)
        self.outputQueue = outputQueue
        self.activeDestinations = transport.availableDestinations()
    }

    public var droppedEventCount: Int {
        lock.lock()
        defer { lock.unlock() }
        return droppedEvents
    }

    public var sendFailureCount: Int {
        lock.lock()
        defer { lock.unlock() }
        return sendFailures
    }

    public var connectedDestinations: [CoreMIDIEndpointDescriptor] {
        lock.lock()
        defer { lock.unlock() }
        return activeDestinations
    }

    public func refreshDestinations() {
        let updated = transport.availableDestinations()
        lock.lock()
        activeDestinations = updated
        lock.unlock()
    }

    public func send(_ event: MidiEvent) {
        sendBatch([event])
    }

    public func sendBatch(_ events: [MidiEvent]) {
        guard !events.isEmpty else { return }
        lock.lock()
        guard !isTornDown else {
            lock.unlock()
            return
        }
        for event in events {
            enqueueLocked(event)
        }
        lock.unlock()

        outputQueue.async { [weak self] in
            self?.drainQueue()
        }
    }

    /// Synchronously drains pending events on the serial output queue (primarily for deterministic tests and teardown).
    public func flushSync() {
        outputQueue.sync {
            self.drainQueue()
        }
    }

    public func teardown() {
        lock.lock()
        isTornDown = true
        headIndex = 0
        tailIndex = 0
        queuedCount = 0
        for idx in ringBuffer.indices {
            ringBuffer[idx] = nil
        }
        activeDestinations.removeAll()
        lock.unlock()
    }

    private func enqueueLocked(_ event: MidiEvent) {
        if queuedCount == maxQueueCapacity {
            // Overwrite oldest slot at headIndex and advance both head and tail in O(1).
            ringBuffer[headIndex] = event
            headIndex = (headIndex + 1) % maxQueueCapacity
            tailIndex = headIndex
            droppedEvents += 1
        } else {
            ringBuffer[tailIndex] = event
            tailIndex = (tailIndex + 1) % maxQueueCapacity
            queuedCount += 1
        }
    }

    private func dequeueLocked() -> MidiEvent? {
        guard queuedCount > 0 else { return nil }
        let event = ringBuffer[headIndex]
        ringBuffer[headIndex] = nil
        headIndex = (headIndex + 1) % maxQueueCapacity
        queuedCount -= 1
        return event
    }

    private func drainQueue() {
        while true {
            lock.lock()
            if isTornDown {
                lock.unlock()
                return
            }
            guard let event = dequeueLocked() else {
                lock.unlock()
                return
            }
            let destinations = activeDestinations
            lock.unlock()

            let bytes = CoreMIDIPacketEncoder.encode(event)
            for dest in destinations {
                if !transport.sendBytes(bytes, to: dest) {
                    lock.lock()
                    sendFailures += 1
                    lock.unlock()
                }
            }
        }
    }
}
