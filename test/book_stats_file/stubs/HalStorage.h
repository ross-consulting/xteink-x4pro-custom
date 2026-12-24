#pragma once
#include <Arduino.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>

namespace fake {
inline std::map<std::string, std::string> files;
inline int readsBeforeFailure = -1;
inline bool cardGone = false;
}  // namespace fake

class HalFile {
 public:
  std::string bytes;
  size_t pos = 0;
  size_t fileSize() const { return bytes.size(); }
  int read(void* out, const size_t count) {
    if (fake::readsBeforeFailure == 0) return -1;
    if (fake::readsBeforeFailure > 0) --fake::readsBeforeFailure;
    const size_t got = std::min(count, bytes.size() - pos);
    std::memcpy(out, bytes.data() + pos, got);
    pos += got;
    return static_cast<int>(got);
  }
  void close() {}
};

// readFile()'s size limit and writeFile()'s recovery of a left-over backup follow SDCardManager.
class HalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage instance;
    return instance;
  }
  bool mkdir(const char*) { return true; }
  bool exists(const char* path) const { return !fake::cardGone && fake::files.count(path) != 0; }
  bool rename(const char* from, const char* to) {
    if (!exists(from) || exists(to)) return false;
    fake::files[to] = fake::files[from];
    fake::files.erase(from);
    return true;
  }
  String readFile(const char* path) {
    const auto it = fake::files.find(path);
    return it == fake::files.end() || it->second.size() > 50000 ? String() : String(it->second.c_str());
  }
  bool writeFile(const char* path, const String& content) {
    const std::string backup = std::string(path) + ".bak";
    if (exists(backup.c_str())) {
      fake::files.erase(path);
      rename(backup.c_str(), path);
    }
    fake::files[path] = content.c_str();
    return true;
  }
  bool openFileForRead(const char*, const std::string& path, HalFile& file) {
    if (!exists(path.c_str())) return false;
    file = HalFile{fake::files[path]};
    return true;
  }
};
#define Storage HalStorage::getInstance()
