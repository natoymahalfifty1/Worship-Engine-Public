#pragma once

#include <atomic>
#include <cstdint>
#include <limits>
#include <vector>

namespace inpraise::prototype {

static_assert(std::atomic<uint64_t>::is_always_lock_free, "std::atomic<uint64_t> must be lock-free for RT audio");
static_assert(std::atomic<int64_t>::is_always_lock_free, "std::atomic<int64_t> must be lock-free for RT audio");
static_assert(std::atomic<uint32_t>::is_always_lock_free, "std::atomic<uint32_t> must be lock-free for RT audio");
static_assert(std::atomic<bool>::is_always_lock_free, "std::atomic<bool> must be lock-free for RT audio");
static_assert(std::atomic<double>::is_always_lock_free, "std::atomic<double> must be lock-free for RT audio");
static_assert(std::atomic<float>::is_always_lock_free, "std::atomic<float> must be lock-free for RT audio");

struct HostMetricsSnapshot {
    double sampleRate{0.0};
    uint32_t lastBufferFrames{0};
    uint64_t callbackCount{0};
    uint64_t lastHostCallbackNs{0};
    uint64_t maxHostCallbackNs{0};
    uint64_t lastRenderNs{0};
    double lastDeadlineBudgetNs{0.0};
    int64_t minDeadlineMarginNs{0};
    bool hasMarginSample{false};
    uint64_t overDeadlineCount{0};
    uint64_t hostDiscontinuityCount{0};
    uint64_t inputRingOverrunCount{0};
    uint64_t inputRingUnderrunCount{0};
    float lastInputPeak{0.0f};
};

// Preallocated lock-free SPSC ringbuffer for AVAudioEngine input tap -> render handoff.
// Contract:
// - push() may be called by at most one producer thread (guarded by sessionGeneration_).
// - pop() may be called by at most one consumer thread (guarded by sessionGeneration_).
// - reset() may be called ONLY when activeCallbacks_ == 0 and sessionActive_ == false.
class SpscInputRing {
public:
    explicit SpscInputRing(uint32_t capacityFrames = 16384);

    void reset() noexcept;

    uint32_t push(const float* inLeft, const float* inRight, uint32_t numFrames) noexcept;

    uint32_t pop(
        float* outLeft,
        float* outRight,
        uint32_t numFrames,
        double inputSampleRate,
        double outputSampleRate) noexcept;

    uint64_t overrunCount() const noexcept { return overruns_.load(std::memory_order_relaxed); }
    uint64_t underrunCount() const noexcept { return underruns_.load(std::memory_order_relaxed); }
    uint32_t capacityFrames() const noexcept { return capacityMask_ + 1U; }
    uint64_t availableFrames() const noexcept {
        const uint64_t w = writeIdx_.load(std::memory_order_acquire);
        const uint64_t r = readIdx_.load(std::memory_order_acquire);
        return w - r;
    }

private:
    uint32_t capacityMask_{0};
    std::vector<float> left_;
    std::vector<float> right_;
    std::atomic<uint64_t> writeIdx_{0};
    std::atomic<uint64_t> readIdx_{0};
    std::atomic<uint64_t> overruns_{0};
    std::atomic<uint64_t> underruns_{0};
    double resampleFrac_{0.0};
};

class PrototypeAudioBridge {
public:
    PrototypeAudioBridge() = default;
    ~PrototypeAudioBridge() = default;

    PrototypeAudioBridge(const PrototypeAudioBridge&) = delete;
    PrototypeAudioBridge& operator=(const PrototypeAudioBridge&) = delete;

    // Runtime verification that all RT-path atomics are lock-free on the target hardware.
    bool areAllRtAtomicsLockFree() const noexcept;

    // Quiescent-only full audio-state reset (activeCallbacks_ == 0 required).
    void reset(double sampleRate) noexcept;

    // Session generation gate (T-03):
    // - beginSession(): resets quiescent bridge, activates session, returns generation token.
    // - beginStop(): deactivates session & advances generation token so stale callbacks/taps bail immediately.
    uint64_t beginSession(double sampleRate) noexcept;
    void beginStop() noexcept;
    bool enterSessionCallback(uint64_t expectedGeneration) noexcept;
    void leaveCallback() noexcept { activeCallbacks_.fetch_sub(1, std::memory_order_release); }
    uint32_t activeCallbackCount() const noexcept { return activeCallbacks_.load(std::memory_order_acquire); }

    // Safe while RT callbacks and input tap are active: requests metrics-only reset via atomic epoch.
    void resetMetrics() noexcept;

    void setTestToneFrequency(float hz) noexcept;
    void setTestToneGain(float gain) noexcept;
    void setInputMonitorEnabled(bool enabled) noexcept;

    // Real-time safe DSP render: single active session consumer only.
    void render(
        uint32_t numFrames,
        double sampleRate,
        float* outLeft,
        float* outRight,
        const float* inLeft,
        const float* inRight) noexcept;

    // Real-time safe post-render metrics commit: strictly single-writer (RT audio thread only).
    void recordCallbackTiming(
        uint32_t numFrames,
        double sampleRate,
        uint64_t hostCallbackDurationNs,
        uint64_t renderDurationNs,
        bool hostReportedDiscontinuity) noexcept;

    // Formally fenced C++17 seqlock snapshot read over std::atomic fields.
    HostMetricsSnapshot snapshot() const noexcept;

    double currentPhase() const noexcept { return phase_; }

    SpscInputRing& inputRing() noexcept { return inputRing_; }
    const SpscInputRing& inputRing() const noexcept { return inputRing_; }

private:
    double phase_{0.0};
    double lastSampleRate_{0.0};
    float latestRenderInputPeak_{0.0f};
    uint64_t appliedResetEpoch_{0};

    std::atomic<float> toneFrequencyHz_{440.0f};
    std::atomic<float> toneGain_{0.15f};
    std::atomic<bool> inputMonitorEnabled_{false};
    std::atomic<uint64_t> requestedResetEpoch_{0};

    // Session gate atomics (T-03).
    std::atomic<uint64_t> sessionGeneration_{1};
    std::atomic<bool> sessionActive_{false};
    std::atomic<uint32_t> activeCallbacks_{0};

    // Single-writer C++17 fenced seqlock with std::atomic fields (T-01).
    std::atomic<uint64_t> seq_{0};
    std::atomic<double> metricSampleRate_{0.0};
    std::atomic<uint32_t> metricLastBufferFrames_{0};
    std::atomic<uint64_t> metricCallbackCount_{0};
    std::atomic<uint64_t> metricLastHostCallbackNs_{0};
    std::atomic<uint64_t> metricMaxHostCallbackNs_{0};
    std::atomic<uint64_t> metricLastRenderNs_{0};
    std::atomic<double> metricLastDeadlineBudgetNs_{0.0};
    std::atomic<int64_t> metricMinDeadlineMarginNs_{std::numeric_limits<int64_t>::max()};
    std::atomic<bool> metricHasMarginSample_{false};
    std::atomic<uint64_t> metricOverDeadlineCount_{0};
    std::atomic<uint64_t> metricHostDiscontinuityCount_{0};
    std::atomic<float> metricLastInputPeak_{0.0f};
    std::atomic<uint64_t> metricAppliedResetEpoch_{0};
    std::atomic<uint64_t> metricInputOverrunBaseline_{0};
    std::atomic<uint64_t> metricInputUnderrunBaseline_{0};

    SpscInputRing inputRing_{16384};
};

}  // namespace inpraise::prototype
