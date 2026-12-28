#pragma once

#include <Print.h>

#include <atomic>

// Refuses data once `cancel` is set, which ends the extraction or conversion that writes to it.
class CancellablePrint final : public Print {
  Print& output;
  const std::atomic<bool>* cancel;

 public:
  CancellablePrint(Print& output, const std::atomic<bool>* cancel) : output(output), cancel(cancel) {}
  size_t write(const uint8_t value) override { return write(&value, 1); }
  size_t write(const uint8_t* data, const size_t size) override {
    return cancel && cancel->load() ? 0 : output.write(data, size);
  }
};
