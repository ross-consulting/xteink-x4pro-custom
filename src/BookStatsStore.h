#pragma once

#include <ArduinoJson.h>
#include <cstdint>
#include <string>
#include <vector>
#include <optional>

struct BookStat {
  std::string path;
  std::string title;
  std::string author;
  std::string series;
  std::optional<float> seriesIndex;
  uint32_t pagesRead = 0;
  uint64_t activeSeconds = 0;
  int64_t lastReadTimestamp = 0;
  bool completed = false;  // New: track if book is finished
};

#include <PersistableStore.h>

class BookStatsStore : public PersistableStore<BookStatsStore> {
 public:
  static constexpr const char* FILE_PATH = "/.crosspoint/book_stats.json";
  static constexpr size_t MAX_STATS = 500;

 private:
  std::vector<BookStat> stats;

  BookStatsStore() = default;
  ~BookStatsStore() = default;

  friend class PersistableStore<BookStatsStore>;

 public:
  static const char* getFilePath() { return FILE_PATH; }

  // Add or update a book's stats (initial record)
  void addStat(const std::string& path, const std::string& title, const std::string& author,
               const std::string& series, std::optional<float> seriesIndex, uint32_t pages,
               uint64_t seconds, int64_t timestamp);

  // Add time/pages to an existing book's stats (incremental)
  void updateStat(const std::string& path, uint32_t pages, uint64_t seconds);

  // Mark a book as completed (sets completed=true if not already)
  void markCompleted(const std::string& path);

  // Remove a book's stats (when finished/read)
  bool removeByPath(const std::string& path);

  // Get all stats sorted by last read (most recent first)
  const std::vector<BookStat>& getStats() const { return stats; }

  // Get count of tracked books
  int getCount() const { return static_cast<int>(stats.size()); }

  // Get stats for a specific book path
  const BookStat* findBook(const std::string& path) const;

  // Check if a book is marked completed
  bool isCompleted(const std::string& path) const;

  // Count completed books
  int getCompletedCount() const;

  // Serialization methods for PersistableStore
  void toJson(JsonDocument& doc) const;
  bool fromJson(const JsonDocument& doc);
};

// Helper macro to access book stats store
#define BOOK_STATS BookStatsStore::getInstance()
