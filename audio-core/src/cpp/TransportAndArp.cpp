#include "TransportAndArp.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace inpraise::core {

namespace {

uint8_t clampPatternLen(uint8_t value) noexcept {
    if (value < 1U) return 1U;
    if (value > 16U) return 16U;
    return value;
}

uint8_t clampOctaves(uint8_t value) noexcept {
    if (value < 1U) return 1U;
    if (value > 4U) return 4U;
    return value;
}

uint8_t clampVariation(uint8_t value) noexcept {
    if (value < 1U) return 1U;
    if (value > 4U) return 4U;
    return value;
}

class KotlinXorWowRandom {
public:
    KotlinXorWowRandom(uint32_t seed1, uint32_t seed2) noexcept
        : x_(seed1),
          y_(seed2),
          z_(0U),
          w_(0U),
          v_(~seed1),
          addend_((seed1 << 10U) ^ (seed2 >> 4U)) {
        for (int i = 0; i < 64; ++i) {
            (void)nextBits32();
        }
    }

    uint32_t nextBits32() noexcept {
        uint32_t t = x_;
        t ^= (t >> 2U);
        x_ = y_;
        y_ = z_;
        z_ = w_;
        const uint32_t v0 = v_;
        w_ = v0;
        t = (t ^ (t << 1U)) ^ v0 ^ (v0 << 4U);
        v_ = t;
        addend_ += 362437U;
        return t + addend_;
    }

    size_t nextInt(size_t upperBound) noexcept {
        if (upperBound <= 1U) {
            return 0U;
        }
        const uint32_t n = static_cast<uint32_t>(upperBound);
        if ((n & (0U - n)) == n) {
            uint32_t tmp = n;
            uint32_t tz = 0U;
            while ((tmp & 1U) == 0U) {
                tmp >>= 1U;
                ++tz;
            }
            return static_cast<size_t>(nextBits32() >> (32U - tz));
        }
        while (true) {
            const uint32_t bits = nextBits32() >> 1U;
            const uint32_t val = bits % n;
            // Wraparound check matching Kotlin/JVM `(bits - val + (n - 1)) >= 0` in 32-bit two's complement
            const uint32_t sum = bits - val + (n - 1U);
            if ((sum & 0x80000000U) == 0U) {
                return static_cast<size_t>(val);
            }
        }
    }

private:
    uint32_t x_{0U};
    uint32_t y_{0U};
    uint32_t z_{0U};
    uint32_t w_{0U};
    uint32_t v_{0U};
    uint32_t addend_{0U};
};

bool isReleaseOrPanicEvent(const TimedMidiEvent& ev) noexcept {
    const uint8_t msg = ev.status & 0xF0U;
    if (msg == 0x80U) {
        return true;
    }
    if (msg == 0x90U && ev.data2 == 0U) {
        return true;
    }
    if (msg == 0xB0U && (ev.data1 & 0x7FU) == 123U) {
        return true;
    }
    return false;
}

template <typename T, typename Less>
void stableInsertionSort(T* data, size_t count, Less less) noexcept {
    for (size_t i = 1U; i < count; ++i) {
        const T key = data[i];
        size_t j = i;
        while (j > 0U && less(key, data[j - 1U])) {
            data[j] = data[j - 1U];
            --j;
        }
        data[j] = key;
    }
}

} // namespace

// MARK: - AudioThreadBeatTransport

void AudioThreadBeatTransport::reset(double initialBpm, double initialSampleRate) noexcept {
    bpm_ = std::isfinite(initialBpm) ? std::clamp(initialBpm, 20.0, 400.0) : 120.0;
    effectiveSampleRate_ = (std::isfinite(initialSampleRate) && initialSampleRate >= 8000.0 && initialSampleRate <= 384000.0)
        ? initialSampleRate
        : 48000.0;
    transportSamples_ = 0ULL;
    blockStartBeatPico_ = 0ULL;
    blockEndBeatPico_ = 0ULL;
    subPicoRemainder_ = 0.0;
    hasTimelineAnchor_ = false;
    hasHostSampleTime_ = false;
    expectedNextSampleTime_ = 0ULL;
    discontinuityCount_ = 0ULL;
}

