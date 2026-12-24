#pragma once

#include <atomic>
#include <memory>

#include "activities/UiListActivity.h"
#include "util/ReadingDays.h"

// One month of reading days, with the streak and today's time against the daily goal.
class ReadingCalendarActivity final : public UiListActivity {
 public:
  ReadingCalendarActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                          std::shared_ptr<const ReadingDays> days);

  void onEnter() override;

 protected:
  int listCount() const override { return 0; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int) override {}
  bool handleCustomInput() override;
  void navigateButtons() override;
  const char* headerTitle() const override;
  void drawFooter() override;

 private:
  static constexpr freeink::ui::ActionId ACTION_STEP = ACTION_USER;
  static constexpr int MAX_MONTHS_BACK = 23;
  static void stepTrampoline(const freeink::ui::ActionEvent& event, void* user);
  void stepMonth(int newer);

  std::shared_ptr<const ReadingDays> days;
  std::atomic<int> monthsBack{0};
};
