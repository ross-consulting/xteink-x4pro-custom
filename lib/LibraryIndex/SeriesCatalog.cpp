#include "SeriesCatalog.h"

#include <algorithm>
#include <cmath>

#include "LibraryText.h"

namespace library {
namespace {
std::string_view trimAscii(std::string_view sv) {
  while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= ' ') sv.remove_prefix(1);
  while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= ' ') sv.remove_suffix(1);
  return sv;
}
}  // namespace

std::string SeriesCatalog::keyFor(const std::string_view series) {
  const std::string_view trimmed = trimAscii(series);
  std::string key = fold(trimmed);
  // A name in a script fold() does not know still names a series.
  return key.empty() ? std::string(trimmed) : key;
}

void SeriesCatalog::clear() {
  groups.clear();
  groupIndex.clear();
}

void SeriesCatalog::add(const std::string_view series, const std::optional<float> rank, const uint16_t ordinal) {
  const std::string_view trimmed = trimAscii(series);
  if (trimmed.empty()) return;

  const std::string key = keyFor(trimmed);

  size_t idx = 0;
  auto it = groupIndex.find(key);
  if (it == groupIndex.end()) {
    idx = groups.size();
    Group g;
    g.key = key;
    g.name.assign(trimmed.data(), trimmed.size());
    groups.push_back(std::move(g));
    groupIndex.emplace(groups.back().key, idx);
  } else {
    idx = it->second;
  }

  Entry entry;
  entry.ordinal = ordinal;
  if (rank.has_value() && std::isfinite(*rank)) {
    entry.hasRank = true;
    entry.rank = *rank;
  }
  groups[idx].books.push_back(entry);
}

void SeriesCatalog::finish() {
  groupIndex.clear();
  std::sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) {
    if (a.key != b.key) return a.key < b.key;
    return a.name < b.name;
  });

  for (auto& g : groups) {
    std::sort(g.books.begin(), g.books.end(), [](const Entry& a, const Entry& b) {
      if (a.hasRank != b.hasRank) return a.hasRank;
      if (a.hasRank && a.rank != b.rank) return a.rank < b.rank;
      return a.ordinal < b.ordinal;
    });
  }
}

const std::string& SeriesCatalog::groupName(const int g) const {
  static const std::string kEmpty;
  if (g < 0 || static_cast<size_t>(g) >= groups.size()) return kEmpty;
  return groups[static_cast<size_t>(g)].name;
}

int SeriesCatalog::bookCount(const int g) const {
  if (g < 0 || static_cast<size_t>(g) >= groups.size()) return 0;
  return static_cast<int>(groups[static_cast<size_t>(g)].books.size());
}

uint16_t SeriesCatalog::ordinalAt(const int g, const int i) const {
  if (g < 0 || static_cast<size_t>(g) >= groups.size()) return 0xFFFF;
  const auto& books = groups[static_cast<size_t>(g)].books;
  if (i < 0 || static_cast<size_t>(i) >= books.size()) return 0xFFFF;
  return books[static_cast<size_t>(i)].ordinal;
}

std::optional<float> SeriesCatalog::rankAt(const int g, const int i) const {
  if (g < 0 || static_cast<size_t>(g) >= groups.size()) return std::nullopt;
  const auto& books = groups[static_cast<size_t>(g)].books;
  if (i < 0 || static_cast<size_t>(i) >= books.size()) return std::nullopt;
  const auto& e = books[static_cast<size_t>(i)];
  return e.hasRank ? std::optional<float>(e.rank) : std::nullopt;
}

}  // namespace library
