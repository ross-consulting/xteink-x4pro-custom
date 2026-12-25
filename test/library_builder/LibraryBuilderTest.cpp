#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>

#include "Epub.h"
#include "LibraryBuilder.h"
#include "LibraryIndexFile.h"

using namespace library;

namespace {

constexpr char INDEX[] = "/.crosspoint/library.idx";

std::string numbered(const char* prefix, const unsigned value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%s%04u", prefix, value);
  return text;
}

std::string pathAt(LibraryIndexFile& index, const SortOrder order, const uint16_t row) {
  const uint16_t ordinal = index.ordinalForRow(order, row);
  if (ordinal == 0xFFFF) return {};
  ClixRecord record{};
  if (!index.readRecord(ordinal, record)) return {};
  std::string path;
  return index.readPath(record, path) ? path : std::string();
}

class LibraryBuilderTest : public ::testing::Test {
 protected:
  BuildStats stats;

  void SetUp() override {
    fake::reset();
    bookMetadata.clear();
    fake::add("/a.epub");
    fake::add("/b.epub");
  }

  void initial() { ASSERT_TRUE(buildLibraryIndex("/", stats, true)); }
};

}  // namespace

TEST(LibraryBookFileTest, AcceptsBookFilesTheWalkLists) {
  EXPECT_TRUE(isLibraryBookFile("book.epub"));
  EXPECT_TRUE(isLibraryBookFile("/Books/book.epub"));
  EXPECT_TRUE(isLibraryBookFile("/notes.txt"));
  EXPECT_TRUE(isLibraryBookFile("/a/b/c/readme.md"));
  EXPECT_TRUE(isLibraryBookFile("/Comics/issue.xtc"));
  EXPECT_TRUE(isLibraryBookFile("/Comics/issue.xtch"));
  EXPECT_TRUE(isLibraryBookFile("/Books/./book.epub"));
}

TEST(LibraryBookFileTest, RejectsOtherFilesAndHiddenNames) {
  EXPECT_FALSE(isLibraryBookFile(""));
  EXPECT_FALSE(isLibraryBookFile("/Books/book.pdf"));
  EXPECT_FALSE(isLibraryBookFile("/Books/book.epub.part"));
  EXPECT_FALSE(isLibraryBookFile("/.crosspoint/library.dirty"));
  EXPECT_FALSE(isLibraryBookFile("/.crosspoint/plugins/foo/README.md"));
  EXPECT_FALSE(isLibraryBookFile("/.plugins/foo/notes.txt"));
  EXPECT_FALSE(isLibraryBookFile("/Books/.hidden/book.epub"));
  EXPECT_FALSE(isLibraryBookFile("/Books/._book.epub"));
  EXPECT_FALSE(isLibraryBookFile("._book.epub"));
}

TEST(LibraryBookFileTest, RejectsGeneratedTextFilesOnlyAtRoot) {
  for (const auto* name : {"My Clippings.txt", "crash_report.txt", "MY CLIPPINGS.TXT", "CRASH_REPORT.TXT"}) {
    for (const auto* root : {"", "/", "//", "./", "/./", "/.//./"}) {
      EXPECT_FALSE(isLibraryBookFile(std::string(root) + name));
    }
    EXPECT_TRUE(isLibraryBookFile(std::string("/Books/") + name));
    EXPECT_TRUE(isLibraryBookFile(std::string("Books/./") + name));
  }
  EXPECT_TRUE(isLibraryBookFile("/My Clippings.txt.epub"));
  EXPECT_TRUE(isLibraryBookFile("/old_crash_report.txt"));
  EXPECT_TRUE(isLibraryBookFile("/notes.txt"));
  EXPECT_TRUE(isLibraryBookFile("/My Clippings.txt/book.epub"));
  EXPECT_TRUE(isLibraryBookFile("/Not My Clippings.txt"));
}

TEST_F(LibraryBuilderTest, SkipsGeneratedTextFilesOnlyAtRoot) {
  fake::add("/My Clippings.txt");
  fake::add("/crash_report.txt");
  fake::add("/Books/My Clippings.txt");
  fake::add("/Books/crash_report.txt");
  fake::add("/notes.txt");

  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), 5u);
  std::vector<std::string> actual;
  for (uint16_t row = 0; row < index.bookCount(); row++) {
    actual.push_back(pathAt(index, SortOrder::TitleAsc, row));
  }
  std::sort(actual.begin(), actual.end());
  const std::vector<std::string> expected = {"/Books/My Clippings.txt", "/Books/crash_report.txt", "/a.epub", "/b.epub",
                                             "/notes.txt"};
  EXPECT_EQ(actual, expected);
}

TEST_F(LibraryBuilderTest, ScansDirectoriesNamedLikeGeneratedTextFiles) {
  fake::add("/My Clippings.txt/book.epub");
  fake::add("/crash_report.txt/book.epub");

  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), 4u);
  std::vector<std::string> actual;
  for (uint16_t row = 0; row < index.bookCount(); row++) {
    actual.push_back(pathAt(index, SortOrder::TitleAsc, row));
  }
  std::sort(actual.begin(), actual.end());
  const std::vector<std::string> expected = {"/My Clippings.txt/book.epub", "/a.epub", "/b.epub",
                                             "/crash_report.txt/book.epub"};
  EXPECT_EQ(actual, expected);
}

TEST(LibraryBookFileTest, RejectsSystemFoldersWithoutHidingOrdinaryTextBooks) {
  EXPECT_FALSE(isLibraryBookFile("/XTCache/fontPos.txt"));
  EXPECT_FALSE(isLibraryBookFile("/Backup/XTCache/epub/book/language.txt"));
  EXPECT_FALSE(isLibraryBookFile("/System Volume Information/notes.txt"));
  EXPECT_TRUE(isLibraryBookFile("/fontPos.txt"));
  EXPECT_TRUE(isLibraryBookFile("/language.txt"));
  EXPECT_TRUE(isLibraryBookFile("/XTCacheArchive/book.txt"));
}

TEST_F(LibraryBuilderTest, SkipsSystemFolderContents) {
  fake::add("/XTCache/fontPos.txt");
  fake::add("/XTCache/epub/book/language.txt");
  fake::add("/System Volume Information/notes.txt");
  fake::add("/fontPos.txt");
  fake::add("/language.txt");
  fake::add("/XTCacheArchive/book.txt");

  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(index.header().bookCount, 5u);
  EXPECT_EQ(fake::directoryEntriesByPath["/XTCache/fontPos.txt"], 0u);
  EXPECT_EQ(fake::directoryEntriesByPath["/XTCache/epub"], 0u);
  EXPECT_EQ(fake::directoryEntriesByPath["/System Volume Information/notes.txt"], 0u);
}

