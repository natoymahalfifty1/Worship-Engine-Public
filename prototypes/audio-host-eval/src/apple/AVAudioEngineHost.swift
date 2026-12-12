import AVFoundation
import Foundation

public protocol AVAudioEngineBackend: AnyObject {
    var isRunning: Bool { get }
    var negotiatedSampleRate: Double { get }
    var negotiatedIOBufferDuration: TimeInterval { get }
    var activeRouteDescription: String { get }

    func configureSession(_ config: AudioHostConfig) throws
    func inputFormat() -> AVAudioFormat
    func installInputTap(bufferSize: AVAudioFrameCount, format: AVAudioFormat, block: @escaping AVAudioNodeTapBlock) throws
    func removeInputTap()
    func attach(_ node: AVAudioNode) throws
    func detach(_ node: AVAudioNode)
    func connectToMainMixer(_ node: AVAudioNode, format: AVAudioFormat) throws
    func prepare() throws
    func start() throws
    func stop()
    func reset()
}

public final class LiveAVAudioEngineBackend: AVAudioEngineBackend {
    private let engine = AVAudioEngine()

    public init() {}

    public var isRunning: Bool { engine.isRunning }
    public var negotiatedSampleRate: Double { AVAudioSession.sharedInstance().sampleRate }
    public var negotiatedIOBufferDuration: TimeInterval { AVAudioSession.sharedInstance().ioBufferDuration }
    public var activeRouteDescription: String {
        AVAudioSession.sharedInstance().currentRoute.outputs.map { "\($0.portType.rawValue):\($0.portName)" }.joined(separator: ",")
    }

    public func configureSession(_ config: AudioHostConfig) throws {
        let session = AVAudioSession.sharedInstance()
        let category: AVAudioSession.Category = (config.sessionMode == .playAndRecord) ? .playAndRecord : .playback
        let options: AVAudioSession.CategoryOptions = (config.sessionMode == .playAndRecord)
            ? [.defaultToSpeaker, .allowBluetoothA2DP, .mixWithOthers]
            : [.mixWithOthers]
        try session.setCategory(category, mode: .default, options: options)
        try session.setPreferredSampleRate(config.preferredSampleRate)
        if let frames = config.preferredBufferFrames, config.preferredSampleRate > 0 {
            try session.setPreferredIOBufferDuration(Double(frames) / config.preferredSampleRate)
        }
        try session.setActive(true)
    }

    public func inputFormat() -> AVAudioFormat {
        engine.inputNode.inputFormat(forBus: 0)
    }

    public func installInputTap(bufferSize: AVAudioFrameCount, format: AVAudioFormat, block: @escaping AVAudioNodeTapBlock) throws {
        engine.inputNode.installTap(onBus: 0, bufferSize: bufferSize, format: format, block: block)
    }

    public func removeInputTap() {
        engine.inputNode.removeTap(onBus: 0)
    }

    public func attach(_ node: AVAudioNode) throws {
        engine.attach(node)
    }

    public func detach(_ node: AVAudioNode) {
        engine.detach(node)
    }

    public func connectToMainMixer(_ node: AVAudioNode, format: AVAudioFormat) throws {
        engine.connect(node, to: engine.mainMixerNode, format: format)
    }

    public func prepare() throws {
        engine.prepare()
    }

    public func start() throws {
        try engine.start()
    }

    public func stop() {
        engine.stop()
    }

    public func reset() {
        engine.reset()
    }
}

private final class ProtoBridgeBox {
    let ptr: OpaquePointer

    init?() {
        guard let p = wk_proto_create() else { return nil }
        self.ptr = p
    }

    deinit {
        wk_proto_destroy(ptr)
    }
}

private final class AVAudioEngineScratch {
    let maxFrames: UInt32
    let inLeft: UnsafeMutablePointer<Float>
    let inRight: UnsafeMutablePointer<Float>

