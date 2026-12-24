#include <gtest/gtest.h>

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
