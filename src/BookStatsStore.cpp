#include "BookStatsStore.h"

#include <ArduinoJson.h>
#include <Logging.h>
#include <PersistableStore.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
constexpr size_t MAX_TITLE_BYTES = 80;
constexpr size_t MAX_AUTHOR_BYTES = 80;
constexpr size_t MAX_SERIES_BYTES = 64;
}  // namespace

void BookStatsStore::addStat(const std::string& path, const std::string& title, const std::string& author,
                              const std::string& series, std::optional<float> seriesIndex, uint32_t pages,
                              uint64_t seconds, int64_t timestamp) {
  // Remove existing entry first (to update it with initial data)
  auto it = std::find_if(stats.begin(), stats.end(),
    [path](const BookStat& s) { return s.path == path; });

  if (it != stats.end()) {
    stats.erase(it);
  }

  // Add new entry
  BookStat stat;
  stat.path = path;
  stat.title = title.substr(0, utf8SafeTruncateBuffer(title.data(), std::min<int>(title.size(), MAX_TITLE_BYTES)));
  stat.author = author.substr(0, utf8SafeTruncateBuffer(author.data(), std::min<int>(author.size(), MAX_AUTHOR_BYTES)));
  stat.series = series;
  if (seriesIndex.has_value()) stat.seriesIndex = seriesIndex.value();
  stat.pagesRead = pages;
  stat.activeSeconds = seconds;
  stat.lastReadTimestamp = timestamp;
  // completed defaults to false for new entries

  stats.push_back(std::move(stat));

  // Trim to MAX_STATS
  while (stats.size() > MAX_STATS) {
    stats.erase(stats.begin());
  }

  // Save after modification
  saveToFile();
}

void BookStatsStore::updateStat(const std::string& path, uint32_t pages, uint64_t seconds) {
  auto it = std::find_if(stats.begin(), stats.end(),
    [path](const BookStat& s) { return s.path == path; });

  if (it != stats.end()) {
    (*it).pagesRead += pages;
    (*it).activeSeconds += seconds;
  }

  // Save after modification
  saveToFile();
}

void BookStatsStore::markCompleted(const std::string& path) {
  auto it = std::find_if(stats.begin(), stats.end(),
    [path](const BookStat& s) { return s.path == path; });

  if (it != stats.end()) {
    // OR completed so it counts once - set to true only if not already
    if (!(*it).completed) {
      (*it).completed = true;
    }
  }

  // Save after modification
  saveToFile();
}

bool BookStatsStore::removeByPath(const std::string& path) {
  auto it = std::find_if(stats.begin(), stats.end(),
    [path](const BookStat& s) { return s.path == path; });

  if (it != stats.end()) {
    stats.erase(it);
    // Save after modification
    saveToFile();
    return true;
  }
  return false;
}

const BookStat* BookStatsStore::findBook(const std::string& path) const {
  auto it = std::find_if(stats.begin(), stats.end(),
    [path](const BookStat& s) { return s.path == path; });

  if (it != stats.end()) {
    return &*it;
  }
  return nullptr;
}

bool BookStatsStore::isCompleted(const std::string& path) const {
  auto it = std::find_if(stats.begin(), stats.end(),
    [path](const BookStat& s) { return s.path == path; });

  if (it != stats.end()) {
    return (*it).completed;
  }
  return false;
}

int BookStatsStore::getCompletedCount() const {
  int count = 0;
  for (const auto& stat : stats) {
    if (stat.completed) {
      count++;
    }
  }
  return count;
}

void BookStatsStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc.to<JsonArray>();
  for (const auto& stat : stats) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = stat.path;
    obj["title"] = stat.title;
    obj["author"] = stat.author;
    obj["series"] = stat.series;
    if (stat.seriesIndex.has_value()) {
      obj["series_index"] = stat.seriesIndex.value();
    }
    obj["pages_read"] = stat.pagesRead;
    obj["active_seconds"] = stat.activeSeconds;
    obj["last_read_timestamp"] = stat.lastReadTimestamp;
    // Backward-compatible: serialize completed as bool, defaults to false for old records
    obj["completed"] = stat.completed;
  }
}

bool BookStatsStore::fromJson(const JsonDocument& doc) {
  if (!doc.is<JsonArrayConst>()) return false;

  stats.clear();
  JsonArrayConst arr = doc.as<JsonArrayConst>();
  for (const auto& obj : arr) {
    if (!obj.is<JsonObjectConst>()) continue;

    const char* path = obj["path"] | "";
    const char* title = obj["title"] | "";
    const char* author = obj["author"] | "";
    const char* series = obj["series"] | "";

    BookStat stat;
    stat.path = path;
    stat.title = title;
    stat.author = author;
    stat.series = series;

    auto idx = obj["series_index"];
    if (idx && idx.is<double>()) {
      stat.seriesIndex = static_cast<float>(idx.as<double>());
    }

    stat.pagesRead = obj["pages_read"] | 0u;
    stat.activeSeconds = obj["active_seconds"] | 0ull;
    stat.lastReadTimestamp = obj["last_read_timestamp"] | 0;
    // Backward-compatible: if completed field missing, defaults to false
    stat.completed = obj["completed"] | false;

    stats.push_back(std::move(stat));
  }

  return true;
}
