import Foundation

/// Exact port of Android v1.4.1 `ui/LogicFaderMapping.volume(F)D` (`LogicFaderMapping.smali:258-430`).
public enum LogicFaderMapping {
    /// Maps normalized fader position `0.0...1.0` to volume percentage `0.0...200.0`.
    /// - `position` is clamped to `[0.0, 1.0]` (`NaN` maps safely to `0.0`).
    /// - `clamped <= 0.002` returns `0.0`.
    /// - `0.002 < clamped <= 0.2`: `db = -60.0 + (clamped / 0.2) * 40.0`.
    /// - `0.2 < clamped <= 1.0`: `db = -20.0 + ((clamped - 0.2) / 0.8) * 26.0`.
    /// - Output: `clamp(pow(10.0, db / 20.0) * 100.0, 0.0, 200.0)`.
    public static func volume(_ position: Float) -> Double {
        if position.isNaN {
            return 0.0
        }
        let clamped = min(max(position, 0.0), 1.0)
        if clamped <= 0.002 {
            return 0.0
        }
        let clampedDouble = Double(clamped)
        let db: Double
        if clamped <= 0.2 {
            db = -60.0 + (clampedDouble / 0.2) * 40.0
        } else {
            db = -20.0 + ((clampedDouble - 0.2) / 0.8) * 26.0
        }
        let linear = pow(10.0, db / 20.0) * 100.0
        return min(max(linear, 0.0), 200.0)
    }
}

/// Exact 87-case mirror of Android v1.4.1 `ChannelQuickControlParameter`
/// (`ChannelQuickControlParameter.smali`, `@SerialName` raw values lines 2588-2932).
public enum ChannelQuickControlParameter: String, Codable, CaseIterable, Sendable {
    case channelGain = "channelGain"
    case channelPan = "channelPan"
    case equalizerLow = "equalizerLow"
    case equalizerMid = "equalizerMid"
    case equalizerHigh = "equalizerHigh"
    case toneCutoff = "toneCutoff"
    case toneHighPass = "toneHighPass"
    case compressorThreshold = "compressorThreshold"
    case compressorAmount = "compressorAmount"
    case compressorMix = "compressorMix"
    case compressorInputGain = "compressorInputGain"
    case compressorMakeupGain = "compressorMakeupGain"
    case gainEffect = "gainEffect"
    case bitCrusherDrive = "bitCrusherDrive"
    case bitCrusherClipLevel = "bitCrusherClipLevel"
    case bitCrusherResolution = "bitCrusherResolution"
    case bitCrusherDownsampling = "bitCrusherDownsampling"
    case bitCrusherMix = "bitCrusherMix"
    case pitchShifterSemitones = "pitchShifterSemitones"
    case pitchShifterCents = "pitchShifterCents"
    case pitchShifterMix = "pitchShifterMix"
    case chorusRate = "chorusRate"
    case chorusDepth = "chorusDepth"
    case chorusMix = "chorusMix"
    case echoDelayTime = "echoDelayTime"
    case echoDelayFeedback = "echoDelayFeedback"
    case echoDelayColor = "echoDelayColor"
    case echoDelayDry = "echoDelayDry"
    case echoDelayWet = "echoDelayWet"
    case reverbLoCut = "reverbLoCut"
    case reverbReflectivity = "reverbReflectivity"
    case reverbSize = "reverbSize"
    case reverbDry = "reverbDry"
    case reverbWet = "reverbWet"
    case bigReverbPreDelay = "bigReverbPreDelay"
    case bigReverbDecay = "bigReverbDecay"
    case bigReverbSize = "bigReverbSize"
    case bigReverbDiffusion = "bigReverbDiffusion"
    case bigReverbLoCut = "bigReverbLoCut"
    case bigReverbTone = "bigReverbTone"
    case bigReverbLowEnd = "bigReverbLowEnd"
    case bigReverbShimmerAmount = "bigReverbShimmerAmount"
    case bigReverbShimmerRegeneration = "bigReverbShimmerRegeneration"
    case bigReverbWet = "bigReverbWet"
    case shimmerVerbPreDelay = "shimmerVerbPreDelay"
    case shimmerVerbLoCut = "shimmerVerbLoCut"
    case shimmerVerbShimmer = "shimmerVerbShimmer"
    case shimmerVerbDry = "shimmerVerbDry"
    case shimmerVerbWet = "shimmerVerbWet"
    case ambientVerbPreDelay = "ambientVerbPreDelay"
    case ambientVerbDecay = "ambientVerbDecay"
    case ambientVerbSize = "ambientVerbSize"
    case ambientVerbModulation = "ambientVerbModulation"
    case ambientVerbDiffusion = "ambientVerbDiffusion"
    case ambientVerbTone = "ambientVerbTone"
    case ambientVerbLoCut = "ambientVerbLoCut"
    case ambientVerbDry = "ambientVerbDry"
    case ambientVerbWet = "ambientVerbWet"
    case tremoloRate = "tremoloRate"
    case tremoloDepth = "tremoloDepth"
    case tremoloMix = "tremoloMix"
    case channelEQHighPass = "channelEQHighPass"
    case channelEQLowShelf = "channelEQLowShelf"
    case channelEQHighShelf = "channelEQHighShelf"
    case channelEQLowPass = "channelEQLowPass"
    case channelEQOutput = "channelEQOutput"
    case vintageCompressThreshold = "vintageCompressThreshold"
    case vintageCompressRatio = "vintageCompressRatio"
    case vintageCompressAttack = "vintageCompressAttack"
    case vintageCompressRelease = "vintageCompressRelease"
    case vintageCompressMakeup = "vintageCompressMakeup"
    case vintageCompressMix = "vintageCompressMix"
    case vintageCompressColor = "vintageCompressColor"
    case pulseAmount = "pulseAmount"
    case pulseRate = "pulseRate"
    case pulsePhase = "pulsePhase"
    case pulseSpin = "pulseSpin"
    case pulseOffset = "pulseOffset"
    case pulseShape = "pulseShape"
    case pulseWidth = "pulseWidth"
    case pulseCutoff = "pulseCutoff"
    case pulseResonance = "pulseResonance"
    case vintageCompressKnee = "vintageCompressKnee"
    case bigReverbDry = "bigReverbDry"
    case pulseNoiseLevel = "pulseNoiseLevel"
    case pulseNoisePitch = "pulseNoisePitch"
    case pulseNoisePan = "pulseNoisePan"

