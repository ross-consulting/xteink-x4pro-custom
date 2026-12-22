#include "SeriesActivity.h"

#include <Epub.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>

#include <cctype>

#include "CrossPointSettings.h"
#include "activities/RenderLock.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

SeriesActivity::SeriesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Browse Series", renderer, mappedInput) {}

void SeriesActivity::onEnter() {
  RenderLock lock(*this);
  selectedGroup = -1;
  loadSeries();
  rebuildRows();
  UiListActivity::onEnter();
}

void SeriesActivity::loadSeries() {
  books.clear();
  groupStarts.clear();
  library::LibraryIndexFile index;
  const bool metadata = SETTINGS.libraryUseMetadata != 0;
  if (library::isLibraryIndexDirty() || !index.open(library::libraryIndexPath()) ||
      index.header().metadataEnabled != metadata) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, metadata) || !index.open(library::libraryIndexPath())) return;
  }

  for (uint16_t i = 0; i < index.bookCount(); ++i) {
    library::ClixRecord record;
    series::Book book;
    if (!index.readRecord(i, record) || !index.readPath(record, book.path) || !index.readTitle(record, book.title)) {
      continue;
    }
    if (book.path.size() < 5) continue;
    std::string ext = book.path.substr(book.path.size() - 5);
    for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (ext == ".epub") books.push_back(std::move(book));
  }
  index.close();

  // The index and EPUB reader must not hold concurrent SD file handles.
  for (auto& book : books) {
    Epub::SyncMetadata metadata;
    if (Epub(book.path, "/.crosspoint").loadSyncMetadata(metadata)) {
      book.series = std::move(metadata.series);
      book.rank = metadata.seriesIndex;
    }
  }
  std::erase_if(books, [](const series::Book& book) { return book.series.empty(); });
  groupStarts = series::sortAndGroup(books);
}

void SeriesActivity::rebuildRows() {
  rows.clear();
  if (books.empty()) {
    fui::ListItem empty{};
    empty.label = "No tagged EPUBs found";
    rows.push_back(empty);
    return;
  }
  if (selectedGroup < 0) {
    for (size_t g = 0; g + 1 < groupStarts.size(); ++g) {
      fui::ListItem row{};
      row.label = books[groupStarts[g]].series.c_str();
      rows.push_back(row);
    }
  } else {
    for (size_t i = groupStarts[selectedGroup]; i < groupStarts[selectedGroup + 1]; ++i) {
      fui::ListItem row{};
      row.label = books[i].title.c_str();
      rows.push_back(row);
    }
  }
}

int SeriesActivity::listCount() const { return static_cast<int>(rows.size()); }

const char* SeriesActivity::headerTitle() const {
  return selectedGroup < 0 ? "Browse Series" : books[groupStarts[selectedGroup]].series.c_str();
}

void SeriesActivity::activateIndex(const int index) {
  if (books.empty() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (selectedGroup >= 0) {
    onSelectBook(books[groupStarts[selectedGroup] + index].path);
    return;
  }
  RenderLock lock(*this);
  selectedGroup = index;
  nav.reset();
  rebuildRows();
  requestUpdate(true);
}

void SeriesActivity::onBackButton() {
  if (selectedGroup < 0) {
    finish();
    return;
  }
  RenderLock lock(*this);
  const int previous = selectedGroup;
  selectedGroup = -1;
  nav.reset();
  rebuildRows();
  moveSelectionTo(previous);
  requestUpdate(true);
}

void SeriesActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  fui::ListProps props;
  props.items = rows.data();
  props.count = static_cast<int>(rows.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}
