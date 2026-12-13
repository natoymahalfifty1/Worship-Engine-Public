#include "AudioMixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace inpraise::core {
namespace {
constexpr float kPiOver2 = 1.57079632679489661923f;

inline float sanitizeNonNegFinite(double v, float fallback) noexcept {
    if (!std::isfinite(v)) {
        return fallback;
    }
    return static_cast<float>(v < 0.0 ? 0.0 : v);
}
} // namespace

void LinearRamp::setTarget(float newTarget, uint32_t rampSamples) noexcept {
    const float safeTarget = AudioMixer::sanitizeSample(newTarget);
    if (rampSamples == 0U || safeTarget == current) {
        reset(safeTarget);
        return;
    }
    if (safeTarget == target && remaining > 0U) {
        return;
    }
    target = safeTarget;
    step = (safeTarget - current) / static_cast<float>(rampSamples);
    remaining = rampSamples;
}

float LinearRamp::next() noexcept {
    if (remaining == 0U) {
        return current;
    }
    current += step;
    remaining -= 1U;
    if (remaining == 0U) {
        current = target;
        step = 0.0f;
    }
    return current;
}

AudioMixer::AudioMixer() noexcept {
    reset();
}

void AudioMixer::prepare(uint32_t defaultRampSamples, MixerPanMode panMode) noexcept {
    rampSamples_ = defaultRampSamples;
    panMode_ = panMode;
    reset();
}

void AudioMixer::reset() noexcept {
    initialized_ = false;
    masterPan_ = 0.0;
    for (uint32_t i = 0U; i < kMaxSlots; ++i) {
        slotGainRamp_[i].reset(1.0f);
        slotVolumeRamp_[i].reset(0.0f);
        slotPanRamp_[i].reset(0.0f);
        slotPanCache_[i] = computePanMatrix(0.0f, panMode_);
    }
    for (uint32_t b = 0U; b < kMaxBuses; ++b) {
        busGainRamp_[b].reset(1.0f);
        busVolumeRamp_[b].reset(0.0f);
        busPanRamp_[b].reset(0.0f);
        busPanCache_[b] = computePanMatrix(0.0f, panMode_);
        busLeft_[b].fill(0.0f);
        busRight_[b].fill(0.0f);
    }
    masterVolumeRamp_.reset(1.0f);
    masterPanRamp_.reset(0.0f);
    masterPanCache_ = computePanMatrix(0.0f, panMode_);
    masterLeft_.fill(0.0f);
    masterRight_.fill(0.0f);
}

void AudioMixer::setRampSamples(uint32_t rampSamples) noexcept {
    rampSamples_ = rampSamples;
}

void AudioMixer::setPanMode(MixerPanMode mode) noexcept {
    panMode_ = mode;
}

void AudioMixer::setRoutingMatrix(const MixerRoutingMatrix& routing) noexcept {
    for (uint32_t s = 0U; s < kMaxSlots; ++s) {
        routing_.slotDryGain[s] = sanitizeNonNegFinite(routing.slotDryGain[s], 0.0f);
        for (uint32_t b = 0U; b < kMaxBuses; ++b) {
            routing_.slotBusSends[s][b] = sanitizeNonNegFinite(routing.slotBusSends[s][b], 0.0f);
        }
    }
}

void AudioMixer::setMasterPan(double pan) noexcept {
    masterPan_ = std::isfinite(pan) ? pan : 0.0;
}

float AudioMixer::sanitizeAccumulate(float acc, float contrib) noexcept {
    const float safeAcc = sanitizeSample(acc);
    const float safeContrib = sanitizeSample(contrib);
    const float sum = safeAcc + safeContrib;
    return std::isfinite(sum) ? sum : safeAcc;
}

float AudioMixer::sanitizeSample(float x) noexcept {
    return std::isfinite(x) ? x : 0.0f;
}

float AudioMixer::clampPan(double pan) noexcept {
    if (!std::isfinite(pan)) {
        return 0.0f;
    }
    const double clamped = std::max(-1.0, std::min(1.0, pan));
    return static_cast<float>(clamped);
}

PanMatrix AudioMixer::computePanMatrix(float clampedPan, MixerPanMode mode) noexcept {
    const float p = std::max(-1.0f, std::min(1.0f, sanitizeSample(clampedPan)));
    PanMatrix m{};
    if (mode == MixerPanMode::Mono) {
        m.ll = (p > 0.0f) ? (1.0f - p) : 1.0f;
        m.rr = (p < 0.0f) ? (1.0f + p) : 1.0f;
        m.lr = 0.0f;
        m.rl = 0.0f;
        return m;
    }
    const float absP = std::fabs(p);
    const float scale = 1.0f / std::sqrt(absP + 1.0f);
    const float angle = absP * kPiOver2;
    const float s = std::sin(angle);
    const float c = std::cos(angle);
    if (p <= 0.0f) {
        m.ll = scale;
        m.lr = s * scale;
        m.rl = 0.0f;
        m.rr = c * scale;
    } else {
        m.ll = c * scale;
        m.lr = 0.0f;
        m.rl = s * scale;
        m.rr = scale;
    }
    return m;
}

