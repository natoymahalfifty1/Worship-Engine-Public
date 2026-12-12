import AudioToolbox
import AVFoundation
import Foundation

public protocol RemoteIOAudioUnitBackend: AnyObject {
    var negotiatedSampleRate: Double { get }
    var negotiatedIOBufferDuration: TimeInterval { get }
    var sessionInputChannels: Int { get }
    var activeRouteDescription: String { get }

    func configureSession(_ config: AudioHostConfig) throws
    func createAudioUnit() throws -> AudioUnit
    func setEnableIO(_ au: AudioUnit, scope: AudioUnitScope, bus: AudioUnitElement, enabled: Bool) throws
    func setStreamFormat(_ au: AudioUnit, scope: AudioUnitScope, bus: AudioUnitElement, asbd: AudioStreamBasicDescription) throws
    func getHardwareInputFormat(_ au: AudioUnit) -> AudioStreamBasicDescription?
    func setMaxFramesPerSlice(_ au: AudioUnit, maxFrames: UInt32) throws
    func setRenderCallback(_ au: AudioUnit, proc: @escaping AURenderCallback, refCon: UnsafeMutableRawPointer) throws
    func clearRenderCallback(_ au: AudioUnit)
    func initializeAudioUnit(_ au: AudioUnit) throws
    func startAudioUnit(_ au: AudioUnit) throws
    func stopAudioUnit(_ au: AudioUnit)
    func uninitializeAudioUnit(_ au: AudioUnit)
    func disposeAudioUnit(_ au: AudioUnit)
}

public final class LiveRemoteIOAudioUnitBackend: RemoteIOAudioUnitBackend {
    public init() {}

    public var negotiatedSampleRate: Double { AVAudioSession.sharedInstance().sampleRate }
    public var negotiatedIOBufferDuration: TimeInterval { AVAudioSession.sharedInstance().ioBufferDuration }
    public var sessionInputChannels: Int { AVAudioSession.sharedInstance().inputNumberOfChannels }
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

    public func createAudioUnit() throws -> AudioUnit {
        var desc = AudioComponentDescription(
            componentType: kAudioUnitType_Output,
            componentSubType: kAudioUnitSubType_RemoteIO,
            componentManufacturer: kAudioUnitManufacturer_Apple,
            componentFlags: 0,
            componentFlagsMask: 0
        )
        guard let component = AudioComponentFindNext(nil, &desc) else {
            throw NSError(domain: "RemoteIOAudioHost", code: -1, userInfo: [NSLocalizedDescriptionKey: "RemoteIO component not found"])
        }
        var auOpt: AudioUnit?
        let status = AudioComponentInstanceNew(component, &auOpt)
        guard status == noErr, let au = auOpt else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "AudioComponentInstanceNew failed with OSStatus \(status)"])
        }
        return au
    }

    public func setEnableIO(_ au: AudioUnit, scope: AudioUnitScope, bus: AudioUnitElement, enabled: Bool) throws {
        var flag: UInt32 = enabled ? 1 : 0
        let status = AudioUnitSetProperty(au, kAudioOutputUnitProperty_EnableIO, scope, bus, &flag, UInt32(MemoryLayout<UInt32>.size))
        guard status == noErr else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "EnableIO failed with OSStatus \(status)"])
        }
    }

    public func setStreamFormat(_ au: AudioUnit, scope: AudioUnitScope, bus: AudioUnitElement, asbd: AudioStreamBasicDescription) throws {
        var copy = asbd
        let status = AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, scope, bus, &copy, UInt32(MemoryLayout<AudioStreamBasicDescription>.size))
        guard status == noErr else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "SetStreamFormat failed with OSStatus \(status)"])
        }
    }

    public func getHardwareInputFormat(_ au: AudioUnit) -> AudioStreamBasicDescription? {
        var hwAsbd = AudioStreamBasicDescription()
        var size = UInt32(MemoryLayout<AudioStreamBasicDescription>.size)
        let status = AudioUnitGetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 1, &hwAsbd, &size)
        return (status == noErr) ? hwAsbd : nil
    }

    public func setMaxFramesPerSlice(_ au: AudioUnit, maxFrames: UInt32) throws {
        var val = maxFrames
        let status = AudioUnitSetProperty(au, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &val, UInt32(MemoryLayout<UInt32>.size))
        guard status == noErr else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "SetMaximumFramesPerSlice failed with OSStatus \(status)"])
        }
    }

    public func setRenderCallback(_ au: AudioUnit, proc: @escaping AURenderCallback, refCon: UnsafeMutableRawPointer) throws {
        var cb = AURenderCallbackStruct(inputProc: proc, inputProcRefCon: refCon)
        let status = AudioUnitSetProperty(au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, UInt32(MemoryLayout<AURenderCallbackStruct>.size))
        guard status == noErr else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "SetRenderCallback failed with OSStatus \(status)"])
        }
    }

    public func clearRenderCallback(_ au: AudioUnit) {
        var empty = AURenderCallbackStruct(inputProc: nil, inputProcRefCon: nil)
        AudioUnitSetProperty(au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &empty, UInt32(MemoryLayout<AURenderCallbackStruct>.size))
    }

    public func initializeAudioUnit(_ au: AudioUnit) throws {
        let status = AudioUnitInitialize(au)
        guard status == noErr else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "AudioUnitInitialize failed with OSStatus \(status)"])
        }
    }

    public func startAudioUnit(_ au: AudioUnit) throws {
        let status = AudioOutputUnitStart(au)
        guard status == noErr else {
            throw NSError(domain: "RemoteIOAudioHost", code: Int(status), userInfo: [NSLocalizedDescriptionKey: "AudioOutputUnitStart failed with OSStatus \(status)"])
        }
    }

    public func stopAudioUnit(_ au: AudioUnit) {
        AudioOutputUnitStop(au)
    }

    public func uninitializeAudioUnit(_ au: AudioUnit) {
        AudioUnitUninitialize(au)
    }

    public func disposeAudioUnit(_ au: AudioUnit) {
        AudioComponentInstanceDispose(au)
    }
}

