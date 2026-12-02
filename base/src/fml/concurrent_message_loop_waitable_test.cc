// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <queue>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "base/include/fml/concurrent_message_loop.h"
#include "base/include/fml/concurrent_message_loop_backend.h"
#include "base/include/fml/synchronization/count_down_latch.h"
#include "base/include/fml/thread.h"
#include "gtest/gtest.h"

namespace lynx {
namespace fml {
namespace {

// Backend with a fixed number of worker threads, to run the waitable task
// tests against a backend other than the std worker threads of the loop.
class FakePoolBackend : public ConcurrentLoopBackend {
 public:
  explicit FakePoolBackend(size_t worker_count)
      : worker_count_(std::max<size_t>(worker_count, 1)) {
    for (size_t i = 0; i < worker_count_; ++i) {
      workers_.emplace_back([this]() { WorkerMain(); });
    }
  }

  ~FakePoolBackend() override {
    Terminate();
    for (auto& worker : workers_) {
      worker.join();
    }
  }

  void PostTask(base::closure task) override {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      tasks_.push(std::move(task));
    }
    condition_.notify_one();
  }

  bool RunsTasksOnCurrentThreadWorker() const override {
    return current_worker_ == this;
  }

  size_t GetWorkerCount() const override { return worker_count_; }

  // Lets the workers exit once the queue is drained.
  void Terminate() override {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      terminated_ = true;
    }
    condition_.notify_all();
  }

 private:
  void WorkerMain() {
    current_worker_ = this;
    while (true) {
      base::closure task;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        condition_.wait(lock, [&]() { return !tasks_.empty() || terminated_; });
        if (tasks_.empty()) {
          break;
        }
        task = std::move(tasks_.front());
        tasks_.pop();
      }
      task();
    }
    current_worker_ = nullptr;
  }

  static thread_local FakePoolBackend* current_worker_;

  const size_t worker_count_;
  std::vector<std::thread> workers_;
  std::mutex mutex_;
  std::condition_variable condition_;
  std::queue<base::closure> tasks_;
  bool terminated_ = false;
};

thread_local FakePoolBackend* FakePoolBackend::current_worker_ = nullptr;

std::unique_ptr<ConcurrentLoopBackend> CreateFakePoolBackend(
    const std::string& /*name_prefix*/, Thread::ThreadPriority /*priority*/,
    size_t worker_count) {
  return std::unique_ptr<ConcurrentLoopBackend>(
      new FakePoolBackend(worker_count));
}

