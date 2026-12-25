#include "RecentBooksStore.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "util/BookThumb.h"

std::string bookthumb::pathPattern(const std::string& bookPath) { return "thumb:" + bookPath; }

namespace {

class RecentBooksStoreTest : public ::testing::Test {
 protected:
  // Lists the books in the given order.
  static void fill(const std::vector<RecentBook>& books) {
    JsonDocument doc;
    JsonArray arr = doc["books"].to<JsonArray>();
    for (const auto& book : books) {
      JsonObject obj = arr.add<JsonObject>();
      obj["path"] = book.path;
      obj["title"] = book.title;
      obj["coverBmpPath"] = book.coverBmpPath;
    }
    RECENT_BOOKS.fromJson(doc);
    RECENT_BOOKS.saveCount = 0;
  }

  // "path=title" for each entry, in list order.
  static std::vector<std::string> listed() {
    std::vector<std::string> out;
    for (const auto& book : RECENT_BOOKS.getBooks()) out.push_back(book.path + "=" + book.title);
    return out;
  }
};

using Listed = std::vector<std::string>;

TEST_F(RecentBooksStoreTest, FolderMoveStopsAtTheFolderBoundary) {
  fill({{"/Books/a.epub", "A", "", ""},
        {"/Books2/b.epub", "B", "", ""},
        {"/Books/sub/c.epub", "C", "", ""},
        {"/x/Books/d.epub", "D", "", ""}});
  RECENT_BOOKS.updatePath("/Books", "/Read");
  EXPECT_EQ(listed(), (Listed{"/Read/a.epub=A", "/Books2/b.epub=B", "/Read/sub/c.epub=C", "/x/Books/d.epub=D"}));
  EXPECT_EQ(RECENT_BOOKS.saveCount, 1);
}

TEST_F(RecentBooksStoreTest, MoveDropsTheReplacedEntry) {
  // The replaced book is listed before the moved one, then after it.
  fill({{"/b.epub", "Old", "", ""}, {"/c.epub", "C", "", ""}, {"/a.epub", "A", "", ""}});
  RECENT_BOOKS.updatePath("/a.epub", "/b.epub");
  EXPECT_EQ(listed(), (Listed{"/c.epub=C", "/b.epub=A"}));

  fill({{"/a.epub", "A", "", ""}, {"/c.epub", "C", "", ""}, {"/b.epub", "Old", "", ""}});
  RECENT_BOOKS.updatePath("/a.epub", "/b.epub");
  EXPECT_EQ(listed(), (Listed{"/b.epub=A", "/c.epub=C"}));
}

TEST_F(RecentBooksStoreTest, FolderMoveContinuesAfterAReplacedEntry) {
  fill({{"/new/a.epub", "Old", "", ""}, {"/old/a.epub", "A", "", ""}, {"/old/b.epub", "B", "", ""}});
  RECENT_BOOKS.updatePath("/old", "/new");
  EXPECT_EQ(listed(), (Listed{"/new/a.epub=A", "/new/b.epub=B"}));
}

TEST_F(RecentBooksStoreTest, CoverFollowsTheCacheOrIsNamedAgain) {
  fill({{"/a.epub", "A", "", "/cache/1/thumb.bmp"}});
  RECENT_BOOKS.updatePath("/a.epub", "/b.epub", "/cache/1", "/cache/2");
  EXPECT_EQ(RECENT_BOOKS.getBooks()[0].coverBmpPath, "/cache/2/thumb.bmp");

  RECENT_BOOKS.updatePath("/b.epub", "/c.epub");
  EXPECT_EQ(RECENT_BOOKS.getBooks()[0].coverBmpPath, "thumb:/c.epub");

  fill({{"/a.epub", "A", "", ""}});
  RECENT_BOOKS.updatePath("/a.epub", "/b.epub");
  EXPECT_EQ(RECENT_BOOKS.getBooks()[0].coverBmpPath, "");
}

TEST_F(RecentBooksStoreTest, UnlistedPathDoesNotSave) {
  fill({{"/a.epub", "A", "", ""}});
  RECENT_BOOKS.updatePath("/other.epub", "/b.epub");
  RECENT_BOOKS.updatePath("", "/b.epub");
  RECENT_BOOKS.updatePath("/a.epub", "/a.epub");
  EXPECT_EQ(listed(), Listed{"/a.epub=A"});
  EXPECT_EQ(RECENT_BOOKS.saveCount, 0);
}

}  // namespace
