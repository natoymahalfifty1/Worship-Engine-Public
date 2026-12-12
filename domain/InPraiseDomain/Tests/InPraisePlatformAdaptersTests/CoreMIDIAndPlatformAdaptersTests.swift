import XCTest
import InPraiseDomain
@testable import InPraisePlatformAdapters

private final class MockCoreMIDITransport: CoreMIDIPacketSending {
    var destinations: [CoreMIDIEndpointDescriptor]
    var sentPackets: [(destination: CoreMIDIEndpointDescriptor, bytes: [UInt8])] = []
    var shouldFailSend = false

    init(destinations: [CoreMIDIEndpointDescriptor] = []) {
        self.destinations = destinations
    }

    func availableDestinations() -> [CoreMIDIEndpointDescriptor] {
        destinations
    }

    func sendBytes(_ bytes: [UInt8], to destination: CoreMIDIEndpointDescriptor) -> Bool {
        if shouldFailSend { return false }
        sentPackets.append((destination, bytes))
        return true
    }
}

private final class ManualAdapterBeatToken: ArpClockCancellation {
    var cancelled = false
    func cancel() { cancelled = true }
}

private final class ManualAdapterBeatScheduler: ArpBeatScheduling {
    struct Item {
        let context: ArpCallbackContext
        let handler: (ArpCallbackContext) -> Void
    }
    var items: [Item] = []

    func schedule(
        context: ArpCallbackContext,
        afterBeats: Double,
        bpm: Double,
        handler: @escaping (ArpCallbackContext) -> Void
    ) -> ArpClockCancellation {
        items.append(Item(context: context, handler: handler))
        return ManualAdapterBeatToken()
    }
}

final class CoreMIDIAndPlatformAdaptersTests: XCTestCase {
    func testMidiPacketSerializationChannelMappingAndOrdering() {
        XCTAssertEqual(CoreMIDIPacketEncoder.encode(.noteOn(channel: 3, note: 60, velocity: 100)), [0x93, 60, 100])
        XCTAssertEqual(CoreMIDIPacketEncoder.encode(.noteOff(channel: 3, note: 60)), [0x83, 60, 0])
        XCTAssertEqual(CoreMIDIPacketEncoder.encode(.modWheel(channel: 5, value: 96)), [0xB5, 1, 96])
        XCTAssertEqual(CoreMIDIPacketEncoder.encode(.allNotesOff(channel: 15)), [0xBF, 123, 0])

        let dest1 = CoreMIDIEndpointDescriptor(id: 101, name: "Synth A")
        let dest2 = CoreMIDIEndpointDescriptor(id: 102, name: "Synth B")
        let transport = MockCoreMIDITransport(destinations: [dest1, dest2])
        let output = CoreMIDIEventOutput(transport: transport, maxQueueCapacity: 16)

        output.sendBatch([
            .noteOn(channel: 0, note: 60, velocity: 100),
            .noteOff(channel: 0, note: 60),
            .modWheel(channel: 0, value: 64),
            .allNotesOff(channel: 0)
        ])
        output.flushSync()

        XCTAssertEqual(transport.sentPackets.count, 8)
        XCTAssertEqual(transport.sentPackets[0].destination, dest1)
        XCTAssertEqual(transport.sentPackets[0].bytes, [0x90, 60, 100])
        XCTAssertEqual(transport.sentPackets[1].destination, dest2)
        XCTAssertEqual(transport.sentPackets[1].bytes, [0x90, 60, 100])
        XCTAssertEqual(transport.sentPackets[2].bytes, [0x80, 60, 0])
        XCTAssertEqual(transport.sentPackets[4].bytes, [0xB0, 1, 64])
        XCTAssertEqual(transport.sentPackets[6].bytes, [0xB0, 123, 0])
    }

