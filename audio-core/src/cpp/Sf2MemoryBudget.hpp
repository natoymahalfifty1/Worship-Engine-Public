#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace inpraise::audio::sf2 {

namespace detail {
struct BudgetState;
void* tsfBudgetMalloc(std::size_t bytes) noexcept;
void* tsfBudgetRealloc(void* pointer, std::size_t bytes) noexcept;
void tsfBudgetFree(void* pointer) noexcept;
}

struct MemoryBudgetSnapshot {
    std::uint64_t limitBytes{0};
    std::uint64_t usedBytes{0};
    std::uint64_t peakBytes{0};
    std::uint64_t allocationAttempts{0};
    std::uint64_t allocationFailures{0};
};

// A caller-configured aggregate cap for explicitly budgeted SF2 source and TSF
// allocations. This is not an iPadOS default or a cap on unrelated allocations.
class Sf2MemoryBudget {
public:
    Sf2MemoryBudget() noexcept = default;
    explicit Sf2MemoryBudget(std::uint64_t limitBytes) noexcept;

    bool valid() const noexcept { return static_cast<bool>(state_); }
    MemoryBudgetSnapshot snapshot() const noexcept;

private:
    friend class BudgetedBlock;
    friend class ScopedTsfBudget;
    friend void* detail::tsfBudgetMalloc(std::size_t) noexcept;
    friend void* detail::tsfBudgetRealloc(void*, std::size_t) noexcept;
    std::shared_ptr<detail::BudgetState> state_;
};

// Move-only owner for an allocation charged before the backing malloc occurs.
// Its payload is mutable only to the input snapshot builder; consumers see const.
class BudgetedBlock {
public:
    BudgetedBlock() noexcept = default;
    ~BudgetedBlock();
    BudgetedBlock(BudgetedBlock&& other) noexcept;
    BudgetedBlock& operator=(BudgetedBlock&& other) noexcept;
    BudgetedBlock(const BudgetedBlock&) = delete;
    BudgetedBlock& operator=(const BudgetedBlock&) = delete;

    static bool allocate(std::size_t payloadBytes, const Sf2MemoryBudget& budget,
                         BudgetedBlock& result) noexcept;

    const std::uint8_t* data() const noexcept {
        return static_cast<const std::uint8_t*>(payload_);
    }
    std::size_t size() const noexcept { return payloadBytes_; }
    explicit operator bool() const noexcept { return payload_ != nullptr; }

private:
    friend class ImmutableSf2Input;
    std::uint8_t* writableData() noexcept { return static_cast<std::uint8_t*>(payload_); }
    void reset() noexcept;

    void* payload_{nullptr};
    std::size_t payloadBytes_{0};
};

// Installs the injected budget as the allocator context for TSF calls on this
// worker/control thread. Nested scopes restore their previous context.
class ScopedTsfBudget {
public:
    explicit ScopedTsfBudget(const Sf2MemoryBudget& budget) noexcept;
    ~ScopedTsfBudget();
    ScopedTsfBudget(const ScopedTsfBudget&) = delete;
    ScopedTsfBudget& operator=(const ScopedTsfBudget&) = delete;

private:
    std::shared_ptr<detail::BudgetState> previous_;
};

} // namespace inpraise::audio::sf2
