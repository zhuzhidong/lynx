// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <memory>
#include <mutex>
#include <utility>

#include "base/include/fml/concurrent_message_loop.h"

// This translation unit is compiled with exceptions enabled, unlike the rest
// of base, so that the handle is signaled while a task unwinds as well.

namespace lynx {
namespace fml {

// Shared by the handle and by the posted task. It outlives the task as long as
// a handle to that task is around, so waiting is always safe.
class ConcurrentTaskHandle::State {
 public:
  State() = default;

  void Wait() const {
    std::unique_lock<std::mutex> lock(mutex_);
    condition_.wait(lock, [&]() { return done_; });
  }

  // Called exactly once, when the task is done.
  void Signal() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      done_ = true;
    }
    condition_.notify_all();
  }

 private:
  // Mutable because the waiters reach them through a const handle.
  mutable std::mutex mutex_;
  mutable std::condition_variable condition_;
  bool done_ = false;
};

void ConcurrentTaskHandle::Wait() const {
  if (state_) {
    state_->Wait();
  }
}

ConcurrentTaskHandle ConcurrentMessageLoop::PostTaskAndWaitable(
    base::closure task) {
  if (!task) {
    return ConcurrentTaskHandle();
  }

  auto state = std::make_shared<ConcurrentTaskHandle::State>();
  // The handle holds one reference to the state, the posted task another.
  ConcurrentTaskHandle handle(state);
  base::closure wrapped_task = [state, task = std::move(task)]() mutable {
    try {
      task();
    } catch (...) {
      // The exception is passed on, and nothing above catches it: the process
      // is terminated from there without unwinding the task. So the waiters
      // have to be signaled here, before the task is left.
      state->Signal();
      throw;
    }
    state->Signal();
  };

  // On a worker thread of this loop the task must not be posted: the caller
  // may wait for it right away, and that wait could never return. A loop that
  // has been terminated does not run posted tasks either.
  if (RunsTasksOnCurrentThreadWorker() || shutdown_) {
    wrapped_task();
  } else {
    PostTask(std::move(wrapped_task));
  }
  return handle;
}

}  // namespace fml
}  // namespace lynx
