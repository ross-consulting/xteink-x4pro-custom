#include <gtest/gtest.h>

#include <string>

#include "activities/stats/StatsFormat.h"
#include "util/NightSchedule.h"
#include "util/ReadingDays.h"

TEST(ReadingDays, ConvertsDates) {
  EXPECT_EQ(dayFromCivil(1970, 1, 1), 0);
  EXPECT_EQ(dayFromCivil(2000, 3, 1), 11017);
  EXPECT_EQ(weekdayOf(0), 3);                              // Thursday
  EXPECT_EQ(weekdayOf(dayFromCivil(2026, 12, 24)), 3);     // Thursday
  EXPECT_EQ(weekdayOf(dayFromCivil(2027, 2, 1)), 0);       // Monday
  for (int32_t day = dayFromCivil(2023, 12, 1); day < dayFromCivil(2029, 2, 1); ++day) {
    const CivilDate date = civilFromDay(day);
    ASSERT_EQ(dayFromCivil(date.year, date.month, date.day), day);
  }
  const CivilDate leap = civilFromDay(dayFromCivil(2028, 2, 28) + 1);
  EXPECT_EQ(leap.month, 2);
  EXPECT_EQ(leap.day, 29);
}

TEST(ReadingDays, StreakSurvivesUntilTodayIsOver) {
  ReadingDays days(20000);
  days.add(19999, 600);
  days.add(19998, 300);
  days.add(19998, 300);
  days.add(19996, 600);
  EXPECT_EQ(days.streak(0), 2);
  EXPECT_EQ(days.streak(600), 2);
  EXPECT_EQ(days.streak(601), 0);
  days.add(20000, 60);
  EXPECT_EQ(days.streak(0), 3);
  EXPECT_EQ(days.streak(600), 2);
}

TEST(ReadingDays, IgnoresDaysOutOfRange) {
  ReadingDays days(20000);
  days.add(20001, 60);
  days.add(0, 60);
  days.add(20000 - ReadingDays::DAYS, 60);
  days.add(20000 - ReadingDays::DAYS + 1, 60);
  EXPECT_EQ(days.streak(0), 0);
  EXPECT_EQ(days.secondsOn(20001), 0u);
  EXPECT_EQ(days.secondsOn(20000 - ReadingDays::DAYS + 1), 60u);

  ReadingDays noClock(0);
  noClock.add(0, 60);
  noClock.add(5, 60);
  EXPECT_EQ(noClock.streak(0), 0);
}

TEST(StatsFormat, CalendarCellAgreesWithTodayBelowAMinute) {
  const auto cell = [](const uint32_t seconds) {
    char text[16];
    formatDayMinutes(seconds, text, sizeof(text));
    return std::string(text);
  };
  char today[24];
  formatStatsDuration(59, today, sizeof(today));
  EXPECT_EQ(cell(59), today);
  EXPECT_EQ(cell(1), "<1m");
  EXPECT_EQ(cell(60), "1m");
  EXPECT_EQ(cell(4500), "75m");
}

TEST(NightSchedule, NightMayPassMidnight) {
  using night_schedule::isNight;
  EXPECT_TRUE(isNight(21, 21, 7));
  EXPECT_TRUE(isNight(0, 21, 7));
  EXPECT_FALSE(isNight(7, 21, 7));
  EXPECT_FALSE(isNight(12, 21, 7));
  EXPECT_TRUE(isNight(1, 0, 6));
  EXPECT_FALSE(isNight(6, 0, 6));
  EXPECT_FALSE(isNight(5, 5, 5));
}

namespace {
using night_schedule::ALL;
using night_schedule::INVERT;
using night_schedule::nextState;
using night_schedule::State;
using night_schedule::WARM_LIGHT;

constexpr uint8_t NIGHT_WARMTH = 80;

State check(const State& state, const uint8_t wanted, const uint8_t nightWarmth = NIGHT_WARMTH) {
  return nextState(state, wanted, nightWarmth, /*switchOwnsNightMode=*/false, /*hasWarmth=*/true);
}

State dayState() {
  State state;
  state.warmth = 30;
  state.dayWarmth = 50;
  return state;
}
}  // namespace

