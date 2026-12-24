#pragma once
#include <cstddef>
#include <string>
namespace obfuscation {
inline std::string deobfuscateFromBase64(const char*, size_t, bool* ok, bool*) {
  *ok = false;
  return {};
}
}  // namespace obfuscation
