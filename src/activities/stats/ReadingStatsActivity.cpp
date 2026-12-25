#include "ReadingStatsActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <components/controls/progress-bar.h>
#include <components/media/metric-card.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <utility>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "ReadingCalendarActivity.h"
#include "StatsFormat.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "components/UITheme.h"
#include "sync/ReadingSessionLog.h"

namespace fui = freeink::ui;

namespace {
constexpr unsigned long LONG_PRESS_MS = 1000;

void formatCount(const uint64_t value, char* out, const size_t size) {
  char raw[32];
  const int len = snprintf(raw, sizeof(raw), "%" PRIu64, value);
  if (len <= 0 || size == 0) {
    if (size > 0) out[0] = '\0';
    return;
  }
  size_t pos = 0;
  for (int i = 0; i < len && pos + 1 < size; ++i) {
    if (i > 0 && ((len - i) % 3) == 0 && pos + 2 < size) {
      out[pos++] = ',';
    }
    out[pos++] = raw[i];
  }
  out[pos] = '\0';
}

std::string fallbackTitleForPath(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
  const size_t dot = name.find_last_of('.');
  if (dot != std::string::npos && dot > 0) name.resize(dot);
  return name;
}

int32_t clampToI32(const uint64_t value) {
  constexpr uint64_t MAX_I32 = 0x7FFFFFFFull;
  return static_cast<int32_t>(value > MAX_I32 ? MAX_I32 : value);
}
}  // namespace

ReadingStatsActivity::ReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("ReadingStats", renderer, mappedInput, /*wantsTouchLongPress=*/true) {}

const char* ReadingStatsActivity::headerTitle() const { return tr(STR_READING_STATS); }

int ReadingStatsActivity::listCount() const {
  return sortedCount > 0 ? sortedCount + FIRST_BOOK_ROW : 0;
}

const BookStat* ReadingStatsActivity::bookAt(const int row) const {
  const int i = row - FIRST_BOOK_ROW;
  if (!sortedIndices || i < 0 || i >= static_cast<int>(sortedCount)) return nullptr;
  const auto& stats = BOOK_STATS.getStats();
  return sortedIndices[i] < stats.size() ? &stats[sortedIndices[i]] : nullptr;
}

bool ReadingStatsActivity::isOnCard(const int row, const BookStat& book) {
  if (book.path.empty()) return false;
  if (!cardStates) return Storage.exists(book.path.c_str());
  CardState& state = cardStates[row - FIRST_BOOK_ROW];
  if (state == CardState::Unknown) {
    state = Storage.exists(book.path.c_str()) ? CardState::Present : CardState::Missing;
  }
  return state == CardState::Present;
}

void ReadingStatsActivity::onBackButton() { activityManager.goHome(HomeMenuItem::READING_STATS); }

void ReadingStatsActivity::onEnter() {
  const auto& stats = BOOK_STATS.getStats();
  cachedTotals = BOOK_STATS.totals();
  const int32_t today = readingSessionLog::localDay(readingSessionLog::clockNow());
  cachedWeekSeconds = BOOK_STATS.last7DaysSeconds(today);
  days = std::shared_ptr<ReadingDays>(new (std::nothrow) ReadingDays(today));
  if (!days) {
    LOG_ERR("STATS", "OOM: reading days");
  } else if (today > 0) {
    const auto visit = [](const SessionLogEntry& entry, void* ctx) {
      static_cast<ReadingDays*>(ctx)->add(entry.day, entry.seconds);
    };
    if (!readingSessionLog::forEach(visit, days.get())) LOG_ERR("STATS", "Cannot read the session log");
  }

  sortedIndices.reset();
  cardStates.reset();
  sortedCount = 0;
  maxBookSeconds = 1;

  if (!stats.empty()) {
    const size_t count = stats.size();
    auto order = makeUniqueNoThrow<uint16_t[]>(count);
    if (order) {
      for (size_t i = 0; i < count; ++i) {
        order[i] = static_cast<uint16_t>(i);
      }
      std::stable_sort(order.get(), order.get() + count, [&stats](const uint16_t a, const uint16_t b) {
        const auto& sa = stats[a];
        const auto& sb = stats[b];
        if (sa.activeSeconds != sb.activeSeconds) return sa.activeSeconds > sb.activeSeconds;
        if (sa.pagesRead != sb.pagesRead) return sa.pagesRead > sb.pagesRead;
        return sa.lastReadTimestamp > sb.lastReadTimestamp;
      });
      cardStates = makeUniqueNoThrow<CardState[]>(count);
      sortedCount = static_cast<uint16_t>(count);
      maxBookSeconds = std::max<uint64_t>(1, stats[order[0]].activeSeconds);
      sortedIndices = std::move(order);
    } else {
      LOG_ERR("STATS", "OOM: stats sort table");
    }
  }

  UiListActivity::onEnter();
}