    init(maxFrames: UInt32 = 4096) {
        self.maxFrames = maxFrames
        self.inLeft = UnsafeMutablePointer<Float>.allocate(capacity: Int(maxFrames))
        self.inRight = UnsafeMutablePointer<Float>.allocate(capacity: Int(maxFrames))
    }

    deinit {
        inLeft.deallocate()
        inRight.deallocate()
    }
}

public final class AVAudioEngineHost: AudioHostControlling {
    public let hostKind: AudioHostKind = .avAudioEngine
    public private(set) var isRunning: Bool = false
    public var onLifecycleEvent: ((AudioHostLifecycleEvent) -> Void)?

    private var config = AudioHostConfig()
    private let bridgeBox: ProtoBridgeBox?
    private let backend: AVAudioEngineBackend
    private var sourceNode: AVAudioNode?
    private var scratch: AVAudioEngineScratch?
    private var hasInputTap: Bool = false
    private var negotiatedInputChannels: UInt32 = 0
    private var negotiatedInputSampleRate: Double = 0.0
    private var observers: [NSObjectProtocol] = []

    public init(backend: AVAudioEngineBackend = LiveAVAudioEngineBackend()) {
        self.backend = backend
        self.bridgeBox = ProtoBridgeBox()
        registerNotifications()
    }

    deinit {
        stop()
        unregisterNotifications()
    }

    public func configure(_ config: AudioHostConfig) throws {
        let wasRunning = isRunning
        if wasRunning {
            stop()
        }
        self.config = config
        try backend.configureSession(config)
        if let bridge = bridgeBox?.ptr {
            wk_proto_reset(bridge, backend.negotiatedSampleRate)
            wk_proto_set_tone_frequency(bridge, config.testToneFrequencyHz)
            wk_proto_set_tone_gain(bridge, config.testToneGain)
            wk_proto_set_input_monitor(bridge, config.enableInputMonitor)
        }
        if wasRunning {
            try start()
        }
    }