    /// Mirrors `ChannelQuickControlParameter.isChannelOnly()` (`ChannelQuickControlParameter.smali:3836-3904`).
    /// True for all `ShimmerVerb*` and `AmbientVerb*` parameters.
    public var isChannelOnly: Bool {
        rawValue.hasPrefix("shimmerVerb") || rawValue.hasPrefix("ambientVerb")
    }

    /// Mirrors `ModWheelControlsKt.isBusParameter` (`ModWheelControlsKt.smali:10462-10514`).
    /// Excludes `channelGain`, `channelPan`, and all `isChannelOnly` parameters.
    public var isBusParameter: Bool {
        !isChannelOnly && self != .channelGain && self != .channelPan
    }
}

/// Mirrors Android v1.4.1 `ModWheelControlFlags` (`ModWheelControlFlags.smali`).
public struct ModWheelControlFlags: Equatable, Sendable {
    public var slots: Set<Int>
    public var busMix: Bool
    public var buses: Bool
    public var busEffects: Set<Int>
    public var master: Bool

    public init(
        slots: Set<Int> = [],
        busMix: Bool = false,
        buses: Bool = false,
        busEffects: Set<Int> = [],
        master: Bool = false
    ) {
        self.slots = slots
        self.busMix = busMix
        self.buses = buses
        self.busEffects = busEffects
        self.master = master
    }

    public var isEmpty: Bool {
        slots.isEmpty && !busMix && !buses && busEffects.isEmpty && !master
    }

    public mutating func formUnion(_ other: ModWheelControlFlags) {
        slots.formUnion(other.slots)
        busMix = busMix || other.busMix
        buses = buses || other.buses
        busEffects.formUnion(other.busEffects)
        master = master || other.master
    }

    /// Converts control flags into the minimal `PatchUpdateFlags` needed by `PatchRuntimeOutput`.
    /// Note: callers may refine further (e.g., mix vs tone); here:
    /// - `master == true` inserts `.master`
    /// - `busMix == true` inserts `.levels`
    /// - `!busEffects.isEmpty` inserts `.audioEffects`
    /// - `!slots.isEmpty` inserts `.levels` and `.audioEffects`
    public func toPatchUpdateFlags(hasSlotMixMutation: Bool = true, hasSlotToneMutation: Bool = true) -> PatchUpdateFlags {
        var result: PatchUpdateFlags = []
        if master {
            result.insert(.master)
        }
        if busMix {
            result.insert(.levels)
        }
        if !busEffects.isEmpty {
            result.insert(.audioEffects)
        }
        if !slots.isEmpty {
            if hasSlotMixMutation {
                result.insert(.levels)
            }
            if hasSlotToneMutation {
                result.insert(.audioEffects)
            }
        }
        return result
    }
}

