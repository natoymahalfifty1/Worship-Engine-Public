import Foundation
import InPraiseDomain

/// Atomic file-backed `PresetStateStore` using `Data.write(to:options:[.atomic])`
/// (write-to-temp + rename) to prevent partial writes and avoid `UserDefaults` size limits.
///
/// Threading & Real-Time Safety:
/// - Runs on main/persistence queue protected by `NSLock`; performs synchronous disk I/O.
/// - **NOT safe to call from the real-time audio render callback.**
public final class AtomicFilePresetStateStore: PresetStateStore {
    private let lock = NSLock()
    private let fileURL: URL
    private let encoder = JSONEncoder()
    private let decoder = JSONDecoder()

    public init(fileURL: URL) {
        self.fileURL = fileURL
    }

    public func load() throws -> PresetStateStorePayload? {
        lock.lock()
        defer { lock.unlock() }
        guard FileManager.default.fileExists(atPath: fileURL.path) else {
            return nil
        }
        let data = try Data(contentsOf: fileURL)
        return try decoder.decode(PresetStateStorePayload.self, from: data)
    }

    public func save(_ payload: PresetStateStorePayload) throws {
        lock.lock()
        defer { lock.unlock() }
        let directory = fileURL.deletingLastPathComponent()
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let data = try encoder.encode(payload)
        try data.write(to: fileURL, options: [.atomic])
    }
}
