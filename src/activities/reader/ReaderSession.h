#pragma once

#include <cstdint>

#include "util/ReadingPace.h"

// Fixed-scalar active-reading summary. The owner reports turn outcomes before
// render and completed pages after render; no allocation or I/O occurs here.
class ReaderSession {
 public:
  void noteTurn(bool forward, bool succeeded);
  // epochFromChip: sessionEpoch came from the clock chip rather than the trusted clock.
  void onRenderComplete(uint32_t monotonicMs, int64_t sessionEpoch, bool epochFromChip, int progressBp);
  // Call as the end screen comes up, before anyone can leave it. Adds the last page's time and says
  // whether the book was finished: by a forward turn, after enough reading with `earlierSeconds`.
  bool reachEnd(uint32_t monotonicMs, int64_t sessionEpoch, bool epochFromChip, int progressBp,
                uint64_t earlierSeconds);
  void reset();
  // The next render shows the result of a successful forward page turn.
  bool forwardTurnPending() const { return pendingForward && hasAnchor; }

  bool isEmitWorthy() const { return startEpoch > 0 && duration >= 10 && endTime() > startEpoch; }
  int64_t startTime() const { return startEpoch; }
  bool startFromChip() const { return startChip; }
  int64_t endTime() const { return startEpoch > 0 ? startEpoch + duration : 0; }
  uint32_t durationSeconds() const { return duration; }
  uint32_t activeSeconds() const { return activeSecs; }
  const ReadingPace& pace() const { return measuredPace; }
  uint16_t startProgressBp() const { return startProgress; }
  // The furthest page read.
  uint16_t endProgressBp() const { return endProgress; }
  // Where reading stopped; also measured without a clock.
  uint16_t lastProgressBp() const { return lastProgress; }

 private:
  static uint16_t clampProgress(int progressBp);

  int64_t anchorEpoch = 0;
  int64_t startEpoch = 0;
  uint32_t anchorMs = 0;
  uint32_t duration = 0;
  uint32_t activeSecs = 0;
  ReadingPace measuredPace;
  uint16_t anchorProgress = 0;
  uint16_t startProgress = 0;
  uint16_t endProgress = 0;
  uint16_t lastProgress = 0;
  bool anchorChip = false;
  bool startChip = false;
  bool hasAnchor = false;
  bool pendingForward = false;
};