/// Explicit outcome for applying a single Mod Wheel target ID so unsupported `synth.*` targets
/// and invalid/unknown IDs are never silently reported as applied.
public enum ModWheelTargetApplyOutcome: Equatable, Sendable {
    case applied(ModWheelControlFlags)
    case unsupportedSynthTarget(suffix: String)
    case invalidOrUnknownTarget
}

/// Mirrors Android v1.4.1 `ModWheelMappingTargetID` (`ModWheelMappingTargetID.smali`).
public enum ModWheelTargetID {
    public static let masterVolume = "modWheel.master.volume"
    public static let allChannelsVolume = "modWheel.allChannels.volume"
    public static let allChannelsParameterPrefix = "modWheel.allChannels.parameter."
    public static let channelPrefix = "modWheel.channel."
    public static let busPrefix = "modWheel.bus."

    public static func allChannelsParameter(_ parameter: ChannelQuickControlParameter) -> String {
        "\(allChannelsParameterPrefix)\(parameter.rawValue)"
    }

    public static func channelVolume(_ slotIndex: Int) -> String {
        "\(channelPrefix)\(slotIndex).volume"
    }

    public static func channelParameter(_ slotIndex: Int, _ parameter: ChannelQuickControlParameter) -> String {
        "\(channelPrefix)\(slotIndex).parameter.\(parameter.rawValue)"
    }

    public static func busVolume(_ busID: String) -> String {
        "\(busPrefix)\(busID).volume"
    }

    public static func busPan(_ busID: String) -> String {
        "\(busPrefix)\(busID).pan"
    }

    public static func busParameter(_ busID: String, _ parameter: ChannelQuickControlParameter) -> String {
        "\(busPrefix)\(busID).parameter.\(parameter.rawValue)"
    }

    public static func synthParameter(_ slotIndex: Int, _ suffix: String) -> String {
        "\(channelPrefix)\(slotIndex).synth.\(suffix)"
    }
}

/// Pure Swift port of Android v1.4.1 `ModWheelControlsKt` (`applyModWheelControl`,
/// `applyModWheelQuickControl`, `applyModWheelBusControl`, `applyChannelQuickControl`)
/// and `SynthModTargets.apply`.
public enum ModWheelControls {
    /// Verified `synth.*` suffixes from `SynthModTargets.smali` that currently have no Swift synth model.
    public static let unsupportedSynthSuffixes: Set<String> = [
        "synthVolume",
        "lfoDepth",
        "lfoMix",
        "lfoPitch",
        "lfoFilter",
    ]

