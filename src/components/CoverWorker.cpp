#include "CoverWorker.h"

#include <Arduino.h>
#include <Logging.h>

#include <utility>

namespace {
// Cover conversion also runs on the 8 KB render task of the small boards, below its UI frames.
constexpr uint32_t STACK_BYTES = 10240;
#if defined(configNUM_CORES) && configNUM_CORES > 1
constexpr BaseType_t CORE = 1;
#else
constexpr BaseType_t CORE = 0;
#endif
}  // namespace

bool CoverWorker::start(const std::string& bookPath, const int thumbHeight) {
  if (state.load() != State::Idle) return false;
  path = bookPath;
  pattern.clear();
  height = thumbHeight;
  cancelled.store(false);
  state.store(State::Running);
  if (xTaskCreatePinnedToCore(&CoverWorker::task, "Cover", STACK_BYTES, this, tskIDLE_PRIORITY, nullptr, CORE) !=
      pdPASS) {
    LOG_ERR("COVER", "Cannot create cover task");
    state.store(State::Idle);
    return false;
  }
  return true;
}

void CoverWorker::task(void* self) {
  auto* worker = static_cast<CoverWorker*>(self);
  worker->result = bookthumb::generate(worker->path, worker->height, &worker->pattern, &worker->cancelled);
  // The owner may delete the worker from here on.
  worker->state.store(State::Done);
  vTaskDelete(nullptr);
}

bookthumb::Result CoverWorker::take(std::string& bookPath, std::string& readyPattern) {
  bookPath = std::move(path);
  readyPattern = std::move(pattern);
  state.store(State::Idle);
  return result;
}

void CoverWorker::wait() const {
  while (running()) delay(5);
}
