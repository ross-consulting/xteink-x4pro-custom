#pragma once
#include <cstddef>
#include <string>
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
  const char* c_str() const { return value.c_str(); }
  size_t length() const { return value.size(); }
  bool isEmpty() const { return value.empty(); }

 private:
  std::string value;
};