void AudioThreadBeatTransport::setBpm(double bpm) noexcept {
    if (std::isfinite(bpm)) {
        bpm_ = std::clamp(bpm, 20.0, 400.0);
    }
}

void AudioThreadBeatTransport::resetBeatPosition(double beat) noexcept {
    const double clampedBeat = (std::isfinite(beat) && beat >= 0.0) ? beat : 0.0;
    const uint64_t pico = static_cast<uint64_t>(std::llround(clampedBeat * static_cast<double>(kBeatScale)));
    blockStartBeatPico_ = pico;
    blockEndBeatPico_ = pico;
    subPicoRemainder_ = 0.0;
}

void AudioThreadBeatTransport::beginBlock(
    uint64_t hostSampleTime,
    uint32_t frameCount,
    double sampleRate,
    bool hostDiscontinuity) noexcept {
    if (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0) {
        effectiveSampleRate_ = sampleRate;
    }

    const bool validSampleTime = (hostSampleTime != std::numeric_limits<uint64_t>::max());

    if (!hasTimelineAnchor_) {
        hasTimelineAnchor_ = true;
        if (hostDiscontinuity) {
            discontinuityCount_ += 1ULL;
        }
        if (validSampleTime) {
            hasHostSampleTime_ = true;
            expectedNextSampleTime_ = hostSampleTime + static_cast<uint64_t>(frameCount);
        } else {
            hasHostSampleTime_ = false;
        }
    } else {
        const bool sampleJump = hasHostSampleTime_ && validSampleTime && (hostSampleTime != expectedNextSampleTime_);
        if (hostDiscontinuity || sampleJump) {
            discontinuityCount_ += 1ULL;
        }
        if (validSampleTime) {
            hasHostSampleTime_ = true;
            expectedNextSampleTime_ = hostSampleTime + static_cast<uint64_t>(frameCount);
        } else {
            hasHostSampleTime_ = false;
        }
    }

    blockStartBeatPico_ = blockEndBeatPico_;
    if (frameCount > 0U) {
        const double exactPico =
            (static_cast<double>(frameCount) * bpm_ * static_cast<double>(kBeatScale)) /
            (60.0 * effectiveSampleRate_);
        const double totalPico = exactPico + subPicoRemainder_;
        const uint64_t addPico = static_cast<uint64_t>(std::floor(totalPico));
        subPicoRemainder_ = totalPico - static_cast<double>(addPico);
        blockEndBeatPico_ = blockStartBeatPico_ + addPico;
        transportSamples_ += static_cast<uint64_t>(frameCount);
    }
}

uint32_t AudioThreadBeatTransport::beatToSampleOffset(uint64_t targetBeatPico, uint32_t frameCount) const noexcept {
    if (frameCount == 0U || targetBeatPico <= blockStartBeatPico_) {
        return 0U;
    }
    const uint64_t diffPico = targetBeatPico - blockStartBeatPico_;
    const double samplesPerPico = (60.0 * effectiveSampleRate_) / (bpm_ * static_cast<double>(kBeatScale));
    const long long rounded = std::llround(static_cast<double>(diffPico) * samplesPerPico);
    if (rounded <= 0LL) {
        return 0U;
    }
    if (rounded >= static_cast<long long>(frameCount)) {
        return frameCount - 1U;
    }
    return static_cast<uint32_t>(rounded);
}

// MARK: - AudioThreadArpScheduler

uint64_t AudioThreadArpScheduler::ratePicobeats(uint8_t rate) noexcept {
    switch (rate) {
    case 0: return 1000000000000ULL; // Quarter: 1.0
    case 1: return 750000000000ULL;  // EighthDotted: 0.75
    case 2: return 500000000000ULL;  // Eighth: 0.5
    case 3: return 333333333333ULL;  // EighthTriplet: 1/3
    case 4: return 375000000000ULL;  // SixteenthDotted: 0.375
    case 5: return 250000000000ULL;  // Sixteenth: 0.25
    case 6: return 166666666667ULL;  // SixteenthTriplet: 1/6
    case 7: return 125000000000ULL;  // ThirtySecond: 0.125
    default: return 250000000000ULL;
    }
}

