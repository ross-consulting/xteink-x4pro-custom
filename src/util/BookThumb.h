#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace bookthumb {

enum class Result : uint8_t {
  Ready,
  NoCover,
  Failed,
};

enum class Probe : uint8_t {
  Ready,
  Missing,
  NoCover,
};

// Returns the thumbnail path pattern (with [HEIGHT] placeholder) for EPUB/TXT/MD/XTC books.
std::string pathPattern(const std::string& bookPath);

// Fast zero-I/O thumbnail path pattern derived directly from CLIX index metadata
// (fileSize + modificationTime), avoiding opening the book file just to stat it.
std::string pathPatternFast(const std::string& bookPath, uint64_t fileSize, uint32_t modificationTime);

// Resolves the concrete thumbnail path by substituting [HEIGHT] with height.
std::string thumbPathFor(const std::string& pattern, int height);

// Single-pass storage probe: Ready (non-empty BMP), NoCover (.ncv2 sentinel present), or Missing.
Probe probe(const std::string& pattern, int height);

// True iff the cached thumbnail exists on storage and has non-zero size (not a 0-byte no-cover marker).
bool isReady(const std::string& pattern, int height);

// Generates and caches the thumbnail on demand for an unopened or opened book.
// Legacy 0-byte markers (without a current-version .ncv2 sentinel) are deleted and retried once.
// If outPattern is non-null and Result::Ready is returned, writes the authoritative pattern used.
// Setting `cancel` meanwhile ends an EPUB or text cover early with Result::Failed; nothing is cached for it.
Result generate(const std::string& bookPath, int height, std::string* outPattern = nullptr,
                const std::atomic<bool>* cancel = nullptr);

}  // namespace bookthumb
