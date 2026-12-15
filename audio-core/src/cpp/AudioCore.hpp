#pragma once

#include "inpraise_audio_core.h"
#include "AudioMixer.hpp"
#include "TransportAndArp.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <new>

namespace inpraise::core {

/// Control-thread-owned immutable instrument payload. The opaque payload and its
/// destruction callback are supplied by a future instrument implementation;
/// this type does not parse SoundFonts or render audio.
class InstrumentBundle {
public:
    using PayloadDestroy = void (*)(void*) noexcept;

    /// Transfers payload ownership only when a bundle is returned. A non-null
    /// payload requires a destroy callback. On failure, the caller retains and
    /// must reclaim the payload.
    static std::unique_ptr<InstrumentBundle> create(
        void* payload,
        size_t accountedBytes,
        PayloadDestroy destroy) noexcept {
        if (payload != nullptr && destroy == nullptr) {
            return {};
        }
        return std::unique_ptr<InstrumentBundle>(
            new (std::nothrow) InstrumentBundle(payload, accountedBytes, destroy));
    }

    InstrumentBundle(const InstrumentBundle&) = delete;
    InstrumentBundle& operator=(const InstrumentBundle&) = delete;
    ~InstrumentBundle() {
        if (payload_ != nullptr && destroy_ != nullptr) {
            destroy_(payload_);
        }
    }

    const void* payload() const noexcept { return payload_; }
    void* mutablePayload() noexcept { return payload_; }
    size_t accountedBytes() const noexcept { return accountedBytes_; }
    bool hasDestroyer(PayloadDestroy destroy) const noexcept { return destroy_ == destroy; }

private:
    InstrumentBundle(void* payload, size_t accountedBytes, PayloadDestroy destroy) noexcept
        : payload_(payload), accountedBytes_(accountedBytes), destroy_(destroy) {}

    void* const payload_;
    const size_t accountedBytes_;
    const PayloadDestroy destroy_;
};

static_assert(std::atomic<uint64_t>::is_always_lock_free, "std::atomic<uint64_t> must be lock-free");
static_assert(std::atomic<uint32_t>::is_always_lock_free, "std::atomic<uint32_t> must be lock-free");
static_assert(std::atomic<uint8_t>::is_always_lock_free, "std::atomic<uint8_t> must be lock-free");
static_assert(std::atomic<bool>::is_always_lock_free, "std::atomic<bool> must be lock-free");
static_assert(std::atomic<double>::is_always_lock_free, "std::atomic<double> must be lock-free");
static_assert(std::atomic<float>::is_always_lock_free, "std::atomic<float> must be lock-free");

struct AudioFormatContract {
    double sampleRate{48000.0};
    uint32_t channelCount{2};
    uint32_t maxFramesPerSlice{1024};

    bool isValid() const noexcept;
};

struct MidiWireEvent {
    uint8_t status{0};
    uint8_t data1{0};
    uint8_t data2{0};
    uint32_t sampleOffset{0};
    uint64_t enqueueSeq{0};
};

struct PatchCommand {
    uint64_t enqueueSeq{0};
    WKAudioPatchUpdate update{};
};

struct CoreMetricsSnapshot {
    double sampleRate{0.0};
    uint32_t channelCount{2};
    uint32_t lastFrameCount{0};
    uint64_t callbackCount{0};
    uint64_t xrunCount{0};
    uint64_t queuedMidiEvents{0};
    uint64_t droppedMidiEvents{0};
    uint64_t lastRenderNs{0};
    uint64_t maxRenderNs{0};
    uint8_t currentModWheel{0};
    uint64_t appliedResetEpoch{0};
    double currentBeat{0.0};
    double currentBpm{120.0};
    uint64_t transportSamples{0};
    uint64_t transportDiscontinuities{0};
    uint64_t invalidMidiOffsets{0};
    uint64_t droppedArpCommands{0};
    uint64_t dispatchedMidiEvents{0};
    uint64_t arpClockId{0};
    uint64_t arpSequenceIndex{0};
    uint64_t arpPulseIndex{0};
    uint64_t arpRejectedCallbacks{0};
    uint64_t droppedBlockEvents{0};
    uint64_t droppedTraceEvents{0};
    uint64_t releaseReserveOverflows{0};
    uint64_t panicRecoveryCount{0};
    uint32_t activeNoteCount{0};
    uint64_t rejectedOversizedRenderRequests{0};
    uint64_t appliedPatchEpoch{0};
    uint64_t droppedPatchUpdates{0};
    uint64_t droppedFadeUpdates{0};
    uint64_t coalescedFadeUpdates{0};
};

/// Preallocated, fixed-capacity lock-free SPSC ring buffer (power-of-two capacity).
template <typename T, uint32_t Capacity = 1024>
class SpscRing {
    static_assert((Capacity & (Capacity - 1U)) == 0U && Capacity >= 2U, "Capacity must be power of two");

public:
    bool push(const T& ev) noexcept {
        const uint64_t w = writeIdx_.load(std::memory_order_relaxed);
        const uint64_t r = readIdx_.load(std::memory_order_acquire);
        if ((w - r) >= Capacity) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        storage_[w & (Capacity - 1U)] = ev;
        writeIdx_.store(w + 1U, std::memory_order_release);
        return true;
    }

