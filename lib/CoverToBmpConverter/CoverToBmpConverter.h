#pragma once

#include <ImageSource.h>

#include <atomic>
#include <string>

class CoverToBmpConverter {
 public:
  // Converts a JPEG, PNG or GIF file to BMP; a BMP is copied unchanged and ignores all options.
  // destBmpPath must not exist and appears only when complete. A thumbHeight above 0 makes a 1-bit thumbnail
  // and ignores cropped and originalThresholds. Setting `cancel` meanwhile ends the work and returns false.
  static bool coverFileToBmpFile(const std::string& imagePath, const std::string& destBmpPath, int thumbHeight = 0,
                                 bool cropped = false, bool originalThresholds = false,
                                 const std::atomic<bool>* cancel = nullptr);
  // The same for an image already open or in memory; the extension of imageName tells its format.
  static bool coverToBmpFile(ImageSource image, const std::string& imageName, const std::string& destBmpPath,
                             int thumbHeight = 0, bool cropped = false, bool originalThresholds = false,
                             const std::atomic<bool>* cancel = nullptr);
};
