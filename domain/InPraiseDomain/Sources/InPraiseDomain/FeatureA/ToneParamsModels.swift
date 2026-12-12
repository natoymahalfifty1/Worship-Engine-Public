import Foundation

public struct EQParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var low: Double
    public var mid: Double
    public var high: Double
    public var cutOff: Double
    public var highPass: Double

    public init(
        enabled: Bool = true,
        low: Double = 50.0,
        mid: Double = 50.0,
        high: Double = 50.0,
        cutOff: Double = 100.0,
        highPass: Double = 0.0
    ) {
        self.enabled = enabled
        self.low = low
        self.mid = mid
        self.high = high
        self.cutOff = cutOff
        self.highPass = highPass
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.low = try c.decodeIfPresent(Double.self, forKey: .low) ?? 50.0
        self.mid = try c.decodeIfPresent(Double.self, forKey: .mid) ?? 50.0
        self.high = try c.decodeIfPresent(Double.self, forKey: .high) ?? 50.0
        self.cutOff = try c.decodeIfPresent(Double.self, forKey: .cutOff) ?? 100.0
        self.highPass = try c.decodeIfPresent(Double.self, forKey: .highPass) ?? 0.0
    }
}

public struct VelocityPoint: Codable, Equatable, Sendable {
    public var input: Int
    public var output: Int

    public init(input: Int, output: Int) {
        self.input = input
        self.output = output
    }
}

public enum VelocityProfile: String, Codable, CaseIterable, Sendable {
    case linear
    case hard1
    case hard2
    case soft1
    case soft2
    case soft3
    case fullVelocity
    case calibrated
    case custom
    case compressedHard
    case mediumVelocity
    case compressorExpander
    case lowVelo1
    case lowVelo2
    case compressedEndsCut
    case arturiaKeyLabEssentialMk3
    case roland
    case studiologic
}

public struct VelocityCalibration: Codable, Equatable, Sendable {
    public var completed: Bool
    public var soft: Int
    public var light: Int
    public var normal: Int
    public var hard: Int
    public var hardest: Int
    public var anchors: [VelocityPoint]

    private enum CodingKeys: String, CodingKey {
        case completed, isComplete
        case soft, softInput
        case light, lightInput
        case normal, normalInput
        case hard, hardInput
        case hardest, hardestInput
        case anchors
    }

    public init(
        completed: Bool = false,
        soft: Int = 20,
        light: Int = 45,
        normal: Int = 70,
        hard: Int = 95,
        hardest: Int = 120,
        anchors: [VelocityPoint] = []
    ) {
        self.completed = completed
        self.soft = soft
        self.light = light
        self.normal = normal
        self.hard = hard
        self.hardest = hardest
        self.anchors = anchors
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.completed = try c.decodeIfPresent(Bool.self, forKey: .completed)
            ?? c.decodeIfPresent(Bool.self, forKey: .isComplete) ?? false
        self.soft = try c.decodeIfPresent(Int.self, forKey: .soft)
            ?? c.decodeIfPresent(Int.self, forKey: .softInput) ?? 20
        self.light = try c.decodeIfPresent(Int.self, forKey: .light)
            ?? c.decodeIfPresent(Int.self, forKey: .lightInput) ?? 45
        self.normal = try c.decodeIfPresent(Int.self, forKey: .normal)
            ?? c.decodeIfPresent(Int.self, forKey: .normalInput) ?? 70
        self.hard = try c.decodeIfPresent(Int.self, forKey: .hard)
            ?? c.decodeIfPresent(Int.self, forKey: .hardInput) ?? 95
        self.hardest = try c.decodeIfPresent(Int.self, forKey: .hardest)
            ?? c.decodeIfPresent(Int.self, forKey: .hardestInput) ?? 120
        self.anchors = try c.decodeIfPresent([VelocityPoint].self, forKey: .anchors) ?? []
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(completed, forKey: .completed)
        try c.encode(soft, forKey: .soft)
        try c.encode(light, forKey: .light)
        try c.encode(normal, forKey: .normal)
        try c.encode(hard, forKey: .hard)
        try c.encode(hardest, forKey: .hardest)
        try c.encode(anchors, forKey: .anchors)
    }
}

