#pragma once
#include <atomic>
#include <string>

#include "HalStorage.h"

struct CoverToBmpConverter {
  static bool coverFileToBmpFile(const std::string&, const std::string& bmpPath, int, bool = false, bool = false,
                                 const std::atomic<bool>* = nullptr) {
    g_fakeThumb.files[bmpPath] = "BMPDATA";
    return true;
  }
};
