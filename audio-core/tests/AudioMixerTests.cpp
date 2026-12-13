#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

#include "AudioMixer.hpp"

#define MIXER_CHECK(expr)                                                                 \
    do {                                                                                  \
        if (!(expr)) {                                                                    \
            std::cerr << "FAIL [" << __LINE__ << "]: " #expr << "\n";                     \
            std::exit(1);                                                                 \
        }                                                                                 \
    } while (false)

using inpraise::core::AudioMixer;
using inpraise::core::MixerPanMode;
using inpraise::core::MixerRoutingMatrix;
using inpraise::core::PanMatrix;
using inpraise::core::StereoBufferView;

namespace {

constexpr float kEps = 1e-5f;

bool approx(float a, float b, float eps = kEps) {
    return std::fabs(a - b) <= eps;
}

WKAudioPatchSnapshot makeDefaultPatch() {
    WKAudioPatchSnapshot p{};
    p.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    // LogicFaderMapping: v = 100.0 -> +6.02 dB (~2.0x). Use a neutral reference test helper below where unity is desired.
    p.masterVolume = 100.0;
    for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
        p.slots[s].engineType = WK_ENGINE_EMPTY;
        p.slots[s].mix.enabled = true;
        p.slots[s].mix.muted = false;
        p.slots[s].mix.volume = 70.0;
        p.slots[s].mix.gain = 50.0;
        p.slots[s].mix.pan = 0.0;
    }
    for (uint32_t b = 0U; b < WK_AUDIO_MAX_BUSES; ++b) {
        p.buses[b].mix.enabled = true;
        p.buses[b].mix.solo = false;
        p.buses[b].mix.volume = 100.0;
        p.buses[b].mix.gain = 50.0;
        p.buses[b].mix.pan = 0.0;
    }
    return p;
}

double volumeForUnityLinear() {
    // Solve LogicFaderMapping upper segment (-20..+6.02 dB over norm 0.2..1.0) for dB = 0.0:
    // -20 + ((norm - 0.2) / 0.8) * 26.02 = 0  =>  norm = 0.2 + (20.0 / 26.02) * 0.8
    return (0.2 + (20.0 / 26.02) * 0.8) * 100.0;
}

std::array<StereoBufferView, AudioMixer::kMaxSlots> emptyInputs() {
    return {};
}

// 1. One active slot
void test01OneActiveSlot() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;

    std::array<float, 4> inL{0.5f, -0.5f, 0.25f, 0.0f};
    std::array<float, 4> inR{0.25f, 0.75f, -0.25f, 0.0f};
    auto inputs = emptyInputs();
    inputs[0] = {inL.data(), inR.data()};

    std::array<float, 4> outL{}, outR{};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 4U);
    for (size_t i = 0; i < 4; ++i) {
        MIXER_CHECK(approx(outL[i], inL[i]));
        MIXER_CHECK(approx(outR[i], inR[i]));
    }
}

// 2. Two slots summed into one bus
void test02TwoSlotsSummedToOneBus() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    routing.slotBusSends[1][0] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.buses[0].mix.volume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SAMPLER;
    patch.slots[1].mix.volume = unity;

    std::array<float, 2> s0L{0.25f, 0.25f}, s0R{0.1f, 0.2f};
    std::array<float, 2> s1L{0.5f, 0.25f}, s1R{0.3f, 0.4f};
    auto inputs = emptyInputs();
    inputs[0] = {s0L.data(), s0R.data()};
    inputs[1] = {s1L.data(), s1R.data()};

    std::array<float, 2> outL{}, outR{};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(approx(outL[0], 0.75f));
    MIXER_CHECK(approx(outR[0], 0.40f));
    MIXER_CHECK(approx(outL[1], 0.50f));
    MIXER_CHECK(approx(outR[1], 0.60f));
}

// 3. Two buses summed to master
void test03TwoBusesSummedToMaster() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    routing.slotBusSends[1][3] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.buses[0].mix.volume = unity;
    patch.buses[3].mix.volume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SF2;
    patch.slots[1].mix.volume = unity;

    std::array<float, 2> s0{0.2f, 0.3f}, s1{0.4f, 0.5f};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};

    std::array<float, 2> outL{}, outR{};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(approx(outL[0], 0.6f));
    MIXER_CHECK(approx(outR[0], 0.6f));
    MIXER_CHECK(approx(outL[1], 0.8f));
    MIXER_CHECK(approx(outR[1], 0.8f));
}

