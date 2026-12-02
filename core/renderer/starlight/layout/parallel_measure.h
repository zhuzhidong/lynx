// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef CORE_RENDERER_STARLIGHT_LAYOUT_PARALLEL_MEASURE_H_
#define CORE_RENDERER_STARLIGHT_LAYOUT_PARALLEL_MEASURE_H_

#include <cstddef>

namespace lynx {
namespace starlight {

// Fewer children than this are measured serially, whatever the switches say.
constexpr size_t kParallelMeasureThreshold = 8;

// Runs the children measurements in parallel. Starlight has no dependency on
// the concurrent loop or on the runtime switches, so the renderer provides
// this at startup with SetParallelMeasureRunner.
struct ParallelMeasureRunner {
  // True when parallel measure is switched on at runtime.
  bool (*is_enabled)();
  // Runs fn(ctx, idx) for every idx in [first, count), several indices at a
  // time and at most `chunk` of them per task, and returns once all of them
  // are done.
  void (*measure)(size_t count, size_t first, size_t chunk,
                  void (*fn)(void*, size_t), void* ctx);
};

// Sets the runner used by the layout algorithms. `runner` must outlive every
// layout. Does nothing where parallel measure is not compiled in.
void SetParallelMeasureRunner(const ParallelMeasureRunner* runner);

// True when the layout algorithms may measure `count` children in parallel:
// parallel measure is compiled in, switched on at runtime, and there are
// enough children. Read once per layout, before the children are inspected.
bool IsParallelMeasureAvailable(size_t count);

// Runs fn(ctx, idx) for every idx in [0, count) in parallel and returns true.
// Returns false when nothing was run, either because parallel measure is not
// available or because there are fewer than `threshold` items; the caller
// must then run its serial loop.
bool ParallelMeasureIndices(size_t count, size_t threshold,
                            void (*fn)(void*, size_t), void* ctx);

}  // namespace starlight
}  // namespace lynx

#endif  // CORE_RENDERER_STARLIGHT_LAYOUT_PARALLEL_MEASURE_H_
