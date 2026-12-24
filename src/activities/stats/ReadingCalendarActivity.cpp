#include "ReadingCalendarActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <components/media/metric-card.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "StatsFormat.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr StrId MONTHS[] = {StrId::STR_MONTH_JANUARY,   StrId::STR_MONTH_FEBRUARY, StrId::STR_MONTH_MARCH,
                            StrId::STR_MONTH_APRIL,     StrId::STR_MONTH_MAY,      StrId::STR_MONTH_JUNE,
                            StrId::STR_MONTH_JULY,      StrId::STR_MONTH_AUGUST,   StrId::STR_MONTH_SEPTEMBER,
                            StrId::STR_MONTH_OCTOBER,   StrId::STR_MONTH_NOVEMBER, StrId::STR_MONTH_DECEMBER};
constexpr StrId WEEKDAYS[] = {StrId::STR_WEEKDAY_MO, StrId::STR_WEEKDAY_TU, StrId::STR_WEEKDAY_WE,
                              StrId::STR_WEEKDAY_TH, StrId::STR_WEEKDAY_FR, StrId::STR_WEEKDAY_SA,
                              StrId::STR_WEEKDAY_SU};
}  // namespace

ReadingCalendarActivity::ReadingCalendarActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                 std::shared_ptr<const ReadingDays> days)
    : UiListActivity("ReadingCalendar", renderer, mappedInput), days(std::move(days)) {}

const char* ReadingCalendarActivity::headerTitle() const { return tr(STR_STATS_CALENDAR); }

void ReadingCalendarActivity::onEnter() {
  UiListActivity::onEnter();
  app.on(ACTION_STEP, &ReadingCalendarActivity::stepTrampoline, this);
}

void ReadingCalendarActivity::stepTrampoline(const fui::ActionEvent& event, void* user) {
  static_cast<ReadingCalendarActivity*>(user)->stepMonth(event.value);
}

void ReadingCalendarActivity::stepMonth(const int newer) {
  const int next = std::clamp(monthsBack.load() - newer, 0, MAX_MONTHS_BACK);
  if (next == monthsBack.load()) return;
  monthsBack.store(next);
  app.clearTapFlash();
  requestUpdate();
}

bool ReadingCalendarActivity::handleCustomInput() {
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Left) {
    stepMonth(1);
    return true;
  }
  if (swipe == MappedInputManager::SwipeDir::Down || swipe == MappedInputManager::SwipeDir::Right) {
    stepMonth(-1);
    return true;
  }
  return false;
}

void ReadingCalendarActivity::navigateButtons() {
  buttonNavigator.onNextPress([this] { stepMonth(1); });
  buttonNavigator.onPreviousPress([this] { stepMonth(-1); });
}

