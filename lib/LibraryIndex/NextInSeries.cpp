#include "NextInSeries.h"

#include <cmath>
#include <optional>

#include "LibraryText.h"
#include "SeriesCatalog.h"

namespace library {
namespace {
struct BufferedScan {
  LibraryIndexFile& index;
  explicit BufferedScan(LibraryIndexFile& index) : index(index) { index.setBuffered(true); }
  ~BufferedScan() { index.setBuffered(false); }
  BufferedScan(const BufferedScan&) = delete;
  BufferedScan& operator=(const BufferedScan&) = delete;
};
}  // namespace

bool findNextInSeries(LibraryIndexFile& index, const std::string& bookPath, bool (*const exists)(const char* path),
                      NextInSeries& out) {
  const uint16_t total = index.bookCount();
  const uint64_t wanted = clixPathHash(bookPath.data(), bookPath.size());

  const BufferedScan scan(index);
  ClixRecord record{};
  std::string series;
  std::optional<float> rank;
  uint16_t current = 0;
  for (; current < total; ++current) {
    uint64_t hash = 0;
    if (index.readRecord(current, record) && index.readPathHash(record, hash) && hash == wanted) break;
  }
  if (current == total || !index.readSeries(record, series, rank)) return false;
  if (!rank || !std::isfinite(*rank)) return false;
  const std::string key = SeriesCatalog::keyFor(series);
  if (key.empty()) return false;
  const float currentRank = *rank;

  bool found = false;
  std::string path;
  for (uint16_t i = 0; i < total; ++i) {
    if (i == current || !index.readRecord(i, record) || !index.readSeries(record, series, rank)) continue;
    if (!rank || !std::isfinite(*rank) || *rank <= currentRank || (found && *rank >= out.rank)) continue;
    if (SeriesCatalog::keyFor(series) != key) continue;
    if (!index.readPath(record, path) || !exists(path.c_str())) continue;
    found = true;
    out.rank = *rank;
    out.path = path;
  }
  return found;
}

}  // namespace library
