#include "AudioCore.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <mutex>
#include <thread>

namespace inpraise::core {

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

AudioCore::AudioCore(const AudioFormatContract& format) noexcept {
    if (format.isValid()) {
        format_ = format;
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
           metricActiveNoteCount_.is_lock_free();
}

bool AudioCore::prepare(const AudioFormatContract& format) noexcept {
    // Reconfiguration resets both producer rings and their shared sequence source.
    // Serialize against control producers before inspecting/resetting that state.
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    if (activeCallbacks_.load(std::memory_order_acquire) != 0U ||
        sessionActive_.load(std::memory_order_acquire)) {
        return false;
    }
    if (!format.isValid()) {
        return false;
    }
    format_ = format;
    midiRing_.reset();
    arpCommandRing_.reset();
    dispatchedTraceRing_.reset();
    transport_.reset(120.0, format.sampleRate);
    arpScheduler_.reset();
    invalidMidiOffsets_ = 0ULL;
    nextEnqueueSeq_ = 1ULL;
    dispatchedMidiEvents_ = 0ULL;
    droppedBlockEvents_ = 0ULL;
    releaseReserveOverflows_ = 0ULL;
    panicRecoveryCount_ = 0ULL;
    pendingPanicChannelMask_ = 0U;
    activeNotesMask_ = {};
    activeNoteCount_ = 0U;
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
    sessionActive_.store(false, std::memory_order_release);
    sessionGeneration_.fetch_add(1, std::memory_order_acq_rel);
}

bool AudioCore::enterCallback(uint64_t expectedGeneration) noexcept {
    activeCallbacks_.fetch_add(1, std::memory_order_acq_rel);
    if (shutdownRequested_.load(std::memory_order_acquire) ||
        !sessionActive_.load(std::memory_order_acquire) ||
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
    return midiRing_.push(stamped);
}

bool AudioCore::enqueueArpCommand(const ArpCommand& cmd) noexcept {
    const std::lock_guard<std::mutex> producerLock(producerMutex_);
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return false;
    }
    ArpCommand stamped = cmd;
    stamped.enqueueSeq = nextEnqueueSeq_++;
    return arpCommandRing_.push(stamped);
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

bool AudioCore::collectRetiredInstrument() noexcept {
    const std::lock_guard<std::mutex> retirementLock(retirementConsumerMutex_);
    InstrumentBundle* resource = nullptr;
    if (!retiredInstrumentRing_.pop(resource)) {
        return false;
    }
    delete resource;
    return true;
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

void AudioCore::render(
    float* outLeft,
    float* outRight,
    uint32_t frameCount,
    double sampleRate,
    uint64_t renderDurationNs,
    bool hostDiscontinuity,
    uint64_t sampleTime) noexcept {
    if (frameCount > format_.maxFramesPerSlice) {
        // The host exceeded its negotiated slice. Define every output sample and
        // reject the entire callback without partially advancing MIDI/ARP state.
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
        return;
    }
    applyInstrumentPublicationAtBlockBoundary();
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

    // 1. Merge-drain arpCommandRing_ and midiRing_ in exact producer enqueueSeq order.
    while (true) {
        ArpCommand cmd{};
        MidiWireEvent ev{};
        const bool hasCmd = arpCommandRing_.peek(cmd);
        const bool hasMidi = midiRing_.peek(ev);
        if (!hasCmd && !hasMidi) {
            break;
        }
        const bool takeCmd = hasCmd && (!hasMidi || cmd.enqueueSeq <= ev.enqueueSeq);
        if (takeCmd) {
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
        } else {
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
        }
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
