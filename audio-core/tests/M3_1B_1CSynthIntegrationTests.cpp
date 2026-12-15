#include "AudioCore.hpp"
#include "SlotSynthHandle.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace inpraise::audio::sf2;
using namespace inpraise::core;

namespace {

bool check(bool cond, const char* label) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", label);
    }
    return cond;
}

void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void pushId(std::vector<std::uint8_t>& out, const char* value) {
    out.insert(out.end(), value, value + 4);
}

void pushName(std::vector<std::uint8_t>& out, const char* value) {
    const auto len = std::min<std::size_t>(std::strlen(value), 19);
    out.insert(out.end(), value, value + len);
    out.resize(out.size() + 20 - len, 0);
}

std::vector<std::uint8_t> makeChunk(const char* id, const std::vector<std::uint8_t>& body) {
    std::vector<std::uint8_t> out;
    pushId(out, id);
    put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() & 1U) out.push_back(0);
    return out;
}

std::vector<std::uint8_t> makeList(const char* type,
                                   const std::vector<std::vector<std::uint8_t>>& children) {
    std::vector<std::uint8_t> body;
    pushId(body, type);
    for (const auto& c : children) body.insert(body.end(), c.begin(), c.end());
    return makeChunk("LIST", body);
}

std::vector<std::uint8_t> buildPlayableSf2() {
    std::vector<std::uint8_t> phdr;
    pushName(phdr, "Synth Sine"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "Synth Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 3); put16(ibag, 1);
    std::vector<std::uint8_t> igen;
    put16(igen, 54); put16(igen, 1); // continuous loop
    put16(igen, 38); put16(igen, static_cast<std::uint16_t>(-1200)); // ~0.5s release
    put16(igen, 53); put16(igen, 0); // sampleID = 0

    constexpr std::uint32_t kSamples = 128U;
    std::vector<std::uint8_t> smpl;
    for (std::uint32_t i = 0; i < kSamples; ++i) {
        const float phase = 6.2831853f * static_cast<float>(i) / 64.0f;
        const auto pcm = static_cast<std::int16_t>(std::lround(std::sin(phase) * 20000.0f));
        put16(smpl, static_cast<std::uint16_t>(pcm));
    }

    std::vector<std::uint8_t> shdr;
    pushName(shdr, "Sine128");
    put32(shdr, 0); put32(shdr, kSamples - 1U); put32(shdr, 0); put32(shdr, 64U); put32(shdr, 44100);
    shdr.push_back(60); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    pushName(shdr, "EOS");
    put32(shdr, kSamples); put32(shdr, kSamples); put32(shdr, kSamples); put32(shdr, kSamples); put32(shdr, 44100);
    shdr.push_back(0); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);

    const auto sdta = makeList("sdta", {makeChunk("smpl", smpl)});
    const auto pdta = makeList("pdta", {
        makeChunk("phdr", phdr), makeChunk("pbag", pbag), makeChunk("pmod", std::vector<std::uint8_t>(10)),
        makeChunk("pgen", pgen), makeChunk("inst", inst), makeChunk("ibag", ibag),
        makeChunk("imod", std::vector<std::uint8_t>(10)), makeChunk("igen", igen), makeChunk("shdr", shdr)
    });
    std::vector<std::uint8_t> riffBody;
    pushId(riffBody, "sfbk");
    riffBody.insert(riffBody.end(), sdta.begin(), sdta.end());
    riffBody.insert(riffBody.end(), pdta.begin(), pdta.end());
    std::vector<std::uint8_t> out;
    pushId(out, "RIFF");
    put32(out, static_cast<std::uint32_t>(riffBody.size()));
    out.insert(out.end(), riffBody.begin(), riffBody.end());
    return out;
}

class TempFile {
public:
    explicit TempFile(const char* tag) : path_(std::string("sf2_m31bc_tmp_") + tag + ".sf2") {}
    ~TempFile() { std::remove(path_.c_str()); }

    bool write(const std::vector<std::uint8_t>& bytes) const {
        std::FILE* f = std::fopen(path_.c_str(), "wb");
        if (!f) return false;
        const bool ok = bytes.empty() || std::fwrite(bytes.data(), 1U, bytes.size(), f) == bytes.size();
        std::fclose(f);
        return ok;
    }
    const std::string& path() const noexcept { return path_; }

private:
    std::string path_;
};

double peakAbs(const float* data, std::size_t count) {
    double p = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        p = std::max(p, static_cast<double>(std::fabs(data[i])));
    }
    return p;
}

bool allFinite(const float* data, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::isfinite(data[i])) return false;
    }
    return true;
}

struct DestroyCounter {
    std::atomic<int> count{0};
    static void onDestroy(void* ctx) noexcept {
        static_cast<DestroyCounter*>(ctx)->count.fetch_add(1, std::memory_order_relaxed);
    }
};

