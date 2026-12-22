#include "ReadingStatsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>

namespace fui = freeink::ui;

namespace {
void formatSeconds(const uint64_t seconds, char* out, const size_t size) {
  const unsigned long long hours = static_cast<unsigned long long>(seconds / 3600);
  const unsigned mins = static_cast<unsigned>((seconds % 3600) / 60);
  snprintf(out, size, "%llu:%02u", hours, mins);
}

std::string fallbackTitleForPath(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
  const size_t dot = name.find_last_of('.');
  if (dot != std::string::npos && dot > 0) name.resize(dot);
  return name;
}
}  // namespace

ReadingStatsActivity::ReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Reading Stats", renderer, mappedInput) {}

const char* ReadingStatsActivity::headerTitle() const { return tr(STR_READING_STATS); }

int ReadingStatsActivity::listCount() const { return static_cast<int>(rows.size()); }

void ReadingStatsActivity::onEnter() {
  const auto& stats = BOOK_STATS.getStats();
  const StatTotals total = BOOK_STATS.totals();
  rows.clear();
  rowLabels.clear();
  rowValues.clear();
  rowLabels.reserve(stats.size() + 1);
  rowValues.reserve(stats.size() + 1);

  std::vector<const BookStat*> sorted;
  sorted.reserve(stats.size());
  for (const auto& book : stats) {
    sorted.push_back(&book);
  }
  std::stable_sort(sorted.begin(), sorted.end(), [](const BookStat* a, const BookStat* b) {
    return a->lastReadTimestamp > b->lastReadTimestamp;
  });

  char elapsed[32];
  char valueBuf[128];
  formatSeconds(total.seconds, elapsed, sizeof(elapsed));
  snprintf(valueBuf, sizeof(valueBuf), "%" PRIu32 " %s, %" PRIu64 " %s, %s", total.completed, tr(STR_STATS_COMPLETED),
           total.pages, tr(STR_STATS_PAGES), elapsed);
  rowLabels.emplace_back(tr(STR_STATS_OVERALL));
  rowValues.emplace_back(valueBuf);

  for (const auto* book : sorted) {
    formatSeconds(book->activeSeconds, elapsed, sizeof(elapsed));
    if (book->completed) {
      snprintf(valueBuf, sizeof(valueBuf), "%" PRIu32 " %s, %s, %s", book->pagesRead, tr(STR_STATS_PAGES), elapsed,
               tr(STR_STATS_COMPLETED));
    } else {
      snprintf(valueBuf, sizeof(valueBuf), "%" PRIu32 " %s, %s", book->pagesRead, tr(STR_STATS_PAGES), elapsed);
    }
    rowLabels.push_back(book->title.empty() ? fallbackTitleForPath(book->path) : book->title);
    rowValues.emplace_back(valueBuf);
  }

  rows.resize(rowLabels.size());
  for (size_t i = 0; i < rows.size(); ++i) {
    rows[i].label = rowLabels[i].c_str();
    rows[i].value = rowValues[i].c_str();
  }
  UiListActivity::onEnter();
}

void ReadingStatsActivity::activateIndex(int /*index*/) {}

void ReadingStatsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});

  fui::ListProps props;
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