    bool peek(T& out) const noexcept {
        const uint64_t r = readIdx_.load(std::memory_order_relaxed);
        const uint64_t w = writeIdx_.load(std::memory_order_acquire);
        if (r == w) {
            return false;
        }
        out = storage_[r & (Capacity - 1U)];
        return true;
    }

    bool pop(T& out) noexcept {
        const uint64_t r = readIdx_.load(std::memory_order_relaxed);
        const uint64_t w = writeIdx_.load(std::memory_order_acquire);
        if (r == w) {
            return false;
        }
        out = storage_[r & (Capacity - 1U)];
        readIdx_.store(r + 1U, std::memory_order_release);
        return true;
    }

    void reset() noexcept {
        writeIdx_.store(0, std::memory_order_relaxed);
        readIdx_.store(0, std::memory_order_relaxed);
        dropped_.store(0, std::memory_order_relaxed);
    }

    uint64_t queuedCount() const noexcept {
        const uint64_t w = writeIdx_.load(std::memory_order_acquire);
        const uint64_t r = readIdx_.load(std::memory_order_acquire);
        return w - r;
    }

    uint64_t droppedCount() const noexcept {
        return dropped_.load(std::memory_order_relaxed);
    }

private:
    std::array<T, Capacity> storage_{};
    std::atomic<uint64_t> writeIdx_{0};
    std::atomic<uint64_t> readIdx_{0};
    std::atomic<uint64_t> dropped_{0};
};

template <uint32_t Capacity = 1024>
using SpscMidiRing = SpscRing<MidiWireEvent, Capacity>;

/// Portable, Apple-framework-free C++17 audio core foundation.
class AudioCore {
public:
    explicit AudioCore(const AudioFormatContract& format = AudioFormatContract{}) noexcept;
    ~AudioCore();

    bool areAllRtAtomicsLockFree() const noexcept;

    bool prepare(const AudioFormatContract& format) noexcept;
    AudioFormatContract format() const noexcept { return format_; }

    uint64_t beginSession() noexcept;
    void beginStop() noexcept;
    /// Closes admission and reclaims engine-owned bundles on the caller thread.
    /// Returns false while callbacks remain active; call again after quiescence.
    /// The host must first stop future API calls and producers.
    bool shutdown() noexcept;
    bool enterCallback(uint64_t expectedGeneration) noexcept;
    void leaveCallback() noexcept;
    uint32_t activeCallbacks() const noexcept;

