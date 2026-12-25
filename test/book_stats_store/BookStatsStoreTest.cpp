#include <gtest/gtest.h>

#include <string>

#include "BookStatsStore.h"

// Loading is covered by BookStatsFileTest; nothing here blocks saving.
bool BookStatsStore::recover() { return true; }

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

TEST_F(BookStatsStoreTest, UpdatePathOntoAnotherBooksRowKeepsTheMovedBook) {
  BOOK_STATS.recordSession("/Read/book.epub", "Gone", "AuthorG", 10, 600, 1000, true);
  BOOK_STATS.recordSession("/book.epub", "Moved", "AuthorM", 5, 300, 2000, false, 4000);
  const StatTotals before = BOOK_STATS.totals();

  BOOK_STATS.updatePath("/book.epub", "/Read/book.epub");
  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 1u);
  EXPECT_EQ(stats[0].path, "/Read/book.epub");
  EXPECT_EQ(stats[0].title, "Moved");
  EXPECT_EQ(stats[0].author, "AuthorM");
  EXPECT_EQ(stats[0].pagesRead, 5u);
  EXPECT_EQ(stats[0].activeSeconds, 300ull);
  EXPECT_EQ(stats[0].progressBp, 4000);
  EXPECT_FALSE(stats[0].completed);

  const StatTotals after = BOOK_STATS.totals();
  EXPECT_EQ(after.pages, before.pages);
  EXPECT_EQ(after.seconds, before.seconds);
  EXPECT_EQ(after.completed, before.completed);
  EXPECT_EQ(after.books, before.books);
}

TEST_F(BookStatsStoreTest, UpdatePathMergesRowsWithTheSameTitle) {
  BOOK_STATS.recordSession("/Read/book.epub", "Book", "", 10, 600, 1000, true);
  BOOK_STATS.recordSession("/book.epub", "Book", "", 5, 300, 2000, false);
  BOOK_STATS.updatePath("/book.epub", "/Read/book.epub");
  const StatTotals total = BOOK_STATS.totals();
  EXPECT_EQ(total.books, 1u);
  EXPECT_EQ(total.pages, 15u);
  EXPECT_EQ(total.seconds, 900ull);
  EXPECT_EQ(total.completed, 1u);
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

TEST_F(BookStatsStoreTest, ImportsSessionLogIntoEmptyStore) {
  const auto feed = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    SessionLogEntry e1{"/books/dune.epub", "Dune", 1797100000, 600, 10000, 20005};
    SessionLogEntry e2{"/books/hobbit.epub", "The Hobbit", 1797101000, 420, 4500, 20006};
    SessionLogEntry e3{"", "Orphan", 1797102000, 180, 1000, 20006};
    visit(e1, ctx);
    visit(e2, ctx);
    visit(e3, ctx);
    return true;
  };

  EXPECT_TRUE(BOOK_STATS.importSessionLogOnce(feed));
  EXPECT_TRUE(BOOK_STATS.hasImportedSessions());
  EXPECT_EQ(BOOK_STATS.saveCount, 1);

  const StatTotals total = BOOK_STATS.totals();
  EXPECT_EQ(total.seconds, 1200ull);
  EXPECT_EQ(total.completed, 1u);
  EXPECT_EQ(total.sessions, 3u);
  EXPECT_EQ(total.books, 2u);
  EXPECT_EQ(BOOK_STATS.last7DaysSeconds(20006), 1200ull);

  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 2u);
  EXPECT_TRUE(stats[0].completed);
  EXPECT_EQ(stats[0].progressBp, 10000u);
  EXPECT_FALSE(stats[1].completed);
  EXPECT_EQ(stats[1].progressBp, 4500u);
}

TEST_F(BookStatsStoreTest, ImportIntoExistingStoreDoesNotDoubleCount) {
  BOOK_STATS.recordSession("/a.epub", "A", "AuthorA", 10, 300, 1797100500, false, 3000, 20005);
  BOOK_STATS.saveCount = 0;

  const auto feed = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    SessionLogEntry e1{"/a.epub", "A", 1797100000, 200, 2000, 20004};
    SessionLogEntry e2{"/a.epub", "A", 1797100200, 300, 3000, 20005};
    SessionLogEntry e3{"/b.epub", "B", 1797100800, 200, 5000, 20005};
    visit(e1, ctx);
    visit(e2, ctx);
    visit(e3, ctx);
    return true;
  };

  EXPECT_TRUE(BOOK_STATS.importSessionLogOnce(feed));
  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 2u);
  EXPECT_EQ(stats[0].path, "/a.epub");
  EXPECT_EQ(stats[0].activeSeconds, 500ull);  // max(300, 200+300), not 800
  EXPECT_EQ(stats[0].pagesRead, 10u);
  EXPECT_EQ(stats[1].path, "/b.epub");
  EXPECT_EQ(stats[1].activeSeconds, 200ull);
}

