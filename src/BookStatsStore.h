#pragma once

#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <cstdint>
#include <string>
#include <vector>

struct BookStat {
  std::string path;
  std::string title;
  std::string author;
  uint32_t pagesRead = 0;
  uint64_t activeSeconds = 0;
  int64_t lastReadTimestamp = 0;
  bool completed = false;
};

struct StatTotals {
  uint64_t pages = 0;
  uint64_t seconds = 0;
  uint32_t completed = 0;
};

class BookStatsStore : public PersistableStore<BookStatsStore> {
 public:
  static constexpr const char* FILE_PATH = "/.crosspoint/book_stats.json";
  static constexpr size_t MAX_STATS = 500;

 private:
  std::vector<BookStat> stats;
  StatTotals retired{};

  BookStatsStore() = default;
  ~BookStatsStore() = default;

  friend class PersistableStore<BookStatsStore>;

 public:
  static const char* getFilePath() { return FILE_PATH; }

  void clear();

  // Upsert a reading session by path and save once. Ignores empty sessions.
  void recordSession(const std::string& path, const std::string& title, const std::string& author, uint32_t pages,
                     uint32_t seconds, int64_t timestamp, bool completed);

  // Rename or merge stats when a book moves to a new path.
  void updatePath(const std::string& oldPath, const std::string& newPath);

  // Overall totals across live + evicted (retired) books.
  StatTotals totals() const;

  const std::vector<BookStat>& getStats() const { return stats; }

  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);
};

#define BOOK_STATS BookStatsStore::getInstance()
