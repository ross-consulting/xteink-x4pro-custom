#include "BookStatsStore.h"

#include <LibraryFormat.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

namespace {
constexpr size_t MAX_TITLE_BYTES = 80;
constexpr size_t MAX_AUTHOR_BYTES = 80;
constexpr size_t ROW_GROWTH = 32;

std::string truncateUtf8(const std::string& s, const size_t maxBytes) {
  if (s.size() <= maxBytes) return s;
  size_t len = maxBytes;
  while (len > 0 && (static_cast<unsigned char>(s[len]) & 0xC0) == 0x80) {
    --len;
  }
  return s.substr(0, len);
}

void addPace(ReadingPace& total, const ReadingPace& pace) {
  if (pace.progressBp <= 0 || pace.seconds == 0) return;
  total.progressBp += pace.progressBp;
  total.seconds += pace.seconds;
}
}  // namespace

void BookStatsStore::accumulateDay(std::array<DayStat, 7>& target, const int32_t day, const uint32_t seconds) {
  if (day <= 0 || seconds == 0) return;
  const size_t slot = static_cast<size_t>(((day % 7) + 7) % 7);
  if (target[slot].day == day) {
    target[slot].seconds += seconds;
  } else if (day > target[slot].day) {
    target[slot].day = day;
    target[slot].seconds = seconds;
  }
}

void BookStatsStore::addRow(std::vector<BookStat>& rows, BookStat row) {
  if (rows.size() == rows.capacity()) rows.reserve(rows.size() + ROW_GROWTH);
  rows.push_back(std::move(row));
}

void BookStatsStore::retire(const BookStat& stat) {
  retired.pages += stat.pagesRead;
  retired.seconds += stat.activeSeconds;
  if (stat.completed) retired.completed++;
  retired.books++;
}

void BookStatsStore::clear() {
  stats.clear();
  retired = {};
  week = {};
  totalSessions = 0;
  importedSessions = false;
}

