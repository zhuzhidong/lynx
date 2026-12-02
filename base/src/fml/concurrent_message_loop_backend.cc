// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "base/include/fml/concurrent_message_loop_backend.h"

#include <atomic>
#include <utility>

#include "base/include/fml/concurrent_message_loop.h"
#include "base/src/fml/concurrent_loop_backend_std.h"
#include "build/build_config.h"
#if defined(OS_HARMONY) && defined(FML_ENABLE_FFRT_CONCURRENT_LOOP_BACKEND)
#include "base/src/fml/platform/harmony/concurrent_loop_backend_ffrt.h"
#endif

namespace lynx {
namespace fml {

namespace {
// Whether loops created from now on use the FFRT backend. FFRT is the default
// where the backend is compiled in.
std::atomic_bool& FFRTBackendEnabled() {
  static std::atomic_bool enabled{true};
  return enabled;
}
}  // namespace

void ConcurrentMessageLoop::SetFFRTBackendEnabled(bool enabled) {
  FFRTBackendEnabled().store(enabled);
}

std::unique_ptr<ConcurrentLoopBackend> CreateConcurrentLoopBackend(
    const std::string& name_prefix,
    const Thread::ThreadConfigSetter& thread_config_setter,
    Thread::ThreadPriority priority, size_t worker_count,
    bool allow_alternative) {
#if defined(OS_HARMONY) && defined(FML_ENABLE_FFRT_CONCURRENT_LOOP_BACKEND)
  if (allow_alternative && FFRTBackendEnabled().load()) {
    return std::make_unique<ConcurrentLoopBackendFFRT>(name_prefix, priority,
                                                       worker_count);
  }
#else
  (void)allow_alternative;
#endif
  return std::make_unique<ConcurrentLoopBackendStd>(
      name_prefix, priority, worker_count, thread_config_setter);
}

}  // namespace fml
}  // namespace lynx
