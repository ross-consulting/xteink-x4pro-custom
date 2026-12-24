#pragma once

#include <cstdint>

namespace night_schedule {

// What the schedule switches, as stored in CrossPointSettings::nightScheduleMode.
constexpr uint8_t INVERT = 1u << 0;
constexpr uint8_t WARM_LIGHT = 1u << 1;
constexpr uint8_t ALL = INVERT | WARM_LIGHT;

// The night runs from `startHour` up to `endHour` and may pass midnight. Equal hours mean no night.
constexpr bool isNight(const int hour, const int startHour, const int endHour) {
  if (startHour == endHour) return false;
  if (startHour < endHour) return hour >= startHour && hour < endHour;
  return hour >= startHour || hour < endHour;
}

}  // namespace night_schedule