public struct VelocityParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var profile: VelocityProfile?
    public var usesCalibration: Bool
    public var amount: Double
    public var floor: VelocityPoint
    public var shoulder: VelocityPoint
    public var calibrationPoints: [VelocityPoint]
    public var customCurvePoints: [VelocityPoint]?
    public var calibration: VelocityCalibration

    private enum CodingKeys: String, CodingKey {
        case enabled
        case profile
        case usesCalibration
        case amount
        case floor
        case shoulder
        case calibrationPoints
        case customCurvePoints
        case calibration
    }

    public init(
        enabled: Bool = true,
        profile: VelocityProfile? = nil,
        usesCalibration: Bool = false,
        amount: Double = 100.0,
        floor: VelocityPoint = VelocityPoint(input: 42, output: 42),
        shoulder: VelocityPoint = VelocityPoint(input: 85, output: 85),
        calibrationPoints: [VelocityPoint] = [],
        customCurvePoints: [VelocityPoint]? = nil,
        calibration: VelocityCalibration = VelocityCalibration()
    ) {
        self.enabled = enabled
        self.profile = profile
        self.usesCalibration = usesCalibration
        self.amount = amount
        self.floor = floor
        self.shoulder = shoulder
        self.calibrationPoints = calibrationPoints
        self.customCurvePoints = customCurvePoints
        self.calibration = calibration
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.profile = try c.decodeIfPresent(VelocityProfile.self, forKey: .profile)
        self.usesCalibration = try c.decodeIfPresent(Bool.self, forKey: .usesCalibration) ?? false
        self.amount = try c.decodeIfPresent(Double.self, forKey: .amount) ?? 100.0
        self.floor = try c.decodeIfPresent(VelocityPoint.self, forKey: .floor) ?? VelocityPoint(input: 42, output: 42)
        self.shoulder = try c.decodeIfPresent(VelocityPoint.self, forKey: .shoulder) ?? VelocityPoint(input: 85, output: 85)
        self.calibrationPoints = try c.decodeIfPresent([VelocityPoint].self, forKey: .calibrationPoints) ?? []
        self.customCurvePoints = try c.decodeIfPresent([VelocityPoint].self, forKey: .customCurvePoints)
        self.calibration = try c.decodeIfPresent(VelocityCalibration.self, forKey: .calibration) ?? VelocityCalibration()
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(enabled, forKey: .enabled)
        try c.encode(profile, forKey: .profile)
        try c.encode(usesCalibration, forKey: .usesCalibration)
        try c.encode(amount, forKey: .amount)
        try c.encode(floor, forKey: .floor)
        try c.encode(shoulder, forKey: .shoulder)
        try c.encode(calibrationPoints, forKey: .calibrationPoints)
        try c.encode(customCurvePoints, forKey: .customCurvePoints)
        try c.encode(calibration, forKey: .calibration)
    }
}

public enum ChannelEQSlope: Int, Codable, CaseIterable, Sendable {
    case db12 = 12
    case db24 = 24
    case db36 = 36
    case db48 = 48

    public init(from decoder: Decoder) throws {
        let c = try decoder.singleValueContainer()
        if let intVal = try? c.decode(Int.self), let match = ChannelEQSlope(rawValue: intVal) {
            self = match
            return
        }
        if let strVal = try? c.decode(String.self) {
            let trimmed = strVal.lowercased().replacingOccurrences(of: "db", with: "")
            if let intVal = Int(trimmed), let match = ChannelEQSlope(rawValue: intVal) {
                self = match
                return
            }
        }
        self = .db12
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.singleValueContainer()
        try c.encode(rawValue)
    }
}

public struct ChannelEQBandParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var frequency: Double
    public var gainDb: Double
    public var q: Double

    private enum CodingKeys: String, CodingKey {
        case enabled
        case frequency
        case gainDb
        case legacyGain = "gain"
        case q
    }

    public init(enabled: Bool = false, frequency: Double = 1000.0, gainDb: Double = 0.0, q: Double = 1.0) {
        self.enabled = enabled
        self.frequency = frequency
        self.gainDb = gainDb
        self.q = q
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.frequency = try c.decodeIfPresent(Double.self, forKey: .frequency) ?? 1000.0
        self.gainDb = try c.decodeIfPresent(Double.self, forKey: .gainDb)
            ?? c.decodeIfPresent(Double.self, forKey: .legacyGain) ?? 0.0
        self.q = try c.decodeIfPresent(Double.self, forKey: .q) ?? 1.0
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(enabled, forKey: .enabled)
        try c.encode(frequency, forKey: .frequency)
        try c.encode(gainDb, forKey: .gainDb)
        try c.encode(q, forKey: .q)
    }
}

public struct ChannelEQParams: Codable, Equatable, Sendable {
    public static let defaultParametricBands: [ChannelEQBandParams] = [
        ChannelEQBandParams(enabled: false, frequency: 250.0, gainDb: 0.0, q: 1.0),
        ChannelEQBandParams(enabled: false, frequency: 750.0, gainDb: 0.0, q: 1.0),
        ChannelEQBandParams(enabled: false, frequency: 2500.0, gainDb: 0.0, q: 1.0),
        ChannelEQBandParams(enabled: false, frequency: 7000.0, gainDb: 0.0, q: 1.0),
    ]

    public var enabled: Bool
    public var highPass: ChannelEQBandParams
    public var highPassSlope: ChannelEQSlope
    public var lowShelf: ChannelEQBandParams
    public var parametricBands: [ChannelEQBandParams]
    public var highShelf: ChannelEQBandParams
    public var lowPass: ChannelEQBandParams
    public var lowPassSlope: ChannelEQSlope
    public var outputGain: Double