void ReadingCalendarActivity::drawFooter() {
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void ReadingCalendarActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  const auto sidePad = static_cast<int16_t>(metrics.contentSidePadding);
  constexpr int16_t GAP = 8;
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.insetContent(fui::Insets{10, sidePad, 4, sidePad});

  const int16_t smallH = screen.target().lineHeight(theme.smallText.font);
  const int16_t bodyH = screen.target().lineHeight(theme.bodyText.font);
  const int16_t titleH = screen.target().lineHeight(theme.titleText.font);
  const fui::Paint black = fui::Paint::solid(fui::Color::Black);
  const fui::Paint white = fui::Paint::solid(fui::Color::White);
  const uint32_t goalSeconds = SETTINGS.dailyGoalMinutes * 60u;
  const int32_t today = days->today();

  // Streak and today
  char streak[32];
  char todayTime[48];
  snprintf(streak, sizeof(streak), tr(STR_STATS_STREAK_DAYS), days->streak(goalSeconds));
  formatGoalProgress(days->secondsOn(today), goalSeconds, todayTime, sizeof(todayTime));

  fui::MetricCardProps card;
  card.labelText = theme.smallText;
  card.valueText = theme.titleText;
  card.valueText.bold = true;
  card.styles.explicitlySet = true;
  card.styles.normal.background = white;
  card.styles.normal.foreground = black;
  card.styles.normal.border = black;
  card.styles.normal.borderWidth = 1;
  card.styles.normal.radius = theme.listRowRadius;
  card.padding = fui::Insets{6, 8, 6, 8};
  card.gap = 2;
  card.centered = true;
  const auto cardH = static_cast<int16_t>(std::max<int>(58, smallH + titleH + 18));
  const fui::Rect cards = screen.takeTop(cardH, 12);
  const auto cardW = static_cast<int16_t>((cards.width - GAP) / 2);
  card.label = tr(STR_STATS_STREAK);
  card.value = streak;
  fui::metricCard(screen.frame(), fui::Rect{cards.x, cards.y, cardW, cardH}, card);
  card.label = tr(STR_STATS_TODAY);
  card.value = todayTime;
  fui::metricCard(screen.frame(), fui::Rect{static_cast<int16_t>(cards.right() - cardW), cards.y, cardW, cardH}, card);

  // Month
  const CivilDate now = civilFromDay(today);
  const int back = monthsBack.load();
  const int monthIndex = now.year * 12 + now.month - 1 - back;
  const int year = monthIndex / 12;
  const int month = monthIndex % 12 + 1;
  const int32_t firstDay = dayFromCivil(year, month, 1);
  const int32_t nextMonth = dayFromCivil(month == 12 ? year + 1 : year, month == 12 ? 1 : month + 1, 1);
  uint64_t monthSeconds = 0;
  for (int32_t day = firstDay; day < nextMonth; ++day) monthSeconds += days->secondsOn(day);

  char monthTime[24];
  char monthTitle[80];
  formatStatsDuration(monthSeconds, monthTime, sizeof(monthTime));
  snprintf(monthTitle, sizeof(monthTitle), "%s %d | %s", I18N.get(MONTHS[month - 1]), year, monthTime);
  const auto titleBarH = static_cast<int16_t>(std::max<int>(bodyH + 12, 48));
  const fui::Rect titleBar = screen.takeTop(titleBarH, 4);
  fui::TextStyle monthStyle = theme.bodyText;
  monthStyle.bold = true;
  monthStyle.align = fui::TextAlign::Center;
  monthStyle.maxLines = 1;
  const auto textY = static_cast<int16_t>(titleBar.y + (titleBarH - bodyH) / 2);
  const auto stepW = static_cast<int16_t>(titleBar.width / 6);
  const fui::Rect older{titleBar.x, titleBar.y, stepW, titleBarH};
  const fui::Rect newer{static_cast<int16_t>(titleBar.right() - stepW), titleBar.y, stepW, titleBarH};
  screen.target().text(fui::Rect{older.right(), textY, static_cast<int16_t>(titleBar.width - stepW * 2), bodyH},
                       monthTitle, monthStyle);
  if (back < MAX_MONTHS_BACK) {
    screen.target().text(fui::Rect{older.x, textY, stepW, bodyH}, "<", monthStyle);
    screen.frame().hit(older, ACTION_STEP, -1, fui::InputTouch);
  }
  if (back > 0) {
    screen.target().text(fui::Rect{newer.x, textY, stepW, bodyH}, ">", monthStyle);
    screen.frame().hit(newer, ACTION_STEP, 1, fui::InputTouch);
  }

  const auto cellW = static_cast<int16_t>(titleBar.width / 7);
  const fui::Rect weekdays = screen.takeTop(smallH, 4);
  fui::TextStyle center = theme.smallText;
  center.align = fui::TextAlign::Center;
  center.maxLines = 1;
  for (int i = 0; i < 7; ++i) {
    screen.target().text(fui::Rect{static_cast<int16_t>(weekdays.x + i * cellW), weekdays.y, cellW, smallH},
                         I18N.get(WEEKDAYS[i]), center);
  }

  // Filled: goal reached (any reading without a goal). Outlined: some reading. Bar below: today.
  const fui::Rect body = screen.body();
  const int offset = weekdayOf(firstDay);
  const auto cellH = static_cast<int16_t>(std::min<int>(body.height / 6, bodyH + smallH + 14));
  const uint32_t filledFrom = std::max<uint32_t>(goalSeconds, 1);
  for (int32_t day = firstDay; day < nextMonth; ++day) {
    const int slot = offset + static_cast<int>(day - firstDay);
    const fui::Rect cell{static_cast<int16_t>(body.x + (slot % 7) * cellW + 2),
                         static_cast<int16_t>(body.y + (slot / 7) * cellH + 2), static_cast<int16_t>(cellW - 4),
                         static_cast<int16_t>(cellH - 4)};
    const uint32_t seconds = days->secondsOn(day);
    const bool filled = seconds >= filledFrom;
    if (filled) {
      screen.target().fill(cell, black, 6);
    } else if (seconds > 0) {
      screen.target().stroke(cell, black, 1, 6);
    }

    char label[8];
    snprintf(label, sizeof(label), "%d", static_cast<int>(day - firstDay) + 1);
    const fui::Paint& ink = filled ? white : black;
    fui::TextStyle number = fui::textStyleWithForeground(theme.bodyText, ink);
    number.align = fui::TextAlign::Center;
    number.bold = day == today;
    const bool twoLines = cell.height >= bodyH + smallH;
    const int contentH = twoLines ? bodyH + smallH : bodyH;
    const auto y = static_cast<int16_t>(cell.y + std::max(0, (cell.height - contentH) / 2));
    screen.target().text(fui::Rect{cell.x, y, cell.width, bodyH}, label, number);
    if (day == today) {
      screen.target().fill(fui::Rect{static_cast<int16_t>(cell.x + cell.width / 4),
                                     static_cast<int16_t>(cell.bottom() - 4), static_cast<int16_t>(cell.width / 2), 2},
                           ink);
    }
    if (twoLines && seconds > 0) {
      char minutes[16];
      snprintf(minutes, sizeof(minutes), "%um", static_cast<unsigned>(std::max<uint32_t>(1, seconds / 60)));
      screen.target().text(fui::Rect{cell.x, static_cast<int16_t>(y + bodyH), cell.width, smallH}, minutes,
                           fui::textStyleWithForeground(center, ink));
    }
  }
}
