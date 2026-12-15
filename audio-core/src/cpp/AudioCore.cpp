#include "AudioCore.hpp"
#include "SlotSynthHandle.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace inpraise::core {

struct AudioCore::SynthScratchBuffers {
    uint32_t maxFrames{0U};
    // Final per-slot planar stereo output: slot * 2 * maxFrames + [L | R].
    std::vector<float> storage{};
    // Single reusable sub-block temp buffer (2 * maxFrames) for TSF_STEREO_UNWEAVED.
    std::vector<float> subTemp{};

    explicit SynthScratchBuffers(uint32_t maxFramesPerSlice) noexcept : maxFrames(maxFramesPerSlice) {
        if (maxFramesPerSlice == 0U) return;
        try {
            storage.assign(
                static_cast<size_t>(WK_AUDIO_MAX_SLOTS) * 2U * static_cast<size_t>(maxFramesPerSlice),
                0.0f);
            subTemp.assign(2U * static_cast<size_t>(maxFramesPerSlice), 0.0f);
        } catch (...) {
            maxFrames = 0U;
            storage.clear();
            subTemp.clear();
        }
    }

    bool valid() const noexcept { return maxFrames > 0U && !storage.empty() && !subTemp.empty(); }

    float* slotLeft(uint32_t slotIndex) noexcept {
        return storage.data() +
               static_cast<size_t>(slotIndex) * 2U * static_cast<size_t>(maxFrames);
    }
    float* slotRight(uint32_t slotIndex) noexcept {
        return slotLeft(slotIndex) + static_cast<size_t>(maxFrames);
    }
};

bool AudioFormatContract::isValid() const noexcept {
    if (!std::isfinite(sampleRate) || sampleRate < 8000.0 || sampleRate > 384000.0) {
        return false;
    }
    if (channelCount != 2U) {
        return false;
    }
    if (maxFramesPerSlice == 0U || maxFramesPerSlice > 8192U) {
        return false;
    }
    return true;
}

AudioCore::AudioCore(const AudioFormatContract& format) noexcept
    : patchStorage_(new (std::nothrow) PatchStorage{}),
      synthScratchBuffers_(nullptr),
      mixer_(new (std::nothrow) AudioMixer{}) {
    if (format.isValid()) {
        format_ = format;
    }
    synthScratchBuffers_.reset(new (std::nothrow) SynthScratchBuffers(format_.maxFramesPerSlice));
    if (patchStorage_) {
        patchStorage_->rtPatchState.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
        patchStorage_->rtPatchState.masterVolume = 100.0;
        for (uint32_t i = 0U; i < WK_AUDIO_MAX_SLOTS; ++i) {
            patchStorage_->rtPatchState.slots[i].engineType = WK_ENGINE_EMPTY;
        }
        patchStorage_->snapshotSlots = {
            patchStorage_->rtPatchState,
            patchStorage_->rtPatchState,
            patchStorage_->rtPatchState
        };
    }
}

AudioCore::~AudioCore() {
    // The host must stop issuing API calls before destruction. shutdown() closes
    // engine admission, checks callback quiescence, and reclaims on this thread.
    if (!shutdown()) {
        std::terminate();
    }
}

bool AudioCore::shutdown() noexcept {
    shutdownRequested_.store(true, std::memory_order_release);
    beginStop();

    // This mutex is control-side only. It drains any producer already inside its
    // critical section; later producers observe shutdownRequested_ and fail.
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (activeCallbacks_.load(std::memory_order_acquire) != 0U) {
        return false;
    }
    if (shutdownComplete_) {
        return true;
    }

    const std::lock_guard<std::mutex> retirementLock(retirementConsumerMutex_);
    InstrumentBundle* resource = nullptr;
    while (instrumentPublicationRing_.pop(resource)) {
        delete resource;
    }
    while (retiredInstrumentRing_.pop(resource)) {
        delete resource;
    }
    delete activeInstrument_;
    activeInstrument_ = nullptr;
    SlotInstrumentCommand slotCmd{};
    while (slotPublicationRing_.pop(slotCmd)) {
        delete slotCmd.bundle;
    }
    while (slotRetiredRing_.pop(resource)) {
        delete resource;
    }
    for (auto& slotBundle : activeSlotInstruments_) {
        delete slotBundle;
        slotBundle = nullptr;
    }
    metricActiveVoiceCount_.store(0U, std::memory_order_release);
    shutdownComplete_ = true;
    return true;
}

bool AudioCore::areAllRtAtomicsLockFree() const noexcept {
    return modWheel_.is_lock_free() &&
           masterGain_.is_lock_free() &&
           requestedResetEpoch_.is_lock_free() &&
           requestedSessionResetEpoch_.is_lock_free() &&
           sessionGeneration_.is_lock_free() &&
           sessionActive_.is_lock_free() &&
           activeCallbacks_.is_lock_free() &&
           fadeSharedSlot_.is_lock_free() &&
           snapshotSharedSlot_.is_lock_free() &&
           droppedPatchUpdates_.is_lock_free() &&
           droppedFadeUpdates_.is_lock_free() &&
           coalescedFadeUpdates_.is_lock_free() &&
           seq_.is_lock_free() &&
           metricSampleRate_.is_lock_free() &&
           metricChannelCount_.is_lock_free() &&
           metricLastFrameCount_.is_lock_free() &&
           metricCallbackCount_.is_lock_free() &&
           metricXrunCount_.is_lock_free() &&
           metricQueuedMidi_.is_lock_free() &&
           metricDroppedMidi_.is_lock_free() &&
           metricLastRenderNs_.is_lock_free() &&
           metricMaxRenderNs_.is_lock_free() &&
           metricModWheel_.is_lock_free() &&
           metricAppliedResetEpoch_.is_lock_free() &&
           metricCurrentBeat_.is_lock_free() &&
           metricCurrentBpm_.is_lock_free() &&
           metricTransportSamples_.is_lock_free() &&
           metricTransportDiscontinuities_.is_lock_free() &&
           metricInvalidMidiOffsets_.is_lock_free() &&
           metricDroppedArpCommands_.is_lock_free() &&
           metricDispatchedMidiEvents_.is_lock_free() &&
           metricArpClockId_.is_lock_free() &&
           metricArpSequenceIndex_.is_lock_free() &&
           metricArpPulseIndex_.is_lock_free() &&
           metricArpRejectedCallbacks_.is_lock_free() &&
           metricDroppedBlockEvents_.is_lock_free() &&
           metricDroppedTraceEvents_.is_lock_free() &&
           metricReleaseReserveOverflows_.is_lock_free() &&
           metricPanicRecoveryCount_.is_lock_free() &&
           metricActiveNoteCount_.is_lock_free() &&
           metricActiveVoiceCount_.is_lock_free() &&
           metricAppliedPatchEpoch_.is_lock_free() &&
           metricDroppedPatchUpdates_.is_lock_free() &&
           metricDroppedFadeUpdates_.is_lock_free() &&
           metricCoalescedFadeUpdates_.is_lock_free();
}

