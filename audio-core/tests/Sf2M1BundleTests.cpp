#include "AudioCore.hpp"
#include "Sf2FileSource.hpp"
#include "TsfInstrumentBundle.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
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
    pushName(phdr, "M1 Preset"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 1);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0);
    std::vector<std::uint8_t> inst;
    pushName(inst, "M1 Instrument"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 1); put16(ibag, 1);
    std::vector<std::uint8_t> igen; put16(igen, 53); put16(igen, 0);
    std::vector<std::uint8_t> shdr;
    pushName(shdr, "M1 Sample");
    put32(shdr, 0); put32(shdr, 4); put32(shdr, 0); put32(shdr, 4); put32(shdr, 44100);
    shdr.push_back(60); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    pushName(shdr, "EOS");
    put32(shdr, 4); put32(shdr, 4); put32(shdr, 4); put32(shdr, 4); put32(shdr, 44100);
    shdr.push_back(0); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);

    std::vector<std::uint8_t> smpl; put16(smpl, 0); put16(smpl, 1200); put16(smpl, 2200); put16(smpl, 0);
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
    explicit TempFile(const char* tag) : path_(std::string("sf2_m1_tmp_") + tag + ".sf2") {}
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

struct DestroyTracker {
    std::atomic<int> count{0};
    static void onDestroy(void* ctx) noexcept {
        static_cast<DestroyTracker*>(ctx)->count.fetch_add(1, std::memory_order_acq_rel);
    }
};

bool testValidSf2FileLoadAndCleanup() {
    TempFile file("valid");
    const auto bytes = buildValidSf2();
    if (!check(file.write(bytes), "write valid temp SF2")) {
        return false;
    }

    Sf2MemoryBudget budget(1024U * 1024U);
    auto result = loadSoundFontFromFile(file.path(), {1024U * 1024U, 1024U * 1024U}, budget);
    bool ok = check(result.loaded(), "valid SF2 file loads") &&
              check(result.fileError == FileSourceError::none, "no file error") &&
              check(result.loadResult.soundFont.presetCount() == 1, "preset count is 1") &&
              check(result.loadResult.soundFont.presetIndex(0, 0) == 0, "preset index lookup") &&
              check(budget.snapshot().usedBytes > 0U, "budget charges loaded TSF bytes");
    result.loadResult.soundFont.reset();
    ok = ok && check(budget.snapshot().usedBytes == 0U, "budget returns to zero after reset");
    return ok;
}

bool testMissingEmptyOversizedAndInvalidPolicy() {
    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};

    // Empty path
    auto rEmptyPath = loadSoundFontFromFile("", policy, budget);
    bool ok = check(!rEmptyPath.loaded() && rEmptyPath.fileError == FileSourceError::invalidPath,
                    "empty path rejected");

    // Missing file
    auto rMissing = loadSoundFontFromFile("definitely_missing_sf2_file_m1.sf2", policy, budget);
    ok = ok && check(!rMissing.loaded() && rMissing.fileError == FileSourceError::openFailed,
                     "missing file rejected");

    // Zero-length file
    TempFile zeroFile("zero");
    ok = ok && check(zeroFile.write({}), "write zero-length temp file");
    auto rZero = loadSoundFontFromFile(zeroFile.path(), policy, budget);
    ok = ok && check(!rZero.loaded() && rZero.fileError == FileSourceError::emptyFile,
                     "zero-length file rejected before allocation");

    // Oversized file
    TempFile validFile("oversized");
    const auto bytes = buildValidSf2();
    ok = ok && check(validFile.write(bytes), "write temp SF2 for oversize test");
    const ValidationPolicy tinyPolicy{bytes.size() - 1U, 1024U * 1024U};
    auto rOver = loadSoundFontFromFile(validFile.path(), tinyPolicy, budget);
    ok = ok && check(!rOver.loaded() && rOver.fileError == FileSourceError::fileTooLarge,
                     "oversized file rejected before allocation");

    // Invalid policy (0 maxSourceBytes)
    auto rBadPolicy = loadSoundFontFromFile(validFile.path(), {0U, 1024U}, budget);
    ok = ok && check(!rBadPolicy.loaded() && rBadPolicy.fileError == FileSourceError::invalidPolicy,
                     "zero maxSourceBytes rejected");

    // Invalid budget
    Sf2MemoryBudget invalidBudget;
    auto rBadBudget = loadSoundFontFromFile(validFile.path(), policy, invalidBudget);
    ok = ok && check(!rBadBudget.loaded() && rBadBudget.loadResult.error == SoundFontLoadError::invalidBudget,
                     "invalid budget rejected");

    ok = ok && check(budget.snapshot().usedBytes == 0U && budget.snapshot().peakBytes == 0U,
                     "zero bytes charged across all pre-allocation rejections");
    return ok;
}

