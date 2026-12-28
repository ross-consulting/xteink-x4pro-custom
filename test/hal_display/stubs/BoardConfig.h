#pragma once
#include <cstdint>
namespace BoardConfig {
enum class DisplayController : uint8_t { SSD1677, UC8179, UC8279 };
struct Active {
  DisplayController displayController = DisplayController::SSD1677;
  bool x4Pro = true;
};
inline Active ACTIVE;
inline bool isX4Pro() { return ACTIVE.x4Pro; }
inline bool isX4Classic() { return false; }
inline bool isEegoA4() { return false; }
}  // namespace BoardConfig
#define EPD_SCLK 0
#define EPD_MOSI 0
#define EPD_CS 0
#define EPD_DC 0
#define EPD_RST 0
#define EPD_BUSY 0
