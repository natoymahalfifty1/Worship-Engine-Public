import Foundation

public enum ArpeggiatorDirection: String, Codable, CaseIterable, Sendable {
    case up
    case down
    case upDown
    case outsideIn
    case random
    case asPlayed
}

public enum ArpeggiatorRate: String, Codable, CaseIterable, Sendable {
    case quarter
    case eighthDotted
    case eighth
    case eighthTriplet
    case sixteenthDotted
    case sixteenth
    case sixteenthTriplet
    case thirtySecond

    /// Beat duration fractions for each arpeggiator note division.
    public var beats: Double {
        switch self {
        case .quarter: return 1.0
        case .eighthDotted: return 0.75
        case .eighth: return 0.5
        case .eighthTriplet: return 1.0 / 3.0
        case .sixteenthDotted: return 0.375
        case .sixteenth: return 0.25
        case .sixteenthTriplet: return 1.0 / 6.0
        case .thirtySecond: return 0.125
        }
    }
}

public struct ArpeggiatorParams: Codable, Equatable, Sendable {
    public static let defaultVelocitySteps: [Int] = [100, 80, 90, 75, 100, 80, 90, 75]

    public var enabled: Bool
    public var direction: ArpeggiatorDirection
    public var rate: ArpeggiatorRate
    public var octaves: Int
    public var variation: Int
    public var gate: Double
    public var swing: Double
    public var latch: Bool
    public var velocitySteps: [Int]
    public var velocityPresetID: String
    public var patternLength: Int
    public var continuous: Bool

    public init(
        enabled: Bool = true,
        direction: ArpeggiatorDirection = .up,
        rate: ArpeggiatorRate = .sixteenth,
        octaves: Int = 1,
        variation: Int = 1,
        gate: Double = 78.0,
        swing: Double = 0.0,
        latch: Bool = false,
        velocitySteps: [Int] = ArpeggiatorParams.defaultVelocitySteps,
        velocityPresetID: String = "classicCycle01",
        patternLength: Int = 8,
        continuous: Bool = false
    ) {
        self.enabled = enabled
        self.direction = direction
        self.rate = rate
        self.octaves = min(max(octaves, 1), 4)
        self.variation = variation
        self.gate = gate
        self.swing = swing
        self.latch = latch
        self.velocitySteps = velocitySteps
        self.velocityPresetID = velocityPresetID
        self.patternLength = Self.clampPatternLength(patternLength)
        self.continuous = continuous
    }

    public static func clampPatternLength(_ value: Int) -> Int {
        min(max(value, 1), 16)
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.direction = try c.decodeIfPresent(ArpeggiatorDirection.self, forKey: .direction) ?? .up
        self.rate = try c.decodeIfPresent(ArpeggiatorRate.self, forKey: .rate) ?? .sixteenth
        let rawOctaves = try c.decodeIfPresent(Int.self, forKey: .octaves) ?? 1
        self.octaves = min(max(rawOctaves, 1), 4)
        self.variation = try c.decodeIfPresent(Int.self, forKey: .variation) ?? 1
        self.gate = try c.decodeIfPresent(Double.self, forKey: .gate) ?? 78.0
        self.swing = try c.decodeIfPresent(Double.self, forKey: .swing) ?? 0.0
        self.latch = try c.decodeIfPresent(Bool.self, forKey: .latch) ?? false
        self.velocitySteps = try c.decodeIfPresent([Int].self, forKey: .velocitySteps) ?? Self.defaultVelocitySteps
        self.velocityPresetID = try c.decodeIfPresent(String.self, forKey: .velocityPresetID) ?? "classicCycle01"
        let rawPatternLen = try c.decodeIfPresent(Int.self, forKey: .patternLength) ?? 8
        self.patternLength = Self.clampPatternLength(rawPatternLen)
        // Backward-compatibility: missing `continuous` in legacy JSON decodes as `false` (Restart).
        self.continuous = try c.decodeIfPresent(Bool.self, forKey: .continuous) ?? false
    }
}
