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
    var patchUpdates: [(patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool)] = []
    var channelMixUpdates: [(slotIndex: UInt8, mix: ChannelMix)] = []
    var busMixUpdates: [(busIndex: UInt8, mix: BusMix)] = []
    var soloMaskUpdates: [UInt16] = []
    var transposeUpdates: [(globalTranspose: Int8, hasGlobalTranspose: Bool, slotTranspose: [Int8], slotMask: UInt16, busTranspose: [Int8], busMask: UInt8)] = []
    var pendingPatchCommands = 0
    var rejectPatchEnqueue = false
    var currentSnapshotPatch = LivePatchState()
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
        if b.pendingPatchCommands > 0 {
            b.metrics.appliedPatchEpoch += UInt64(b.pendingPatchCommands)
            b.pendingPatchCommands = 0
        }
        b.metrics.sampleRate = buffer.sampleRate
        b.metrics.channelCount = b.format.channelCount
        b.metrics.lastFrameCount = buffer.frameCount
        b.metrics.callbackCount += 1
        if hostDiscontinuity { b.metrics.xrunCount += 1 }
        b.metrics.lastRenderNs = renderDurationNs
        b.metrics.maxRenderNs = max(b.metrics.maxRenderNs, renderDurationNs)
        b.lastSampleTime = buffer.sampleTime
    }

    func enqueuePatchUpdate(_ handle: AudioCoreOpaqueHandle, patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        if b.rejectPatchEnqueue {
            if isFadeFrame {
                b.metrics.droppedFadeUpdates += 1
            } else {
                b.metrics.droppedPatchUpdates += 1
            }
            return false
        }
        b.patchUpdates.append((patch: patch, flags: flags, isFadeFrame: isFadeFrame))
        b.currentSnapshotPatch = patch
        b.pendingPatchCommands += 1
        return true
    }

    func setChannelMix(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8, mix: ChannelMix) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        guard !b.rejectPatchEnqueue, Int(slotIndex) < LivePatchState.maxSlots else {
            b.metrics.droppedPatchUpdates += 1
            return false
        }
        b.channelMixUpdates.append((slotIndex: slotIndex, mix: mix))
        b.currentSnapshotPatch.slots[Int(slotIndex)].mix = mix
        b.pendingPatchCommands += 1
        return true
    }

    func setBusMix(_ handle: AudioCoreOpaqueHandle, busIndex: UInt8, mix: BusMix) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        guard !b.rejectPatchEnqueue, Int(busIndex) < LivePatchState.maxBuses else {
            b.metrics.droppedPatchUpdates += 1
            return false
        }
        b.busMixUpdates.append((busIndex: busIndex, mix: mix))
        b.currentSnapshotPatch.buses[Int(busIndex)].mix = mix
        b.pendingPatchCommands += 1
        return true
    }

    func setSoloSlots(_ handle: AudioCoreOpaqueHandle, soloSlotMask: UInt16) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        guard !b.rejectPatchEnqueue else {
            b.metrics.droppedPatchUpdates += 1
            return false
        }
        b.soloMaskUpdates.append(soloSlotMask)
        var solo = Set<Int>()
        for i in 0..<LivePatchState.maxSlots where (soloSlotMask & (UInt16(1) << i)) != 0 {
            solo.insert(i)
        }
        b.currentSnapshotPatch.soloSlots = solo
        b.pendingPatchCommands += 1
        return true
    }

    func setTranspose(
        _ handle: AudioCoreOpaqueHandle,
        globalTranspose: Int8,
        hasGlobalTranspose: Bool,
        slotTranspose: [Int8],
        slotMask: UInt16,
        busTranspose: [Int8],
        busMask: UInt8
    ) -> Bool {
        guard let b = box(for: handle) else { return false }
        b.lock.lock()
        defer { b.lock.unlock() }
        guard !b.rejectPatchEnqueue else {
            b.metrics.droppedPatchUpdates += 1
            return false
        }
        b.transposeUpdates.append((
            globalTranspose: globalTranspose,
            hasGlobalTranspose: hasGlobalTranspose,
            slotTranspose: slotTranspose,
            slotMask: slotMask,
            busTranspose: busTranspose,
            busMask: busMask
        ))
        if hasGlobalTranspose {
            b.currentSnapshotPatch.globalTranspose = Int(globalTranspose)
        }
        for i in 0..<min(slotTranspose.count, LivePatchState.maxSlots) where (slotMask & (UInt16(1) << i)) != 0 {
            b.currentSnapshotPatch.slots[i].transpose = Int(slotTranspose[i])
        }
        for i in 0..<min(busTranspose.count, LivePatchState.maxBuses) where (busMask & (UInt8(1) << i)) != 0 {
            b.currentSnapshotPatch.buses[i].transpose = Int(busTranspose[i])
        }
        b.pendingPatchCommands += 1
        return true
    }

    func tryGetPatchSnapshot(_ handle: AudioCoreOpaqueHandle) -> (patch: LivePatchState, patchEpoch: UInt64)? {
        guard let b = box(for: handle) else { return nil }
        b.lock.lock()
        defer { b.lock.unlock() }
        return (patch: b.currentSnapshotPatch, patchEpoch: b.metrics.appliedPatchEpoch)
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

    func testBridgeValidatesChannelMixBusMixAndPatchRejectingNaNAndInfinity() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())

        let nanChannelMix = ChannelMix(enabled: true, muted: false, volume: .nan, gain: 1.0, pan: 0.0)
        let infBusMix = BusMix(enabled: true, volume: 0.8, pan: 0.0, solo: false, gain: .infinity)

        XCTAssertEqual(bridge.setChannelMix(slotIndex: 0, mix: nanChannelMix), .rejectedInvalid)
        XCTAssertEqual(bridge.setChannelMix(slotIndex: LivePatchState.maxSlots, mix: ChannelMix()), .rejectedInvalid)
        XCTAssertEqual(bridge.setBusMix(busIndex: 0, mix: infBusMix), .rejectedInvalid)
        XCTAssertEqual(bridge.setBusMix(busIndex: LivePatchState.maxBuses, mix: BusMix()), .rejectedInvalid)

        var badPatch = LivePatchState()
        badPatch.masterVolume = -.infinity
        XCTAssertEqual(bridge.submitPatchUpdate(badPatch, flags: .all, isFadeFrame: false), .rejectedInvalid)
        XCTAssertTrue(box.channelMixUpdates.isEmpty)
        XCTAssertTrue(box.busMixUpdates.isEmpty)
        XCTAssertTrue(box.patchUpdates.isEmpty)

        bridge.teardown()
    }

    func testBridgeRejectsToneParamsAndArpNaNInfinityAndInt32Overflow() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))

        var nanTonePatch = LivePatchState()
        nanTonePatch.slots[0].tone.reverb.wet = .nan
        XCTAssertEqual(bridge.submitPatchUpdate(nanTonePatch, flags: [.audioEffects], isFadeFrame: false), .rejectedInvalid)

        var infEqPatch = LivePatchState()
        infEqPatch.buses[0].tone.channelEQ.outputGain = .infinity
        XCTAssertEqual(bridge.submitPatchUpdate(infEqPatch, flags: [.audioEffects], isFadeFrame: false), .rejectedInvalid)

        var badBigReverbStyle = LivePatchState()
        badBigReverbStyle.slots[0].tone.bigReverb.style = "UnsupportedStyle"
        XCTAssertEqual(bridge.submitPatchUpdate(badBigReverbStyle, flags: [.audioEffects], isFadeFrame: false), .rejectedInvalid)

        var shimmerPatch = LivePatchState()
        shimmerPatch.slots[0].tone.bigReverb.style = "Shimmer"
        var shimmerResult: PatchEnqueueResult?
        XCTAssertEqual(
            bridge.submitPatchUpdate(shimmerPatch, flags: [.audioEffects], isFadeFrame: false) { shimmerResult = $0 },
            .pendingAsync
        )
        bridge.flushMidiProducerSync()
        XCTAssertEqual(shimmerResult, .enqueued)

        var nanArpPatch = LivePatchState()
        nanArpPatch.slots[0].arpeggiator = ArpeggiatorParams(gate: .nan)
        XCTAssertEqual(bridge.submitPatchUpdate(nanArpPatch, flags: [.midi], isFadeFrame: false), .rejectedInvalid)

        var intOverflowPatch = LivePatchState()
        intOverflowPatch.slots[0].tone.bitCrusher.resolution = Int(Int32.max) + 1
        XCTAssertEqual(bridge.submitPatchUpdate(intOverflowPatch, flags: [.audioEffects], isFadeFrame: false), .rejectedInvalid)

        var intBoundaryPatch = LivePatchState()
        intBoundaryPatch.slots[0].tone.bitCrusher.resolution = Int(Int32.min)
        intBoundaryPatch.slots[0].tone.pulse.filterSlope = Int(Int32.max)
        var boundaryResult: PatchEnqueueResult?
        XCTAssertEqual(
            bridge.submitPatchUpdate(intBoundaryPatch, flags: [.audioEffects], isFadeFrame: false) { boundaryResult = $0 },
            .pendingAsync
        )
        bridge.flushMidiProducerSync()
        XCTAssertEqual(boundaryResult, .enqueued)

        bridge.teardown()
    }

    func testBridgeMaps16SlotsAnd8BusesAndHandlesEnqueueFailure() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())

        var patch = LivePatchState()
        patch.masterVolume = 0.72
        patch.globalTranspose = -2
        patch.soloSlots = [0, 15]
        patch.slots[15].mix.volume = 0.65
        patch.buses[7].mix.volume = 0.55

        var firstOutcome: PatchEnqueueResult?
        XCTAssertEqual(
            bridge.submitPatchUpdate(patch, flags: [.levels, .solo, .master], isFadeFrame: false) { firstOutcome = $0 },
            .pendingAsync
        )
        bridge.flushMidiProducerSync()
        XCTAssertEqual(firstOutcome, .enqueued)
        XCTAssertEqual(box.patchUpdates.count, 1)
        XCTAssertEqual(box.patchUpdates[0].patch.slots.count, LivePatchState.maxSlots)
        XCTAssertEqual(box.patchUpdates[0].patch.buses.count, LivePatchState.maxBuses)
        XCTAssertEqual(box.patchUpdates[0].flags, [.levels, .solo, .master])
        XCTAssertFalse(box.patchUpdates[0].isFadeFrame)

        box.lock.lock()
        box.rejectPatchEnqueue = true
        box.lock.unlock()

        var secondOutcome: PatchEnqueueResult?
        XCTAssertEqual(
            bridge.submitPatchUpdate(patch, flags: .all, isFadeFrame: true) { secondOutcome = $0 },
            .pendingAsync
        )
        bridge.flushMidiProducerSync()
        XCTAssertEqual(secondOutcome, .droppedByCore)
        XCTAssertEqual(bridge.patchUpdateOverflowDropCount, 1)

        bridge.teardown()
    }

    func testBridgeSetSoloSlotsAndTransposeForwardingAndSnapshotRead() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())

        var soloOutcome: PatchEnqueueResult?
        var transposeOutcome: PatchEnqueueResult?
        XCTAssertEqual(bridge.setSoloSlots([0, 3, 15, 99]), .rejectedInvalid)
        XCTAssertEqual(bridge.setSoloSlots([0, 3, 15]) { soloOutcome = $0 }, .pendingAsync)
        XCTAssertEqual(
            bridge.setTranspose(globalTranspose: 3, slotTransposes: [1: -5], busTransposes: [2: 7]) { transposeOutcome = $0 },
            .pendingAsync
        )
        bridge.flushMidiProducerSync()
        XCTAssertEqual(soloOutcome, .enqueued)
        XCTAssertEqual(transposeOutcome, .enqueued)
        XCTAssertEqual(box.soloMaskUpdates.last, (UInt16(1) << 0) | (UInt16(1) << 3) | (UInt16(1) << 15))

        let gen = bridge.beginSession()
        var leftMut = [Float](repeating: 0, count: 64)
        var rightMut = [Float](repeating: 0, count: 64)
        leftMut.withUnsafeMutableBufferPointer { lPtr in
            rightMut.withUnsafeMutableBufferPointer { rPtr in
                let buf = AudioCoreRenderBuffer(
                    left: lPtr.baseAddress,
                    right: rPtr.baseAddress,
                    frameCount: 64,
                    sampleRate: 48_000,
                    sampleTime: 0
                )
                bridge.renderCallback(expectedGeneration: gen, buffer: buf, renderDurationNs: 1000, hostDiscontinuity: false)
            }
        }
        bridge.beginStop()

        XCTAssertEqual(bridge.tryReadAppliedPatchEpoch(), 2)
        let snapshot = try XCTUnwrap(bridge.tryGetPatchSnapshot())
        XCTAssertEqual(snapshot.patchEpoch, 2)
        XCTAssertEqual(snapshot.patch.soloSlots, [0, 3, 15])
        XCTAssertEqual(snapshot.patch.globalTranspose, 3)
        XCTAssertEqual(snapshot.patch.slots[1].transpose, -5)
        XCTAssertEqual(snapshot.patch.buses[2].transpose, 7)

        bridge.teardown()
    }

    func testBridgeTeardownRejectsSubsequentPatchUpdatesAndSnapshotReads() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        bridge.teardown()

        XCTAssertEqual(bridge.submitPatchUpdate(LivePatchState(), flags: .all, isFadeFrame: false), .rejectedTornDown)
        XCTAssertEqual(bridge.setChannelMix(slotIndex: 0, mix: ChannelMix()), .rejectedTornDown)
        XCTAssertEqual(bridge.setBusMix(busIndex: 0, mix: BusMix()), .rejectedTornDown)
        XCTAssertEqual(bridge.setSoloSlots([0]), .rejectedTornDown)
        XCTAssertEqual(bridge.setTranspose(globalTranspose: 0, slotTransposes: [:], busTransposes: [:]), .rejectedTornDown)
        XCTAssertNil(bridge.tryReadAppliedPatchEpoch())
        XCTAssertNil(bridge.tryGetPatchSnapshot())
    }

    func testBridgeConcurrentTeardownAndSnapshotReadsDoNotCrashOrRace() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let readGroup = DispatchGroup()

        for _ in 0..<4 {
            readGroup.enter()
            DispatchQueue.global(qos: .userInitiated).async {
                for _ in 0..<200 {
                    _ = bridge.tryReadAppliedPatchEpoch()
                    _ = bridge.tryGetPatchSnapshot()
                }
                readGroup.leave()
            }
        }

        bridge.teardown()
        readGroup.wait()

        XCTAssertNil(bridge.tryReadAppliedPatchEpoch())
        XCTAssertNil(bridge.tryGetPatchSnapshot())
    }

    func testFeatureARuntimeCoordinatorPatchSyncOrderingAndNoFeedbackLoop() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())
        let sceneA = PresetState(id: "scene-a", name: "A", snapshot: PresetStateSnapshot())
        let session = PresetStateSession(states: [sceneA], activeId: "scene-a", patchState: LivePatchState())
        let coordinator = try FeatureARuntimeCoordinator(
            session: session,
            midiOutput: bridge,
            patchOutput: bridge
        )

        XCTAssertEqual(
            coordinator.updateChannelMix(slotIndex: 0, mix: ChannelMix(enabled: true, muted: false, volume: 0.6, gain: 1.0, pan: -0.1)),
            .pendingAsync
        )
        XCTAssertEqual(
            coordinator.updateBusMix(busIndex: 1, mix: BusMix(enabled: true, volume: 0.7, pan: 0.2, solo: true, gain: 1.0)),
            .pendingAsync
        )
        XCTAssertEqual(coordinator.updateSoloSlots([0, 2]), .pendingAsync)
        XCTAssertEqual(coordinator.updateTranspose(globalTranspose: 1, slotTransposes: [0: 4], busTransposes: [1: -3]), .pendingAsync)
        XCTAssertTrue(session.activeStateDirty)

        bridge.flushMidiProducerSync()
        XCTAssertEqual(coordinator.pendingPatchUpdateCount, 0)
        XCTAssertEqual(coordinator.confirmedPatchUpdateCount, 4)
        XCTAssertEqual(coordinator.rejectedPatchUpdateCount, 0)

        let gen = bridge.beginSession()
        var left = [Float](repeating: 0, count: 64)
        var right = [Float](repeating: 0, count: 64)
        left.withUnsafeMutableBufferPointer { lPtr in
            right.withUnsafeMutableBufferPointer { rPtr in
                let buf = AudioCoreRenderBuffer(
                    left: lPtr.baseAddress,
                    right: rPtr.baseAddress,
                    frameCount: 64,
                    sampleRate: 48_000,
                    sampleTime: 0
                )
                bridge.renderCallback(expectedGeneration: gen, buffer: buf, renderDurationNs: 1000, hostDiscontinuity: false)
            }
        }
        bridge.beginStop()

        // Reconciling applied epoch must not mark state dirty or trigger autosave feedback.
        session.overwriteActive()
        let overwriteCountBeforeSync = session.overwriteCount
        XCTAssertFalse(session.activeStateDirty)
        XCTAssertEqual(coordinator.syncAppliedPatchEpoch(), 4)
        XCTAssertEqual(coordinator.lastObservedPatchEpoch, 4)
        XCTAssertFalse(session.activeStateDirty)
        XCTAssertEqual(session.overwriteCount, overwriteCountBeforeSync)

        // Asynchronous C ABI rejection propagates to coordinator.rejectedPatchUpdateCount.
        box.lock.lock()
        box.rejectPatchEnqueue = true
        box.lock.unlock()
        var rejectedOutcome: PatchEnqueueResult?
        XCTAssertEqual(coordinator.updateSoloSlots([1]) { rejectedOutcome = $0 }, .pendingAsync)
        bridge.flushMidiProducerSync()
        XCTAssertEqual(rejectedOutcome, .droppedByCore)
        XCTAssertEqual(coordinator.rejectedPatchUpdateCount, 1)

        coordinator.teardown()
        XCTAssertEqual(coordinator.updateSoloSlots([0]), .rejectedTornDown)
        bridge.teardown()
    }

    func testFeatureARuntimeCoordinatorMasterVolumeAndSceneRecallFlags() throws {
        let cabi = FakeAudioCoreCABI()
        let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
        let box = try XCTUnwrap(cabi.firstBox())

        let sceneA = PresetState(id: "scene-a", name: "A", snapshot: PresetStateSnapshot())
        let sceneB = PresetState(id: "scene-b", name: "B", snapshot: PresetStateSnapshot())
        let payload = PresetStateStorePayload(
            states: [sceneA, sceneB],
            activeId: "scene-a",
            autoSave: false,
            keepCurrentModWheel: false,
            options: PresetStateOptions(recallLevels: true, recallAudioEffects: true, recallMidi: true),
            barTiming: PresetStateBarTiming(),
            transitionDurationSec: 0.0,
            transitionCurve: .linear
        )
        let store = InMemoryPresetStateStore(initialPayload: payload)
        let session = PresetStateSession(patchState: LivePatchState())
        let coordinator = try FeatureARuntimeCoordinator(
            session: session,
            store: store,
            midiOutput: bridge,
            patchOutput: bridge
        )

        bridge.flushMidiProducerSync()
        // restoreIfPresent includes .master
        XCTAssertTrue(box.patchUpdates.contains { $0.flags.contains(.master) })

        box.lock.lock()
        box.patchUpdates.removeAll()
        box.lock.unlock()

        // Scene selection preserves masterVolume (does not include .master)
        try coordinator.selectScene(id: "scene-b", animated: false)
        bridge.flushMidiProducerSync()
        XCTAssertEqual(box.patchUpdates.count, 1)
        XCTAssertFalse(box.patchUpdates[0].flags.contains(.master))

        // Explicit master volume update sends .master
        XCTAssertEqual(coordinator.updateMasterVolume(0.55), .pendingAsync)
        bridge.flushMidiProducerSync()
        XCTAssertEqual(session.patchState?.masterVolume, 0.55)
        XCTAssertTrue(box.patchUpdates.last?.flags.contains(.master) == true)

        coordinator.teardown()
        bridge.teardown()
    }

    func testCoordinatorDispatchCompletionContractCoversAllOutcomesAndRaces() throws {
        // 1. Synchronous .rejectedInvalid from bridge invokes completion(.droppedByCore) once
        do {
            let cabi = FakeAudioCoreCABI()
            let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
            let session = PresetStateSession(patchState: LivePatchState())
            let coordinator = try FeatureARuntimeCoordinator(
                session: session,
                midiOutput: bridge,
                patchOutput: bridge
            )

            var invalidResults: [PatchEnqueueResult] = []
            let nanMix = ChannelMix(enabled: true, muted: false, volume: .nan, gain: 1.0, pan: 0.0)
            let invalidStatus = coordinator.updateChannelMix(slotIndex: 0, mix: nanMix) { invalidResults.append($0) }
            XCTAssertEqual(invalidStatus, .rejectedInvalid)
            XCTAssertEqual(invalidResults, [.droppedByCore])
            XCTAssertEqual(coordinator.pendingPatchUpdateCount, 0)
            XCTAssertEqual(coordinator.rejectedPatchUpdateCount, 1)

            // 2. Synchronous .rejectedTornDown from bridge (while coordinator not yet torn down)
            bridge.teardown()
            var bridgeDownResults: [PatchEnqueueResult] = []
            let bridgeDownStatus = coordinator.updateSoloSlots([0]) { bridgeDownResults.append($0) }
            XCTAssertEqual(bridgeDownStatus, .rejectedTornDown)
            XCTAssertEqual(bridgeDownResults, [.cancelledOnTeardown])
            XCTAssertEqual(coordinator.pendingPatchUpdateCount, 0)

            // 3. Synchronous .rejectedTornDown from coordinator.teardown()
            coordinator.teardown()
            var coordDownResults: [PatchEnqueueResult] = []
            let coordDownStatus = coordinator.updateSoloSlots([0]) { coordDownResults.append($0) }
            XCTAssertEqual(coordDownStatus, .rejectedTornDown)
            XCTAssertEqual(coordDownResults, [.cancelledOnTeardown])
        }

        // 4. .pendingAsync followed by .enqueued and .droppedByCore, and teardown race with pending op
        do {
            let cabi = FakeAudioCoreCABI()
            let bridge = try XCTUnwrap(CoreAudioCoreBridge(cabi: cabi))
            let box = try XCTUnwrap(cabi.firstBox())
            let session = PresetStateSession(patchState: LivePatchState())
            let coordinator = try FeatureARuntimeCoordinator(
                session: session,
                midiOutput: bridge,
                patchOutput: bridge
            )

            var okResults: [PatchEnqueueResult] = []
            XCTAssertEqual(coordinator.updateSoloSlots([1]) { okResults.append($0) }, .pendingAsync)
            bridge.flushMidiProducerSync()
            XCTAssertEqual(okResults, [.enqueued])
            XCTAssertEqual(coordinator.confirmedPatchUpdateCount, 1)

            box.lock.lock()
            box.rejectPatchEnqueue = true
            box.lock.unlock()
            var failResults: [PatchEnqueueResult] = []
            XCTAssertEqual(coordinator.updateSoloSlots([2]) { failResults.append($0) }, .pendingAsync)
            bridge.flushMidiProducerSync()
            XCTAssertEqual(failResults, [.droppedByCore])
            XCTAssertEqual(coordinator.rejectedPatchUpdateCount, 1)

            // Teardown race with pending operation: deterministic manual completion stub
            let manualStub = ManualCompletionPatchOutputStub()
            let raceCoordinator = try FeatureARuntimeCoordinator(
                session: PresetStateSession(patchState: LivePatchState()),
                midiOutput: bridge,
                patchOutput: manualStub
            )
            var raceResults: [PatchEnqueueResult] = []
            XCTAssertEqual(raceCoordinator.updateSoloSlots([0]) { raceResults.append($0) }, .pendingAsync)
            XCTAssertEqual(raceCoordinator.pendingPatchUpdateCount, 1)

            raceCoordinator.teardown()
            manualStub.completeNext(with: .enqueued)
            manualStub.completeNext(with: .enqueued) // duplicate attempt must be ignored
            XCTAssertEqual(raceResults, [.cancelledOnTeardown])
            XCTAssertEqual(raceCoordinator.pendingPatchUpdateCount, 0)
            XCTAssertEqual(raceCoordinator.confirmedPatchUpdateCount, 0)

            // 5. Exactly-once guarantee even if a backend invokes completion and returns .rejectedInvalid
            let doubleStub = DoubleCallbackInvalidPatchOutputStub()
            let doubleCoordinator = try FeatureARuntimeCoordinator(
                session: PresetStateSession(patchState: LivePatchState()),
                midiOutput: bridge,
                patchOutput: doubleStub
            )
            var doubleResults: [PatchEnqueueResult] = []
            XCTAssertEqual(doubleCoordinator.updateSoloSlots([0]) { doubleResults.append($0) }, .rejectedInvalid)
            XCTAssertEqual(doubleResults.count, 1)
            XCTAssertEqual(doubleResults, [.droppedByCore])

            bridge.teardown()
        }
    }
}

