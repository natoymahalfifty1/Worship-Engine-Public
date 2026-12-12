#include "TsfAuditAllocator.hpp"

#include <tsf.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

constexpr std::size_t kMaxTrackedAllocations = 65536;

struct TrackedAllocation {
    void* pointer{nullptr};
    bool live{false};
};

std::array<TrackedAllocation, kMaxTrackedAllocations> g_allocations{};
inpraise::tsf_audit::AllocationSnapshot g_stats{};
std::size_t g_failOnCall = 0;
std::size_t g_rejectRequestsAbove = static_cast<std::size_t>(-1);

void trackAllocation(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    for (auto& entry : g_allocations) {
        if (!entry.live) {
            entry.pointer = pointer;
            entry.live = true;
            ++g_stats.liveAllocations;
            return;
        }
    }
    ++g_stats.invalidFrees; // Reuse the diagnostic counter for tracker exhaustion.
}

TrackedAllocation* findLive(void* pointer) noexcept {
    for (auto it = g_allocations.rbegin(); it != g_allocations.rend(); ++it) {
        if (it->live && it->pointer == pointer) {
            return &*it;
        }
    }
    return nullptr;
}

bool shouldFail(std::size_t requestedBytes) noexcept {
    ++g_stats.allocatorCalls;
    return (g_failOnCall != 0 && g_stats.allocatorCalls == g_failOnCall) ||
           requestedBytes > g_rejectRequestsAbove;
}

void appendU16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
}

void appendU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
}

void appendFourCC(std::vector<std::uint8_t>& out, const char* id) {
    out.insert(out.end(), id, id + 4);
}

void appendChunk(std::vector<std::uint8_t>& out, const char* id,
                 const std::vector<std::uint8_t>& data) {
    appendFourCC(out, id);
    appendU32(out, static_cast<std::uint32_t>(data.size()));
    out.insert(out.end(), data.begin(), data.end());
    if ((data.size() & 1U) != 0U) {
        out.push_back(0);
    }
}

void appendName(std::vector<std::uint8_t>& out, const char* name) {
    const std::size_t length = std::min<std::size_t>(std::strlen(name), 19U);
    out.insert(out.end(), name, name + length);
    out.resize(out.size() + (20U - length), 0);
}

std::vector<std::uint8_t> makePhdr() {
    std::vector<std::uint8_t> data;
    appendName(data, "Audit Preset");
    appendU16(data, 0); appendU16(data, 0); appendU16(data, 0);
    appendU32(data, 0); appendU32(data, 0); appendU32(data, 0);
    appendName(data, "EOP");
    appendU16(data, 0); appendU16(data, 0); appendU16(data, 1);
    appendU32(data, 0); appendU32(data, 0); appendU32(data, 0);
    return data;
}

std::vector<std::uint8_t> makeInst() {
    std::vector<std::uint8_t> data;
    appendName(data, "Audit Instrument"); appendU16(data, 0);
    appendName(data, "EOI"); appendU16(data, 1);
    return data;
}

std::vector<std::uint8_t> makeShdr() {
    std::vector<std::uint8_t> data;
    appendName(data, "Audit Sample");
    appendU32(data, 0); appendU32(data, 4); appendU32(data, 0); appendU32(data, 4);
    appendU32(data, 44100); data.push_back(60); data.push_back(0);
    appendU16(data, 0); appendU16(data, 1);
    appendName(data, "EOS");
    appendU32(data, 4); appendU32(data, 4); appendU32(data, 4); appendU32(data, 4);
    appendU32(data, 44100); data.push_back(0); data.push_back(0);
    appendU16(data, 0); appendU16(data, 1);
    return data;
}