TEST(LibraryBookFileTest, RejectsResourceRootsButNotNestedNamesOrSubstrings) {
  for (const auto* root : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay"}) {
    const std::string path = std::string("/") + root;
    EXPECT_FALSE(isLibraryBookFile(path + "/LICENSE.txt")) << path;
    EXPECT_FALSE(isLibraryBookFile(path + "/nested/book.epub")) << path;
    EXPECT_FALSE(isLibraryBookFile("/./" + path + "/README.md")) << path;
    EXPECT_TRUE(isLibraryBookFile(path + "-books/book.epub")) << path;
    EXPECT_TRUE(isLibraryBookFile(std::string("/books-") + root + "/book.epub")) << path;
    EXPECT_TRUE(isLibraryBookFile(std::string("/books-") + root + "-archive/book.epub")) << path;
    EXPECT_TRUE(isLibraryBookFile("/Books" + path + "/book.txt")) << path;
    EXPECT_TRUE(isLibraryBookFile(path + ".txt")) << path;
  }
  EXPECT_FALSE(isLibraryBookFile("/FoNtS/family/LICENSE.TXT"));
  EXPECT_FALSE(isLibraryBookFile("/DICTIONARIES/nested/book.epub"));
}

TEST(LibraryBookFileTest, ResourceRootsUseAsciiCaseInsensitiveMatching) {
  for (const auto* name : {"FoNtS", "DiCtIoNaRiEs", "PlUgInS", "SlEeP", "SlEeP-OvErLaY"}) {
    const std::string root = std::string("/") + name;
    EXPECT_FALSE(isLibraryBookFile(root + "/book.epub")) << root;
    EXPECT_TRUE(isLibraryBookFile("/books" + root + "/book.epub")) << root;
    EXPECT_TRUE(isLibraryBookFile(root + "-books/book.epub")) << root;
  }
  EXPECT_TRUE(isLibraryBookFile("/f\xC3\xB6nt/book.epub"));
  EXPECT_TRUE(isLibraryBookFile("/font\xC5\xBF/book.epub"));
}

TEST_F(LibraryBuilderTest, ScansNestedSkippedNamesAndRootSubstringNames) {
  std::vector<std::string> expected = {"/a.epub", "/b.epub"};
  expected.reserve(expected.size() + 5 * 4);
  for (const auto* name : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay"}) {
    expected.push_back(std::string("/books/") + name + "/nested/book.epub");
    expected.push_back(std::string("/") + name + "-books/nested/book.epub");
    expected.push_back(std::string("/books-") + name + "/nested/book.epub");
    expected.push_back(std::string("/books-") + name + "-archive/nested/book.epub");
  }
  for (const auto& path : expected) fake::add(path);

  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), expected.size());
  std::vector<std::string> actual;
  actual.reserve(index.bookCount());
  for (uint16_t row = 0; row < index.bookCount(); row++) {
    actual.push_back(pathAt(index, SortOrder::TitleAsc, row));
  }
  std::sort(actual.begin(), actual.end());
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(actual, expected);
  for (const auto& path : expected) {
    EXPECT_GT(fake::directoryEntriesByPath[path], 0u) << path;
  }
}

TEST_F(LibraryBuilderTest, PrunesResourceRootsWithoutScanningTheirContents) {
  std::vector<std::string> expected = {"/a.epub", "/b.epub"};
  expected.reserve(expected.size() + 6 * 3);
  for (const auto* root : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay", "FoNtS"}) {
    const std::string path = std::string("/") + root;
    fake::add(path + "/LICENSE.txt");
    fake::add(path + "/nested/book.epub");
    expected.push_back(path + "-books/book.epub");
    expected.push_back("/Books" + path + "/book.txt");
    expected.push_back(path + ".txt");
  }
  for (const auto& path : expected) fake::add(path);

  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), expected.size());
  std::vector<std::string> actual;
  actual.reserve(index.bookCount());
  for (uint16_t row = 0; row < index.bookCount(); row++) {
    actual.push_back(pathAt(index, SortOrder::TitleAsc, row));
  }
  std::sort(actual.begin(), actual.end());
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(actual, expected);
  for (const auto* root : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay", "FoNtS"}) {
    const std::string path = std::string("/") + root;
    EXPECT_EQ(fake::directoryEntriesByPath[path + "/LICENSE.txt"], 0u) << path;
    EXPECT_EQ(fake::directoryEntriesByPath[path + "/nested"], 0u) << path;
    EXPECT_EQ(fake::directoryEntriesByPath[path + "/nested/book.epub"], 0u) << path;
  }
}

TEST_F(LibraryBuilderTest, RootAliasesApplyTheSameResourceExclusions) {
  for (const auto* alias : {"/", "//", "///", "/./", "/.//./", ".", "./", ".//."}) {
    SCOPED_TRACE(alias);
    fake::reset();
    EXPECT_TRUE(isLibraryBookFile(std::string(alias) + "/books/sleep/book.epub"));
    EXPECT_TRUE(isLibraryBookFile(std::string(alias) + "/sleep-books/book.epub"));
    EXPECT_FALSE(isLibraryBookFile(std::string(alias) + "/books/.hidden/book.epub"));
    fake::add("/books/sleep/book.epub");
    fake::add("/sleep-books/book.epub");
    for (const auto* name : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay"}) {
      const std::string root = std::string("/") + name;
      fake::add(root + "/LICENSE.txt");
      fake::add(root + "/nested/book.epub");
      EXPECT_FALSE(isLibraryBookFile(std::string(alias) + "/" + name + "/LICENSE.txt"));
    }

    ASSERT_TRUE(buildLibraryIndex(alias, stats));

    LibraryIndexFile index;
    ASSERT_TRUE(index.open(INDEX));
    ASSERT_EQ(index.bookCount(), 2u);
    std::vector<std::string> actual;
    actual.reserve(index.bookCount());
    for (uint16_t row = 0; row < index.bookCount(); row++) {
      actual.push_back(pathAt(index, SortOrder::TitleAsc, row));
    }
    std::sort(actual.begin(), actual.end());
    EXPECT_EQ(actual, (std::vector<std::string>{"/books/sleep/book.epub", "/sleep-books/book.epub"}));
    for (const auto* name : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay"}) {
      const std::string root = std::string("/") + name;
      EXPECT_EQ(fake::directoryEntriesByPath[root + "/LICENSE.txt"], 0u);
      EXPECT_EQ(fake::directoryEntriesByPath[root + "/nested"], 0u);
    }
  }
}

