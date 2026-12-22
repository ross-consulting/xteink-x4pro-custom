#pragma once

#include <ArduinoJson.h>

class PersistableStoreBase {
 protected:
  PersistableStoreBase() = default;
  ~PersistableStoreBase() = default;
  void requestResave() { resaveRequested = true; }
  bool resaveRequested = false;

 public:
  bool wasResaveRequested() const { return resaveRequested; }
  void clearResaveRequested() { resaveRequested = false; }
};

template <typename T>
class PersistableStore : public PersistableStoreBase {
 protected:
  PersistableStore() = default;
  ~PersistableStore() = default;

 public:
  static T& getInstance() {
    static T instance;
    return instance;
  }
  bool saveToFile() {
    ++saveCount;
    return true;
  }
  int saveCount = 0;
};
