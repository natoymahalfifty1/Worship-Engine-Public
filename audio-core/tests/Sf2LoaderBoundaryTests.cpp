#include "TsfSf2Loader.hpp"

#include "Sf2MemoryBudget.hpp"

#include <thread>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

using namespace inpraise::audio::sf2;

namespace {

void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void id(std::vector<std::uint8_t>& out, const char* value) {
    out.insert(out.end(), value, value + 4);
}

void name(std::vector<std::uint8_t>& out, const char* value) {
    const auto length = std::min<std::size_t>(std::strlen(value), 19);
    out.insert(out.end(), value, value + length);
    out.resize(out.size() + 20 - length, 0);
}

std::vector<std::uint8_t> chunk(const char* chunkId,
                                const std::vector<std::uint8_t>& body) {
    std::vector<std::uint8_t> out;
    id(out, chunkId);
    put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() & 1U) out.push_back(0);
    return out;
}

std::vector<std::uint8_t> list(const char* type,
                              const std::vector<std::vector<std::uint8_t>>& children) {
    std::vector<std::uint8_t> body;
    id(body, type);
    for (const auto& child : children) body.insert(body.end(), child.begin(), child.end());
    return chunk("LIST", body);
}

std::vector<std::uint8_t> validSf2() {
    std::vector<std::uint8_t> phdr;
    name(phdr, "Minimal Preset"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    name(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    name(inst, "Minimal Instrument"); put16(inst, 0); name(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 1); put16(ibag, 1);
    std::vector<std::uint8_t> igen; put16(igen, 53); put16(igen, 0);
    std::vector<std::uint8_t> shdr;
    name(shdr, "Minimal Sample");
    put32(shdr, 0); put32(shdr, 4); put32(shdr, 0); put32(shdr, 4); put32(shdr, 44100);
    shdr.push_back(60); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    name(shdr, "EOS");
    put32(shdr, 4); put32(shdr, 4); put32(shdr, 4); put32(shdr, 4); put32(shdr, 44100);
    shdr.push_back(0); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);

    std::vector<std::uint8_t> smpl; put16(smpl, 0); put16(smpl, 1200); put16(smpl, 2200); put16(smpl, 0);
    const auto sdta = list("sdta", {chunk("smpl", smpl)});
    const auto pdta = list("pdta", {
        chunk("phdr", phdr), chunk("pbag", pbag), chunk("pmod", std::vector<std::uint8_t>(10)),
        chunk("pgen", pgen), chunk("inst", inst), chunk("ibag", ibag),
        chunk("imod", std::vector<std::uint8_t>(10)), chunk("igen", igen), chunk("shdr", shdr)
    });
    std::vector<std::uint8_t> riffBody; id(riffBody, "sfbk");
    riffBody.insert(riffBody.end(), sdta.begin(), sdta.end());
    riffBody.insert(riffBody.end(), pdta.begin(), pdta.end());
    std::vector<std::uint8_t> out; id(out, "RIFF"); put32(out, static_cast<std::uint32_t>(riffBody.size()));
    out.insert(out.end(), riffBody.begin(), riffBody.end());
    return out;
}

struct Reader { const std::vector<std::uint8_t>* bytes; bool shortRead{false}; };

std::size_t readAt(void* context, std::uint64_t offset, void* destination,
                  std::size_t requested) noexcept {
    const auto& reader = *static_cast<Reader*>(context);
    if (offset > reader.bytes->size()) return 0;
    const std::size_t available = reader.bytes->size() - static_cast<std::size_t>(offset);
    std::size_t amount = std::min(requested, available);
    if (reader.shortRead && amount != 0) --amount;
    if (amount) std::memcpy(destination, reader.bytes->data() + offset, amount);
    return amount;
}

bool check(bool condition, const char* label) {
    if (!condition) std::fprintf(stderr, "FAIL: %s\n", label);
    return condition;
}

bool testSuccessfulImmutableLoad() {
    auto bytes = validSf2();
    Reader reader{&bytes};
    const InputSource source{&reader, static_cast<std::int64_t>(bytes.size()), &readAt};
    Sf2MemoryBudget budget(1024U * 1024U);
    auto result = loadSoundFont(source, {1024U * 1024U, 1024U * 1024U}, budget);
    bool ok = check(result.loaded(), "valid generated SF2 loads through immutable snapshot") &&
              check(result.soundFont.presetCount() == 1, "loaded TSF preset count") &&
              check(result.soundFont.presetIndex(0, 0) == 0, "loaded TSF preset lookup") &&
              check(budget.snapshot().peakBytes > bytes.size(), "peak includes snapshot and TSF allocations");
    // The caller's original storage can change after capture/load; the loaded
    // TSF owns its parsed data and does not borrow that source.
    std::fill(bytes.begin(), bytes.end(), 0);
    result.soundFont.reset();
    ok &= check(budget.snapshot().usedBytes == 0, "successful load cleanup releases budgeted TSF storage");
    return ok;
}

bool testReallocationWithoutActiveBudget() {
    using namespace inpraise::audio::sf2::detail;
    Sf2MemoryBudget budget(4096);
    void* original = nullptr;
    {
        ScopedTsfBudget scope(budget);
        original = tsfBudgetMalloc(8);
        if (!check(original != nullptr, "allocate original with budget scope active")) return false;
        std::memcpy(original, "detached", 8);
    }
    if (!check(budget.snapshot().usedBytes > 0,
               "allocation remains charged after scope exits")) {
        tsfBudgetFree(original);
        return false;
    }

    void* replacement = tsfBudgetRealloc(original, 24);
    bool ok = check(replacement != nullptr, "realloc succeeds with no active TLS budget") &&
              check(replacement && std::memcmp(replacement, "detached", 8) == 0,
                    "no-scope realloc preserves original data") &&
              check(budget.snapshot().usedBytes > 0,
                    "replacement remains charged to original budget");
    if (!replacement) {
        tsfBudgetFree(original);
        return false;
    }
    tsfBudgetFree(replacement);
    ok &= check(budget.snapshot().usedBytes == 0,
                "free after no-scope realloc returns original budget to zero");
    return ok;
}

bool testZeroByteReallocationRejected() {
    using namespace inpraise::audio::sf2::detail;
    Sf2MemoryBudget budget(4096);
    bool ok = check(tsfBudgetRealloc(nullptr, 0) == nullptr &&
                    budget.snapshot().usedBytes == 0,
                    "null zero-byte realloc is rejected without reservation");
    void* allocation = nullptr;
    {
        ScopedTsfBudget scope(budget);
        allocation = tsfBudgetMalloc(8);
        if (!check(allocation != nullptr, "allocate block for zero-byte realloc")) return false;
        std::memcpy(allocation, "unchanged", 8);
    }
    const auto reserved = budget.snapshot().usedBytes;
    void* result = tsfBudgetRealloc(allocation, 0);
    ok &= check(result == nullptr, "zero-byte realloc is rejected with null") &&
          check(std::memcmp(allocation, "unchanged", 8) == 0,
                "zero-byte realloc preserves original allocation data") &&
          check(budget.snapshot().usedBytes == reserved,
                "zero-byte realloc preserves original reservation");
    tsfBudgetFree(allocation);
    ok &= check(budget.snapshot().usedBytes == 0,
                "original block can be freed exactly once after zero-byte rejection");
    return ok;
}

bool testTsfAllocationOwnershipAndReallocation() {
    using namespace inpraise::audio::sf2::detail;
    Sf2MemoryBudget originalBudget(4096);
    Sf2MemoryBudget unrelatedBudget(4096);
    void* allocation = nullptr;
    std::uint64_t originalUse = 0;
    {
        ScopedTsfBudget originalScope(originalBudget);
        allocation = tsfBudgetMalloc(8);
        if (!check(allocation != nullptr, "TSF malloc uses active budget")) return false;
        std::memcpy(allocation, "memory!", 8);
        originalUse = originalBudget.snapshot().usedBytes;
        {
            ScopedTsfBudget nested(unrelatedBudget);
            void* nestedAllocation = tsfBudgetMalloc(4);
            if (!check(nestedAllocation != nullptr, "nested scope installs its budget")) return false;
            tsfBudgetFree(nestedAllocation);
        }
        void* restoredAllocation = tsfBudgetMalloc(4);
        if (!check(restoredAllocation != nullptr, "nested scope restores previous budget")) return false;
        tsfBudgetFree(restoredAllocation);
        if (!check(unrelatedBudget.snapshot().usedBytes == 0,
                   "nested budget allocation is released independently")) return false;
    }

    bool ok = check(originalUse > 0 && originalBudget.snapshot().usedBytes == originalUse,
                    "allocation retains original budget after scope ends");
    {
        ScopedTsfBudget unrelatedScope(unrelatedBudget);
        const auto unrelatedBefore = unrelatedBudget.snapshot().usedBytes;
        void* grown = tsfBudgetRealloc(allocation, 16);
        ok &= check(grown != nullptr && std::memcmp(grown, "memory!", 8) == 0,
                    "realloc outside original scope preserves bytes and grows") &&
               check(originalBudget.snapshot().usedBytes > originalUse,
                     "realloc growth remains charged to original budget") &&
               check(unrelatedBudget.snapshot().usedBytes == unrelatedBefore,
                     "realloc does not charge unrelated active budget");
        if (!grown) {
            tsfBudgetFree(allocation);
            return false;
        }
        allocation = grown;
        const auto grownUse = originalBudget.snapshot().usedBytes;
        void* shrunk = tsfBudgetRealloc(allocation, 4);
        ok &= check(shrunk != nullptr && std::memcmp(shrunk, "memo", 4) == 0,
                    "realloc shrink preserves prefix") &&
               check(originalBudget.snapshot().usedBytes < grownUse,
                     "realloc shrink releases excess reservation");
        if (!shrunk) {
            tsfBudgetFree(allocation);
            return false;
        }
        allocation = shrunk;
    }
    tsfBudgetFree(allocation);
    ok &= check(originalBudget.snapshot().usedBytes == 0,
                "free after scope exit releases original budget") &&
          check(unrelatedBudget.snapshot().usedBytes == 0,
                "unrelated active budget remains uncharged");

    Sf2MemoryBudget failureBudget(256);
    void* preserved = nullptr;
    {
        ScopedTsfBudget scope(failureBudget);
        preserved = tsfBudgetMalloc(8);
        if (!check(preserved != nullptr, "allocate original block for failed realloc")) return false;
        std::memcpy(preserved, "original", 8);
    }
    const auto beforeFailure = failureBudget.snapshot().usedBytes;
    {
        ScopedTsfBudget differentScope(unrelatedBudget);
        void* failed = tsfBudgetRealloc(preserved, 4096);
        ok &= check(failed == nullptr, "failed realloc returns null") &&
              check(std::memcmp(preserved, "original", 8) == 0,
                    "failed realloc preserves original data") &&
              check(failureBudget.snapshot().usedBytes == beforeFailure,
                    "failed realloc preserves original reservation") &&
              check(unrelatedBudget.snapshot().usedBytes == 0,
                    "failed realloc leaves unrelated budget unchanged");
    }
    tsfBudgetFree(preserved);
    ok &= check(failureBudget.snapshot().usedBytes == 0,
                "original allocation can be freed after realloc failure");
    return ok;
}

bool testBudgetedBlockMoveOwnership() {
    Sf2MemoryBudget budget(4096);
    BudgetedBlock first;
    BudgetedBlock second;
    if (!check(BudgetedBlock::allocate(8, budget, first) &&
               BudgetedBlock::allocate(16, budget, second),
               "allocate blocks for move ownership test")) return false;
    const auto bothUse = budget.snapshot().usedBytes;
    first = std::move(second);
    const auto oneUse = budget.snapshot().usedBytes;
    bool ok = check(oneUse > 0 && oneUse < bothUse,
                    "block move assignment releases destination exactly once") &&
              check(first.size() == 16 && second.size() == 0 && !second,
                    "block move assignment transfers ownership");
    first = BudgetedBlock{};
    ok &= check(budget.snapshot().usedBytes == 0,
                "moved block releases final reservation exactly once");
    return ok;
}

bool testFontDestructionAcrossBudgetScopes() {
    const auto bytes = validSf2();
    Reader reader{&bytes};
    Sf2MemoryBudget originalBudget(1024U * 1024U);
    Sf2MemoryBudget unrelatedBudget(1024U * 1024U);
    auto result = loadSoundFont({&reader, static_cast<std::int64_t>(bytes.size()), &readAt},
                                {1024U * 1024U, 1024U * 1024U}, originalBudget);
    if (!check(result.loaded(), "load font for out-of-scope destruction")) return false;
    const auto originalUse = originalBudget.snapshot().usedBytes;
    bool ok = check(originalUse > 0, "font allocations remain charged after load scope");
    std::thread destroyer([&] {
        ScopedTsfBudget unrelatedScope(unrelatedBudget);
        const auto unrelatedBefore = unrelatedBudget.snapshot().usedBytes;
        result.soundFont.reset();
        if (originalBudget.snapshot().usedBytes != 0 ||
            unrelatedBudget.snapshot().usedBytes != unrelatedBefore)
            ok = false;
    });
    destroyer.join();
    ok &= check(originalBudget.snapshot().usedBytes == 0,
                "font close outside active scope reaches zero");

    const auto repeatedBytes = validSf2();
    for (int i = 0; i < 10; ++i) {
        Reader cycleReader{&repeatedBytes};
        auto cycle = loadSoundFont(
            {&cycleReader, static_cast<std::int64_t>(repeatedBytes.size()), &readAt},
            {1024U * 1024U, 1024U * 1024U}, originalBudget);
        if (!check(cycle.loaded(), "repeated font load succeeds")) return false;
        cycle.soundFont.reset();
        if (!check(originalBudget.snapshot().usedBytes == 0,
                   "repeated font destruction returns budget to zero")) return false;
    }
    return ok;
}

bool testMoveAssignmentReleasesFontOnce() {
    const auto bytes = validSf2();
    Sf2MemoryBudget budget(1024U * 1024U);
    Reader firstReader{&bytes};
    Reader secondReader{&bytes};
    auto first = loadSoundFont({&firstReader, static_cast<std::int64_t>(bytes.size()), &readAt},
                               {1024U * 1024U, 1024U * 1024U}, budget);
    auto second = loadSoundFont({&secondReader, static_cast<std::int64_t>(bytes.size()), &readAt},
                                {1024U * 1024U, 1024U * 1024U}, budget);
    if (!check(first.loaded() && second.loaded(), "load fonts for move assignment")) return false;
    const auto bothUse = budget.snapshot().usedBytes;
    first.soundFont = std::move(second.soundFont);
    const auto oneUse = budget.snapshot().usedBytes;
    bool ok = check(oneUse > 0 && oneUse < bothUse,
                    "move assignment releases replaced font exactly once") &&
              check(!second.soundFont.valid() && first.soundFont.valid(),
                    "move assignment transfers the remaining font");
    first.soundFont.reset();
    ok &= check(budget.snapshot().usedBytes == 0,
                "moved font releases final reservations exactly once");
    return ok;

}
bool testSharedAggregateBudgetAcrossLiveCandidates() {
    const auto bytes = validSf2();
    Reader firstReader{&bytes};
    Reader secondReader{&bytes};
    Sf2MemoryBudget aggregateBudget(1024U * 1024U);
    auto first = loadSoundFont({&firstReader, static_cast<std::int64_t>(bytes.size()), &readAt},
                               {1024U * 1024U, 1024U * 1024U}, aggregateBudget);
    const auto firstUse = aggregateBudget.snapshot().usedBytes;
    auto second = loadSoundFont({&secondReader, static_cast<std::int64_t>(bytes.size()), &readAt},
                                {1024U * 1024U, 1024U * 1024U}, aggregateBudget);
    const auto bothUse = aggregateBudget.snapshot().usedBytes;
    bool ok = check(first.loaded() && second.loaded() && firstUse > 0 && bothUse > firstUse,
                    "one shared budget counts simultaneously live candidates") &&
              check(second.soundFont.presetCount() == 1,
                    "second candidate remains intact while shared");
    second.soundFont.reset();
    ok &= check(aggregateBudget.snapshot().usedBytes < bothUse &&
                aggregateBudget.snapshot().usedBytes > 0,
                "retiring the second candidate releases only its reservations");
    first.soundFont.reset();
    ok &= check(aggregateBudget.snapshot().usedBytes == 0,
                "reverse destruction order also releases shared budget fully");
    return ok;
}

bool testFailuresAreTransactionalAndBudgeted() {
    const auto valid = validSf2();
    auto malformed = valid;
    malformed[0] = 'X';
    Reader badReader{&malformed};
    Sf2MemoryBudget validationBudget(1024U * 1024U);
    const auto bad = loadSoundFont({&badReader, static_cast<std::int64_t>(malformed.size()), &readAt},
                                   {1024U * 1024U, 1024U * 1024U}, validationBudget);
    bool ok = check(!bad.loaded() && bad.error == SoundFontLoadError::validationFailed,
                    "malformed input rejected before TSF") &&
              check(validationBudget.snapshot().usedBytes == 0,
                    "validation failure releases immutable snapshot");

    Reader shortReader{&valid, true};
    Sf2MemoryBudget shortBudget(1024U * 1024U);
    const auto shortLoad = loadSoundFont({&shortReader, static_cast<std::int64_t>(valid.size()), &readAt},
                                         {1024U * 1024U, 1024U * 1024U}, shortBudget);
    ok &= check(shortLoad.error == SoundFontLoadError::inputCaptureFailed &&
                shortLoad.captureError == InputCaptureError::sourceReadFailed,
                "short source capture fails before validation and TSF");
    ok &= check(shortBudget.snapshot().usedBytes == 0, "short capture storage reclaimed");

    Reader limitedReader{&valid};
    Sf2MemoryBudget limitedBudget(static_cast<std::uint64_t>(valid.size()) + 128U);
    const auto limited = loadSoundFont({&limitedReader, static_cast<std::int64_t>(valid.size()), &readAt},
                                       {1024U * 1024U, 1024U * 1024U}, limitedBudget);
    ok &= check(!limited.loaded() && limited.error == SoundFontLoadError::parserFailed,
                "insufficient aggregate budget rejects parser allocation") &&
              check(limitedBudget.snapshot().allocationFailures > 0,
                    "budget denial is counted") &&
              check(limitedBudget.snapshot().usedBytes == 0,
                    "failed TSF load and snapshot release all charged storage");
    return ok;
}

bool testExactStreamBounds() {
    auto bytes = validSf2();
    Reader reader{&bytes};
    Sf2MemoryBudget budget(1024U * 1024U);
    ImmutableSf2Input input;
    const auto captured = ImmutableSf2Input::capture(
        {&reader, static_cast<std::int64_t>(bytes.size()), &readAt}, bytes.size(), budget, input);
    if (!check(captured == InputCaptureError::none, "capture for adapter test")) return false;
    TsfMemoryStreamAdapter adapter(input);
    std::uint8_t first[4]{};
    bool ok = check(adapter.readExact(first, 4) == 4 && std::memcmp(first, "RIFF", 4) == 0,
                    "adapter exact read advances") &&
              check(adapter.skipExact(4) == 1 && adapter.position() == 8,
                    "adapter exact skip advances") &&
              check(adapter.readExact(first, std::numeric_limits<std::uint32_t>::max()) == 0 &&
                    adapter.failed(), "adapter rejects read beyond snapshot and latches failure") &&
              check(adapter.skipExact(0) == 0, "latched adapter failure remains failed");
    TsfMemoryStreamAdapter skipAdapter(input);
    ok &= check(skipAdapter.skipExact(std::numeric_limits<std::uint32_t>::max()) == 0 &&
                skipAdapter.failed(), "adapter rejects skip beyond snapshot");
    return ok;
}

bool testCaptureAndReservationOverflowLimits() {
    auto bytes = validSf2();
    Reader reader{&bytes};
    Sf2MemoryBudget budget(1024U * 1024U);
    ImmutableSf2Input input;
    bool ok = check(ImmutableSf2Input::capture(
                        {&reader, -1, &readAt}, 1024U * 1024U, budget, input) ==
                        InputCaptureError::invalidLength,
                    "negative input length rejected") &&
              check(ImmutableSf2Input::capture(
                        {&reader, 0, &readAt}, 1024U * 1024U, budget, input) ==
                        InputCaptureError::invalidLength,
                    "empty input length rejected") &&
              check(ImmutableSf2Input::capture(
                        {&reader, static_cast<std::int64_t>(bytes.size()), &readAt},
                        bytes.size() - 1, budget, input) == InputCaptureError::sourceLimitExceeded,
                    "caller source limit enforced before allocation");
    BudgetedBlock oversized;
    ok &= check(!BudgetedBlock::allocate(std::numeric_limits<std::size_t>::max(), budget,
                                         oversized),
                "header plus payload size overflow rejected before allocation") &&
          check(budget.snapshot().usedBytes == 0,
                "rejected length and overflow leave no budget reservation");
    return ok;
}

bool testSnapshotOutlivesSourceAndAllocationFailures() {
    auto original = validSf2();
    const std::size_t originalSize = original.size();
    Sf2MemoryBudget budget(1024U * 1024U);
    ImmutableSf2Input snapshot;
    {
        Reader reader{&original};
        const auto status = ImmutableSf2Input::capture(
            {&reader, static_cast<std::int64_t>(original.size()), &readAt},
            original.size(), budget, snapshot);
        if (!check(status == InputCaptureError::none, "snapshot acquired before source lifetime ends"))
            return false;
    }
    std::fill(original.begin(), original.end(), 0);
    const auto validation = validate(snapshot.inputSource(), {originalSize, 1024U * 1024U});
    bool ok = check(validation.accepted(), "owned snapshot validates after source context lifetime ends") &&
              check(snapshot.size() == originalSize &&
                    std::memcmp(snapshot.data(), "RIFF", 4) == 0,
                    "snapshot is immutable after external source mutation");
    snapshot = ImmutableSf2Input{};
    ok &= check(budget.snapshot().usedBytes == 0, "snapshot lifetime cleanup releases budget");

    const auto sweepBytes = validSf2();
    std::size_t injectedBudgetFailures = 0;
    std::size_t rejectedParseStages = 0;
    std::size_t successfulLimits = 0;
    for (std::uint64_t limit = sweepBytes.size() + 64; limit <= 8192; limit += 64) {
        Reader reader{&sweepBytes};
        Sf2MemoryBudget stageBudget(limit);
        auto result = loadSoundFont({&reader, static_cast<std::int64_t>(sweepBytes.size()), &readAt},
                                    {1024U * 1024U, 1024U * 1024U}, stageBudget);
        const auto snapshotStats = stageBudget.snapshot();
        if (snapshotStats.allocationFailures != 0) ++injectedBudgetFailures;
        if (result.error == SoundFontLoadError::parserFailed) ++rejectedParseStages;
        if (result.loaded()) ++successfulLimits;
        result.soundFont.reset();
        if (!check(stageBudget.snapshot().usedBytes == 0,
                   "every swept budget releases all allocations after outcome")) return false;
    }
    ok &= check(injectedBudgetFailures > 1, "budget sweep injects failures at multiple reservation stages") &&
          check(rejectedParseStages > 1, "budget sweep rejects multiple TSF partial-allocation stages") &&
          check(successfulLimits > 0, "budget sweep reaches successful parse and destruction");
    return ok;
}

} // namespace

int main() {
    bool ok = testSuccessfulImmutableLoad();
    ok &= testReallocationWithoutActiveBudget();
    ok &= testZeroByteReallocationRejected();
    ok &= testTsfAllocationOwnershipAndReallocation();
    ok &= testBudgetedBlockMoveOwnership();
    ok &= testFontDestructionAcrossBudgetScopes();
    ok &= testMoveAssignmentReleasesFontOnce();
    ok &= testSharedAggregateBudgetAcrossLiveCandidates();
    ok &= testFailuresAreTransactionalAndBudgeted();
    ok &= testExactStreamBounds();
    ok &= testCaptureAndReservationOverflowLimits();
    ok &= testSnapshotOutlivesSourceAndAllocationFailures();
    if (!ok) return 1;
    std::puts("SF2 loader boundary tests: PASS");
    return 0;
}
