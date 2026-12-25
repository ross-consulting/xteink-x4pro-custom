#pragma once

#include <cstdint>

// Visible Library tabs, one bit per tab in the fixed order Recent, Title,
// Author, Series. At least one tab is always visible.
// Ported from CrossPoint PR #4772 (kydorn/crosspoint-reader).
namespace library_tabs {

inline constexpr int COUNT = 4;
inline constexpr uint8_t ALL_MASK = (1u << COUNT) - 1u;
inline constexpr uint8_t DEFAULT_MASK = ALL_MASK;

constexpr uint8_t sanitize(const uint8_t mask) {
  const uint8_t visible = mask & ALL_MASK;
  return visible != 0 ? visible : DEFAULT_MASK;
}

inline constexpr uint8_t SERIES_ONLY = 1u << 3;

constexpr bool seriesOnly(const uint8_t mask) { return sanitize(mask) == SERIES_ONLY; }

// Series lists nothing without metadata, a sorted index or any series. When it
// is the only visible tab, Recent joins it so the Library is never a dead end.
constexpr uint8_t usable(const uint8_t mask, const bool seriesAvailable) {
  return seriesOnly(mask) && !seriesAvailable ? static_cast<uint8_t>(SERIES_ONLY | 1u) : sanitize(mask);
}

// Fills ids with the visible tab IDs in fixed Recent/Title/Author/Series order
// and returns the count. `mask` must already be sanitized.
constexpr int visibleIds(const uint8_t mask, uint8_t* ids) {
  int count = 0;
  for (int id = 0; id < COUNT; ++id) {
    if ((mask & static_cast<uint8_t>(1u << id)) != 0) ids[count++] = static_cast<uint8_t>(id);
  }
  return count;
}

}  // namespace library_tabs
