#pragma once
#include <cstddef>
#include <string>
namespace fake {
inline size_t stringLimit = std::string::npos;  // longest String that can be allocated
}
class String {
 public:
  String() = default;
  String(const char* text) : value(text ? text : "") {}
  String& operator=(const char* text) {
    value = text ? text : "";
    return *this;
  }
  bool concat(const char* text) {
    value += text;
    return true;
  }
  bool concat(const char* text, const unsigned int length) {
    if (value.size() + length > fake::stringLimit) return false;
    value.append(text, length);
    return true;
  }
  bool reserve(const unsigned int size) {
    if (size > fake::stringLimit) return false;
    value.reserve(size);
    return true;
  }
  const char* c_str() const { return value.c_str(); }
  size_t length() const { return value.size(); }
  bool isEmpty() const { return value.empty(); }

 private:
  std::string value;
};