// 4. Left, center, and right pan (Stereo exact Android cross-mix matrix)
void test04LeftCenterRightPanStereo() {
    const PanMatrix center = AudioMixer::computePanMatrix(0.0f, MixerPanMode::Stereo);
    MIXER_CHECK(approx(center.ll, 1.0f) && approx(center.lr, 0.0f) && approx(center.rl, 0.0f) && approx(center.rr, 1.0f));

    const float invSqrt2 = 1.0f / std::sqrt(2.0f);
    const PanMatrix left = AudioMixer::computePanMatrix(-1.0f, MixerPanMode::Stereo);
    MIXER_CHECK(approx(left.ll, invSqrt2) && approx(left.lr, invSqrt2) && approx(left.rl, 0.0f) && approx(left.rr, 0.0f));

    const PanMatrix right = AudioMixer::computePanMatrix(1.0f, MixerPanMode::Stereo);
    MIXER_CHECK(approx(right.ll, 0.0f) && approx(right.lr, 0.0f) && approx(right.rl, invSqrt2) && approx(right.rr, invSqrt2));

    // Also verify end-to-end sample matrix on hard left: (1.0, 1.0) -> (sqrt(2), 0.0)
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[0].mix.pan = -1.0;

    std::array<float, 1> inL{1.0f}, inR{1.0f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {inL.data(), inR.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], std::sqrt(2.0f)));
    MIXER_CHECK(approx(outR[0], 0.0f));
}

// 5. Stereo and Mono pan modes
void test05StereoAndMonoModes() {
    const PanMatrix monoL = AudioMixer::computePanMatrix(-1.0f, MixerPanMode::Mono);
    MIXER_CHECK(approx(monoL.ll, 1.0f) && approx(monoL.rr, 0.0f) && approx(monoL.lr, 0.0f) && approx(monoL.rl, 0.0f));
    const PanMatrix monoR = AudioMixer::computePanMatrix(1.0f, MixerPanMode::Mono);
    MIXER_CHECK(approx(monoR.ll, 0.0f) && approx(monoR.rr, 1.0f) && approx(monoR.lr, 0.0f) && approx(monoR.rl, 0.0f));
    const PanMatrix monoMid = AudioMixer::computePanMatrix(0.5f, MixerPanMode::Mono);
    MIXER_CHECK(approx(monoMid.ll, 0.5f) && approx(monoMid.rr, 1.0f));
}

// 6. Channel mute
void test06ChannelMute() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[0].mix.muted = true;

    std::array<float, 4> in{0.8f, 0.8f, 0.8f, 0.8f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 4U);
    for (size_t i = 0; i < 4; ++i) {
        MIXER_CHECK(outL[i] == 0.0f && outR[i] == 0.0f);
    }
}

// 7. Channel solo
void test07ChannelSolo() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.soloSlotMask = static_cast<uint16_t>(1U << 0);
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SF2;
    patch.slots[1].mix.volume = unity;

    std::array<float, 2> s0{0.4f, 0.4f}, s1{0.8f, 0.8f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(approx(outL[0], 0.4f) && approx(outR[0], 0.4f));
}

// 8. Multiple soloed channels
void test08MultipleSoloedChannels() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.soloSlotMask = static_cast<uint16_t>((1U << 0) | (1U << 2));
    for (int s : {0, 1, 2}) {
        patch.slots[s].engineType = WK_ENGINE_SF2;
        patch.slots[s].mix.volume = unity;
    }
    std::array<float, 1> s0{0.1f}, s1{0.9f}, s2{0.25f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    inputs[2] = {s2.data(), s2.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], 0.35f) && approx(outR[0], 0.35f));
}

// 9. Bus enabled / disabled behavior
void test09BusDisabled() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.buses[0].mix.enabled = false;
    patch.buses[0].mix.volume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;

    std::array<float, 2> s0{0.5f, 0.5f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(outL[0] == 0.0f && outR[0] == 0.0f);
}

