#include "TsfSf2Loader.hpp"

#include <tsf.h>

#include <utility>

namespace inpraise::audio::sf2 {
namespace detail {
int tsfVoiceCount(const void* font) noexcept;
int tsfMaxVoiceCount(const void* font) noexcept;
std::size_t tsfStructBytes() noexcept;
std::size_t tsfVoiceStructBytes() noexcept;
} // namespace detail
namespace {

int streamRead(void* context, void* destination, unsigned int requested) {
    return static_cast<TsfMemoryStreamAdapter*>(context)->readExact(
        destination, requested);
}

int streamSkip(void* context, unsigned int requested) {
    return static_cast<TsfMemoryStreamAdapter*>(context)->skipExact(requested);
}

} // namespace

TsfMemoryStreamAdapter::TsfMemoryStreamAdapter(const ImmutableSf2Input& input) noexcept
    : input_(&input) {}

int TsfMemoryStreamAdapter::readExact(void* destination,
                                     std::uint32_t requested) noexcept {
    if (failed_ || !input_ || !input_->valid() ||
        requested == 0 || !destination || position_ > input_->size() ||
        requested > input_->size() - static_cast<std::size_t>(position_)) {
        failed_ = true;
        return 0;
    }
    if (requested != 0) {
        const InputSource source = input_->inputSource();
        if (!source.readAt || source.readAt(source.context, position_, destination,
                                             requested) != requested) {
            failed_ = true;
            return 0;
        }
    }
    position_ += requested;
    // TSF's stream API returns an int byte count for reads. The accepted input
    // is capped at INT_MAX by the validator, so this exact count is representable.
    return requested == 0 ? 1 : static_cast<int>(requested);
}

int TsfMemoryStreamAdapter::skipExact(std::uint32_t requested) noexcept {
    if (failed_ || !input_ || !input_->valid() || position_ > input_->size() ||
        requested > input_->size() - static_cast<std::size_t>(position_)) {
        failed_ = true;
        return 0;
    }
    position_ += requested;
    return 1;
}

LoadedSoundFont::LoadedSoundFont(void* font,
                               const Sf2MemoryBudget& budget) noexcept
    : font_(font), budget_(budget) {}

LoadedSoundFont::~LoadedSoundFont() { reset(); }

LoadedSoundFont::LoadedSoundFont(LoadedSoundFont&& other) noexcept
    : font_(other.font_), budget_(std::move(other.budget_)) {
    other.font_ = nullptr;
}

LoadedSoundFont& LoadedSoundFont::operator=(LoadedSoundFont&& other) noexcept {
    if (this != &other) {
        reset();
        font_ = other.font_;
        budget_ = std::move(other.budget_);
        other.font_ = nullptr;
    }
    return *this;
}

int LoadedSoundFont::presetCount() const noexcept {
    return font_ ? tsf_get_presetcount(static_cast<const tsf*>(font_)) : 0;
}

int LoadedSoundFont::presetIndex(int bank, int preset) const noexcept {
    return font_ ? tsf_get_presetindex(static_cast<const tsf*>(font_), bank, preset) : -1;
}

int LoadedSoundFont::voiceCount() const noexcept {
    return detail::tsfVoiceCount(font_);
}

int LoadedSoundFont::maxVoiceCount() const noexcept {
    return detail::tsfMaxVoiceCount(font_);
}

std::size_t LoadedSoundFont::tsfStructBytes() noexcept {
    return detail::tsfStructBytes();
}

std::size_t LoadedSoundFont::tsfVoiceStructBytes() noexcept {
    return detail::tsfVoiceStructBytes();
}

void LoadedSoundFont::reset() noexcept {
    if (font_) {
        if (budget_.valid()) {
            ScopedTsfBudget budgetScope(budget_);
            tsf_close(static_cast<tsf*>(font_));
        } else {
            tsf_close(static_cast<tsf*>(font_));
        }
    }
    font_ = nullptr;
    budget_ = Sf2MemoryBudget{};
}

LoadedSoundFont LoadedSoundFont::cloneWithMaxVoices(
    int maxVoices,
    int sampleRate,
    const Sf2MemoryBudget& cloneBudget) const noexcept {
    if (!font_ || !cloneBudget.valid() || sampleRate < 1 ||
        maxVoices < kMinMaxVoicesPerSlot || maxVoices > kMaxAllowedVoicesPerSlot) {
        return {};
    }

    tsf* copy = nullptr;
    {
        ScopedTsfBudget budgetScope(cloneBudget);
        copy = tsf_copy(static_cast<tsf*>(font_));
        if (!copy) {
            return {};
        }
        tsf_set_output(copy, TSF_STEREO_UNWEAVED, sampleRate, 0.0f);
        if (!tsf_set_max_voices(copy, maxVoices)) {
            tsf_close(copy);
            return {};
        }
    }
    return LoadedSoundFont(copy, cloneBudget);
}

LoadedSoundFont LoadedSoundFont::rawCopyWithoutVoiceInitForTest(
    const Sf2MemoryBudget& cloneBudget) const noexcept {
    if (!font_ || !cloneBudget.valid()) {
        return {};
    }
    tsf* copy = nullptr;
    {
        ScopedTsfBudget budgetScope(cloneBudget);
        copy = tsf_copy(static_cast<tsf*>(font_));
    }
    return copy ? LoadedSoundFont(copy, cloneBudget) : LoadedSoundFont{};
}

SoundFontLoadResult loadSoundFont(const InputSource& source,
                                 const ValidationPolicy& validationPolicy,
                                 const Sf2MemoryBudget& memoryBudget) noexcept {
    SoundFontLoadResult result;
    if (!memoryBudget.valid()) {
        result.error = SoundFontLoadError::invalidBudget;
        return result;
    }

    ImmutableSf2Input input;
    result.captureError = ImmutableSf2Input::capture(
        source, validationPolicy.maxSourceBytes, memoryBudget, input);
    if (result.captureError != InputCaptureError::none) {
        result.error = SoundFontLoadError::inputCaptureFailed;
        return result;
    }

    const auto validation = validate(input.inputSource(), validationPolicy);
    result.validationError = validation.error;
    if (!validation.accepted()) {
        result.error = SoundFontLoadError::validationFailed;
        return result;
    }

    TsfMemoryStreamAdapter adapter(input);
    tsf_stream stream{&adapter, &streamRead, &streamSkip};
    tsf* font = nullptr;
    {
        ScopedTsfBudget budgetScope(memoryBudget);
        font = tsf_load(&stream);
        if (adapter.failed()) {
            if (font) tsf_close(font);
            result.error = SoundFontLoadError::streamCallbackFailed;
            return result;
        }
        if (!font) {
            result.error = SoundFontLoadError::parserFailed;
            return result;
        }
    }

    result.soundFont = LoadedSoundFont(font, memoryBudget);
    result.error = SoundFontLoadError::none;
    return result;
}

} // namespace inpraise::audio::sf2
