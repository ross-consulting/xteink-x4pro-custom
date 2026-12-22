#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "SeriesCatalog.h"
#include "LibraryText.h"

using namespace library;

namespace {

// Helper: create a book entry with given series, rank, and ordinal.
void addBook(SeriesCatalog& cat, std::string_view series, float rank, uint16_t ordinal) {
    cat.add(series, rank.has_value() ? rank : std::nullopt, ordinal);
}

}  // namespace

TEST(SeriesCatalog, ClearResetsEverything) {
    SeriesCatalog cat;
    cat.add("Dune", 2.0f, 1);
    cat.add("Dune", std::nullopt, 2);
    cat.add("Foundation", 1.5f, 1);

    EXPECT_EQ(cat.groupCount(), 2);
    EXPECT_EQ(cat.bookCount(0), 2);

    cat.clear();

    EXPECT_EQ(cat.groupCount(), 0);
    EXPECT_EQ(cat.bookCount(0), 0);
}

TEST(SeriesCatalog, NumericDecimalOrdering) {
    SeriesCatalog cat;
    cat.add("Series A", 1.0f, 1);
    cat.add("Series A", 1.5f, 2);
    cat.add("Series A", 2.0f, 3);
    cat.add("Series A", 10.0f, 4);

    cat.finish();

    EXPECT_EQ(cat.groupCount(), 1);
    EXPECT_EQ(cat.bookCount(0), 4);

    // Verify ordering: 1, 1.5, 2, 10
    EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 0).value_or(0.0f), 1.0f);

    EXPECT_EQ(cat.ordinalAt(0, 1), 2u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 1).value_or(0.0f), 1.5f);

    EXPECT_EQ(cat.ordinalAt(0, 2), 3u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 2).value_or(0.0f), 2.0f);

    EXPECT_EQ(cat.ordinalAt(0, 3), 4u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 3).value_or(0.0f), 10.0f);
}

TEST(SeriesCatalog, MissingRankAfterNumberedBooks) {
    SeriesCatalog cat;
    addBook(cat, "Series A", 1.0f, 1);
    addBook(cat, "Series A", std::nullopt, 2);
    addBook(cat, "Series A", 2.0f, 3);

    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 3);

    // Missing rank (ordinal 2) should be after numbered books
    EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 0).value_or(0.0f), 1.0f);

    EXPECT_EQ(cat.ordinalAt(0, 1), 3u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 1).value_or(0.0f), 2.0f);

    EXPECT_EQ(cat.ordinalAt(0, 2), 2u);
    EXPECT_TRUE(cat.rankAt(0, 2).has_value() == false);
}

TEST(SeriesCatalog, IndexZeroSortsBeforeOne) {
    SeriesCatalog cat;
    addBook(cat, "Series A", 0.0f, 1);   // Prequel or index volume
    addBook(cat, "Series A", 1.0f, 2);
    addBook(cat, "Series A", std::nullopt, 3);

    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 3);

    // 0 should come before 1 (not treated as missing)
    EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 0).value_or(0.0f), 0.0f);

    EXPECT_EQ(cat.ordinalAt(0, 1), 2u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 1).value_or(0.0f), 1.0f);

    EXPECT_EQ(cat.ordinalAt(0, 2), 3u);
    EXPECT_TRUE(cat.rankAt(0, 2).has_value() == false);
}

TEST(SeriesCatalog, NaNAndInfTreatedAsMissing) {
    SeriesCatalog cat;
    addBook(cat, "Series A", 1.0f, 1);
    addBook(cat, "Series A", std::nanf(""), 2);      // NaN
    addBook(cat, "Series A", std::inf(), 3);         // +Inf
    addBook(cat, "Series A", -std::inf(), 4);        // -Inf
    addBook(cat, "Series A", 2.0f, 5);

    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 5);

    // Numbered books first (1, 2), then NaN/Inf (any order among themselves), then +2
    // The three special values should all be after the numbered ones
    EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 0).value_or(0.0f), 1.0f);

    EXPECT_EQ(cat.ordinalAt(0, 1), 5u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 1).value_or(0.0f), 2.0f);

    // The three special ranks (NaN, +Inf, -Inf) should be at indices 2, 3, 4
    // They're all considered "missing" and sorted after numbered books
    for (int i = 2; i < 5; ++i) {
        EXPECT_TRUE(cat.rankAt(0, i).has_value() == false);
    }
}

