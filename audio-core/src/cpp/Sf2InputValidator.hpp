#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace inpraise::audio::sf2 {

enum class ValidationError : std::uint8_t {
    none,
    invalidPolicy,
    missingReader,
    negativeLength,
    emptyInput,
    inputTooLarge,
    shortRead,
    invalidRiffHeader,
    invalidFormType,
    riffLengthMismatch,
    malformedChunk,
    chunkOutOfBounds,
    oddChunkUnsupported,
    malformedList,
    nestingTooDeep,
    missingSdta,
    missingPdta,
    duplicateSdta,
    duplicatePdta,
    missingRequiredChunk,
    duplicateRequiredChunk,
    unsupportedSampleEncoding,
    invalidRecordAlignment,
    insufficientSentinels,
    invalidIndexSequence,
    indexOutOfRange,
    unsupportedGenerator,
    unsafeSampleOffset,
    invalidSampleRange,
    invalidSampleRate,
    arithmeticOverflow,
    parserComplexityExceeded,
    parserBudgetExceeded
};

enum class HydraTable : std::uint8_t {
    phdr,
    pbag,
    pmod,
    pgen,
    inst,
    ibag,
    imod,
    igen,
    shdr,
    count
};

// readAt must return exactly `requested` bytes for success. Validation and
// later parser use are worker/control-thread operations; the source must remain
// immutable and readable until parsing has completed.
using ReadAt = std::size_t (*)(void* context, std::uint64_t offset,
                               void* destination, std::size_t requested) noexcept;

struct InputSource {
    void* context{nullptr};
    std::int64_t physicalLengthBytes{0};
    ReadAt readAt{nullptr};
};

struct ValidationPolicy {
    // Both limits are supplied by the caller; no platform default is implied.
    std::uint64_t maxSourceBytes{0};
    std::uint64_t maxEstimatedParserBytes{0};
};

struct ValidationReport {
    std::uint64_t sourceBytes{0};
    std::uint64_t sampleCount{0};
    std::uint64_t presetCount{0};
    std::uint64_t conservativeRegionCount{0};
    std::uint64_t estimatedParserBytes{0};
    std::array<std::uint32_t, static_cast<std::size_t>(HydraTable::count)> tableRecords{};
};

struct ValidationResult;
ValidationResult validate(const InputSource& source,
                          const ValidationPolicy& policy) noexcept;

class ValidatedInput {
public:
    ValidatedInput() = default;

    bool valid() const noexcept { return valid_; }
    const ValidationReport& report() const noexcept { return report_; }
    std::int64_t physicalLengthBytes() const noexcept { return source_.physicalLengthBytes; }

    // Exact bounded read adapter for a later worker-side TSF stream wrapper.
    // Call only off the audio callback. It performs no allocation and makes
    // short reads explicit.
    bool readExactAt(std::uint64_t offset, void* destination,
                     std::size_t requested) const noexcept;

private:
    friend struct ValidationResult;
    friend ValidationResult validate(const InputSource&, const ValidationPolicy&) noexcept;

    InputSource source_{};
    ValidationReport report_{};
    bool valid_{false};
};

struct ValidationResult {
    ValidationError error{ValidationError::invalidRiffHeader};
    ValidatedInput input{};

    bool accepted() const noexcept { return error == ValidationError::none && input.valid(); }
};

// Structural gate only. It does not call TinySoundFont or allocate a source
// buffer. A successful token is tied to the supplied immutable source view.
ValidationResult validate(const InputSource& source,
                          const ValidationPolicy& policy) noexcept;

namespace detail {
bool checkedAdd(std::uint64_t left, std::uint64_t right,
                std::uint64_t& result) noexcept;
bool checkedMultiply(std::uint64_t left, std::uint64_t right,
                     std::uint64_t& result) noexcept;
} // namespace detail

} // namespace inpraise::audio::sf2
