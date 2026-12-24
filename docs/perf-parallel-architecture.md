# 引擎准备阶段与渲染并行架构（本轮性能工作的分层、开关与实测）

本轮（2026-12-12，`perf-engine` / `perf-engine2` / `perf-engine3` / `perf-engine4` / `perf-engine5` /
`perf-waveidentity` / `perf-waveidentity2` / `perf-defects` / `perf-export-queue` / `perf-finalize`）
对**工程准备（preparation）链路**做了一轮架构级优化：把"每次编辑后重建整轨"的成本从
**标识符材料**和**串行投影**上打掉，而不是靠放宽任何判据。

本文只记录**已落地的东西、实测数字、以及被实测否定而没做的方案**。证据边界写在第 9 节。
逐轮原始报告：

- [perf-engine3](<G:/test/perf-engine3/report.md>)（键材料摘要化、source-session 索引）
- [perf-engine4](<G:/test/perf-engine4/report.md>)（session 摘要、虚拟曲线后缀索引、虚拟组摘要、lead 探针）
- [perf-engine5](<G:/test/perf-engine5/report.md>)（指纹去整工程拷贝、虚拟渲染投影按组并行）
- [perf-waveidentity](<G:/test/perf-waveidentity/report.md>)（AudioEngine 键材料的绝对时间→相对组锚点）
- [perf-waveidentity2](<G:/test/perf-waveidentity2/report.md>)（虚拟组 peer 上下文与连接曲线后缀同上）
- [perf-defects](<G:/test/perf-defects/report.md>)（导出崩溃与渲染后波形夹具归因）
- [perf-finalize](<G:/test/perf-finalize/report.md>)（per-track 指纹的最后一处绝对时间 + 本文档）

所有数字都在同一台机器、同一夹具 `G:/test/perf-engine/frozen.hjpx`（≈107 MB、4 轨、
其中 1 轨参与准备、准备约 1190 个 clip / 1284 个音符 / 713 个 part）上测得。
**该夹具只代表"单条大轨"这一种形状，没有 12 轨真实工程的前后数字。**

---

## 1. 目标

用户侧的痛点只有一句：**编辑之后，工程要"发一下呆"才能导出，且这段时间点导出会被拒绝。**

代码侧的定位结论是三条（都不是"CPU 不够"）：

1. **身份键本身太贵**：每个 clip 的 render cache key 是把整条 native pitch context 原样搬进去的
   **12 MB 文本**，一个 1190 clip 的轨一次准备会产出 **8.96 GB** key，再被四次拷贝/哈希/逐字节比较。
2. **身份里带绝对时间**：键材料把 `clip.startSeconds`、`note.startSeconds+part.startSeconds`、
   session owner 起点、虚拟组 peer 目标时间、连接曲线控制点时间都按**绝对项目时间**写入，
   于是"把一段整体水平平移"这种**不改变任何被渲染样本**的编辑也会换掉身份，导致重渲染 + 波形消失。
3. **串行投影**：虚拟渲染投影（77 个组 × 每组的 shared-pitch 采样）和指纹序列化都是单线程。

因此本轮的优化方向固定在：**把身份材料换成定长摘要、把绝对时间换成相对组锚点、把互不相同的组按组并行**，
并且**每一处都必须是"同一输入 → 同一字节/同一摘要"的等价变换**，不允许用点数、长度、布局摘要代替内容。

---

## 2. 改动分层

按"谁决定身份 / 谁决定耗时 / 谁不能碰"分层，每层只允许改自己的那一类东西：

| 层 | 内容 | 所在文件 | 本轮关键不变式 |
| --- | --- | --- | --- |
| **L0 身份归一化** | 键材料里的绝对时间 → 相对**组/轨锚点**（量化到 1 µs，锚点不写入键） | `AudioEngine.cpp`、`NativeVirtualWaveformContext.h`、`NativeVirtualPitchPlan.h`、`ProjectModel.cpp/.h` | 纯平移不改身份；相对布局/内容任何变化仍改身份 |
| **L1 身份摘要化** | pitch context、source-session owner、虚拟组 blob、虚拟曲线后缀 → SHA-256/64-bit FNV 摘要 | `AudioEngine.cpp`、`NativeVirtualPitchPlan.h` | 同一个 blob → 同一个摘要；碰撞强度不变 |
| **L2 索引化** | `source-session owner` 分组、`noteId → 曲线`、每轨 suffix 索引、`HACHI_RT_SCRATCH_INDEXED` 的 overlap slot | `AudioEngine.cpp`、`NativeVirtualPitchPlan.h` | 只改"怎么找到同一个集合"，不改集合本身与顺序 |
| **L3 并行化** | 虚拟渲染投影按组并行；per-track 准备 workers | `NativeVirtualRenderPlan.h`、`AudioEngine.cpp` | 只读 `input`、按输入顺序准入，错误文本/通知顺序/`proposed` 顺序不变 |
| **L4 实时线程** | 混音块级增益预求值、overlap scratch 索引、发布期预分配 | `AudioEngine.cpp` | 每样本工作量只减不增；`max_audio_callback_ms` 不得变差 |
| **L5 任务/配额** | 素材准备、UTAU、渲染 lane 的并发配额 | `MaterialPreparationTasks.h`、`UtauRenderer.cpp`、`backend/PlaybackRenderQueue.h` | 配额是数字，不是"全有或全无"；默认值与旧硬上限等价 |
| **L6 去掉整工程复制** | 指纹直接读调用方的不可变快照 | `ProjectModel.cpp/.h` | 字节完全相同，只是少一次全量拷贝 |
| **L7 导出排队** | 导出不再被"准备进行中"直接拒绝，而是排在它后面 | `AudioEngine.cpp`、`MainComponent.*` | 旧拒绝行为可由开关恢复；`exportWav` 的"不等待、不混代"契约改为有界排队 |

**一个业务动作一个权威实现**这条仓库约定在本轮被严格执行：所有摘要/索引/并行都做在
**已有的**唯一实现内部（同一个 `writeMld5SourceSessionContext`、同一个 `toValueTree`、
同一个 `nativeVirtualPitchCacheSuffix`、同一个 `prepareNativeVirtualRender`），
没有为同一能力复制第二套序列化或第二个 worker 池。

