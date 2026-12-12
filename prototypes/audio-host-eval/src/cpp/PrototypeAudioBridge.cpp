#include "PrototypeAudioBridge.hpp"

#include <algorithm>
#include <cmath>

namespace inpraise::prototype {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;

uint32_t nextPowerOfTwo(uint32_t v) noexcept {
    if (v < 2) {
        return 2;
    }
    --v;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    return v + 1;
}
}  // namespace

SpscInputRing::SpscInputRing(uint32_t capacityFrames) {
    const uint32_t cap = nextPowerOfTwo(capacityFrames);
    capacityMask_ = cap - 1;
    left_.assign(cap, 0.0f);
    right_.assign(cap, 0.0f);
}

void SpscInputRing::reset() noexcept {
    writeIdx_.store(0, std::memory_order_relaxed);
    readIdx_.store(0, std::memory_order_relaxed);
    overruns_.store(0, std::memory_order_relaxed);
    underruns_.store(0, std::memory_order_relaxed);
    resampleFrac_ = 0.0;
}

uint32_t SpscInputRing::push(const float* inLeft, const float* inRight, uint32_t numFrames) noexcept {
    if (inLeft == nullptr || numFrames == 0) {
        return 0;
    }
    const uint64_t cap = static_cast<uint64_t>(capacityMask_) + 1ULL;
    const uint64_t w = writeIdx_.load(std::memory_order_relaxed);
    const uint64_t r = readIdx_.load(std::memory_order_acquire);
    const uint64_t freeFrames = cap - (w - r);
    const uint32_t toWrite = static_cast<uint32_t>(std::min<uint64_t>(freeFrames, numFrames));

    if (toWrite < numFrames) {
        overruns_.fetch_add(1, std::memory_order_relaxed);
    }

    for (uint32_t i = 0; i < toWrite; ++i) {
        const uint32_t slot = static_cast<uint32_t>((w + i) & capacityMask_);
        const float l = inLeft[i];
        left_[slot] = l;
        right_[slot] = (inRight != nullptr) ? inRight[i] : l;
    }

    writeIdx_.store(w + toWrite, std::memory_order_release);
    return toWrite;
}

uint32_t SpscInputRing::pop(
    float* outLeft,
    float* outRight,
    uint32_t numFrames,
    double inputSampleRate,
    double outputSampleRate) noexcept {
    if (outLeft == nullptr || outRight == nullptr || numFrames == 0) {
        return 0;
    }

    const uint64_t w = writeIdx_.load(std::memory_order_acquire);
    uint64_t r = readIdx_.load(std::memory_order_relaxed);
    const uint64_t available = w - r;

    const bool sameRate = (inputSampleRate <= 0.0 || outputSampleRate <= 0.0 ||
                           std::fabs(inputSampleRate - outputSampleRate) < 1.0);

    if (sameRate) {
        const uint32_t toRead = static_cast<uint32_t>(std::min<uint64_t>(available, numFrames));
        for (uint32_t i = 0; i < toRead; ++i) {
            const uint32_t slot = static_cast<uint32_t>((r + i) & capacityMask_);
            outLeft[i] = left_[slot];
            outRight[i] = right_[slot];
        }
        for (uint32_t i = toRead; i < numFrames; ++i) {
            outLeft[i] = 0.0f;
            outRight[i] = 0.0f;
        }
        if (toRead < numFrames) {
            underruns_.fetch_add(1, std::memory_order_relaxed);
        }
        readIdx_.store(r + toRead, std::memory_order_release);
        return toRead;
    }

    const double step = inputSampleRate / outputSampleRate;
    uint32_t produced = 0;
    while (produced < numFrames) {
        const uint64_t neededNext = r + static_cast<uint64_t>(resampleFrac_) + 1ULL;
        if (neededNext >= w) {
            break;
        }
        const uint64_t idx0 = r + static_cast<uint64_t>(resampleFrac_);
        const double frac = resampleFrac_ - std::floor(resampleFrac_);
        const uint32_t s0 = static_cast<uint32_t>(idx0 & capacityMask_);
        const uint32_t s1 = static_cast<uint32_t>((idx0 + 1ULL) & capacityMask_);
        const float f = static_cast<float>(frac);
        outLeft[produced] = left_[s0] + (left_[s1] - left_[s0]) * f;
        outRight[produced] = right_[s0] + (right_[s1] - right_[s0]) * f;
        ++produced;
        resampleFrac_ += step;
        while (resampleFrac_ >= 1.0) {
            resampleFrac_ -= 1.0;
            ++r;
        }
    }

    for (uint32_t i = produced; i < numFrames; ++i) {
        outLeft[i] = 0.0f;
        outRight[i] = 0.0f;
    }
    if (produced < numFrames) {
        underruns_.fetch_add(1, std::memory_order_relaxed);
    }
    readIdx_.store(r, std::memory_order_release);
    return produced;
}

