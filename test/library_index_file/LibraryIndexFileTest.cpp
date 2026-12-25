#include <gtest/gtest.h>

#include <cstring>
#include <utility>
#include <vector>

#include "LibraryIndexFile.h"
#include "Memory.h"
#include "NextInSeries.h"

namespace {

std::vector<uint8_t> makeBlob(const uint64_t pathHash, const std::initializer_list<uint8_t> fields) {
  std::vector<uint8_t> blob(sizeof(pathHash) + fields.size());
  std::memcpy(blob.data(), &pathHash, sizeof(pathHash));
  std::copy(fields.begin(), fields.end(), blob.begin() + sizeof(pathHash));
  return blob;
}

std::string numbered(const char* prefix, const unsigned value) {
  std::string digits = std::to_string(value);
  digits.insert(0, 4 - digits.size(), '0');
  return prefix + digits;
}

// Book i is /fNNNN/bNNNN, number i + 1 of one series.
std::vector<uint8_t> makeSeriesLibrary(const uint16_t count, const std::string& series) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = count;
  header.folderCount = count;
  std::string folders;
  std::string blob;
  std::vector<library::ClixRecord> records;
  for (uint16_t i = 0; i < count; i++) {
    const std::string folder = numbered("/f", i);
    const std::string name = numbered("b", i);
    const std::string path = folder + "/" + name;
    const uint64_t hash = library::clixPathHash(path.data(), path.size());
    const float rank = static_cast<float>(i + 1);
    library::ClixRecord record{};
    record.nameOff = static_cast<uint32_t>(blob.size());
    record.nameLen = static_cast<uint8_t>(name.size());
    record.folderId = i;
    records.push_back(record);
    folders += static_cast<char>(folder.size());
    folders += folder;
    blob.append(reinterpret_cast<const char*>(&hash), sizeof(hash));
    blob += name;
    blob.append(3, '\0');
    blob += static_cast<char>(series.size());
    blob += series;
    blob += static_cast<char>(sizeof(rank));
    blob.append(reinterpret_cast<const char*>(&rank), sizeof(rank));
  }
  library::layoutSections(header, static_cast<uint32_t>(folders.size()), static_cast<uint32_t>(blob.size()));
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.folderStart, folders.data(), folders.size());
  std::memcpy(bytes.data() + header.recordStart, records.data(), records.size() * sizeof(library::ClixRecord));
  std::memcpy(bytes.data() + header.nameStart, blob.data(), blob.size());
  return bytes;
}

}  // namespace

TEST(LibraryIndexFile, MissingIndexDoesNotCloseAnUninitializedHandle) {
  Storage.clearFile();
  HalFile::resetInvalidCloseCount();

  {
    library::LibraryIndexFile index;
    EXPECT_FALSE(index.open("/missing.clx"));
  }

  EXPECT_EQ(HalFile::invalidCloseCount(), 0);
}

TEST(LibraryIndexFile, ReadsEveryStoredOrderInBothDirections) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 3;
  library::layoutSections(header, 0, 0);

  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  const uint16_t authorOrder[] = {2, 0, 1};
  const uint16_t arrivalOrder[] = {1, 2, 0};
  std::memcpy(bytes.data() + library::authorOrderOffset(header, 0), authorOrder, sizeof(authorOrder));
  std::memcpy(bytes.data() + library::arrivalOrderOffset(header, 0), arrivalOrder, sizeof(arrivalOrder));
  Storage.setFile("/library.clx", std::move(bytes));

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));

  const auto expectOrder = [&](const library::SortOrder order, const uint16_t a, const uint16_t b, const uint16_t c) {
    EXPECT_EQ(index.ordinalForRow(order, 0), a);
    EXPECT_EQ(index.ordinalForRow(order, 1), b);
    EXPECT_EQ(index.ordinalForRow(order, 2), c);
    EXPECT_EQ(index.ordinalForRow(order, 3), 0xFFFF);
  };
  expectOrder(library::SortOrder::RecentAsc, 1, 2, 0);
  expectOrder(library::SortOrder::RecentDesc, 0, 2, 1);
  expectOrder(library::SortOrder::TitleAsc, 0, 1, 2);
  expectOrder(library::SortOrder::TitleDesc, 2, 1, 0);
  expectOrder(library::SortOrder::AuthorAsc, 2, 0, 1);
  expectOrder(library::SortOrder::AuthorDesc, 1, 0, 2);
}

