import Foundation

/// Mirrors Android v1.4.1 `ModWheelMapping` (`ModWheelMapping.smali`).
public struct ModWheelMapping: Codable, Equatable, Sendable {
    public var id: String
    public var targetID: String
    public var minimum: Double
    public var maximum: Double
    public var savedValue: Double?
    public var rangeMode: String?
    public var isAutomatic: Bool?

    public init(
        id: String = UUID().uuidString,
        targetID: String,
        minimum: Double = 0.0,
        maximum: Double = 1.0,
        savedValue: Double? = nil,
        rangeMode: String? = nil,
        isAutomatic: Bool? = nil
    ) {
        self.id = id
        self.targetID = targetID
        self.minimum = minimum
        self.maximum = maximum
        self.savedValue = savedValue
        self.rangeMode = rangeMode
        self.isAutomatic = isAutomatic
    }

    /// Exact math recovered from `ModWheelMapping.value(D)D` (`ModWheelMapping.smali:1253-1550`).
    public func value(at normalizedWheel: Double) -> Double {
        let lo = min(max(minimum, 0.0), 1.0)
        let hi = min(max(maximum, 0.0), 1.0)
        let result: Double
        switch rangeMode {
        case "inverted":
            result = hi - (hi - lo) * normalizedWheel
        case "decreaseValue":
            let base = savedValue ?? lo
            result = base - (base - lo) * normalizedWheel
        case "increaseValue":
            let base = savedValue ?? lo
            result = base + (hi - base) * normalizedWheel
        default:
            result = lo + (hi - lo) * normalizedWheel
        }
        return min(max(result, 0.0), 1.0)
    }
}

/// Mirrors Android v1.4.1 `ModWheelMappingState` (`ModWheelMappingState.smali`).
public struct ModWheelMappingState: Codable, Equatable, Sendable {
    public var mappings: [ModWheelMapping]
    public var rawCC1Behavior: String?
    public var automaticCutoffInitializedTargets: Set<String>

    public init(
        mappings: [ModWheelMapping] = [],
        rawCC1Behavior: String? = nil,
        automaticCutoffInitializedTargets: Set<String> = []
    ) {
        self.mappings = mappings
        self.rawCC1Behavior = rawCC1Behavior
        self.automaticCutoffInitializedTargets = automaticCutoffInitializedTargets
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.mappings = try c.decodeIfPresent([ModWheelMapping].self, forKey: .mappings) ?? []
        self.rawCC1Behavior = try c.decodeIfPresent(String.self, forKey: .rawCC1Behavior)
        self.automaticCutoffInitializedTargets =
            try c.decodeIfPresent(Set<String>.self, forKey: .automaticCutoffInitializedTargets) ?? []
    }
}

/// Authoritative live channel slot state in `InPraiseDomain`, matching Android v1.4.1 `ChannelSlot`.
public struct LivePatchSlot: Codable, Equatable, Sendable {
    public static let maxBusSends = 8

    public var id: String
    public var engineType: ChannelEngineType
    public var mix: ChannelMix
    public var tone: ToneParams
    public var arpeggiator: ArpeggiatorParams?
    public var chordTrigger: ChordTriggerParams?
    public var midiTransposer: MidiTransposerParams?
    public var transpose: Int?
    public var busSends: [Double]
    public var lowKey: Int?
    public var highKey: Int?
    public var ignoreModWheel: Bool?
    public var ignorePitchBend: Bool?
    public var ignoreSustainPedal: Bool?

