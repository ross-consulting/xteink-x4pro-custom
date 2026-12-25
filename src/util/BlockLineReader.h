#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>

// Reads a file line by line through one caller-owned block buffer, from the current position.
// `File` needs size() and int read(void*, size_t). `capacity` must be larger than `maxLine`.
template <typename File>
class BlockLineReader {
 public:
  BlockLineReader(File& file, char* buffer, const size_t capacity, const size_t maxLine)
      : file(file), buffer(buffer), capacity(capacity), maxLine(maxLine), remaining(file.size()) {}

  // The next line without its newline, valid until the next call. A line of maxLine bytes or more
  // comes back empty. nullptr at the end, before an unfinished last line, or on a read error.
  char* next() {
    bool overlong = false;
    while (true) {
      char* const start = buffer + pos;
      const size_t have = length - pos;
      if (void* const found = memchr(start, '\n', have)) {
        char* const newline = static_cast<char*>(found);
        const size_t lineLength = static_cast<size_t>(newline - start);
        pos += lineLength + 1;
        *newline = '\0';
        return overlong || lineLength >= maxLine ? newline : start;
      }
      if (have >= maxLine) overlong = true;
      length = overlong ? 0 : have;
      if (length > 0) memmove(buffer, start, length);
      pos = 0;
      if (!refill()) return nullptr;
    }
  }

  // True once the file returned fewer bytes than it holds.
  bool failed() const { return readFailed; }

 private:
  bool refill() {
    if (readFailed || remaining == 0) return false;
    const int got = file.read(buffer + length, std::min(capacity - length, remaining));
    if (got <= 0) {
      readFailed = true;
      return false;
    }
    length += static_cast<size_t>(got);
    remaining -= static_cast<size_t>(got);
    return true;
  }

  File& file;
  char* buffer;
  size_t capacity;
  size_t maxLine;
  size_t remaining;
  size_t pos = 0;
  size_t length = 0;
  bool readFailed = false;
};
