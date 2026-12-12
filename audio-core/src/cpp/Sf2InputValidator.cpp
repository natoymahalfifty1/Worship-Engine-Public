#include "Sf2InputValidator.hpp"

#include <array>
#include <climits>
#include <initializer_list>
#include <limits>

namespace inpraise::audio::sf2 {
namespace {

constexpr std::size_t kHydraTableCount = static_cast<std::size_t>(HydraTable::count);
constexpr std::array<std::uint32_t, kHydraTableCount> kRecordSizes{{38, 4, 10, 4, 22, 4, 10, 4, 46}};
// Conservative native allocation upper bounds for the pinned TSF v0.9
// records (tsf.h hydra structs at lines 398-406), rounded above their fields.
constexpr std::array<std::uint64_t, kHydraTableCount> kNativeRecordUpperBounds{{48, 8, 16, 8, 32, 8, 16, 8, 56}};
constexpr std::array<std::uint32_t, kHydraTableCount> kMinimumRecords{{2, 2, 1, 1, 2, 2, 1, 1, 2}};
constexpr std::uint64_t kPresetBytesUpperBound = 64;
constexpr std::uint64_t kRegionBytesUpperBound = 256;
constexpr std::uint64_t kTsfObjectBytesUpperBound = 128;
constexpr std::size_t kMaxListDepth = 16;
constexpr std::size_t kRecordScratchBytes = 64;

struct ChunkRecord {
    std::uint64_t dataOffset{0};
    std::uint32_t byteSize{0};
    std::uint32_t recordCount{0};
    bool present{false};
};

struct ScanState {
    std::array<ChunkRecord, kHydraTableCount> tables{};
    ChunkRecord smpl{};
    bool sawSdta{false};
    bool sawPdta{false};
};

enum class Container : std::uint8_t { root, sdta, pdta, other };

struct Frame {
    std::uint64_t cursor{0};
    std::uint64_t end{0};
    Container container{Container::other};
};

bool readExact(const InputSource& source, std::uint64_t offset,
               void* destination, std::size_t requested) noexcept {
    if (!source.readAt || (requested != 0 && destination == nullptr)) return false;
    std::uint64_t end = 0;
    if (!detail::checkedAdd(offset, static_cast<std::uint64_t>(requested), end) ||
        source.physicalLengthBytes < 0 ||
        end > static_cast<std::uint64_t>(source.physicalLengthBytes)) return false;
    return source.readAt(source.context, offset, destination, requested) == requested;
}

bool readU16(const InputSource& source, std::uint64_t offset, std::uint16_t& value) noexcept {
    std::uint8_t bytes[2]{};
    if (!readExact(source, offset, bytes, sizeof(bytes))) return false;
    value = static_cast<std::uint16_t>(bytes[0]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[1]) << 8U);
    return true;
}

bool readU32(const InputSource& source, std::uint64_t offset, std::uint32_t& value) noexcept {
    std::uint8_t bytes[4]{};
    if (!readExact(source, offset, bytes, sizeof(bytes))) return false;
    value = static_cast<std::uint32_t>(bytes[0]) |
            (static_cast<std::uint32_t>(bytes[1]) << 8U) |
            (static_cast<std::uint32_t>(bytes[2]) << 16U) |
            (static_cast<std::uint32_t>(bytes[3]) << 24U);
    return true;
}

bool equals(const std::uint8_t* value, const char* text) noexcept {
    return value[0] == static_cast<std::uint8_t>(text[0]) &&
           value[1] == static_cast<std::uint8_t>(text[1]) &&
           value[2] == static_cast<std::uint8_t>(text[2]) &&
           value[3] == static_cast<std::uint8_t>(text[3]);
}

int tableFromId(const std::uint8_t* id) noexcept {
    static constexpr const char* ids[kHydraTableCount] = {
        "phdr", "pbag", "pmod", "pgen", "inst", "ibag", "imod", "igen", "shdr"
    };
    for (std::size_t i = 0; i < kHydraTableCount; ++i) {
        if (equals(id, ids[i])) return static_cast<int>(i);
    }
    return -1;
}

ValidationError captureDataChunk(const InputSource& source, ScanState& scan,
                                 Container container, const std::uint8_t* id,
                                 std::uint64_t dataOffset, std::uint32_t byteSize) noexcept {
    if (container == Container::pdta) {
        const int table = tableFromId(id);
        if (table < 0) return ValidationError::none;
        auto& record = scan.tables[static_cast<std::size_t>(table)];
        if (record.present) return ValidationError::duplicateRequiredChunk;
        const auto recordSize = kRecordSizes[static_cast<std::size_t>(table)];
        if (byteSize % recordSize != 0) return ValidationError::invalidRecordAlignment;
        record = {dataOffset, byteSize, byteSize / recordSize, true};
        return ValidationError::none;
    }

    if (container == Container::sdta) {
        if (equals(id, "smpo")) return ValidationError::unsupportedSampleEncoding;
        if (!equals(id, "smpl")) return ValidationError::none;
        if (scan.smpl.present) return ValidationError::duplicateRequiredChunk;
        if (byteSize < 2 || (byteSize & 1U) != 0U)
            return ValidationError::invalidRecordAlignment;
        scan.smpl = {dataOffset, byteSize, byteSize / 2U, true};
    }
    (void)source;
    return ValidationError::none;
}

ValidationError scanChunks(const InputSource& source, std::uint64_t riffEnd,
                           ScanState& scan) noexcept {
    std::array<Frame, kMaxListDepth> frames{};
    std::size_t depth = 1;
    frames[0] = {12, riffEnd, Container::root};
    std::uint8_t header[8]{};
    std::uint8_t listType[4]{};

    while (depth != 0) {
        Frame& frame = frames[depth - 1];
        if (frame.cursor == frame.end) {
            --depth;
            continue;
        }
        if (frame.cursor > frame.end || frame.end - frame.cursor < sizeof(header))
            return ValidationError::malformedChunk;
        if (!readExact(source, frame.cursor, header, sizeof(header)))
            return ValidationError::shortRead;
        for (std::size_t i = 0; i < 4; ++i) {
            if (header[i] < 0x20U || header[i] >= 0x7fU)
                return ValidationError::malformedChunk;
        }

        const std::uint32_t chunkSize = static_cast<std::uint32_t>(header[4]) |
            (static_cast<std::uint32_t>(header[5]) << 8U) |
            (static_cast<std::uint32_t>(header[6]) << 16U) |
            (static_cast<std::uint32_t>(header[7]) << 24U);
        std::uint64_t dataOffset = 0, dataEnd = 0, paddedEnd = 0;
        if (!detail::checkedAdd(frame.cursor, sizeof(header), dataOffset) ||
            !detail::checkedAdd(dataOffset, chunkSize, dataEnd) ||
            !detail::checkedAdd(dataEnd, chunkSize & 1U, paddedEnd))
            return ValidationError::arithmeticOverflow;
        if (dataEnd > frame.end || paddedEnd > frame.end)
            return ValidationError::chunkOutOfBounds;
        if ((chunkSize & 1U) != 0U)
            return ValidationError::oddChunkUnsupported;

        frame.cursor = paddedEnd;
        if (equals(header, "RIFF")) return ValidationError::malformedChunk;

        if (equals(header, "LIST")) {
            if (chunkSize < 4) return ValidationError::malformedList;
            if (!readExact(source, dataOffset, listType, sizeof(listType)))
                return ValidationError::shortRead;
            for (const auto byte : listType) {
                if (byte < 0x20U || byte >= 0x7fU) return ValidationError::malformedList;
            }
            Container childContainer = Container::other;
            if (frame.container == Container::root && equals(listType, "sdta")) {
                if (scan.sawSdta) return ValidationError::duplicateSdta;
                scan.sawSdta = true;
                childContainer = Container::sdta;
            } else if (frame.container == Container::root && equals(listType, "pdta")) {
                if (scan.sawPdta) return ValidationError::duplicatePdta;
                scan.sawPdta = true;
                childContainer = Container::pdta;
            }
            if (depth == kMaxListDepth) return ValidationError::nestingTooDeep;
            std::uint64_t childStart = 0;
            if (!detail::checkedAdd(dataOffset, 4, childStart))
                return ValidationError::arithmeticOverflow;
            frames[depth++] = {childStart, dataEnd, childContainer};
            continue;
        }

        const auto error = captureDataChunk(source, scan, frame.container,
                                            header, dataOffset, chunkSize);
        if (error != ValidationError::none) return error;
    }
    return ValidationError::none;
}

bool tableRead(const InputSource& source, const ChunkRecord& table,
               std::uint32_t recordSize, std::uint32_t index,
               std::uint8_t* buffer) noexcept {
    if (!table.present || index >= table.recordCount) return false;
    std::uint64_t displacement = 0, offset = 0;
    if (!detail::checkedMultiply(index, recordSize, displacement) ||
        !detail::checkedAdd(table.dataOffset, displacement, offset)) return false;
    return readExact(source, offset, buffer, recordSize);
}

bool tableU16(const InputSource& source, const ChunkRecord& table,
              std::uint32_t recordSize, std::uint32_t index,
              std::uint32_t fieldOffset, std::uint16_t& value) noexcept {
    std::uint64_t recordOffset = 0, field = 0;
    return detail::checkedMultiply(index, recordSize, recordOffset) &&
           detail::checkedAdd(table.dataOffset, recordOffset, field) &&
           detail::checkedAdd(field, fieldOffset, field) && readU16(source, field, value);
}

ValidationError validateIndices(const InputSource& source, const ScanState& scan,
                                std::uint64_t sampleCount) noexcept {
    const auto& phdr = scan.tables[static_cast<std::size_t>(HydraTable::phdr)];
    const auto& pbag = scan.tables[static_cast<std::size_t>(HydraTable::pbag)];
    const auto& pgen = scan.tables[static_cast<std::size_t>(HydraTable::pgen)];
    const auto& pmod = scan.tables[static_cast<std::size_t>(HydraTable::pmod)];
    const auto& inst = scan.tables[static_cast<std::size_t>(HydraTable::inst)];
    const auto& ibag = scan.tables[static_cast<std::size_t>(HydraTable::ibag)];
    const auto& igen = scan.tables[static_cast<std::size_t>(HydraTable::igen)];
    const auto& imod = scan.tables[static_cast<std::size_t>(HydraTable::imod)];
    const auto& shdr = scan.tables[static_cast<std::size_t>(HydraTable::shdr)];
    std::uint8_t record[kRecordScratchBytes]{};

    std::uint16_t previous = 0;
    for (std::uint32_t i = 0; i < phdr.recordCount; ++i) {
        if (!tableU16(source, phdr, 38, i, 24, previous)) return ValidationError::shortRead;
        if (i == 0 && previous != 0) return ValidationError::invalidIndexSequence;
        std::uint16_t next = 0;
        if (i + 1 < phdr.recordCount &&
            (!tableU16(source, phdr, 38, i + 1, 24, next) || next < previous))
            return ValidationError::invalidIndexSequence;
        if (previous >= pbag.recordCount) return ValidationError::indexOutOfRange;
    }
    if (!tableRead(source, phdr, 38, phdr.recordCount - 1, record) ||
        record[0] != 'E' || record[1] != 'O' || record[2] != 'P' ||
        previous != pbag.recordCount - 1) return ValidationError::insufficientSentinels;

    const auto validateBags = [&](const ChunkRecord& bags, std::uint32_t bagRecordSize,
                                  std::uint32_t genOffset, std::uint32_t modOffset,
                                  std::uint32_t genCount, std::uint32_t modCount) noexcept {
        std::uint16_t prevGen = 0, prevMod = 0;
        for (std::uint32_t i = 0; i < bags.recordCount; ++i) {
            std::uint16_t gen = 0, mod = 0;
            if (!tableU16(source, bags, bagRecordSize, i, genOffset, gen) ||
                !tableU16(source, bags, bagRecordSize, i, modOffset, mod))
                return ValidationError::shortRead;
            if ((i == 0 && (gen != 0 || mod != 0)) || gen < prevGen || mod < prevMod)
                return ValidationError::invalidIndexSequence;
            if (gen > genCount || mod > modCount) return ValidationError::indexOutOfRange;
            prevGen = gen;
            prevMod = mod;
        }
        if (prevGen != genCount || prevMod != modCount)
            return ValidationError::insufficientSentinels;
        return ValidationError::none;
    };

    auto error = validateBags(pbag, 4, 0, 2, pgen.recordCount, pmod.recordCount);
    if (error != ValidationError::none) return error;
    error = validateBags(ibag, 4, 0, 2, igen.recordCount, imod.recordCount);
    if (error != ValidationError::none) return error;

    previous = 0;
    for (std::uint32_t i = 0; i < inst.recordCount; ++i) {
        std::uint16_t bagIndex = 0;
        if (!tableU16(source, inst, 22, i, 20, bagIndex)) return ValidationError::shortRead;
        if (bagIndex >= ibag.recordCount) return ValidationError::indexOutOfRange;
        if ((i == 0 && bagIndex != 0) || bagIndex < previous)
            return ValidationError::invalidIndexSequence;
        previous = bagIndex;
    }
    if (!tableRead(source, inst, 22, inst.recordCount - 1, record) ||
        record[0] != 'E' || record[1] != 'O' || record[2] != 'I' ||
        previous != ibag.recordCount - 1) return ValidationError::insufficientSentinels;

    const auto validateGenerators = [&](const ChunkRecord& bags, const ChunkRecord& gens,
                                        bool presetLevel) noexcept {
        for (std::uint32_t bag = 0; bag + 1 < bags.recordCount; ++bag) {
            std::uint16_t first = 0, last = 0;
            if (!tableU16(source, bags, 4, bag, 0, first) ||
                !tableU16(source, bags, 4, bag + 1, 0, last))
                return ValidationError::shortRead;
            std::uint64_t seen = 0;
            for (std::uint32_t i = first; i < last; ++i) {
                if (!tableRead(source, gens, 4, i, record)) return ValidationError::shortRead;
                const std::uint16_t op = static_cast<std::uint16_t>(record[0]) |
                    static_cast<std::uint16_t>(static_cast<std::uint16_t>(record[1]) << 8U);
                if (op >= 59) return ValidationError::unsupportedGenerator;
                const std::uint64_t bit = std::uint64_t{1} << op;
                if (seen & bit) return ValidationError::unsupportedGenerator;
                seen |= bit;

                const std::uint16_t amount = static_cast<std::uint16_t>(record[2]) |
                    static_cast<std::uint16_t>(static_cast<std::uint16_t>(record[3]) << 8U);
                if (op == (presetLevel ? 41 : 53)) {
                    const std::uint32_t limit = presetLevel ? inst.recordCount - 1 : shdr.recordCount - 1;
                    if (amount >= limit) return ValidationError::indexOutOfRange;
                }
                // TSF v0.9 applies address offset generators to unsigned sample
                // positions; coarse offsets also left-shift signed values.
                // Restrict this boundary to zero offsets until a checked semantic
                // evaluator can prove every merged zone remains in the sample span.
                if ((op == 0 || op == 1 || op == 2 || op == 3 || op == 4 ||
                     op == 12 || op == 45 || op == 50) && amount != 0)
                    return ValidationError::unsafeSampleOffset;
            }
        }
        return ValidationError::none;
    };
    error = validateGenerators(pbag, pgen, true);
    if (error != ValidationError::none) return error;
    error = validateGenerators(ibag, igen, false);
    if (error != ValidationError::none) return error;

    for (std::uint32_t i = 0; i + 1 < shdr.recordCount; ++i) {
        if (!tableRead(source, shdr, 46, i, record)) return ValidationError::shortRead;
        const auto u32 = [&](std::size_t offset) noexcept {
            return static_cast<std::uint32_t>(record[offset]) |
                   (static_cast<std::uint32_t>(record[offset + 1]) << 8U) |
                   (static_cast<std::uint32_t>(record[offset + 2]) << 16U) |
                   (static_cast<std::uint32_t>(record[offset + 3]) << 24U);
        };
        const std::uint32_t start = u32(20), end = u32(24);
        const std::uint32_t loopStart = u32(28), loopEnd = u32(32);
        if (u32(36) == 0) return ValidationError::invalidSampleRate;
        if (start >= end || end > sampleCount || loopStart < start ||
            loopStart > loopEnd || loopEnd > end) return ValidationError::invalidSampleRange;
        const std::uint16_t link = static_cast<std::uint16_t>(record[42]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(record[43]) << 8U);
        if (link >= shdr.recordCount - 1) return ValidationError::indexOutOfRange;
    }
    if (!tableRead(source, shdr, 46, shdr.recordCount - 1, record) ||
        record[0] != 'E' || record[1] != 'O' || record[2] != 'S')
        return ValidationError::insufficientSentinels;
    return ValidationError::none;
}

ValidationError estimateParserBytes(const ScanState& scan, std::uint64_t sourceBytes,
                                    ValidationReport& report) noexcept {
    std::uint64_t estimate = 0;
    for (std::size_t i = 0; i < kHydraTableCount; ++i) {
        std::uint64_t tableBytes = 0;
        if (!detail::checkedMultiply(scan.tables[i].recordCount,
                                     kNativeRecordUpperBounds[i], tableBytes) ||
            !detail::checkedAdd(estimate, tableBytes, estimate))
            return ValidationError::arithmeticOverflow;
        report.tableRecords[i] = scan.tables[i].recordCount;
    }
    std::uint64_t sampleBytes = 0, presetsBytes = 0, regionCount = 0, regionsBytes = 0;
    if (!detail::checkedMultiply(report.sampleCount, sizeof(float), sampleBytes) ||
        !detail::checkedMultiply(report.presetCount, kPresetBytesUpperBound, presetsBytes) ||
        !detail::checkedMultiply(scan.tables[static_cast<std::size_t>(HydraTable::pgen)].recordCount,
                                 scan.tables[static_cast<std::size_t>(HydraTable::igen)].recordCount,
                                 regionCount))
        return ValidationError::arithmeticOverflow;
    if (regionCount > INT_MAX) return ValidationError::parserComplexityExceeded;
    if (!detail::checkedMultiply(regionCount, kRegionBytesUpperBound, regionsBytes) ||
        !detail::checkedAdd(estimate, sampleBytes, estimate) ||
        !detail::checkedAdd(estimate, presetsBytes, estimate) ||
        !detail::checkedAdd(estimate, regionsBytes, estimate) ||
        !detail::checkedAdd(estimate, kTsfObjectBytesUpperBound, estimate))
        return ValidationError::arithmeticOverflow;
    if (estimate > std::numeric_limits<std::size_t>::max())
        return ValidationError::parserBudgetExceeded;
    report.sourceBytes = sourceBytes;
    report.conservativeRegionCount = regionCount;
    report.estimatedParserBytes = estimate;
    return ValidationError::none;
}

} // namespace