bool AudioCore::prepare(const AudioFormatContract& format) noexcept {
    // Reconfiguration resets both producer rings and their shared sequence source.
    // Serialize against control producers before inspecting/resetting that state.
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    // Dekker-paired with enterCallback()/beginStop() seq_cst operations so no
    // callback can observe sessionActive_ == true after we observe activeCallbacks_ == 0
    // (including on weakly ordered ARM64).
    if (activeCallbacks_.load(std::memory_order_seq_cst) != 0U ||
        sessionActive_.load(std::memory_order_seq_cst)) {
        return false;
    }
    if (!format.isValid()) {
        return false;
    }
    // Rebuild SynthScratchBuffers off-RT before mutating format_ or any engine state
    // so allocation failure leaves the previous buffers and format completely intact.
    std::unique_ptr<SynthScratchBuffers> replacementScratch{};
    const bool needsScratchRebuild =
        !synthScratchBuffers_ ||
        !synthScratchBuffers_->valid() ||
        synthScratchBuffers_->maxFrames != format.maxFramesPerSlice;
    if (needsScratchRebuild) {
        if (failNextScratchAllocForTest_) {
            failNextScratchAllocForTest_ = false;
            return false;
        }
        replacementScratch.reset(new (std::nothrow) SynthScratchBuffers(format.maxFramesPerSlice));
        if (!replacementScratch || !replacementScratch->valid()) {
            return false;
        }
    }
    if (replacementScratch) {
        // Swaps old buffer into replacementScratch, which destroys it off-RT on scope exit.
        synthScratchBuffers_.swap(replacementScratch);
    }
    format_ = format;
    midiRing_.reset();
    arpCommandRing_.reset();
    dispatchedTraceRing_.reset();
    controlBarrierEpoch_ = 0ULL;
    overflowFadeBarrierEpoch_ = 0ULL;
    overflowFadeActive_ = false;
    fadeWriterSlot_ = 1U;
    fadeReaderSlot_ = 2U;
    fadeSharedSlot_.store(0U, std::memory_order_relaxed);
    hasPendingOverflowFade_ = false;
    if (patchStorage_) {
        patchStorage_->discretePatchRing.reset();
        patchStorage_->fadeRing.reset();
        patchStorage_->fadeOverflowSlots = {};
        patchStorage_->rtPatchState = WKAudioPatchSnapshot{};
        patchStorage_->rtPatchState.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
        patchStorage_->rtPatchState.masterVolume = 100.0;
        for (uint32_t i = 0U; i < WK_AUDIO_MAX_SLOTS; ++i) {
            patchStorage_->rtPatchState.slots[i].engineType = WK_ENGINE_EMPTY;
        }
        patchStorage_->snapshotSlots = {
            patchStorage_->rtPatchState,
            patchStorage_->rtPatchState,
            patchStorage_->rtPatchState
        };
    }
    snapshotWriterSlot_ = 1U;
    snapshotReaderSlot_ = 2U;
    snapshotSharedSlot_.store(0U, std::memory_order_relaxed);
    appliedPatchEpoch_ = 0ULL;
    droppedPatchUpdates_.store(0ULL, std::memory_order_relaxed);
    droppedFadeUpdates_.store(0ULL, std::memory_order_relaxed);
    coalescedFadeUpdates_.store(0ULL, std::memory_order_relaxed);
    metricAppliedPatchEpoch_.store(0ULL, std::memory_order_relaxed);
    metricDroppedPatchUpdates_.store(0ULL, std::memory_order_relaxed);
    metricDroppedFadeUpdates_.store(0ULL, std::memory_order_relaxed);
    metricCoalescedFadeUpdates_.store(0ULL, std::memory_order_relaxed);
    transport_.reset(120.0, format.sampleRate);
    arpScheduler_.reset();
    if (mixer_) {
        mixer_->reset();
    }
    invalidMidiOffsets_ = 0ULL;
    nextEnqueueSeq_ = 1ULL;
    dispatchedMidiEvents_ = 0ULL;
    droppedBlockEvents_ = 0ULL;
    releaseReserveOverflows_ = 0ULL;
    panicRecoveryCount_ = 0ULL;
    pendingPanicChannelMask_ = 0U;
    activeNotesMask_ = {};
    activeNoteCount_ = 0U;
    metricActiveVoiceCount_.store(0U, std::memory_order_release);
    rejectedOversizedRenderRequests_ = 0ULL;
    metricRejectedOversizedRenderRequests_.store(0ULL, std::memory_order_relaxed);
    appliedResetEpoch_ = requestedResetEpoch_.load(std::memory_order_acquire);
    appliedSessionResetEpoch_ = requestedSessionResetEpoch_.load(std::memory_order_acquire);
    metricAppliedResetEpoch_.store(appliedResetEpoch_, std::memory_order_release);
    return true;
}

uint64_t AudioCore::beginSession() noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return 0ULL;
    }
    requestedSessionResetEpoch_.fetch_add(1ULL, std::memory_order_acq_rel);
    const uint64_t gen = sessionGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1ULL;
    sessionActive_.store(true, std::memory_order_release);
    return gen;
}

void AudioCore::beginStop() noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    sessionActive_.store(false, std::memory_order_seq_cst);
    sessionGeneration_.fetch_add(1, std::memory_order_acq_rel);
}

bool AudioCore::enterCallback(uint64_t expectedGeneration) noexcept {
    activeCallbacks_.fetch_add(1, std::memory_order_seq_cst);
    if (shutdownRequested_.load(std::memory_order_acquire) ||
        !sessionActive_.load(std::memory_order_seq_cst) ||
        sessionGeneration_.load(std::memory_order_acquire) != expectedGeneration) {
        activeCallbacks_.fetch_sub(1, std::memory_order_release);
        return false;
    }
    return true;
}

void AudioCore::leaveCallback() noexcept {
    activeCallbacks_.fetch_sub(1, std::memory_order_release);
}

uint32_t AudioCore::activeCallbacks() const noexcept {
    return activeCallbacks_.load(std::memory_order_acquire);
}

bool AudioCore::enqueueMidi(const MidiWireEvent& ev) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    MidiWireEvent stamped = ev;
    stamped.enqueueSeq = nextEnqueueSeq_++;
    if (!midiRing_.push(stamped)) {
        return false;
    }
    controlBarrierEpoch_ += 1ULL;
    return true;
}

bool AudioCore::enqueueArpCommand(const ArpCommand& cmd) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    ArpCommand stamped = cmd;
    stamped.enqueueSeq = nextEnqueueSeq_++;
    if (!arpCommandRing_.push(stamped)) {
        return false;
    }
    controlBarrierEpoch_ += 1ULL;
    return true;
}

bool AudioCore::isValidPatchUpdate(const WKAudioPatchUpdate& update) noexcept {
    if (update.abiVersion != WK_AUDIO_PATCH_ABI_VERSION) {
        return false;
    }
    if ((update.updateFlags & WK_PATCH_FLAG_MASTER) != 0U && !std::isfinite(update.masterVolume)) {
        return false;
    }
    for (uint32_t i = 0U; i < WK_AUDIO_MAX_SLOTS; ++i) {
        if ((update.slotMask & static_cast<uint16_t>(1U << i)) == 0U) {
            continue;
        }
        const auto& slot = update.slots[i];
        if (slot.engineType > WK_ENGINE_EMPTY) {
            return false;
        }
        if ((update.updateFlags & WK_PATCH_FLAG_LEVELS) != 0U) {
            if (!std::isfinite(slot.mix.volume) || !std::isfinite(slot.mix.gain) || !std::isfinite(slot.mix.pan)) {
                return false;
            }
        }
        if ((update.updateFlags & WK_PATCH_FLAG_EFFECTS) != 0U) {
            if (slot.tone.additionalChannelEQCount > WK_AUDIO_MAX_EXTRA_EQS ||
                slot.tone.channelEQ.parametricBandCount > WK_AUDIO_MAX_EQ_BANDS) {
                return false;
            }
        }
    }
    for (uint32_t i = 0U; i < WK_AUDIO_MAX_BUSES; ++i) {
        if ((update.busMask & static_cast<uint8_t>(1U << i)) == 0U) {
            continue;
        }
        const auto& bus = update.buses[i];
        if ((update.updateFlags & WK_PATCH_FLAG_LEVELS) != 0U) {
            if (!std::isfinite(bus.mix.volume) || !std::isfinite(bus.mix.gain) || !std::isfinite(bus.mix.pan)) {
                return false;
            }
        }
        if ((update.updateFlags & WK_PATCH_FLAG_EFFECTS) != 0U) {
            if (bus.tone.additionalChannelEQCount > WK_AUDIO_MAX_EXTRA_EQS ||
                bus.tone.channelEQ.parametricBandCount > WK_AUDIO_MAX_EQ_BANDS) {
                return false;
            }
        }
    }
    return true;
}

