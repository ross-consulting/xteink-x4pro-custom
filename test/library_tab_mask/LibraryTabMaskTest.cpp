#include <gtest/gtest.h>

#include "util/LibraryTabMask.h"

TEST(LibraryTabMask, DefaultIncludesAllFourTabs) {
  EXPECT_EQ(library_tabs::DEFAULT_MASK, 0x0Fu);
  EXPECT_EQ(library_tabs::sanitize(library_tabs::DEFAULT_MASK), 0x0Fu);
}

TEST(LibraryTabMask, ZeroFallsBackToDefault) {
  EXPECT_EQ(library_tabs::sanitize(0), library_tabs::DEFAULT_MASK);
  EXPECT_EQ(library_tabs::sanitize(0xF0), library_tabs::DEFAULT_MASK);
}

TEST(LibraryTabMask, KeepsKnownBitsAndMasksUnknownBits) {
  EXPECT_EQ(library_tabs::sanitize(0x08), 0x08u);
  EXPECT_EQ(library_tabs::sanitize(0x0F), 0x0Fu);
  EXPECT_EQ(library_tabs::sanitize(0x1B), 0x0Bu);
}

TEST(LibraryTabMask, SeriesAloneGetsRecentWhenItCannotListAnything) {
  EXPECT_EQ(library_tabs::usable(0x08, true), 0x08u);
  EXPECT_EQ(library_tabs::usable(0x08, false), 0x09u);
  EXPECT_EQ(library_tabs::usable(0x0A, false), 0x0Au);
  EXPECT_EQ(library_tabs::usable(0, false), library_tabs::DEFAULT_MASK);
}

TEST(LibraryTabMask, SeriesOnlyIgnoresUnknownBits) {
  EXPECT_TRUE(library_tabs::seriesOnly(0x08));
  EXPECT_TRUE(library_tabs::seriesOnly(0xF8));
  EXPECT_FALSE(library_tabs::seriesOnly(0x09));
  EXPECT_FALSE(library_tabs::seriesOnly(0));  // falls back to every tab
}

TEST(LibraryTabMask, VisibleIdsFollowFixedOrder) {
  uint8_t ids[library_tabs::COUNT] = {};
  EXPECT_EQ(library_tabs::visibleIds(0x0B, ids), 3);
  EXPECT_EQ(ids[0], 0u);
  EXPECT_EQ(ids[1], 1u);
  EXPECT_EQ(ids[2], 3u);

  EXPECT_EQ(library_tabs::visibleIds(0x0F, ids), 4);
  EXPECT_EQ(ids[3], 3u);

  EXPECT_EQ(library_tabs::visibleIds(0x08, ids), 1);
  EXPECT_EQ(ids[0], 3u);
}
