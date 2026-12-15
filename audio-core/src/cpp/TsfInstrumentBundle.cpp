#include "TsfInstrumentBundle.hpp"

#include <new>
#include <utility>

namespace inpraise::audio::sf2 {

void destroyTsfInstrumentPayload(void* rawPayload) noexcept {
    delete static_cast<TsfInstrumentPayload*>(rawPayload);
}

std::unique_ptr<inpraise::core::InstrumentBundle> wrapLoadedSoundFontInBundle(
    LoadedSoundFont& soundFont,
    std::size_t accountedBytes,
    TsfInstrumentPayload::DestroyHook onDestroyHook,
    void* onDestroyContext) noexcept {
    if (!soundFont.valid()) {
        return {};
    }

    TsfInstrumentPayload* payload = new (std::nothrow) TsfInstrumentPayload(
        std::move(soundFont),
        onDestroyHook,
        onDestroyContext);
    if (payload == nullptr) {
        // Allocation failed before payload constructor ran; soundFont is still
        // held by the caller.
        return {};
    }

    auto bundle = inpraise::core::InstrumentBundle::create(
        payload,
        accountedBytes,
        &destroyTsfInstrumentPayload);
    if (!bundle) {
        // InstrumentBundle allocation failed: restore soundFont ownership back
        // to the caller without invoking the destroy hook or losing the font.
        soundFont = std::move(payload->soundFont_);
        payload->onDestroyHook_ = nullptr;
        payload->onDestroyContext_ = nullptr;
        delete payload;
        return {};
    }

    return bundle;
}

const TsfInstrumentPayload* inspectTsfInstrumentBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept {
    if (bundle == nullptr || bundle->payload() == nullptr ||
        !bundle->hasDestroyer(&destroyTsfInstrumentPayload)) {
        return nullptr;
    }
    return static_cast<const TsfInstrumentPayload*>(bundle->payload());
}

} // namespace inpraise::audio::sf2
