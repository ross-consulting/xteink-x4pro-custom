#define private public
#include <HalDisplay.h>
#undef private
#include <gtest/gtest.h>

#include <random>

namespace {
using Controller = BoardConfig::DisplayController;

class HalDisplayTest : public testing::TestWithParam<Controller> {
 protected:
  void SetUp() override {
    BoardConfig::ACTIVE.displayController = GetParam();
    BoardConfig::ACTIVE.x4Pro = true;
  }
  static bool queues() { return GetParam() != Controller::SSD1677; }
  void draw(const uint8_t value) { hal.clearScreen(value); }
  void expectShown(const uint8_t value) const {
    EXPECT_EQ(sdk.panel[0], value);
    EXPECT_EQ(sdk.wrongBaselines, 0);
  }
  HalDisplay hal;
  EInkDisplay& sdk = hal.einkDisplay;
};

TEST_P(HalDisplayTest, QueuesOnlyAfterAPlainFrame) {
  draw(1);
  hal.displayBufferQueued();
  EXPECT_EQ(sdk.queuedRefreshes, 0);
  draw(2);
  hal.displayBufferQueued();
  EXPECT_EQ(sdk.queuedRefreshes, queues() ? 1 : 0);
  EXPECT_EQ(hal.refreshPending(), queues());
  expectShown(2);
}

TEST_P(HalDisplayTest, BlockingFrameAfterQueuedOnesUsesTheShownFrame) {
  for (uint8_t i = 1; i < 5; ++i) {
    draw(i);
    hal.displayBufferQueued();
  }
  draw(9);
  hal.displayBuffer(HalDisplay::FAST_REFRESH);
  EXPECT_FALSE(sdk.pending);
  expectShown(9);
}

TEST_P(HalDisplayTest, BookPageAfterAMenuKeepsTheNewDrawing) {
  draw(1);
  hal.displayBuffer();
  draw(2);
  hal.displayBufferQueued();
  draw(3);
  hal.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
  EXPECT_EQ(sdk.live[0], 3);
  expectShown(3);
}

TEST_P(HalDisplayTest, OtherBoardsAndInvertedOutputBlock) {
  draw(1);
  hal.displayBuffer();
  hal.setInverted(true);
  hal.displayBufferQueued();
  hal.displayBufferQueued();
  hal.setInverted(false);
  hal.displayBufferQueued();
  BoardConfig::ACTIVE.x4Pro = false;
  hal.displayBufferQueued();
  EXPECT_EQ(sdk.queuedRefreshes, 0);
}

TEST_P(HalDisplayTest, AnyOrderKeepsTheBaseline) {
  std::mt19937 random(7);
  for (int i = 0; i < 20000; ++i) {
    const uint8_t value = static_cast<uint8_t>(random());
    draw(value);
    switch (random() % 9) {
      case 0:
        hal.displayBuffer(HalDisplay::FAST_REFRESH);
        break;
      case 1:
        hal.displayBuffer(HalDisplay::HALF_REFRESH);
        break;
      case 2:
        hal.displayBuffer(HalDisplay::FAST_REFRESH, true);
        break;
      case 3:
        hal.displayWindow(0, 0, 8, 1, false);
        break;
      case 4:
        hal.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
        break;
      case 5:
        // The caller of the shadow-free refresh restores the baseline itself.
        hal.displayBufferAsync(HalDisplay::FAST_REFRESH);
        hal.waitRefreshComplete();
        hal.cleanupGrayscaleBuffers(hal.getFrameBuffer());
        break;
      case 6:
        hal.setInverted(!hal.isInverted());
        hal.displayBufferQueued();
        break;
      default:
        hal.displayBufferQueued();
        break;
    }
    ASSERT_EQ(sdk.live[0], value) << i;
    ASSERT_EQ(sdk.panel[0], value) << i;
    ASSERT_EQ(sdk.wrongBaselines, 0) << i;
  }
  EXPECT_EQ(sdk.queuedRefreshes > 1000, queues());
}

INSTANTIATE_TEST_SUITE_P(Panels, HalDisplayTest,
                         testing::Values(Controller::SSD1677, Controller::UC8179, Controller::UC8279));
}  // namespace