// A std worker thread that is about to go to sleep can miss the wake up of
// Terminate(), and then never exits, so destroying the loop would block
// forever. It is a race of the std worker threads that exists independently of
// the waitable task. Terminating again once the worker is asleep wakes it up.
void TerminateRepeatedly(ConcurrentMessageLoop* loop) {
  for (int i = 0; i < 20; ++i) {
    loop->Terminate();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

// Runs every test twice: on the std worker threads of the loop, and on the
// fake backend above.
class ConcurrentTaskHandleTest : public ::testing::TestWithParam<bool> {
 protected:
  void SetUp() override {
    if (GetParam()) {
      ConcurrentMessageLoop::SetBackendFactoryForTesting(
          &CreateFakePoolBackend);
    }
  }

  void TearDown() override {
    ConcurrentMessageLoop::SetBackendFactoryForTesting(nullptr);
  }

  static std::shared_ptr<ConcurrentMessageLoop> CreateLoop(
      size_t worker_count = 2) {
    return std::shared_ptr<ConcurrentMessageLoop>(
        new ConcurrentMessageLoop("waitable-test",
                                  Thread::ThreadPriority::NORMAL, worker_count),
        [](ConcurrentMessageLoop* loop) {
          TerminateRepeatedly(loop);
          delete loop;
        });
  }
};

INSTANTIATE_TEST_SUITE_P(OnStdWorkers, ConcurrentTaskHandleTest,
                         ::testing::Values(false),
                         [](const ::testing::TestParamInfo<bool>&) {
                           return std::string("Loop");
                         });
INSTANTIATE_TEST_SUITE_P(OnFakeBackend, ConcurrentTaskHandleTest,
                         ::testing::Values(true),
                         [](const ::testing::TestParamInfo<bool>&) {
                           return std::string("Backend");
                         });

TEST_P(ConcurrentTaskHandleTest, WaitBlocksUntilTheTaskIsDone) {
  auto loop = CreateLoop();

  CountDownLatch task_started(1);
  CountDownLatch release_task(1);
  std::atomic<int> result{0};
  std::thread::id task_thread{};
  auto handle = loop->PostTaskAndWaitable([&]() {
    task_started.CountDown();
    release_task.Wait();
    result.store(42);
    task_thread = std::this_thread::get_id();
  });
  task_started.Wait();

  std::atomic<bool> wait_returned{false};
  std::thread::id wait_thread{};
  std::thread waiter([&]() {
    wait_thread = std::this_thread::get_id();
    handle.Wait();
    wait_returned.store(true);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  // The task is still blocked, so the waiter must still be blocked too.
  EXPECT_FALSE(wait_returned.load());

  release_task.CountDown();
  waiter.join();

  EXPECT_TRUE(wait_returned.load());
  EXPECT_EQ(result.load(), 42);
  EXPECT_NE(task_thread, std::this_thread::get_id());
  EXPECT_NE(wait_thread, task_thread);
}

TEST_P(ConcurrentTaskHandleTest, CopiesOfAHandleWaitOnTheSameTask) {
  auto loop = CreateLoop();

  CountDownLatch release_task(1);
  std::atomic<int> run_count{0};
  auto handle = loop->PostTaskAndWaitable([&]() {
    release_task.Wait();
    run_count.fetch_add(1);
  });
  ConcurrentTaskHandle copy = handle;
  ConcurrentTaskHandle assigned;
  assigned = copy;
  std::vector<ConcurrentTaskHandle> handles = {handle, copy, assigned};

  std::vector<std::thread> waiters;
  std::atomic<int> returned{0};
  for (auto& wait_handle : handles) {
    for (int i = 0; i < 2; ++i) {
      waiters.emplace_back([&wait_handle, &returned]() {
        wait_handle.Wait();
        wait_handle.Wait();
        returned.fetch_add(1);
      });
    }
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_EQ(returned.load(), 0);

  release_task.CountDown();
  for (auto& waiter : waiters) {
    waiter.join();
  }

  EXPECT_EQ(returned.load(), 6);
  EXPECT_EQ(run_count.load(), 1);

  // Waiting once more on every handle returns at once.
  for (auto& wait_handle : handles) {
    wait_handle.Wait();
  }
}

TEST_P(ConcurrentTaskHandleTest, EmptyTask) {
  auto loop = CreateLoop();

  auto handle = loop->PostTaskAndWaitable(nullptr);
  const auto start = std::chrono::steady_clock::now();
  handle.Wait();
  ConcurrentTaskHandle empty_handle;
  empty_handle.Wait();
  const auto elapsed = std::chrono::steady_clock::now() - start;

  EXPECT_LT(elapsed, std::chrono::milliseconds(100));
}

TEST_P(ConcurrentTaskHandleTest, LoopAlreadyTerminated) {
  auto loop = CreateLoop();
  loop->Terminate();

  const std::thread::id caller_thread = std::this_thread::get_id();
  std::atomic<int> run_count{0};
  std::thread::id task_thread{};
  auto handle = loop->PostTaskAndWaitable([&]() {
    run_count.fetch_add(1);
    task_thread = std::this_thread::get_id();
  });

  // The task has already run on the calling thread.
  EXPECT_EQ(run_count.load(), 1);
  EXPECT_EQ(task_thread, caller_thread);

  const auto start = std::chrono::steady_clock::now();
  handle.Wait();
  const auto elapsed = std::chrono::steady_clock::now() - start;

  EXPECT_LT(elapsed, std::chrono::milliseconds(100));
  EXPECT_EQ(run_count.load(), 1);
}

TEST_P(ConcurrentTaskHandleTest, CalledOnAWorkerThreadOfTheLoop) {
  auto loop = CreateLoop(2);

  CountDownLatch task_done(1);
  std::atomic<bool> ran_before_return{false};
  std::atomic<bool> ran_on_same_thread{false};
  std::atomic<long long> wait_millis{1000000};
  loop->PostTask([&]() {
    const std::thread::id worker_thread = std::this_thread::get_id();
    std::atomic<int> inner_run_count{0};
    std::thread::id inner_thread{};
    auto handle = loop->PostTaskAndWaitable([&]() {
      inner_run_count.fetch_add(1);
      inner_thread = std::this_thread::get_id();
    });
    ran_before_return.store(inner_run_count.load() == 1);

    const auto start = std::chrono::steady_clock::now();
    handle.Wait();
    wait_millis.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - start)
                          .count());
    ran_on_same_thread.store(inner_thread == worker_thread);
    task_done.CountDown();
  });
  task_done.Wait();

  EXPECT_TRUE(ran_before_return.load());
  EXPECT_TRUE(ran_on_same_thread.load());
  EXPECT_LT(wait_millis.load(), 100LL);
}

TEST_P(ConcurrentTaskHandleTest, DroppingTheHandleDoesNotAffectTheTask) {
  auto loop = CreateLoop();

  CountDownLatch task_done(1);
  {
    auto handle = loop->PostTaskAndWaitable([&]() { task_done.CountDown(); });
  }

  task_done.Wait();
}

TEST_P(ConcurrentTaskHandleTest, ManyTasksAllRunAndWaitWithoutDeadlock) {
  constexpr size_t kTaskCount = 2000;
  auto loop = CreateLoop(4);

  std::vector<ConcurrentTaskHandle> handles;
  handles.reserve(kTaskCount);
  std::mutex values_mutex;
  std::vector<size_t> values;
  for (size_t i = 0; i < kTaskCount; ++i) {
    handles.push_back(loop->PostTaskAndWaitable([&, i]() {
      std::this_thread::sleep_for(std::chrono::microseconds(20));
      std::lock_guard<std::mutex> lock(values_mutex);
      values.push_back(i);
    }));
  }
  for (auto& handle : handles) {
    handle.Wait();
  }

  EXPECT_EQ(values.size(), kTaskCount);
  std::set<size_t> unique_values(values.begin(), values.end());
  EXPECT_EQ(unique_values.size(), kTaskCount);
}

// Death tests are kept in a suite of their own, as gtest recommends.
class ConcurrentTaskHandleDeathTest : public ConcurrentTaskHandleTest {};

INSTANTIATE_TEST_SUITE_P(OnStdWorkers, ConcurrentTaskHandleDeathTest,
                         ::testing::Values(false),
                         [](const ::testing::TestParamInfo<bool>&) {
                           return std::string("Loop");
                         });
INSTANTIATE_TEST_SUITE_P(OnFakeBackend, ConcurrentTaskHandleDeathTest,
                         ::testing::Values(true),
                         [](const ::testing::TestParamInfo<bool>&) {
                           return std::string("Backend");
                         });

// State of the death test below. It is only used inside the child process of
// that test, where no other thread survives the fork.
const ConcurrentTaskHandle* g_death_test_handle = nullptr;
std::atomic<bool> g_wait_observed{false};

TEST_P(ConcurrentTaskHandleDeathTest, TaskThatThrowsStillSignalsItsHandle) {
  EXPECT_DEATH(
      {
        std::set_terminate([]() {
          // The task has been unwound by now. A waiter started here must get
          // past Wait() without the task being able to signal any more, which
          // shows that the signal was given while the task was unwinding.
          std::thread([]() {
            g_death_test_handle->Wait();
            g_wait_observed.store(true);
          }).detach();
          for (int i = 0; i < 5000 && !g_wait_observed.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
          }
          std::fprintf(stderr, g_wait_observed.load()
                                   ? "HANDLE_SIGNALED\n"
                                   : "HANDLE_NOT_SIGNALED\n");
          std::fflush(stderr);
          std::abort();
        });
        auto loop = CreateLoop(2);
        auto handle = loop->PostTaskAndWaitable(
            []() { throw std::runtime_error("boom"); });
        g_death_test_handle = &handle;

        // The exception ends the process once it has left the task.
        std::this_thread::sleep_for(std::chrono::seconds(30));
        std::abort();
      },
      "HANDLE_SIGNALED");
}

}  // namespace
}  // namespace fml
}  // namespace lynx