TEST(SeriesCatalog, CaseInsensitiveGrouping) {
    SeriesCatalog cat;
    addBook(cat, "Dune", 1.0f, 1);
    addBook(cat, "dune", std::nullopt, 2);
    addBook(cat, "DUNE", 2.0f, 3);
    addBook(cat, "Foundation", 1.5f, 4);

    cat.finish();

    EXPECT_EQ(cat.groupCount(), 2);
    EXPECT_EQ(cat.bookCount(0), 3);  // All three Dune variants in one group
    EXPECT_EQ(cat.bookCount(1), 1);  // Foundation

    // Group names should be the first-seen trimmed display name
    EXPECT_EQ(cat.groupName(0), "Dune");
    EXPECT_EQ(cat.groupName(1), "Foundation");
}

TEST(SeriesCatalog, GroupsSortedAlphabetically) {
    SeriesCatalog cat;
    addBook(cat, "Zeta", 1.0f, 1);
    addBook(cat, "Alpha", 1.0f, 2);
    addBook(cat, "Beta", std::nullopt, 3);

    cat.finish();

    EXPECT_EQ(cat.groupCount(), 3);

    // Groups should be sorted alphabetically by folded name
    EXPECT_EQ(cat.groupName(0), "Alpha");
    EXPECT_EQ(cat.groupName(1), "Beta");
    EXPECT_EQ(cat.groupName(2), "Zeta");
}

TEST(SeriesCatalog, EqualRankTieBreakedByOrdinal) {
    SeriesCatalog cat;
    addBook(cat, "Series A", 1.0f, 5);
    addBook(cat, "Series A", 1.0f, 2);
    addBook(cat, "Series A", 1.0f, 8);

    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 3);

    // Same rank: should be sorted by ascending ordinal (title order)
    EXPECT_EQ(cat.ordinalAt(0, 0), 2u);
    EXPECT_EQ(cat.ordinalAt(0, 1), 5u);
    EXPECT_EQ(cat.ordinalAt(0, 2), 8u);
}

TEST(SeriesCatalog, EqualMissingRankTieBreakedByOrdinal) {
    SeriesCatalog cat;
    addBook(cat, "Series A", std::nullopt, 5);
    addBook(cat, "Series A", std::nullopt, 2);
    addBook(cat, "Series A", std::nullopt, 8);

    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 3);

    // All missing rank: should be sorted by ascending ordinal
    EXPECT_EQ(cat.ordinalAt(0, 0), 2u);
    EXPECT_TRUE(cat.rankAt(0, 0).has_value() == false);

    EXPECT_EQ(cat.ordinalAt(0, 1), 5u);
    EXPECT_TRUE(cat.rankAt(0, 1).has_value() == false);

    EXPECT_EQ(cat.ordinalAt(0, 2), 8u);
    EXPECT_TRUE(cat.rankAt(0, 2).has_value() == false);
}

TEST(SeriesCatalog, EmptyWhitespaceSeriesIgnored) {
    SeriesCatalog cat;
    addBook(cat, "Valid", 1.0f, 1);
    addBook(cat, "   ", std::nullopt, 2);           // Whitespace only
    addBook(cat, "", std::nullopt, 3);              // Empty string
    addBook(cat, "\t\t", std::nullopt, 4);         // Tabs only

    cat.finish();

    EXPECT_EQ(cat.groupCount(), 1);
    EXPECT_EQ(cat.bookCount(0), 1);
    EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
}

TEST(SeriesCatalog, BoundsCheckingGroupName) {
    SeriesCatalog cat;
    cat.add("Series A", 1.0f, 1);
    cat.finish();

    // Valid access
    EXPECT_EQ(cat.groupName(0), "Series A");

    // Out of range checks return empty string
    const std::string& empty = "";
    EXPECT_EQ(cat.groupName(-1), empty);
    EXPECT_EQ(cat.groupName(0), "Series A");  // Still valid
    EXPECT_EQ(cat.groupName(1), empty);
    EXPECT_EQ(cat.groupName(100), empty);
}