std::vector<std::uint8_t> makeMinimalSf2(bool omitPmod = false, bool includeJunk = false,
                                         bool emptyPhdr = false, bool truncatePhdr = false,
                                         bool truncateInst = false, bool truncateShdr = false) {
    std::vector<std::uint8_t> pdta;
    appendFourCC(pdta, "pdta");
    auto phdrData = emptyPhdr ? std::vector<std::uint8_t>{} : makePhdr();
    if (truncatePhdr && !phdrData.empty()) phdrData.pop_back();
    appendChunk(pdta, "phdr", phdrData);

    std::vector<std::uint8_t> pbag;
    appendU16(pbag, 0); appendU16(pbag, 0);
    appendU16(pbag, 1); appendU16(pbag, 1);
    appendChunk(pdta, "pbag", pbag);

    if (!omitPmod) {
        appendChunk(pdta, "pmod", std::vector<std::uint8_t>(10, 0));
    }
    std::vector<std::uint8_t> pgen;
    appendU16(pgen, 41); appendU16(pgen, 0); // instrument = 0
    appendChunk(pdta, "pgen", pgen);
    auto instData = makeInst();
    if (truncateInst) instData.pop_back();
    appendChunk(pdta, "inst", instData);

    std::vector<std::uint8_t> ibag;
    appendU16(ibag, 0); appendU16(ibag, 0);
    appendU16(ibag, 1); appendU16(ibag, 1);
    appendChunk(pdta, "ibag", ibag);
    appendChunk(pdta, "imod", std::vector<std::uint8_t>(10, 0));

    std::vector<std::uint8_t> igen;
    appendU16(igen, 53); appendU16(igen, 0); // sampleID = 0
    appendChunk(pdta, "igen", igen);
    auto shdrData = makeShdr();
    if (truncateShdr) shdrData.pop_back();
    appendChunk(pdta, "shdr", shdrData);
    if (includeJunk) {
        appendChunk(pdta, "JUNK", std::vector<std::uint8_t>{1, 2, 3, 4});
    }

    std::vector<std::uint8_t> sdta;
    appendFourCC(sdta, "sdta");
    if (includeJunk) {
        appendChunk(sdta, "JUNK", std::vector<std::uint8_t>{1, 2, 3, 4});
    }
    std::vector<std::uint8_t> samples;
    for (std::int16_t sample : {0, 1000, -1000, 0}) {
        appendU16(samples, static_cast<std::uint16_t>(sample));
    }
    appendChunk(sdta, "smpl", samples);

    std::vector<std::uint8_t> riffPayload;
    appendFourCC(riffPayload, "sfbk");
    appendChunk(riffPayload, "LIST", sdta);
    appendChunk(riffPayload, "LIST", pdta);
    if (includeJunk) {
        appendChunk(riffPayload, "JUNK", std::vector<std::uint8_t>{1, 2, 3, 4});
    }

    std::vector<std::uint8_t> result;
    appendFourCC(result, "RIFF");
    appendU32(result, static_cast<std::uint32_t>(riffPayload.size()));
    result.insert(result.end(), riffPayload.begin(), riffPayload.end());
    return result;
}

std::size_t findFourCC(const std::vector<std::uint8_t>& bytes, const char* id) {
    for (std::size_t i = 0; i + 4U <= bytes.size(); ++i) {
        if (std::memcmp(bytes.data() + i, id, 4) == 0) {
            return i;
        }
    }
    return bytes.size();
}

std::uint32_t readU32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

void writeU32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned int shift = 0; shift != 32; shift += 8) {
        bytes[offset + shift / 8U] = static_cast<std::uint8_t>((value >> shift) & 0xffU);
    }
}

struct MemoryStream {
    const std::vector<std::uint8_t>* bytes{nullptr};
    std::size_t position{0};
    std::size_t readCalls{0};
    std::size_t shortReadAt{0};
    std::size_t failReadAt{0};
    std::size_t failSkipAt{0};
    std::size_t skipCalls{0};
    std::size_t readCallsAtFailedSkip{0};
    std::size_t samplePayloadOffset{std::numeric_limits<std::size_t>::max()};
    std::size_t samplePayloadReadCall{0};
};