    bool enqueueMidi(const MidiWireEvent& ev) noexcept;
    bool enqueueArpCommand(const ArpCommand& cmd) noexcept;
    bool enqueuePatchUpdate(const WKAudioPatchUpdate& update, bool isFadeFrame) noexcept;
    bool setChannelMix(uint8_t slotIndex, const WKAudioChannelMix& mix) noexcept;
    bool setBusMix(uint8_t busIndex, const WKAudioBusMix& mix) noexcept;
    bool setSoloSlots(uint16_t soloSlotMask) noexcept;
    bool setTranspose(
        int8_t globalTranspose,
        bool hasGlobalTranspose,
        const int8_t slotTranspose[WK_AUDIO_MAX_SLOTS],
        uint16_t slotTransposeMask,
        const int8_t busTranspose[WK_AUDIO_MAX_BUSES],
        uint8_t busTransposeMask) noexcept;
    bool tryGetPatchSnapshot(WKAudioPatchSnapshot& out) const noexcept;
    /// Control/worker producer; concurrent producers are serialized internally.
    /// Transfers ownership to the bounded control-to-audio queue on success.
    bool publishInstrument(std::unique_ptr<InstrumentBundle>& bundle) noexcept;
    /// Additive bounded 16-slot instrument publication (M2).
    /// Transfers ownership of `bundle` to `slotPublicationRing_` on success;
    /// leaves `bundle` owned by the caller on invalid slot, shutdown, or full queue.
    enum class SlotPublishResult : uint8_t {
        ok = 0,
        invalidSlot = 1,
        invalidBundle = 2,
        shutdown = 3,
        queueFull = 4
    };
    SlotPublishResult publishSlotInstrumentStatus(uint8_t slotIndex, std::unique_ptr<InstrumentBundle>& bundle) noexcept;
    bool publishSlotInstrument(uint8_t slotIndex, std::unique_ptr<InstrumentBundle>& bundle) noexcept;
    /// Enqueues a safe block-boundary unload (`nullptr`) for `slotIndex`.
    bool clearSlotInstrument(uint8_t slotIndex) noexcept;
    /// Inspection helper for deterministic tests (call only when quiescent or single-threaded).
    const InstrumentBundle* activeSlotInstrumentForTest(uint8_t slotIndex) const noexcept;
    /// Inspection and fault-injection helpers for quiescent prepare() tests (M3-2C).
    uint32_t synthScratchMaxFramesForTest() const noexcept;
    const void* synthScratchStoragePtrForTest() const noexcept;
    void setFailNextScratchAllocForTest(bool fail) noexcept { failNextScratchAllocForTest_ = fail; }
    /// Wait-free atomic snapshot of active synthesized voices across all 16 slots.
    uint32_t activeVoiceCount() const noexcept { return metricActiveVoiceCount_.load(std::memory_order_acquire); }
    /// Control/worker consumer; concurrent control callers are serialized
    /// through dequeue and destruction. PayloadDestroy must not re-enter AudioCore.
    bool collectRetiredInstrument() noexcept;
    bool popDispatchedMidi(MidiWireEvent& out) noexcept;
    void setModWheel(uint8_t value) noexcept;
    void setMasterGain(float linearGain) noexcept;

    /// Single-consumer render entry point. Oversized slices are fully zeroed and rejected.
    /// Current implementation has prepared event scratch; allocation/lock guarantees are
    /// not asserted until dedicated runtime instrumentation verifies them.
    void render(
        float* outLeft,
        float* outRight,
        uint32_t frameCount,
        double sampleRate,
        uint64_t renderDurationNs,
        bool hostDiscontinuity,
        uint64_t sampleTime = std::numeric_limits<uint64_t>::max()) noexcept;

    /// Additive internal C++ render entry point accepting 16 prepared/synthetic stereo slot buffers.
    /// Preserves C ABI v1 (`wk_core_render` forwards all-null slot inputs).
    void renderWithSlotInputs(
        const std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS>& slotInputs,
        float* outLeft,
        float* outRight,
        uint32_t frameCount,
        double sampleRate,
        uint64_t renderDurationNs,
        bool hostDiscontinuity,
        uint64_t sampleTime = std::numeric_limits<uint64_t>::max()) noexcept;

    /// Quiescent-only mixer configuration helpers (`activeCallbacks == 0 && !sessionActive`).
    bool setMixerRoutingMatrix(const MixerRoutingMatrix& routing) noexcept;
    bool setMixerMasterPan(double pan) noexcept;
    bool setMixerRampSamples(uint32_t rampSamples) noexcept;
    bool setMixerPanMode(MixerPanMode mode) noexcept;

    AudioThreadArpScheduler& arpSchedulerForTest() noexcept { return arpScheduler_; }
    const AudioThreadBeatTransport& transportForTest() const noexcept { return transport_; }

    void resetMetrics() noexcept;
    bool trySnapshot(CoreMetricsSnapshot& out, uint32_t maxAttempts = 64U) const noexcept;
    CoreMetricsSnapshot snapshot() const noexcept;