TEST_F(LibraryBuilderTest, SubRootScansSkipResourceFoldersAndTheirDescendants) {
  for (const auto* name : {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay", "FoNtS"}) {
    const std::string root = std::string("/") + name;
    for (const auto* alias : {"", "/", "/./"}) {
      for (const auto* suffix : {"", "/nested"}) {
        const std::string scanRoot = std::string(alias) + root + suffix;
        SCOPED_TRACE(scanRoot);
        fake::reset();
        fake::add(root + "/book.epub");
        fake::add(root + "/nested/book.txt");
        EXPECT_FALSE(isLibraryBookFile(scanRoot + "/book.epub"));

        ASSERT_TRUE(buildLibraryIndex(scanRoot.c_str(), stats));

        LibraryIndexFile index;
        ASSERT_TRUE(index.open(INDEX));
        EXPECT_EQ(index.bookCount(), 0u);
        EXPECT_EQ(fake::directoryEntriesByPath[root + "/book.epub"], 0u);
        EXPECT_EQ(fake::directoryEntriesByPath[root + "/nested"], 0u);
        EXPECT_EQ(fake::directoryEntriesByPath[root + "/nested/book.txt"], 0u);
      }
    }
  }
}

TEST_F(LibraryBuilderTest, SubRootScansKeepNestedAndSubstringResourceNames) {
  for (const auto* scanRoot : {"/books", "/books/fonts", "/sleep-books", "/books-sleep"}) {
    SCOPED_TRACE(scanRoot);
    fake::reset();
    const std::string bookPath = std::string(scanRoot) + "/sleep/book.epub";
    fake::add(bookPath);
    EXPECT_TRUE(isLibraryBookFile(bookPath));

    ASSERT_TRUE(buildLibraryIndex(scanRoot, stats));

    LibraryIndexFile index;
    ASSERT_TRUE(index.open(INDEX));
    ASSERT_EQ(index.bookCount(), 1u);
    EXPECT_EQ(pathAt(index, SortOrder::TitleAsc, 0), bookPath);
    EXPECT_GT(fake::directoryEntriesByPath[bookPath], 0u);
  }
}

TEST_F(LibraryBuilderTest, XtcTitleAndAuthorComeFromTheFile) {
  fake::add("/Comics/one.xtc");
  fake::add("/Comics/two.xtch");
  bookMetadata["/Comics/one.xtc"] = {"Go Problems", "Cho Chikun", true};
  bookMetadata["/Comics/two.xtch"] = {"Sakata no Go", "Sakata Eio", true};
  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.header().bookCount, 4u);
  bool sawXtc = false;
  bool sawXtch = false;
  for (uint16_t ordinal = 0; ordinal < index.header().bookCount; ordinal++) {
    ClixRecord record{};
    std::string path;
    std::string title;
    std::string author;
    ASSERT_TRUE(index.readRecord(ordinal, record));
    ASSERT_TRUE(index.readPath(record, path));
    if (path != "/Comics/one.xtc" && path != "/Comics/two.xtch") continue;
    ASSERT_TRUE(index.readTitle(record, title));
    ASSERT_TRUE(index.readAuthor(record, author));
    EXPECT_EQ(title, bookMetadata[path].title);
    EXPECT_EQ(author, bookMetadata[path].author);
    (path == "/Comics/one.xtc" ? sawXtc : sawXtch) = true;
  }
  EXPECT_TRUE(sawXtc);
  EXPECT_TRUE(sawXtch);
}

TEST_F(LibraryBuilderTest, UnchangedRebuildReusesMetadataAndDoesNotReplaceIndex) {
  initial();
  const auto old = fake::files[INDEX]->bytes;
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  EXPECT_EQ(fake::parses, 0u);
  EXPECT_EQ(stats.parsed, 0);
  EXPECT_EQ(stats.metadataReused, 2);
  EXPECT_FALSE(stats.indexReplaced);
  EXPECT_EQ(fake::files[INDEX]->bytes, old);
}

TEST_F(LibraryBuilderTest, FolderHeavyUnchangedReconciliationIoScalesLinearly) {
  const auto measure = [this](const unsigned count) {
    fake::reset();
    bookMetadata.clear();
    for (unsigned i = 0; i < count; i++) {
      fake::add("/folder" + numbered("", i) + "/book.txt");
    }
    if (!buildLibraryIndex("/", stats, false)) {
      ADD_FAILURE() << "initial build failed for " << count << " books";
      return 0u;
    }
    fake::resetIoCounters();
    if (!buildLibraryIndex("/", stats, false)) {
      ADD_FAILURE() << "unchanged build failed for " << count << " books";
      return 0u;
    }
    EXPECT_EQ(stats.metadataReused, count);
    EXPECT_FALSE(stats.indexReplaced);
    return fake::reads + fake::seeks;
  };

  const unsigned smallIo = measure(128);
  const unsigned largeIo = measure(256);
  EXPECT_LT(largeIo, smallIo * 3u);
}

TEST_F(LibraryBuilderTest, DirectoryEntriesAreEnumeratedOnceWithoutReopeningDirectories) {
  fake::add("/folder/c.txt");

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));

  EXPECT_EQ(fake::directoryEntriesByPath["/a.epub"], 1u);
  EXPECT_EQ(fake::directoryEntriesByPath["/b.epub"], 1u);
  EXPECT_EQ(fake::directoryEntriesByPath["/folder"], 1u);
  EXPECT_EQ(fake::directoryEntriesByPath["/folder/c.txt"], 1u);
  EXPECT_EQ(fake::directoryOpensByPath.size(), 1u);
  EXPECT_EQ(fake::directoryOpensByPath["/"], 1u);
}

TEST_F(LibraryBuilderTest, DirectoryWalkResumesAtEachLevelAndStopsAtDepthLimit) {
  fake::add("/a/b/c/d/e/f/too-deep.txt");
  fake::add("/a/b/c/d/e/within-depth.txt");
  fake::add("/a/b/c/d/sibling.txt");

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));

  EXPECT_EQ(stats.books, 4);
  EXPECT_EQ(fake::directoryEntriesByPath["/a/b/c/d/e/within-depth.txt"], 1u);
  EXPECT_EQ(fake::directoryEntriesByPath["/a/b/c/d/sibling.txt"], 1u);
  EXPECT_EQ(fake::directoryEntriesByPath["/b.epub"], 1u);
  EXPECT_EQ(fake::directoryEntriesByPath.count("/a/b/c/d/e/f/too-deep.txt"), 0u);
}

