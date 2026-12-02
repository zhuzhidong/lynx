// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
// Copyright 2022 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef BASE_INCLUDE_FML_CONCURRENT_MESSAGE_LOOP_H_
#define BASE_INCLUDE_FML_CONCURRENT_MESSAGE_LOOP_H_

#include <atomic>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include "base/include/base_export.h"
#include "base/include/closure.h"
#include "base/include/fml/concurrent_message_loop_backend.h"
#include "base/include/fml/thread.h"

namespace lynx {
namespace fml {

class ConcurrentTaskRunner;

// Handle to a task posted with ConcurrentMessageLoop::PostTaskAndWaitable.
// Wait() blocks until that task is done. The handle can be copied, and every
// copy waits on the same task. How the task is waited on is private to base.
class BASE_EXPORT ConcurrentTaskHandle {
 public:
  // An empty handle, whose Wait() returns at once.
  ConcurrentTaskHandle() = default;

  // Blocks the calling thread until the task is done. Once the task is done it
  // returns immediately, so it may be called any number of times, from any
  // thread except a worker thread of the loop the task was posted to.
  void Wait() const;

 private:
  friend class ConcurrentMessageLoop;

  class State;

  explicit ConcurrentTaskHandle(std::shared_ptr<State> state)
      : state_(std::move(state)) {}

  std::shared_ptr<State> state_;
};

class BASE_EXPORT ConcurrentMessageLoop
    : public std::enable_shared_from_this<ConcurrentMessageLoop> {
 public:
  static std::shared_ptr<ConcurrentMessageLoop> Create(
      size_t worker_count = std::thread::hardware_concurrency());
  static std::shared_ptr<ConcurrentMessageLoop> Create(
      const Thread::ThreadConfigSetter& setter,
      size_t worker_count = std::thread::hardware_concurrency());

  explicit ConcurrentMessageLoop(
      const std::string& name_prefix,
      Thread::ThreadPriority priority = Thread::ThreadPriority::NORMAL,
      size_t worker_count = std::thread::hardware_concurrency());
  explicit ConcurrentMessageLoop(
      const std::string& name_prefix, const Thread::ThreadConfigSetter& setter,
      Thread::ThreadPriority priority = Thread::ThreadPriority::NORMAL,
      size_t worker_count = std::thread::hardware_concurrency());

  ~ConcurrentMessageLoop();

  void PostTask(base::closure task);

  // Posts a task and returns a handle that can be used to wait until the task
  // is done, whatever backend the loop runs on. Dropping the handle does not
  // affect the task, which still runs.
  //
  // When called on a worker thread of this loop, or after the loop has been
  // terminated, the task is not posted: it runs on the calling thread before
  // this method returns, and the handle is already done.
  ConcurrentTaskHandle PostTaskAndWaitable(base::closure task);

  // Returns true if the calling thread is one of the worker threads owned by
  // this concurrent message loop.
  bool RunsTasksOnCurrentThreadWorker() const;

  size_t GetWorkerCount() const;

  std::shared_ptr<ConcurrentTaskRunner> GetTaskRunner();

  void Terminate();

  // Selects whether the concurrent loops created from now on run their tasks
  // on the FFRT backend instead of the std worker threads. It only takes
  // effect where the FFRT backend is compiled in, which is HarmonyOS only;
  // elsewhere it does nothing. The value is read when a loop is created, so
  // it must be set before the first concurrent loop is created.
  static void SetFFRTBackendEnabled(bool enabled);

  // Replaces the backend selected for the concurrent loops created from now
  // on. Pass nullptr to restore the default selection. For testing only.
  static void SetBackendFactoryForTesting(ConcurrentLoopBackendFactory factory);

 private:
  ConcurrentMessageLoop(const std::string& name_prefix,
                        const Thread::ThreadConfigSetter& setter,
                        Thread::ThreadPriority priority, size_t worker_count,
                        bool allow_alternative_backend);

  // Set by Terminate(). From then on a posted task runs on the calling thread
  // instead of being handed to the backend, which has stopped.
  std::atomic_bool shutdown_ = false;

  // What runs the tasks of this loop. Destroyed once the loop is destroyed,
  // which stops its workers.
  std::unique_ptr<ConcurrentLoopBackend> backend_;
};

class ConcurrentTaskRunner : public BasicTaskRunner {
 public:
  explicit ConcurrentTaskRunner(std::weak_ptr<ConcurrentMessageLoop> weak_loop);

  virtual ~ConcurrentTaskRunner();

  void PostTask(lynx::base::closure task) override;

 private:
  friend ConcurrentMessageLoop;

  std::weak_ptr<ConcurrentMessageLoop> weak_loop_;

  BASE_DISALLOW_COPY_AND_ASSIGN(ConcurrentTaskRunner);
};

}  // namespace fml
}  // namespace lynx

namespace fml {
using lynx::fml::ConcurrentMessageLoop;
using lynx::fml::ConcurrentTaskRunner;
}  // namespace fml

#endif  // BASE_INCLUDE_FML_CONCURRENT_MESSAGE_LOOP_H_
