#include "Sf2InputValidator.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace inpraise::audio::sf2;

namespace {

struct FixtureOptions {
    bool omitSdta{false};
    bool omitPdta{false};
    bool omitSmpl{false};
    bool omitPmod{false};
    bool duplicateSdta{false};
    bool duplicatePdta{false};
    bool duplicateSmpl{false};
    bool duplicatePhdr{false};
    bool oddJunk{false};
    bool emptyPhdr{false};
};

void putU16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void putU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void putId(std::vector<std::uint8_t>& out, const char* id) {
    out.insert(out.end(), id, id + 4);
}

std::vector<std::uint8_t> makeChunk(const char* id,
                                    const std::vector<std::uint8_t>& payload,
                                    bool addPad = true) {
    std::vector<std::uint8_t> out;
    putId(out, id);
    putU32(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    if (addPad && (payload.size() & 1U)) out.push_back(0);
    return out;
}

void append(std::vector<std::uint8_t>& destination,
            const std::vector<std::uint8_t>& source) {
    destination.insert(destination.end(), source.begin(), source.end());
}

std::vector<std::uint8_t> makeList(const char* type,
                                   const std::vector<std::vector<std::uint8_t>>& chunks) {
    std::vector<std::uint8_t> payload;
    putId(payload, type);
    for (const auto& item : chunks) append(payload, item);
    return makeChunk("LIST", payload);
}

void putName(std::vector<std::uint8_t>& out, const char* value) {
    const std::size_t size = std::min<std::size_t>(std::strlen(value), 19);
    out.insert(out.end(), value, value + size);
    out.resize(out.size() + 20 - size, 0);
}

std::vector<std::uint8_t> makePhdr(bool empty = false) {
    std::vector<std::uint8_t> out;
    if (!empty) {
        putName(out, "Minimal Preset"); putU16(out, 0); putU16(out, 0); putU16(out, 0);
        putU32(out, 0); putU32(out, 0); putU32(out, 0);
    }
    putName(out, "EOP"); putU16(out, 0); putU16(out, 0); putU16(out, empty ? 0 : 1);
    putU32(out, 0); putU32(out, 0); putU32(out, 0);
    return out;
}

std::vector<std::uint8_t> makeInst() {
    std::vector<std::uint8_t> out;
    putName(out, "Minimal Instrument"); putU16(out, 0);
    putName(out, "EOI"); putU16(out, 1);
    return out;
}

std::vector<std::uint8_t> makeShdr() {
    std::vector<std::uint8_t> out;
    putName(out, "Minimal Sample");
    putU32(out, 0); putU32(out, 4); putU32(out, 0); putU32(out, 4); putU32(out, 44100);
    out.push_back(60); out.push_back(0); putU16(out, 0); putU16(out, 1);
    putName(out, "EOS");
    putU32(out, 4); putU32(out, 4); putU32(out, 4); putU32(out, 4); putU32(out, 44100);
    out.push_back(0); out.push_back(0); putU16(out, 0); putU16(out, 1);
    return out;
}

std::vector<std::uint8_t> makeSf2(const FixtureOptions& options = {}) {
    std::vector<std::vector<std::uint8_t>> sdtaChildren;
    if (options.oddJunk) sdtaChildren.push_back(makeChunk("JUNK", {0x7f}, true));
    std::vector<std::uint8_t> samples;
    putU16(samples, 0); putU16(samples, 1200); putU16(samples, 2200); putU16(samples, 0);
    if (!options.omitSmpl) sdtaChildren.push_back(makeChunk("smpl", samples));
    if (options.duplicateSmpl) sdtaChildren.push_back(makeChunk("smpl", samples));
    const auto sdta = makeList("sdta", sdtaChildren);

    std::vector<std::vector<std::uint8_t>> pdtaChildren;
    auto phdr = makePhdr(options.emptyPhdr);
    pdtaChildren.push_back(makeChunk("phdr", phdr));
    if (options.duplicatePhdr) pdtaChildren.push_back(makeChunk("phdr", phdr));
    std::vector<std::uint8_t> pbag; putU16(pbag, 0); putU16(pbag, 0); putU16(pbag, 1); putU16(pbag, 1);
    pdtaChildren.push_back(makeChunk("pbag", pbag));
    if (!options.omitPmod) pdtaChildren.push_back(makeChunk("pmod", std::vector<std::uint8_t>(10, 0)));
    std::vector<std::uint8_t> pgen; putU16(pgen, 41); putU16(pgen, 0);
    pdtaChildren.push_back(makeChunk("pgen", pgen));
    pdtaChildren.push_back(makeChunk("inst", makeInst()));
    std::vector<std::uint8_t> ibag; putU16(ibag, 0); putU16(ibag, 0); putU16(ibag, 1); putU16(ibag, 1);
    pdtaChildren.push_back(makeChunk("ibag", ibag));
    pdtaChildren.push_back(makeChunk("imod", std::vector<std::uint8_t>(10, 0)));
    std::vector<std::uint8_t> igen; putU16(igen, 53); putU16(igen, 0);
    pdtaChildren.push_back(makeChunk("igen", igen));
    pdtaChildren.push_back(makeChunk("shdr", makeShdr()));
    const auto pdta = makeList("pdta", pdtaChildren);

    std::vector<std::uint8_t> riffBody;
    putId(riffBody, "sfbk");
    if (!options.omitSdta) append(riffBody, sdta);
    if (options.duplicateSdta) append(riffBody, sdta);
    if (!options.omitPdta) append(riffBody, pdta);
    if (options.duplicatePdta) append(riffBody, pdta);

    std::vector<std::uint8_t> out;
    putId(out, "RIFF"); putU32(out, static_cast<std::uint32_t>(riffBody.size()));
    append(out, riffBody);
    return out;
}

struct MemoryReader {
    const std::vector<std::uint8_t>* bytes{nullptr};
    std::size_t calls{0};
    std::size_t shortAt{0};
    std::size_t failAt{0};
    std::uint64_t failOffset{std::numeric_limits<std::uint64_t>::max()};
};

std::size_t memoryReadAt(void* context, std::uint64_t offset,
                         void* destination, std::size_t requested) noexcept {
    auto& reader = *static_cast<MemoryReader*>(context);
    ++reader.calls;
    if (reader.calls == reader.failAt || offset == reader.failOffset ||
        offset > reader.bytes->size()) return 0;
    const std::size_t available = reader.bytes->size() - static_cast<std::size_t>(offset);
    std::size_t count = std::min(requested, available);
    if (reader.calls == reader.shortAt && count > 0) --count;
    if (count != 0) std::memcpy(destination, reader.bytes->data() + offset, count);
    return count;
}

ValidationResult validateBytes(const std::vector<std::uint8_t>& bytes,
                               ValidationPolicy policy = {1024U * 1024U, 16U * 1024U * 1024U},
                               std::size_t shortAt = 0, std::size_t failAt = 0) {
    MemoryReader reader{&bytes, 0, shortAt, failAt};
    InputSource source{&reader, static_cast<std::int64_t>(bytes.size()), &memoryReadAt};
    return validate(source, policy);
}

std::size_t findOccurrence(const std::vector<std::uint8_t>& bytes, const char* id,
                           std::size_t occurrence = 0) {
    for (std::size_t i = 0; i + 4 <= bytes.size(); ++i) {
        if (std::memcmp(bytes.data() + i, id, 4) == 0) {
            if (occurrence == 0) return i;
            --occurrence;
        }
    }
    return bytes.size();
}

std::uint32_t getU32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

void setU16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8U);
}

