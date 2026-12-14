#include "AudioCore.hpp"
#include "SamplePool.hpp"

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

bool check(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", label);
    }
    return condition;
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
    const auto length = std::min<std::size_t>(std::strlen(value), 19);
    out.insert(out.end(), value, value + length);
    out.resize(out.size() + 20 - length, 0);
}

std::vector<std::uint8_t> makeChunk(const char* chunkId,
                                    const std::vector<std::uint8_t>& body) {
    std::vector<std::uint8_t> out;
    pushId(out, chunkId);
    put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() & 1U) {
        out.push_back(0);
    }
    return out;
}

std::vector<std::uint8_t> makeList(const char* type,
                                   const std::vector<std::vector<std::uint8_t>>& children) {
    std::vector<std::uint8_t> body;
    pushId(body, type);
    for (const auto& child : children) {
        body.insert(body.end(), child.begin(), child.end());
    }
    return makeChunk("LIST", body);
}

std::vector<std::uint8_t> buildValidSf2() {
    std::vector<std::uint8_t> phdr;
    pushName(phdr, "M2 Preset"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "M2 Instrument"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 1); put16(ibag, 1);
    std::vector<std::uint8_t> igen; put16(igen, 53); put16(igen, 0);
    std::vector<std::uint8_t> shdr;
    pushName(shdr, "M2 Sample");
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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m2_tmp_") + tag + ".sf2") {}
    ~TempFile() { std::remove(path_.c_str()); }

    bool write(const std::vector<std::uint8_t>& bytes) const {
        std::FILE* f = std::fopen(path_.c_str(), "wb");
        if (f == nullptr) {
            return false;
        }
        const bool ok = bytes.empty() ||
                        (std::fwrite(bytes.data(), 1U, bytes.size(), f) == bytes.size());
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
        static_cast<DestroyCounter*>(ctx)->count.fetch_add(1, std::memory_order_acq_rel);
    }
};

void renderSlice(AudioCore& core, uint64_t gen) {
    std::array<float, 64> outL{};
    std::array<float, 64> outR{};
    if (core.enterCallback(gen)) {
        core.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
        core.leaveCallback();
    }
}

bool testDeduplicationAndSharedRefCountAndEviction() {
    TempFile file("dedup");
    bool ok = check(file.write(buildValidSf2()), "write valid SF2 for dedup test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;

    auto r1 = pool.loadOrGetFromFile("piano-key", file.path(), policy, budget);
    const std::uint64_t bytesAfterFirst = budget.snapshot().usedBytes;
    auto r2 = pool.loadOrGetFromFile("piano-key", file.path(), policy, budget);
    const std::uint64_t bytesAfterSecond = budget.snapshot().usedBytes;

    ok = ok && check(r1.loaded() && r2.loaded(), "both loadOrGet calls succeed");
    ok = ok && check(pool.entryCount() == 1U, "pool deduplicates identical key");
    ok = ok && check(r1.entry.get() == r2.entry.get(), "both calls share exact same entry pointer");
    ok = ok && check(bytesAfterFirst > 0U && bytesAfterSecond == bytesAfterFirst,
                     "shared SF2 charges 1x sample memory");

    r1.entry.reset();
    r2.entry.reset();
    ok = ok && check(pool.useCount("piano-key") == 1L, "pool alone holds refcount 1");

    auto b0 = pool.acquireBundle("piano-key");
    auto b1 = pool.acquireBundle("piano-key");
    ok = ok && check(b0 != nullptr && b1 != nullptr, "acquire two sharing bundles");
    ok = ok && check(pool.useCount("piano-key") == 3L, "pool + 2 bundles => refcount 3");

    // Evicting while bundles hold refs must NOT remove or destroy the entry.
    ok = ok && check(pool.evictUnused() == 0U, "evictUnused preserves active shared entry");
    ok = ok && check(pool.entryCount() == 1U && budget.snapshot().usedBytes == bytesAfterFirst,
                     "shared entry remains alive while referenced");

    // Releasing first bundle drops refcount from 3 to 2; memory remains live.
    b0.reset();
    ok = ok && check(pool.useCount("piano-key") == 2L, "refcount drops to 2 after first release");
    ok = ok && check(budget.snapshot().usedBytes == bytesAfterFirst, "memory still live with 1 bundle");

    // Releasing second bundle drops refcount to 1; evictUnused now reclaims it.
    b1.reset();
    ok = ok && check(pool.useCount("piano-key") == 1L, "refcount drops to 1 after second release");
    ok = ok && check(pool.evictUnused() == 1U, "evictUnused reclaims unreferenced entry");
    ok = ok && check(pool.entryCount() == 0U && budget.snapshot().usedBytes == 0U,
                     "budget returns to 0 after eviction");
    return ok;
}

bool testFailureHandlingAndInvalidSlots() {
    SamplePool pool;
    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    // Empty key & missing file leave pool empty
    auto rEmptyKey = pool.loadOrGetFromFile("", "missing.sf2", policy, budget);
    bool ok = check(!rEmptyKey.loaded() && pool.entryCount() == 0U, "empty key rejected");
    auto rMissing = pool.loadOrGetFromFile("bad", "missing_m2_file.sf2", policy, budget);
    ok = ok && check(!rMissing.loaded() && pool.entryCount() == 0U && budget.snapshot().usedBytes == 0U,
                     "missing file leaves pool empty and budget zero");
    ok = ok && check(pool.acquireBundle("nonexistent") == nullptr, "acquire missing key returns null");

    // Invalid slotIndex rejected without transferring ownership
    TempFile file("slot_err");
    ok = ok && check(file.write(buildValidSf2()), "write SF2 for invalid slot test");
    auto rValid = pool.loadOrGetFromFile("valid", file.path(), policy, budget);
    ok = ok && check(rValid.loaded(), "valid SF2 loaded into pool");
    rValid.entry.reset();

    auto bundle = pool.acquireBundle("valid");
    AudioCore core({48000.0, 2U, 256U});
    ok = ok && check(!core.publishSlotInstrument(WK_AUDIO_MAX_SLOTS, bundle), "slot 16 rejected");
    ok = ok && check(bundle != nullptr, "caller retains bundle on invalid slot");
    ok = ok && check(!core.clearSlotInstrument(WK_AUDIO_MAX_SLOTS), "clear slot 16 rejected");
    bundle.reset();
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U, "cleanup returns to 0");
    return ok;
}

