#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "SeriesOrder.h"

class SeriesActivity final : public UiListActivity {
 public:
  SeriesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  void onEnter() override;

 private:
  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  const char* headerTitle() const override;

  void loadSeries();
  void rebuildRows();

  std::vector<series::Book> books;
  std::vector<size_t> groupStarts;
  std::vector<freeink::ui::ListItem> rows;
  int selectedGroup = -1;
};