void ReadingStatsActivity::activateIndex(const int index) {
  if (sortedCount > 0 && index == 0) {
    // Without a clock there is no calendar to show.
    if (!days || days->today() <= 0) return;
    app.clearTapFlash();
    auto calendar = makeUniqueNoThrow<ReadingCalendarActivity>(renderer, mappedInput, days);
    if (!calendar) {
      LOG_ERR("STATS", "OOM: reading calendar");
      return;
    }
    startActivityForResult(std::move(calendar), [this](const ActivityResult&) { requestUpdate(); });
    return;
  }
  const BookStat* book = bookAt(index);
  if (!book) return;
  const std::string path = book->path;
  if (path.empty() || !Storage.exists(path.c_str())) return;
  app.clearTapFlash();
  activityManager.goToReader(path);
}

void ReadingStatsActivity::onRowLongPress(const int index) {
  const BookStat* book = bookAt(index);
  if (!book) return;
  app.clearTapFlash();
  const bool finish = !book->completed;
  const std::string title = book->title.empty() ? fallbackTitleForPath(book->path) : book->title;
  const char* options[] = {finish ? tr(STR_STATS_MARK_FINISHED) : tr(STR_STATS_MARK_UNFINISHED), tr(STR_CANCEL)};
  optionPopup.show(title.c_str(), options, 2, 0, [this, path = book->path, finish](const int choice) {
    if (choice == 0) {
      RenderLock lock(*this);
      if (!BOOK_STATS.setCompleted(path, finish)) LOG_ERR("STATS", "Cannot save the finished mark");
      cachedTotals = BOOK_STATS.totals();
    }
    requestUpdate();
  });
  requestUpdate();
}

bool ReadingStatsActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool ReadingStatsActivity::handleButtons() {
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, LONG_PRESS_MS)) {
    onRowLongPress(nav.selected);
    return true;
  }
  return UiListActivity::handleButtons();
}

void ReadingStatsActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