// 10. Bus solo
void test10BusSolo() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    routing.slotBusSends[1][1] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.buses[0].mix.volume = unity;
    patch.buses[0].mix.solo = true;
    patch.buses[1].mix.volume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SF2;
    patch.slots[1].mix.volume = unity;

    std::array<float, 1> s0{0.3f}, s1{0.7f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], 0.3f) && approx(outR[0], 0.3f));
}

// 11. Conflicting mute and solo (DD-03: mute-wins)
void test11ConflictingMuteAndSolo() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.soloSlotMask = static_cast<uint16_t>(1U << 0);
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[0].mix.muted = true;

    std::array<float, 1> s0{0.8f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(outL[0] == 0.0f && outR[0] == 0.0f);
}

// 12. Master volume (LogicFaderMapping curve)
void test12MasterVolumeLogicFader() {
    MIXER_CHECK(AudioMixer::logicFaderToLinear(0.0) == 0.0f);
    MIXER_CHECK(AudioMixer::logicFaderToLinear(0.2) == 0.0f); // norm == 0.002 -> -inf
    MIXER_CHECK(approx(AudioMixer::logicFaderToLinear(20.0), 0.1f, 1e-4f)); // -20 dB
    MIXER_CHECK(approx(AudioMixer::logicFaderToLinear(volumeForUnityLinear()), 1.0f, 1e-4f)); // 0 dB
    MIXER_CHECK(approx(AudioMixer::logicFaderToLinear(100.0), static_cast<float>(std::pow(10.0, 6.02 / 20.0)), 1e-4f));
}

// 13. Gain and volume 768-sample linear ramps
void test13GainAndVolumeRamps768() {
    AudioMixer mixer;
    mixer.prepare(AudioMixer::kDefaultRampSamples, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = 0.0;

    std::vector<float> in(768, 1.0f), outL(768, 0.0f), outR(768, 0.0f);
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(outL[0] == 0.0f);

    patch.slots[0].mix.volume = unity;
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 768U);
    // Monotonically ramps from ~0 to 1.0 over 768 samples (spanning 512 + 256 chunks)
    MIXER_CHECK(outL[0] > 0.0f && outL[0] < 0.01f);
    MIXER_CHECK(approx(outL[383], 0.5f, 0.01f));
    MIXER_CHECK(approx(outL[767], 1.0f, 1e-4f));
}

// 14. Zero-length ramp snaps immediately
void test14ZeroLengthRamp() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = 0.0;

    std::array<float, 1> in{1.0f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(outL[0] == 0.0f);

    patch.slots[0].mix.volume = unity;
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], 1.0f));
}

// 15. NaN and Infinity handling (DD-05: sanitized finite output, unclipped)
void test15NaNAndInfinitySanitized() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    std::array<float, 3> inL{nan, inf, 2.5f}, inR{-inf, nan, -2.5f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {inL.data(), inR.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 3U);
    MIXER_CHECK(outL[0] == 0.0f && outR[0] == 0.0f);
    MIXER_CHECK(outL[1] == 0.0f && outR[1] == 0.0f);
    // Unclipped output > 1.0 preserved when finite (DD-05)
    MIXER_CHECK(approx(outL[2], 2.5f) && approx(outR[2], -2.5f));
}

// 16. Empty / inactive slots skipped
void test16EmptyAndInactiveSlots() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_EMPTY;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SF2;
    patch.slots[1].mix.enabled = false;
    patch.slots[1].mix.volume = unity;

    std::array<float, 2> in{1.0f, 1.0f}, outL{9.0f, 9.0f}, outR{9.0f, 9.0f};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    inputs[1] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(outL[0] == 0.0f && outR[0] == 0.0f);
}

// 17. All 16 slots active
void test17All16SlotsActive() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    std::array<float, 4> in{0.1f, 0.1f, 0.1f, 0.1f};
    auto inputs = emptyInputs();
    for (uint32_t s = 0U; s < AudioMixer::kMaxSlots; ++s) {
        patch.slots[s].engineType = WK_ENGINE_SF2;
        patch.slots[s].mix.volume = unity;
        inputs[s] = {in.data(), in.data()};
    }
    std::array<float, 4> outL{}, outR{};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 4U);
    MIXER_CHECK(approx(outL[0], 1.6f) && approx(outR[0], 1.6f));
}

