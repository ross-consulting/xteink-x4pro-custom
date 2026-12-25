#include <gtest/gtest.h>

#include <limits>

#include "SeriesCatalog.h"

namespace {

using library::SeriesCatalog;

TEST(SeriesCatalog, OrdersDecimalRanksAndPlacesMissingLast) {
  SeriesCatalog cat;
  cat.add("Cosmere", 10.0f, 10);
  cat.add("Cosmere", std::nullopt, 5);
  cat.add("Cosmere", 2.0f, 3);
  cat.add("Cosmere", 1.5f, 8);
  cat.add("Cosmere", 1.0f, 1);
  cat.finish();

  ASSERT_EQ(cat.groupCount(), 1);
  ASSERT_EQ(cat.bookCount(0), 5);
  EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
  EXPECT_FLOAT_EQ(*cat.rankAt(0, 0), 1.0f);
  EXPECT_EQ(cat.ordinalAt(0, 1), 8u);
  EXPECT_FLOAT_EQ(*cat.rankAt(0, 1), 1.5f);
  EXPECT_EQ(cat.ordinalAt(0, 2), 3u);
  EXPECT_FLOAT_EQ(*cat.rankAt(0, 2), 2.0f);
  EXPECT_EQ(cat.ordinalAt(0, 3), 10u);
  EXPECT_FLOAT_EQ(*cat.rankAt(0, 3), 10.0f);
  EXPECT_EQ(cat.ordinalAt(0, 4), 5u);
  EXPECT_FALSE(cat.rankAt(0, 4).has_value());
}

TEST(SeriesCatalog, TreatsZeroRankAsFiniteAndNanInfAsMissing) {
  SeriesCatalog cat;
  cat.add("Dune", 1.0f, 2);
  cat.add("Dune", 0.0f, 4);
  cat.add("Dune", std::numeric_limits<float>::quiet_NaN(), 1);
  cat.add("Dune", std::numeric_limits<float>::infinity(), 3);
  cat.finish();

  ASSERT_EQ(cat.bookCount(0), 4);
  EXPECT_EQ(cat.ordinalAt(0, 0), 4u);
  ASSERT_TRUE(cat.rankAt(0, 0).has_value());
  EXPECT_FLOAT_EQ(*cat.rankAt(0, 0), 0.0f);

  EXPECT_EQ(cat.ordinalAt(0, 1), 2u);
  EXPECT_FLOAT_EQ(*cat.rankAt(0, 1), 1.0f);

  // NaN and Inf become missing and break ties by ordinal (1 before 3)
  EXPECT_EQ(cat.ordinalAt(0, 2), 1u);
  EXPECT_FALSE(cat.rankAt(0, 2).has_value());
  EXPECT_EQ(cat.ordinalAt(0, 3), 3u);
  EXPECT_FALSE(cat.rankAt(0, 3).has_value());
}

TEST(SeriesCatalog, GroupsCaseInsensitivelyAndKeepsBooksAttachedAfterSort) {
  SeriesCatalog cat;
  cat.add("Zebra Saga", 1.0f, 20);
  cat.add("  Alpha Tales ", 2.0f, 11);
  cat.add("alpha tales", 1.0f, 10);
  cat.add("   ", 1.0f, 99);
  cat.add("", 1.0f, 98);
  cat.finish();

  ASSERT_EQ(cat.groupCount(), 2);
  EXPECT_EQ(cat.groupName(0), "Alpha Tales");
  ASSERT_EQ(cat.bookCount(0), 2);
  EXPECT_EQ(cat.ordinalAt(0, 0), 10u);
  EXPECT_EQ(cat.ordinalAt(0, 1), 11u);

  EXPECT_EQ(cat.groupName(1), "Zebra Saga");
  ASSERT_EQ(cat.bookCount(1), 1);
  EXPECT_EQ(cat.ordinalAt(1, 0), 20u);

  cat.clear();
  EXPECT_EQ(cat.groupCount(), 0);
  EXPECT_EQ(cat.ordinalAt(0, 0), 0xFFFFu);
}

TEST(SeriesCatalog, BreaksEqualRankTiesByOrdinal) {
  SeriesCatalog cat;
  cat.add("TieSeries", 1.0f, 9);
  cat.add("TieSeries", 1.0f, 2);
  cat.add("TieSeries", std::nullopt, 7);
  cat.add("TieSeries", std::nullopt, 4);
  cat.finish();

  ASSERT_EQ(cat.bookCount(0), 4);
  EXPECT_EQ(cat.ordinalAt(0, 0), 2u);
  EXPECT_EQ(cat.ordinalAt(0, 1), 9u);
  EXPECT_EQ(cat.ordinalAt(0, 2), 4u);
  EXPECT_EQ(cat.ordinalAt(0, 3), 7u);
}

TEST(SeriesCatalog, ListsSeriesInScriptsTheFoldDoesNotKnow) {
  // Tibetan folds to nothing, Hindi does not.
  SeriesCatalog cat;
  cat.add("\u0F40\u0F0B", 1.0f, 0);
  cat.add(" \u0F40\u0F0B ", 2.0f, 1);
  cat.add("\u0F41\u0F0B", 1.0f, 2);
  cat.add("\u0939\u0940\u0930\u093E", 1.0f, 3);
  cat.finish();

  ASSERT_EQ(cat.groupCount(), 3);
  int books = 0;
  for (int g = 0; g < cat.groupCount(); g++) books += cat.bookCount(g);
  EXPECT_EQ(books, 4);
  EXPECT_EQ(SeriesCatalog::keyFor(" \u0F40\u0F0B "), SeriesCatalog::keyFor("\u0F40\u0F0B"));
  EXPECT_TRUE(SeriesCatalog::keyFor("  ").empty());
}

}  // namespace
