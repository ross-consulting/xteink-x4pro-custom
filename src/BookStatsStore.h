#pragma once

#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "util/ReadingPace.h"

struct BookStat {
  std::string path;
  std::string title;
  std::string author;
  uint32_t pagesRead = 0;
  uint64_t activeSeconds = 0;
  int64_t lastReadTimestamp = 0;
  uint16_t progressBp = 0;  // 0..10000 (0 = unknown)
  bool completed = false;
  ReadingPace pace;
};

struct StatTotals {
  uint64_t pages = 0;
  uint64_t seconds = 0;
  uint32_t completed = 0;
  uint32_t sessions = 0;
  uint32_t books = 0;
};

struct DayStat {
  int32_t day = 0;       // local days since Unix epoch
  uint32_t seconds = 0;  // active reading seconds on that local day
};

struct SessionLogEntry {
  const char* path = "";
  const char* title = "";
  int64_t start = 0;
  uint32_t seconds = 0;
  uint16_t toBp = 0;
  int32_t day = 0;
  uint32_t pages = 0;
};

class BookStatsStore : public PersistableStore<BookStatsStore> {
 public:
  static constexpr const char* FILE_PATH = "/.crosspoint/book_stats.json";
  static constexpr size_t MAX_STATS = 500;
  static constexpr uint32_t MIN_SESSION_SECONDS = 10;
  static constexpr uint16_t COMPLETED_PROGRESS_BP = 10000;  // the last page

  using SessionLogForEachFn = bool (*)(void (*visit)(const SessionLogEntry&, void*), void* ctx);

 private:
  std::vector<BookStat> stats;
  StatTotals retired{};
  std::array<DayStat, 7> week{};
  uint32_t totalSessions = 0;
  bool importedSessions = false;
  // Set while the file on the card holds stats this session could not load: a save would destroy them.
  bool saveBlocked = false;

  BookStatsStore() = default;
  ~BookStatsStore() = default;

  friend class PersistableStore<BookStatsStore>;

  bool setAsideFile();
  // Retries a failed load and adds what was recorded meanwhile. False while the file stays unreadable.
  bool recover();
  // `counted`: the log is already part of these stats, so an entry whose book cannot be told is skipped.
  bool importLog(SessionLogForEachFn forEach, bool counted);
  // Keeps the row's share of the totals after the row is gone.
  void retire(const BookStat& stat);
  // Adds a row, growing in small steps: doubling would hold up to three times the rows in memory.
  static void addRow(std::vector<BookStat>& rows, BookStat row);
  static void accumulateDay(std::array<DayStat, 7>& target, int32_t day, uint32_t seconds);

 public:
  static const char* getFilePath() { return FILE_PATH; }

  enum class LoadResult : uint8_t { Missing, Loaded, Unreadable };

  void clear();

  // Loads the stats file. Unreadable blocks saving until a retry loads it or
  // rebuildFromLog() runs. A corrupt file is renamed, never deleted, and reported as Missing.
  LoadResult load();

  bool saveToFile() { return !saveBlocked && PersistableStore<BookStatsStore>::saveToFile(); }

  // Brings time and pages up to what the session log proves, never down. A file that still
  // cannot be loaded is set aside first.
  bool rebuildFromLog(SessionLogForEachFn forEach);

  // library::LastReadFn over these stats.
  static int64_t lastReadByPathHash(uint64_t pathHash);

  // Upsert a reading session by path and save once. Ignores empty sessions.
  void recordSession(const std::string& path, const std::string& title, const std::string& author, uint32_t pages,
                     uint32_t seconds, int64_t timestamp, bool completed, uint16_t progressBp = 0,
                     int32_t localDay = 0, const ReadingPace& pace = {});

  // The stats row of a book, or nullptr.
  const BookStat* find(const std::string& path) const;

  // Marks a book finished, or unfinished to read it again. False when it has no stats or saving failed.
  bool setCompleted(const std::string& path, bool completed);

  // One-time historical backfill from /.crosspoint/reading_sessions.jsonl.
  // Safe to retry on failure; becomes a no-op once persisted with importedSessions=true.
  bool importSessionLogOnce(SessionLogForEachFn forEach);

  // Rename or merge stats when a book moves to a new path.
  void updatePath(const std::string& oldPath, const std::string& newPath);

  // Overall totals across live + evicted (retired) books.
  StatTotals totals() const;

  // Reading seconds over the last 7 local days ending at todayDay (inclusive).
  // If todayDay <= 0 (clock unset), anchors at the newest recorded day in week.
  uint64_t last7DaysSeconds(int32_t todayDay) const;

  bool hasImportedSessions() const { return importedSessions; }

  const std::vector<BookStat>& getStats() const { return stats; }

  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);
};

#define BOOK_STATS BookStatsStore::getInstance()
