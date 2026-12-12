import Foundation

public enum ModWheelUtilities {
    public static func clamp(_ value: Int) -> Int {
        min(max(value, 0), 127)
    }
}

public enum PresetStateTransitionCurve: String, Codable, CaseIterable, Sendable {
    case linear
    case easeIn
    case easeOut
    case easeInOut
    case exponentialIn
    case exponentialOut

    /// Exact math recovered from `PresetStateTransitionCurve.value(D)D` in v1.4.1 Smali.
    public func value(at progress: Double) -> Double {
        let p = min(max(progress, 0.0), 1.0)
        switch self {
        case .linear:
            return p
        case .easeIn:
            return p * p
        case .easeOut:
            let inv = 1.0 - p
            return 1.0 - inv * inv
        case .easeInOut:
            if p < 0.5 {
                return 2.0 * p * p
            }
            return 1.0 - pow(-2.0 * p + 2.0, 2.0) / 2.0
        case .exponentialIn:
            if p == 0.0 {
                return 0.0
            }
            return pow(2.0, 10.0 * p - 10.0)
        case .exponentialOut:
            if p == 1.0 {
                return 1.0
            }
            return 1.0 - pow(2.0, -10.0 * p)
        }
    }
}

public struct PresetStateBarTiming: Codable, Equatable, Sendable {
    public static let barCounts: ClosedRange<Int> = 1...8

    public var enabled: Bool
    public var bars: Int
    public var startOnBar: Bool

    public init(enabled: Bool = false, bars: Int = 2, startOnBar: Bool = false) {
        self.enabled = enabled
        self.bars = min(max(bars, Self.barCounts.lowerBound), Self.barCounts.upperBound)
        self.startOnBar = startOnBar
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        let rawBars = try c.decodeIfPresent(Int.self, forKey: .bars) ?? 2
        self.bars = min(max(rawBars, Self.barCounts.lowerBound), Self.barCounts.upperBound)
        self.startOnBar = try c.decodeIfPresent(Bool.self, forKey: .startOnBar) ?? false
    }
}

public struct PresetStateOptions: Codable, Equatable, Sendable {
    public var recallLevels: Bool
    public var recallAudioEffects: Bool
    public var recallMidi: Bool
    public var openInStartingState: Bool
    public var startingStateID: String?

    private enum CodingKeys: String, CodingKey {
        case recallLevels
        case recallAudioEffects
        case recallMidi
        case openInStartingState
        case startingStateID
    }

    public init(
        recallLevels: Bool = true,
        recallAudioEffects: Bool = true,
        recallMidi: Bool = true,
        openInStartingState: Bool = true,
        startingStateID: String? = nil
    ) {
        self.recallLevels = recallLevels
        self.recallAudioEffects = recallAudioEffects
        self.recallMidi = recallMidi
        self.openInStartingState = openInStartingState
        self.startingStateID = startingStateID
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.recallLevels = try c.decodeIfPresent(Bool.self, forKey: .recallLevels) ?? true
        self.recallAudioEffects = try c.decodeIfPresent(Bool.self, forKey: .recallAudioEffects) ?? true
        self.recallMidi = try c.decodeIfPresent(Bool.self, forKey: .recallMidi) ?? true
        self.openInStartingState = try c.decodeIfPresent(Bool.self, forKey: .openInStartingState) ?? true
        self.startingStateID = try c.decodeIfPresent(String.self, forKey: .startingStateID)
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(recallLevels, forKey: .recallLevels)
        try c.encode(recallAudioEffects, forKey: .recallAudioEffects)
        try c.encode(recallMidi, forKey: .recallMidi)
        try c.encode(openInStartingState, forKey: .openInStartingState)
        try c.encode(startingStateID, forKey: .startingStateID)
    }
}

public struct PresetStateSlotSnapshot: Codable, Equatable, Sendable {
    public var slotID: String
    public var mix: ChannelMix
    public var tone: ToneParams
    public var arpeggiator: ArpeggiatorParams?
    public var chordTrigger: ChordTriggerParams?
    public var midiTransposer: MidiTransposerParams?
    public var transpose: Int?
    public var engineType: ChannelEngineType?

    private enum CodingKeys: String, CodingKey {
        case slotID
        case legacySlotId = "slotId"
        case mix
        case tone
        case arpeggiator
        case chordTrigger
        case midiTransposer
        case transpose
        case engineType
    }

