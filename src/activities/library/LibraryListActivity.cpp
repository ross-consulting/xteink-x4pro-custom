#include "LibraryListActivity.h"

#include <BoardConfig.h>
#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryText.h>
#include <Logging.h>
#include <Memory.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdio>

#include "BookStatsStore.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/CatalogScreens.h"
#include "components/icons/headerIcons.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"
#include "components/icons/search32.h"
#include "fontIds.h"
#include "util/BookCacheUtils.h"
#include "util/BookThumb.h"

namespace fui = freeink::ui;

namespace {
constexpr int SIDE_PADDING = 12;

// Side clearance for the footer text in the panel's bottom corners.
int bottomCornerClearance() {
  const auto& board = BoardConfig::ACTIVE;
  return board.bottomCornerRadius != 0 ? board.bottomCornerRadius : board.cornerRadius;
}

constexpr unsigned long LONG_PRESS_MS = 1000;

constexpr int RECENT_TAB = 0;
constexpr int TITLE_TAB = 1;
constexpr int AUTHOR_TAB = 2;
constexpr int SERIES_TAB = 3;
constexpr int TAB_SLOTS = SERIES_TAB + 1;

constexpr StrId TAB_LABEL_IDS[TAB_SLOTS] = {
    StrId::STR_LIBRARY_TAB_RECENT,
    StrId::STR_LIBRARY_TAB_TITLE,
    StrId::STR_LIBRARY_TAB_AUTHOR,
    StrId::STR_LIBRARY_TAB_SERIES,
};

constexpr bool isDescending(const library::SortOrder order) {
  return order == library::SortOrder::RecentDesc || order == library::SortOrder::TitleDesc ||
         order == library::SortOrder::AuthorDesc;
}

constexpr bool isRecentSort(const library::SortOrder order) {
  return order == library::SortOrder::RecentAsc || order == library::SortOrder::RecentDesc;
}

constexpr bool isAuthorSort(const library::SortOrder order) {
  return order == library::SortOrder::AuthorAsc || order == library::SortOrder::AuthorDesc;
}

constexpr library::SortOrder orderForTab(const int tab, const uint8_t descendingTabs) {
  const bool descending = (descendingTabs & (1u << tab)) != 0;
  if (tab == SERIES_TAB) return library::SortOrder::TitleAsc;
  if (tab == TITLE_TAB) return descending ? library::SortOrder::TitleDesc : library::SortOrder::TitleAsc;
  if (tab == AUTHOR_TAB) return descending ? library::SortOrder::AuthorDesc : library::SortOrder::AuthorAsc;
  return descending ? library::SortOrder::RecentDesc : library::SortOrder::RecentAsc;
}

const char* tabLabelFor(const int tab) {
  if (tab == TITLE_TAB) return tr(STR_LIBRARY_TAB_TITLE);
  if (tab == AUTHOR_TAB) return tr(STR_LIBRARY_TAB_AUTHOR);
  if (tab == SERIES_TAB) return tr(STR_LIBRARY_TAB_SERIES);
  return tr(STR_LIBRARY_TAB_RECENT);
}

}  // namespace

LibraryListActivity::LibraryListActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                         const bool openSeries)
    : UiTabListActivity("Library", renderer, mappedInput, true), initialOpenSeries(openSeries), coverCache(renderer) {
  // Four short tab labels: cap pill padding so tabs stay compact and readable.
  tabPillMaxPad = 12;
}

void LibraryListActivity::onEnter() {
  // One lock across the base lifecycle AND the data phase: the base onEnter
  // schedules a paint, and the render task must not read the index or the
  // filter before they are in place. The rebuild also needs the lock: the
  // render task's SD-loaded fonts read glyph data at draw time, and the walk
  // needs the card to itself.
  RenderLock lock(*this);
  UiTabListActivity::onEnter();
  app.on(ACTION_SEARCH, &LibraryListActivity::searchActionTrampoline, this);
  app.on(ACTION_TOGGLE_VIEW, &LibraryListActivity::toggleViewActionTrampoline, this);
  app.on(ACTION_BACK, &LibraryListActivity::backActionTrampoline, this);
  // Cross-page PSRAM LRU cover cache (48 covers = 8 full portrait pages, ~220 KB PSRAM).
  coverCache.beginLru(48);
  clearCoverSlots();
  coverUnavailable.clear();
  coverFailedOnce.clear();

  // Recent is backed by the resident store. Prune before opening the index so
  // its persistence write never overlaps the long-lived index reader.
  if (RECENT_BOOKS.pruneMissing()) RECENT_BOOKS.saveToFile();

  // Rebuild when the index is missing, invalid, or was built with the other
  // metadata mode. Otherwise entering the screen stays instant.
  const bool readMetadata = SETTINGS.libraryUseMetadata != 0;
  const bool rebuildNeeded = library::isLibraryIndexDirty() || !index.open(library::libraryIndexPath()) ||
                             index.header().metadataEnabled != readMetadata;
  if (rebuildNeeded) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    rebuildIndex();
    if (!index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot open library index");
  }
  degraded = index.isOpen() && index.ranksDegraded();
  if (index.isOpen() && index.dedupDegraded()) {
    LOG_ERR("LIB", "index was built without duplicate detection");
  }
  resolvePinned();
  tabBarGearFocused = false;
  if (initialOpenSeries && !degraded) {
    rebuildVisibleTabs(static_cast<uint8_t>(1u << SERIES_TAB));
    applyTab(SERIES_TAB, false);
  } else {
    rebuildVisibleTabs();
    if (!isTabVisible(activeTabIndex)) applyTab(visibleTabIds[0], false);
  }

  // Entered while Confirm was still held (typical when launched from the home
  // menu): ignore its release, or we would open whatever sits at row 0.
  lockNextConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  requestUpdate(true);
}

void LibraryListActivity::onExit() {
  coverWorker.cancel();
  coverWorker.wait();
  index.close();
  if (tabVisibilityPopup.isActive()) {
    const uint8_t mask = library_tabs::sanitize(tabVisibilityPopup.mask());
    if (mask != SETTINGS.libraryVisibleTabs) {
      SETTINGS.libraryVisibleTabs = mask;
      if (!SETTINGS.saveToFile()) LOG_ERR("LIB", "cannot save visible tabs");
    }
    tabVisibilityPopup.dismiss();
  }
  Activity::onExit();
}

bool LibraryListActivity::rebuildIndex() {
  library::BuildStats stats;
  const bool ok =
      library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0, &BookStatsStore::lastReadByPathHash);
  if (!ok) {
    LOG_ERR("LIB", "index build failed");
    return false;
  }
  LOG_INF("LIB", "reconciled: %u unchanged, %u added, %u renamed, %u removed, %u enriched (%u dup, %u unreadable)",
          static_cast<unsigned>(stats.unchanged), static_cast<unsigned>(stats.added),
          static_cast<unsigned>(stats.renamed), static_cast<unsigned>(stats.removed),
          static_cast<unsigned>(stats.enriched), static_cast<unsigned>(stats.duplicatesDropped),
          static_cast<unsigned>(stats.unreadableSkipped));
  if (stats.dedupDegraded) LOG_ERR("LIB", "rebuild completed without duplicate detection");
  return true;
}

void LibraryListActivity::swallowHeldReleases() {
  lockNextConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  lockNextBackRelease = mappedInput.isPressed(MappedInputManager::Button::Back);
}

int LibraryListActivity::selectedEntry() const {
  const int entry = ringPos() - 1;
  return entry < 0 ? 0 : entry;
}

// The pinned overlay applies only to the shelf that reads as "what am I up
// to": the unfiltered Recent sort, newest first. A search result is a flat
// list the reader narrowed down on purpose, and the ascending toggle asks for
// oldest-first, which pinned fresh reads would contradict.
int LibraryListActivity::pinnedCount() const {
  if (openedOnly()) return pinnedTotal;
  if (activeTabIndex != RECENT_TAB || !query.empty() || !isDescending(sortOrder)) return 0;
  return pinnedTotal;
}

// With the setting on, the unfiltered Recent tab is the store alone, in either
// direction. Search still covers the whole index.
bool LibraryListActivity::openedOnly() const {
  return SETTINGS.libraryRecentOpenedOnly != 0 && activeTabIndex == RECENT_TAB && query.empty();
}

// Store book behind a visible pin; ascending reads the filtered pins backwards.
const RecentBook* LibraryListActivity::storeBook(const int entry) const {
  if (entry < 0 || entry >= pinnedTotal) return nullptr;
  const auto& books = RECENT_BOOKS.getBooks();
  const size_t pinIndex = static_cast<size_t>(isDescending(sortOrder) ? entry : pinnedTotal - 1 - entry);
  const size_t storeIndex = pinnedStoreIndices[pinIndex];
  return storeIndex < books.size() ? &books[storeIndex] : nullptr;
}

