#include "SamplePool.hpp"

#include <new>
#include <utility>
#include <vector>

namespace inpraise::audio::sf2 {

void destroySamplePoolBundlePayload(void* rawPayload) noexcept {
    delete static_cast<SamplePoolBundlePayload*>(rawPayload);
}

void destroySamplePoolCloneBundlePayload(void* rawPayload) noexcept {
    delete static_cast<SamplePoolCloneBundlePayload*>(rawPayload);
}

LoadedSoundFont SharedSampleEntry::cloneWithMaxVoices(
    int maxVoices,
    int sampleRate,
    const Sf2MemoryBudget& cloneBudget) const noexcept {
    const std::lock_guard<std::mutex> lock(tsfLifecycleMutex_);
    return soundFont_.cloneWithMaxVoices(maxVoices, sampleRate, cloneBudget);
}

void SharedSampleEntry::closeClone(LoadedSoundFont& clone) const noexcept {
    const std::lock_guard<std::mutex> lock(tsfLifecycleMutex_);
    clone.reset();
}

SamplePoolLoadResult SamplePool::loadOrGetFromFile(
    const std::string& key,
    const std::string& path,
    const ValidationPolicy& validationPolicy,
    const Sf2MemoryBudget& memoryBudget) noexcept {
    SamplePoolLoadResult out{};
    if (key.empty()) {
        out.fileError = FileSourceError::invalidPath;
        out.loadError = SoundFontLoadError::inputCaptureFailed;
        return out;
    }
    if (!memoryBudget.valid()) {
        out.loadError = SoundFontLoadError::invalidBudget;
        return out;
    }

    // Fast path: reuse existing immutable entry if already cached.
    {
        const std::lock_guard<std::mutex> lock(poolMutex_);
        const auto it = entries_.find(key);
        if (it != entries_.end()) {
            out.entry = it->second;
            return out;
        }
    }

    // Slow path: perform bounded file I/O, validation, and TSF parsing OUTSIDE
    // poolMutex_. `accounted` is a diagnostic snapshot delta (usedAfter -
    // usedBefore) and may be approximate when other workers concurrently load
    // different keys against the same shared Sf2MemoryBudget. Actual budget
    // enforcement remains strictly atomic per allocation inside Sf2MemoryBudget.
    const std::uint64_t usedBefore = memoryBudget.snapshot().usedBytes;
    SoundFontFileLoadResult loaded = loadSoundFontFromFile(path, validationPolicy, memoryBudget);
    if (!loaded.loaded()) {
        out.fileError = loaded.fileError;
        out.loadError = loaded.loadResult.error;
        out.captureError = loaded.loadResult.captureError;
        out.validationError = loaded.loadResult.validationError;
        return out;
    }
    const std::uint64_t usedAfter = memoryBudget.snapshot().usedBytes;
    const std::uint64_t accounted = (usedAfter >= usedBefore) ? (usedAfter - usedBefore) : 0ULL;

    std::shared_ptr<SharedSampleEntry> candidate;
    try {
        candidate = std::make_shared<SharedSampleEntry>(
            key, std::move(loaded.loadResult.soundFont), accounted);
    } catch (...) {
        loaded.loadResult.soundFont.reset();
        out.loadError = SoundFontLoadError::inputCaptureFailed;
        return out;
    }

    std::shared_ptr<SharedSampleEntry> discarded;
    {
        const std::lock_guard<std::mutex> lock(poolMutex_);
        const auto [it, inserted] = entries_.emplace(key, candidate);
        if (inserted) {
            out.entry = candidate;
        } else {
            // Another worker loaded the same key concurrently; keep the first
            // entry and destroy our duplicate outside poolMutex_.
            out.entry = it->second;
            discarded = std::move(candidate);
        }
    }
    discarded.reset();
    return out;
}

std::unique_ptr<inpraise::core::InstrumentBundle> SamplePool::acquireBundle(
    const std::string& key,
    SamplePoolBundlePayload::DestroyHook onDestroyHook,
    void* onDestroyContext) noexcept {
    std::shared_ptr<const SharedSampleEntry> entry;
    {
        const std::lock_guard<std::mutex> lock(poolMutex_);
        const auto it = entries_.find(key);
        if (it == entries_.end()) {
            return {};
        }
        entry = it->second;
    }

    const std::size_t accounted = static_cast<std::size_t>(entry->accountedBytes());
    SamplePoolBundlePayload* payload = new (std::nothrow) SamplePoolBundlePayload(
        std::move(entry), onDestroyHook, onDestroyContext);
    if (payload == nullptr) {
        return {};
    }

    auto bundle = inpraise::core::InstrumentBundle::create(
        payload, accounted, &destroySamplePoolBundlePayload);
    if (!bundle) {
        // InstrumentBundle shell allocation failed: clear hook and destroy
        // payload off-RT so refcount decrements cleanly.
        payload->onDestroyHook_ = nullptr;
        payload->onDestroyContext_ = nullptr;
        delete payload;
        return {};
    }
    return bundle;
}

std::unique_ptr<inpraise::core::InstrumentBundle> SamplePool::acquirePreparedCloneBundle(
    const std::string& key,
    int maxVoices,
    int sampleRate,
    const Sf2MemoryBudget& cloneBudget,
    SamplePoolBundlePayload::DestroyHook onDestroyHook,
    void* onDestroyContext) noexcept {
    std::shared_ptr<const SharedSampleEntry> entry;
    {
        // Release poolMutex_ before acquiring leaf tsfLifecycleMutex_.
        const std::lock_guard<std::mutex> lock(poolMutex_);
        const auto it = entries_.find(key);
        if (it == entries_.end()) {
            return {};
        }
        entry = it->second;
    }

    const std::uint64_t usedBefore = cloneBudget.valid() ? cloneBudget.snapshot().usedBytes : 0ULL;
    LoadedSoundFont clone = entry->cloneWithMaxVoices(maxVoices, sampleRate, cloneBudget);
    if (!clone.valid()) {
        return {};
    }
    const std::uint64_t usedAfter = cloneBudget.valid() ? cloneBudget.snapshot().usedBytes : 0ULL;
    const std::size_t accounted = static_cast<std::size_t>(
        (usedAfter >= usedBefore) ? (usedAfter - usedBefore) : 0ULL);

    SamplePoolCloneBundlePayload* payload = new (std::nothrow) SamplePoolCloneBundlePayload(
        std::move(entry), std::move(clone), onDestroyHook, onDestroyContext);
    if (payload == nullptr) {
        // `entry` and `clone` were moved into the ctor args only if operator new succeeded;
        // on failure they remain in scope and clone is closed via entry->closeClone?
        // Clean up safely if clone is still valid.
        if (clone.valid() && entry) {
            entry->closeClone(clone);
        }
        return {};
    }

    auto bundle = inpraise::core::InstrumentBundle::create(
        payload, accounted, &destroySamplePoolCloneBundlePayload);
    if (!bundle) {
        payload->onDestroyHook_ = nullptr;
        payload->onDestroyContext_ = nullptr;
        delete payload;
        return {};
    }
    return bundle;
}

std::size_t SamplePool::evictUnused() noexcept {
    // Collect evicted entries while holding poolMutex_, then destroy their
    // underlying TSF objects OUTSIDE the lock.
    std::vector<std::shared_ptr<SharedSampleEntry>> evicted;
    {
        const std::lock_guard<std::mutex> lock(poolMutex_);
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->second.use_count() == 1L) {
                try {
                    // Copy first so if vector growth throws std::bad_alloc,
                    // entries_ retains intact ownership and noexcept holds.
                    evicted.push_back(it->second);
                } catch (...) {
                    break;
                }
                it = entries_.erase(it);
            } else {
                ++it;
            }
        }
    }
    const std::size_t count = evicted.size();
    evicted.clear();
    return count;
}

std::size_t SamplePool::entryCount() const noexcept {
    const std::lock_guard<std::mutex> lock(poolMutex_);
    return entries_.size();
}

long SamplePool::useCount(const std::string& key) const noexcept {
    const std::lock_guard<std::mutex> lock(poolMutex_);
    const auto it = entries_.find(key);
    if (it == entries_.end()) {
        return 0L;
    }
    return it->second.use_count();
}

const SamplePoolBundlePayload* inspectSamplePoolBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept {
    if (bundle == nullptr || bundle->payload() == nullptr ||
        !bundle->hasDestroyer(&destroySamplePoolBundlePayload)) {
        return nullptr;
    }
    return static_cast<const SamplePoolBundlePayload*>(bundle->payload());
}

const SamplePoolCloneBundlePayload* inspectSamplePoolCloneBundle(
    const inpraise::core::InstrumentBundle* bundle) noexcept {
    if (bundle == nullptr || bundle->payload() == nullptr ||
        !bundle->hasDestroyer(&destroySamplePoolCloneBundlePayload)) {
        return nullptr;
    }
    return static_cast<const SamplePoolCloneBundlePayload*>(bundle->payload());
}

} // namespace inpraise::audio::sf2
