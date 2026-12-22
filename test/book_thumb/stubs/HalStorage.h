#pragma once

#include <cstdint>
#include <map>
#include <string>

#ifndef O_WRONLY
#define O_WRONLY 1
#endif
#ifndef O_CREAT
#define O_CREAT 2
#endif

struct FakeThumbState {
  std::map<std::string, std::string> files;
  int epubGenerateCalls = 0;
  int xtcLoadCalls = 0;
  int xtcGenerateCalls = 0;
  bool nextEpubResult = false;
  bool nextEpubWritesNonEmpty = false;
  bool nextEpubWritesEmptyMarker = false;
  bool nextXtcLoadOk = true;
  bool nextXtcResult = false;
  bool nextXtcWritesNonEmpty = false;

  void reset() {
    files.clear();
    epubGenerateCalls = 0;
    xtcLoadCalls = 0;
    xtcGenerateCalls = 0;
    nextEpubResult = false;
    nextEpubWritesNonEmpty = false;
    nextEpubWritesEmptyMarker = false;
    nextXtcLoadOk = true;
    nextXtcResult = false;
    nextXtcWritesNonEmpty = false;
  }
};

inline FakeThumbState g_fakeThumb;

class HalFile {
  bool opened = false;
  size_t len = 0;

 public:
  HalFile() = default;
  HalFile(const bool o, const size_t l) : opened(o), len(l) {}
  explicit operator bool() const { return opened; }
  size_t fileSize() const { return len; }
  void close() { opened = false; }
};

class FakeStorage {
 public:
  bool exists(const char* path) const { return path && g_fakeThumb.files.count(path) > 0; }
  bool openFileForRead(const char*, const char* path, HalFile& out) const {
    if (!path) return false;
    auto it = g_fakeThumb.files.find(path);
    if (it == g_fakeThumb.files.end()) return false;
    out = HalFile(true, it->second.size());
    return true;
  }
  HalFile open(const char* path, int) {
    if (!path) return HalFile{};
    g_fakeThumb.files[path] = "";
    return HalFile(true, 0);
  }
  bool remove(const char* path) { return path && g_fakeThumb.files.erase(path) > 0; }
};

inline FakeStorage Storage;
