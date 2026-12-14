#include "Sf2FileSource.hpp"

#include <limits>
#include <utility>

namespace inpraise::audio::sf2 {

namespace {

bool seekAbsolute(std::FILE* file, std::int64_t offset) noexcept {
    if (file == nullptr || offset < 0) {
        return false;
    }
#if defined(_WIN32)
    return _fseeki64(file, offset, SEEK_SET) == 0;
#else
    return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

bool tellAbsolute(std::FILE* file, std::int64_t& outPos) noexcept {
    if (file == nullptr) {
        return false;
    }
#if defined(_WIN32)
    const __int64 pos = _ftelli64(file);
#else
    const off_t pos = ftello(file);
#endif
    if (pos < 0) {
        return false;
    }
    outPos = static_cast<std::int64_t>(pos);
    return true;
}

} // namespace

Sf2FileSource::~Sf2FileSource() {
    close();
}

Sf2FileSource::Sf2FileSource(Sf2FileSource&& other) noexcept
    : file_(std::exchange(other.file_, nullptr)),
      lengthBytes_(std::exchange(other.lengthBytes_, 0)),
      failed_(std::exchange(other.failed_, false)),
      lastError_(std::exchange(other.lastError_, FileSourceError::none)) {}

Sf2FileSource& Sf2FileSource::operator=(Sf2FileSource&& other) noexcept {
    if (this != &other) {
        close();
        file_ = std::exchange(other.file_, nullptr);
        lengthBytes_ = std::exchange(other.lengthBytes_, 0);
        failed_ = std::exchange(other.failed_, false);
        lastError_ = std::exchange(other.lastError_, FileSourceError::none);
    }
    return *this;
}

void Sf2FileSource::close() noexcept {
    if (file_ != nullptr) {
        std::fclose(file_);
        file_ = nullptr;
    }
    lengthBytes_ = 0;
    failed_ = false;
    lastError_ = FileSourceError::none;
}

bool Sf2FileSource::queryFileLength(std::FILE* file, std::int64_t& outLength) noexcept {
    if (file == nullptr) {
        return false;
    }
    std::int64_t savedPos = 0;
    if (!tellAbsolute(file, savedPos)) {
        return false;
    }
#if defined(_WIN32)
    if (_fseeki64(file, 0, SEEK_END) != 0) {
        return false;
    }
#else
    if (fseeko(file, 0, SEEK_END) != 0) {
        return false;
    }
#endif
    std::int64_t endPos = 0;
    const bool gotEnd = tellAbsolute(file, endPos);
    const bool restored = seekAbsolute(file, savedPos);
    if (!gotEnd || !restored || endPos < 0) {
        return false;
    }
    outLength = endPos;
    return true;
}

FileSourceError Sf2FileSource::open(const std::string& path,
                                    std::uint64_t maxSourceBytes,
                                    Sf2FileSource& result) noexcept {
    result.close();

    if (path.empty()) {
        return FileSourceError::invalidPath;
    }
    if (maxSourceBytes == 0U ||
        maxSourceBytes > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        return FileSourceError::invalidPolicy;
    }

    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return FileSourceError::openFailed;
    }

    std::int64_t fileLength = 0;
    if (!queryFileLength(file, fileLength)) {
        std::fclose(file);
        return FileSourceError::seekFailed;
    }
    if (fileLength == 0) {
        std::fclose(file);
        return FileSourceError::emptyFile;
    }
    if (static_cast<std::uint64_t>(fileLength) > maxSourceBytes) {
        std::fclose(file);
        return FileSourceError::fileTooLarge;
    }

    result.file_ = file;
    result.lengthBytes_ = fileLength;
    result.failed_ = false;
    result.lastError_ = FileSourceError::none;
    return FileSourceError::none;
}

bool Sf2FileSource::checkUnchanged() const noexcept {
    if (file_ == nullptr) {
        return false;
    }
    std::int64_t currentLength = 0;
    if (!queryFileLength(file_, currentLength)) {
        failed_ = true;
        lastError_ = FileSourceError::seekFailed;
        return false;
    }
    if (currentLength != lengthBytes_) {
        failed_ = true;
        lastError_ = FileSourceError::fileChangedDuringRead;
        return false;
    }
    return true;
}

InputSource Sf2FileSource::inputSource() const noexcept {
    return InputSource{
        const_cast<Sf2FileSource*>(this),
        lengthBytes_,
        &Sf2FileSource::readAt
    };
}

std::size_t Sf2FileSource::readAt(void* context,
                                  std::uint64_t offset,
                                  void* destination,
                                  std::size_t requested) noexcept {
    auto* self = static_cast<Sf2FileSource*>(context);
    if (self == nullptr || self->file_ == nullptr || self->failed_) {
        return 0U;
    }
    if (requested == 0U) {
        return 0U;
    }
    if (destination == nullptr || self->lengthBytes_ < 0) {
        self->failed_ = true;
        self->lastError_ = FileSourceError::readFailed;
        return 0U;
    }

    const std::uint64_t fileLen = static_cast<std::uint64_t>(self->lengthBytes_);
    if (offset > fileLen || static_cast<std::uint64_t>(requested) > (fileLen - offset)) {
        self->failed_ = true;
        self->lastError_ = FileSourceError::readFailed;
        return 0U;
    }

    if (!seekAbsolute(self->file_, static_cast<std::int64_t>(offset))) {
        self->failed_ = true;
        self->lastError_ = FileSourceError::seekFailed;
        return 0U;
    }

    const std::size_t bytesRead = std::fread(destination, 1U, requested, self->file_);
    if (bytesRead != requested || std::ferror(self->file_) != 0) {
        self->failed_ = true;
        self->lastError_ = FileSourceError::readFailed;
        return 0U;
    }

    return bytesRead;
}

SoundFontFileLoadResult loadSoundFontFromFile(const std::string& path,
                                              const ValidationPolicy& validationPolicy,
                                              const Sf2MemoryBudget& memoryBudget) noexcept {
    SoundFontFileLoadResult out{};
    if (!memoryBudget.valid()) {
        out.loadResult.error = SoundFontLoadError::invalidBudget;
        return out;
    }

    Sf2FileSource fileSource;
    const FileSourceError openErr = Sf2FileSource::open(path, validationPolicy.maxSourceBytes, fileSource);
    if (openErr != FileSourceError::none) {
        out.fileError = openErr;
        out.loadResult.error = SoundFontLoadError::inputCaptureFailed;
        return out;
    }

    out.loadResult = loadSoundFont(fileSource.inputSource(), validationPolicy, memoryBudget);

    if (out.loadResult.loaded()) {
        if (!fileSource.checkUnchanged()) {
            out.fileError = fileSource.lastError();
            out.loadResult.soundFont.reset();
            out.loadResult.error = SoundFontLoadError::inputCaptureFailed;
        }
    } else if (fileSource.failed()) {
        out.fileError = fileSource.lastError();
    }

    return out;
}

} // namespace inpraise::audio::sf2