TEST_F(LibraryBuilderTest, DirectoryWalkPreservesPathLookupForNamesTrimmedBySdFat) {
  fake::add("/ Leading/ignored.txt");
  fake::add("/Trailing space /ignored.txt");
  fake::add("/Trailing dot./ignored.txt");
  fake::add("/Trailing dot/book.txt");
  fake::openPathAliases = {
      {"/ Leading", "/Leading"}, {"/Trailing space ", "/Trailing space"}, {"/Trailing dot.", "/Trailing dot"}};

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));

  EXPECT_EQ(stats.books, 4);
  EXPECT_EQ(fake::directoryEntriesByPath["/Trailing dot/book.txt"], 2u);
  EXPECT_EQ(fake::directoryEntriesByPath.count("/ Leading/ignored.txt"), 0u);
  EXPECT_EQ(fake::directoryEntriesByPath.count("/Trailing space /ignored.txt"), 0u);
  EXPECT_EQ(fake::directoryEntriesByPath.count("/Trailing dot./ignored.txt"), 0u);
}

TEST_F(LibraryBuilderTest, StagingAndIndexWritesAreBatched) {
  fake::reset();
  for (unsigned i = 0; i < 128; i++) fake::add("/book" + numbered("", i) + ".txt");

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));

  EXPECT_LT(fake::writesByPath["/.crosspoint/library.stage"], 64u);
  EXPECT_LT(fake::writesByPath["/.crosspoint/library.new"], 32u);
}

TEST_F(LibraryBuilderTest, ParentDuplicateTrackingSurvivesDirectoryRecursion) {
  fake::add("/folder/c.txt");
  fake::duplicateDirectoryEntry("/a.epub");

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));

  EXPECT_EQ(stats.books, 3);
  EXPECT_EQ(stats.duplicatesDropped, 1);
}

TEST_F(LibraryBuilderTest, TimestampAndSizeChangesParseOnlyTheChangedBook) {
  initial();
  fake::files["/a.epub"]->time++;
  fake::parses = 0;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 1u);
  EXPECT_EQ(stats.metadataReused, 1);

  fake::files["/b.epub"]->bytes.push_back('x');
  fake::parses = 0;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 1u);
  EXPECT_EQ(stats.metadataReused, 1);
}

TEST_F(LibraryBuilderTest, ZeroTimestampAndFailedExtractionAreNeverFresh) {
  fake::files["/a.epub"]->time = 0;
  bookMetadata["/b.epub"].success = false;
  initial();
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  EXPECT_EQ(fake::parses, 2u);
  EXPECT_EQ(stats.metadataReused, 0);
  EXPECT_TRUE(stats.indexReplaced);
}

TEST_F(LibraryBuilderTest, MetadataModeChangesInvalidateCachedMetadata) {
  initial();
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));
  EXPECT_EQ(fake::parses, 0u);
  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(index.header().metadataEnabled, 0);
  index.close();

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 2u);
}

TEST_F(LibraryBuilderTest, RebuildVotesFromSourceAuthorInsteadOfPriorCanonicalAuthor) {
  fake::add("/c.epub");
  bookMetadata["/a.epub"].author = "Victor Hugo";
  bookMetadata["/b.epub"].author = "Hugo Victor";
  bookMetadata["/c.epub"].author = "Hugo Victor";
  initial();
  ASSERT_TRUE(Storage.remove("/b.epub"));
  ASSERT_TRUE(Storage.remove("/c.epub"));
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  EXPECT_EQ(fake::parses, 0u);
  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ClixRecord record{};
  std::string author;
  ASSERT_TRUE(index.readRecord(0, record));
  ASSERT_TRUE(index.readAuthor(record, author));
  EXPECT_EQ(author, "Victor Hugo");
}

TEST_F(LibraryBuilderTest, EqualBasenamesInDifferentFoldersReconcileIndependently) {
  fake::add("/one/same.epub");
  fake::add("/two/same.epub");
  bookMetadata["/one/same.epub"].title = "One";
  bookMetadata["/two/same.epub"].title = "Two";
  initial();
  fake::files["/two/same.epub"]->time++;
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  EXPECT_EQ(fake::parses, 1u);
  EXPECT_EQ(stats.metadataReused, 3);
}

TEST_F(LibraryBuilderTest, ArrivalOrderFollowsModificationTimeOverDiscoveryOrder) {
  // a and b exist with the default time; c lands with an older timestamp and d
  // with the newest, so file times, not walk or firstSeen order, decide.
  fake::add("/c.epub", "book c", /*time=*/0);
  fake::add("/d.epub", "book d", /*time=*/9);
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 0), "/c.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 1), "/a.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 2), "/b.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 3), "/d.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentDesc, 0), "/d.epub");
}

TEST_F(LibraryBuilderTest, AddedRemovedMovedAndRenamedBooksKeepArrivalOrder) {
  initial();
  fake::add("/c.epub");
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 0), "/a.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 1), "/b.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 2), "/c.epub");
  index.close();

  ASSERT_TRUE(Storage.remove("/b.epub"));
  ASSERT_TRUE(Storage.rename("/a.epub", "/moved.epub"));
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.removed, 1);
  EXPECT_EQ(stats.renamed, 1);
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 0), "/moved.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 1), "/c.epub");
  index.close();

  ASSERT_TRUE(Storage.rename("/moved.epub", "/renamed.epub"));
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.renamed, 1);
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 0), "/renamed.epub");
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 1), "/c.epub");
}

TEST_F(LibraryBuilderTest, WholeFolderRenameWithUniqueSizePreservesArrivalOrder) {
  fake::add("/old/unique.epub", "a uniquely sized book");
  initial();
  ASSERT_TRUE(Storage.mkdir("/new"));
  ASSERT_TRUE(Storage.rename("/old/unique.epub", "/new/unique.epub"));
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));

  EXPECT_EQ(stats.renamed, 1);
  EXPECT_EQ(stats.removed, 0);
  EXPECT_EQ(fake::parses, 1u);
  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, 2), "/new/unique.epub");
}

