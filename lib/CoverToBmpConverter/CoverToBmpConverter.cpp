#include "CoverToBmpConverter.h"

#include <FsHelpers.h>
#include <GifToBmpConverter.h>
#include <HalStorage.h>
#include <JpegToBmpConverter.h>
#include <Logging.h>
#include <PngToBmpConverter.h>

#include "CancellablePrint.h"

bool CoverToBmpConverter::coverFileToBmpFile(const std::string& imagePath, const std::string& destBmpPath,
                                             int thumbHeight, bool cropped, bool originalThresholds,
                                             const std::atomic<bool>* cancel) {
  if (!Storage.exists(imagePath.c_str())) return false;

  HalFile src;
  return Storage.openFileForRead("CVR", imagePath, src) &&
         coverToBmpFile(src, imagePath, destBmpPath, thumbHeight, cropped, originalThresholds, cancel);
}

bool CoverToBmpConverter::coverToBmpFile(ImageSource src, const std::string& imageName, const std::string& destBmpPath,
                                         int thumbHeight, bool cropped, bool originalThresholds,
                                         const std::atomic<bool>* cancel) {
  const bool isBmp = FsHelpers::hasBmpExtension(imageName);
  const bool isJpg = FsHelpers::hasJpgExtension(imageName);
  const bool isPng = FsHelpers::hasPngExtension(imageName);
  const bool isGif = FsHelpers::hasGifExtension(imageName);
  if (!isBmp && !isJpg && !isPng && !isGif) return false;

  // Callers treat an existing destBmpPath as complete, so only a finished file may get that name.
  const std::string tempPath = destBmpPath + ".tmp";
  HalFile dst;
  if (!Storage.openFileForWrite("CVR", tempPath, dst)) return false;

  CancellablePrint out(dst, cancel);
  bool success = false;
  if (isBmp) {
    uint8_t buf[128];
    int n;
    success = true;
    while ((n = src.read(buf, sizeof(buf))) > 0) {
      if (out.write(buf, n) != static_cast<size_t>(n)) {
        success = false;
        break;
      }
    }
    if (n < 0) {
      success = false;
    }
  } else if (thumbHeight > 0) {
    // 1-bit thumbnails let Home draw without gray passes.
    const int targetWidth = thumbHeight * 0.6;
    const int targetHeight = thumbHeight;
    if (isJpg) {
      success = JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(src, out, targetWidth, targetHeight);
    } else if (isPng) {
      success = PngToBmpConverter::pngFileTo1BitBmpStreamWithSize(src, out, targetWidth, targetHeight);
    } else if (isGif) {
      success = GifToBmpConverter::gifFileTo1BitBmpStreamWithSize(src, out, targetWidth, targetHeight);
    }
  } else {
    if (isJpg) {
      success = JpegToBmpConverter::jpegFileToBmpStream(src, out, cropped, originalThresholds);
    } else if (isPng) {
      success = PngToBmpConverter::pngFileToBmpStream(src, out, cropped, originalThresholds);
    } else if (isGif) {
      success = GifToBmpConverter::gifFileToBmpStream(src, out, cropped, originalThresholds);
    }
  }

  success = dst.close() && success;
  success = success && Storage.rename(tempPath.c_str(), destBmpPath.c_str());

  if (!success) {
    LOG_ERR("CVR", "Failed to generate cover BMP: %s", destBmpPath.c_str());
    Storage.remove(tempPath.c_str());
  }

  return success;
}