void ReadingStatsActivity::drawCalendarRow(UiScreen& screen, const fui::Rect& rowRect, const fui::BoxStyle& style) {
  const auto& theme = screen.theme();
  const int16_t smallH = screen.target().lineHeight(theme.smallText.font);
  const int16_t bodyH = screen.target().lineHeight(theme.bodyText.font);
  const uint32_t goalSeconds = SETTINGS.dailyGoalMinutes * 60u;
  const uint32_t todaySeconds = days ? days->secondsOn(days->today()) : 0;
  char streak[32];
  char today[48];
  char todayLine[80];
  snprintf(streak, sizeof(streak), tr(STR_STATS_STREAK_DAYS), days ? days->streak(goalSeconds) : 0);
  formatGoalProgress(todaySeconds, goalSeconds, today, sizeof(today));
  snprintf(todayLine, sizeof(todayLine), "%s: %s", tr(STR_STATS_TODAY), today);
  const std::string streakLine = std::string(tr(STR_STATS_STREAK)) + ": " + streak;

  const fui::Rect inner = rowRect.inset(fui::Insets{6, 8, 6, 8});
  fui::TextStyle title = fui::textStyleWithForeground(theme.bodyText, style.foreground);
  title.bold = true;
  title.maxLines = 1;
  screen.target().text(fui::Rect{inner.x, inner.y, inner.width, bodyH}, tr(STR_STATS_CALENDAR), title);
  fui::TextStyle arrow = title;
  arrow.align = fui::TextAlign::Right;
  screen.target().text(fui::Rect{inner.x, inner.y, inner.width, bodyH}, ">", arrow);

  const auto y = static_cast<int16_t>(inner.y + bodyH + 2);
  fui::TextStyle meta = fui::textStyleWithForeground(theme.smallText, style.foreground);
  meta.maxLines = 1;
  screen.target().text(fui::Rect{inner.x, y, inner.width, smallH}, streakLine.c_str(), meta);
  meta.align = fui::TextAlign::Right;
  screen.target().text(fui::Rect{inner.x, y, inner.width, smallH}, todayLine, meta);

  if (goalSeconds == 0) return;
  fui::ProgressBarProps bar;
  bar.value = static_cast<int32_t>(std::min(todaySeconds, goalSeconds));
  bar.max = static_cast<int32_t>(goalSeconds);
  bar.fill = style.foreground;
  bar.border = style.foreground;
  bar.borderWidth = 1;
  bar.radius = 2;
  fui::progressBar(screen.frame(), fui::Rect{inner.x, static_cast<int16_t>(y + smallH + 6), inner.width, 7}, bar);
}