TEST(NightSchedule, StartsAndEndsTheNight) {
  const State day = dayState();
  EXPECT_EQ(check(day, 0), day);

  const State night = check(day, ALL);
  EXPECT_EQ(night.applied, ALL);
  EXPECT_EQ(night.inverted, 1);
  EXPECT_EQ(night.warmth, NIGHT_WARMTH);
  EXPECT_EQ(night.dayWarmth, 30);
  EXPECT_EQ(check(night, ALL), night);

  // Also what switching the schedule off at night asks for.
  const State morning = check(night, 0);
  EXPECT_EQ(morning.applied, 0);
  EXPECT_EQ(morning.inverted, 0);
  EXPECT_EQ(morning.warmth, 30);
}

TEST(NightSchedule, KeepsManualChangesUntilTheNextSwitch) {
  State night = check(dayState(), ALL);
  night.inverted = 0;
  night.warmth = 60;
  EXPECT_EQ(check(night, ALL), night);
  EXPECT_EQ(check(night, 0).warmth, 30);
}

TEST(NightSchedule, AppliesNightWarmthEditedAtNight) {
  State night = check(dayState(), ALL);
  night.warmth = 60;
  night = check(night, ALL, 90);
  EXPECT_EQ(night.warmth, 90);
  EXPECT_EQ(night.dayWarmth, 30);
  night.warmth = 60;
  EXPECT_EQ(check(night, ALL, 90), night);

  // By day, or in a night without warm light, an edit waits.
  EXPECT_EQ(check(dayState(), 0, 90), dayState());
  EXPECT_EQ(check(dayState(), INVERT, 90).warmth, 30);
}

TEST(NightSchedule, KeepsManualWarmthWhenTheAppliedNightWarmthIsUnknown) {
  // Settings saved during a night by a version without nightWarmthApplied.
  State night = check(dayState(), ALL);
  night.warmth = 60;
  night.nightWarmthApplied = night_schedule::NO_WARMTH;
  night = check(night, ALL);
  EXPECT_EQ(night.warmth, 60);
  EXPECT_EQ(check(night, ALL, 90).warmth, 90);
}

TEST(NightSchedule, ModeChangedAtNightSwitchesOnlyTheDifference) {
  State night = check(dayState(), INVERT);
  EXPECT_EQ(night.warmth, 30);
  night.inverted = 0;  // by hand
  night = check(night, ALL);
  EXPECT_EQ(night.inverted, 0);
  EXPECT_EQ(night.warmth, NIGHT_WARMTH);
  night = check(night, INVERT);
  EXPECT_EQ(night.applied, INVERT);
  EXPECT_EQ(night.warmth, 30);
}

TEST(NightSchedule, SlideSwitchOwnsNightMode) {
  for (const uint8_t inverted : {0, 1}) {
    State state = dayState();
    state.inverted = inverted;
    const State night = nextState(state, ALL, NIGHT_WARMTH, true, true);
    EXPECT_EQ(night.applied, WARM_LIGHT);
    EXPECT_EQ(night.inverted, inverted);
    EXPECT_EQ(nextState(night, 0, NIGHT_WARMTH, true, true).inverted, inverted);
  }
  // Bound to Night Mode during a night that had switched it on.
  const State taken = nextState(check(dayState(), INVERT), INVERT, NIGHT_WARMTH, true, true);
  EXPECT_EQ(taken.applied, 0);
  EXPECT_EQ(taken.inverted, 1);
}

TEST(NightSchedule, LeavesWarmthAloneWithoutAWarmLight) {
  const State night = nextState(dayState(), ALL, NIGHT_WARMTH, false, false);
  EXPECT_EQ(night.applied, INVERT);
  EXPECT_EQ(night.warmth, 30);
}