void LibraryListActivity::resolvePinned() {
  const auto& books = RECENT_BOOKS.getBooks();
  pinnedTotal = 0;
  const size_t count = std::min<size_t>(books.size(), RecentBooksStore::MAX_RECENT_BOOKS);
  for (size_t i = 0; i < count; i++) {
    if (!library::isLibraryBookFile(books[i].path)) continue;
    pinnedStoreIndices[pinnedTotal] = static_cast<uint8_t>(i);
    pinnedFileSizes[pinnedTotal] = 0;
    pinnedAscRows[pinnedTotal++] = 0xFFFF;
  }
  if (pinnedTotal > 0 && index.isOpen()) {
    library::BookIdentity identities[RecentBooksStore::MAX_RECENT_BOOKS];
    for (int i = 0; i < pinnedTotal; i++) {
      const std::string& path = books[pinnedStoreIndices[i]].path;
      identities[i].pathHash = library::clixPathHash(path.data(), path.size());
      // Size is only a lookup prefilter; 0 (stat failed, e.g. the index handle
      // is the card's one open reader) falls back to hash-only matching.
      identities[i].fileSize = 0;
      HalFile file;
      if (Storage.openFileForRead("LIB", path.c_str(), file)) {
        identities[i].fileSize = static_cast<uint32_t>(file.fileSize());
        pinnedFileSizes[i] = file.fileSize64();
        pinnedModificationTimes[i] = file.modificationTime();
      }
    }
    if (!index.recentRowsFor(identities, pinnedTotal, pinnedAscRows)) {
      // Without the match the overlay would duplicate every pinned book that is
      // also in the index; better to drop the pins than to show doubles.
      LOG_ERR("LIB", "recent-book lookup failed; overlay disabled");
      pinnedTotal = 0;
    }
  }
  refreshOverlap();
}

void LibraryListActivity::refreshOverlap() {
  overlapCount = 0;
  const int total = static_cast<int>(index.bookCount());
  for (int i = 0; i < pinnedTotal; i++) {
    if (pinnedAscRows[i] == 0xFFFF || pinnedAscRows[i] >= total) continue;
    const uint16_t row =
        isDescending(sortOrder) ? static_cast<uint16_t>(total - 1 - pinnedAscRows[i]) : pinnedAscRows[i];
    overlapRows[overlapCount++] = row;
  }
  std::sort(overlapRows, overlapRows + overlapCount);
}

void LibraryListActivity::openSelectedBook() {
  std::string path;
  if (selectedEntry() < pinnedCount()) {
    const RecentBook* book = storeBook(selectedEntry());
    if (!book) return;
    path = book->path;
  } else {
    RenderLock lock(*this);  // the render task reads through the same index handle
    if (!index.isOpen()) return;
    const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(selectedEntry())));
    if (ordinal == 0xFFFF) return;

    library::ClixRecord record{};
    if (!index.readRecord(ordinal, record) || !index.readPath(record, path)) {
      LOG_ERR("LIB", "cannot resolve path for row %d", selectedEntry());
      return;
    }
  }
  openBookByPath(path);
}

// Shared by row activation and the options menu: the reader screen this opens
// has its own surfaces; a lingering tap flash would gray an unrelated element
// there. The index handle is released first — on hardware only one reader can
// hold a file open at a time, and the reader is about to open files of its own.
void LibraryListActivity::openBookByPath(const std::string& path) {
  app.clearTapFlash();
  {
    RenderLock lock(*this);
    index.close();
  }
  onSelectBook(path);
}

void LibraryListActivity::activateIndex(const int idx) {
  if (groupsCollapsed) {
    expandGroup(idx);
  } else if (seriesActive() && openSeries < 0) {
    openSeriesGroup(idx);
  } else {
    openSelectedBook();
  }
}

// Row long-press prompts delete wherever grouping does not own the gesture:
// an active search is already a flat list the reader narrowed down on purpose
// ("find it, hold it, delete it"). Unfiltered Title/Author lists keep
// collapse-to-groups. The Recent shelf always opens the row options menu.
bool LibraryListActivity::deleteEligible() const { return !showingGroups() && (!query.empty() || !groupable()); }

void LibraryListActivity::onRowLongPress(const int idx) {
  if (isRecentSort(sortOrder)) {
    showRecentBookOptions(idx);
  } else if (deleteEligible()) {
    promptDeleteBook(idx);
  } else if (!groupsCollapsed && groupable()) {
    collapseGroups(idx);
  } else {
    activateIndex(idx);
  }
}

// Recent-shelf long-press menu (button hold and touch long-press). The first
// rows may come from RecentBooksStore; the rest are index rows sorted by
// modification time. Only store rows can be removed from recents.
void LibraryListActivity::showRecentBookOptions(const int entry) {
  if (entry < 0 || entry >= listCount()) return;

  std::string path;
  std::string title;
  const bool isStoreRow = entry < pinnedCount();
  if (isStoreRow) {
    const RecentBook* book = storeBook(entry);
    if (!book) return;
    path = book->path;
    title = book->title;
  } else {
    RenderLock lock(*this);
    if (!index.isOpen()) return;
    const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(entry)));
    library::ClixRecord record{};
    std::string author;
    if (ordinal == 0xFFFF || !index.readRecord(ordinal, record) || !index.readPath(record, path) ||
        !rowTextFor(entry, title, author)) {
      LOG_ERR("LIB", "cannot resolve Recent row %d", entry);
      return;
    }
  }

  const char* STORE_OPTIONS[] = {tr(STR_OPEN), tr(STR_REMOVE_FROM_RECENTS), tr(STR_DELETE), tr(STR_LIBRARY_REBUILD)};
  const char* INDEX_OPTIONS[] = {tr(STR_OPEN), tr(STR_DELETE), tr(STR_LIBRARY_REBUILD)};
  app.clearTapFlash();
  optionPopup.show(tr(STR_LIBRARY), title.c_str(), isStoreRow ? STORE_OPTIONS : INDEX_OPTIONS, isStoreRow ? 4 : 3, 0,
                   [this, path, title, isStoreRow](const int choice) {
                     swallowHeldReleases();
                     switch (choice) {
                       case 0:
                         openBookByPath(path);
                         break;
                       case 1:
                         if (isStoreRow) {
                           promptRemoveRecentBook(path, title);
                         } else {
                           promptDeleteBookByPath(path, title);
                         }
                         break;
                       case 2:
                         if (isStoreRow)
                           promptDeleteBookByPath(path, title);
                         else
                           promptRebuildIndex();
                         break;
                       case 3:
                         if (isStoreRow) promptRebuildIndex();
                         break;
                       default:
                         break;
                     }
                   });
  requestUpdate();
}

#if FREEINK_CAP_TOUCH
void LibraryListActivity::swipeDelete(const int entry) {
  activeNav().selected = entry + 1;
  if (isRecentSort(sortOrder) && entry < pinnedCount()) {
    const RecentBook* book = storeBook(entry);
    if (book) promptDeleteBookByPath(book->path, book->title);
  } else {
    promptDeleteBook(entry);
  }
}
#endif

