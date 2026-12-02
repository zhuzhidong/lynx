// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
// Copyright 2022 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "base/include/fml/concurrent_message_loop.h"

#include <atomic>
#include <utility>

#include "base/include/fml/platform/thread_config_setter.h"
#include "build/build_config.h"

namespace lynx {
namespace fml {

// The backend selected for the loops created from now on, or nullptr when the
// default selection applies. Only ever changed by tests, before the loop under
// test is created.
static std::atomic<ConcurrentLoopBackendFactory>& BackendFactoryForTesting() {
  static std::atomic<ConcurrentLoopBackendFactory> factory{nullptr};
  return factory;
}

static std::unique_ptr<ConcurrentLoopBackend> SelectBackend(
    const std::string& name_prefix, const Thread::ThreadConfigSetter& setter,
    Thread::ThreadPriority priority, size_t worker_count,
    bool allow_alternative_backend) {
  if (allow_alternative_backend) {
    if (auto factory = BackendFactoryForTesting().load()) {
      return factory(name_prefix, priority, worker_count);
    }
  }
  return CreateConcurrentLoopBackend(name_prefix, setter, priority,
                                     worker_count, allow_alternative_backend);
}

// Loops created by Create() always run on the std worker threads, whatever
// backend is selected for the other loops.
static Thread::ThreadConfigSetter WorkerThreadConfigSetter() {
#if defined(OS_IOS) || defined(OS_ANDROID)
  return PlatformThreadPriority::Setter;
#else
  return Thread::SetCurrentThreadName;
#endif
}

std::shared_ptr<ConcurrentMessageLoop> ConcurrentMessageLoop::Create(
    size_t worker_count) {
  return std::shared_ptr<ConcurrentMessageLoop>{new ConcurrentMessageLoop(
      "io.worker.", WorkerThreadConfigSetter(), Thread::ThreadPriority::NORMAL,
      worker_count, false)};
}

std::shared_ptr<ConcurrentMessageLoop> ConcurrentMessageLoop::Create(
    const Thread::ThreadConfigSetter& setter, size_t worker_count) {
  return std::shared_ptr<ConcurrentMessageLoop>{new ConcurrentMessageLoop(
      "io.worker.", setter, Thread::ThreadPriority::NORMAL, worker_count,
      false)};
}

ConcurrentMessageLoop::ConcurrentMessageLoop(const std::string& name_prefix,
                                             Thread::ThreadPriority priority,
                                             size_t worker_count)
    : ConcurrentMessageLoop(name_prefix, WorkerThreadConfigSetter(), priority,
                            worker_count, true) {}

ConcurrentMessageLoop::ConcurrentMessageLoop(
    const std::string& name_prefix, const Thread::ThreadConfigSetter& setter,
    Thread::ThreadPriority priority, size_t worker_count)
    : ConcurrentMessageLoop(name_prefix, setter, priority, worker_count, true) {
}

ConcurrentMessageLoop::ConcurrentMessageLoop(
    const std::string& name_prefix, const Thread::ThreadConfigSetter& setter,
    Thread::ThreadPriority priority, size_t worker_count,
    bool allow_alternative_backend)
    : backend_(SelectBackend(name_prefix, setter, priority, worker_count,
                             allow_alternative_backend)) {}

ConcurrentMessageLoop::~ConcurrentMessageLoop() { Terminate(); }

bool ConcurrentMessageLoop::RunsTasksOnCurrentThreadWorker() const {
  return backend_->RunsTasksOnCurrentThreadWorker();
}

size_t ConcurrentMessageLoop::GetWorkerCount() const {
  return backend_->GetWorkerCount();
}

void ConcurrentMessageLoop::PostTask(base::closure task) {
  if (!task) {
    return;
  }

  // Don't just drop tasks on the floor in case of shutdown.
  if (shutdown_) {
    // TODO(zhengsenyao): Uncomment LOG code when LOG available
    //    DLOGW(
    //        "Tried to post a task to shutdown concurrent message "
    //        "loop. The task will be executed on the callers thread.");
    task();
    return;
  }

  backend_->PostTask(std::move(task));
}

std::shared_ptr<ConcurrentTaskRunner> ConcurrentMessageLoop::GetTaskRunner() {
  return std::make_shared<ConcurrentTaskRunner>(weak_from_this());
}

void ConcurrentMessageLoop::Terminate() {
  shutdown_ = true;
  backend_->Terminate();
}

void ConcurrentMessageLoop::SetBackendFactoryForTesting(
    ConcurrentLoopBackendFactory factory) {
  BackendFactoryForTesting().store(factory);
}

ConcurrentTaskRunner::ConcurrentTaskRunner(
    std::weak_ptr<ConcurrentMessageLoop> weak_loop)
    : weak_loop_(std::move(weak_loop)) {}

ConcurrentTaskRunner::~ConcurrentTaskRunner() = default;

void ConcurrentTaskRunner::PostTask(lynx::base::closure task) {
  if (!task) {
    return;
  }

  if (auto loop = weak_loop_.lock()) {
    loop->PostTask(std::move(task));
    return;
  }

  task();
}

}  // namespace fml
}  // namespace lynx
