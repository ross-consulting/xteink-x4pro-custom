#include <HalStorage.h>
#include <LibraryFormat.h>
#include <esp_heap_caps.h>
#include <gtest/gtest.h>

#include <string>

#include "BookStatsStore.h"

namespace {
using LoadResult = BookStatsStore::LoadResult;
const std::string FILE_PATH = BookStatsStore::FILE_PATH;
const std::string KEPT = "/.crosspoint/book_stats.unreadable1.json";

bool logOneBook(void (*visit)(const SessionLogEntry&, void*), void* ctx) {
  SessionLogEntry entry;
  entry.path = "/logged.epub";
  entry.title = "Logged";
  entry.start = 1700000000;
  entry.seconds = 600;
  entry.toBp = 5000;
  entry.pages = 12;
  visit(entry, ctx);
  return true;
}

class BookStatsFileTest : public ::testing::Test {
 protected:
  void SetUp() override {
    resetCard();
    fake::cardGone = false;
    fake::readsBeforeFailure = -1;
    fake::failAllocations = false;
    fake::stringLimit = std::string::npos;
    BOOK_STATS.clear();
    ASSERT_EQ(BOOK_STATS.load(), LoadResult::Missing);
  }
  static void resetCard() { fake::files = {{"/.crosspoint", ""}}; }
  void saveOneBook() { BOOK_STATS.recordSession("/a.epub", "A", "Author", 40, 900, 1700000000, false, 2500, 19675); }
};

TEST_F(BookStatsFileTest, FullStoreRoundTripsPastTheReadFileLimit) {
  for (size_t i = 0; i < BookStatsStore::MAX_STATS; ++i) {
    BOOK_STATS.recordSession("/Books/Some Author/Some Series/" + std::to_string(i) + ".epub",
                             "A Fairly Long Book Title", "Some Author", 10, 60, 1700000000 + static_cast<int64_t>(i), false,
                             1000, 19675);
  }
  ASSERT_GT(fake::files[FILE_PATH].size(), 50000u);
  BOOK_STATS.clear();
  ASSERT_EQ(BOOK_STATS.load(), LoadResult::Loaded);
  EXPECT_EQ(BOOK_STATS.getStats().size(), BookStatsStore::MAX_STATS);
  EXPECT_EQ(BOOK_STATS.totals().pages, 10u * BookStatsStore::MAX_STATS);
}

TEST_F(BookStatsFileTest, ReadErrorNeverOverwritesTheFile) {
  saveOneBook();
  const std::string good = fake::files[FILE_PATH];
  BOOK_STATS.clear();
  fake::readsBeforeFailure = 1;
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);

  fake::readsBeforeFailure = 0;
  BOOK_STATS.recordSession("/b.epub", "B", "Author", 1, 60, 1700000100, false, 0, 19675);
  BOOK_STATS.recordSession("/a.epub", "A", "Author", 2, 60, 1700000200, false, 0, 19675);
  EXPECT_EQ(fake::files[FILE_PATH], good);

  // Once the card answers, the next change brings both halves together.
  fake::readsBeforeFailure = -1;
  BOOK_STATS.updatePath("/b.epub", "/c.epub");
  BOOK_STATS.clear();
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Loaded);
  EXPECT_EQ(BOOK_STATS.getStats().size(), 2u);
  EXPECT_EQ(BOOK_STATS.totals().pages, 43u);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 1020u);
  EXPECT_EQ(BOOK_STATS.totals().sessions, 3u);
  EXPECT_EQ(BOOK_STATS.last7DaysSeconds(19675), 1020u);
}

TEST_F(BookStatsFileTest, RecoveryKeepsTotalsOfEvictedBooks) {
  saveOneBook();
  BOOK_STATS.clear();
  fake::cardGone = true;
  ASSERT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);
  for (size_t i = 0; i < BookStatsStore::MAX_STATS + 5; ++i) {
    BOOK_STATS.recordSession("/" + std::to_string(i) + ".epub", "", "", 1, 60, 1700000000, false);
  }
  fake::cardGone = false;
  BOOK_STATS.updatePath("/x", "/y");
  EXPECT_EQ(BOOK_STATS.totals().pages, 40u + BookStatsStore::MAX_STATS + 5);
}

TEST_F(BookStatsFileTest, OutOfMemoryNeverOverwritesTheFile) {
  saveOneBook();
  const std::string good = fake::files[FILE_PATH];
  BOOK_STATS.clear();
  fake::failAllocations = true;
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);
  BOOK_STATS.recordSession("/b.epub", "B", "Author", 1, 60, 1700000100, false);
  EXPECT_EQ(fake::files[FILE_PATH], good);
}

