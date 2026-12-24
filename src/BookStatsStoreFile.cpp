#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "BookStatsStore.h"

BookStatsStore::LoadResult BookStatsStore::load() {
  bool resave = false;
  {
    std::lock_guard<std::mutex> lock(storeMutex);
    saveBlocked = false;
    resaveRequested = false;
    JsonDocument doc(documentAllocator());
    const DocRead read = streamDocFromFile(FILE_PATH, doc);
    if (read == DocRead::Missing) return LoadResult::Missing;
    if (read == DocRead::Unreadable) {
      saveBlocked = true;
      return LoadResult::Unreadable;
    }
    if (read == DocRead::Corrupt || !fromJson(doc.as<JsonVariantConst>())) {
      // Valid JSON of a newer version belongs to newer firmware; leave it in place for that.
      const bool newer = read == DocRead::Loaded && (doc["version"] | 0) > 1;
      if (newer || !setAsideFile()) {
        saveBlocked = true;
        return LoadResult::Unreadable;
      }
      return LoadResult::Missing;
    }
    resave = resaveRequested;
    resaveRequested = false;
  }
  if (resave && !saveToFile()) LOG_ERR("STATS", "Failed to save upgraded stats");
  return LoadResult::Loaded;
}

bool BookStatsStore::recover() {
  if (!saveBlocked) return true;
  const std::vector<BookStat> recorded = std::move(stats);
  const auto recordedWeek = week;
  const uint32_t recordedSessions = totalSessions;
  const StatTotals recordedRetired = retired;
  clear();
  const bool readable = load() != LoadResult::Unreadable;

  for (const auto& s : recorded) {
    const auto it = std::find_if(stats.begin(), stats.end(), [&s](const BookStat& row) { return row.path == s.path; });
    if (it == stats.end()) {
      if (stats.size() < MAX_STATS) {
        stats.push_back(s);
      } else {
        retired.pages += s.pagesRead;
        retired.seconds += s.activeSeconds;
        retired.completed += s.completed ? 1 : 0;
        retired.books++;
      }
      continue;
    }
    it->pagesRead += s.pagesRead;
    it->activeSeconds += s.activeSeconds;
    it->pace.progressBp += s.pace.progressBp;
    it->pace.seconds += s.pace.seconds;
    it->completed = it->completed || s.completed;
    if (s.progressBp > 0) it->progressBp = s.progressBp;
    if (it->completed) it->progressBp = 10000u;
    it->lastReadTimestamp = std::max(it->lastReadTimestamp, s.lastReadTimestamp);
  }
  for (const auto& d : recordedWeek) accumulateDay(week, d.day, d.seconds);
  totalSessions += recordedSessions;
  retired.pages += recordedRetired.pages;
  retired.seconds += recordedRetired.seconds;
  retired.completed += recordedRetired.completed;
  retired.books += recordedRetired.books;
  return readable;
}

bool BookStatsStore::rebuildFromLog(const SessionLogForEachFn forEach) {
  if (!recover()) {
    if (!setAsideFile()) return false;
    saveBlocked = false;
  }
  return importLog(forEach, importedSessions);
}

bool BookStatsStore::setAsideFile() {
  constexpr int MAX_KEPT = 9;
  const std::string backup = std::string(FILE_PATH) + ".bak";
  for (const std::string& source : {std::string(FILE_PATH), backup}) {
    if (!Storage.exists(source.c_str())) continue;
    std::string target;
    for (int i = 1; i <= MAX_KEPT; ++i) {
      target = "/.crosspoint/book_stats.unreadable" + std::to_string(i) + ".json";
      if (!Storage.exists(target.c_str())) break;
      target.clear();
    }
    if (target.empty() || !Storage.rename(source.c_str(), target.c_str())) {
      LOG_ERR("STATS", "Cannot set aside %s", source.c_str());
      return false;
    }
    LOG_ERR("STATS", "Kept unreadable stats as %s", target.c_str());
  }
  return true;
}
