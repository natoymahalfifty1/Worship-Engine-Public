import Foundation

/// Android v1.4.1-compatible Scene Recall Engine (`PresetStateRecallKt.smali`).
public enum PresetStateRecall {
    public static func defaultEmptyTones() -> [ToneParams] {
        [ToneParams()]
    }

    public static func emptyTones(of slots: [LivePatchSlot]) -> [ToneParams] {
        var result = defaultEmptyTones()
        for slot in slots where slot.engineType == .empty {
            result.append(slot.tone)
        }
        return result
    }

    public static func emptyTones(ofSnapshot slots: [PresetStateSlotSnapshot]) -> [ToneParams] {
        var result = defaultEmptyTones()
        for slot in slots where slot.engineType == .empty {
            result.append(slot.tone)
        }
        return result
    }

    /// Mirrors `PresetStateRecallKt.forChannel`: ensures non-empty channels remain enabled when recalled.
    public static func forChannel(_ mix: ChannelMix, slot: LivePatchSlot) -> ChannelMix {
        guard slot.engineType != .empty, !mix.enabled else {
            return mix
        }
        var copy = mix
        copy.enabled = true
        return copy
    }

    /// Mirrors `PresetStateRecallKt.copyForModWheel(ToneParams)` (`copy$default` mask `0xa`).
    /// Deep-copies all 15 audio-effect structs while preserving `velocity` and `additionalChannelEQs`.
    public static func copyForModWheel(_ tone: ToneParams) -> ToneParams {
        ToneParams(
            eq: tone.eq,
            velocity: tone.velocity,
            channelEQ: tone.channelEQ,
            additionalChannelEQs: tone.additionalChannelEQs,
            compressor: tone.compressor,
            vintageCompress: tone.vintageCompress,
            gain: tone.gain,
            bitCrusher: tone.bitCrusher,
            pitchShifter: tone.pitchShifter,
            chorus: tone.chorus,
            tremolo: tone.tremolo,
            pulse: tone.pulse,
            echoDelay: tone.echoDelay,
            reverb: tone.reverb,
            bigReverb: tone.bigReverb,
            shimmerVerb: tone.shimmerVerb,
            ambientVerb: tone.ambientVerb
        )
    }

    /// Mirrors `PresetStateRecallKt.looksLikeEmptyChannel`.
    public static func looksLikeEmptyChannel(
        _ snapshot: PresetStateSlotSnapshot,
        emptyTones: [ToneParams]
    ) -> Bool {
        let defaultMix = ChannelMix()
        var zeroVolumeMix = defaultMix
        zeroVolumeMix.volume = 0.0

        guard snapshot.mix == defaultMix || snapshot.mix == zeroVolumeMix else {
            return false
        }
        guard snapshot.arpeggiator == nil,
              snapshot.chordTrigger == nil,
              snapshot.midiTransposer == nil,
              (snapshot.transpose ?? 0) == 0 else {
            return false
        }
        return emptyTones.contains(snapshot.tone)
    }

    /// Mirrors `PresetStateRecallKt.savedEmpty`.
    /// Returns `true`/`false` if `engineType` is explicit, `true` if legacy snapshot looks empty, or `nil` if indeterminate.
    public static func savedEmpty(
        _ snapshot: PresetStateSlotSnapshot,
        emptyTones: [ToneParams]
    ) -> Bool? {
        if let engineType = snapshot.engineType {
            return engineType == .empty
        }
        return looksLikeEmptyChannel(snapshot, emptyTones: emptyTones) ? true : nil
    }

    /// Mirrors `PresetStateRecallKt.isCompatibleWith`.
    public static func isCompatible(
        _ snapshot: PresetStateSlotSnapshot,
        with slot: LivePatchSlot,
        emptyTones: [ToneParams]
    ) -> Bool {
        guard snapshot.slotID == slot.id else {
            return false
        }
        if let savedIsEmpty = savedEmpty(snapshot, emptyTones: emptyTones) {
            return savedIsEmpty == (slot.engineType == .empty)
        }
        return true
    }

    /// Mirrors `PresetStateRecallKt.soloSlotsFor`.
    public static func soloSlots(
        for snapshot: PresetStateSnapshot,
        slots: [LivePatchSlot]
    ) -> Set<Int> {
        let emptyTones = self.emptyTones(of: slots)
        var snapshotBySlotID: [String: PresetStateSlotSnapshot] = [:]
        for idx in snapshot.soloSlots {
            guard snapshot.slots.indices.contains(idx) else { continue }
            let snapSlot = snapshot.slots[idx]
            snapshotBySlotID[snapSlot.slotID] = snapSlot
        }

        var validated: Set<Int> = []
        for (index, slot) in slots.enumerated() {
            guard slot.engineType != .empty,
                  let snapSlot = snapshotBySlotID[slot.id],
                  isCompatible(snapSlot, with: slot, emptyTones: emptyTones) else {
                continue
            }
            validated.insert(index)
        }
        return validated
    }