    static constexpr size_t kNormalEventCapacity = 1024U;
    static constexpr size_t kReleaseEventCapacity = 1024U;
    static constexpr size_t kMergedEventCapacity = kNormalEventCapacity + kReleaseEventCapacity;
    static constexpr size_t renderWorkspaceBytes() noexcept {
        return sizeof(TimedMidiEvent) * (kNormalEventCapacity + kReleaseEventCapacity + kMergedEventCapacity);
    }

private:
    static constexpr uint32_t kInstrumentQueueCapacity = 4U;
    static constexpr uint32_t kSlotInstrumentQueueCapacity = 32U;
    struct SlotInstrumentCommand {
        uint8_t slotIndex{0U};
        InstrumentBundle* bundle{nullptr};
    };
    void applyInstrumentPublicationAtBlockBoundary() noexcept;
    void applySlotInstrumentPublicationsAtBlockBoundary() noexcept;
    void applyPatchUpdateToRtState(const WKAudioPatchUpdate& update) noexcept;
    void publishPatchSnapshot() noexcept;
    static bool isValidPatchUpdate(const WKAudioPatchUpdate& update) noexcept;

    struct RenderWorkspace {
        std::array<TimedMidiEvent, kNormalEventCapacity> normalEvents{};
        std::array<TimedMidiEvent, kReleaseEventCapacity> releaseEvents{};
        std::array<TimedMidiEvent, kMergedEventCapacity> mergedEvents{};
    };

    AudioFormatContract format_{};
    // Protects the logical producer shared by MIDI and ARP rings. Never acquired by render().
    mutable std::mutex producerMutex_{};
    // Control-side only; serializes retirement dequeue with shutdown draining.
    std::mutex retirementConsumerMutex_{};
    bool preferSlotRetiredNext_{false}; // protected by retirementConsumerMutex_
    SpscMidiRing<1024> midiRing_{};
    SpscRing<ArpCommand, 512> arpCommandRing_{};
    // Preallocated patch/fade/snapshot storage (constructor-owned, zero RT allocations).
    struct PatchStorage {
        SpscRing<PatchCommand, 16> discretePatchRing{};
        SpscRing<PatchCommand, 16> fadeRing{};
        std::array<PatchCommand, 3> fadeOverflowSlots{};
        WKAudioPatchSnapshot rtPatchState{};
        PatchCommand scratchDiscretePatch{};
        PatchCommand scratchFadePatch{};
        std::array<WKAudioPatchSnapshot, 3> snapshotSlots{};
    };
    std::unique_ptr<PatchStorage> patchStorage_{};
    struct SynthScratchBuffers;
    void renderInternal(
        const std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS>& slotInputs,
        bool allowSlotSynthesis,
        float* outLeft,
        float* outRight,
        uint32_t frameCount,
        double sampleRate,
        uint64_t renderDurationNs,
        bool hostDiscontinuity,
        uint64_t sampleTime) noexcept;
    // Constructor-owned planar stereo synthesis scratch buffers (zero RT alloc).
    std::unique_ptr<SynthScratchBuffers> synthScratchBuffers_{};
    bool failNextScratchAllocForTest_{false}; // control-side test hook (producerMutex_)
    // Engine-lifetime heap-owned mixer (~37 KB scratch arrays; never stack-allocated in render()).
    std::unique_ptr<AudioMixer> mixer_{};

    // Barrier-epoch-gated fade overflow (producerMutex_ write, RT-only adopt).
    uint64_t controlBarrierEpoch_{0};
    uint64_t overflowFadeBarrierEpoch_{0};
    bool overflowFadeActive_{false};
    uint8_t fadeWriterSlot_{1U};
    uint8_t fadeReaderSlot_{2U};
    std::atomic<uint8_t> fadeSharedSlot_{0U};
    bool hasPendingOverflowFade_{false};
    uint64_t appliedPatchEpoch_{0};

    // 3-slot single-atomic-exchange snapshot ownership (wait-free RT writer, control-serialized reader).
    mutable std::mutex snapshotReadMutex_{};
    uint8_t snapshotWriterSlot_{1U};
    mutable uint8_t snapshotReaderSlot_{2U};
    mutable std::atomic<uint8_t> snapshotSharedSlot_{0U};

    std::atomic<uint64_t> droppedPatchUpdates_{0};
    std::atomic<uint64_t> droppedFadeUpdates_{0};
    std::atomic<uint64_t> coalescedFadeUpdates_{0};
    // Runtime SPSC owner is render/audio; shutdown may drain only after callback
    // quiescence. Control producer callers are serialized by producerMutex_.
    SpscRing<InstrumentBundle*, kInstrumentQueueCapacity> instrumentPublicationRing_{};
    SpscRing<InstrumentBundle*, kInstrumentQueueCapacity> retiredInstrumentRing_{};
    InstrumentBundle* activeInstrument_{nullptr};
    SpscRing<SlotInstrumentCommand, kSlotInstrumentQueueCapacity> slotPublicationRing_{};
    SpscRing<InstrumentBundle*, kSlotInstrumentQueueCapacity> slotRetiredRing_{};
    std::array<InstrumentBundle*, WK_AUDIO_MAX_SLOTS> activeSlotInstruments_{};
    SpscMidiRing<2048> dispatchedTraceRing_{};
    RenderWorkspace renderWorkspace_{};

