#pragma once
#include <string>
namespace FsHelpers {
inline bool endsWith(const std::string& s, const char* suf) {
  const std::string t(suf);
  return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}
inline bool hasReflowableBookExtension(const std::string& p) {
  return endsWith(p, ".epub") || endsWith(p, ".txt") || endsWith(p, ".md");
}
inline bool hasXtcExtension(const std::string& p) { return endsWith(p, ".xtc") || endsWith(p, ".xtch"); }
}  // namespace FsHelpers