TEST_F(BookStatsStoreTest, ImportIsIdempotentAfterSuccess) {
  static int callCount = 0;
  callCount = 0;
  const auto feed = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    callCount++;
    SessionLogEntry e{"/once.epub", "Once", 1797100000, 120, 1000, 20005};
    visit(e, ctx);
    return true;
  };

  EXPECT_TRUE(BOOK_STATS.importSessionLogOnce(feed));
  EXPECT_EQ(callCount, 1);
  EXPECT_EQ(BOOK_STATS.saveCount, 1);

  EXPECT_TRUE(BOOK_STATS.importSessionLogOnce(feed));
  EXPECT_EQ(callCount, 1);
  EXPECT_EQ(BOOK_STATS.saveCount, 1);
}

TEST_F(BookStatsStoreTest, ImportFailureAllowsCleanRetry) {
  const auto failingFeed = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    SessionLogEntry e1{"", "Pathless", 1797100000, 100, 0, 20005};
    SessionLogEntry e2{"/retry.epub", "Retry", 1797100200, 240, 2000, 20005};
    visit(e1, ctx);
    visit(e2, ctx);
    return false;
  };
  const auto okFeed = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    SessionLogEntry e1{"", "Pathless", 1797100000, 100, 0, 20005};
    SessionLogEntry e2{"/retry.epub", "Retry", 1797100200, 240, 2000, 20005};
    visit(e1, ctx);
    visit(e2, ctx);
    return true;
  };

  EXPECT_FALSE(BOOK_STATS.importSessionLogOnce(failingFeed));
  EXPECT_FALSE(BOOK_STATS.hasImportedSessions());
  EXPECT_EQ(BOOK_STATS.saveCount, 0);

  EXPECT_TRUE(BOOK_STATS.importSessionLogOnce(okFeed));
  EXPECT_TRUE(BOOK_STATS.hasImportedSessions());
  EXPECT_EQ(BOOK_STATS.saveCount, 1);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 340ull);
  EXPECT_EQ(BOOK_STATS.totals().sessions, 2u);
}

TEST_F(BookStatsStoreTest, WeekWindowRollsOverAndSupportsOfflineFallback) {
  BOOK_STATS.recordSession("/w.epub", "W", "A", 1, 100, 1000, false, 0, 20000);
  BOOK_STATS.recordSession("/w.epub", "W", "A", 1, 200, 2000, false, 0, 20005);
  BOOK_STATS.recordSession("/w.epub", "W", "A", 1, 300, 3000, false, 0, 20006);
  BOOK_STATS.recordSession("/w.epub", "W", "A", 1, 400, 4000, false, 0, 20007);

  // Day 20007 overwrites day 20000 (same mod-7 slot) and drops it from the 7-day window.
  EXPECT_EQ(BOOK_STATS.last7DaysSeconds(20007), 900ull);
  // Clock unset (0) anchors to the newest recorded day (20007).
  EXPECT_EQ(BOOK_STATS.last7DaysSeconds(0), 900ull);
}

TEST_F(BookStatsStoreTest, LoadsLegacyV1JsonWithoutNewFields) {
  JsonDocument doc;
  doc["version"] = 1;
  JsonObject ret = doc["retired"].to<JsonObject>();
  ret["pages"] = 50u;
  ret["seconds"] = 300ull;
  ret["completed"] = 1u;
  JsonArray arr = doc["books"].to<JsonArray>();
  JsonObject b = arr.add<JsonObject>();
  b["path"] = "/old.epub";
  b["title"] = "Old";
  b["author"] = "Auth";
  b["pages_read"] = 20u;
  b["active_seconds"] = 120ull;
  b["last_read_timestamp"] = 9999;
  b["completed"] = false;

  ASSERT_TRUE(BOOK_STATS.fromJson(doc));
  EXPECT_FALSE(BOOK_STATS.hasImportedSessions());
  const StatTotals total = BOOK_STATS.totals();
  EXPECT_EQ(total.pages, 70u);
  EXPECT_EQ(total.seconds, 420ull);
  EXPECT_EQ(total.completed, 1u);
}

