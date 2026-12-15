#pragma once

#include "ImmutableSf2Input.hpp"

namespace inpraise::audio::sf2 {

enum class SoundFontLoadError : std::uint8_t {
    none,
    invalidBudget,
    inputCaptureFailed,
    validationFailed,
    parserFailed,
    streamCallbackFailed
};

struct SoundFontLoadResult;

// TSF-facing read/skip cursor over owned immutable bytes. Exposed internally so
// boundary failures can be tested without sending malformed data into TSF.
class TsfMemoryStreamAdapter {
public:
    explicit TsfMemoryStreamAdapter(const ImmutableSf2Input& input) noexcept;
    TsfMemoryStreamAdapter(const TsfMemoryStreamAdapter&) = delete;
    TsfMemoryStreamAdapter& operator=(const TsfMemoryStreamAdapter&) = delete;
    TsfMemoryStreamAdapter(TsfMemoryStreamAdapter&&) = delete;
    TsfMemoryStreamAdapter& operator=(TsfMemoryStreamAdapter&&) = delete;

    int readExact(void* destination, std::uint32_t requested) noexcept;
    int skipExact(std::uint32_t requested) noexcept;
    bool failed() const noexcept { return failed_; }
    std::uint64_t position() const noexcept { return position_; }

private:
    const ImmutableSf2Input* input_{nullptr};
    std::uint64_t position_{0};
    bool failed_{false};
};

class LoadedSoundFont {
public:
    static constexpr int kDefaultMaxVoicesPerSlot = 16;
    static constexpr int kMinMaxVoicesPerSlot = 1;
    static constexpr int kMaxAllowedVoicesPerSlot = 64;

    LoadedSoundFont() noexcept = default;
    ~LoadedSoundFont();
    LoadedSoundFont(LoadedSoundFont&& other) noexcept;
    LoadedSoundFont& operator=(LoadedSoundFont&& other) noexcept;
    LoadedSoundFont(const LoadedSoundFont&) = delete;
    LoadedSoundFont& operator=(const LoadedSoundFont&) = delete;

    bool valid() const noexcept { return font_ != nullptr; }
    int presetCount() const noexcept;
    int presetIndex(int bank, int preset) const noexcept;
    int voiceCount() const noexcept;
    int maxVoiceCount() const noexcept;
    void* rawFontHandle() noexcept { return font_; }
    const void* rawFontHandle() const noexcept { return font_; }
    static std::size_t tsfStructBytes() noexcept;
    static std::size_t tsfVoiceStructBytes() noexcept;
    const Sf2MemoryBudget& budget() const noexcept { return budget_; }
    void reset() noexcept;

    // Control/worker-thread only. Creates a TSF_STEREO_UNWEAVED clone sharing
    // immutable preset/sample data with its own preallocated voice array.
    // Callers sharing a template's non-atomic TSF refCount MUST hold the
    // owning SharedSampleEntry::tsfLifecycleMutex() across both cloning and
    // closing (see SharedSampleEntry::cloneWithMaxVoices / closeClone).
    LoadedSoundFont cloneWithMaxVoices(int maxVoices,
                                       int sampleRate,
                                       const Sf2MemoryBudget& cloneBudget) const noexcept;

    // Control-thread diagnostic helper reproducing tsf_copy() without calling
    // tsf_set_max_voices() on the copy (to test the maxVoiceNum copy trap).
    LoadedSoundFont rawCopyWithoutVoiceInitForTest(
        const Sf2MemoryBudget& cloneBudget) const noexcept;

private:
    friend struct SoundFontLoadResult;
    friend SoundFontLoadResult loadSoundFont(const InputSource&, const ValidationPolicy&,
                                               const Sf2MemoryBudget&) noexcept;
    explicit LoadedSoundFont(void* font, const Sf2MemoryBudget& budget) noexcept;

    void* font_{nullptr};
    Sf2MemoryBudget budget_{};
};

struct SoundFontLoadResult {
    SoundFontLoadError error{SoundFontLoadError::inputCaptureFailed};
    InputCaptureError captureError{InputCaptureError::none};
    ValidationError validationError{ValidationError::none};
    LoadedSoundFont soundFont{};

    bool loaded() const noexcept { return error == SoundFontLoadError::none && soundFont.valid(); }
};

// Worker/control-thread only. The returned owner must be destroyed on a
// control/worker thread; it is not an audio-thread instrument handle. It
// snapshots first, validates that snapshot, and passes those same bytes to TSF
// while a caller-injected allocation budget is active. Reuse one budget object
// for resources that must share an aggregate cap (for example active and
// pending candidates). No AudioCore/render integration is performed here.
SoundFontLoadResult loadSoundFont(const InputSource& source,
                                 const ValidationPolicy& validationPolicy,
                                 const Sf2MemoryBudget& memoryBudget) noexcept;

} // namespace inpraise::audio::sf2