float AudioMixer::logicFaderToLinear(double volume) noexcept {
    if (!std::isfinite(volume)) {
        return 0.0f;
    }
    const double norm = std::max(0.0, std::min(1.0, volume / 100.0));
    if (norm <= 0.002) {
        return 0.0f;
    }
    const double db = (norm < 0.2)
        ? (-60.0 + (norm / 0.2) * 40.0)
        : (-20.0 + ((norm - 0.2) / 0.8) * 26.02);
    return sanitizeSample(static_cast<float>(std::pow(10.0, db / 20.0)));
}

float AudioMixer::gainParamToLinear(double gainParam) noexcept {
    if (!std::isfinite(gainParam)) {
        return 0.0f;
    }
    const double clamped = std::max(0.0, std::min(100.0, gainParam));
    return static_cast<float>(clamped / 50.0);
}

void AudioMixer::processBlock(
    const WKAudioPatchSnapshot& patch,
    const std::array<StereoBufferView, kMaxSlots>& slotInputs,
    float* outLeft,
    float* outRight,
    uint32_t frameCount) noexcept {
    if (outLeft == nullptr || outRight == nullptr || frameCount == 0U) {
        return;
    }

    // Update ramp targets once per block (when rampSamples_ == 0 or first call, snap immediately).
    const uint32_t effectiveRamp = initialized_ ? rampSamples_ : 0U;
    initialized_ = true;

    for (uint32_t s = 0U; s < kMaxSlots; ++s) {
        const auto& slot = patch.slots[s];
        slotGainRamp_[s].setTarget(gainParamToLinear(slot.mix.gain), effectiveRamp);
        slotVolumeRamp_[s].setTarget(logicFaderToLinear(slot.mix.volume), effectiveRamp);
        slotPanRamp_[s].setTarget(clampPan(slot.mix.pan), effectiveRamp);
        if (slotPanRamp_[s].remaining == 0U) {
            slotPanCache_[s] = computePanMatrix(slotPanRamp_[s].current, panMode_);
        }
    }
    for (uint32_t b = 0U; b < kMaxBuses; ++b) {
        const auto& bus = patch.buses[b];
        busGainRamp_[b].setTarget(gainParamToLinear(bus.mix.gain), effectiveRamp);
        busVolumeRamp_[b].setTarget(logicFaderToLinear(bus.mix.volume), effectiveRamp);
        busPanRamp_[b].setTarget(clampPan(bus.mix.pan), effectiveRamp);
        if (busPanRamp_[b].remaining == 0U) {
            busPanCache_[b] = computePanMatrix(busPanRamp_[b].current, panMode_);
        }
    }
    masterVolumeRamp_.setTarget(logicFaderToLinear(patch.masterVolume), effectiveRamp);
    masterPanRamp_.setTarget(clampPan(masterPan_), effectiveRamp);
    if (masterPanRamp_.remaining == 0U) {
        masterPanCache_ = computePanMatrix(masterPanRamp_.current, panMode_);
    }

    const uint16_t soloMask = patch.soloSlotMask;
    bool anyBusSolo = false;
    for (uint32_t b = 0U; b < kMaxBuses; ++b) {
        if (patch.buses[b].mix.solo) {
            anyBusSolo = true;
            break;
        }
    }

    uint32_t offset = 0U;
    while (offset < frameCount) {
        const uint32_t chunk = std::min(kMaxChunkFrames, frameCount - offset);

        std::memset(masterLeft_.data(), 0, chunk * sizeof(float));
        std::memset(masterRight_.data(), 0, chunk * sizeof(float));
        for (uint32_t b = 0U; b < kMaxBuses; ++b) {
            std::memset(busLeft_[b].data(), 0, chunk * sizeof(float));
            std::memset(busRight_[b].data(), 0, chunk * sizeof(float));
        }

        // 1. Slot stage: gain -> volume -> pan -> mute/solo gate -> dry Master + bus sends
        for (uint32_t s = 0U; s < kMaxSlots; ++s) {
            const auto& slot = patch.slots[s];
            const bool isEmpty = (slot.engineType == WK_ENGINE_EMPTY);
            const bool soloBlocked = (soloMask != 0U) && ((soloMask & static_cast<uint16_t>(1U << s)) == 0U);
            const bool audible = !isEmpty && slot.mix.enabled && !slot.mix.muted && !soloBlocked;
            const bool hasBuffers = (slotInputs[s].left != nullptr && slotInputs[s].right != nullptr);

            if (!audible || !hasBuffers || slotVolumeRamp_[s].isSilentSteady() || slotGainRamp_[s].isSilentSteady()) {
                // Fast-forward silent ramps without touching accumulators.
                for (uint32_t n = 0U; n < chunk; ++n) {
                    (void)slotGainRamp_[s].next();
                    (void)slotVolumeRamp_[s].next();
                    (void)slotPanRamp_[s].next();
                }
                continue;
            }

            const float dryGain = routing_.slotDryGain[s];
            const float* inL = slotInputs[s].left + offset;
            const float* inR = slotInputs[s].right + offset;

            for (uint32_t n = 0U; n < chunk; ++n) {
                const float g = slotGainRamp_[s].next();
                const float v = slotVolumeRamp_[s].next();
                const bool panRamping = (slotPanRamp_[s].remaining > 0U);
                const float p = slotPanRamp_[s].next();
                if (panRamping) {
                    slotPanCache_[s] = computePanMatrix(p, panMode_);
                }
                const PanMatrix& pm = slotPanCache_[s];

                const float lIn = sanitizeSample(sanitizeSample(inL[n]) * g * v);
                const float rIn = sanitizeSample(sanitizeSample(inR[n]) * g * v);
                const float lOut = sanitizeAccumulate(lIn * pm.ll, rIn * pm.lr);
                const float rOut = sanitizeAccumulate(lIn * pm.rl, rIn * pm.rr);

                masterLeft_[n] = sanitizeAccumulate(masterLeft_[n], lOut * dryGain);
                masterRight_[n] = sanitizeAccumulate(masterRight_[n], rOut * dryGain);

                for (uint32_t b = 0U; b < kMaxBuses; ++b) {
                    const float sendGain = routing_.slotBusSends[s][b];
                    if (sendGain > 0.0f) {
                        busLeft_[b][n] = sanitizeAccumulate(busLeft_[b][n], lOut * sendGain);
                        busRight_[b][n] = sanitizeAccumulate(busRight_[b][n], rOut * sendGain);
                    }
                }
            }
        }

        // 2. Bus stage: gain -> volume -> pan -> enabled/solo gate -> sum to Master
        for (uint32_t b = 0U; b < kMaxBuses; ++b) {
            const auto& bus = patch.buses[b];
            const bool audible = bus.mix.enabled && (!anyBusSolo || bus.mix.solo);
            if (!audible || busVolumeRamp_[b].isSilentSteady() || busGainRamp_[b].isSilentSteady()) {
                for (uint32_t n = 0U; n < chunk; ++n) {
                    (void)busGainRamp_[b].next();
                    (void)busVolumeRamp_[b].next();
                    (void)busPanRamp_[b].next();
                }
                continue;
            }
            for (uint32_t n = 0U; n < chunk; ++n) {
                const float g = busGainRamp_[b].next();
                const float v = busVolumeRamp_[b].next();
                const bool panRamping = (busPanRamp_[b].remaining > 0U);
                const float p = busPanRamp_[b].next();
                if (panRamping) {
                    busPanCache_[b] = computePanMatrix(p, panMode_);
                }
                const PanMatrix& pm = busPanCache_[b];

                const float lIn = sanitizeSample(sanitizeSample(busLeft_[b][n]) * g * v);
                const float rIn = sanitizeSample(sanitizeSample(busRight_[b][n]) * g * v);
                const float bOutL = sanitizeAccumulate(lIn * pm.ll, rIn * pm.lr);
                const float bOutR = sanitizeAccumulate(lIn * pm.rl, rIn * pm.rr);
                masterLeft_[n] = sanitizeAccumulate(masterLeft_[n], bOutL);
                masterRight_[n] = sanitizeAccumulate(masterRight_[n], bOutR);
            }
        }

        // 3. Master stage: volume -> pan -> unclipped sanitized output
        for (uint32_t n = 0U; n < chunk; ++n) {
            const float mv = masterVolumeRamp_.next();
            const bool panRamping = (masterPanRamp_.remaining > 0U);
            const float mp = masterPanRamp_.next();
            if (panRamping) {
                masterPanCache_ = computePanMatrix(mp, panMode_);
            }
            const PanMatrix& pm = masterPanCache_;

            const float lIn = sanitizeSample(sanitizeSample(masterLeft_[n]) * mv);
            const float rIn = sanitizeSample(sanitizeSample(masterRight_[n]) * mv);
            outLeft[offset + n] = sanitizeAccumulate(lIn * pm.ll, rIn * pm.lr);
            outRight[offset + n] = sanitizeAccumulate(lIn * pm.rl, rIn * pm.rr);
        }

        offset += chunk;
    }
}

} // namespace inpraise::core
