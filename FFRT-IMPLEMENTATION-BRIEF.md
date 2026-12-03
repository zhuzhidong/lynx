# FFRT 接入实现：交接说明

> 本文件是给无人值守开发 session 的任务说明，不是仓库文档，不要提交。

## 0. 任务

按 `RFC-FFRT-Integration.md` 完成四个落地步骤的实现、验证和提交。全部提交在本地 `develop` 分支上，不推送。

## 1. 唯一依据

- 方案以仓库根目录的 `RFC-FFRT-Integration.md` 为准（已在 `develop` 上提交，`6df4f6ef0`）。动手前完整读一遍。
- 本文件只补充 RFC 里没有的执行细节和已知陷阱。两者冲突时以 RFC 为准。
- 如果发现 RFC 的某条结论与代码事实不符（例如某个接口不存在、某个行为不同），不要改 RFC，也不要悄悄换一种设计。按最接近 RFC 意图的可行方式实现，并在报告里单独列出。

## 2. 硬性规则

1. **不推送。** 任何情况下都不要执行 `git push`，不要改动任何远端。
   环境变量里有 `GITHUB_TOKEN`，本任务用不到。不要用它做任何操作，包括 `gh` 命令和 GitHub API 的读写；不要把它打印到输出里，也不要写进任何文件或提交。需要的代码都在本地：两个可复用的分支已经抓取为远端跟踪分支（`cct/` 前缀），确实需要更新时用 `git fetch cct`，它走的是 SSH，与这个 token 无关。
2. **提交在本地 `develop` 上。** 每个步骤单独提交，一个步骤可以有多个提交。不要新建分支，不要 rebase、amend 已有的提交，不要改写历史。
3. **只用明确的路径提交。** 禁止 `git add -A`、`git add .`、`git commit -a`。
4. **以下内容永远不要提交：**
   - `explorer/harmony/build-profile.json5`（工作区里已有的本地改动，可能用于签名，保留不动）
   - 本文件 `FFRT-IMPLEMENTATION-BRIEF.md`
   - 报告文件 `FFRT-IMPLEMENTATION-REPORT.md`
   - 任何实验产物、trace、日志
5. **提交信息沿用仓库格式。** 主题行是 `[分类] 英文祈使句`，正文说明改了什么、为什么，最后一行是 `TEST: ...`，写实际做过的验证。可参考 `git log -5`。
6. **没有验证过的东西不要声称验证过。** 每个提交的 `TEST:` 行必须对应真实执行过的命令和结果。做不了的验证要在报告里明说。
7. **不绕过阻塞。** 构建失败、测试失败、设备断开时，先如实记录。修不好就停下这一步，继续做不依赖它的部分。
8. **不扩大范围。** RFC 没要求的功能不要加，顺手重构不要做。
9. **不要为了通过验证而削弱验证。** 例如不要删测试、不要降低阈值、不要只挑好看的数据。
10. 动手前先读仓库根目录的 `AGENTS.md`，并按它的要求查阅 `agents/` 下的相关文档。

## 3. 起点状态

- 当前分支：本地 `develop`，比 `origin/develop` 多 2 个提交（一个 `.gitignore` 相关，一个是 RFC）。
- 工作区：只有 `explorer/harmony/build-profile.json5` 是未提交的修改。
- 远端 `cct` 指向 fork `zhuzhidong/lynx`，上面有两个可复用的分支（**只取代码片段，不要合并这两个分支**）：
  - `cct/pr/fml-concurrent-loop-backend-abstraction`：即上游 PR #7871，基于 2026-07 的 develop，落后当前 develop 约 1800 个提交。
  - `cct/perf/ffrt-parallelization`：Starlight 并行测量的实验分支，基于 2026-11 的 develop。
- 环境：鸿蒙构建已经跑通过，依赖已安装，真机通过 hdc 连接。

## 4. 四个步骤

按顺序做。每一步完成并验证后再提交，然后进入下一步。

### 步骤 1：转发、FFRT 后端、后端开关

**做什么**

