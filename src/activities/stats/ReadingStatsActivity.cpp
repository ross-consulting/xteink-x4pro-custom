#include "ReadingStatsActivity.h"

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

ReadingStatsActivity::ReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Reading Stats", renderer, mappedInput) {}

const char* ReadingStatsActivity::headerTitle() const { return "Reading Stats"; }

int ReadingStatsActivity::listCount() const {
  return static_cast<int>(rows.size());
}

void ReadingStatsActivity::onEnter() {
  const auto& stats = BOOK_STATS.getStats();
  rows.clear();
  rowLabels.clear();
  rowValues.clear();
  rowLabels.reserve(stats.size() + 1);
  rowValues.reserve(stats.size() + 1);

  uint64_t totalPages = 0;
  uint64_t totalTime = 0;
  std::vector<const BookStat*> sorted;
  sorted.reserve(stats.size());
  for (const auto& book : stats) {
    totalPages += book.pagesRead;
    totalTime += book.activeSeconds;
    sorted.push_back(&book);
  }
  std::stable_sort(sorted.begin(), sorted.end(), [](const BookStat* a, const BookStat* b) {
    return a->lastReadTimestamp > b->lastReadTimestamp;
  });

  char elapsed[32];
  formatSeconds(totalTime, elapsed, sizeof(elapsed));
  rowLabels.emplace_back("Overall");
  rowValues.push_back(std::to_string(BOOK_STATS.getCompletedCount()) + " completed, " +
                      std::to_string(totalPages) + " pages, " + elapsed);
  for (const auto* book : sorted) {
    formatSeconds(book->activeSeconds, elapsed, sizeof(elapsed));
    rowLabels.push_back(book->title);
    rowValues.push_back(std::to_string(book->pagesRead) + " pages, " + elapsed +
                        (book->completed ? ", completed" : ""));
  }
  rows.resize(rowLabels.size());
  for (size_t i = 0; i < rows.size(); ++i) {
    rows[i].label = rowLabels[i].c_str();
    rows[i].value = rowValues[i].c_str();
  }
  UiListActivity::onEnter();
}

void ReadingStatsActivity::activateIndex(int index) {
  // No flash - informational only
}

void ReadingStatsActivity::buildScreen(UiScreen& screen) {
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