    public func start() throws {
        guard !isRunning else { return }
        guard let bridgeBox = bridgeBox else {
            throw NSError(domain: "AVAudioEngineHost", code: -1, userInfo: [NSLocalizedDescriptionKey: "Missing bridge"])
        }
        guard wk_proto_atomics_lock_free(bridgeBox.ptr) else {
            throw NSError(domain: "AVAudioEngineHost", code: -5, userInfo: [NSLocalizedDescriptionKey: "Target hardware lacks lock-free RT atomics"])
        }

        do {
            try backend.configureSession(config)
            let negotiatedRate = backend.negotiatedSampleRate
            let sessionGen = wk_proto_begin_session(bridgeBox.ptr, negotiatedRate)
            wk_proto_set_tone_frequency(bridgeBox.ptr, config.testToneFrequencyHz)
            wk_proto_set_tone_gain(bridgeBox.ptr, config.testToneGain)
            wk_proto_set_input_monitor(bridgeBox.ptr, config.enableInputMonitor)

            guard let outFormat = AVAudioFormat(standardFormatWithSampleRate: negotiatedRate, channels: 2) else {
                throw NSError(domain: "AVAudioEngineHost", code: -2, userInfo: [NSLocalizedDescriptionKey: "Failed to create output AVAudioFormat"])
            }

            let inputWanted = (config.sessionMode == .playAndRecord)
            var actualInputChannels: UInt32 = 0
            var actualInputRate: Double = 0.0

            if inputWanted {
                let hwInputFormat = backend.inputFormat()
                guard hwInputFormat.channelCount >= 1 && hwInputFormat.sampleRate > 0 else {
                    throw NSError(domain: "AVAudioEngineHost", code: -3, userInfo: [NSLocalizedDescriptionKey: "Invalid AVAudioEngine input format"])
                }
                actualInputChannels = min(2, hwInputFormat.channelCount)
                actualInputRate = hwInputFormat.sampleRate
                guard let tapFormat = AVAudioFormat(
                    commonFormat: .pcmFormatFloat32,
                    sampleRate: actualInputRate,
                    channels: actualInputChannels,
                    interleaved: false
                ) else {
                    throw NSError(domain: "AVAudioEngineHost", code: -4, userInfo: [NSLocalizedDescriptionKey: "Failed to create Float32 tap format"])
                }

                let tapFrames: AVAudioFrameCount = AVAudioFrameCount(config.preferredBufferFrames ?? 256)
                try backend.installInputTap(bufferSize: tapFrames, format: tapFormat) { buffer, _ in
                    guard wk_proto_enter_session_callback(bridgeBox.ptr, sessionGen) else { return }
                    defer { wk_proto_leave_callback(bridgeBox.ptr) }
                    guard let channelData = buffer.floatChannelData else { return }
                    let ch0 = channelData[0]
                    let ch1 = (buffer.format.channelCount >= 2) ? channelData[1] : nil
                    wk_proto_input_ring_push(bridgeBox.ptr, ch0, ch1, buffer.frameLength)
                }
                hasInputTap = true
            }

            let localScratch = AVAudioEngineScratch(maxFrames: 4096)
            self.scratch = localScratch

            let capturedInputRate = actualInputRate
            let capturedOutputRate = negotiatedRate

            let node = AVAudioSourceNode(format: outFormat) { _, _, frameCount, audioBufferList -> OSStatus in
                let callbackStartNs = wk_proto_mach_now_ns()
                guard wk_proto_enter_session_callback(bridgeBox.ptr, sessionGen) else {
                    return noErr
                }
                defer { wk_proto_leave_callback(bridgeBox.ptr) }

                var discontinuity = false
                var inLeft: UnsafePointer<Float>? = nil
                var inRight: UnsafePointer<Float>? = nil

                if inputWanted {
                    if frameCount <= localScratch.maxFrames {
                        let popped = wk_proto_input_ring_pop(
                            bridgeBox.ptr,
                            localScratch.inLeft,
                            localScratch.inRight,
                            frameCount,
                            capturedInputRate,
                            capturedOutputRate
                        )
                        if popped < frameCount {
                            discontinuity = true
                        }
                        inLeft = UnsafePointer<Float>(localScratch.inLeft)
                        inRight = UnsafePointer<Float>(localScratch.inRight)
                    } else {
                        discontinuity = true
                    }
                }

                let outList = UnsafeMutableAudioBufferListPointer(audioBufferList)
                let outL = outList.count > 0 ? outList[0].mData?.assumingMemoryBound(to: Float.self) : nil
                let outR = outList.count > 1 ? outList[1].mData?.assumingMemoryBound(to: Float.self) : outL

                let renderStartNs = wk_proto_mach_now_ns()
                wk_proto_render(
                    bridgeBox.ptr,
                    frameCount,
                    capturedOutputRate,
                    outL,
                    outR,
                    inLeft,
                    inRight
                )
                let renderEndNs = wk_proto_mach_now_ns()

                let callbackEndNs = wk_proto_mach_now_ns()
                wk_proto_record_timing(
                    bridgeBox.ptr,
                    frameCount,
                    capturedOutputRate,
                    callbackEndNs &- callbackStartNs,
                    renderEndNs &- renderStartNs,
                    discontinuity
                )
                return noErr
            }

            // Track sourceNode BEFORE attach/connect/prepare/start so any failure cleans it up.
            self.sourceNode = node
            try backend.attach(node)
            try backend.connectToMainMixer(node, format: outFormat)
            try backend.prepare()
            try backend.start()

            self.negotiatedInputChannels = actualInputChannels
            self.negotiatedInputSampleRate = actualInputRate
            self.isRunning = true
        } catch {
            stop()
            throw error
        }
    }

    public func stop() {
        // Advance generation gate first so stale tap/source closures exit immediately.
        if let bridge = bridgeBox?.ptr {
            wk_proto_begin_stop(bridge)
        }
        if hasInputTap {
            backend.removeInputTap()
            hasInputTap = false
        }
        if backend.isRunning {
            backend.stop()
        }
        if let node = sourceNode {
            backend.detach(node)
            sourceNode = nil
        }
        backend.reset()
        waitForBridgeQuiescence()
        scratch = nil
        negotiatedInputChannels = 0
        negotiatedInputSampleRate = 0.0
        isRunning = false
    }