void setU32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32; shift += 8)
        bytes[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
}

bool check(bool condition, const char* name) {
    if (!condition) std::fprintf(stderr, "FAIL: %s\n", name);
    return condition;
}

bool expectError(const std::vector<std::uint8_t>& bytes, ValidationError expected,
                 const char* name, ValidationPolicy policy = {1024U * 1024U, 16U * 1024U * 1024U}) {
    const auto result = validateBytes(bytes, policy);
    if (result.accepted() || result.error != expected) {
        std::fprintf(stderr, "FAIL: %s (expected error=%u, actual=%u, accepted=%s)\n", name,
                     static_cast<unsigned int>(expected), static_cast<unsigned int>(result.error),
                     result.accepted() ? "yes" : "no");
        return false;
    }
    return true;
}

bool testValidAndBudget() {
    const auto bytes = makeSf2();
    // The validated token borrows its source callback context. Keep both the
    // reader and source alive for every subsequent read through the token.
    MemoryReader reader{&bytes};
    const InputSource source{&reader, static_cast<std::int64_t>(bytes.size()), &memoryReadAt};
    auto result = validate(source, {1024U * 1024U, 16U * 1024U * 1024U});
    bool ok = check(result.accepted(), "valid minimal SF2 accepted") &&
              check(result.input.report().sourceBytes == bytes.size(), "source byte count reported") &&
              check(result.input.report().sampleCount == 4, "sample count reported") &&
              check(result.input.report().presetCount == 1, "preset count reported") &&
              check(result.input.report().estimatedParserBytes > 0, "parser estimate reported");
    std::array<std::uint8_t, 12> header{};
    ok &= check(result.input.readExactAt(0, header.data(), header.size()), "validated token supports exact bounded read");
    ok &= check(!result.input.readExactAt(bytes.size(), header.data(), 1), "validated read rejects physical overflow");
    ok &= expectError(bytes, ValidationError::parserBudgetExceeded, "parser allocation budget enforced",
                      {1024U * 1024U, 1});
    return ok;
}