TEST(LibraryIndexFile, ResolvesRecentRowsByIdentity) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 3;
  // One 8-byte path hash blob per record.
  library::layoutSections(header, 0, 3 * sizeof(uint64_t));
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));

  // Ordinals 0 and 2 share a size, so only the hash can tell them apart.
  constexpr uint64_t HASHES[] = {11, 22, 33};
  constexpr uint32_t SIZES[] = {100, 200, 100};
  for (uint16_t ordinal = 0; ordinal < 3; ordinal++) {
    library::ClixRecord record{};
    record.fileSize = SIZES[ordinal];
    record.nameOff = ordinal * sizeof(uint64_t);
    std::memcpy(bytes.data() + library::recordOffset(header, ordinal), &record, sizeof(record));
    std::memcpy(bytes.data() + header.nameStart + record.nameOff, &HASHES[ordinal], sizeof(uint64_t));
  }
  const uint16_t arrivalOrder[] = {1, 2, 0};
  std::memcpy(bytes.data() + library::arrivalOrderOffset(header, 0), arrivalOrder, sizeof(arrivalOrder));
  Storage.setFile("/library.clx", std::move(bytes));

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  const library::BookIdentity books[] = {
      {HASHES[0], SIZES[0]},  // ordinal 0 -> ascending row 2
      {HASHES[2], SIZES[2]},  // same size as ordinal 0, hash picks ordinal 2 -> row 1
      {99, SIZES[0]},         // size matches, hash does not: absent
      {HASHES[1], 999},       // hash matches, size does not: absent
      {HASHES[1], 0},         // size unknown: the hash alone matches -> row 0
  };
  uint16_t rows[5] = {};
  ASSERT_TRUE(index.recentRowsFor(books, 5, rows));
  EXPECT_EQ(rows[0], 2);
  EXPECT_EQ(rows[1], 1);
  EXPECT_EQ(rows[2], 0xFFFF);
  EXPECT_EQ(rows[3], 0xFFFF);
  EXPECT_EQ(rows[4], 0);
}

TEST(LibraryIndexFile, RejectsInvalidPermutationOrdinal) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 1;
  library::layoutSections(header, 0, 0);
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  const uint16_t invalid = 1;
  std::memcpy(bytes.data() + library::authorOrderOffset(header, 0), &invalid, sizeof(invalid));
  Storage.setFile("/library.clx", std::move(bytes));

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  EXPECT_EQ(index.ordinalForRow(library::SortOrder::AuthorAsc, 0), 0xFFFF);
}

TEST(LibraryIndexFile, ReadsPathHashAndEveryPublicBlobField) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 1;
  const uint8_t folder[] = {6, '/', 'b', 'o', 'o', 'k', 's'};
  constexpr uint64_t PATH_HASH = 0x0123456789ABCDEFULL;
  const auto blob = makeBlob(PATH_HASH, {'x', 1, 'a', 1, 't', 8, 'O', 'r', 'i', 'g', 'i', 'n', 'a', 'l'});
  header.folderCount = 1;
  library::layoutSections(header, sizeof(folder), blob.size());
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.folderStart, folder, sizeof(folder));
  std::memcpy(bytes.data() + header.nameStart, blob.data(), blob.size());
  library::ClixRecord record{};
  record.nameLen = 1;
  Storage.setFile("/library.clx", bytes);

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  uint64_t pathHash = 0;
  ASSERT_TRUE(index.readPathHash(record, pathHash));
  EXPECT_EQ(pathHash, PATH_HASH);
  std::string name;
  ASSERT_TRUE(index.readName(record, name));
  EXPECT_EQ(name, "x");
  std::string author;
  ASSERT_TRUE(index.readAuthor(record, author));
  EXPECT_EQ(author, "a");
  std::string title;
  ASSERT_TRUE(index.readTitle(record, title));
  EXPECT_EQ(title, "t");
  ASSERT_TRUE(index.readSourceAuthor(record, author));
  EXPECT_EQ(author, "Original");
  std::string path;
  ASSERT_TRUE(index.readPath(record, path));
  EXPECT_EQ(path, "/books/x");
  index.close();

  bytes[header.nameStart + sizeof(PATH_HASH) + 5] = 255;
  Storage.setFile("/library.clx", std::move(bytes));
  ASSERT_TRUE(index.open("/library.clx"));
  EXPECT_FALSE(index.readSourceAuthor(record, author));
}

TEST(LibraryIndexFile, RejectsTruncatedAndOverflowingPathHashes) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 1;
  library::layoutSections(header, 0, sizeof(uint64_t) - 1);
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  Storage.setFile("/library.clx", std::move(bytes));

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  library::ClixRecord record{};
  uint64_t hash = 1;
  EXPECT_FALSE(index.readPathHash(record, hash));
  EXPECT_EQ(hash, 0u);
  EXPECT_TRUE(index.ioFailed());

  record.nameOff = UINT32_MAX;
  EXPECT_FALSE(index.readPathHash(record, hash));
}

