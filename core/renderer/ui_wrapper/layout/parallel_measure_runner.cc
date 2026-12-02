// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "core/renderer/ui_wrapper/layout/parallel_measure_runner.h"

#include <algorithm>
#include <vector>

#include "base/include/fml/concurrent_message_loop.h"
#include "core/base/threading/task_runner_manufactor.h"
#include "core/renderer/starlight/layout/parallel_measure.h"
#include "core/renderer/utils/lynx_env.h"

namespace lynx {
namespace tasm {
namespace {

bool IsParallelMeasureEnabled() {
  return LynxEnv::GetInstance().EnableStarlightParallelMeasure();
}

// Posts one task per chunk to the high priority concurrent loop, then waits
// for every chunk. Posting them all before waiting is what makes them run at
// the same time.
void MeasureIndices(size_t count, size_t first, size_t chunk,
                    void (*fn)(void*, size_t), void* ctx) {
  fml::ConcurrentMessageLoop& loop =
      base::TaskRunnerManufactor::GetConcurrentLoop(
          base::ConcurrentTaskType::HIGH_PRIORITY);
  std::vector<fml::ConcurrentTaskHandle> handles;
  for (size_t begin = first; begin < count; begin += chunk) {
    const size_t end = std::min(begin + chunk, count);
    handles.push_back(loop.PostTaskAndWaitable([fn, ctx, begin, end]() {
      for (size_t idx = begin; idx < end; ++idx) {
        fn(ctx, idx);
      }
    }));
  }
  for (auto& handle : handles) {
    handle.Wait();
  }
}

constexpr starlight::ParallelMeasureRunner kRunner = {&IsParallelMeasureEnabled,
                                                      &MeasureIndices};

}  // namespace

void RegisterParallelMeasureRunner() {
  starlight::SetParallelMeasureRunner(&kRunner);
}

}  // namespace tasm
}  // namespace lynx