// Immutable per-start callback ticket retained for process lifetime in RemoteIOProcessArena.
private struct RemoteIOCallbackTicket {
    let bridge: OpaquePointer
    let sessionGeneration: UInt64
    let inputEnabled: Bool
    let inputChannels: UInt32
    let sampleRate: Double
    let maxFrames: UInt32
    let audioUnit: AudioUnit
    let inputLeftScratch: UnsafeMutablePointer<Float>
    let inputRightScratch: UnsafeMutablePointer<Float>
    let inputBufferList: UnsafeMutableAudioBufferListPointer
}

// Process-lifetime retention arena (non-RT lock only; never touched on RT thread).
// Intentional monotonic retention: ~96 B per start() + ~32 KB scratch & WKProtoBridge per destroyed host.
private final class RemoteIOProcessArena {
    static let shared = RemoteIOProcessArena()

    private let lock = NSLock()
    private var tickets: [UnsafeMutablePointer<RemoteIOCallbackTicket>] = []
    private var retainedBridges: [OpaquePointer] = []
    private var retainedScratchPointers: [UnsafeMutablePointer<Float>] = []
    private var retainedBufferLists: [UnsafeMutableAudioBufferListPointer] = []

    private init() {}

    func allocateTicket(_ ticket: RemoteIOCallbackTicket) -> UnsafeMutablePointer<RemoteIOCallbackTicket> {
        let ptr = UnsafeMutablePointer<RemoteIOCallbackTicket>.allocate(capacity: 1)
        ptr.initialize(to: ticket)
        lock.lock()
        tickets.append(ptr)
        lock.unlock()
        return ptr
    }

    func retainHostStorage(
        bridge: OpaquePointer?,
        leftScratch: UnsafeMutablePointer<Float>,
        rightScratch: UnsafeMutablePointer<Float>,
        bufferList: UnsafeMutableAudioBufferListPointer
    ) {
        lock.lock()
        if let bridge = bridge {
            retainedBridges.append(bridge)
        }
        retainedScratchPointers.append(leftScratch)
        retainedScratchPointers.append(rightScratch)
        retainedBufferLists.append(bufferList)
        lock.unlock()
    }
}