int streamRead(void* context, void* destination, unsigned int size) {
    auto& stream = *static_cast<MemoryStream*>(context);
    ++stream.readCalls;
    if (stream.position == stream.samplePayloadOffset) {
        stream.samplePayloadReadCall = stream.readCalls;
    }
    if (stream.failReadAt != 0 && stream.readCalls == stream.failReadAt) {
        return 0;
    }
    const std::size_t available = stream.bytes->size() - stream.position;
    std::size_t count = std::min<std::size_t>(size, available);
    if (stream.shortReadAt != 0 && stream.readCalls == stream.shortReadAt && count > 0) {
        --count;
        std::memset(destination, 0, size);
    }
    if (count != 0) {
        std::memcpy(destination, stream.bytes->data() + stream.position, count);
    }
    stream.position += count;
    return static_cast<int>(count);
}

int streamSkip(void* context, unsigned int count) {
    auto& stream = *static_cast<MemoryStream*>(context);
    ++stream.skipCalls;
    if ((stream.failSkipAt != 0 && stream.skipCalls == stream.failSkipAt) ||
        count > stream.bytes->size() - stream.position) {
        if (stream.failSkipAt != 0 && stream.skipCalls == stream.failSkipAt) {
            stream.readCallsAtFailedSkip = stream.readCalls;
        }
        return 0;
    }
    stream.position += count;
    return 1;
}

bool require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

bool requireCleanAllocator(const char* label) {
    const auto stats = inpraise::tsf_audit::snapshot();
    if (stats.liveAllocations != 0 || stats.invalidFrees != 0 || stats.doubleFrees != 0) {
        std::fprintf(stderr,
                     "FAIL: %s allocator state: calls=%zu live=%zu invalid=%zu double=%zu\n",
                     label, stats.allocatorCalls, stats.liveAllocations,
                     stats.invalidFrees, stats.doubleFrees);
        return false;
    }
    return true;
}

bool testValidFixtureAndClose(const std::vector<std::uint8_t>& valid) {
    inpraise::tsf_audit::reset();
    tsf* font = tsf_load_memory(valid.data(), static_cast<int>(valid.size()));
    bool ok = require(font != nullptr, "minimal generated SF2 should load");
    if (font) {
        ok &= require(tsf_get_presetindex(font, 0, 0) == 0,
                      "minimal SF2 should expose bank 0 preset 0");
        tsf_close(font);
    }
    ok &= requireCleanAllocator("valid-load/close");
    const auto stats = inpraise::tsf_audit::snapshot();
    std::printf("valid fixture: result=%s allocator_calls=%zu realloc_calls=%zu\n",
                font ? "loaded" : "null", stats.allocatorCalls, stats.reallocCalls);
    return ok;
}

bool testMalformedFixture(const char* name, const std::vector<std::uint8_t>& bytes) {
    inpraise::tsf_audit::reset();
    tsf* font = tsf_load_memory(bytes.empty() ? nullptr : bytes.data(),
                               static_cast<int>(bytes.size()));
    const bool rejected = font == nullptr;
    if (font) {
        tsf_close(font);
    }
    bool ok = require(rejected, name) && requireCleanAllocator(name);
    const auto stats = inpraise::tsf_audit::snapshot();
    std::printf("malformed %-25s result=%s allocations=%zu live=%zu\n", name,
                font ? "loaded" : "null", stats.allocatorCalls, stats.liveAllocations);
    return ok;
}

bool testObservedTruncation(const char* name, const std::vector<std::uint8_t>& bytes) {
    inpraise::tsf_audit::reset();
    tsf* font = tsf_load_memory(bytes.data(), static_cast<int>(bytes.size()));
    const bool accepted = font != nullptr;
    if (font) tsf_close(font);
    const bool clean = requireCleanAllocator(name);
    std::printf("truncation %-25s result=%s allocations=%zu live=%zu\n", name,
                accepted ? "loaded" : "null",
                inpraise::tsf_audit::snapshot().allocatorCalls,
                inpraise::tsf_audit::snapshot().liveAllocations);
    // TSF's documented stream API returns a byte count; this observation is
    // intentionally informational because this version does not define a
    // strict malformed-file result for every partial read.
    return clean;
}