    func testDestinationDisconnectReconnectAndBoundedQueueOverflow() {
        let dest1 = CoreMIDIEndpointDescriptor(id: 1, name: "Port 1")
        let dest2 = CoreMIDIEndpointDescriptor(id: 2, name: "Port 2")
        let transport = MockCoreMIDITransport(destinations: [dest1])
        let output = CoreMIDIEventOutput(transport: transport, maxQueueCapacity: 2)

        transport.destinations = [dest1, dest2]
        output.refreshDestinations()
        XCTAssertEqual(output.connectedDestinations.count, 2)

        transport.destinations = [dest2]
        output.refreshDestinations()
        XCTAssertEqual(output.connectedDestinations, [dest2])

        // Overflow bounded queue (capacity 2) with 3 events on paused/serial queue
        output.sendBatch([
            .noteOn(channel: 0, note: 60, velocity: 80),
            .noteOn(channel: 0, note: 64, velocity: 90),
            .noteOn(channel: 0, note: 67, velocity: 100)
        ])
        output.flushSync()
        XCTAssertGreaterThanOrEqual(output.droppedEventCount, 1)
    }

    func testCoreMIDIInputParsingRunningStatusVelocityZeroAndRouting() throws {
        var parser = CoreMIDIPacketParser()
        // Running status on channel 2: NoteOn(60, 100), NoteOn(64, 90), NoteOn(64, 0 -> NoteOff), CC1(77)
        let bytes: [UInt8] = [0x92, 60, 100, 64, 90, 64, 0, 0xB2, 1, 77]
        let parsed = parser.parse(bytes: bytes, sourceID: 7)
        XCTAssertEqual(parsed, [
            .noteOn(sourceID: 7, channel: 2, note: 60, velocity: 100),
            .noteOn(sourceID: 7, channel: 2, note: 64, velocity: 90),
            .noteOff(sourceID: 7, channel: 2, note: 64),
            .modWheel(sourceID: 7, channel: 2, value: 77)
        ])

        let sA = PresetState(id: "A", name: "Scene A", snapshot: PresetStateSnapshot(modWheel: 10))
        let session = PresetStateSession(states: [sA], activeId: "A")
        session.apply(state: sA)
        let midiOut = RecordingMidiEventOutput()
        let fa = try FeatureARuntimeCoordinator(session: session, midiOutput: midiOut)
        let fb = FeatureBRuntimeController(params: ArpeggiatorParams(enabled: true, direction: .asPlayed))

        let inputAdapter = CoreMIDIInputAdapter(featureACoordinator: fa, featureBController: fb)
        inputAdapter.connectSource(sourceID: 1)
        inputAdapter.connectSource(sourceID: 2)
        let gen = inputAdapter.currentGeneration

        // Duplicate pitch 60 from two sources preserves both source keys
        inputAdapter.handleIncomingBytes([0x90, 60, 100, 0xB0, 1, 88], sourceID: 1, expectedGeneration: gen)
        inputAdapter.handleIncomingBytes([0x90, 60, 90], sourceID: 2, expectedGeneration: gen)
        XCTAssertEqual(fb.engine.runtime.arpInputs.count, 2)
        XCTAssertEqual(fa.session.currentModWheel, 88)
        XCTAssertEqual(fa.session.states[0].snapshot.modWheel, 88)

        // Disconnect source 1 -> stale callback with old generation is rejected
        inputAdapter.disconnectSource(sourceID: 1)
        let rejected = inputAdapter.handleIncomingBytes([0x90, 64, 100], sourceID: 1, expectedGeneration: gen)
        XCTAssertTrue(rejected.isEmpty)
        XCTAssertEqual(inputAdapter.staleCallbackRejectionCount, 1)
    }