bool PrototypeAudioBridge::areAllRtAtomicsLockFree() const noexcept {
    return seq_.is_lock_free() &&
           metricSampleRate_.is_lock_free() &&
           metricLastBufferFrames_.is_lock_free() &&
           metricCallbackCount_.is_lock_free() &&
           metricLastHostCallbackNs_.is_lock_free() &&
           metricMaxHostCallbackNs_.is_lock_free() &&
           metricLastRenderNs_.is_lock_free() &&
           metricLastDeadlineBudgetNs_.is_lock_free() &&
           metricMinDeadlineMarginNs_.is_lock_free() &&
           metricHasMarginSample_.is_lock_free() &&
           metricOverDeadlineCount_.is_lock_free() &&
           metricHostDiscontinuityCount_.is_lock_free() &&
           metricLastInputPeak_.is_lock_free() &&
           metricAppliedResetEpoch_.is_lock_free() &&
           metricInputOverrunBaseline_.is_lock_free() &&
           metricInputUnderrunBaseline_.is_lock_free() &&
           requestedResetEpoch_.is_lock_free() &&
           sessionGeneration_.is_lock_free() &&
           sessionActive_.is_lock_free() &&
           activeCallbacks_.is_lock_free() &&
           toneFrequencyHz_.is_lock_free() &&
           toneGain_.is_lock_free() &&
           inputMonitorEnabled_.is_lock_free();
}

void PrototypeAudioBridge::reset(double sampleRate) noexcept {
    // Caller contract: activeCallbacks_ == 0 and sessionActive_ == false.
    phase_ = 0.0;
    lastSampleRate_ = sampleRate;
    latestRenderInputPeak_ = 0.0f;
    inputRing_.reset();

    const uint64_t epoch = requestedResetEpoch_.load(std::memory_order_acquire);
    appliedResetEpoch_ = epoch;

    const uint64_t s = seq_.load(std::memory_order_relaxed);
    seq_.store(s + 1, std::memory_order_seq_cst);
    std::atomic_thread_fence(std::memory_order_seq_cst);

    metricSampleRate_.store(sampleRate, std::memory_order_relaxed);
    metricLastBufferFrames_.store(0, std::memory_order_relaxed);
    metricCallbackCount_.store(0, std::memory_order_relaxed);
    metricLastHostCallbackNs_.store(0, std::memory_order_relaxed);
    metricMaxHostCallbackNs_.store(0, std::memory_order_relaxed);
    metricLastRenderNs_.store(0, std::memory_order_relaxed);
    metricLastDeadlineBudgetNs_.store(0.0, std::memory_order_relaxed);
    metricMinDeadlineMarginNs_.store(std::numeric_limits<int64_t>::max(), std::memory_order_relaxed);
    metricHasMarginSample_.store(false, std::memory_order_relaxed);
    metricOverDeadlineCount_.store(0, std::memory_order_relaxed);
    metricHostDiscontinuityCount_.store(0, std::memory_order_relaxed);
    metricLastInputPeak_.store(0.0f, std::memory_order_relaxed);
    metricAppliedResetEpoch_.store(epoch, std::memory_order_relaxed);
    metricInputOverrunBaseline_.store(0, std::memory_order_relaxed);
    metricInputUnderrunBaseline_.store(0, std::memory_order_relaxed);

    std::atomic_thread_fence(std::memory_order_release);
    seq_.store(s + 2, std::memory_order_relaxed);
}

uint64_t PrototypeAudioBridge::beginSession(double sampleRate) noexcept {
    reset(sampleRate);
    const uint64_t gen = sessionGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1ULL;
    sessionActive_.store(true, std::memory_order_release);
    return gen;
}

void PrototypeAudioBridge::beginStop() noexcept {
    sessionActive_.store(false, std::memory_order_release);
    sessionGeneration_.fetch_add(1, std::memory_order_acq_rel);
}

bool PrototypeAudioBridge::enterSessionCallback(uint64_t expectedGeneration) noexcept {
    activeCallbacks_.fetch_add(1, std::memory_order_acq_rel);
    const bool ok = sessionActive_.load(std::memory_order_acquire) &&
                    (sessionGeneration_.load(std::memory_order_acquire) == expectedGeneration);
    if (!ok) {
        activeCallbacks_.fetch_sub(1, std::memory_order_release);
        return false;
    }
    return true;
}

void PrototypeAudioBridge::resetMetrics() noexcept {
    // Safe while RT callbacks and input tap are active: only bumps atomic epoch.
    requestedResetEpoch_.fetch_add(1, std::memory_order_acq_rel);
}

void PrototypeAudioBridge::setTestToneFrequency(float hz) noexcept {
    toneFrequencyHz_.store(std::clamp(hz, 20.0f, 20000.0f), std::memory_order_relaxed);
}