    public init(
        id: String,
        engineType: ChannelEngineType = .empty,
        mix: ChannelMix = ChannelMix(),
        tone: ToneParams = ToneParams(),
        arpeggiator: ArpeggiatorParams? = nil,
        chordTrigger: ChordTriggerParams? = nil,
        midiTransposer: MidiTransposerParams? = nil,
        transpose: Int? = nil,
        busSends: [Double] = Array(repeating: 0.0, count: LivePatchSlot.maxBusSends),
        lowKey: Int? = nil,
        highKey: Int? = nil,
        ignoreModWheel: Bool? = nil,
        ignorePitchBend: Bool? = nil,
        ignoreSustainPedal: Bool? = nil
    ) {
        self.id = id
        self.engineType = engineType
        self.mix = mix
        self.tone = tone
        self.arpeggiator = arpeggiator
        self.chordTrigger = chordTrigger
        self.midiTransposer = midiTransposer
        self.transpose = transpose
        self.busSends = Self.normalizeBusSends(busSends)
        self.lowKey = lowKey
        self.highKey = highKey
        self.ignoreModWheel = ignoreModWheel
        self.ignorePitchBend = ignorePitchBend
        self.ignoreSustainPedal = ignoreSustainPedal
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.id = try c.decodeIfPresent(String.self, forKey: .id) ?? UUID().uuidString
        self.engineType = try c.decodeIfPresent(ChannelEngineType.self, forKey: .engineType) ?? .empty
        self.mix = try c.decodeIfPresent(ChannelMix.self, forKey: .mix) ?? ChannelMix()
        self.tone = try c.decodeIfPresent(ToneParams.self, forKey: .tone) ?? ToneParams()
        self.arpeggiator = try c.decodeIfPresent(ArpeggiatorParams.self, forKey: .arpeggiator)
        self.chordTrigger = try c.decodeIfPresent(ChordTriggerParams.self, forKey: .chordTrigger)
        self.midiTransposer = try c.decodeIfPresent(MidiTransposerParams.self, forKey: .midiTransposer)
        self.transpose = try c.decodeIfPresent(Int.self, forKey: .transpose)
        let rawSends = try c.decodeIfPresent([Double].self, forKey: .busSends) ?? []
        self.busSends = Self.normalizeBusSends(rawSends)
        self.lowKey = try c.decodeIfPresent(Int.self, forKey: .lowKey)
        self.highKey = try c.decodeIfPresent(Int.self, forKey: .highKey)
        self.ignoreModWheel = try c.decodeIfPresent(Bool.self, forKey: .ignoreModWheel)
        self.ignorePitchBend = try c.decodeIfPresent(Bool.self, forKey: .ignorePitchBend)
        self.ignoreSustainPedal = try c.decodeIfPresent(Bool.self, forKey: .ignoreSustainPedal)
    }

    public static func normalizeBusSends(_ sends: [Double]) -> [Double] {
        var normalized = Array(sends.prefix(maxBusSends))
        if normalized.count < maxBusSends {
            normalized.append(contentsOf: repeatElement(0.0, count: maxBusSends - normalized.count))
        }
        return normalized
    }

    public static func empty(id: String) -> LivePatchSlot {
        LivePatchSlot(id: id, engineType: .empty)
    }
}

/// Authoritative live audio bus state in `InPraiseDomain`, matching Android v1.4.1 `AudioBusChannel` / `BusMix`.
public struct LivePatchBus: Codable, Equatable, Sendable {
    public static let maxBusSends = 8

    public var id: String
    public var mix: BusMix
    public var tone: ToneParams
    public var arpeggiator: ArpeggiatorParams?
    public var chordTrigger: ChordTriggerParams?
    public var midiTransposer: MidiTransposerParams?
    public var transpose: Int?
    public var sends: [Double]

    public init(
        id: String,
        mix: BusMix = BusMix(),
        tone: ToneParams = ToneParams(),
        arpeggiator: ArpeggiatorParams? = nil,
        chordTrigger: ChordTriggerParams? = nil,
        midiTransposer: MidiTransposerParams? = nil,
        transpose: Int? = nil,
        sends: [Double] = Array(repeating: 0.0, count: LivePatchBus.maxBusSends)
    ) {
        self.id = id
        self.mix = mix
        self.tone = tone
        self.arpeggiator = arpeggiator
        self.chordTrigger = chordTrigger
        self.midiTransposer = midiTransposer
        self.transpose = transpose
        self.sends = Self.normalizeSends(sends)
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.id = try c.decodeIfPresent(String.self, forKey: .id) ?? UUID().uuidString
        self.mix = try c.decodeIfPresent(BusMix.self, forKey: .mix) ?? BusMix()
        self.tone = try c.decodeIfPresent(ToneParams.self, forKey: .tone) ?? ToneParams()
        self.arpeggiator = try c.decodeIfPresent(ArpeggiatorParams.self, forKey: .arpeggiator)
        self.chordTrigger = try c.decodeIfPresent(ChordTriggerParams.self, forKey: .chordTrigger)
        self.midiTransposer = try c.decodeIfPresent(MidiTransposerParams.self, forKey: .midiTransposer)
        self.transpose = try c.decodeIfPresent(Int.self, forKey: .transpose)
        let rawSends = try c.decodeIfPresent([Double].self, forKey: .sends) ?? []
        self.sends = Self.normalizeSends(rawSends)
    }

