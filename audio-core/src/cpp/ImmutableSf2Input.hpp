#pragma once

#include "Sf2InputValidator.hpp"
#include "Sf2MemoryBudget.hpp"

namespace inpraise::audio::sf2 {

enum class InputCaptureError : std::uint8_t {
    none,
    missingReader,
    invalidLength,
    sourceLimitExceeded,
    budgetUnavailable,
    allocationFailed,
    sourceReadFailed
};

// Owns a private byte-for-byte snapshot. The external InputSource is only
// borrowed during capture; validation and TSF parsing use this owned snapshot.
class ImmutableSf2Input {
public:
    ImmutableSf2Input() noexcept = default;
    ImmutableSf2Input(ImmutableSf2Input&&) noexcept = default;
    ImmutableSf2Input& operator=(ImmutableSf2Input&&) noexcept = default;
    ImmutableSf2Input(const ImmutableSf2Input&) = delete;
    ImmutableSf2Input& operator=(const ImmutableSf2Input&) = delete;

    static InputCaptureError capture(const InputSource& source,
                                     std::uint64_t maxSourceBytes,
                                     const Sf2MemoryBudget& budget,
                                     ImmutableSf2Input& result) noexcept;

    bool valid() const noexcept { return static_cast<bool>(bytes_); }
    std::size_t size() const noexcept { return bytes_.size(); }
    const std::uint8_t* data() const noexcept { return bytes_.data(); }
    // Returns a borrowed view into this object. The view is valid only while
    // this input remains alive and unmoved; loadSoundFont obeys that lifetime.
    InputSource inputSource() const noexcept;

private:
    static std::size_t readAt(void* context, std::uint64_t offset,
                              void* destination, std::size_t requested) noexcept;

    BudgetedBlock bytes_{};
};

} // namespace inpraise::audio::sf2
