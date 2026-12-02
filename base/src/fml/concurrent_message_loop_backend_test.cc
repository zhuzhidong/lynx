// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "base/include/fml/concurrent_message_loop_backend.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "base/include/fml/concurrent_message_loop.h"
#include "base/include/fml/synchronization/count_down_latch.h"
#include "base/include/fml/thread.h"
#include "gtest/gtest.h"

namespace lynx {
namespace fml {
namespace {

// Backend that runs every task on a thread of its own and counts the calls
// it receives from the loop.
class FakeBackend : public ConcurrentLoopBackend {
 public:
  FakeBackend() = default;

  ~FakeBackend() override {
    for (auto& thread : threads_) {
      if (thread.joinable()) {
        thread.join();
      }
    }
  }

  void PostTask(base::closure task) override {
    post_task_count_.fetch_add(1);
    std::lock_guard<std::mutex> lock(threads_mutex_);
    threads_.emplace_back([this, task = std::move(task)]() mutable {
      current_worker_ = this;
      task();
      current_worker_ = nullptr;
    });
  }

  bool RunsTasksOnCurrentThreadWorker() const override {
    runs_tasks_count_.fetch_add(1);
    return current_worker_ == this;
  }

  size_t GetWorkerCount() const override {
    get_worker_count_count_.fetch_add(1);
    return kWorkerCount;
  }

  void Terminate() override { terminate_count_.fetch_add(1); }

  static constexpr size_t kWorkerCount = 7;

  std::atomic<int> post_task_count_{0};
  mutable std::atomic<int> runs_tasks_count_{0};
  mutable std::atomic<int> get_worker_count_count_{0};
  std::atomic<int> terminate_count_{0};

 private:
  static thread_local FakeBackend* current_worker_;