bool testSixteenSlotIndependentPublishReplaceAndClear() {
    TempFile file("16slots");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for 16-slot test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("shared", file.path(), policy, budget).loaded(),
                     "load shared SF2");
    const std::uint64_t expectedBytes = budget.snapshot().usedBytes;

    DestroyCounter counter;
    AudioCore core({48000.0, 2U, 256U});
    const uint64_t gen = core.beginSession();

    std::array<const InstrumentBundle*, WK_AUDIO_MAX_SLOTS> originalPtrs{};
    for (uint8_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
        auto b = pool.acquireBundle("shared", &DestroyCounter::onDestroy, &counter);
        originalPtrs[s] = b.get();
        ok = ok && check(core.publishSlotInstrument(s, b) && b == nullptr, "publish slot bundle");
    }
    renderSlice(core, gen);

    for (uint8_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
        ok = ok && check(core.activeSlotInstrumentForTest(s) == originalPtrs[s], "slot adopted");
    }
    ok = ok && check(budget.snapshot().usedBytes == expectedBytes, "16 slots share 1x memory");

    // Replace slot 5 only; other 15 slots untouched
    auto replacement = pool.acquireBundle("shared", &DestroyCounter::onDestroy, &counter);
    const InstrumentBundle* replPtr = replacement.get();
    ok = ok && check(core.publishSlotInstrument(5U, replacement), "replace slot 5");
    renderSlice(core, gen);
    ok = ok && check(core.activeSlotInstrumentForTest(5U) == replPtr, "slot 5 replaced");
    for (uint8_t s = 0U; s < WK_AUDIO_MAX_SLOTS; ++s) {
        if (s != 5U) {
            ok = ok && check(core.activeSlotInstrumentForTest(s) == originalPtrs[s], "other slot intact");
        }
    }
    ok = ok && check(counter.count.load() == 0, "replaced slot 5 NOT destroyed on RT");
    ok = ok && check(core.collectRetiredInstrument() && counter.count.load() == 1,
                     "replaced slot 5 destroyed off-RT");

    // Unload slot 5 via clearSlotInstrument
    ok = ok && check(core.clearSlotInstrument(5U), "clear slot 5 enqueued");
    renderSlice(core, gen);
    ok = ok && check(core.activeSlotInstrumentForTest(5U) == nullptr, "slot 5 cleared");
    ok = ok && check(counter.count.load() == 1, "cleared slot 5 NOT destroyed on RT");
    ok = ok && check(core.collectRetiredInstrument() && counter.count.load() == 2,
                     "cleared slot 5 destroyed off-RT");

    core.beginStop();
    ok = ok && check(core.shutdown(), "shutdown succeeds");
    ok = ok && check(counter.count.load() == 17, "all 17 slot bundles destroyed exactly once");
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "budget returns to 0 after shutdown and eviction");
    return ok;
}

