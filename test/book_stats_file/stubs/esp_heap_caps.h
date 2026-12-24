#pragma once
#include <cstdint>
#include <cstdlib>
constexpr uint32_t MALLOC_CAP_DEFAULT = 1;
constexpr uint32_t MALLOC_CAP_SPIRAM = 2;
constexpr uint32_t MALLOC_CAP_8BIT = 8;
namespace fake {
inline bool failAllocations = false;
}
inline void* heap_caps_malloc_prefer(size_t size, size_t, ...) {
  return fake::failAllocations ? nullptr : std::malloc(size);
}
inline void* heap_caps_realloc_prefer(void* ptr, size_t size, size_t, ...) {
  return fake::failAllocations ? nullptr : std::realloc(ptr, size);
}
inline void heap_caps_free(void* ptr) { std::free(ptr); }