bool testTruncatedAndInvalidSf2AndBudgetExhaustion() {
    Sf2MemoryBudget budget(1024U * 1024U);
    const ValidationPolicy policy{1024U * 1024U, 1024U * 1024U};

    // Invalid RIFF bytes
    TempFile badFile("bad");
    const std::vector<std::uint8_t> junk{'N', 'O', 'P', 'E', 1, 2, 3, 4, 5, 6, 7, 8};
    bool ok = check(badFile.write(junk), "write invalid SF2 temp file");
    auto rBad = loadSoundFontFromFile(badFile.path(), policy, budget);
    ok = ok && check(!rBad.loaded() && rBad.loadResult.error == SoundFontLoadError::validationFailed,
                     "invalid RIFF rejected by validator") &&
               check(budget.snapshot().usedBytes == 0U, "budget released after invalid RIFF");

    // Truncated valid SF2
    auto truncated = buildValidSf2();
    truncated.resize(truncated.size() / 2U);
    TempFile truncFile("trunc");
    ok = ok && check(truncFile.write(truncated), "write truncated temp SF2");
    auto rTrunc = loadSoundFontFromFile(truncFile.path(), policy, budget);
    ok = ok && check(!rTrunc.loaded() && rTrunc.loadResult.error == SoundFontLoadError::validationFailed,
                     "truncated SF2 rejected by validator") &&
               check(budget.snapshot().usedBytes == 0U, "budget released after truncated SF2");

    // Short / out-of-range read directly on Sf2FileSource
    TempFile validFile("shortread");
    const auto validBytes = buildValidSf2();
    ok = ok && check(validFile.write(validBytes), "write valid SF2 for read overrun test");
    Sf2FileSource src;
    ok = ok && check(Sf2FileSource::open(validFile.path(), 1024U * 1024U, src) == FileSourceError::none,
                     "open valid SF2 file source");
    std::array<std::uint8_t, 16> buf{};
    const InputSource view = src.inputSource();
    const std::size_t overrun = view.readAt(view.context, static_cast<std::uint64_t>(validBytes.size() - 4U), buf.data(), 16U);
    ok = ok && check(overrun == 0U && src.failed(), "overrun read fails and latches sticky flag");
    const std::size_t afterFail = view.readAt(view.context, 0U, buf.data(), 4U);
    ok = ok && check(afterFail == 0U, "subsequent read after failure returns 0");

    // Memory-budget exhaustion
    Sf2MemoryBudget tightBudget(validBytes.size() / 2U);
    auto rOom = loadSoundFontFromFile(validFile.path(), policy, tightBudget);
    ok = ok && check(!rOom.loaded() && rOom.loadResult.error == SoundFontLoadError::inputCaptureFailed,
                     "budget exhaustion rejected cleanly") &&
               check(tightBudget.snapshot().usedBytes == 0U, "tight budget returns to zero after failure");

    return ok;
}

bool testFileChangedDetection() {
    TempFile file("changed");
    const auto validBytes = buildValidSf2();
    bool ok = check(file.write(validBytes), "write temp SF2 for change test");

    Sf2FileSource src;
    ok = ok && check(Sf2FileSource::open(file.path(), 1024U * 1024U, src) == FileSourceError::none,
                     "open source before modification");
    ok = ok && check(src.checkUnchanged(), "unchanged before modification");

    // Append bytes to simulate concurrent modification
    std::FILE* f = std::fopen(file.path().c_str(), "ab");
    if (f != nullptr) {
        const std::uint8_t extra[4]{1, 2, 3, 4};
        std::fwrite(extra, 1U, 4U, f);
        std::fclose(f);
    }
    ok = ok && check(!src.checkUnchanged() && src.lastError() == FileSourceError::fileChangedDuringRead,
                     "file length change detected and latched");
    return ok;
}

