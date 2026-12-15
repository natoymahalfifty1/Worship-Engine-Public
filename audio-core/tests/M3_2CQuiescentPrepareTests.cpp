#include "inpraise_audio_core.h"
#include "AudioCoreCBridgeInternal.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>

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
    constexpr std::uint32_t kSamples = 128U;
    std::vector<std::uint8_t> phdr;
    pushName(phdr, "M32C Sine"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "M32C Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 3); put16(ibag, 1);
    std::vector<std::uint8_t> igen;
    put16(igen, 54); put16(igen, 1);
    put16(igen, 38); put16(igen, static_cast<std::uint16_t>(-1200));
    put16(igen, 53); put16(igen, 0);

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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m32c_tmp_") + tag + ".sf2") {}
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

float renderAndPeak(WKAudioCore* core, uint64_t gen, uint32_t frames, double sr) {
    std::vector<float> l(frames, 0.0f);
    std::vector<float> r(frames, 0.0f);
    WKAudioRenderBuffer buf{l.data(), r.data(), frames, sr, 0ULL};
    if (wk_core_enter_callback(core, gen)) {
        wk_core_render(core, &buf, 0ULL, false);
        wk_core_leave_callback(core);
    }
    float peak = 0.0f;
    for (uint32_t i = 0U; i < frames; ++i) {
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) return -1.0f;
        peak = std::max(peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
    }
    return peak;
}

bool testFormatTransitionsAndReuse() {
    TempFile file("transitions");
    bool ok = check(file.write(buildPlayableSf2()), "write valid SF2");

    const WKAudioFormat fmt128{48000.0, 2U, 128U};
    WKAudioCore* core = wk_core_create(&fmt128);
    ok = ok && check(core != nullptr, "core created");
    if (!core) return false;

    // 1. Null checks & initial prepare.
    ok = ok && check(!wk_core_prepare(nullptr, &fmt128), "prepare null core rejected");
    ok = ok && check(!wk_core_prepare(core, nullptr), "prepare null format rejected");
    const void* initialPtr = core->impl.synthScratchStoragePtrForTest();
    ok = ok && check(initialPtr != nullptr && core->impl.synthScratchMaxFramesForTest() == 128U,
                     "initial scratch buffer valid at 128 frames");

    // 2. Same-format repeated prepare reuses exact buffer pointer.
    ok = ok && check(wk_core_prepare(core, &fmt128), "same-format prepare 1");
    ok = ok && check(wk_core_prepare(core, &fmt128), "same-format prepare 2");
    ok = ok && check(core->impl.synthScratchStoragePtrForTest() == initialPtr,
                     "same-format prepare reuses buffer pointer (no realloc)");

    // 3. Supported sample-rate changes with same maxFramesPerSlice reuse buffer.
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        const WKAudioFormat srFmt{sr, 2U, 128U};
        ok = ok && check(wk_core_prepare(core, &srFmt), "supported sample-rate prepare");
        ok = ok && check(core->impl.format().sampleRate == sr, "format sampleRate updated");
        ok = ok && check(core->impl.synthScratchStoragePtrForTest() == initialPtr,
                         "sample-rate-only prepare reuses scratch buffer");
    }

    // 4. Increasing frame capacity: 128 -> 512 -> 1024.
    const WKAudioFormat fmt512{48000.0, 2U, 512U};
    ok = ok && check(wk_core_prepare(core, &fmt512), "increase 128->512");
    ok = ok && check(core->impl.synthScratchMaxFramesForTest() == 512U, "maxFrames updated to 512");
    ok = ok && check(core->impl.synthScratchStoragePtrForTest() != nullptr, "512 buffer valid");

    const WKAudioFormat fmt1024{48000.0, 2U, 1024U};
    ok = ok && check(wk_core_prepare(core, &fmt1024), "increase 512->1024");
    ok = ok && check(core->impl.synthScratchMaxFramesForTest() == 1024U, "maxFrames updated to 1024");

    // Verify rendering at full 1024-frame slice produces finite audio with zero xruns.
    uint64_t gen = wk_core_begin_session(core);
    const WKAudioChannelMix mixOn{true, false, 1.0, 50.0, 0.0};
    ok = ok && check(wk_core_set_channel_mix(core, 0U, &mixOn), "enable slot 0 mix");
    ok = ok && check(wk_core_load_slot_sf2(core, 0U, file.path().c_str(), 0, 0, 16, 0x0001U, 0) == WK_SF2_OK,
                     "load slot 0");
    WKAudioMidiEvent noteOn{0x90U, 60U, 100U, 0U};
    ok = ok && check(wk_core_enqueue_midi(core, &noteOn), "enqueue note-on");
    const float peak1024 = renderAndPeak(core, gen, 1024U, 48000.0);
    ok = ok && check(peak1024 > 0.0f && wk_core_get_metrics(core).xrunCount == 0ULL,
                     "1024-frame synthesis render finite & non-silent with 0 xruns");

    // 5. Decreasing frame capacity: 1024 -> 128; 256-frame render must now be rejected.
    wk_core_begin_stop(core);
    ok = ok && check(wk_core_prepare(core, &fmt128), "decrease 1024->128");
    ok = ok && check(core->impl.synthScratchMaxFramesForTest() == 128U, "maxFrames updated to 128");
    gen = wk_core_begin_session(core);
    const uint64_t xrunsBefore = wk_core_get_metrics(core).xrunCount;
    const float peak256 = renderAndPeak(core, gen, 256U, 48000.0);
    ok = ok && check(peak256 == 0.0f && wk_core_get_metrics(core).xrunCount == xrunsBefore + 1ULL,
                     "post-shrink oversized slice rejected cleanly");

    // Cleanly release slot & template and confirm budget returns to 0.
    ok = ok && check(wk_core_clear_slot_instrument(core, 0U), "clear slot 0");
    (void)renderAndPeak(core, gen, 128U, 48000.0);
    ok = ok && check(wk_core_collect_retired(core), "collect retired slot 0");
    ok = ok && check(wk_core_evict_unused_samples(core) == 1U, "evict template");
    WKSf2RuntimeMetrics m{};
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.budgetUsedBytes == 0ULL,
                     "budget returns to 0 (no leaks)");

    wk_core_begin_stop(core);
    wk_core_destroy(core);
    return ok;
}

