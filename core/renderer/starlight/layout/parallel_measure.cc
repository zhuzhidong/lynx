// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "core/renderer/starlight/layout/parallel_measure.h"

#include <algorithm>
#include <atomic>

namespace lynx {
namespace starlight {

#if LYNX_STARLIGHT_PARALLEL_MEASURE

namespace {
std::atomic<const ParallelMeasureRunner*>& Runner() {
  static std::atomic<const ParallelMeasureRunner*> runner{nullptr};
  return runner;
}

// The calling thread measures this many children before the others are handed
// out, which warms up the font caches the measurements share.
constexpr size_t kWarmupCount = 8;
// The remaining children are split into this many tasks. Each task has at
// least kMinChunk children, as handing out very small tasks costs more than
// running them, and at most kMaxChunk, which keeps enough tasks in flight.
constexpr size_t kTargetTaskCount = 8;
constexpr size_t kMinChunk = 8;
constexpr size_t kMaxChunk = 256;
}  // namespace

void SetParallelMeasureRunner(const ParallelMeasureRunner* runner) {
  Runner().store(runner);
}

bool IsParallelMeasureAvailable(size_t count) {
  if (count < kParallelMeasureThreshold) {
    return false;
  }
  const ParallelMeasureRunner* runner = Runner().load();
  return runner != nullptr && runner->is_enabled();
}

bool ParallelMeasureIndices(size_t count, size_t threshold,
                            void (*fn)(void*, size_t), void* ctx) {
  if (count < threshold || !IsParallelMeasureAvailable(count)) {
    return false;
  }

  const ParallelMeasureRunner* runner = Runner().load();
  const size_t warmup = std::min(kWarmupCount, count);
  for (size_t idx = 0; idx < warmup; ++idx) {
    fn(ctx, idx);
  }
  const size_t remaining = count - warmup;
  const size_t chunk =
      std::min(std::max(remaining / kTargetTaskCount, kMinChunk), kMaxChunk);
  runner->measure(count, warmup, chunk, fn, ctx);
  return true;
}

#else  // !LYNX_STARLIGHT_PARALLEL_MEASURE

void SetParallelMeasureRunner(const ParallelMeasureRunner* /*runner*/) {}

bool IsParallelMeasureAvailable(size_t /*count*/) { return false; }

bool ParallelMeasureIndices(size_t /*count*/, size_t /*threshold*/,
                            void (* /*fn*/)(void*, size_t), void* /*ctx*/) {
  return false;
}

#endif  // LYNX_STARLIGHT_PARALLEL_MEASURE

}  // namespace starlight
}  // namespace lynx