TEST_F(LibraryBuilderTest, DuplicateDetectionRemainsBoundedAndFindsTrackedKeysAfterTheCap) {
  fake::duplicateDirectoryEntry("/a.epub");
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.books, 2);
  EXPECT_EQ(stats.duplicatesDropped, 1);
  EXPECT_FALSE(stats.dedupDegraded);

  fake::reset();
  bookMetadata.clear();
  for (unsigned i = 0; i <= LIBRARY_MAX_DEDUP_KEYS; i++) {
    fake::add("/book" + numbered("", i) + ".txt");
  }
  fake::duplicateDirectoryEntry("/book0000.txt");
  ASSERT_TRUE(buildLibraryIndex("/", stats, false));
  EXPECT_EQ(stats.books, LIBRARY_MAX_DEDUP_KEYS + 1);
  EXPECT_EQ(stats.duplicatesDropped, 1);
  EXPECT_TRUE(stats.dedupDegraded);
  EXPECT_LT(fake::delays, 2000u);
}

TEST_F(LibraryBuilderTest, ReadWriteCloseAndAllocationFailuresRetainPreviousIndex) {
  initial();
  const auto old = fake::files[INDEX]->bytes;

  fake::failRead = 0;
  EXPECT_FALSE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::files[INDEX]->bytes, old);
  fake::failRead = -1;

  fake::files["/a.epub"]->time++;
  fake::failWrite = 0;
  EXPECT_FALSE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::files[INDEX]->bytes, old);
  fake::failWrite = -1;

  fake::failWritePath = "/.crosspoint/library.new";
  EXPECT_FALSE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::files[INDEX]->bytes, old);

  fake::failClosePath = "/.crosspoint/library.new";
  EXPECT_FALSE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::files[INDEX]->bytes, old);

  fake::failAlloc = 3;
  EXPECT_FALSE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::files[INDEX]->bytes, old);
  fake::failAlloc = -1;

  fake::failRename = 1;
  EXPECT_FALSE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::files[INDEX]->bytes, old);
}

TEST_F(LibraryBuilderTest, RecordWithATruncatedPathHashIsReadAgain) {
  initial();
  auto& bytes = fake::files[INDEX]->bytes;
  ClixHeader header{};
  std::memcpy(&header, bytes.data(), sizeof(header));
  ClixRecord record{};
  std::memcpy(&record, bytes.data() + recordOffset(header, 0), sizeof(record));
  record.nameOff = header.nameLen - 4;
  std::memcpy(bytes.data() + recordOffset(header, 0), &record, sizeof(record));
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 1u);
  EXPECT_TRUE(stats.indexReplaced);
  EXPECT_FALSE(Storage.exists("/.crosspoint/library.stage"));
  EXPECT_FALSE(Storage.exists("/.crosspoint/library.stage.f"));

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), 2);
  std::vector<std::string> paths = {pathAt(index, SortOrder::TitleAsc, 0), pathAt(index, SortOrder::TitleAsc, 1)};
  std::sort(paths.begin(), paths.end());
  EXPECT_EQ(paths, (std::vector<std::string>{"/a.epub", "/b.epub"}));
}

TEST_F(LibraryBuilderTest, DamagedNameBlobIsReadAgainAndRepaired) {
  initial();
  // The section ends with the last book's rank length, which must be 0 or 4.
  fake::files[INDEX]->bytes.back() = 2;
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 1u);
  EXPECT_EQ(stats.metadataReused, 1);
  EXPECT_TRUE(stats.indexReplaced);

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 1u);
  EXPECT_FALSE(stats.indexReplaced);
}

TEST_F(LibraryBuilderTest, LibrariesPastOldGateAndAtFormatCeilingKeepAllOrders) {
  for (const unsigned count : {513u, static_cast<unsigned>(CLIX_MAX_RECORDS)}) {
    fake::reset();
    bookMetadata.clear();
    std::vector<unsigned> authorOrder(count);
    std::iota(authorOrder.begin(), authorOrder.end(), 0u);
    for (unsigned i = 0; i < count; i++) {
      const std::string path = "/book" + numbered("", i) + ".epub";
      fake::add(path);
      bookMetadata[path].title = numbered("Title ", count - 1 - i);
      bookMetadata[path].author = numbered("Writer ", (i * (count == 513 ? 257u : 2053u)) % count);
    }

    ASSERT_TRUE(buildLibraryIndex("/", stats, true)) << count;
    ASSERT_EQ(stats.books, count);
    EXPECT_FALSE(stats.ranksDegraded);

    if (count == CLIX_MAX_RECORDS) {
      const auto old = fake::files[INDEX]->bytes;
      fake::parses = 0;
      fake::resetIoCounters();
      ASSERT_TRUE(buildLibraryIndex("/", stats, true));
      EXPECT_EQ(fake::parses, 0u);
      EXPECT_EQ(stats.metadataReused, CLIX_MAX_RECORDS);
      EXPECT_FALSE(stats.indexReplaced);
      EXPECT_EQ(fake::files[INDEX]->bytes, old);
      EXPECT_LT(fake::delays, 10000u);
    }

    std::sort(authorOrder.begin(), authorOrder.end(), [count](const unsigned a, const unsigned b) {
      return (a * (count == 513 ? 257u : 2053u)) % count < (b * (count == 513 ? 257u : 2053u)) % count;
    });
    LibraryIndexFile index;
    ASSERT_TRUE(index.open(INDEX));
    for (uint16_t row = 0; row < count; row++) {
      EXPECT_EQ(pathAt(index, SortOrder::RecentAsc, row), "/book" + numbered("", row) + ".epub") << count << ':' << row;
      EXPECT_EQ(pathAt(index, SortOrder::TitleAsc, row), "/book" + numbered("", count - 1 - row) + ".epub")
          << count << ':' << row;
      EXPECT_EQ(pathAt(index, SortOrder::AuthorAsc, row), "/book" + numbered("", authorOrder[row]) + ".epub")
          << count << ':' << row;
    }
  }
}

TEST_F(LibraryBuilderTest, SortAllocationFailureProducesValidDegradedIndex) {
  fake::reset();
  for (unsigned i = 0; i < 513; i++) fake::add("/book" + numbered("", i) + ".txt");
  fake::failAlloc = 6;

  ASSERT_TRUE(buildLibraryIndex("/", stats, false));
  EXPECT_TRUE(fake::failureTriggered);
  EXPECT_TRUE(stats.ranksDegraded);
  EXPECT_TRUE(stats.indexReplaced);

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  EXPECT_EQ(index.bookCount(), 513);
}