// Manual index refresh, same card discipline as the onEnter rebuild: the walk
// wants the card to itself, and the render task must not read the index (or
// the filter) around it.
void LibraryListActivity::promptRebuildIndex() {
  RenderLock lock(*this);
  GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
  coverWorker.wait();
  index.close();
  rebuildIndex();
  if (!index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot open library index");
  resetAfterRebuild();
  requestUpdate(true);
}

void LibraryListActivity::resetAfterRebuild() {
  // Sort positions, group starts, series catalog, covers, and pinned rows all point into the old order.
  const std::string seriesKey =
      openSeries >= 0 ? library::SeriesCatalog::keyFor(catalog.groupName(openSeries)) : std::string();
  catalog.clear();
  catalogLoaded = false;
  openSeries = -1;
  clearCoverSlots();
  coverUnavailable.clear();
  coverFailedOnce.clear();
  applyFilter();
  resolvePinned();
  if (seriesActive() || !seriesKey.empty()) ensureSeriesLoaded();
  if (!seriesKey.empty()) {
    // Stay in the open series, or return to the series list when its last book is gone.
    for (int g = 0; g < catalog.groupCount() && openSeries < 0; g++) {
      if (library::SeriesCatalog::keyFor(catalog.groupName(g)) == seriesKey) openSeries = g;
    }
    if (openSeries >= 0) {
      seriesListNav.selected = openSeries + 1;
    } else if (query.empty()) {
      activeNav() = seriesListNav;
    }
  }
  // The last series may be gone; the active tab stays visible.
  rebuildVisibleTabs(static_cast<uint8_t>(1u << activeTabIndex));
  auto& nav = activeNav();
  const int count = listCount();
  if (count == 0) {
    nav.selected = 0;
  } else if (nav.selected > count) {
    nav.selected = count;
  }
  nav.followOnBuild = true;
}

void LibraryListActivity::promptRemoveRecentBook(const std::string& path, const std::string& title) {
  bool reopenIndex = false;
  {
    RenderLock lock(*this);
    reopenIndex = index.isOpen();
    index.close();
  }
  auto confirmation =
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_REMOVE_FROM_RECENTS), title);
  if (!confirmation) {
    LOG_ERR("LIB", "OOM: recent removal confirmation");
    RenderLock lock(*this);
    if (reopenIndex && !index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot reopen library index");
    return;
  }

  startActivityForResult(std::move(confirmation), [this, path, reopenIndex](const ActivityResult& result) {
    swallowHeldReleases();
    RenderLock lock(*this);
    if (reopenIndex && !index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot reopen library index");
    if (!result.isCancelled && RECENT_BOOKS.removeByPath(path)) {
      clearCoverSlots();
      resolvePinned();
      closeRouting();
      auto& nav = activeNav();
      const int count = listCount();
      if (count == 0) {
        nav.selected = 0;
      } else if (nav.selected > count) {
        nav.selected = count;
      }
      nav.followOnBuild = true;
    }
  });
}

void LibraryListActivity::promptDeleteBook(const int entry) {
  std::string path;
  std::string title;
  {
    RenderLock lock(*this);
    if (!index.isOpen() || entry < 0 || entry >= bookRowCount()) return;
    const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(entry)));
    if (ordinal == 0xFFFF) return;

    library::ClixRecord record{};
    if (!index.readRecord(ordinal, record) || !index.readPath(record, path)) {
      LOG_ERR("LIB", "cannot resolve path for row %d", entry);
      return;
    }
    std::string author;
    rowTextFor(entry, title, author);
  }
  promptDeleteBookByPath(path, title);
}

void LibraryListActivity::promptDeleteBookByPath(const std::string& path, const std::string& title) {
  // The dialog and the delete both want the card; reopen when we resume.
  {
    RenderLock lock(*this);
    index.close();
  }
  auto confirmation =
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_DELETE_ITEM_CONFIRM), title);
  if (!confirmation) {
    LOG_ERR("LIB", "OOM: delete confirmation");
    RenderLock lock(*this);
    if (!index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot reopen library index");
    return;
  }

  startActivityForResult(std::move(confirmation), [this, path](const ActivityResult& result) {
    swallowHeldReleases();
    {
      // Same lock rationale as onEnter: the walk wants the card to itself, and
      // the render task must not read the index (or the filter) around the
      // rebuild.
      RenderLock lock(*this);
      if (!result.isCancelled) {
        LOG_DBG("LIB", "deleting %s", path.c_str());
        coverWorker.wait();  // it may be reading this book
        if (!removeBookFile(path)) LOG_ERR("LIB", "cannot delete %s", path.c_str());
        RECENT_BOOKS.removeByPath(path);  // saves on removal
        GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
        rebuildIndex();
      }
      if (!index.open(library::libraryIndexPath())) LOG_ERR("LIB", "cannot reopen library index");
      if (!result.isCancelled) {
        resetAfterRebuild();
      }
    }
    if (!result.isCancelled) {
      closeRouting();
      requestUpdate(true);
    }
  });
}

void LibraryListActivity::openSearch() {
  app.clearTapFlash();
  // No key filtering here on purpose. Greying out the letters that lead nowhere
  // was built, tested on device and removed: a letter you can see but cannot
  // reach reads as a broken keyboard, and the eye keeps returning to it.
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_LIBRARY_SEARCH), query, 48,
                                                           InputType::Text);
  if (!keyboard) {
    LOG_ERR("LIB", "OOM: search keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    swallowHeldReleases();
    if (result.isCancelled) return;
    {
      RenderLock lock(*this);
      query = std::get<KeyboardResult>(result.data).text;
      applyFilter();
      if (seriesActive()) ensureSeriesLoaded();
      // A non-empty result belongs to the list: land on its first surviving
      // row, not on the strip. Without results, Up from the tab bar reopens
      // Search. A degraded list has no tab bar.
      auto& nav = activeNav();
      nav.selected = listCount() > 0 || degraded ? 1 : 0;
      nav.top = 0;
    }
    requestUpdate();
  });
}

void LibraryListActivity::stepTab(const int direction) {
  if (degraded) return;
  const int slot = slotForTab(activeTabIndex);
  if (direction > 0) {
    if (tabBarGearFocused) {
      tabBarGearFocused = false;
      selectTab(visibleTabIds[0], false);
    } else if (slot + 1 >= visibleTabCount) {
      tabBarGearFocused = true;
      requestUpdate();
    } else {
      selectTab(visibleTabIds[slot + 1], false);
    }
  } else {
    if (tabBarGearFocused) {
      tabBarGearFocused = false;
      selectTab(visibleTabIds[visibleTabCount - 1], false);
    } else if (slot == 0) {
      tabBarGearFocused = true;
      requestUpdate();
    } else {
      selectTab(visibleTabIds[slot - 1], false);
    }
  }
}

void LibraryListActivity::onTabAction(const int index) {
  app.clearTapFlash();
  selectTab(tabIdAt(index), true);
}

void LibraryListActivity::onTabBarTrailingAction() {
  app.clearTapFlash();
  openTabPicker(false);
}

bool LibraryListActivity::seriesActive() const { return activeTabIndex == SERIES_TAB && query.empty(); }

bool LibraryListActivity::showingGroups() const { return groupsCollapsed || (seriesActive() && openSeries < 0); }

void LibraryListActivity::ensureSeriesLoaded() {
  if (catalogLoaded) return;
  catalog.clear();
  catalogLoaded = true;
  if (!index.isOpen() || SETTINGS.libraryUseMetadata == 0) return;

  const uint16_t total = index.bookCount();
  std::string series;
  std::optional<float> rank;
  library::ClixRecord record{};
  index.setBuffered(true);
  for (uint16_t ord = 0; ord < total; ++ord) {
    if ((ord & 0x3Fu) == 0) delay(1);
    if (!index.readRecord(ord, record)) continue;
    if (!index.readSeries(record, series, rank) || series.empty()) continue;
    catalog.add(series, rank, ord);
  }
  index.setBuffered(false);
  catalog.finish();
}

void LibraryListActivity::openSeriesGroup(const int groupIndex) {
  if (!seriesActive() || groupIndex < 0 || groupIndex >= catalog.groupCount()) return;
  {
    RenderLock lock(*this);
    seriesListNav = activeNav();
    openSeries = groupIndex;
    clearCoverSlots();
    activeNav().reset(1);
  }
  requestUpdate();
}

void LibraryListActivity::closeSeriesGroup() {
  if (openSeries < 0) return;
  {
    RenderLock lock(*this);
    openSeries = -1;
    clearCoverSlots();
    activeNav() = seriesListNav;
    activeNav().followOnBuild.store(true);
  }
  requestUpdate();
}

void LibraryListActivity::applyTab(const int idx, const bool toggleIfActive) {
#if FREEINK_CAP_TOUCH
  closeSwipeDelete();
#endif
  if (idx < 0 || idx >= TAB_SLOTS || !isTabVisible(idx)) return;
  tabBarGearFocused = false;
  if (toggleIfActive && idx == activeTab() && idx != SERIES_TAB) descendingTabs ^= static_cast<uint8_t>(1u << idx);
  sortOrder = orderForTab(idx, descendingTabs);
  openSeries = -1;
  clearCoverSlots();
  // The filter and the overlap rows hold positions in the old order, so they
  // must be rebuilt.
  applyFilter();
  activeTabIndex = idx;
  if (seriesActive()) ensureSeriesLoaded();
  refreshOverlap();
  // Tab changes happen only while the bar owns focus. A tab's remembered row
  // must not pull focus back into the list after the switch.
  auto& nav = activeNav();
  nav.selected = 0;
  nav.top = 0;
}

void LibraryListActivity::selectTab(const int idx, const bool toggleIfActive) {
  {
    RenderLock lock(*this);
    applyTab(idx, toggleIfActive);
  }
  requestUpdate();
}

void LibraryListActivity::toggleSortDirection() {
  if (activeTab() == SERIES_TAB) return;
  selectTab(activeTab(), true);
}

int LibraryListActivity::tabCount() const { return visibleTabCount; }

int LibraryListActivity::tabIdAt(const int slot) const {
  if (slot < 0 || slot >= visibleTabCount) return RECENT_TAB;
  return visibleTabIds[slot];
}

