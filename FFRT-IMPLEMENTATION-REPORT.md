# FFRT 接入实现报告

> 日期：2026-12-03 · 依据：`RFC-FFRT-Integration.md`、`FFRT-IMPLEMENTATION-BRIEF.md`
>
> 分支：[`feature/ffrt-integration`](https://github.com/zhuzhidong/lynx/tree/feature/ffrt-integration)，已推送到 fork `cct`（`zhuzhidong/lynx`）。

四个步骤的提交都做在本地 `develop` 上，每一步提交时都没有推送、没有新建分支、没有改写历史，所有提交都只用明确的路径加入。四个步骤全部完成并验证之后，按要求从 `develop` 切出 `feature/ffrt-integration`，推送到 fork `cct`。

分支上除了这四个步骤的提交，还有之前就在本地 `develop` 上的 2 个提交（`17e2a4afa`、`6df4f6ef0`），以及本报告和简报的提交。

## 1. 提交清单

| 步骤 | 提交 | 主题 | 文件 |
|---|---|---|---|
| 1 | `dffdd085e` | [Feature][FML] Let ConcurrentMessageLoop run its tasks on an FFRT backend on HarmonyOS | `base/include/fml/concurrent_message_loop.h`、`base/include/fml/concurrent_message_loop_backend.h`（新）、`base/include/base_public_headers.gni`、`base/src/fml/concurrent_message_loop.cc`、`base/src/fml/concurrent_message_loop_backend.cc`（新）、`base/src/fml/concurrent_message_loop_backend_test.cc`（新）、`base/src/fml/platform/harmony/concurrent_loop_backend_ffrt.{h,cc}`（新）、`base/src/BUILD.gn`、`base/src/base.gni`、`base/platform/harmony/harmony.gni`（新）、`base/platform/harmony/oh-package.json5`、`core/base/threading/task_runner_manufactor.cc`、`core/renderer/utils/lynx_env.{h,cc}`、`platform/harmony/lynx_harmony/src/main/ets/tasm/LynxTrailHub.ets` |
| 1 | `56cf185da` | [Infra][FML] Fix the style findings of the FFRT backend wiring | `base/src/BUILD.gn`（`gn format` 的排序）、`base/src/fml/platform/harmony/concurrent_loop_backend_ffrt.cc`（补 `<algorithm>`） |
| 2 | `b991d4bd6` | [Feature][FML] Add a waitable task to ConcurrentMessageLoop | `base/include/fml/concurrent_message_loop.h`、`base/src/fml/concurrent_task_handle.cc`（新）、`base/src/fml/concurrent_message_loop_waitable_test.cc`（新）、`base/src/BUILD.gn`、`base/src/base.gni` |
| 2 | `3c8ac6c0c` | [Testing][FML] Keep two concurrent loop tests clear of the worker shutdown race | `base/src/fml/concurrent_message_loop_backend_test.cc` |
| 3 | `067cd08fd` | [Feature][Starlight] Measure children in parallel on the concurrent loop | `config.gni`、`core/base/threading/task_runner_manufactor.{h,cc}`、`core/renderer/starlight/BUILD.gn`、`core/renderer/starlight/layout/parallel_measure.{h,cc}`（新）、`core/renderer/starlight/layout/{linear,flex,compose_row_column,grid}_layout_algorithm.{h,cc}`、`core/renderer/ui_wrapper/layout/BUILD.gn`、`core/renderer/ui_wrapper/layout/layout_context.cc`、`core/renderer/ui_wrapper/layout/parallel_measure_runner.{h,cc}`（新）、`core/renderer/utils/lynx_env.{h,cc}`、`platform/harmony/lynx_harmony/src/main/ets/tasm/LynxTrailHub.ets` |
| 4 | `08b1d182f` | [Refactor][FML] Move the std worker threads of ConcurrentMessageLoop behind the backend interface | `base/include/fml/concurrent_message_loop.h`、`base/include/fml/concurrent_message_loop_backend.h`、`base/src/fml/concurrent_message_loop.cc`、`base/src/fml/concurrent_message_loop_backend.cc`、`base/src/fml/concurrent_loop_backend_std.{h,cc}`（新）、`base/src/fml/concurrent_loop_backend_contract_test.cc`（新）、`base/src/fml/concurrent_message_loop_backend_test.cc`、`base/src/BUILD.gn` |
| 4 | `8c3c21f5e` | [Infra][FML] Add the includes cpplint asks for in the std backend | `base/include/fml/concurrent_message_loop.h`、`base/src/fml/concurrent_loop_backend_std.cc` |

没有提交的内容：`explorer/harmony/build-profile.json5`（保持原样未动）和所有实验产物。本报告和简报是在四个步骤的提交之后另行提交的。真机验证时在工作区里临时改过两个 explorer 文件，用来从启动参数切换运行时开关，验证结束后已还原，没有进入任何提交：
- `explorer/harmony/lynx_explorer/src/main/ets/entryability/EntryAbility.ets`：读取 `lynx_trail` 参数并调用 `LynxTrailHub.setTrailMap`。
- `explorer/harmony/lynx_explorer/src/main/ets/pages/Lynx.ets`：识别 `?thread_mode=most_on_tasm`。

## 2. 验证结果

### 环境

- 真机：一台鸿蒙设备，API 26，系统版本 `PLR 7.0.0.457`，aarch64，12 核。
- 鸿蒙 SDK：HarmonyOS 26.0.0（API 26）。`@ppd/ffrt` 用的是 **1.1.11**（仓库里的最新版，本机装得上、编译通过）。
- 主机：macOS 27.2，Xcode 27.2。
- 主机单测的构建参数：`target_os="mac" is_debug=true enable_unittests=true use_flutter_cxx=false`。

### 步骤 1：转发、FFRT 后端、两个开关

构建
- 鸿蒙：`liblynxbase.so` 编译通过，`NEEDED` 里有 `libffrt.z.so`，未定义符号里有 `ffrt_queue_attr_set_thread_mode` 等；完整的 explorer hap 构建并安装成功。
- 把 `enable_ffrt_concurrent_loop_backend=false` 编了一次 `liblynxbase.so`：通过，库里没有任何 ffrt 引用。

主机单测
- `base_unittests_exec`：689 通过（排除项见第 3 节）。
- 新增的转发测试 13 项，连续跑 60 轮无失败：投递、判断 worker、worker 数、终止四个方法都转给假后端；空任务不转；终止后投递在调用线程同步执行；有后端时不启动 std 线程（线程配置回调一次都没被调用）；`Create()` 创建的并发池不查后端工厂。
- `lynx_base_unittests_exec` 中 LynxEnv 和 TaskRunner 相关的 15 项通过。

真机（3 轮冷启动 × 2 个页面 × 2 种后端，共 12 次）

| 页面 | FFRT 对 std，状态栏以下的像素亮度差分 | 新增故障日志 |
|---|---|---|
| `article-reader` | 3 轮均为 0 个像素不同，最大亮度差 0 | 无 |
| `stress-text` | 3 轮均为 0 个像素不同，最大亮度差 0 | 无 |

运行时开关确实生效：选 std 时进程里有 13 个 `LynxHighTask*` / `LynxNormalTask*` 线程，选 FFRT 时一个都没有。

### 步骤 2：可等待任务

主机单测（`b991d4bd6` 时）
- `base_unittests_exec`：705 通过（同样的排除项）。
- 16 项可等待任务测试，在 std 线程池和假后端上各跑一遍：等待会阻塞到任务完成且结果可见；句柄复制后等的是同一个任务，同一句柄可以多次等待，6 个线程同时等待；空任务、池已终止、在 worker 线程上调用，三种情况都不阻塞；丢掉句柄不影响任务；一次投递 2000 个任务全部完成、各执行一次、无死锁。
- 任务抛异常时仍然发信号：2 项 death test 通过。
- 这批测试连续跑 400 轮和 150 轮，无挂起、无失败。

真机（`article-reader`、`stress-text` × FFRT、std，共 4 次冷启动）：无新增故障日志，截图与步骤 1 逐像素一致。

### 步骤 3：并行布局测量

主机
- `starlight_unittest_exec` 97 通过，`starlight_geometry_unittest_exec` 25 通过（非鸿蒙平台上并行接口是桩，走原串行循环）。
- `dom_unittest_exec`：5207 通过，13 项失败。把步骤 3 的改动暂存后重新构建再跑，同样这 13 项失败，是与本次改动无关的既有失败（都是 Inspector 和数值样式相关的用例）。

鸿蒙：`default` 目标编译通过；`LYNX_STARLIGHT_PARALLEL_MEASURE` 只在鸿蒙的 Starlight 目标上有定义。

真机性能（每页串行和并行交替各跑多轮，下表是中位数和最小—最大值，单位 ms）
| 线程模式 | 页面 | 指标 (ms) | 串行：中位数（最小—最大） | 并行：中位数（最小—最大） | 中位数之差 |
|---|---|---|---|---|---|
| ALL_ON_UI（默认） | article-reader | 最大的一次 LayoutContext.Layout | 17.1 (16.5-17.9) | 17.4 (16.4-18.6) | +2.0% |
| ALL_ON_UI（默认） | article-reader | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 23.7 (22.9-24.4) | 24.2 (23.5-25.0) | +1.9% |
| ALL_ON_UI（默认） | article-reader | LayoutContext.Layout 总和 | 34.7 (33.3-35.8) | 35.3 (32.4-36.2) | +1.9% |
| ALL_ON_UI（默认） | article-reader | OnPatchFinishInnerForFiber 总和 | 47.1 (44.4-47.3) | 47.7 (45.5-48.3) | +1.3% |
| ALL_ON_UI（默认） | stress-text | 最大的一次 LayoutContext.Layout | 430.0 (400.6-442.7) | 363.9 (344.9-386.1) | -15.4% |
| ALL_ON_UI（默认） | stress-text | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 798.6 (770.1-809.9) | 733.7 (715.8-755.1) | -8.1% |
| ALL_ON_UI（默认） | stress-text | LayoutContext.Layout 总和 | 449.7 (418.6-462.8) | 383.0 (363.5-406.3) | -14.8% |
| ALL_ON_UI（默认） | stress-text | OnPatchFinishInnerForFiber 总和 | 822.8 (792.8-834.2) | 756.4 (738.5-780.7) | -8.1% |
| MOST_ON_TASM | article-reader | 最大的一次 LayoutContext.Layout | 20.1 (18.6-21.0) | 17.4 (16.2-19.6) | -13.6% |
| MOST_ON_TASM | article-reader | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 29.7 (26.0-32.0) | 26.1 (25.4-29.5) | -12.0% |
| MOST_ON_TASM | article-reader | LayoutContext.Layout 总和 | 38.2 (35.8-38.8) | 34.7 (33.2-37.2) | -9.1% |
| MOST_ON_TASM | article-reader | OnPatchFinishInnerForFiber 总和 | 52.9 (51.5-56.3) | 50.3 (48.2-52.6) | -4.9% |
| MOST_ON_TASM | stress-text | 最大的一次 LayoutContext.Layout | 203.3 (201.4-212.4) | 170.1 (159.4-172.8) | -16.3% |
| MOST_ON_TASM | stress-text | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 577.2 (574.8-597.6) | 544.0 (533.5-551.6) | -5.8% |
| MOST_ON_TASM | stress-text | LayoutContext.Layout 总和 | 222.0 (219.3-231.0) | 187.6 (177.6-191.5) | -15.5% |
| MOST_ON_TASM | stress-text | OnPatchFinishInnerForFiber 总和 | 601.0 (600.0-621.8) | 567.9 (556.8-575.1) | -5.5% |
| ALL_ON_UI（默认） | stress-mall | 最大的一次 LayoutContext.Layout | 7.9 (5.3-8.3) | 5.8 (5.3-7.9) | -26.3% |
| ALL_ON_UI（默认） | stress-mall | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 8.3 (6.1-8.8) | 7.3 (6.1-8.5) | -12.9% |
| ALL_ON_UI（默认） | stress-mall | LayoutContext.Layout 总和 | 489.5 (483.4-506.4) | 493.3 (478.3-508.0) | +0.8% |
| ALL_ON_UI（默认） | stress-mall | OnPatchFinishInnerForFiber 总和 | 792.6 (778.5-817.3) | 802.7 (771.1-816.0) | +1.3% |
| ALL_ON_UI（默认） | video-feed | 最大的一次 LayoutContext.Layout | 165.3 (161.5-200.3) | 164.5 (160.7-172.7) | -0.5% |
| ALL_ON_UI（默认） | video-feed | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 184.5 (180.2-219.2) | 183.3 (179.3-191.6) | -0.7% |
| ALL_ON_UI（默认） | video-feed | LayoutContext.Layout 总和 | 184.0 (179.1-219.3) | 181.9 (179.1-191.6) | -1.1% |
| ALL_ON_UI（默认） | video-feed | OnPatchFinishInnerForFiber 总和 | 208.8 (203.3-243.5) | 207.1 (205.6-216.6) | -0.8% |

读法：
- `stress-text` 的收益是可信的：两种线程模式下，首帧那一次布局的串行和并行的取值范围都不重叠，差值远大于 7% 的噪声。
- `article-reader` 在默认线程模式下没有收益也没有劣化（+2.0%，在噪声内）。`MOST_ON_TASM` 下是 −13.6%，但取值范围有重叠，只能算提示，不能当结论。
- `stress-mall`、`video-feed` 没有劣化（+0.8%、−0.5%，在噪声内）。
- RFC 1.4 里 `article-reader` 的 24.8 → 10.5 ms 没有复现。见第 6 节。

真机渲染（状态栏以下的像素亮度差分）
- `article-reader`、`stress-text`：并行对串行（开关关闭），默认线程模式和 `MOST_ON_TASM` 下都是 0 个像素不同；并行和串行的截图与步骤 2 的构建相比也都是 0。
- `video-feed`：并行对串行，0 个像素不同，最大亮度差 2。
- `stress-mall`：这个页面有动画，截图本身不是确定性的。同一变体两轮之间差 0.005%–0.24% 的像素，跨变体差 0.02%–0.17%，量级相同，所以像素差分对它不能下结论，也没有发现差异。

真机上共 94 次冷启动，没有新增故障日志。

### 步骤 4：切换到桥接模式

主机
- `base_unittests_exec`：714 项，713 通过，1 项按设计跳过（同样的排除项）。
- 后端契约测试对 std 后端全部通过：任务恰好执行一次且不在调用线程上；`RunsTasksOnCurrentThreadWorker` 只在任务里为真；worker 数；销毁时等正在运行的任务结束；终止后再投递在调用线程同步执行；每个 worker 线程都应用了线程配置回调。
- 步骤 2 的可等待任务测试全部通过（std 线程池现在就是 std 后端）。
- `lynx_base_unittests_exec` 中 LynxEnv 和 TaskRunner 相关的 15 项通过。
- 这批测试连续跑 300 轮，无挂起、无失败。

鸿蒙：`default` 目标编译通过，`liblynxbase.so` 里同时有 std 和 FFRT 两个后端。

真机上的后端契约测试
- 鸿蒙的单元测试配置本身生成不了（`testing/test.gni` 里有一个重复条目，`enable_unittests=true` 时 GN 报错，与本次改动无关）。所以把契约测试单独编译成可执行文件，连同 `liblynxbase.so` 推到设备上运行。
- std 和 FFRT 两个后端各 7 项，连续跑 3 轮，每轮 14 项通过、1 项跳过。FFRT 后端得到确认的性质：两个 worker 会同时领走两个任务，第三个要等；销毁时等正在运行的任务，并丢弃还没开始的任务。

真机（步骤 1 的检查重跑）
- `article-reader`、`stress-text` × FFRT、std × 3 轮，共 12 次冷启动：无新增故障日志；FFRT 对 std 0 个像素不同，与步骤 3 的构建相比也是 0。

真机（步骤 3 的检查重跑）
- 4 个页面 × 并行、串行 × 2 轮，共 16 次冷启动：无新增故障日志；`article-reader`、`stress-text` 并行对串行 0 个像素不同，与步骤 3 的构建相比也是 0；`video-feed` 最大亮度差 2；`stress-mall` 同样受动画影响（0.018%）。
- 性能重测（systrace 构建，默认线程模式，串行和并行交替）：

| 页面 | 指标 (ms) | 串行：中位数（最小—最大） | 并行：中位数（最小—最大） | 中位数之差 |
|---|---|---|---|---|
| `article-reader` | 最大的一次 LayoutContext.Layout | 17.0 (16.5–17.5) | 17.3 (17.0–22.4) | +1.7% |
| `article-reader` | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 23.6 (22.5–25.2) | 23.4 (23.3–28.5) | −0.8% |
| `stress-text` | 最大的一次 LayoutContext.Layout | 412.4 (401.7–423.5) | 370.8 (352.9–388.1) | −10.1% |
| `stress-text` | 最大的一次 OnPatchFinishInnerForFiber（首帧 patch） | 780.2 (771.9–792.1) | 740.1 (720.6–757.1) | −5.1% |
| `stress-mall` | LayoutContext.Layout 总和 | 1357.8 (1305.3–1380.9) | 1378.5 (1325.2–1390.1) | +1.5% |
| `video-feed` | 最大的一次 LayoutContext.Layout | 210.2 (162.1–232.1) | 165.2 (161.2–175.0) | −21.4% |

  `article-reader`、`stress-text` 各 6 轮，`stress-mall`、`video-feed` 各 5 轮，`video-feed` 又补了 8 轮。`stress-text` 的收益和步骤 3 一致，取值范围不重叠。`video-feed` 的中位数之差没有意义：合并 13 轮后，串行和并行的首帧布局都分成两簇（约 161–175 ms 和约 205–235 ms），串行 5 快 8 慢，并行 8 快 5 慢，平均是 181.8 ms 和 172.2 ms。这一页的首帧时间在这种设备状态下与是否并行无关地来回跳，不能据此说劣化，也不能说没有劣化。
- 这一批里有一轮作废后重跑：步骤 4 的第一次 `stress-mall`、`video-feed` 批次进行时，设备上别的应用启动了，所有数字整体变慢（`stress-mall` 的布局总和是步骤 3 时的约三倍），`video-feed` 那一批的中位数之差是 +23.8%。那一批的数据没有采用。

其他平台
- macOS：`base_core`、`concurrent_task_handle` 以及所有单测都编译通过。
- iOS（arm64 真机目标）：`base/src:base_core` 和 `base/src:concurrent_task_handle` 编译通过，包含 std 后端里 iOS 的自动释放池分支。
- Android：没有编译，本机没有装 NDK。Windows、Linux：没有编译。

### 最后从提交后的代码树再做的一次确认

把工作区里临时的 explorer 改动还原之后，用提交后的代码树重新构建了 hap 并安装，默认开关（FFRT 后端、并行测量开启）下冷启动 `article-reader`、`stress-text`、`stress-mall`、`video-feed` 各 2 次：没有新增故障日志，进程里没有 std worker 线程。设备上现在装的就是这个构建。

整个过程中真机上共 206 次冷启动，没有一次新增故障日志。

### 仓库自带的检查

每一步提交后都跑了 `git_lynx.py check` 的 `cpplint`、`coding-style`、`commit-message`、`gn-relative-path-check`、`file-type`，全部通过。步骤 1 和步骤 4 各有一次 `cpplint` 或 `coding-style` 没过，都是补 include、排序这类问题，各自用后面那一个提交修掉了。`api-check` 没有跑。

### 测量方法上的说明

- 时间数字来自把 `enable_trace` 设成 `systrace` 的构建。默认的 dev 构建（`perfetto`）不会把 Lynx 的切片写进 hitrace。systrace 下每个 trace 事件都是一次系统调用，所以绝对值比 RFC 1.4 的高，只能看相对值。
- 指标：取 hitrace 文本里 app 进程的 `B|`/`E|` 切片。首帧 patch 用每轮里最大的那一次 `ElementManager::OnPatchFinishInnerForFiber`，布局用最大的那一次 `LayoutContext.Layout`（它包含测量、对齐和布局，测量占大头）。
- 串行和并行每轮交替，以抵消设备状态的漂移。
- `MOST_ON_TASM` 的数字靠临时的 `?thread_mode=` 参数拿到，见第 1 节。

### 这台主机上构建主机单测需要的两个处理

- 必须加 `use_flutter_cxx=false`：仓库自带的 libc++ 在新的 macOS SDK 上编译不过。
- 仓库自带的 lld 18 读不了新 SDK 的 `.tbd`，链接会失败。我在 `buildtools/llvm/bin/` 下临时放过一个 `clang++.cfg`，让 clang 用系统链接器。这个文件已经删掉，所以在这台机器上再构建主机单测需要重新加回去。鸿蒙的构建用的是 SDK 自带的 clang，不受影响。

## 3. 没有做到的验证

| 验证 | 为什么没做 | 建议怎么补 |
|---|---|---|
| Android 编译 | 本机没有 NDK | 装上 NDK 后编译 `//base/src:base_core`、`//base/src:concurrent_task_handle` 和 `//core/renderer/ui_wrapper/layout:layout` |
| Windows、Linux 编译 | 没有对应环境 | 同上。重点是 Windows：`concurrent_task_handle.cc` 开了异常，clang 在 Windows 上对 `-fexceptions` 的处理没有验证过 |
| 主机上的 FFRT 后端单测 | FFRT 只在鸿蒙编译；鸿蒙的单元测试配置生成不了 | 用上面那个单独编译的办法，或者先修好 `testing/test.gni` |
| 鸿蒙上“任务抛异常仍发信号” | death test 依赖 fork，鸿蒙的测试配置也跑不起来；设备上只通过 explorer 间接验证了正常路径 | 在鸿蒙上跑一次单独编译的 `concurrent_message_loop_waitable_test.cc` |
| `stress-mall` 的渲染一致性 | 页面有动画，截图不确定 | 换一个没有动画的瀑布流页面，或者关掉动画后再比 |
| 性能数字的可复现性 | 只有一台设备、一个 systrace 构建 | 在更多机型上、用默认构建配合 perfetto 再测一轮 |

主机单测里排除的用例（都没有运行，不是失败）：
- `MessageLoop.TimeSensitive*`、`MessageLoopImpl.TimeSensitive*`：在改动之前的基线上就会在这台主机上挂住（基线停在 `MessageLoopImpl.TimeSensitiveTest_WakeUpTimersAreSingletons`），是时间相关的测试，与并发池无关。
- `MessageLoop.CanCreateConcurrentMessageLoop`：见下一节的既有竞争。

## 4. 自行决定的点

| 决定 | 取值 | 理由 |
|---|---|---|
| 后端选择宏的 GN 参数 | `enable_ffrt_concurrent_loop_backend`，默认 `true` | 与 `config.gni` 里 `enable_*` 的命名一致；声明在 `base/src/base.gni`，因为 FFRT 的接线都在 `base` 里 |
| 后端选择宏的 C++ 宏 | `FML_ENABLE_FFRT_CONCURRENT_LOOP_BACKEND` | 只在 `is_harmony` 且 GN 参数为真时定义；宏关闭时 FFRT 源文件、`ffrt.z`、include 路径都不进构建 |
| 后端运行时开关键 | `LynxEnv::Key::ENABLE_FFRT_CONCURRENT_LOOP_BACKEND` = `"enable_ffrt_concurrent_loop_backend"`，默认开 | 与 GN 参数同名；同时加进了 `LynxTrailHub.ets` 的 `LynxTrailKey` |
| 后端开关的读取方式 | `TaskRunnerManufactor::GetConcurrentLoop` 开头调用一次 `fml::ConcurrentMessageLoop::SetFFRTBackendEnabled(bool)`，进程内只读一次 | `base/fml` 不能引用 `LynxEnv`；进程级并发池只创建一次，所以在那之前读一次就够了。没有设置时默认是 FFRT（在编进了 FFRT 后端的平台上），主机单测和 headless 构建走 std |
| FFRT 后端的生效范围 | 公有构造函数创建的并发池会用选中的后端；`ConcurrentMessageLoop::Create()` 创建的一律用 std | RFC 1.3 说 Clay 有自己的实例，按简报的建议不让它受影响。`Create()` 本来就由 Clay 使用 |
| `@ppd/ffrt` 版本 | 1.1.11 | 本机装得上、编译通过 |
| 测试注入后端的方式 | `ConcurrentMessageLoop::SetBackendFactoryForTesting(factory)` | 验证“四个方法都转发”需要从生产路径的工厂进入，这样测试覆盖的是真实的构造流程 |
| 可等待任务所在的文件 | `base/src/fml/concurrent_task_handle.cc`，单独一个 `source_set`，用 `-fexceptions` 编译 | 见第 5 节第 2 条 |
| `lynx_base_source_set` 的新开关 | `enable_exceptions = true` | 用来去掉 `base_private_config` 和（Android、鸿蒙上的）`//build/config/gcc:no_exceptions` 里的 `-fno-exceptions`。`base_private_config` 的编译选项挪到了两个共享列表里，其余目标的选项没有变 |
| 空任务 | `PostTaskAndWaitable(nullptr)` 返回空句柄，不投递，`Wait()` 立即返回 | 与 `PostTask(nullptr)` 丢弃任务保持一致 |
| `Wait()` 是 `const` | 是 | 拿到 `const` 句柄的调用方也能等 |
| 并行测量的 GN 参数和宏 | `enable_starlight_parallel_measure`（`config.gni`，默认 `true`）；`LYNX_STARLIGHT_PARALLEL_MEASURE`（在 `starlight_private_config` 里，仅鸿蒙） | 宏只加在 Starlight 目标上，其他目标不受影响 |
| 并行测量运行时开关键 | `"enable_starlight_parallel_measure"`，默认开 | 同样加进了 `LynxTrailKey` |
| 可用性判断的签名 | `IsParallelMeasureAvailable(count)` | 先比较子项数是否达到 8，达到了才去读 `LynxEnv`。一次读取要经过 3 个 trace 事件和 2 把锁，而线性、flex、compose、grid 的每一轮布局都会走到这个判断；不足 8 个子项的容器不付这个代价 |
| 分片策略 | 调用线程先测前 8 项；其余按 `remaining / 8` 分片，下限 8、上限 256 | 沿用 `perf/ffrt-parallelization` 的做法，去掉了环境变量，用常量 |

## 5. 与 RFC 不一致的地方

1. **Starlight 不能直接调用 `TaskRunnerManufactor::GetConcurrentLoop`，也不能读 `LynxEnv`。**
   RFC 2.4 写的是调用点“判断并行是否可用……调用并行接口”，简报写的是直接在并发池上调用可等待任务的方法。代码事实是 Starlight 不 include 任何 Starlight 之外的文件，GN 上只依赖 rapidjson；`LynxEnv` 所在的 `renderer_utils` 和 `TaskRunnerManufactor` 所在的 `core/base` 都在比它高的层，让 Starlight 依赖它们会成环。
   实际做法：Starlight 提供一个只有两个函数指针的 `ParallelMeasureRunner`（是否开启、按分片并行执行），由 `LayoutContext` 构造时注册。分片策略留在 Starlight，投递和等待在 renderer 一侧。公共代码里同样没有 FFRT，也没有平台判断。

2. **发信号必须用 `catch`，仅靠 RAII 不够，所以有一个文件要开异常编译。**
   RFC 2.3 只说“置位放在保证会执行的位置”。实测：任务抛出异常而调用栈上没有任何 handler 时，运行库直接调用 `std::terminate`，不做回溯，局部对象的析构函数不会执行。death test 在只用作用域守卫时失败，改成 `catch (...)` 里先发信号再重新抛出后通过。`base` 一律用 `-fno-exceptions` 编译，写不了 `try`，所以这个实现放在单独的 `concurrent_task_handle.cc` 里。这是对 RFC“只实现一次”的一个附加条件。

3. **compose 的并行条件是主轴约束为无限值，不是 RFC 表里写的有限值。**
   代码事实：`ComposeRowColumnLayoutAlgorithm::MeasureChildren` 里，主轴有限时每个子项的约束取决于前面子项已经占掉的 `remaining`，子项之间有依赖；只有主轴无限（原生滚动）时约束才互相独立。`perf/ffrt-parallelization` 也是这样实现的。按代码事实实现。

4. **RFC 2.2 里 std 线程池终止时“已提交但未开始的任务丢弃”与代码不符。**
   std 线程池的 `WorkerMain` 在 `Terminate()` 之后会继续把队列里的任务取完才退出，也就是照常执行；FFRT 队列销毁时才是丢弃未开始的任务。两者在这一点上并不相同。这次没有改 std 线程池（简报要求原样搬），而是用契约测试 `QueuedTasksWhenDestroyed` 把两个后端各自的行为固定了下来。

5. **“每次布局读取运行时开关”落实为：子项数达到阈值的布局才读，每轮布局读一次。**
   见第 4 节。`LynxEnv` 是进程级单例，RFC 2.6 说的“可以按 LynxView 分别设置”在现有机制下做不到，这一点没有处理。

## 6. 风险和后续事项

1. **`article-reader` 在默认线程模式下没有收益。**
   RFC 1.4 的 24.8 → 10.5 ms 来自 `MOST_ON_TASM` 加全局默认优先级的 FFRT，以及后来删掉的插桩，这次没有复现。trace 里能看到并行确实发生了（3 个 FFRT worker 加调用线程），但并行时每次测量要 0.5–1.0 ms，串行只要 0.3 ms 左右，并行省下的时间被抵消了。我的推测是线程模式给每个任务新起线程，每个任务都付一次冷启动的代价；这一点没有验证。可能的后续方向：预热 FFRT worker、调整预热项数或分片大小、评估不开线程模式。这些都超出 RFC 的范围，没有做。

2. **std 线程池有一个既有的关闭竞争，这次没有修。**
   `Terminate()` 设置 `shutdown_` 时没有拿 `notify_mutex_`，一个正要睡下的 worker 可能错过唤醒，之后再也不会退出，析构时 `join()` 永远不返回。在这台主机上大约每 150 次销毁出现 3 次，改动之前的基线二进制也是 3/150。步骤 1 的两个测试和步骤 2 的测试都碰到过，测试里用“重复调用几次 `Terminate()`”绕开了，生产代码没动。PR #7871 的 std 后端有同样的问题。修法很小：设置 `shutdown_` 时持有 `notify_mutex_`。建议单独提一个修复，步骤 4 按简报的要求把它原样搬了过去。

3. **std 线程池不保证每个排队任务都有一个 worker 去领。**
   一个 worker 在忙时入队的任务，不一定唤醒空闲的 worker。后果是：一个任务如果阻塞等待另一个还在排队的任务，在 std 上可能卡住；并行测量在 std 后端上可能用不满 worker 数，但不会死锁（任务跑完后 worker 会接着取）。契约测试 `WorkersPickingUpQueuedTasks` 对 FFRT 断言通过，对 std 跳过。这也是既有行为。

4. **`ffrt_queue_attr_set_thread_mode` 需要 API 20。**
   设备是 API 26，符号存在。最低版本低于 API 20 的构建必须把 `enable_ffrt_concurrent_loop_backend` 关掉，否则加载 `liblynxbase.so` 时会缺符号。

5. **并行测量只在鸿蒙验证过。**
   其他平台不要定义 `LYNX_STARLIGHT_PARALLEL_MEASURE`，除非先确认文本排版和平台测量回调在 worker 线程上是线程安全的。

6. **`ui_list.cc`、`ui_scroll.cc` 对并行接口的调用没有做。**
   按简报，不在 RFC 范围内。

7. **主机单测的既有失败。**
   `dom_unittests_exec` 在这台主机上有 13 项与本次改动无关的失败；`base_unittests_exec` 里有几项时间相关的测试会挂住。这些会让本机的全量单测跑不绿，需要单独看。

8. **`concurrent_task_handle.cc` 是 `base` 里唯一开异常编译的文件。**
   clang 在 Windows 上对它的行为没有验证（没有环境）。如果 Windows 上出问题，可以让这个文件在 Windows 上退化成只用作用域守卫，代价是 Windows 上任务抛异常时不发信号。

9. **FFRT 后端与 ArkUI 共用 worker 池。**
   RFC 3.1 已经列为弊端，这次没有评估帧率和卡顿。

10. **`video-feed` 和 `stress-mall` 的“没有劣化”证据不够硬。**
    `video-feed` 的首帧时间在同一变体内就有 ±25% 的跳动，`stress-mall` 的耗时在两次会话之间差了三倍。同一批次内串行和并行的差值都在噪声内，但没有足够的轮数把小的劣化排除掉。要下结论需要更多轮数、更可控的设备状态。

11. **设备上别的应用会干扰测量。**
    这次有一批数据因此作废。无人值守测量时最好确认设备上没有其他前台应用。

12. **`enable_unittests` 在鸿蒙上本身生成不了。**
    `testing/test.gni` 里有一个重复的 `//build/config/gcc:no_exceptions`，所以鸿蒙上现在没法跑单元测试。修好之后，这次加的 FFRT 后端契约测试会自动进入 `base_unittests_exec`。
