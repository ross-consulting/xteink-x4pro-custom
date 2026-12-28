#pragma once
#include <atomic>
#include <string>

#include "HalStorage.h"

class Epub {
  std::string path;
  std::string cacheDir;

 public:
  Epub(std::string p, std::string c) : path(std::move(p)), cacheDir(std::move(c)) {}
  std::string getThumbBmpPath() const { return cacheDir + "/epub_" + path + "/thumb_[HEIGHT].bmp"; }
  std::string getThumbBmpPath(const int h) const {
    return cacheDir + "/epub_" + path + "/thumb_" + std::to_string(h) + ".bmp";
  }
  void setupCacheDir() const {}
  bool generateThumbBmpFromSource(const int h, const std::atomic<bool>* = nullptr) {
    ++g_fakeThumb.epubGenerateCalls;
    const std::string out = getThumbBmpPath(h);
    if (g_fakeThumb.nextEpubWritesNonEmpty) g_fakeThumb.files[out] = "BMPDATA";
    if (g_fakeThumb.nextEpubWritesEmptyMarker) g_fakeThumb.files[out] = "";
    return g_fakeThumb.nextEpubResult;
  }
};