    public init(
        enabled: Bool = false,
        highPass: ChannelEQBandParams = ChannelEQBandParams(enabled: false, frequency: 30.0, gainDb: 0.0, q: 0.71),
        highPassSlope: ChannelEQSlope = .db12,
        lowShelf: ChannelEQBandParams = ChannelEQBandParams(enabled: false, frequency: 100.0, gainDb: 0.0, q: 1.0),
        parametricBands: [ChannelEQBandParams] = ChannelEQParams.defaultParametricBands,
        highShelf: ChannelEQBandParams = ChannelEQBandParams(enabled: false, frequency: 10000.0, gainDb: 0.0, q: 1.0),
        lowPass: ChannelEQBandParams = ChannelEQBandParams(enabled: false, frequency: 20000.0, gainDb: 0.0, q: 0.71),
        lowPassSlope: ChannelEQSlope = .db12,
        outputGain: Double = 0.0
    ) {
        self.enabled = enabled
        self.highPass = highPass
        self.highPassSlope = highPassSlope
        self.lowShelf = lowShelf
        self.parametricBands = parametricBands
        self.highShelf = highShelf
        self.lowPass = lowPass
        self.lowPassSlope = lowPassSlope
        self.outputGain = outputGain
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.highPass = try c.decodeIfPresent(ChannelEQBandParams.self, forKey: .highPass)
            ?? ChannelEQBandParams(enabled: false, frequency: 30.0, gainDb: 0.0, q: 0.71)
        self.highPassSlope = try c.decodeIfPresent(ChannelEQSlope.self, forKey: .highPassSlope) ?? .db12
        self.lowShelf = try c.decodeIfPresent(ChannelEQBandParams.self, forKey: .lowShelf)
            ?? ChannelEQBandParams(enabled: false, frequency: 100.0, gainDb: 0.0, q: 1.0)
        self.parametricBands = try c.decodeIfPresent([ChannelEQBandParams].self, forKey: .parametricBands)
            ?? Self.defaultParametricBands
        self.highShelf = try c.decodeIfPresent(ChannelEQBandParams.self, forKey: .highShelf)
            ?? ChannelEQBandParams(enabled: false, frequency: 10000.0, gainDb: 0.0, q: 1.0)
        self.lowPass = try c.decodeIfPresent(ChannelEQBandParams.self, forKey: .lowPass)
            ?? ChannelEQBandParams(enabled: false, frequency: 20000.0, gainDb: 0.0, q: 0.71)
        self.lowPassSlope = try c.decodeIfPresent(ChannelEQSlope.self, forKey: .lowPassSlope) ?? .db12
        self.outputGain = try c.decodeIfPresent(Double.self, forKey: .outputGain) ?? 0.0
    }
}

public struct CompressorParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var threshold: Double
    public var ratio: Double
    public var mix: Double
    public var inputGain: Double
    public var outputGain: Double

    public init(enabled: Bool = false, threshold: Double = 55.0, ratio: Double = 38.0, mix: Double = 100.0, inputGain: Double = 50.0, outputGain: Double = 50.0) {
        self.enabled = enabled
        self.threshold = threshold
        self.ratio = ratio
        self.mix = mix
        self.inputGain = inputGain
        self.outputGain = outputGain
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.threshold = try c.decodeIfPresent(Double.self, forKey: .threshold) ?? 55.0
        self.ratio = try c.decodeIfPresent(Double.self, forKey: .ratio) ?? 38.0
        self.mix = try c.decodeIfPresent(Double.self, forKey: .mix) ?? 100.0
        self.inputGain = try c.decodeIfPresent(Double.self, forKey: .inputGain) ?? 50.0
        self.outputGain = try c.decodeIfPresent(Double.self, forKey: .outputGain) ?? 50.0
    }
}

public struct VintageCompressParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var threshold: Double
    public var ratio: Double
    public var attack: Double
    public var release: Double
    public var knee: Double
    public var makeup: Double
    public var mix: Double
    public var color: Double
    public var autoGain: Bool

    public init(enabled: Bool = false, threshold: Double = 60.0, ratio: Double = 37.0, attack: Double = 50.0, release: Double = 50.0, knee: Double = 15.0, makeup: Double = 50.0, mix: Double = 100.0, color: Double = 30.0, autoGain: Bool = true) {
        self.enabled = enabled
        self.threshold = threshold
        self.ratio = ratio
        self.attack = attack
        self.release = release
        self.knee = knee
        self.makeup = makeup
        self.mix = mix
        self.color = color
        self.autoGain = autoGain
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.threshold = try c.decodeIfPresent(Double.self, forKey: .threshold) ?? 60.0
        self.ratio = try c.decodeIfPresent(Double.self, forKey: .ratio) ?? 37.0
        self.attack = try c.decodeIfPresent(Double.self, forKey: .attack) ?? 50.0
        self.release = try c.decodeIfPresent(Double.self, forKey: .release) ?? 50.0
        self.knee = try c.decodeIfPresent(Double.self, forKey: .knee) ?? 15.0
        self.makeup = try c.decodeIfPresent(Double.self, forKey: .makeup) ?? 50.0
        self.mix = try c.decodeIfPresent(Double.self, forKey: .mix) ?? 100.0
        self.color = try c.decodeIfPresent(Double.self, forKey: .color) ?? 30.0
        self.autoGain = try c.decodeIfPresent(Bool.self, forKey: .autoGain) ?? true
    }
}

