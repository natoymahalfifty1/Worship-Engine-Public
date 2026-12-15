#include "AudioCore.hpp"
#include "SlotSynthHandle.hpp"

#include <algorithm>
#include <array>
#include <chrono>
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

// Clean single-frequency sine wave: 100-sample loop @ 44100 Hz => 441.0 Hz at root key 60.
std::vector<std::uint8_t> buildSine441Sf2() {
    constexpr std::uint32_t kLoopLen = 100U;
    constexpr std::uint32_t kTotalSamples = 200U;

    std::vector<std::uint8_t> phdr;
    pushName(phdr, "Sine441"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "Sine441Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 3); put16(ibag, 1);
    std::vector<std::uint8_t> igen;
    put16(igen, 54); put16(igen, 1); // continuous loop
    put16(igen, 38); put16(igen, static_cast<std::uint16_t>(-1200)); // ~0.5s release
    put16(igen, 53); put16(igen, 0); // sampleID = 0

    std::vector<std::uint8_t> smpl;
    for (std::uint32_t i = 0; i < kTotalSamples; ++i) {
        const float phase = 6.28318530718f * static_cast<float>(i) / static_cast<float>(kLoopLen);
        const auto pcm = static_cast<std::int16_t>(std::lround(std::sin(phase) * 20000.0f));
        put16(smpl, static_cast<std::uint16_t>(pcm));
    }

    std::vector<std::uint8_t> shdr;
    pushName(shdr, "Sine441");
    put32(shdr, 0); put32(shdr, kTotalSamples - 1U); put32(shdr, 0); put32(shdr, kLoopLen); put32(shdr, 44100);
    shdr.push_back(60); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    pushName(shdr, "EOS");
    put32(shdr, kTotalSamples); put32(shdr, kTotalSamples); put32(shdr, kTotalSamples); put32(shdr, kTotalSamples); put32(shdr, 44100);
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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m31d_tmp_") + tag + ".sf2") {}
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

double estimateFrequencyHz(const std::vector<float>& samples, int sampleRate) {
    std::size_t crossings = 0U;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (samples[i - 1] <= 0.0f && samples[i] > 0.0f) {
            ++crossings;
        }
    }
    const double durationSec = static_cast<double>(samples.size()) / static_cast<double>(sampleRate);
    return durationSec > 0.0 ? static_cast<double>(crossings) / durationSec : 0.0;
}

WKAudioPatchUpdate makeEnabledSlotsPatch(uint32_t slotMask) {
    WKAudioPatchUpdate p{};
    p.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    p.updateFlags = WK_PATCH_FLAG_LEVELS | WK_PATCH_FLAG_MASTER | WK_PATCH_FLAG_SOLO;
    p.slotMask = slotMask;
    p.masterVolume = 100.0;
    for (uint32_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
        if ((slotMask & (1U << s)) != 0U) {
            p.slots[s].engineType = WK_ENGINE_SF2;
            p.slots[s].mix.enabled = 1U;
            p.slots[s].mix.volume = 100.0;
            p.slots[s].mix.gain = 50.0;
            p.slots[s].mix.pan = 0.0;
        }
    }
    return p;
}

// Workstream A: 44.1 / 48 / 96 kHz pitch, stability, finite output across block sizes.
bool testSampleRatesPitchAndStability() {
    TempFile file("sr");
    bool ok = check(file.write(buildSine441Sf2()), "write sine441 SF2");
    Sf2MemoryBudget budget(8U * 1024U * 1024U);
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("sr", file.path(), {1024U * 1024U, 1024U * 1024U}, budget).loaded(),
                     "load sine441 SF2");

    const std::array<int, 3> rates{44100, 48000, 96000};
    const std::array<uint32_t, 4> blocks{64U, 128U, 256U, 512U};

    for (int sr : rates) {
        for (uint32_t blk : blocks) {
            AudioCore core({static_cast<double>(sr), 2U, blk});
            const uint64_t gen = core.beginSession();
            ok = ok && check(core.enqueuePatchUpdate(makeEnabledSlotsPatch(1U), false), "enable slot 0");
            SlotSynthConfig cfg{};
            cfg.maxVoices = 16;
            cfg.sampleRate = sr;
            cfg.channelMask = 0x0001U;
            auto b = acquireSlotSynthBundle(pool, "sr", cfg, budget);
            ok = ok && check(core.publishSlotInstrument(0U, b), "publish slot 0");
            ok = ok && check(core.enqueueMidi({0x90U, 60U, 100U, 0U}), "enqueue note-on @0");

            const std::size_t totalFrames = static_cast<std::size_t>(sr / 10); // 100 ms
            std::vector<float> captureL;
            captureL.reserve(totalFrames + blk);
            std::vector<float> outL(blk, 0.0f);
            std::vector<float> outR(blk, 0.0f);
            while (captureL.size() < totalFrames) {
                if (core.enterCallback(gen)) {
                    core.render(outL.data(), outR.data(), blk, static_cast<double>(sr), 0U, false);
                    core.leaveCallback();
                }
                ok = ok && check(allFinite(outL.data(), blk) && allFinite(outR.data(), blk), "finite output");
                captureL.insert(captureL.end(), outL.begin(), outL.end());
            }
            const double freq = estimateFrequencyHz(captureL, sr);
            const double peak = peakAbs(captureL.data(), captureL.size());
            const double relErr = std::fabs(freq - 441.0) / 441.0;
            if (blk == 256U) {
                std::printf("  [SR=%d blk=%u] est_freq=%.2f Hz (err=%.2f%%) peak=%.4f\n",
                            sr, blk, freq, relErr * 100.0, peak);
            }
            ok = ok && check(peak > 0.05 && relErr < 0.05, "pitch matches 441 Hz within 5%");
            core.beginStop();
            ok = ok && check(core.shutdown(), "shutdown after SR test");
        }
    }
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U, "SR budget returns to 0");
    return ok;
}