TEST_F(LibraryBuilderTest, SeriesMetadataRoundTripsAndReusesWithoutReparsing) {
  fake::reset();
  bookMetadata.clear();
  fake::add("/a.epub", "bookA", 1700000001);
  fake::add("/b.epub", "bookB", 1700000002);
  fake::add("/c.epub", "bookC", 1700000003);
  bookMetadata["/a.epub"] = {"Dune", "Frank Herbert", true, "Dune Chronicles", 1.0f};
  bookMetadata["/b.epub"] = {"Dune Novella", "Frank Herbert", true, "Dune Chronicles", 1.5f};
  bookMetadata["/c.epub"] = {"Standalone", "Someone", true, "", std::nullopt};

  fake::parses = 0;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 3u);

  {
    LibraryIndexFile index;
    ASSERT_TRUE(index.open(INDEX));
    ASSERT_EQ(index.bookCount(), 3u);
    std::map<std::string, std::pair<std::string, std::optional<float>>> got;
    for (uint16_t ord = 0; ord < index.bookCount(); ++ord) {
      ClixRecord rec{};
      std::string path, series;
      std::optional<float> rank;
      ASSERT_TRUE(index.readRecord(ord, rec));
      ASSERT_TRUE(index.readPath(rec, path));
      ASSERT_TRUE(index.readSeries(rec, series, rank));
      got[path] = {series, rank};
    }
    EXPECT_EQ(got["/a.epub"].first, "Dune Chronicles");
    ASSERT_TRUE(got["/a.epub"].second.has_value());
    EXPECT_FLOAT_EQ(*got["/a.epub"].second, 1.0f);
    EXPECT_EQ(got["/b.epub"].first, "Dune Chronicles");
    ASSERT_TRUE(got["/b.epub"].second.has_value());
    EXPECT_FLOAT_EQ(*got["/b.epub"].second, 1.5f);
    EXPECT_TRUE(got["/c.epub"].first.empty());
    EXPECT_FALSE(got["/c.epub"].second.has_value());
  }

  // Second build reuses series without reparsing EPUBs.
  fake::parses = 0;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 0u);
  EXPECT_EQ(stats.metadataReused, 3u);

  LibraryIndexFile index2;
  ASSERT_TRUE(index2.open(INDEX));
  for (uint16_t ord = 0; ord < index2.bookCount(); ++ord) {
    ClixRecord rec{};
    std::string path, series;
    std::optional<float> rank;
    ASSERT_TRUE(index2.readRecord(ord, rec));
    ASSERT_TRUE(index2.readPath(rec, path));
    ASSERT_TRUE(index2.readSeries(rec, series, rank));
    if (path == "/b.epub") {
      EXPECT_EQ(series, "Dune Chronicles");
      ASSERT_TRUE(rank.has_value());
      EXPECT_FLOAT_EQ(*rank, 1.5f);
    }
  }
}

TEST_F(LibraryBuilderTest, SkipsXteinkStockSystemFoldersAndNoticeTxts) {
  fake::reset();
  fake::add("/Books/real.epub");
  fake::add("/XTData/ime/notices/zh-Hans/2026102001/NOTICE.txt");
  fake::add("/XTData/ime/notices/zh-Hant/2026102001/NOTICE.txt");
  fake::add("/XTApps/u-301bfc00/notes.txt");
  fake::add("/Pushed Fonts/license.txt");
  fake::add("/screenshots/info.txt");

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.books, 1u);
  EXPECT_FALSE(isLibraryBookFile("/XTData/ime/notices/zh-Hans/2026102001/NOTICE.txt"));
  EXPECT_FALSE(isLibraryBookFile("/XTApps/u-301bfc00/notes.txt"));
  EXPECT_FALSE(isLibraryBookFile("/Pushed Fonts/license.txt"));
  EXPECT_FALSE(isLibraryBookFile("/screenshots/info.txt"));
  EXPECT_TRUE(isLibraryBookFile("/Books/real.epub"));
}

TEST_F(LibraryBuilderTest, KeepsVolumesWithSameTitleButDifferentSeriesRank) {
  fake::reset();
  bookMetadata.clear();
  fake::add("/Manga/v1/vol.epub", std::string(4000, 'a'), 100);
  fake::add("/Manga/v2/vol.epub", std::string(4000, 'b'), 200);
  bookMetadata["/Manga/v1/vol.epub"] = {"Berserk", "Kentaro Miura", true, "Berserk", 1.0f};
  bookMetadata["/Manga/v2/vol.epub"] = {"Berserk", "Kentaro Miura", true, "Berserk", 2.0f};

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.books, 2u);
  EXPECT_EQ(stats.duplicatesDropped, 0u);

  // The same volume twice is still one book.
  bookMetadata["/Manga/v2/vol.epub"] = {"Berserk", "Kentaro Miura", true, "Berserk", 1.0f};
  fake::reset();
  fake::add("/Manga/v1/vol.epub", std::string(4000, 'a'), 100);
  fake::add("/Manga/v2/vol.epub", std::string(4000, 'b'), 200);
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.books, 1u);
  EXPECT_EQ(stats.duplicatesDropped, 1u);
}

TEST_F(LibraryBuilderTest, UnnumberedCopyDoesNotAbsorbTwoVolumes) {
  fake::reset();
  bookMetadata.clear();
  fake::add("/a/vol.epub", std::string(4000, 'a'), 100);
  fake::add("/b/vol.epub", std::string(4000, 'b'), 200);
  fake::add("/c/vol.epub", std::string(4000, 'c'), 300);
  bookMetadata["/a/vol.epub"] = {"Berserk", "Kentaro Miura", true, "Berserk", 1.0f};
  bookMetadata["/b/vol.epub"] = {"Berserk", "Kentaro Miura", true, "", std::nullopt};
  bookMetadata["/c/vol.epub"] = {"Berserk", "Kentaro Miura", true, "Berserk", 2.0f};

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true, [](const uint64_t hash) -> int64_t {
    constexpr std::string_view reading = "/b/vol.epub";
    return hash == clixPathHash(reading.data(), reading.size()) ? 1000 : 0;
  }));
  EXPECT_EQ(stats.books, 2u);
}

