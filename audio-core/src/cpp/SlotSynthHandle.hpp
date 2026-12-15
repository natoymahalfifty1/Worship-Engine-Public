#pragma once

#include "SamplePool.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace inpraise::audio::sf2 {

struct SlotSynthConfig {
    int maxVoices{LoadedSoundFont::kDefaultMaxVoicesPerSlot};
    int sampleRate{48000};
    int bank{0};
    int preset{0};
    uint16_t channelMask{0xFFFFU}; // bit c = MIDI channel c (default omni)
    int8_t transposeSemitones{0};
};

// Fixed-capacity, RT-safe per-slot voice engine wrapping one preallocated
// TinySoundFont v0.9 clone. All allocation/cloning/preset-lookup happens on
// the control plane; renderUnweaved(), handleMidiEvent(), allNotesOff(), and
// allSoundOff() are lock-free, allocation-free, and strictly bounded.
class SlotSynthHandle {
public:
    SlotSynthHandle() noexcept = default;
    SlotSynthHandle(LoadedSoundFont&& clone,
                    int presetIndex,
                    uint16_t channelMask,
                    int8_t transposeSemitones) noexcept;
    SlotSynthHandle(SlotSynthHandle&&) noexcept = default;
    SlotSynthHandle& operator=(SlotSynthHandle&&) noexcept = default;
    SlotSynthHandle(const SlotSynthHandle&) = delete;
    SlotSynthHandle& operator=(const SlotSynthHandle&) = delete;

    bool valid() const noexcept { return clone_.valid() && presetIndex_ >= 0; }
    int presetIndex() const noexcept { return presetIndex_; }
    int voiceCount() const noexcept { return clone_.voiceCount(); }
    int maxVoiceCount() const noexcept { return clone_.maxVoiceCount(); }
    int activeVoiceCount() const noexcept;
    uint16_t channelMask() const noexcept { return channelMask_; }
    int8_t transposeSemitones() const noexcept { return transposeSemitones_; }
    bool sustainDown() const noexcept { return sustainDown_; }

    LoadedSoundFont& mutableClone() noexcept { return clone_; }
    const LoadedSoundFont& clone() const noexcept { return clone_; }

    // RT-thread safe (zero alloc, zero locks, bounded O(maxVoices)).
    void handleMidiEvent(uint8_t status, uint8_t data1, uint8_t data2) noexcept;
    void allNotesOff() noexcept;
    void allSoundOff() noexcept;
    void renderUnweaved(float* planarOut, uint32_t frameCount) noexcept;

private:
    bool acceptsChannel(uint8_t channel) const noexcept {
        return (channelMask_ & static_cast<uint16_t>(1U << (channel & 0x0FU))) != 0U;
    }
    void triggerNoteOn(uint8_t rawNote, uint8_t velocity) noexcept;
    void triggerNoteOff(uint8_t rawNote) noexcept;
    void releaseSustainedNotes() noexcept;

    LoadedSoundFont clone_{};
    int presetIndex_{-1};
    uint16_t channelMask_{0xFFFFU};
    int8_t transposeSemitones_{0};
    bool sustainDown_{false};
    std::array<uint64_t, 2> sustainedNotes_{};
    // Immutable per-bundle transpose: maps raw MIDI note [0..127] -> transposed
    // key sent to TSF (or -1 if none). Must be revisited if live transpose is
    // ever added (LOW-02 contract).
    std::array<int8_t, 128> activeTransposedKey_{};
};

// InstrumentBundle payload owning one SlotSynthHandle plus a shared_ptr back
// to the originating SharedSampleEntry so off-RT destruction always acquires
// entry_->tsfLifecycleMutex() before closing the clone.
class SlotSynthBundlePayload {
public:
    using DestroyHook = void (*)(void* userContext) noexcept;

    const SharedSampleEntry& entry() const noexcept { return *entry_; }
    const SlotSynthHandle& synth() const noexcept { return synth_; }
    SlotSynthHandle& mutableSynth() noexcept { return synth_; }

private:
    friend std::unique_ptr<inpraise::core::InstrumentBundle> acquireSlotSynthBundle(
        SamplePool& pool,
        const std::string& key,
        const SlotSynthConfig& config,
        const Sf2MemoryBudget& cloneBudget,
        DestroyHook onDestroyHook,
        void* onDestroyContext) noexcept;
    friend void destroySlotSynthBundlePayload(void* rawPayload) noexcept;

    SlotSynthBundlePayload(std::shared_ptr<const SharedSampleEntry> entry,
                           SlotSynthHandle&& synth,
                           DestroyHook hook,
                           void* context) noexcept
        : entry_(std::move(entry)),
          synth_(std::move(synth)),
          onDestroyHook_(hook),
          onDestroyContext_(context) {}

    ~SlotSynthBundlePayload() {
        if (entry_) {
            entry_->closeClone(synth_.mutableClone());
            entry_.reset();
        } else {
            synth_.mutableClone().reset();
        }
        if (onDestroyHook_ != nullptr) {
            onDestroyHook_(onDestroyContext_);
        }
    }

    std::shared_ptr<const SharedSampleEntry> entry_;
    SlotSynthHandle synth_;
    DestroyHook onDestroyHook_{nullptr};
    void* onDestroyContext_{nullptr};
};

// Control/worker-thread only. Resolves (bank, preset) off-RT, clones under
// SharedSampleEntry::tsfLifecycleMutex() inside an active Sf2MemoryBudget scope,
// and wraps the SlotSynthHandle in a destroyer-identifiable InstrumentBundle.
std::unique_ptr<inpraise::core::InstrumentBundle> acquireSlotSynthBundle(
    SamplePool& pool,
    const std::string& key,
    const SlotSynthConfig& config,
    const Sf2MemoryBudget& cloneBudget,
    SlotSynthBundlePayload::DestroyHook onDestroyHook = nullptr,
    void* onDestroyContext = nullptr) noexcept;

const SlotSynthBundlePayload* inspectSlotSynthBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept;

SlotSynthBundlePayload* inspectMutableSlotSynthBundle(
    inpraise::core::InstrumentBundle* bundle) noexcept;

} // namespace inpraise::audio::sf2