bool testVoiceEngineSustainTransposeVelocityZeroAndPanic() {
    TempFile file("engine");
    bool ok = check(file.write(buildPlayableSf2()), "write playable SF2");
    Sf2MemoryBudget budget(2U * 1024U * 1024U);
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("sine", file.path(), {1024U * 1024U, 1024U * 1024U}, budget).loaded(),
                     "load playable SF2");

    std::printf("  sizeof(tsf)=%zu bytes, sizeof(tsf_voice)=%zu bytes, 16x16 voices=%zu bytes\n",
                LoadedSoundFont::tsfStructBytes(),
                LoadedSoundFont::tsfVoiceStructBytes(),
                static_cast<std::size_t>(16U * 16U) * LoadedSoundFont::tsfVoiceStructBytes());

    SlotSynthConfig cfg{};
    cfg.maxVoices = 16;
    cfg.sampleRate = 48000;
    cfg.channelMask = 0x0001U; // channel 0 only
    cfg.transposeSemitones = 12;

    auto bundle = acquireSlotSynthBundle(pool, "sine", cfg, budget);
    ok = ok && check(bundle != nullptr, "acquire SlotSynthBundle");
    auto* payload = inspectMutableSlotSynthBundle(bundle.get());
    ok = ok && check(payload != nullptr && payload->synth().valid(), "inspect valid synth");
    if (!payload) return false;

    SlotSynthHandle& synth = payload->mutableSynth();

    // Non-matching channel ignored.
    synth.handleMidiEvent(0x91U, 60U, 100U);
    ok = ok && check(synth.activeVoiceCount() == 0, "channel 1 ignored by channel-0 slot");

    // Note-On + render -> non-silent finite stereo unweaved audio.
    synth.handleMidiEvent(0x90U, 60U, 100U);
    ok = ok && check(synth.activeVoiceCount() == 1, "note-on activated 1 voice");
    std::array<float, 256> planar{};
    synth.renderUnweaved(planar.data(), 128U);
    ok = ok && check(allFinite(planar.data(), planar.size()) && peakAbs(planar.data(), planar.size()) > 1e-4,
                     "rendered stereo audio finite and non-silent");

    // Sustain pedal down defers Note-Off (including velocity-0 Note-On).
    synth.handleMidiEvent(0xB0U, 64U, 127U);
    ok = ok && check(synth.sustainDown(), "sustain pedal engaged");
    synth.handleMidiEvent(0x90U, 60U, 0U); // velocity-0 = Note-Off
    ok = ok && check(synth.activeVoiceCount() == 1, "sustain keeps voice alive on vel-0 note-off");
    synth.handleMidiEvent(0xB0U, 64U, 0U);
    ok = ok && check(!synth.sustainDown(), "sustain pedal released");

    // All Sound Off (CC120) kills immediately.
    synth.handleMidiEvent(0x90U, 64U, 100U);
    synth.handleMidiEvent(0xB0U, 120U, 0U);
    ok = ok && check(synth.activeVoiceCount() == 0, "CC120 kills all voices immediately");

    // All Notes Off (CC123) clears sustain and enters release.
    synth.handleMidiEvent(0xB0U, 64U, 127U);
    synth.handleMidiEvent(0x90U, 67U, 100U);
    synth.handleMidiEvent(0xB0U, 123U, 0U);
    ok = ok && check(!synth.sustainDown(), "CC123 clears sustain flag");

    bundle.reset();
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "shared budget returns to 0 after bundle drop + eviction");
    return ok;
}

bool testMaxPolyphonyAndIndependentSlots() {
    TempFile file("poly");
    bool ok = check(file.write(buildPlayableSf2()), "write playable SF2");
    Sf2MemoryBudget budget(2U * 1024U * 1024U);
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("p", file.path(), {1024U * 1024U, 1024U * 1024U}, budget).loaded(),
                     "load playable SF2");

    SlotSynthConfig c0{};
    c0.maxVoices = 8;
    c0.channelMask = 0x0001U;
    SlotSynthConfig c1{};
    c1.maxVoices = 8;
    c1.channelMask = 0x0002U;

    auto b0 = acquireSlotSynthBundle(pool, "p", c0, budget);
    auto b1 = acquireSlotSynthBundle(pool, "p", c1, budget);
    ok = ok && check(b0 != nullptr && b1 != nullptr, "acquire two independent slot synths");
    auto* s0 = inspectMutableSlotSynthBundle(b0.get());
    auto* s1 = inspectMutableSlotSynthBundle(b1.get());
    if (!s0 || !s1) return false;

    for (uint8_t note = 48U; note < 60U; ++note) {
        s0->mutableSynth().handleMidiEvent(0x90U, note, 100U);
    }
    ok = ok && check(s0->synth().activeVoiceCount() == 8, "slot 0 capped at maxVoices=8");
    ok = ok && check(s1->synth().activeVoiceCount() == 0, "slot 1 completely isolated");

    b0.reset();
    b1.reset();
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "shared budget returns to 0");
    return ok;
}

