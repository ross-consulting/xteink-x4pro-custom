#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace library {

class SeriesCatalog {
 public:
  // Books with equal keys are in one series. Empty for a blank name.
  static std::string keyFor(std::string_view series);

  void clear();
  void add(std::string_view series, std::optional<float> rank, uint16_t ordinal);
  void finish();

  int groupCount() const { return static_cast<int>(groups.size()); }
  const std::string& groupName(int g) const;
  int bookCount(int g) const;
  uint16_t ordinalAt(int g, int i) const;
  std::optional<float> rankAt(int g, int i) const;

 private:
  struct Entry {
    uint16_t ordinal = 0;
    bool hasRank = false;
    float rank = 0.0f;
  };

  struct Group {
    std::string key;
    std::string name;
    std::vector<Entry> books;
  };

  std::vector<Group> groups;
  std::unordered_map<std::string, size_t> groupIndex;
};

}  // namespace library