private let remoteIORenderCallback: AURenderCallback = { (
    inRefCon,
    ioActionFlags,
    inTimeStamp,
    inBusNumber,
    inNumberFrames,
    ioData
) -> OSStatus in
    let callbackStartNs = wk_proto_mach_now_ns()
    let ticketPtr = inRefCon.assumingMemoryBound(to: RemoteIOCallbackTicket.self)
    let bridge = ticketPtr.pointee.bridge
    let expectedGen = ticketPtr.pointee.sessionGeneration
    guard wk_proto_enter_session_callback(bridge, expectedGen) else {
        return noErr
    }
    defer { wk_proto_leave_callback(bridge) }

    var discontinuity = ioActionFlags.pointee.contains(.outputIsSilence)
    var inLeft: UnsafePointer<Float>? = nil
    var inRight: UnsafePointer<Float>? = nil

    if ticketPtr.pointee.inputEnabled,
       inNumberFrames <= ticketPtr.pointee.maxFrames {
        let channels = Int(min(2, ticketPtr.pointee.inputChannels))
        if channels >= 1 {
            let abl = ticketPtr.pointee.inputBufferList
            abl.unsafeMutablePointer.pointee.mNumberBuffers = UInt32(channels)
            let byteSize = inNumberFrames * UInt32(MemoryLayout<Float>.size)
            abl[0].mDataByteSize = byteSize
            if channels > 1 {
                abl[1].mDataByteSize = byteSize
            }
            var flags = ioActionFlags.pointee
            let status = AudioUnitRender(
                ticketPtr.pointee.audioUnit,
                &flags,
                inTimeStamp,
                1,
                inNumberFrames,
                abl.unsafeMutablePointer
            )
            if status == noErr {
                inLeft = UnsafePointer<Float>(ticketPtr.pointee.inputLeftScratch)
                inRight = (channels > 1) ? UnsafePointer<Float>(ticketPtr.pointee.inputRightScratch) : nil
            } else {
                discontinuity = true
            }
        }
    }

    var renderStartNs: UInt64 = 0
    var renderEndNs: UInt64 = 0
    if let ioData = ioData {
        let outList = UnsafeMutableAudioBufferListPointer(ioData)
        let outL = outList.count > 0 ? outList[0].mData?.assumingMemoryBound(to: Float.self) : nil
        let outR = outList.count > 1 ? outList[1].mData?.assumingMemoryBound(to: Float.self) : outL
        renderStartNs = wk_proto_mach_now_ns()
        wk_proto_render(
            bridge,
            inNumberFrames,
            ticketPtr.pointee.sampleRate,
            outL,
            outR,
            inLeft,
            inRight
        )
        renderEndNs = wk_proto_mach_now_ns()
    } else {
        discontinuity = true
    }

    let callbackEndNs = wk_proto_mach_now_ns()
    wk_proto_record_timing(
        bridge,
        inNumberFrames,
        ticketPtr.pointee.sampleRate,
        callbackEndNs &- callbackStartNs,
        renderEndNs &- renderStartNs,
        discontinuity
    )
    return noErr
}

public final class RemoteIOAudioHost: AudioHostControlling {
    public let hostKind: AudioHostKind = .remoteIO
    public private(set) var isRunning: Bool = false
    public var onLifecycleEvent: ((AudioHostLifecycleEvent) -> Void)?

    private let lifecycleLock = NSRecursiveLock()
    private let backend: RemoteIOAudioUnitBackend
    private var config = AudioHostConfig()
    private var bridge: OpaquePointer?
    private let maxFrames: UInt32 = 4096
    private let inputLeftScratch: UnsafeMutablePointer<Float>
    private let inputRightScratch: UnsafeMutablePointer<Float>
    private let inputBufferList: UnsafeMutableAudioBufferListPointer
    private var audioUnit: AudioUnit?
    private var isAudioUnitInitialized: Bool = false
    private var negotiatedInputChannels: UInt32 = 0
    private var negotiatedInputSampleRate: Double = 0.0
    private var observers: [NSObjectProtocol] = []

