#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "util/BlockLineReader.h"

namespace {
constexpr size_t MAX_LINE = 8;
constexpr size_t CAPACITY = 12;

struct FakeFile {
  std::string bytes;
  int readsBeforeFailure = -1;
  int failureResult = -1;
  size_t pos = 0;

  size_t size() const { return bytes.size(); }
  int read(void* out, const size_t count) {
    if (readsBeforeFailure == 0) return failureResult;
    if (readsBeforeFailure > 0) --readsBeforeFailure;
    const size_t got = std::min(count, bytes.size() - pos);
    memcpy(out, bytes.data() + pos, got);
    pos += got;
    return static_cast<int>(got);
  }
};

struct Result {
  std::vector<std::string> lines;
  bool failed;
};

Result readAll(FakeFile file) {
  char buffer[CAPACITY];
  BlockLineReader<FakeFile> reader(file, buffer, sizeof(buffer), MAX_LINE);
  Result result{};
  while (const char* line = reader.next()) result.lines.emplace_back(line);
  result.failed = reader.failed();
  return result;
}

using Lines = std::vector<std::string>;

TEST(BlockLineReader, JoinsLinesAcrossBlockEdges) {
  const Result result = readAll({"abcde\nfghij\n\nklmnopq\nr\n"});
  EXPECT_EQ(result.lines, (Lines{"abcde", "fghij", "", "klmnopq", "r"}));
  EXPECT_FALSE(result.failed);
}

TEST(BlockLineReader, OverlongLinesComeBackEmpty) {
  // 7 bytes fit, 8 do not, nor does a line longer than the buffer.
  const Result result = readAll({"1234567\n12345678\nok\n" + std::string(50, 'x') + "\nend\n"});
  EXPECT_EQ(result.lines, (Lines{"1234567", "", "ok", "", "end"}));
  EXPECT_FALSE(result.failed);
}

TEST(BlockLineReader, UnfinishedLastLineIsNotReturned) {
  for (const std::string& tail : {std::string("torn"), std::string(8, 'x'), std::string(50, 'x')}) {
    const Result result = readAll({"one\n" + tail});
    EXPECT_EQ(result.lines, (Lines{"one"}));
    EXPECT_FALSE(result.failed);
  }
  EXPECT_TRUE(readAll({""}).lines.empty());
}

TEST(BlockLineReader, ReportsReadErrorsAfterTheCompleteLines) {
  for (const int failure : {-1, 0}) {
    const Result result = readAll({"one\ntwo\nthree\nfour\n", 1, failure});
    EXPECT_EQ(result.lines, (Lines{"one", "two"}));
    EXPECT_TRUE(result.failed);
  }
}
}  // namespace
