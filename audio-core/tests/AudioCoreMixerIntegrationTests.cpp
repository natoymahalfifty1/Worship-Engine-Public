#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

#include "AudioCore.hpp"

#define CORE_MIX_CHECK(expr)                                                              \
    do {                                                                                  \
        if (!(expr)) {                                                                    \
            std::cerr << "FAIL [" << __LINE__ << "]: " #expr << "\n";                     \
            std::exit(1);                                                                 \
        }                                                                                 \
    } while (false)

using inpraise::core::AudioCore;
using inpraise::core::AudioFormatContract;
using inpraise::core::MidiWireEvent;
using inpraise::core::MixerPanMode;
using inpraise::core::MixerRoutingMatrix;
using inpraise::core::StereoBufferView;

namespace {

constexpr float kEps = 1e-4f;

bool approx(float a, float b, float eps = kEps) {
    return std::fabs(a - b) <= eps;
}

double volumeForUnityLinear() {
    return (0.2 + (20.0 / 26.02) * 0.8) * 100.0;
}

WKAudioPatchUpdate makeActiveSlotPatch(uint32_t slotCount, double unityVol) {
    WKAudioPatchUpdate u{};
    u.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    u.updateFlags = WK_PATCH_FLAG_LEVELS | WK_PATCH_FLAG_MASTER | WK_PATCH_FLAG_SOLO;
    u.masterVolume = unityVol;
    u.soloSlotMask = 0U;
    for (uint32_t s = 0U; s < slotCount; ++s) {
        u.slotMask |= static_cast<uint16_t>(1U << s);
        u.slots[s].engineType = WK_ENGINE_SF2;
        u.slots[s].mix.enabled = true;
        u.slots[s].mix.muted = false;
        u.slots[s].mix.volume = unityVol;
        u.slots[s].mix.gain = 50.0;
        u.slots[s].mix.pan = 0.0;
    }
    u.busMask = 0xFFU;
    for (uint32_t b = 0U; b < WK_AUDIO_MAX_BUSES; ++b) {
        u.buses[b].mix.enabled = true;
        u.buses[b].mix.solo = false;
        u.buses[b].mix.volume = unityVol;
        u.buses[b].mix.gain = 50.0;
        u.buses[b].mix.pan = 0.0;
    }
    return u;
}

// 1. One active slot produces expected stereo output through AudioCore
void test01OneActiveSlotThroughAudioCore() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(1U, unity), false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 4> inL{0.5f, -0.5f, 0.25f, 0.0f}, inR{0.25f, 0.75f, -0.25f, 0.0f};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {inL.data(), inR.data()};
    std::array<float, 4> outL{}, outR{};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 4U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    for (size_t i = 0; i < 4; ++i) {
        CORE_MIX_CHECK(approx(outL[i], inL[i]) && approx(outR[i], inR[i]));
    }
}

// 2. Multiple slots mix correctly
void test02MultipleSlotsMix() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(3U, unity), false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 2> s0{0.1f, 0.2f}, s1{0.3f, 0.4f}, s2{0.5f, 0.1f}, outL{}, outR{};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    inputs[2] = {s2.data(), s2.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 2U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    CORE_MIX_CHECK(approx(outL[0], 0.9f) && approx(outR[0], 0.9f));
    CORE_MIX_CHECK(approx(outL[1], 0.7f) && approx(outR[1], 0.7f));
}

