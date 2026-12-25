#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

struct FakeCard {
  std::map<std::string, std::vector<uint8_t>> files;
  size_t freeBytes = SIZE_MAX;
  bool closeOk = true;
};

inline FakeCard g_card;

class HalFile {
  friend class FakeStorage;

  std::string path;
  size_t pos = 0;
  bool opened = false;
  bool writing = false;

  std::vector<uint8_t>& data() const { return g_card.files[path]; }

 public:
  bool isOpen() const { return opened; }
  uint64_t fileSize64() const { return data().size(); }
  int available() const { return static_cast<int>(data().size() - pos); }
  bool seek(const uint64_t offset) { return seek64(offset); }
  bool seek64(const uint64_t offset) {
    if (offset > data().size()) return false;
    pos = static_cast<size_t>(offset);
    return true;
  }
  int read(void* dst, const size_t len) {
    const size_t count = std::min(len, data().size() - pos);
    if (count > 0) std::memcpy(dst, data().data() + pos, count);
    pos += count;
    return static_cast<int>(count);
  }
  size_t write(const uint8_t* src, const size_t len) {
    const size_t count = std::min(len, g_card.freeBytes);
    data().insert(data().end(), src, src + count);
    g_card.freeBytes -= count;
    return count;
  }
  bool close() {
    opened = false;
    return !writing || g_card.closeOk;
  }
};

class FakeStorage {
  static void openAt(const std::string& path, HalFile& file, const bool writing) {
    file.path = path;
    file.pos = 0;
    file.opened = true;
    file.writing = writing;
  }

 public:
  bool exists(const char* path) const { return g_card.files.count(path) > 0; }
  bool mkdir(const char*) { return true; }
  bool remove(const char* path) { return g_card.files.erase(path) > 0; }
  // Like FAT, refuses to replace a file.
  bool rename(const char* from, const char* to) {
    if (!exists(from) || exists(to)) return false;
    g_card.files[to] = g_card.files[from];
    return remove(from);
  }
  bool openFileForRead(const char*, const std::string& path, HalFile& file) {
    if (!exists(path.c_str())) return false;
    openAt(path, file, false);
    return true;
  }
  bool openFileForWrite(const char*, const std::string& path, HalFile& file) {
    g_card.files[path].clear();
    openAt(path, file, true);
    return true;
  }
};

inline FakeStorage Storage;