bool testStreamFailures(const std::vector<std::uint8_t>& valid) {
    bool ok = true;
    inpraise::tsf_audit::reset();
    MemoryStream failed{&valid};
    failed.failReadAt = 1;
    tsf_stream stream{&failed, &streamRead, &streamSkip};
    tsf* font = tsf_load(&stream);
    ok &= require(font == nullptr, "stream read failure at RIFF header must reject");
    if (font) tsf_close(font);
    ok &= requireCleanAllocator("stream-read-failure");

    inpraise::tsf_audit::reset();
    MemoryStream countReads{&valid};
    const std::size_t smpl = findFourCC(valid, "smpl");
    countReads.samplePayloadOffset = smpl + 8U;
    tsf_stream countStream{&countReads, &streamRead, &streamSkip};
    font = tsf_load(&countStream);
    if (font) tsf_close(font);
    const std::size_t totalReadCalls = countReads.readCalls;
    const std::size_t sampleReadCall = countReads.samplePayloadReadCall;
    ok &= requireCleanAllocator("stream-call-count");
    bool observedShortReadAcceptance = false;
    std::vector<std::size_t> acceptedShortReadCalls;
    for (std::size_t call = 1; call <= totalReadCalls; ++call) {
        inpraise::tsf_audit::reset();
        MemoryStream shortRead{&valid};
        shortRead.shortReadAt = call;
        tsf_stream shortStreamAtCall{&shortRead, &streamRead, &streamSkip};
        font = tsf_load(&shortStreamAtCall);
        if (font) {
            observedShortReadAcceptance = true;
            acceptedShortReadCalls.push_back(call);
            tsf_close(font);
        }
        ok &= requireCleanAllocator("short-read-stream");
    }
    std::printf("short-read callbacks: calls_tested=%zu accepted_any=%s\n",
                totalReadCalls, observedShortReadAcceptance ? "yes" : "no");
    std::printf("accepted short-read callback indices:");
    for (const auto call : acceptedShortReadCalls) std::printf(" %zu", call);
    std::printf("\n");
    inpraise::tsf_audit::reset();
    MemoryStream shortSample{&valid};
    shortSample.samplePayloadOffset = smpl + 8U;
    shortSample.shortReadAt = sampleReadCall;
    tsf_stream shortSampleStream{&shortSample, &streamRead, &streamSkip};
    font = tsf_load(&shortSampleStream);
    const bool sampleShortAccepted = font != nullptr;
    if (font) tsf_close(font);
    ok &= requireCleanAllocator("short-sample-payload-read");
    std::printf("sample payload short-read call=%zu result=%s\n", sampleReadCall,
                sampleShortAccepted ? "loaded" : "null");
    // The pinned parser's callback contract documents a byte count but its
    // internal field readers only test nonzero. Acceptance is recorded as a
    // limitation rather than treated as evidence of malformed-file safety.
    return ok;
}

