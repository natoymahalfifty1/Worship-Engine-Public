#pragma once

#include <array>
#include <cstdint>

namespace inpraise::core {

inline constexpr uint64_t kBeatScale = 1000000000000ULL; // 10^12 picobeats per beat

struct TimedMidiEvent {
    uint8_t status{0};
    uint8_t data1{0};
    uint8_t data2{0};
    uint32_t sampleOffset{0};
    uint64_t seqIndex{0};
    uint64_t barrierEpoch{0};
};

/// Preallocated two-lane collector separating normal events from guaranteed release/panic events.
struct BlockEventCollector {
    TimedMidiEvent* normalEvents{nullptr};
    size_t normalCount{0};
    size_t maxNormal{0};

    TimedMidiEvent* releaseEvents{nullptr};
    size_t releaseCount{0};
    size_t maxRelease{0};

    uint64_t droppedNormalEvents{0};
    uint64_t releaseReserveOverflows{0};
    uint16_t pendingPanicChannelMask{0};
    uint64_t currentBarrierEpoch{0};
};

struct ArpParamsData {
    bool enabled{true};
    uint8_t direction{0};   // 0=Up, 1=Down, 2=UpDown, 3=OutsideIn, 4=Random, 5=AsPlayed
    uint8_t rate{5};        // 5=Sixteenth (0.25 beats)
    uint8_t octaves{1};     // [1, 4]
    uint8_t variation{1};   // [1, 4]
    double gate{78.0};
    double swing{0.0};
    bool latch{false};
    std::array<int32_t, 16> velocitySteps{100, 80, 90, 75, 100, 80, 90, 75, 0, 0, 0, 0, 0, 0, 0, 0};
    uint8_t velocityStepCount{8};
    uint8_t patternLength{8};
    bool continuous{false};
    uint8_t channel{0};
};

struct ArpCommand {
    uint8_t type{0};
    uint64_t runtimeId{1};
    int32_t sourceId{0};
    uint8_t channel{0};
    uint8_t note{0};
    uint8_t velocity{0};
    bool flag{false};
    int32_t gridEpoch{0};
    int32_t arpBusHash{0};
    bool hasArpBus{false};
    double bpm{120.0};
    ArpParamsData params{};
    uint64_t enqueueSeq{0};
};

/// Deterministic fixed-point sample-accurate transport clock owned by the audio render thread.
class AudioThreadBeatTransport {
public:
    void reset(double initialBpm = 120.0, double initialSampleRate = 48000.0) noexcept;
    void setBpm(double bpm) noexcept;
    void resetBeatPosition(double beat = 0.0) noexcept;

    void beginBlock(
        uint64_t hostSampleTime,
        uint32_t frameCount,
        double sampleRate,
        bool hostDiscontinuity) noexcept;

    uint32_t beatToSampleOffset(uint64_t targetBeatPico, uint32_t frameCount) const noexcept;

    uint64_t blockStartBeatPico() const noexcept { return blockStartBeatPico_; }
    uint64_t blockEndBeatPico() const noexcept { return blockEndBeatPico_; }
    uint64_t currentBeatPico() const noexcept { return blockEndBeatPico_; }
    double currentBeat() const noexcept { return static_cast<double>(blockEndBeatPico_) / static_cast<double>(kBeatScale); }
    double bpm() const noexcept { return bpm_; }
    double effectiveSampleRate() const noexcept { return effectiveSampleRate_; }
    uint64_t transportSamples() const noexcept { return transportSamples_; }
    uint64_t discontinuityCount() const noexcept { return discontinuityCount_; }
    bool hasValidHostSampleTime() const noexcept { return hasHostSampleTime_; }

private:
    double bpm_{120.0};
    double effectiveSampleRate_{48000.0};
    uint64_t transportSamples_{0};
    uint64_t blockStartBeatPico_{0};
    uint64_t blockEndBeatPico_{0};
    double subPicoRemainder_{0.0};
    bool hasTimelineAnchor_{false};
    bool hasHostSampleTime_{false};
    uint64_t expectedNextSampleTime_{0};
    uint64_t discontinuityCount_{0};
};

/// Bounded, zero-allocation audio-thread arpeggiator scheduler preserving Android v1.4.1 Feature B semantics.
class AudioThreadArpScheduler {
public:
    static constexpr size_t kMaxHeldInputs = 128;
    static constexpr size_t kMaxPulseNotes = 128;
    static constexpr size_t kMaxSequenceNotes = 512;

    void reset() noexcept;
    void applyCommand(
        const ArpCommand& cmd,
        uint64_t currentBeatPico,
        BlockEventCollector& collector,
        uint64_t& seqCounter) noexcept;