    /// Applies a single target ID and returns an explicit outcome.
    /// Non-finite values (`NaN`, `±Inf`) are clamped/guarded without corrupting state:
    /// `NaN` returns `.invalidOrUnknownTarget` (no mutation).
    @discardableResult
    public static func applyWithOutcome(
        to patch: inout LivePatchState,
        targetID: String,
        value: Double
    ) -> ModWheelTargetApplyOutcome {
        guard !value.isNaN else {
            return .invalidOrUnknownTarget
        }
        let clamped = min(max(value, 0.0), 1.0)

        // 1. modWheel.master.volume
        if targetID == ModWheelTargetID.masterVolume {
            patch.masterVolume = LogicFaderMapping.volume(Float(clamped))
            return .applied(ModWheelControlFlags(master: true))
        }

        // 2. modWheel.allChannels.volume
        if targetID == ModWheelTargetID.allChannelsVolume {
            let vol = LogicFaderMapping.volume(Float(clamped))
            var flags = ModWheelControlFlags()
            for idx in patch.slots.indices {
                patch.slots[idx].mix.volume = vol
                flags.slots.insert(idx)
            }
            return .applied(flags)
        }

        // 3. modWheel.allChannels.parameter.<rawValue>
        if targetID.hasPrefix(ModWheelTargetID.allChannelsParameterPrefix) {
            let raw = String(targetID.dropFirst(ModWheelTargetID.allChannelsParameterPrefix.count))
            guard let parameter = ChannelQuickControlParameter(rawValue: raw) else {
                return .invalidOrUnknownTarget
            }
            var flags = ModWheelControlFlags()
            for idx in patch.slots.indices {
                if applyModWheelQuickControl(slot: &patch.slots[idx], parameter: parameter, value: clamped) {
                    flags.slots.insert(idx)
                }
            }
            return .applied(flags)
        }

        // 4. modWheel.channel.<slotIndex>.<suffix> (delegates to SynthModTargets.apply semantics)
        if targetID.hasPrefix(ModWheelTargetID.channelPrefix) {
            let remainder = String(targetID.dropFirst(ModWheelTargetID.channelPrefix.count))
            guard let dotIndex = remainder.firstIndex(of: ".") else {
                return .invalidOrUnknownTarget
            }
            let indexStr = String(remainder[..<dotIndex])
            guard let slotIndex = Int(indexStr), patch.slots.indices.contains(slotIndex) else {
                return .invalidOrUnknownTarget
            }
            let suffix = String(remainder[remainder.index(after: dotIndex)...])

            if suffix == "volume" {
                patch.slots[slotIndex].mix.volume = LogicFaderMapping.volume(Float(clamped))
                return .applied(ModWheelControlFlags(slots: [slotIndex]))
            }

            if suffix.hasPrefix("synth.") {
                let synthSuffix = String(suffix.dropFirst("synth.".count))
                if unsupportedSynthSuffixes.contains(synthSuffix) {
                    return .unsupportedSynthTarget(suffix: synthSuffix)
                }
                return .invalidOrUnknownTarget
            }

            if suffix.hasPrefix("parameter.") {
                let raw = String(suffix.dropFirst("parameter.".count))
                guard let parameter = ChannelQuickControlParameter(rawValue: raw) else {
                    return .invalidOrUnknownTarget
                }
                if applyModWheelQuickControl(slot: &patch.slots[slotIndex], parameter: parameter, value: clamped) {
                    return .applied(ModWheelControlFlags(slots: [slotIndex]))
                }
                return .invalidOrUnknownTarget
            }

            return .invalidOrUnknownTarget
        }

        // 5. modWheel.bus.<busID>.<suffix> (case-insensitive bus ID match)
        if targetID.hasPrefix(ModWheelTargetID.busPrefix) {
            let remainder = String(targetID.dropFirst(ModWheelTargetID.busPrefix.count))
            guard let dotIndex = remainder.firstIndex(of: ".") else {
                return .invalidOrUnknownTarget
            }
            let busID = String(remainder[..<dotIndex])
            let suffix = String(remainder[remainder.index(after: dotIndex)...])
            guard let busIndex = patch.buses.firstIndex(where: { $0.id.caseInsensitiveCompare(busID) == .orderedSame }) else {
                return .invalidOrUnknownTarget
            }

            if suffix == "volume" {
                patch.buses[busIndex].mix.volume = LogicFaderMapping.volume(Float(clamped))
                return .applied(ModWheelControlFlags(busMix: true, buses: true))
            }

            if suffix == "pan" {
                patch.buses[busIndex].mix.pan = clamped * 100.0 - 50.0
                return .applied(ModWheelControlFlags(busMix: true, buses: true))
            }

            if suffix.hasPrefix("parameter.") {
                let raw = String(suffix.dropFirst("parameter.".count))
                guard let parameter = ChannelQuickControlParameter(rawValue: raw),
                      parameter.isBusParameter else {
                    return .invalidOrUnknownTarget
                }
                if applyModWheelBusControl(bus: &patch.buses[busIndex], parameter: parameter, value: clamped) {
                    return .applied(ModWheelControlFlags(buses: true, busEffects: [busIndex]))
                }
                return .invalidOrUnknownTarget
            }

            return .invalidOrUnknownTarget
        }

        return .invalidOrUnknownTarget
    }

    /// Convenience wrapper returning `ModWheelControlFlags` (empty on unsupported or invalid targets).
    @discardableResult
    public static func apply(
        to patch: inout LivePatchState,
        targetID: String,
        value: Double
    ) -> ModWheelControlFlags {
        switch applyWithOutcome(to: &patch, targetID: targetID, value: value) {
        case .applied(let flags):
            return flags
        case .unsupportedSynthTarget, .invalidOrUnknownTarget:
            return ModWheelControlFlags()
        }
    }