// 18. All 8 buses active
void test18All8BusesActive() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    for (uint32_t b = 0U; b < AudioMixer::kMaxBuses; ++b) {
        routing.slotBusSends[0][b] = 1.0f;
    }
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    for (uint32_t b = 0U; b < AudioMixer::kMaxBuses; ++b) {
        patch.buses[b].mix.volume = unity;
    }
    std::array<float, 2> in{0.25f, 0.25f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(approx(outL[0], 2.0f) && approx(outR[0], 2.0f));
}

// 19. Repeated deterministic render output
void test19DeterministicRepeat() {
    AudioMixer m1, m2;
    m1.prepare(0U, MixerPanMode::Stereo);
    m2.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.pan = -0.35;
    std::array<float, 16> in{};
    for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<float>(i) * 0.05f - 0.3f;
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    std::array<float, 16> l1{}, r1{}, l2{}, r2{};
    m1.processBlock(patch, inputs, l1.data(), r1.data(), 16U);
    m2.processBlock(patch, inputs, l2.data(), r2.data(), 16U);
    for (size_t i = 0; i < 16; ++i) {
        MIXER_CHECK(l1[i] == l2[i] && r1[i] == r2[i]);
    }
}

// 20. Buffer-boundary and maximum chunk (>512 frames) behavior
void test20ChunkBoundaryOver512() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;

    const uint32_t total = 1200U; // spans 512 + 512 + 176 chunks
    std::vector<float> in(total), outL(total, 0.0f), outR(total, 0.0f);
    for (uint32_t i = 0U; i < total; ++i) in[i] = static_cast<float>(i) * 0.001f;
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), total);
    for (uint32_t i = 0U; i < total; ++i) {
        MIXER_CHECK(approx(outL[i], in[i]) && approx(outR[i], in[i]));
    }
}

// 21. Bus mix pan
void test21BusPan() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.buses[0].mix.volume = unity;
    patch.buses[0].mix.pan = -1.0;

    std::array<float, 1> in{1.0f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], std::sqrt(2.0f)));
    MIXER_CHECK(approx(outR[0], 0.0f));
}

// 22. Master pan
void test22MasterPan() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    mixer.setMasterPan(1.0);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;

    std::array<float, 1> in{1.0f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], 0.0f));
    MIXER_CHECK(approx(outR[0], std::sqrt(2.0f)));
}

// 23. Accepted iPadOS gainParamToLinear mapping (DD-02: ACCEPTED — INTENTIONAL IPADOS DESIGN; not Android parity)
void test23GainParamToLinearValues() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(-10.0), 0.0f));
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(0.0), 0.0f));
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(25.0), 0.5f));
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(50.0), 1.0f));
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(75.0), 1.5f));
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(100.0), 2.0f));
    MIXER_CHECK(approx(AudioMixer::gainParamToLinear(150.0), 2.0f));
    MIXER_CHECK(AudioMixer::gainParamToLinear(nan) == 0.0f);
    MIXER_CHECK(AudioMixer::gainParamToLinear(inf) == 0.0f);
    MIXER_CHECK(AudioMixer::gainParamToLinear(-inf) == 0.0f);
}

// 24. Bus disabled combined with bus solo (DD-03b: disable-wins)
void test24BusDisabledAndSolo() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.buses[0].mix.volume = unity;
    patch.buses[0].mix.enabled = false;
    patch.buses[0].mix.solo = true;

    std::array<float, 2> in{0.7f, 0.7f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(outL[0] == 0.0f && outR[0] == 0.0f);
}

// 25. Slot solo combined with bus solo
void test25SlotSoloAndBusSoloCombined() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    routing.slotBusSends[1][0] = 1.0f;
    routing.slotBusSends[0][1] = 1.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.soloSlotMask = static_cast<uint16_t>(1U << 0);
    patch.buses[0].mix.volume = unity;
    patch.buses[0].mix.solo = true;
    patch.buses[1].mix.volume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SF2;
    patch.slots[1].mix.volume = unity;

    std::array<float, 1> s0{0.35f}, s1{0.65f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(approx(outL[0], 0.35f) && approx(outR[0], 0.35f));
}

