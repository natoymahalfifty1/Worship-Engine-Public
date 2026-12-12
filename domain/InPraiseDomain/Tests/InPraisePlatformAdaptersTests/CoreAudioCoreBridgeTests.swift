import XCTest
import InPraiseDomain
@testable import InPraisePlatformAdapters

private final class FakeAudioCoreBox {
    var format: AudioCoreFormat
    var ringCapacity: Int
    var midiRing: [AudioCoreMidiWireEvent] = []
    var arpCommandRing: [AudioCoreArpCommand] = []
    var dispatchedTrace: [AudioCoreMidiWireEvent] = []
    var drainedEvents: [AudioCoreMidiWireEvent] = []
    var sessionActive = false
    var generation: UInt64 = 1
    var activeCallbacks: UInt32 = 0
    var destroyed = false
    var metrics = AudioCoreMetrics()
    var lastSampleTime: UInt64 = 0
    var concurrentProducerViolations = 0
    var destroyedRenderViolations = 0
    var enteredGenerations: [UInt64] = []
    var onRenderEntered: (() -> Void)?
    private var inEnqueue = false
    let lock = NSLock()

    init(format: AudioCoreFormat, ringCapacity: Int = 1024) {
        self.format = format
        self.ringCapacity = ringCapacity
    }

    func enqueue(_ ev: AudioCoreMidiWireEvent) -> Bool {
        lock.lock()
        if inEnqueue {
            concurrentProducerViolations += 1
        }
        inEnqueue = true
        defer {
            inEnqueue = false
            lock.unlock()
        }
        if midiRing.count >= ringCapacity {
            metrics.droppedMidiEvents += 1
            return false
        }
        midiRing.append(ev)
        metrics.queuedMidiEvents = UInt64(midiRing.count)
        return true
    }
}

private final class FakeAudioCoreCABI: AudioCoreCABIProviding {
    private let ringCapacity: Int
    private var boxes: [OpaquePointer: FakeAudioCoreBox] = [:]
    private var nextAddress: Int = 0x1000
    private let lock = NSLock()

    init(ringCapacity: Int = 1024) {
        self.ringCapacity = ringCapacity
    }

    func box(for handle: AudioCoreOpaqueHandle) -> FakeAudioCoreBox? {
        lock.lock()
        defer { lock.unlock() }
        return boxes[handle]
    }

    func firstBox() -> FakeAudioCoreBox? {
        lock.lock()
        defer { lock.unlock() }
        return boxes.values.first
    }

    func create(format: AudioCoreFormat) -> AudioCoreOpaqueHandle? {
        lock.lock()
        defer { lock.unlock() }
        nextAddress += 16
        guard let ptr = OpaquePointer(bitPattern: nextAddress) else { return nil }
        boxes[ptr] = FakeAudioCoreBox(format: format, ringCapacity: ringCapacity)
        return ptr
    }

    func destroy(_ handle: AudioCoreOpaqueHandle) {
        lock.lock()
        if let b = boxes[handle] {
            b.destroyed = true
        }
        lock.unlock()
    }

    func atomicsLockFree(_ handle: AudioCoreOpaqueHandle) -> Bool { true }