bool AudioCore::enqueuePatchUpdate(const WKAudioPatchUpdate& update, bool isFadeFrame) noexcept {
    if (!patchStorage_ || !isValidPatchUpdate(update)) {
        return false;
    }
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }

    if (!isFadeFrame) {
        PatchCommand cmd{};
        cmd.enqueueSeq = nextEnqueueSeq_++;
        cmd.update = update;
        if (!patchStorage_->discretePatchRing.push(cmd)) {
            droppedPatchUpdates_.fetch_add(1ULL, std::memory_order_relaxed);
            return false;
        }
        controlBarrierEpoch_ += 1ULL;
        return true;
    }

    if (overflowFadeActive_ && (fadeSharedSlot_.load(std::memory_order_acquire) & 0x80U) == 0U) {
        overflowFadeActive_ = false;
    }

    if (!overflowFadeActive_) {
        PatchCommand cmd{};
        cmd.enqueueSeq = nextEnqueueSeq_++;
        cmd.update = update;
        if (patchStorage_->fadeRing.push(cmd)) {
            return true;
        }
        overflowFadeBarrierEpoch_ = controlBarrierEpoch_;
        overflowFadeActive_ = true;
        patchStorage_->fadeOverflowSlots[fadeWriterSlot_] = cmd;
        fadeWriterSlot_ = fadeSharedSlot_.exchange(
            static_cast<uint8_t>(fadeWriterSlot_ | 0x80U),
            std::memory_order_acq_rel) & 0x03U;
        return true;
    }

    if (overflowFadeBarrierEpoch_ != controlBarrierEpoch_) {
        droppedFadeUpdates_.fetch_add(1ULL, std::memory_order_relaxed);
        return false;
    }

    PatchCommand cmd{};
    cmd.enqueueSeq = nextEnqueueSeq_++;
    cmd.update = update;
    patchStorage_->fadeOverflowSlots[fadeWriterSlot_] = cmd;
    fadeWriterSlot_ = fadeSharedSlot_.exchange(
        static_cast<uint8_t>(fadeWriterSlot_ | 0x80U),
        std::memory_order_acq_rel) & 0x03U;
    coalescedFadeUpdates_.fetch_add(1ULL, std::memory_order_relaxed);
    return true;
}

bool AudioCore::setChannelMix(uint8_t slotIndex, const WKAudioChannelMix& mix) noexcept {
    if (slotIndex >= WK_AUDIO_MAX_SLOTS) {
        return false;
    }
    WKAudioPatchUpdate update{};
    update.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    update.updateFlags = WK_PATCH_FLAG_LEVELS;
    update.slotMask = static_cast<uint16_t>(1U << slotIndex);
    update.slots[slotIndex].mix = mix;
    return enqueuePatchUpdate(update, false);
}

bool AudioCore::setBusMix(uint8_t busIndex, const WKAudioBusMix& mix) noexcept {
    if (busIndex >= WK_AUDIO_MAX_BUSES) {
        return false;
    }
    WKAudioPatchUpdate update{};
    update.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    update.updateFlags = WK_PATCH_FLAG_LEVELS;
    update.busMask = static_cast<uint8_t>(1U << busIndex);
    update.buses[busIndex].mix = mix;
    return enqueuePatchUpdate(update, false);
}

bool AudioCore::setSoloSlots(uint16_t soloSlotMask) noexcept {
    WKAudioPatchUpdate update{};
    update.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    update.updateFlags = WK_PATCH_FLAG_SOLO;
    update.soloSlotMask = soloSlotMask;
    return enqueuePatchUpdate(update, false);
}

bool AudioCore::setTranspose(
    int8_t globalTranspose,
    bool hasGlobalTranspose,
    const int8_t slotTranspose[WK_AUDIO_MAX_SLOTS],
    uint16_t slotTransposeMask,
    const int8_t busTranspose[WK_AUDIO_MAX_BUSES],
    uint8_t busTransposeMask) noexcept {
    WKAudioPatchUpdate update{};
    update.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    update.updateFlags = WK_PATCH_FLAG_TRANSPOSE;
    update.globalTranspose = globalTranspose;
    update.hasGlobalTranspose = hasGlobalTranspose;
    update.slotMask = slotTransposeMask;
    update.busMask = busTransposeMask;
    if (slotTranspose != nullptr) {
        for (uint32_t i = 0U; i < WK_AUDIO_MAX_SLOTS; ++i) {
            if ((slotTransposeMask & static_cast<uint16_t>(1U << i)) != 0U) {
                update.slots[i].transpose = slotTranspose[i];
                update.slots[i].hasTranspose = true;
            }
        }
    }
    if (busTranspose != nullptr) {
        for (uint32_t i = 0U; i < WK_AUDIO_MAX_BUSES; ++i) {
            if ((busTransposeMask & static_cast<uint8_t>(1U << i)) != 0U) {
                update.buses[i].transpose = busTranspose[i];
                update.buses[i].hasTranspose = true;
            }
        }
    }
    return enqueuePatchUpdate(update, false);
}

bool AudioCore::tryGetPatchSnapshot(WKAudioPatchSnapshot& out) const noexcept {
    if (!patchStorage_) {
        return false;
    }
    const std::lock_guard<std::mutex> lock(snapshotReadMutex_);
    const uint8_t cur = snapshotSharedSlot_.load(std::memory_order_acquire);
    if ((cur & 0x80U) != 0U) {
        const uint8_t prev = snapshotSharedSlot_.exchange(snapshotReaderSlot_, std::memory_order_acq_rel);
        snapshotReaderSlot_ = prev & 0x03U;
    }
    out = patchStorage_->snapshotSlots[snapshotReaderSlot_];
    return true;
}

