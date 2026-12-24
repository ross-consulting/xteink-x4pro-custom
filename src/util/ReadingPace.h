#pragma once

#include <algorithm>
#include <cstdint>

// Whole-book progress (basis points) covered by measured page turns, and the time they took.
// Jumps are not in it, so skipping ahead does not make the reader look faster.
struct ReadingPace {
  int32_t progressBp = 0;
  uint32_t seconds = 0;
};

// Estimated reading time to the end of the book; 0 while too little was read to tell.
inline uint32_t secondsLeftInBook(const ReadingPace& pace, const int progressBp) {
  constexpr int32_t MIN_PROGRESS_BP = 50;
  constexpr uint32_t MIN_SECONDS = 300;
  if (pace.progressBp < MIN_PROGRESS_BP || pace.seconds < MIN_SECONDS) return 0;
  const auto left = static_cast<uint64_t>(10000 - std::clamp(progressBp, 0, 10000));
  return static_cast<uint32_t>(
      std::min<uint64_t>(left * pace.seconds / static_cast<uint32_t>(pace.progressBp), UINT32_MAX));
}