TEST_F(LibraryBuilderTest, UnnumberedVolumesNeedMatchingFiles) {
  fake::reset();
  bookMetadata.clear();
  fake::add("/w/Berserk 00.xtc", std::string(4000, 'z'), 100);
  fake::add("/x/Berserk 01.xtc", std::string(4000, 'a'), 100);
  fake::add("/y/Berserk 02.xtc", std::string(4000, 'b'), 200);
  fake::add("/p/plain.epub", std::string(4000, 'c'), 100);
  fake::add("/q/plain.epub", std::string(4040, 'd'), 200);
  fake::add("/r/plain.epub", std::string(4040, 'd'), 300);
  for (const char* path :
       {"/w/Berserk 00.xtc", "/x/Berserk 01.xtc", "/y/Berserk 02.xtc", "/p/plain.epub", "/q/plain.epub", "/r/plain.epub"}) {
    bookMetadata[path] = {"Berserk", "Kentaro Miura", true, "", std::nullopt};
  }

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.books, 5u);
  EXPECT_EQ(stats.duplicatesDropped, 1u);
}

TEST_F(LibraryBuilderTest, KeepsBooksWhoseLongTitlesDifferPastTheSortKey) {
  fake::reset();
  bookMetadata.clear();
  const std::string shared(100, 't');
  fake::add("/a/one.epub", std::string(4000, 'a'), 100);
  fake::add("/b/two.epub", std::string(4000, 'b'), 200);
  bookMetadata["/a/one.epub"] = {shared + " part one", "Someone", true, "", std::nullopt};
  bookMetadata["/b/two.epub"] = {shared + " part two", "Someone", true, "", std::nullopt};

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(stats.books, 2u);
  EXPECT_EQ(stats.duplicatesDropped, 0u);
}

TEST_F(LibraryBuilderTest, DeduplicationKeepsTheCopyBeingRead) {
  fake::reset();
  bookMetadata.clear();
  fake::add("/Old/book.epub", std::string(4000, 'a'), 100);
  fake::add("/New/book.epub", std::string(4040, 'b'), 200);
  bookMetadata["/Old/book.epub"] = {"Dune", "Frank Herbert", true, "", std::nullopt};
  bookMetadata["/New/book.epub"] = {"Dune", "Frank Herbert", true, "Dune Chronicles", 1.0f};

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true, [](const uint64_t hash) -> int64_t {
    constexpr std::string_view reading = "/Old/book.epub";
    return hash == clixPathHash(reading.data(), reading.size()) ? 1000 : 0;
  }));
  EXPECT_EQ(stats.duplicatesDropped, 1u);

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), 1u);
  ClixRecord rec{};
  std::string path;
  ASSERT_TRUE(index.readRecord(0, rec));
  ASSERT_TRUE(index.readPath(rec, path));
  EXPECT_EQ(path, "/Old/book.epub");
}

TEST_F(LibraryBuilderTest, DeduplicatesSameBookMetadataAcrossFolders) {
  fake::reset();
  bookMetadata.clear();
  fake::add("/Books/Corey/Corey - Caliban's War.epub", std::string(4000, 'a'), 100);
  fake::add("/Books/Corey/The Expanse/02 - Caliban's War.epub", std::string(4040, 'b'), 200);
  fake::add("/Books/Corey/The Expanse/02 - Caliban's War.xtc", std::string(4040, 'c'), 200);
  bookMetadata["/Books/Corey/Corey - Caliban's War.epub"] = {"Caliban's War", "James S. A. Corey", true, "",
                                                             std::nullopt};
  bookMetadata["/Books/Corey/The Expanse/02 - Caliban's War.epub"] = {"Caliban's War", "James S. A. Corey", true,
                                                                      "The Expanse", 2.0f};
  bookMetadata["/Books/Corey/The Expanse/02 - Caliban's War.xtc"] = {"Caliban's War", "James S. A. Corey", true, "",
                                                                     std::nullopt};

  BuildStats stats;
  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  // The two EPUB duplicates collapse to 1 (keeping the series-enriched copy),
  // while the distinct XTC format stays separate.
  EXPECT_EQ(stats.books, 2u);
  EXPECT_EQ(stats.duplicatesDropped, 1u);

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), 2u);
  std::vector<std::string> paths;
  for (uint16_t ord = 0; ord < index.bookCount(); ++ord) {
    ClixRecord rec{};
    std::string path;
    ASSERT_TRUE(index.readRecord(ord, rec));
    ASSERT_TRUE(index.readPath(rec, path));
    paths.push_back(path);
  }
  EXPECT_NE(std::find(paths.begin(), paths.end(), "/Books/Corey/The Expanse/02 - Caliban's War.epub"), paths.end());
  EXPECT_NE(std::find(paths.begin(), paths.end(), "/Books/Corey/The Expanse/02 - Caliban's War.xtc"), paths.end());
  EXPECT_EQ(std::find(paths.begin(), paths.end(), "/Books/Corey/Corey - Caliban's War.epub"), paths.end());
}

TEST_F(LibraryBuilderTest, KeepsDifferentBooksInIndicAndUnknownScripts) {
  struct Pair {
    FakeMetadata first;
    FakeMetadata second;
  };
  const Pair pairs[] = {
      // Hindi, number 1 of two different series.
      {{"\u0939\u0940\u0930\u093E", "\u0932\u0947\u0916\u0915", true, "\u0915\u093F", 1.0f},
       {"\u092E\u094B\u0924\u0940", "\u0932\u0947\u0916\u0915", true, "\u0915\u0940", 1.0f}},
      // Tibetan folds to nothing: titles, then authors, then series.
      {{"\u0F40", "Someone", true, "", 1.0f}, {"\u0F41", "Someone", true, "", 1.0f}},
      {{"Poems", "\u0F40", true, "", 1.0f}, {"Poems", "\u0F41", true, "", 1.0f}},
      {{"Poems", "Someone", true, "\u0F40", 1.0f}, {"Poems", "Someone", true, "\u0F41", 1.0f}},
  };
  for (const auto& pair : pairs) {
    fake::reset();
    bookMetadata.clear();
    fake::add("/a/book.epub", std::string(4000, 'a'), 100);
    fake::add("/b/book.epub", std::string(4000, 'b'), 200);
    bookMetadata["/a/book.epub"] = pair.first;
    bookMetadata["/b/book.epub"] = pair.second;
    ASSERT_TRUE(buildLibraryIndex("/", stats, true));
    EXPECT_EQ(stats.books, 2) << pair.first.title;
    EXPECT_EQ(stats.duplicatesDropped, 0) << pair.first.title;
  }
}