  std::mutex threads_mutex_;
  std::vector<std::thread> threads_;
};

thread_local FakeBackend* FakeBackend::current_worker_ = nullptr;

// A std worker thread that is about to go to sleep can miss the wake up of
// Terminate(), and then never exits, so destroying the loop would block
// forever. It is a race of the std worker threads that exists independently of
// the backend. Terminating again once the worker is asleep wakes it up.
void TerminateRepeatedly(ConcurrentMessageLoop* loop) {
  for (int i = 0; i < 20; ++i) {
    loop->Terminate();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

// The backend handed to the loop created most recently.
FakeBackend* g_last_backend = nullptr;

std::unique_ptr<ConcurrentLoopBackend> CreateFakeBackend(
    const std::string& /*name_prefix*/, Thread::ThreadPriority /*priority*/,
    size_t /*worker_count*/) {
  auto backend = std::make_unique<FakeBackend>();
  g_last_backend = backend.get();
  return backend;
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

class ConcurrentMessageLoopBackendTest : public ::testing::Test {
 protected:
  void SetUp() override {
    g_last_backend = nullptr;
    ConcurrentMessageLoop::SetBackendFactoryForTesting(&CreateFakeBackend);
  }

  void TearDown() override {
    ConcurrentMessageLoop::SetBackendFactoryForTesting(nullptr);
    g_last_backend = nullptr;
  }

  FakeBackend* backend() const { return g_last_backend; }
};

}  // namespace

TEST_F(ConcurrentMessageLoopBackendTest, PostTaskIsForwardedToBackend) {
  ConcurrentMessageLoop loop("with-backend", Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);

  CountDownLatch latch(1);
  const std::thread::id caller_thread = std::this_thread::get_id();
  std::thread::id task_thread{};
  std::atomic<int> run_count{0};
  loop.PostTask([&]() {
    task_thread = std::this_thread::get_id();
    run_count.fetch_add(1);
    latch.CountDown();
  });
  latch.Wait();

  EXPECT_EQ(run_count.load(), 1);
  EXPECT_NE(task_thread, caller_thread);
  EXPECT_EQ(backend()->post_task_count_.load(), 1);
}

TEST_F(ConcurrentMessageLoopBackendTest, NullTaskIsNotForwardedToBackend) {
  ConcurrentMessageLoop loop("with-backend", Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);

  loop.PostTask(nullptr);

  EXPECT_EQ(backend()->post_task_count_.load(), 0);
}

TEST_F(ConcurrentMessageLoopBackendTest,
       RunsTasksOnCurrentThreadWorkerIsForwardedToBackend) {
  ConcurrentMessageLoop loop("with-backend", Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);

  EXPECT_FALSE(loop.RunsTasksOnCurrentThreadWorker());

  CountDownLatch latch(1);
  std::atomic<bool> runs_on_worker_inside_task{true};
  loop.PostTask([&]() {
    runs_on_worker_inside_task.store(loop.RunsTasksOnCurrentThreadWorker());
    latch.CountDown();
  });
  latch.Wait();

  EXPECT_TRUE(runs_on_worker_inside_task.load());
  // Once outside the task and once inside it.
  EXPECT_EQ(backend()->runs_tasks_count_.load(), 2);
}

TEST_F(ConcurrentMessageLoopBackendTest, GetWorkerCountIsForwardedToBackend) {
  ConcurrentMessageLoop loop("with-backend", Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);

  // Not the worker count the loop was created with.
  EXPECT_EQ(loop.GetWorkerCount(), FakeBackend::kWorkerCount);
  EXPECT_EQ(backend()->get_worker_count_count_.load(), 1);
}

TEST_F(ConcurrentMessageLoopBackendTest, TerminateIsForwardedToBackend) {
  auto loop = std::make_unique<ConcurrentMessageLoop>(
      "with-backend", Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);

  loop->Terminate();

  EXPECT_EQ(backend()->terminate_count_.load(), 1);
}

TEST_F(ConcurrentMessageLoopBackendTest,
       PostTaskAfterTerminateRunsSynchronouslyOnCaller) {
  ConcurrentMessageLoop loop("with-backend", Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);
  loop.Terminate();

  const std::thread::id caller_thread = std::this_thread::get_id();
  std::atomic<int> run_count{0};
  std::thread::id task_thread{};
  loop.PostTask([&]() {
    task_thread = std::this_thread::get_id();
    run_count.fetch_add(1);
  });

  EXPECT_EQ(run_count.load(), 1);
  EXPECT_EQ(task_thread, caller_thread);
  // The task is run by the loop itself, not handed to the backend.
  EXPECT_EQ(backend()->post_task_count_.load(), 0);
}

// What the backend factory received for the loop created most recently.
std::string g_received_name_prefix;
Thread::ThreadPriority g_received_priority = Thread::ThreadPriority::LOW;
size_t g_received_worker_count = 0;

std::unique_ptr<ConcurrentLoopBackend> CreateRecordingBackend(
    const std::string& name_prefix, Thread::ThreadPriority priority,
    size_t worker_count) {
  g_received_name_prefix = name_prefix;
  g_received_priority = priority;
  g_received_worker_count = worker_count;
  return CreateFakeBackend(name_prefix, priority, worker_count);
}

TEST_F(ConcurrentMessageLoopBackendTest, BackendReceivesTheLoopArguments) {
  ConcurrentMessageLoop::SetBackendFactoryForTesting(&CreateRecordingBackend);
  const std::string name_prefix = "backend-arguments";
  const Thread::ThreadPriority priority = Thread::ThreadPriority::HIGH;
  const size_t worker_count = 3;

  ConcurrentMessageLoop loop(name_prefix, priority, worker_count);

  EXPECT_EQ(g_received_name_prefix, name_prefix);
  EXPECT_EQ(g_received_priority, priority);
  EXPECT_EQ(g_received_worker_count, worker_count);
}

TEST(ConcurrentMessageLoopStdBackendTest,
     WorkerThreadsAreTheBackendWhenNothingElseIsSelected) {
  // No backend factory is selected and, on a platform that selects no other
  // backend, the loop runs on the std worker threads.
  std::atomic<int> setter_call_count{0};
  Thread::ThreadConfigSetter setter =
      [&setter_call_count](const Thread::ThreadConfig& /*config*/) {
        setter_call_count.fetch_add(1);
      };
  const size_t worker_count = 3;
  ConcurrentMessageLoop loop("without-backend", setter,
                             Thread::ThreadPriority::NORMAL, worker_count);

  CountDownLatch latch(1);
  std::atomic<bool> runs_on_worker_inside_task{false};
  loop.PostTask([&]() {
    runs_on_worker_inside_task.store(loop.RunsTasksOnCurrentThreadWorker());
    latch.CountDown();
  });
  latch.Wait();

  EXPECT_TRUE(WaitUntil([&]() {
    return setter_call_count.load() == static_cast<int>(worker_count);
  })) << "Every std worker thread applies the setter once on startup";
  EXPECT_EQ(loop.GetWorkerCount(), worker_count);
  EXPECT_TRUE(runs_on_worker_inside_task.load());
  EXPECT_FALSE(loop.RunsTasksOnCurrentThreadWorker());

  TerminateRepeatedly(&loop);
}

TEST(ConcurrentMessageLoopStdBackendTest, BackendIsNeverNull) {
  ConcurrentMessageLoop loop("always-a-backend", Thread::ThreadPriority::NORMAL,
                             2);
  EXPECT_NE(CreateConcurrentLoopBackend("always-a-backend",
                                        Thread::SetCurrentThreadName,
                                        Thread::ThreadPriority::NORMAL, 1),
            nullptr);
  EXPECT_FALSE(loop.RunsTasksOnCurrentThreadWorker());
  EXPECT_EQ(loop.GetWorkerCount(), 2u);

  TerminateRepeatedly(&loop);
}

TEST_F(ConcurrentMessageLoopBackendTest, NoWorkerThreadIsStartedWithBackend) {
  std::atomic<int> setter_call_count{0};
  Thread::ThreadConfigSetter setter =
      [&setter_call_count](const Thread::ThreadConfig& /*config*/) {
        setter_call_count.fetch_add(1);
      };
  ConcurrentMessageLoop loop("with-backend", setter,
                             Thread::ThreadPriority::NORMAL, 4);
  ASSERT_NE(backend(), nullptr);

  // A task runs to completion and no std worker thread has started: every
  // std worker thread would apply the setter once on startup.
  CountDownLatch latch(1);
  std::atomic<bool> runs_on_worker_inside_task{false};
  loop.PostTask([&]() {
    runs_on_worker_inside_task.store(loop.RunsTasksOnCurrentThreadWorker());
    latch.CountDown();
  });
  latch.Wait();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));

  EXPECT_TRUE(runs_on_worker_inside_task.load());
  EXPECT_EQ(setter_call_count.load(), 0);
}

TEST_F(ConcurrentMessageLoopBackendTest,
       LoopsCreatedByCreateKeepTheirWorkerThreads) {
  std::atomic<int> setter_call_count{0};
  Thread::ThreadConfigSetter setter =
      [&setter_call_count](const Thread::ThreadConfig& /*config*/) {
        setter_call_count.fetch_add(1);
      };
  const size_t worker_count = 2;
  auto loop = ConcurrentMessageLoop::Create(setter, worker_count);

  // The backend factory was not consulted and the loop runs on std workers.
  EXPECT_EQ(backend(), nullptr);
  EXPECT_EQ(loop->GetWorkerCount(), worker_count);
  EXPECT_TRUE(WaitUntil([&]() {
    return setter_call_count.load() == static_cast<int>(worker_count);
  })) << "Every std worker thread applies the setter once on startup";
  TerminateRepeatedly(loop.get());
}

TEST_F(ConcurrentMessageLoopBackendTest,
       SetBackendFactoryForTestingRestoresTheDefaultSelection) {
  ConcurrentMessageLoop::SetBackendFactoryForTesting(nullptr);
  ConcurrentMessageLoop loop("default-selection",
                             Thread::ThreadPriority::NORMAL, 2);

  // The fake factory is no longer consulted.
  EXPECT_EQ(backend(), nullptr);
}

}  // namespace fml
}  // namespace lynx