public struct GainEffectParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var gainDb: Double

    public init(enabled: Bool = false, gainDb: Double = 0.0) {
        self.enabled = enabled
        self.gainDb = gainDb
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.gainDb = try c.decodeIfPresent(Double.self, forKey: .gainDb) ?? 0.0
    }
}

public enum BitCrusherClipMode: String, Codable, CaseIterable, Sendable {
    case clip
    case wrap
    case fold
}

public struct BitCrusherParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var drive: Double
    public var clipLevel: Double
    public var clipMode: BitCrusherClipMode
    public var resolution: Int
    public var downsampling: Int
    public var mix: Double

    public init(enabled: Bool = false, drive: Double = 3.0, clipLevel: Double = 0.0, clipMode: BitCrusherClipMode = .clip, resolution: Int = 8, downsampling: Int = 1, mix: Double = 100.0) {
        self.enabled = enabled
        self.drive = drive
        self.clipLevel = clipLevel
        self.clipMode = clipMode
        self.resolution = resolution
        self.downsampling = downsampling
        self.mix = mix
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.drive = try c.decodeIfPresent(Double.self, forKey: .drive) ?? 3.0
        self.clipLevel = try c.decodeIfPresent(Double.self, forKey: .clipLevel) ?? 0.0
        self.clipMode = try c.decodeIfPresent(BitCrusherClipMode.self, forKey: .clipMode) ?? .clip
        self.resolution = try c.decodeIfPresent(Int.self, forKey: .resolution) ?? 8
        self.downsampling = try c.decodeIfPresent(Int.self, forKey: .downsampling) ?? 1
        self.mix = try c.decodeIfPresent(Double.self, forKey: .mix) ?? 100.0
    }
}

public enum PitchStereoLink: String, Codable, CaseIterable, Sendable {
    case normal
    case invert
}

public struct PitchShifterParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var semitones: Double
    public var cents: Double
    public var mix: Double
    public var stereoLink: PitchStereoLink
    public var latencyComp: Bool

    public init(enabled: Bool = false, semitones: Double = 0.0, cents: Double = 0.0, mix: Double = 100.0, stereoLink: PitchStereoLink = .normal, latencyComp: Bool = false) {
        self.enabled = enabled
        self.semitones = semitones
        self.cents = cents
        self.mix = mix
        self.stereoLink = stereoLink
        self.latencyComp = latencyComp
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.semitones = try c.decodeIfPresent(Double.self, forKey: .semitones) ?? 0.0
        self.cents = try c.decodeIfPresent(Double.self, forKey: .cents) ?? 0.0
        self.mix = try c.decodeIfPresent(Double.self, forKey: .mix) ?? 100.0
        self.stereoLink = try c.decodeIfPresent(PitchStereoLink.self, forKey: .stereoLink) ?? .normal
        self.latencyComp = try c.decodeIfPresent(Bool.self, forKey: .latencyComp) ?? false
    }
}

public struct ChorusParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var rate: Double
    public var depth: Double
    public var dry: Double
    public var wet: Double

    public init(enabled: Bool = false, rate: Double = 22.0, depth: Double = 35.0, dry: Double = 88.0, wet: Double = 47.0) {
        self.enabled = enabled
        self.rate = rate
        self.depth = depth
        self.dry = dry
        self.wet = wet
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.rate = try c.decodeIfPresent(Double.self, forKey: .rate) ?? 22.0
        self.depth = try c.decodeIfPresent(Double.self, forKey: .depth) ?? 35.0
        self.dry = try c.decodeIfPresent(Double.self, forKey: .dry) ?? 88.0
        self.wet = try c.decodeIfPresent(Double.self, forKey: .wet) ?? 47.0
    }
}

public enum NoteDivision: String, Codable, CaseIterable, Sendable {
    case whole
    case half
    case dottedQuarter
    case quarter
    case dottedEighth
    case eighth
    case eighthTriplet
    case dottedSixteenth
    case sixteenth
    case sixteenthTriplet
    case thirtySecond
}

public enum TremoloShape: String, Codable, CaseIterable, Sendable {
    case sine
    case square
}

public struct TremoloParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var note: NoteDivision
    public var depth: Double
    public var shape: TremoloShape
    public var stereo: Bool
    public var mix: Double

    public init(enabled: Bool = false, note: NoteDivision = .eighth, depth: Double = 55.0, shape: TremoloShape = .sine, stereo: Bool = false, mix: Double = 100.0) {
        self.enabled = enabled
        self.note = note
        self.depth = depth
        self.shape = shape
        self.stereo = stereo
        self.mix = mix
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.note = try c.decodeIfPresent(NoteDivision.self, forKey: .note) ?? .eighth
        self.depth = try c.decodeIfPresent(Double.self, forKey: .depth) ?? 55.0
        self.shape = try c.decodeIfPresent(TremoloShape.self, forKey: .shape) ?? .sine
        self.stereo = try c.decodeIfPresent(Bool.self, forKey: .stereo) ?? false
        self.mix = try c.decodeIfPresent(Double.self, forKey: .mix) ?? 100.0
    }
}

