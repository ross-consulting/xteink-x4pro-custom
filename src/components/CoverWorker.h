#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "util/BookThumb.h"

// Makes one cover thumbnail at a time on its own task, so drawing and input go on meanwhile.
// All calls come from the owner under RenderLock; the task itself never takes that lock, so
// wait() is safe while holding it. Call wait() before deleting books or closing the screen.
class CoverWorker {
 public:
  CoverWorker() = default;
  ~CoverWorker() {
    cancel();
    wait();
  }
  CoverWorker(const CoverWorker&) = delete;
  CoverWorker& operator=(const CoverWorker&) = delete;

  // False when a job is running, its result was not taken yet, or no task could be created.
  bool start(const std::string& bookPath, int thumbHeight);
  bool running() const { return state.load() == State::Running; }
  bool done() const { return state.load() == State::Done; }
  // Its thumbnail file may be half-written: do not look at it before take().
  bool isMaking(const std::string& bookPath) const { return state.load() != State::Idle && path == bookPath; }
  // Only while done(). `pattern` is set for Result::Ready.
  bookthumb::Result take(std::string& bookPath, std::string& pattern);
  void wait() const;
  // Makes a running job end early as Failed, so that wait() is short.
  void cancel() { cancelled.store(true); }

 private:
  enum class State : uint8_t { Idle, Running, Done };
  static void task(void* self);

  std::atomic<State> state{State::Idle};
  std::atomic<bool> cancelled{false};
  std::string path;
  std::string pattern;
  int height = 0;
  bookthumb::Result result = bookthumb::Result::Failed;
};
