#pragma once

#include "TsfSf2Loader.hpp"

#include <cstdint>
#include <cstdio>
#include <string>

namespace inpraise::audio::sf2 {

enum class FileSourceError : std::uint8_t {
    none,
    invalidPath,
    invalidPolicy,
    openFailed,
    seekFailed,
    emptyFile,
    fileTooLarge,
    readFailed,
    fileChangedDuringRead
};

// Worker/control-thread-only bounded file InputSource adapter.
// Never construct, read, or destroy on the real-time audio render thread.
class Sf2FileSource {
public:
    Sf2FileSource() noexcept = default;
    ~Sf2FileSource();
    Sf2FileSource(Sf2FileSource&& other) noexcept;
    Sf2FileSource& operator=(Sf2FileSource&& other) noexcept;
    Sf2FileSource(const Sf2FileSource&) = delete;
    Sf2FileSource& operator=(const Sf2FileSource&) = delete;

    // Opens a file in binary read mode and validates its physical size against
    // `maxSourceBytes` (and INT_MAX) BEFORE any snapshot allocation or full read.
    static FileSourceError open(const std::string& path,
                                std::uint64_t maxSourceBytes,
                                Sf2FileSource& result) noexcept;

    bool valid() const noexcept { return file_ != nullptr; }
    bool failed() const noexcept { return failed_; }
    FileSourceError lastError() const noexcept { return lastError_; }
    std::int64_t fileLengthBytes() const noexcept { return lengthBytes_; }

    // Verifies that the underlying file length has not changed since open().
    // Call after snapshot capture to detect concurrent truncation/growth.
    bool checkUnchanged() const noexcept;

    // Returns a borrowed InputSource view valid only while this Sf2FileSource
    // remains alive and unmoved.
    InputSource inputSource() const noexcept;

    void close() noexcept;

private:
    static std::size_t readAt(void* context,
                              std::uint64_t offset,
                              void* destination,
                              std::size_t requested) noexcept;
    static bool queryFileLength(std::FILE* file, std::int64_t& outLength) noexcept;

    std::FILE* file_{nullptr};
    std::int64_t lengthBytes_{0};
    mutable bool failed_{false};
    mutable FileSourceError lastError_{FileSourceError::none};
};

struct SoundFontFileLoadResult {
    FileSourceError fileError{FileSourceError::none};
    SoundFontLoadResult loadResult{};

    bool loaded() const noexcept {
        return fileError == FileSourceError::none && loadResult.loaded();
    }
};

// Convenience worker/control-thread entry point:
// 1. Opens and validates file size before any allocation.
// 2. Runs existing loadSoundFont() (immutable snapshot -> validate -> patched TSF).
// 3. Re-checks file length to detect concurrent modification during capture.
// All failure paths release temporary allocations and budget reservations.
SoundFontFileLoadResult loadSoundFontFromFile(const std::string& path,
                                              const ValidationPolicy& validationPolicy,
                                              const Sf2MemoryBudget& memoryBudget) noexcept;

} // namespace inpraise::audio::sf2