void PrototypeAudioBridge::setTestToneGain(float gain) noexcept {
    toneGain_.store(std::clamp(gain, 0.0f, 1.0f), std::memory_order_relaxed);
}

void PrototypeAudioBridge::setInputMonitorEnabled(bool enabled) noexcept {
    inputMonitorEnabled_.store(enabled, std::memory_order_relaxed);
}

void PrototypeAudioBridge::render(
    uint32_t numFrames,
    double sampleRate,
    float* outLeft,
    float* outRight,
    const float* inLeft,
    const float* inRight) noexcept {
    if (outLeft == nullptr || outRight == nullptr || numFrames == 0 || sampleRate <= 0.0) {
        return;
    }

    if (lastSampleRate_ != sampleRate) {
        lastSampleRate_ = sampleRate;
        phase_ = 0.0;
    }

    const float freq = toneFrequencyHz_.load(std::memory_order_relaxed);
    const float gain = toneGain_.load(std::memory_order_relaxed);
    const bool monitorInput = inputMonitorEnabled_.load(std::memory_order_relaxed);
    const double phaseInc = kTwoPi * static_cast<double>(freq) / sampleRate;

    float inputPeak = 0.0f;
    for (uint32_t i = 0; i < numFrames; ++i) {
        const float tone = static_cast<float>(std::sin(phase_)) * gain;
        phase_ += phaseInc;
        if (phase_ >= kTwoPi) {
            phase_ -= kTwoPi;
        }

        float l = tone;
        float r = tone;
        if (inLeft != nullptr) {
            const float inL = inLeft[i];
            inputPeak = std::max(inputPeak, std::fabs(inL));
            if (monitorInput) {
                l += inL * 0.5f;
            }
        }
        if (inRight != nullptr) {
            const float inR = inRight[i];
            inputPeak = std::max(inputPeak, std::fabs(inR));
            if (monitorInput) {
                r += inR * 0.5f;
            }
        }

        outLeft[i] = l;
        outRight[i] = r;
    }

    latestRenderInputPeak_ = inputPeak;
}

void PrototypeAudioBridge::recordCallbackTiming(
    uint32_t numFrames,
    double sampleRate,
    uint64_t hostCallbackDurationNs,
    uint64_t renderDurationNs,
    bool hostReportedDiscontinuity) noexcept {
    const double budgetNs = (numFrames > 0 && sampleRate > 0.0)
        ? (static_cast<double>(numFrames) / sampleRate) * 1e9
        : 0.0;
    const int64_t budgetIntNs = static_cast<int64_t>(std::llround(budgetNs));
    const int64_t marginNs = budgetIntNs - static_cast<int64_t>(hostCallbackDurationNs);

    const uint64_t targetEpoch = requestedResetEpoch_.load(std::memory_order_acquire);
    const bool doMetricsReset = (targetEpoch != appliedResetEpoch_);

    uint64_t cbCount = doMetricsReset ? 0ULL : metricCallbackCount_.load(std::memory_order_relaxed);
    uint64_t maxCbNs = doMetricsReset ? 0ULL : metricMaxHostCallbackNs_.load(std::memory_order_relaxed);
    int64_t minMargin = doMetricsReset
        ? std::numeric_limits<int64_t>::max()
        : metricMinDeadlineMarginNs_.load(std::memory_order_relaxed);
    bool hasMargin = doMetricsReset ? false : metricHasMarginSample_.load(std::memory_order_relaxed);
    uint64_t overDeadline = doMetricsReset ? 0ULL : metricOverDeadlineCount_.load(std::memory_order_relaxed);
    uint64_t discCount = doMetricsReset ? 0ULL : metricHostDiscontinuityCount_.load(std::memory_order_relaxed);
    uint64_t overrunBase = doMetricsReset ? inputRing_.overrunCount() : metricInputOverrunBaseline_.load(std::memory_order_relaxed);
    uint64_t underrunBase = doMetricsReset ? inputRing_.underrunCount() : metricInputUnderrunBaseline_.load(std::memory_order_relaxed);

    if (doMetricsReset) {
        appliedResetEpoch_ = targetEpoch;
    }

    ++cbCount;
    if (hostCallbackDurationNs > maxCbNs) {
        maxCbNs = hostCallbackDurationNs;
    }
    if (budgetIntNs > 0) {
        if (!hasMargin || marginNs < minMargin) {
            minMargin = marginNs;
            hasMargin = true;
        }
        if (hostCallbackDurationNs > static_cast<uint64_t>(budgetIntNs)) {
            ++overDeadline;
        }
    }
    if (hostReportedDiscontinuity) {
        ++discCount;
    }

    const uint64_t s = seq_.load(std::memory_order_relaxed);
    seq_.store(s + 1, std::memory_order_seq_cst);
    std::atomic_thread_fence(std::memory_order_seq_cst);

    metricSampleRate_.store(sampleRate, std::memory_order_relaxed);
    metricLastBufferFrames_.store(numFrames, std::memory_order_relaxed);
    metricCallbackCount_.store(cbCount, std::memory_order_relaxed);
    metricLastHostCallbackNs_.store(hostCallbackDurationNs, std::memory_order_relaxed);
    metricMaxHostCallbackNs_.store(maxCbNs, std::memory_order_relaxed);
    metricLastRenderNs_.store(renderDurationNs, std::memory_order_relaxed);
    metricLastDeadlineBudgetNs_.store(budgetNs, std::memory_order_relaxed);
    metricMinDeadlineMarginNs_.store(minMargin, std::memory_order_relaxed);
    metricHasMarginSample_.store(hasMargin, std::memory_order_relaxed);
    metricOverDeadlineCount_.store(overDeadline, std::memory_order_relaxed);
    metricHostDiscontinuityCount_.store(discCount, std::memory_order_relaxed);
    metricLastInputPeak_.store(latestRenderInputPeak_, std::memory_order_relaxed);
    metricAppliedResetEpoch_.store(appliedResetEpoch_, std::memory_order_relaxed);
    metricInputOverrunBaseline_.store(overrunBase, std::memory_order_relaxed);
    metricInputUnderrunBaseline_.store(underrunBase, std::memory_order_relaxed);

    std::atomic_thread_fence(std::memory_order_release);
    seq_.store(s + 2, std::memory_order_relaxed);
}