void BookStatsStore::recordSession(const std::string& path, const std::string& title, const std::string& author,
                                   const uint32_t pages, const uint32_t seconds, const int64_t timestamp,
                                   const bool completed, const uint16_t progressBp, const int32_t localDay,
                                   const ReadingPace& pace) {
  if (path.empty() || (pages == 0 && seconds == 0 && !completed)) {
    return;
  }

  if (saveBlocked) recover();

  const uint16_t clampedProgress = completed ? 10000u : std::min<uint16_t>(progressBp, 10000u);

  auto it = std::find_if(stats.begin(), stats.end(), [&path](const BookStat& s) { return s.path == path; });
  if (it != stats.end()) {
    it->pagesRead += pages;
    it->activeSeconds += seconds;
    addPace(it->pace, pace);
    it->completed = it->completed || completed;
    it->lastReadTimestamp = std::max(it->lastReadTimestamp, timestamp);
    if (it->completed) {
      it->progressBp = 10000u;
    } else if (clampedProgress > 0) {
      it->progressBp = clampedProgress;
    }
    if (!title.empty()) it->title = truncateUtf8(title, MAX_TITLE_BYTES);
    if (!author.empty()) it->author = truncateUtf8(author, MAX_AUTHOR_BYTES);
  } else {
    if (stats.size() >= MAX_STATS) {
      auto minIt = std::min_element(stats.begin(), stats.end(), [](const BookStat& a, const BookStat& b) {
        return a.lastReadTimestamp < b.lastReadTimestamp;
      });
      if (minIt != stats.end()) {
        retire(*minIt);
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
    stat.progressBp = clampedProgress;
    stat.completed = completed;
    addPace(stat.pace, pace);
    addRow(stats, std::move(stat));
  }

  if (seconds >= MIN_SESSION_SECONDS) {
    totalSessions++;
  }
  // A slot dated after a session that just ended came from a clock that ran ahead.
  if (localDay > 0 && week[localDay % 7].day > localDay) week[localDay % 7] = {};
  accumulateDay(week, localDay, seconds);

  saveToFile();
}

const BookStat* BookStatsStore::find(const std::string& path) const {
  const auto it = std::find_if(stats.begin(), stats.end(), [&path](const BookStat& s) { return s.path == path; });
  return it != stats.end() ? &*it : nullptr;
}

bool BookStatsStore::setCompleted(const std::string& path, const bool completed) {
  if (saveBlocked) recover();
  const auto it = std::find_if(stats.begin(), stats.end(), [&path](const BookStat& s) { return s.path == path; });
  if (it == stats.end()) return false;
  const bool wasCompleted = it->completed;
  const uint16_t oldProgress = it->progressBp;
  it->completed = completed;
  it->progressBp = completed ? 10000u : 0u;
  if (saveToFile()) return true;
  it->completed = wasCompleted;
  it->progressBp = oldProgress;
  return false;
}

bool BookStatsStore::importSessionLogOnce(const SessionLogForEachFn forEach) {
  return importedSessions || importLog(forEach, false);
}

bool BookStatsStore::importLog(const SessionLogForEachFn forEach, const bool counted) {
  if (!forEach) return false;

  struct ImportSlot {
    uint32_t seconds = 0;
    uint32_t pages = 0;
    int64_t latestEndTs = 0;
    uint16_t latestBp = 0;
  };
  std::unique_ptr<ImportSlot[]> slots(new (std::nothrow) ImportSlot[MAX_STATS]{});
  if (!slots) {
    LOG_ERR("STATS", "OOM: session log import table");
    return false;
  }

  // Work on a staging copy so a mid-scan failure leaves `stats` untouched.
  std::vector<BookStat> working = stats;

  struct ImportCtx {
    std::vector<BookStat>* stats;
    ImportSlot* slots;
    std::array<DayStat, 7> importedWeek{};
    uint64_t overflowSeconds = 0;
    uint64_t overflowPages = 0;
    uint32_t importedSessions = 0;
    bool sawAny = false;
    size_t knownRows = 0;  // rows that existed before this import
    bool counted = false;
    bool evicted = false;
  } ctx{&working, slots.get()};
  ctx.knownRows = stats.size();
  ctx.counted = counted;
  ctx.evicted = retired.books > 0;

  const auto visit = [](const SessionLogEntry& entry, void* user) {
    auto& c = *static_cast<ImportCtx*>(user);
    if (entry.seconds == 0) return;

    c.sawAny = true;
    if (entry.seconds >= MIN_SESSION_SECONDS) {
      c.importedSessions++;
    }
    accumulateDay(c.importedWeek, entry.day, entry.seconds);

    if (!entry.path || entry.path[0] == '\0') {
      c.overflowSeconds += entry.seconds;
      c.overflowPages += entry.pages;
      return;
    }

    const int64_t endTs = entry.start > 0 ? entry.start + static_cast<int64_t>(entry.seconds) : 0;
    const bool done = entry.toBp >= COMPLETED_PROGRESS_BP;
    const uint16_t bp = done ? 10000u : std::min<uint16_t>(entry.toBp, 10000u);

    auto& list = *c.stats;
    auto it = std::find_if(list.begin(), list.end(),
                           [&entry](const BookStat& s) { return s.path == entry.path; });

    // Reconcile moved/renamed books (e.g., finished books moved into /Read)
    // by matching a unique existing row with the same filename or title.
    // Rows made by this import are other logged paths, possibly other volumes.
    const auto knownEnd = list.begin() + static_cast<std::ptrdiff_t>(c.knownRows);
    bool ambiguous = false;
    if (it == list.end()) {
      const char* slash = std::strrchr(entry.path, '/');
      const char* base = slash ? slash + 1 : entry.path;
      const size_t baseLen = std::strlen(base);
      if (baseLen > 0) {
        auto match = list.end();
        int matches = 0;
        for (auto cand = list.begin(); cand != knownEnd; ++cand) {
          const size_t cs = cand->path.find_last_of('/');
          const char* candBase = cs == std::string::npos ? cand->path.c_str() : cand->path.c_str() + cs + 1;
          if (std::strcmp(candBase, base) == 0) {
            match = cand;
            if (++matches > 1) break;
          }
        }
        if (matches == 1) it = match;
        ambiguous = matches > 1;
      }
      if (it == list.end() && entry.title && entry.title[0] != '\0') {
        auto match = list.end();
        int matches = 0;
        for (auto cand = list.begin(); cand != knownEnd; ++cand) {
          if (cand->title == entry.title) {
            match = cand;
            if (++matches > 1) break;
          }
        }
        if (matches == 1) it = match;
        ambiguous = ambiguous || matches > 1;
      }
    }
    if (it == list.end() && c.counted && (ambiguous || c.evicted)) return;
    // Another book's title: that book was read under this path or file name and is in the retired totals.
    if (it != list.end() && c.counted && c.evicted && !it->title.empty() && entry.title && entry.title[0] != '\0' &&
        it->title != truncateUtf8(entry.title, MAX_TITLE_BYTES)) {
      return;
    }

    if (it != list.end()) {
      const size_t idx = static_cast<size_t>(it - list.begin());
      // A known book was marked finished when that happened; 98% in the log does not prove it.
      const bool settled = c.counted && idx < c.knownRows;
      auto& slot = c.slots[idx];
      slot.seconds += entry.seconds;
      slot.pages += entry.pages;
      if (bp > 0 && endTs >= slot.latestEndTs) {
        slot.latestEndTs = endTs;
        slot.latestBp = settled ? std::min<uint16_t>(entry.toBp, 10000u) : bp;
      } else if (endTs > slot.latestEndTs) {
        slot.latestEndTs = endTs;
      }
      it->completed = it->completed || (done && !settled);
      if (it->title.empty() && entry.title && entry.title[0] != '\0') {
        it->title = truncateUtf8(entry.title, MAX_TITLE_BYTES);
      }
      return;
    }

    if (list.size() >= MAX_STATS) {
      c.overflowSeconds += entry.seconds;
      c.overflowPages += entry.pages;
      return;
    }

    BookStat stat;
    stat.path = entry.path;
    if (entry.title && entry.title[0] != '\0') {
      stat.title = truncateUtf8(entry.title, MAX_TITLE_BYTES);
    }
    stat.activeSeconds = 0;  // finalized below via max(existing, logSum)
    stat.lastReadTimestamp = endTs;
    stat.progressBp = bp;
    stat.completed = done;
    const size_t idx = list.size();
    addRow(list, std::move(stat));
    c.slots[idx].seconds = entry.seconds;
    c.slots[idx].pages = entry.pages;
    c.slots[idx].latestEndTs = endTs;
    c.slots[idx].latestBp = bp;
  };

  if (!forEach(visit, &ctx)) {
    return false;
  }

  for (size_t i = 0; i < working.size(); ++i) {
    const auto& slot = slots[i];
    if (slot.seconds > working[i].activeSeconds) {
      working[i].activeSeconds = slot.seconds;
    }
    working[i].pagesRead = std::max(working[i].pagesRead, slot.pages);
    if (working[i].completed) {
      working[i].progressBp = 10000u;
    } else if (slot.latestBp > 0 && (working[i].progressBp == 0 || slot.latestEndTs >= working[i].lastReadTimestamp)) {
      working[i].progressBp = slot.latestBp;
    }
    if (slot.latestEndTs > working[i].lastReadTimestamp) {
      working[i].lastReadTimestamp = slot.latestEndTs;
    }
  }

  slots.reset();  // saving needs the memory

  const StatTotals prevRetired = retired;
  const bool prevImported = importedSessions;
  const uint32_t prevSessions = totalSessions;
  const auto prevWeek = week;
  std::vector<BookStat> prevStats = std::move(stats);

  stats = std::move(working);
  retired.seconds = std::max(retired.seconds, ctx.overflowSeconds);
  retired.pages = std::max(retired.pages, ctx.overflowPages);
  totalSessions = std::max(totalSessions, ctx.importedSessions);
  for (size_t i = 0; i < week.size(); ++i) {
    if (ctx.importedWeek[i].day > week[i].day) {
      week[i] = ctx.importedWeek[i];
    } else if (ctx.importedWeek[i].day == week[i].day && ctx.importedWeek[i].day > 0) {
      week[i].seconds = std::max(week[i].seconds, ctx.importedWeek[i].seconds);
    }
  }

  importedSessions = true;
  if (ctx.sawAny || !stats.empty()) {
    if (!saveToFile()) {
      stats = std::move(prevStats);
      retired = prevRetired;
      totalSessions = prevSessions;
      week = prevWeek;
      importedSessions = prevImported;
      return false;
    }
  }
  return true;
}

int64_t BookStatsStore::lastReadByPathHash(const uint64_t pathHash) {
  for (const auto& s : getInstance().stats) {
    // A book read while no clock was set still counts as read.
    if (library::clixPathHash(s.path.data(), s.path.size()) == pathHash) {
      return std::max<int64_t>(1, s.lastReadTimestamp);
    }
  }
  return 0;
}

void BookStatsStore::updatePath(const std::string& oldPath, const std::string& newPath) {
  if (oldPath.empty() || newPath.empty() || oldPath == newPath) {
    return;
  }
  if (saveBlocked) recover();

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
    if (newIt != stats.end() && newIt != oldIt && !newIt->title.empty() && !oldIt->title.empty() &&
        newIt->title != oldIt->title) {
      // The row belongs to another book that is no longer at this path.
      retire(*newIt);
      *newIt = std::move(*oldIt);
      newIt->path = dst;
      stats.erase(oldIt);
    } else if (newIt != stats.end() && newIt != oldIt) {
      newIt->pagesRead += oldIt->pagesRead;
      newIt->activeSeconds += oldIt->activeSeconds;
      addPace(newIt->pace, oldIt->pace);
      newIt->completed = newIt->completed || oldIt->completed;
      newIt->lastReadTimestamp = std::max(newIt->lastReadTimestamp, oldIt->lastReadTimestamp);
      newIt->progressBp = newIt->completed ? 10000u : std::max(newIt->progressBp, oldIt->progressBp);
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
  total.sessions = totalSessions;
  total.books = retired.books + static_cast<uint32_t>(stats.size());
  for (const auto& s : stats) {
    total.pages += s.pagesRead;
    total.seconds += s.activeSeconds;
    if (s.completed) total.completed++;
  }
  return total;
}

uint64_t BookStatsStore::last7DaysSeconds(const int32_t todayDay) const {
  int32_t anchor = todayDay;
  if (anchor <= 0) {
    for (const auto& d : week) {
      if (d.day > anchor) anchor = d.day;
    }
  }
  if (anchor <= 0) return 0;

  uint64_t sum = 0;
  for (const auto& d : week) {
    if (d.day > anchor - 7 && d.day <= anchor) {
      sum += d.seconds;
    }
  }
  return sum;
}

void BookStatsStore::toJson(JsonDocument& doc) const {
  doc["version"] = 1;
  doc["total_sessions"] = totalSessions;
  doc["imported_sessions"] = importedSessions;

  JsonObject ret = doc["retired"].to<JsonObject>();
  ret["pages"] = retired.pages;
  ret["seconds"] = retired.seconds;
  ret["completed"] = retired.completed;
  ret["books"] = retired.books;

  JsonArray weekArr = doc["week"].to<JsonArray>();
  for (const auto& d : week) {
    if (d.day <= 0 || d.seconds == 0) continue;
    JsonObject obj = weekArr.add<JsonObject>();
    obj["day"] = d.day;
    obj["seconds"] = d.seconds;
  }

  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& s : stats) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = s.path;
    obj["title"] = s.title;
    obj["author"] = s.author;
    obj["pages_read"] = s.pagesRead;
    obj["active_seconds"] = s.activeSeconds;
    obj["last_read_timestamp"] = s.lastReadTimestamp;
    if (s.progressBp > 0) obj["progress_bp"] = s.progressBp;
    obj["completed"] = s.completed;
    if (s.pace.seconds > 0) {
      obj["pace_bp"] = s.pace.progressBp;
      obj["pace_seconds"] = s.pace.seconds;
    }
  }
}

bool BookStatsStore::fromJson(JsonVariantConst doc) {
  if (doc.is<JsonObjectConst>()) {
    JsonObjectConst obj = doc.as<JsonObjectConst>();
    const int version = obj["version"] | 0;
    if (version != 1) return false;
    JsonVariantConst booksVar = obj["books"];
    if (!booksVar.is<JsonArrayConst>()) return false;

    clear();
    totalSessions = obj["total_sessions"] | 0u;
    importedSessions = obj["imported_sessions"] | false;

    JsonObjectConst ret = obj["retired"].as<JsonObjectConst>();
    if (!ret.isNull()) {
      retired.pages = ret["pages"] | 0ull;
      retired.seconds = ret["seconds"] | 0ull;
      retired.completed = ret["completed"] | 0u;
      retired.books = ret["books"] | 0u;
    }

    JsonArrayConst weekArr = obj["week"].as<JsonArrayConst>();
    if (!weekArr.isNull()) {
      for (JsonObjectConst d : weekArr) {
        accumulateDay(week, d["day"] | static_cast<int32_t>(0), d["seconds"] | 0u);
      }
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
      const uint16_t bp = item["progress_bp"] | static_cast<uint16_t>(0);
      stat.progressBp = stat.completed ? 10000u : std::min<uint16_t>(bp, 10000u);
      addPace(stat.pace, {item["pace_bp"] | static_cast<int32_t>(0), item["pace_seconds"] | 0u});
      stats.push_back(std::move(stat));
    }
    return true;
  }

  if (doc.is<JsonArrayConst>()) {
    clear();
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
      stat.progressBp = stat.completed ? 10000u : 0u;
      stats.push_back(std::move(stat));
    }
    requestResave();
    return true;
  }

  return false;
}