    public func resetMetrics() {
        if let bridge = bridgeBox?.ptr {
            wk_proto_reset_metrics(bridge)
        }
    }

    public func currentMetrics() -> AudioHostMetrics {
        let rate = backend.negotiatedSampleRate
        let duration = backend.negotiatedIOBufferDuration
        let frames = UInt32((rate * duration).rounded())
        let m = bridgeBox.map { wk_proto_get_metrics($0.ptr) } ?? WKProtoMetrics()
        let activeFrames = m.lastBufferFrames > 0 ? m.lastBufferFrames : frames
        let budgetNs = (m.lastDeadlineBudgetNs > 0)
            ? m.lastDeadlineBudgetNs
            : ((activeFrames > 0 && rate > 0) ? (Double(activeFrames) / rate) * 1e9 : duration * 1e9)
        return AudioHostMetrics(
            hostKind: hostKind,
            negotiatedSampleRate: m.sampleRate > 0 ? m.sampleRate : rate,
            negotiatedIOBufferDurationSec: duration,
            negotiatedBufferFrames: activeFrames,
            negotiatedInputChannels: negotiatedInputChannels,
            negotiatedInputSampleRate: negotiatedInputSampleRate,
            callbackCount: m.callbackCount,
            lastHostCallbackNs: m.lastHostCallbackNs,
            maxHostCallbackNs: m.maxHostCallbackNs,
            lastRenderNs: m.lastRenderNs,
            deadlineBudgetNs: budgetNs,
            minDeadlineMarginNs: m.hasMarginSample ? m.minDeadlineMarginNs : nil,
            overDeadlineCount: m.overDeadlineCount,
            hostDiscontinuityCount: m.hostDiscontinuityCount,
            inputRingOverrunCount: m.inputRingOverrunCount,
            inputRingUnderrunCount: m.inputRingUnderrunCount,
            lastInputPeak: m.lastInputPeak,
            activeRouteDescription: backend.activeRouteDescription,
            isRunning: isRunning
        )
    }

    private func waitForBridgeQuiescence() {
        guard let bridge = bridgeBox?.ptr else { return }
        while wk_proto_active_callbacks(bridge) > 0 {
            Thread.sleep(forTimeInterval: 0.0005)
        }
    }

    private func registerNotifications() {
        let nc = NotificationCenter.default
        observers.append(nc.addObserver(forName: AVAudioSession.routeChangeNotification, object: nil, queue: .main) { [weak self] note in
            let reason = (note.userInfo?[AVAudioSessionRouteChangeReasonKey] as? UInt) ?? 0
            let desc = AVAudioSession.sharedInstance().currentRoute.outputs.map { $0.portName }.joined(separator: ",")
            self?.onLifecycleEvent?(.routeChanged(reason: reason, description: desc))
        })
        observers.append(nc.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
            guard let typeVal = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  let type = AVAudioSession.InterruptionType(rawValue: typeVal) else { return }
            switch type {
            case .began:
                self?.onLifecycleEvent?(.interruptionBegan)
            case .ended:
                let optVal = (note.userInfo?[AVAudioSessionInterruptionOptionKey] as? UInt) ?? 0
                let shouldResume = AVAudioSession.InterruptionOptions(rawValue: optVal).contains(.shouldResume)
                self?.onLifecycleEvent?(.interruptionEnded(shouldResume: shouldResume))
            @unknown default:
                break
            }
        })
        observers.append(nc.addObserver(forName: AVAudioSession.mediaServicesWereResetNotification, object: nil, queue: .main) { [weak self] _ in
            self?.stop()
            self?.onLifecycleEvent?(.mediaServicesReset)
        })
    }

    private func unregisterNotifications() {
        let nc = NotificationCenter.default
        for obs in observers {
            nc.removeObserver(obs)
        }
        observers.removeAll()
    }
}