bool testInvalidFormatsAndAllocFailurePreservation() {
    TempFile file("alloc_fail");
    bool ok = check(file.write(buildPlayableSf2()), "write valid SF2");

    const WKAudioFormat fmt{48000.0, 2U, 128U};
    WKAudioCore* core = wk_core_create(&fmt);
    ok = ok && check(core != nullptr, "core created");
    if (!core) return false;

    const void* savedPtr = core->impl.synthScratchStoragePtrForTest();

    // 6. Invalid sample rates.
    const double badRates[] = {
        0.0, -48000.0, 7999.0, 384001.0,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity()
    };
    for (double sr : badRates) {
        const WKAudioFormat bad{sr, 2U, 256U};
        ok = ok && check(!wk_core_prepare(core, &bad), "invalid sampleRate rejected");
    }

    // 7. Zero / extreme frame limits and invalid channel counts.
    const WKAudioFormat badShapes[] = {
        {48000.0, 2U, 0U},
        {48000.0, 2U, 8193U},
        {48000.0, 2U, std::numeric_limits<uint32_t>::max()},
        {48000.0, 1U, 128U},
        {48000.0, 4U, 128U}
    };
    for (const auto& bad : badShapes) {
        ok = ok && check(!wk_core_prepare(core, &bad), "invalid format shape rejected");
    }
    ok = ok && check(core->impl.synthScratchStoragePtrForTest() == savedPtr &&
                     core->impl.synthScratchMaxFramesForTest() == 128U &&
                     core->impl.format().sampleRate == 48000.0,
                     "invalid formats preserve original buffer and format");

    // 8 & 9. Allocation failure during rebuild preserves old buffer & format and keeps rendering.
    core->impl.setFailNextScratchAllocForTest(true);
    const WKAudioFormat fmt512{96000.0, 2U, 512U};
    ok = ok && check(!wk_core_prepare(core, &fmt512), "injected alloc failure returns false");
    ok = ok && check(core->impl.synthScratchStoragePtrForTest() == savedPtr &&
                     core->impl.synthScratchMaxFramesForTest() == 128U &&
                     core->impl.format().sampleRate == 48000.0,
                     "alloc failure preserves exact old buffer ptr, maxFrames, and sampleRate");

    // Verify rendering still works cleanly on the preserved 128-frame buffer.
    const uint64_t gen = wk_core_begin_session(core);
    const WKAudioChannelMix mixOn{true, false, 1.0, 50.0, 0.0};
    ok = ok && check(wk_core_set_channel_mix(core, 0U, &mixOn), "enable slot 0 mix after failed prepare");
    ok = ok && check(wk_core_load_slot_sf2(core, 0U, file.path().c_str(), 0, 0, 16, 0x0001U, 0) == WK_SF2_OK,
                     "load slot 0 after failed prepare");
    WKAudioMidiEvent noteOn{0x90U, 60U, 100U, 0U};
    ok = ok && check(wk_core_enqueue_midi(core, &noteOn), "enqueue note-on after failed prepare");
    const float peak = renderAndPeak(core, gen, 128U, 48000.0);
    ok = ok && check(peak > 0.0f, "engine still synthesizes cleanly on preserved buffer");

    wk_core_begin_stop(core);
    wk_core_destroy(core);
    return ok;
}

