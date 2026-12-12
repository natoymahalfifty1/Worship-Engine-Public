import AudioToolbox
import AVFoundation
import XCTest

// NOT EXECUTED on Windows: requires macOS + Xcode + Apple SDKs.
private enum MockFailureStage: Error {
    case configureSession
    case installTap
    case attach
    case connect
    case prepare
    case start
    case setRenderCallback
    case initializeAudioUnit
    case startAudioUnit
}

private final class MockAVAudioEngineBackend: AVAudioEngineBackend {
    var failAt: MockFailureStage?
    var isRunning: Bool = false
    var negotiatedSampleRate: Double = 48000.0
    var negotiatedIOBufferDuration: TimeInterval = 256.0 / 48000.0
    var activeRouteDescription: String = "MockSpeaker"

    var tapInstalled = false
    var attachedNodes: [AVAudioNode] = []
    var removeTapCount = 0
    var detachCount = 0
    var resetCount = 0

    func configureSession(_ config: AudioHostConfig) throws {
        if failAt == .configureSession { throw MockFailureStage.configureSession }
        negotiatedSampleRate = config.preferredSampleRate
    }

    func inputFormat() -> AVAudioFormat {
        AVAudioFormat(standardFormatWithSampleRate: negotiatedSampleRate, channels: 1)!
    }

    func installInputTap(bufferSize: AVAudioFrameCount, format: AVAudioFormat, block: @escaping AVAudioNodeTapBlock) throws {
        if failAt == .installTap { throw MockFailureStage.installTap }
        tapInstalled = true
    }

    func removeInputTap() {
        tapInstalled = false
        removeTapCount += 1
    }

    func attach(_ node: AVAudioNode) throws {
        attachedNodes.append(node)
        if failAt == .attach { throw MockFailureStage.attach }
    }

    func detach(_ node: AVAudioNode) {
        attachedNodes.removeAll { $0 === node }
        detachCount += 1
    }

    func connectToMainMixer(_ node: AVAudioNode, format: AVAudioFormat) throws {
        if failAt == .connect { throw MockFailureStage.connect }
    }

    func prepare() throws {
        if failAt == .prepare { throw MockFailureStage.prepare }
    }

    func start() throws {
        if failAt == .start { throw MockFailureStage.start }
        isRunning = true
    }

    func stop() {
        isRunning = false
    }

    func reset() {
        resetCount += 1
    }
}

private final class MockRemoteIOBackend: RemoteIOAudioUnitBackend {
    var failAt: MockFailureStage?
    var negotiatedSampleRate: Double = 48000.0
    var negotiatedIOBufferDuration: TimeInterval = 256.0 / 48000.0
    var sessionInputChannels: Int = 1
    var activeRouteDescription: String = "MockRemoteIO"

    private let eventLock = NSLock()
    private var recordedEvents: [String] = []
    var events: [String] {
        eventLock.lock()
        defer { eventLock.unlock() }
        return recordedEvents
    }

    var capturedProc: AURenderCallback?
    var capturedRefCon: UnsafeMutableRawPointer?
    let sentinelAudioUnit: AudioUnit = AudioUnit(bitPattern: 0x1001)!

    func resetEvents() {
        eventLock.lock()
        recordedEvents.removeAll()
        eventLock.unlock()
    }

    private func appendEvent(_ name: String) {
        eventLock.lock()
        recordedEvents.append(name)
        eventLock.unlock()
    }

    func configureSession(_ config: AudioHostConfig) throws {
        if failAt == .configureSession { throw MockFailureStage.configureSession }
        negotiatedSampleRate = config.preferredSampleRate
    }

    func createAudioUnit() throws -> AudioUnit {
        appendEvent("create")
        return sentinelAudioUnit
    }

    func setEnableIO(_ au: AudioUnit, scope: AudioUnitScope, bus: AudioUnitElement, enabled: Bool) throws {}
    func setStreamFormat(_ au: AudioUnit, scope: AudioUnitScope, bus: AudioUnitElement, asbd: AudioStreamBasicDescription) throws {}
    func getHardwareInputFormat(_ au: AudioUnit) -> AudioStreamBasicDescription? { nil }
    func setMaxFramesPerSlice(_ au: AudioUnit, maxFrames: UInt32) throws {}

