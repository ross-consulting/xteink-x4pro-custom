#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "BookStatsStore.h"
#include "components/UITheme.h"

struct BookStatDisplay {
  std::string title;
  std::string author;
  uint32_t pagesRead;
  uint64_t activeSeconds;
  int64_t lastReadTimestamp;
};

class ReadingStatsActivity final : public UiListActivity {
 public:
  explicit ReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;

 private:
  int listCount() const override;
  void buildScreen(UiScreen& screen) override;

  std::vector<freeink::ui::ListItem> rows;
  std::vector<std::string> rowLabels;
  std::vector<std::string> rowValues;
};
