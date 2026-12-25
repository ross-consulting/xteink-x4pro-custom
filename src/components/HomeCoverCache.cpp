#include "HomeCoverCache.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "UITheme.h"

namespace fui = freeink::ui;

void HomeCoverCache::begin() {
  // Cover regions do not overlap. Each may widen by one physical byte per row.
  coverCacheCapacity = renderer.getRegionByteSize(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight()) +
                       MAX_COVERS * std::max(renderer.getScreenWidth(), renderer.getScreenHeight());
  coverCache = HalMemory::allocatePsram(coverCacheCapacity);
  if (!coverCache) {
    LOG_ERR("HOME", "PSRAM cover cache unavailable (%u bytes); rendering uncached", unsigned(coverCacheCapacity));
    coverCacheCapacity = 0;
  }
}

void HomeCoverCache::beginLru(const size_t maxEntries) {
  lruMaxEntries = maxEntries;
  lruEntries.reset();
  lruEntryCount = 0;
  lruPool.reset();
  lruSlotStride = 0;
  lruClock = 0;
}

void HomeCoverCache::invalidate() {
  coverCacheUsed = 0;
  cachedCovers.fill(CachedCover{});
  for (size_t i = 0; i < lruEntryCount; ++i) {
    lruEntries[i].valid = false;
    lruEntries[i].path.clear();
  }
  lruClock = 0;
}

void HomeCoverCache::invalidate(size_t index) {
  if (index < cachedCovers.size()) cachedCovers[index].valid = false;
}

void HomeCoverCache::prepare() {
  const int orientation = static_cast<int>(renderer.getOrientation());
  // Night mode stores images pre-inverted, so a snapshot from the other
  // polarity would paste back as a negative.
  const bool inverted = display.isInverted();
  if (coverCacheOrientation != orientation || coverCacheInverted != inverted) {
    invalidate();
    coverCacheOrientation = orientation;
    coverCacheInverted = inverted;
  }
}

bool HomeCoverCache::drawCoverFromSd(const fui::Rect rect, const std::string& path) {
  bool drawn = false;
  if (!path.empty() && Storage.openFileForRead("HOME", path, coverFile)) {
    if (coverBitmap.parseHeaders() == BmpReaderError::Ok && coverBitmap.getWidth() > 0 && coverBitmap.getHeight() > 0) {
      // The art nudges a few px right of center; the spine below hugs its
      // left edge either way.
      constexpr int ART_SHIFT = 3;
      drawn = GUI.drawCoverThumbFill(renderer, coverBitmap, Rect{rect.x, rect.y, rect.width, rect.height}, ART_SHIFT);
      if (drawn) {
        renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
        // False spine glued to the art's left edge (centered art means that
        // edge moves with each cover's fit margin): a dark band with a
        // dithered crease makes every cover read as a bound book. Drawn here
        // so the PSRAM snapshot below captures it.
        const int artLeft = std::max<int>(rect.x, rect.x + (rect.width - coverBitmap.getWidth()) / 2 + ART_SHIFT);
        renderer.fillRect(artLeft, rect.y, 3, rect.height);
        renderer.fillRectDither(artLeft + 3, rect.y, 2, rect.height, Color::LightGray);
      }
    }
    coverFile.close();
  }
  if (!drawn) {
    GUI.drawCoverPlaceholder(renderer, Rect{rect.x, rect.y, rect.width, rect.height});
    renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
  }
  return drawn;
}

bool HomeCoverCache::ensureLruPool(const size_t neededBytes) {
  if (lruMaxEntries == 0 || neededBytes == 0) return false;
  // Pad stride by one full height worth of extra byte alignment slack so any
  // slot alignment fits inside the same fixed-stride PSRAM pool.
  const size_t desiredStride = neededBytes + static_cast<size_t>(std::max(renderer.getScreenWidth(),
                                                                          renderer.getScreenHeight()));
  if (lruPool && neededBytes <= lruSlotStride && lruEntryCount > 0) return true;

  lruPool.reset();
  lruEntries.reset();
  lruEntryCount = 0;
  lruSlotStride = 0;

  // Step down capacity cleanly if PSRAM is tight or absent (non-PSRAM boards).
  for (size_t count = lruMaxEntries; count >= 6; count /= 2) {
    auto buf = HalMemory::allocatePsram(count * desiredStride);
    auto entries = buf ? makeUniqueNoThrow<LruEntry[]>(count) : nullptr;
    if (entries) {
      lruPool = std::move(buf);
      lruSlotStride = desiredStride;
      lruEntries = std::move(entries);
      lruEntryCount = count;
      LOG_INF("LIB", "PSRAM cover LRU cache: %u slots (%u KB)", unsigned(count),
              unsigned((count * desiredStride) / 1024));
      return true;
    }
  }
  lruMaxEntries = 0;
  return false;
}

