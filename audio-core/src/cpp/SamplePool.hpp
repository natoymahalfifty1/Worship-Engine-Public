#pragma once

#include "AudioCore.hpp"
#include "Sf2FileSource.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace inpraise::audio::sf2 {

// Immutable, control-plane-owned shared SF2 sample/preset entry.
// Exclusively owns one LoadedSoundFont (so TSF's non-atomic internal refCount
// is never mutated across threads). Destroyed strictly off-RT when the last
// std::shared_ptr reference drops (either via SamplePool::evictUnused() or
// AudioCore::collectRetiredInstrument() / quiescent shutdown()).
class SharedSampleEntry {
public:
    SharedSampleEntry(std::string key,
                      LoadedSoundFont&& soundFont,
                      std::uint64_t accountedBytes) noexcept
        : key_(std::move(key)),
          soundFont_(std::move(soundFont)),
          accountedBytes_(accountedBytes) {}
    ~SharedSampleEntry() = default;

    SharedSampleEntry(const SharedSampleEntry&) = delete;
    SharedSampleEntry& operator=(const SharedSampleEntry&) = delete;

    const std::string& key() const noexcept { return key_; }
    const LoadedSoundFont& soundFont() const noexcept { return soundFont_; }
    // Diagnostic snapshot delta (usedAfter - usedBefore) captured during load.
    // Under concurrent loads of different keys sharing one Sf2MemoryBudget,
    // this value is approximate metadata only; actual aggregate enforcement
    // remains exact and atomic inside Sf2MemoryBudget.
    std::uint64_t accountedBytes() const noexcept { return accountedBytes_; }
    bool valid() const noexcept { return soundFont_.valid(); }

private:
    std::string key_;
    LoadedSoundFont soundFont_;
    std::uint64_t accountedBytes_{0};
};

// Payload wrapped inside core::InstrumentBundle referencing a shared entry.
// Holds a std::shared_ptr<const SharedSampleEntry> so bundle retirement never
// needs to acquire SamplePool's mutex (eliminating lock-order cycles).
class SamplePoolBundlePayload {
public:
    using DestroyHook = void (*)(void* userContext) noexcept;

    const SharedSampleEntry& entry() const noexcept { return *entry_; }
    std::shared_ptr<const SharedSampleEntry> sharedEntry() const noexcept { return entry_; }

private:
    friend class SamplePool;
    friend void destroySamplePoolBundlePayload(void* rawPayload) noexcept;

    SamplePoolBundlePayload(std::shared_ptr<const SharedSampleEntry> entry,
                            DestroyHook hook,
                            void* context) noexcept
        : entry_(std::move(entry)),
          onDestroyHook_(hook),
          onDestroyContext_(context) {}

    ~SamplePoolBundlePayload() {
        entry_.reset();
        if (onDestroyHook_ != nullptr) {
            onDestroyHook_(onDestroyContext_);
        }
    }

    std::shared_ptr<const SharedSampleEntry> entry_;
    DestroyHook onDestroyHook_{nullptr};
    void* onDestroyContext_{nullptr};
};

struct SamplePoolLoadResult {
    FileSourceError fileError{FileSourceError::none};
    SoundFontLoadError loadError{SoundFontLoadError::none};
    InputCaptureError captureError{InputCaptureError::none};
    ValidationError validationError{ValidationError::none};
    std::shared_ptr<const SharedSampleEntry> entry{};

    bool loaded() const noexcept {
        return fileError == FileSourceError::none &&
               loadError == SoundFontLoadError::none &&
               static_cast<bool>(entry);
    }
};

// Worker/control-thread-only shared SF2 SamplePool.
// Never call any SamplePool method from the real-time audio render callback.
class SamplePool {
public:
    SamplePool() noexcept = default;
    SamplePool(const SamplePool&) = delete;
    SamplePool& operator=(const SamplePool&) = delete;

    // Loads an SF2 file once under `key` (or reuses the existing cached entry
    // if `key` is already loaded). Disk I/O and TSF parsing run OUTSIDE the
    // pool mutex so concurrent lookups never stall behind slow loads.
    // On failure, existing pool entries remain unchanged.
    SamplePoolLoadResult loadOrGetFromFile(
        const std::string& key,
        const std::string& path,
        const ValidationPolicy& validationPolicy,
        const Sf2MemoryBudget& memoryBudget) noexcept;

    // Acquires an immutable core::InstrumentBundle sharing ownership of `key`.
    // Returns nullptr if `key` is not in the pool or allocation fails.
    std::unique_ptr<inpraise::core::InstrumentBundle> acquireBundle(
        const std::string& key,
        SamplePoolBundlePayload::DestroyHook onDestroyHook = nullptr,
        void* onDestroyContext = nullptr) noexcept;

    // Evicts cached entries whose only remaining owner is this SamplePool
    // (use_count() == 1). Entries still held by any queued, active, or retiring
    // InstrumentBundle remain alive until all bundles are destroyed off-RT.
    std::size_t evictUnused() noexcept;

    std::size_t entryCount() const noexcept;
    // Returns total shared_ptr owner count including the pool cache entry itself,
    // or 0 if `key` is not currently cached.
    long useCount(const std::string& key) const noexcept;

private:
    mutable std::mutex poolMutex_{};
    std::unordered_map<std::string, std::shared_ptr<SharedSampleEntry>> entries_{};
};

const SamplePoolBundlePayload* inspectSamplePoolBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept;

} // namespace inpraise::audio::sf2