bool testStreamReadFailurePoints(const std::vector<std::uint8_t>& valid) {
    inpraise::tsf_audit::reset();
    MemoryStream baseline{&valid};
    tsf_stream baselineStream{&baseline, &streamRead, &streamSkip};
    tsf* font = tsf_load(&baselineStream);
    if (font) tsf_close(font);
    const std::size_t calls = baseline.readCalls;
    if (!requireCleanAllocator("read-failure-baseline")) return false;

    bool ok = true;
    std::size_t acceptedFailures = 0;
    std::vector<std::size_t> acceptedFailurePoints;
    for (std::size_t failAt = 1; failAt <= calls; ++failAt) {
        inpraise::tsf_audit::reset();
        MemoryStream input{&valid};
        input.failReadAt = failAt;
        tsf_stream inputStream{&input, &streamRead, &streamSkip};
        font = tsf_load(&inputStream);
        if (font) {
            ++acceptedFailures;
            acceptedFailurePoints.push_back(failAt);
            tsf_close(font);
        }
        ok &= requireCleanAllocator("injected-stream-read-failure");
    }
    std::printf("stream read failures: callback_points=%zu accepted=%zu\n",
                calls, acceptedFailures);
    std::printf("accepted read-failure indices:");
    for (const auto call : acceptedFailurePoints) std::printf(" %zu", call);
    std::printf("\n");
    return ok;
}

bool testOversizedDeclaredChunk() {
    // A tiny input advertises a large, record-aligned phdr chunk. Inject
    // failure before the requested storage reaches the process allocator.
    constexpr std::uint32_t kPhdrSize = 0xfffff000U - (0xfffff000U % 38U);
    const std::uint32_t listSize = 4U + 8U + kPhdrSize;
    const std::uint32_t riffSize = 4U + 8U + listSize;
    std::vector<std::uint8_t> bytes;
    appendFourCC(bytes, "RIFF"); appendU32(bytes, riffSize);
    appendFourCC(bytes, "sfbk"); appendFourCC(bytes, "LIST");
    appendU32(bytes, listSize); appendFourCC(bytes, "pdta");
    appendFourCC(bytes, "phdr"); appendU32(bytes, kPhdrSize);

    inpraise::tsf_audit::reset(1);
    tsf* font = tsf_load_memory(bytes.data(), static_cast<int>(bytes.size()));
    if (font) tsf_close(font);
    const auto stats = inpraise::tsf_audit::snapshot();
    std::printf("oversized declared phdr: result=%s first_request=%zu bytes\n",
                font ? "loaded" : "null", stats.largestRequestBytes);
    return require(font == nullptr, "injected failure should reject oversized declared chunk") &&
           require(stats.largestRequestBytes > UINT32_MAX,
                   "large chunk allocation request should be recorded without allocation") &&
           requireCleanAllocator("oversized-declared-chunk");
}

bool testEmptyPresetTable() {
    const auto bytes = makeMinimalSf2(false, false, true);
    inpraise::tsf_audit::reset(0, 1024U * 1024U);
    tsf* font = tsf_load_memory(bytes.data(), static_cast<int>(bytes.size()));
    if (font) tsf_close(font);
    const auto stats = inpraise::tsf_audit::snapshot();
    std::printf("empty preset table: result=%s largest_request=%zu bytes\n",
                font ? "loaded" : "null", stats.largestRequestBytes);
    return require(font == nullptr, "empty preset table should not produce a font") &&
           require(stats.largestRequestBytes > 1024U * 1024U,
                   "empty preset table should exercise oversized derived allocation") &&
           requireCleanAllocator("empty-preset-table");
}

bool testMissingFilename() {
    constexpr const char* missingPath = "__inpr_task011g_missing_soundfont_0f92a1.sf2";
    if (std::FILE* existing = std::fopen(missingPath, "rb")) {
        std::fclose(existing);
        return require(false, "audit missing-file fixture path must not already exist");
    }
    inpraise::tsf_audit::reset();
    tsf* font = tsf_load_filename(missingPath);
    const bool rejected = font == nullptr;
    if (font) tsf_close(font);
    const bool clean = requireCleanAllocator("missing-filename");
    return require(rejected, "nonexistent filename should return null") && clean;
}

