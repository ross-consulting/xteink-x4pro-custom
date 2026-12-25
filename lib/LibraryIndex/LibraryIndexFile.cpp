#include "LibraryIndexFile.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "LibraryText.h"

namespace library {
namespace {
constexpr uint32_t SCAN_WINDOW_BYTES = 4096;
constexpr uint32_t FOLDER_WINDOW_BYTES = 512;
constexpr uint32_t BLOB_WINDOW_BYTES = 2 * CLIX_ALIGN;
}  // namespace

LibraryIndexFile::~LibraryIndexFile() { close(); }

bool LibraryIndexFile::open(const char* path) { return openImpl(path, false); }

bool LibraryIndexFile::openForReconciliation(const char* path) { return openImpl(path, true); }

bool LibraryIndexFile::openImpl(const char* path, const bool acceptStaleFold) {
  close();
  readFailed = false;
  if (!Storage.openFileForRead("LIBIDX", path, file)) {
    readFailed = true;
    return false;
  }

  if (file.read(&head, sizeof(head)) != static_cast<int>(sizeof(head))) {
    readFailed = true;
    lastValidity = ClixValidity::SizeMismatch;
    file.close();
    return false;
  }

  lastValidity =
      acceptStaleFold ? validateHeaderStructure(head, file.fileSize64()) : validateHeader(head, file.fileSize64());
  if (lastValidity != ClixValidity::Ok) {
    LOG_INF("LIBIDX", "index rejected: %s", clixValidityName(lastValidity));
    file.close();
    return false;
  }
  opened = true;
  return true;
}

void LibraryIndexFile::close() {
  if (file.isOpen()) file.close();
  opened = false;
  setBuffered(false);
}

bool LibraryIndexFile::Window::allocate(const uint32_t bytes) {
  if (data) return true;
  data = makeUniqueNoThrow<uint8_t[]>(bytes);
  capacity = data ? bytes : 0;
  length = 0;
  return static_cast<bool>(data);
}

void LibraryIndexFile::Window::release() {
  data.reset();
  capacity = 0;
  length = 0;
}

bool LibraryIndexFile::Window::holds(const uint32_t offset, const size_t len) const {
  return offset >= start && offset - start <= length && len <= length - (offset - start);
}

void LibraryIndexFile::setBuffered(const bool on) {
  folderWindow.release();
  recordWindow.release();
  nameWindow.release();
  buffered = on && opened;
  if (!buffered) return;
  if (!recordWindow.allocate(SCAN_WINDOW_BYTES) || !nameWindow.allocate(SCAN_WINDOW_BYTES)) {
    LOG_ERR("LIBIDX", "OOM: scan buffers; reading directly");
  }
}

void LibraryIndexFile::prefetchNames(const ClixRecord& record) {
  if (!opened || buffered || record.nameOff >= head.nameLen || !nameWindow.allocate(BLOB_WINDOW_BYTES)) return;
  const uint32_t offset = head.nameStart + record.nameOff;
  // Up to the end of the next sector; a longer blob is finished with direct reads.
  fillWindow(nameWindow, offset, BLOB_WINDOW_BYTES - offset % CLIX_ALIGN);
}

LibraryIndexFile::Window* LibraryIndexFile::windowFor(const uint32_t offset) {
  Window* window = nullptr;
  if (offset >= head.nameStart) {
    window = &nameWindow;
  } else if (offset >= head.recordStart && offset < head.permStart) {
    window = &recordWindow;
  } else if (offset >= head.folderStart && offset < head.recordStart) {
    window = &folderWindow;
  }
  return window != nullptr && window->data ? window : nullptr;
}

// Never asks for bytes past the end of the file. A failure here is not an I/O
// error yet: the caller still tries the exact read.
bool LibraryIndexFile::fillWindow(Window& window, const uint32_t offset, const uint32_t len) {
  window.length = 0;
  if (offset >= head.selfSize) return false;
  const uint32_t want = std::min({len, window.capacity, head.selfSize - offset});
  if (!file.seekSet(offset) || file.read(window.data.get(), want) != static_cast<int>(want)) return false;
  window.start = offset;
  window.length = want;
  return true;
}

bool LibraryIndexFile::readAt(const uint32_t offset, void* dst, const size_t len) {
  if (!opened) return false;
  if (Window* const window = windowFor(offset); window != nullptr && len <= window->capacity) {
    // A prefetched name blob is not read ahead: outside a scan the next name is elsewhere.
    if (!window->holds(offset, len) && (buffered || window != &nameWindow)) {
      const uint32_t sector = offset - offset % CLIX_ALIGN;
      const bool fits = offset - sector + len <= window->capacity;
      fillWindow(*window, fits ? sector : offset, window->capacity);
    }
    if (window->holds(offset, len)) {
      memcpy(dst, window->data.get() + (offset - window->start), len);
      return true;
    }
  }
  // Every offset handed to this function comes from the header, and the header
  // was validated against the real file size, so a short read means the card
  // changed under us rather than a bad computation.
  if (!file.seekSet(offset) || file.read(dst, len) != static_cast<int>(len)) {
    readFailed = true;
    return false;
  }
  return true;
}

uint16_t LibraryIndexFile::ordinalForRow(const SortOrder order, const uint16_t row) {
  constexpr uint16_t NONE = 0xFFFF;
  if (!opened || row >= head.bookCount) return NONE;

  switch (order) {
    case SortOrder::TitleAsc:
      // The record section IS in title order, so this costs no storage and no
      // read at all.
      return row;
    case SortOrder::TitleDesc:
      return static_cast<uint16_t>(head.bookCount - 1 - row);
    case SortOrder::AuthorAsc:
    case SortOrder::AuthorDesc: {
      const uint16_t k = order == SortOrder::AuthorAsc ? row : static_cast<uint16_t>(head.bookCount - 1 - row);
      uint16_t ordinal = NONE;
      return readAt(authorOrderOffset(head, k), &ordinal, sizeof(ordinal)) && ordinal < head.bookCount ? ordinal : NONE;
    }
    case SortOrder::RecentAsc:
    case SortOrder::RecentDesc: {
      // arrivalOrder runs oldest first, so both directions share one on-disk
      // permutation.
      const uint16_t k = order == SortOrder::RecentAsc ? row : static_cast<uint16_t>(head.bookCount - 1 - row);
      uint16_t ordinal = NONE;
      return readAt(arrivalOrderOffset(head, k), &ordinal, sizeof(ordinal)) && ordinal < head.bookCount ? ordinal
                                                                                                        : NONE;
    }
  }
  return NONE;
}

bool LibraryIndexFile::recentRowsFor(const BookIdentity* books, const size_t count, uint16_t* outRows) {
  constexpr uint16_t NONE = 0xFFFF;
  for (size_t i = 0; i < count; i++) outRows[i] = NONE;
  if (!opened || count == 0 || count > MAX_IDENTITY_LOOKUPS || head.bookCount == 0) return opened;

  constexpr size_t CHUNK_RECORDS = 32;  // 4096 bytes, the aligned-tile size
  auto chunk = makeUniqueNoThrow<uint8_t[]>(CHUNK_RECORDS * sizeof(ClixRecord));
  if (!chunk) {
    LOG_ERR("LIBIDX", "OOM: %u-byte lookup chunk", static_cast<unsigned>(CHUNK_RECORDS * sizeof(ClixRecord)));
    return false;
  }

  // Pass 1: record section, matching sizes in the chunk and confirming the few
  // size hits against the stored path hash.
  uint16_t ordinals[MAX_IDENTITY_LOOKUPS];
  for (size_t i = 0; i < count; i++) ordinals[i] = NONE;
  size_t unresolved = count;
  for (uint16_t base = 0; base < head.bookCount && unresolved > 0; base += CHUNK_RECORDS) {
    const uint16_t batch = std::min<uint16_t>(CHUNK_RECORDS, head.bookCount - base);
    if (!readAt(recordOffset(head, base), chunk.get(), batch * sizeof(ClixRecord))) return false;
    for (uint16_t r = 0; r < batch && unresolved > 0; r++) {
      // memcpy, not a cast: the chunk buffer has no alignment guarantee for the
      // record's 32-bit fields.
      ClixRecord record;
      memcpy(&record, chunk.get() + r * sizeof(ClixRecord), sizeof(ClixRecord));
      uint64_t hash = 0;
      bool hashRead = false;
      for (size_t i = 0; i < count; i++) {
        if (ordinals[i] != NONE) continue;
        // Size 0 means the caller could not stat the file (the index handle
        // may be the only reader the card allows); the hash alone decides.
        if (books[i].fileSize != 0 && books[i].fileSize != record.fileSize) continue;
        if (!hashRead) {
          if (record.nameOff > head.nameLen) break;  // unvalidated record; skip it
          if (!readPathHash(record, hash)) return false;
          hashRead = true;
        }
        if (books[i].pathHash == hash) {
          ordinals[i] = base + r;
          unresolved--;
        }
      }
    }
  }

  // Pass 2: arrival permutation, translating matched ordinals to ascending
  // rows.
  for (uint16_t base = 0; base < head.bookCount && unresolved < count; base += CHUNK_RECORDS * 2) {
    const uint16_t batch = std::min<uint16_t>(CHUNK_RECORDS * 2, head.bookCount - base);
    if (!readAt(arrivalOrderOffset(head, base), chunk.get(), batch * sizeof(uint16_t))) return false;
    for (uint16_t k = 0; k < batch; k++) {
      uint16_t ordinal;
      memcpy(&ordinal, chunk.get() + k * sizeof(uint16_t), sizeof(uint16_t));
      for (size_t i = 0; i < count; i++) {
        if (ordinals[i] != NONE && ordinals[i] == ordinal) outRows[i] = base + k;
      }
    }
  }
  return true;
}

bool LibraryIndexFile::readRecord(const uint16_t ordinal, ClixRecord& out) {
  if (!opened || ordinal >= head.bookCount) return false;
  if (!readAt(recordOffset(head, ordinal), &out, sizeof(out))) return false;

  // Clamp here, at the single point every record enters the program. These
  // lengths come off an SD card that the user can write to and that can rot: a
  // foldLen of 255 against a 96-byte field sends a string_view 159 bytes past the
  // end of the record, and callers build views from them without looking. Fixing
  // it at each call site would mean fixing it again at the next one.
  out.foldLen = static_cast<uint8_t>(std::min<size_t>(out.foldLen, CLIX_FOLD_BYTES));
  out.authorKeyLen = static_cast<uint8_t>(std::min<size_t>(out.authorKeyLen, CLIX_AUTHOR_KEY_BYTES));
  if (out.metadataStatus > CLIX_METADATA_FAILED) return false;
  // nameOff is u32 and every reader adds a length to it before comparing against
  // the section size. A forged value near the top of the range wraps that sum and
  // passes the bounds check it was supposed to fail, so it is rejected here
  // instead — the one place that can, before any arithmetic touches it.
  if (out.nameOff > head.nameLen) {
    out.nameLen = 0;
    out.nameOff = 0;
  }
  return true;
}

bool LibraryIndexFile::readName(const ClixRecord& record, std::string& out) {
  out.clear();
  if (!opened || record.nameLen == 0) return false;
  if (record.nameOff > head.nameLen || sizeof(uint64_t) > head.nameLen - record.nameOff ||
      record.nameLen > head.nameLen - record.nameOff - sizeof(uint64_t))
    return false;
  out.resize(record.nameLen);
  return readAt(head.nameStart + record.nameOff + sizeof(uint64_t), out.data(), record.nameLen);
}

bool LibraryIndexFile::readPathHash(const ClixRecord& record, uint64_t& out) {
  out = 0;
  if (!opened) return false;
  if (record.nameOff > head.nameLen || sizeof(out) > head.nameLen - record.nameOff) {
    readFailed = true;
    return false;
  }
  return readAt(head.nameStart + record.nameOff, &out, sizeof(out));
}

bool LibraryIndexFile::readBlobField(const ClixRecord& record, const uint8_t field, std::string& out) {
  out.clear();
  if (!opened || record.nameLen == 0) return false;
  if (record.nameOff > head.nameLen || sizeof(uint64_t) > head.nameLen - record.nameOff ||
      record.nameLen > head.nameLen - record.nameOff - sizeof(uint64_t))
    return false;

  uint32_t at = record.nameOff + sizeof(uint64_t) + record.nameLen;
  for (uint8_t i = 0; i <= field; i++) {
    if (at >= head.nameLen) return false;
    uint8_t len = 0;
    if (!readAt(head.nameStart + at, &len, sizeof(len))) return false;
    ++at;
    if (len > head.nameLen - at) return false;
    if (i == field) {
      out.resize(len);
      return len == 0 || readAt(head.nameStart + at, out.data(), len);
    }
    at += len;
  }
  return false;
}

bool LibraryIndexFile::readAuthor(const ClixRecord& record, std::string& out) {
  return readBlobField(record, 0, out) && !out.empty();
}

// The book's own title, after the name and the author. Absent (length 0) for a
// book that never told us one, in which case the caller shows the filename.
bool LibraryIndexFile::readTitle(const ClixRecord& record, std::string& out) {
  return readBlobField(record, 1, out) && !out.empty();
}

bool LibraryIndexFile::readSourceAuthor(const ClixRecord& record, std::string& out) {
  return readBlobField(record, 2, out);
}

bool LibraryIndexFile::readSeries(const ClixRecord& record, std::string& series, std::optional<float>& rank) {
  series.clear();
  rank.reset();
  if (!opened || record.nameLen == 0) return false;
  if (record.nameOff > head.nameLen || sizeof(uint64_t) > head.nameLen - record.nameOff ||
      record.nameLen > head.nameLen - record.nameOff - sizeof(uint64_t))
    return false;

  // Walk past fields 0 (author), 1 (title), 2 (sourceAuthor), then read 3 (series) and 4 (rank) in one pass.
  uint32_t at = record.nameOff + sizeof(uint64_t) + record.nameLen;
  for (uint8_t i = 0; i < 3; i++) {
    if (at >= head.nameLen) return false;
    uint8_t len = 0;
    if (!readAt(head.nameStart + at, &len, sizeof(len))) return false;
    ++at;
    if (len > head.nameLen - at) return false;
    at += len;
  }

  if (at >= head.nameLen) return false;
  uint8_t seriesLen = 0;
  if (!readAt(head.nameStart + at, &seriesLen, sizeof(seriesLen))) return false;
  ++at;
  if (seriesLen > head.nameLen - at) return false;
  if (seriesLen > 0) {
    series.resize(seriesLen);
    if (!readAt(head.nameStart + at, series.data(), seriesLen)) {
      series.clear();
      return false;
    }
    at += seriesLen;
  }

  if (at >= head.nameLen) {
    series.clear();
    return false;
  }
  uint8_t rankLen = 0;
  if (!readAt(head.nameStart + at, &rankLen, sizeof(rankLen))) {
    series.clear();
    return false;
  }
  ++at;
  if (rankLen == 0) return true;
  if (rankLen != sizeof(float) || rankLen > head.nameLen - at) {
    series.clear();
    return false;
  }
  float value = 0.0f;
  if (!readAt(head.nameStart + at, &value, sizeof(float))) {
    series.clear();
    return false;
  }
  if (std::isfinite(value)) rank = value;
  return true;
}

bool LibraryIndexFile::readPath(const ClixRecord& record, std::string& out) {
  out.clear();
  if (!opened || record.folderId >= head.folderCount) return false;

  // Folder records are variable length, so reaching folder n means walking the
  // n preceding length bytes. The Library's cover grid does this for every cover,
  // so the walk goes through a small buffer kept until close.
  folderWindow.allocate(FOLDER_WINDOW_BYTES);
  uint32_t offset = head.folderStart;
  const uint32_t folderEnd = head.folderStart + head.folderLen;
  for (uint16_t i = 0; i <= record.folderId; i++) {
    if (offset >= folderEnd) return false;
    uint8_t pathLen = 0;
    if (!readAt(offset, &pathLen, sizeof(pathLen)) || pathLen == 0) return false;
    if (pathLen > folderEnd - offset - 1u) return false;
    if (i == record.folderId) {
      std::string dir(pathLen, '\0');
      if (!readAt(offset + 1, dir.data(), pathLen)) return false;
      std::string name;
      if (!readName(record, name)) return false;
      out = joinLibraryPath(dir, name);
      return true;
    }
    offset += 1u + pathLen;
    if (offset >= folderEnd) return false;
  }
  return false;
}

}  // namespace library