void AudioThreadArpScheduler::reset() noexcept {
    params_ = ArpParamsData{};
    inputs_.fill(HeldSlot{});
    pulseNotes_.fill(0);
    pulseCount_ = 0U;
    orderCounter_ = 0ULL;
    runtimeId_ = 1ULL;
    clockId_ = 0ULL;
    runStage_ = 0;
    sequenceIndex_ = 0ULL;
    pulseIndex_ = 0ULL;
    gridEpoch_ = 0;
    arpBusHash_ = 0;
    hasArpBus_ = false;
    clockActive_ = false;
    nextStepBeatPico_ = 0ULL;
    rejectedCallbacks_ = 0ULL;
    fallbackPrngState_ = 0x12345678U;
}

void AudioThreadArpScheduler::appendTimedEvent(
    const TimedMidiEvent& ev,
    BlockEventCollector& collector) noexcept {
    if (isReleaseOrPanicEvent(ev)) {
        if (collector.releaseEvents != nullptr && collector.releaseCount < collector.maxRelease) {
            collector.releaseEvents[collector.releaseCount++] = ev;
            return;
        }
        collector.releaseReserveOverflows += 1ULL;
        const uint8_t ch = static_cast<uint8_t>(ev.status & 0x0FU);
        const uint16_t chBit = static_cast<uint16_t>(1U << ch);
        const bool isAllNotesOff = ((ev.status & 0xF0U) == 0xB0U && (ev.data1 & 0x7FU) == 123U);

        if (collector.releaseEvents != nullptr && collector.maxRelease > 0U) {
            bool alreadyHasPanic = false;
            for (size_t i = 0U; i < collector.releaseCount; ++i) {
                const auto& existing = collector.releaseEvents[i];
                if ((existing.status & 0xF0U) == 0xB0U &&
                    (existing.status & 0x0FU) == ch &&
                    (existing.data1 & 0x7FU) == 123U) {
                    alreadyHasPanic = true;
                    break;
                }
            }
            if (alreadyHasPanic) {
                return;
            }
            for (size_t i = collector.releaseCount; i > 0U; --i) {
                auto& existing = collector.releaseEvents[i - 1U];
                if ((existing.status & 0x0FU) == ch &&
                    !((existing.status & 0xF0U) == 0xB0U && (existing.data1 & 0x7FU) == 123U)) {
                    existing.status = static_cast<uint8_t>(0xB0U | ch);
                    existing.data1 = 123U;
                    existing.data2 = 0U;
                    if (isAllNotesOff) {
                        existing.sampleOffset = ev.sampleOffset;
                    }
                    return;
                }
            }
        }
        collector.pendingPanicChannelMask |= chBit;
        return;
    }

    if (collector.normalEvents != nullptr && collector.normalCount < collector.maxNormal) {
        collector.normalEvents[collector.normalCount++] = ev;
    } else {
        collector.droppedNormalEvents += 1ULL;
    }
}

void AudioThreadArpScheduler::kotlinXorWowSequence(
    uint32_t seed1,
    uint32_t seed2,
    size_t upperBound,
    uint32_t* outBits,
    size_t* outInts,
    size_t count) noexcept {
    KotlinXorWowRandom rngBits(seed1, seed2);
    KotlinXorWowRandom rngInts(seed1, seed2);
    for (size_t i = 0U; i < count; ++i) {
        if (outBits != nullptr) {
            outBits[i] = rngBits.nextBits32();
        }
        if (outInts != nullptr) {
            outInts[i] = rngInts.nextInt(upperBound);
        }
    }
}

void AudioThreadArpScheduler::emitMidi(
    uint8_t status,
    uint8_t data1,
    uint8_t data2,
    uint32_t sampleOffset,
    BlockEventCollector& collector,
    uint64_t& seqCounter) const noexcept {
    appendTimedEvent(
        TimedMidiEvent{status, data1, data2, sampleOffset, seqCounter++, collector.currentBarrierEpoch},
        collector);
}

