#include "BookThumb.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <string>

namespace bookthumb {
namespace {
constexpr char CACHE_DIR[] = "/.crosspoint";
constexpr char HEIGHT_TOKEN[] = "[HEIGHT]";
constexpr char NOCOVER_SENTINEL_SUFFIX[] = ".ncv2";

enum class FileStatus : uint8_t { Missing, EmptyMarker, NonEmpty };

FileStatus statThumbFile(const std::string& path) {
  if (path.empty() || !Storage.exists(path.c_str())) return FileStatus::Missing;
  HalFile file;
  if (!Storage.openFileForRead("BTHM", path.c_str(), file)) return FileStatus::Missing;
  const size_t size = file.fileSize();
  file.close();
  return size > 0 ? FileStatus::NonEmpty : FileStatus::EmptyMarker;
}

std::string noCoverSentinelPath(const std::string& thumbPath) { return thumbPath + NOCOVER_SENTINEL_SUFFIX; }

void writeNoCoverSentinel(const std::string& thumbPath) {
  const std::string sentinel = noCoverSentinelPath(thumbPath);
  HalFile f = Storage.open(sentinel.c_str(), O_WRONLY | O_CREAT);
  if (f) f.close();
}
}  // namespace

std::string thumbPathFor(const std::string& pattern, const int height) {
  if (pattern.empty() || height <= 0) return {};
  const size_t pos = pattern.find(HEIGHT_TOKEN);
  if (pos == std::string::npos) return pattern;
  std::string resolved = pattern;
  resolved.replace(pos, sizeof(HEIGHT_TOKEN) - 1, std::to_string(height));
  return resolved;
}

std::string pathPattern(const std::string& bookPath) {
  if (bookPath.empty()) return {};
  if (FsHelpers::hasReflowableBookExtension(bookPath)) {
    auto epub = makeUniqueNoThrow<Epub>(bookPath, CACHE_DIR);
    return epub ? epub->getThumbBmpPath() : std::string();
  }
  if (FsHelpers::hasXtcExtension(bookPath)) {
    auto xtc = makeUniqueNoThrow<Xtc>(bookPath, CACHE_DIR);
    return xtc ? xtc->getThumbBmpPath() : std::string();
  }
  return {};
}

bool isReady(const std::string& pattern, const int height) {
  return statThumbFile(thumbPathFor(pattern, height)) == FileStatus::NonEmpty;
}

Result generate(const std::string& bookPath, const int height) {
  if (bookPath.empty() || height <= 0) return Result::Failed;

  if (FsHelpers::hasReflowableBookExtension(bookPath)) {
    auto epub = makeUniqueNoThrow<Epub>(bookPath, CACHE_DIR);
    if (!epub) {
      LOG_ERR("BTHM", "OOM: cover EPUB");
      return Result::Failed;
    }
    const std::string thumbPath = epub->getThumbBmpPath(height);
    const FileStatus initial = statThumbFile(thumbPath);
    if (initial == FileStatus::NonEmpty) return Result::Ready;
    const std::string sentinel = noCoverSentinelPath(thumbPath);
    if (Storage.exists(sentinel.c_str())) return Result::NoCover;
    if (initial == FileStatus::EmptyMarker) {
      // Legacy 0-byte marker from older discovery logic: delete and retry once.
      Storage.remove(thumbPath.c_str());
    }

    if (Txt::isTxtOrMd(bookPath)) {
      const std::string companionCover = Txt::findCompanionCoverImage(bookPath);
      if (companionCover.empty()) {
        epub->setupCacheDir();
        writeNoCoverSentinel(thumbPath);
        return Result::NoCover;
      }
      epub->setupCacheDir();
      if (!Txt::convertCoverImageToBmp(companionCover, thumbPath, height)) return Result::Failed;
      return statThumbFile(thumbPath) == FileStatus::NonEmpty ? Result::Ready : Result::Failed;
    }

    const bool ok = epub->generateThumbBmpFromSource(height);
    const FileStatus after = statThumbFile(thumbPath);
    if (ok && after == FileStatus::NonEmpty) return Result::Ready;
    if (after == FileStatus::EmptyMarker) {
      writeNoCoverSentinel(thumbPath);
      return Result::NoCover;
    }
    return Result::Failed;
  }

  if (FsHelpers::hasXtcExtension(bookPath)) {
    auto xtc = makeUniqueNoThrow<Xtc>(bookPath, CACHE_DIR);
    if (!xtc) {
      LOG_ERR("BTHM", "OOM: cover XTC");
      return Result::Failed;
    }
    const std::string thumbPath = xtc->getThumbBmpPath(height);
    const FileStatus initial = statThumbFile(thumbPath);
    if (initial == FileStatus::NonEmpty) return Result::Ready;
    const std::string sentinel = noCoverSentinelPath(thumbPath);
    if (Storage.exists(sentinel.c_str())) return Result::NoCover;
    if (initial == FileStatus::EmptyMarker) {
      Storage.remove(thumbPath.c_str());
    }
    if (!xtc->load()) return Result::Failed;
    const bool ok = xtc->generateThumbBmp(height);
    const FileStatus after = statThumbFile(thumbPath);
    if (ok && after == FileStatus::NonEmpty) return Result::Ready;
    if (after == FileStatus::EmptyMarker) {
      writeNoCoverSentinel(thumbPath);
      return Result::NoCover;
    }
    return Result::Failed;
  }

  return Result::NoCover;
}

}  // namespace bookthumb