bool testAudioCoreTimedMidiSynthesisAndLifecycle() {
    TempFile file("core");
    bool ok = check(file.write(buildPlayableSf2()), "write playable SF2");
    Sf2MemoryBudget budget(4U * 1024U * 1024U);
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("core-sine", file.path(), {1024U * 1024U, 1024U * 1024U}, budget).loaded(),
                     "load playable SF2");

    DestroyCounter counter;
    {
        AudioCore core({48000.0, 2U, 256U});
        const uint64_t gen = core.beginSession();

        // Enable slot 0 in mixer patch state.
        WKAudioPatchUpdate patch{};
        patch.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
        patch.updateFlags = WK_PATCH_FLAG_LEVELS | WK_PATCH_FLAG_MASTER | WK_PATCH_FLAG_SOLO;
        patch.slotMask = 1U;
        patch.masterVolume = 100.0;
        patch.slots[0].engineType = WK_ENGINE_SF2;
        patch.slots[0].mix.enabled = 1U;
        patch.slots[0].mix.volume = 100.0;
        patch.slots[0].mix.gain = 50.0;
        patch.slots[0].mix.pan = 0.0;
        ok = ok && check(core.enqueuePatchUpdate(patch, false), "enqueue slot 0 mix enabled");

        SlotSynthConfig cfg{};
        cfg.maxVoices = 16;
        cfg.sampleRate = 48000;
        cfg.channelMask = 0x0001U;
        auto b0 = acquireSlotSynthBundle(pool, "core-sine", cfg, budget, &DestroyCounter::onDestroy, &counter);
        auto b1 = acquireSlotSynthBundle(pool, "core-sine", cfg, budget, &DestroyCounter::onDestroy, &counter);
        ok = ok && check(core.publishSlotInstrument(0U, b0), "publish synth bundle to slot 0");

        // Zero-frame render must be safe no-op.
        if (core.enterCallback(gen)) {
            core.render(nullptr, nullptr, 0U, 48000.0, 0U, false);
            core.leaveCallback();
        }

        // Timed MIDI Note-On at sampleOffset = 32 inside 128-frame block.
        ok = ok && check(core.enqueueMidi({0x90U, 60U, 100U, 32U}), "enqueue timed note-on at offset 32");
        std::array<float, 128> outL{};
        std::array<float, 128> outR{};
        if (core.enterCallback(gen)) {
            core.render(outL.data(), outR.data(), 128U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(peakAbs(outL.data(), 32U) == 0.0 && peakAbs(outR.data(), 32U) == 0.0,
                         "frames [0..31] strictly silent before sampleOffset 32");
        ok = ok && check(allFinite(outL.data(), 128U) && allFinite(outR.data(), 128U),
                         "rendered output finite");
        ok = ok && check(peakAbs(outL.data() + 32U, 96U) > 1e-4 && peakAbs(outR.data() + 32U, 96U) > 1e-4,
                         "frames [32..127] non-silent after timed note-on");

        // Max-frame render (256 frames).
        std::array<float, 256> maxL{};
        std::array<float, 256> maxR{};
        if (core.enterCallback(gen)) {
            core.render(maxL.data(), maxR.data(), 256U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(allFinite(maxL.data(), 256U) && peakAbs(maxL.data(), 256U) > 1e-4,
                         "max-frame render finite and non-silent");

        // Replace slot 0 -> old bundle retired off-RT, never destroyed on render thread.
        ok = ok && check(core.publishSlotInstrument(0U, b1), "replace slot 0 synth");
        if (core.enterCallback(gen)) {
            core.render(maxL.data(), maxR.data(), 256U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(counter.count.load() == 0, "replaced synth NOT destroyed on RT");
        ok = ok && check(core.collectRetiredInstrument() && counter.count.load() == 1,
                         "replaced synth destroyed off-RT");

        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown succeeds after quiescence");
    }
    ok = ok && check(counter.count.load() == 2, "both synths destroyed exactly once");
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "shared budget returns to 0 after shutdown and eviction");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testVoiceEngineSustainTransposeVelocityZeroAndPanic() && ok;
    ok = testMaxPolyphonyAndIndependentSlots() && ok;
    ok = testAudioCoreTimedMidiSynthesisAndLifecycle() && ok;
    if (!ok) {
        std::fprintf(stderr, "m3_1b_1c_synth_integration_tests: FAILED\n");
        return 1;
    }
    std::printf("All 3 m3_1b_1c_synth_integration_tests passed.\n");
    return 0;
}