---

## 3. 全部新环境变量开关表

> **默认值逐个从源码确认**（不是从任务描述照抄）。除特别注明外，
> "回退语义 `=0`"指该开关为 `"0"` 时**逐字节恢复改动前的行为**。

### 3.1 功能开关（默认走新路径）

| 环境变量 | 默认 | 作用 | 回退（`=0`）语义 | 出处 |
| --- | --- | --- | --- | --- |
| `HACHI_PREP_KEY_DIGEST` | 开 | render cache key 的 material 折成 `rk1:<SHA-256>`；pitch context 每 group 只摘要一次；波形身份同样摘要化 | 原始 12 MB key、原始内嵌 pitch context | `AudioEngine.cpp` `prepDigestPitchContext()` / `compactRenderKey()` |
| `HACHI_PREP_SESSION_INDEX` | 开 | source-session owner 列表按源文件分组一次，逐 clip 不再扫全轨 | 每 clip 双循环扫全轨 | `prepIndexSessionOwners()` |
| `HACHI_PREP_SESSION_DIGEST` | 开 | session 语境 = 「每组一份**绝对起点**摘要 + `clip.startSeconds`」 | 逐 clip 转储整组 owner 的渲染字段 | `prepDigestSessionOwners()` |
| `HACHI_PREP_VIRTUAL_SUFFIX_INDEX` | 开 | 每条虚拟曲线的 `FNV(curve bytes)` 与 `noteId → curve` 每轨算一次，逐 clip 只组合选中的 8 字节摘要 | 逐 clip 全量重新序列化 + FNV | `prepIndexVirtualPitchSuffix()` |
| `HACHI_PREP_WAVE_GROUP_DIGEST` | 开 | 波形哈希里的虚拟组 blob 写 `"virtual-group-sha256-v1"+hex` | 写完整 blob | `prepDigestWaveformGroups()` |
| `HACHI_PREP_LEAD_PROBE` | 开 | leading-silence 探针复用本准备期的 `readers[]`、`static` 化两个环境变量、关闭 `preshift` stderr 打印 | 每 clip 新建 `AudioFormatManager` + 重开文件 + 无条件 `fprintf`+`fflush` | `AudioEngine.cpp:4694` |
| `HACHI_PREP_PARALLEL_TRACKS` | 未设 = `jlimit(1,8,cpus-1)` | 可同时准备的轨数；`0`/`1` 强制串行；`>1` 用该值（clamp 1..8） | `1` 即串行（与旧顺序一致） | `perfTrackPreparationWorkers()` |
| `HACHI_WAVE_IDENTITY_TRANSLATION` | 开 | pitch-context / MLD5 session / 波形键里的 clip 起点 / UTAU 邻居块 → 相对锚点 | 写绝对时间（`…-absolute-v1` 头串） | `translationInvariantWaveIdentity()` |
| `HACHI_VIRTUAL_PEER_IDENTITY_TRANSLATION` | 开 | 虚拟组 peer 上下文（owner 音频起点、clock 节点、peer 音符起点）→ 相对组锚点；头串 `virtual-peer-context-v2-group-relative` | 头串 `virtual-peer-context-v1` + 绝对时间 | `NativeVirtualWaveformContext.h` |
| `HACHI_VIRTUAL_PITCH_SUFFIX_TRANSLATION` | 开 | 虚拟连接曲线控制点 `timeSeconds` → 相对该曲线左端点 | 控制点时间原样 | `NativeVirtualPitchPlan.h` |
| **`HACHI_FP_TRACK_ANCHOR`** | **开** | **per-track 状态键里每个 clip 的 `startSeconds` 改为「相对该轨最早 clip 起点」并量化到 1 µs，锚点本身不写入键** | **写绝对 `clip.startSeconds`** | **`ProjectModel.cpp` `projectCodecTrackAnchorEnabled()`（本轮收尾新增）** |
| `HACHI_FP_VIEW` | 开 | 指纹直接读调用方不可变快照（`codecStateView`），省掉两次整状态拷贝 | `serializer.project=input` + `toValueTree` 内 `snapshot()` 双拷贝 | `projectCodecViewEnabled()` |
| `HACHI_PLAN_PARALLEL` | 开 | 虚拟渲染投影按组并行 | `workers=1` → 原单线程 for 循环 | `nativeVirtualPlanParallelEnabled()` |
| `HACHI_PLAN_PARALLEL_WORKERS` | 未设 = `jlimit(1,8,cpus-1)` | 覆盖投影并行度（计量/调参）；`>0` 时 clamp 1..32 | 设 `1` 等价于关 | `nativeVirtualPlanWorkers()` |
| `HACHI_SHA_OFFLOCK` | 开 | 文件 SHA 缓存锁只覆盖查找/写入，不再罩住整次哈希 | 整段持锁（旧行为） | `AudioEngine.cpp:579` |
| `HACHI_MIX_BLOCK_GAIN` | 开 | 混音块内每样本只求值一次 author fade/源边缘/虚拟绑定/增益曲线并缓存到 clip | overlap pass 与 mix loop 各自重新求值 | `AudioEngine.cpp:6974` / `6060` |
| `HACHI_RT_SCRATCH_INDEXED` | 开 | 发布期把每个 clip 解析成 overlap slot 索引，音频线程只做整数索引 | 音频线程每 clip 做 `std::string` 哈希 + find + 尺寸检查 | `AudioEngine.cpp:6982` / `6040` |
| `HACHI_EXPORT_PREP_QUEUE` | 开 | 导出排在正在进行的 preparation 之后（有界等待） | `"0"`/`"false"`/`"off"` → 旧的立即拒绝（`"Project audio preparation is still running"`） | `AudioEngine::exportQueuesForPreparation()` |
| `HACHI_EXPORT_PREP_QUEUE_TIMEOUT_S` | 未设 = `600` | 排队等待上限（秒）；`<=0` 用 600 | 无（该值只影响排队模式） | `exportPreparationWaitLimitSeconds()` |

### 3.2 并发配额（沿用"数字配额"而非硬上限；默认与旧硬上限等价）

