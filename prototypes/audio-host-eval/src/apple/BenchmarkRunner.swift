import Foundation

public struct BenchmarkRunSpec: Sendable {
    public let warmupDurationSec: TimeInterval
    public let measurementDurationSec: TimeInterval
    public let repetitions: Int
    public let deviceModel: String
    public let osVersion: String

    public init(
        warmupDurationSec: TimeInterval = 2.0,
        measurementDurationSec: TimeInterval = 10.0,
        repetitions: Int = 3,
        deviceModel: String = "Unknown",
        osVersion: String = ProcessInfo.processInfo.operatingSystemVersionString
    ) {
        self.warmupDurationSec = warmupDurationSec
        self.measurementDurationSec = measurementDurationSec
        self.repetitions = repetitions
        self.deviceModel = deviceModel
        self.osVersion = osVersion
    }
}

public struct BenchmarkRunResult: Sendable {
    public let requestedConfig: AudioHostConfig
    public let repetitionIndex: Int
    public let spec: BenchmarkRunSpec
    public let metrics: AudioHostMetrics
}

public struct AudioHostBenchmarkMatrix {
    public static let sampleRates: [Double] = [44100.0, 48000.0]
    public static let bufferFrameTargets: [Int?] = [128, 256, 512, nil] // nil = system-selected
    public static let sessionModes: [AudioSessionModeConfig] = [.playbackOnly, .playAndRecord]

    public static func buildCases() -> [AudioHostConfig] {
        var cases: [AudioHostConfig] = []
        for rate in sampleRates {
            for frames in bufferFrameTargets {
                for mode in sessionModes {
                    cases.append(AudioHostConfig(
                        preferredSampleRate: rate,
                        preferredBufferFrames: frames,
                        sessionMode: mode,
                        enableInputMonitor: (mode == .playAndRecord)
                    ))
                }
            }
        }
        return cases
    }

    // Executes a single case with warm-up, metrics reset, and timed measurement on main/non-RT thread.
    public static func runCase(
        host: AudioHostControlling,
        config: AudioHostConfig,
        spec: BenchmarkRunSpec,
        repetitionIndex: Int
    ) throws -> BenchmarkRunResult {
        try host.configure(config)
        try host.start()
        Thread.sleep(forTimeInterval: spec.warmupDurationSec)
        host.resetMetrics()
        Thread.sleep(forTimeInterval: spec.measurementDurationSec)
        let metrics = host.currentMetrics()
        host.stop()
        return BenchmarkRunResult(
            requestedConfig: config,
            repetitionIndex: repetitionIndex,
            spec: spec,
            metrics: metrics
        )
    }
}