public enum SynthFilterType: String, Codable, CaseIterable, Sendable {
    case lowPass
    case bandPass
    case highPass
    case bandReject
    case peak
}

public enum NoiseType: String, Codable, CaseIterable, Sendable {
    case white
    case brightWhite
    case pink
    case brown
}

public enum PulseWaveform: String, Codable, CaseIterable, Sendable {
    case sine
    case triangle
    case sawDown
    case random
}

public enum PulseNote: String, Codable, CaseIterable, Sendable {
    case thirtySecondTriplet
    case thirtySecond
    case sixteenthTriplet
    case sixteenth
    case eighthTriplet
    case eighth
    case quarterTriplet
    case dottedEighth
    case quarter
    case fiveSixteenths
    case halfTriplet
    case dottedQuarter
    case half
    case dottedHalf
    case whole
    case dottedWhole
    case twoBars
    case threeBars
    case fourBars
    case sixBars
    case eightBars
}

public struct PulseParams: Codable, Equatable, Sendable {
    /// `PulseParams.Companion.rateKnob(1.0)` from Smali.
    public static let defaultRate: Double = (log(1.0 / 0.06) * 100.0) / log(1333.3333333333335)

    public var enabled: Bool
    public var amount: Double
    public var sync: Bool
    public var rate: Double
    public var note: PulseNote
    public var phase: Double
    public var spinMode: Bool
    public var spin: Double
    public var offset: Double
    public var shape: Double
    public var waveform: PulseWaveform
    public var invert: Bool
    public var width: Double
    public var cutoff: Double
    public var filterType: SynthFilterType
    public var filterSlope: Int
    public var resonance: Double
    public var noise: Bool
    public var noiseType: NoiseType
    public var noiseLevel: Double
    public var noisePitch: Double
    public var noisePan: Double

    public init(
        enabled: Bool = false,
        amount: Double = 50.0,
        sync: Bool = true,
        rate: Double = PulseParams.defaultRate,
        note: PulseNote = .sixteenth,
        phase: Double = 0.0,
        spinMode: Bool = false,
        spin: Double = 0.0,
        offset: Double = 0.0,
        shape: Double = 0.0,
        waveform: PulseWaveform = .sawDown,
        invert: Bool = false,
        width: Double = 50.0,
        cutoff: Double = 100.0,
        filterType: SynthFilterType = .lowPass,
        filterSlope: Int = 12,
        resonance: Double = 0.0,
        noise: Bool = false,
        noiseType: NoiseType = .white,
        noiseLevel: Double = 50.0,
        noisePitch: Double = 50.0,
        noisePan: Double = 0.0
    ) {
        self.enabled = enabled
        self.amount = amount
        self.sync = sync
        self.rate = rate
        self.note = note
        self.phase = phase
        self.spinMode = spinMode
        self.spin = spin
        self.offset = offset
        self.shape = shape
        self.waveform = waveform
        self.invert = invert
        self.width = width
        self.cutoff = cutoff
        self.filterType = filterType
        self.filterSlope = filterSlope
        self.resonance = resonance
        self.noise = noise
        self.noiseType = noiseType
        self.noiseLevel = noiseLevel
        self.noisePitch = noisePitch
        self.noisePan = noisePan
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.amount = try c.decodeIfPresent(Double.self, forKey: .amount) ?? 50.0
        self.sync = try c.decodeIfPresent(Bool.self, forKey: .sync) ?? true
        self.rate = try c.decodeIfPresent(Double.self, forKey: .rate) ?? Self.defaultRate
        self.note = try c.decodeIfPresent(PulseNote.self, forKey: .note) ?? .sixteenth
        self.phase = try c.decodeIfPresent(Double.self, forKey: .phase) ?? 0.0
        self.spinMode = try c.decodeIfPresent(Bool.self, forKey: .spinMode) ?? false
        self.spin = try c.decodeIfPresent(Double.self, forKey: .spin) ?? 0.0
        self.offset = try c.decodeIfPresent(Double.self, forKey: .offset) ?? 0.0
        self.shape = try c.decodeIfPresent(Double.self, forKey: .shape) ?? 0.0
        self.waveform = try c.decodeIfPresent(PulseWaveform.self, forKey: .waveform) ?? .sawDown
        self.invert = try c.decodeIfPresent(Bool.self, forKey: .invert) ?? false
        self.width = try c.decodeIfPresent(Double.self, forKey: .width) ?? 50.0
        self.cutoff = try c.decodeIfPresent(Double.self, forKey: .cutoff) ?? 100.0
        self.filterType = try c.decodeIfPresent(SynthFilterType.self, forKey: .filterType) ?? .lowPass
        self.filterSlope = try c.decodeIfPresent(Int.self, forKey: .filterSlope) ?? 12
        self.resonance = try c.decodeIfPresent(Double.self, forKey: .resonance) ?? 0.0
        self.noise = try c.decodeIfPresent(Bool.self, forKey: .noise) ?? false
        self.noiseType = try c.decodeIfPresent(NoiseType.self, forKey: .noiseType) ?? .white
        self.noiseLevel = try c.decodeIfPresent(Double.self, forKey: .noiseLevel) ?? 50.0
        self.noisePitch = try c.decodeIfPresent(Double.self, forKey: .noisePitch) ?? 50.0
        self.noisePan = try c.decodeIfPresent(Double.self, forKey: .noisePan) ?? 0.0
    }
}