    func prepare(_ handle: AudioCoreOpaqueHandle, format: AudioCoreFormat) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        guard b.activeCallbacks == 0, !b.sessionActive, format.channelCount == 2, format.sampleRate >= 8000 else {
            return false
        }
        b.format = format
        b.midiRing.removeAll()
        return true
    }

    func beginSession(_ handle: AudioCoreOpaqueHandle) -> UInt64 {
        guard let b = box(for: handle) else { return 0 }
        b.lock.lock()
        defer { b.lock.unlock() }
        b.generation += 1
        b.sessionActive = true
        return b.generation
    }

    func beginStop(_ handle: AudioCoreOpaqueHandle) {
        guard let b = box(for: handle) else { return }
        b.lock.lock()
        b.sessionActive = false
        b.generation += 1
        b.lock.unlock()
    }

    func enterCallback(_ handle: AudioCoreOpaqueHandle, expectedGeneration: UInt64) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        b.enteredGenerations.append(expectedGeneration)
        guard !b.destroyed, b.sessionActive, b.generation == expectedGeneration else { return false }
        b.activeCallbacks += 1
        return true
    }

    func leaveCallback(_ handle: AudioCoreOpaqueHandle) {
        guard let b = box(for: handle) else { return }
        b.lock.lock()
        if b.activeCallbacks > 0 { b.activeCallbacks -= 1 }
        b.lock.unlock()
    }

    func activeCallbacks(_ handle: AudioCoreOpaqueHandle) -> UInt32 {
        guard let b = box(for: handle) else { return 0 }
        b.lock.lock()
        defer { b.lock.unlock() }
        return b.activeCallbacks
    }

    func enqueueMidi(_ handle: AudioCoreOpaqueHandle, event: AudioCoreMidiWireEvent) -> Bool {
        guard let b = box(for: handle) else { return false }
        return b.enqueue(event)
    }

    func enqueueArpCommand(_ handle: AudioCoreOpaqueHandle, command: AudioCoreArpCommand) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        if b.arpCommandRing.count >= b.ringCapacity {
            b.metrics.droppedArpCommands += 1
            return false
        }
        b.arpCommandRing.append(command)
        return true
    }

    func popDispatchedMidi(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMidiWireEvent? {
        guard let b = box(for: handle) else { return nil }
        b.lock.lock()
        defer { b.lock.unlock() }
        guard !b.dispatchedTrace.isEmpty else { return nil }
        return b.dispatchedTrace.removeFirst()
    }

    func render(_ handle: AudioCoreOpaqueHandle, buffer: AudioCoreRenderBuffer, renderDurationNs: UInt64, hostDiscontinuity: Bool) {
        guard let b = box(for: handle) else { return }
        b.lock.lock()
        if b.destroyed {
            b.destroyedRenderViolations += 1
            b.lock.unlock()
            return
        }
        let hook = b.onRenderEntered
        b.lock.unlock()

        hook?()

        b.lock.lock()
        defer { b.lock.unlock() }
        if b.destroyed {
            b.destroyedRenderViolations += 1
            return
        }
        for ev in b.midiRing {
            b.drainedEvents.append(ev)
            if (ev.status & 0xF0) == 0xB0 && ev.data1 == 1 {
                b.metrics.currentModWheel = min(ev.data2, 127)
            }
        }
        b.midiRing.removeAll()
        b.metrics.queuedMidiEvents = 0
        b.metrics.sampleRate = buffer.sampleRate
        b.metrics.channelCount = b.format.channelCount
        b.metrics.lastFrameCount = buffer.frameCount
        b.metrics.callbackCount += 1
        if hostDiscontinuity { b.metrics.xrunCount += 1 }
        b.metrics.lastRenderNs = renderDurationNs
        b.metrics.maxRenderNs = max(b.metrics.maxRenderNs, renderDurationNs)
        b.lastSampleTime = buffer.sampleTime
    }

    func resetMetrics(_ handle: AudioCoreOpaqueHandle) {
        guard let b = box(for: handle) else { return }
        b.lock.lock()
        b.metrics.callbackCount = 0
        b.metrics.xrunCount = 0
        b.metrics.maxRenderNs = 0
        b.metrics.appliedResetEpoch += 1
        b.lock.unlock()
    }

    func getMetrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMetrics {
        guard let b = box(for: handle) else { return AudioCoreMetrics() }
        b.lock.lock()
        defer { b.lock.unlock() }
        return b.metrics
    }
}

private final class MockHostBackend: AudioCoreHostBackend {
    let hostKind: AudioCoreHostKind
    var shouldFailConfigure = false
    var shouldFailStart = false
    var negotiatedFormat = AudioCoreFormat(sampleRate: 44100.0, channelCount: 2, maxFramesPerSlice: 256)
    var renderHandler: ((_ buffer: AudioCoreRenderBuffer, _ hostDiscontinuity: Bool) -> Void)?
    var stopCalledCount = 0

    init(hostKind: AudioCoreHostKind = .remoteIO) {
        self.hostKind = hostKind
    }

    func configure(preferredFormat: AudioCoreFormat) throws -> AudioCoreFormat {
        if shouldFailConfigure {
            throw NSError(domain: "MockHostBackend", code: -2)
        }
        return negotiatedFormat
    }

    func start(renderHandler: @escaping (_ buffer: AudioCoreRenderBuffer, _ hostDiscontinuity: Bool) -> Void) throws {
        self.renderHandler = renderHandler
        if shouldFailStart {
            throw NSError(domain: "MockHostBackend", code: -3)
        }
    }

    func stopAndWaitForQuiescence() {
        stopCalledCount += 1
    }
}

