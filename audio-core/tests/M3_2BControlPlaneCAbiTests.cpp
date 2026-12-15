#include "inpraise_audio_core.h"
#include "AudioCoreCBridgeInternal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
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
    pushName(phdr, "CABI Sine"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "CABI Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m32b_tmp_") + tag + ".sf2") {}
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

void renderBlock(WKAudioCore* core, uint64_t gen, uint32_t frames, double sr) {
    std::vector<float> l(frames, 0.0f);
    std::vector<float> r(frames, 0.0f);
    WKAudioRenderBuffer buf{l.data(), r.data(), frames, sr, 0ULL};
    if (wk_core_enter_callback(core, gen)) {
        wk_core_render(core, &buf, 0ULL, false);
        wk_core_leave_callback(core);
    }
}

bool testNullFormatExtremeFramesAndInvalidArgs() {
    // LOW-01: null format defaults cleanly; zero budget rejected.
    WKAudioCore* nullFmtCore = wk_core_create_with_budget(nullptr, WK_SF2_BUDGET_DEFAULT_BYTES);
    bool ok = check(nullFmtCore != nullptr, "null format accepted with valid default budget");
    if (nullFmtCore) wk_core_destroy(nullFmtCore);

    ok = ok && check(wk_core_create_with_budget(nullptr, 0ULL) == nullptr, "zero budget rejected");

    // Extreme maxFramesPerSlice falls back cleanly to safe default format.
    const WKAudioFormat extremeFmt{48000.0, 2U, 1000000U};
    WKAudioCore* extCore = wk_core_create(&extremeFmt);
    ok = ok && check(extCore != nullptr, "extreme frame format handled safely");
    if (extCore) {
        ok = ok && check(wk_core_load_slot_sf2(nullptr, 0U, "x.sf2", 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_ARG,
                         "null core rejected");
        ok = ok && check(wk_core_load_slot_sf2(extCore, 0U, nullptr, 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_ARG,
                         "null path rejected");
        ok = ok && check(wk_core_load_slot_sf2(extCore, 0U, "", 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_ARG,
                         "empty path rejected");
        ok = ok && check(wk_core_load_slot_sf2(extCore, WK_AUDIO_MAX_SLOTS, "x.sf2", 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_SLOT,
                         "invalid slot rejected");
        ok = ok && check(wk_core_load_slot_sf2(extCore, 0U, "x.sf2", 0, 0, 0, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_ARG,
                         "maxVoices=0 rejected");
        ok = ok && check(wk_core_load_slot_sf2(extCore, 0U, "x.sf2", 0, 0, 65, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_ARG,
                         "maxVoices=65 rejected");
        ok = ok && check(!wk_core_clear_slot_instrument(nullptr, 0U), "clear null core false");
        ok = ok && check(!wk_core_clear_slot_instrument(extCore, WK_AUDIO_MAX_SLOTS), "clear invalid slot false");
        ok = ok && check(!wk_core_collect_retired(nullptr), "collect null core false");
        ok = ok && check(wk_core_evict_unused_samples(nullptr) == 0U, "evict null core 0");
        WKSf2RuntimeMetrics m{};
        ok = ok && check(!wk_core_get_sf2_metrics(nullptr, &m), "metrics null core false");
        ok = ok && check(!wk_core_get_sf2_metrics(extCore, nullptr), "metrics null out false");
        wk_core_destroy(extCore);
    }
    return ok;
}

bool testBudgetExhaustionAndInvalidFiles() {
    TempFile valid("valid");
    TempFile bad("bad");
    bool ok = check(valid.write(buildPlayableSf2()), "write valid SF2");
    ok = ok && check(bad.write({1, 2, 3, 4}), "write invalid SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* tiny = wk_core_create_with_budget(&fmt, 64ULL);
    ok = ok && check(tiny != nullptr, "tiny budget core created");
    if (!tiny) return false;

    ok = ok && check(wk_core_load_slot_sf2(tiny, 0U, valid.path().c_str(), 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_BUDGET_LIMIT,
                     "oversized SF2 returns BUDGET_LIMIT");
    WKSf2RuntimeMetrics m{};
    ok = ok && check(wk_core_get_sf2_metrics(tiny, &m) && m.budgetUsedBytes == 0ULL && m.samplePoolEntryCount == 0U,
                     "budget rollback to 0 on exhaustion");
    wk_core_destroy(tiny);

    WKAudioCore* normal = wk_core_create(&fmt);
    ok = ok && check(normal != nullptr, "normal core created");
    if (!normal) return false;

    ok = ok && check(wk_core_load_slot_sf2(normal, 0U, "does_not_exist_m32b.sf2", 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_FILE_NOT_FOUND,
                     "missing file returns FILE_NOT_FOUND");
    ok = ok && check(wk_core_load_slot_sf2(normal, 0U, bad.path().c_str(), 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_SF2,
                     "corrupt file returns INVALID_SF2");
    ok = ok && check(wk_core_load_slot_sf2(normal, 0U, valid.path().c_str(), 99, 99, 16, 0xFFFFU, 0) == WK_SF2_ERR_PRESET_NOT_FOUND,
                     "missing preset returns PRESET_NOT_FOUND");
    // Preset-not-found leaves template cached (refcount=1), evictUnused reclaims it to 0.
    ok = ok && check(wk_core_evict_unused_samples(normal) == 1U, "evict unreferenced cached template");
    ok = ok && check(wk_core_get_sf2_metrics(normal, &m) && m.budgetUsedBytes == 0ULL && m.samplePoolEntryCount == 0U,
                     "budget returns to 0 after eviction");
    wk_core_destroy(normal);
    return ok;
}

bool testFullSlotLifecycleMetricsEvictionAndShutdown() {
    TempFile file("lifecycle");
    bool ok = check(file.write(buildPlayableSf2()), "write valid SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create(&fmt);
    ok = ok && check(core != nullptr, "core created");
    if (!core) return false;

    const uint64_t gen = wk_core_begin_session(core);
    // Load slot 0 and slot 1 sharing the same SF2 template.
    ok = ok && check(wk_core_load_slot_sf2(core, 0U, file.path().c_str(), 0, 0, 16, 0x0001U, 0) == WK_SF2_OK,
                     "load slot 0");
    ok = ok && check(wk_core_load_slot_sf2(core, 1U, file.path().c_str(), 0, 0, 16, 0x0002U, 0) == WK_SF2_OK,
                     "load slot 1 (deduplicated template)");
    renderBlock(core, gen, 128U, 48000.0);

    WKSf2RuntimeMetrics m{};
    ok = ok && check(wk_core_get_sf2_metrics(core, &m), "get metrics");
    ok = ok && check(m.samplePoolEntryCount == 1U && m.budgetUsedBytes > 0ULL,
                     "1 deduplicated pool entry with positive budget usage");

    // Eviction while slots hold refs MUST preserve template.
    ok = ok && check(wk_core_evict_unused_samples(core) == 0U, "evict preserves active referenced entry");

    // Trigger 1 note on slot 0 and 1 on slot 1 -> activeVoiceCount == 2.
    WKAudioMidiEvent ev0{0x90U, 60U, 100U, 0U};
    WKAudioMidiEvent ev1{0x91U, 64U, 100U, 0U};
    ok = ok && check(wk_core_enqueue_midi(core, &ev0) && wk_core_enqueue_midi(core, &ev1), "enqueue 2 notes");
    renderBlock(core, gen, 128U, 48000.0);
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 2U,
                     "activeVoiceCount metric == 2");

    // Replace slot 0 -> old clone retired; clear slot 1 and clear empty slot 2.
    ok = ok && check(wk_core_load_slot_sf2(core, 0U, file.path().c_str(), 0, 0, 16, 0x0001U, 0) == WK_SF2_OK,
                     "replace slot 0");
    ok = ok && check(wk_core_clear_slot_instrument(core, 1U), "clear occupied slot 1");
    ok = ok && check(wk_core_clear_slot_instrument(core, 2U), "clear already-empty slot 2 succeeds");
    renderBlock(core, gen, 128U, 48000.0);

    // Collect both retired bundles off-RT.
    ok = ok && check(wk_core_collect_retired(core), "collect retired 1");
    ok = ok && check(wk_core_collect_retired(core), "collect retired 2");
    ok = ok && check(!wk_core_collect_retired(core), "no more retired bundles");

    // Clear slot 0, adopt, collect, then evict unused sample to reach exact 0.
    ok = ok && check(wk_core_clear_slot_instrument(core, 0U), "clear slot 0");
    renderBlock(core, gen, 128U, 48000.0);
    ok = ok && check(wk_core_collect_retired(core), "collect retired slot 0");
    ok = ok && check(wk_core_evict_unused_samples(core) == 1U, "evict unreferenced sample after release");
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.budgetUsedBytes == 0ULL &&
                     m.samplePoolEntryCount == 0U && m.activeVoiceCount == 0U,
                     "metrics return cleanly to zero");

    wk_core_begin_stop(core);
    wk_core_destroy(core);
    return ok;
}

bool testLow01PerLoadFailureClassification() {
    TempFile valid("low01_valid");
    TempFile bad("low01_bad");
    bool ok = check(valid.write(buildPlayableSf2()), "LOW-01 write valid SF2");
    ok = ok && check(bad.write({1, 2, 3, 4}), "LOW-01 write corrupt SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create_with_budget(&fmt, 1024ULL * 1024ULL);
    ok = ok && check(core != nullptr, "LOW-01 core created");
    if (!core) return false;

    // Force a real prior allocation failure on this engine's shared Sf2MemoryBudget.
    const auto oversized = static_cast<std::size_t>(core->sf2Budget.snapshot().limitBytes + 1ULL);
    inpraise::audio::sf2::BudgetedBlock failedBlock;
    ok = ok && check(!inpraise::audio::sf2::BudgetedBlock::allocate(oversized, core->sf2Budget, failedBlock),
                     "LOW-01 trigger prior budget failure");
    ok = ok && check(core->sf2Budget.snapshot().allocationFailures >= 1ULL,
                     "LOW-01 prior allocationFailures is non-zero");

    // A subsequent valid SF2 MUST still load cleanly.
    ok = ok && check(wk_core_load_slot_sf2(core, 0U, valid.path().c_str(), 0, 0, 16, 0xFFFFU, 0) == WK_SF2_OK,
                     "LOW-01 valid SF2 succeeds after prior allocation failure");
    // A subsequent corrupt SF2 MUST return INVALID_SF2, NOT BUDGET_LIMIT.
    ok = ok && check(wk_core_load_slot_sf2(core, 1U, bad.path().c_str(), 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_INVALID_SF2,
                     "LOW-01 corrupt SF2 classified as INVALID_SF2 after prior allocation failure");

    wk_core_begin_stop(core);
    wk_core_destroy(core);
    return ok;
}

bool testLow02ShutdownVsQueueFull() {
    TempFile valid("low02_valid");
    bool ok = check(valid.write(buildPlayableSf2()), "LOW-02 write valid SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    // 1. Genuine queue saturation -> WK_SF2_ERR_QUEUE_FULL.
    WKAudioCore* fullCore = wk_core_create(&fmt);
    ok = ok && check(fullCore != nullptr, "LOW-02 queue-full core created");
    if (!fullCore) return false;

    uint32_t pushed = 0U;
    while (wk_core_clear_slot_instrument(fullCore, 0U)) {
        ++pushed;
        if (pushed > 128U) break;
    }
    ok = ok && check(pushed == 32U, "LOW-02 filled exact slotPublicationRing_ capacity (32)");
    ok = ok && check(wk_core_load_slot_sf2(fullCore, 0U, valid.path().c_str(), 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_QUEUE_FULL,
                     "LOW-02 saturated queue returns WK_SF2_ERR_QUEUE_FULL");
    ok = ok && check(wk_core_evict_unused_samples(fullCore) == 1U, "LOW-02 evict unused template after queue-full");
    WKSf2RuntimeMetrics m{};
    ok = ok && check(wk_core_get_sf2_metrics(fullCore, &m) && m.budgetUsedBytes == 0ULL,
                     "LOW-02 budget returns to 0 after queue-full rollback & eviction");
    wk_core_begin_stop(fullCore);
    wk_core_destroy(fullCore);

    // 2. Actual shutdown rejection (queue empty) -> WK_SF2_ERR_SHUTDOWN.
    WKAudioCore* downCore = wk_core_create(&fmt);
    ok = ok && check(downCore != nullptr, "LOW-02 shutdown core created");
    if (!downCore) return false;

    ok = ok && check(downCore->impl.shutdown(), "LOW-02 shutdown succeeds");
    ok = ok && check(wk_core_load_slot_sf2(downCore, 0U, valid.path().c_str(), 0, 0, 16, 0xFFFFU, 0) == WK_SF2_ERR_SHUTDOWN,
                     "LOW-02 shutdown engine returns WK_SF2_ERR_SHUTDOWN");
    ok = ok && check(wk_core_evict_unused_samples(downCore) == 1U, "LOW-02 evict unused template after shutdown reject");
    ok = ok && check(wk_core_get_sf2_metrics(downCore, &m) && m.budgetUsedBytes == 0ULL,
                     "LOW-02 budget returns to 0 after shutdown rejection & eviction");
    wk_core_destroy(downCore);
    return ok;
}

bool testLow03VoiceMetricsAcrossLifecyclePaths() {
    TempFile valid("low03_valid");
    bool ok = check(valid.write(buildPlayableSf2()), "LOW-03 write valid SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create(&fmt);
    ok = ok && check(core != nullptr, "LOW-03 core created");
    if (!core) return false;

    uint64_t gen = wk_core_begin_session(core);
    ok = ok && check(wk_core_load_slot_sf2(core, 0U, valid.path().c_str(), 0, 0, 16, 0x0001U, 0) == WK_SF2_OK,
                     "LOW-03 load slot 0");
    renderBlock(core, gen, 128U, 48000.0);

    WKAudioMidiEvent noteOn{0x90U, 60U, 100U, 0U};
    ok = ok && check(wk_core_enqueue_midi(core, &noteOn), "LOW-03 enqueue note-on");
    renderBlock(core, gen, 128U, 48000.0);

    WKSf2RuntimeMetrics m{};
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 1U,
                     "LOW-03 activeVoiceCount == 1 after note-on");

    // Oversized slice rejects callback without altering live voices.
    const uint64_t xrunsBefore = wk_core_get_metrics(core).xrunCount;
    renderBlock(core, gen, 512U, 48000.0);
    ok = ok && check(wk_core_get_metrics(core).xrunCount == xrunsBefore + 1ULL,
                     "LOW-03 oversized slice increments xrunCount");
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 1U,
                     "LOW-03 oversized slice preserves activeVoiceCount == 1");

    // Zero-frame render reflects live post-adoption voice sum.
    renderBlock(core, gen, 0U, 48000.0);
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 1U,
                     "LOW-03 zero-frame render preserves activeVoiceCount == 1");

    // renderWithSlotInputs() mixes external buffers -> activeVoiceCount == 0.
    {
        std::array<float, 128> outL{};
        std::array<float, 128> outR{};
        std::array<inpraise::core::StereoBufferView, WK_AUDIO_MAX_SLOTS> extInputs{};
        core->impl.renderWithSlotInputs(extInputs, outL.data(), outR.data(), 128U, 48000.0, 0ULL, false, 0ULL);
    }
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 0U,
                     "LOW-03 renderWithSlotInputs sets activeVoiceCount == 0");

    // Returning to normal render() restores live activeVoiceCount == 1.
    renderBlock(core, gen, 128U, 48000.0);
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 1U,
                     "LOW-03 normal render restores activeVoiceCount == 1");

    // prepare() resets activeVoiceCount to 0.
    wk_core_begin_stop(core);
    ok = ok && check(wk_core_prepare(core, &fmt), "LOW-03 prepare succeeds when quiescent");
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 0U,
                     "LOW-03 prepare resets activeVoiceCount to 0");

    // Re-trigger voice, then verify shutdown() resets activeVoiceCount immediately.
    // prepare() intentionally does not destroy mounted slot synths or send noteOffAll(),
    // so the pre-prepare voice remains active and re-triggering note 60 stacks to 2 voices.
    gen = wk_core_begin_session(core);
    ok = ok && check(wk_core_enqueue_midi(core, &noteOn), "LOW-03 re-enqueue note-on");
    renderBlock(core, gen, 128U, 48000.0);
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 2U,
                     "LOW-03 activeVoiceCount == 2 before shutdown (surviving + re-triggered voice)");

    wk_core_begin_stop(core);
    ok = ok && check(core->impl.shutdown(), "LOW-03 shutdown succeeds");
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 0U,
                     "LOW-03 shutdown resets activeVoiceCount to 0");

    // Direct render call after shutdownRequested_ keeps activeVoiceCount == 0.
    {
        std::array<float, 128> outL{};
        std::array<float, 128> outR{};
        core->impl.render(outL.data(), outR.data(), 128U, 48000.0, 0ULL, false, 0ULL);
    }
    ok = ok && check(wk_core_get_sf2_metrics(core, &m) && m.activeVoiceCount == 0U,
                     "LOW-03 render after shutdown keeps activeVoiceCount == 0");

    wk_core_destroy(core);
    return ok;
}

bool testLow04AndLow05LockFreeAndPoolCountSaturation() {
    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create(&fmt);
    bool ok = check(core != nullptr, "LOW-04/05 core created");
    if (!core) return false;

    ok = ok && check(wk_core_atomics_lock_free(core), "LOW-04 wk_core_atomics_lock_free reports true");
    ok = ok && check(core->impl.areAllRtAtomicsLockFree(), "LOW-04 areAllRtAtomicsLockFree reports true");
    wk_core_destroy(core);

    constexpr uint32_t kMaxU32 = std::numeric_limits<uint32_t>::max();
    ok = ok && check(WKAudioCore::clampPoolEntryCount(0U) == 0U, "LOW-05 clamp 0");
    ok = ok && check(WKAudioCore::clampPoolEntryCount(42U) == 42U, "LOW-05 clamp 42");
    ok = ok && check(WKAudioCore::clampPoolEntryCount(static_cast<size_t>(kMaxU32)) == kMaxU32,
                     "LOW-05 clamp UINT32_MAX exact");
    if constexpr (sizeof(size_t) > sizeof(uint32_t)) {
        ok = ok && check(WKAudioCore::clampPoolEntryCount(static_cast<size_t>(kMaxU32) + 1U) == kMaxU32,
                         "LOW-05 clamp UINT32_MAX+1 saturates");
    }
    ok = ok && check(WKAudioCore::clampPoolEntryCount(std::numeric_limits<size_t>::max()) == kMaxU32,
                     "LOW-05 clamp SIZE_MAX saturates");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testNullFormatExtremeFramesAndInvalidArgs() && ok;
    ok = testBudgetExhaustionAndInvalidFiles() && ok;
    ok = testFullSlotLifecycleMetricsEvictionAndShutdown() && ok;
    ok = testLow01PerLoadFailureClassification() && ok;
    ok = testLow02ShutdownVsQueueFull() && ok;
    ok = testLow03VoiceMetricsAcrossLifecyclePaths() && ok;
    ok = testLow04AndLow05LockFreeAndPoolCountSaturation() && ok;
    if (!ok) {
        std::fprintf(stderr, "m3_2b_control_plane_c_abi_tests: FAILED\n");
        return 1;
    }
    std::printf("All 7 m3_2b_control_plane_c_abi_tests passed.\n");
    return 0;
}
