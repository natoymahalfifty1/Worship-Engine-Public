#include "AudioCore.hpp"
#include "SamplePool.hpp"
#include "TsfInstrumentBundle.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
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
    pushName(phdr, "M31A Preset"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "M31A Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 1); put16(ibag, 1);
    std::vector<std::uint8_t> igen; put16(igen, 53); put16(igen, 0);

    std::vector<std::uint8_t> shdr;
    pushName(shdr, "M31A Sample");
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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m31a_tmp_") + tag + ".sf2") {}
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

bool testMaxVoiceNumCopyTrapAndIndependentVoicePrep() {
    TempFile file("trap");
    bool ok = check(file.write(buildValidSf2()), "write SF2");

    Sf2MemoryBudget templateBudget(1024U * 1024U);
    Sf2MemoryBudget cloneBudget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    auto loaded = pool.loadOrGetFromFile("trap-key", file.path(), policy, templateBudget);
    ok = ok && check(loaded.loaded(), "load template SF2");
    if (!ok) return false;

    // 1. Reproduce the maxVoiceNum copy trap deterministically:
    //    Copying a pre-sized template copies maxVoiceNum while leaving voices == NULL (voiceCount == 0).
    LoadedSoundFont sizedTemplate = loaded.entry->cloneWithMaxVoices(16, 48000, cloneBudget);
    ok = ok && check(sizedTemplate.valid() && sizedTemplate.voiceCount() == 16 &&
                     sizedTemplate.maxVoiceCount() == 16, "sizedTemplate has 16 voices");
    LoadedSoundFont trapCopy = sizedTemplate.rawCopyWithoutVoiceInitForTest(cloneBudget);
    ok = ok && check(trapCopy.valid(), "raw copy succeeded");
    ok = ok && check(trapCopy.maxVoiceCount() == 16 && trapCopy.voiceCount() == 0,
                     "maxVoiceNum copy trap reproduced (max=16, voiceCount=0)");
    loaded.entry->closeClone(trapCopy);
    loaded.entry->closeClone(sizedTemplate);
    // The first tsf_copy() allocates the template's shared `int* refCount`
    // inside cloneBudget; it stays live until the template itself is closed.
    const std::uint64_t refCountResidual = cloneBudget.snapshot().usedBytes;
    ok = ok && check(refCountResidual > 0U && refCountResidual <= 64U,
                     "only shared refCount residual remains in cloneBudget while template lives");

    // 2. Independent voice-array preparation for each clone.
    const std::array<int, 4> counts{8, 16, 24, 32};
    std::array<std::unique_ptr<InstrumentBundle>, 4> clones{};
    for (std::size_t i = 0; i < counts.size(); ++i) {
        clones[i] = pool.acquirePreparedCloneBundle("trap-key", counts[i], 48000, cloneBudget);
        ok = ok && check(clones[i] != nullptr, "acquire prepared clone bundle");
        const auto* payload = inspectSamplePoolCloneBundle(clones[i].get());
        ok = ok && check(payload != nullptr, "inspect clone payload valid");
        if (payload != nullptr) {
            ok = ok && check(payload->clone().voiceCount() == counts[i] &&
                             payload->clone().maxVoiceCount() == counts[i],
                             "clone has independent voice count");
        }
    }
    const std::uint64_t bytesWith4Clones = cloneBudget.snapshot().usedBytes;
    ok = ok && check(bytesWith4Clones > 0U, "clone budget tracks 4 prepared clones");
    for (auto& c : clones) c.reset();
    ok = ok && check(cloneBudget.snapshot().usedBytes == refCountResidual,
                     "clone budget returns to shared refCount residual when clones dropped");

    loaded.entry.reset();
    ok = ok && check(pool.evictUnused() == 1U && templateBudget.snapshot().usedBytes == 0U &&
                     cloneBudget.snapshot().usedBytes == 0U,
                     "both template and clone budgets return to 0 after eviction");
    return ok;
}

bool testBudgetFailureAndInvalidArguments() {
    TempFile file("budget_fail");
    bool ok = check(file.write(buildValidSf2()), "write SF2");

    Sf2MemoryBudget templateBudget(1024U * 1024U);
    Sf2MemoryBudget tinyCloneBudget(16U); // Too small for tsf_copy + voices
    Sf2MemoryBudget invalidBudget{};
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("bf-key", file.path(), policy, templateBudget).loaded(),
                     "load template SF2");

    ok = ok && check(pool.acquirePreparedCloneBundle("bf-key", 16, 48000, tinyCloneBudget) == nullptr,
                     "tiny clone budget rejected");
    ok = ok && check(tinyCloneBudget.snapshot().usedBytes == 0U,
                     "failed clone leaks 0 bytes in tiny budget");

    Sf2MemoryBudget okCloneBudget(1024U * 1024U);
    ok = ok && check(pool.acquirePreparedCloneBundle("bf-key", 0, 48000, okCloneBudget) == nullptr,
                     "maxVoices=0 rejected");
    ok = ok && check(pool.acquirePreparedCloneBundle("bf-key", 65, 48000, okCloneBudget) == nullptr,
                     "maxVoices=65 rejected");
    ok = ok && check(pool.acquirePreparedCloneBundle("bf-key", 16, 0, okCloneBudget) == nullptr,
                     "sampleRate=0 rejected");
    ok = ok && check(pool.acquirePreparedCloneBundle("bf-key", 16, 48000, invalidBudget) == nullptr,
                     "invalid budget rejected");
    ok = ok && check(pool.acquirePreparedCloneBundle("missing", 16, 48000, okCloneBudget) == nullptr,
                     "missing key rejected");
    ok = ok && check(okCloneBudget.snapshot().usedBytes == 0U, "no clone bytes leaked on invalid args");

    ok = ok && check(pool.evictUnused() == 1U && templateBudget.snapshot().usedBytes == 0U,
                     "template cleanup returns to 0");
    return ok;
}