bool testRetirementRingSaturationDefersSafely() {
    TempFile file("sat");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for saturation test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("sat", file.path(), policy, budget).loaded(),
                     "load sat SF2");

    DestroyCounter counter;
    AudioCore core({48000.0, 2U, 256U});
    const uint64_t gen = core.beginSession();

    // Seed slot 0 with 1 initial bundle, then replace 32 times to fill slotRetiredRing_ (cap 32).
    auto initB = pool.acquireBundle("sat", &DestroyCounter::onDestroy, &counter);
    ok = ok && check(core.publishSlotInstrument(0U, initB), "seed slot 0");
    renderSlice(core, gen);

    for (int i = 0; i < 32; ++i) {
        auto b = pool.acquireBundle("sat", &DestroyCounter::onDestroy, &counter);
        ok = ok && check(core.publishSlotInstrument(0U, b), "publish fill replacement");
        renderSlice(core, gen);
    }
    ok = ok && check(counter.count.load() == 0, "zero RT frees while filling retirement ring");

    // 33rd replacement must be DEFERRED because retirement ring is full (cap 32).
    const InstrumentBundle* activeBefore = core.activeSlotInstrumentForTest(0U);
    auto deferredB = pool.acquireBundle("sat", &DestroyCounter::onDestroy, &counter);
    ok = ok && check(core.publishSlotInstrument(0U, deferredB), "enqueue deferred 33rd replacement");
    renderSlice(core, gen);
    ok = ok && check(core.activeSlotInstrumentForTest(0U) == activeBefore,
                     "replacement deferred when retirement ring full");
    ok = ok && check(counter.count.load() == 0, "still zero RT frees");

    // Drain 1 retired bundle on control thread -> next renderSlice adopts 33rd replacement.
    ok = ok && check(core.collectRetiredInstrument() && counter.count.load() == 1,
                     "control drain freed 1 retired bundle");
    renderSlice(core, gen);
    ok = ok && check(core.activeSlotInstrumentForTest(0U) != activeBefore,
                     "deferred 33rd replacement adopted after control drain");

    core.beginStop();
    ok = ok && check(core.shutdown(), "shutdown succeeds after saturation");
    ok = ok && check(counter.count.load() == 34, "all 34 bundles destroyed exactly once");
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "budget zero after saturation cleanup");
    return ok;
}

bool testConcurrentMultiSlotReplacementAndRender() {
    TempFile file("conc");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for concurrent test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("conc", file.path(), policy, budget).loaded(),
                     "load conc SF2");

    DestroyCounter counter;
    AudioCore core({48000.0, 2U, 256U});
    const uint64_t gen = core.beginSession();

    std::atomic<bool> stopRender{false};
    std::thread renderThread([&]() {
        while (!stopRender.load(std::memory_order_acquire)) {
            renderSlice(core, gen);
        }
    });

    int created = 0;
    int published = 0;
    for (int iter = 0; iter < 200; ++iter) {
        const uint8_t slot = static_cast<uint8_t>(iter % WK_AUDIO_MAX_SLOTS);
        auto b = pool.acquireBundle("conc", &DestroyCounter::onDestroy, &counter);
        ++created;
        if (core.publishSlotInstrument(slot, b)) {
            ++published;
        }
        while (core.collectRetiredInstrument()) {
        }
    }

    stopRender.store(true, std::memory_order_release);
    renderThread.join();

    core.beginStop();
    ok = ok && check(core.shutdown(), "shutdown after concurrent stress");
    while (core.collectRetiredInstrument()) {
    }
    ok = ok && check(published > 0, "published bundles under contention");
    ok = ok && check(counter.count.load() == created,
                     "every created bundle destroyed exactly once");
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "budget zero after concurrent stress");
    return ok;
}

