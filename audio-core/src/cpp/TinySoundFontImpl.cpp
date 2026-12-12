// TinySoundFont v0.9 implementation, pinned in audio-core/CMakeLists.txt.
// Keep upstream source unmodified and instantiate it in this one translation unit.
#if defined(INPRAISE_TSF_AUDIT_ALLOCATOR)
#include "../../tests/TsfAuditAllocator.hpp"
#define TSF_MALLOC inpraise_tsf_audit_malloc
#define TSF_REALLOC inpraise_tsf_audit_realloc
#define TSF_FREE inpraise_tsf_audit_free
#else
#include "Sf2MemoryBudget.hpp"
#define TSF_MALLOC inpraise::audio::sf2::detail::tsfBudgetMalloc
#define TSF_REALLOC inpraise::audio::sf2::detail::tsfBudgetRealloc
#define TSF_FREE inpraise::audio::sf2::detail::tsfBudgetFree
#endif

#define TSF_IMPLEMENTATION
#include <tsf.h>
