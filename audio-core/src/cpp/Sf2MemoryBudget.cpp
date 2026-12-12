#include "Sf2MemoryBudget.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>

namespace inpraise::audio::sf2 {
namespace detail {

struct BudgetState {
    explicit BudgetState(std::uint64_t maximum) noexcept : limitBytes(maximum) {}

    const std::uint64_t limitBytes;
    std::atomic<std::uint64_t> usedBytes{0};
    std::atomic<std::uint64_t> peakBytes{0};
    std::atomic<std::uint64_t> allocationAttempts{0};
    std::atomic<std::uint64_t> allocationFailures{0};
};

namespace {

static_assert(sizeof(std::size_t) <= sizeof(std::uint64_t),
              "SF2 budget accounting requires size_t no wider than uint64_t");

constexpr std::uint64_t kAllocationMagic = 0x5346324255444745ULL;

struct alignas(std::max_align_t) AllocationHeader {
    std::uint64_t magic{kAllocationMagic};
    std::size_t payloadBytes{0};
    std::size_t chargedBytes{0};
    std::shared_ptr<BudgetState> budget;
};

thread_local std::shared_ptr<BudgetState> g_activeTsfBudget;

bool checkedTotal(std::size_t payloadBytes, std::size_t& totalBytes) noexcept {
    if (payloadBytes > std::numeric_limits<std::size_t>::max() - sizeof(AllocationHeader))
        return false;
    totalBytes = sizeof(AllocationHeader) + payloadBytes;
    return true;
}

bool charge(const std::shared_ptr<BudgetState>& budget, std::size_t bytes) noexcept {
    if (!budget) return false;
    const auto amount = static_cast<std::uint64_t>(bytes);
    auto current = budget->usedBytes.load(std::memory_order_relaxed);
    for (;;) {
        if (current > budget->limitBytes || amount > budget->limitBytes - current)
            return false;
        const auto next = current + amount;
        if (budget->usedBytes.compare_exchange_weak(current, next,
                std::memory_order_acq_rel, std::memory_order_relaxed)) {
            auto peak = budget->peakBytes.load(std::memory_order_relaxed);
            while (peak < next && !budget->peakBytes.compare_exchange_weak(
                    peak, next, std::memory_order_relaxed, std::memory_order_relaxed)) {}
            return true;
        }
    }
}

void uncharge(const std::shared_ptr<BudgetState>& budget, std::size_t bytes) noexcept {
    if (budget) budget->usedBytes.fetch_sub(static_cast<std::uint64_t>(bytes),
                                             std::memory_order_acq_rel);
}

void* allocateFor(const std::shared_ptr<BudgetState>& budget,
                  std::size_t payloadBytes) noexcept {
    std::size_t totalBytes = 0;
    if (!checkedTotal(payloadBytes, totalBytes) || !charge(budget, totalBytes)) {
        if (budget) budget->allocationFailures.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    budget->allocationAttempts.fetch_add(1, std::memory_order_relaxed);
    void* raw = std::malloc(totalBytes);
    if (!raw) {
        uncharge(budget, totalBytes);
        budget->allocationFailures.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    auto* header = new (raw) AllocationHeader{};
    header->payloadBytes = payloadBytes;
    header->chargedBytes = totalBytes;
    header->budget = budget;
    return header + 1;
}

AllocationHeader* headerFor(void* pointer) noexcept {
    if (!pointer) return nullptr;
    auto* header = static_cast<AllocationHeader*>(pointer) - 1;
    return header->magic == kAllocationMagic ? header : nullptr;
}

} // namespace
} // namespace detail

Sf2MemoryBudget::Sf2MemoryBudget(std::uint64_t limitBytes) noexcept {
    if (limitBytes == 0 || limitBytes > std::numeric_limits<std::size_t>::max()) return;
    try {
        state_ = std::make_shared<detail::BudgetState>(limitBytes);
    } catch (...) {
        state_.reset();
    }
}

MemoryBudgetSnapshot Sf2MemoryBudget::snapshot() const noexcept {
    if (!state_) return {};
    return {state_->limitBytes,
            state_->usedBytes.load(std::memory_order_acquire),
            state_->peakBytes.load(std::memory_order_acquire),
            state_->allocationAttempts.load(std::memory_order_acquire),
            state_->allocationFailures.load(std::memory_order_acquire)};
}

BudgetedBlock::~BudgetedBlock() { reset(); }

BudgetedBlock::BudgetedBlock(BudgetedBlock&& other) noexcept
    : payload_(other.payload_), payloadBytes_(other.payloadBytes_) {
    other.payload_ = nullptr;
    other.payloadBytes_ = 0;
}

BudgetedBlock& BudgetedBlock::operator=(BudgetedBlock&& other) noexcept {
    if (this != &other) {
        reset();
        payload_ = other.payload_;
        payloadBytes_ = other.payloadBytes_;
        other.payload_ = nullptr;
        other.payloadBytes_ = 0;
    }
    return *this;
}

bool BudgetedBlock::allocate(std::size_t payloadBytes, const Sf2MemoryBudget& budget,
                             BudgetedBlock& result) noexcept {
    if (!budget.state_) return false;
    void* allocation = detail::allocateFor(budget.state_, payloadBytes);
    if (!allocation) return false;
    result.reset();
    result.payload_ = allocation;
    result.payloadBytes_ = payloadBytes;
    return true;
}

void BudgetedBlock::reset() noexcept {
    detail::tsfBudgetFree(payload_);
    payload_ = nullptr;
    payloadBytes_ = 0;
}

ScopedTsfBudget::ScopedTsfBudget(const Sf2MemoryBudget& budget) noexcept
    : previous_(std::move(detail::g_activeTsfBudget)) {
    detail::g_activeTsfBudget = budget.state_;
}

ScopedTsfBudget::~ScopedTsfBudget() {
    detail::g_activeTsfBudget = std::move(previous_);
}

namespace detail {

void* tsfBudgetMalloc(std::size_t bytes) noexcept {
    return allocateFor(g_activeTsfBudget, bytes);
}

void* tsfBudgetRealloc(void* pointer, std::size_t bytes) noexcept {
    if (bytes == 0) return nullptr;
    if (!pointer) return tsfBudgetMalloc(bytes);
    AllocationHeader* oldHeader = headerFor(pointer);
    if (!oldHeader || !oldHeader->budget) return nullptr;

    // Keep realloc charged to the allocation's owner even when the caller's
    // thread-local scope has ended or a different budget is currently active.
    auto budget = oldHeader->budget;
    const std::size_t oldPayloadBytes = oldHeader->payloadBytes;
    void* replacement = allocateFor(budget, bytes);
    if (!replacement) return nullptr;
    std::memcpy(replacement, pointer, std::min(bytes, oldPayloadBytes));
    tsfBudgetFree(pointer);
    return replacement;
}

void tsfBudgetFree(void* pointer) noexcept {
    if (!pointer) return;
    AllocationHeader* header = headerFor(pointer);
    if (!header) return;
    auto budget = header->budget;
    const std::size_t chargedBytes = header->chargedBytes;
    header->magic = 0;
    header->~AllocationHeader();
    uncharge(budget, chargedBytes);
    std::free(header);
}

} // namespace detail
} // namespace inpraise::audio::sf2