    /// Evaluates all mappings in `patch.modWheelMappingState?.mappings` for a raw MIDI Mod Wheel value (`0...127`).
    @discardableResult
    public static func apply(
        modWheelValue: Int,
        to patch: inout LivePatchState
    ) -> ModWheelControlFlags {
        guard let mappings = patch.modWheelMappingState?.mappings, !mappings.isEmpty else {
            return ModWheelControlFlags()
        }
        let clampedWheel = ModWheelUtilities.clamp(modWheelValue)
        let normalized = Double(clampedWheel) / 127.0
        var aggregate = ModWheelControlFlags()
        for mapping in mappings {
            let mapped = mapping.value(at: normalized)
            let flags = apply(to: &patch, targetID: mapping.targetID, value: mapped)
            aggregate.formUnion(flags)
        }
        return aggregate
    }

    /// Default `PresetStateRecall.ModWheelControlApplier` closure.
    public static func defaultApplier(
        patch: inout LivePatchState,
        targetID: String,
        value: Double
    ) {
        _ = apply(to: &patch, targetID: targetID, value: value)
    }

    // MARK: - Internal Quick-Control Helpers

    /// Mirrors `ModWheelControlsKt.applyModWheelQuickControl` (`ModWheelControlsKt.smali:4482-4540`):
    /// preserves `tone.eq.enabled` across `applyChannelQuickControl`.
    @discardableResult
    public static func applyModWheelQuickControl(
        slot: inout LivePatchSlot,
        parameter: ChannelQuickControlParameter,
        value: Double
    ) -> Bool {
        let eqWasEnabled = slot.tone.eq.enabled
        let applied = applyChannelQuickControl(slot: &slot, parameter: parameter, value: value)
        slot.tone.eq.enabled = eqWasEnabled
        return applied
    }

    /// Mirrors `ModWheelControlsKt.applyModWheelBusControl` (`ModWheelControlsKt.smali:3437-3608`).
    @discardableResult
    private static func applyModWheelBusControl(
        bus: inout LivePatchBus,
        parameter: ChannelQuickControlParameter,
        value: Double
    ) -> Bool {
        guard parameter.isBusParameter else {
            return false
        }
        var tempSlot = LivePatchSlot(id: bus.id, engineType: .empty, mix: ChannelMix(), tone: bus.tone)
        let applied = applyModWheelQuickControl(slot: &tempSlot, parameter: parameter, value: value)
        if applied {
            bus.tone = tempSlot.tone
        }
        return applied
    }

    /// Mirrors `ModWheelControlsKt.denormalize(DDD)D` (`ModWheelControlsKt.smali:8945-8978`).
    private static func denormalize(_ value: Double, min lower: Double, max upper: Double) -> Double {
        let clamped = min(max(value, 0.0), 1.0)
        return lower + (upper - lower) * clamped
    }

    /// Mirrors `ModWheelControlsKt.eqFrequency(D)D` (`ModWheelControlsKt.smali:9749-9795`).
    private static func eqFrequency(_ value: Double) -> Double {
        let clamped = min(max(value, 0.0), 1.0)
        return 20.0 * pow(1000.0, clamped)
    }

