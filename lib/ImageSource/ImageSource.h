#pragma once

#include <HalStorage.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Image bytes for a decoder, from an open file or from memory. Copies share the file's position. Owns nothing.
class ImageSource {
  HalFile* file = nullptr;
  const uint8_t* data = nullptr;
  size_t length = 0;
  size_t pos = 0;

 public:
  // Implicit, so that converters accept an open file directly.
  ImageSource(HalFile& file) : file(&file) {}  // NOLINT(google-explicit-constructor)
  ImageSource(const uint8_t* data, const size_t length) : data(data), length(length) {}

  explicit operator bool() const { return file ? static_cast<bool>(*file) : data != nullptr; }
  bool inMemory() const { return data != nullptr; }
  size_t size() { return file ? file->size() : length; }

  int read(void* out, const size_t count) {
    if (file) return file->read(out, count);
    const size_t n = std::min(count, length - pos);
    if (n > 0) std::memcpy(out, data + pos, n);
    pos += n;
    return static_cast<int>(n);
  }
  bool seek(const size_t target) {
    if (file) return file->seek(target);
    if (target > length) return false;
    pos = target;
    return true;
  }
  bool seekCur(const size_t forward) {
    if (file) return file->seekCur(static_cast<int64_t>(forward));
    return forward <= length - pos && seek(pos + forward);
  }
};