bool AudioThreadArpScheduler::hasInputs() const noexcept {
    for (const auto& s : inputs_) {
        if (s.occupied) {
            return true;
        }
    }
    return false;
}

bool AudioThreadArpScheduler::allInputsDeferredRelease() const noexcept {
    bool any = false;
    for (const auto& s : inputs_) {
        if (s.occupied) {
            any = true;
            if (!s.deferredRelease) {
                return false;
            }
        }
    }
    return any;
}

void AudioThreadArpScheduler::resetCounters() noexcept {
    sequenceIndex_ = 0ULL;
    pulseIndex_ = 0ULL;
}

void AudioThreadArpScheduler::cancelClock() noexcept {
    clockId_ += 1ULL;
    clockActive_ = false;
}

void AudioThreadArpScheduler::releasePulse(
    uint32_t sampleOffset,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    const uint8_t ch = static_cast<uint8_t>(params_.channel & 0x0FU);
    for (size_t i = 0; i < pulseCount_; ++i) {
        emitMidi(static_cast<uint8_t>(0x80U | ch), pulseNotes_[i], 0U, sampleOffset, collector, seqCounter);
    }
    pulseCount_ = 0U;
}

void AudioThreadArpScheduler::startArp(uint64_t currentBeatPico) noexcept {
    if (!clockActive_) {
        clockActive_ = true;
        clockId_ += 1ULL;
        nextStepBeatPico_ = currentBeatPico + ratePicobeats(params_.rate);
    }
}

void AudioThreadArpScheduler::stopArpIfEmpty(
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    if (hasInputs()) {
        return;
    }
    if (params_.continuous && runStage_ >= 0) {
        releasePulse(0U, collector, seqCounter);
    } else {
        cancelClock();
        releasePulse(0U, collector, seqCounter);
        resetCounters();
    }
}

void AudioThreadArpScheduler::setEnabled(
    bool enabled,
    uint64_t currentBeatPico,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    params_.enabled = enabled;
    if (!enabled) {
        runStage_ = -1;
        cancelClock();
        releasePulse(0U, collector, seqCounter);
        resetCounters();
    } else {
        runStage_ = 0;
        if (hasInputs()) {
            startArp(currentBeatPico);
        }
    }
}

void AudioThreadArpScheduler::updateParams(
    const ArpParamsData& next,
    uint64_t currentBeatPico,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    const bool wasEnabled = params_.enabled;
    const bool wasLatch = params_.latch;
    params_ = next;
    params_.octaves = clampOctaves(params_.octaves);
    params_.variation = clampVariation(params_.variation);
    params_.patternLength = clampPatternLen(params_.patternLength);
    params_.channel = static_cast<uint8_t>(params_.channel & 0x0FU);
    if (params_.velocityStepCount > 16U) {
        params_.velocityStepCount = 16U;
    }

    if (wasLatch && !params_.latch) {
        releaseLatched(collector, seqCounter);
    }
    if (wasEnabled && !params_.enabled) {
        setEnabled(false, currentBeatPico, collector, seqCounter);
    } else if (!wasEnabled && params_.enabled) {
        setEnabled(true, currentBeatPico, collector, seqCounter);
    } else if (!params_.continuous && !hasInputs() && clockActive_) {
        stopArpIfEmpty(collector, seqCounter);
    }
}

