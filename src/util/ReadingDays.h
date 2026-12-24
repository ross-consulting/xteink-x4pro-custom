#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

struct CivilDate {
  int year = 1970;
  int month = 1;  // 1..12
  int day = 1;    // 1..31
};

// Proleptic Gregorian conversions for days since 1970-01-01.
constexpr int32_t dayFromCivil(int year, const int month, const int day) {
  year -= month <= 2 ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const int yoe = year - era * 400;
  const int doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

constexpr CivilDate civilFromDay(int32_t days) {
  days += 719468;
  const int era = (days >= 0 ? days : days - 146096) / 146097;
  const int doe = days - era * 146097;
  const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int mp = (5 * doy + 2) / 153;
  const int month = mp < 10 ? mp + 3 : mp - 9;
  return {yoe + era * 400 + (month <= 2 ? 1 : 0), month, doy - (153 * mp + 2) / 5 + 1};
}

// Monday = 0 .. Sunday = 6.
constexpr int weekdayOf(const int32_t day) { return static_cast<int>(((day + 3) % 7 + 7) % 7); }

// Reading time per local day for the last two years up to `today`.
class ReadingDays {
 public:
  static constexpr int32_t DAYS = 731;

  explicit ReadingDays(const int32_t today) : todayDay(today) {}

  void add(const int32_t day, const uint32_t seconds) {
    if (inRange(day)) perDay[static_cast<size_t>(todayDay - day)] += seconds;
  }
  int32_t today() const { return todayDay; }
  uint32_t secondsOn(const int32_t day) const {
    return inRange(day) ? perDay[static_cast<size_t>(todayDay - day)] : 0;
  }
  // Consecutive days with at least `goalSeconds` (any reading when 0). Today counts
  // once it is reached, and does not break the streak before that.
  int streak(const uint32_t goalSeconds) const {
    const uint32_t needed = std::max<uint32_t>(goalSeconds, 1);
    if (todayDay <= 0) return 0;
    int days = perDay[0] >= needed ? 1 : 0;
    for (size_t i = 1; i < perDay.size() && perDay[i] >= needed; ++i) ++days;
    return days;
  }

 private:
  bool inRange(const int32_t day) const {
    return todayDay > 0 && day > 0 && day <= todayDay && todayDay - day < DAYS;
  }

  int32_t todayDay;
  std::array<uint32_t, DAYS> perDay{};
};