| 环境变量 | 默认 | 作用 | 备注 |
| --- | --- | --- | --- |
| `HACHI_MATERIAL_PREP_CONCURRENCY` | 未设 = `cpus-1`（下限 1） | 素材准备池并发；设 `>0` 时 clamp 1..64 | 旧实现是硬 6；`1` 即完全串行 |
| `HACHI_UTAU_RESAMPLER_CONCURRENCY` | 未设 = `1` | 外部 resampler 并发；再被音符数截断 | 默认 1 与旧硬 1 相同（外部 resampler 未声明线程安全） |
| `HACHI_UTAU_NATIVE_WORKERS` | 未设 = `cpus` | native UTAU 路由并发；再被音符数与 `cpus` 截断 | 旧实现是硬 4 |
| `HACHI_RENDER_NEURAL_CONCURRENCY` | 未设 = `1` | neural（NSF/DiffSinger）lane 配额，clamp 1..16 | DirectML 不支持同设备并发 session，故默认 1 |
| `HACHI_RENDER_LLSM_CONCURRENCY` | 未设 = `1` | LLSM lane 配额，clamp 1..16 | 同上 |
| `HACHI_RENDER_DIFFSINGER_CONCURRENCY` | 未设 = `1` | DiffSinger lane 配额，clamp 1..16 | |
| `HACHI_RENDER_CLASSIC_UTAU_CONCURRENCY` | 未设 = `1` | classic UTAU lane 配额，clamp 1..16 | |

> CPU lane（MLD5 等）的配额是 `0 = 不限`，它本来就随 `PlaybackRenderQueue` 的 worker 数扩展
> （实测 1189 个 clip 分布在 **31** 个渲染线程上）。

### 3.3 计量开关（默认关；关掉时只剩一次 `static bool` 分支）

| 环境变量 | 默认 | 输出 | 是否改变被测行为 |
| --- | --- | --- | --- |
| `HACHI_PREP_TRACE` | 关 | 逐 clip 的 16 段归因 + `render key profile` / `waveform hash profile` + `key_bytes_total` | 复用分支会多做一次一次性探针拷贝（只影响 trace 模式耗时） |
| `HACHI_PEAKS_PROFILE` | 关 | 导出结束时一行 `peaks_calls/peaks_ms/rendered_clips/render_threads` | 否 |
| `HACHI_FP_TRACE` | 关 | 每次 `canonicalStateFingerprint` 一行：`assign/tree/write/sha` 毫秒、`bytes`、`view`、`clip_anchor`、digest | 否（只加计时器） |
| `HACHI_PLAN_TRACE` | 关 | 投影七段 + 最慢 4 组 | 否 |
| `HACHI_SEAM_TRACE` | 关（仓库已有） | 打开 `NativeVirtualPitchProfile`；**同时把投影强制成单线程**（该 profile 是进程级可变量） | **是**——计量时并行度会变 |
| `HACHI_NATIVE_REQUEST_TRACE` | 关 | 阶段时间线（`author waveform hashes ready`、`virtual render projection ready`、`per-track preparation keys ready` 等） | 否 |
| `HACHI_SMOKE_TRACE` | 关（`perf-defects` 新增） | 按文件路径写逐句 smoke 日志 | 否 |

---

## 4. 实测前后数字

### 4.1 端到端（同一夹具、同一机器；每行都用该轮自己的 on/off 对照）

| 阶段 | 首个准备 `real_first_prepare_ms` | 重复准备 `real_repeat_prepare_ms` | 整曲导出墙钟 | 引用的对照 |
| --- | --- | --- | --- | --- |
| 本轮工作开始时（`perf-engine3` 的"起步"= 前两轮后） | **144,547** | **40,360** | **151.4 s** | 两个新开关 `=0` |
| 第三轮交付（key 摘要 + pitch context 摘要 + session 索引） | **7,370** | **2,457** | **15.4 s** | 同上二进制 on/off |
| 第四轮（session 摘要 / 虚拟曲线后缀索引 / 虚拟组摘要 / lead 探针） | 6,811.8 → **4,453.4** | 2,448.0 → 2,437.6 | 14.9 → **12.5 s** | 4 个开关 off/on，3 次中位数 |
| 第五轮（投影按组并行 + 指纹去拷贝） | 4,482.3 → **3,900.7** | 2,424.4 → **2,083.7** | 13.1 → **12.1 s** | 2 个开关 off/on，各 3 次 |
| 本轮收尾（全部默认，含 `HACHI_FP_TRACK_ANCHOR`） | 4,063 | 2,221 | 14.05 s | 本机同时有并发代理在跑，**只作一致性记录，不作性能结论** |

**累计（首轮到收尾）：首次准备 144.5 s → 3.90 s ≈ 37×；重复准备 40.4 s → 2.08 s ≈ 19×；
整曲导出 151.4 s → 12.1 s ≈ 12.5×。**

重复准备的 2.44 s → 2.08 s 只在第五轮动过，其余两轮的改动全在"逐 clip 循环体"里，
而重复准备走的是**整轨复用**分支，不进那个循环——这是**预期**，不是"没生效"。

### 4.2 逐段（1190 clip 轨，`HACHI_PREP_TRACE=1`）

| 分段 | 第三轮前 | 第三轮后 | 第四轮后 |
| --- | --- | --- | --- |
| `cache-lookup`（key 入集合 + `renderCache` 查找） | **59,322.2** | **3.5** | 3.5 |
| `render-key` | 11,744.2 | 1,824.3 | **200.5** |
| `waveform-hash` | 12,856.5 | 1,103.0 | **460.5** |
| `leading-silence-probe` | 153.8 | 161.7 | **18.9** |
| `make-request` | 1,728.5 | 377.1 | 378.4 |
| `submit-render` | 2,635.9 | 111.4 | 101.4 |
| **`LOOP`（整轨循环体）** | **96,333.7** | **3,705.7** | **1,296.6** |
| `key_bytes_total`（旧路径 vs 新路径） | 8,964,667,225 B | 214,232 B | 214,232 B |

单 clip 的最大 key 从 **13,649,601 B（13.0 MiB）** 降到 **182 B**。