    /// Mirrors `ModWheelControlsKt.applyChannelQuickControl` (`ModWheelControlsKt.smali:273-3436`).
    @discardableResult
    public static func applyChannelQuickControl(
        slot: inout LivePatchSlot,
        parameter: ChannelQuickControlParameter,
        value: Double
    ) -> Bool {
        guard !value.isNaN else {
            return false
        }
        let v = min(max(value, 0.0), 1.0)
        let pct = v * 100.0

        switch parameter {
        // Channel Mix
        case .channelGain:
            slot.mix.gain = pct
        case .channelPan:
            slot.mix.pan = pct - 50.0

        // 3-Band EQ / Tone (sets eq.enabled = true; applyModWheelQuickControl restores prior value)
        case .equalizerLow:
            slot.tone.eq.enabled = true
            slot.tone.eq.low = pct
        case .equalizerMid:
            slot.tone.eq.enabled = true
            slot.tone.eq.mid = pct
        case .equalizerHigh:
            slot.tone.eq.enabled = true
            slot.tone.eq.high = pct
        case .toneCutoff:
            slot.tone.eq.enabled = true
            slot.tone.eq.cutOff = pct
        case .toneHighPass:
            slot.tone.eq.enabled = true
            slot.tone.eq.highPass = pct

        // Compressor
        case .compressorThreshold:
            slot.tone.compressor.threshold = pct
        case .compressorAmount:
            slot.tone.compressor.ratio = pct
        case .compressorMix:
            slot.tone.compressor.mix = pct
        case .compressorInputGain:
            slot.tone.compressor.inputGain = pct
        case .compressorMakeupGain:
            slot.tone.compressor.outputGain = pct

        // Gain Effect
        case .gainEffect:
            slot.tone.gain.gainDb = denormalize(v, min: -24.0, max: 24.0)

        // BitCrusher
        case .bitCrusherDrive:
            slot.tone.bitCrusher.drive = denormalize(v, min: -24.0, max: 20.0)
        case .bitCrusherClipLevel:
            slot.tone.bitCrusher.clipLevel = denormalize(v, min: -24.0, max: 0.0)
        case .bitCrusherResolution:
            slot.tone.bitCrusher.resolution = Int(denormalize(v, min: 1.0, max: 24.0))
        case .bitCrusherDownsampling:
            slot.tone.bitCrusher.downsampling = Int(denormalize(v, min: 1.0, max: 10.0))
        case .bitCrusherMix:
            slot.tone.bitCrusher.mix = pct

        // PitchShifter
        case .pitchShifterSemitones:
            slot.tone.pitchShifter.semitones = denormalize(v, min: -12.0, max: 12.0)
        case .pitchShifterCents:
            slot.tone.pitchShifter.cents = denormalize(v, min: -50.0, max: 50.0)
        case .pitchShifterMix:
            slot.tone.pitchShifter.mix = pct

        // Chorus
        case .chorusRate:
            slot.tone.chorus.rate = pct
        case .chorusDepth:
            slot.tone.chorus.depth = pct
        case .chorusMix:
            let angle = v * Double.pi / 2.0
            slot.tone.chorus.dry = cos(angle) * 100.0
            slot.tone.chorus.wet = sin(angle) * 100.0

        // EchoDelay
        case .echoDelayTime:
            let cases = NoteDivision.allCases
            let idx = min(max(Int(v * Double(cases.count - 1)), 0), cases.count - 1)
            slot.tone.echoDelay.note = cases[idx]
        case .echoDelayFeedback:
            slot.tone.echoDelay.feedback = min(pct, 95.0)
        case .echoDelayColor:
            slot.tone.echoDelay.color = pct
        case .echoDelayDry:
            slot.tone.echoDelay.dry = pct
        case .echoDelayWet:
            slot.tone.echoDelay.wet = pct

        // Reverb
        case .reverbLoCut:
            slot.tone.reverb.loCut = pct
        case .reverbReflectivity:
            slot.tone.reverb.reflectivity = pct
        case .reverbSize:
            slot.tone.reverb.size = pct
        case .reverbDry:
            slot.tone.reverb.dry = pct
        case .reverbWet:
            slot.tone.reverb.wet = pct

        // BigReverb
        case .bigReverbPreDelay:
            slot.tone.bigReverb.preDelay = pct
        case .bigReverbDecay:
            slot.tone.bigReverb.decay = pct
        case .bigReverbSize:
            slot.tone.bigReverb.size = pct
        case .bigReverbDiffusion:
            slot.tone.bigReverb.diffusion = pct
        case .bigReverbLoCut:
            slot.tone.bigReverb.loCut = pct
        case .bigReverbTone:
            slot.tone.bigReverb.tone = pct
        case .bigReverbLowEnd:
            slot.tone.bigReverb.lowEnd = pct
        case .bigReverbShimmerAmount:
            slot.tone.bigReverb.shimmerAmount = pct
        case .bigReverbShimmerRegeneration:
            slot.tone.bigReverb.shimmerRegeneration = pct
        case .bigReverbDry:
            slot.tone.bigReverb.dry = pct
        case .bigReverbWet:
            slot.tone.bigReverb.wet = pct

        // ShimmerVerb (channel-only)
        case .shimmerVerbPreDelay:
            slot.tone.shimmerVerb.preDelay = 0.0
        case .shimmerVerbLoCut:
            slot.tone.shimmerVerb.loCut = pct
        case .shimmerVerbShimmer:
            slot.tone.shimmerVerb.shimmer = pct
        case .shimmerVerbDry:
            slot.tone.shimmerVerb.dry = pct
        case .shimmerVerbWet:
            slot.tone.shimmerVerb.wet = pct

        // AmbientVerb (channel-only)
        case .ambientVerbPreDelay:
            slot.tone.ambientVerb.preDelay = pct
        case .ambientVerbDecay:
            slot.tone.ambientVerb.decay = pct
        case .ambientVerbSize:
            slot.tone.ambientVerb.size = pct
        case .ambientVerbModulation:
            slot.tone.ambientVerb.modulation = pct
        case .ambientVerbDiffusion:
            slot.tone.ambientVerb.diffusion = pct
        case .ambientVerbTone:
            slot.tone.ambientVerb.tone = pct
        case .ambientVerbLoCut:
            slot.tone.ambientVerb.loCut = pct
        case .ambientVerbDry:
            slot.tone.ambientVerb.dry = pct
        case .ambientVerbWet:
            slot.tone.ambientVerb.wet = pct

        // Tremolo
        case .tremoloRate:
            let cases = NoteDivision.allCases
            let idx = min(max(Int(v * Double(cases.count - 1)), 0), cases.count - 1)
            slot.tone.tremolo.note = cases[idx]
        case .tremoloDepth:
            slot.tone.tremolo.depth = pct
        case .tremoloMix:
            slot.tone.tremolo.mix = pct

        // Channel EQ
        case .channelEQHighPass:
            slot.tone.channelEQ.highPass.enabled = true
            slot.tone.channelEQ.highPass.frequency = eqFrequency(v)
        case .channelEQLowShelf:
            slot.tone.channelEQ.lowShelf.enabled = true
            slot.tone.channelEQ.lowShelf.gainDb = denormalize(v, min: -24.0, max: 24.0)
        case .channelEQHighShelf:
            slot.tone.channelEQ.highShelf.enabled = true
            slot.tone.channelEQ.highShelf.gainDb = denormalize(v, min: -24.0, max: 24.0)
        case .channelEQLowPass:
            slot.tone.channelEQ.lowPass.enabled = true
            slot.tone.channelEQ.lowPass.frequency = eqFrequency(v)
        case .channelEQOutput:
            slot.tone.channelEQ.outputGain = denormalize(v, min: -24.0, max: 24.0)

        // Vintage Compress
        case .vintageCompressThreshold:
            slot.tone.vintageCompress.threshold = pct
        case .vintageCompressRatio:
            slot.tone.vintageCompress.ratio = pct
        case .vintageCompressAttack:
            slot.tone.vintageCompress.attack = pct
        case .vintageCompressRelease:
            slot.tone.vintageCompress.release = pct
        case .vintageCompressKnee:
            slot.tone.vintageCompress.knee = pct
        case .vintageCompressMakeup:
            slot.tone.vintageCompress.makeup = pct
        case .vintageCompressMix:
            slot.tone.vintageCompress.mix = pct
        case .vintageCompressColor:
            slot.tone.vintageCompress.color = pct

        // Pulse
        case .pulseAmount:
            slot.tone.pulse.amount = pct
        case .pulseRate:
            if slot.tone.pulse.sync {
                let cases = PulseNote.allCases
                let idx = min(max(Int((v * Double(cases.count - 1)).rounded(.toNearestOrEven)), 0), cases.count - 1)
                slot.tone.pulse.note = cases[idx]
            } else {
                slot.tone.pulse.rate = pct
            }
        case .pulsePhase:
            slot.tone.pulse.phase = v * 360.0
        case .pulseSpin:
            slot.tone.pulse.spin = v * 50.0
        case .pulseOffset:
            slot.tone.pulse.offset = v * 360.0
        case .pulseShape:
            slot.tone.pulse.shape = pct
        case .pulseWidth:
            slot.tone.pulse.width = pct
        case .pulseCutoff:
            slot.tone.pulse.cutoff = pct
        case .pulseResonance:
            slot.tone.pulse.resonance = pct
        case .pulseNoiseLevel:
            slot.tone.pulse.noiseLevel = pct
        case .pulseNoisePitch:
            slot.tone.pulse.noisePitch = pct
        case .pulseNoisePan:
            slot.tone.pulse.noisePan = v * 200.0 - 100.0
        }

        return true
    }
}