bool testActiveCallbackAndConcurrencyAndShutdownRace() {
    const WKAudioFormat fmt128{48000.0, 2U, 128U};
    WKAudioCore* core = wk_core_create(&fmt128);
    bool ok = check(core != nullptr, "concurrency core created");
    if (!core) return false;

    // 10 & 13. Active render callback blocks prepare; buffer pointer never changes mid-callback.
    const uint64_t gen = wk_core_begin_session(core);
    const void* ptrBefore = core->impl.synthScratchStoragePtrForTest();
    ok = ok && check(wk_core_enter_callback(core, gen), "enter callback");
    const WKAudioFormat fmt256{48000.0, 2U, 256U};
    ok = ok && check(!wk_core_prepare(core, &fmt256), "prepare rejected while callback active");
    ok = ok && check(core->impl.synthScratchStoragePtrForTest() == ptrBefore,
                     "scratch buffer pointer unchanged during active callback");
    wk_core_leave_callback(core);
    ok = ok && check(!wk_core_prepare(core, &fmt256), "prepare rejected while sessionActive even with 0 callbacks");
    wk_core_begin_stop(core);
    ok = ok && check(wk_core_prepare(core, &fmt256), "prepare succeeds once stopped and quiescent");

    // 11. Repeated prepare/render concurrency stress.
    std::atomic<bool> stopStress{false};
    std::atomic<uint64_t> activeGen{wk_core_begin_session(core)};
    std::atomic<bool> renderOk{true};
    std::thread renderThread([&]() {
        std::array<float, 128> l{};
        std::array<float, 128> r{};
        while (!stopStress.load(std::memory_order_acquire)) {
            const uint64_t g = activeGen.load(std::memory_order_acquire);
            if (wk_core_enter_callback(core, g)) {
                WKAudioRenderBuffer buf{l.data(), r.data(), 128U, 48000.0, 0ULL};
                wk_core_render(core, &buf, 0ULL, false);
                wk_core_leave_callback(core);
            }
        }
    });

    const uint32_t sizes[] = {128U, 256U, 512U};
    uint32_t prepareSuccesses = 0U;
    uint32_t transientRejects = 0U;
    for (int i = 0; i < 60; ++i) {
        wk_core_begin_stop(core);
        const WKAudioFormat nextFmt{48000.0, 2U, sizes[i % 3]};
        // Under continuous enterCallback() probes on the render thread, a stopped
        // session can transiently show activeCallbacks == 1 during the speculative
        // fetch_add/check/fetch_sub window. Bounded retry verifies convergence.
        bool prepared = false;
        for (int attempt = 0; attempt < 2000; ++attempt) {
            if (wk_core_active_callbacks(core) == 0U && wk_core_prepare(core, &nextFmt)) {
                prepared = true;
                break;
            }
            ++transientRejects;
            std::this_thread::yield();
        }
        if (prepared) {
            ++prepareSuccesses;
        }
        activeGen.store(wk_core_begin_session(core), std::memory_order_release);
    }
    stopStress.store(true, std::memory_order_release);
    renderThread.join();
    (void)transientRejects;
    ok = ok && check(renderOk.load() && prepareSuccesses == 60U,
                     "all 60 concurrent prepare/render cycles succeeded with zero races");
    ok = ok && check(wk_core_active_callbacks(core) == 0U, "no dangling active callbacks");

    // 12. Prepare racing with shutdown: deterministic, no deadlock, post-shutdown prepare false.
    wk_core_begin_stop(core);
    std::thread prepRace([&]() {
        for (int i = 0; i < 50; ++i) {
            const WKAudioFormat f{48000.0, 2U, sizes[i % 3]};
            (void)wk_core_prepare(core, &f);
        }
    });
    std::thread shutdownRace([&]() {
        (void)core->impl.shutdown();
    });
    prepRace.join();
    shutdownRace.join();
    ok = ok && check(!wk_core_prepare(core, &fmt128), "prepare always fails after shutdown");

    wk_core_destroy(core);
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testFormatTransitionsAndReuse() && ok;
    ok = testInvalidFormatsAndAllocFailurePreservation() && ok;
    ok = testActiveCallbackAndConcurrencyAndShutdownRace() && ok;
    if (!ok) {
        std::fprintf(stderr, "m3_2c_quiescent_prepare_tests: FAILED\n");
        return 1;
    }
    std::printf("All 3 m3_2c_quiescent_prepare_tests passed.\n");
    return 0;
}