final class CoreAudioCoreBridgeTests: XCTestCase {
    func testMidiConversionOrderingAcrossFeatureAAndFeatureB() throws {
        let cabi = FakeAudioCoreCABI(ringCapacity: 1024)
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        XCTAssertTrue(bridge.atomicsLockFree)
        XCTAssertTrue(bridge.prepare(format: AudioCoreFormat(sampleRate: 48000.0, channelCount: 2, maxFramesPerSlice: 256)))
        let gen = bridge.beginSession()

        // Feature A + Feature B sharing the same CoreAudioCoreBridge MidiEventOutput
        let sA = PresetState(id: "A", name: "A", snapshot: PresetStateSnapshot(modWheel: 10))
        let session = PresetStateSession(states: [sA], activeId: "A")
        session.apply(state: sA)
        let fa = try FeatureARuntimeCoordinator(session: session, midiOutput: bridge)
        let fb = FeatureBRuntimeController(params: ArpeggiatorParams(enabled: true, direction: .up), channel: 3, midiOutput: bridge)

        try fa.handleModWheelInput(72, channel: 2)
        fb.noteOn(key: ArpInputKey(sourceId: 1, channel: 3, note: 60), velocity: 100)
        _ = fb.engine.playStep()
        // Flush Feature B events by sending a noteOff or direct bridge batch
        bridge.sendBatch([
            .noteOn(channel: 3, note: 60, velocity: 100),
            .noteOn(channel: 3, note: 64, velocity: 0), // velocity 0 preserved
            .noteOff(channel: 3, note: 60),
            .modWheel(channel: 2, value: 99),
            .allNotesOff(channel: 3)
        ])
        bridge.flushMidiProducerSync()

        var left = [Float](repeating: 0, count: 64)
        var right = [Float](repeating: 0, count: 64)
        let rendered = left.withUnsafeMutableBufferPointer { lPtr in
            right.withUnsafeMutableBufferPointer { rPtr in
                let buf = AudioCoreRenderBuffer(left: lPtr.baseAddress, right: rPtr.baseAddress, frameCount: 64, sampleRate: 48000.0, sampleTime: 1024)
                return bridge.renderCallback(expectedGeneration: gen, buffer: buf, renderDurationNs: 12000, hostDiscontinuity: false)
            }
        }
        XCTAssertTrue(rendered)
        let m = bridge.metrics()
        XCTAssertEqual(m.callbackCount, 1)
        XCTAssertEqual(m.lastFrameCount, 64)
        XCTAssertEqual(m.currentModWheel, 99) // CC1 Mod Wheel stayed ordered after earlier events

        bridge.teardown()
    }

    func testOverflowSingleProducerSerializationStartStopRestartAndTeardown() throws {
        let cabi = FakeAudioCoreCABI(ringCapacity: 4)
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let gen1 = bridge.beginSession()

        // Concurrent control-side sends must be serialized onto the single producer queue
        DispatchQueue.concurrentPerform(iterations: 10) { idx in
            bridge.send(.noteOn(channel: 0, note: 60 + idx, velocity: 100))
        }
        bridge.flushMidiProducerSync()
        XCTAssertEqual(bridge.overflowDropCount, 6)
        XCTAssertEqual(bridge.metrics().droppedMidiEvents, 6)

        // Stop rejects stale generation; restart issues new generation
        bridge.beginStop()
        let buf = AudioCoreRenderBuffer(left: nil, right: nil, frameCount: 64, sampleRate: 48000.0, sampleTime: 0)
        XCTAssertFalse(bridge.renderCallback(expectedGeneration: gen1, buffer: buf))

        let gen2 = bridge.beginSession()
        XCTAssertNotEqual(gen2, gen1)
        XCTAssertTrue(bridge.renderCallback(expectedGeneration: gen2, buffer: buf))

        // Teardown prevents subsequent delivery
        bridge.teardown()
        bridge.send(.noteOn(channel: 0, note: 60, velocity: 100))
        bridge.flushMidiProducerSync()
        XCTAssertFalse(bridge.renderCallback(expectedGeneration: gen2, buffer: buf))
    }

    func testHostLifecycleAdapterConfigureFailureNegotiationAndQuiescence() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let backend = MockHostBackend(hostKind: .remoteIO)
        backend.shouldFailConfigure = true
        let hostAdapter = AudioCoreHostAdapter(backend: backend, bridge: bridge)

        XCTAssertThrowsError(try hostAdapter.start())
        XCTAssertFalse(hostAdapter.isRunning)
        XCTAssertEqual(bridge.sessionGeneration, 0) // session never started on configure failure

