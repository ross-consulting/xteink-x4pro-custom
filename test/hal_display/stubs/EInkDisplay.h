#pragma once
#include <BoardConfig.h>

#include <algorithm>
#include <array>
#include <cstdint>

namespace freeink {
enum class GrayscaleMode { Overlay };
enum class GrayscaleBase { None };
enum class GrayscaleEncoding { None };
struct GrayscaleCapabilities {};
}  // namespace freeink

// What the FreeInk facade and the X4 Pro drivers do with the controller's old plane: a fast refresh drives
// only the pixels that differ from it, so it must hold the frame on the panel.
class EInkDisplay {
 public:
  enum RefreshMode { FULL_REFRESH, HALF_REFRESH, FAST_REFRESH };
  static constexpr uint16_t DISPLAY_WIDTH = 32;
  static constexpr uint16_t DISPLAY_HEIGHT = 2;
  static constexpr uint32_t SIZE = DISPLAY_WIDTH / 8 * DISPLAY_HEIGHT;
  using Frame = std::array<uint8_t, SIZE>;

  EInkDisplay(int, int, int, int, int, int) {}

  Frame live{};
  Frame panel{};
  Frame oldPlane{};
  Frame shadow{};
  bool shadowValid = false;
  bool pending = false;
  bool noShadow = false;
  bool inverted = false;
  bool dirty = false;
  bool afterGray = false;  // only a blocking refresh cleans up after a gray page
  int wrongBaselines = 0;
  int blockingRefreshes = 0;
  int queuedRefreshes = 0;

  static bool ssd() { return BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::SSD1677; }
  void start(const RefreshMode mode, const Frame* prev) {
    if (mode == FAST_REFRESH) {
      if (ssd() && prev) oldPlane = *prev;
      if (oldPlane != panel) ++wrongBaselines;
    } else {
      oldPlane = live;
    }
    panel = live;
  }
  void finish() {
    if (!pending) return;
    pending = false;
    if (!ssd()) oldPlane = noShadow ? live : shadow;
  }
  void displayBuffer(RefreshMode mode, bool = false) {
    finish();
    if (dirty && mode == FAST_REFRESH) mode = HALF_REFRESH;
    dirty = false;
    start(mode, nullptr);
    oldPlane = live;
    shadowValid = afterGray = false;
    ++blockingRefreshes;
  }
  void displayBufferAsync(const RefreshMode mode) {
    if (inverted || dirty) return displayBuffer(mode);
    if (afterGray) ++wrongBaselines;
    finish();
    start(mode, shadowValid ? &shadow : nullptr);
    shadow = live;
    shadowValid = pending = true;
    noShadow = false;
    ++queuedRefreshes;
  }
  void displayBufferAsyncNoShadow(const RefreshMode mode) {
    finish();
    start(mode, nullptr);
    shadowValid = false;
    pending = noShadow = true;
  }
  void waitRefreshComplete() { finish(); }
  bool supportsAsyncRefresh() const { return !inverted && !dirty; }
  void cleanupGrayscaleBuffers(const uint8_t* bw) {
    finish();
    std::copy(bw, bw + SIZE, oldPlane.begin());
    if (bw != live.data()) std::copy(bw, bw + SIZE, live.begin());
  }
  void displayWindow(uint16_t, uint16_t, uint16_t, uint16_t, bool) {
    finish();
    start(FAST_REFRESH, nullptr);
    oldPlane = live;
  }
  void displayGrayscaleBase(const RefreshMode mode, bool) {
    finish();
    afterGray = true;
    start(mode, nullptr);
    oldPlane = live;
  }
  bool displayGrayscaleBase(freeink::GrayscaleMode, const RefreshMode mode, const bool off) {
    displayGrayscaleBase(mode, off);
    return true;
  }
  void setInverted(const bool value) {
    if (value == inverted) return;
    finish();
    inverted = value;
    dirty = true;
    shadowValid = false;
  }
  bool isInverted() const { return inverted; }
  uint8_t* getFrameBuffer() { return live.data(); }
  uint8_t* getFrameBuffer() const { return const_cast<uint8_t*>(live.data()); }
  uint32_t getBufferSize() const { return SIZE; }

  void begin() {}
  void setDisplayX3() {}
  void skipInitialResync() {}
  void requestResync(int = 0) {}
  void clearScreen(const uint8_t color) const { std::fill_n(getFrameBuffer(), SIZE, color); }
  void drawImage(const uint8_t*, uint16_t, uint16_t, uint16_t, uint16_t, bool) const {}
  const char* getControllerName() const { return nullptr; }
  const char* getPanelName() const { return nullptr; }
  void setReaderRefresh(bool) {}
  void setOverlayFullTone(bool) {}
  bool displayRetainedGrayscaleOverlay(uint16_t, uint16_t, uint16_t, uint16_t, bool) { return false; }
  void imageGrayLevels(uint8_t*) const {}
  void refreshVcom() {}
  freeink::GrayscaleCapabilities grayscaleCapabilities(freeink::GrayscaleMode) const { return {}; }
  void deepSleep() { finish(); }
  void controllerIdle() { finish(); }
  uint8_t* lendBuildStorage(uint32_t*) {
    finish();
    return live.data();
  }
  void returnBuildStorage() { live.fill(0xFF); }
  void preconditionGrayscale() {}
  void preconditionGrayscale(uint16_t, uint16_t, uint16_t, uint16_t) {}
  void copyGrayscaleLsbBuffers(const uint8_t*) {}
  void copyGrayscaleMsbBuffers(const uint8_t*) {}
  void displayGrayBuffer(bool) {}
  void setRefreshIdleHook(void (*)(void*), void*) {}
  bool isRefreshPending() const { return pending; }
  bool refreshBusy() { return pending; }
  enum GrayPlane { GRAY_PLANE_LSB, GRAY_PLANE_MSB };
  void writeGrayscalePlaneStrip(GrayPlane, const uint8_t*, uint16_t, uint16_t) {}
  uint16_t getDisplayWidth() const { return DISPLAY_WIDTH; }
  uint16_t getDisplayHeight() const { return DISPLAY_HEIGHT; }
  uint16_t getDisplayWidthBytes() const { return DISPLAY_WIDTH / 8; }
};