bool testConcurrentSameKeyLoadRaceAndDetachedPoolLifetime() {
    TempFile file("race");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for same-key race test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    std::shared_ptr<const SharedSampleEntry> r1Entry;
    std::shared_ptr<const SharedSampleEntry> r2Entry;
    bool ok1 = false;
    bool ok2 = false;

    std::unique_ptr<inpraise::core::InstrumentBundle> detachedBundle;
    {
        SamplePool pool;
        std::thread t1([&]() {
            auto r = pool.loadOrGetFromFile("race-key", file.path(), policy, budget);
            ok1 = r.loaded();
            r1Entry = std::move(r.entry);
        });
        std::thread t2([&]() {
            auto r = pool.loadOrGetFromFile("race-key", file.path(), policy, budget);
            ok2 = r.loaded();
            r2Entry = std::move(r.entry);
        });
        t1.join();
        t2.join();

        ok = ok && check(ok1 && ok2, "both concurrent same-key loads succeed");
        ok = ok && check(pool.entryCount() == 1U, "pool holds exactly 1 deduplicated entry");
        ok = ok && check(r1Entry.get() == r2Entry.get(), "both threads receive identical entry pointer");

        // Detached bundle survives evictUnused() AND pool destruction.
        detachedBundle = pool.acquireBundle("race-key");
        ok = ok && check(detachedBundle != nullptr, "acquired detached bundle");
        ok = ok && check(pool.evictUnused() == 0U, "evictUnused retains entry while referenced");
        r1Entry.reset();
        r2Entry.reset();
        ok = ok && check(pool.evictUnused() == 0U, "evictUnused retains entry while bundle holds ref");
    }
    // Pool is now destroyed, yet detachedBundle keeps the SharedSampleEntry alive.
    ok = ok && check(budget.snapshot().usedBytes > 0U, "detached bundle survives pool destruction");
    detachedBundle.reset();
    ok = ok && check(budget.snapshot().usedBytes == 0U, "budget returns to 0 after detached bundle drops");
    return ok;
}

bool testShutdownDrainsWithoutPriorCollectAndOversizedSliceSkipped() {
    TempFile file("shutdown_oversize");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for shutdown/oversized test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("so", file.path(), policy, budget).loaded(), "load so SF2");

    DestroyCounter counter;
    {
        AudioCore core({48000.0, 2U, 64U});
        const uint64_t gen = core.beginSession();

        // Enqueue slot 0 bundle, then call an OVERSIZED render slice (128 > max 64).
        auto b0 = pool.acquireBundle("so", &DestroyCounter::onDestroy, &counter);
        const InstrumentBundle* b0Ptr = b0.get();
        ok = ok && check(core.publishSlotInstrument(0U, b0), "publish b0");
        std::array<float, 128> bigL{};
        std::array<float, 128> bigR{};
        if (core.enterCallback(gen)) {
            core.render(bigL.data(), bigR.data(), 128U, 48000.0, 0U, false);
            core.leaveCallback();
        }
        ok = ok && check(core.activeSlotInstrumentForTest(0U) == nullptr,
                         "oversized slice did NOT adopt queued slot instrument");

        // Valid slice adopts b0.
        renderSlice(core, gen);
        ok = ok && check(core.activeSlotInstrumentForTest(0U) == b0Ptr,
                         "valid slice adopted b0");

        // Replace b0 with b1 (moves b0 to slotRetiredRing_), and queue b2 (left in slotPublicationRing_).
        auto b1 = pool.acquireBundle("so", &DestroyCounter::onDestroy, &counter);
        ok = ok && check(core.publishSlotInstrument(0U, b1), "publish b1");
        renderSlice(core, gen);
        auto b2 = pool.acquireBundle("so", &DestroyCounter::onDestroy, &counter);
        ok = ok && check(core.publishSlotInstrument(0U, b2), "publish b2 (remains queued)");

        // Call shutdown() WITHOUT any prior collectRetiredInstrument() call.
        ok = ok && check(counter.count.load() == 0, "no bundle destroyed before shutdown");
        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown drains queued + active + retired without prior GC");
    }
    ok = ok && check(counter.count.load() == 3, "all 3 bundles destroyed exactly once by shutdown");
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "budget zero after shutdown drain");
    return ok;
}

bool testCollectRetiredAlternatesBetweenLegacyAndSlotQueues() {
    TempFile file("fair");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for fairness test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    ok = ok && check(pool.loadOrGetFromFile("fair", file.path(), policy, budget).loaded(), "load fair SF2");

    DestroyCounter legacyCounter;
    DestroyCounter slotCounter;
    {
        AudioCore core({48000.0, 2U, 256U});
        const uint64_t gen = core.beginSession();

        // Populate 2 retired legacy bundles and 2 retired slot bundles.
        for (int i = 0; i < 3; ++i) {
            auto lb = pool.acquireBundle("fair", &DestroyCounter::onDestroy, &legacyCounter);
            ok = ok && check(core.publishInstrument(lb), "publish legacy bundle");
            auto sb = pool.acquireBundle("fair", &DestroyCounter::onDestroy, &slotCounter);
            ok = ok && check(core.publishSlotInstrument(0U, sb), "publish slot bundle");
            renderSlice(core, gen);
        }
        ok = ok && check(legacyCounter.count.load() == 0 && slotCounter.count.load() == 0,
                         "no RT destruction before collectRetiredInstrument");

        // Two calls MUST make progress on BOTH queues (alternating fairness).
        ok = ok && check(core.collectRetiredInstrument(), "collect 1");
        ok = ok && check(core.collectRetiredInstrument(), "collect 2");
        ok = ok && check(legacyCounter.count.load() == 1 && slotCounter.count.load() == 1,
                         "collectRetiredInstrument alternates fairly between legacy and slot queues");

        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown after fairness test");
    }
    ok = ok && check(legacyCounter.count.load() == 3 && slotCounter.count.load() == 3,
                     "all 6 bundles destroyed exactly once");
    ok = ok && check(pool.evictUnused() == 1U && budget.snapshot().usedBytes == 0U,
                     "budget zero after fairness test");
    return ok;
}

