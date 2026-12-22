#pragma once

#include <cstdint>
#include <string>

namespace bookthumb {

enum class Result : uint8_t {
  Ready,
  NoCover,
  Failed,
};

// Returns the thumbnail path pattern (with [HEIGHT] placeholder) for EPUB/TXT/MD/XTC books.
std::string pathPattern(const std::string& bookPath);

// Resolves the concrete thumbnail path by substituting [HEIGHT] with height.
std::string thumbPathFor(const std::string& pattern, int height);

// True iff the cached thumbnail exists on storage and has non-zero size (not a 0-byte no-cover marker).
bool isReady(const std::string& pattern, int height);

// Generates and caches the thumbnail on demand for an unopened or opened book.
// Legacy 0-byte markers (without a current-version .ncv2 sentinel) are deleted and retried once.
Result generate(const std::string& bookPath, int height);

}  // namespace bookthumb