- 新增后端接口，共四个方法：投递任务、判断当前线程是否是自己的 worker、返回 worker 数、终止。
- `fml::ConcurrentMessageLoop`（`base/include/fml/concurrent_message_loop.h`、`base/src/fml/concurrent_message_loop.cc`）原有的 std 线程池实现一行不搬。构造时能创建出后端就用后端、不启动 std 线程；四个方法开头加“有后端就转给后端”。
- 新增 FFRT 后端，只在鸿蒙编译。
- 后端选择宏（编译期，只在鸿蒙生效，默认开）和后端运行时开关（std 或 FFRT，默认 FFRT）。

**可复用 PR #7871 的部分**

- `base/include/fml/concurrent_message_loop_backend.h`：后端接口声明。
- `base/src/fml/platform/harmony/concurrent_loop_backend_ffrt.{h,cc}`：FFRT 后端。
- `base/src/fml/concurrent_message_loop_backend_test.cc`：契约测试，改造后使用。
- `base/src/BUILD.gn`、`base/src/base.gni`、`base/platform/harmony/harmony.gni`、`base/platform/harmony/oh-package.json5` 里的 FFRT 接线。

**不要从 PR #7871 带过来的部分**

- `BackendStd` 的搬移和门面重写。那是步骤 4 的内容。
- 工厂里“鸿蒙一律返回 FFRT 后端、其他平台返回 std 后端”的逻辑。本方案是：没有选中其他后端时返回空，走原实现。
- `base/docs/` 下的 spec、plan、test plan。

**需要你自行决定并写进报告的点**

- 宏的 GN 参数名和 C++ 宏名，以及运行时开关的键名。参照仓库现有命名风格。
- 运行时开关的读取方式。有一个约束：`base/fml` 不能引用 `core` 的头文件，而 `LynxEnv` 在 `core` 里。可选做法是在 `fml` 里提供一个静态的钩子或设置函数，由 `core` 的 `TaskRunnerManufactor::GetConcurrentLoop` 在并发池第一次创建之前调用。未设置时默认走 std，这样主机单测和 headless 构建不受影响。
- FFRT 后端的生效范围。`TaskRunnerManufactor` 里的两个进程级并发池是一定要覆盖的。Clay 通过 `ConcurrentMessageLoop::Create` 创建自己的实例，建议不要让它受影响，以缩小影响面。
- `@ppd/ffrt` 的版本。PR #7871 用的是 1.1.9，`perf/ffrt-parallelization` 用的是 1.1.11，以本机能装上并能编译通过的为准。

**验证**

- 鸿蒙构建通过。
- 主机单元测试：原有的并发池测试全部通过（没有后端时行为不变）；用假的后端验证四个方法都会转发、有后端时不启动 std 线程。
- 真机：explorer 能启动；在 FFRT 和 std 两种后端下，`stress-text` 和 `article-reader` 两个页面渲染一致；没有新增崩溃日志。

### 步骤 2：可等待任务

**做什么**

- `ConcurrentMessageLoop` 新增一个成员方法：投递任务并返回句柄。
- 新增句柄类型：对外只有 `Wait()`，可以复制，内部实现不暴露。
- 只实现一次，写在 `PostTask` 之上，和后端无关。不使用 FFRT 的原生句柄和原生等待。
- 行为、生命周期和约定见 RFC 2.3，逐条实现。

**实现要点**

- 每次调用创建一个共享对象（完成标志加条件变量）。`base` 里已有 `fml::CountDownLatch`，位于 `base/include/fml/synchronization/count_down_latch.h`，它的 `CountDown()` 必须恰好调用一次。
- 发信号放在保证会执行的位置，任务异常退出时也不能漏掉。
- 句柄自己持有一份共享对象的引用。只要句柄还在，任务结束时对象不能被销毁。
- 在池的 worker 线程上调用时，不投递，直接在当前线程执行，返回的句柄等待时立即返回。

**验证（主机单元测试）**

