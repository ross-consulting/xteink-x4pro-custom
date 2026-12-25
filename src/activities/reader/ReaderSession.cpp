#include "ReaderSession.h"

#include <algorithm>

namespace {
constexpr uint32_t MIN_DWELL_SECONDS = 2;
constexpr uint32_t MAX_DWELL_SECONDS = 1800;
// A page left open longer than this says nothing about reading speed.
constexpr uint32_t MAX_PACE_DWELL_SECONDS = 600;
// Less reading than this in the whole book is browsing, not finishing it.
constexpr uint64_t MIN_FINISH_SECONDS = 60;
}  // namespace

uint16_t ReaderSession::clampProgress(const int progressBp) {
  return static_cast<uint16_t>(std::clamp(progressBp, 0, 10000));
}

void ReaderSession::noteTurn(const bool forward, const bool succeeded) { pendingForward = forward && succeeded; }

void ReaderSession::onRenderComplete(const uint32_t monotonicMs, const int64_t sessionEpoch, const bool epochFromChip,
                                     const int progressBp) {
  const uint16_t progress = clampProgress(progressBp);
  if (pendingForward && hasAnchor) {
    const uint32_t elapsedSeconds = (monotonicMs - anchorMs) / 1000;
    if (elapsedSeconds >= MIN_DWELL_SECONDS) {
      const uint32_t contribution = std::min(elapsedSeconds, MAX_DWELL_SECONDS);
      activeSecs += contribution;
      lastProgress = progress;
      if (elapsedSeconds <= MAX_PACE_DWELL_SECONDS) {
        measuredPace.progressBp += static_cast<int32_t>(progress) - anchorProgress;
        measuredPace.seconds += elapsedSeconds;
      }
      if (anchorEpoch > 0) {
        if (duration == 0) {
          startEpoch = anchorEpoch;
          startChip = anchorChip;
          startProgress = anchorProgress;
          endProgress = anchorProgress;
        }
        duration += contribution;
        endProgress = std::max(endProgress, progress);
      }
    }
  }

  anchorMs = monotonicMs;
  anchorEpoch = sessionEpoch;
  anchorChip = epochFromChip;
  anchorProgress = progress;
  hasAnchor = true;
  pendingForward = false;
}

bool ReaderSession::reachEnd(const uint32_t monotonicMs, const int64_t sessionEpoch, const bool epochFromChip,
                             const int progressBp, const uint64_t earlierSeconds) {
  const bool turnedLastPage = forwardTurnPending();
  onRenderComplete(monotonicMs, sessionEpoch, epochFromChip, progressBp);
  return turnedLastPage && activeSecs + earlierSeconds >= MIN_FINISH_SECONDS;
}

void ReaderSession::reset() {
  anchorMs = 0;
  anchorEpoch = 0;
  startEpoch = 0;
  anchorChip = false;
  startChip = false;
  duration = 0;
  activeSecs = 0;
  measuredPace = {};
  anchorProgress = 0;
  startProgress = 0;
  endProgress = 0;
  lastProgress = 0;
  hasAnchor = false;
  pendingForward = false;
}