bool HomeCoverCache::hasCachedPath(const std::string& path) const {
  if (path.empty() || !lruPool) return false;
  for (size_t i = 0; i < lruEntryCount; ++i) {
    if (lruEntries[i].valid && lruEntries[i].path == path) return true;
  }
  return false;
}

bool HomeCoverCache::paintByPath(const fui::Rect rect, const std::string& path) {
  if (path.empty()) return false;
  if (lruPool) {
    uint8_t* const base = lruPool.get();
    for (size_t i = 0; i < lruEntryCount; ++i) {
      auto& entry = lruEntries[i];
      if (entry.valid && entry.path == path && entry.rect.x == rect.x && entry.rect.y == rect.y &&
          entry.rect.width == rect.width && entry.rect.height == rect.height &&
          renderer.copyBufferToRegion(rect.x, rect.y, rect.width, rect.height, base + i * lruSlotStride, entry.bytes)) {
        entry.lastUse = ++lruClock;
        return true;
      }
    }
  }

  const bool drawn = drawCoverFromSd(rect, path);
  if (!drawn) return true;

  const size_t needed = renderer.getRegionByteSize(rect.x, rect.y, rect.width, rect.height);
  if (needed > 0 && ensureLruPool(needed)) {
    size_t victim = 0;
    uint32_t oldest = UINT32_MAX;
    for (size_t i = 0; i < lruEntryCount; ++i) {
      // Reuse same-path slot (e.g. moved to a different column) or any free slot first.
      if (!lruEntries[i].valid || lruEntries[i].path == path) {
        victim = i;
        break;
      }
      if (lruEntries[i].lastUse < oldest) {
        oldest = lruEntries[i].lastUse;
        victim = i;
      }
    }
    auto& entry = lruEntries[victim];
    uint8_t* const dst = lruPool.get() + victim * lruSlotStride;
    if (renderer.copyRegionToBuffer(rect.x, rect.y, rect.width, rect.height, dst, lruSlotStride)) {
      entry.path = path;
      entry.rect = rect;
      entry.bytes = needed;
      entry.lastUse = ++lruClock;
      entry.valid = true;
    } else {
      entry.valid = false;
    }
  }
  return true;
}

bool HomeCoverCache::paint(fui::Rect rect, size_t index, const std::string& path) {
  if (index >= cachedCovers.size()) return false;
  auto& cached = cachedCovers[index];
  uint8_t* const cacheData = coverCache.get();
  if (coverCache && cached.valid && cached.rect.x == rect.x && cached.rect.y == rect.y &&
      cached.rect.width == rect.width && cached.rect.height == rect.height &&
      renderer.copyBufferToRegion(rect.x, rect.y, rect.width, rect.height, cacheData + cached.offset, cached.bytes)) {
    return true;
  }
  cached.valid = false;
  drawCoverFromSd(rect, path);
  if (coverCache) {
    const size_t needed = renderer.getRegionByteSize(rect.x, rect.y, rect.width, rect.height);
    if (needed > cached.bytes && needed <= coverCacheCapacity - coverCacheUsed) {
      cached.offset = coverCacheUsed;
      cached.bytes = needed;
      coverCacheUsed += needed;
    }
    if (needed > 0 && needed <= cached.bytes) {
      cached.rect = rect;
      cached.valid =
          renderer.copyRegionToBuffer(rect.x, rect.y, rect.width, rect.height, cacheData + cached.offset, cached.bytes);
    }
  }
  return true;  // The cover slot is painted, including fallback art.
}