- 等待会阻塞到任务完成，任务写入的结果对等待方可见。
- 句柄复制后，各份等的是同一个任务；同一句柄可以多次等待；多个线程可以同时等待。
- 空任务、池已终止、在 worker 线程上调用，这三种情况都不阻塞且结果正确。
- 任务抛出异常时仍然会发信号。
- 一次投递大量任务，全部等待后无死锁、无丢失。
- 用假的后端再跑一遍上述测试。

### 步骤 3：并行布局测量

**做什么**

- Starlight 的 linear、flex、compose、grid 四类布局算法加入并行测量，写法见 RFC 2.4：先判断并行是否可用，再检查并行条件，然后调用并行接口，失败则走原来的串行循环。不使用条件编译。
- 并行测量用步骤 2 的可等待任务实现：分片投到高优先级并发池，逐个等待。
- 特性宏（编译期，目前只在鸿蒙的 GN 中定义，默认开）和并行测量运行时开关（默认开）。宏关闭时并行接口是一个返回 false 的桩。
- 公共代码里不出现 FFRT，也不出现平台判断。

**可复用 `cct/perf/ffrt-parallelization` 的部分**

- `core/renderer/starlight/layout/` 下的五个布局算法文件（`linear`、`flex`、`compose_row_column`、`grid` 的 `.cc` 和 `.h`）里的算法改动。
- `parallel_measure.h` 的声明形态和分片策略：调用线程先测前 8 项预热字体缓存；其余分片，分片大小按批量自适应，目标 8 个 worker，下限 8，上限 256。阈值 8。

**不要带过来的部分**

- 所有 HiTrace 相关内容：`hitrace/trace.h` 的 include、所有 `OH_HiTrace_*` 调用、`base/include/trace/ffrt_profiling.h` 和 `IsFFRTProfilingEnabled`、`element_manager.cc` 里的插桩、`runtime_trace_event_def.h` 的改动。
- 环境变量 `LYNX_FFRT_CHUNK`。代码库里没有用环境变量做开关的先例，分片大小用常量。
- `core/renderer/starlight/BUILD.gn` 里指向 `platform/harmony/lynx_harmony/oh_modules/@ppd/ffrt/include` 的 include 路径。
- `FiberBatchSetAttribute` 相关的 lepus 绑定、explorer showcase 的改动、`thread_mode` URL 参数。它们与并行测量无关。
- `platform/harmony` 下 `ui_list.cc`、`ui_scroll.cc` 对并行接口的调用。它们不在 RFC 范围内，本次不做，在报告里列为后续事项。

**实现要点**

- 取高优先级并发池用 `TaskRunnerManufactor::GetConcurrentLoop`，直接在并发池上调用可等待任务的方法。
- 运行时开关用 `tasm::LynxEnv` 的布尔键，每次布局都会读到，注意不要在循环里重复解析。
- 并行关闭时的路径必须和改动前的代码行为一致。linear 和 compose 的权重检查要放在可用性判断之后。

**验证（真机）**

- `article-reader` 的测量阶段耗时、`stress-text` 的首帧 patch 耗时：串行和并行各测多轮后对比。单次测量的噪声约为 7%，差值在这个范围内不能当作结论。
- 并行和串行的渲染结果一致。截图对比要做像素级的亮度差分，并排除状态栏区域。不要用 PNG 的字节差来判断。
- `stress-mall`、`video-feed` 这两个没有并行机会的页面不出现劣化。
- 运行时开关关闭时，行为和串行基线一致。
- 没有新增崩溃日志。
- 测得的数字写进报告，不要改 RFC 里的数字。

### 步骤 4：切换到桥接模式

**做什么**

- 把 std 线程池实现原样搬进一个后端类，四个并发池方法改成一概转发，从头文件里删掉 std 线程池的成员。
- 没有选中其他后端时，工厂返回 std 后端。
- 步骤 2 的可等待任务仍然留在并发池这一层，不搬进后端。
- 这是纯重构，行为不能变。

**可复用 PR #7871 的部分**

- `base/src/fml/concurrent_loop_backend_std.{h,cc}` 和契约测试。