public struct EchoDelayParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var note: NoteDivision
    public var feedback: Double
    public var color: Double
    public var dry: Double
    public var wet: Double

    public init(enabled: Bool = false, note: NoteDivision = .eighth, feedback: Double = 35.0, color: Double = 50.0, dry: Double = 80.0, wet: Double = 20.0) {
        self.enabled = enabled
        self.note = note
        self.feedback = feedback
        self.color = color
        self.dry = dry
        self.wet = wet
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.note = try c.decodeIfPresent(NoteDivision.self, forKey: .note) ?? .eighth
        self.feedback = try c.decodeIfPresent(Double.self, forKey: .feedback) ?? 35.0
        self.color = try c.decodeIfPresent(Double.self, forKey: .color) ?? 50.0
        self.dry = try c.decodeIfPresent(Double.self, forKey: .dry) ?? 80.0
        self.wet = try c.decodeIfPresent(Double.self, forKey: .wet) ?? 20.0
    }
}

public struct ReverbParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var loCut: Double
    public var size: Double
    public var reflectivity: Double
    public var dry: Double
    public var wet: Double

    public init(enabled: Bool = true, loCut: Double = 37.5, size: Double = 55.0, reflectivity: Double = 20.0, dry: Double = 90.0, wet: Double = 24.0) {
        self.enabled = enabled
        self.loCut = loCut
        self.size = size
        self.reflectivity = reflectivity
        self.dry = dry
        self.wet = wet
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? true
        self.loCut = try c.decodeIfPresent(Double.self, forKey: .loCut) ?? 37.5
        self.size = try c.decodeIfPresent(Double.self, forKey: .size) ?? 55.0
        self.reflectivity = try c.decodeIfPresent(Double.self, forKey: .reflectivity) ?? 20.0
        self.dry = try c.decodeIfPresent(Double.self, forKey: .dry) ?? 90.0
        self.wet = try c.decodeIfPresent(Double.self, forKey: .wet) ?? 24.0
    }
}

public struct BigReverbParams: Codable, Equatable, Sendable {
    /// Default decay curve value (`pow(0.30107526881720426, 0.6896551724137931) * 100.0`).
    public static let defaultDecay: Double = pow(0.30107526881720426, 0.6896551724137931) * 100.0

    public var enabled: Bool
    public var size: Double
    public var style: String?
    public var decay: Double
    public var preDelay: Double
    public var tone: Double
    public var diffusion: Double
    public var lowEnd: Double
    public var loCut: Double
    public var dry: Double
    public var wet: Double
    public var shimmerAmount: Double
    public var shimmerRegeneration: Double

    private enum CodingKeys: String, CodingKey {
        case enabled
        case size
        case style
        case decay
        case preDelay
        case tone
        case diffusion
        case lowEnd
        case loCut
        case dry
        case wet
        case shimmerAmount
        case shimmerRegeneration
    }

    public init(
        enabled: Bool = false,
        size: Double = 70.0,
        style: String? = nil,
        decay: Double = BigReverbParams.defaultDecay,
        preDelay: Double = 12.0,
        tone: Double = 58.0,
        diffusion: Double = 80.0,
        lowEnd: Double = 46.0,
        loCut: Double = 30.0,
        dry: Double = 90.0,
        wet: Double = 30.0,
        shimmerAmount: Double = 38.0,
        shimmerRegeneration: Double = 46.0
    ) {
        self.enabled = enabled
        self.size = size
        self.style = style
        self.decay = decay
        self.preDelay = preDelay
        self.tone = tone
        self.diffusion = diffusion
        self.lowEnd = lowEnd
        self.loCut = loCut
        self.dry = dry
        self.wet = wet
        self.shimmerAmount = shimmerAmount
        self.shimmerRegeneration = shimmerRegeneration
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        let decodedStyle = try c.decodeIfPresent(String.self, forKey: .style)
        self.style = decodedStyle
        if let decodedSize = try c.decodeIfPresent(Double.self, forKey: .size) {
            self.size = decodedSize
        } else if decodedStyle == "Shimmer" {
            self.size = 62.0
        } else {
            self.size = 70.0
        }
        self.decay = try c.decodeIfPresent(Double.self, forKey: .decay) ?? Self.defaultDecay
        self.preDelay = try c.decodeIfPresent(Double.self, forKey: .preDelay) ?? 12.0
        self.tone = try c.decodeIfPresent(Double.self, forKey: .tone) ?? 58.0
        self.diffusion = try c.decodeIfPresent(Double.self, forKey: .diffusion) ?? 80.0
        self.lowEnd = try c.decodeIfPresent(Double.self, forKey: .lowEnd) ?? 46.0
        self.loCut = try c.decodeIfPresent(Double.self, forKey: .loCut) ?? 30.0
        self.dry = try c.decodeIfPresent(Double.self, forKey: .dry) ?? 90.0
        self.wet = try c.decodeIfPresent(Double.self, forKey: .wet) ?? 30.0
        self.shimmerAmount = try c.decodeIfPresent(Double.self, forKey: .shimmerAmount) ?? 38.0
        self.shimmerRegeneration = try c.decodeIfPresent(Double.self, forKey: .shimmerRegeneration) ?? 46.0
    }

