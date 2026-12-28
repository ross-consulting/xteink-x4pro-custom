#pragma once

#include <ImageSource.h>

class Print;

class GifToBmpConverter {
  static bool gifFileToBmpStreamInternal(ImageSource gifFile, Print& bmpOut, int targetWidth, int targetHeight,
                                         bool oneBit, bool crop = true, bool originalThresholds = false);

 public:
  static bool gifFileToBmpStream(ImageSource gifFile, Print& bmpOut, bool crop = true, bool originalThresholds = false);
  static bool gifFileTo1BitBmpStreamWithSize(ImageSource gifFile, Print& bmpOut, int targetMaxWidth,
                                             int targetMaxHeight);
};