**重点核对的风险点**

- 判断“当前线程是否是 worker”用的线程局部变量，搬进类之后语义要和原来一致。
- 析构和终止的先后顺序。
- iOS 上自动释放池的分支。
- 关闭后任务改为同步执行的兜底逻辑放在哪一层。
- PR #7871 在搬移时出过一次只能移动的闭包引发的 bug，它的契约测试就是那时补的。

**验证**

- 主机上，std 后端的契约测试和原有的并发池测试全部通过；步骤 2 的可等待任务测试全部通过。
- 鸿蒙重新构建，重跑步骤 1 和步骤 3 的真机验证。
- 至少尝试编译一个非鸿蒙平台（iOS、Android、macOS 中工具链可用的任何一个）。编译不了就在报告里明确写出哪些平台没有编译过。

## 5. 已知陷阱

- **并发池单例的 `GetTaskRunner()` 不能用。** `TaskRunnerManufactor::GetConcurrentLoop` 返回的是进程级单例，没有被 `shared_ptr` 持有。对它调用 `GetTaskRunner()` 得到的 runner，内部的弱引用是失效的，它的 `PostTask` 会把任务直接放在调用线程上同步执行，不报错但也不会并行。要直接使用并发池本身。
- **`base::closure` 只能移动。** `ffrt::queue` 的 `submit` 要求闭包可以拷贝，需要用 `shared_ptr` 包一层。PR #7871 的 FFRT 后端已经这样处理。
- **core 的构建目标里没有定义 `OS_HARMONY`。** 鸿蒙专属的宏要通过 GN 的 `is_harmony` 来定义。`base` 的构建目标里是否有这个平台宏，动手时先确认。
- **线程模式需要系统 API 20 及以上。** 如果构建在这个符号上失败，先查这里。
- **真机上带查询参数的 URL 不能直接用 hdc shell 传。** 嵌套引号会破坏 URL，要用 `page_scroll.py` 驱动器。连续加载失败会污染 app 的运行时状态，需要卸载重装后再测。
- **构建和环境方面的注意事项**记录在 memory 的 `lynx-harmony-source-build.md`、`lynx-explorer-automation.md`、`lynx-ffrt-parallelization-results.md` 里，动手前先读。

## 6. 验证环境

- 真机：`hdc list targets` 能看到设备。设备需要保持连接并处于解锁状态。
- 鸿蒙构建：之前已经跑通过。`.claude/skills/ffrt-parallelization/scripts/` 下有 `build.py`、`deploy.py`、`scenario.py`、`collect.py`、`query.py`、`aggregate.py` 等脚本。
- 场景页面：`~/Workspace/OpenSource/lynx-examples/examples/` 下有 `stress-text`、`article-reader`、`stress-mall`、`video-feed` 等现成的页面。
- 设备验证的驱动脚本在 `cct/perf/ffrt-parallelization` 分支的 `explorer/harmony/autotest/` 下（`scenario.json`、`page_scroll.py`）。可以取出本地使用，但它们不属于本次提交范围。

## 7. 报告

全部做完或停下时，在仓库根目录写 `FFRT-IMPLEMENTATION-REPORT.md`，不要提交。内容包括：

1. **提交清单。** 每个提交的哈希、主题、属于哪一步、包含哪些文件。
2. **验证结果。** 每个步骤实际执行了哪些构建、测试和真机验证，结果是什么，附关键输出的摘录。性能数字给出串行和并行各轮的原始值。
3. **没有做到的验证。** 是什么、为什么、建议怎么补。
4. **自行决定的点。** 宏名、开关键名、文件位置、开关的读取方式等，以及理由。
5. **与 RFC 不一致的地方。** 代码事实和 RFC 的冲突，以及实际采用的实现方式。
6. **风险和后续事项。** 包括步骤 4 在非鸿蒙平台上的编译情况。

## 8. 完成标准

四个步骤都已提交，并且每个提交都有真实的构建和测试依据；或者，无法继续的阻塞已经连同原因写进了报告。两者满足其一才算完成。
