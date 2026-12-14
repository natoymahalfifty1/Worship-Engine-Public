#pragma once

#include "AudioCore.hpp"
#include "TsfSf2Loader.hpp"

#include <cstddef>
#include <memory>

namespace inpraise::audio::sf2 {

// Immutable control-plane payload wrapped inside core::InstrumentBundle.
// Holds exclusive ownership of LoadedSoundFont (and therefore the underlying
// TSF object and its retained originating Sf2MemoryBudget reference).
//
// Destruction occurs ONLY on a control/worker thread via AudioCore's
// collectRetiredInstrument() or quiescent shutdown(). Never destroy on RT.
class TsfInstrumentPayload {
public:
    using DestroyHook = void (*)(void* userContext) noexcept;

    LoadedSoundFont& soundFont() noexcept { return soundFont_; }
    const LoadedSoundFont& soundFont() const noexcept { return soundFont_; }

private:
    friend std::unique_ptr<inpraise::core::InstrumentBundle> wrapLoadedSoundFontInBundle(
        LoadedSoundFont& soundFont,
        std::size_t accountedBytes,
        DestroyHook onDestroyHook,
        void* onDestroyContext) noexcept;
    friend void destroyTsfInstrumentPayload(void* rawPayload) noexcept;

    TsfInstrumentPayload(LoadedSoundFont&& font,
                         DestroyHook hook,
                         void* context) noexcept
        : soundFont_(std::move(font)),
          onDestroyHook_(hook),
          onDestroyContext_(context) {}

    ~TsfInstrumentPayload() {
        soundFont_.reset();
        if (onDestroyHook_ != nullptr) {
            onDestroyHook_(onDestroyContext_);
        }
    }

    LoadedSoundFont soundFont_;
    DestroyHook onDestroyHook_{nullptr};
    void* onDestroyContext_{nullptr};
};

// Control/worker-thread only.
// Transfers ownership of `soundFont` into a new core::InstrumentBundle ONLY on
// success. On failure (invalid soundFont or allocation failure), `soundFont`
// remains owned by the caller unchanged.
std::unique_ptr<inpraise::core::InstrumentBundle> wrapLoadedSoundFontInBundle(
    LoadedSoundFont& soundFont,
    std::size_t accountedBytes,
    TsfInstrumentPayload::DestroyHook onDestroyHook = nullptr,
    void* onDestroyContext = nullptr) noexcept;

// Convenience helper for inspecting a bundle created by wrapLoadedSoundFontInBundle().
// Returns nullptr if bundle is null or has a null payload.
const TsfInstrumentPayload* inspectTsfInstrumentBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept;

} // namespace inpraise::audio::sf2