bool testLengthsAndRiff() {
    auto bytes = makeSf2();
    bool ok = expectError({}, ValidationError::emptyInput, "empty input rejected");
    MemoryReader reader{&bytes};
    ok &= check(validate({&reader, -1, &memoryReadAt}, {1024, 1024}).error == ValidationError::negativeLength,
                "negative length rejected");
    ok &= check(validate({&reader, 0, &memoryReadAt}, {1024, 1024}).error == ValidationError::emptyInput,
                "zero length rejected");
    ok &= check(validate({&reader, static_cast<std::int64_t>(bytes.size()), &memoryReadAt},
                         {static_cast<std::uint64_t>(bytes.size() - 1), 1024}).error == ValidationError::inputTooLarge,
                "caller source byte limit enforced");
    ok &= check(validate({&reader, static_cast<std::int64_t>(INT_MAX) + 1LL, &memoryReadAt},
                         {static_cast<std::uint64_t>(INT_MAX) + 1ULL, 1024}).error == ValidationError::inputTooLarge,
                "TSF int length ceiling enforced");

    auto larger = bytes; setU32(larger, 4, getU32(larger, 4) + 1U);
    ok &= expectError(larger, ValidationError::riffLengthMismatch, "RIFF length larger than physical input rejected");
    auto smaller = bytes; setU32(smaller, 4, getU32(smaller, 4) - 1U);
    ok &= expectError(smaller, ValidationError::riffLengthMismatch, "RIFF length smaller than physical input rejected");
    auto truncated = bytes; truncated.pop_back();
    ok &= expectError(truncated, ValidationError::riffLengthMismatch, "truncated physical input rejected");
    auto bad = bytes; bad[0] = 'X';
    ok &= expectError(bad, ValidationError::invalidRiffHeader, "bad RIFF signature rejected");
    bad = bytes; bad[8] = 'N';
    ok &= expectError(bad, ValidationError::invalidFormType, "non-sfbk RIFF form rejected");

    auto outOfParent = bytes; const auto smpl = findOccurrence(outOfParent, "smpl");
    setU32(outOfParent, smpl + 4, std::numeric_limits<std::uint32_t>::max());
    ok &= expectError(outOfParent, ValidationError::chunkOutOfBounds, "chunk crossing LIST/physical boundary rejected");
    auto odd = makeSf2({false, false, false, false, false, false, false, false, true});
    ok &= expectError(odd, ValidationError::oddChunkUnsupported, "odd-sized chunk unsupported by pinned TSF rejected");
    return ok;
}

