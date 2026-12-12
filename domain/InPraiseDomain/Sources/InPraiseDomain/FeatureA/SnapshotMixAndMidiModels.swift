import Foundation

public enum ChannelEngineType: String, Codable, CaseIterable, Sendable {
    case sf2
    case sampler
    case auv3
    case empty
}

public struct ChannelMix: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var muted: Bool
    public var volume: Double
    public var gain: Double
    public var pan: Double

    public init(
        enabled: Bool = true,
        muted: Bool = false,
        volume: Double = 70.0,
        gain: Double = 50.0,
        pan: Double = 0.0
    ) {
        self.enabled = enabled
        self.muted = muted
        self.volume = volume
        self.gain = gain
        self.pan = pan
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.muted = try c.decodeIfPresent(Bool.self, forKey: .muted) ?? false
        self.volume = try c.decodeIfPresent(Double.self, forKey: .volume) ?? 70.0
        self.gain = try c.decodeIfPresent(Double.self, forKey: .gain) ?? 50.0
        self.pan = try c.decodeIfPresent(Double.self, forKey: .pan) ?? 0.0
    }
}

public struct BusMix: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var volume: Double
    public var pan: Double
    public var solo: Bool
    public var gain: Double

    private enum CodingKeys: String, CodingKey {
        case enabled
        case volume
        case pan
        case solo
        case gain
    }

    public init(
        enabled: Bool = true,
        volume: Double = 100.0,
        pan: Double = 0.0,
        solo: Bool = false,
        gain: Double = 50.0
    ) {
        self.enabled = enabled
        self.volume = volume
        self.pan = pan
        self.solo = solo
        self.gain = gain
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.volume = try c.decodeIfPresent(Double.self, forKey: .volume) ?? 100.0
        self.pan = try c.decodeIfPresent(Double.self, forKey: .pan) ?? 0.0
        self.solo = try c.decodeIfPresent(Bool.self, forKey: .solo) ?? false
        self.gain = try c.decodeIfPresent(Double.self, forKey: .gain) ?? 50.0
    }
}

public enum ChordTriggerMode: String, Codable, CaseIterable, Sendable {
    case single
    case multi
}

public struct ChordTriggerParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var mode: ChordTriggerMode
    public var triggerLow: Int
    public var triggerHigh: Int
    public var selectedTrigger: Int
    public var chordTranspose: Int
    public var singleIntervals: [Int]
    public var assignments: [Int: [Int]]
    public var assignmentOrder: [Int]
    public var playUnmappedNotes: Bool

    private enum CodingKeys: String, CodingKey {
        case enabled
        case mode
        case triggerLow
        case triggerHigh
        case selectedTrigger
        case chordTranspose
        case singleIntervals
        case assignments
        case assignmentOrder
        case playUnmappedNotes
    }

    public init(
        enabled: Bool = true,
        mode: ChordTriggerMode = .multi,
        triggerLow: Int = 36,
        triggerHigh: Int = 59,
        selectedTrigger: Int = 48,
        chordTranspose: Int = 0,
        singleIntervals: [Int] = [0, 4, 7],
        assignments: [Int: [Int]] = [:],
        assignmentOrder: [Int] = [],
        playUnmappedNotes: Bool = false
    ) {
        self.enabled = enabled
        self.mode = mode
        self.triggerLow = triggerLow
        self.triggerHigh = triggerHigh
        self.selectedTrigger = selectedTrigger
        self.chordTranspose = chordTranspose
        self.singleIntervals = singleIntervals
        self.assignments = assignments
        self.assignmentOrder = assignmentOrder
        self.playUnmappedNotes = playUnmappedNotes
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.mode = try c.decodeIfPresent(ChordTriggerMode.self, forKey: .mode) ?? .multi
        self.triggerLow = try c.decodeIfPresent(Int.self, forKey: .triggerLow) ?? 36
        self.triggerHigh = try c.decodeIfPresent(Int.self, forKey: .triggerHigh) ?? 59
        self.selectedTrigger = try c.decodeIfPresent(Int.self, forKey: .selectedTrigger) ?? 48
        self.chordTranspose = try c.decodeIfPresent(Int.self, forKey: .chordTranspose) ?? 0
        self.singleIntervals = try c.decodeIfPresent([Int].self, forKey: .singleIntervals) ?? [0, 4, 7]
        if let rawAssignments = try c.decodeIfPresent([String: [Int]].self, forKey: .assignments) {
            var parsed: [Int: [Int]] = [:]
            for (k, v) in rawAssignments {
                if let intKey = Int(k) {
                    parsed[intKey] = v
                }
            }
            self.assignments = parsed
        } else {
            self.assignments = [:]
        }
        self.assignmentOrder = try c.decodeIfPresent([Int].self, forKey: .assignmentOrder) ?? []
        self.playUnmappedNotes = try c.decodeIfPresent(Bool.self, forKey: .playUnmappedNotes) ?? false
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(enabled, forKey: .enabled)
        try c.encode(mode, forKey: .mode)
        try c.encode(triggerLow, forKey: .triggerLow)
        try c.encode(triggerHigh, forKey: .triggerHigh)
        try c.encode(selectedTrigger, forKey: .selectedTrigger)
        try c.encode(chordTranspose, forKey: .chordTranspose)
        try c.encode(singleIntervals, forKey: .singleIntervals)
        let stringKeyed = Dictionary(uniqueKeysWithValues: assignments.map { (String($0.key), $0.value) })
        try c.encode(stringKeyed, forKey: .assignments)
        try c.encode(assignmentOrder, forKey: .assignmentOrder)
        try c.encode(playUnmappedNotes, forKey: .playUnmappedNotes)
    }
}

public struct MidiTransposerParams: Codable, Equatable, Sendable {
    public var enabled: Bool

    public init(enabled: Bool = true) {
        self.enabled = enabled
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
    }
}

public struct PresetStateBusMidi: Codable, Equatable, Sendable {
    public var arpeggiator: ArpeggiatorParams?
    public var chordTrigger: ChordTriggerParams?
    public var midiTransposer: MidiTransposerParams?
    public var transpose: Int?

    private enum CodingKeys: String, CodingKey {
        case arpeggiator
        case chordTrigger
        case midiTransposer
        case transpose
    }

    public init(
        arpeggiator: ArpeggiatorParams? = nil,
        chordTrigger: ChordTriggerParams? = nil,
        midiTransposer: MidiTransposerParams? = nil,
        transpose: Int? = nil
    ) {
        self.arpeggiator = arpeggiator
        self.chordTrigger = chordTrigger
        self.midiTransposer = midiTransposer
        self.transpose = transpose
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(arpeggiator, forKey: .arpeggiator)
        try c.encode(chordTrigger, forKey: .chordTrigger)
        try c.encode(midiTransposer, forKey: .midiTransposer)
        try c.encode(transpose, forKey: .transpose)
    }
}