    public func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(enabled, forKey: .enabled)
        try c.encode(size, forKey: .size)
        try c.encode(style, forKey: .style)
        try c.encode(decay, forKey: .decay)
        try c.encode(preDelay, forKey: .preDelay)
        try c.encode(tone, forKey: .tone)
        try c.encode(diffusion, forKey: .diffusion)
        try c.encode(lowEnd, forKey: .lowEnd)
        try c.encode(loCut, forKey: .loCut)
        try c.encode(dry, forKey: .dry)
        try c.encode(wet, forKey: .wet)
        try c.encode(shimmerAmount, forKey: .shimmerAmount)
        try c.encode(shimmerRegeneration, forKey: .shimmerRegeneration)
    }
}

public struct ShimmerVerbParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var preDelay: Double
    public var loCut: Double
    public var shimmer: Double
    public var dry: Double
    public var wet: Double

    public init(enabled: Bool = false, preDelay: Double = 0.0, loCut: Double = 37.5, shimmer: Double = 15.0, dry: Double = 100.0, wet: Double = 45.0) {
        self.enabled = enabled
        self.preDelay = preDelay
        self.loCut = loCut
        self.shimmer = shimmer
        self.dry = dry
        self.wet = wet
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.preDelay = try c.decodeIfPresent(Double.self, forKey: .preDelay) ?? 0.0
        self.loCut = try c.decodeIfPresent(Double.self, forKey: .loCut) ?? 37.5
        self.shimmer = try c.decodeIfPresent(Double.self, forKey: .shimmer) ?? 15.0
        self.dry = try c.decodeIfPresent(Double.self, forKey: .dry) ?? 100.0
        self.wet = try c.decodeIfPresent(Double.self, forKey: .wet) ?? 45.0
    }
}

public enum AmbientVerbStyle: String, Codable, CaseIterable, Sendable {
    case Cathedral
    case Nebula
    case Abyss
    case Elysium
}

public struct AmbientVerbParams: Codable, Equatable, Sendable {
    public var enabled: Bool
    public var style: AmbientVerbStyle
    public var decay: Double
    public var size: Double
    public var preDelay: Double
    public var modulation: Double
    public var diffusion: Double
    public var tone: Double
    public var loCut: Double
    public var dry: Double
    public var wet: Double

    public init(
        enabled: Bool = false,
        style: AmbientVerbStyle = .Cathedral,
        decay: Double = 65.0,
        size: Double = 60.0,
        preDelay: Double = 12.0,
        modulation: Double = 45.0,
        diffusion: Double = 70.0,
        tone: Double = 55.0,
        loCut: Double = 25.0,
        dry: Double = 100.0,
        wet: Double = 40.0
    ) {
        self.enabled = enabled
        self.style = style
        self.decay = decay
        self.size = size
        self.preDelay = preDelay
        self.modulation = modulation
        self.diffusion = diffusion
        self.tone = tone
        self.loCut = loCut
        self.dry = dry
        self.wet = wet
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.enabled = try c.decodeIfPresent(Bool.self, forKey: .enabled) ?? false
        self.style = try c.decodeIfPresent(AmbientVerbStyle.self, forKey: .style) ?? .Cathedral
        self.decay = try c.decodeIfPresent(Double.self, forKey: .decay) ?? 65.0
        self.size = try c.decodeIfPresent(Double.self, forKey: .size) ?? 60.0
        self.preDelay = try c.decodeIfPresent(Double.self, forKey: .preDelay) ?? 12.0
        self.modulation = try c.decodeIfPresent(Double.self, forKey: .modulation) ?? 45.0
        self.diffusion = try c.decodeIfPresent(Double.self, forKey: .diffusion) ?? 70.0
        self.tone = try c.decodeIfPresent(Double.self, forKey: .tone) ?? 55.0
        self.loCut = try c.decodeIfPresent(Double.self, forKey: .loCut) ?? 25.0
        self.dry = try c.decodeIfPresent(Double.self, forKey: .dry) ?? 100.0
        self.wet = try c.decodeIfPresent(Double.self, forKey: .wet) ?? 40.0
    }
}