bool testRequiredChunksAndRecords() {
    bool ok = true;
    ok &= expectError(makeSf2({true}), ValidationError::missingSdta, "missing sdta rejected");
    ok &= expectError(makeSf2({false, true}), ValidationError::missingPdta, "missing pdta rejected");
    ok &= expectError(makeSf2({false, false, true}), ValidationError::missingRequiredChunk, "missing smpl rejected");
    ok &= expectError(makeSf2({false, false, false, true}), ValidationError::missingRequiredChunk, "missing pmod rejected");
    ok &= expectError(makeSf2({false, false, false, false, true}), ValidationError::duplicateSdta, "duplicate sdta rejected");
    ok &= expectError(makeSf2({false, false, false, false, false, true}), ValidationError::duplicatePdta, "duplicate pdta rejected");
    ok &= expectError(makeSf2({false, false, false, false, false, false, true}), ValidationError::duplicateRequiredChunk, "duplicate smpl rejected");
    ok &= expectError(makeSf2({false, false, false, false, false, false, false, true}), ValidationError::duplicateRequiredChunk, "duplicate phdr rejected");
    ok &= expectError(makeSf2({false, false, false, false, false, false, false, false, false, true}),
                      ValidationError::insufficientSentinels, "missing real preset before EOP rejected");

    auto compressed = makeSf2();
    const auto smpl = findOccurrence(compressed, "smpl");
    compressed[smpl] = 's'; compressed[smpl + 1] = 'm';
    compressed[smpl + 2] = 'p'; compressed[smpl + 3] = 'o';
    ok &= expectError(compressed, ValidationError::unsupportedSampleEncoding,
                      "SF3 compressed smpo chunk rejected");

    auto misaligned = makeSf2(); const auto phdr = findOccurrence(misaligned, "phdr");
    setU32(misaligned, phdr + 4, getU32(misaligned, phdr + 4) - 2U);
    ok &= expectError(misaligned, ValidationError::invalidRecordAlignment, "truncated/misaligned Hydra records rejected");
    auto chunkAtEnd = makeSf2();
    setU32(chunkAtEnd, 4, std::numeric_limits<std::uint32_t>::max());
    ok &= expectError(chunkAtEnd, ValidationError::riffLengthMismatch, "unrepresentable root end rejected");
    return ok;
}