    func setRenderCallback(_ au: AudioUnit, proc: @escaping AURenderCallback, refCon: UnsafeMutableRawPointer) throws {
        if failAt == .setRenderCallback { throw MockFailureStage.setRenderCallback }
        capturedProc = proc
        capturedRefCon = refCon
        appendEvent("setCallback")
    }

    func clearRenderCallback(_ au: AudioUnit) { appendEvent("clearCallback") }

    func initializeAudioUnit(_ au: AudioUnit) throws {
        if failAt == .initializeAudioUnit { throw MockFailureStage.initializeAudioUnit }
        appendEvent("initialize")
    }

    func startAudioUnit(_ au: AudioUnit) throws {
        if failAt == .startAudioUnit { throw MockFailureStage.startAudioUnit }
        appendEvent("start")
    }

    func stopAudioUnit(_ au: AudioUnit) { appendEvent("stop") }
    func uninitializeAudioUnit(_ au: AudioUnit) { appendEvent("uninitialize") }
    func disposeAudioUnit(_ au: AudioUnit) { appendEvent("dispose") }
}

final class AudioHostLifecycleTests: XCTestCase {
    // 1. Active callback inside generation gate deterministically blocks stop() teardown.
    func testRemoteIOActiveCallbackBlocksTeardownUntilReleased() throws {
        let mock = MockRemoteIOBackend()
        let host = RemoteIOAudioHost(backend: mock)
        try host.start()
        guard let bridge = host.bridgeForTesting, let gen = host.activeSessionGenerationForTesting else {
            return XCTFail("Missing RemoteIO test bridge or generation")
        }

        let enteredSem = DispatchSemaphore(value: 0)
        let stopWaitingSem = DispatchSemaphore(value: 0)
        let releaseSem = DispatchSemaphore(value: 0)
        let stopFinishedSem = DispatchSemaphore(value: 0)

        host.onStopEnteredWaitingForQuiescenceForTesting = {
            stopWaitingSem.signal()
        }

        DispatchQueue.global(qos: .userInteractive).async {
            let entered = wk_proto_enter_session_callback(bridge, gen)
            XCTAssertTrue(entered)
            enteredSem.signal()
            releaseSem.wait()
            wk_proto_leave_callback(bridge)
        }

        enteredSem.wait()
        DispatchQueue.global(qos: .default).async {
            host.stop()
            stopFinishedSem.signal()
        }

        // Deterministically confirm stop() has entered, invalidated generation, and is waiting for quiescence.
        XCTAssertEqual(stopWaitingSem.wait(timeout: .now() + 2.0), .success)
        XCTAssertFalse(wk_proto_enter_session_callback(bridge, gen))
        XCTAssertEqual(wk_proto_active_callbacks(bridge), 1)
        XCTAssertEqual(mock.events, ["create", "setCallback", "initialize", "start"])

        // Release callback and verify teardown proceeds in exact required order.
        releaseSem.signal()
        XCTAssertEqual(stopFinishedSem.wait(timeout: .now() + 2.0), .success)
        XCTAssertEqual(wk_proto_active_callbacks(bridge), 0)
        XCTAssertEqual(mock.events, ["create", "setCallback", "initialize", "start", "stop", "clearCallback", "uninitialize", "dispose"])
    }

    // 2. Late callback after invalidation is rejected without calling AudioUnitRender or DSP.
    func testRemoteIOLateCallbackAfterInvalidationIsRejected() throws {
        let mock = MockRemoteIOBackend()
        let host = RemoteIOAudioHost(backend: mock)
        try host.start()
        guard let proc = mock.capturedProc, let ref = mock.capturedRefCon else {
            return XCTFail("Missing captured RemoteIO callback")
        }

        host.stop()
        var flags = AudioUnitRenderActionFlags()
        var ts = AudioTimeStamp()
        let status = proc(ref, &flags, &ts, 0, 256, nil)
        XCTAssertEqual(status, noErr)
        XCTAssertEqual(host.currentMetrics().callbackCount, 0)
    }

