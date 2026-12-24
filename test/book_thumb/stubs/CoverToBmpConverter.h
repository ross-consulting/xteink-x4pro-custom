#pragma once
#include <string>

#include "HalStorage.h"

struct CoverToBmpConverter {
  static bool coverFileToBmpFile(const std::string&, const std::string& bmpPath, int) {
    g_fakeThumb.files[bmpPath] = "BMPDATA";
    return true;
  }
};