private final class ManualCompletionPatchOutputStub: PatchRuntimeOutput {
    private var completions: [(PatchEnqueueResult) -> Void] = []

    func submitPatchUpdate(_ patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        if let completion { completions.append(completion) }
        return .pendingAsync
    }
    func setChannelMix(slotIndex: Int, mix: ChannelMix, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        if let completion { completions.append(completion) }
        return .pendingAsync
    }
    func setBusMix(busIndex: Int, mix: BusMix, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        if let completion { completions.append(completion) }
        return .pendingAsync
    }
    func setSoloSlots(_ soloSlots: Set<Int>, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        if let completion { completions.append(completion) }
        return .pendingAsync
    }
    func setTranspose(globalTranspose: Int?, slotTransposes: [Int: Int], busTransposes: [Int: Int], completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        if let completion { completions.append(completion) }
        return .pendingAsync
    }
    func tryReadAppliedPatchEpoch() -> UInt64? { nil }

    func completeNext(with result: PatchEnqueueResult) {
        for c in completions {
            c(result)
        }
    }
}

private final class DoubleCallbackInvalidPatchOutputStub: PatchRuntimeOutput {
    func submitPatchUpdate(_ patch: LivePatchState, flags: PatchUpdateFlags, isFadeFrame: Bool, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.droppedByCore)
        return .rejectedInvalid
    }
    func setChannelMix(slotIndex: Int, mix: ChannelMix, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.droppedByCore)
        return .rejectedInvalid
    }
    func setBusMix(busIndex: Int, mix: BusMix, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.droppedByCore)
        return .rejectedInvalid
    }
    func setSoloSlots(_ soloSlots: Set<Int>, completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.droppedByCore)
        return .rejectedInvalid
    }
    func setTranspose(globalTranspose: Int?, slotTransposes: [Int: Int], busTransposes: [Int: Int], completion: ((PatchEnqueueResult) -> Void)?) -> PatchDispatchStatus {
        completion?(.droppedByCore)
        return .rejectedInvalid
    }
    func tryReadAppliedPatchEpoch() -> UInt64? { nil }
}

