#pragma once

#include <map>
#include <optional>
#include <string>

#include "HalStorage.h"

struct FakeMetadata {
  std::string title = "Title";
  std::string author = "Author";
  bool success = true;
  std::string series;
  std::optional<float> seriesIndex;
};

inline std::map<std::string, FakeMetadata> bookMetadata;

class Epub {
  std::string path;
  bool parsed = false;

 public:
  struct SyncMetadata {
    std::string title;
    std::string author;
    std::string isbn;
    std::string asin;
    std::string series;
    std::optional<float> seriesIndex;
  };

  Epub(const std::string& path, const char*) : path(path) {}

  bool loadMetadata(std::string& title, std::string& author) {
    if (!parsed) {
      ++fake::parses;
      parsed = true;
    }
    const auto& metadata = bookMetadata[path];
    if (!metadata.success) return false;
    title = metadata.title;
    author = metadata.author;
    return true;
  }

  bool loadSyncMetadata(SyncMetadata& out) {
    if (!parsed) {
      ++fake::parses;
      parsed = true;
    }
    const auto& metadata = bookMetadata[path];
    if (!metadata.success) return false;
    out = {};
    out.title = metadata.title;
    out.author = metadata.author;
    out.series = metadata.series;
    out.seriesIndex = metadata.seriesIndex;
    return true;
  }
};
