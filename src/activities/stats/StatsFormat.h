#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

inline void formatStatsDuration(const uint64_t seconds, char* out, const size_t size) {
  if (seconds == 0) {
    snprintf(out, size, "0m");
    return;
  }
  if (seconds < 60) {
    snprintf(out, size, "<1m");
    return;
  }
  const unsigned long long hours = static_cast<unsigned long long>(seconds / 3600);
  const unsigned mins = static_cast<unsigned>((seconds % 3600) / 60);
  if (hours > 0) {
    snprintf(out, size, "%lluh %um", hours, mins);
  } else {
    snprintf(out, size, "%um", mins);
  }
}

// Whole minutes for a calendar cell: "<1m", "5m", "75m".
inline void formatDayMinutes(const uint32_t seconds, char* out, const size_t size) {
  if (seconds < 60) {
    formatStatsDuration(seconds, out, size);
  } else {
    snprintf(out, size, "%um", static_cast<unsigned>(seconds / 60));
  }
}

// "12m / 30m", or "12m" without a goal.
inline void formatGoalProgress(const uint32_t seconds, const uint32_t goalSeconds, char* out, const size_t size) {
  char read[24];
  formatStatsDuration(seconds, read, sizeof(read));
  if (goalSeconds == 0) {
    snprintf(out, size, "%s", read);
    return;
  }
  char goal[24];
  formatStatsDuration(goalSeconds, goal, sizeof(goal));
  snprintf(out, size, "%s / %s", read, goal);
}