void AudioThreadArpScheduler::noteOn(
    int32_t sourceId,
    uint8_t channel,
    uint8_t note,
    uint8_t velocity,
    bool replacesChord,
    uint64_t currentBeatPico) noexcept {
    const uint8_t ch = static_cast<uint8_t>(channel & 0x0FU);
    const uint8_t clampedNote = static_cast<uint8_t>(note & 0x7FU);

    if (replacesChord || (params_.latch && hasInputs() && allInputsDeferredRelease())) {
        inputs_.fill(HeldSlot{});
        if (!(params_.continuous && clockActive_)) {
            resetCounters();
        }
    }

    orderCounter_ += 1ULL;
    size_t freeIdx = kMaxHeldInputs;
    size_t matchIdx = kMaxHeldInputs;
    for (size_t i = 0; i < kMaxHeldInputs; ++i) {
        if (inputs_[i].occupied) {
            if (inputs_[i].sourceId == sourceId && inputs_[i].channel == ch && inputs_[i].note == clampedNote) {
                matchIdx = i;
                break;
            }
        } else if (freeIdx == kMaxHeldInputs) {
            freeIdx = i;
        }
    }

    const size_t targetIdx = (matchIdx != kMaxHeldInputs) ? matchIdx : freeIdx;
    if (targetIdx != kMaxHeldInputs) {
        inputs_[targetIdx] = HeldSlot{true, sourceId, ch, clampedNote, velocity, orderCounter_, false};
    }

    if (!(params_.continuous && clockActive_)) {
        resetCounters();
    }
    if (params_.enabled && runStage_ >= 0) {
        startArp(currentBeatPico);
    }
}

void AudioThreadArpScheduler::noteOff(
    int32_t sourceId,
    uint8_t channel,
    uint8_t note,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    const uint8_t ch = static_cast<uint8_t>(channel & 0x0FU);
    const uint8_t clampedNote = static_cast<uint8_t>(note & 0x7FU);
    for (size_t i = 0; i < kMaxHeldInputs; ++i) {
        if (inputs_[i].occupied && inputs_[i].sourceId == sourceId && inputs_[i].channel == ch && inputs_[i].note == clampedNote) {
            if (params_.latch) {
                inputs_[i].deferredRelease = true;
                return;
            }
            inputs_[i] = HeldSlot{};
            if (!params_.continuous) {
                resetCounters();
            }
            stopArpIfEmpty(collector, seqCounter);
            return;
        }
    }
}

void AudioThreadArpScheduler::releaseLatched(
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    for (auto& s : inputs_) {
        if (s.occupied && s.deferredRelease) {
            s = HeldSlot{};
        }
    }
    if (!params_.continuous) {
        resetCounters();
    }
    stopArpIfEmpty(collector, seqCounter);
}

void AudioThreadArpScheduler::disconnectSource(
    int32_t sourceId,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    bool anyRemoved = false;
    std::array<bool, 128> removedNotes{};
    for (auto& s : inputs_) {
        if (s.occupied && s.sourceId == sourceId) {
            removedNotes[s.note & 0x7FU] = true;
            s = HeldSlot{};
            anyRemoved = true;
        }
    }
    if (!anyRemoved) {
        return;
    }
    if (!params_.continuous) {
        resetCounters();
    }
    if (!hasInputs()) {
        stopArpIfEmpty(collector, seqCounter);
        return;
    }

    std::array<bool, 128> remainingNotes{};
    for (const auto& s : inputs_) {
        if (s.occupied) {
            remainingNotes[s.note & 0x7FU] = true;
        }
    }

    const uint8_t ch = static_cast<uint8_t>(params_.channel & 0x0FU);
    size_t keptCount = 0U;
    for (size_t i = 0; i < pulseCount_; ++i) {
        const uint8_t pNote = pulseNotes_[i] & 0x7FU;
        if (removedNotes[pNote] && !remainingNotes[pNote]) {
            emitMidi(static_cast<uint8_t>(0x80U | ch), pNote, 0U, 0U, collector, seqCounter);
        } else {
            pulseNotes_[keptCount++] = pNote;
        }
    }
    pulseCount_ = keptCount;
}

void AudioThreadArpScheduler::panic(
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    collector.currentBarrierEpoch += 1ULL;
    cancelClock();
    releasePulse(0U, collector, seqCounter);
    resetCounters();
    const uint8_t ch = static_cast<uint8_t>(params_.channel & 0x0FU);
    emitMidi(static_cast<uint8_t>(0xB0U | ch), 123U, 0U, 0U, collector, seqCounter);
    collector.currentBarrierEpoch += 1ULL;
}