HostMetricsSnapshot PrototypeAudioBridge::snapshot() const noexcept {
    HostMetricsSnapshot snap;
    uint64_t appliedEpoch = 0;
    uint64_t overrunBase = 0;
    uint64_t underrunBase = 0;

    while (true) {
        const uint64_t s1 = seq_.load(std::memory_order_relaxed);
        if ((s1 & 1ULL) != 0ULL) {
            continue;
        }
        std::atomic_thread_fence(std::memory_order_acquire);

        snap.sampleRate = metricSampleRate_.load(std::memory_order_relaxed);
        snap.lastBufferFrames = metricLastBufferFrames_.load(std::memory_order_relaxed);
        snap.callbackCount = metricCallbackCount_.load(std::memory_order_relaxed);
        snap.lastHostCallbackNs = metricLastHostCallbackNs_.load(std::memory_order_relaxed);
        snap.maxHostCallbackNs = metricMaxHostCallbackNs_.load(std::memory_order_relaxed);
        snap.lastRenderNs = metricLastRenderNs_.load(std::memory_order_relaxed);
        snap.lastDeadlineBudgetNs = metricLastDeadlineBudgetNs_.load(std::memory_order_relaxed);
        const bool hasMargin = metricHasMarginSample_.load(std::memory_order_relaxed);
        snap.hasMarginSample = hasMargin;
        snap.minDeadlineMarginNs = hasMargin
            ? metricMinDeadlineMarginNs_.load(std::memory_order_relaxed)
            : 0;
        snap.overDeadlineCount = metricOverDeadlineCount_.load(std::memory_order_relaxed);
        snap.hostDiscontinuityCount = metricHostDiscontinuityCount_.load(std::memory_order_relaxed);
        snap.lastInputPeak = metricLastInputPeak_.load(std::memory_order_relaxed);
        appliedEpoch = metricAppliedResetEpoch_.load(std::memory_order_relaxed);
        overrunBase = metricInputOverrunBaseline_.load(std::memory_order_relaxed);
        underrunBase = metricInputUnderrunBaseline_.load(std::memory_order_relaxed);

        std::atomic_thread_fence(std::memory_order_seq_cst);
        const uint64_t s2 = seq_.load(std::memory_order_seq_cst);
        if (s1 == s2) {
            break;
        }
    }

    // Read requestedResetEpoch_ AFTER consistent snapshot so pending resets are detected accurately.
    const uint64_t reqEpoch = requestedResetEpoch_.load(std::memory_order_acquire);
    if (reqEpoch > appliedEpoch) {
        HostMetricsSnapshot zeroed;
        zeroed.sampleRate = snap.sampleRate;
        return zeroed;
    }

    const uint64_t totalOverruns = inputRing_.overrunCount();
    const uint64_t totalUnderruns = inputRing_.underrunCount();
    snap.inputRingOverrunCount = (totalOverruns >= overrunBase) ? (totalOverruns - overrunBase) : 0ULL;
    snap.inputRingUnderrunCount = (totalUnderruns >= underrunBase) ? (totalUnderruns - underrunBase) : 0ULL;
    return snap;
}

}  // namespace inpraise::prototype