TEST_F(BookStatsStoreTest, ImportReconcilesMovedBooksAndAdvancesProgressToLatestSession) {
  // Existing v1 row moved to /Read/ with progressBp == 0 and a later exit timestamp.
  BOOK_STATS.recordSession("/Read/dune.epub", "Dune", "Frank Herbert", 40, 300, 1797200000, false, 0, 20006);
  BOOK_STATS.saveCount = 0;

  const auto feed = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    SessionLogEntry e1{"/books/dune.epub", "Dune", 1797100000, 150, 500, 20004};
    SessionLogEntry e2{"/books/dune.epub", "Dune", 1797110000, 200, 4000, 20005};
    SessionLogEntry e3{"/books/dune.epub", "Dune", 1797120000, 250, 8000, 20006};
    visit(e1, ctx);
    visit(e2, ctx);
    visit(e3, ctx);
    return true;
  };

  EXPECT_TRUE(BOOK_STATS.importSessionLogOnce(feed));
  const auto& stats = BOOK_STATS.getStats();
  ASSERT_EQ(stats.size(), 1u);  // Matched by filename, not duplicated
  EXPECT_EQ(stats[0].path, "/Read/dune.epub");
  EXPECT_EQ(stats[0].activeSeconds, 600ull);  // max(300, 150+200+250)
  EXPECT_EQ(stats[0].progressBp, 8000u);      // Latest session (80%), not stuck at 5%
  EXPECT_EQ(stats[0].pagesRead, 40u);
}

TEST_F(BookStatsStoreTest, FailedImportRollsBackStagingState) {
  BOOK_STATS.recordSession("/keep.epub", "Keep", "A", 5, 100, 1797100000, false, 1000, 20005);
  BOOK_STATS.saveCount = 0;

  const auto failMidway = [](void (*visit)(const SessionLogEntry&, void*), void* ctx) -> bool {
    SessionLogEntry e1{"/new.epub", "New", 1797100500, 200, 5000, 20005};
    visit(e1, ctx);
    return false;
  };

  EXPECT_FALSE(BOOK_STATS.importSessionLogOnce(failMidway));
  EXPECT_FALSE(BOOK_STATS.hasImportedSessions());
  EXPECT_EQ(BOOK_STATS.getStats().size(), 1u);  // /new.epub rolled back
  EXPECT_EQ(BOOK_STATS.getStats()[0].path, "/keep.epub");
  EXPECT_EQ(BOOK_STATS.saveCount, 0);
}

TEST_F(BookStatsStoreTest, MarksFinishedAndUnfinished) {
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 60, 1000, false, 4000);
  EXPECT_TRUE(BOOK_STATS.setCompleted("/a.epub", true));
  EXPECT_EQ(BOOK_STATS.totals().completed, 1u);
  EXPECT_TRUE(BOOK_STATS.setCompleted("/a.epub", false));
  EXPECT_EQ(BOOK_STATS.totals().completed, 0u);
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 60, 2000, false, 500);
  EXPECT_EQ(BOOK_STATS.find("/a.epub")->progressBp, 500u);
  EXPECT_FALSE(BOOK_STATS.setCompleted("/none.epub", true));
}

TEST_F(BookStatsStoreTest, KeepsPaceAcrossSaveAndMove) {
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 60, 1000, false, 100, 0, {100, 600});
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 60, 1000, false, 200, 0, {50, 300});
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 60, 1000, false, 200, 0, {-5, 300});
  // Only copies of one book are merged, so both have the same title.
  BOOK_STATS.recordSession("/b.epub", "A", "", 1, 60, 1000, false, 200, 0, {10, 30});
  JsonDocument doc;
  BOOK_STATS.toJson(doc);
  BOOK_STATS.clear();
  ASSERT_TRUE(BOOK_STATS.fromJson(doc.as<JsonVariantConst>()));
  BOOK_STATS.updatePath("/b.epub", "/a.epub");
  const BookStat* stat = BOOK_STATS.find("/a.epub");
  ASSERT_NE(stat, nullptr);
  EXPECT_EQ(stat->pace.progressBp, 160);
  EXPECT_EQ(stat->pace.seconds, 930u);
}

}  // namespace