void AudioCore::applyPatchUpdateToRtState(const WKAudioPatchUpdate& update) noexcept {
    if (!patchStorage_) {
        return;
    }
    auto& rtPatch = patchStorage_->rtPatchState;
    const uint32_t flags = update.updateFlags;
    if ((flags & WK_PATCH_FLAG_SOLO) != 0U) {
        rtPatch.soloSlotMask = update.soloSlotMask;
    }
    if ((flags & WK_PATCH_FLAG_MASTER) != 0U) {
        rtPatch.masterVolume = update.masterVolume;
    }
    if ((flags & WK_PATCH_FLAG_TRANSPOSE) != 0U) {
        rtPatch.hasGlobalTranspose = update.hasGlobalTranspose;
        rtPatch.globalTranspose = update.globalTranspose;
    }

    for (uint32_t i = 0U; i < WK_AUDIO_MAX_SLOTS; ++i) {
        if ((update.slotMask & static_cast<uint16_t>(1U << i)) == 0U) {
            continue;
        }
        const auto& src = update.slots[i];
        auto& dst = rtPatch.slots[i];
        dst.engineType = src.engineType;
        if ((flags & WK_PATCH_FLAG_LEVELS) != 0U) {
            dst.mix = src.mix;
        }
        if ((flags & WK_PATCH_FLAG_EFFECTS) != 0U) {
            dst.tone = src.tone;
        }
        if ((flags & WK_PATCH_FLAG_MIDI) != 0U) {
            dst.hasArpeggiator = src.hasArpeggiator;
            dst.arpeggiator = src.arpeggiator;
            dst.hasMidiTransposer = src.hasMidiTransposer;
            dst.midiTransposer = src.midiTransposer;
            dst.hasTranspose = src.hasTranspose;
            dst.transpose = src.transpose;
        } else if ((flags & WK_PATCH_FLAG_TRANSPOSE) != 0U) {
            dst.hasTranspose = src.hasTranspose;
            dst.transpose = src.transpose;
        }
    }

    for (uint32_t i = 0U; i < WK_AUDIO_MAX_BUSES; ++i) {
        if ((update.busMask & static_cast<uint8_t>(1U << i)) == 0U) {
            continue;
        }
        const auto& src = update.buses[i];
        auto& dst = rtPatch.buses[i];
        if ((flags & WK_PATCH_FLAG_LEVELS) != 0U) {
            dst.mix = src.mix;
        }
        if ((flags & WK_PATCH_FLAG_EFFECTS) != 0U) {
            dst.tone = src.tone;
        }
        if ((flags & WK_PATCH_FLAG_MIDI) != 0U) {
            dst.hasArpeggiator = src.hasArpeggiator;
            dst.arpeggiator = src.arpeggiator;
            dst.hasMidiTransposer = src.hasMidiTransposer;
            dst.midiTransposer = src.midiTransposer;
            dst.hasTranspose = src.hasTranspose;
            dst.transpose = src.transpose;
        } else if ((flags & WK_PATCH_FLAG_TRANSPOSE) != 0U) {
            dst.hasTranspose = src.hasTranspose;
            dst.transpose = src.transpose;
        }
    }

    appliedPatchEpoch_ += 1ULL;
    rtPatch.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    rtPatch.patchEpoch = appliedPatchEpoch_;
}

void AudioCore::publishPatchSnapshot() noexcept {
    if (!patchStorage_) {
        return;
    }
    patchStorage_->snapshotSlots[snapshotWriterSlot_] = patchStorage_->rtPatchState;
    const uint8_t prev = snapshotSharedSlot_.exchange(
        static_cast<uint8_t>(snapshotWriterSlot_ | 0x80U),
        std::memory_order_acq_rel);
    snapshotWriterSlot_ = prev & 0x03U;
}

bool AudioCore::publishInstrument(std::unique_ptr<InstrumentBundle>& bundle) noexcept {
    if (!bundle) {
        return false;
    }
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    if (!instrumentPublicationRing_.push(bundle.get())) {
        return false;
    }
    bundle.release();
    return true;
}

AudioCore::SlotPublishResult AudioCore::publishSlotInstrumentStatus(
    uint8_t slotIndex,
    std::unique_ptr<InstrumentBundle>& bundle) noexcept {
    if (slotIndex >= WK_AUDIO_MAX_SLOTS) {
        return SlotPublishResult::invalidSlot;
    }
    if (!bundle) {
        return SlotPublishResult::invalidBundle;
    }
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return SlotPublishResult::shutdown;
    }
    const SlotInstrumentCommand cmd{slotIndex, bundle.get()};
    if (!slotPublicationRing_.push(cmd)) {
        return SlotPublishResult::queueFull;
    }
    bundle.release();
    return SlotPublishResult::ok;
}

bool AudioCore::publishSlotInstrument(uint8_t slotIndex, std::unique_ptr<InstrumentBundle>& bundle) noexcept {
    return publishSlotInstrumentStatus(slotIndex, bundle) == SlotPublishResult::ok;
}

bool AudioCore::clearSlotInstrument(uint8_t slotIndex) noexcept {
    if (slotIndex >= WK_AUDIO_MAX_SLOTS) {
        return false;
    }
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    const SlotInstrumentCommand cmd{slotIndex, nullptr};
    return slotPublicationRing_.push(cmd);
}

const InstrumentBundle* AudioCore::activeSlotInstrumentForTest(uint8_t slotIndex) const noexcept {
    if (slotIndex >= WK_AUDIO_MAX_SLOTS) {
        return nullptr;
    }
    return activeSlotInstruments_[slotIndex];
}

uint32_t AudioCore::synthScratchMaxFramesForTest() const noexcept {
    return synthScratchBuffers_ ? synthScratchBuffers_->maxFrames : 0U;
}

const void* AudioCore::synthScratchStoragePtrForTest() const noexcept {
    return (synthScratchBuffers_ && synthScratchBuffers_->valid())
               ? synthScratchBuffers_->storage.data()
               : nullptr;
}

bool AudioCore::collectRetiredInstrument() noexcept {
    const std::lock_guard<std::mutex> retirementLock(retirementConsumerMutex_);
    InstrumentBundle* resource = nullptr;
    if (preferSlotRetiredNext_) {
        if (slotRetiredRing_.pop(resource)) {
            preferSlotRetiredNext_ = false;
            delete resource;
            return true;
        }
        if (retiredInstrumentRing_.pop(resource)) {
            preferSlotRetiredNext_ = true;
            delete resource;
            return true;
        }
    } else {
        if (retiredInstrumentRing_.pop(resource)) {
            preferSlotRetiredNext_ = true;
            delete resource;
            return true;
        }
        if (slotRetiredRing_.pop(resource)) {
            preferSlotRetiredNext_ = false;
            delete resource;
            return true;
        }
    }
    return false;
}

void AudioCore::applySlotInstrumentPublicationsAtBlockBoundary() noexcept {
    for (uint32_t i = 0U; i < kSlotInstrumentQueueCapacity; ++i) {
        SlotInstrumentCommand cmd{};
        if (!slotPublicationRing_.peek(cmd)) {
            break;
        }
        if (cmd.slotIndex >= WK_AUDIO_MAX_SLOTS) {
            slotPublicationRing_.pop(cmd);
            continue;
        }
        InstrumentBundle* previous = activeSlotInstruments_[cmd.slotIndex];
        if (previous != nullptr && slotRetiredRing_.queuedCount() >= kSlotInstrumentQueueCapacity) {
            // Defer replacement/unload until control thread frees retirement capacity.
            break;
        }
        slotPublicationRing_.pop(cmd);
        activeSlotInstruments_[cmd.slotIndex] = cmd.bundle;
        if (previous != nullptr) {
            const bool retired = slotRetiredRing_.push(previous);
            (void)retired; // Guaranteed by reservation check and single RT producer.
        }
    }
}

