import AVFoundation
import Foundation

public enum AudioHostKind: String, Sendable {
    case remoteIO = "RemoteIO"
    case avAudioEngine = "AVAudioEngine"
}

public enum AudioSessionModeConfig: String, Sendable {
    case playbackOnly = "playback"
    case playAndRecord = "playAndRecord"
}

public struct AudioHostConfig: Sendable, Equatable {
    public var preferredSampleRate: Double
    public var preferredBufferFrames: Int? // nil = system-selected
    public var sessionMode: AudioSessionModeConfig
    public var enableInputMonitor: Bool
    public var testToneFrequencyHz: Float
    public var testToneGain: Float

    public init(
        preferredSampleRate: Double = 48000.0,
        preferredBufferFrames: Int? = 256,
        sessionMode: AudioSessionModeConfig = .playbackOnly,
        enableInputMonitor: Bool = false,
        testToneFrequencyHz: Float = 440.0,
        testToneGain: Float = 0.15
    ) {
        self.preferredSampleRate = preferredSampleRate
        self.preferredBufferFrames = preferredBufferFrames
        self.sessionMode = sessionMode
        self.enableInputMonitor = enableInputMonitor
        self.testToneFrequencyHz = testToneFrequencyHz
        self.testToneGain = testToneGain
    }
}

public struct AudioHostMetrics: Sendable {
    public let hostKind: AudioHostKind
    public let negotiatedSampleRate: Double
    public let negotiatedIOBufferDurationSec: TimeInterval
    public let negotiatedBufferFrames: UInt32
    public let negotiatedInputChannels: UInt32
    public let negotiatedInputSampleRate: Double
    public let callbackCount: UInt64
    public let lastHostCallbackNs: UInt64
    public let maxHostCallbackNs: UInt64
    public let lastRenderNs: UInt64
    public let deadlineBudgetNs: Double
    public let minDeadlineMarginNs: Int64?
    public let overDeadlineCount: UInt64
    public let hostDiscontinuityCount: UInt64
    public let inputRingOverrunCount: UInt64
    public let inputRingUnderrunCount: UInt64
    public let lastInputPeak: Float
    public let activeRouteDescription: String
    public let isRunning: Bool
}

public enum AudioHostLifecycleEvent: Sendable {
    case routeChanged(reason: UInt, description: String)
    case interruptionBegan
    case interruptionEnded(shouldResume: Bool)
    case mediaServicesReset
}

public protocol AudioHostControlling: AnyObject {
    var hostKind: AudioHostKind { get }
    var isRunning: Bool { get }
    var onLifecycleEvent: ((AudioHostLifecycleEvent) -> Void)? { get set }

    func configure(_ config: AudioHostConfig) throws
    func start() throws
    func stop()
    func resetMetrics()
    func currentMetrics() -> AudioHostMetrics
}
