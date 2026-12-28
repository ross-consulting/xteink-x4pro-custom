#include <CoverToBmpConverter.h>
#include <GifToBmpConverter.h>
#include <HalStorage.h>
#include <JpegToBmpConverter.h>
#include <PngToBmpConverter.h>
#include <gtest/gtest.h>

#include <string>

// The fake converters record the request and write a fixed output, so these tests cover only the file handling.
namespace {
const std::string BMP = "/cache/cover.bmp";
const std::string TEMP = BMP + ".tmp";

std::string request;
bool converterResult;
bool finalNameDuringConversion;

bool fakeConvert(const std::string& description, Print& out) {
  request = description;
  constexpr uint8_t bytes[] = {'d', 'o', 'n', 'e'};
  const bool written = out.write(bytes, sizeof(bytes)) == sizeof(bytes);
  finalNameDuringConversion = Storage.exists(BMP.c_str());
  return written && converterResult;
}

std::string coverRequest(const char* format, bool crop, bool originalThresholds) {
  return std::string(format) + (crop ? " crop" : " fit") + (originalThresholds ? " original" : "");
}

std::string thumbRequest(const char* format, int width, int height) {
  return std::string(format) + " " + std::to_string(width) + "x" + std::to_string(height);
}

class CoverImageTest : public ::testing::TestWithParam<const char*> {
 protected:
  void SetUp() override {
    fake::files.clear();
    fake::failClose = fake::failRename = false;
    fake::writeLimit = SIZE_MAX;
    request.clear();
    converterResult = true;
    finalNameDuringConversion = false;
    fake::files[source] = "image";
  }
  std::string source = std::string("/books/cover.") + GetParam();
};
}  // namespace

bool JpegToBmpConverter::jpegFileToBmpStream(ImageSource, Print& out, bool crop, bool originalThresholds) {
  return fakeConvert(coverRequest("jpg", crop, originalThresholds), out);
}
bool JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(ImageSource, Print& out, int width, int height) {
  return fakeConvert(thumbRequest("jpg", width, height), out);
}
bool PngToBmpConverter::pngFileToBmpStream(ImageSource, Print& out, bool crop, bool originalThresholds) {
  return fakeConvert(coverRequest("png", crop, originalThresholds), out);
}
bool PngToBmpConverter::pngFileTo1BitBmpStreamWithSize(ImageSource, Print& out, int width, int height) {
  return fakeConvert(thumbRequest("png", width, height), out);
}
bool GifToBmpConverter::gifFileToBmpStream(ImageSource, Print& out, bool crop, bool originalThresholds) {
  return fakeConvert(coverRequest("gif", crop, originalThresholds), out);
}
bool GifToBmpConverter::gifFileTo1BitBmpStreamWithSize(ImageSource, Print& out, int width, int height) {
  return fakeConvert(thumbRequest("gif", width, height), out);
}

TEST_P(CoverImageTest, PublishesOnlyTheFinishedFile) {
  fake::files[TEMP] = "left by an interrupted run";
  ASSERT_TRUE(CoverToBmpConverter::coverFileToBmpFile(source, BMP, 0, true, true));
  EXPECT_EQ(request, coverRequest(GetParam(), true, true));
  EXPECT_FALSE(finalNameDuringConversion);
  EXPECT_EQ(fake::files[BMP], "done");
  EXPECT_FALSE(Storage.exists(TEMP.c_str()));
  EXPECT_EQ(fake::files[source], "image");
}

TEST_P(CoverImageTest, ThumbnailUsesThreeFifthsWidth) {
  ASSERT_TRUE(CoverToBmpConverter::coverFileToBmpFile(source, BMP, 226));
  EXPECT_EQ(request, thumbRequest(GetParam(), 135, 226));
}

TEST_P(CoverImageTest, FailureLeavesNoOutput) {
  const auto expectNoOutput = [&](const char* reason) {
    EXPECT_FALSE(CoverToBmpConverter::coverFileToBmpFile(source, BMP)) << reason;
    EXPECT_EQ(fake::files.size(), 1u) << reason;
    EXPECT_TRUE(Storage.exists(source.c_str())) << reason;
  };
  converterResult = false;
  expectNoOutput("conversion");
  converterResult = true;
  fake::writeLimit = 2;
  expectNoOutput("short write");
  fake::writeLimit = SIZE_MAX;
  fake::failClose = true;
  expectNoOutput("close");
  fake::failClose = false;
  fake::failRename = true;
  expectNoOutput("rename");
}

TEST_P(CoverImageTest, CancelledConversionLeavesNoOutput) {
  const std::atomic<bool> cancel{true};
  EXPECT_FALSE(CoverToBmpConverter::coverFileToBmpFile(source, BMP, 226, false, false, &cancel));
  EXPECT_EQ(fake::files.size(), 1u);
}

INSTANTIATE_TEST_SUITE_P(Formats, CoverImageTest, ::testing::Values("jpg", "png", "gif"));

TEST(CoverImage, CopiesBmpThroughTheTemporaryFile) {
  fake::files.clear();
  fake::failClose = fake::failRename = false;
  fake::files["/books/cover.bmp"] = std::string(300, 'x');

  fake::writeLimit = 200;
  EXPECT_FALSE(CoverToBmpConverter::coverFileToBmpFile("/books/cover.bmp", BMP));
  EXPECT_EQ(fake::files.size(), 1u);

  fake::writeLimit = SIZE_MAX;
  EXPECT_TRUE(CoverToBmpConverter::coverFileToBmpFile("/books/cover.bmp", BMP));
  EXPECT_EQ(fake::files[BMP], std::string(300, 'x'));
  EXPECT_FALSE(Storage.exists(TEMP.c_str()));
}

TEST(CoverImage, ConvertsFromMemory) {
  fake::files.clear();
  fake::failClose = fake::failRename = false;
  fake::writeLimit = SIZE_MAX;
  const std::string image(300, 'x');
  const ImageSource source(reinterpret_cast<const uint8_t*>(image.data()), image.size());
  ASSERT_TRUE(CoverToBmpConverter::coverToBmpFile(source, "OEBPS/cover.bmp", BMP));
  EXPECT_EQ(fake::files[BMP], image);

  converterResult = true;
  fake::files.clear();
  ASSERT_TRUE(CoverToBmpConverter::coverToBmpFile(source, "OEBPS/cover.jpg", BMP, 226));
  EXPECT_EQ(request, thumbRequest("jpg", 135, 226));

  fake::files.clear();
  EXPECT_FALSE(CoverToBmpConverter::coverToBmpFile(source, "OEBPS/cover.svg", BMP));
  EXPECT_TRUE(fake::files.empty());
}

TEST(CoverImage, MemorySourceStaysInsideItsData) {
  const uint8_t bytes[] = {1, 2, 3, 4, 5};
  ImageSource source(bytes, sizeof(bytes));
  uint8_t out[8] = {};
  EXPECT_TRUE(source.seekCur(3));
  EXPECT_FALSE(source.seekCur(3));
  EXPECT_FALSE(source.seekCur(SIZE_MAX));
  EXPECT_EQ(source.read(out, sizeof(out)), 2);
  EXPECT_EQ(out[0], 4);
  EXPECT_EQ(source.read(out, sizeof(out)), 0);
  EXPECT_FALSE(source.seek(6));
  EXPECT_TRUE(source.seek(0));
  EXPECT_EQ(source.read(out, 1), 1);
  EXPECT_EQ(out[0], 1);
}