void AudioCore::applyInstrumentPublicationAtBlockBoundary() noexcept {
    InstrumentBundle* replacement = nullptr;
    if (!instrumentPublicationRing_.peek(replacement)) {
        return;
    }
    // The render thread is the sole retirement producer. The control consumer
    // can only free capacity, so this reservation remains valid through push.
    if (activeInstrument_ != nullptr && retiredInstrumentRing_.queuedCount() >= kInstrumentQueueCapacity) {
        return;
    }
    instrumentPublicationRing_.pop(replacement);
    InstrumentBundle* previous = activeInstrument_;
    activeInstrument_ = replacement;
    if (previous != nullptr) {
        const bool retired = retiredInstrumentRing_.push(previous);
        (void)retired; // Guaranteed by the reservation above and single producer.
    }
}

bool AudioCore::popDispatchedMidi(MidiWireEvent& out) noexcept {
    return dispatchedTraceRing_.pop(out);
}

void AudioCore::setModWheel(uint8_t value) noexcept {
    const uint8_t clamped = std::min<uint8_t>(value, 127U);
    modWheel_.store(clamped, std::memory_order_release);
}

void AudioCore::setMasterGain(float linearGain) noexcept {
    if (!std::isfinite(linearGain)) {
        return;
    }
    const float clamped = std::clamp(linearGain, 0.0f, 2.0f);
    masterGain_.store(clamped, std::memory_order_release);
}

bool AudioCore::setMixerRoutingMatrix(const MixerRoutingMatrix& routing) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire) ||
        activeCallbacks_.load(std::memory_order_acquire) != 0U ||
        sessionActive_.load(std::memory_order_acquire) ||
        !mixer_) {
        return false;
    }
    mixer_->setRoutingMatrix(routing);
    return true;
}

bool AudioCore::setMixerMasterPan(double pan) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire) ||
        activeCallbacks_.load(std::memory_order_acquire) != 0U ||
        sessionActive_.load(std::memory_order_acquire) ||
        !mixer_) {
        return false;
    }
    mixer_->setMasterPan(pan);
    return true;
}

bool AudioCore::setMixerRampSamples(uint32_t rampSamples) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire) ||
        activeCallbacks_.load(std::memory_order_acquire) != 0U ||
        sessionActive_.load(std::memory_order_acquire) ||
        !mixer_) {
        return false;
    }
    mixer_->setRampSamples(rampSamples);
    return true;
}

bool AudioCore::setMixerPanMode(MixerPanMode mode) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire) ||
        activeCallbacks_.load(std::memory_order_acquire) != 0U ||
        sessionActive_.load(std::memory_order_acquire) ||
        !mixer_) {
        return false;
    }
    mixer_->setPanMode(mode);
    return true;
}

void AudioCore::render(
    float* outLeft,
    float* outRight,
    uint32_t frameCount,
    double sampleRate,
    uint64_t renderDurationNs,
    bool hostDiscontinuity,
    uint64_t sampleTime) noexcept {
    static constexpr std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> kEmptySlotInputs{};
    renderInternal(
        kEmptySlotInputs,
        true,
        outLeft,
        outRight,
        frameCount,
        sampleRate,
        renderDurationNs,
        hostDiscontinuity,
        sampleTime);
}

void AudioCore::renderWithSlotInputs(
    const std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS>& slotInputs,
    float* outLeft,
    float* outRight,
    uint32_t frameCount,
    double sampleRate,
    uint64_t renderDurationNs,
    bool hostDiscontinuity,
    uint64_t sampleTime) noexcept {
    renderInternal(
        slotInputs,
        false,
        outLeft,
        outRight,
        frameCount,
        sampleRate,
        renderDurationNs,
        hostDiscontinuity,
        sampleTime);
}