### 4.3 两处"不是瓶颈"的被证实否定（都靠直接测量）

- `LoadedClip` 深拷贝：1189 个全量拷贝合计 **0.412 ms**（`ClipData` 部分 0.284 ms），
  上一轮报告的"24.77 s 深拷贝"其实是 `for (auto& [key,state] : cached.renders) activeRenderKeys.insert(key)`
  的 **18,892 ms**（12 MB key 再插一次）。
- 波形峰值测量：全曲 1189 次调用合计 **17.9 ms CPU**（平均 15 µs/clip），且已分布在 31 个 worker 上。
- per-track 文件 stamp：`existsAsFile()+mtime+size × 1191` 只占 **3 ms**；那 1.12 s 是 `canonicalStateFingerprint`。

### 4.4 指纹（per-track 状态键）

| 项 | 数值 |
| --- | --- |
| 单次 `canonicalStateFingerprint`（真实工程那一条轨，69,195,415 B 状态） | 1,018–1,066 ms |
| 其中 `serializer.project = input` | 4.4–5.6 ms |
| 其中 `toValueTree` 内的 `snapshot()` | 5.3–6.2 ms |
| 扣掉两次整状态拷贝（`HACHI_FP_VIEW`） | **−11.5 ms（−1.1%）**，端到端 −42/−9 ms |
| 剩下 1.0 s 的构成 | `tree` 37 % + `write` 38 % + `sha` 23 %（69 MB × 三次遍历） |
| 本轮收尾：锚点化对指纹耗时的额外开销 | 1192 clip 合成轨 **123.5 / 124.0 / 125.7 ms**（新路径）vs **125.0 / 123.2 / 125.1 ms**（`HACHI_FP_TRACK_ANCHOR=0`）→ **在噪声内，无额外成本**（锚点只多一次 O(clips) 扫描） |

### 4.5 虚拟渲染投影（`prepareNativeVirtualRender`）

| 段 | 改前（单线程） | 改后（8 workers） |
| --- | --- | --- |
| `pitch`（墙钟） | 688 / 934 ms | **~170 / ~440 ms** |
| `copy`（`auto render=input` 整工程拷贝） | 2.2 / 2.3 ms | 2.3 ms |
| `project`（1183 成员回写） | 17.8 / 17.9 ms | 17.5 ms |
| **`total`** | **770.5 / 1,033.2 ms** | **209.3 / 525.0 ms** |

### 4.6 平移不变性（本轮收尾的直接 A/B）

独立验证程序（`%TEMP%\finalize\fph.exe`，**链接真实的 `ProjectModel.cpp.obj`**，
不是重写一份序列化）对同一份 `ProjectData` 做 A/B，14 项断言：

| 断言 | 改前 | 改后（默认） | 改后（`HACHI_FP_TRACK_ANCHOR=0`） |
| --- | --- | --- | --- |
| 整轨 `clip.startSeconds += 7.5 / +1000.5 / +0.000123 / −0.0` 后指纹不变 | **FAIL** | **PASS** | FAIL（= 旧行为） |
| 同一相对布局从另一绝对原点 (+7.5 s) 出发指纹相同 | **FAIL** | **PASS** | FAIL |
| 两条轨各平移 +3.25 / −3.25 后整工程指纹不变 | **FAIL** | **PASS** | FAIL |
| 同点数只改 Y（`pitchControlPoints[1].targetMidi += .75`）必变 | PASS | **PASS** | PASS |
| 同点数 contour Y、note 起点/时长、clip 时长、源文件、源偏移、增益包络、clips 相对布局、多轨 | 全 PASS | **全 PASS** | 全 PASS |
| 两段 part 的 `startSeconds` 0.5 vs 0.75 仍必须可区分 | PASS | **PASS** | PASS |
| **`=0` 时全部 digest 与改动前逐位相同** | — | — | **PASS（0 处差异）** |

即：新路径只抹掉"整轨刚性平移"这一个自由度，其余任何会改变渲染的编辑都不受影响；
`=0` 是**逐字节**回旧，不是"大致相同"。

---

## 5. 判据没有被削弱的证据（分层）

| 判据 | 证据 |
| --- | --- |
| 同一状态 → 同一指纹 | 真实工程新/旧路径 digest 逐位相同（`62d2f7fb…d467918b`）；`--smoke-native-async-preparation` 的 `unchanged_native_tracks_reuse_prepared_artifacts` / `identical_late_analysis_reuses_again` / `undo_restores_exact_loaded_waveform_identity` 全 1 |
| 同点数只改 Y → 指纹必变 | `same_count_pitch_y_edit_rebuilds_only_affected_track=1`；本轮收尾的独立 A/B 直接打印 digest |
| 大小/指针相同但内容变化不得被吞 | `same_count_source_reference_content_is_not_a_pointer_or_size_key=1` |
| 纯平移 → 不重渲染、波形不消失 | `--smoke-native-rendered-waveform` 的 `moving_clip_rebinds_ready_waveform=1`（旧路径同一检查为 0/`waves=0 progress=1`） |
| 组内单个 peer 移动仍改变身份 | `peer_target_move_invalidates_this_owners_waveform=1` |
| 改源区间/源时间戳/连接曲线/增益/时长 | `--smoke-render-key` 22/22、`--smoke-native-virtual-waveform-hash` 5/5、note-move 的 `timing_edit_invalidates_waveform_cache` / `middle_stretch_updates_pitch_envelope_and_cache` |
| 输出 PCM 未变 | 整曲 `--render-project-mld5` 在**默认路径、以及逐项单开关 `=0`** 下都是 34,830,104 B / SHA-256 `518182A266FD4C23BA9FAE4EAFE5C49AE1956CAE7EDA8E3E8D8520EEB7D92A45`。**"每一条组合"这个说法过宽，已被实测收窄**：把全部开关**同时 `=0`** 会一起退回 ~9 GB 键材料的旧重型路径，该组合约 110 s 后以 `0xC0000409`（`__fastfail(7)`）失败、不产 WAV；上一轮验收二进制 `8C18CEE5…`（12:23）上同样复现，**不是新一轮改动引入**，单独立项跟踪，不在此处声明为"逐位相同"。见 `docs/updates.md` 244 与 [perf-verify2 §7.3](<G:/test/perf-verify2/report.md>) |