    internal var bridgeForTesting: OpaquePointer? { bridge }
    internal private(set) var activeSessionGenerationForTesting: UInt64?
    internal var onStopEnteredWaitingForQuiescenceForTesting: (() -> Void)?

    public init(backend: RemoteIOAudioUnitBackend = LiveRemoteIOAudioUnitBackend()) {
        self.backend = backend
        self.bridge = wk_proto_create()
        self.inputLeftScratch = UnsafeMutablePointer<Float>.allocate(capacity: Int(maxFrames))
        self.inputRightScratch = UnsafeMutablePointer<Float>.allocate(capacity: Int(maxFrames))
        let abl = AudioBufferList.allocate(maximumBuffers: 2)
        abl[0] = AudioBuffer(
            mNumberChannels: 1,
            mDataByteSize: maxFrames * UInt32(MemoryLayout<Float>.size),
            mData: UnsafeMutableRawPointer(self.inputLeftScratch)
        )
        abl[1] = AudioBuffer(
            mNumberChannels: 1,
            mDataByteSize: maxFrames * UInt32(MemoryLayout<Float>.size),
            mData: UnsafeMutableRawPointer(self.inputRightScratch)
        )
        self.inputBufferList = abl
        registerNotifications()
    }

    deinit {
        stop()
        unregisterNotifications()
        RemoteIOProcessArena.shared.retainHostStorage(
            bridge: bridge,
            leftScratch: inputLeftScratch,
            rightScratch: inputRightScratch,
            bufferList: inputBufferList
        )
        self.bridge = nil
    }