TEST_F(LibraryBuilderTest, AuthorsSharingACutKeyKeepTheirOwnNames) {
  // The twelve key bytes hold four of these letters, and all three names start with the same four.
  const std::string given = "\u0932\u093E\u0932";
  const std::string first = "\u0930\u0935\u0940\u0928\u0926\u0915";
  const std::string second = "\u0930\u0935\u0940\u0928\u0926\u0928";
  fake::add("/c.epub");
  bookMetadata["/a.epub"].author = first + " " + given;
  bookMetadata["/b.epub"].author = second + " " + given;
  bookMetadata["/c.epub"].author = given + " " + first;
  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_EQ(index.bookCount(), 3);
  for (uint16_t ordinal = 0; ordinal < 3; ordinal++) {
    ClixRecord record{};
    std::string path;
    std::string author;
    ASSERT_TRUE(index.readRecord(ordinal, record));
    ASSERT_TRUE(index.readPath(record, path));
    ASSERT_TRUE(index.readAuthor(record, author));
    EXPECT_EQ(author, (path == "/b.epub" ? second : first) + " " + given) << path;
  }
}

TEST_F(LibraryBuilderTest, TitlesThatStartAlikeAreNotReadInPairs) {
  const auto readsFor = [this](const bool sharedStart) {
    fake::reset();
    bookMetadata.clear();
    for (unsigned i = 0; i < 120; i++) {
      const std::string path = "/v" + numbered("", i) + ".epub";
      fake::add(path, std::string(4000, 'a'));
      bookMetadata[path].title = sharedStart ? numbered("One Piece Volume ", i) : numbered("", i) + " One Piece Volume";
    }
    fake::resetIoCounters();
    EXPECT_TRUE(buildLibraryIndex("/", stats, true));
    EXPECT_EQ(stats.books, 120);
    return fake::reads;
  };
  const unsigned distinct = readsFor(false);
  EXPECT_LE(readsFor(true), distinct + 10u);
}

TEST_F(LibraryBuilderTest, AuthorsWithTheSameAsciiStartKeepTheirOwnNames) {
  // The cut key is all ASCII; the names differ after it.
  const std::string first = "Abcdefghijkl \u0E2A\u0E21\u0E0A\u0E32\u0E22";
  const std::string second = "Abcdefghijkl \u0E2A\u0E21\u0E28\u0E23\u0E35";
  bookMetadata["/a.epub"].author = first;
  bookMetadata["/b.epub"].author = second;
  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  for (uint16_t ordinal = 0; ordinal < 2; ordinal++) {
    ClixRecord record{};
    std::string path;
    std::string author;
    ASSERT_TRUE(index.readRecord(ordinal, record));
    ASSERT_TRUE(index.readPath(record, path));
    ASSERT_TRUE(index.readAuthor(record, author));
    EXPECT_EQ(author, path == "/a.epub" ? first : second);
  }
}

TEST_F(LibraryBuilderTest, AuthorsSharingALongFirstNameKeepTheirOwnNames) {
  bookMetadata["/a.epub"].author = "Christopher Paolini";
  bookMetadata["/b.epub"].author = "Hitchens, Christopher";
  initial();

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  for (uint16_t ordinal = 0; ordinal < 2; ordinal++) {
    ClixRecord record{};
    std::string path;
    std::string author;
    ASSERT_TRUE(index.readRecord(ordinal, record));
    ASSERT_TRUE(index.readPath(record, path));
    ASSERT_TRUE(index.readAuthor(record, author));
    EXPECT_EQ(author, path == "/a.epub" ? "Christopher Paolini" : "Christopher Hitchens");
  }
}

TEST_F(LibraryBuilderTest, RecordWithADamagedFolderIsRepaired) {
  initial();
  auto& bytes = fake::files[INDEX]->bytes;
  ClixHeader header{};
  std::memcpy(&header, bytes.data(), sizeof(header));
  ClixRecord record{};
  std::memcpy(&record, bytes.data() + recordOffset(header, 0), sizeof(record));
  record.folderId = 999;
  std::memcpy(bytes.data() + recordOffset(header, 0), &record, sizeof(record));

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_TRUE(stats.indexReplaced);
  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  std::string path;
  ASSERT_TRUE(index.readRecord(0, record));
  EXPECT_TRUE(index.readPath(record, path));
}

TEST_F(LibraryBuilderTest, AuthorOrderKeepsOneAuthorTogether) {
  const auto rowsFor = [this](const std::string& first, const std::string& second) {
    fake::reset();
    bookMetadata.clear();
    unsigned i = 0;
    for (const char* path : {"/a.epub", "/b.epub", "/c.epub", "/d.epub"}) {
      fake::add(path);
      bookMetadata[path].title = numbered("Title ", i);
      bookMetadata[path].author = i % 2 == 0 ? first : second;
      i++;
    }
    EXPECT_TRUE(buildLibraryIndex("/", stats, true));
    LibraryIndexFile index;
    EXPECT_TRUE(index.open(INDEX));
    std::string rows;
    for (uint16_t row = 0; row < 4; row++) rows += pathAt(index, SortOrder::AuthorAsc, row).substr(1, 1);
    return rows;
  };
  // Same surname, given names that differ only past the cut key.
  const std::string surname = " \u0932\u093E\u0932";
  const std::string rows = rowsFor("\u0930\u0935\u0940\u0928\u0926\u0915" + surname,
                                   "\u0930\u0935\u0940\u0928\u0926\u0928" + surname);
  EXPECT_TRUE(rows == "acbd" || rows == "bdac") << rows;
  EXPECT_EQ(rowsFor("Ann Wollstonecraft", "Bob Wollstonecraft"), "acbd");
}

TEST_F(LibraryBuilderTest, RecordWithADamagedStatusKeepsItsArrivalNumber) {
  initial();
  auto& bytes = fake::files[INDEX]->bytes;
  ClixHeader header{};
  std::memcpy(&header, bytes.data(), sizeof(header));
  ClixRecord record{};
  std::memcpy(&record, bytes.data() + recordOffset(header, 0), sizeof(record));
  const uint16_t firstSeen = record.firstSeen;
  record.metadataStatus = 9;
  std::memcpy(bytes.data() + recordOffset(header, 0), &record, sizeof(record));
  fake::parses = 0;

  ASSERT_TRUE(buildLibraryIndex("/", stats, true));
  EXPECT_EQ(fake::parses, 1u);
  EXPECT_EQ(stats.added, 0);
  EXPECT_TRUE(stats.indexReplaced);

  LibraryIndexFile index;
  ASSERT_TRUE(index.open(INDEX));
  ASSERT_TRUE(index.readRecord(0, record));
  EXPECT_EQ(record.firstSeen, firstSeen);
  EXPECT_EQ(record.metadataStatus, CLIX_METADATA_EXTRACTED);
}