void AudioThreadArpScheduler::applyCommand(
    const ArpCommand& cmd,
    uint64_t currentBeatPico,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    switch (cmd.type) {
    case 0: // UPDATE_PARAMS
        updateParams(cmd.params, currentBeatPico, collector, seqCounter);
        break;
    case 1: // SET_ENABLED
        setEnabled(cmd.flag, currentBeatPico, collector, seqCounter);
        break;
    case 2: // NOTE_ON
        noteOn(cmd.sourceId, cmd.channel, cmd.note, cmd.velocity, cmd.flag, currentBeatPico);
        break;
    case 3: // NOTE_OFF
        noteOff(cmd.sourceId, cmd.channel, cmd.note, collector, seqCounter);
        break;
    case 4: // RELEASE_LATCHED
        releaseLatched(collector, seqCounter);
        break;
    case 5: // DISCONNECT_SOURCE
        disconnectSource(cmd.sourceId, collector, seqCounter);
        break;
    case 6: // PANIC
        panic(collector, seqCounter);
        break;
    case 7: // UPDATE_GRID
        gridEpoch_ = cmd.gridEpoch;
        arpBusHash_ = cmd.arpBusHash;
        hasArpBus_ = cmd.hasArpBus;
        break;
    case 8: // REPLACE_RUNTIME
        cancelClock();
        releasePulse(0U, collector, seqCounter);
        resetCounters();
        runtimeId_ = cmd.runtimeId;
        break;
    default:
        break;
    }
}

size_t AudioThreadArpScheduler::buildSequence(std::array<ArpNoteVel, kMaxSequenceNotes>& outSeq) noexcept {
    auto& ordered = sequenceWorkspace_.ordered;
    auto& seenNotes = sequenceWorkspace_.seenNotes;
    auto& baseNotes = sequenceWorkspace_.baseNotes;
    auto& expanded = sequenceWorkspace_.expanded;
    auto& directed = sequenceWorkspace_.directed;
    size_t orderedCount = 0U;
    for (const auto& s : inputs_) {
        if (s.occupied) {
            ordered[orderedCount++] = s;
        }
    }
    if (orderedCount == 0U) {
        return 0U;
    }
    std::sort(ordered.begin(), ordered.begin() + static_cast<ptrdiff_t>(orderedCount),
              [](const HeldSlot& a, const HeldSlot& b) { return a.order < b.order; });

    seenNotes.fill(false);
    size_t baseCount = 0U;
    for (size_t i = 0; i < orderedCount; ++i) {
        const uint8_t n = ordered[i].note & 0x7FU;
        if (!seenNotes[n]) {
            seenNotes[n] = true;
            baseNotes[baseCount++] = ArpNoteVel{n, ordered[i].velocity};
        }
    }

    const uint8_t octaves = clampOctaves(params_.octaves);
    size_t expCount = 0U;
    for (uint8_t oct = 0U; oct < octaves; ++oct) {
        const uint16_t offset = static_cast<uint16_t>(oct) * 12U;
        for (size_t i = 0; i < baseCount && expCount < kMaxSequenceNotes; ++i) {
            const uint16_t shifted = static_cast<uint16_t>(baseNotes[i].note) + offset;
            const uint8_t clamped = static_cast<uint8_t>(std::min<uint16_t>(shifted, 127U));
            expanded[expCount++] = ArpNoteVel{clamped, baseNotes[i].velocity};
        }
    }
    if (expCount == 0U) {
        return 0U;
    }

    size_t dirCount = 0U;
    switch (params_.direction) {
    case 5: // AsPlayed
    case 4: // Random
        dirCount = expCount;
        std::copy_n(expanded.begin(), expCount, directed.begin());
        break;
    case 0: // Up
        dirCount = expCount;
        std::copy_n(expanded.begin(), expCount, directed.begin());
        stableInsertionSort(directed.data(), dirCount,
                            [](const ArpNoteVel& a, const ArpNoteVel& b) { return a.note < b.note; });
        break;
    case 1: // Down
        dirCount = expCount;
        std::copy_n(expanded.begin(), expCount, directed.begin());
        stableInsertionSort(directed.data(), dirCount,
                            [](const ArpNoteVel& a, const ArpNoteVel& b) { return a.note > b.note; });
        break;
    case 2: { // UpDown
        stableInsertionSort(expanded.data(), expCount,
                            [](const ArpNoteVel& a, const ArpNoteVel& b) { return a.note < b.note; });
        std::copy_n(expanded.begin(), expCount, directed.begin());
        dirCount = expCount;
        if (expCount > 2U) {
            for (size_t i = expCount - 2U; i >= 1U && dirCount < kMaxSequenceNotes; --i) {
                directed[dirCount++] = expanded[i];
                if (i == 1U) break;
            }
        }
        break;
    }
    case 3: { // OutsideIn
        stableInsertionSort(expanded.data(), expCount,
                            [](const ArpNoteVel& a, const ArpNoteVel& b) { return a.note < b.note; });
        size_t lo = 0U;
        size_t hi = expCount - 1U;
        while (lo <= hi && dirCount < kMaxSequenceNotes) {
            directed[dirCount++] = expanded[lo];
            if (lo != hi && dirCount < kMaxSequenceNotes) {
                directed[dirCount++] = expanded[hi];
            }
            lo += 1U;
            if (hi == 0U) break;
            hi -= 1U;
        }
        break;
    }
    default:
        dirCount = expCount;
        std::copy_n(expanded.begin(), expCount, directed.begin());
        break;
    }

    if (dirCount <= 1U) {
        std::copy_n(directed.begin(), dirCount, outSeq.begin());
        return dirCount;
    }

    const uint8_t variation = clampVariation(params_.variation);
    switch (variation) {
    case 1:
        std::copy_n(directed.begin(), dirCount, outSeq.begin());
        return dirCount;
    case 2:
        for (size_t i = 0; i < dirCount - 1U; ++i) {
            outSeq[i] = directed[i + 1U];
        }
        outSeq[dirCount - 1U] = directed[0];
        return dirCount;
    case 3:
        std::copy_n(directed.begin(), dirCount, outSeq.begin());
        for (size_t i = 0; i + 1U < dirCount; i += 2U) {
            std::swap(outSeq[i], outSeq[i + 1U]);
        }
        return dirCount;
    default:
        for (size_t i = 0; i < dirCount; ++i) {
            outSeq[i] = directed[dirCount - 1U - i];
        }
        return dirCount;
    }
}