TEST(SeriesCatalog, BoundsCheckingBookCount) {
    SeriesCatalog cat;
    cat.add("Series A", 1.0f, 1);
    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 1);
    EXPECT_EQ(cat.bookCount(-1), 0);
    EXPECT_EQ(cat.bookCount(1), 0);
}

TEST(SeriesCatalog, BoundsCheckingOrdinalAt) {
    SeriesCatalog cat;
    cat.add("Series A", 1.0f, 42);
    cat.finish();

    EXPECT_EQ(cat.ordinalAt(0, 0), 42u);

    // Out of range returns 0xFFFF
    EXPECT_EQ(cat.ordinalAt(-1, 0), 0xFFFFu);
    EXPECT_EQ(cat.ordinalAt(0, -1), 0xFFFFu);
    EXPECT_EQ(cat.ordinalAt(0, 1), 0xFFFFu);
}

TEST(SeriesCatalog, BoundsCheckingRankAt) {
    SeriesCatalog cat;
    cat.add("Series A", 3.14f, 1);
    cat.finish();

    EXPECT_EQ(cat.rankAt(0, 0).value_or(0.0f), 3.14f);

    // Out of range returns std::nullopt
    EXPECT_TRUE(cat.rankAt(-1, 0).has_value() == false);
    EXPECT_TRUE(cat.rankAt(0, -1).has_value() == false);
    EXPECT_TRUE(cat.rankAt(0, 1).has_value() == false);
}

TEST(SeriesCatalog, MixedRankAndMissingWithMultipleGroups) {
    SeriesCatalog cat;
    // Group A: one ranked, one missing
    addBook(cat, "Alpha", 1.0f, 1);
    addBook(cat, "alpha", std::nullopt, 2);

    // Group B: two ranked
    addBook(cat, "Beta", 0.5f, 3);
    addBook(cat, "beta", 1.5f, 4);

    cat.finish();

    EXPECT_EQ(cat.groupCount(), 2);
    EXPECT_EQ(cat.bookCount(0), 2);  // Alpha group
    EXPECT_EQ(cat.bookCount(1), 2);  // Beta group

    // Group A sorted: ranked first (1), then missing (2)
    EXPECT_EQ(cat.ordinalAt(0, 0), 1u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 0).value_or(0.0f), 1.0f);
    EXPECT_EQ(cat.ordinalAt(0, 1), 2u);
    EXPECT_TRUE(cat.rankAt(0, 1).has_value() == false);

    // Group B sorted: 0.5 before 1.5
    EXPECT_EQ(cat.ordinalAt(1, 0), 3u);
    EXPECT_FLOAT_EQ(cat.rankAt(1, 0).value_or(0.0f), 0.5f);
    EXPECT_EQ(cat.ordinalAt(1, 1), 4u);
    EXPECT_FLOAT_EQ(cat.rankAt(1, 1).value_or(0.0f), 1.5f);
}

TEST(SeriesCatalog, ZeroRankSortsCorrectly) {
    SeriesCatalog cat;
    addBook(cat, "Series A", 0.0f, 1);   // Explicit zero rank
    addBook(cat, "Series A", std::nullopt, 2);  // Missing (should be after zero)
    addBook(cat, "Series A", -0.5f, 3);  // Negative rank

    cat.finish();

    EXPECT_EQ(cat.bookCount(0), 3);

    // Order: 0.0, -0.5, missing
    // Wait, ascending means -0.5 < 0.0, so order should be: -0.5, 0.0, missing
    EXPECT_EQ(cat.ordinalAt(0, 0), 3u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 0).value_or(0.0f), -0.5f);

    EXPECT_EQ(cat.ordinalAt(0, 1), 1u);
    EXPECT_FLOAT_EQ(cat.rankAt(0, 1).value_or(0.0f), 0.0f);

    EXPECT_EQ(cat.ordinalAt(0, 2), 2u);
    EXPECT_TRUE(cat.rankAt(0, 2).has_value() == false);
}
