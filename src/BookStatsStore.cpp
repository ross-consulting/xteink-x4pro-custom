#include "BookStatsStore.h"

#include <Logging.h>

#include <algorithm>
#include <cstring>

namespace {
constexpr size_t MAX_TITLE_BYTES = 80;
constexpr size_t MAX_AUTHOR_BYTES = 80;

std::string truncateUtf8(const std::string& s, const size_t maxBytes) {
  if (s.size() <= maxBytes) return s;
  size_t len = maxBytes;
  while (len > 0 && (static_cast<unsigned char>(s[len]) & 0xC0) == 0x80) {
    --len;
  }
  return s.substr(0, len);
}
}  // namespace

void BookStatsStore::clear() {
  stats.clear();
  retired = {};
}

void BookStatsStore::recordSession(const std::string& path, const std::string& title, const std::string& author,
                                   const uint32_t pages, const uint32_t seconds, const int64_t timestamp,
                                   const bool completed) {
  if (path.empty() || (pages == 0 && seconds == 0 && !completed)) {
    return;
  }

  auto it = std::find_if(stats.begin(), stats.end(), [&path](const BookStat& s) { return s.path == path; });
  if (it != stats.end()) {
    it->pagesRead += pages;
    it->activeSeconds += seconds;
    it->completed = it->completed || completed;
    it->lastReadTimestamp = std::max(it->lastReadTimestamp, timestamp);
    if (!title.empty()) it->title = truncateUtf8(title, MAX_TITLE_BYTES);
    if (!author.empty()) it->author = truncateUtf8(author, MAX_AUTHOR_BYTES);
  } else {
    if (stats.size() >= MAX_STATS) {
      auto minIt = std::min_element(stats.begin(), stats.end(), [](const BookStat& a, const BookStat& b) {
        return a.lastReadTimestamp < b.lastReadTimestamp;
      });
      if (minIt != stats.end()) {
        retired.pages += minIt->pagesRead;
        retired.seconds += minIt->activeSeconds;
        if (minIt->completed) retired.completed++;
        stats.erase(minIt);
      }
    }

    BookStat stat;
    stat.path = path;
    stat.title = truncateUtf8(title, MAX_TITLE_BYTES);
    stat.author = truncateUtf8(author, MAX_AUTHOR_BYTES);
    stat.pagesRead = pages;
    stat.activeSeconds = seconds;
    stat.lastReadTimestamp = timestamp;
    stat.completed = completed;
    stats.push_back(std::move(stat));
  }

  saveToFile();
}

void BookStatsStore::updatePath(const std::string& oldPath, const std::string& newPath) {
  if (oldPath.empty() || newPath.empty() || oldPath == newPath) {
    return;
  }

  const std::string oldPrefix = oldPath.back() == '/' ? oldPath : oldPath + "/";
  const std::string newPrefix = newPath.back() == '/' ? newPath : newPath + "/";
  bool changed = false;

  // Snapshot matching indices/paths first to handle both single-file and folder moves cleanly.
  std::vector<std::pair<std::string, std::string>> renames;
  for (const auto& s : stats) {
    if (s.path == oldPath) {
      renames.emplace_back(s.path, newPath);
    } else if (s.path.size() > oldPrefix.size() && s.path.compare(0, oldPrefix.size(), oldPrefix) == 0) {
      renames.emplace_back(s.path, newPrefix + s.path.substr(oldPrefix.size()));
    }
  }

  for (const auto& [src, dst] : renames) {
    auto oldIt = std::find_if(stats.begin(), stats.end(), [&src](const BookStat& s) { return s.path == src; });
    if (oldIt == stats.end()) continue;
    auto newIt = std::find_if(stats.begin(), stats.end(), [&dst](const BookStat& s) { return s.path == dst; });
    if (newIt != stats.end() && newIt != oldIt) {
      newIt->pagesRead += oldIt->pagesRead;
      newIt->activeSeconds += oldIt->activeSeconds;
      newIt->completed = newIt->completed || oldIt->completed;
      newIt->lastReadTimestamp = std::max(newIt->lastReadTimestamp, oldIt->lastReadTimestamp);
      if (newIt->title.empty() && !oldIt->title.empty()) newIt->title = oldIt->title;
      if (newIt->author.empty() && !oldIt->author.empty()) newIt->author = oldIt->author;
      stats.erase(oldIt);
    } else {
      oldIt->path = dst;
    }
    changed = true;
  }

  if (changed) saveToFile();
}

