#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace series {
struct Book {
  std::string series;
  std::string title;
  std::string path;
  std::optional<float> rank;
};

inline std::vector<size_t> sortAndGroup(std::vector<Book>& books) {
  std::sort(books.begin(), books.end(), [](const Book& a, const Book& b) {
    if (a.series != b.series) return a.series < b.series;
    const bool rankedA = a.rank && std::isfinite(*a.rank);
    const bool rankedB = b.rank && std::isfinite(*b.rank);
    if (rankedA != rankedB) return rankedA;
    if (rankedA && *a.rank != *b.rank) return *a.rank < *b.rank;
    if (a.title != b.title) return a.title < b.title;
    return a.path < b.path;
  });
  std::vector<size_t> starts;
  for (size_t i = 0; i < books.size(); ++i) {
    if (i == 0 || books[i].series != books[i - 1].series) starts.push_back(i);
  }
  starts.push_back(books.size());
  return starts;
}
}