    AudioThreadBeatTransport transport_{};
    AudioThreadArpScheduler arpScheduler_{};
    uint64_t invalidMidiOffsets_{0};
    uint64_t nextEnqueueSeq_{1};
    uint64_t dispatchedMidiEvents_{0};
    uint64_t droppedBlockEvents_{0};
    uint64_t releaseReserveOverflows_{0};
    uint64_t panicRecoveryCount_{0};
    uint16_t pendingPanicChannelMask_{0};
    std::array<std::array<uint64_t, 2>, 16> activeNotesMask_{};
    uint32_t activeNoteCount_{0};
    uint64_t rejectedOversizedRenderRequests_{0};

    std::atomic<uint8_t> modWheel_{0};
    std::atomic<float> masterGain_{1.0f};
    std::atomic<uint64_t> requestedResetEpoch_{0};
    uint64_t appliedResetEpoch_{0};
    std::atomic<uint64_t> requestedSessionResetEpoch_{0};
    uint64_t appliedSessionResetEpoch_{0};

    std::atomic<uint64_t> sessionGeneration_{1};
    std::atomic<bool> sessionActive_{false};
    std::atomic<uint32_t> activeCallbacks_{0};
    std::atomic<bool> shutdownRequested_{false};
    bool shutdownComplete_{false}; // protected by producerMutex_

    // Single-writer RT metrics seqlock.
    std::atomic<uint64_t> seq_{0};
    std::atomic<double> metricSampleRate_{0.0};
    std::atomic<uint32_t> metricChannelCount_{2};
    std::atomic<uint32_t> metricLastFrameCount_{0};
    std::atomic<uint64_t> metricCallbackCount_{0};
    std::atomic<uint64_t> metricXrunCount_{0};
    std::atomic<uint64_t> metricQueuedMidi_{0};
    std::atomic<uint64_t> metricDroppedMidi_{0};
    std::atomic<uint64_t> metricLastRenderNs_{0};
    std::atomic<uint64_t> metricMaxRenderNs_{0};
    std::atomic<uint8_t> metricModWheel_{0};
    std::atomic<uint64_t> metricAppliedResetEpoch_{0};
    std::atomic<double> metricCurrentBeat_{0.0};
    std::atomic<double> metricCurrentBpm_{120.0};
    std::atomic<uint64_t> metricTransportSamples_{0};
    std::atomic<uint64_t> metricTransportDiscontinuities_{0};
    std::atomic<uint64_t> metricInvalidMidiOffsets_{0};
    std::atomic<uint64_t> metricDroppedArpCommands_{0};
    std::atomic<uint64_t> metricDispatchedMidiEvents_{0};
    std::atomic<uint64_t> metricArpClockId_{0};
    std::atomic<uint64_t> metricArpSequenceIndex_{0};
    std::atomic<uint64_t> metricArpPulseIndex_{0};
    std::atomic<uint64_t> metricArpRejectedCallbacks_{0};
    std::atomic<uint64_t> droppedBlockEventsAtomic_{0};
    std::atomic<uint64_t> metricDroppedBlockEvents_{0};
    std::atomic<uint64_t> metricDroppedTraceEvents_{0};
    std::atomic<uint64_t> metricReleaseReserveOverflows_{0};
    std::atomic<uint64_t> metricPanicRecoveryCount_{0};
    std::atomic<uint32_t> metricActiveNoteCount_{0};
    std::atomic<uint32_t> metricActiveVoiceCount_{0};
    std::atomic<uint64_t> metricRejectedOversizedRenderRequests_{0};
    std::atomic<uint64_t> metricAppliedPatchEpoch_{0};
    std::atomic<uint64_t> metricDroppedPatchUpdates_{0};
    std::atomic<uint64_t> metricDroppedFadeUpdates_{0};
    std::atomic<uint64_t> metricCoalescedFadeUpdates_{0};
};

} // namespace inpraise::core
