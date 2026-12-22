#pragma once

#include <cstdint>
#include <memory>

#include "BookStatsStore.h"
#include "activities/UiListActivity.h"

class ReadingStatsActivity final : public UiListActivity {
 public:
  explicit ReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;

 protected:
  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  const char* headerTitle() const override;
  void drawFooter() override;

 private:
  std::unique_ptr<uint16_t[]> sortedIndices;
  uint16_t sortedCount = 0;
  uint64_t maxBookSeconds = 1;
  StatTotals cachedTotals{};
  uint64_t cachedWeekSeconds = 0;
};