TEST_F(BookStatsFileTest, SaveWithoutRoomForTheTextKeepsTheFile) {
  saveOneBook();
  const std::string good = fake::files[FILE_PATH];
  fake::stringLimit = good.size();
  BOOK_STATS.recordSession("/b.epub", "B", "Author", 1, 60, 1700000100, false);
  EXPECT_EQ(fake::files[FILE_PATH], good);

  fake::stringLimit = std::string::npos;
  ASSERT_TRUE(BOOK_STATS.saveToFile());
  BOOK_STATS.clear();
  ASSERT_EQ(BOOK_STATS.load(), LoadResult::Loaded);
  EXPECT_EQ(BOOK_STATS.getStats().size(), 2u);
}

TEST_F(BookStatsFileTest, SilentCardIsNotTakenForAMissingFile) {
  saveOneBook();
  BOOK_STATS.clear();
  fake::cardGone = true;
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);
  fake::cardGone = false;
  BOOK_STATS.recordSession("/b.epub", "B", "Author", 1, 60, 1700000100, false);
  EXPECT_EQ(BOOK_STATS.totals().pages, 41u);
}

TEST_F(BookStatsFileTest, CorruptFileFallsBackToItsBackup) {
  saveOneBook();
  fake::files[FILE_PATH + ".bak"] = fake::files[FILE_PATH];
  fake::files[FILE_PATH] = "{\"version\":1,";
  BOOK_STATS.clear();
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Loaded);
  EXPECT_EQ(BOOK_STATS.totals().pages, 40u);
  EXPECT_FALSE(fake::files.count(KEPT));
}

TEST_F(BookStatsFileTest, RebuildRetriesTheFileBeforeSettingItAside) {
  saveOneBook();
  BOOK_STATS.clear();
  fake::readsBeforeFailure = 0;
  ASSERT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);
  fake::readsBeforeFailure = -1;
  ASSERT_TRUE(BOOK_STATS.rebuildFromLog(&logOneBook));
  EXPECT_FALSE(fake::files.count(KEPT));
  EXPECT_EQ(BOOK_STATS.totals().pages, 52u);
}

bool logVolumes(void (*visit)(const SessionLogEntry&, void*), void* ctx) {
  for (const char* path : {"/v1/vol.epub", "/v2/vol.epub"}) {
    SessionLogEntry entry;
    entry.path = path;
    entry.title = "Berserk";
    entry.start = 1700000000;
    entry.seconds = 100;
    entry.toBp = 9900;
    visit(entry, ctx);
  }
  return true;
}

TEST_F(BookStatsFileTest, ImportKeepsVolumesWithOneFileNameApart) {
  ASSERT_TRUE(BOOK_STATS.importSessionLogOnce(&logVolumes));
  EXPECT_EQ(BOOK_STATS.getStats().size(), 2u);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 200u);
}

TEST_F(BookStatsFileTest, RebuildDoesNotCountMovedBooksTwiceOrFinishThem) {
  BOOK_STATS.recordSession("/Read/1/vol.epub", "Berserk", "", 1, 100, 1700000100, false, 9900);
  BOOK_STATS.recordSession("/Read/2/vol.epub", "Berserk", "", 1, 100, 1700000100, false, 9900);
  ASSERT_TRUE(BOOK_STATS.importSessionLogOnce([](void (*)(const SessionLogEntry&, void*), void*) { return true; }));
  ASSERT_TRUE(BOOK_STATS.rebuildFromLog(&logVolumes));
  EXPECT_EQ(BOOK_STATS.totals().seconds, 200u);

  BOOK_STATS.updatePath("/Read/2/vol.epub", "/v2/vol.epub");
  ASSERT_TRUE(BOOK_STATS.rebuildFromLog(&logVolumes));
  EXPECT_EQ(BOOK_STATS.totals().completed, 0u);
}

TEST_F(BookStatsFileTest, ImportedRowsGrowInSmallSteps) {
  constexpr size_t BOOKS = 300;
  ASSERT_TRUE(BOOK_STATS.importSessionLogOnce([](void (*visit)(const SessionLogEntry&, void*), void* ctx) {
    for (size_t i = 0; i < BOOKS; ++i) {
      const std::string path = "/" + std::to_string(i) + ".epub";
      SessionLogEntry entry;
      entry.path = path.c_str();
      entry.start = 1700000000;
      entry.seconds = 60;
      visit(entry, ctx);
    }
    return true;
  }));
  EXPECT_EQ(BOOK_STATS.getStats().size(), BOOKS);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 60u * BOOKS);
  EXPECT_LE(BOOK_STATS.getStats().capacity(), BOOKS + 32);
}

bool logTwoBooksOfOnePath(void (*visit)(const SessionLogEntry&, void*), void* ctx) {
  SessionLogEntry entry;
  entry.path = "/book.epub";
  entry.start = 1700000000;
  entry.title = "Gone";
  entry.seconds = 600;
  entry.pages = 10;
  visit(entry, ctx);
  entry.title = "Moved";
  entry.seconds = 300;
  entry.pages = 5;
  visit(entry, ctx);
  return true;
}

