#pragma once
#include <string>

#include "HalStorage.h"

class Xtc {
  std::string path;
  std::string cacheDir;

 public:
  Xtc(std::string p, std::string c) : path(std::move(p)), cacheDir(std::move(c)) {}
  std::string getThumbBmpPath() const { return cacheDir + "/xtc_" + path + "/thumb_[HEIGHT].bmp"; }
  std::string getThumbBmpPath(const int h) const {
    return cacheDir + "/xtc_" + path + "/thumb_" + std::to_string(h) + ".bmp";
  }
  bool load() {
    ++g_fakeThumb.xtcLoadCalls;
    return g_fakeThumb.nextXtcLoadOk;
  }
  bool generateThumbBmp(const int h) {
    ++g_fakeThumb.xtcGenerateCalls;
    const std::string out = getThumbBmpPath(h);
    if (g_fakeThumb.nextXtcWritesNonEmpty) g_fakeThumb.files[out] = "XTCBMP";
    return g_fakeThumb.nextXtcResult;
  }
};
