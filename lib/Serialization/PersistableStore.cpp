#include "PersistableStore.h"

#include <HalStorage.h>
#include <Logging.h>
#include <ObfuscationUtils.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace {
struct PsramFirstAllocator final : ArduinoJson::Allocator {
  void* allocate(const size_t size) override {
    return heap_caps_malloc_prefer(size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_DEFAULT);
  }
  void deallocate(void* ptr) override { heap_caps_free(ptr); }
  void* reallocate(void* ptr, const size_t size) override {
    return heap_caps_realloc_prefer(ptr, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_DEFAULT);
  }
};

// ArduinoJson reader over a file. ok() is false when the card returned fewer bytes than the file holds.
class FileReader {
 public:
  explicit FileReader(HalFile& file) : file(file), remaining(file.fileSize()) {}

  int read() {
    if (pos == length && !refill()) return -1;
    return static_cast<unsigned char>(buffer[pos++]);
  }
  size_t readBytes(char* out, const size_t count) {
    size_t done = 0;
    while (done < count) {
      const int c = read();
      if (c < 0) break;
      out[done++] = static_cast<char>(c);
    }
    return done;
  }
  bool ok() const { return !failed; }

 private:
  bool refill() {
    if (failed || remaining == 0) return false;
    const int got = file.read(buffer, std::min(sizeof(buffer), remaining));
    if (got <= 0) {
      failed = true;
      return false;
    }
    remaining -= static_cast<size_t>(got);
    pos = 0;
    length = static_cast<size_t>(got);
    return true;
  }

  HalFile& file;
  size_t remaining;
  size_t pos = 0;
  size_t length = 0;
  bool failed = false;
  char buffer[128];
};

// ArduinoJson's own String writer drops the reserved memory first and then grows in tiny steps.
class StringAppender {
 public:
  explicit StringAppender(String& out) : out(out) {}

  size_t write(const uint8_t c) {
    if (length == sizeof(buffer) && !flush()) return 0;
    buffer[length++] = static_cast<char>(c);
    return 1;
  }
  size_t write(const uint8_t* text, const size_t count) {
    size_t done = 0;
    while (done < count && write(text[done]) == 1) ++done;
    return done;
  }
  bool flush() {
    if (length > 0 && !out.concat(buffer, length)) return false;
    length = 0;
    return true;
  }

 private:
  String& out;
  size_t length = 0;
  char buffer[128];
};
}  // namespace

ArduinoJson::Allocator* PersistableStoreBase::documentAllocator() {
  static PsramFirstAllocator allocator;
  return &allocator;
}

PersistableStoreBase::DocRead PersistableStoreBase::streamDocFromFile(const char* path, JsonDocument& doc) {
  const std::string backup = std::string(path) + ".bak";
  const auto load = [&doc](const char* source) {
    HalFile file;
    if (!Storage.openFileForRead("PERSIST", source, file)) return DocRead::Unreadable;
    FileReader reader(file);
    const auto error = deserializeJson(doc, reader);
    const bool complete = reader.ok();
    file.close();
    if (!error) return DocRead::Loaded;
    LOG_ERR("PERSIST", "Cannot load %s: %s", source, error.c_str());
    return !complete || error == DeserializationError::NoMemory ? DocRead::Unreadable : DocRead::Corrupt;
  };

  const bool hasBackup = Storage.exists(backup.c_str());
  if (Storage.exists(path)) {
    const DocRead result = load(path);
    if (result != DocRead::Corrupt || !hasBackup) return result;
  } else if (!hasBackup) {
    // exists() is also false when the card does not answer; then the folder is missing too.
    return Storage.exists("/.crosspoint") ? DocRead::Missing : DocRead::Unreadable;
  }
  return load(backup.c_str());
}

bool PersistableStoreBase::writeDocToFile(const char* path, const JsonDocument& doc) {
  Storage.mkdir("/.crosspoint");
  const size_t size = measureJson(doc);
  String json;
  bool complete = json.reserve(size);
  if (complete) {
    StringAppender out(json);
    serializeJson(doc, out);
    complete = out.flush() && json.length() == size;
  }
  // A short result must not replace the file.
  if (!complete) {
    LOG_ERR("PERSIST", "Out of memory writing %s", path);
    return false;
  }
  if (!Storage.writeFile(path, json)) {
    LOG_ERR("PERSIST", "Failed to write %s", path);
    return false;
  }
  return true;
}

bool PersistableStoreBase::readDocFromFile(const char* path, JsonDocument& doc) {
  if (!Storage.exists(path)) {
    return false;  // Expected on first boot — not an error.
  }
  String json = Storage.readFile(path);
  if (json.isEmpty()) {
    LOG_ERR("PERSIST", "Failed to read %s (empty)", path);
    return false;
  }
  auto error = deserializeJson(doc, json);
  if (error) {
    LOG_ERR("PERSIST", "JSON parse error in %s: %s", path, error.c_str());
    return false;
  }
  return true;
}

std::string PersistableStoreBase::extractPassword(JsonVariantConst doc, bool& needsResave) {
  bool valid = false;
  return extractPassword(doc, needsResave, std::numeric_limits<size_t>::max(), valid);
}

std::string PersistableStoreBase::extractPassword(JsonVariantConst doc, bool& needsResave, const size_t maxLength,
                                                  bool& valid) {
  valid = true;
  bool ok = false;
  bool tooLong = false;
  std::string pass = obfuscation::deobfuscateFromBase64(doc["password_obf"] | "", maxLength, &ok, &tooLong);
  if (tooLong) {
    valid = false;
    return "";
  }
  if (!ok) {
    // Deobfuscation failed — fall back to legacy plaintext password.
    const char* legacyPassword = doc["password"] | "";
    const size_t legacyLength = strlen(legacyPassword);
    if (legacyLength > maxLength) {
      valid = false;
      return "";
    }
    pass.assign(legacyPassword, legacyLength);
    if (!pass.empty()) needsResave = true;
  }
  // A successfully decoded empty string is a legitimate value; preserve as-is.
  return pass;
}