size_t AudioThreadArpScheduler::randomStep(uint64_t stepBeatPico, size_t upperBound) noexcept {
    if (upperBound <= 1U) {
        return 0U;
    }
    if (!hasArpBus_) {
        uint32_t x = fallbackPrngState_;
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        fallbackPrngState_ = x == 0U ? 0x12345678U : x;
        return static_cast<size_t>(fallbackPrngState_) % upperBound;
    }
    const double stepBeat = static_cast<double>(stepBeatPico) / static_cast<double>(kBeatScale);
    uint64_t beatBits = 0ULL;
    std::memcpy(&beatBits, &stepBeat, sizeof(beatBits));
    const uint64_t busPart = static_cast<uint64_t>(static_cast<int64_t>(arpBusHash_) * 31LL);
    const uint64_t epochPart = static_cast<uint64_t>(static_cast<int64_t>(gridEpoch_) * 131LL);
    const uint64_t seed = busPart + epochPart + beatBits;
    const uint32_t seed1 = static_cast<uint32_t>(seed & 0xFFFFFFFFULL);
    const uint32_t seed2 = static_cast<uint32_t>((seed >> 32U) & 0xFFFFFFFFULL);
    KotlinXorWowRandom rng(seed1, seed2);
    return rng.nextInt(upperBound);
}