StatTotals BookStatsStore::totals() const {
  StatTotals total = retired;
  for (const auto& s : stats) {
    total.pages += s.pagesRead;
    total.seconds += s.activeSeconds;
    if (s.completed) total.completed++;
  }
  return total;
}

void BookStatsStore::toJson(JsonDocument& doc) const {
  doc["version"] = 1;
  JsonObject ret = doc["retired"].to<JsonObject>();
  ret["pages"] = retired.pages;
  ret["seconds"] = retired.seconds;
  ret["completed"] = retired.completed;

  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& s : stats) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = s.path;
    obj["title"] = s.title;
    obj["author"] = s.author;
    obj["pages_read"] = s.pagesRead;
    obj["active_seconds"] = s.activeSeconds;
    obj["last_read_timestamp"] = s.lastReadTimestamp;
    obj["completed"] = s.completed;
  }
}

bool BookStatsStore::fromJson(JsonVariantConst doc) {
  if (doc.is<JsonObjectConst>()) {
    JsonObjectConst obj = doc.as<JsonObjectConst>();
    const int version = obj["version"] | 0;
    if (version != 1) return false;
    JsonVariantConst booksVar = obj["books"];
    if (!booksVar.is<JsonArrayConst>()) return false;

    stats.clear();
    retired = {};

    JsonObjectConst ret = obj["retired"].as<JsonObjectConst>();
    if (!ret.isNull()) {
      retired.pages = ret["pages"] | 0ull;
      retired.seconds = ret["seconds"] | 0ull;
      retired.completed = ret["completed"] | 0u;
    }

    JsonArrayConst arr = booksVar.as<JsonArrayConst>();
    stats.reserve(std::min<size_t>(arr.size(), MAX_STATS));
    for (JsonObjectConst item : arr) {
      const char* path = item["path"] | "";
      if (path[0] == '\0') continue;
      if (stats.size() >= MAX_STATS) break;

      BookStat stat;
      stat.path = path;
      stat.title = truncateUtf8(item["title"] | "", MAX_TITLE_BYTES);
      stat.author = truncateUtf8(item["author"] | "", MAX_AUTHOR_BYTES);
      stat.pagesRead = item["pages_read"] | 0u;
      stat.activeSeconds = item["active_seconds"] | 0ull;
      stat.lastReadTimestamp = item["last_read_timestamp"] | static_cast<int64_t>(0);
      stat.completed = item["completed"] | false;
      stats.push_back(std::move(stat));
    }
    return true;
  }

  if (doc.is<JsonArrayConst>()) {
    stats.clear();
    retired = {};
    JsonArrayConst arr = doc.as<JsonArrayConst>();
    stats.reserve(std::min<size_t>(arr.size(), MAX_STATS));
    for (JsonObjectConst item : arr) {
      const char* path = item["path"] | "";
      if (path[0] == '\0') continue;
      if (stats.size() >= MAX_STATS) break;

      BookStat stat;
      stat.path = path;
      stat.title = truncateUtf8(item["title"] | "", MAX_TITLE_BYTES);
      stat.author = truncateUtf8(item["author"] | "", MAX_AUTHOR_BYTES);
      stat.pagesRead = item["pages_read"] | 0u;
      stat.activeSeconds = item["active_seconds"] | 0ull;
      stat.lastReadTimestamp = item["last_read_timestamp"] | static_cast<int64_t>(0);
      stat.completed = item["completed"] | false;
      stats.push_back(std::move(stat));
    }
    requestResave();
    return true;
  }

  return false;
}