---

## 6. 被实测否定 / 决定不做的方案（附原因）

| 方案 | 结论 | 原因（实测） |
| --- | --- | --- |
| `LoadedClip` / `ClipData` 改共享所有权 | **不做** | 真实拷贝成本 **0.41 ms**（1189 个），前提被否定；改动会引入约 50 处调用点的共享/写路径审计风险 |
| `preparationMutex` 整段导出改快照后释放 | **不做** | 前置条件被否定；且需要把 `loadedClips` 的发布所有权改成不可变共享快照，触碰音频回调与导出同读的数据。拒绝窗口已由 `HACHI_EXPORT_PREP_QUEUE` 转为有界排队 |
| per-clip 并行构建状态子树 | **试过，已完整回退** | 3 次中位数：串行重复准备 2,167.7 ms vs 并行 2,199.9 ms。codec 受 JUCE 全局 `StringPool` 锁限制（每个 `setProperty(const char*)` 都 intern 一个 `Identifier`） |
| 波形峰值 intra-clip 并行 | **不做** | 全曲峰值合计 17.9 ms CPU、~15 µs/次，且已在 31 路并行下游；加线程是净负 |
| 为 per-owner 渲染再造一个 worker 池 | **不做** | 已经是并行的（`PlaybackRenderQueue` 31 worker、`RenderLane::parallel` 配额 0、completion 直接跑在 worker 上）。再造一套 = 同一能力的第二实现 |
| 把 `auto render=input`（整工程拷贝）去掉 | **未做** | 实测只值 **2.2–4.5 ms**；改成"共享基线 + 局部 overlay"是接口级重构（约 50 处调用点），收益不成比例 |
| 把 `setProperty("literal", …)` 换成缓存 `juce::Identifier` | **未做（剩余最大杠杆）** | 能削掉 `tree` 段 ~380 ms 的大头，但 `toValueTree` 里约 400 个调用点需机械改写并逐个核对属性名；写错名字会静默少覆盖字段 → 复用旧渲染 |
| 69 MB 分块并行 SHA-256 | **未做** | 240 ms → ~40 ms 可期，但**digest 的值会变**，属于"身份定义变更"，需要明确授权 |
| 边写边喂 SHA（省 `MemoryOutputStream`） | **未做** | digest 不变，但估计只值 30–50 ms（`write` 段是逐属性调用开销，不是 memcpy） |
| 缓存 `preparationKey` 的文件 stamp | **实测后回退** | stamp 只占 3 ms，1.12 s 是 `canonicalStateFingerprint`；试验代码已完整删除，未留无用开关 |
| 把导出改成"等待准备锁" | **原判断为不可做** | 旧 `exportWav` 有明文契约"GUI 导出不得为准备锁等待数秒、不得混两代"；本轮改为**有界排队 + 超时**（`HACHI_EXPORT_PREP_QUEUE[_TIMEOUT_S]`）后该契约被显式重写，旧拒绝行为仍可用 `=0` 复现 |
| 逐 clip `render-key`/`waveform-hash` 的最后 460 ms | **未做** | 其中约 214 ms 是一次性建表/分组；剩下的虚拟组 `owns` 判定需要一个 `noteId → 组` 的每准备期索引（与已做的同型），收益 ~170 ms，价值低于改动面 |

---

## 7. 剩余已知限制（不要把本轮结论外推）

1. **`canonicalStateFingerprint` 本身仍是约 1.0 s**（69 MB 规范状态的构建 + 写流 + SHA）。
   本轮只去掉了它旁边的两次整状态拷贝（11.5 ms）和剪掉了"绝对位置"这一个自由度，
   **没有**把编码材料变小——这是刻意的：材料就是渲染相关状态，不能用点数/摘要替代。
2. **per-track 键的作用域里还有项目级绝对时间**：`scope.nativeConnections`（`boundarySeconds`、
   pitch 曲线的绝对 `timeSeconds`）与 `nativeVirtualGroups` 的 hop 曲线没有做锚点归一化。
   代码事实：`boundarySeconds` 只有三处写入（新建 pitch-portamento、重建连接、反序列化），
   **不在**移动路径上；因此实测的刚性平移不变性不受影响。**但没有逐路径核实所有移动/拉伸入口**，
   若将来某条路径开始重写这些字段，该轨指纹仍会随平移改变。**【待验证】**
3. **锚点语义是"每轨最早 clip 起点"**：因此"把**整条轨**刚性平移"不换身份，
   而"轨内只挪一个 clip"仍然会换身份（相对布局变了）。后者对"该 clip 自身的渲染样本"其实是无辜的，
   但整轨键是整轨粒度的复用单位，本轮没有把复用粒度细到 clip。
4. **`HACHI_SEAM_TRACE=1` 会把投影强制成单线程**，计量数字与生产路径不能混用。
5. **没有真实 GUI 点击验收**：拒绝窗口、导出排队、播放中编辑的听感都只有 CLI 证据。
   拒绝窗口长度 = 异步准备时长（重复 ≈2.1–2.4 s、首次 ≈3.9–4.5 s），
   "仍能在真实 GUI 观察到"是**【强推断】**。
6. **没有 12 轨真实工程的前后数字**：所有数字来自 `frozen.hjpx`（4 轨 / 1 轨参与 / ≈1190 clip）。
   收益性质是 per-clip 与 per-group 的，但没有在多轨工程上复测。
7. **21 项 `--smoke-*` 矩阵在本文写作时没有被任何一轮完整跑过**：各轮只跑相关子集
   （第四轮 6 个、第五轮 13 个、收尾 5 个门槛）。**该状态已由两轮独立验收取代**：
   2026-12-12 的 `perf-verify2` 与 2026-12-13 的 `perf-closeout` 各自完整跑完
   **23 项门禁矩阵（21 项 + `--smoke-score-baseline` + `--smoke-render-key`）**，
   两轮都是 **23/23 exit 0、635 条显式断言全 1、0 条 `=0`**，且逐项检查数与失败集合逐条相同
   （见 §10.6）。矩阵在**这两个二进制上**全绿，不代表任何未来改动仍然全绿。