        backend.shouldFailConfigure = false
        try hostAdapter.start(preferredFormat: AudioCoreFormat(sampleRate: 48000.0, channelCount: 2, maxFramesPerSlice: 512))
        XCTAssertTrue(hostAdapter.isRunning)
        XCTAssertEqual(hostAdapter.currentNegotiatedFormat?.sampleRate, 44100.0)
        XCTAssertEqual(hostAdapter.currentNegotiatedFormat?.maxFramesPerSlice, 256)

        var left = [Float](repeating: 0, count: 256)
        var right = [Float](repeating: 0, count: 256)
        left.withUnsafeMutableBufferPointer { lPtr in
            right.withUnsafeMutableBufferPointer { rPtr in
                let buf = AudioCoreRenderBuffer(left: lPtr.baseAddress, right: rPtr.baseAddress, frameCount: 256, sampleRate: 44100.0, sampleTime: 4096)
                backend.renderHandler?(buf, false)
            }
        }
        XCTAssertEqual(bridge.metrics().callbackCount, 1)
        XCTAssertEqual(bridge.metrics().sampleRate, 44100.0)
        XCTAssertEqual(bridge.metrics().lastFrameCount, 256)

        hostAdapter.teardown()
        XCTAssertFalse(hostAdapter.isRunning)
        XCTAssertEqual(backend.stopCalledCount, 1)
    }

    func testHostAdapterCapturesSessionGenerationAndRejectsStaleGenerationAcrossRestart() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())
        let backend = MockHostBackend(hostKind: .avAudioEngine)
        let hostAdapter = AudioCoreHostAdapter(backend: backend, bridge: bridge)

        try hostAdapter.start()
        let gen1 = bridge.sessionGeneration
        let staleHandler = try XCTUnwrap(backend.renderHandler)

        let buf = AudioCoreRenderBuffer(left: nil, right: nil, frameCount: 128, sampleRate: 44100.0, sampleTime: 512)
        staleHandler(buf, false)
        XCTAssertEqual(box.enteredGenerations.last, gen1)
        XCTAssertEqual(bridge.metrics().callbackCount, 1)

        // Stop and restart: new session issues gen2 != gen1
        hostAdapter.stop()
        try hostAdapter.start()
        let gen2 = bridge.sessionGeneration
        XCTAssertNotEqual(gen2, gen1)
        let activeHandler = try XCTUnwrap(backend.renderHandler)

        // Old closure still carries immutable gen1 and is rejected by C++ generation gate
        staleHandler(buf, false)
        XCTAssertEqual(box.enteredGenerations.last, gen1)
        XCTAssertEqual(bridge.metrics().callbackCount, 1)

        // New closure carries immutable gen2 and succeeds
        activeHandler(buf, false)
        XCTAssertEqual(box.enteredGenerations.last, gen2)
        XCTAssertEqual(bridge.metrics().callbackCount, 2)

        hostAdapter.teardown()
    }

    func testFailedBackendStartInvalidatesSessionAndPermitsLaterRestart() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())
        let backend = MockHostBackend(hostKind: .remoteIO)
        backend.shouldFailStart = true
        let hostAdapter = AudioCoreHostAdapter(backend: backend, bridge: bridge)

        XCTAssertThrowsError(try hostAdapter.start())
        XCTAssertFalse(hostAdapter.isRunning)
        XCTAssertEqual(backend.stopCalledCount, 1)
        XCTAssertFalse(box.sessionActive)

        // Any callback captured before backend.start threw must be rejected
        let buf = AudioCoreRenderBuffer(left: nil, right: nil, frameCount: 128, sampleRate: 44100.0, sampleTime: 0)
        backend.renderHandler?(buf, false)
        XCTAssertEqual(bridge.metrics().callbackCount, 0)

        // Subsequent valid restart succeeds cleanly with a new generation
        backend.shouldFailStart = false
        try hostAdapter.start()
        XCTAssertTrue(hostAdapter.isRunning)
        XCTAssertTrue(box.sessionActive)
        backend.renderHandler?(buf, false)
        XCTAssertEqual(bridge.metrics().callbackCount, 1)

        hostAdapter.teardown()
    }

    func testHostTeardownWaitsForInFlightCallbackQuiescenceBeforeDestroy() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())
        let backend = MockHostBackend(hostKind: .remoteIO)
        let hostAdapter = AudioCoreHostAdapter(backend: backend, bridge: bridge)

        try hostAdapter.start()
        let handler = try XCTUnwrap(backend.renderHandler)

        let enteredRender = DispatchSemaphore(value: 0)
        let releaseRender = DispatchSemaphore(value: 0)
        box.lock.lock()
        box.onRenderEntered = {
            enteredRender.signal()
            releaseRender.wait()
        }
        box.lock.unlock()

        let renderDone = expectation(description: "in-flight render finishes")
        let buf = AudioCoreRenderBuffer(left: nil, right: nil, frameCount: 64, sampleRate: 44100.0, sampleTime: 256)
        DispatchQueue.global(qos: .userInitiated).async {
            handler(buf, false)
            renderDone.fulfill()
        }

        XCTAssertEqual(enteredRender.wait(timeout: .now() + 2.0), .success)

        let teardownDone = expectation(description: "teardown waits for quiescence")
        DispatchQueue.global(qos: .utility).async {
            hostAdapter.teardown()
            teardownDone.fulfill()
        }

        // Teardown must NOT destroy the core while the render callback is still active
        Thread.sleep(forTimeInterval: 0.02)
        box.lock.lock()
        let destroyedWhileActive = box.destroyed
        box.lock.unlock()
        XCTAssertFalse(destroyedWhileActive)

        // Release in-flight callback and verify teardown completes cleanly without violations
        releaseRender.signal()
        wait(for: [renderDone, teardownDone], timeout: 3.0)

        box.lock.lock()
        let destroyedAfterQuiescence = box.destroyed
        let violations = box.destroyedRenderViolations
        box.onRenderEntered = nil
        box.lock.unlock()

        XCTAssertTrue(destroyedAfterQuiescence)
        XCTAssertEqual(violations, 0)
        XCTAssertEqual(backend.stopCalledCount, 1)

        // Callback arriving after stop/teardown must be rejected and never reach render()
        handler(buf, false)
        XCTAssertEqual(box.destroyedRenderViolations, 0)
    }

    func testAudioCoreFeatureBAdapterCommandSerializationAndBeatTransportProviding() throws {
        let cabi = FakeAudioCoreCABI(ringCapacity: 64)
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())
        let adapter = AudioCoreFeatureBAdapter(
            bridge: bridge,
            params: ArpeggiatorParams(enabled: true, direction: .upDown, rate: .sixteenth, continuous: true),
            gridState: ArpGridState(arpBus: "busA", gridEpoch: 7, bpm: 128.0),
            channel: 2,
            runtimeID: 42
        )

        adapter.noteOn(key: ArpInputKey(sourceId: 10, channel: 2, note: 60), velocity: 110)
        adapter.noteOff(key: ArpInputKey(sourceId: 10, channel: 2, note: 60))
        adapter.disconnectSource(sourceId: 10)
        adapter.panic()
        adapter.updateGrid(ArpGridState(arpBus: "busB", gridEpoch: 8, bpm: 136.0))
        adapter.replaceRuntime(newRuntimeID: 43)
        bridge.flushMidiProducerSync()

        box.lock.lock()
        let commands = box.arpCommandRing
        box.lock.unlock()

        XCTAssertTrue(commands.contains { $0.type == .replaceRuntime && $0.runtimeId == 42 })
        XCTAssertTrue(commands.contains { $0.type == .updateGrid && $0.gridEpoch == 7 && $0.hasArpBus })
        XCTAssertTrue(commands.contains { $0.type == .setTransportBpm && $0.bpm == 128.0 })
        XCTAssertTrue(commands.contains { $0.type == .noteOn && $0.sourceId == 10 && $0.note == 60 })
        XCTAssertTrue(commands.contains { $0.type == .noteOff && $0.sourceId == 10 && $0.note == 60 })
        XCTAssertTrue(commands.contains { $0.type == .disconnectSource && $0.sourceId == 10 })
        XCTAssertTrue(commands.contains { $0.type == .panic })
        XCTAssertTrue(commands.contains { $0.type == .replaceRuntime && $0.runtimeId == 43 })

        // BeatTransportProviding reads seqlock snapshot cleanly
        XCTAssertEqual(adapter.bpm, 120.0)
        XCTAssertEqual(adapter.currentBeat, 0.0)

        bridge.teardown()
    }

    func testArpCommandQueueOverflowIsTrackedWithoutBlockingProducer() throws {
        let cabi = FakeAudioCoreCABI(ringCapacity: 2)
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let adapter = AudioCoreFeatureBAdapter(bridge: bridge)
        // syncAllToAudioCore already queued 4 commands into ringCapacity 2 -> 2 dropped
        bridge.flushMidiProducerSync()
        XCTAssertEqual(bridge.arpCommandOverflowDropCount, 2)
        XCTAssertEqual(bridge.metrics().droppedArpCommands, 2)
        _ = adapter
        bridge.teardown()
    }
}