public struct ToneParams: Codable, Equatable, Sendable {
    public var eq: EQParams
    public var velocity: VelocityParams
    public var channelEQ: ChannelEQParams
    public var additionalChannelEQs: [ChannelEQParams]
    public var compressor: CompressorParams
    public var vintageCompress: VintageCompressParams
    public var gain: GainEffectParams
    public var bitCrusher: BitCrusherParams
    public var pitchShifter: PitchShifterParams
    public var chorus: ChorusParams
    public var tremolo: TremoloParams
    public var pulse: PulseParams
    public var echoDelay: EchoDelayParams
    public var reverb: ReverbParams
    public var bigReverb: BigReverbParams
    public var shimmerVerb: ShimmerVerbParams
    public var ambientVerb: AmbientVerbParams

    public init(
        eq: EQParams = EQParams(),
        velocity: VelocityParams = VelocityParams(),
        channelEQ: ChannelEQParams = ChannelEQParams(),
        additionalChannelEQs: [ChannelEQParams] = [],
        compressor: CompressorParams = CompressorParams(),
        vintageCompress: VintageCompressParams = VintageCompressParams(),
        gain: GainEffectParams = GainEffectParams(),
        bitCrusher: BitCrusherParams = BitCrusherParams(),
        pitchShifter: PitchShifterParams = PitchShifterParams(),
        chorus: ChorusParams = ChorusParams(),
        tremolo: TremoloParams = TremoloParams(),
        pulse: PulseParams = PulseParams(),
        echoDelay: EchoDelayParams = EchoDelayParams(),
        reverb: ReverbParams = ReverbParams(),
        bigReverb: BigReverbParams = BigReverbParams(),
        shimmerVerb: ShimmerVerbParams = ShimmerVerbParams(),
        ambientVerb: AmbientVerbParams = AmbientVerbParams()
    ) {
        self.eq = eq
        self.velocity = velocity
        self.channelEQ = channelEQ
        self.additionalChannelEQs = additionalChannelEQs
        self.compressor = compressor
        self.vintageCompress = vintageCompress
        self.gain = gain
        self.bitCrusher = bitCrusher
        self.pitchShifter = pitchShifter
        self.chorus = chorus
        self.tremolo = tremolo
        self.pulse = pulse
        self.echoDelay = echoDelay
        self.reverb = reverb
        self.bigReverb = bigReverb
        self.shimmerVerb = shimmerVerb
        self.ambientVerb = ambientVerb
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.eq = try c.decodeIfPresent(EQParams.self, forKey: .eq) ?? EQParams()
        self.velocity = try c.decodeIfPresent(VelocityParams.self, forKey: .velocity) ?? VelocityParams()
        self.channelEQ = try c.decodeIfPresent(ChannelEQParams.self, forKey: .channelEQ) ?? ChannelEQParams()
        self.additionalChannelEQs = try c.decodeIfPresent([ChannelEQParams].self, forKey: .additionalChannelEQs) ?? []
        self.compressor = try c.decodeIfPresent(CompressorParams.self, forKey: .compressor) ?? CompressorParams()
        self.vintageCompress = try c.decodeIfPresent(VintageCompressParams.self, forKey: .vintageCompress) ?? VintageCompressParams()
        self.gain = try c.decodeIfPresent(GainEffectParams.self, forKey: .gain) ?? GainEffectParams()
        self.bitCrusher = try c.decodeIfPresent(BitCrusherParams.self, forKey: .bitCrusher) ?? BitCrusherParams()
        self.pitchShifter = try c.decodeIfPresent(PitchShifterParams.self, forKey: .pitchShifter) ?? PitchShifterParams()
        self.chorus = try c.decodeIfPresent(ChorusParams.self, forKey: .chorus) ?? ChorusParams()
        self.tremolo = try c.decodeIfPresent(TremoloParams.self, forKey: .tremolo) ?? TremoloParams()
        self.pulse = try c.decodeIfPresent(PulseParams.self, forKey: .pulse) ?? PulseParams()
        self.echoDelay = try c.decodeIfPresent(EchoDelayParams.self, forKey: .echoDelay) ?? EchoDelayParams()
        self.reverb = try c.decodeIfPresent(ReverbParams.self, forKey: .reverb) ?? ReverbParams()
        self.bigReverb = try c.decodeIfPresent(BigReverbParams.self, forKey: .bigReverb) ?? BigReverbParams()
        self.shimmerVerb = try c.decodeIfPresent(ShimmerVerbParams.self, forKey: .shimmerVerb) ?? ShimmerVerbParams()
        self.ambientVerb = try c.decodeIfPresent(AmbientVerbParams.self, forKey: .ambientVerb) ?? AmbientVerbParams()
    }
}