8. **已知既有失败（两路径/两轮逐条相同，与本轮无关，未修）**：
   `--smoke-native-virtual-peer-waveform` 5 条真实引擎/WAV 解码检查、
   `--smoke-native-virtual-pitch-request` 1 条、
   `--smoke-native-note-move` 4 条来源时钟/最小长度语义、
   `--smoke-wav-export-options` 的 `configured_wcs_engine_available=0`（本机未配置 WCS 引擎，属环境）。
9. **`HACHI_EXPORT_PREP_QUEUE` 的实测数字不在本文**：该开关由 `perf-export-queue` 代理实现，
   写本文时它自己的报告尚未发布，本文只按源码记录了名字/默认值/回退语义。
10. **升级后渲染缓存会冷一次**：按键材料的值变了（`rk1:<sha256>`、虚拟曲线后缀的组成、
    session 语境形状、`startSeconds` 的相对形式）。这是**预期的一次性代价**，不是回归。

---

## 8. 复现命令

```powershell
$env:PATH='G:\hjs-tc\packages\clang64\bin;'+$env:PATH; $env:TEMP='G:\hjs-tc\tmp'
cmake.exe --build G:\hjs-tc\build\hachishifter-026-dev --target HachiShifterNext --parallel 1

$exe  = "G:\hjs-tc\build\hachishifter-026-dev\HachiShifterNext_artefacts\Release\HachiShifter Next.exe"
$proj = "G:\test\perf-engine\frozen.hjpx"
# exe 是 GUI 子系统程序：必须 Start-Process -Wait 才会等它跑完
$p = Start-Process -FilePath $exe -ArgumentList @('--smoke-native-async-preparation',"$env:TEMP\p\new",$proj) `
     -NoNewWindow -Wait -PassThru
Get-Content "$env:TEMP\p\new\native-async-preparation.json"   # real_first/repeat_prepare_ms + 15 项 + reused/built

$p = Start-Process -FilePath $exe -ArgumentList @('--render-project-mld5',$proj,"$env:TEMP\p\new.wav") -NoNewWindow -Wait -PassThru
(Get-FileHash "$env:TEMP\p\new.wav" -Algorithm SHA256).Hash   # 518182A2…B7D92A45 / 34,830,104 B

# 全部新路径关掉（逐字节旧行为），性能数字与 SHA 都应保持可运行：
$env:HACHI_PREP_KEY_DIGEST='0'; $env:HACHI_PREP_SESSION_INDEX='0'; $env:HACHI_PREP_SESSION_DIGEST='0'
$env:HACHI_PREP_VIRTUAL_SUFFIX_INDEX='0'; $env:HACHI_PREP_WAVE_GROUP_DIGEST='0'; $env:HACHI_PREP_LEAD_PROBE='0'
$env:HACHI_WAVE_IDENTITY_TRANSLATION='0'; $env:HACHI_VIRTUAL_PEER_IDENTITY_TRANSLATION='0'
$env:HACHI_VIRTUAL_PITCH_SUFFIX_TRANSLATION='0'; $env:HACHI_FP_VIEW='0'; $env:HACHI_FP_TRACK_ANCHOR='0'
$env:HACHI_PLAN_PARALLEL='0'; $env:HACHI_PREP_PARALLEL_TRACKS='1'