TEST_F(BookStatsFileTest, RebuildDoesNotGiveARetiredBooksTimeToTheNextOne) {
  BOOK_STATS.recordSession("/Read/book.epub", "Gone", "", 10, 600, 1700000100, true);
  BOOK_STATS.recordSession("/book.epub", "Moved", "", 5, 300, 1700000200, false);
  ASSERT_TRUE(BOOK_STATS.importSessionLogOnce([](void (*)(const SessionLogEntry&, void*), void*) { return true; }));
  BOOK_STATS.updatePath("/book.epub", "/Read/book.epub");
  ASSERT_TRUE(BOOK_STATS.rebuildFromLog(&logTwoBooksOfOnePath));
  EXPECT_EQ(BOOK_STATS.totals().books, 2u);
  EXPECT_EQ(BOOK_STATS.totals().pages, 15u);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 900u);
  EXPECT_EQ(BOOK_STATS.totals().completed, 1u);
}

TEST_F(BookStatsFileTest, NewerVersionIsLeftInPlace) {
  const std::string newer = R"({"version":2,"books":{"/a.epub":{}}})";
  fake::files[FILE_PATH] = newer;
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);
  saveOneBook();
  EXPECT_EQ(fake::files[FILE_PATH], newer);
}

TEST_F(BookStatsFileTest, CorruptFileIsKeptAndStatsComeBackFromTheLog) {
  const std::string truncated = R"({"version":1,"books":[{"path":"/a.ep)";
  for (const std::string& bad : {truncated, std::string(), std::string("{}")}) {
    resetCard();
    fake::files[FILE_PATH] = bad;
    BOOK_STATS.clear();
    EXPECT_EQ(BOOK_STATS.load(), LoadResult::Missing);
    EXPECT_EQ(fake::files[KEPT], bad);
    ASSERT_TRUE(BOOK_STATS.importSessionLogOnce(&logOneBook));
    EXPECT_EQ(BOOK_STATS.totals().seconds, 600u);
    EXPECT_EQ(BOOK_STATS.totals().pages, 12u);
    EXPECT_TRUE(fake::files.count(FILE_PATH));
  }
}

TEST_F(BookStatsFileTest, LoadsTheBackupWhenOnlyThatIsLeft) {
  saveOneBook();
  fake::files[FILE_PATH + ".bak"] = fake::files[FILE_PATH];
  fake::files.erase(FILE_PATH);
  BOOK_STATS.clear();
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Loaded);
  EXPECT_EQ(BOOK_STATS.totals().pages, 40u);
}

TEST_F(BookStatsFileTest, RebuildKeepsHigherValuesAndAddsLoggedBooks) {
  saveOneBook();
  ASSERT_TRUE(BOOK_STATS.importSessionLogOnce(&logOneBook));
  ASSERT_TRUE(BOOK_STATS.rebuildFromLog(&logOneBook));
  EXPECT_EQ(BOOK_STATS.totals().seconds, 1500u);
  EXPECT_EQ(BOOK_STATS.totals().pages, 52u);
}

TEST_F(BookStatsFileTest, RebuildSetsAnUnreadableFileAside) {
  saveOneBook();
  const std::string good = fake::files[FILE_PATH];
  BOOK_STATS.clear();
  fake::readsBeforeFailure = 0;
  ASSERT_EQ(BOOK_STATS.load(), LoadResult::Unreadable);
  BOOK_STATS.recordSession("/b.epub", "B", "Author", 3, 60, 1700000100, false);
  ASSERT_TRUE(BOOK_STATS.rebuildFromLog(&logOneBook));
  fake::readsBeforeFailure = -1;
  EXPECT_EQ(fake::files[KEPT], good);
  EXPECT_EQ(BOOK_STATS.totals().seconds, 660u);
  BOOK_STATS.clear();
  EXPECT_EQ(BOOK_STATS.load(), LoadResult::Loaded);
}

TEST_F(BookStatsFileTest, FutureDayDoesNotBlockItsWeekdaySlot) {
  const int32_t today = 19675;
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 100, 1800000000, false, 0, today + 70);
  BOOK_STATS.recordSession("/a.epub", "A", "", 1, 60, 1700000000, false, 0, today);
  EXPECT_EQ(BOOK_STATS.last7DaysSeconds(today), 60u);
}

TEST_F(BookStatsFileTest, LastReadFindsABookByPathHash) {
  saveOneBook();
  const std::string path = "/a.epub";
  EXPECT_EQ(BookStatsStore::lastReadByPathHash(library::clixPathHash(path.data(), path.size())), 1700000000);
  EXPECT_EQ(BookStatsStore::lastReadByPathHash(1), 0);
}
}  // namespace
