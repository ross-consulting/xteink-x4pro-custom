#pragma once

#include <string>

#include "LibraryIndexFile.h"

namespace library {

struct NextInSeries {
  std::string path;
  float rank = 0.0f;
};

// The book that follows `bookPath` in its series: the lowest number above its own whose
// path passes `exists` (the index can be older than the card).
// False when the book is not in the index, has no series number, or is the last one.
bool findNextInSeries(LibraryIndexFile& index, const std::string& bookPath, bool (*exists)(const char* path),
                      NextInSeries& out);

}  // namespace library
