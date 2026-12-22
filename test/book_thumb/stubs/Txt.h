#pragma once
#include <string>
namespace Txt {
inline bool isTxtOrMd(const std::string& p) {
  return (p.size() >= 4 && p.compare(p.size() - 4, 4, ".txt") == 0) ||
         (p.size() >= 3 && p.compare(p.size() - 3, 3, ".md") == 0);
}
inline std::string findCompanionCoverImage(const std::string&) { return {}; }
inline bool convertCoverImageToBmp(const std::string&, const std::string&, int) { return false; }
}  // namespace Txt