    public init(
        slotID: String,
        mix: ChannelMix = ChannelMix(),
        tone: ToneParams = ToneParams(),
        arpeggiator: ArpeggiatorParams? = nil,
        chordTrigger: ChordTriggerParams? = nil,
        midiTransposer: MidiTransposerParams? = nil,
        transpose: Int? = nil,
        engineType: ChannelEngineType? = nil
    ) {
        self.slotID = slotID
        self.mix = mix
        self.tone = tone
        self.arpeggiator = arpeggiator
        self.chordTrigger = chordTrigger
        self.midiTransposer = midiTransposer
        self.transpose = transpose
        self.engineType = engineType
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        if let id = try c.decodeIfPresent(String.self, forKey: .slotID) {
            self.slotID = id
        } else {
            self.slotID = try c.decode(String.self, forKey: .legacySlotId)
        }
        self.mix = try c.decodeIfPresent(ChannelMix.self, forKey: .mix) ?? ChannelMix()
        self.tone = try c.decodeIfPresent(ToneParams.self, forKey: .tone) ?? ToneParams()
        self.arpeggiator = try c.decodeIfPresent(ArpeggiatorParams.self, forKey: .arpeggiator)
        self.chordTrigger = try c.decodeIfPresent(ChordTriggerParams.self, forKey: .chordTrigger)
        self.midiTransposer = try c.decodeIfPresent(MidiTransposerParams.self, forKey: .midiTransposer)
        self.transpose = try c.decodeIfPresent(Int.self, forKey: .transpose)
        self.engineType = try c.decodeIfPresent(ChannelEngineType.self, forKey: .engineType)
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(slotID, forKey: .slotID)
        try c.encode(mix, forKey: .mix)
        try c.encode(tone, forKey: .tone)
        try c.encode(arpeggiator, forKey: .arpeggiator)
        try c.encode(chordTrigger, forKey: .chordTrigger)
        try c.encode(midiTransposer, forKey: .midiTransposer)
        try c.encode(transpose, forKey: .transpose)
        try c.encodeIfPresent(engineType, forKey: .engineType)
    }
}

public struct PresetStateBusSnapshot: Codable, Equatable, Sendable {
    public var id: String
    public var mix: BusMix
    public var tone: ToneParams
    public var midi: PresetStateBusMidi?

    private enum CodingKeys: String, CodingKey {
        case id
        case legacyBusId = "busId"
        case mix
        case tone
        case midi
    }

    public init(
        id: String,
        mix: BusMix = BusMix(),
        tone: ToneParams = ToneParams(),
        midi: PresetStateBusMidi? = nil
    ) {
        self.id = id
        self.mix = mix
        self.tone = tone
        self.midi = midi
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        if let busId = try c.decodeIfPresent(String.self, forKey: .id) {
            self.id = busId
        } else {
            self.id = try c.decode(String.self, forKey: .legacyBusId)
        }
        self.mix = try c.decodeIfPresent(BusMix.self, forKey: .mix) ?? BusMix()
        self.tone = try c.decodeIfPresent(ToneParams.self, forKey: .tone) ?? ToneParams()
        self.midi = try c.decodeIfPresent(PresetStateBusMidi.self, forKey: .midi)
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(id, forKey: .id)
        try c.encode(mix, forKey: .mix)
        try c.encode(tone, forKey: .tone)
        try c.encodeIfPresent(midi, forKey: .midi)
    }
}

public struct PresetStateSnapshot: Codable, Equatable, Sendable {
    public var soloSlots: Set<Int>
    public var slots: [PresetStateSlotSnapshot]
    public var buses: [PresetStateBusSnapshot]
    public var modWheel: Int?

    private enum CodingKeys: String, CodingKey {
        case soloSlots
        case slots
        case buses
        case modWheel
    }

    public init(
        soloSlots: Set<Int> = [],
        slots: [PresetStateSlotSnapshot] = [],
        buses: [PresetStateBusSnapshot] = [],
        modWheel: Int? = nil
    ) {
        self.soloSlots = soloSlots
        self.slots = slots
        self.buses = buses
        self.modWheel = modWheel.map(ModWheelUtilities.clamp)
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.soloSlots = try c.decodeIfPresent(Set<Int>.self, forKey: .soloSlots) ?? []
        self.slots = try c.decodeIfPresent([PresetStateSlotSnapshot].self, forKey: .slots) ?? []
        self.buses = try c.decodeIfPresent([PresetStateBusSnapshot].self, forKey: .buses) ?? []
        if let rawWheel = try c.decodeIfPresent(Int.self, forKey: .modWheel) {
            self.modWheel = ModWheelUtilities.clamp(rawWheel)
        } else {
            self.modWheel = nil
        }
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(soloSlots, forKey: .soloSlots)
        try c.encode(slots, forKey: .slots)
        try c.encode(buses, forKey: .buses)
        try c.encode(modWheel, forKey: .modWheel)
    }
}

public struct PresetState: Codable, Equatable, Sendable {
    public var id: String
    public var name: String
    public var snapshot: PresetStateSnapshot

    public init(
        id: String = UUID().uuidString,
        name: String = "State 1",
        snapshot: PresetStateSnapshot = PresetStateSnapshot()
    ) {
        self.id = id
        self.name = name
        self.snapshot = snapshot
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.id = try c.decodeIfPresent(String.self, forKey: .id) ?? UUID().uuidString
        self.name = try c.decodeIfPresent(String.self, forKey: .name) ?? "State 1"
        self.snapshot = try c.decodeIfPresent(PresetStateSnapshot.self, forKey: .snapshot) ?? PresetStateSnapshot()
    }
}