void ReadingStatsActivity::drawFooter() {
  const auto labels = mappedInput.mapLabels(tr(STR_HOME), sortedCount > 0 ? tr(STR_OPEN) : "", tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void ReadingStatsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  const int16_t sidePad = static_cast<int16_t>(metrics.contentSidePadding);
  const int16_t gap = 8;

  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.insetContent(fui::Insets{static_cast<int16_t>(metrics.verticalSpacing > 8 ? 10 : 6), sidePad, 4, sidePad});

  const int16_t smallH = screen.target().lineHeight(theme.smallText.font);
  const int16_t bodyH = screen.target().lineHeight(theme.bodyText.font);
  const int16_t titleH = screen.target().lineHeight(theme.titleText.font);

  // --- 2x2 KPI Summary Cards ---
  char totalTimeBuf[24];
  char weekTimeBuf[24];
  char finishedBuf[24];
  char pagesBuf[24];
  formatStatsDuration(cachedTotals.seconds, totalTimeBuf, sizeof(totalTimeBuf));
  formatStatsDuration(cachedWeekSeconds, weekTimeBuf, sizeof(weekTimeBuf));
  formatCount(cachedTotals.completed, finishedBuf, sizeof(finishedBuf));
  formatCount(cachedTotals.pages, pagesBuf, sizeof(pagesBuf));

  fui::StyleSet cardStyles;
  cardStyles.explicitlySet = true;
  cardStyles.normal.background = fui::Paint::solid(fui::Color::White);
  cardStyles.normal.foreground = fui::Paint::solid(fui::Color::Black);
  cardStyles.normal.border = fui::Paint::solid(fui::Color::Black);
  cardStyles.normal.borderWidth = 1;
  cardStyles.normal.radius = theme.listRowRadius;
  cardStyles.selected = cardStyles.normal;
  cardStyles.focused = cardStyles.normal;
  cardStyles.active = cardStyles.normal;

  fui::MetricCardProps card;
  card.labelText = theme.smallText;
  card.valueText = theme.titleText;
  card.valueText.bold = true;
  card.styles = cardStyles;
  card.padding = fui::Insets{6, 8, 6, 8};
  card.gap = 2;
  card.centered = true;

  const int16_t cardH = static_cast<int16_t>(std::max<int>(58, smallH + titleH + 18));
  const fui::Rect kpiBand = screen.takeTop(static_cast<int16_t>(cardH * 2 + gap), 8);
  const int16_t cardW = static_cast<int16_t>((kpiBand.width - gap) / 2);
  const int16_t col2X = static_cast<int16_t>(kpiBand.x + cardW + gap);
  const int16_t col2W = static_cast<int16_t>(kpiBand.right() - col2X);
  const int16_t row2Y = static_cast<int16_t>(kpiBand.y + cardH + gap);

  card.label = tr(STR_STATS_READING_TIME);
  card.value = totalTimeBuf;
  fui::metricCard(screen.frame(), fui::Rect{kpiBand.x, kpiBand.y, cardW, cardH}, card);

  card.label = tr(STR_STATS_LAST_7_DAYS);
  card.value = weekTimeBuf;
  fui::metricCard(screen.frame(), fui::Rect{col2X, kpiBand.y, col2W, cardH}, card);

  card.label = tr(STR_STATS_BOOKS_FINISHED);
  card.value = finishedBuf;
  fui::metricCard(screen.frame(), fui::Rect{kpiBand.x, row2Y, cardW, cardH}, card);

  card.label = tr(STR_STATS_PAGES_READ);
  card.value = pagesBuf;
  fui::metricCard(screen.frame(), fui::Rect{col2X, row2Y, col2W, cardH}, card);

  // --- Summary Strip ---
  const fui::Rect strip = screen.takeTop(static_cast<int16_t>(smallH + 6), 6);
  char summaryBuf[64];
  char sessCountBuf[24];
  char bookCountBuf[24];
  formatCount(cachedTotals.sessions, sessCountBuf, sizeof(sessCountBuf));
  formatCount(cachedTotals.books, bookCountBuf, sizeof(bookCountBuf));
  snprintf(summaryBuf, sizeof(summaryBuf), "%s %s | %s %s", sessCountBuf, tr(STR_STATS_SESSIONS), bookCountBuf,
           tr(STR_STATS_BOOKS));

  fui::TextStyle leftMeta = theme.smallText;
  leftMeta.align = fui::TextAlign::Left;
  fui::TextStyle rightMeta = theme.smallText;
  rightMeta.align = fui::TextAlign::Right;
  rightMeta.bold = true;

  const char* rightHeading = tr(STR_STATS_TOP_BOOKS);
  const int16_t rightW = screen.target().measureText(rightMeta.font, rightHeading, rightMeta).width;
  const int16_t leftW = static_cast<int16_t>(std::max<int>(0, strip.width - rightW - 8));
  screen.target().text(fui::Rect{strip.x, strip.y, leftW, smallH}, summaryBuf, leftMeta);
  screen.target().text(fui::Rect{static_cast<int16_t>(strip.right() - rightW), strip.y, rightW, smallH}, rightHeading,
                       rightMeta);
  screen.target().fill(fui::Rect{strip.x, static_cast<int16_t>(strip.bottom() - 1), strip.width, 1},
                       fui::Paint::solid(fui::Color::Black));

  // --- Scrollable Book Breakdown ---
  const fui::Rect body = screen.body();
  if (sortedCount == 0 || !sortedIndices) {
    fui::TextStyle emptyTitle = theme.bodyText;
    emptyTitle.bold = true;
    emptyTitle.align = fui::TextAlign::Center;
    fui::TextStyle emptyHint = theme.smallText;
    emptyHint.align = fui::TextAlign::Center;
    const int16_t blockH = static_cast<int16_t>(bodyH + smallH + 8);
    const int16_t y = static_cast<int16_t>(body.y + std::max<int>(0, (body.height - blockH) / 2));
    screen.target().text(fui::Rect{body.x, y, body.width, bodyH}, tr(STR_STATS_NO_DATA), emptyTitle);
    screen.target().text(fui::Rect{body.x, static_cast<int16_t>(y + bodyH + 6), body.width, smallH},
                         tr(STR_STATS_EMPTY_HINT), emptyHint);
    nav.onListRendered(0, 0, false);
    nav.drawnCount = 0;
    return;
  }

  const int rowCount = listCount();
  constexpr int16_t BAR_HEIGHT = 7;
  constexpr int16_t ROW_GAP = 6;
  constexpr int16_t ROW_PAD_X = 8;
  constexpr int16_t ROW_PAD_Y = 6;
  const int16_t rowH = static_cast<int16_t>(ROW_PAD_Y * 2 + bodyH + 2 + smallH + 6 + BAR_HEIGHT);

  fui::ListProps props;
  nav.syncToProps(body, rowH, ROW_GAP, rowCount, props);
  const int top = props.topIndex;
  const int drawn = std::min<int>(nav.visibleRows, rowCount - top);

  const bool overflows = rowCount > nav.visibleRows;
  const int16_t scrollW = overflows ? std::max<int16_t>(3, theme.listScrollWidth) : 0;
  const int16_t listW = static_cast<int16_t>(body.width - (overflows ? scrollW + 6 : 0));

  for (int i = top; i < top + drawn; ++i) {
    const bool sel = (i == props.selectedIndex) && !mappedInput.hasTouch();
    const fui::BoxStyle& style = theme.listRow.resolve(sel ? fui::StateSelected : fui::StateNormal);
    const fui::Rect rowRect{body.x, static_cast<int16_t>(body.y + (i - top) * (rowH + ROW_GAP)), listW, rowH};

    if (sel) {
      screen.target().fill(rowRect, style.background, theme.listRowRadius);
      if (style.border.kind != fui::PaintKind::None && style.borderWidth > 0) {
        screen.target().stroke(rowRect, style.border, style.borderWidth, theme.listRowRadius);
      }
    } else if (i > top) {
      screen.target().fill(fui::Rect{static_cast<int16_t>(rowRect.x + ROW_PAD_X),
                                     static_cast<int16_t>(rowRect.y - ROW_GAP / 2),
                                     static_cast<int16_t>(rowRect.width - ROW_PAD_X * 2), 1},
                           fui::Paint::dither(fui::Color::LightGray));
    }

    if (i == 0) {
      drawCalendarRow(screen, rowRect, style);
      screen.frame().hit(rowRect, ACTION_ROW, 0, fui::InputTouch);
      continue;
    }
    const BookStat* row = bookAt(i);
    if (!row) continue;
    const BookStat& book = *row;

    const int16_t innerX = static_cast<int16_t>(rowRect.x + ROW_PAD_X);
    const int16_t innerW = static_cast<int16_t>(std::max<int>(0, rowRect.width - ROW_PAD_X * 2));
    int16_t y = static_cast<int16_t>(rowRect.y + ROW_PAD_Y);

    // Line 1: Title + Status Badge
    char badgeBuf[24] = {};
    bool pillBadge = false;
    if (book.completed) {
      snprintf(badgeBuf, sizeof(badgeBuf), "%s", tr(STR_STATS_FINISHED));
      pillBadge = true;
    } else if (!isOnCard(i, book)) {
      snprintf(badgeBuf, sizeof(badgeBuf), "%s", tr(STR_STATS_NOT_ON_CARD));
    } else if (book.progressBp > 0) {
      const unsigned pct = std::min<unsigned>(100u, (book.progressBp + 50u) / 100u);
      snprintf(badgeBuf, sizeof(badgeBuf), "%u%%", pct);
    }

    fui::TextStyle badgeStyle = fui::textStyleWithForeground(theme.smallText, style.foreground);
    badgeStyle.align = fui::TextAlign::Center;
    badgeStyle.bold = pillBadge;

    int16_t badgeTotalW = 0;
    if (badgeBuf[0] != '\0') {
      const int16_t textW = screen.target().measureText(badgeStyle.font, badgeBuf, badgeStyle).width;
      const int16_t padX = pillBadge ? 6 : 2;
      badgeTotalW = static_cast<int16_t>(textW + padX * 2);
      const int16_t badgeH = static_cast<int16_t>(smallH + (pillBadge ? 4 : 0));
      const int16_t badgeY = static_cast<int16_t>(y + std::max<int>(0, (bodyH - badgeH) / 2));
      const fui::Rect badgeRect{static_cast<int16_t>(innerX + innerW - badgeTotalW), badgeY, badgeTotalW, badgeH};
      if (pillBadge) {
        const bool fgIsWhite = style.foreground.kind == fui::PaintKind::Solid &&
                               style.foreground.color == fui::Color::White;
        const fui::Paint pillBg = style.foreground;
        const fui::Paint pillFg = fui::Paint::solid(fgIsWhite ? fui::Color::Black : fui::Color::White);
        screen.target().fill(badgeRect, pillBg, 4);
        fui::TextStyle invBadge = fui::textStyleWithForeground(badgeStyle, pillFg);
        screen.target().text(fui::Rect{badgeRect.x, static_cast<int16_t>(badgeRect.y + 2), badgeRect.width, smallH},
                             badgeBuf, invBadge);
      } else {
        badgeStyle.align = fui::TextAlign::Right;
        screen.target().text(fui::Rect{badgeRect.x, badgeY, badgeRect.width, smallH}, badgeBuf, badgeStyle);
      }
    }

    const std::string fallbackTitle = book.title.empty() ? fallbackTitleForPath(book.path) : std::string();
    const char* titlePtr = book.title.empty() ? fallbackTitle.c_str() : book.title.c_str();
    fui::TextStyle titleStyle = fui::textStyleWithForeground(theme.bodyText, style.foreground);
    titleStyle.bold = true;
    titleStyle.maxLines = 1;
    const int16_t titleW = static_cast<int16_t>(std::max<int>(0, innerW - (badgeTotalW > 0 ? badgeTotalW + 8 : 0)));
    screen.target().text(fui::Rect{innerX, y, titleW, bodyH}, titlePtr, titleStyle);
    y = static_cast<int16_t>(y + bodyH + 2);

    // Line 2: Author (left) + Time & Pages (right)
    char timeBuf[24];
    char metaBuf[64];
    formatStatsDuration(book.activeSeconds, timeBuf, sizeof(timeBuf));
    if (book.pagesRead > 0) {
      char pBuf[24];
      formatCount(book.pagesRead, pBuf, sizeof(pBuf));
      snprintf(metaBuf, sizeof(metaBuf), "%s | %s %s", timeBuf, pBuf, tr(STR_STATS_PAGES));
    } else {
      snprintf(metaBuf, sizeof(metaBuf), "%s", timeBuf);
    }

    fui::TextStyle metaStyle = fui::textStyleWithForeground(theme.smallText, style.foreground);
    metaStyle.align = fui::TextAlign::Right;
    metaStyle.maxLines = 1;
    const int16_t metaW = screen.target().measureText(metaStyle.font, metaBuf, metaStyle).width;
    screen.target().text(fui::Rect{static_cast<int16_t>(innerX + innerW - metaW), y, metaW, smallH}, metaBuf,
                         metaStyle);

    if (!book.author.empty()) {
      fui::TextStyle authorStyle = fui::textStyleWithForeground(theme.smallText, style.foreground);
      authorStyle.align = fui::TextAlign::Left;
      authorStyle.maxLines = 1;
      const int16_t authorW = static_cast<int16_t>(std::max<int>(0, innerW - metaW - 8));
      if (authorW > 24) {
        screen.target().text(fui::Rect{innerX, y, authorW, smallH}, book.author.c_str(), authorStyle);
      }
    }
    y = static_cast<int16_t>(y + smallH + 6);

    // Line 3: Proportional reading-time share bar
    fui::ProgressBarProps bar;
    bar.value = clampToI32(book.activeSeconds);
    bar.max = clampToI32(maxBookSeconds);
    bar.minFill = 3;
    bar.fill = style.foreground;
    bar.border = style.foreground;
    bar.borderWidth = 1;
    bar.radius = 2;
    fui::progressBar(screen.frame(), fui::Rect{innerX, y, innerW, BAR_HEIGHT}, bar);

    screen.frame().hit(rowRect, ACTION_ROW, static_cast<int16_t>(i), fui::InputTouch | fui::InputLongPress);
  }

  nav.onListRendered(top, drawn, props.selectedIndex >= top && props.selectedIndex < top + drawn);
  nav.drawnCount = rowCount;
  if (overflows) {
    fui::drawListScrollIndicator(screen.target(), body, static_cast<uint16_t>(rowCount), drawn, top, scrollW,
                                 theme.listScrollSide, 0);
  }
}