bool testBundleOwnershipAndAudioCoreLifecycle() {
    TempFile file("bundle");
    const auto bytes = buildValidSf2();
    bool ok = check(file.write(bytes), "write temp SF2 for bundle test");

    Sf2MemoryBudget budget(1024U * 1024U);
    auto loaded1 = loadSoundFontFromFile(file.path(), {1024U * 1024U, 1024U * 1024U}, budget);
    auto loaded2 = loadSoundFontFromFile(file.path(), {1024U * 1024U, 1024U * 1024U}, budget);
    ok = ok && check(loaded1.loaded() && loaded2.loaded(), "two SF2 files loaded for swap test");

    const std::uint64_t usedBoth = budget.snapshot().usedBytes;
    ok = ok && check(usedBoth > 0U, "budget tracks both loaded fonts");

    // Invalid font rejected
    LoadedSoundFont emptyFont;
    auto badBundle = wrapLoadedSoundFontInBundle(emptyFont, 0U);
    ok = ok && check(!badBundle, "invalid LoadedSoundFont rejected by wrapper");

    DestroyTracker tracker1;
    DestroyTracker tracker2;
    auto bundle1 = wrapLoadedSoundFontInBundle(
        loaded1.loadResult.soundFont, static_cast<std::size_t>(usedBoth / 2U), &DestroyTracker::onDestroy, &tracker1);
    auto bundle2 = wrapLoadedSoundFontInBundle(
        loaded2.loadResult.soundFont, static_cast<std::size_t>(usedBoth / 2U), &DestroyTracker::onDestroy, &tracker2);

    ok = ok && check(bundle1 != nullptr && !loaded1.loadResult.soundFont.valid(), "bundle1 took ownership");
    ok = ok && check(bundle2 != nullptr && !loaded2.loadResult.soundFont.valid(), "bundle2 took ownership");
    ok = ok && check(inspectTsfInstrumentBundle(bundle1.get())->soundFont().presetCount() == 1,
                     "wrapped TSF remains valid and readable");
    ok = ok && check(budget.snapshot().usedBytes == usedBoth, "no premature sample release on wrap");

    {
        AudioCore core({48000.0, 2U, 256U});
        ok = ok && check(core.publishInstrument(bundle1), "publish bundle1");
        ok = ok && check(bundle1 == nullptr, "core took bundle1 ownership");

        std::array<float, 64> outL{};
        std::array<float, 64> outR{};
        const uint64_t gen = core.beginSession();
        ok = ok && check(core.enterCallback(gen), "enter callback 1");
        core.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
        core.leaveCallback();
        ok = ok && check(tracker1.count.load() == 0 && budget.snapshot().usedBytes == usedBoth,
                         "bundle1 alive after adoption on render thread");

        // Publish bundle2 -> replaces bundle1 and queues bundle1 for retirement
        ok = ok && check(core.publishInstrument(bundle2), "publish bundle2");
        ok = ok && check(core.enterCallback(gen), "enter callback 2");
        core.render(outL.data(), outR.data(), 64U, 48000.0, 0U, false);
        core.leaveCallback();
        // MUST NOT be freed on render thread!
        ok = ok && check(tracker1.count.load() == 0, "bundle1 NOT destroyed on render thread");
        ok = ok && check(tracker2.count.load() == 0, "bundle2 alive as active");
        ok = ok && check(budget.snapshot().usedBytes == usedBoth, "sample memory still live until control GC");

        // Control-thread retirement collection frees bundle1 exactly once
        ok = ok && check(core.collectRetiredInstrument(), "collect retired bundle1");
        ok = ok && check(tracker1.count.load() == 1, "bundle1 destroyed exactly once on control thread");
        ok = ok && check(tracker2.count.load() == 0, "bundle2 still alive");
        ok = ok && check(budget.snapshot().usedBytes > 0U && budget.snapshot().usedBytes < usedBoth,
                         "budget released only bundle1 bytes");

        // Quiescent shutdown destroys bundle2 exactly once
        core.beginStop();
        ok = ok && check(core.shutdown(), "shutdown succeeds after quiescence");
    }

    ok = ok && check(tracker1.count.load() == 1 && tracker2.count.load() == 1,
                     "both bundles destroyed exactly once");
    ok = ok && check(budget.snapshot().usedBytes == 0U,
                     "budget returns to zero after both bundles retired/shutdown");
    return ok;
}

bool testInspectTsfInstrumentBundleTypeSafety() {
    bool ok = check(inspectTsfInstrumentBundle(nullptr) == nullptr, "null bundle rejected");

    auto emptyBundle = InstrumentBundle::create(nullptr, 0U, nullptr);
    ok = ok && check(emptyBundle != nullptr, "empty bundle created");
    ok = ok && check(inspectTsfInstrumentBundle(emptyBundle.get()) == nullptr,
                     "null-payload bundle rejected");

    static std::atomic<int> foreignDestroyed{0};
    foreignDestroyed.store(0);
    struct ForeignPayload {
        int tag{0x5A5A5A5A};
    };
    auto* foreignRaw = new ForeignPayload{};
    auto foreignDestroy = [](void* p) noexcept {
        delete static_cast<ForeignPayload*>(p);
        foreignDestroyed.fetch_add(1);
    };
    auto foreignBundle = InstrumentBundle::create(foreignRaw, sizeof(ForeignPayload), foreignDestroy);
    ok = ok && check(foreignBundle != nullptr, "foreign bundle created");
    ok = ok && check(inspectTsfInstrumentBundle(foreignBundle.get()) == nullptr,
                     "foreign bundle rejected by destroyer identity check");
    foreignBundle.reset();
    ok = ok && check(foreignDestroyed.load() == 1, "foreign bundle destroyed cleanly");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = testValidSf2FileLoadAndCleanup() && ok;
    ok = testMissingEmptyOversizedAndInvalidPolicy() && ok;
    ok = testTruncatedAndInvalidSf2AndBudgetExhaustion() && ok;
    ok = testFileChangedDetection() && ok;
    ok = testBundleOwnershipAndAudioCoreLifecycle() && ok;
    ok = testInspectTsfInstrumentBundleTypeSafety() && ok;
    if (!ok) {
        std::fprintf(stderr, "sf2_m1_bundle_tests: FAILED\n");
        return 1;
    }
    std::printf("All 6 sf2_m1_bundle_tests passed.\n");
    return 0;
}
