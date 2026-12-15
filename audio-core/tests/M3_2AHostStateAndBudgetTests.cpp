#include "AudioCoreCBridgeInternal.hpp"
#include "SlotSynthHandle.hpp"

#include <algorithm>
#include <array>
#include <atomic>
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

std::vector<std::uint8_t> buildValidSf2() {
    std::vector<std::uint8_t> phdr;
    pushName(phdr, "M32A Preset"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "M32A Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 1); put16(ibag, 1);
    std::vector<std::uint8_t> igen; put16(igen, 53); put16(igen, 0);

    std::vector<std::uint8_t> shdr;
    pushName(shdr, "M32A Sample");
    put32(shdr, 0); put32(shdr, 4); put32(shdr, 0); put32(shdr, 4); put32(shdr, 44100);
    shdr.push_back(60); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    pushName(shdr, "EOS");
    put32(shdr, 4); put32(shdr, 4); put32(shdr, 4); put32(shdr, 4); put32(shdr, 44100);
    shdr.push_back(0); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);

    std::vector<std::uint8_t> smpl; put16(smpl, 0); put16(smpl, 1000); put16(smpl, 2000); put16(smpl, 0);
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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m32a_tmp_") + tag + ".sf2") {}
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

struct DestroyCounter {
    std::atomic<int> count{0};
    static void onDestroy(void* ctx) noexcept {
        static_cast<DestroyCounter*>(ctx)->count.fetch_add(1, std::memory_order_relaxed);
    }
};

bool testBudgetTiersAndInvalidConfiguration() {
    const WKAudioFormat fmt{48000.0, 2U, 256U};
    bool ok = check(wk_core_create_with_budget(&fmt, 0ULL) == nullptr, "zero budget rejected");

    WKAudioCore* def = wk_core_create(&fmt);
    ok = ok && check(def != nullptr, "default create succeeded");
    if (def) {
        ok = ok && check(def->sf2Budget.snapshot().limitBytes == WK_SF2_BUDGET_DEFAULT_BYTES,
                         "default budget is 512 MiB");
        ok = ok && check(def->sf2Budget.snapshot().usedBytes == 0ULL, "initial usedBytes == 0");
        wk_core_destroy(def);
    }

    WKAudioCore* stdTier = wk_core_create_with_budget(&fmt, WK_SF2_BUDGET_STANDARD_BYTES);
    ok = ok && check(stdTier != nullptr &&
                     stdTier->sf2Budget.snapshot().limitBytes == (1024ULL * 1024ULL * 1024ULL),
                     "standard tier is 1 GiB");
    wk_core_destroy(stdTier);

    WKAudioCore* highTier = wk_core_create_with_budget(&fmt, WK_SF2_BUDGET_HIGH_BYTES);
    ok = ok && check(highTier != nullptr &&
                     highTier->sf2Budget.snapshot().limitBytes == (2048ULL * 1024ULL * 1024ULL),
                     "high tier is 2 GiB");
    wk_core_destroy(highTier);
    return ok;
}

bool testBudgetExhaustionAndRollback() {
    TempFile file("exhaust");
    bool ok = check(file.write(buildValidSf2()), "write SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create_with_budget(&fmt, 64ULL); // Too small for SF2 load
    ok = ok && check(core != nullptr, "core created with tiny budget");
    if (!core) return false;

    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    auto res = core->samplePool.loadOrGetFromFile("too-big", file.path(), policy, core->sf2Budget);
    ok = ok && check(!res.loaded(), "SF2 load rejected by tiny budget");
    ok = ok && check(core->samplePool.entryCount() == 0U, "pool unchanged on failure");
    ok = ok && check(core->sf2Budget.snapshot().usedBytes == 0ULL,
                     "failed load rolls back reservation to 0");

    wk_core_destroy(core);
    return ok;
}

bool testSharedBudgetMultipleClonesReplacementAndDestroyOrder() {
    TempFile file("shared");
    bool ok = check(file.write(buildValidSf2()), "write SF2");

    const WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create_with_budget(&fmt, 4U * 1024U * 1024U);
    ok = ok && check(core != nullptr, "core created");
    if (!core) return false;

    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    auto loaded = core->samplePool.loadOrGetFromFile("shared-k", file.path(), policy, core->sf2Budget);
    ok = ok && check(loaded.loaded(), "template loaded into engine SamplePool");
    const std::uint64_t bytesTemplate = core->sf2Budget.snapshot().usedBytes;
    ok = ok && check(bytesTemplate > 0ULL, "template charged to shared engine budget");
    loaded.entry.reset();

    DestroyCounter counter;
    SlotSynthConfig cfg{};
    cfg.maxVoices = 16;
    cfg.sampleRate = 48000;
    auto c0 = acquireSlotSynthBundle(core->samplePool, "shared-k", cfg, core->sf2Budget,
                                     &DestroyCounter::onDestroy, &counter);
    auto c1 = acquireSlotSynthBundle(core->samplePool, "shared-k", cfg, core->sf2Budget,
                                     &DestroyCounter::onDestroy, &counter);
    auto c2 = acquireSlotSynthBundle(core->samplePool, "shared-k", cfg, core->sf2Budget,
                                     &DestroyCounter::onDestroy, &counter);
    ok = ok && check(c0 && c1 && c2, "3 clones acquired against single shared budget");
    const std::uint64_t bytesWith3Clones = core->sf2Budget.snapshot().usedBytes;
    ok = ok && check(bytesWith3Clones > bytesTemplate, "clones charged on top of shared template");

    const uint64_t gen = wk_core_begin_session(core);
    ok = ok && check(core->impl.publishSlotInstrument(0U, c0), "publish c0");
    std::array<float, 64> outL{};
    std::array<float, 64> outR{};
    if (wk_core_enter_callback(core, gen)) {
        core->impl.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
        wk_core_leave_callback(core);
    }
    // Replace c0 with c1 -> c0 retired; keep c2 queued in slot 1 (tests active + retired + queued).
    ok = ok && check(core->impl.publishSlotInstrument(0U, c1), "replace slot 0 with c1");
    ok = ok && check(core->impl.publishSlotInstrument(1U, c2), "publish c2 to slot 1");
    if (wk_core_enter_callback(core, gen)) {
        core->impl.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
        wk_core_leave_callback(core);
    }
    ok = ok && check(counter.count.load() == 0, "no clone destroyed on RT");

    // Collect c0 (retired), leave c1 & c2 active for wk_core_destroy reverse-order drain!
    ok = ok && check(core->impl.collectRetiredInstrument() && counter.count.load() == 1,
                     "retired c0 destroyed off-RT");
    ok = ok && check(core->sf2Budget.snapshot().usedBytes < bytesWith3Clones,
                     "budget decreased after retired c0 freed");

    Sf2MemoryBudget budgetObserver = core->sf2Budget;
    wk_core_begin_stop(core);
    // Destroy must run impl.~AudioCore() -> samplePool.~SamplePool() -> sf2Budget.~Sf2MemoryBudget()
    // without crashing or leaking (all 3 clones destroyed exactly once).
    wk_core_destroy(core);
    ok = ok && check(counter.count.load() == 3, "all 3 clones destroyed exactly once during wk_core_destroy");
    ok = ok && check(budgetObserver.snapshot().usedBytes == 0ULL,
                     "shared Sf2MemoryBudget returns to exact 0 after wk_core_destroy");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testBudgetTiersAndInvalidConfiguration() && ok;
    ok = testBudgetExhaustionAndRollback() && ok;
    ok = testSharedBudgetMultipleClonesReplacementAndDestroyOrder() && ok;
    if (!ok) {
        std::fprintf(stderr, "m3_2a_host_state_and_budget_tests: FAILED\n");
        return 1;
    }
    std::printf("All 3 m3_2a_host_state_and_budget_tests passed.\n");
    return 0;
}