    public typealias ModWheelControlApplier = (_ patch: inout LivePatchState, _ targetID: String, _ value: Double) -> Void

    /// Mirrors `PresetStateRecallKt.applyToPatch`.
    /// Preserves `LivePatchSlot.busSends` and `LivePatchBus.sends` (OD-01).
    public static func applyToPatch(
        _ snapshot: PresetStateSnapshot,
        patch: inout LivePatchState,
        modWheel: Int?,
        options: PresetStateOptions,
        modWheelControlApplier: ModWheelControlApplier? = nil
    ) {
        let recallLevels = options.recallLevels
        let recallAudioEffects = options.recallAudioEffects
        let recallMidi = options.recallMidi
        let emptyTones = self.emptyTones(of: patch.slots)

        for slotIndex in patch.slots.indices {
            let liveSlot = patch.slots[slotIndex]
            guard let snapSlot = snapshot.slots.first(where: { $0.slotID == liveSlot.id }),
                  isCompatible(snapSlot, with: liveSlot, emptyTones: emptyTones) else {
                continue
            }

            if recallLevels {
                patch.slots[slotIndex].mix = forChannel(snapSlot.mix, slot: liveSlot)
            }

            let candidateTone = modWheel != nil ? copyForModWheel(snapSlot.tone) : snapSlot.tone
            if recallAudioEffects && recallMidi {
                patch.slots[slotIndex].tone = candidateTone
            } else if recallAudioEffects {
                var updated = candidateTone
                updated.velocity = liveSlot.tone.velocity
                patch.slots[slotIndex].tone = updated
            } else if recallMidi {
                var updated = liveSlot.tone
                updated.velocity = candidateTone.velocity
                patch.slots[slotIndex].tone = updated
            }

            if recallMidi {
                patch.slots[slotIndex].arpeggiator = snapSlot.arpeggiator
                patch.slots[slotIndex].chordTrigger = snapSlot.chordTrigger
                patch.slots[slotIndex].midiTransposer = snapSlot.midiTransposer
                patch.slots[slotIndex].transpose = snapSlot.transpose
            }
        }

        if recallLevels {
            patch.soloSlots = soloSlots(for: snapshot, slots: patch.slots)
        }

        for busIndex in patch.buses.indices {
            let liveBus = patch.buses[busIndex]
            guard let snapBus = snapshot.buses.first(where: { $0.id == liveBus.id }) else {
                continue
            }

            if recallLevels {
                patch.buses[busIndex].mix = snapBus.mix
            }

            let candidateTone = modWheel != nil ? copyForModWheel(snapBus.tone) : snapBus.tone
            if recallAudioEffects && recallMidi {
                patch.buses[busIndex].tone = candidateTone
            } else if recallAudioEffects {
                var updated = candidateTone
                updated.velocity = liveBus.tone.velocity
                patch.buses[busIndex].tone = updated
            } else if recallMidi {
                var updated = liveBus.tone
                updated.velocity = candidateTone.velocity
                patch.buses[busIndex].tone = updated
            }

            if recallMidi, let busMidi = snapBus.midi {
                patch.buses[busIndex].arpeggiator = busMidi.arpeggiator
                patch.buses[busIndex].chordTrigger = busMidi.chordTrigger
                patch.buses[busIndex].midiTransposer = busMidi.midiTransposer
                patch.buses[busIndex].transpose = busMidi.transpose
            }
        }

        if let modWheel {
            let clamped = ModWheelUtilities.clamp(modWheel)
            patch.modWheel = clamped
            if let applier = modWheelControlApplier,
               let mappings = patch.modWheelMappingState?.mappings {
                let normalized = Double(clamped) / 127.0
                for mapping in mappings {
                    applier(&patch, mapping.targetID, mapping.value(at: normalized))
                }
            }
        }
    }

    /// Mirrors `PresetStateRecallKt.wouldChange`.
    public static func wouldChange(
        _ snapshot: PresetStateSnapshot,
        live: LivePatchState,
        currentModWheel: Int?,
        applyModWheel: Bool,
        options: PresetStateOptions
    ) -> Bool {
        if applyModWheel,
           let targetWheel = snapshot.modWheel,
           ModWheelUtilities.clamp(targetWheel) != currentModWheel {
            return true
        }

        var cloned = live
        let effectiveWheel = applyModWheel ? currentModWheel : nil
        applyToPatch(snapshot, patch: &cloned, modWheel: effectiveWheel, options: options)

        return cloned.slots != live.slots
            || cloned.buses != live.buses
            || cloned.activeSoloSlots() != live.activeSoloSlots()
    }
}