// 3. Channel volume and accepted iPadOS gain (DD-02 Option B: gain / 50.0)
void test03ChannelVolumeAndGain() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    auto u = makeActiveSlotPatch(1U, unity);
    u.slots[0].mix.gain = 75.0; // 1.5x per accepted iPadOS Option B
    CORE_MIX_CHECK(core.enqueuePatchUpdate(u, false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 2> in{0.4f, -0.4f}, outL{}, outR{};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {in.data(), in.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 2U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    CORE_MIX_CHECK(approx(outL[0], 0.6f) && approx(outR[1], -0.6f));
}

// 4. Channel pan, mute, and solo
void test04ChannelPanMuteAndSolo() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    auto u = makeActiveSlotPatch(2U, unity);
    u.slots[0].mix.pan = -1.0;
    u.soloSlotMask = static_cast<uint16_t>(1U << 0);
    CORE_MIX_CHECK(core.enqueuePatchUpdate(u, false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 1> s0{1.0f}, s1{0.8f}, outL{}, outR{};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 1U, 48000.0, 1000ULL, false, 0ULL);
    CORE_MIX_CHECK(approx(outL[0], std::sqrt(2.0f)) && approx(outR[0], 0.0f));

    // Mute-wins when muted && soloed
    WKAudioChannelMix muted{true, true, unity, 50.0, 0.0};
    CORE_MIX_CHECK(core.setChannelMix(0U, muted));
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 1U, 48000.0, 1000ULL, false, 1ULL);
    core.leaveCallback();
    core.beginStop();
    CORE_MIX_CHECK(outL[0] == 0.0f && outR[0] == 0.0f);
}

// 5. Bus volume, gain, pan, and solo
void test05BusRoutingVolumeGainPanSolo() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    MixerRoutingMatrix routing;
    routing.slotDryGain.fill(0.0f);
    routing.slotBusSends[0][0] = 1.0f;
    routing.slotBusSends[1][1] = 1.0f;
    CORE_MIX_CHECK(core.setMixerRoutingMatrix(routing));
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));

    const double unity = volumeForUnityLinear();
    auto u = makeActiveSlotPatch(2U, unity);
    u.buses[0].mix.gain = 25.0; // 0.5x
    u.buses[0].mix.pan = -1.0;
    u.buses[0].mix.solo = true;
    CORE_MIX_CHECK(core.enqueuePatchUpdate(u, false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 1> s0{1.0f}, s1{0.9f}, outL{}, outR{};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 1U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    CORE_MIX_CHECK(approx(outL[0], 0.5f * std::sqrt(2.0f)) && approx(outR[0], 0.0f));
}

// 6. Master volume and pan
void test06MasterVolumeAndPan() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    CORE_MIX_CHECK(core.setMixerMasterPan(1.0));
    const double unity = volumeForUnityLinear();
    auto u = makeActiveSlotPatch(1U, unity);
    u.masterVolume = 100.0; // +6.02 dB
    CORE_MIX_CHECK(core.enqueuePatchUpdate(u, false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 1> s0{0.5f}, outL{}, outR{};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {s0.data(), s0.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 1U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    const float expected = 0.5f * std::sqrt(2.0f) * static_cast<float>(std::pow(10.0, 6.02 / 20.0));
    CORE_MIX_CHECK(approx(outL[0], 0.0f) && approx(outR[0], expected, 1e-3f));
}

// 7. Missing / inactive slot buffers and wk_core_render silent path
void test07MissingAndInactiveBuffers() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(2U, unity), false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 4> outL{5.0f, 5.0f, 5.0f, 5.0f}, outR{5.0f, 5.0f, 5.0f, 5.0f};
    core.render(outL.data(), outR.data(), 4U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    for (size_t i = 0; i < 4; ++i) {
        CORE_MIX_CHECK(outL[i] == 0.0f && outR[i] == 0.0f);
    }
}

// 8. Non-finite input sanitization and intermediate overflow isolation
void test08NonFiniteAndOverflowIsolation() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    MixerRoutingMatrix routing;
    routing.slotDryGain[0] = 10.0f;
    routing.slotDryGain[1] = 1.0f;
    CORE_MIX_CHECK(core.setMixerRoutingMatrix(routing));
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));

    const double unity = volumeForUnityLinear();
    CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(2U, unity), false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    const float huge = std::numeric_limits<float>::max() * 0.5f;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::array<float, 2> s0{huge, nan}, s1{0.5f, 0.25f}, outL{}, outR{};
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {s0.data(), s0.data()};
    inputs[1] = {s1.data(), s1.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 2U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    CORE_MIX_CHECK(std::isfinite(outL[0]) && approx(outL[0], 0.5f));
    CORE_MIX_CHECK(std::isfinite(outL[1]) && approx(outL[1], 0.25f));
}

// 9. 768-sample ramps across multiple render blocks
void test09MultiBlockRamp768() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    const double unity = volumeForUnityLinear();
    auto u = makeActiveSlotPatch(1U, unity);
    u.slots[0].mix.volume = 0.0;
    CORE_MIX_CHECK(core.enqueuePatchUpdate(u, false));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 256> in{}, outL{}, outR{};
    in.fill(1.0f);
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {in.data(), in.data()};

    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 1U, 48000.0, 1000ULL, false, 0ULL);
    CORE_MIX_CHECK(outL[0] == 0.0f);

    u.slots[0].mix.volume = unity;
    CORE_MIX_CHECK(core.enqueuePatchUpdate(u, false));
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 256U, 48000.0, 1000ULL, false, 1ULL);
    CORE_MIX_CHECK(approx(outL[255], 1.0f / 3.0f, 0.01f));
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 256U, 48000.0, 1000ULL, false, 257ULL);
    CORE_MIX_CHECK(approx(outL[255], 2.0f / 3.0f, 0.01f));
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 256U, 48000.0, 1000ULL, false, 513ULL);
    CORE_MIX_CHECK(approx(outL[255], 1.0f, 1e-3f));
    core.leaveCallback();
    core.beginStop();
}