TEST(LibraryIndexFile, RejectsFolderRecordBeyondFolderBlob) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 1;
  const uint8_t folder[] = {5, '/'};
  const auto blob = makeBlob(1, {'x', 0, 0, 0});
  library::layoutSections(header, sizeof(folder), blob.size());
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.folderStart, folder, sizeof(folder));
  std::memcpy(bytes.data() + header.nameStart, blob.data(), blob.size());
  library::ClixRecord record{};
  record.nameLen = 1;
  Storage.setFile("/library.clx", std::move(bytes));

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  std::string path;
  EXPECT_FALSE(index.readPath(record, path));
}

TEST(LibraryIndexFile, ReadsSeriesAndRankAndRejectsTruncatedSeriesBlob) {
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = 1;
  header.folderCount = 1;
  const uint8_t folder[] = {1, '/'};
  const float rankVal = 2.5f;
  uint8_t rankBytes[4];
  std::memcpy(rankBytes, &rankVal, sizeof(rankVal));
  const auto blob =
      makeBlob(77, {'x', 1, 'a', 1, 't', 1, 'a', 4, 'D', 'u', 'n', 'e', 4, rankBytes[0], rankBytes[1], rankBytes[2],
                    rankBytes[3]});
  library::layoutSections(header, sizeof(folder), blob.size());
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.folderStart, folder, sizeof(folder));
  std::memcpy(bytes.data() + header.nameStart, blob.data(), blob.size());
  library::ClixRecord record{};
  record.nameLen = 1;
  Storage.setFile("/library.clx", bytes);

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  std::string series;
  std::optional<float> rank;
  ASSERT_TRUE(index.readSeries(record, series, rank));
  EXPECT_EQ(series, "Dune");
  ASSERT_TRUE(rank.has_value());
  EXPECT_FLOAT_EQ(*rank, 2.5f);
  index.close();

  // Corrupt rank length to 2 (neither 0 nor 4) -> must reject.
  bytes[header.nameStart + sizeof(uint64_t) + 12] = 2;
  Storage.setFile("/library.clx", bytes);
  ASSERT_TRUE(index.open("/library.clx"));
  EXPECT_FALSE(index.readSeries(record, series, rank));
  index.close();

  // Truncated blob missing series/rank fields -> must reject.
  const auto shortBlob = makeBlob(77, {'x', 1, 'a', 1, 't', 1, 'a'});
  library::layoutSections(header, sizeof(folder), shortBlob.size());
  std::vector<uint8_t> shortBytes(header.selfSize, 0);
  std::memcpy(shortBytes.data(), &header, sizeof(header));
  std::memcpy(shortBytes.data() + header.folderStart, folder, sizeof(folder));
  std::memcpy(shortBytes.data() + header.nameStart, shortBlob.data(), shortBlob.size());
  Storage.setFile("/library.clx", std::move(shortBytes));
  ASSERT_TRUE(index.open("/library.clx"));
  EXPECT_FALSE(index.readSeries(record, series, rank));
}

TEST(LibraryIndexFile, FindsTheNextNumberedBookOfTheSeries) {
  struct Book {
    char name;
    std::string series;
    float rank;  // below 0 = none
  };
  const std::vector<Book> books = {{'a', "Dune", 1},  {'b', "Dune", 3},  {'c', " DUNE ", 2.5f},
                                   {'d', "Other", 2}, {'e', "Dune", -1}, {'f', "", -1}};
  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = static_cast<uint16_t>(books.size());
  header.folderCount = 1;
  const uint8_t folder[] = {2, '/', 'x'};
  std::vector<uint8_t> blob;
  std::vector<library::ClixRecord> records;
  const auto pathOf = [](const Book& book) { return std::string("/x/") + book.name; };
  for (const auto& book : books) {
    library::ClixRecord record{};
    record.nameOff = static_cast<uint32_t>(blob.size());
    record.nameLen = 1;
    records.push_back(record);
    const std::string path = pathOf(book);
    const uint64_t hash = library::clixPathHash(path.data(), path.size());
    const auto* hashBytes = reinterpret_cast<const uint8_t*>(&hash);
    blob.insert(blob.end(), hashBytes, hashBytes + sizeof(hash));
    blob.push_back(static_cast<uint8_t>(book.name));
    blob.insert(blob.end(), {0, 0, 0, static_cast<uint8_t>(book.series.size())});
    blob.insert(blob.end(), book.series.begin(), book.series.end());
    if (book.rank < 0) {
      blob.push_back(0);
    } else {
      const auto* rankBytes = reinterpret_cast<const uint8_t*>(&book.rank);
      blob.push_back(sizeof(float));
      blob.insert(blob.end(), rankBytes, rankBytes + sizeof(float));
    }
  }
  library::layoutSections(header, sizeof(folder), static_cast<uint32_t>(blob.size()));
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.folderStart, folder, sizeof(folder));
  std::memcpy(bytes.data() + header.recordStart, records.data(), records.size() * sizeof(library::ClixRecord));
  std::memcpy(bytes.data() + header.nameStart, blob.data(), blob.size());
  Storage.setFile("/library.clx", std::move(bytes));

  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  const auto anyFile = [](const char*) { return true; };
  library::NextInSeries next;
  ASSERT_TRUE(library::findNextInSeries(index, pathOf(books[0]), anyFile, next));
  EXPECT_EQ(next.path, "/x/c");
  EXPECT_FLOAT_EQ(next.rank, 2.5f);
  const auto withoutC = [](const char* path) { return std::string(path) != "/x/c"; };
  ASSERT_TRUE(library::findNextInSeries(index, pathOf(books[0]), withoutC, next));
  EXPECT_EQ(next.path, "/x/b");
  ASSERT_TRUE(library::findNextInSeries(index, pathOf(books[2]), anyFile, next));
  EXPECT_EQ(next.path, "/x/b");
  for (const size_t last : {1u, 3u, 4u, 5u}) {
    EXPECT_FALSE(library::findNextInSeries(index, pathOf(books[last]), anyFile, next)) << last;
  }
  EXPECT_FALSE(library::findNextInSeries(index, "/x/missing", anyFile, next));
}