void AudioCore::renderInternal(
    const std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS>& slotInputs,
    bool allowSlotSynthesis,
    float* outLeft,
    float* outRight,
    uint32_t frameCount,
    double sampleRate,
    uint64_t renderDurationNs,
    bool hostDiscontinuity,
    uint64_t sampleTime) noexcept {
    if (frameCount > format_.maxFramesPerSlice) {
        // The host exceeded its negotiated slice. Define every output sample and
        // reject the entire callback without partially advancing MIDI/ARP or synth
        // state; metricActiveVoiceCount_ intentionally preserves the last live count.
        if (outLeft != nullptr) {
            std::memset(outLeft, 0, static_cast<size_t>(frameCount) * sizeof(float));
        }
        if (outRight != nullptr) {
            std::memset(outRight, 0, static_cast<size_t>(frameCount) * sizeof(float));
        }

        ++rejectedOversizedRenderRequests_;
        uint64_t callbacks = metricCallbackCount_.load(std::memory_order_relaxed);
        uint64_t xruns = metricXrunCount_.load(std::memory_order_relaxed);
        uint64_t maxNs = metricMaxRenderNs_.load(std::memory_order_relaxed);
        const uint64_t reqEpoch = requestedResetEpoch_.load(std::memory_order_acquire);
        if (reqEpoch != appliedResetEpoch_) {
            callbacks = 0ULL;
            xruns = 0ULL;
            maxNs = 0ULL;
            appliedResetEpoch_ = reqEpoch;
        }
        ++callbacks;
        ++xruns;
        maxNs = std::max(maxNs, renderDurationNs);

        const uint64_t sequence = seq_.load(std::memory_order_relaxed);
        seq_.store(sequence + 1ULL, std::memory_order_seq_cst);
        metricLastFrameCount_.store(frameCount, std::memory_order_relaxed);
        metricCallbackCount_.store(callbacks, std::memory_order_relaxed);
        metricXrunCount_.store(xruns, std::memory_order_relaxed);
        metricLastRenderNs_.store(renderDurationNs, std::memory_order_relaxed);
        metricMaxRenderNs_.store(maxNs, std::memory_order_relaxed);
        metricQueuedMidi_.store(midiRing_.queuedCount(), std::memory_order_relaxed);
        metricDroppedMidi_.store(midiRing_.droppedCount(), std::memory_order_relaxed);
        metricDroppedArpCommands_.store(arpCommandRing_.droppedCount(), std::memory_order_relaxed);
        metricAppliedResetEpoch_.store(appliedResetEpoch_, std::memory_order_relaxed);
        metricRejectedOversizedRenderRequests_.store(rejectedOversizedRenderRequests_, std::memory_order_relaxed);
        seq_.store(sequence + 2ULL, std::memory_order_release);
        return;
    }
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        if (outLeft != nullptr && frameCount > 0U) {
            std::memset(outLeft, 0, static_cast<size_t>(frameCount) * sizeof(float));
        }
        if (outRight != nullptr && frameCount > 0U) {
            std::memset(outRight, 0, static_cast<size_t>(frameCount) * sizeof(float));
        }
        metricActiveVoiceCount_.store(0U, std::memory_order_release);
        return;
    }
    applyInstrumentPublicationAtBlockBoundary();
    applySlotInstrumentPublicationsAtBlockBoundary();
    const uint32_t frames = frameCount;
    if (outLeft != nullptr && frames > 0U) {
        std::memset(outLeft, 0, static_cast<size_t>(frames) * sizeof(float));
    }
    if (outRight != nullptr && frames > 0U) {
        std::memset(outRight, 0, static_cast<size_t>(frames) * sizeof(float));
    }

    const uint64_t reqSessionEpoch = requestedSessionResetEpoch_.load(std::memory_order_acquire);
    if (reqSessionEpoch != appliedSessionResetEpoch_) {
        transport_.reset(transport_.bpm(), format_.sampleRate);
        appliedSessionResetEpoch_ = reqSessionEpoch;
    }

    auto& normalEvents = renderWorkspace_.normalEvents;
    auto& releaseEvents = renderWorkspace_.releaseEvents;
    auto& mergedEvents = renderWorkspace_.mergedEvents;
    BlockEventCollector collector{
        normalEvents.data(),
        0U,
        kNormalEventCapacity,
        releaseEvents.data(),
        0U,
        kReleaseEventCapacity,
        0ULL,
        0ULL,
        0U,
        0ULL};
    uint64_t seqCounter = 0ULL;

    // 0. Emit pending channel-panic recovery from any prior release-reserve exhaustion at offset 0.
    if (pendingPanicChannelMask_ != 0U) {
        const uint16_t maskToRecover = pendingPanicChannelMask_;
        pendingPanicChannelMask_ = 0U;
        for (uint8_t ch = 0U; ch < 16U; ++ch) {
            if ((maskToRecover & static_cast<uint16_t>(1U << ch)) != 0U) {
                AudioThreadArpScheduler::appendTimedEvent(
                    TimedMidiEvent{static_cast<uint8_t>(0xB0U | ch), 123U, 0U, 0U, seqCounter++, collector.currentBarrierEpoch},
                    collector);
                panicRecoveryCount_ += 1ULL;
            }
        }
    }

    // 1. Merge-drain discretePatchRing_, fadeRing_, arpCommandRing_, midiRing_, and fadeOverflowSlots_
    // in exact producer enqueueSeq order.
    const uint8_t fadeShared = fadeSharedSlot_.load(std::memory_order_acquire);
    if ((fadeShared & 0x80U) != 0U && patchStorage_) {
        fadeReaderSlot_ = fadeSharedSlot_.exchange(fadeReaderSlot_, std::memory_order_acq_rel) & 0x03U;
        hasPendingOverflowFade_ = true;
    }
    bool patchUpdatedThisBlock = false;
    while (true) {
        ArpCommand cmd{};
        MidiWireEvent ev{};
        const bool hasCmd = arpCommandRing_.peek(cmd);
        const bool hasMidi = midiRing_.peek(ev);
        const bool hasDiscrete = patchStorage_ && patchStorage_->discretePatchRing.peek(patchStorage_->scratchDiscretePatch);
        const bool hasFade = patchStorage_ && patchStorage_->fadeRing.peek(patchStorage_->scratchFadePatch);
        const bool hasOverflowFade = patchStorage_ && hasPendingOverflowFade_;
        if (!hasCmd && !hasMidi && !hasDiscrete && !hasFade && !hasOverflowFade) {
            break;
        }

        uint64_t minSeq = std::numeric_limits<uint64_t>::max();
        int source = -1;
        if (hasDiscrete && patchStorage_->scratchDiscretePatch.enqueueSeq < minSeq) {
            minSeq = patchStorage_->scratchDiscretePatch.enqueueSeq;
            source = 0;
        }
        if (hasFade && patchStorage_->scratchFadePatch.enqueueSeq < minSeq) {
            minSeq = patchStorage_->scratchFadePatch.enqueueSeq;
            source = 1;
        }
        if (hasOverflowFade && patchStorage_->fadeOverflowSlots[fadeReaderSlot_].enqueueSeq < minSeq) {
            minSeq = patchStorage_->fadeOverflowSlots[fadeReaderSlot_].enqueueSeq;
            source = 2;
        }
        if (hasCmd && cmd.enqueueSeq < minSeq) {
            minSeq = cmd.enqueueSeq;
            source = 3;
        }
        if (hasMidi && ev.enqueueSeq < minSeq) {
            minSeq = ev.enqueueSeq;
            source = 4;
        }

        if (source == 0) {
            patchStorage_->discretePatchRing.pop(patchStorage_->scratchDiscretePatch);
            applyPatchUpdateToRtState(patchStorage_->scratchDiscretePatch.update);
            patchUpdatedThisBlock = true;
        } else if (source == 1) {
            patchStorage_->fadeRing.pop(patchStorage_->scratchFadePatch);
            applyPatchUpdateToRtState(patchStorage_->scratchFadePatch.update);
            patchUpdatedThisBlock = true;
        } else if (source == 2) {
            applyPatchUpdateToRtState(patchStorage_->fadeOverflowSlots[fadeReaderSlot_].update);
            hasPendingOverflowFade_ = false;
            patchUpdatedThisBlock = true;
        } else if (source == 3) {
            arpCommandRing_.pop(cmd);
            if (cmd.type == 9U) { // SET_TRANSPORT_BPM
                transport_.setBpm(cmd.bpm);
            } else if (cmd.type == 10U) { // RESET_TRANSPORT
                transport_.resetBeatPosition(cmd.bpm);
            } else {
                arpScheduler_.applyCommand(
                    cmd,
                    transport_.currentBeatPico(),
                    collector,
                    seqCounter);
            }
        } else if (source == 4) {
            midiRing_.pop(ev);
            uint32_t clampedOffset = 0U;
            if (frames > 0U) {
                if (ev.sampleOffset >= frames) {
                    clampedOffset = frames - 1U;
                    invalidMidiOffsets_ += 1ULL;
                } else {
                    clampedOffset = ev.sampleOffset;
                }
            } else if (ev.sampleOffset > 0U) {
                invalidMidiOffsets_ += 1ULL;
            }
            AudioThreadArpScheduler::appendTimedEvent(
                TimedMidiEvent{ev.status, ev.data1, ev.data2, clampedOffset, seqCounter++, collector.currentBarrierEpoch},
                collector);
        } else {
            break;
        }
    }
    if (patchUpdatedThisBlock) {
        publishPatchSnapshot();
    }

    // 2. Advance sample-accurate transport for this render quantum.
    transport_.beginBlock(sampleTime, frames, sampleRate, hostDiscontinuity);

    // 3. Generate sample-accurate audio-thread arpeggiator events within [blockStart, blockEnd).
    arpScheduler_.processBlock(
        transport_,
        frames,
        collector,
        seqCounter);

    droppedBlockEvents_ += collector.droppedNormalEvents + collector.releaseReserveOverflows;
    releaseReserveOverflows_ += collector.releaseReserveOverflows;
    if (collector.releaseReserveOverflows > 0ULL && collector.pendingPanicChannelMask == 0U) {
        // Coalesced in-place to All Notes Off within releaseEvents counts as panic recovery.
        panicRecoveryCount_ += 1ULL;
    }
    pendingPanicChannelMask_ |= collector.pendingPanicChannelMask;

    // 4. Merge into prepared engine-owned storage and sort by (barrierEpoch, sampleOffset, seqIndex).
    size_t eventCount = 0U;
    for (size_t i = 0U; i < collector.normalCount; ++i) {
        mergedEvents[eventCount++] = normalEvents[i];
    }
    for (size_t i = 0U; i < collector.releaseCount; ++i) {
        mergedEvents[eventCount++] = releaseEvents[i];
    }

    if (eventCount > 1U) {
        std::sort(
            mergedEvents.begin(),
            mergedEvents.begin() + static_cast<ptrdiff_t>(eventCount),
            [](const TimedMidiEvent& a, const TimedMidiEvent& b) {
                if (a.barrierEpoch != b.barrierEpoch) {
                    return a.barrierEpoch < b.barrierEpoch;
                }
                if (a.sampleOffset != b.sampleOffset) {
                    return a.sampleOffset < b.sampleOffset;
                }
                return a.seqIndex < b.seqIndex;
            });
    }

    // 6. Dispatch ordered events at their exact sample offsets & update logical active-note mask.
    for (size_t i = 0; i < eventCount; ++i) {
        const auto& timed = mergedEvents[i];
        const uint8_t msgType = timed.status & 0xF0U;
        const uint8_t ch = timed.status & 0x0FU;
        if (msgType == 0xB0U && (timed.data1 & 0x7FU) == 1U) {
            setModWheel(static_cast<uint8_t>(timed.data2 & 0x7FU));
        } else if (msgType == 0xB0U && (timed.data1 & 0x7FU) == 123U) {
            activeNotesMask_[ch][0] = 0ULL;
            activeNotesMask_[ch][1] = 0ULL;
            uint32_t total = 0U;
            for (const auto& chMask : activeNotesMask_) {
                for (int w = 0; w < 2; ++w) {
                    uint64_t bits = chMask[w];
                    while (bits != 0ULL) {
                        bits &= (bits - 1ULL);
                        ++total;
                    }
                }
            }
            activeNoteCount_ = total;
        } else if (msgType == 0x90U && timed.data2 > 0U) {
            const uint8_t note = timed.data1 & 0x7FU;
            const uint64_t bit = 1ULL << (note & 63U);
            uint64_t& word = activeNotesMask_[ch][note >> 6U];
            if ((word & bit) == 0ULL) {
                word |= bit;
                activeNoteCount_ += 1U;
            }
        } else if (msgType == 0x80U || (msgType == 0x90U && timed.data2 == 0U)) {
            const uint8_t note = timed.data1 & 0x7FU;
            const uint64_t bit = 1ULL << (note & 63U);
            uint64_t& word = activeNotesMask_[ch][note >> 6U];
            if ((word & bit) != 0ULL) {
                word &= ~bit;
                if (activeNoteCount_ > 0U) {
                    activeNoteCount_ -= 1U;
                }
            }
        }
        dispatchedTraceRing_.push(MidiWireEvent{timed.status, timed.data1, timed.data2, timed.sampleOffset});
        dispatchedMidiEvents_ += 1ULL;
    }

    // 7. Execute optional per-slot synthesis (M3-1C) with sample-offset MIDI slicing,
    // then run engine-owned AudioMixer over RT-owned patch state and slot inputs.
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> effectiveSlotInputs = slotInputs;
    if (allowSlotSynthesis && synthScratchBuffers_ && synthScratchBuffers_->valid() && frames > 0U) {
        bool anySynthActive = false;
        std::array<inpraise::audio::sf2::SlotSynthHandle*, WK_AUDIO_MAX_SLOTS> synths{};
        for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
            auto* payload = inpraise::audio::sf2::inspectMutableSlotSynthBundle(activeSlotInstruments_[s]);
            if (payload != nullptr && payload->synth().valid()) {
                synths[s] = &payload->mutableSynth();
                anySynthActive = true;
            }
        }
        if (anySynthActive) {
            uint32_t cursor = 0U;
            size_t evIdx = 0U;
            auto renderRange = [&](uint32_t startFrame, uint32_t endFrame) noexcept {
                if (endFrame <= startFrame) return;
                const uint32_t subFrames = endFrame - startFrame;
                float* temp = synthScratchBuffers_->subTemp.data();
                for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
                    if (synths[s] == nullptr) continue;
                    synths[s]->renderUnweaved(temp, subFrames);
                    std::memcpy(synthScratchBuffers_->slotLeft(s) + startFrame,
                                temp,
                                static_cast<size_t>(subFrames) * sizeof(float));
                    std::memcpy(synthScratchBuffers_->slotRight(s) + startFrame,
                                temp + subFrames,
                                static_cast<size_t>(subFrames) * sizeof(float));
                }
            };

            while (evIdx < eventCount) {
                const TimedMidiEvent& ev = mergedEvents[evIdx];
                // Events are ordered by (barrierEpoch, sampleOffset, seqIndex) to
                // preserve TASK 012 release-reserve barriers. Clamping target to
                // [cursor, frames] keeps sub-block rendering strictly monotonic
                // and bounds-safe even if a later epoch carries an earlier offset (LOW-01).
                const uint32_t target = std::min<uint32_t>(ev.sampleOffset, frames);
                if (target > cursor) {
                    renderRange(cursor, target);
                    cursor = target;
                }
                for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
                    if (synths[s] != nullptr) {
                        synths[s]->handleMidiEvent(ev.status, ev.data1, ev.data2);
                    }
                }
                ++evIdx;
            }
            if (cursor < frames) {
                renderRange(cursor, frames);
            }
            uint32_t totalVoices = 0U;
            for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
                if (synths[s] != nullptr) {
                    totalVoices += static_cast<uint32_t>(std::max(0, synths[s]->activeVoiceCount()));
                    effectiveSlotInputs[s] = StereoBufferView{
                        synthScratchBuffers_->slotLeft(s),
                        synthScratchBuffers_->slotRight(s)};
                }
            }
            metricActiveVoiceCount_.store(totalVoices, std::memory_order_release);
        } else {
            metricActiveVoiceCount_.store(0U, std::memory_order_release);
        }
    } else if (allowSlotSynthesis) {
        // Zero-frame render or unavailable scratch buffers: reflect live post-adoption voice sum.
        uint32_t totalVoices = 0U;
        for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
            auto* payload = inpraise::audio::sf2::inspectMutableSlotSynthBundle(activeSlotInstruments_[s]);
            if (payload != nullptr && payload->synth().valid()) {
                totalVoices += static_cast<uint32_t>(std::max(0, payload->synth().activeVoiceCount()));
            }
        }
        metricActiveVoiceCount_.store(totalVoices, std::memory_order_release);
    } else {
        // renderWithSlotInputs() mixes external inputs and does not execute slot synthesis.
        metricActiveVoiceCount_.store(0U, std::memory_order_release);
    }

    if (mixer_ && patchStorage_ && outLeft != nullptr && outRight != nullptr && frames > 0U) {
        mixer_->processBlock(patchStorage_->rtPatchState, effectiveSlotInputs, outLeft, outRight, frames);
    }

    const uint64_t reqEpoch = requestedResetEpoch_.load(std::memory_order_acquire);
    uint64_t callbacks = metricCallbackCount_.load(std::memory_order_relaxed);
    uint64_t xruns = metricXrunCount_.load(std::memory_order_relaxed);
    uint64_t maxNs = metricMaxRenderNs_.load(std::memory_order_relaxed);

    if (reqEpoch != appliedResetEpoch_) {
        callbacks = 0;
        xruns = 0;
        maxNs = 0;
        appliedResetEpoch_ = reqEpoch;
    }

    callbacks += 1ULL;
    if (hostDiscontinuity) {
        xruns += 1ULL;
    }
    if (renderDurationNs > maxNs) {
        maxNs = renderDurationNs;
    }

    const uint64_t s = seq_.load(std::memory_order_relaxed);
    seq_.store(s + 1ULL, std::memory_order_seq_cst);

    metricSampleRate_.store(transport_.effectiveSampleRate(), std::memory_order_relaxed);
    metricChannelCount_.store(format_.channelCount, std::memory_order_relaxed);
    metricLastFrameCount_.store(frames, std::memory_order_relaxed);
    metricCallbackCount_.store(callbacks, std::memory_order_relaxed);
    metricXrunCount_.store(xruns, std::memory_order_relaxed);
    metricQueuedMidi_.store(midiRing_.queuedCount(), std::memory_order_relaxed);
    metricDroppedMidi_.store(midiRing_.droppedCount(), std::memory_order_relaxed);
    metricLastRenderNs_.store(renderDurationNs, std::memory_order_relaxed);
    metricMaxRenderNs_.store(maxNs, std::memory_order_relaxed);
    metricModWheel_.store(modWheel_.load(std::memory_order_acquire), std::memory_order_relaxed);
    metricAppliedResetEpoch_.store(appliedResetEpoch_, std::memory_order_relaxed);
    metricCurrentBeat_.store(transport_.currentBeat(), std::memory_order_relaxed);
    metricCurrentBpm_.store(transport_.bpm(), std::memory_order_relaxed);
    metricTransportSamples_.store(transport_.transportSamples(), std::memory_order_relaxed);
    metricTransportDiscontinuities_.store(transport_.discontinuityCount(), std::memory_order_relaxed);
    metricInvalidMidiOffsets_.store(invalidMidiOffsets_, std::memory_order_relaxed);
    metricDroppedArpCommands_.store(arpCommandRing_.droppedCount(), std::memory_order_relaxed);
    metricDispatchedMidiEvents_.store(dispatchedMidiEvents_, std::memory_order_relaxed);
    metricArpClockId_.store(arpScheduler_.clockId(), std::memory_order_relaxed);
    metricArpSequenceIndex_.store(arpScheduler_.sequenceIndex(), std::memory_order_relaxed);
    metricArpPulseIndex_.store(arpScheduler_.pulseIndex(), std::memory_order_relaxed);
    metricArpRejectedCallbacks_.store(arpScheduler_.rejectedCallbacks(), std::memory_order_relaxed);
    metricDroppedBlockEvents_.store(droppedBlockEvents_, std::memory_order_relaxed);
    metricDroppedTraceEvents_.store(dispatchedTraceRing_.droppedCount(), std::memory_order_relaxed);
    metricReleaseReserveOverflows_.store(releaseReserveOverflows_, std::memory_order_relaxed);
    metricPanicRecoveryCount_.store(panicRecoveryCount_, std::memory_order_relaxed);
    metricActiveNoteCount_.store(activeNoteCount_, std::memory_order_relaxed);
    metricRejectedOversizedRenderRequests_.store(rejectedOversizedRenderRequests_, std::memory_order_relaxed);
    metricAppliedPatchEpoch_.store(appliedPatchEpoch_, std::memory_order_relaxed);
    metricDroppedPatchUpdates_.store(droppedPatchUpdates_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    metricDroppedFadeUpdates_.store(droppedFadeUpdates_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    metricCoalescedFadeUpdates_.store(coalescedFadeUpdates_.load(std::memory_order_relaxed), std::memory_order_relaxed);

    seq_.store(s + 2ULL, std::memory_order_release);
}

void AudioCore::resetMetrics() noexcept {
    requestedResetEpoch_.fetch_add(1, std::memory_order_acq_rel);
}

bool AudioCore::trySnapshot(CoreMetricsSnapshot& out, uint32_t maxAttempts) const noexcept {
    const uint32_t limit = maxAttempts == 0U ? 1U : maxAttempts;
    for (uint32_t attempt = 0; attempt < limit; ++attempt) {
        const uint64_t s1 = seq_.load(std::memory_order_acquire);
        if ((s1 & 1ULL) != 0ULL) {
            continue;
        }

        CoreMetricsSnapshot candidate{};
        candidate.sampleRate = metricSampleRate_.load(std::memory_order_relaxed);
        candidate.channelCount = metricChannelCount_.load(std::memory_order_relaxed);
        candidate.lastFrameCount = metricLastFrameCount_.load(std::memory_order_relaxed);
        candidate.callbackCount = metricCallbackCount_.load(std::memory_order_relaxed);
        candidate.xrunCount = metricXrunCount_.load(std::memory_order_relaxed);
        candidate.queuedMidiEvents = metricQueuedMidi_.load(std::memory_order_relaxed);
        candidate.droppedMidiEvents = metricDroppedMidi_.load(std::memory_order_relaxed);
        candidate.lastRenderNs = metricLastRenderNs_.load(std::memory_order_relaxed);
        candidate.maxRenderNs = metricMaxRenderNs_.load(std::memory_order_relaxed);
        candidate.currentModWheel = metricModWheel_.load(std::memory_order_relaxed);
        candidate.appliedResetEpoch = metricAppliedResetEpoch_.load(std::memory_order_relaxed);
        candidate.currentBeat = metricCurrentBeat_.load(std::memory_order_relaxed);
        candidate.currentBpm = metricCurrentBpm_.load(std::memory_order_relaxed);
        candidate.transportSamples = metricTransportSamples_.load(std::memory_order_relaxed);
        candidate.transportDiscontinuities = metricTransportDiscontinuities_.load(std::memory_order_relaxed);
        candidate.invalidMidiOffsets = metricInvalidMidiOffsets_.load(std::memory_order_relaxed);
        candidate.droppedArpCommands = metricDroppedArpCommands_.load(std::memory_order_relaxed);
        candidate.dispatchedMidiEvents = metricDispatchedMidiEvents_.load(std::memory_order_relaxed);
        candidate.arpClockId = metricArpClockId_.load(std::memory_order_relaxed);
        candidate.arpSequenceIndex = metricArpSequenceIndex_.load(std::memory_order_relaxed);
        candidate.arpPulseIndex = metricArpPulseIndex_.load(std::memory_order_relaxed);
        candidate.arpRejectedCallbacks = metricArpRejectedCallbacks_.load(std::memory_order_relaxed);
        candidate.droppedBlockEvents = metricDroppedBlockEvents_.load(std::memory_order_relaxed);
        candidate.droppedTraceEvents = metricDroppedTraceEvents_.load(std::memory_order_relaxed);
        candidate.releaseReserveOverflows = metricReleaseReserveOverflows_.load(std::memory_order_relaxed);
        candidate.panicRecoveryCount = metricPanicRecoveryCount_.load(std::memory_order_relaxed);
        candidate.activeNoteCount = metricActiveNoteCount_.load(std::memory_order_relaxed);
        candidate.rejectedOversizedRenderRequests = metricRejectedOversizedRenderRequests_.load(std::memory_order_relaxed);
        candidate.appliedPatchEpoch = metricAppliedPatchEpoch_.load(std::memory_order_relaxed);
        candidate.droppedPatchUpdates = metricDroppedPatchUpdates_.load(std::memory_order_relaxed);
        candidate.droppedFadeUpdates = metricDroppedFadeUpdates_.load(std::memory_order_relaxed);
        candidate.coalescedFadeUpdates = metricCoalescedFadeUpdates_.load(std::memory_order_relaxed);

        std::atomic_thread_fence(std::memory_order_seq_cst);
        const uint64_t s2 = seq_.load(std::memory_order_seq_cst);
        if (s1 == s2) {
            out = candidate;
            return true;
        }
    }
    return false;
}

CoreMetricsSnapshot AudioCore::snapshot() const noexcept {
    CoreMetricsSnapshot out{};
    while (!trySnapshot(out, 64U)) {
        std::this_thread::yield();
    }
    return out;
}

} // namespace inpraise::core