int LibraryListActivity::activeTab() const { return activeTabIndex; }

const char* LibraryListActivity::tabLabel(const int idx) const { return tabLabelFor(tabIdAt(idx)); }

fui::TabIndicator LibraryListActivity::tabIndicator(const int idx) const {
  const int id = tabIdAt(idx);
  if (id != activeTab() || id == SERIES_TAB) return fui::TabIndicator::None;
  return isDescending(sortOrder) ? fui::TabIndicator::Down : fui::TabIndicator::Up;
}

fui::BitmapRef LibraryListActivity::tabBarTrailingIcon() const { return fui::bitmapFromIcon(icon_settings_32); }

bool LibraryListActivity::tabBarTrailingFocused() const { return tabsFocused() && tabBarGearFocused; }

bool LibraryListActivity::tabBarCompactText() const {
  return visibleTabCount >= 4 && renderer.getScreenWidth() < 600;
}

void LibraryListActivity::rebuildVisibleTabs(const uint8_t extraMask) {
  const auto wanted = static_cast<uint8_t>(SETTINGS.libraryVisibleTabs | extraMask);
  bool seriesAvailable = SETTINGS.libraryUseMetadata != 0 && !degraded && index.isOpen();
  if (seriesAvailable && library_tabs::seriesOnly(wanted)) {
    ensureSeriesLoaded();
    seriesAvailable = catalog.groupCount() > 0;
  }
  const uint8_t mask = library_tabs::usable(wanted, seriesAvailable);
  visibleTabCount = static_cast<uint8_t>(library_tabs::visibleIds(mask, visibleTabIds));
}

bool LibraryListActivity::isTabVisible(const int tabId) const {
  for (int i = 0; i < visibleTabCount; i++) {
    if (visibleTabIds[i] == tabId) return true;
  }
  return false;
}

int LibraryListActivity::slotForTab(const int tabId) const {
  for (int i = 0; i < visibleTabCount; i++) {
    if (visibleTabIds[i] == tabId) return i;
  }
  return 0;
}

void LibraryListActivity::openTabPicker(const bool fromGearButton) {
  if (degraded || tabVisibilityPopup.isActive()) return;
  tabBarGearFocused = false;
  tabVisibilityPopup.show(SETTINGS.libraryVisibleTabs, TAB_LABEL_IDS, TAB_SLOTS, 0,
                          [this, fromGearButton](const uint8_t mask) {
                            swallowHeldReleases();
                            applyVisibleTabs(mask);
                            if (fromGearButton && !degraded && tabsFocused()) {
                              tabBarGearFocused = true;
                            }
                            requestUpdate();
                          });
  requestUpdate();
}

void LibraryListActivity::applyVisibleTabs(const uint8_t mask) {
  {
    RenderLock lock(*this);
    const uint8_t sanitized = library_tabs::sanitize(mask);
    if (sanitized != SETTINGS.libraryVisibleTabs) {
      SETTINGS.libraryVisibleTabs = sanitized;
      const bool reopen = index.isOpen();
      if (reopen) index.close();
      if (!SETTINGS.saveToFile()) LOG_ERR("LIB", "cannot save visible tabs");
      if (reopen && !index.open(library::libraryIndexPath())) {
        LOG_ERR("LIB", "cannot reopen library index after saving visible tabs");
        tabBarGearFocused = false;
      }
    }
    const int previousActive = activeTabIndex;
    rebuildVisibleTabs();
    if (!isTabVisible(previousActive)) {
      applyTab(visibleTabIds[0], false);
    }
  }
  requestUpdate();
}

int LibraryListActivity::bookRowCount() const {
  if (!query.empty()) return static_cast<int>(filteredCount);
  if (seriesActive()) return openSeries >= 0 ? catalog.bookCount(openSeries) : 0;
  if (openedOnly()) return pinnedTotal;
  // Pinned books already in the index are skipped below the pins, not doubled;
  // pinned books the index missed still show, so the difference stays split.
  const int pinned = pinnedCount();
  return static_cast<int>(index.bookCount()) + (pinned > 0 ? pinned - overlapCount : 0);
}

int LibraryListActivity::listCount() const {
  if (groupsCollapsed) return static_cast<int>(groupCount);
  if (seriesActive() && openSeries < 0) return catalog.groupCount();
  return bookRowCount();
}

// Entry position on screen to row position in the sort order. Identity while
// unfiltered and unpinned, so the shelf costs nothing when nothing is typed.
// With pins active, entries below pinnedCount() belong to the store and must
// not reach this; the rest walk past the pinned books' own sort rows.
int LibraryListActivity::rowFor(const int entry) const {
  if (!query.empty()) {
    if (entry < 0 || entry >= static_cast<int>(filteredCount) || !filtered) return 0;
    return filtered[entry];
  }
  if (seriesActive() && openSeries >= 0) {
    const uint16_t ord = catalog.ordinalAt(openSeries, entry);
    return ord == 0xFFFF ? 0 : static_cast<int>(ord);
  }
  const int pinned = pinnedCount();
  if (pinned == 0) return entry;
  int row = entry - pinned;
  for (int i = 0; i < overlapCount; i++) {
    if (overlapRows[i] <= row) row++;
  }
  return row;
}

bool LibraryListActivity::groupable() const {
  return !degraded && !seriesActive() && !isRecentSort(sortOrder) && bookRowCount() > 0;
}

uint32_t LibraryListActivity::titleInitialFor(const int entry) {
  const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(entry)));
  library::ClixRecord record{};
  if (ordinal == 0xFFFF || !index.readRecord(ordinal, record)) return 0;
  return library::foldedGroupInitial(std::string_view(record.fold, record.foldLen));
}

bool LibraryListActivity::buildGroupStarts() {
  const int count = bookRowCount();
  if (count <= 0) return false;
  if (groupCapacity < count) {
    auto starts = makeUniqueNoThrow<uint16_t[]>(static_cast<size_t>(count));
    if (!starts) {
      LOG_ERR("LIB", "cannot allocate %u-byte group map", static_cast<unsigned>(count * sizeof(uint16_t)));
      return false;
    }
    groupStarts = std::move(starts);
    groupCapacity = static_cast<uint16_t>(count);
  }

  groupCount = 0;
  uint32_t previousInitial = 0;
  std::string previousAuthor;
  std::string author;
  previousAuthor.reserve(128);
  author.reserve(128);
  // Only this order reads the records one after another; elsewhere a block per record would be slower.
  index.setBuffered(sortOrder == library::SortOrder::TitleAsc);
  for (int entry = 0; entry < count; entry++) {
    bool startsGroup = entry == 0;
    if (isAuthorSort(sortOrder)) {
      const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(entry)));
      library::ClixRecord record{};
      if (ordinal == 0xFFFF || !index.readRecord(ordinal, record) || !index.readAuthor(record, author)) author.clear();
      startsGroup = startsGroup || author != previousAuthor;
      previousAuthor = author;
    } else {
      const uint32_t initial = titleInitialFor(entry);
      startsGroup = startsGroup || initial != previousInitial;
      previousInitial = initial;
    }
    if (startsGroup) groupStarts[groupCount++] = static_cast<uint16_t>(entry);
  }
  index.setBuffered(false);
  LOG_DBG("LIB", "group map: %u groups, %u bytes", static_cast<unsigned>(groupCount),
          static_cast<unsigned>(groupCapacity * sizeof(uint16_t)));
  return groupCount > 0;
}

int LibraryListActivity::groupForBook(const int bookEntry) const {
  int group = 0;
  while (group + 1 < groupCount && groupStarts[group + 1] <= bookEntry) group++;
  return group;
}

bool LibraryListActivity::collapseGroups(const int bookEntry) {
  {
    RenderLock lock(*this);
    if (!groupable() || !buildGroupStarts()) return false;
    expandedNav = activeNav();
    groupsCollapsed = true;
    activeNav().reset(groupForBook(bookEntry) + 1);
  }
  requestUpdate();
  return true;
}

void LibraryListActivity::expandGroup(const int groupEntry) {
  if (!groupsCollapsed || groupEntry < 0 || groupEntry >= groupCount) return;
  {
    RenderLock lock(*this);
    const int bookEntry = groupStarts[groupEntry];
    groupsCollapsed = false;
    activeNav() = expandedNav;
    auto& nav = activeNav();
    nav.selected = bookEntry + 1;
    nav.top = bookEntry;
    nav.followOnBuild = true;
  }
  requestUpdate();
}

void LibraryListActivity::restoreExpandedList() {
  if (!groupsCollapsed) return;
  {
    RenderLock lock(*this);
    groupsCollapsed = false;
    activeNav() = expandedNav;
  }
  requestUpdate();
}

