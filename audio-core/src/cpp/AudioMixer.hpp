#pragma once

#include <array>
#include <cstdint>

#include "inpraise_audio_core.h"

namespace inpraise::core {

enum class MixerPanMode : uint8_t {
    Stereo = 0U,
    Mono = 1U
};

struct PanMatrix {
    float ll = 1.0f;
    float lr = 0.0f;
    float rl = 0.0f;
    float rr = 1.0f;
};

struct StereoBufferView {
    const float* left = nullptr;
    const float* right = nullptr;
};

/// Internal / test-harness routing matrix for 16 slots -> Master (dry) and 8 buses.
/// Bus sends remain omitted from C ABI v1 per OD-01 / DD-04.
struct MixerRoutingMatrix {
    std::array<float, WK_AUDIO_MAX_SLOTS> slotDryGain{};
    std::array<std::array<float, WK_AUDIO_MAX_BUSES>, WK_AUDIO_MAX_SLOTS> slotBusSends{};

    MixerRoutingMatrix() noexcept {
        slotDryGain.fill(1.0f);
        for (auto& row : slotBusSends) {
            row.fill(0.0f);
        }
    }
};

struct LinearRamp {
    float current = 0.0f;
    float target = 0.0f;
    float step = 0.0f;
    uint32_t remaining = 0U;

    void reset(float value) noexcept {
        current = value;
        target = value;
        step = 0.0f;
        remaining = 0U;
    }

    void setTarget(float newTarget, uint32_t rampSamples) noexcept;
    float next() noexcept;

    bool isSilentSteady() const noexcept {
        return current == 0.0f && target == 0.0f && remaining == 0U;
    }
};

/// Isolated, allocation-free, lock-free 16-slot / 8-bus / master real-time stereo mixer.
/// Does not perform SoundFont synthesis, audio effects DSP, or C ABI v2 changes.
class AudioMixer {
public:
    static constexpr uint32_t kMaxSlots = WK_AUDIO_MAX_SLOTS;
    static constexpr uint32_t kMaxBuses = WK_AUDIO_MAX_BUSES;
    static constexpr uint32_t kMaxChunkFrames = 512U;
    static constexpr uint32_t kDefaultRampSamples = 768U;

    AudioMixer() noexcept;

    void prepare(uint32_t defaultRampSamples = kDefaultRampSamples, MixerPanMode panMode = MixerPanMode::Stereo) noexcept;
    void reset() noexcept;

    void setRampSamples(uint32_t rampSamples) noexcept;
    uint32_t rampSamples() const noexcept { return rampSamples_; }

    void setPanMode(MixerPanMode mode) noexcept;
    MixerPanMode panMode() const noexcept { return panMode_; }

    void setRoutingMatrix(const MixerRoutingMatrix& routing) noexcept;
    void setMasterPan(double pan) noexcept;

    /// Deterministic real-time safe mixing entry point (zero heap alloc, zero locks, bounded <=512-frame chunks).
    /// Non-finite input samples or parameters are sanitized to 0.0f; output is unclipped float (DD-05).
    void processBlock(
        const WKAudioPatchSnapshot& patch,
        const std::array<StereoBufferView, kMaxSlots>& slotInputs,
        float* outLeft,
        float* outRight,
        uint32_t frameCount) noexcept;

    /// Safe accumulation: sanitizes `contrib` and preserves prior finite `acc` if `acc + contrib` overflows.
    static float sanitizeAccumulate(float acc, float contrib) noexcept;
    static float sanitizeSample(float x) noexcept;
    static float clampPan(double pan) noexcept;
    static PanMatrix computePanMatrix(float clampedPan, MixerPanMode mode) noexcept;
    /// Exact Android LogicFaderMapping (`0..100` normalized to `0..1`):
    /// `<= 0.002` -> `0.0f`; `(0.002, 0.2)` -> `-60..-20 dB`; `[0.2, 1.0]` -> `-20..+6.02 dB`.
    static float logicFaderToLinear(double volume) noexcept;
    /// Intentional iPadOS gain mapping (DD-02: ACCEPTED — INTENTIONAL IPADOS DESIGN):
    /// `clamp(gainParam, 0.0, 100.0) / 50.0` (0 -> 0.0x, 50 -> 1.0x, 100 -> 2.0x).
    /// Note: NOT verified as equivalent to Android ChannelMix.gain / BusMix.gain.
    static float gainParamToLinear(double gainParam) noexcept;

private:
    uint32_t rampSamples_ = kDefaultRampSamples;
    MixerPanMode panMode_ = MixerPanMode::Stereo;
    MixerRoutingMatrix routing_{};
    bool initialized_ = false;
    double masterPan_ = 0.0;

    std::array<LinearRamp, kMaxSlots> slotGainRamp_{};
    std::array<LinearRamp, kMaxSlots> slotVolumeRamp_{};
    std::array<LinearRamp, kMaxSlots> slotPanRamp_{};
    std::array<PanMatrix, kMaxSlots> slotPanCache_{};

    std::array<LinearRamp, kMaxBuses> busGainRamp_{};
    std::array<LinearRamp, kMaxBuses> busVolumeRamp_{};
    std::array<LinearRamp, kMaxBuses> busPanRamp_{};
    std::array<PanMatrix, kMaxBuses> busPanCache_{};

    LinearRamp masterVolumeRamp_{};
    LinearRamp masterPanRamp_{};
    PanMatrix masterPanCache_{};

    std::array<std::array<float, kMaxChunkFrames>, kMaxBuses> busLeft_{};
    std::array<std::array<float, kMaxChunkFrames>, kMaxBuses> busRight_{};
    std::array<float, kMaxChunkFrames> masterLeft_{};
    std::array<float, kMaxChunkFrames> masterRight_{};
};

} // namespace inpraise::core
