#pragma once

#include <ImageSource.h>

class Print;
class ZipFile;

class JpegToBmpConverter {
  static bool jpegFileToBmpStreamInternal(ImageSource jpegFile, Print& bmpOut, int targetWidth, int targetHeight,
                                          bool oneBit, bool crop = true, bool originalThresholds = false);

 public:
  static bool jpegFileToBmpStream(ImageSource jpegFile, Print& bmpOut, bool crop = true,
                                  bool originalThresholds = false);
  // Convert to 1-bit BMP (black and white only, no grays) for fast home screen rendering
  static bool jpegFileTo1BitBmpStreamWithSize(ImageSource jpegFile, Print& bmpOut, int targetMaxWidth,
                                              int targetMaxHeight);
};