// One pass over the records in the order they lie on the card, which is read in
// large blocks, then one over the sort order, keeping what matched. The result
// array is allocated once with the exact upper bound and fails back to an
// explicit message rather than letting vector growth abort the firmware.
void LibraryListActivity::applyFilter() {
  clearCoverSlots();
  groupsCollapsed = false;
  groupCount = 0;
  filtered.reset();
  filteredCount = 0;
  filterFailed = false;
  // The header shows the active query in place of the screen title, so the
  // reader can see what narrowed the list without reopening the keyboard.
  headerSearchTitle = query.empty() ? std::string() : "“" + query + "”";
  if (query.empty()) return;

  const std::string needle = library::fold(query);
  const int total = static_cast<int>(index.bookCount());
  if (total <= 0) return;

  auto matches = makeUniqueNoThrow<uint16_t[]>(static_cast<size_t>(total));
  if (!matches) {
    LOG_ERR("LIB", "cannot allocate %u-byte search result buffer", static_cast<unsigned>(total * sizeof(uint16_t)));
    filterFailed = true;
    return;
  }

  // One bit per book.
  auto matched = makeUniqueNoThrow<uint8_t[]>(static_cast<size_t>(total + 7) / 8);
  if (!matched) {
    LOG_ERR("LIB", "OOM: search bitmap");
    filterFailed = true;
    return;
  }
  const auto mark = [&matched](const int ordinal) {
    matched[ordinal / 8] |= static_cast<uint8_t>(1u << (ordinal % 8));
  };

  std::string author;
  index.setBuffered(true);
  for (int ordinal = 0; ordinal < total; ordinal++) {
    library::ClixRecord record{};
    if (!index.readRecord(static_cast<uint16_t>(ordinal), record)) continue;
    if (library::matchesQuery(std::string_view(record.fold, record.foldLen), needle)) {
      mark(ordinal);
      continue;
    }
    // The stored fold covers the title only, so the author has to be read and
    // folded here. That is the search most worth having: the reader who knows
    // the author usually also knows where the book is, while "emily" finding
    // Alice Hunter is the case the shelf exists to answer.
    author.clear();
    if (index.readAuthor(record, author) && library::matchesQuery(library::fold(author), needle)) mark(ordinal);
  }
  index.setBuffered(false);

  uint16_t matchCount = 0;
  for (int row = 0; row < total; row++) {
    const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(row));
    if (ordinal != 0xFFFF && (matched[ordinal / 8] >> (ordinal % 8) & 1u)) {
      matches[matchCount++] = static_cast<uint16_t>(row);
    }
  }
  filtered = std::move(matches);
  filteredCount = matchCount;
}

// Staged back-out, shared by the Back button and the header's back arrow:
// clear the search, expand collapsed groups, return focus to the tabs, then
// leave for home.
void LibraryListActivity::handleBackAction() {
  auto& nav = activeNav();
  if (!query.empty()) {
    {
      RenderLock lock(*this);
      query.clear();
      applyFilter();
      if (seriesActive()) ensureSeriesLoaded();
      nav.selected = 0;
      nav.top = 0;
    }
    requestUpdate();
  } else if (groupsCollapsed) {
    restoreExpandedList();
  } else if (seriesActive() && openSeries >= 0) {
    closeSeriesGroup();
  } else if (!tabsFocused() && !degraded) {
    // Keep the current list and viewport while returning focus to the tabs.
    nav.selected = 0;
    requestUpdate();
  } else {
    onGoHome();
  }
}

void LibraryListActivity::searchActionTrampoline(const fui::ActionEvent&, void* user) {
  static_cast<LibraryListActivity*>(user)->openSearch();
}

void LibraryListActivity::backActionTrampoline(const fui::ActionEvent&, void* user) {
  static_cast<LibraryListActivity*>(user)->handleBackAction();
}

void LibraryListActivity::toggleViewActionTrampoline(const fui::ActionEvent&, void* user) {
  static_cast<LibraryListActivity*>(user)->toggleCoverView();
}

bool LibraryListActivity::coverViewActive() const {
  return SETTINGS.libraryCoverView != 0 && !groupsCollapsed && !degraded;
}

void LibraryListActivity::clearCoverSlots() {
  for (auto& slot : coverSlots) {
    slot.entryIndex = -1;
    slot.path.clear();
    slot.label.clear();
    slot.pattern.clear();
    slot.state = CoverSlot::State::Empty;
  }
  gridPageDelta.store(0);
}

void LibraryListActivity::toggleCoverView() {
  app.clearTapFlash();
#if FREEINK_CAP_TOUCH
  closeSwipeDelete();
#endif
  {
    RenderLock lock(*this);
    SETTINGS.libraryCoverView = SETTINGS.libraryCoverView ? 0 : 1;
    clearCoverSlots();
    auto& nav = activeNav();
    const int keepSel = nav.selected.load();
    nav.reset(keepSel);
    nav.followOnBuild.store(true);
  }
  SETTINGS.saveToFile();
  requestUpdate();
}

// Title and author for one entry, read straight from the index. Only ever
// called for rows about to be drawn, so at most a screenful of strings exists
// at once.
bool LibraryListActivity::rowTextFor(const int entry, std::string& title, std::string& author, std::string* fileName) {
  title.clear();
  author.clear();
  if (fileName) fileName->clear();
  if (entry < pinnedCount()) {
    const RecentBook* book = storeBook(entry);
    if (!book) return false;
    title = book->title;
    author = book->author;
    if (fileName) *fileName = book->path;
    return true;
  }
  const uint16_t ordinal = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(entry)));
  library::ClixRecord record{};
  if (ordinal != 0xFFFF && index.readRecord(ordinal, record)) {
    // The build already decided both fields — from the book's own metadata when
    // it has any, and with one spelling chosen per author across the library.
    // Re-parsing the name here would throw that away, and only works while the
    // name still looks like "Title - Author".
    if (!index.readAuthor(record, author)) author.clear();
    // The stored title when the book gave one, the filename otherwise.
    if (!index.readTitle(record, title) || title.empty()) index.readName(record, title);
    if (fileName) index.readName(record, *fileName);
  }
  if (title.empty()) title = tr(STR_LIBRARY_UNKNOWN_TITLE);
  return true;
}

bool LibraryListActivity::handleCustomInput() {
  pumpCovers();
  if (tabVisibilityPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return true;
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return true;

  if (lockNextConfirmRelease && mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    lockNextConfirmRelease = false;
    return true;
  }
  if (lockNextBackRelease && mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    lockNextBackRelease = false;
    return true;
  }

  if (coverViewActive() && listCount() > 0) {
    const auto swipe = mappedInput.wasSwipe();
    int step = 0;
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Left) step = 1;
    if (swipe == MappedInputManager::SwipeDir::Down || swipe == MappedInputManager::SwipeDir::Right) step = -1;
    if (step != 0) {
      // At either end there is nothing to repaint. The page is only known while no render is changing it.
      RenderLock lock(RenderLock::Mode::Try);
      if (lock.ownsLock()) {
        const int page = activeNav().top / gridPageItems + gridPageDelta.load() + step;
        if (page < 0 || page > (listCount() - 1) / gridPageItems) return true;
      }
      gridPageDelta.fetch_add(step);
      requestUpdate();
      return true;
    }
  }

  return false;
}

bool LibraryListActivity::handleButtons() {
  if (!tabsFocused()) tabBarGearFocused = false;
  const int count = listCount();

  // Every hold action fires at the threshold, mid-hold, including the ones
  // that open a dialog (remove-recent, delete). The release that follows is
  // armed as suppressed by wasLongPressed() and consumed globally by
  // ActivityManager::loop() before any activity runs, so it cannot land in
  // the freshly opened confirmation and select its default.
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, LONG_PRESS_MS)) {
    if (tabsFocused()) {
      if (!degraded && !tabBarGearFocused) toggleSortDirection();
    } else if (isRecentSort(sortOrder)) {
      showRecentBookOptions(selectedEntry());
    } else if (deleteEligible()) {
      if (count > 0) promptDeleteBook(selectedEntry());
    } else if (!groupsCollapsed && groupable()) {
      collapseGroups(selectedEntry());
    } else {
      activateIndex(selectedEntry());
    }
    return true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    handleBackAction();
    return true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (tabsFocused()) {
      if (tabBarGearFocused) {
        openTabPicker(true);
      } else {
        stepTab(1);
      }
      return true;
    }
    if (count > 0) activateIndex(selectedEntry());
    return true;
  }

  return false;
}