// 26. Non-finite mix parameters sanitized to safe finite values
void test26NonFiniteMixParameters() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    auto patch = makeDefaultPatch();
    patch.masterVolume = inf;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = nan;
    patch.slots[0].mix.gain = inf;
    patch.slots[0].mix.pan = -inf;

    std::array<float, 2> in{0.5f, 0.5f}, outL{1.0f, 1.0f}, outR{1.0f, 1.0f};
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 2U);
    MIXER_CHECK(std::isfinite(outL[0]) && outL[0] == 0.0f);
    MIXER_CHECK(std::isfinite(outR[0]) && outR[0] == 0.0f);
}

// 27. Intermediate float overflow does not poison subsequent valid slots (HIGH-02)
void test27IntermediateOverflowIsolated() {
    AudioMixer mixer;
    mixer.prepare(0U, MixerPanMode::Stereo);
    MixerRoutingMatrix routing;
    routing.slotDryGain[0] = 10.0f;
    routing.slotDryGain[1] = 1.0f;
    routing.slotBusSends[0][0] = 10.0f;
    mixer.setRoutingMatrix(routing);

    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.buses[0].mix.volume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = unity;
    patch.slots[1].engineType = WK_ENGINE_SF2;
    patch.slots[1].mix.volume = unity;

    const float huge = std::numeric_limits<float>::max() * 0.5f;
    std::array<float, 1> s0{huge}, s1{0.5f}, outL{}, outR{};
    auto inputs = emptyInputs();
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(std::isfinite(outL[0]) && approx(outL[0], 0.5f));
    MIXER_CHECK(std::isfinite(outR[0]) && approx(outR[0], 0.5f));
}

// 28. Multi-block ramp continuation across 3 x 256 = 768 frames (LOW-02 / MEDIUM-01)
void test28MultiBlockRampContinuation() {
    AudioMixer mixer;
    mixer.prepare(AudioMixer::kDefaultRampSamples, MixerPanMode::Stereo);
    auto patch = makeDefaultPatch();
    const double unity = volumeForUnityLinear();
    patch.masterVolume = unity;
    patch.slots[0].engineType = WK_ENGINE_SF2;
    patch.slots[0].mix.volume = 0.0;

    std::array<float, 256> in{}, outL{}, outR{};
    in.fill(1.0f);
    auto inputs = emptyInputs();
    inputs[0] = {in.data(), in.data()};
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 1U);
    MIXER_CHECK(outL[0] == 0.0f);

    patch.slots[0].mix.volume = unity;
    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 256U);
    MIXER_CHECK(approx(outL[255], 1.0f / 3.0f, 0.01f));

    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 256U);
    MIXER_CHECK(approx(outL[255], 2.0f / 3.0f, 0.01f));

    mixer.processBlock(patch, inputs, outL.data(), outR.data(), 256U);
    MIXER_CHECK(approx(outL[255], 1.0f, 1e-4f));
}

} // namespace

int main() {
    test01OneActiveSlot();
    test02TwoSlotsSummedToOneBus();
    test03TwoBusesSummedToMaster();
    test04LeftCenterRightPanStereo();
    test05StereoAndMonoModes();
    test06ChannelMute();
    test07ChannelSolo();
    test08MultipleSoloedChannels();
    test09BusDisabled();
    test10BusSolo();
    test11ConflictingMuteAndSolo();
    test12MasterVolumeLogicFader();
    test13GainAndVolumeRamps768();
    test14ZeroLengthRamp();
    test15NaNAndInfinitySanitized();
    test16EmptyAndInactiveSlots();
    test17All16SlotsActive();
    test18All8BusesActive();
    test19DeterministicRepeat();
    test20ChunkBoundaryOver512();
    test21BusPan();
    test22MasterPan();
    test23GainParamToLinearValues();
    test24BusDisabledAndSolo();
    test25SlotSoloAndBusSoloCombined();
    test26NonFiniteMixParameters();
    test27IntermediateOverflowIsolated();
    test28MultiBlockRampContinuation();
    std::cout << "All 28 audio_mixer_tests passed.\n";
    return 0;
}
