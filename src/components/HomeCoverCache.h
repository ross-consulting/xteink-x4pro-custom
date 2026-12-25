#pragma once

#include <Bitmap.h>
#include <FreeInkUICore.h>
#include <HalMemory.h>
#include <HalStorage.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

class GfxRenderer;

// Screen-lifetime thumbnail decoding and PSRAM region snapshots.
// Supports both fixed-slot caching (Home cover grid) and cross-page LRU caching
// keyed by thumbnail path (Library cover grid).
class HomeCoverCache {
 public:
  static constexpr size_t MAX_COVERS = 7;
  explicit HomeCoverCache(GfxRenderer& renderer) : renderer(renderer) {}
  void begin();
  // Enable a cross-page PSRAM LRU cache of up to `maxEntries` covers (lazily
  // allocated once the first cover rect size is known).
  void beginLru(size_t maxEntries);
  void prepare();
  void invalidate();
  void invalidate(size_t index);
  bool paint(freeink::ui::Rect rect, size_t index, const std::string& path);
  // True iff `path` already has a live PSRAM snapshot (any slot alignment) so
  // callers can skip redundant SD card existence checks.
  bool hasCachedPath(const std::string& path) const;
  // Paint using the cross-page PSRAM LRU cache keyed by (path, rect).
  bool paintByPath(freeink::ui::Rect rect, const std::string& path);

 private:
  struct CachedCover {
    freeink::ui::Rect rect{};
    size_t offset = 0;
    size_t bytes = 0;
    bool valid = false;
  };
  struct LruEntry {
    std::string path;
    freeink::ui::Rect rect{};
    size_t bytes = 0;
    uint32_t lastUse = 0;
    bool valid = false;
  };

  bool drawCoverFromSd(freeink::ui::Rect rect, const std::string& path);
  bool ensureLruPool(size_t neededBytes);

  HalMemory::PsramBuffer coverCache;
  std::array<CachedCover, MAX_COVERS> cachedCovers{};
  size_t coverCacheCapacity = 0;
  size_t coverCacheUsed = 0;

  HalMemory::PsramBuffer lruPool;
  std::unique_ptr<LruEntry[]> lruEntries;
  size_t lruEntryCount = 0;
  size_t lruMaxEntries = 0;
  size_t lruSlotStride = 0;
  uint32_t lruClock = 0;

  int coverCacheOrientation = -1;
  bool coverCacheInverted = false;

  HalFile coverFile;
  Bitmap coverBitmap{coverFile};
  GfxRenderer& renderer;
};