void LibraryListActivity::navigateButtons() {
  const int count = listCount();
  if (mappedInput.wasPressed(MappedInputManager::Button::NavNext) ||
      mappedInput.wasPressed(MappedInputManager::Button::NavPrevious)) {
    navigationStartedOnTabs = tabsFocused();
  }
  buttonNavigator.onNextPress([this, count] {
    if (count > 0) moveRingTo(ringPos() == count ? 1 : ringPos() + 1);
  });
  buttonNavigator.onPreviousPress([this, count] {
    if ((!navigationStartedOnTabs || degraded) && count > 0) {
      moveRingTo(ringPos() <= 1 ? count : ringPos() - 1);
    }
  });
  // Search is an activation: defer it so holding Previous can still step tabs.
  buttonNavigator.onPreviousRelease([this] {
    if (navigationStartedOnTabs && tabsFocused() && !degraded) openSearch();
  });
  // A held button steps tabs while the strip has focus (the base behaviour
  // Settings keeps) and page-jumps once the selection is down in the rows,
  // where fast travel through a long shelf is what a hold means.
  const int pageRows = coverViewActive() ? gridPageItems : activeNav().pageRows();
  buttonNavigator.onNextContinuous([this, count, pageRows] {
    if (navigationStartedOnTabs) {
      activeNav().selected = 0;
      stepTab(1);
    } else if (count > 0) {
      moveRingTo(ButtonNavigator::nextPageIndex(selectedEntry(), count, pageRows) + 1);
    }
  });
  buttonNavigator.onPreviousContinuous([this, count, pageRows] {
    if (navigationStartedOnTabs) {
      activeNav().selected = 0;
      stepTab(-1);
    } else if (count > 0) {
      moveRingTo(ButtonNavigator::previousPageIndex(selectedEntry(), count, pageRows) + 1);
    }
  });
}

void LibraryListActivity::buildRows(UiScreen& screen) {
  auto& nav = activeNav();
  const int count = listCount();
  const bool inSeriesList = seriesActive() && openSeries < 0;
  const bool inSeriesBooks = seriesActive() && openSeries >= 0;
  const bool authorGrouped = isAuthorSort(sortOrder);
  const bool grouped = !isRecentSort(sortOrder) && !seriesActive();

  fui::ListProps props = makeListProps();
  props.count = static_cast<uint16_t>(count);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = 2;
  // Breathing room between rows; the dense theme default packs the two-line
  // rows edge-to-edge.
  props.rowGap = std::max<int16_t>(screen.theme().listRowGap, 6);
  props.headerUnderline = false;
  syncTabListViewport(screen, props);

  // Keep one extra entry in the reusable window for a clipped trailing row.
  const size_t cap = static_cast<size_t>(nav.visibleRows > 0 ? nav.visibleRows : 1) + 1;
  if (winTitles.size() < cap) winTitles.resize(cap);
  if (winAuthors.size() < cap) winAuthors.resize(cap);
  if (winValues.size() < cap) winValues.resize(cap);
  if (!showingGroups() && winHeaders.size() < cap) winHeaders.resize(cap);
  winItems.clear();
  if (winItems.capacity() < cap) winItems.reserve(cap);

  int rows = 0;
  int headers = 0;
  uint32_t previousInitial = 0;
  std::string rowFile;
  rowFile.reserve(128);
  // Capture this after syncTabListViewport(), which may clamp nav.top.
  const int windowStart = static_cast<int>(props.topIndex);
  for (int entry = windowStart; entry < count && rows < static_cast<int>(cap); entry++) {
    std::string& title = winTitles[static_cast<size_t>(rows)];
    std::string& author = winAuthors[static_cast<size_t>(rows)];
    std::string& val = winValues[static_cast<size_t>(rows)];
    val.clear();
    fui::ListItem item;
    if (groupsCollapsed) {
      const int bookEntry = groupStarts[entry];
      if (authorGrouped) {
        rowTextFor(bookEntry, title, author);
        formatAuthorHeading(author, title);
      } else {
        formatInitialHeading(titleInitialFor(bookEntry), title);
      }
    } else if (inSeriesList) {
      title = catalog.groupName(entry);
      char countBuf[16];
      snprintf(countBuf, sizeof(countBuf), "(%d)", catalog.bookCount(entry));
      val = countBuf;
      item.value = val.c_str();
    } else {
      if (!rowTextFor(entry, title, author, &rowFile)) continue;
      if (inSeriesBooks) {
        const auto rank = catalog.rankAt(openSeries, entry);
        if (rank.has_value()) {
          char rankBuf[24];
          snprintf(rankBuf, sizeof(rankBuf), "#%g", static_cast<double>(*rank));
          val = rankBuf;
          item.value = val.c_str();
        }
        if (!author.empty()) item.subtitle = author.c_str();
      } else {
        uint32_t initial = 0;
        bool startsGroup = false;
        if (authorGrouped) {
          startsGroup = rows == 0 || author != winAuthors[static_cast<size_t>(rows - 1)];
        } else if (grouped) {
          initial = titleInitialFor(entry);
          startsGroup = rows == 0 || initial != previousInitial;
          previousInitial = initial;
        }
        if (startsGroup) {
          std::string& heading = winHeaders[static_cast<size_t>(headers++)];
          if (authorGrouped)
            formatAuthorHeading(author, heading);
          else
            formatInitialHeading(initial, heading);
          item.sectionHeading = heading.c_str();
        }
        if (!authorGrouped && !author.empty()) item.subtitle = author.c_str();
      }
    }

    item.label = title.c_str();
    // Group headings stay bare; every book row gets its file-type icon.
    if (!showingGroups() && !rowFile.empty()) item.icon = listIconFor(UITheme::getFileIcon(rowFile), 32);
    item.actionValue = static_cast<int16_t>(entry);
    winItems.push_back(item);
    rows++;
  }

  props.items = winItems.data();
  props.itemsWindowFirst = static_cast<uint16_t>(windowStart);
  props.itemsWindowCount = static_cast<uint16_t>(winItems.size());
#if FREEINK_CAP_TOUCH
  configureSwipeDelete(screen, props);
#endif
  screen.list(props);
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  const int next = nav.drawnRows;
  const auto body = screen.body();
  LOG_DBG("LIB", "page tab=%d top=%d full=%d loaded=%d body=%d..%d next=%d title=%s", activeTabIndex, windowStart,
          nav.drawnRows, rows, body.y, body.bottom(),
          next < rows ? winItems[static_cast<size_t>(next)].actionValue : -1,
          next < rows ? winItems[static_cast<size_t>(next)].label : "<none>");
  LOG_DBG("LIB", "page first=%d title=%s", rows > 0 ? winItems[0].actionValue : -1,
          rows > 0 ? winItems[0].label : "<none>");
#endif
}

void LibraryListActivity::formatInitialHeading(uint32_t initial, std::string& out) {
  out.clear();
  if (initial == 0) {
    out.push_back('#');
    return;
  }
  if (initial >= 'a' && initial <= 'z') initial -= 'a' - 'A';
  utf8AppendCodepoint(initial, out);
}

void LibraryListActivity::formatAuthorHeading(const std::string& author, std::string& out) const {
  out = author.empty() ? std::string(tr(STR_LIBRARY_UNKNOWN_AUTHOR)) : author;
  if (author.empty()) return;
  const size_t lastSpace = out.find_last_of(' ');
  if (lastSpace != std::string::npos && lastSpace + 1 < out.size()) {
    out = out.substr(lastSpace + 1) + ", " + out.substr(0, lastSpace);
  }
}

void LibraryListActivity::buildHeader(UiScreen& screen) {
  CatalogHeaderButton search;
  CatalogHeaderButton toggleView;
  if (!degraded) {
    // Both touch actions sit together on the right; button boards reach
    // rebuild through the row options menu.
    search = {fui::bitmapFromIcon(icon_search_32), ACTION_SEARCH};
    if (mappedInput.hasTouch() && !groupsCollapsed) {
      toggleView = {fui::bitmapFromIcon(coverViewActive() ? icon_list_32 : icon_layout_grid_32), ACTION_TOGGLE_VIEW};
    }
  }
  catalogScreenHeader(screen, renderer, headerTitle(), search, toggleView, ACTION_BACK);
}

void LibraryListActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // The position readout owns the line above the hints; rows must not overlap
  // it.
  constexpr int READOUT_GAP = 4;  // the list's fold sits just above the readout's line box
  const int16_t readoutReserved = static_cast<int16_t>(renderer.getLineHeight(SMALL_FONT_ID) + READOUT_GAP);
  const Rect area = UITheme::getContentArea(renderer);
  const auto bottomInset = static_cast<int16_t>(renderer.getScreenHeight() - area.y - area.height);
  buildHeader(screen);
  screen.setContentMarginFromScreen(
      fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                  static_cast<int16_t>(bottomInset + metrics.buttonHintsHeight + readoutReserved), 0});

  if (!degraded) buildTabBar(screen);
  if (listCount() == 0) {
    const char* message = tr(STR_LIBRARY_NO_RESULTS);
    if (filterFailed) {
      message = tr(STR_LIBRARY_SEARCH_UNAVAILABLE);
    } else if (seriesActive()) {
      message = SETTINGS.libraryUseMetadata == 0 ? tr(STR_LIBRARY_SERIES_NEEDS_METADATA) : tr(STR_LIBRARY_NO_SERIES);
    } else if (openedOnly() && index.bookCount() > 0) {
      message = tr(STR_LIBRARY_NO_OPENED);
    } else if (query.empty()) {
      message = tr(STR_LIBRARY_EMPTY);
    }
    screen.centeredText(message);
    return;
  }
  if (coverViewActive()) {
    buildGrid(screen);
  } else {
    buildRows(screen);
  }
}

bool LibraryListActivity::resolveCoverEntry(const int entry, std::string& path, std::string& label,
                                            std::string& pattern) {
  path.clear();
  label.clear();
  pattern.clear();
  if (entry < 0 || entry >= listCount()) return false;

  if (seriesActive() && openSeries < 0) {
    label = catalog.groupName(entry);
    char countBuf[16];
    snprintf(countBuf, sizeof(countBuf), " (%d)", catalog.bookCount(entry));
    label += countBuf;
    const uint16_t ord = catalog.ordinalAt(entry, 0);
    library::ClixRecord record{};
    if (ord != 0xFFFF && index.isOpen() && index.readRecord(ord, record) && index.readPath(record, path)) {
      pattern = bookthumb::pathPatternFast(path, record.fileSize, record.modificationTime);
    }
    return true;
  }

  if (entry < pinnedCount()) {
    const RecentBook* book = storeBook(entry);
    if (!book) return false;
    path = book->path;
    label = book->title;
    // Not the stored pattern: it still names the old cover after the file was replaced.
    const int pin = isDescending(sortOrder) ? entry : pinnedTotal - 1 - entry;
    pattern = pinnedFileSizes[pin] > 0
                  ? bookthumb::pathPatternFast(path, pinnedFileSizes[pin], pinnedModificationTimes[pin])
                  : bookthumb::pathPattern(path);
    return true;
  }

  // Single CLIX record read for title + path + (fileSize, modificationTime)
  // so Cover View never opens the .epub file just to derive its cache path.
  std::string title;
  if (index.isOpen()) {
    const uint16_t ord = index.ordinalForRow(sortOrder, static_cast<uint16_t>(rowFor(entry)));
    library::ClixRecord record{};
    if (ord != 0xFFFF && index.readRecord(ord, record)) {
      if (!index.readTitle(record, title) || title.empty()) index.readName(record, title);
      if (index.readPath(record, path) && !path.empty()) {
        pattern = bookthumb::pathPatternFast(path, record.fileSize, record.modificationTime);
      }
    }
  }
  if (title.empty()) title = tr(STR_LIBRARY_UNKNOWN_TITLE);

  if (seriesActive() && openSeries >= 0) {
    const auto rank = catalog.rankAt(openSeries, entry);
    if (rank.has_value()) {
      char rankBuf[24];
      snprintf(rankBuf, sizeof(rankBuf), "#%g ", static_cast<double>(*rank));
      label = std::string(rankBuf) + title;
    } else {
      label = std::move(title);
    }
  } else {
    label = std::move(title);
  }
  return true;
}

bool LibraryListActivity::paintGridCover(fui::DrawTarget& target, const fui::Rect rect, const size_t slotIndex) {
  constexpr int16_t SHADOW_OFFSET = 2;
  const auto ink = fui::Paint::solid(fui::Color::Black);
  target.fill(fui::Rect{rect.right(), static_cast<int16_t>(rect.y + SHADOW_OFFSET), SHADOW_OFFSET, rect.height}, ink);
  target.fill(fui::Rect{static_cast<int16_t>(rect.x + SHADOW_OFFSET), rect.bottom(), rect.width, SHADOW_OFFSET}, ink);
  if (slotIndex >= MAX_GRID_SLOTS) return false;
  const auto& slot = coverSlots[slotIndex];
  if (slot.state != CoverSlot::State::Ready || slot.pattern.empty() || gridThumbHeight <= 0) return false;
  const std::string thumbPath = bookthumb::thumbPathFor(slot.pattern, gridThumbHeight);
  return !thumbPath.empty() && coverCache.paintByPath(rect, thumbPath);
}

void LibraryListActivity::buildGrid(UiScreen& screen) {
  coversArrived = false;
  coverCache.prepare();
  auto& nav = activeNav();
  const int count = listCount();
  if (count <= 0) return;

  const bool landscape = renderer.getScreenWidth() > renderer.getScreenHeight();
  const uint8_t cols = landscape ? 5 : 3;
  const uint8_t rows = landscape ? 1 : 2;
  const int pageItems = static_cast<int>(cols) * static_cast<int>(rows);
  gridPageItems = pageItems;

  const auto& theme = screen.theme();
  const fui::Rect body = screen.body().inset(fui::Insets{theme.spaceSm, 8, 4, 8});

  fui::CoverGridProps grid;
  grid.columns = cols;
  grid.columnLayout = fui::CoverGridColumnLayout::SpaceBetween;
  grid.gap = 8;
  grid.rowGap = 8;
  grid.labelGap = 4;
  grid.titleText = theme.smallText;
  grid.titleText.maxLines = 2;
  grid.titleText.align = fui::TextAlign::Center;
  grid.labelAlign = fui::TextAlign::Center;
  grid.labelFollowsCover = false;
  grid.cellInset = fui::Insets{4, 4, 4, 4};

  const int lineHeight = std::max(1, static_cast<int>(screen.target().lineHeight(grid.titleText.font)));
  // Always pass constant pageItems so cover size stays identical on partial last pages.
  if (!fui::fitCoverGrid(body, pageItems, lineHeight, 400, grid)) return;

  const int newThumbHeight = std::max(1, static_cast<int>(grid.coverSize.height) + 8);
  if (newThumbHeight != gridThumbHeight) {
    gridThumbHeight = newThumbHeight;
    clearCoverSlots();
  }

  const int maxTop = ((count - 1) / pageItems) * pageItems;
  int top = nav.top;
  int selEntry = selectedEntry();
  const int pageDelta = gridPageDelta.exchange(0);
  if (pageDelta != 0) {
    nav.followOnBuild.store(false);
    const int previousTop = top;
    top = std::clamp(top + pageDelta * pageItems, 0, maxTop);
    top = (top / pageItems) * pageItems;
    if (top != previousTop) {
      selEntry = top;
      nav.selected.store(top + 1);
    }
  } else if (nav.followOnBuild.exchange(false)) {
    top = static_cast<int>(fui::coverGridTopIndexFor(static_cast<uint16_t>(std::clamp(selEntry, 0, count - 1)),
                                                     static_cast<uint16_t>(count), cols,
                                                     static_cast<uint16_t>(pageItems)));
  } else {
    top = std::clamp(top, 0, maxTop);
    top = (top / pageItems) * pageItems;
  }
  gridTopIndex = top;

  const int drawn = std::min(pageItems, count - top);
  for (size_t i = 0; i < MAX_GRID_SLOTS; ++i) {
    auto& slot = coverSlots[i];
    if (static_cast<int>(i) >= drawn) {
      if (slot.state != CoverSlot::State::Empty) {
        slot.entryIndex = -1;
        slot.path.clear();
        slot.label.clear();
        slot.pattern.clear();
        slot.state = CoverSlot::State::Empty;
      }
      continue;
    }

    const int entry = top + static_cast<int>(i);
    if (slot.entryIndex == entry && slot.state != CoverSlot::State::Empty) {
      // pumpCovers() stops asking while the grid is hidden.
      if (slot.state == CoverSlot::State::Pending) coversPending.store(true);
      continue;
    }

    std::string path, label, pattern;
    resolveCoverEntry(entry, path, label, pattern);
    slot.entryIndex = entry;
    slot.label = std::move(label);
    if (slot.path != path || slot.pattern != pattern || slot.state == CoverSlot::State::Empty) {
      slot.path = std::move(path);
      slot.pattern = std::move(pattern);
      if (slot.path.empty() || slot.pattern.empty() || coverUnavailable.count(slot.path) > 0) {
        slot.state = CoverSlot::State::None;
      } else {
        const std::string thumbPath = bookthumb::thumbPathFor(slot.pattern, gridThumbHeight);
        if (coverWorker.isMaking(slot.path)) {
          slot.state = CoverSlot::State::Pending;
          coversPending.store(true);
        } else if (coverCache.hasCachedPath(thumbPath)) {
          slot.state = CoverSlot::State::Ready;
        } else {
          switch (bookthumb::probe(slot.pattern, gridThumbHeight)) {
            case bookthumb::Probe::Ready:
              slot.state = CoverSlot::State::Ready;
              break;
            case bookthumb::Probe::NoCover:
              slot.state = CoverSlot::State::None;
              if (coverUnavailable.size() < 512) coverUnavailable.insert(slot.path);
              break;
            case bookthumb::Probe::Missing:
              slot.state = CoverSlot::State::Pending;
              coversPending.store(true);
              break;
          }
        }
      }
    }
  }

  grid.count = static_cast<uint16_t>(count);
  grid.topIndex = static_cast<uint16_t>(top);
  grid.selectedIndex = tabsFocused() ? -1 : static_cast<int16_t>(selEntry);
  grid.action = ACTION_ROW;
  grid.inputMask = fui::InputTouch | fui::InputLongPress;
  grid.cellStyles = theme.listRow;
  grid.cellStyles.selected.background = fui::Paint::dither(fui::Color::LightGray);
  grid.cellStyles.selected.border = fui::Paint::dither(fui::Color::LightGray);
  grid.cellStyles.selected.foreground = fui::Paint::solid(fui::Color::Black);
  grid.cellStyles.selected.radius = theme.listRowRadius;
  grid.cellStyles.active = grid.cellStyles.selected;
  grid.selectionIndicator = fui::CoverGridSelectionIndicator::CoverFrame;
  grid.selectedCoverFrameGap = 4;
  grid.selectedCoverFrameWidth = 6;
  grid.scrollIndicator = false;
  grid.itemProviderUserData = this;
  grid.itemProvider = [](uint16_t index, void* user) {
    auto* self = static_cast<LibraryListActivity*>(user);
    const int offset = static_cast<int>(index) - self->gridTopIndex;
    const bool visible = offset >= 0 && offset < static_cast<int>(MAX_GRID_SLOTS);
    const char* title = visible ? self->coverSlots[static_cast<size_t>(offset)].label.c_str() : "";
    return fui::coverGridItem(title, static_cast<int16_t>(index));
  };
  grid.coverPainterUserData = this;
  grid.coverPainter = [](fui::DrawTarget& target, fui::Rect cover, const fui::CoverGridItem&, uint16_t index,
                         void* user) {
    auto* self = static_cast<LibraryListActivity*>(user);
    const int offset = static_cast<int>(index) - self->gridTopIndex;
    if (offset < 0 || offset >= static_cast<int>(MAX_GRID_SLOTS)) return false;
    return self->paintGridCover(target, cover, static_cast<size_t>(offset));
  };

  fui::coverGrid(screen.frame(), body, grid);

  const bool selDrawn = !tabsFocused() && selEntry >= top && selEntry < top + drawn;
  nav.onListRendered(top, drawn, selDrawn);
  nav.drawnCount = count;
}