bool testSkipFailure() {
    const auto withUnknownChunk = makeMinimalSf2(false, true);
    // Well-framed unknown chunks exercise all three call sites. The pinned
    // source is patched so each failed skip enters common cleanup immediately.
    inpraise::tsf_audit::reset();
    MemoryStream baseline{&withUnknownChunk};
    tsf_stream baselineStream{&baseline, &streamRead, &streamSkip};
    tsf* font = tsf_load(&baselineStream);
    const std::size_t skipCalls = baseline.skipCalls;
    if (font) tsf_close(font);
    bool ok = require(skipCalls == 3,
                      "unknown chunks exercise pdta, sdta, and top-level skip sites");
    ok &= requireCleanAllocator("skip-baseline");

    for (std::size_t failAt = 1; failAt <= skipCalls; ++failAt) {
        inpraise::tsf_audit::reset();
        MemoryStream input{&withUnknownChunk};
        input.failSkipAt = failAt;
        tsf_stream inputStream{&input, &streamRead, &streamSkip};
        font = tsf_load(&inputStream);
        const bool rejected = font == nullptr;
        if (font) tsf_close(font);
        std::printf("stream skip failure %zu/%zu: result=%s reads_after_failure=%zu\n", failAt,
                    skipCalls, rejected ? "null" : "loaded",
                    input.readCalls - input.readCallsAtFailedSkip);
        ok &= require(rejected, "failed stream skip returns an explicit TSF load failure");
        ok &= require(input.skipCalls == failAt,
                      "parser performs no skips after failed skip");
        ok &= require(input.readCalls == input.readCallsAtFailedSkip,
                      "parser performs no reads after failed skip");
        ok &= requireCleanAllocator("injected-stream-skip-failure");
    }
    return ok;
}

bool testAllocationFailures(const std::vector<std::uint8_t>& valid) {
    inpraise::tsf_audit::reset();
    tsf* font = tsf_load_memory(valid.data(), static_cast<int>(valid.size()));
    if (!font) return require(false, "baseline allocation-count parse should succeed");
    tsf_close(font);
    const std::size_t allocationCalls = inpraise::tsf_audit::snapshot().allocatorCalls;
    if (!requireCleanAllocator("allocation-baseline")) return false;

    bool ok = true;
    for (std::size_t failAt = 1; failAt <= allocationCalls; ++failAt) {
        inpraise::tsf_audit::reset(failAt);
        font = tsf_load_memory(valid.data(), static_cast<int>(valid.size()));
        const bool rejected = font == nullptr;
        if (font) tsf_close(font);
        if (!rejected) {
            std::fprintf(stderr, "allocation failure %zu/%zu was not rejected\n",
                         failAt, allocationCalls);
            ok = false;
        }
        if (!requireCleanAllocator("injected-allocation-failure")) ok = false;
    }
    std::printf("allocation injection: failure points tested=%zu\n", allocationCalls);
    return ok;
}

bool testNegativeMemoryLength(const std::vector<std::uint8_t>& valid) {
    inpraise::tsf_audit::reset();
    tsf* font = tsf_load_memory(valid.data(), -1);
    const bool accepted = font != nullptr;
    if (font) tsf_close(font);
    const bool clean = requireCleanAllocator("negative-memory-length");
    std::printf("tsf_load_memory(size=-1): result=%s\n", accepted ? "loaded" : "null");
    // This is an observed precondition limitation. It is not made a test
    // failure unless invalid input causes resource corruption.
    return clean;
}

} // namespace

namespace inpraise::tsf_audit {

void reset(std::size_t failOnCall, std::size_t rejectRequestsAbove) noexcept {
    g_allocations.fill({});
    g_stats = {};
    g_failOnCall = failOnCall;
    g_rejectRequestsAbove = rejectRequestsAbove;
}

AllocationSnapshot snapshot() noexcept { return g_stats; }

} // namespace inpraise::tsf_audit