bool detail::checkedAdd(std::uint64_t left, std::uint64_t right,
                        std::uint64_t& result) noexcept {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) return false;
    result = left + right;
    return true;
}

bool detail::checkedMultiply(std::uint64_t left, std::uint64_t right,
                             std::uint64_t& result) noexcept {
    if (left != 0 && right > std::numeric_limits<std::uint64_t>::max() / left) return false;
    result = left * right;
    return true;
}

bool ValidatedInput::readExactAt(std::uint64_t offset, void* destination,
                                std::size_t requested) const noexcept {
    return valid_ && readExact(source_, offset, destination, requested);
}

ValidationResult validate(const InputSource& source,
                          const ValidationPolicy& policy) noexcept {
    ValidationResult result{};
    if (policy.maxSourceBytes == 0 || policy.maxEstimatedParserBytes == 0) {
        result.error = ValidationError::invalidPolicy;
        return result;
    }
    if (!source.readAt) {
        result.error = ValidationError::missingReader;
        return result;
    }
    if (source.physicalLengthBytes < 0) {
        result.error = ValidationError::negativeLength;
        return result;
    }
    if (source.physicalLengthBytes == 0) {
        result.error = ValidationError::emptyInput;
        return result;
    }
    const auto length = static_cast<std::uint64_t>(source.physicalLengthBytes);
    // tsf_load_memory() accepts int length; never allow an implicit narrowing.
    if (length > policy.maxSourceBytes || length > static_cast<std::uint64_t>(INT_MAX)) {
        result.error = ValidationError::inputTooLarge;
        return result;
    }
    if (length < 12) {
        result.error = ValidationError::invalidRiffHeader;
        return result;
    }

    std::uint8_t root[12]{};
    if (!readExact(source, 0, root, sizeof(root))) {
        result.error = ValidationError::shortRead;
        return result;
    }
    if (!equals(root, "RIFF")) {
        result.error = ValidationError::invalidRiffHeader;
        return result;
    }
    if (!equals(root + 8, "sfbk")) {
        result.error = ValidationError::invalidFormType;
        return result;
    }
    const std::uint32_t declaredRiffSize = static_cast<std::uint32_t>(root[4]) |
        (static_cast<std::uint32_t>(root[5]) << 8U) |
        (static_cast<std::uint32_t>(root[6]) << 16U) |
        (static_cast<std::uint32_t>(root[7]) << 24U);
    std::uint64_t declaredEnd = 0;
    if (!detail::checkedAdd(8, declaredRiffSize, declaredEnd)) {
        result.error = ValidationError::arithmeticOverflow;
        return result;
    }
    if (declaredRiffSize < 4 || declaredEnd != length) {
        result.error = ValidationError::riffLengthMismatch;
        return result;
    }

    ScanState scan{};
    result.error = scanChunks(source, declaredEnd, scan);
    if (result.error != ValidationError::none) return result;
    if (!scan.sawSdta) { result.error = ValidationError::missingSdta; return result; }
    if (!scan.sawPdta) { result.error = ValidationError::missingPdta; return result; }
    if (!scan.smpl.present) { result.error = ValidationError::missingRequiredChunk; return result; }
    for (const auto& table : scan.tables) {
        if (!table.present) { result.error = ValidationError::missingRequiredChunk; return result; }
    }
    for (std::size_t i = 0; i < kHydraTableCount; ++i) {
        auto& table = scan.tables[i];
        if (table.recordCount < kMinimumRecords[i]) {
            result.error = ValidationError::insufficientSentinels;
            return result;
        }
        if (table.recordCount > 65536U) {
            result.error = ValidationError::indexOutOfRange;
            return result;
        }
    }
    // End indices in bag records are 16-bit and may name one-past-the-end.
    for (const auto index : {HydraTable::pgen, HydraTable::pmod,
                             HydraTable::igen, HydraTable::imod}) {
        if (scan.tables[static_cast<std::size_t>(index)].recordCount > 65535U) {
            result.error = ValidationError::indexOutOfRange;
            return result;
        }
    }

    result.input.report_.sampleCount = scan.smpl.recordCount;
    result.input.report_.presetCount = scan.tables[static_cast<std::size_t>(HydraTable::phdr)].recordCount - 1U;
    result.error = validateIndices(source, scan, result.input.report_.sampleCount);
    if (result.error != ValidationError::none) return result;
    result.error = estimateParserBytes(scan, length, result.input.report_);
    if (result.error != ValidationError::none) return result;
    if (result.input.report_.estimatedParserBytes > policy.maxEstimatedParserBytes) {
        result.error = ValidationError::parserBudgetExceeded;
        return result;
    }

    result.input.source_ = source;
    result.input.valid_ = true;
    result.error = ValidationError::none;
    return result;
}

} // namespace inpraise::audio::sf2