    // 3. Failed-start teardown ordering at setRenderCallback, initializeAudioUnit, and startAudioUnit + recovery.
    func testRemoteIOFailedStartTeardownOrderingAndRecovery() throws {
        let cases: [(MockFailureStage, [String])] = [
            (.setRenderCallback, ["create", "stop", "clearCallback", "dispose"]),
            (.initializeAudioUnit, ["create", "setCallback", "stop", "clearCallback", "dispose"]),
            (.startAudioUnit, ["create", "setCallback", "initialize", "stop", "clearCallback", "uninitialize", "dispose"])
        ]
        for (stage, expectedEvents) in cases {
            let mock = MockRemoteIOBackend()
            mock.failAt = stage
            let host = RemoteIOAudioHost(backend: mock)
            XCTAssertThrowsError(try host.start())
            XCTAssertFalse(host.isRunning)
            XCTAssertEqual(mock.events, expectedEvents)

            mock.failAt = nil
            mock.resetEvents()
            try host.start()
            XCTAssertTrue(host.isRunning)
            host.stop()
            XCTAssertEqual(mock.events, ["create", "setCallback", "initialize", "start", "stop", "clearCallback", "uninitialize", "dispose"])
        }
    }

    // 4. Old generation callback remains rejected after restart.
    func testRemoteIOOldGenerationRejectedAfterRestart() throws {
        let mock = MockRemoteIOBackend()
        let host = RemoteIOAudioHost(backend: mock)
        try host.start()
        guard let oldProc = mock.capturedProc, let oldRef = mock.capturedRefCon else {
            return XCTFail("Missing first-session callback")
        }
        host.stop()

        try host.start()
        var flags = AudioUnitRenderActionFlags()
        var ts = AudioTimeStamp()
        let status = oldProc(oldRef, &flags, &ts, 0, 256, nil)
        XCTAssertEqual(status, noErr)
        XCTAssertEqual(host.currentMetrics().callbackCount, 0)
        host.stop()
    }

    // 5. Repeated configure/start/stop lifecycle on RemoteIO & AVAudioEngine.
    func testRepeatedRemoteIOLifecycleCycles() throws {
        let mock = MockRemoteIOBackend()
        let host = RemoteIOAudioHost(backend: mock)
        for i in 0..<10 {
            mock.resetEvents()
            let mode: AudioSessionModeConfig = (i % 2 == 0) ? .playbackOnly : .playAndRecord
            try host.configure(AudioHostConfig(sessionMode: mode))
            try host.start()
            XCTAssertTrue(host.isRunning)
            host.resetMetrics()
            host.stop()
            XCTAssertFalse(host.isRunning)
            XCTAssertEqual(mock.events, ["create", "setCallback", "initialize", "start", "stop", "clearCallback", "uninitialize", "dispose"])
        }
    }

    func testAVAudioEngineFailureAtEveryStageCleansUpAndRetries() throws {
        let stages: [MockFailureStage] = [.configureSession, .installTap, .attach, .connect, .prepare, .start]
        for stage in stages {
            let mock = MockAVAudioEngineBackend()
            mock.failAt = stage
            let host = AVAudioEngineHost(backend: mock)
            try host.configure(AudioHostConfig(sessionMode: .playAndRecord))

            XCTAssertThrowsError(try host.start())
            XCTAssertFalse(host.isRunning)
            XCTAssertFalse(mock.tapInstalled)
            XCTAssertTrue(mock.attachedNodes.isEmpty)

            mock.failAt = nil
            try host.start()
            XCTAssertTrue(host.isRunning)
            XCTAssertTrue(mock.tapInstalled)
            XCTAssertEqual(mock.attachedNodes.count, 1)

            host.stop()
            XCTAssertFalse(host.isRunning)
            XCTAssertFalse(mock.tapInstalled)
            XCTAssertTrue(mock.attachedNodes.isEmpty)
        }
    }
}
