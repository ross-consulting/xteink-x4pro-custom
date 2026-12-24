#pragma once

#include <cstdint>
#include <memory>

#include "BookStatsStore.h"
#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"
#include "util/ReadingDays.h"

class ReadingStatsActivity final : public UiListActivity {
 public:
  explicit ReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void render(RenderLock&& lock) override;

 protected:
  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  const char* headerTitle() const override;
  void drawFooter() override;

 private:
  // Row 0 opens the calendar; the books follow.
  static constexpr int FIRST_BOOK_ROW = 1;
  const BookStat* bookAt(int row) const;
  void drawCalendarRow(UiScreen& screen, const freeink::ui::Rect& rowRect, const freeink::ui::BoxStyle& style);

  OptionPopup optionPopup;
  std::shared_ptr<ReadingDays> days;
  std::unique_ptr<uint16_t[]> sortedIndices;
  uint16_t sortedCount = 0;
  uint64_t maxBookSeconds = 1;
  StatTotals cachedTotals{};
  uint64_t cachedWeekSeconds = 0;
};
