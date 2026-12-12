#include "ImmutableSf2Input.hpp"

#include <climits>
#include <cstring>
#include <limits>
#include <utility>

namespace inpraise::audio::sf2 {

InputCaptureError ImmutableSf2Input::capture(const InputSource& source,
                                            std::uint64_t maxSourceBytes,
                                            const Sf2MemoryBudget& budget,
                                            ImmutableSf2Input& result) noexcept {
    result.bytes_ = BudgetedBlock{};
    if (!source.readAt) return InputCaptureError::missingReader;
    if (source.physicalLengthBytes <= 0) return InputCaptureError::invalidLength;
    const auto length = static_cast<std::uint64_t>(source.physicalLengthBytes);
    if (length > maxSourceBytes || length > static_cast<std::uint64_t>(INT_MAX) ||
        length > std::numeric_limits<std::size_t>::max())
        return InputCaptureError::sourceLimitExceeded;
    if (!budget.valid()) return InputCaptureError::budgetUnavailable;

    BudgetedBlock snapshot;
    if (!BudgetedBlock::allocate(static_cast<std::size_t>(length), budget, snapshot))
        return InputCaptureError::allocationFailed;
    const std::size_t requested = static_cast<std::size_t>(length);
    const std::size_t received = source.readAt(source.context, 0, snapshot.writableData(), requested);
    if (received != requested) return InputCaptureError::sourceReadFailed;

    result.bytes_ = std::move(snapshot);
    return InputCaptureError::none;
}

InputSource ImmutableSf2Input::inputSource() const noexcept {
    if (!valid() || bytes_.size() > static_cast<std::size_t>(INT64_MAX)) return {};
    return {const_cast<ImmutableSf2Input*>(this), static_cast<std::int64_t>(bytes_.size()), &readAt};
}

std::size_t ImmutableSf2Input::readAt(void* context, std::uint64_t offset,
                                     void* destination, std::size_t requested) noexcept {
    if (!context || (requested != 0 && !destination)) return 0;
    auto& input = *static_cast<ImmutableSf2Input*>(context);
    if (!input.valid() || offset > input.bytes_.size()) return 0;
    const auto start = static_cast<std::size_t>(offset);
    if (requested > input.bytes_.size() - start) return 0;
    if (requested != 0) std::memcpy(destination, input.bytes_.data() + start, requested);
    return requested;
}

} // namespace inpraise::audio::sf2
