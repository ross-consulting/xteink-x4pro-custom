#include <gtest/gtest.h>

#include "HalStorage.h"
#include "Txt.h"
#include "util/BookThumb.h"

namespace {

class BookThumbTest : public ::testing::Test {
 protected:
  void SetUp() override { g_fakeThumb.reset(); }
};

TEST_F(BookThumbTest, ResolvesHeightPlaceholderAndReadySkipsGeneration) {
  const std::string pattern = bookthumb::pathPattern("/dune.epub");
  EXPECT_NE(pattern.find("[HEIGHT]"), std::string::npos);

  const std::string resolved = bookthumb::thumbPathFor(pattern, 220);
  EXPECT_EQ(resolved, "/.crosspoint/epub_/dune.epub/thumb_220.bmp");
  EXPECT_FALSE(bookthumb::isReady(pattern, 220));

  g_fakeThumb.files[resolved] = "BMPBYTES";
  EXPECT_TRUE(bookthumb::isReady(pattern, 220));
  EXPECT_EQ(bookthumb::generate("/dune.epub", 220), bookthumb::Result::Ready);
  EXPECT_EQ(g_fakeThumb.epubGenerateCalls, 0);
}

TEST_F(BookThumbTest, LegacyZeroByteMarkerIsDeletedAndRetriedOnce) {
  const std::string pattern = bookthumb::pathPattern("/legacy.epub");
  const std::string resolved = bookthumb::thumbPathFor(pattern, 220);
  g_fakeThumb.files[resolved] = "";  // legacy 0-byte marker without .ncv2 sentinel
  EXPECT_FALSE(bookthumb::isReady(pattern, 220));

  g_fakeThumb.nextEpubResult = true;
  g_fakeThumb.nextEpubWritesNonEmpty = true;
  EXPECT_EQ(bookthumb::generate("/legacy.epub", 220), bookthumb::Result::Ready);
  EXPECT_EQ(g_fakeThumb.epubGenerateCalls, 1);
  EXPECT_TRUE(bookthumb::isReady(pattern, 220));
}

TEST_F(BookThumbTest, NoCoverSentinelPreventsRepeatedReparseWhileFailedRetries) {
  g_fakeThumb.nextEpubResult = false;
  g_fakeThumb.nextEpubWritesEmptyMarker = true;
  EXPECT_EQ(bookthumb::generate("/nocover.epub", 220), bookthumb::Result::NoCover);
  EXPECT_EQ(g_fakeThumb.epubGenerateCalls, 1);

  // Second call hits the .ncv2 sentinel without re-parsing.
  EXPECT_EQ(bookthumb::generate("/nocover.epub", 220), bookthumb::Result::NoCover);
  EXPECT_EQ(g_fakeThumb.epubGenerateCalls, 1);

  // Real failure (no marker written) returns Failed and does NOT write sentinel.
  g_fakeThumb.nextEpubWritesEmptyMarker = false;
  EXPECT_EQ(bookthumb::generate("/broken.epub", 220), bookthumb::Result::Failed);
  EXPECT_EQ(bookthumb::generate("/broken.epub", 220), bookthumb::Result::Failed);
  EXPECT_EQ(g_fakeThumb.epubGenerateCalls, 3);
}

TEST_F(BookThumbTest, CoverAddedNextToATextBookLaterIsPickedUp) {
  Txt::companionCover.clear();
  EXPECT_EQ(bookthumb::generate("/notes.txt", 220), bookthumb::Result::NoCover);
  Txt::companionCover = "/notes.jpg";
  EXPECT_EQ(bookthumb::generate("/notes.txt", 220), bookthumb::Result::Ready);
  EXPECT_TRUE(bookthumb::isReady(bookthumb::pathPattern("/notes.txt"), 220));
}

TEST_F(BookThumbTest, XtcRoutesThroughLoadAndGenerateThumb) {
  g_fakeThumb.nextXtcLoadOk = true;
  g_fakeThumb.nextXtcResult = true;
  g_fakeThumb.nextXtcWritesNonEmpty = true;
  EXPECT_EQ(bookthumb::generate("/comic.xtc", 200), bookthumb::Result::Ready);
  EXPECT_EQ(g_fakeThumb.xtcLoadCalls, 1);
  EXPECT_EQ(g_fakeThumb.xtcGenerateCalls, 1);

  g_fakeThumb.nextXtcLoadOk = false;
  EXPECT_EQ(bookthumb::generate("/bad.xtch", 200), bookthumb::Result::Failed);
  EXPECT_EQ(g_fakeThumb.xtcLoadCalls, 2);
  EXPECT_EQ(g_fakeThumb.xtcGenerateCalls, 1);
}

TEST_F(BookThumbTest, FastPatternAndProbeDetectReadyMissingAndSentinel) {
  const std::string epubPat = bookthumb::pathPatternFast("/books/dune.epub", 123456u, 987654u);
  EXPECT_NE(epubPat.find("_123456_987654/thumb_[HEIGHT].bmp"), std::string::npos);

  const std::string xtcPat = bookthumb::pathPatternFast("/books/manga.xtc", 555u, 666u);
  EXPECT_NE(xtcPat.find("/.crosspoint/xtc_"), std::string::npos);

  EXPECT_EQ(bookthumb::probe(epubPat, 220), bookthumb::Probe::Missing);

  const std::string resolved = bookthumb::thumbPathFor(epubPat, 220);
  g_fakeThumb.files[resolved + ".ncv2"] = "";
  EXPECT_EQ(bookthumb::probe(epubPat, 220), bookthumb::Probe::NoCover);

  g_fakeThumb.files[resolved] = "BMPDATA";
  EXPECT_EQ(bookthumb::probe(epubPat, 220), bookthumb::Probe::Ready);
}

}  // namespace