bool testHydraIndicesAndSampleBounds() {
    bool ok = true;
    auto bytes = makeSf2();
    auto at = findOccurrence(bytes, "phdr");
    setU16(bytes, at + 8 + 38 + 24, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "adjacent preset sentinel bag index bounded");

    // Exercise the exact adjacent preset record lookup pphdr[1] used by TSF.
    bytes = makeSf2(); at = findOccurrence(bytes, "phdr");
    setU16(bytes, at + 8 + 24, 2);
    ok &= expectError(bytes, ValidationError::invalidIndexSequence,
                      "real preset cannot point past pbag sentinel");

    bytes = makeSf2(); at = findOccurrence(bytes, "pbag");
    setU16(bytes, at + 8, 0xffff);
    ok &= expectError(bytes, ValidationError::invalidIndexSequence, "preset bag generator index order checked");

    bytes = makeSf2(); at = findOccurrence(bytes, "pbag");
    setU16(bytes, at + 8 + 4, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "preset bag adjacent generator index bounded");

    bytes = makeSf2(); at = findOccurrence(bytes, "pbag");
    setU16(bytes, at + 8 + 4 + 2, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "preset bag adjacent modulator index bounded");

    bytes = makeSf2(); at = findOccurrence(bytes, "inst");
    setU16(bytes, at + 8 + 22 + 20, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "adjacent instrument sentinel bag index bounded");

    bytes = makeSf2(); at = findOccurrence(bytes, "inst");
    setU16(bytes, at + 8 + 20, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "real instrument cannot point past ibag sentinel");

    bytes = makeSf2(); at = findOccurrence(bytes, "ibag");
    setU16(bytes, at + 8 + 4, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "instrument bag adjacent generator index bounded");

    bytes = makeSf2(); at = findOccurrence(bytes, "ibag");
    setU16(bytes, at + 8 + 4 + 2, 2);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "instrument bag adjacent modulator index bounded");

    bytes = makeSf2(); at = findOccurrence(bytes, "pgen");
    setU16(bytes, at + 8 + 2, 1);
    ok &= expectError(bytes, ValidationError::indexOutOfRange, "instrument generator excludes EOI sentinel");

    bytes = makeSf2(); at = findOccurrence(bytes, "igen");
    setU16(bytes, at + 8 + 2, 1);
    ok &= expectError(bytes, ValidationError::indexOutOfRange, "sample generator excludes EOS sentinel");

    bytes = makeSf2(); at = findOccurrence(bytes, "shdr");
    setU32(bytes, at + 8 + 24, 5);
    ok &= expectError(bytes, ValidationError::invalidSampleRange, "sample end beyond smpl count rejected");

    bytes = makeSf2(); at = findOccurrence(bytes, "shdr");
    setU32(bytes, at + 8 + 36, 0);
    ok &= expectError(bytes, ValidationError::invalidSampleRate, "zero sample rate rejected");

    bytes = makeSf2(); at = findOccurrence(bytes, "shdr");
    setU16(bytes, at + 8 + 42, 1);
    ok &= expectError(bytes, ValidationError::indexOutOfRange,
                      "sample link cannot name EOS sentinel");

    constexpr std::array<std::uint16_t, 8> offsetOperators{{0, 1, 2, 3, 4, 12, 45, 50}};
    for (const auto op : offsetOperators) {
        bytes = makeSf2(); at = findOccurrence(bytes, "igen");
        setU16(bytes, at + 8, op); setU16(bytes, at + 10, 1);
        ok &= expectError(bytes, ValidationError::unsafeSampleOffset,
                          "nonzero sample address operator rejected");
    }

    bytes = makeSf2(); at = findOccurrence(bytes, "igen");
    setU16(bytes, at + 8, 59);
    ok &= expectError(bytes, ValidationError::unsupportedGenerator,
                      "generator outside TSF metadata table rejected");
    return ok;
}

bool testExactReadFailures() {
    const auto bytes = makeSf2();
    bool ok = check(validateBytes(bytes, {1024U * 1024U, 16U * 1024U * 1024U}, 1).error == ValidationError::shortRead,
                    "short read rejected");
    ok &= check(validateBytes(bytes, {1024U * 1024U, 16U * 1024U * 1024U}, 0, 3).error == ValidationError::shortRead,
                "failed read during chunk scan rejected");
    MemoryReader reader{&bytes}; reader.failOffset = findOccurrence(bytes, "pgen") + 8;
    const auto result = validate({&reader, static_cast<std::int64_t>(bytes.size()), &memoryReadAt},
                                 {1024U * 1024U, 16U * 1024U * 1024U});
    ok &= check(result.error == ValidationError::shortRead, "failed table read rejected");
    return ok;
}

bool testCheckedArithmetic() {
    std::uint64_t result = 0;
    bool ok = check(detail::checkedAdd(3, 4, result) && result == 7, "checked addition success");
    ok &= check(!detail::checkedAdd(std::numeric_limits<std::uint64_t>::max(), 1, result),
                "offset addition overflow rejected");
    ok &= check(detail::checkedMultiply(7, 9, result) && result == 63, "checked multiplication success");
    ok &= check(!detail::checkedMultiply(std::numeric_limits<std::uint64_t>::max(), 2, result),
                "allocation size multiplication overflow rejected");
    ok &= check(validate({nullptr, 12, nullptr}, {100, 100}).error == ValidationError::missingReader,
                "missing reader rejected");
    ok &= check(validate({nullptr, 12, &memoryReadAt}, {0, 100}).error == ValidationError::invalidPolicy,
                "zero policy limit rejected");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok &= testValidAndBudget();
    ok &= testLengthsAndRiff();
    ok &= testRequiredChunksAndRecords();
    ok &= testHydraIndicesAndSampleBounds();
    ok &= testExactReadFailures();
    ok &= testCheckedArithmetic();
    std::printf("SF2 input validation tests: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