// 10. 512-frame chunking and larger supported frame counts (1200 frames)
void test10ChunkingOver512Frames() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 2048U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(1U, unity), false));

    const uint32_t total = 1200U;
    std::vector<float> in(total), outL(total, 0.0f), outR(total, 0.0f);
    for (uint32_t i = 0U; i < total; ++i) in[i] = static_cast<float>(i) * 0.0005f;
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {in.data(), in.data()};

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), total, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    for (uint32_t i = 0U; i < total; ++i) {
        CORE_MIX_CHECK(approx(outL[i], in[i]) && approx(outR[i], in[i]));
    }
}

// 11. Repeated prepare/stop lifecycle safety & quiescent-only config guards
void test11RepeatedPrepareStopLifecycle() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 1024U});
    for (int cycle = 0; cycle < 3; ++cycle) {
        CORE_MIX_CHECK(core.prepare(AudioFormatContract{48000.0, 2U, 1024U}));
        CORE_MIX_CHECK(core.setMixerRampSamples(0U));
        CORE_MIX_CHECK(core.setMixerPanMode(MixerPanMode::Stereo));
        const double unity = volumeForUnityLinear();
        CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(1U, unity), false));

        const uint64_t gen = core.beginSession();
        // Config helpers must reject while session is active
        CORE_MIX_CHECK(!core.setMixerRampSamples(128U));
        CORE_MIX_CHECK(core.enterCallback(gen));
        std::array<float, 8> in{0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f}, outL{}, outR{};
        std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
        inputs[0] = {in.data(), in.data()};
        core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 8U, 48000.0, 1000ULL, false, 0ULL);
        core.leaveCallback();
        core.beginStop();
        CORE_MIX_CHECK(approx(outL[0], 0.5f));
    }
}

// 12. Existing MIDI / patch ordering remains unchanged alongside mixer execution
void test12MidiAndPatchOrderingUnchanged() {
    AudioCore core(AudioFormatContract{48000.0, 2U, 1024U});
    CORE_MIX_CHECK(core.setMixerRampSamples(0U));
    const double unity = volumeForUnityLinear();
    CORE_MIX_CHECK(core.enqueuePatchUpdate(makeActiveSlotPatch(1U, unity), false));
    CORE_MIX_CHECK(core.enqueueMidi(MidiWireEvent{0xB0U, 1U, 96U, 0U}));
    CORE_MIX_CHECK(core.enqueueMidi(MidiWireEvent{0x90U, 60U, 100U, 1U}));

    const uint64_t gen = core.beginSession();
    CORE_MIX_CHECK(core.enterCallback(gen));
    std::array<float, 16> in{}, outL{}, outR{};
    in.fill(0.25f);
    std::array<StereoBufferView, WK_AUDIO_MAX_SLOTS> inputs{};
    inputs[0] = {in.data(), in.data()};
    core.renderWithSlotInputs(inputs, outL.data(), outR.data(), 16U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    core.beginStop();

    const auto m = core.snapshot();
    CORE_MIX_CHECK(m.appliedPatchEpoch == 1ULL);
    CORE_MIX_CHECK(m.currentModWheel == 96U);
    CORE_MIX_CHECK(m.activeNoteCount == 1U);
    CORE_MIX_CHECK(approx(outL[0], 0.25f));
}

} // namespace

int main() {
    test01OneActiveSlotThroughAudioCore();
    test02MultipleSlotsMix();
    test03ChannelVolumeAndGain();
    test04ChannelPanMuteAndSolo();
    test05BusRoutingVolumeGainPanSolo();
    test06MasterVolumeAndPan();
    test07MissingAndInactiveBuffers();
    test08NonFiniteAndOverflowIsolation();
    test09MultiBlockRamp768();
    test10ChunkingOver512Frames();
    test11RepeatedPrepareStopLifecycle();
    test12MidiAndPatchOrderingUnchanged();
    std::cout << "All 12 audio_core_mixer_integration_tests passed.\n";
    return 0;
}
