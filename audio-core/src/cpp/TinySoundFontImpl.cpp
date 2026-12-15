// TinySoundFont v0.9 implementation, pinned in audio-core/CMakeLists.txt.
// Keep upstream source unmodified and instantiate it in this one translation unit.
#if defined(INPRAISE_TSF_AUDIT_ALLOCATOR)
#include "../../tests/TsfAuditAllocator.hpp"
#define TSF_MALLOC inpraise_tsf_audit_malloc
#define TSF_REALLOC inpraise_tsf_audit_realloc
#define TSF_FREE inpraise_tsf_audit_free
#else
#include "Sf2MemoryBudget.hpp"
#define TSF_MALLOC inpraise::audio::sf2::detail::tsfBudgetMalloc
#define TSF_REALLOC inpraise::audio::sf2::detail::tsfBudgetRealloc
#define TSF_FREE inpraise::audio::sf2::detail::tsfBudgetFree
#endif

#define TSF_IMPLEMENTATION
#include <tsf.h>

#if !defined(INPRAISE_TSF_AUDIT_ALLOCATOR)
namespace inpraise::audio::sf2::detail {

int tsfVoiceCount(const void* font) noexcept {
    return font ? static_cast<const tsf*>(font)->voiceNum : 0;
}

int tsfMaxVoiceCount(const void* font) noexcept {
    return font ? static_cast<const tsf*>(font)->maxVoiceNum : 0;
}

std::size_t tsfStructBytes() noexcept {
    return sizeof(tsf);
}

std::size_t tsfVoiceStructBytes() noexcept {
    return sizeof(struct tsf_voice);
}

int tsfNoteOn(void* font, int presetIndex, int key, float velocity) noexcept {
    return font ? tsf_note_on(static_cast<tsf*>(font), presetIndex, key, velocity) : 0;
}

void tsfNoteOff(void* font, int presetIndex, int key) noexcept {
    if (font) tsf_note_off(static_cast<tsf*>(font), presetIndex, key);
}

void tsfNoteOffAll(void* font) noexcept {
    if (font) tsf_note_off_all(static_cast<tsf*>(font));
}

void tsfAllSoundOff(void* font) noexcept {
    if (!font) return;
    tsf* f = static_cast<tsf*>(font);
    for (int i = 0; i < f->voiceNum; ++i) {
        f->voices[i].playingPreset = -1;
    }
}

void tsfRenderFloatUnweaved(void* font, float* outPlanar, int frames, int flagMixing) noexcept {
    if (font && outPlanar && frames > 0) {
        tsf_render_float(static_cast<tsf*>(font), outPlanar, frames, flagMixing);
    }
}

int tsfActiveVoiceCount(const void* font) noexcept {
    return font ? tsf_active_voice_count(const_cast<tsf*>(static_cast<const tsf*>(font))) : 0;
}

} // namespace inpraise::audio::sf2::detail
#endif
