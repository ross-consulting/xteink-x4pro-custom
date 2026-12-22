#include <gtest/gtest.h>

#include <string>

#include "BookStatsStore.h"

namespace {

class BookStatsStoreTest : public ::testing::Test {
 protected:
  void SetUp() override {
    BOOK_STATS.clear();
    BOOK_STATS.saveCount = 0;
    BOOK_STATS.clearResaveRequested();
  }
};

TEST_F(BookStatsStoreTest, AccumulatesSessionsAndIgnoresEmpty) {
  BOOK_STATS.recordSession("/a.epub", "A", "Author1", 10, 60, 1000, false);
  BOOK_STATS.recordSession("/a.epub", "A", "Author1", 5, 30, 2000, false);
  BOOK_STATS.recordSession("/b.epub", "B", "Author2", 0, 0, 3000, false);

  EXPECT_EQ(BOOK_STATS.saveCount, 2);
  EXPECT_EQ(BOOK_STATS.totals().pages, 15u);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 90ull);
  EXPECT_EQ(BOOK_STATS.totals().completed, 0u);

  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 1u);
  EXPECT_EQ(stats[0].path, "/a.epub");
  EXPECT_EQ(stats[0].pagesRead, 15u);
  EXPECT_EQ(stats[0].activeSeconds, 90ull);
}

TEST_F(BookStatsStoreTest, CountsCompletionOncePerPath) {
  BOOK_STATS.recordSession("/x.epub", "X", "AuthorX", 10, 60, 1000, false);
  BOOK_STATS.recordSession("/x.epub", "X", "AuthorX", 5, 30, 2000, true);
  BOOK_STATS.recordSession("/x.epub", "X", "AuthorX", 5, 30, 3000, true);

  EXPECT_EQ(BOOK_STATS.totals().completed, 1u);
  EXPECT_EQ(BOOK_STATS.totals().pages, 20u);
}

TEST_F(BookStatsStoreTest, TimestampAdvancesToMax) {
  BOOK_STATS.recordSession("/y.epub", "Y", "AuthorY", 10, 60, 1000, false);
  BOOK_STATS.recordSession("/y.epub", "Y", "AuthorY", 5, 30, 2000, false);
  BOOK_STATS.recordSession("/y.epub", "Y", "AuthorY", 5, 30, 1500, false);

  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 1u);
  EXPECT_EQ(stats[0].lastReadTimestamp, 2000);
}

TEST_F(BookStatsStoreTest, MigratesLegacyRootArray) {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  JsonObject obj = arr.add<JsonObject>();
  obj["path"] = "/legacy.epub";
  obj["title"] = "Legacy";
  obj["pages_read"] = 10u;
  obj["active_seconds"] = 120ull;
  obj["last_read_timestamp"] = 5000;
  obj["completed"] = true;

  EXPECT_TRUE(BOOK_STATS.fromJson(doc));
  EXPECT_TRUE(BOOK_STATS.wasResaveRequested());
  EXPECT_EQ(BOOK_STATS.totals().pages, 10u);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 120ull);
  EXPECT_EQ(BOOK_STATS.totals().completed, 1u);
}

TEST_F(BookStatsStoreTest, RoundTripsVersion1WithRetired) {
  BOOK_STATS.recordSession("/oldest.epub", "Oldest", "A", 100, 600, 10, true);
  for (size_t i = 0; i < BookStatsStore::MAX_STATS; ++i) {
    BOOK_STATS.recordSession("/b" + std::to_string(i) + ".epub", "B", "A", 1, 2, 100 + static_cast<int64_t>(i), false);
  }

  const StatTotals expected = BOOK_STATS.totals();
  JsonDocument doc;
  BOOK_STATS.toJson(doc);
  std::string json;
  serializeJson(doc, json);

  BOOK_STATS.clear();
  JsonDocument parseDoc;
  ASSERT_EQ(deserializeJson(parseDoc, json), DeserializationError::Ok);
  ASSERT_TRUE(BOOK_STATS.fromJson(parseDoc));

  const StatTotals actual = BOOK_STATS.totals();
  EXPECT_EQ(actual.pages, expected.pages);
  EXPECT_EQ(actual.seconds, expected.seconds);
  EXPECT_EQ(actual.completed, expected.completed);
}

TEST_F(BookStatsStoreTest, UpdatePathRenamesAndMerges) {
  BOOK_STATS.recordSession("/old.epub", "Old", "AuthorO", 10, 60, 1000, true);
  BOOK_STATS.recordSession("/dest.epub", "", "", 5, 30, 2000, false);

  // Rename to fresh path
  BOOK_STATS.updatePath("/old.epub", "/mid.epub");
  ASSERT_EQ(BOOK_STATS.getStats().size(), 2u);

  // Merge into existing destination path
  BOOK_STATS.updatePath("/mid.epub", "/dest.epub");
  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 1u);
  EXPECT_EQ(stats[0].path, "/dest.epub");
  EXPECT_EQ(stats[0].title, "Old");
  EXPECT_EQ(stats[0].author, "AuthorO");
  EXPECT_EQ(stats[0].pagesRead, 15u);
  EXPECT_EQ(stats[0].activeSeconds, 90ull);
  EXPECT_EQ(stats[0].lastReadTimestamp, 2000);
  EXPECT_TRUE(stats[0].completed);
  EXPECT_EQ(BOOK_STATS.totals().completed, 1u);
}

TEST_F(BookStatsStoreTest, EvictsLeastRecentlyReadPreservingTotals) {
  BOOK_STATS.recordSession("/a.epub", "A", "AuthorA", 10, 60, 1000, true);
  BOOK_STATS.recordSession("/b.epub", "B", "AuthorB", 20, 120, 2000, false);

  for (size_t i = 0; i < BookStatsStore::MAX_STATS; ++i) {
    BOOK_STATS.recordSession("/temp" + std::to_string(i) + ".epub", "Temp", "AuthorT", 1, 1,
                             4000 + static_cast<int64_t>(i), false);
  }

  EXPECT_EQ(BOOK_STATS.getStats().size(), BookStatsStore::MAX_STATS);
  const StatTotals total = BOOK_STATS.totals();
  EXPECT_EQ(total.pages, 30u + BookStatsStore::MAX_STATS);
  EXPECT_EQ(total.seconds, 180ull + BookStatsStore::MAX_STATS);
  EXPECT_EQ(total.completed, 1u);
}

TEST_F(BookStatsStoreTest, UpdatePathMovesFolderPrefix) {
  BOOK_STATS.recordSession("/dir/a.epub", "A", "Auth", 10, 60, 1000, true);
  BOOK_STATS.recordSession("/dir/sub/b.epub", "B", "Auth", 5, 30, 2000, false);
  BOOK_STATS.recordSession("/dir2/c.epub", "C", "Auth", 7, 40, 3000, false);

  BOOK_STATS.saveCount = 0;
  BOOK_STATS.updatePath("/dir", "/archive");
  EXPECT_EQ(BOOK_STATS.saveCount, 1);

  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 3u);
  EXPECT_EQ(stats[0].path, "/archive/a.epub");
  EXPECT_EQ(stats[1].path, "/archive/sub/b.epub");
  EXPECT_EQ(stats[2].path, "/dir2/c.epub");
}

}  // namespace
