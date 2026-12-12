#pragma once

#include <cstddef>

namespace inpraise::tsf_audit {

struct AllocationSnapshot {
    std::size_t allocatorCalls{0};
    std::size_t mallocCalls{0};
    std::size_t reallocCalls{0};
    std::size_t freeCalls{0};
    std::size_t liveAllocations{0};
    std::size_t largestRequestBytes{0};
    std::size_t invalidFrees{0};
    std::size_t doubleFrees{0};
};

void reset(std::size_t failOnCall = 0,
           std::size_t rejectRequestsAbove = static_cast<std::size_t>(-1)) noexcept;
AllocationSnapshot snapshot() noexcept;

} // namespace inpraise::tsf_audit

void* inpraise_tsf_audit_malloc(std::size_t size) noexcept;
void* inpraise_tsf_audit_realloc(void* pointer, std::size_t size) noexcept;
void inpraise_tsf_audit_free(void* pointer) noexcept;
