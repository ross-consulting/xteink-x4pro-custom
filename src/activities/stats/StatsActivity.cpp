#include "StatsActivity.h"

#include <GfxRenderer.h>
#include <Logging.h>

namespace fui = freeink::ui;

namespace {
constexpr int MAX_TITLE_BYTES = 60;
constexpr int MAX_AUTHOR_BYTES = 40;

void formatSeconds(uint64_t seconds, char* out, size_t size) {
  uint32_t hours = static_cast<uint32_t>(seconds / 3600);
  uint32_t mins = static_cast<uint32_t>((seconds % 3600) / 60);
  snprintf(out, size, "%u:%02lu", hours, mins);
}

std::string truncateString(const std::string& str, size_t maxLen) {
  if (str.length() <= maxLen) return str;
  return str.substr(0, maxLen - 3) + "...";
}
}  // namespace

StatsActivity::StatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Stats", renderer, mappedInput) {}

const char* StatsActivity::headerTitle() const { return "Book Stats"; }

int StatsActivity::listCount() const {
  return static_cast<int>(rows.size());
}

void StatsActivity::onEnter() {
  rows.reserve(100);
  rowValues.clear();

  const auto& bookStats = BOOK_STATS.getStats();

  // Add overall summary row at the top
  {
    uint64_t totalPages = 0;
    uint64_t totalTime = 0;
    int completedCount = BOOK_STATS.getCompletedCount();

    for (const auto& stat : bookStats) {
      totalPages += stat.pagesRead;
      totalTime += stat.activeSeconds;
    }

    char secondsBuf[32];
    formatSeconds(totalTime, secondsBuf, sizeof(secondsBuf));

    std::string summary = std::to_string(bookStats.size()) + " books, " +
                          std::to_string(totalPages) + " pages, " +
                          std::to_string(completedCount) + " completed, " +
                          secondsBuf + " time";

    rowValues.push_back(summary);  // Member-owned string

    fui::ListItem item;
    item.label = "Overall";
    item.value = rowValues.back().c_str();
    rows.push_back(item);
  }

  // Add per-book rows
  std::vector<BookStatDisplay> bookStatsList;

  for (const auto& stat : bookStats) {
    BookStatDisplay display;
    display.title = truncateString(stat.title, MAX_TITLE_BYTES);
    display.author = truncateString(stat.author, MAX_AUTHOR_BYTES);
    display.pagesRead = stat.pagesRead;
    display.activeSeconds = stat.activeSeconds;
    display.lastReadTimestamp = stat.lastReadTimestamp;
    bookStatsList.push_back(display);
  }

  // Sort by last read (most recent first)
  std::sort(bookStatsList.begin(), bookStatsList.end(),
    [](const BookStatDisplay& a, const BookStatDisplay& b) {
      return a.lastReadTimestamp > b.lastReadTimestamp;
    });

  for (int i = 0; i < static_cast<int>(bookStatsList.size()); ++i) {
    const auto& stat = bookStatsList[i];

    char secondsBuf[32];
    formatSeconds(stat.activeSeconds, secondsBuf, sizeof(secondsBuf));

    std::string valueStr = truncateString(stat.title, MAX_TITLE_BYTES);
    rowValues.push_back(valueStr);  // Member-owned string

    fui::ListItem item;
    item.label = stat.title.c_str();
    item.value = rowValues.back().c_str();
    rows.push_back(item);
  }

  // Activate UiListActivity base initialization after preparing rows
  UiListActivity::onEnter();
}

void StatsActivity::activateIndex(int index) {
  // No flash - informational only
}

void StatsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});

  fui::ListProps props;
  // Keep ListItem pointers stable by using member-owned rows with reserved capacity
  props.items = rows.data();
  props.count = static_cast<int>(rows.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.valueInset = 8;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 1;
  syncListViewport(screen, props);
  screen.list(props);
}
