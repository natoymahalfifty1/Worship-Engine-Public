#include "inpraise_audio_core.h"
#include "AudioCoreCBridgeInternal.hpp"
#include "SlotSynthHandle.hpp"

#include <limits>
#include <new>
#include <string>
#include <utility>

extern "C" {

WKAudioCore* wk_core_create(const WKAudioFormat* format) {
    return wk_core_create_with_budget(format, WK_SF2_BUDGET_DEFAULT_BYTES);
}

WKAudioCore* wk_core_create_with_budget(const WKAudioFormat* format, uint64_t sf2BudgetLimitBytes) {
    if (sf2BudgetLimitBytes == 0ULL) {
        return nullptr;
    }
    // LOW-02: Validate Sf2MemoryBudget BEFORE constructing AudioCore / SynthScratchBuffers.
    inpraise::audio::sf2::Sf2MemoryBudget budget(sf2BudgetLimitBytes);
    if (!budget.valid()) {
        return nullptr;
    }
    inpraise::core::AudioFormatContract fmt{};
    if (format != nullptr) {
        fmt.sampleRate = format->sampleRate;
        fmt.channelCount = format->channelCount;
        fmt.maxFramesPerSlice = format->maxFramesPerSlice;
    }
    return new (std::nothrow) WKAudioCore(fmt, std::move(budget));
}

void wk_core_destroy(WKAudioCore* core) {
    delete core;
}

bool wk_core_atomics_lock_free(const WKAudioCore* core) {
    return core != nullptr && core->impl.areAllRtAtomicsLockFree();
}

bool wk_core_prepare(WKAudioCore* core, const WKAudioFormat* format) {
    if (core == nullptr || format == nullptr) {
        return false;
    }
    inpraise::core::AudioFormatContract fmt{
        format->sampleRate,
        format->channelCount,
        format->maxFramesPerSlice
    };
    return core->impl.prepare(fmt);
}

uint64_t wk_core_begin_session(WKAudioCore* core) {
    return core != nullptr ? core->impl.beginSession() : 0ULL;
}

void wk_core_begin_stop(WKAudioCore* core) {
    if (core != nullptr) {
        core->impl.beginStop();
    }
}

bool wk_core_enter_callback(WKAudioCore* core, uint64_t expectedGeneration) {
    return core != nullptr && core->impl.enterCallback(expectedGeneration);
}

void wk_core_leave_callback(WKAudioCore* core) {
    if (core != nullptr) {
        core->impl.leaveCallback();
    }
}

uint32_t wk_core_active_callbacks(const WKAudioCore* core) {
    return core != nullptr ? core->impl.activeCallbacks() : 0U;
}

bool wk_core_enqueue_midi(WKAudioCore* core, const WKAudioMidiEvent* event) {
    if (core == nullptr || event == nullptr) {
        return false;
    }
    inpraise::core::MidiWireEvent ev{
        event->status,
        event->data1,
        event->data2,
        event->sampleOffset
    };
    return core->impl.enqueueMidi(ev);
}

bool wk_core_enqueue_arp_command(WKAudioCore* core, const WKAudioArpCommand* command) {
    if (core == nullptr || command == nullptr) {
        return false;
    }
    inpraise::core::ArpCommand cmd{};
    cmd.type = command->type;
    cmd.runtimeId = command->runtimeId;
    cmd.sourceId = command->sourceId;
    cmd.channel = command->channel;
    cmd.note = command->note;
    cmd.velocity = command->velocity;
    cmd.flag = command->flag;
    cmd.gridEpoch = command->gridEpoch;
    cmd.arpBusHash = command->arpBusHash;
    cmd.hasArpBus = command->hasArpBus;
    cmd.bpm = command->bpm;
    cmd.params.enabled = command->params.enabled;
    cmd.params.direction = command->params.direction;
    cmd.params.rate = command->params.rate;
    cmd.params.octaves = command->params.octaves;
    cmd.params.variation = command->params.variation;
    cmd.params.gate = command->params.gate;
    cmd.params.swing = command->params.swing;
    cmd.params.latch = command->params.latch;
    for (size_t i = 0; i < 16; ++i) {
        cmd.params.velocitySteps[i] = command->params.velocitySteps[i];
    }
    cmd.params.velocityStepCount = command->params.velocityStepCount;
    cmd.params.patternLength = command->params.patternLength;
    cmd.params.continuous = command->params.continuous;
    cmd.params.channel = command->params.channel;
    return core->impl.enqueueArpCommand(cmd);
}

bool wk_core_pop_dispatched_midi(WKAudioCore* core, WKAudioMidiEvent* outEvent) {
    if (core == nullptr || outEvent == nullptr) {
        return false;
    }
    inpraise::core::MidiWireEvent ev{};
    if (!core->impl.popDispatchedMidi(ev)) {
        return false;
    }
    outEvent->status = ev.status;
    outEvent->data1 = ev.data1;
    outEvent->data2 = ev.data2;
    outEvent->sampleOffset = ev.sampleOffset;
    return true;
}

void wk_core_set_mod_wheel(WKAudioCore* core, uint8_t value) {
    if (core != nullptr) {
        core->impl.setModWheel(value);
    }
}

void wk_core_set_master_gain(WKAudioCore* core, float linearGain) {
    if (core != nullptr) {
        core->impl.setMasterGain(linearGain);
    }
}

void wk_core_render(
    WKAudioCore* core,
    const WKAudioRenderBuffer* output,
    uint64_t renderDurationNs,
    bool hostDiscontinuity) {
    if (core == nullptr || output == nullptr) {
        return;
    }
    core->impl.render(
        output->left,
        output->right,
        output->frameCount,
        output->sampleRate,
        renderDurationNs,
        hostDiscontinuity,
        output->sampleTime);
}

void wk_core_reset_metrics(WKAudioCore* core) {
    if (core != nullptr) {
        core->impl.resetMetrics();
    }
}

namespace {
void copyMetricsToC(const inpraise::core::CoreMetricsSnapshot& snap, WKAudioEngineMetrics& out) noexcept {
    out.sampleRate = snap.sampleRate;
    out.channelCount = snap.channelCount;
    out.lastFrameCount = snap.lastFrameCount;
    out.callbackCount = snap.callbackCount;
    out.xrunCount = snap.xrunCount;
    out.queuedMidiEvents = snap.queuedMidiEvents;
    out.droppedMidiEvents = snap.droppedMidiEvents;
    out.lastRenderNs = snap.lastRenderNs;
    out.maxRenderNs = snap.maxRenderNs;
    out.currentModWheel = snap.currentModWheel;
    out.appliedResetEpoch = snap.appliedResetEpoch;
    out.currentBeat = snap.currentBeat;
    out.currentBpm = snap.currentBpm;
    out.transportSamples = snap.transportSamples;
    out.transportDiscontinuities = snap.transportDiscontinuities;
    out.invalidMidiOffsets = snap.invalidMidiOffsets;
    out.droppedArpCommands = snap.droppedArpCommands;
    out.dispatchedMidiEvents = snap.dispatchedMidiEvents;
    out.arpClockId = snap.arpClockId;
    out.arpSequenceIndex = snap.arpSequenceIndex;
    out.arpPulseIndex = snap.arpPulseIndex;
    out.arpRejectedCallbacks = snap.arpRejectedCallbacks;
    out.droppedBlockEvents = snap.droppedBlockEvents;
    out.droppedTraceEvents = snap.droppedTraceEvents;
    out.releaseReserveOverflows = snap.releaseReserveOverflows;
    out.panicRecoveryCount = snap.panicRecoveryCount;
    out.activeNoteCount = snap.activeNoteCount;
    out.appliedPatchEpoch = snap.appliedPatchEpoch;
    out.droppedPatchUpdates = snap.droppedPatchUpdates;
    out.droppedFadeUpdates = snap.droppedFadeUpdates;
    out.coalescedFadeUpdates = snap.coalescedFadeUpdates;
}
} // namespace

WKAudioEngineMetrics wk_core_get_metrics(const WKAudioCore* core) {
    WKAudioEngineMetrics out{};
    if (core == nullptr) {
        return out;
    }
    copyMetricsToC(core->impl.snapshot(), out);
    return out;
}

bool wk_core_try_get_metrics(const WKAudioCore* core, WKAudioEngineMetrics* outMetrics, uint32_t maxAttempts) {
    if (core == nullptr || outMetrics == nullptr) {
        return false;
    }
    inpraise::core::CoreMetricsSnapshot snap{};
    if (!core->impl.trySnapshot(snap, maxAttempts)) {
        return false;
    }
    copyMetricsToC(snap, *outMetrics);
    return true;
}

bool wk_core_enqueue_patch_update(WKAudioCore* core, const WKAudioPatchUpdate* update, bool isFadeFrame) {
    if (core == nullptr || update == nullptr) {
        return false;
    }
    return core->impl.enqueuePatchUpdate(*update, isFadeFrame);
}

bool wk_core_set_channel_mix(WKAudioCore* core, uint8_t slotIndex, const WKAudioChannelMix* mix) {
    if (core == nullptr || mix == nullptr) {
        return false;
    }
    return core->impl.setChannelMix(slotIndex, *mix);
}

bool wk_core_set_bus_mix(WKAudioCore* core, uint8_t busIndex, const WKAudioBusMix* mix) {
    if (core == nullptr || mix == nullptr) {
        return false;
    }
    return core->impl.setBusMix(busIndex, *mix);
}

bool wk_core_set_solo_slots(WKAudioCore* core, uint16_t soloSlotMask) {
    if (core == nullptr) {
        return false;
    }
    return core->impl.setSoloSlots(soloSlotMask);
}

bool wk_core_set_transpose(
    WKAudioCore* core,
    int8_t globalTranspose,
    bool hasGlobalTranspose,
    const int8_t slotTranspose[WK_AUDIO_MAX_SLOTS],
    uint16_t slotTransposeMask,
    const int8_t busTranspose[WK_AUDIO_MAX_BUSES],
    uint8_t busTransposeMask) {
    if (core == nullptr) {
        return false;
    }
    return core->impl.setTranspose(
        globalTranspose,
        hasGlobalTranspose,
        slotTranspose,
        slotTransposeMask,
        busTranspose,
        busTransposeMask);
}

bool wk_core_try_get_patch_snapshot(const WKAudioCore* core, WKAudioPatchSnapshot* outSnapshot) {
    if (core == nullptr || outSnapshot == nullptr) {
        return false;
    }
    return core->impl.tryGetPatchSnapshot(*outSnapshot);
}

WKSf2Error wk_core_load_slot_sf2(
    WKAudioCore* core,
    uint8_t slotIndex,
    const char* utf8Path,
    int32_t bank,
    int32_t preset,
    int32_t maxVoices,
    uint16_t channelMask,
    int8_t transposeSemitones) {
    using namespace inpraise::audio::sf2;
    if (core == nullptr || utf8Path == nullptr || utf8Path[0] == '\0') {
        return WK_SF2_ERR_INVALID_ARG;
    }
    if (slotIndex >= WK_AUDIO_MAX_SLOTS) {
        return WK_SF2_ERR_INVALID_SLOT;
    }
    if (maxVoices < LoadedSoundFont::kMinMaxVoicesPerSlot ||
        maxVoices > LoadedSoundFont::kMaxAllowedVoicesPerSlot) {
        return WK_SF2_ERR_INVALID_ARG;
    }

    const std::string path(utf8Path);
    // Conservative default validation cap bounded by the engine's Sf2MemoryBudget.
    const std::uint64_t limit = core->sf2Budget.snapshot().limitBytes;
    const std::uint64_t maxSource = std::min<std::uint64_t>(
        limit, static_cast<std::uint64_t>(std::numeric_limits<int>::max()));
    const ValidationPolicy policy{maxSource, maxSource};

    const auto failuresBeforeLoad = core->sf2Budget.snapshot().allocationFailures;
    const auto loaded = core->samplePool.loadOrGetFromFile(path, path, policy, core->sf2Budget);
    if (!loaded.loaded()) {
        if (loaded.fileError == FileSourceError::openFailed) {
            return WK_SF2_ERR_FILE_NOT_FOUND;
        }
        if (loaded.fileError == FileSourceError::fileTooLarge ||
            loaded.captureError == InputCaptureError::allocationFailed ||
            loaded.captureError == InputCaptureError::sourceLimitExceeded ||
            loaded.captureError == InputCaptureError::budgetUnavailable) {
            return WK_SF2_ERR_BUDGET_LIMIT;
        }
        if (loaded.loadError == SoundFontLoadError::invalidBudget) {
            return WK_SF2_ERR_BUDGET_LIMIT;
        }
        if (loaded.loadError == SoundFontLoadError::parserFailed &&
            core->sf2Budget.snapshot().allocationFailures > failuresBeforeLoad) {
            return WK_SF2_ERR_BUDGET_LIMIT;
        }
        return WK_SF2_ERR_INVALID_SF2;
    }

    // Verify preset existence before cloning.
    if (loaded.entry->soundFont().presetIndex(bank, preset) < 0) {
        return WK_SF2_ERR_PRESET_NOT_FOUND;
    }

    SlotSynthConfig cfg{};
    cfg.maxVoices = maxVoices;
    cfg.sampleRate = static_cast<int>(core->impl.format().sampleRate);
    cfg.bank = bank;
    cfg.preset = preset;
    cfg.channelMask = channelMask;
    cfg.transposeSemitones = transposeSemitones;

    const auto failuresBefore = core->sf2Budget.snapshot().allocationFailures;
    auto bundle = acquireSlotSynthBundle(core->samplePool, path, cfg, core->sf2Budget);
    if (!bundle) {
        if (core->sf2Budget.snapshot().allocationFailures > failuresBefore) {
            return WK_SF2_ERR_BUDGET_LIMIT;
        }
        return WK_SF2_ERR_CLONE_FAILED;
    }

    const auto publishResult = core->impl.publishSlotInstrumentStatus(slotIndex, bundle);
    if (publishResult != inpraise::core::AudioCore::SlotPublishResult::ok) {
        // Caller retains ownership on failure; `bundle` closes cleanly off-RT here.
        bundle.reset();
        switch (publishResult) {
            case inpraise::core::AudioCore::SlotPublishResult::invalidSlot:
                return WK_SF2_ERR_INVALID_SLOT;
            case inpraise::core::AudioCore::SlotPublishResult::invalidBundle:
                return WK_SF2_ERR_INVALID_ARG;
            case inpraise::core::AudioCore::SlotPublishResult::shutdown:
                return WK_SF2_ERR_SHUTDOWN;
            case inpraise::core::AudioCore::SlotPublishResult::queueFull:
            case inpraise::core::AudioCore::SlotPublishResult::ok:
            default:
                return WK_SF2_ERR_QUEUE_FULL;
        }
    }
    return WK_SF2_OK;
}

bool wk_core_clear_slot_instrument(WKAudioCore* core, uint8_t slotIndex) {
    if (core == nullptr) {
        return false;
    }
    return core->impl.clearSlotInstrument(slotIndex);
}

bool wk_core_collect_retired(WKAudioCore* core) {
    if (core == nullptr) {
        return false;
    }
    return core->impl.collectRetiredInstrument();
}

size_t wk_core_evict_unused_samples(WKAudioCore* core) {
    if (core == nullptr) {
        return 0U;
    }
    return core->samplePool.evictUnused();
}

bool wk_core_get_sf2_metrics(const WKAudioCore* core, WKSf2RuntimeMetrics* outMetrics) {
    if (core == nullptr || outMetrics == nullptr) {
        return false;
    }
    const auto snap = core->sf2Budget.snapshot();
    outMetrics->budgetLimitBytes = snap.limitBytes;
    outMetrics->budgetUsedBytes = snap.usedBytes;
    outMetrics->budgetPeakBytes = snap.peakBytes;
    outMetrics->samplePoolEntryCount = WKAudioCore::clampPoolEntryCount(core->samplePool.entryCount());
    outMetrics->activeVoiceCount = core->impl.activeVoiceCount();
    return true;
}

} // extern "C"