    public func configure(_ config: AudioHostConfig) throws {
        lifecycleLock.lock()
        defer { lifecycleLock.unlock() }

        let wasRunning = isRunning
        if wasRunning {
            stop()
        }
        self.config = config
        try backend.configureSession(config)
        if let bridge = bridge {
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
        lifecycleLock.lock()
        defer { lifecycleLock.unlock() }

        guard !isRunning else { return }
        guard let bridge = bridge else {
            throw NSError(domain: "RemoteIOAudioHost", code: -2, userInfo: [NSLocalizedDescriptionKey: "Missing C++ prototype bridge"])
        }
        guard wk_proto_atomics_lock_free(bridge) else {
            throw NSError(domain: "RemoteIOAudioHost", code: -3, userInfo: [NSLocalizedDescriptionKey: "Target hardware lacks lock-free RT atomics"])
        }

        try backend.configureSession(config)
        let negotiatedRate = backend.negotiatedSampleRate
        let au = try backend.createAudioUnit()
        self.audioUnit = au

        do {
            let inputWanted = (config.sessionMode == .playAndRecord)
            try backend.setEnableIO(au, scope: kAudioUnitScope_Output, bus: 0, enabled: true)
            try backend.setEnableIO(au, scope: kAudioUnitScope_Input, bus: 1, enabled: inputWanted)

            let outAsbd = makeNonInterleavedFloatASBD(sampleRate: negotiatedRate, channels: 2)
            try backend.setStreamFormat(au, scope: kAudioUnitScope_Input, bus: 0, asbd: outAsbd)

            var actualInputChannels: UInt32 = 0
            var actualInputRate: Double = 0.0
            if inputWanted {
                let hwAsbd = backend.getHardwareInputFormat(au)
                let sessionChannels = UInt32(max(1, backend.sessionInputChannels))
                actualInputChannels = (hwAsbd != nil && hwAsbd!.mChannelsPerFrame > 0)
                    ? min(2, hwAsbd!.mChannelsPerFrame)
                    : min(2, sessionChannels)
                actualInputRate = (hwAsbd != nil && hwAsbd!.mSampleRate > 0)
                    ? hwAsbd!.mSampleRate
                    : negotiatedRate

                let inAsbd = makeNonInterleavedFloatASBD(sampleRate: negotiatedRate, channels: actualInputChannels)
                try backend.setStreamFormat(au, scope: kAudioUnitScope_Output, bus: 1, asbd: inAsbd)
            }

            try backend.setMaxFramesPerSlice(au, maxFrames: maxFrames)

            waitForBridgeQuiescence()
            let sessionGen = wk_proto_begin_session(bridge, negotiatedRate)
            self.activeSessionGenerationForTesting = sessionGen
            wk_proto_set_tone_frequency(bridge, config.testToneFrequencyHz)
            wk_proto_set_tone_gain(bridge, config.testToneGain)
            wk_proto_set_input_monitor(bridge, config.enableInputMonitor)

            let ticket = RemoteIOCallbackTicket(
                bridge: bridge,
                sessionGeneration: sessionGen,
                inputEnabled: inputWanted,
                inputChannels: actualInputChannels,
                sampleRate: negotiatedRate,
                maxFrames: maxFrames,
                audioUnit: au,
                inputLeftScratch: inputLeftScratch,
                inputRightScratch: inputRightScratch,
                inputBufferList: inputBufferList
            )
            let ticketPtr = RemoteIOProcessArena.shared.allocateTicket(ticket)

            try backend.setRenderCallback(au, proc: remoteIORenderCallback, refCon: UnsafeMutableRawPointer(ticketPtr))
            try backend.initializeAudioUnit(au)
            self.isAudioUnitInitialized = true
            try backend.startAudioUnit(au)

            self.negotiatedInputChannels = actualInputChannels
            self.negotiatedInputSampleRate = actualInputRate
            self.isRunning = true
        } catch {
            // Exact required teardown order on failure:
            // 1. begin_stop -> 2. wait for active callbacks -> 3. AudioUnit teardown -> 4. clear state.
            wk_proto_begin_stop(bridge)
            waitForBridgeQuiescence()
            backend.stopAudioUnit(au)
            backend.clearRenderCallback(au)
            if isAudioUnitInitialized {
                backend.uninitializeAudioUnit(au)
                isAudioUnitInitialized = false
            }
            backend.disposeAudioUnit(au)
            self.audioUnit = nil
            self.negotiatedInputChannels = 0
            self.negotiatedInputSampleRate = 0.0
            self.isRunning = false
            throw error
        }
    }

    public func stop() {
        lifecycleLock.lock()
        defer { lifecycleLock.unlock() }

        // 1. Invalidate current session generation first.
        if let bridge = bridge {
            wk_proto_begin_stop(bridge)
        }
        onStopEnteredWaitingForQuiescenceForTesting?()
        // 2. Wait until callbacks already inside the gate have exited BEFORE Audio Unit disposal.
        waitForBridgeQuiescence()
        // 3. Tear down Audio Unit only after active callbacks are zero.
        if let au = audioUnit {
            backend.stopAudioUnit(au)
            backend.clearRenderCallback(au)
            if isAudioUnitInitialized {
                backend.uninitializeAudioUnit(au)
                isAudioUnitInitialized = false
            }
            backend.disposeAudioUnit(au)
            self.audioUnit = nil
        }
        // 4. Update lifecycle state.
        self.negotiatedInputChannels = 0
        self.negotiatedInputSampleRate = 0.0
        self.isRunning = false
    }

    public func resetMetrics() {
        if let bridge = bridge {
            wk_proto_reset_metrics(bridge)
        }
    }

    public func currentMetrics() -> AudioHostMetrics {
        let rate = backend.negotiatedSampleRate
        let duration = backend.negotiatedIOBufferDuration
        let frames = UInt32((rate * duration).rounded())
        let m = bridge.map { wk_proto_get_metrics($0) } ?? WKProtoMetrics()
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
        guard let bridge = bridge else { return }
        while wk_proto_active_callbacks(bridge) > 0 {
            Thread.sleep(forTimeInterval: 0.0005)
        }
    }

    private func makeNonInterleavedFloatASBD(sampleRate: Double, channels: UInt32) -> AudioStreamBasicDescription {
        AudioStreamBasicDescription(
            mSampleRate: sampleRate,
            mFormatID: kAudioFormatLinearPCM,
            mFormatFlags: kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved,
            mBytesPerPacket: UInt32(MemoryLayout<Float>.size),
            mFramesPerPacket: 1,
            mBytesPerFrame: UInt32(MemoryLayout<Float>.size),
            mChannelsPerFrame: channels,
            mBitsPerChannel: 32,
            mReserved: 0
        )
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
