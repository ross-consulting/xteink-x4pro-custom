#pragma once

#include <cstdint>

namespace night_schedule {

// What the schedule switches, as stored in CrossPointSettings::nightScheduleMode.
constexpr uint8_t INVERT = 1u << 0;
constexpr uint8_t WARM_LIGHT = 1u << 1;
constexpr uint8_t ALL = INVERT | WARM_LIGHT;

// The night runs from `startHour` up to `endHour` and may pass midnight. Equal hours mean no night.
constexpr bool isNight(const int hour, const int startHour, const int endHour) {
  if (startHour == endHour) return false;
  if (startHour < endHour) return hour >= startHour && hour < endHour;
  return hour >= startHour || hour < endHour;
}

// nightWarmthApplied before any night has used the light.
constexpr uint8_t NO_WARMTH = 255;

// What the schedule reads and writes, as stored in CrossPointSettings.
struct State {
  uint8_t applied = 0;  // bits the running night switched on
  uint8_t inverted = 0;
  uint8_t warmth = 0;
  uint8_t dayWarmth = 0;
  uint8_t nightWarmthApplied = NO_WARMTH;

  constexpr bool operator==(const State&) const = default;
};

// The state after a check. `wanted` holds the bits the schedule asks for now: its mode at night, 0 by day.
// Only a change of those bits or of `nightWarmth` switches anything, so a manual change lasts until then.
constexpr State nextState(State state, uint8_t wanted, const uint8_t nightWarmth, const bool switchOwnsNightMode,
                          const bool hasWarmth) {
  wanted &= ALL;
  // The slide switch's position decides Night Mode when it is bound to it.
  if (switchOwnsNightMode) wanted &= static_cast<uint8_t>(~INVERT);
  if (!hasWarmth) wanted &= static_cast<uint8_t>(~WARM_LIGHT);
  const uint8_t changed = wanted ^ (state.applied & ALL);
  const bool warmNight = (wanted & WARM_LIGHT) != 0;

  if ((changed & INVERT) != 0 && !switchOwnsNightMode) state.inverted = (wanted & INVERT) != 0 ? 1 : 0;
  if ((changed & WARM_LIGHT) != 0) {
    if (warmNight) state.dayWarmth = state.warmth;
    state.warmth = warmNight ? nightWarmth : state.dayWarmth;
  } else if (warmNight && state.nightWarmthApplied != NO_WARMTH && state.nightWarmthApplied != nightWarmth) {
    state.warmth = nightWarmth;  // edited during the night
  }
  if (warmNight) state.nightWarmthApplied = nightWarmth;
  state.applied = wanted;
  return state;
}

}  // namespace night_schedule