void LibraryListActivity::pumpCovers() {
  if (coverWorker.running()) {
    delay(10);  // skipLoopDelay() is on
    return;
  }
  if (!coversPending.load() && !coverWorker.done()) return;
  if (static_cast<long>(millis() - coverRetryAt) < 0) return;
  // A conversion delays leaving the screen, so none starts while the user is doing something.
  if (gpio.rawInputActive() || tabVisibilityPopup.isActive() || optionPopup.isActive()) return;
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock()) return;

  const auto giveUp = [this](const std::string& path) {
    if (coverUnavailable.size() < 512) coverUnavailable.insert(path);
  };
  if (coverWorker.done()) {
    std::string path;
    std::string pattern;
    const auto result = coverWorker.take(path, pattern);
    if (result == bookthumb::Result::NoCover || (result == bookthumb::Result::Failed && coverFailedOnce.count(path))) {
      giveUp(path);
    } else if (result == bookthumb::Result::Failed && coverFailedOnce.size() < 512) {
      coverFailedOnce.insert(path);
    }
    for (auto& slot : coverSlots) {
      if (slot.state != CoverSlot::State::Pending || slot.path != path) continue;
      if (result == bookthumb::Result::Ready) {
        if (!pattern.empty()) slot.pattern = pattern;
        slot.state = CoverSlot::State::Ready;
        coversArrived = true;
      } else {
        slot.state = CoverSlot::State::None;
      }
    }
  }

  const auto next = std::find_if(coverSlots.begin(), coverSlots.end(),
                                 [](const CoverSlot& slot) { return slot.state == CoverSlot::State::Pending; });
  const bool wanted = coverViewActive() && gridThumbHeight > 0 && next != coverSlots.end();
  coversPending.store(wanted);
  if (wanted) {
    if (coverWorker.start(next->path, gridThumbHeight)) return;
    coverRetryAt = millis() + 1000;
  }
  if (coversArrived) {
    coversArrived = false;
    if (coverViewActive()) requestUpdate();
  }
}

// "12/69 books" at the bottom right: which book is selected, out of how many.
//
// NOT a page count. How many rows fit varies with the view (author headings
// consume band height), so a page total grows and shrinks as you scroll. The
// book position is stable by construction, and it answers the question the
// reader actually has: how far in am I, and how much is left.
void LibraryListActivity::drawPositionReadout() const {
  const int count = listCount();
  if (count <= 0) return;

  char buf[32];
  const char* positionFormat = showingGroups() ? tr(STR_LIBRARY_GROUP_POSITION) : tr(STR_LIBRARY_POSITION);
  snprintf(buf, sizeof(buf), positionFormat, selectedEntry() + 1, count);
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getTextWidth(SMALL_FONT_ID, buf);
  // Bottom-right of the viewable area, clear of the bezel and rounded corner.
  const Rect area = UITheme::getContentArea(renderer);
  const int right = std::max(renderer.getScreenWidth() - area.x - area.width, bottomCornerClearance());
  const int x = renderer.getScreenWidth() - right - width - SIDE_PADDING;
  const int y = area.y + area.height - metrics.buttonHintsHeight - renderer.getLineHeight(SMALL_FONT_ID);
  renderer.drawText(SMALL_FONT_ID, x, y, buf, true);
}

const char* LibraryListActivity::headerTitle() const {
  if (!headerSearchTitle.empty()) return headerSearchTitle.c_str();
  if (seriesActive() && openSeries >= 0) return catalog.groupName(openSeries).c_str();
  return degraded ? tr(STR_LIBRARY_TITLE_UNSORTED) : tr(STR_LIBRARY);
}

void LibraryListActivity::drawHoldHelp() const {
  if (mappedInput.hasTouch() || showingGroups()) return;
  const char* help = nullptr;
  if (tabsFocused() && !degraded && !tabBarGearFocused && activeTabIndex != SERIES_TAB)
    help = tr(STR_LIBRARY_HOLD_SORT);
  else if (!tabsFocused() && isRecentSort(sortOrder) && listCount() > 0)
    help = tr(STR_LIBRARY_HOLD_OPTIONS);  // recent rows: hold opens the row menu
  else if (!tabsFocused() && deleteEligible() && listCount() > 0)
    help = tr(STR_HOLD_OPEN_TO_DELETE);
  else if (!tabsFocused() && groupable())
    help = tr(STR_LIBRARY_HOLD_GROUPS);
  if (!help) return;

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const Rect area = UITheme::getContentArea(renderer);
  const int left = std::max(area.x, bottomCornerClearance());
  const int y = area.y + area.height - metrics.buttonHintsHeight - lineHeight;
  GUI.drawHelpText(renderer,
                   Rect{left + SIDE_PADDING, y, renderer.getScreenWidth() / 2 - left - SIDE_PADDING, lineHeight}, help);
}

// OptionPopup is a self-contained modal: it owns the whole frame (hints
// included) whenever it is up, mirroring the FileBrowser pattern.
void LibraryListActivity::render(RenderLock&& lock) {
  if (tabVisibilityPopup.processRender(renderer, mappedInput)) return;
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiTabListActivity::render(std::move(lock));
}

void LibraryListActivity::drawFooter() {
  drawPositionReadout();
  drawHoldHelp();

  const bool backGoesHome = tabsFocused() && !groupsCollapsed && openSeries < 0 && query.empty();
  const char* backLabel = backGoesHome ? tr(STR_HOME) : tr(STR_BACK);
  const char* confirmLabel = showingGroups() ? tr(STR_SELECT) : tr(STR_OPEN);
  const bool canSearch = tabsFocused() && !degraded;
  const char* tabConfirm = tabBarGearFocused ? tr(STR_SELECT) : tr(STR_TOGGLE);
  const auto labels = mappedInput.mapLabels(backLabel, tabsFocused() ? tabConfirm : confirmLabel,
                                            canSearch ? tr(STR_SEARCH) : tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