private final class FakeSf2ControlPlaneCABI: AudioCoreCABIProviding {
    private var nextAddress: Int = 0x5000
    var sf2LoadResult: AudioCoreSf2Error? = nil
    var lastLoadRequest: AudioCoreSf2LoadRequest?
    var clearedSlots: [UInt8] = []
    var collectCalls = 0
    var collectReturns = false
    var evictReturn = 0
    var sf2Metrics: AudioCoreSf2RuntimeMetrics? = AudioCoreSf2RuntimeMetrics(
        budgetLimitBytes: 512 * 1024 * 1024,
        budgetUsedBytes: 1024,
        budgetPeakBytes: 2048,
        samplePoolEntryCount: 1,
        activeVoiceCount: 4
    )
    var destroyed = false
    var onLoadEntered: (() -> Void)?
    var onDestroyEntered: (() -> Void)?

    func create(format: AudioCoreFormat) -> AudioCoreOpaqueHandle? {
        nextAddress += 16
        return OpaquePointer(bitPattern: nextAddress)
    }
    func destroy(_ handle: AudioCoreOpaqueHandle) {
        onDestroyEntered?()
        destroyed = true
    }
    func atomicsLockFree(_ handle: AudioCoreOpaqueHandle) -> Bool { true }
    func prepare(_ handle: AudioCoreOpaqueHandle, format: AudioCoreFormat) -> Bool { true }
    func beginSession(_ handle: AudioCoreOpaqueHandle) -> UInt64 { 1 }
    func beginStop(_ handle: AudioCoreOpaqueHandle) {}
    func enterCallback(_ handle: AudioCoreOpaqueHandle, expectedGeneration: UInt64) -> Bool { false }
    func leaveCallback(_ handle: AudioCoreOpaqueHandle) {}
    func activeCallbacks(_ handle: AudioCoreOpaqueHandle) -> UInt32 { 0 }
    func enqueueMidi(_ handle: AudioCoreOpaqueHandle, event: AudioCoreMidiWireEvent) -> Bool { true }
    func enqueueArpCommand(_ handle: AudioCoreOpaqueHandle, command: AudioCoreArpCommand) -> Bool { true }
    func popDispatchedMidi(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMidiWireEvent? { nil }
    func render(_ handle: AudioCoreOpaqueHandle, buffer: AudioCoreRenderBuffer, renderDurationNs: UInt64, hostDiscontinuity: Bool) {}
    func resetMetrics(_ handle: AudioCoreOpaqueHandle) {}
    func getMetrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMetrics { AudioCoreMetrics() }

    func loadSlotSf2(_ handle: AudioCoreOpaqueHandle, request: AudioCoreSf2LoadRequest) -> AudioCoreSf2Error? {
        lastLoadRequest = request
        onLoadEntered?()
        return sf2LoadResult
    }
    func clearSlotInstrument(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8) -> Bool {
        clearedSlots.append(slotIndex)
        return true
    }
    func collectRetired(_ handle: AudioCoreOpaqueHandle) -> Bool {
        collectCalls += 1
        return collectReturns
    }
    func evictUnusedSamples(_ handle: AudioCoreOpaqueHandle) -> Int {
        evictReturn
    }
    func getSf2Metrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreSf2RuntimeMetrics? {
        sf2Metrics
    }
}

final class CoreAudioCoreBridgeSf2ContractTests: XCTestCase {
    func testSf2ErrorCodeMapping() {
        XCTAssertNil(AudioCoreSf2Error(cCode: 0))
        XCTAssertEqual(AudioCoreSf2Error(cCode: 1), .invalidArg)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 2), .invalidSlot)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 3), .fileNotFound)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 4), .invalidSf2)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 5), .budgetLimit)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 6), .presetNotFound)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 7), .queueFull)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 8), .shutdown)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 9), .cloneFailed)
        XCTAssertEqual(AudioCoreSf2Error(cCode: 99), .unknown(99))
    }

    func testSf2LoadRequestValidation() {
        XCTAssertNil(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/piano.sf2", bank: 0, preset: 0, maxVoices: 16, channelMask: 0x0001, transposeSemitones: 0).validate())
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: -1, utf8Path: "/tmp/a.sf2").validate(), .invalidSlot)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 16, utf8Path: "/tmp/a.sf2").validate(), .invalidSlot)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "").validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "bad\0path").validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2", bank: -1).validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2", preset: -1).validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2", maxVoices: 0).validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2", maxVoices: 65).validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2", transposeSemitones: -129).validate(), .invalidArg)
        XCTAssertEqual(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2", transposeSemitones: 128).validate(), .invalidArg)
    }

    func testSf2ControlPlaneContractAndTeardownSafety() {
        let cabi = FakeSf2ControlPlaneCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization to succeed")
            return
        }

        // Invalid request rejected before reaching C ABI.
        XCTAssertEqual(bridge.loadSlotSf2ControlPlane(AudioCoreSf2LoadRequest(slotIndex: 16, utf8Path: "/tmp/a.sf2")), .invalidSlot)
        XCTAssertNil(cabi.lastLoadRequest)

        let valid = AudioCoreSf2LoadRequest(slotIndex: 2, utf8Path: "/tmp/pad.sf2", bank: 1, preset: 3, maxVoices: 24, channelMask: 0x0004, transposeSemitones: -12)
        XCTAssertNil(bridge.loadSlotSf2ControlPlane(valid))
        XCTAssertEqual(cabi.lastLoadRequest, valid)

        cabi.sf2LoadResult = .budgetLimit
        XCTAssertEqual(bridge.loadSlotSf2ControlPlane(valid), .budgetLimit)

        XCTAssertTrue(bridge.clearSlotInstrument(slotIndex: 2))
        XCTAssertFalse(bridge.clearSlotInstrument(slotIndex: 16))
        XCTAssertEqual(cabi.clearedSlots, [2])

        cabi.collectReturns = true
        XCTAssertTrue(bridge.collectRetiredInstrument())
        XCTAssertEqual(cabi.collectCalls, 1)

        cabi.evictReturn = 3
        XCTAssertEqual(bridge.evictUnusedSamples(), 3)

        let metrics = bridge.tryGetSf2Metrics()
        XCTAssertEqual(metrics?.budgetLimitBytes, 512 * 1024 * 1024)
        XCTAssertEqual(metrics?.budgetUsedBytes, 1024)
        XCTAssertEqual(metrics?.budgetPeakBytes, 2048)
        XCTAssertEqual(metrics?.samplePoolEntryCount, 1)
        XCTAssertEqual(metrics?.activeVoiceCount, 4)

        bridge.teardown()
        XCTAssertTrue(cabi.destroyed)
        XCTAssertEqual(bridge.loadSlotSf2ControlPlane(valid), .cancelledOnTeardown)
        XCTAssertFalse(bridge.clearSlotInstrument(slotIndex: 0))
        XCTAssertFalse(bridge.collectRetiredInstrument())
        XCTAssertEqual(bridge.evictUnusedSamples(), 0)
        XCTAssertNil(bridge.tryGetSf2Metrics())
    }

    func testConcurrentTeardownWaitsForInFlightSf2LoadAndDestroysExactlyOnce() {
        let cabi = FakeSf2ControlPlaneCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization to succeed")
            return
        }

        let loadEntered = DispatchSemaphore(value: 0)
        let releaseLoad = DispatchSemaphore(value: 0)
        let enteredTearingDown = DispatchSemaphore(value: 0)
        let waitingForTeardown = DispatchSemaphore(value: 0)
        let finishedDestroyed = DispatchSemaphore(value: 0)
        let destroyEntered = DispatchSemaphore(value: 0)
        let releaseDestroy = DispatchSemaphore(value: 0)
        let destroyCountLock = NSLock()
        var destroyCount = 0
        var destroyCompleted = false

        // Always release blocked worker threads even if an assertion fails early.
        // Do not nil `teardownObserverForTest` here while a background teardown may read it;
        // `bridge` is local to this test and the observer does not retain `bridge`.
        defer {
            releaseLoad.signal()
            releaseDestroy.signal()
        }

        bridge.teardownObserverForTest = { event in
            switch event {
            case .enteredTearingDown:
                enteredTearingDown.signal()
            case .waitingForExistingTeardown:
                waitingForTeardown.signal()
            case .finishedDestroyed:
                finishedDestroyed.signal()
            }
        }
        cabi.onLoadEntered = {
            loadEntered.signal()
            releaseLoad.wait()
        }
        cabi.onDestroyEntered = {
            destroyCountLock.lock()
            destroyCount += 1
            destroyCountLock.unlock()
            destroyEntered.signal()
            releaseDestroy.wait()
            destroyCountLock.lock()
            destroyCompleted = true
            destroyCountLock.unlock()
        }

        let valid = AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/in_flight.sf2")
        let loadDone = DispatchSemaphore(value: 0)
        DispatchQueue.global(qos: .userInitiated).async {
            XCTAssertNil(bridge.loadSlotSf2ControlPlane(valid))
            loadDone.signal()
        }

        // 1. Deterministically confirm the fake C ABI load is executing.
        XCTAssertEqual(loadEntered.wait(timeout: .now() + 2.0), .success)

        // 2. Start first teardown caller and deterministically confirm admission closed (.tearingDown).
        let teardown1Done = DispatchSemaphore(value: 0)
        let teardown2Done = DispatchSemaphore(value: 0)
        var teardown1SawDestroyDone = false
        var teardown2SawDestroyDone = false

        DispatchQueue.global(qos: .userInitiated).async {
            bridge.teardown()
            destroyCountLock.lock()
            teardown1SawDestroyDone = destroyCompleted
            destroyCountLock.unlock()
            teardown1Done.signal()
        }
        XCTAssertEqual(enteredTearingDown.wait(timeout: .now() + 2.0), .success)

        // 3. Start second concurrent teardown caller and deterministically confirm it entered the wait path.
        DispatchQueue.global(qos: .userInitiated).async {
            bridge.teardown()
            destroyCountLock.lock()
            teardown2SawDestroyDone = destroyCompleted
            destroyCountLock.unlock()
            teardown2Done.signal()
        }
        XCTAssertEqual(waitingForTeardown.wait(timeout: .now() + 2.0), .success)

        // 4. Only after admission closure is deterministically proven, verify all 5 SF2 ops are rejected.
        XCTAssertEqual(bridge.loadSlotSf2ControlPlane(valid), .cancelledOnTeardown)
        XCTAssertFalse(bridge.clearSlotInstrument(slotIndex: 0))
        XCTAssertFalse(bridge.collectRetiredInstrument())
        XCTAssertEqual(bridge.evictUnusedSamples(), 0)
        XCTAssertNil(bridge.tryGetSf2Metrics())

        // Neither destroy nor either teardown may finish while load is still blocked.
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 0.1), .timedOut)
        XCTAssertEqual(teardown1Done.wait(timeout: .now() + 0.05), .timedOut)
        XCTAssertEqual(teardown2Done.wait(timeout: .now() + 0.05), .timedOut)

        // 5. Release the in-flight load; destroy must enter, and neither teardown may return while blocked.
        releaseLoad.signal()
        XCTAssertEqual(loadDone.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(teardown1Done.wait(timeout: .now() + 0.05), .timedOut)
        XCTAssertEqual(teardown2Done.wait(timeout: .now() + 0.05), .timedOut)

        // 6. Release destroy; verify .finishedDestroyed, single destroy call, and both callers saw completion.
        releaseDestroy.signal()
        XCTAssertEqual(finishedDestroyed.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(teardown1Done.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(teardown2Done.wait(timeout: .now() + 2.0), .success)

        destroyCountLock.lock()
        let finalDestroyCount = destroyCount
        destroyCountLock.unlock()
        XCTAssertEqual(finalDestroyCount, 1)
        XCTAssertTrue(teardown1SawDestroyDone)
        XCTAssertTrue(teardown2SawDestroyDone)
    }
}

final class CoreAudioCoreBridgeAsyncSf2Tests: XCTestCase {
    private final class AsyncSf2FakeCABI: AudioCoreCABIProviding {
        private var nextAddress = 0x9000
        let lock = NSLock()
        var loadRequests: [AudioCoreSf2LoadRequest] = []
        var clearCalls: [UInt8] = []
        var loadError: AudioCoreSf2Error?
        var destroyCount = 0
        var beginStopCount = 0
        var onLoadEntered: ((AudioCoreSf2LoadRequest) -> Void)?
        var onClearEntered: ((UInt8) -> Void)?
        var onBeginStopEntered: (() -> Void)?
        var onDestroyEntered: (() -> Void)?

        func create(format: AudioCoreFormat) -> AudioCoreOpaqueHandle? {
            lock.lock()
            defer { lock.unlock() }
            nextAddress += 16
            return OpaquePointer(bitPattern: nextAddress)
        }
        func destroy(_ handle: AudioCoreOpaqueHandle) {
            onDestroyEntered?()
            lock.lock()
            destroyCount += 1
            lock.unlock()
        }
        func atomicsLockFree(_ handle: AudioCoreOpaqueHandle) -> Bool { true }
        func prepare(_ handle: AudioCoreOpaqueHandle, format: AudioCoreFormat) -> Bool { true }
        func beginSession(_ handle: AudioCoreOpaqueHandle) -> UInt64 { 1 }
        func beginStop(_ handle: AudioCoreOpaqueHandle) {
            lock.lock()
            beginStopCount += 1
            lock.unlock()
            onBeginStopEntered?()
        }
        func enterCallback(_ handle: AudioCoreOpaqueHandle, expectedGeneration: UInt64) -> Bool { false }
        func leaveCallback(_ handle: AudioCoreOpaqueHandle) {}
        func activeCallbacks(_ handle: AudioCoreOpaqueHandle) -> UInt32 { 0 }
        func enqueueMidi(_ handle: AudioCoreOpaqueHandle, event: AudioCoreMidiWireEvent) -> Bool { true }
        func enqueueArpCommand(_ handle: AudioCoreOpaqueHandle, command: AudioCoreArpCommand) -> Bool { true }
        func popDispatchedMidi(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMidiWireEvent? { nil }
        func render(_ handle: AudioCoreOpaqueHandle, buffer: AudioCoreRenderBuffer, renderDurationNs: UInt64, hostDiscontinuity: Bool) {}
        func resetMetrics(_ handle: AudioCoreOpaqueHandle) {}
        func getMetrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMetrics { AudioCoreMetrics() }

        func loadSlotSf2(_ handle: AudioCoreOpaqueHandle, request: AudioCoreSf2LoadRequest) -> AudioCoreSf2Error? {
            lock.lock()
            loadRequests.append(request)
            let err = loadError
            lock.unlock()
            onLoadEntered?(request)
            return err
        }
        func clearSlotInstrument(_ handle: AudioCoreOpaqueHandle, slotIndex: UInt8) -> Bool {
            lock.lock()
            clearCalls.append(slotIndex)
            lock.unlock()
            onClearEntered?(slotIndex)
            return true
        }
        func collectRetired(_ handle: AudioCoreOpaqueHandle) -> Bool { false }
        func evictUnusedSamples(_ handle: AudioCoreOpaqueHandle) -> Int { 0 }
        func getSf2Metrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreSf2RuntimeMetrics? { AudioCoreSf2RuntimeMetrics() }
    }

    func testAsyncLoadRunsOffCallerThreadAndFailurePreservesConfirmed() {
        let cabi = AsyncSf2FakeCABI()
        let loaderQueue = DispatchQueue(label: "test.m33a2.loader.basic")
        guard let bridge = CoreAudioCoreBridge(cabi: cabi, sf2LoaderQueue: loaderQueue) else {
            XCTFail("Expected bridge initialization")
            return
        }
        let callerIsMain = Thread.isMainThread
        let done1 = DispatchSemaphore(value: 0)
        var completionOnDifferentThread = false
        var firstResult: AudioCoreSf2AsyncResult?
        let req1 = AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/piano.sf2")

        let (h1, s1) = bridge.submitSlotSf2Load(req1) { res in
            completionOnDifferentThread = (Thread.isMainThread != callerIsMain) || !callerIsMain
            firstResult = res
            done1.signal()
        }
        XCTAssertNotNil(h1)
        XCTAssertEqual(s1, .pendingAsync)
        XCTAssertEqual(done1.wait(timeout: .now() + 2.0), .success)
        XCTAssertTrue(completionOnDifferentThread)
        XCTAssertEqual(firstResult?.disposition, .completed)
        XCTAssertEqual(firstResult?.coreOutcome, .loaded)
        XCTAssertEqual(bridge.sf2SlotState(slotIndex: 0)?.desired, req1)
        XCTAssertEqual(bridge.sf2SlotState(slotIndex: 0)?.confirmed, req1)

        // Failed subsequent load must update desired but preserve confirmed.
        cabi.lock.lock()
        cabi.loadError = .budgetLimit
        cabi.lock.unlock()
        let done2 = DispatchSemaphore(value: 0)
        var secondResult: AudioCoreSf2AsyncResult?
        let req2 = AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/huge.sf2")
        let (_, s2) = bridge.submitSlotSf2Load(req2) { res in
            secondResult = res
            done2.signal()
        }
        XCTAssertEqual(s2, .pendingAsync)
        XCTAssertEqual(done2.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(secondResult?.disposition, .completed)
        XCTAssertEqual(secondResult?.coreOutcome, .failed(.budgetLimit))
        XCTAssertEqual(bridge.sf2SlotState(slotIndex: 0)?.desired, req2)
        XCTAssertEqual(bridge.sf2SlotState(slotIndex: 0)?.confirmed, req1)
        bridge.teardown()
    }

    func testQueuedCancellationAndSupersessionSkipCAbi() {
        let cabi = AsyncSf2FakeCABI()
        let loaderQueue = DispatchQueue(label: "test.m33a2.loader.queue")
        guard let bridge = CoreAudioCoreBridge(cabi: cabi, sf2LoaderQueue: loaderQueue) else {
            XCTFail("Expected bridge initialization")
            return
        }
        let barrierEntered = DispatchSemaphore(value: 0)
        let releaseBarrier = DispatchSemaphore(value: 0)
        defer { releaseBarrier.signal() }

        loaderQueue.async {
            barrierEntered.signal()
            releaseBarrier.wait()
        }
        XCTAssertEqual(barrierEntered.wait(timeout: .now() + 2.0), .success)

        // Queue L1 then cancel before execution.
        let c1Done = DispatchSemaphore(value: 0)
        var r1: AudioCoreSf2AsyncResult?
        let (h1, _) = bridge.submitSlotSf2Load(AudioCoreSf2LoadRequest(slotIndex: 1, utf8Path: "/tmp/cancel.sf2")) { res in
            r1 = res
            c1Done.signal()
        }
        XCTAssertEqual(h1?.cancel(), .cancelledBeforeExecution)
        XCTAssertEqual(h1?.cancel(), .alreadyFinished)
        XCTAssertEqual(c1Done.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(r1?.disposition, .cancelled)
        XCTAssertEqual(r1?.coreOutcome, .notExecuted)

        // Queue L2 then supersede with L3 on slot 2.
        let c2Done = DispatchSemaphore(value: 0)
        let c3Done = DispatchSemaphore(value: 0)
        var r2: AudioCoreSf2AsyncResult?
        var r3: AudioCoreSf2AsyncResult?
        let req2 = AudioCoreSf2LoadRequest(slotIndex: 2, utf8Path: "/tmp/old.sf2")
        let req3 = AudioCoreSf2LoadRequest(slotIndex: 2, utf8Path: "/tmp/new.sf2")
        _ = bridge.submitSlotSf2Load(req2) { res in
            r2 = res
            c2Done.signal()
        }
        _ = bridge.submitSlotSf2Load(req3) { res in
            r3 = res
            c3Done.signal()
        }
        XCTAssertEqual(c2Done.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(r2?.disposition, .superseded)
        XCTAssertEqual(r2?.coreOutcome, .notExecuted)

        // Release barrier; only req3 may enter C ABI.
        releaseBarrier.signal()
        XCTAssertEqual(c3Done.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(r3?.disposition, .completed)
        XCTAssertEqual(r3?.coreOutcome, .loaded)

        cabi.lock.lock()
        let executedPaths = cabi.loadRequests.map(\.utf8Path)
        cabi.lock.unlock()
        XCTAssertEqual(executedPaths, ["/tmp/new.sf2"])
        bridge.teardown()
    }

    func testInFlightCancelAndClearOrderingPreservesWorkerCount() {
        let cabi = AsyncSf2FakeCABI()
        let loaderQueue = DispatchQueue(label: "test.m33a2.loader.inflight")
        guard let bridge = CoreAudioCoreBridge(cabi: cabi, sf2LoaderQueue: loaderQueue) else {
            XCTFail("Expected bridge initialization")
            return
        }
        let load1Entered = DispatchSemaphore(value: 0)
        let releaseLoad1 = DispatchSemaphore(value: 0)
        defer { releaseLoad1.signal() }

        cabi.onLoadEntered = { req in
            if req.utf8Path == "/tmp/l1.sf2" {
                load1Entered.signal()
                releaseLoad1.wait()
            }
        }

        let r1Done = DispatchSemaphore(value: 0)
        let clearDone = DispatchSemaphore(value: 0)
        var r1: AudioCoreSf2AsyncResult?
        var clearRes: AudioCoreSf2AsyncResult?

        let (h1, _) = bridge.submitSlotSf2Load(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/l1.sf2")) { res in
            r1 = res
            r1Done.signal()
        }
        XCTAssertEqual(load1Entered.wait(timeout: .now() + 2.0), .success)

        // In-flight cancel returns .cancelRequestedInFlight and MUST NOT decrement worker count.
        XCTAssertEqual(h1?.cancel(), .cancelRequestedInFlight)
        XCTAssertEqual(bridge.activeLoaderWorkerCountForTest, 1)

        // Queue clear behind in-flight load.
        _ = bridge.submitSlotSf2Clear(slotIndex: 0) { res in
            clearRes = res
            clearDone.signal()
        }
        XCTAssertEqual(bridge.activeLoaderWorkerCountForTest, 2)

        releaseLoad1.signal()
        XCTAssertEqual(r1Done.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(clearDone.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(r1?.disposition, .cancelled)
        XCTAssertEqual(r1?.coreOutcome, .loaded)
        XCTAssertEqual(clearRes?.disposition, .completed)
        XCTAssertEqual(clearRes?.coreOutcome, .cleared)
        XCTAssertNil(bridge.sf2SlotState(slotIndex: 0)?.desired)
        XCTAssertNil(bridge.sf2SlotState(slotIndex: 0)?.confirmed)
        bridge.teardown()
    }

    func testGenerationOverflowRejectsWithoutWraparound() {
        let cabi = AsyncSf2FakeCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }
        bridge.setSlotGenerationForTest(slotIndex: 3, generation: UInt64.max)
        let done = DispatchSemaphore(value: 0)
        var captured: AudioCoreSf2AsyncResult?
        let (handle, status) = bridge.submitSlotSf2Load(AudioCoreSf2LoadRequest(slotIndex: 3, utf8Path: "/tmp/overflow.sf2")) { res in
            captured = res
            done.signal()
        }
        XCTAssertNil(handle)
        XCTAssertEqual(status, .rejectedGenerationExhausted)
        XCTAssertEqual(done.wait(timeout: .now() + 1.0), .success)
        XCTAssertEqual(captured?.coreOutcome, .failed(.invalidArg))
        XCTAssertEqual(bridge.sf2SlotState(slotIndex: 3)?.latestGeneration, UInt64.max)
        bridge.teardown()
    }

    func testTeardownWaitsForActiveCompletionAndRejectsAllPostTeardownOps() {
        let cabi = AsyncSf2FakeCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }
        let completionEntered = DispatchSemaphore(value: 0)
        let releaseCompletion = DispatchSemaphore(value: 0)
        let teardownEntered = DispatchSemaphore(value: 0)
        let destroyEntered = DispatchSemaphore(value: 0)
        let teardownDone = DispatchSemaphore(value: 0)
        defer { releaseCompletion.signal() }

        bridge.teardownObserverForTest = { ev in
            if ev == .enteredTearingDown { teardownEntered.signal() }
        }
        cabi.onDestroyEntered = { destroyEntered.signal() }

        _ = bridge.submitSlotSf2Load(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/a.sf2")) { _ in
            completionEntered.signal()
            releaseCompletion.wait()
        }
        XCTAssertEqual(completionEntered.wait(timeout: .now() + 2.0), .success)

        DispatchQueue.global(qos: .userInitiated).async {
            bridge.teardown()
            teardownDone.signal()
        }
        XCTAssertEqual(teardownEntered.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 0.1), .timedOut)

        // Verify all 7 previously-unprotected control ops & all 7 producer methods reject cleanly post-teardown.
        XCTAssertFalse(bridge.atomicsLockFree)
        XCTAssertFalse(bridge.prepare(format: AudioCoreFormat()))
        bridge.beginStop()
        XCTAssertEqual(bridge.activeCallbackCount(), 0)
        XCTAssertNil(bridge.popDispatchedMidi())
        bridge.resetMetrics()
        XCTAssertEqual(bridge.metrics(), AudioCoreMetrics())

        let patch = LivePatchState()
        XCTAssertEqual(bridge.submitPatchUpdate(patch, flags: .levels, isFadeFrame: false), .rejectedTornDown)
        XCTAssertEqual(bridge.setChannelMix(slotIndex: 0, mix: ChannelMix()), .rejectedTornDown)
        XCTAssertEqual(bridge.setBusMix(busIndex: 0, mix: BusMix()), .rejectedTornDown)
        XCTAssertEqual(bridge.setSoloSlots([]), .rejectedTornDown)
        XCTAssertEqual(bridge.setTranspose(globalTranspose: nil, slotTransposes: [:], busTransposes: [:]), .rejectedTornDown)
        bridge.sendBatch([.noteOn(channel: 0, note: 60, velocity: 100)])
        bridge.sendArpCommand(AudioCoreArpCommand(type: .panic))

        releaseCompletion.signal()
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(teardownDone.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(cabi.destroyCount, 1)
    }

    func testTeardownFromLoaderQueueProducerQueueAndCompletionDoesNotDeadlock() {
        // 1. Inside completion callback on loaderQueue.
        do {
            let cabi = AsyncSf2FakeCABI()
            let destroyed = DispatchSemaphore(value: 0)
            cabi.onDestroyEntered = { destroyed.signal() }
            guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
                XCTFail("Expected bridge initialization")
                return
            }
            let done = DispatchSemaphore(value: 0)
            _ = bridge.submitSlotSf2Load(AudioCoreSf2LoadRequest(slotIndex: 0, utf8Path: "/tmp/reenter.sf2")) { _ in
                bridge.teardown()
                done.signal()
            }
            XCTAssertEqual(done.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(destroyed.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(cabi.destroyCount, 1)
        }

        // 2. Directly on producerQueue.
        do {
            let cabi = AsyncSf2FakeCABI()
            let producerQueue = DispatchQueue(label: "test.m33a2.producer.reenter")
            let destroyed = DispatchSemaphore(value: 0)
            cabi.onDestroyEntered = { destroyed.signal() }
            guard let bridge = CoreAudioCoreBridge(cabi: cabi, producerQueue: producerQueue) else {
                XCTFail("Expected bridge initialization")
                return
            }
            let done = DispatchSemaphore(value: 0)
            producerQueue.async {
                bridge.teardown()
                done.signal()
            }
            XCTAssertEqual(done.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(destroyed.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(cabi.destroyCount, 1)
        }
    }

    func testBeginStopIsExactlyOnceAcrossPublicAndTeardownPaths() {
        // 1. Public beginStop() followed by teardown().
        do {
            let cabi = AsyncSf2FakeCABI()
            guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
                XCTFail("Expected bridge initialization")
                return
            }
            bridge.beginStop()
            bridge.teardown()
            XCTAssertEqual(cabi.beginStopCount, 1)
            XCTAssertEqual(cabi.destroyCount, 1)
        }

        // 2. Teardown without prior public beginStop().
        do {
            let cabi = AsyncSf2FakeCABI()
            guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
                XCTFail("Expected bridge initialization")
                return
            }
            bridge.teardown()
            XCTAssertEqual(cabi.beginStopCount, 1)
            XCTAssertEqual(cabi.destroyCount, 1)
        }

        // 3. Concurrent public beginStop() calls invoke C ABI exactly once.
        do {
            let cabi = AsyncSf2FakeCABI()
            let stopEntered = DispatchSemaphore(value: 0)
            let releaseStop = DispatchSemaphore(value: 0)
            defer { releaseStop.signal() }
            cabi.onBeginStopEntered = {
                stopEntered.signal()
                releaseStop.wait()
            }
            guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
                XCTFail("Expected bridge initialization")
                return
            }
            let done1 = DispatchSemaphore(value: 0)
            let done2 = DispatchSemaphore(value: 0)
            DispatchQueue.global(qos: .userInitiated).async {
                bridge.beginStop()
                done1.signal()
            }
            XCTAssertEqual(stopEntered.wait(timeout: .now() + 2.0), .success)
            DispatchQueue.global(qos: .userInitiated).async {
                bridge.beginStop()
                done2.signal()
            }
            XCTAssertEqual(done2.wait(timeout: .now() + 2.0), .success)
            releaseStop.signal()
            XCTAssertEqual(done1.wait(timeout: .now() + 2.0), .success)
            bridge.teardown()
            XCTAssertEqual(cabi.beginStopCount, 1)
            XCTAssertEqual(cabi.destroyCount, 1)
        }

        // 4. Teardown racing with blocked in-flight public beginStop() waits & stops exactly once.
        do {
            let cabi = AsyncSf2FakeCABI()
            let stopEntered = DispatchSemaphore(value: 0)
            let releaseStop = DispatchSemaphore(value: 0)
            let destroyEntered = DispatchSemaphore(value: 0)
            defer { releaseStop.signal() }
            cabi.onBeginStopEntered = {
                stopEntered.signal()
                releaseStop.wait()
            }
            cabi.onDestroyEntered = { destroyEntered.signal() }
            guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
                XCTFail("Expected bridge initialization")
                return
            }
            let stopDone = DispatchSemaphore(value: 0)
            let td1Done = DispatchSemaphore(value: 0)
            let td2Done = DispatchSemaphore(value: 0)
            DispatchQueue.global(qos: .userInitiated).async {
                bridge.beginStop()
                stopDone.signal()
            }
            XCTAssertEqual(stopEntered.wait(timeout: .now() + 2.0), .success)
            DispatchQueue.global(qos: .userInitiated).async {
                bridge.teardown()
                td1Done.signal()
            }
            DispatchQueue.global(qos: .userInitiated).async {
                bridge.teardown()
                td2Done.signal()
            }
            XCTAssertEqual(destroyEntered.wait(timeout: .now() + 0.1), .timedOut)
            releaseStop.signal()
            XCTAssertEqual(stopDone.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(destroyEntered.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(td1Done.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(td2Done.wait(timeout: .now() + 2.0), .success)
            XCTAssertEqual(cabi.beginStopCount, 1)
            XCTAssertEqual(cabi.destroyCount, 1)
        }
    }
}

final class CoreAudioCoreBridgeMaintenanceTests: XCTestCase {
    private final class MaintenanceFakeCABI: AudioCoreCABIProviding {
        private var nextAddress = 0xC000
        let lock = NSLock()
        var retiredRemaining = 0
        var collectCallCount = 0
        var collectSuccessCount = 0
        var evictCallCount = 0
        var evictReturnValue = 2
        var destroyCount = 0
        var renderCount = 0
        var collectExecutedOnMaintenanceQueue = false
        var onCollectQueueCheck: (() -> Bool)?
        var onCollectEntered: ((Int) -> Bool)?
        var onEvictEntered: ((Int) -> Int)?
        var onDestroyEntered: (() -> Void)?

        func create(format: AudioCoreFormat) -> AudioCoreOpaqueHandle? {
            lock.lock()
            defer { lock.unlock() }
            nextAddress += 16
            return OpaquePointer(bitPattern: nextAddress)
        }

        func destroy(_ handle: AudioCoreOpaqueHandle) {
            onDestroyEntered?()
            lock.lock()
            destroyCount += 1
            lock.unlock()
        }

        func atomicsLockFree(_ handle: AudioCoreOpaqueHandle) -> Bool { true }
        func prepare(_ handle: AudioCoreOpaqueHandle, format: AudioCoreFormat) -> Bool { true }
        func beginSession(_ handle: AudioCoreOpaqueHandle) -> UInt64 { 1 }
        func beginStop(_ handle: AudioCoreOpaqueHandle) {}
        func enterCallback(_ handle: AudioCoreOpaqueHandle, expectedGeneration: UInt64) -> Bool { true }
        func leaveCallback(_ handle: AudioCoreOpaqueHandle) {}
        func activeCallbacks(_ handle: AudioCoreOpaqueHandle) -> UInt32 { 0 }
        func enqueueMidi(_ handle: AudioCoreOpaqueHandle, event: AudioCoreMidiWireEvent) -> Bool { true }
        func enqueueArpCommand(_ handle: AudioCoreOpaqueHandle, command: AudioCoreArpCommand) -> Bool { true }
        func popDispatchedMidi(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMidiWireEvent? { nil }
        func render(_ handle: AudioCoreOpaqueHandle, buffer: AudioCoreRenderBuffer, renderDurationNs: UInt64, hostDiscontinuity: Bool) {
            lock.lock()
            renderCount += 1
            lock.unlock()
        }
        func resetMetrics(_ handle: AudioCoreOpaqueHandle) {}
        func getMetrics(_ handle: AudioCoreOpaqueHandle) -> AudioCoreMetrics { AudioCoreMetrics() }

        func collectRetired(_ handle: AudioCoreOpaqueHandle) -> Bool {
            lock.lock()
            collectCallCount += 1
            let callIndex = collectCallCount
            let hook = onCollectEntered
            let queueCheck = onCollectQueueCheck
            let result: Bool
            if hook == nil {
                if retiredRemaining > 0 {
                    retiredRemaining -= 1
                    collectSuccessCount += 1
                    result = true
                } else {
                    result = false
                }
            } else {
                result = false
            }
            lock.unlock()

            if let queueCheck {
                let executedOnMaintenanceQueue = queueCheck()
                lock.lock()
                collectExecutedOnMaintenanceQueue = executedOnMaintenanceQueue
                lock.unlock()
            }

            if let hook {
                let ok = hook(callIndex)
                if ok {
                    lock.lock()
                    collectSuccessCount += 1
                    lock.unlock()
                }
                return ok
            }
            return result
        }

        func evictUnusedSamples(_ handle: AudioCoreOpaqueHandle) -> Int {
            lock.lock()
            evictCallCount += 1
            let callIndex = evictCallCount
            let hook = onEvictEntered
            let defaultReturn = evictReturnValue
            lock.unlock()
            if let hook {
                return hook(callIndex)
            }
            return defaultReturn
        }
    }

    func testConfigValidationAndOverflowSafeDispatchInterval() {
        XCTAssertEqual(
            AudioCoreMaintenanceConfig(intervalSeconds: 0.1).dispatchInterval(),
            .nanoseconds(100_000_000)
        )
        XCTAssertEqual(
            AudioCoreMaintenanceConfig(intervalSeconds: 1.5).dispatchInterval(),
            .milliseconds(1_500)
        )
        XCTAssertEqual(
            AudioCoreMaintenanceConfig(intervalSeconds: 0.0000000001).dispatchInterval(),
            .nanoseconds(1)
        )
        XCTAssertEqual(
            AudioCoreMaintenanceConfig(intervalSeconds: 1_000_000_000).dispatchInterval(),
            .seconds(1_000_000_000)
        )

        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: 0).isValid)
        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: -0.1).isValid)
        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: .nan).isValid)
        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: .infinity).isValid)
        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: -.infinity).isValid)
        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: 0.1, maxCollectionsPerCycle: 0).isValid)
        XCTAssertFalse(AudioCoreMaintenanceConfig(intervalSeconds: 0.1, maxCollectionsPerCycle: -5).isValid)

        let tiny = AudioCoreMaintenanceConfig(intervalSeconds: .leastNonzeroMagnitude)
        XCTAssertTrue(tiny.isValid)
        let huge = AudioCoreMaintenanceConfig(intervalSeconds: .greatestFiniteMagnitude)
        XCTAssertTrue(huge.isValid)

        let cabi = MaintenanceFakeCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }
        defer { bridge.teardown() }
        XCTAssertEqual(bridge.startMaintenance(config: AudioCoreMaintenanceConfig(intervalSeconds: 0)), .rejectedInvalidConfig)
        XCTAssertEqual(bridge.startMaintenance(config: AudioCoreMaintenanceConfig(intervalSeconds: .nan)), .rejectedInvalidConfig)
        XCTAssertEqual(bridge.startMaintenance(config: tiny), .started)
        bridge.stopMaintenance()
        XCTAssertEqual(bridge.startMaintenance(config: huge), .started)
        bridge.stopMaintenance()
    }

    func testPeriodicMaintenanceCollectsAndEvictsOnMaintenanceQueue() {
        let cabi = MaintenanceFakeCABI()
        cabi.retiredRemaining = 2
        cabi.evictReturnValue = 3
        let collectedDone = DispatchSemaphore(value: 0)
        let evictDone = DispatchSemaphore(value: 0)

        cabi.onCollectEntered = { callIndex in
            if callIndex <= 2 {
                if callIndex == 2 {
                    collectedDone.signal()
                }
                return true
            }
            return false
        }
        cabi.onEvictEntered = { _ in
            evictDone.signal()
            return 3
        }

        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }
        defer { bridge.teardown() }

        cabi.onCollectQueueCheck = { [weak bridge] in
            bridge?.isOnMaintenanceQueueForTest ?? false
        }
        let config = AudioCoreMaintenanceConfig(intervalSeconds: 0.01, maxCollectionsPerCycle: 8, evictAfterCollection: true)
        XCTAssertEqual(bridge.startMaintenance(config: config), .started)
        XCTAssertEqual(collectedDone.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(evictDone.wait(timeout: .now() + 2.0), .success)
        bridge.stopMaintenance()

        cabi.lock.lock()
        let collected = cabi.collectSuccessCount
        let evicted = cabi.evictCallCount
        cabi.lock.unlock()
        XCTAssertGreaterThanOrEqual(collected, 2)
        XCTAssertGreaterThanOrEqual(evicted, 1)
        cabi.lock.lock()
        let executedOnMaintenanceQueue = cabi.collectExecutedOnMaintenanceQueue
        cabi.lock.unlock()
        XCTAssertTrue(executedOnMaintenanceQueue, "C ABI collection must execute on the dedicated maintenance queue")
    }

    func testPerCycleBoundAndConditionalEviction() {
        let cabi = MaintenanceFakeCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }
        defer { bridge.teardown() }

        // 1. Cap stops collection at maxCollectionsPerCycle even when more retired items exist.
        cabi.retiredRemaining = 10
        cabi.evictReturnValue = 4
        let capped = bridge.runMaintenanceCycleNow(maxCollections: 3, evictAfterCollection: true)
        XCTAssertEqual(capped, AudioCoreMaintenanceCycleResult(collectedCount: 3, evictedSampleCount: 4))
        XCTAssertEqual(cabi.evictCallCount, 1)
        XCTAssertEqual(cabi.retiredRemaining, 7)

        // 2. Eviction skipped when evictAfterCollection is false.
        let noEvict = bridge.runMaintenanceCycleNow(maxCollections: 2, evictAfterCollection: false)
        XCTAssertEqual(noEvict, AudioCoreMaintenanceCycleResult(collectedCount: 2, evictedSampleCount: 0))
        XCTAssertEqual(cabi.evictCallCount, 1)

        // 3. Eviction skipped when nothing was collected.
        cabi.retiredRemaining = 0
        let empty = bridge.runMaintenanceCycleNow(maxCollections: 4, evictAfterCollection: true)
        XCTAssertEqual(empty, AudioCoreMaintenanceCycleResult(collectedCount: 0, evictedSampleCount: 0))
        XCTAssertEqual(cabi.evictCallCount, 1)
    }

    func testRenderCallbackDoesNotTriggerMaintenance() {
        let cabi = MaintenanceFakeCABI()
        cabi.retiredRemaining = 5
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }
        defer { bridge.teardown() }

        var left = [Float](repeating: 0, count: 64)
        var right = [Float](repeating: 0, count: 64)
        let ok = left.withUnsafeMutableBufferPointer { lPtr in
            right.withUnsafeMutableBufferPointer { rPtr in
                bridge.renderCallback(
                    expectedGeneration: 1,
                    buffer: AudioCoreRenderBuffer(
                        left: lPtr.baseAddress!,
                        right: rPtr.baseAddress!,
                        frameCount: 64,
                        sampleRate: 48_000,
                        sampleTime: 0
                    )
                )
            }
        }
        XCTAssertTrue(ok)
        XCTAssertEqual(cabi.renderCount, 1)
        XCTAssertEqual(cabi.collectCallCount, 0)
        XCTAssertEqual(cabi.evictCallCount, 0)
    }

    func testWeakOwnerCapturePreventsRetainCycleOnDeinit() {
        let cabi = MaintenanceFakeCABI()
        let destroyed = DispatchSemaphore(value: 0)
        cabi.onDestroyEntered = { destroyed.signal() }

        weak var weakBridge: CoreAudioCoreBridge?
        do {
            let bridge = CoreAudioCoreBridge(cabi: cabi)
            XCTAssertNotNil(bridge)
            weakBridge = bridge
            let cfg = AudioCoreMaintenanceConfig(intervalSeconds: 0.02, maxCollectionsPerCycle: 4, evictAfterCollection: true)
            XCTAssertEqual(bridge?.startMaintenance(config: cfg), .started)
        }

        XCTAssertNil(weakBridge)
        XCTAssertEqual(destroyed.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(cabi.destroyCount, 1)
    }

    func testTeardownWaitsForPeriodicTimerCollectionAndEvictionCycle() {
        let cabi = MaintenanceFakeCABI()
        let collectEntered = DispatchSemaphore(value: 0)
        let releaseCollect = DispatchSemaphore(value: 0)
        let evictEntered = DispatchSemaphore(value: 0)
        let releaseEvict = DispatchSemaphore(value: 0)
        let destroyEntered = DispatchSemaphore(value: 0)
        defer {
            releaseCollect.signal()
            releaseEvict.signal()
        }

        cabi.onCollectEntered = { callIndex in
            if callIndex == 1 {
                collectEntered.signal()
                releaseCollect.wait()
                return true
            }
            return false
        }
        cabi.onEvictEntered = { _ in
            evictEntered.signal()
            releaseEvict.wait()
            return 2
        }
        cabi.onDestroyEntered = {
            destroyEntered.signal()
        }

        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }

        let teardownDone = DispatchSemaphore(value: 0)
        let config = AudioCoreMaintenanceConfig(
            intervalSeconds: 0.01,
            maxCollectionsPerCycle: 4,
            evictAfterCollection: true
        )
        XCTAssertEqual(bridge.startMaintenance(config: config), .started)
        XCTAssertEqual(collectEntered.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(bridge.activeMaintenanceWorkerCountForTest, 1)

        DispatchQueue.global(qos: .userInitiated).async {
            bridge.teardown()
            teardownDone.signal()
        }

        // Teardown must wait for the actual timer-driven worker, not merely a manual cycle.
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 0.08), .timedOut)
        XCTAssertEqual(
            bridge.runMaintenanceCycleNow(maxCollections: 4, evictAfterCollection: true),
            AudioCoreMaintenanceCycleResult(collectedCount: 0, evictedSampleCount: 0)
        )
        XCTAssertEqual(bridge.startMaintenance(), .rejectedTeardown)

        // The timer worker retains its lease through both collection and eviction.
        releaseCollect.signal()
        XCTAssertEqual(evictEntered.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 0.08), .timedOut)

        releaseEvict.signal()
        XCTAssertEqual(destroyEntered.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(teardownDone.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(bridge.activeMaintenanceWorkerCountForTest, 0)
        XCTAssertEqual(cabi.collectSuccessCount, 1)
        XCTAssertEqual(cabi.destroyCount, 1)
    }

    func testTeardownFromMaintenanceQueueDoesNotDeadlock() {
        let cabi = MaintenanceFakeCABI()
        let destroyed = DispatchSemaphore(value: 0)
        let queueBlockReturned = DispatchSemaphore(value: 0)
        cabi.onDestroyEntered = { destroyed.signal() }

        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }

        bridge.runOnMaintenanceQueueForTest {
            bridge.teardown()
            queueBlockReturned.signal()
        }

        XCTAssertEqual(queueBlockReturned.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(destroyed.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(cabi.destroyCount, 1)
    }

    func testEpochExhaustionAndStaleTimerEventRejection() {
        let cabi = MaintenanceFakeCABI()
        cabi.retiredRemaining = 4
        cabi.evictReturnValue = 1
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }

        let cfg = AudioCoreMaintenanceConfig(intervalSeconds: 10.0, maxCollectionsPerCycle: 2, evictAfterCollection: true)

        // Start epoch 1, then replace with epoch 2; epoch 1 event must be rejected.
        XCTAssertEqual(bridge.startMaintenance(config: cfg), .started)
        let epoch1 = bridge.maintenanceEpochForTest
        XCTAssertEqual(bridge.startMaintenance(config: cfg), .started)
        let epoch2 = bridge.maintenanceEpochForTest
        XCTAssertEqual(epoch2, epoch1 + 1)

        let staleReplaced = bridge.runScheduledMaintenanceEventForTest(expectedEpoch: epoch1, config: cfg)
        XCTAssertEqual(staleReplaced, AudioCoreMaintenanceCycleResult(collectedCount: 0, evictedSampleCount: 0))
        XCTAssertEqual(cabi.collectCallCount, 0)

        // Active epoch 2 executes normally.
        let valid = bridge.runScheduledMaintenanceEventForTest(expectedEpoch: epoch2, config: cfg)
        XCTAssertEqual(valid, AudioCoreMaintenanceCycleResult(collectedCount: 2, evictedSampleCount: 1))

        // After stopMaintenance(), even epoch 2 is rejected as stale.
        bridge.stopMaintenance()
        let staleStopped = bridge.runScheduledMaintenanceEventForTest(expectedEpoch: epoch2, config: cfg)
        XCTAssertEqual(staleStopped, AudioCoreMaintenanceCycleResult(collectedCount: 0, evictedSampleCount: 0))

        // Transition UInt64.max - 1 -> UInt64.max succeeds once, then next start rejects cleanly.
        bridge.setMaintenanceEpochForTest(UInt64.max - 1)
        XCTAssertEqual(bridge.startMaintenance(config: cfg), .started)
        XCTAssertEqual(bridge.maintenanceEpochForTest, UInt64.max)
        XCTAssertTrue(bridge.isMaintenanceEnabledForTest)

        XCTAssertEqual(bridge.startMaintenance(config: cfg), .rejectedEpochExhausted)
        XCTAssertEqual(bridge.maintenanceEpochForTest, UInt64.max)

        // stopMaintenance() and teardown() must both succeed at UInt64.max without overflowing.
        bridge.stopMaintenance()
        XCTAssertFalse(bridge.isMaintenanceEnabledForTest)
        XCTAssertEqual(bridge.maintenanceEpochForTest, UInt64.max)
        bridge.teardown()
        XCTAssertEqual(cabi.destroyCount, 1)
    }

    func testConcurrentStartStopAndTeardownRaces() {
        let cabi = MaintenanceFakeCABI()
        guard let bridge = CoreAudioCoreBridge(cabi: cabi) else {
            XCTFail("Expected bridge initialization")
            return
        }

        let group = DispatchGroup()
        let cfg = AudioCoreMaintenanceConfig(intervalSeconds: 0.005, maxCollectionsPerCycle: 2, evictAfterCollection: true)
        for i in 0..<8 {
            group.enter()
            DispatchQueue.global(qos: .userInitiated).async {
                if i % 3 == 0 {
                    _ = bridge.startMaintenance(config: cfg)
                } else if i % 3 == 1 {
                    bridge.stopMaintenance()
                } else {
                    _ = bridge.runMaintenanceCycleNow(maxCollections: 1, evictAfterCollection: true)
                }
                group.leave()
            }
        }
        group.enter()
        DispatchQueue.global(qos: .userInitiated).async {
            bridge.teardown()
            group.leave()
        }
        XCTAssertEqual(group.wait(timeout: .now() + 3.0), .success)
        bridge.teardown()
        XCTAssertEqual(cabi.destroyCount, 1)
    }
}
