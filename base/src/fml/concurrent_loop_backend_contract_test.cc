// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "base/include/fml/concurrent_message_loop_backend.h"
#include "base/include/fml/synchronization/count_down_latch.h"
#include "base/include/fml/thread.h"
#include "base/src/fml/concurrent_loop_backend_std.h"
#include "build/build_config.h"
#include "gtest/gtest.h"

#if defined(OS_HARMONY) && defined(FML_ENABLE_FFRT_CONCURRENT_LOOP_BACKEND)
#include "base/src/fml/platform/harmony/concurrent_loop_backend_ffrt.h"
#endif

namespace lynx {
namespace fml {
namespace {

// A worker of the std backend that is about to go to sleep can miss the wake
// up of Terminate() and then never exit, so destroying the backend would
// block forever. It is a race that predates these tests. Terminating again
// once the worker is asleep wakes it up.
void TerminateRepeatedly(ConcurrentLoopBackend* backend) {
  for (int i = 0; i < 20; ++i) {
    backend->Terminate();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

// Waits until the predicate holds, or gives up after |timeout|.
bool WaitUntil(
    const std::function<bool()>& predicate,
    std::chrono::milliseconds timeout = std::chrono::milliseconds(5000)) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (!predicate()) {
    if (std::chrono::steady_clock::now() > deadline) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

// A guard that terminates a backend repeatedly before it is destroyed.
template <class Backend>
struct BackendGuard {
  std::unique_ptr<ConcurrentLoopBackend> backend;
  ~BackendGuard() {
    if (backend) {
      TerminateRepeatedly(backend.get());
    }
  }
};

}  // namespace

// The contract of a concurrent loop backend. |BackendType| says which backend
// is under test.
template <class BackendType>
class ConcurrentLoopBackendContractTest : public ::testing::Test {
 protected:
  using Backend = typename BackendType::Type;

  std::unique_ptr<ConcurrentLoopBackend> Create(
      size_t worker_count,
      const Thread::ThreadConfigSetter& setter = Thread::ThreadConfigSetter{
          Thread::SetCurrentThreadName}) {
    auto backend = BackendType::Create(worker_count, setter);
    // Make sure the workers are up before the test goes on.
    CountDownLatch latch(1);
    backend->PostTask([&latch]() { latch.CountDown(); });
    latch.Wait();
    return backend;
  }

  static constexpr bool kRunsPostedTaskAfterTerminateOnCaller =
      BackendType::kRunsPostedTaskAfterTerminateOnCaller;
  static constexpr bool kWakesAWorkerForEveryQueuedTask =
      BackendType::kWakesAWorkerForEveryQueuedTask;
  static constexpr bool kRunsQueuedTasksOnDestroy =
      BackendType::kRunsQueuedTasksOnDestroy;
};

// The std backend, which every platform has.
struct StdBackendContractTestType {
  using Type = ConcurrentLoopBackendStd;
  static constexpr bool kRunsPostedTaskAfterTerminateOnCaller = true;
  // An idle worker is not always woken up for a task that is queued while
  // another worker is busy, so fewer tasks than there are workers can be
  // running at once.
  static constexpr bool kWakesAWorkerForEveryQueuedTask = false;
  // Destroying the backend still runs the tasks that were queued before.
  static constexpr bool kRunsQueuedTasksOnDestroy = true;

  static std::unique_ptr<ConcurrentLoopBackend> Create(
      size_t worker_count, const Thread::ThreadConfigSetter& setter) {
    return std::make_unique<ConcurrentLoopBackendStd>(
        "contract", Thread::ThreadPriority::NORMAL, worker_count, setter);
  }
};

#if defined(OS_HARMONY) && defined(FML_ENABLE_FFRT_CONCURRENT_LOOP_BACKEND)
// The FFRT backend, which only exists on HarmonyOS.
struct FFRTBackendContractTestType {
  using Type = ConcurrentLoopBackendFFRT;
  static constexpr bool kRunsPostedTaskAfterTerminateOnCaller = false;
  // The queue wakes a worker for every task up to its concurrency.
  static constexpr bool kWakesAWorkerForEveryQueuedTask = true;
  // Destroying the queue cancels the tasks that have not started.
  static constexpr bool kRunsQueuedTasksOnDestroy = false;

  // The FFRT backend has no worker threads of its own to configure.
  static std::unique_ptr<ConcurrentLoopBackend> Create(
      size_t worker_count, const Thread::ThreadConfigSetter& /*setter*/) {
    return std::make_unique<ConcurrentLoopBackendFFRT>(
        "contract", Thread::ThreadPriority::NORMAL, worker_count);
  }
};
#endif

using ConcurrentLoopBackendContractTestCases =
    ::testing::Types<StdBackendContractTestType
#if defined(OS_HARMONY) && defined(FML_ENABLE_FFRT_CONCURRENT_LOOP_BACKEND)
                     ,
                     FFRTBackendContractTestType
#endif
                     >;

TYPED_TEST_SUITE(ConcurrentLoopBackendContractTest,
                 ConcurrentLoopBackendContractTestCases);

TYPED_TEST(ConcurrentLoopBackendContractTest, PostTaskRunsTaskExactlyOnce) {
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(2, Thread::SetCurrentThreadName);
  BackendGuard<typename TestFixture::Backend> guard{std::move(backend)};

  std::atomic<int> run_count{0};
  const std::thread::id caller_thread = std::this_thread::get_id();
  std::thread::id task_thread{};
  CountDownLatch latch(1);
  guard.backend->PostTask([&]() {
    run_count.fetch_add(1);
    task_thread = std::this_thread::get_id();
    latch.CountDown();
  });
  latch.Wait();
  std::this_thread::sleep_for(std::chrono::milliseconds(20));

  EXPECT_EQ(run_count.load(), 1);
  EXPECT_NE(task_thread, caller_thread);
}

TYPED_TEST(ConcurrentLoopBackendContractTest,
           RunsTasksOnCurrentThreadWorkerOnlyInsideTask) {
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(2, Thread::SetCurrentThreadName);
  BackendGuard<typename TestFixture::Backend> guard{std::move(backend)};

  EXPECT_FALSE(guard.backend->RunsTasksOnCurrentThreadWorker());

  std::atomic<bool> runs_on_worker_inside_task{false};
  CountDownLatch latch(1);
  guard.backend->PostTask([&]() {
    runs_on_worker_inside_task.store(
        guard.backend->RunsTasksOnCurrentThreadWorker());
    latch.CountDown();
  });
  latch.Wait();

  EXPECT_TRUE(runs_on_worker_inside_task.load());
  EXPECT_FALSE(guard.backend->RunsTasksOnCurrentThreadWorker());
}

TYPED_TEST(ConcurrentLoopBackendContractTest, GetWorkerCount) {
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(3, Thread::SetCurrentThreadName);
  BackendGuard<typename TestFixture::Backend> guard{std::move(backend)};

  EXPECT_EQ(guard.backend->GetWorkerCount(), 3u);
}

// This is where the backends differ. It pins down what each of them does, so
// that the loop and its callers know what they can rely on.
TYPED_TEST(ConcurrentLoopBackendContractTest, WorkersPickingUpQueuedTasks) {
  if (!TestFixture::kWakesAWorkerForEveryQueuedTask) {
    GTEST_SKIP() << "This backend does not wake a worker for every task";
  }
  constexpr size_t kWorkerCount = 2;
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(kWorkerCount, Thread::SetCurrentThreadName);
  BackendGuard<typename TestFixture::Backend> guard{std::move(backend)};

  // Every task blocks until the test releases them all, so a third task
  // cannot start before the first two are released.
  CountDownLatch release(1);
  std::atomic<int> started{0};
  for (size_t i = 0; i <= kWorkerCount; ++i) {
    guard.backend->PostTask([&]() {
      started.fetch_add(1);
      release.Wait();
    });
  }
  EXPECT_TRUE(WaitUntil([&]() {
    return started.load() == static_cast<int>(kWorkerCount);
  })) << "Not every worker picks up a task";
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_EQ(started.load(), static_cast<int>(kWorkerCount));

  release.CountDown();
  EXPECT_TRUE(WaitUntil([&]() {
    return started.load() == static_cast<int>(kWorkerCount) + 1;
  })) << "The task that had to wait never runs once the workers are free";
}

TYPED_TEST(ConcurrentLoopBackendContractTest, QueuedTasksWhenDestroyed) {
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(1, Thread::SetCurrentThreadName);
  CountDownLatch task_started(1);
  CountDownLatch release(1);
  std::atomic<int> run_count{0};
  backend->PostTask([&]() {
    task_started.CountDown();
    release.Wait();
    run_count.fetch_add(1);
  });
  task_started.Wait();
  for (int i = 0; i < 3; ++i) {
    backend->PostTask([&run_count]() { run_count.fetch_add(1); });
  }

  // Destroying waits for the running task. Let it finish a little later.
  std::atomic<bool> destroyed{false};
  std::thread destroyer([&]() {
    backend.reset();
    destroyed.store(true);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_FALSE(destroyed.load());
  release.CountDown();
  destroyer.join();

  const int expected = TestFixture::kRunsQueuedTasksOnDestroy ? 4 : 1;
  EXPECT_EQ(run_count.load(), expected);
}

TYPED_TEST(ConcurrentLoopBackendContractTest, DestroyLetsRunningTaskFinish) {
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(2, Thread::SetCurrentThreadName);
  CountDownLatch task_started(1);
  std::atomic<bool> task_finished{false};
  backend->PostTask([&]() {
    task_started.CountDown();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    task_finished.store(true);
  });
  task_started.Wait();

  backend->Terminate();

  // Destroying the backend waits for the running task.
  backend.reset();

  EXPECT_TRUE(task_finished.load());
}

TYPED_TEST(ConcurrentLoopBackendContractTest, PostTaskAfterTerminate) {
  std::unique_ptr<ConcurrentLoopBackend> backend =
      this->Create(1, Thread::SetCurrentThreadName);
  BackendGuard<typename TestFixture::Backend> guard{std::move(backend)};
  guard.backend->Terminate();

  std::atomic<int> run_count{0};
  const std::thread::id caller_thread = std::this_thread::get_id();
  std::thread::id task_thread{};
  guard.backend->PostTask([&]() {
    run_count.fetch_add(1);
    task_thread = std::this_thread::get_id();
  });

  if (TestFixture::kRunsPostedTaskAfterTerminateOnCaller) {
    // The std backend has always done this itself, besides the loop.
    EXPECT_EQ(run_count.load(), 1);
    EXPECT_EQ(task_thread, caller_thread);
  }
  // The other backends leave it to the loop. Nothing is claimed about the
  // task there, only that posting it does no harm.
}

TEST(ConcurrentLoopBackendStdTest, AppliesThreadConfigSetterOnEveryWorker) {
  std::atomic<int> setter_call_count{0};
  Thread::ThreadConfigSetter setter =
      [&setter_call_count](const Thread::ThreadConfig& /*config*/) {
        setter_call_count.fetch_add(1);
      };
  BackendGuard<ConcurrentLoopBackendStd> guard{
      std::make_unique<ConcurrentLoopBackendStd>(
          "thread-config-setter", Thread::ThreadPriority::NORMAL, 3, setter)};

  EXPECT_TRUE(WaitUntil([&]() { return setter_call_count.load() == 3; }))
      << "Every worker thread applies the setter once on startup";
}

}  // namespace fml
}  // namespace lynx