bool testConcurrentCloneLifecycleAndAudioCoreShutdown() {
    TempFile file("concurrent");
    bool ok = check(file.write(buildValidSf2()), "write SF2");

    Sf2MemoryBudget templateBudget(1024U * 1024U);
    Sf2MemoryBudget cloneBudget(4U * 1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("c-key", file.path(), policy, templateBudget).loaded(),
                     "load template SF2");

    // Concurrent acquire + close across worker threads sharing one tsfLifecycleMutex_.
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    for (int t = 0; t < 4; ++t) {
        workers.emplace_back([&]() {
            for (int i = 0; i < 32; ++i) {
                auto b = pool.acquirePreparedCloneBundle("c-key", 16, 48000, cloneBudget);
                if (!b) {
                    failures.fetch_add(1);
                }
                b.reset();
            }
        });
    }
    for (auto& w : workers) w.join();
    ok = ok && check(failures.load() == 0, "all concurrent clone acquire/close succeeded");
    const std::uint64_t refCountResidual = cloneBudget.snapshot().usedBytes;
    ok = ok && check(refCountResidual > 0U && refCountResidual <= 64U,
                     "only shared refCount residual remains after concurrent race");

    // AudioCore slot publish -> render -> replace -> collect -> quiescent shutdown.
    DestroyCounter counter;
    {
        AudioCore core({48000.0, 2U, 256U});
        const uint64_t gen = core.beginSession();
        auto c0 = pool.acquirePreparedCloneBundle("c-key", 16, 48000, cloneBudget,
                                                  &DestroyCounter::onDestroy, &counter);
        auto c1 = pool.acquirePreparedCloneBundle("c-key", 16, 48000, cloneBudget,
                                                  &DestroyCounter::onDestroy, &counter);
        ok = ok && check(c0 != nullptr && c1 != nullptr, "acquire two slot clones");
        ok = ok && check(core.publishSlotInstrument(0U, c0), "publish clone 0");

        std::array<float, 64> outL{};
        std::array<float, 64> outR{};
        if (core.enterCallback(gen)) {
            core.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(core.publishSlotInstrument(0U, c1), "replace with clone 1");
        if (core.enterCallback(gen)) {
            core.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(counter.count.load() == 0, "replaced clone NOT destroyed on RT");
        ok = ok && check(core.collectRetiredInstrument() && counter.count.load() == 1,
                         "replaced clone destroyed off-RT");

        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown succeeds after callback quiescence");
    }
    ok = ok && check(counter.count.load() == 2, "both clones destroyed exactly once");
    ok = ok && check(cloneBudget.snapshot().usedBytes == refCountResidual,
                     "only shared refCount residual remains after shutdown");
    ok = ok && check(pool.evictUnused() == 1U && templateBudget.snapshot().usedBytes == 0U &&
                     cloneBudget.snapshot().usedBytes == 0U,
                     "both template and clone budgets zero after eviction");
    return ok;
}

bool testForeignAndNullCloneBundleInspection() {
    TempFile file("inspect_clone");
    bool ok = check(file.write(buildValidSf2()), "write SF2");

    Sf2MemoryBudget templateBudget(1024U * 1024U);
    Sf2MemoryBudget cloneBudget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("i-key", file.path(), policy, templateBudget).loaded(),
                     "load template SF2");

    ok = ok && check(inspectSamplePoolCloneBundle(nullptr) == nullptr, "null rejected");
    auto empty = InstrumentBundle::create(nullptr, 0U, nullptr);
    ok = ok && check(inspectSamplePoolCloneBundle(empty.get()) == nullptr, "null payload rejected");

    // Regular SamplePoolBundlePayload must NOT be accepted by inspectSamplePoolCloneBundle.
    auto regularPoolBundle = pool.acquireBundle("i-key");
    ok = ok && check(regularPoolBundle != nullptr, "acquire regular pool bundle");
    ok = ok && check(inspectSamplePoolCloneBundle(regularPoolBundle.get()) == nullptr,
                     "regular pool bundle rejected by clone inspector");
    regularPoolBundle.reset();

    // Foreign destroyer bundle rejected cleanly.
    static std::atomic<int> foreignDestroyed{0};
    foreignDestroyed.store(0);
    struct Foreign { int x{7}; };
    auto foreign = InstrumentBundle::create(
        new Foreign{}, sizeof(Foreign), [](void* p) noexcept {
            delete static_cast<Foreign*>(p);
            foreignDestroyed.fetch_add(1);
        });
    ok = ok && check(inspectSamplePoolCloneBundle(foreign.get()) == nullptr,
                     "foreign bundle rejected by clone inspector");
    foreign.reset();
    ok = ok && check(foreignDestroyed.load() == 1, "foreign bundle destroyed once");

    // Authentic clone bundle accepted and rejected by non-clone inspectors.
    auto cloneBundle = pool.acquirePreparedCloneBundle("i-key", 16, 48000, cloneBudget);
    ok = ok && check(cloneBundle != nullptr, "acquire clone bundle");
    ok = ok && check(inspectSamplePoolCloneBundle(cloneBundle.get()) != nullptr,
                     "authentic clone bundle accepted");
    ok = ok && check(inspectSamplePoolBundle(cloneBundle.get()) == nullptr,
                     "clone bundle rejected by regular pool inspector");
    ok = ok && check(inspectTsfInstrumentBundle(cloneBundle.get()) == nullptr,
                     "clone bundle rejected by M1 TSF inspector");
    cloneBundle.reset();

    ok = ok && check(pool.evictUnused() == 1U && templateBudget.snapshot().usedBytes == 0U &&
                     cloneBudget.snapshot().usedBytes == 0U,
                     "both template and clone budgets zero after eviction");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testMaxVoiceNumCopyTrapAndIndependentVoicePrep() && ok;
    ok = testBudgetFailureAndInvalidArguments() && ok;
    ok = testConcurrentCloneLifecycleAndAudioCoreShutdown() && ok;
    ok = testForeignAndNullCloneBundleInspection() && ok;
    if (!ok) {
        std::fprintf(stderr, "m3_1a_clone_lifecycle_tests: FAILED\n");
        return 1;
    }
    std::printf("All 4 m3_1a_clone_lifecycle_tests passed.\n");
    return 0;
}