bool AudioThreadArpScheduler::playStep(
    uint64_t stepBeatPico,
    uint32_t sampleOffset,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    if (!hasInputs()) {
        if (params_.continuous && runStage_ >= 0) {
            releasePulse(sampleOffset, collector, seqCounter);
            sequenceIndex_ += 1ULL;
            const uint64_t len = static_cast<uint64_t>(clampPatternLen(params_.patternLength));
            const uint64_t cur = (pulseIndex_ < len) ? pulseIndex_ : 0ULL;
            pulseIndex_ = (cur + 1ULL) % len;
            return true;
        }
        cancelClock();
        releasePulse(sampleOffset, collector, seqCounter);
        return false;
    }

    releasePulse(sampleOffset, collector, seqCounter);
    if (runStage_ < 0) {
        cancelClock();
        return false;
    }

    auto& seq = sequenceWorkspace_.sequence;
    const size_t seqCount = buildSequence(seq);
    if (seqCount == 0U) {
        cancelClock();
        return false;
    }

    ArpNoteVel picked{};
    if (params_.direction == 4U) { // Random
        const size_t idx = randomStep(stepBeatPico, seqCount);
        picked = seq[idx];
    } else {
        const size_t stepIdx = static_cast<size_t>(sequenceIndex_ % static_cast<uint64_t>(seqCount));
        picked = seq[stepIdx];
        sequenceIndex_ = (sequenceIndex_ + 1ULL) % static_cast<uint64_t>(seqCount);
    }

    const uint64_t len = static_cast<uint64_t>(clampPatternLen(params_.patternLength));
    const uint64_t pIdx = (pulseIndex_ < len) ? pulseIndex_ : 0ULL;
    pulseIndex_ = (pIdx + 1ULL) % len;

    uint8_t outVel = 1U;
    if (params_.velocityStepCount > 0U) {
        const int32_t vStep = params_.velocitySteps[static_cast<size_t>(pIdx % params_.velocityStepCount)];
        if (vStep <= 0) {
            return true; // Rest step
        }
        outVel = static_cast<uint8_t>(std::clamp(vStep, 1, 127));
    } else {
        outVel = static_cast<uint8_t>(std::clamp<int>(picked.velocity, 1, 127));
    }

    if (pulseCount_ < kMaxPulseNotes) {
        pulseNotes_[pulseCount_++] = picked.note;
    }
    const uint8_t ch = static_cast<uint8_t>(params_.channel & 0x0FU);
    emitMidi(static_cast<uint8_t>(0x90U | ch), picked.note, outVel, sampleOffset, collector, seqCounter);
    return true;
}

bool AudioThreadArpScheduler::handleScheduledTick(
    uint64_t expectedRuntimeId,
    uint64_t expectedClockId,
    int32_t expectedGridEpoch,
    uint64_t stepBeatPico,
    uint32_t sampleOffset,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    if (!clockActive_ ||
        expectedRuntimeId != runtimeId_ ||
        expectedClockId != clockId_ ||
        expectedGridEpoch != gridEpoch_) {
        rejectedCallbacks_ += 1ULL;
        return false;
    }
    const bool keepGoing = playStep(stepBeatPico, sampleOffset, collector, seqCounter);
    if (keepGoing && clockActive_) {
        clockId_ += 1ULL;
        nextStepBeatPico_ = stepBeatPico + ratePicobeats(params_.rate);
    } else {
        clockActive_ = false;
    }
    return keepGoing;
}

void AudioThreadArpScheduler::processBlock(
    const AudioThreadBeatTransport& transport,
    uint32_t frameCount,
    BlockEventCollector& collector,
    uint64_t& seqCounter) noexcept {
    if (frameCount == 0U) {
        return;
    }
    const uint64_t blockEnd = transport.blockEndBeatPico();
    while (clockActive_ && nextStepBeatPico_ < blockEnd) {
        const uint64_t stepBeat = nextStepBeatPico_;
        const uint32_t offset = transport.beatToSampleOffset(stepBeat, frameCount);
        const uint64_t expectedRuntime = runtimeId_;
        const uint64_t expectedClock = clockId_;
        const int32_t expectedEpoch = gridEpoch_;
        if (!handleScheduledTick(
                expectedRuntime,
                expectedClock,
                expectedEpoch,
                stepBeat,
                offset,
                collector,
                seqCounter)) {
            break;
        }
    }
}

} // namespace inpraise::core