bool testInspectSamplePoolBundleTypeSafetyAndEvictNoexcept() {
    TempFile file("inspect");
    bool ok = check(file.write(buildValidSf2()), "write SF2 for inspect type safety test");

    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};
    SamplePool pool;
    static_assert(noexcept(pool.evictUnused()), "evictUnused must remain noexcept");

    // Null bundle rejected.
    ok = ok && check(inspectSamplePoolBundle(nullptr) == nullptr, "null bundle rejected");

    // Null-payload bundle rejected.
    auto emptyBundle = InstrumentBundle::create(nullptr, 0U, nullptr);
    ok = ok && check(emptyBundle != nullptr, "empty bundle created");
    ok = ok && check(inspectSamplePoolBundle(emptyBundle.get()) == nullptr,
                     "null-payload bundle rejected");

    // Foreign payload bundle with non-SamplePool destroyer rejected without type confusion.
    static std::atomic<int> foreignDestroyed{0};
    foreignDestroyed.store(0);
    struct ForeignPayload {
        int magic{0x12345678};
    };
    auto* foreignRaw = new ForeignPayload{};
    auto foreignDestroy = [](void* p) noexcept {
        delete static_cast<ForeignPayload*>(p);
        foreignDestroyed.fetch_add(1);
    };
    auto foreignBundle = InstrumentBundle::create(foreignRaw, sizeof(ForeignPayload), foreignDestroy);
    ok = ok && check(foreignBundle != nullptr, "foreign bundle created");
    ok = ok && check(inspectSamplePoolBundle(foreignBundle.get()) == nullptr,
                     "foreign bundle rejected by destroyer check");
    foreignBundle.reset();
    ok = ok && check(foreignDestroyed.load() == 1, "foreign bundle destroyed cleanly");

    // Authentic SamplePool bundle accepted.
    auto loaded = pool.loadOrGetFromFile("inspect-key", file.path(), policy, budget);
    ok = ok && check(loaded.loaded(), "load SF2 for inspect test");
    loaded.entry.reset();
    auto poolBundle = pool.acquireBundle("inspect-key");
    ok = ok && check(poolBundle != nullptr, "acquire authentic pool bundle");
    const SamplePoolBundlePayload* inspected = inspectSamplePoolBundle(poolBundle.get());
    ok = ok && check(inspected != nullptr, "authentic pool bundle accepted");
    if (inspected != nullptr) {
        ok = ok && check(inspected->entry().key() == "inspect-key", "inspected key matches");
    }
    poolBundle.reset();

    ok = ok && check(pool.evictUnused() == 1U, "evictUnused reclaims single unreferenced entry");
    ok = ok && check(pool.evictUnused() == 0U, "repeated evictUnused is safe no-op");
    ok = ok && check(budget.snapshot().usedBytes == 0U, "budget returns to 0 after eviction");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testDeduplicationAndSharedRefCountAndEviction() && ok;
    ok = testFailureHandlingAndInvalidSlots() && ok;
    ok = testSixteenSlotIndependentPublishReplaceAndClear() && ok;
    ok = testRetirementRingSaturationDefersSafely() && ok;
    ok = testConcurrentMultiSlotReplacementAndRender() && ok;
    ok = testConcurrentSameKeyLoadRaceAndDetachedPoolLifetime() && ok;
    ok = testShutdownDrainsWithoutPriorCollectAndOversizedSliceSkipped() && ok;
    ok = testCollectRetiredAlternatesBetweenLegacyAndSlotQueues() && ok;
    ok = testInspectSamplePoolBundleTypeSafetyAndEvictNoexcept() && ok;
    if (!ok) {
        std::fprintf(stderr, "sample_pool_and_slots_tests: FAILED\n");
        return 1;
    }
    std::printf("All 9 sample_pool_and_slots_tests passed.\n");
    return 0;
}