void* inpraise_tsf_audit_malloc(std::size_t size) noexcept {
    ++g_stats.mallocCalls;
    g_stats.largestRequestBytes = std::max(g_stats.largestRequestBytes, size);
    if (shouldFail(size)) return nullptr;
    // Model an implementation where malloc(0) returns a freeable unique
    // pointer, so zero-record malformed tables reach later parser code.
    void* pointer = std::malloc(size == 0 ? 1 : size);
    if (pointer) {
        std::memset(pointer, 0xA5, size);
        trackAllocation(pointer);
    }
    return pointer;
}

void* inpraise_tsf_audit_realloc(void* pointer, std::size_t size) noexcept {
    ++g_stats.reallocCalls;
    g_stats.largestRequestBytes = std::max(g_stats.largestRequestBytes, size);
    if (shouldFail(size)) return nullptr;
    TrackedAllocation* old = pointer ? findLive(pointer) : nullptr;
    if (pointer && !old) {
        ++g_stats.invalidFrees;
        return nullptr;
    }
    void* replacement = std::realloc(pointer, size);
    if (!replacement) return nullptr;
    if (old) {
        old->live = false;
        --g_stats.liveAllocations;
    }
    trackAllocation(replacement);
    return replacement;
}

void inpraise_tsf_audit_free(void* pointer) noexcept {
    ++g_stats.freeCalls;
    if (!pointer) return;
    if (TrackedAllocation* allocation = findLive(pointer)) {
        allocation->live = false;
        --g_stats.liveAllocations;
        std::free(pointer);
        return;
    }
    for (const auto& entry : g_allocations) {
        if (entry.pointer == pointer) {
            ++g_stats.doubleFrees;
            return;
        }
    }
    ++g_stats.invalidFrees;
}

int main() {
    const auto valid = makeMinimalSf2();
    bool ok = testValidFixtureAndClose(valid);

    ok &= testMalformedFixture("empty input", {});
    ok &= testMalformedFixture("truncated RIFF header",
                               std::vector<std::uint8_t>{'R', 'I', 'F', 'F', 4});
    ok &= testMalformedFixture("unsupported RIFF form",
                               std::vector<std::uint8_t>{'R', 'I', 'F', 'F', 4, 0, 0, 0,
                                                         'n', 'o', 'p', 'e'});

    auto invalidRootLength = valid;
    writeU32(invalidRootLength, 4, std::numeric_limits<std::uint32_t>::max());
    ok &= testObservedTruncation("oversized root declaration", invalidRootLength);

    auto invalidPhdrLength = valid;
    const std::size_t phdr = findFourCC(invalidPhdrLength, "phdr");
    writeU32(invalidPhdrLength, phdr + 4U, readU32(invalidPhdrLength, phdr + 4U) - 1U);
    ok &= testMalformedFixture("invalid preset chunk length", invalidPhdrLength);
    ok &= testMalformedFixture("truncated preset records",
                               makeMinimalSf2(false, false, false, true));
    ok &= testMalformedFixture("truncated instrument records",
                               makeMinimalSf2(false, false, false, false, true));
    ok &= testMalformedFixture("truncated sample headers",
                               makeMinimalSf2(false, false, false, false, false, true));

    const auto missingHydra = makeMinimalSf2(true);
    ok &= testMalformedFixture("missing required pmod", missingHydra);

    auto truncatedSample = valid;
    const std::size_t smpl = findFourCC(truncatedSample, "smpl");
    truncatedSample.resize(smpl + 8U + 3U); // declared smpl payload remains 8 bytes
    ok &= testObservedTruncation("truncated sample data", truncatedSample);

    ok &= testStreamFailures(valid);
    ok &= testStreamReadFailurePoints(valid);
    ok &= testSkipFailure();
    ok &= testAllocationFailures(valid);
    ok &= testOversizedDeclaredChunk();
    ok &= testEmptyPresetTable();
    ok &= testNegativeMemoryLength(valid);
    ok &= testMissingFilename();
    tsf_close(nullptr);
    ok &= require(tsf_load_memory(nullptr, 0) == nullptr,
                  "null pointer with zero length should return null");

    std::printf("TinySoundFont parser audit: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
