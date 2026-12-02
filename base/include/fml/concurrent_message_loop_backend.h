// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef BASE_INCLUDE_FML_CONCURRENT_MESSAGE_LOOP_BACKEND_H_
#define BASE_INCLUDE_FML_CONCURRENT_MESSAGE_LOOP_BACKEND_H_

#include <cstddef>
#include <memory>
#include <string>

#include "base/include/base_export.h"
#include "base/include/closure.h"
#include "base/include/fml/thread.h"

namespace lynx {
namespace fml {

// The implementation a ConcurrentMessageLoop runs its tasks on. A backend
// only runs tasks: everything else, such as the fallback for tasks posted
// after the loop is terminated, stays in ConcurrentMessageLoop.
class ConcurrentLoopBackend {
 public:
  virtual ~ConcurrentLoopBackend() = default;

  // Posts a task to be run on one of the workers of the backend. The task
  // is never null.
  virtual void PostTask(base::closure task) = 0;

  // Returns true if the calling thread is one of the worker threads owned
  // by this backend.
  virtual bool RunsTasksOnCurrentThreadWorker() const = 0;

  // Returns the number of workers of the backend.
  virtual size_t GetWorkerCount() const = 0;

  // Stops the workers of the backend once the running tasks are done. Tasks
  // that have been posted but not started are dropped.
  virtual void Terminate() = 0;
};

// Creates the backend for a concurrent loop with the given name prefix,
// priority and worker count.
using ConcurrentLoopBackendFactory = std::unique_ptr<ConcurrentLoopBackend> (*)(
    const std::string& name_prefix, Thread::ThreadPriority priority,
    size_t worker_count);

// Creates the backend selected for a concurrent loop, or returns nullptr when
// no backend other than the built-in std worker threads is selected.
// Creates the backend for a concurrent loop: the backend selected for the
// platform when |allow_alternative| is set and one is selected, and otherwise
// one that runs tasks on std worker threads. Never returns nullptr.
BASE_EXPORT std::unique_ptr<ConcurrentLoopBackend> CreateConcurrentLoopBackend(
    const std::string& name_prefix,
    const Thread::ThreadConfigSetter& thread_config_setter,
    Thread::ThreadPriority priority, size_t worker_count,
    bool allow_alternative = true);

}  // namespace fml
}  // namespace lynx

#endif  // BASE_INCLUDE_FML_CONCURRENT_MESSAGE_LOOP_BACKEND_H_
