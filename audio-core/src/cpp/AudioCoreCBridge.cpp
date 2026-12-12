#include "inpraise_audio_core.h"
#include "AudioCore.hpp"

#include <new>

struct WKAudioCore {
    inpraise::core::AudioCore impl;
    explicit WKAudioCore(const inpraise::core::AudioFormatContract& fmt) noexcept : impl(fmt) {}
};

extern "C" {

WKAudioCore* wk_core_create(const WKAudioFormat* format) {
    inpraise::core::AudioFormatContract fmt{};
    if (format != nullptr) {
        fmt.sampleRate = format->sampleRate;
        fmt.channelCount = format->channelCount;
        fmt.maxFramesPerSlice = format->maxFramesPerSlice;
    }
    return new (std::nothrow) WKAudioCore(fmt);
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

} // extern "C"
