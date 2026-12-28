#pragma once

#include <ImageSource.h>

class Print;

class PngToBmpConverter {
  static bool pngFileToBmpStreamInternal(ImageSource pngFile, Print& bmpOut, int targetWidth, int targetHeight,
                                         bool oneBit, bool crop = true, bool originalThresholds = false);

 public:
  static bool pngFileToBmpStream(ImageSource pngFile, Print& bmpOut, bool crop = true, bool originalThresholds = false);
  static bool pngFileTo1BitBmpStreamWithSize(ImageSource pngFile, Print& bmpOut, int targetMaxWidth,
                                             int targetMaxHeight);
};
