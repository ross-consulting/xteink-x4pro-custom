#include <HalStorage.h>
#include <Xtc.h>
#include <gtest/gtest.h>

#include <cstring>
#include <vector>

using namespace xtc;

namespace {

constexpr const char* BOOK = "/book.xtc";
constexpr uint16_t SIDE = 8;
constexpr size_t COVER_BYTES = 62 + 8 * 4;  // 1-bit header, then eight padded rows
constexpr int SCALED = 4;                   // smaller than the page
constexpr int COPIED = 100;                 // larger than the page: the cover is copied

// One 1-bit 8x8 page; the page table may claim another width.
void putBook(const uint16_t tableWidth = SIDE) {
  XtcHeader header{};
  header.magic = XTC_MAGIC;
  header.versionMajor = 1;
  header.pageCount = 1;
  header.pageTableOffset = sizeof(XtcHeader);
  header.dataOffset = sizeof(XtcHeader) + sizeof(PageTableEntry);

  XtgPageHeader page{};
  page.magic = XTG_MAGIC;
  page.width = SIDE;
  page.height = SIDE;
  page.dataSize = SIDE;

  PageTableEntry entry{header.dataOffset, static_cast<uint32_t>(sizeof(XtgPageHeader) + SIDE), tableWidth, SIDE};

  std::vector<uint8_t> bytes(header.dataOffset + sizeof(XtgPageHeader) + SIDE, 0x55);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.pageTableOffset, &entry, sizeof(entry));
  std::memcpy(bytes.data() + header.dataOffset, &page, sizeof(page));
  g_card.files[BOOK] = bytes;
}

class XtcCoverTest : public ::testing::Test {
 protected:
  void SetUp() override { g_card = FakeCard{}; }
};

TEST_F(XtcCoverTest, FinishedCoversLeaveNoTemporaryFile) {
  putBook();
  Xtc book(BOOK, "/cache");
  ASSERT_TRUE(book.load());
  EXPECT_TRUE(book.generateCoverBmp());
  EXPECT_TRUE(book.generateThumbBmp(SCALED));
  EXPECT_TRUE(book.generateThumbBmp(COPIED));

  EXPECT_EQ(g_card.files[book.getCoverBmpPath()].size(), COVER_BYTES);
  EXPECT_EQ(g_card.files[book.getThumbBmpPath(SCALED)].size(), 62u + 4 * 4);
  EXPECT_EQ(g_card.files[book.getThumbBmpPath(COPIED)], g_card.files[book.getCoverBmpPath()]);
  EXPECT_EQ(g_card.files.size(), 4u);
}

TEST_F(XtcCoverTest, FullCardLeavesNothingAndIsRetried) {
  putBook();
  Xtc book(BOOK, "/cache");
  ASSERT_TRUE(book.load());
  g_card.freeBytes = 70;
  EXPECT_FALSE(book.generateCoverBmp());
  g_card.freeBytes = 70;
  EXPECT_FALSE(book.generateThumbBmp(SCALED));
  g_card.freeBytes = COVER_BYTES + 70;  // enough for the cover, not for its copy
  EXPECT_FALSE(book.generateThumbBmp(COPIED));
  EXPECT_EQ(g_card.files.size(), 2u);  // the book and its complete cover

  g_card.freeBytes = SIZE_MAX;
  EXPECT_TRUE(book.generateThumbBmp(SCALED));
  EXPECT_TRUE(book.generateThumbBmp(COPIED));
}

TEST_F(XtcCoverTest, FailedCloseIsNotACover) {
  putBook();
  Xtc book(BOOK, "/cache");
  ASSERT_TRUE(book.load());
  g_card.closeOk = false;
  EXPECT_FALSE(book.generateCoverBmp());
  EXPECT_FALSE(book.generateThumbBmp(SCALED));
  EXPECT_EQ(g_card.files.size(), 1u);
}

TEST_F(XtcCoverTest, PageSmallerThanItsTableEntryIsRejected) {
  putBook(SIDE * 2);
  Xtc book(BOOK, "/cache");
  ASSERT_TRUE(book.load());
  EXPECT_FALSE(book.generateCoverBmp());
  EXPECT_FALSE(book.generateThumbBmp(SCALED));
  EXPECT_EQ(g_card.files.size(), 1u);
}

}  // namespace