// Workstream B & LOW-03: multi-slot, multi-event, boundary 0 / frames-1, same-offset, same-block on/off.
bool testMidiAndRenderEdgeCases() {
    TempFile file("edges");
    bool ok = check(file.write(buildSine441Sf2()), "write sine441 SF2");
    Sf2MemoryBudget budget(8U * 1024U * 1024U);
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("edge", file.path(), {1024U * 1024U, 1024U * 1024U}, budget).loaded(),
                     "load sine441 SF2");

    {
        AudioCore core({48000.0, 2U, 256U});
        const uint64_t gen = core.beginSession();
        ok = ok && check(core.enqueuePatchUpdate(makeEnabledSlotsPatch(0x0003U), false), "enable slots 0 & 1");

        SlotSynthConfig c0{}; c0.maxVoices = 16; c0.sampleRate = 48000; c0.channelMask = 0x0001U;
        SlotSynthConfig c1{}; c1.maxVoices = 16; c1.sampleRate = 48000; c1.channelMask = 0x0002U;
        auto b0 = acquireSlotSynthBundle(pool, "edge", c0, budget);
        auto b1 = acquireSlotSynthBundle(pool, "edge", c1, budget);
        ok = ok && check(core.publishSlotInstrument(0U, b0), "publish slot 0");
        ok = ok && check(core.publishSlotInstrument(1U, b1), "publish slot 1");

        // 1. Offset 0 on slot 0 (ch 0) + offset 127 (frames-1) on slot 1 (ch 1) inside 128-frame block.
        std::array<float, 128> outL{};
        std::array<float, 128> outR{};
        ok = ok && check(core.enqueueMidi({0x90U, 60U, 100U, 0U}), "note-on ch0 @0");
        ok = ok && check(core.enqueueMidi({0x91U, 64U, 100U, 127U}), "note-on ch1 @127");
        if (core.enterCallback(gen)) {
            core.render(outL.data(), outR.data(), 128U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(allFinite(outL.data(), 128U) && peakAbs(outL.data(), 128U) > 1e-4,
                         "simultaneous dual-slot render active from frame 0");

        // 2. Verify both slots actually have active voices independently.
        auto* s0 = inspectMutableSlotSynthBundle(const_cast<InstrumentBundle*>(core.activeSlotInstrumentForTest(0U)));
        auto* s1 = inspectMutableSlotSynthBundle(const_cast<InstrumentBundle*>(core.activeSlotInstrumentForTest(1U)));
        ok = ok && check(s0 && s1 && s0->synth().activeVoiceCount() == 1 && s1->synth().activeVoiceCount() == 1,
                         "both slots hold 1 independent active voice");

        // 3. Same-block multi-event + same-offset FIFO + Note-On/Note-Off/CC120 in one block.
        ok = ok && check(core.enqueueMidi({0xB0U, 120U, 0U, 16U}), "CC120 ch0 @16");
        ok = ok && check(core.enqueueMidi({0x90U, 67U, 100U, 32U}), "note-on ch0 @32");
        ok = ok && check(core.enqueueMidi({0x80U, 67U, 0U, 32U}), "note-off ch0 @32 (same offset)");
        ok = ok && check(core.enqueueMidi({0x90U, 72U, 100U, 64U}), "note-on ch0 @64");
        ok = ok && check(core.enqueueMidi({0xB0U, 120U, 0U, 96U}), "CC120 ch0 @96");
        if (core.enterCallback(gen)) {
            core.render(outL.data(), outR.data(), 128U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(allFinite(outL.data(), 128U) && allFinite(outR.data(), 128U),
                         "multi-event same-offset block finite");
        ok = ok && check(s0->synth().activeVoiceCount() == 0, "slot 0 silenced by CC120 @96");
        ok = ok && check(s1->synth().activeVoiceCount() == 1, "slot 1 untouched by slot 0 CC120");

        // 4. Zero-frame render safety.
        if (core.enterCallback(gen)) {
            core.render(nullptr, nullptr, 0U, 48000.0, 0U, false);
            core.leaveCallback();
        }

        // 5. Boundary offset frames-1 on silent slot 0.
        ok = ok && check(core.enqueueMidi({0xB1U, 120U, 0U, 0U}), "CC120 ch1 @0");
        ok = ok && check(core.enqueueMidi({0x90U, 60U, 127U, 127U}), "note-on ch0 @127");
        if (core.enterCallback(gen)) {
            core.render(outL.data(), outR.data(), 128U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(peakAbs(outL.data(), 127U) == 0.0, "frames [0..126] silent before offset 127");
        ok = ok && check(allFinite(outL.data(), 128U), "frame 127 finite");

        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown succeeds");
    }
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U, "edge budget returns to 0");
    return ok;
}

// Workstream E: repeatable desktop performance & memory baseline (NOT iPad hardware perf).
bool testDesktopPerfBaseline() {
    TempFile file("perf");
    bool ok = check(file.write(buildSine441Sf2()), "write sine441 SF2");
    Sf2MemoryBudget budget(16U * 1024U * 1024U);
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("perf", file.path(), {1024U * 1024U, 1024U * 1024U}, budget).loaded(),
                     "load sine441 SF2");

    const std::array<int, 3> slotCounts{1, 4, 16};
    constexpr uint32_t kBlk = 256U;
    constexpr int kSr = 48000;
    constexpr int kWarmup = 16;
    constexpr int kMeasured = 100;
    const double budgetUs = (static_cast<double>(kBlk) / static_cast<double>(kSr)) * 1e6;

    std::printf("  [PERF DESKTOP ONLY — MSVC Release @ %d Hz, blk=%u, budget=%.1f us]\n",
                kSr, kBlk, budgetUs);
    for (int sc : slotCounts) {
        AudioCore core({static_cast<double>(kSr), 2U, kBlk});
        const uint64_t gen = core.beginSession();
        const uint32_t mask = (sc == 16) ? 0xFFFFU : ((1U << sc) - 1U);
        ok = ok && check(core.enqueuePatchUpdate(makeEnabledSlotsPatch(mask), false), "enable perf slots");
        for (int s = 0; s < sc; ++s) {
            SlotSynthConfig cfg{};
            cfg.maxVoices = 16;
            cfg.sampleRate = kSr;
            cfg.channelMask = static_cast<uint16_t>(1U << s);
            auto b = acquireSlotSynthBundle(pool, "perf", cfg, budget);
            ok = ok && check(core.publishSlotInstrument(static_cast<uint8_t>(s), b), "publish perf slot");
            // Trigger 4 active voices per slot (16 slots => 64 active voices total).
            for (uint8_t n = 0; n < 4; ++n) {
                ok = ok && check(core.enqueueMidi({static_cast<uint8_t>(0x90U | s), static_cast<uint8_t>(60U + n * 4U), 90U, 0U}), "perf note-on");
            }
        }
        std::array<float, kBlk> outL{};
        std::array<float, kBlk> outR{};
        for (int i = 0; i < kWarmup; ++i) {
            if (core.enterCallback(gen)) {
                core.render(outL.data(), outR.data(), kBlk, static_cast<double>(kSr), 0U, false);
                core.leaveCallback();
            }
        }
        double sumUs = 0.0;
        double maxUs = 0.0;
        for (int i = 0; i < kMeasured; ++i) {
            const auto t0 = std::chrono::steady_clock::now();
            if (core.enterCallback(gen)) {
                core.render(outL.data(), outR.data(), kBlk, static_cast<double>(kSr), 0U, false);
                core.leaveCallback();
            }
            const auto t1 = std::chrono::steady_clock::now();
            const double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
            sumUs += us;
            maxUs = std::max(maxUs, us);
        }
        const double avgUs = sumUs / static_cast<double>(kMeasured);
        std::printf("    slots=%2d (voices=%2d): avg=%.1f us (%.2f%% budget), max=%.1f us, budget_used=%llu B\n",
                    sc, sc * 4, avgUs, (avgUs / budgetUs) * 100.0, maxUs,
                    static_cast<unsigned long long>(budget.snapshot().usedBytes));
        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown perf core");
    }
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U, "perf budget returns to 0");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testSampleRatesPitchAndStability() && ok;
    ok = testMidiAndRenderEdgeCases() && ok;
    ok = testDesktopPerfBaseline() && ok;
    if (!ok) {
        std::fprintf(stderr, "m3_1d_sample_rate_and_edge_tests: FAILED\n");
        return 1;
    }
    std::printf("All 3 m3_1d_sample_rate_and_edge_tests passed.\n");
    return 0;
}
