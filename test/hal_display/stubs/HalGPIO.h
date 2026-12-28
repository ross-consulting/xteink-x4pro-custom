#pragma once
#include <BoardConfig.h>
struct HalGPIO {
  enum class WakeupReason { PowerButton, AfterFlash, Other, None };
  bool deviceIsX3() const { return false; }
  WakeupReason getWakeupReason() const { return WakeupReason::None; }
};
inline HalGPIO gpio;