TEST(LibraryIndexFile, BufferedScanReadsTheSameBooksWithFewReads) {
  constexpr uint16_t COUNT = 1000;
  Storage.setFile("/library.clx", makeSeriesLibrary(COUNT, "Dune"));
  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  const auto scan = [&index] {
    HalFile::reads = 0;
    for (uint16_t i = 0; i < COUNT; i++) {
      library::ClixRecord record{};
      std::string name;
      std::string series;
      std::optional<float> rank;
      ASSERT_TRUE(index.readRecord(i, record));
      ASSERT_TRUE(index.readName(record, name));
      ASSERT_TRUE(index.readSeries(record, series, rank));
      ASSERT_EQ(name, numbered("b", i));
      ASSERT_EQ(series, "Dune");
      ASSERT_EQ(rank, static_cast<float>(i + 1));
    }
  };
  index.setBuffered(true);
  scan();
  EXPECT_LT(HalFile::reads, 60u);

  index.setBuffered(false);
  scan();
  const unsigned direct = HalFile::reads;
  EXPECT_GT(direct, COUNT * 5u);

  failArrayAllocations = true;
  index.setBuffered(true);
  scan();
  failArrayAllocations = false;
  EXPECT_EQ(HalFile::reads, direct);
  EXPECT_FALSE(index.ioFailed());
}

TEST(LibraryIndexFile, BuffersDoNotSurviveReopening) {
  library::LibraryIndexFile index;
  library::ClixRecord record{};
  std::string series;
  std::optional<float> rank;
  for (const char* expected : {"Dune", "Emma"}) {
    Storage.setFile("/library.clx", makeSeriesLibrary(3, expected));
    ASSERT_TRUE(index.open("/library.clx"));
    index.setBuffered(true);
    ASSERT_TRUE(index.readRecord(0, record));
    ASSERT_TRUE(index.readSeries(record, series, rank));
    EXPECT_EQ(series, expected);
    index.close();
  }
}

TEST(LibraryIndexFile, PrefetchedNamesNeedNoFurtherReads) {
  Storage.setFile("/library.clx", makeSeriesLibrary(3, "Dune"));
  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  for (const uint16_t ordinal : {2, 0}) {
    library::ClixRecord record{};
    ASSERT_TRUE(index.readRecord(ordinal, record));
    HalFile::reads = 0;
    index.prefetchNames(record);
    std::string text;
    std::optional<float> rank;
    ASSERT_TRUE(index.readSourceAuthor(record, text));
    ASSERT_TRUE(index.readSeries(record, text, rank));
    EXPECT_EQ(text, "Dune");
    EXPECT_EQ(rank, static_cast<float>(ordinal + 1));
    EXPECT_EQ(HalFile::reads, 1u);
  }
}

TEST(LibraryIndexFile, NextInSeriesAndFolderWalkStayCheapInALargeLibrary) {
  constexpr uint16_t COUNT = 1000;
  Storage.setFile("/library.clx", makeSeriesLibrary(COUNT, "Dune"));
  library::LibraryIndexFile index;
  ASSERT_TRUE(index.open("/library.clx"));
  library::NextInSeries next;
  HalFile::reads = 0;
  ASSERT_TRUE(library::findNextInSeries(index, "/f0997/b0997", [](const char*) { return true; }, next));
  EXPECT_EQ(next.path, "/f0998/b0998");
  EXPECT_LT(HalFile::reads, 150u);

  library::ClixRecord record{};
  std::string path;
  ASSERT_TRUE(index.readRecord(COUNT - 1, record));
  HalFile::reads = 0;
  ASSERT_TRUE(index.readPath(record, path));
  EXPECT_EQ(path, "/f0999/b0999");
  EXPECT_LT(HalFile::reads, 25u);
}
