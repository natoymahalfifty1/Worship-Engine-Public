import Foundation

public enum AudioCoreHostKind: String, Sendable {
    case remoteIO = "RemoteIO"
    case avAudioEngine = "AVAudioEngine"
}

public protocol AudioCoreHostBackend: AnyObject {
    var hostKind: AudioCoreHostKind { get }
    func configure(preferredFormat: AudioCoreFormat) throws -> AudioCoreFormat
    func start(renderHandler: @escaping (_ buffer: AudioCoreRenderBuffer, _ hostDiscontinuity: Bool) -> Void) throws
    func stopAndWaitForQuiescence()
}

/// Host-neutral lifecycle coordinator connecting `AudioCoreHostBackend` (`RemoteIO` or `AVAudioEngine`)
/// to `CoreAudioCoreBridge`.
///
/// Semantic differences preserved (not assumed identical):
/// - `RemoteIO`: direct pull `AURenderCallback` with hardware `AudioTimeStamp.mSampleTime`;
///   `stopAndWaitForQuiescence()` invalidates the session gate before `AudioOutputUnitStop`/dispose.
/// - `AVAudioEngine`: `AVAudioSourceNode` pull block (plus optional input tap SPSC ring);
///   `AVAudioTime` sampleTime may differ from hardware IO buffer timing.
///
/// Note: Gate `G-01` remains `OPEN` pending physical iPadOS benchmarks; neither host is selected as winner here.
public final class AudioCoreHostAdapter {
    private let backend: AudioCoreHostBackend
    private let bridge: CoreAudioCoreBridge
    private let stateLock = NSLock()

    private var activeGeneration: UInt64 = 0
    private var negotiatedFormat: AudioCoreFormat?
    private var running = false

    public var hostKind: AudioCoreHostKind { backend.hostKind }

    public init(backend: AudioCoreHostBackend, bridge: CoreAudioCoreBridge) {
        self.backend = backend
        self.bridge = bridge
    }

    public var isRunning: Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        return running
    }

    public var currentNegotiatedFormat: AudioCoreFormat? {
        stateLock.lock()
        defer { stateLock.unlock() }
        return negotiatedFormat
    }

    public func start(preferredFormat: AudioCoreFormat = AudioCoreFormat()) throws {
        stateLock.lock()
        guard !running else {
            stateLock.unlock()
            return
        }
        stateLock.unlock()

        let negotiated = try backend.configure(preferredFormat: preferredFormat)

        guard bridge.prepare(format: negotiated) else {
            throw NSError(domain: "AudioCoreHostAdapter", code: -1, userInfo: [NSLocalizedDescriptionKey: "Core prepare failed for negotiated format"])
        }

        let capturedGeneration = bridge.beginSession()
        stateLock.lock()
        activeGeneration = capturedGeneration
        negotiatedFormat = negotiated
        running = true
        stateLock.unlock()

        do {
            try backend.start { [weak bridge = self.bridge] buffer, discontinuity in
                guard let bridge else { return }
                _ = bridge.renderCallback(
                    expectedGeneration: capturedGeneration,
                    buffer: buffer,
                    renderDurationNs: 0,
                    hostDiscontinuity: discontinuity
                )
            }
        } catch {
            stateLock.lock()
            running = false
            activeGeneration = 0
            stateLock.unlock()
            stopSessionAndWaitForQuiescence()
            throw error
        }
    }

    public func stop() {
        stateLock.lock()
        guard running else {
            stateLock.unlock()
            return
        }
        running = false
        activeGeneration = 0
        stateLock.unlock()

        stopSessionAndWaitForQuiescence()
    }

    private func stopSessionAndWaitForQuiescence() {
        bridge.beginStop()
        backend.stopAndWaitForQuiescence()
        while bridge.activeCallbackCount() > 0 {
            Thread.sleep(forTimeInterval: 0.0005)
        }
    }

    public func teardown() {
        stop()
        bridge.teardown()
    }
}