    func testAtomicFileStoreReconstructionAndExplicitNullPreservation() throws {
        let tempDir = FileManager.default.temporaryDirectory.appendingPathComponent("inpraise-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: tempDir) }
        let fileURL = tempDir.appendingPathComponent("preset_session.json")

        let store1 = AtomicFilePresetStateStore(fileURL: fileURL)
        let sA = PresetState(
            id: "A",
            name: "Scene A",
            snapshot: PresetStateSnapshot(
                slots: [PresetStateSlotSnapshot(slotID: "slot-0")],
                buses: [PresetStateBusSnapshot(id: "bus-0", midi: nil)],
                modWheel: nil
            )
        )
        let sB = PresetState(id: "B", name: "Scene B", snapshot: PresetStateSnapshot(modWheel: 105))
        let session1 = PresetStateSession(states: [sA, sB], activeId: "A", autoSave: false)
        session1.apply(state: sA)

        let coord1 = try FeatureARuntimeCoordinator(session: session1, store: store1)
        try coord1.handleModWheelInput(45)
        try coord1.selectScene(id: "B", animated: false)

        // Verify explicit null & omitted fields in persisted JSON on disk
        let rawData = try Data(contentsOf: fileURL)
        let rawObj = try XCTUnwrap(try JSONSerialization.jsonObject(with: rawData) as? [String: Any])
        let statesArr = try XCTUnwrap(rawObj["states"] as? [[String: Any]])
        let firstSnap = try XCTUnwrap(statesArr[0]["snapshot"] as? [String: Any])
        let firstSlot = try XCTUnwrap((firstSnap["slots"] as? [[String: Any]])?.first)
        XCTAssertTrue(firstSlot["arpeggiator"] is NSNull)
        XCTAssertNil(firstSlot["engineType"])

        // Reconstruct from fresh store instance
        let store2 = AtomicFilePresetStateStore(fileURL: fileURL)
        let coord2 = try FeatureARuntimeCoordinator(session: PresetStateSession(), store: store2)
        XCTAssertEqual(coord2.session.activeId, "B")
        XCTAssertEqual(coord2.session.currentModWheel, 105)
        XCTAssertEqual(coord2.session.states.first(where: { $0.id == "A" })?.snapshot.modWheel, 45)
    }

    func testMusicalTransportAdapterTempoStartStopRestartAndStaleGeneration() {
        var now: TimeInterval = 10.0
        let transport = MusicalTransportAdapter(bpm: 120.0, beatsPerBar: 4.0, initialBeat: 1.0, nowSec: { now })

        // Stopped: beat does not advance with time
        now = 15.0
        XCTAssertEqual(transport.currentBeat, 1.0, accuracy: 1e-9)

        transport.start()
        let gen1 = transport.transportGeneration
        now = 16.0 // +1.0 sec at 120 BPM = +2.0 beats -> beat 3.0
        XCTAssertEqual(transport.currentBeat, 3.0, accuracy: 1e-9)

        // Tempo change to 60 BPM preserves beat 3.0, then +1.0 sec = +1.0 beat -> beat 4.0
        transport.setTempo(60.0)
        now = 17.0
        XCTAssertEqual(transport.currentBeat, 4.0, accuracy: 1e-9)

        // BarsFadeClock with startOnBar=true from beat 1.0 aligns to beat 4.0
        transport.setPosition(beat: 1.0)
        let barsClock = BarsFadeClock(transport: transport, timing: PresetStateBarTiming(enabled: true, bars: 1, startOnBar: true))
        XCTAssertEqual(barsClock.progress(), 0.0, accuracy: 1e-9)
        now = 22.0 // +5.0 sec at 60 BPM = +5.0 beats -> beat 6.0 (0.5 into 4-beat fade starting at beat 4.0)
        XCTAssertEqual(barsClock.progress(), 0.5, accuracy: 1e-9)

        // Stale generation callback rejected after restart/stop
        transport.restart()
        XCTAssertEqual(transport.currentBeat, 0.0, accuracy: 1e-9)
        var callbackRan = false
        XCTAssertFalse(transport.performIfCurrentGeneration(gen1) { _ in callbackRan = true })
        XCTAssertFalse(callbackRan)
        XCTAssertEqual(transport.staleCallbackRejectionCount, 1)

        transport.stop()
        now = 30.0
        XCTAssertEqual(transport.currentBeat, 0.0, accuracy: 1e-9)
    }

    func testChannelAwareNoteIdentityAndSelectiveNoteOff() {
        let fb = FeatureBRuntimeController(params: ArpeggiatorParams(enabled: true, direction: .asPlayed))
        let adapter = CoreMIDIInputAdapter(featureBController: fb)
        adapter.connectSource(sourceID: 1)
        let gen = adapter.currentGeneration

        // Same source, same pitch (60), different channels (0 and 1)
        adapter.handleIncomingBytes([0x90, 60, 100], sourceID: 1, expectedGeneration: gen)
        adapter.handleIncomingBytes([0x91, 60, 90], sourceID: 1, expectedGeneration: gen)

        XCTAssertEqual(fb.engine.runtime.arpInputs.count, 2)
        XCTAssertNotNil(fb.engine.runtime.arpInputs[ArpInputKey(sourceId: 1, channel: 0, note: 60)])
        XCTAssertNotNil(fb.engine.runtime.arpInputs[ArpInputKey(sourceId: 1, channel: 1, note: 60)])

        // Note Off on channel 0 must NOT release channel 1's held note
        adapter.handleIncomingBytes([0x80, 60, 0], sourceID: 1, expectedGeneration: gen)
        XCTAssertEqual(fb.engine.runtime.arpInputs.count, 1)
        XCTAssertNil(fb.engine.runtime.arpInputs[ArpInputKey(sourceId: 1, channel: 0, note: 60)])
        XCTAssertNotNil(fb.engine.runtime.arpInputs[ArpInputKey(sourceId: 1, channel: 1, note: 60)])
        XCTAssertEqual(fb.engine.sequence().map(\.note), [60])

        // Releasing channel 1 clears the last held note
        adapter.handleIncomingBytes([0x81, 60, 0], sourceID: 1, expectedGeneration: gen)
        XCTAssertTrue(fb.engine.runtime.arpInputs.isEmpty)
    }

    func testDisconnectSourceReleasesOnlyDisconnectedSourceAndSurvivesDuplicateAndPendingPulse() {
        let sched = ManualAdapterBeatScheduler()
        let midiOut = RecordingMidiEventOutput()
        let fb = FeatureBRuntimeController(
            params: ArpeggiatorParams(enabled: true, direction: .asPlayed, latch: true, continuous: false),
            beatScheduler: sched,
            midiOutput: midiOut
        )
        let adapter = CoreMIDIInputAdapter(featureBController: fb)
        adapter.connectSource(sourceID: 1)
        adapter.connectSource(sourceID: 2)
        let gen = adapter.currentGeneration

        // Source 1 holds 60 (ch 0) & 64 (ch 1); Source 2 holds 60 (ch 0) & 67 (ch 0)
        adapter.handleIncomingBytes([0x90, 60, 100, 0x91, 64, 100], sourceID: 1, expectedGeneration: gen)
        adapter.handleIncomingBytes([0x90, 60, 95, 0x90, 67, 95], sourceID: 2, expectedGeneration: gen)
        XCTAssertEqual(fb.engine.runtime.arpInputs.count, 4)

        // Fire first arp step so 60 is sounding, then latch-release 64 on source 1
        let pendingPulse = sched.items.last!
        pendingPulse.handler(pendingPulse.context)
        adapter.handleIncomingBytes([0x81, 64, 0], sourceID: 1, expectedGeneration: gen)

        // Disconnect source 1 -> releases all source 1 notes (including latched 64), preserves source 2 notes
        adapter.disconnectSource(sourceID: 1)
        XCTAssertEqual(fb.engine.runtime.arpInputs.count, 2)
        XCTAssertTrue(fb.engine.runtime.arpInputs.keys.allSatisfy { $0.sourceId == 2 })

        // Duplicate disconnect is harmless
        adapter.disconnectSource(sourceID: 1)
        XCTAssertEqual(fb.engine.runtime.arpInputs.count, 2)

        // Pending pulse / stale input callback after disconnect cannot resurrect source 1's note 64
        adapter.handleIncomingBytes([0x91, 64, 100], sourceID: 1, expectedGeneration: gen)
        XCTAssertFalse(fb.engine.runtime.arpInputs.keys.contains { $0.sourceId == 1 })
        XCTAssertFalse(fb.engine.sequence().map(\.note).contains(64))

        // Stale pending pulse from before disconnect (if clock was cancelled) cannot resurrect 64
        let nextPulse = sched.items.last!
        nextPulse.handler(nextPulse.context)
        let noteOnsAfterDisconnect = midiOut.events.compactMap { ev -> Int? in
            if case let .noteOn(_, note, _) = ev { return note }
            return nil
        }
        XCTAssertFalse(noteOnsAfterDisconnect.dropFirst().contains(64))

        // Teardown releases all remaining tracked notes and rejects stale callbacks
        let genBeforeTeardown = adapter.currentGeneration
        adapter.teardown()
        XCTAssertTrue(fb.engine.runtime.arpInputs.isEmpty)
        XCTAssertTrue(fb.engine.runtime.pulseNotes.isEmpty)
        let rejected = adapter.handleIncomingBytes([0x90, 67, 100], sourceID: 2, expectedGeneration: genBeforeTeardown)
        XCTAssertTrue(rejected.isEmpty)
    }

    func testBoundedRingBufferFIFOOverflowAndConcurrentTeardownSafety() {
        let dest = CoreMIDIEndpointDescriptor(id: 1, name: "Ring Out")
        let transport = MockCoreMIDITransport(destinations: [dest])
        let pausedQueue = DispatchQueue(label: "com.inpraise.test.ring", qos: .userInitiated)
        let output = CoreMIDIEventOutput(transport: transport, maxQueueCapacity: 3, outputQueue: pausedQueue)

        // Suspend queue briefly? Instead, sendBatch enqueues synchronously before async drain runs;
        // using a dedicated serial queue blocked by a semaphore guarantees deterministic overflow before drain.
        let gate = DispatchSemaphore(value: 0)
        pausedQueue.async { gate.wait() }

        output.sendBatch([
            .noteOn(channel: 0, note: 60, velocity: 100),
            .noteOn(channel: 0, note: 61, velocity: 100),
            .noteOn(channel: 0, note: 62, velocity: 100),
            .noteOn(channel: 0, note: 63, velocity: 100),
            .noteOn(channel: 0, note: 64, velocity: 100)
        ])
        gate.signal()
        output.flushSync()

        // Capacity 3 with 5 events -> 2 oldest dropped (60, 61); last 3 delivered in FIFO order (62, 63, 64)
        XCTAssertEqual(output.droppedEventCount, 2)
        XCTAssertEqual(transport.sentPackets.map { Int($0.bytes[1]) }, [62, 63, 64])

        // Concurrent send + teardown safety
        let concurrentOutput = CoreMIDIEventOutput(transport: transport, maxQueueCapacity: 16)
        DispatchQueue.concurrentPerform(iterations: 40) { idx in
            if idx == 20 {
                concurrentOutput.teardown()
            } else {
                concurrentOutput.send(.noteOn(channel: 0, note: 48 + (idx % 12), velocity: 90))
            }
        }
        concurrentOutput.flushSync()
        let countAfterTeardown = transport.sentPackets.count
        concurrentOutput.send(.noteOn(channel: 0, note: 72, velocity: 100))
        concurrentOutput.flushSync()
        XCTAssertEqual(transport.sentPackets.count, countAfterTeardown)
    }

    func testDelayedNoteOnRacingWithDisconnectAndSameSourceReconnectIsRejected() {
        let sched = ManualAdapterBeatScheduler()
        let midiOut = RecordingMidiEventOutput()
        let fb = FeatureBRuntimeController(params: ArpeggiatorParams(enabled: true), beatScheduler: sched, midiOutput: midiOut)
        let adapter = CoreMIDIInputAdapter(featureBController: fb)
        adapter.connectSource(sourceID: 1)
        let gen1 = adapter.currentGeneration

        let enteredHook = DispatchSemaphore(value: 0)
        let resumeDispatch = DispatchSemaphore(value: 0)
        adapter.onBeforeControllerDispatchForTesting = { _ in
            enteredHook.signal()
            resumeDispatch.wait()
        }

        let dispatchDone = expectation(description: "delayed noteOn finished")
        DispatchQueue.global(qos: .userInitiated).async {
            adapter.handleIncomingBytes([0x90, 60, 100], sourceID: 1, expectedGeneration: gen1)
            dispatchDone.fulfill()
        }

        // Wait until Note On is paused after parsing/initial validation
        enteredHook.wait()

        // Disconnect and even reconnect with the SAME sourceID while Note On is paused
        adapter.disconnectSource(sourceID: 1)
        adapter.connectSource(sourceID: 1)

        // Resume the delayed Note On from the old connection
        resumeDispatch.signal()
        wait(for: [dispatchDone], timeout: 5.0)

        XCTAssertTrue(fb.engine.runtime.arpInputs.isEmpty)
        XCTAssertTrue(midiOut.events.isEmpty)
        XCTAssertEqual(adapter.staleCallbackRejectionCount, 1)

        // Repeated disconnect & teardown remain harmless
        adapter.disconnectSource(sourceID: 1)
        adapter.disconnectSource(sourceID: 1)
        adapter.teardown()
        adapter.teardown()
    }

    func testDelayedNoteOnRacingWithTeardownAndNoteOffRacingWithDisconnect() {
        // 1. Teardown racing with Note On
        let fb1 = FeatureBRuntimeController(params: ArpeggiatorParams(enabled: true))
        let adapter1 = CoreMIDIInputAdapter(featureBController: fb1)
        adapter1.connectSource(sourceID: 1)
        let gen1 = adapter1.currentGeneration

        let entered1 = DispatchSemaphore(value: 0)
        let resume1 = DispatchSemaphore(value: 0)
        adapter1.onBeforeControllerDispatchForTesting = { _ in
            entered1.signal()
            resume1.wait()
        }

        let exp1 = expectation(description: "noteOn vs teardown")
        DispatchQueue.global(qos: .userInitiated).async {
            adapter1.handleIncomingBytes([0x90, 62, 100], sourceID: 1, expectedGeneration: gen1)
            exp1.fulfill()
        }
        entered1.wait()
        adapter1.teardown()
        resume1.signal()
        wait(for: [exp1], timeout: 5.0)

        XCTAssertTrue(fb1.engine.runtime.arpInputs.isEmpty)
        XCTAssertEqual(adapter1.staleCallbackRejectionCount, 1)

        // 2. Disconnect racing with Note Off
        let fb2 = FeatureBRuntimeController(params: ArpeggiatorParams(enabled: true))
        let adapter2 = CoreMIDIInputAdapter(featureBController: fb2)
        adapter2.connectSource(sourceID: 2)
        let gen2 = adapter2.currentGeneration
        adapter2.handleIncomingBytes([0x90, 64, 100], sourceID: 2, expectedGeneration: gen2)
        XCTAssertEqual(fb2.engine.runtime.arpInputs.count, 1)

        let entered2 = DispatchSemaphore(value: 0)
        let resume2 = DispatchSemaphore(value: 0)
        adapter2.onBeforeControllerDispatchForTesting = { _ in
            entered2.signal()
            resume2.wait()
        }

        let exp2 = expectation(description: "noteOff vs disconnect")
        DispatchQueue.global(qos: .userInitiated).async {
            adapter2.handleIncomingBytes([0x80, 64, 0], sourceID: 2, expectedGeneration: gen2)
            exp2.fulfill()
        }
        entered2.wait()
        adapter2.disconnectSource(sourceID: 2)
        resume2.signal()
        wait(for: [exp2], timeout: 5.0)

        XCTAssertTrue(fb2.engine.runtime.arpInputs.isEmpty)
        XCTAssertEqual(adapter2.staleCallbackRejectionCount, 1)
    }
}
