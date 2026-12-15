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
    // Leaf control-plane mutex serializing EVERY tsf_copy() and tsf_close()
    // sharing this entry's non-atomic TSF refCount.
    // Lock order:
    //   SamplePool::poolMutex_ -> tsfLifecycleMutex_
    //   AudioCore::retirementConsumerMutex_ -> tsfLifecycleMutex_
    // Never acquire any other mutex while holding tsfLifecycleMutex_.
    std::mutex& tsfLifecycleMutex() const noexcept { return tsfLifecycleMutex_; }

    LoadedSoundFont cloneWithMaxVoices(int maxVoices,
                                       int sampleRate,
                                       const Sf2MemoryBudget& cloneBudget) const noexcept;
    void closeClone(LoadedSoundFont& clone) const noexcept;

    // Diagnostic snapshot delta (usedAfter - usedBefore) captured during load.
    // Under concurrent loads of different keys sharing one Sf2MemoryBudget,
    // this value is approximate metadata only; actual aggregate enforcement
    // remains exact and atomic inside Sf2MemoryBudget.
    std::uint64_t accountedBytes() const noexcept { return accountedBytes_; }
    bool valid() const noexcept { return soundFont_.valid(); }

private:
    std::string key_;
    mutable std::mutex tsfLifecycleMutex_{};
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

    // M3-1A: Control/worker-thread only. Acquires an InstrumentBundle owning a
    // dedicated preallocated TSF runtime clone sharing `key`'s immutable sample
    // data. Both tsf_copy()/tsf_set_max_voices() and off-RT tsf_close() are
    // serialized under SharedSampleEntry::tsfLifecycleMutex() inside an active
    // Sf2MemoryBudget scope.
    std::unique_ptr<inpraise::core::InstrumentBundle> acquirePreparedCloneBundle(
        const std::string& key,
        int maxVoices,
        int sampleRate,
        const Sf2MemoryBudget& cloneBudget,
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

// Payload owning one preallocated per-slot TSF runtime clone plus a shared_ptr
// back to the originating SharedSampleEntry so clone destruction can always
// acquire entry_->tsfLifecycleMutex() safely off-RT.
class SamplePoolCloneBundlePayload {
public:
    using DestroyHook = void (*)(void* userContext) noexcept;

    const SharedSampleEntry& entry() const noexcept { return *entry_; }
    const LoadedSoundFont& clone() const noexcept { return clone_; }
    LoadedSoundFont& mutableClone() noexcept { return clone_; }

private:
    friend class SamplePool;
    friend void destroySamplePoolCloneBundlePayload(void* rawPayload) noexcept;

    SamplePoolCloneBundlePayload(std::shared_ptr<const SharedSampleEntry> entry,
                                 LoadedSoundFont&& clone,
                                 DestroyHook hook,
                                 void* context) noexcept
        : entry_(std::move(entry)),
          clone_(std::move(clone)),
          onDestroyHook_(hook),
          onDestroyContext_(context) {}

    ~SamplePoolCloneBundlePayload() {
        if (entry_) {
            entry_->closeClone(clone_);
            entry_.reset();
        } else {
            clone_.reset();
        }
        if (onDestroyHook_ != nullptr) {
            onDestroyHook_(onDestroyContext_);
        }
    }

    std::shared_ptr<const SharedSampleEntry> entry_;
    LoadedSoundFont clone_;
    DestroyHook onDestroyHook_{nullptr};
    void* onDestroyContext_{nullptr};
};

const SamplePoolBundlePayload* inspectSamplePoolBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept;

const SamplePoolCloneBundlePayload* inspectSamplePoolCloneBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept;

} // namespace inpraise::audio::sf2
