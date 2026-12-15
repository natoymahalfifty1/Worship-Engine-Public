#include "SlotSynthHandle.hpp"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

namespace inpraise::audio::sf2 {
namespace detail {
int tsfNoteOn(void* font, int presetIndex, int key, float velocity) noexcept;
void tsfNoteOff(void* font, int presetIndex, int key) noexcept;
void tsfNoteOffAll(void* font) noexcept;
void tsfAllSoundOff(void* font) noexcept;
void tsfRenderFloatUnweaved(void* font, float* outPlanar, int frames, int flagMixing) noexcept;
int tsfActiveVoiceCount(const void* font) noexcept;
} // namespace detail

void destroySlotSynthBundlePayload(void* rawPayload) noexcept {
    delete static_cast<SlotSynthBundlePayload*>(rawPayload);
}

SlotSynthHandle::SlotSynthHandle(LoadedSoundFont&& clone,
                                 int presetIndex,
                                 uint16_t channelMask,
                                 int8_t transposeSemitones) noexcept
    : clone_(std::move(clone)),
      presetIndex_(presetIndex),
      channelMask_(channelMask),
      transposeSemitones_(transposeSemitones) {
    activeTransposedKey_.fill(-1);
}

int SlotSynthHandle::activeVoiceCount() const noexcept {
    return clone_.valid() ? detail::tsfActiveVoiceCount(clone_.rawFontHandle()) : 0;
}

void SlotSynthHandle::triggerNoteOn(uint8_t rawNote, uint8_t velocity) noexcept {
    if (!valid()) return;
    const uint8_t note = static_cast<uint8_t>(rawNote & 0x7FU);
    const int transposed = std::clamp(static_cast<int>(note) + static_cast<int>(transposeSemitones_), 0, 127);
    const float vel = std::clamp(static_cast<float>(velocity) / 127.0f, 0.0f, 1.0f);
    activeTransposedKey_[note] = static_cast<int8_t>(transposed);
    const uint64_t bit = 1ULL << (note & 63U);
    sustainedNotes_[note >> 6U] &= ~bit;
    detail::tsfNoteOn(clone_.rawFontHandle(), presetIndex_, transposed, vel);
}

void SlotSynthHandle::triggerNoteOff(uint8_t rawNote) noexcept {
    if (!valid()) return;
    const uint8_t note = static_cast<uint8_t>(rawNote & 0x7FU);
    if (sustainDown_) {
        const uint64_t bit = 1ULL << (note & 63U);
        sustainedNotes_[note >> 6U] |= bit;
        return;
    }
    int key = activeTransposedKey_[note];
    if (key < 0) {
        key = std::clamp(static_cast<int>(note) + static_cast<int>(transposeSemitones_), 0, 127);
    }
    activeTransposedKey_[note] = -1;
    detail::tsfNoteOff(clone_.rawFontHandle(), presetIndex_, key);
}

void SlotSynthHandle::releaseSustainedNotes() noexcept {
    if (!valid()) return;
    for (int wordIdx = 0; wordIdx < 2; ++wordIdx) {
        uint64_t bits = sustainedNotes_[wordIdx];
        sustainedNotes_[wordIdx] = 0ULL;
        while (bits != 0ULL) {
            unsigned bitPos = 0U;
            uint64_t scan = bits;
            while ((scan & 1ULL) == 0ULL) {
                scan >>= 1U;
                ++bitPos;
            }
            const uint8_t note = static_cast<uint8_t>(wordIdx * 64 + static_cast<int>(bitPos));
            int key = activeTransposedKey_[note];
            if (key < 0) {
                key = std::clamp(static_cast<int>(note) + static_cast<int>(transposeSemitones_), 0, 127);
            }
            activeTransposedKey_[note] = -1;
            detail::tsfNoteOff(clone_.rawFontHandle(), presetIndex_, key);
            bits &= ~(1ULL << bitPos);
        }
    }
}

void SlotSynthHandle::handleMidiEvent(uint8_t status, uint8_t data1, uint8_t data2) noexcept {
    if (!valid()) return;
    const uint8_t msgType = static_cast<uint8_t>(status & 0xF0U);
    const uint8_t channel = static_cast<uint8_t>(status & 0x0FU);
    if (!acceptsChannel(channel)) return;

    if (msgType == 0x90U) {
        if (data2 > 0U) {
            triggerNoteOn(data1, data2);
        } else {
            triggerNoteOff(data1);
        }
    } else if (msgType == 0x80U) {
        triggerNoteOff(data1);
    } else if (msgType == 0xB0U) {
        const uint8_t cc = static_cast<uint8_t>(data1 & 0x7FU);
        if (cc == 64U) {
            const bool down = (data2 & 0x7FU) >= 64U;
            if (sustainDown_ && !down) {
                sustainDown_ = false;
                releaseSustainedNotes();
            } else {
                sustainDown_ = down;
            }
        } else if (cc == 123U) {
            allNotesOff();
        } else if (cc == 120U) {
            allSoundOff();
        }
    }
}

void SlotSynthHandle::allNotesOff() noexcept {
    sustainedNotes_[0] = 0ULL;
    sustainedNotes_[1] = 0ULL;
    activeTransposedKey_.fill(-1);
    sustainDown_ = false;
    if (valid()) {
        detail::tsfNoteOffAll(clone_.rawFontHandle());
    }
}

void SlotSynthHandle::allSoundOff() noexcept {
    sustainedNotes_[0] = 0ULL;
    sustainedNotes_[1] = 0ULL;
    activeTransposedKey_.fill(-1);
    sustainDown_ = false;
    if (valid()) {
        detail::tsfAllSoundOff(clone_.rawFontHandle());
    }
}

void SlotSynthHandle::renderUnweaved(float* planarOut, uint32_t frameCount) noexcept {
    if (planarOut == nullptr || frameCount == 0U) return;
    if (!valid()) {
        std::memset(planarOut, 0, static_cast<std::size_t>(frameCount) * 2U * sizeof(float));
        return;
    }
    detail::tsfRenderFloatUnweaved(clone_.rawFontHandle(), planarOut, static_cast<int>(frameCount), 0);
}

std::unique_ptr<inpraise::core::InstrumentBundle> acquireSlotSynthBundle(
    SamplePool& pool,
    const std::string& key,
    const SlotSynthConfig& config,
    const Sf2MemoryBudget& cloneBudget,
    SlotSynthBundlePayload::DestroyHook onDestroyHook,
    void* onDestroyContext) noexcept {
    // Borrow shared entry via regular pool bundle (avoids modifying SamplePool API).
    auto tempRef = pool.acquireBundle(key);
    if (!tempRef) return {};
    const auto* poolPayload = inspectSamplePoolBundle(tempRef.get());
    if (!poolPayload) return {};
    std::shared_ptr<const SharedSampleEntry> entry = poolPayload->sharedEntry();
    tempRef.reset();
    if (!entry || !entry->valid()) return {};

    // Resolve preset index strictly off-RT.
    const int presetIndex = entry->soundFont().presetIndex(config.bank, config.preset);
    if (presetIndex < 0) return {};

    LoadedSoundFont clone = entry->cloneWithMaxVoices(config.maxVoices, config.sampleRate, cloneBudget);
    if (!clone.valid()) return {};

    const std::size_t accounted = static_cast<std::size_t>(
        LoadedSoundFont::tsfStructBytes() +
        static_cast<std::size_t>(config.maxVoices) * LoadedSoundFont::tsfVoiceStructBytes());

    SlotSynthHandle handle(std::move(clone), presetIndex, config.channelMask, config.transposeSemitones);
    SlotSynthBundlePayload* payload = new (std::nothrow) SlotSynthBundlePayload(
        std::move(entry), std::move(handle), onDestroyHook, onDestroyContext);
    if (!payload) {
        if (handle.mutableClone().valid() && entry) {
            entry->closeClone(handle.mutableClone());
        }
        return {};
    }

    auto bundle = inpraise::core::InstrumentBundle::create(
        payload, accounted, &destroySlotSynthBundlePayload);
    if (!bundle) {
        payload->onDestroyHook_ = nullptr;
        payload->onDestroyContext_ = nullptr;
        delete payload;
        return {};
    }
    return bundle;
}

const SlotSynthBundlePayload* inspectSlotSynthBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept {
    if (bundle == nullptr || bundle->payload() == nullptr ||
        !bundle->hasDestroyer(&destroySlotSynthBundlePayload)) {
        return nullptr;
    }
    return static_cast<const SlotSynthBundlePayload*>(bundle->payload());
}

SlotSynthBundlePayload* inspectMutableSlotSynthBundle(
    inpraise::core::InstrumentBundle* bundle) noexcept {
    if (bundle == nullptr || bundle->mutablePayload() == nullptr ||
        !bundle->hasDestroyer(&destroySlotSynthBundlePayload)) {
        return nullptr;
    }
    return static_cast<SlotSynthBundlePayload*>(bundle->mutablePayload());
}

} // namespace inpraise::audio::sf2
