#pragma once

#include <HalStorage.h>

#include <cstring>

enum class BmpRowOrder { BottomUp, TopDown };

// Header size of the real function: 54 bytes plus the palette.
inline bool writeBmpHeader(HalFile& out, int, int, const int bitsPerPixel, BmpRowOrder) {
  const uint8_t header[70] = {'B', 'M'};
  const size_t size = 54 + (size_t{4} << bitsPerPixel);
  return out.write(header, size) == size;
}
