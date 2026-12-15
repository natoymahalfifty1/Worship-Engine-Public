#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>

#include "AudioCore.hpp"
#include "SamplePool.hpp"

// Internal C++-only accessors for M3-2A host-state testing and future M3-2B
// bridge implementation. Not part of the public C ABI.
struct WKAudioCore {
    // Declaration order enforces safe C++ reverse destruction:
    //   1. impl.~AudioCore()   -> shutdown() closes all slot clones under tsfLifecycleMutex_
    //   2. samplePool.~SamplePool() -> closes remaining template fonts and shared refCount
    //   3. sf2Budget.~Sf2MemoryBudget() -> destroyed last with usedBytes == 0
    inpraise::audio::sf2::Sf2MemoryBudget sf2Budget;
    inpraise::audio::sf2::SamplePool samplePool;
    inpraise::core::AudioCore impl;

    static constexpr uint32_t clampPoolEntryCount(size_t count) noexcept {
        return static_cast<uint32_t>(
            std::min<size_t>(count, static_cast<size_t>(std::numeric_limits<uint32_t>::max())));
    }

    WKAudioCore(const inpraise::core::AudioFormatContract& fmt,
                inpraise::audio::sf2::Sf2MemoryBudget&& validatedBudget) noexcept
        : sf2Budget(std::move(validatedBudget)),
          samplePool(),
          impl(fmt) {}
};
