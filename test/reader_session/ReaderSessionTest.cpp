#include <gtest/gtest.h>

#include "ReaderSession.h"

namespace {

TEST(ReaderSession, UsesOnlyBoundedScalarState) { EXPECT_LE(sizeof(ReaderSession), 48u); }

void anchor(ReaderSession& session, uint32_t ms, int64_t epoch, int progress, bool fromChip = false) {
  session.onRenderComplete(ms, epoch, fromChip, progress);
}

void turnAndRender(ReaderSession& session, bool forward, bool succeeded, uint32_t ms, int64_t epoch, int progress) {
  session.noteTurn(forward, succeeded);
  session.onRenderComplete(ms, epoch, false, progress);
}

TEST(ReaderSession, IgnoresDwellsUnderTwoSeconds) {
  ReaderSession session;
  anchor(session, 1000, 100, 1000);
  turnAndRender(session, true, true, 2999, 102, 1100);

  EXPECT_EQ(session.durationSeconds(), 0u);
  EXPECT_FALSE(session.isEmitWorthy());
}

TEST(ReaderSession, AccumulatesSuccessfulForwardDwellsAndCompactsEndTime) {
  ReaderSession session;
  anchor(session, 1000, 100, 1000);
  turnAndRender(session, true, true, 6000, 105, 1100);
  turnAndRender(session, true, true, 13000, 112, 1200);

  EXPECT_EQ(session.startTime(), 100);
  EXPECT_EQ(session.durationSeconds(), 12u);
  EXPECT_EQ(session.endTime(), 112);
  EXPECT_EQ(session.endTime(), session.startTime() + session.durationSeconds());
  EXPECT_EQ(session.startProgressBp(), 1000);
  EXPECT_EQ(session.endProgressBp(), 1200);
  EXPECT_TRUE(session.isEmitWorthy());
}

TEST(ReaderSession, ExcludesBackwardSkipAndFailedTurns) {
  ReaderSession session;
  anchor(session, 1000, 100, 1000);
  turnAndRender(session, false, true, 11000, 110, 900);
  turnAndRender(session, true, false, 21000, 120, 1100);
  session.noteTurn(false, false);  // owner uses this signal for skips
  session.onRenderComplete(31000, 130, false, 2000);

  EXPECT_EQ(session.durationSeconds(), 0u);
}

TEST(ReaderSession, CapsOneDwellAtThirtyMinutes) {
  ReaderSession session;
  anchor(session, 1000, 100, 1000);
  turnAndRender(session, true, true, 3601000, 3700, 2000);

  EXPECT_EQ(session.durationSeconds(), 1800u);
  EXPECT_EQ(session.endTime(), 1900);
}

TEST(ReaderSession, KeepsFirstEpochAndProgressAcrossContributions) {
  ReaderSession session;
  anchor(session, 1000, 1000, 3000);
  turnAndRender(session, true, true, 5000, 1004, 3100);
  turnAndRender(session, true, true, 11000, 1010, 3300);

  EXPECT_EQ(session.startTime(), 1000);
  EXPECT_EQ(session.startProgressBp(), 3000);
  EXPECT_EQ(session.endProgressBp(), 3300);
  EXPECT_EQ(session.durationSeconds(), 10u);
}

TEST(ReaderSession, KeepsTheClockSourceOfTheStart) {
  ReaderSession session;
  anchor(session, 1000, 1000, 3000, true);
  turnAndRender(session, true, true, 5000, 1004, 3100);
  turnAndRender(session, true, true, 11000, 1010, 3300);
  EXPECT_EQ(session.startTime(), 1000);
  EXPECT_TRUE(session.startFromChip());

  session.reset();
  EXPECT_FALSE(session.startFromChip());
  anchor(session, 1000, 1000, 3000);
  turnAndRender(session, true, true, 5000, 1004, 3100);
  EXPECT_FALSE(session.startFromChip());
}

TEST(ReaderSession, ClampsProgressRangeAndMonotonicEnd) {
  ReaderSession session;
  anchor(session, 1000, 100, -50);
  turnAndRender(session, true, true, 7000, 106, 12000);
  turnAndRender(session, true, true, 13000, 112, 5000);

  EXPECT_EQ(session.startProgressBp(), 0);
  EXPECT_EQ(session.endProgressBp(), 10000);
}

TEST(ReaderSession, LastProgressFollowsTheReaderBackFromAJump) {
  ReaderSession session;
  anchor(session, 1000, 100, 1000);
  turnAndRender(session, true, true, 11000, 110, 1100);
  turnAndRender(session, false, true, 12000, 111, 9500);
  turnAndRender(session, true, true, 15000, 114, 9510);
  turnAndRender(session, false, true, 16000, 115, 1100);
  turnAndRender(session, true, true, 26000, 125, 1200);

  EXPECT_EQ(session.endProgressBp(), 9510);
  EXPECT_EQ(session.lastProgressBp(), 1200);

  session.reset();
  EXPECT_EQ(session.lastProgressBp(), 0);
}

TEST(ReaderSession, LastProgressNeedsNoClock) {
  ReaderSession session;
  anchor(session, 1000, 0, 1000);
  turnAndRender(session, true, true, 11000, 0, 1100);

  EXPECT_EQ(session.endProgressBp(), 0);
  EXPECT_EQ(session.lastProgressBp(), 1100);
}

TEST(ReaderSession, LastPageCountsTowardsFinishing) {
  ReaderSession session;
  anchor(session, 1000, 100, 9900);
  session.noteTurn(true, true);
  EXPECT_TRUE(session.reachEnd(61000, 160, false, 10000, 0));
  EXPECT_EQ(session.activeSeconds(), 60u);
  // A repaint of the end screen finishes nothing again and adds no time.
  EXPECT_FALSE(session.reachEnd(200000, 300, false, 10000, 0));
  EXPECT_EQ(session.activeSeconds(), 60u);
}

TEST(ReaderSession, FinishingNeedsAForwardTurnAndAMinuteInTheBook) {
  ReaderSession brief;
  anchor(brief, 1000, 100, 9900);
  brief.noteTurn(true, true);
  EXPECT_FALSE(brief.reachEnd(60000, 159, false, 10000, 0));

  ReaderSession readBefore;
  anchor(readBefore, 1000, 100, 9900);
  readBefore.noteTurn(true, true);
  EXPECT_TRUE(readBefore.reachEnd(60000, 159, false, 10000, 1));

  ReaderSession jumped;
  anchor(jumped, 1000, 100, 9900);
  EXPECT_FALSE(jumped.reachEnd(61000, 160, false, 10000, 5000));
}

TEST(ReaderSession, RequiresTenSecondsAndTrustedStart) {
  ReaderSession session;
  anchor(session, 1000, 0, 1000);
  turnAndRender(session, true, true, 11000, 10, 1100);
  EXPECT_EQ(session.durationSeconds(), 0u);

  turnAndRender(session, true, true, 20000, 19, 1200);
  EXPECT_EQ(session.durationSeconds(), 9u);
  EXPECT_FALSE(session.isEmitWorthy());

  turnAndRender(session, true, true, 22000, 21, 1300);
  EXPECT_EQ(session.durationSeconds(), 11u);
  EXPECT_TRUE(session.isEmitWorthy());
  EXPECT_GT(session.endTime(), session.startTime());
}

TEST(ReaderSession, ActiveSecondsAccumulatesWithoutWallClock) {
  ReaderSession session;
  anchor(session, 1000, 0, 1000);
  turnAndRender(session, true, true, 7000, 0, 1100);
  turnAndRender(session, true, true, 13000, 0, 1200);

  EXPECT_EQ(session.activeSeconds(), 12u);
  EXPECT_EQ(session.durationSeconds(), 0u);
  EXPECT_FALSE(session.isEmitWorthy());
}

TEST(ReaderSession, ResetClearsSummaryAnchorAndPendingTurn) {
  ReaderSession session;
  anchor(session, 1000, 100, 1000);
  session.noteTurn(true, true);
  session.reset();
  session.onRenderComplete(12000, 111, false, 2000);

  EXPECT_EQ(session.startTime(), 0);
  EXPECT_EQ(session.durationSeconds(), 0u);
  EXPECT_EQ(session.startProgressBp(), 0);
  EXPECT_EQ(session.endProgressBp(), 0);
  EXPECT_FALSE(session.isEmitWorthy());
}

TEST(ReaderSession, MonotonicElapsedHandlesMillisWrap) {
  ReaderSession session;
  anchor(session, 0xfffffc18u, 100, 1000);
  turnAndRender(session, true, true, 4000u, 105, 1100);

  EXPECT_EQ(session.durationSeconds(), 5u);
}

TEST(ReaderSession, PaceCoversTurnedPagesButNotJumpsOrIdlePages) {
  ReaderSession session;
  anchor(session, 0, 100, 1000);
  turnAndRender(session, true, true, 60000, 160, 1100);
  session.noteTurn(false, true);  // a jump ahead
  session.onRenderComplete(70000, 170, false, 8000);
  turnAndRender(session, true, true, 130000, 230, 8100);
  turnAndRender(session, true, true, 1130000, 1230, 8200);  // left open for 1000 s

  EXPECT_EQ(session.pace().progressBp, 200);
  EXPECT_EQ(session.pace().seconds, 120u);
}

TEST(ReaderSession, OnlyAForwardTurnIsPending) {
  ReaderSession session;
  session.noteTurn(true, true);
  EXPECT_FALSE(session.forwardTurnPending());
  anchor(session, 0, 100, 1000);
  EXPECT_FALSE(session.forwardTurnPending());
  session.noteTurn(false, true);
  EXPECT_FALSE(session.forwardTurnPending());
  session.noteTurn(true, true);
  EXPECT_TRUE(session.forwardTurnPending());
}

TEST(ReadingPace, EstimatesTimeLeftOnceEnoughWasRead) {
  EXPECT_EQ(secondsLeftInBook({1000, 3600}, 5000), 18000u);
  EXPECT_EQ(secondsLeftInBook({1000, 3600}, 10000), 0u);
  EXPECT_EQ(secondsLeftInBook({49, 3600}, 5000), 0u);
  EXPECT_EQ(secondsLeftInBook({1000, 299}, 5000), 0u);
  EXPECT_EQ(secondsLeftInBook({-100, 3600}, 5000), 0u);
}

}  // namespace