# 归因
$env:HACHI_PREP_TRACE='1';  $env:HACHI_NATIVE_REQUEST_TRACE="$env:TEMP\p\trace.txt"
$env:HACHI_FP_TRACE='1'      # fingerprint … view=1 clip_anchor=1 … sha256=…
$env:HACHI_PLAN_TRACE='1'    # 投影七段；加 HACHI_SEAM_TRACE=1 看 pitch 子阶段（会强制单线程）
$env:HACHI_PEAKS_PROFILE='1' # 导出末行 peaks_calls/peaks_ms/rendered_clips/render_threads
```

---

## 9. 证据边界

- **【已证实】**：第 4 节里每一个数字、第 5 节每一条断言，都由对应代理在**当前二进制**上亲自运行得出；
  整曲 WAV 的 SHA-256 与字节数在**默认路径与逐项单开关 `=0`** 下逐位相同（全部开关同时 `=0` 的那一组是既有
  `0xC0000409` 缺陷，见 §5 与 §10.5，不在"逐位相同"的范围内）。
- **【强推断】**：`HACHI_FP_TRACK_ANCHOR` 的收益形式（纯平移保住整轨复用 = 少一次整轨准备、不重渲染）。
  依据是构造性论证（per-track 键就是 `canonicalStateFingerprint(scope)` + 若干附加字段，
  见 `AudioEngine.cpp` 的 `preparationKey`），加上独立 A/B 里"平移前后 digest 相同"的直接观测；
  **没有**在真实工程上计时"平移一个 clip 后重复准备省了多少秒"（需要新夹具或改测试，均越界）。
- **【待验证】**：第 7 节第 2、5、6 条。
- 本文不声称任何**听感**结论，也不声称达到 UTAU/moresampler 等价。

---

## 10. 2026-12-13 追加：界面与拖动路径

第 1–9 节是 2026-12-12 的**准备/渲染链路**。随后三轮把同一套做法（先测量、只改授权文件、
默认走新路径且 `=0` 逐字节回旧、用内容摘要证明等价）搬到**界面 tick 与拖动/拉伸路径**上，
外加一次全量回归。本节只记录这四个开关、两个**被实测推翻**的旧表述、以及回归门槛；
夹具仍是 `G:/test/perf-engine/frozen.hjpx`，机器同一台。**本节没有真实窗口的听感/体感验收。**

### 10.1 `HACHI_NATIVE_WAVE_REFRESH` / `HACHI_NATIVE_WAVE_REFRESH_BUDGET_MS` —— 重渲染后的 30 Hz tick 冻结

| 项 | 改前（一次性路径） | 改后（切片 + 削峰，默认） |
| --- | --- | --- |
| 30 Hz tick 最大间隔 | **3214.15 ms**（1260 tick） | **61.14 ms**（1306 tick；第二次采样 52.50 ms） |
| `>100 ms` 的 tick 个数 | **3** | **0** |
| 其中 `native=`（`refreshNativeWaveforms`） | 3170.65 ms | **≤ 17.96 ms**（预算 12 ms + 捕获/发布；`max_slice_ms` 11.96–12.60） |
| 每采样计权耗时 | **~380–471 ns** | **~180–237 ns**（−1.9…−2.2×） |
| 单次整快照计算量 / 切片数 | 2520–3334 ms（连续占用消息线程） | **1084–1534 ms**，摊在 **88–127** 个 tick 上（单片 ≤12.6 ms） |
| 墙钟到"全部可见" | 2.5–3.3 s（**界面冻结**） | 3.0–4.3 s（**界面可用**，有"正在预渲染…"标签） |

- 那 61.14 ms 里 40–50 ms 是**发布完成那一刻本来就有的**其它 tick 工作（改前冻结 tick 的 `ms - native`
  是 43.5 / 39.1 / 46.7 ms）→ 波形重建对消息线程的贡献从 3.2 s 降到 **≤18 ms**。
- **波形逐字节相同**：`HACHI_WAVE_REFRESH_TRACE` 的 `peaks_digest`（覆盖 1189 个 clip、约 44 万个 min/max float）
  在三个 settle 状态上两路径逐项相等：`61d3cfff5eddaa22`（初次整快照）/ `2e233bd537d934ea`（编辑后 settle）/
  `6a58a3ca589ea54e`（再次编辑后 settle）。
- 开关：`HACHI_NATIVE_WAVE_REFRESH` 默认开，`=0` 精确回旧一次性路径（同一 exe 上复现 **3369.10 ms** 冻结 tick、
  3 个 `>100 ms`）；`HACHI_NATIVE_WAVE_REFRESH_BUDGET_MS` 默认 **12**（限制 1–40）；
  `HACHI_NATIVE_WAVE_PUBLISH_MS` 默认 **66**（切片期发布节流）。**没有新建 worker 线程**。

### 10.2 `HACHI_UI_DRAG_PREVIEW_FAST` —— 一帧内的计划从三遍压到一遍

| 手势 | 改前 p50 / p95 | 改后 p50 / p95 | 倍数 |
| --- | --- | --- | --- |
| note-move | **11,287** / 11,891 ms | **3,901** / 3,918 ms | **≈2.9×** |
| note-edge-right | 11,527 / 11,816 ms | 3,946 / 3,955 ms | **≈2.9×** |
| note-edge-left | 11,222 / 11,284 ms | 11,590 / 11,593 ms | **1.0×（未变快）** |

- **未变快的一项要按失败读，不能算"已完成"**：左边缘拉伸时 `planNativeNoteMove` 自己会把请求 δ 夹小
  （`plan->delta != requested`），第二遍问的是**另一个问题**，必须真正重算；本轮只在"问的是同一个问题"时复用
  （未夹小 δ + `pitch==0` + 几何约束未改 δ 三个条件同时成立）。
- 收益来源：一帧内原来调三次 `planNativeNoteMove`（求上界、`constrainedNativeNoteDelta` 内部再算、按最终 δ 再算），
  改成复用第一遍计划；约束改从**已有计划**重建窗口并用同一个 `nativeCollisionScale` 判定，
  `constrain` 段 **3,767–3,994 ms → 6.6 ms**。
- 语义契约（改前/改后二进制各 2 次）：预览时钟 == mouse-up 提交时钟 **806/806、mismatch=0**、
  一次手势一次事务、一次 undo 逐字节还原、输入工程 SHA 不变。
- **未取证**：`preview_waveform_identity_equals_committed`（打开渲染波形时该夹具单帧 > 100 s，本轮未跑完，
  不得声称该项通过）。

### 10.3 `HACHI_PLAN_MOVE_MEMO` —— 手势级复用冻结的共享自然样条

| 手势 | warm 帧 p50（改前 → 改后） | warm 帧 p95 |
| --- | --- | --- |
| note-move | **3 850.9–3 880.8 → 203.3 ms** | 387.7 ms |
| note-edge-right | **3 849.9–3 854.9 → 132.7 ms** | 146.8 ms |
| note-edge-left | **11 397.5–11 478.4 → 297.8 ms** | 306.1 ms |

- 同一轮顺手删掉一处 **O(part×note) 按值深拷贝**：parts-apply 里 `for(auto note:original.notes)` 是
  **713 × 806 = 574 011 次 `NoteData` 深拷贝**（`NoteData` 带约 30 个 `String`、多个 `vector`/`optional`），
  改成 `const auto&` + 命中时拷贝一次。单独收益：`HACHI_PLAN_MOVE_MEMO=0` 时 preview p50
  **3 880.8 → 3 224.7 ms（≈650 ms/帧）**。
- 每个手势**第一帧仍是冷帧**（一次真实的 `prepareNativeSharedNaturalWarp`，≈3.2 s），由 10.4 处理。
- `=0` 精确回旧路径（实测 3 224.7 / 9 546.6 / 3 194.0 ms）；**提交侧故意不传 memo**，
  所以"预览 == 提交"的 806 音符比对同时也是"缓存没改变任何数值"的证明。

### 10.4 `HACHI_PLAN_NATURAL_INDEX` —— 共享自然曲线的行级索引 + 点窗口切片

| 项 | 旧（`=0`，线性扫描） | 新（默认，索引） |
| --- | --- | --- |
| 单次 `prepareNativeSharedNaturalWarp` | **3 020.1–3 042.0 ms** | **7.6–9.2 ms（≈330–400×）** |
| 冷帧 preview（note-move） | 3 185.8 / 3 207.2 ms | **174.4 / 174.2 ms（18.3×）** |
| mouse-up 提交（note-move） | 9 475.0 / 9 428.7 ms | **389.9 / 377.9 ms（≈24×）** |
| 冷帧 / 提交（edge-left） | 3 356.0 / 3 372.0；9 391.5 / 9 427.9 ms | **353.6 / 334.6；316.3 / 316.4 ms** |
| 冷帧 / 提交（edge-right） | 3 178.6 / 3 182.7；9 551.1 / 9 521.8 ms | **139.6 / 139.5；414.9 / 395.6 ms** |

- 根因：该夹具的共享线是 **1 个 piece / 196,062 个点**，旧实现每个音符都把整条线的每个 piece、
  每个点重扫一遍（727 × 196,062 ≈ **1.42 亿点次 / 每遍 × 3 遍**）。
- **逐位一致**：727 条切片的**全点数** digest（`time` 64 位、midi/shape/4 个 bezier 句柄位模式、
  `diffSingerRestoreSupport`、`highPrecisionBezier` 与 id 顺序）在 `mode=linear` 与 `mode=index` 下
  **同为 `ccd35b9ffd989a4b`**，每个调用、每次运行一致；预览/提交时钟仍 806/806。
- `=0` 走的 `prepareNativeSharedNaturalWarpLinear` 与原函数体 **1855/1855 字符逐字符相同**（只改了函数名 + 两行诊断），
  不是"大致相同"。

### 10.5 两个被实测推翻的旧表述（按本节读，不要按旧条目读）

1. **"每帧两次整工程深拷贝 = 拖动卡顿的主因"（或"已解决"）——不成立。**
   拖动一帧内的 `model.snapshot()` 实测只花 **3.2–6.8 ms**（同帧 `copy` 计时 4.1–5.5 ms），占一帧的 **0.03–0.05%**；
   同一帧的**计划阶段**是 **11,152–11,781 ms**（其中 `notePlans` 7,382–7,784、`constrain` 3,767–3,994）。
   该次拷贝**有意保留未删**：要删就得把"预览工程"变成跨帧持久的可变副本，并保证 `expandProjectClipParts`
   （会把父 clip 换成 713 个 part clip）能按 clip 区间就地回滚，一旦回滚不周全，预览就会把未提交几何留在
   `snapshot` 里。**收益 0.03–0.05% 换的是"幽灵移动"级别的风险**，所以不做，并用数字说明而不是口头断言。
   拖动路径真正的第①靶点是**同一次计划被算三遍**（10.2 打掉），其次是共享自然曲线路径（10.3/10.4 打掉）。
   `docs/updates.md` 242 条目里"整工程深拷贝 13.9–22.5 ms/次""①整工程深拷贝"的排序是**另一条路径**
   （24 轨工程、每次编辑通知重建）的测量，**不得**当成拖动预览每帧的主因。
2. **"1191 个 `LoadedClip` 深拷贝 = 24.77 s"——数字和归因都错。**
   直接测量：**1189 个全量拷贝合计 0.412 ms**（`ClipData` 部分 0.284 ms）。那 30,178.0 ms 的
   `reuse artifacts copied` 里 **18,892 ms（18.9 s）** 是
   `for (auto& [key,state] : cached.renders) activeRenderKeys.insert(key)`——即 1189 × 12 MB **文本键**
   再插一次集合。真实原因是键材料本身，已由 §3.1 的 `HACHI_PREP_KEY_DIGEST`（`rk1:<SHA-256>`）修掉
   （`cache-lookup` 59,322.2 → 3.5 ms、`key_bytes_total` 8.96 GB → 214 KB）。§4.3 已写过一次，
   这里重申，因为审计条目仍可能被当事实引用。

### 10.6 源报告与全量回归

- 逐轮原始报告：[perf-tick2](<G:/test/perf-tick2/report.md>)（10.1）、
  [perf-drag](<G:/test/perf-drag/report.md>)（10.2 + 10.5 的拷贝取证）、
  [perf-plan](<G:/test/perf-plan/report.md>)（10.3）、
  [perf-warp](<G:/test/perf-warp/report.md>)（10.4）、
  [perf-engine3](<G:/test/perf-engine3/report.md>)（10.5 的 `LoadedClip`/键材料归因）。
- **全量回归（2026-12-13，`G:/test/perf-closeout/report.md`）**：整份 Release 目录复制到 `%TEMP%` 后在副本上跑，
  被测 exe **47,157,248 B / SHA-256 `6FAC2179440A66E1AE85868B6EB301105DB32AF83D55F4B02DC41AB3B514BCC0`**
  （2026-12-13 02:59:42，源码无更新文件）：
  - **23 项门禁矩阵 23/23 exit 0，635 条显式断言全 1、0 条 `=0`**，逐项检查数与 12-12 那轮完全相同；
  - 12 项专项 + 整曲导出：`--smoke-native-async-preparation` 15/15、`--smoke-export-preparation-queue` 31/31、
    `--smoke-native-note-clicks` 121/121、`--smoke-native-rendered-waveform` 42/42、
    `--smoke-native-virtual-pitch-plan` 36/36、`--smoke-native-virtual-hop-curve` 26/26、
    `--smoke-utau` exit 0、`--smoke-utau-overlap` 11/11；
  - 整曲 `--render-project-mld5`：**34,830,104 B / SHA-256 `518182A266FD4C23BA9FAE4EAFE5C49AE1956CAE7EDA8E3E8D8520EEB7D92A45`**
    （默认路径，12.8 s），与 12-12 逐位相同；
  - **剩余红项仍是既有的两项**：`--smoke-native-note-move` **120/124**（`f0_scales_with_stretched_middle`、
    `head_source_is_stretched_instead_of_padded`、`head_pitch_and_envelope_follow_stretch`、
    `head_shortening_keeps_minimum_length`）与 `--smoke-wav-export-options` 的
    `configured_wcs_engine_available=0`（本机未配置 WCS 引擎，环境缺失）；**本轮引入的失败 0 项**。
- 边界（不要把 10.1–10.4 外推）：tick 数字来自真实 30 Hz `juce::Timer` 但**没有听感/视觉验收**；
  拖动/提交数字来自 `--profile-native-note-drag`（`--native-peer`，`--plain-paint` 只关掉离屏 oracle 的波形绘制），
  **没有做真实窗口的点击/体感验收**，也**没有 12 轨真实工程**的前后数字；
  即使 10.2–10.4 之后，warm 帧仍是 **0.13–0.30 s/帧**，**不宣称"跟手"或 60 fps**。