    public static func normalizeSends(_ sends: [Double]) -> [Double] {
        var normalized = Array(sends.prefix(maxBusSends))
        if normalized.count < maxBusSends {
            normalized.append(contentsOf: repeatElement(0.0, count: maxBusSends - normalized.count))
        }
        return normalized
    }
}

/// Authoritative control-plane live patch state (16 channel slots, 8 buses, solo, master, transpose, modWheel),
/// matching Android v1.4.1 `PatchState`.
public struct LivePatchState: Codable, Equatable, Sendable {
    public static let maxSlots = 16
    public static let maxBuses = 8

    public var slots: [LivePatchSlot]
    public var buses: [LivePatchBus]
    public var soloSlots: Set<Int>
    public var masterVolume: Double
    public var presetVolume: Double?
    public var presetMuted: Bool?
    public var globalTranspose: Int?
    public var modWheel: Int
    public var modWheelMappingState: ModWheelMappingState?

    public init(
        slots: [LivePatchSlot] = LivePatchState.defaultSlots(),
        buses: [LivePatchBus] = LivePatchState.defaultBuses(),
        soloSlots: Set<Int> = [],
        masterVolume: Double = 100.0,
        presetVolume: Double? = nil,
        presetMuted: Bool? = nil,
        globalTranspose: Int? = nil,
        modWheel: Int = 0,
        modWheelMappingState: ModWheelMappingState? = nil
    ) {
        self.slots = Self.normalizeSlots(slots)
        self.buses = Self.normalizeBuses(buses)
        self.soloSlots = soloSlots
        self.masterVolume = masterVolume
        self.presetVolume = presetVolume
        self.presetMuted = presetMuted
        self.globalTranspose = globalTranspose
        self.modWheel = ModWheelUtilities.clamp(modWheel)
        self.modWheelMappingState = modWheelMappingState
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        let rawSlots = try c.decodeIfPresent([LivePatchSlot].self, forKey: .slots) ?? []
        let rawBuses = try c.decodeIfPresent([LivePatchBus].self, forKey: .buses) ?? []
        self.slots = Self.normalizeSlots(rawSlots)
        self.buses = Self.normalizeBuses(rawBuses)
        self.soloSlots = try c.decodeIfPresent(Set<Int>.self, forKey: .soloSlots) ?? []
        self.masterVolume = try c.decodeIfPresent(Double.self, forKey: .masterVolume) ?? 100.0
        self.presetVolume = try c.decodeIfPresent(Double.self, forKey: .presetVolume)
        self.presetMuted = try c.decodeIfPresent(Bool.self, forKey: .presetMuted)
        self.globalTranspose = try c.decodeIfPresent(Int.self, forKey: .globalTranspose)
        let rawWheel = try c.decodeIfPresent(Int.self, forKey: .modWheel) ?? 0
        self.modWheel = ModWheelUtilities.clamp(rawWheel)
        self.modWheelMappingState = try c.decodeIfPresent(ModWheelMappingState.self, forKey: .modWheelMappingState)
    }

    public static func normalizeSlots(_ slots: [LivePatchSlot]) -> [LivePatchSlot] {
        var normalized = Array(slots.prefix(maxSlots))
        while normalized.count < maxSlots {
            normalized.append(LivePatchSlot.empty(id: "slot-\(normalized.count + 1)"))
        }
        return normalized
    }

    public static func normalizeBuses(_ buses: [LivePatchBus]) -> [LivePatchBus] {
        var normalized = Array(buses.prefix(maxBuses))
        while normalized.count < maxBuses {
            normalized.append(LivePatchBus(id: "bus-\(normalized.count + 1)"))
        }
        return normalized
    }

    public static func defaultSlots(count: Int = maxSlots) -> [LivePatchSlot] {
        let clamped = min(max(count, 0), maxSlots)
        return (0..<clamped).map { index in
            LivePatchSlot.empty(id: "slot-\(index + 1)")
        }
    }

    public static func defaultBuses(count: Int = maxBuses) -> [LivePatchBus] {
        let clamped = min(max(count, 0), maxBuses)
        return (0..<clamped).map { index in
            LivePatchBus(id: "bus-\(index + 1)")
        }
    }

    /// Returns solo slot indices that currently refer to non-empty slots within bounds.
    public func activeSoloSlots() -> Set<Int> {
        Set(soloSlots.filter { idx in
            slots.indices.contains(idx) && slots[idx].engineType != .empty
        })
    }
}