    void processBlock(
        const AudioThreadBeatTransport& transport,
        uint32_t frameCount,
        BlockEventCollector& collector,
        uint64_t& seqCounter) noexcept;

    bool handleScheduledTick(
        uint64_t expectedRuntimeId,
        uint64_t expectedClockId,
        int32_t expectedGridEpoch,
        uint64_t stepBeatPico,
        uint32_t sampleOffset,
        BlockEventCollector& collector,
        uint64_t& seqCounter) noexcept;

    uint64_t clockId() const noexcept { return clockId_; }
    uint64_t sequenceIndex() const noexcept { return sequenceIndex_; }
    uint64_t pulseIndex() const noexcept { return pulseIndex_; }
    uint64_t rejectedCallbacks() const noexcept { return rejectedCallbacks_; }
    bool isClockActive() const noexcept { return clockActive_; }
    uint64_t runtimeId() const noexcept { return runtimeId_; }
    int32_t gridEpoch() const noexcept { return gridEpoch_; }

    static uint64_t ratePicobeats(uint8_t rate) noexcept;
    static void appendTimedEvent(
        const TimedMidiEvent& ev,
        BlockEventCollector& collector) noexcept;

    static void kotlinXorWowSequence(
        uint32_t seed1,
        uint32_t seed2,
        size_t upperBound,
        uint32_t* outBits,
        size_t* outInts,
        size_t count) noexcept;

private:
    struct HeldSlot {
        bool occupied{false};
        int32_t sourceId{0};
        uint8_t channel{0};
        uint8_t note{0};
        uint8_t velocity{0};
        uint64_t order{0};
        bool deferredRelease{false};
    };

    struct ArpNoteVel {
        uint8_t note{0};
        uint8_t velocity{0};
    };

    struct SequenceWorkspace {
        std::array<HeldSlot, kMaxHeldInputs> ordered{};
        std::array<bool, 128> seenNotes{};
        std::array<ArpNoteVel, kMaxHeldInputs> baseNotes{};
        std::array<ArpNoteVel, kMaxSequenceNotes> expanded{};
        std::array<ArpNoteVel, kMaxSequenceNotes> directed{};
        std::array<ArpNoteVel, kMaxSequenceNotes> sequence{};
    };

    void updateParams(const ArpParamsData& next, uint64_t currentBeatPico, BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    void setEnabled(bool enabled, uint64_t currentBeatPico, BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    void noteOn(int32_t sourceId, uint8_t channel, uint8_t note, uint8_t velocity, bool replacesChord, uint64_t currentBeatPico) noexcept;
    void noteOff(int32_t sourceId, uint8_t channel, uint8_t note, BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    void releaseLatched(BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    void disconnectSource(int32_t sourceId, BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    void panic(BlockEventCollector& collector, uint64_t& seqCounter) noexcept;

    void startArp(uint64_t currentBeatPico) noexcept;
    void stopArpIfEmpty(BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    void cancelClock() noexcept;
    void resetCounters() noexcept;
    void releasePulse(uint32_t sampleOffset, BlockEventCollector& collector, uint64_t& seqCounter) noexcept;
    bool playStep(uint64_t stepBeatPico, uint32_t sampleOffset, BlockEventCollector& collector, uint64_t& seqCounter) noexcept;

    size_t buildSequence(std::array<ArpNoteVel, kMaxSequenceNotes>& outSeq) noexcept;
    size_t randomStep(uint64_t stepBeatPico, size_t upperBound) noexcept;
    bool hasInputs() const noexcept;
    bool allInputsDeferredRelease() const noexcept;
    void emitMidi(uint8_t status, uint8_t data1, uint8_t data2, uint32_t sampleOffset, BlockEventCollector& collector, uint64_t& seqCounter) const noexcept;

    ArpParamsData params_{};
    std::array<HeldSlot, kMaxHeldInputs> inputs_{};
    std::array<uint8_t, kMaxPulseNotes> pulseNotes_{};
    SequenceWorkspace sequenceWorkspace_{};
    size_t pulseCount_{0};

    uint64_t orderCounter_{0};
    uint64_t runtimeId_{1};
    uint64_t clockId_{0};
    int32_t runStage_{0};
    uint64_t sequenceIndex_{0};
    uint64_t pulseIndex_{0};
    int32_t gridEpoch_{0};
    int32_t arpBusHash_{0};
    bool hasArpBus_{false};

    bool clockActive_{false};
    uint64_t nextStepBeatPico_{0};
    uint64_t rejectedCallbacks_{0};
    uint32_t fallbackPrngState_{0x12345678U};
};

} // namespace inpraise::core
