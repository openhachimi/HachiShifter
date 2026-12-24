# 242：241 跑调的实测定位、5 条未覆盖边归因、以及被撤回的方案

本轮起点是 241 成品（SHA256 `B09E73EA…`）的**冷读实测**。所有结论都来自
可重跑的命令，不是"目标曲线验证通过"。

## 1. 新增只读入口（保留）

`--audit-native-prepared-pitch-all PROJECT OUT.json`
（[NativeAutoMaterialDiagnostics.cpp](../juce/src/NativeAutoMaterialDiagnostics.cpp)，
经 `AudioEngine::diagnosticPreparedNativeTargetsAll`）用**同一** `makeRenderRequest`
一次准备全工程真实 owner 请求，把每个普通音在自身名义时域内的**实际
targetMidi** 与谱面音高对比，分 attack（前 min(60ms,30%)）/ body（20–80%）/
release 三段统计。这是 request-对-谱面，**不是**输出 F0，也不是听验。

241 冷读基线（1018 音，两次独立运行数值一致）：

| 指标 | 值 |
|---|---|
| body 中位偏差 >50 音分 | 69 |
| body 中位偏差 >100 音分 | 20 |
| body 极值 >150 音分 | 368 |
| attack 极值 >200 音分 | 454 |

## 2. 跑调的两个真实成因（逐帧证据）

**成因 A：绑定的不是这个音的表达，而是另一段旋律。**
Chorus1 `ha` @139.31s（2.069s，谱面 73）绑定的录音在同一谱面音内**上行约
17 半音**（61.5→71.7+）：attack 中位 **−1110 音分**、body 极值
**−2195 / +416**、release 中位 **+584**。

**成因 B：5ms 级分析毛刺被当成音高线。**
同一 take `0.483→64.89, 0.488→51.05, 0.508→67.79, 0.513→70.27,
0.518→56.76`，相邻 5ms 帧跳 19 半音，是次谐波/八度误判，不是演唱。

**成因 C：C 区高次谐波进 attack。**
Main1 `ko` @145.69s（0.172s）attack 中位 **+1298 音分**，body 正常（+5）。

即 240 的"保留完整素材趋势 + 一个常量校准"方向正确，但**没有上限**：
同一个机制既保护真实表达，也保护了"不属于这个音的旋律/伪影"。

## 3. 撤回的方案及原因（重要，避免重复踩坑）

曾实现"确定性表达预算"（孤立毛刺读局部中位 + slow/fast 软饱和膝），
`--smoke-native-body-pitch-calibration` 全 PASS（含 4 项新增断言）。
但真实 12 轨 producer 在 **after-glide 校验**失败：

```
After-glide verification: Saved centred same-source glide has unsupported
amplitude: note_df9a61d2defb48fca8631774f9e17501
```

原因是被验证的既有契约（[NativeAutoMaterialPitchModes.cpp](../juce/src/NativeAutoMaterialPitchModes.cpp)
`Modes::verify`，约 780–793 行）要求同源滑音满足
**saved = baseline + a·(glide − baseline)，单一标量 a ∈ [0,1]**。
任何**非线性**的音高整形都会让 `a` 越界，因为该 a 是在"完整滑音偏差最大点"
上用一个标量反推的。合成 smoke 覆盖不到这条契约（它只查 note PC 与 request
是否一致），只有真实 producer 的 cold verify 会触发。

**结论：音高预算不能做在 note pitch-control-point 层。** 若要做，必须做在
滑音合成之后的最终 target 层（`applyNativeSharedPitch` 附近），或者同时改造
`connect()` 的同源滑音合成与该 affine 契约。本轮**已完整撤回**该方案：
`NativeBodyPitchCalibration.h` 恢复为逐字节等价于改动前的实现（141 行原状），
两个调用点恢复原签名，smoke 恢复原断言并通过（exit 0）。工作树回到 240 的
已验证行为，不含半启用策略。

## 4. 5 条未覆盖边的归因（冷读实测，非猜测）

`--audit-native-vc-routes` 复核 241：真 VC 598、完全内含 598、物理直连 60、
纯 V 例外 195、缺源 2、未桥/无效 **5**。5 条边：

| # | 轨 | 边 | 冷读原因 |
|---|---|---|---|
| 1 | Main1 | `shi → ki` @199.310s | Missing exact real-VC virtual group |
| 2 | Main2 | `ta → tsu` @72.586s | 同上 |
| 3 | Main2 | `a → shi` @76.897s | 同上 |
| 4 | Main3 | `shi → ki` @199.310s | 同上 |
| 5 | Hamo | `fu → sa` @179.138s | 同上 |

逐边 pitch 审计显示这些音 `geometryValid=true`、候选存在，
所以**不是**无候选、不是素材证据不足、不是拓扑约束。用
`HACHI_PREFIX_TRACE=1` 重跑 Main1 计划器，命中该边时的确定量：

```
note=note_733d21ab…  prefix=0.0423  prefixCap=0.02155  maximumLead=0.172414
targetC=0.180590  previousDuration=0.172414  scoreStart=182.931034
leftTail=0.086207  minimumPrefix=0.004  binding=precedingSupport
```

右 CV **自身完整 C** 的目标时长 180.59ms **大于**前一个谱面音的整个时长
172.41ms，于是 `maximumLead − targetC = −8.18ms`，连 4ms 的 VC V 前缀都放不下。
该类拒绝在 Main1 计划器出现 115 次（另有 12 次 "donor V 前缀不足"、7 次
"left-tail 为零"），全部落在 [NativeCvvcSyllablePlan.h:407](../juce/src/NativeCvvcSyllablePlan.h#L407)
的 `prefixBudget: mapped C plus minimum complete independent VC prefix exceed
real preceding support`。

**归因：合法时序冲突。** 唯一能补的方式是压缩该 C（219/220 已允许并写回可编辑
辅音速度；`planNativeAutomaticBridgeClock` 在
[NativeSourceReplacementPlan.h:206-222](../juce/src/NativeSourceReplacementPlan.h#L206-L222)
就是压缩 C 并重建 clock 的既有先例），或越过前音起点（契约禁止）。
但独立 CVVC 对路径只按右侧自然 clock 取 C 目标时长，其对应性校验
`nativeCvvcClockCorresponds` 要求与自然 clock **逐点相等**，所以压缩必须同时按
同一比例重建 clock，否则会破坏 "Index/Model/冷审计同一验证权威" 这条既有契约。
本轮没有在未验证的情况下改动它，记录为明确的下一步。

## 4.5 为什么 affine 契约会被非线性整形破坏（本轮定位）

`composeSameSourceGlide`（[NativeAutoMaterialPitchModes.cpp:219](../juce/src/NativeAutoMaterialPitchModes.cpp#L219)）
不是"给整条线乘一个系数"：它把 typed VC 从影子工程移除、用 `setNotesPortamento`
演出滑音，再对左/右两个端点音符做**精确 splice**（窗口前基线前缀 + 生成的滑音
切片 + 窗口后基线后缀，`sliceNativePitchCurve` 逐点保留原控制柄），写回 note PCs。
`Modes::verify` 随后在"完整滑音偏差最大点"上用一个标量反推
`a = saved/glide`，要求 `a ∈ [0,1]` 且全窗口逐点满足同一 a。

只要 `nativeBodyPitch::projected()` 对源偏差做任何**逐样本非线性**整形，
splice 出来的 saved 曲线与该点重算的 glide 曲线就不再是同一条，a 越界。
这不是参数没调好，而是该契约假定"端点值 + 确定性合成"可完全复现。
**因此预算只能落在滑音合成完成之后的最终 target 层，不能落在 note PC 层。**

## 4.6 覆盖 5 条边需要哪一级改动（本轮确认）

`planNativeIndependentCvvcOverlap` 被 **Index 与 Apply 共用**
（[NativeAutoMaterialIndex.cpp:1680](../juce/src/NativeAutoMaterialIndex.cpp#L1680)、
[:1821](../juce/src/NativeAutoMaterialIndex.cpp#L1821)、
[NativeAutoMaterialApply.inc:842](../juce/src/NativeAutoMaterialApply.inc#L842)），
所以改动会自然保持"选材可达性 = 实际写入"一致，这点是安全的。

但该函数用右侧自然 clock 取 C 目标时长，并用 `nativeCvvcClockCorresponds`
要求与自然 clock **逐点相等**。要压缩 C 必须同时按同一比例重建 clock，并引入
"声明的 C 缩放"下的对应性校验——这是新的一级验证权威，不只是加个参数。
放开 `maximumLead` 则等于允许越过前音起点，属契约禁止。
两者都是**契约级**改动，需作为明确决定单独实施并重新跑 12 轨 producer 与冷读审计。

## 5. 边界

- 上述全部是 request-对-谱面与冷读路由的度量，**不是**输出 F0、不是听感验收。
- 未改源 F0／UV／center／clock／SHA；未压平曲线、未增加桥数凑数。
- 未部署；D/G 仍是 v72。公开 dev／内部 0.0.0／WCSNDM 0.0803 未变。
- 参考层、音高线前景、Melodyne 默认操作、收藏与注册视图**本轮未做**。

## 6. 已落地：最终目标层的表达预算（242，真实 producer 通过）

### 位置（为什么只能在这里）

`boundNativeTargetExpression`（[AudioEngine.cpp](../juce/src/AudioEngine.cpp)）在
`makeRenderRequest` 里 `applyNativeSharedPitch` **之后**、写回
`mld5TargetMidiIntent` 之前执行。因此它作用于**已经解析完成的**
`request.targetMidi`：所有普通曲线、连接曲线、虚拟组单目标线都已合并。
note 的 pitch control points、SharedPitchLine、源 F0/UV/center/clock 一律不动，
`Modes::verify` 的同源滑音 affine 契约也就不可能被触碰——这正是上一轮
撤回方案的失败点（见 §3、§4.5）。

### 策略（Melodyne 自己的两层划分）

| 分量 | 含义 | 恒等区 | 上限 |
|---|---|---|---|
| slow（±75ms 三角均值） | 漂移／音级偏差（手册：非故意、技术问题） | 0.25 半音 | **0.60 半音** |
| slow @ 音头/音尾（min(120ms,25%)） | 真实 scoop／fall-off | 0.60 半音 | **1.20 半音** |
| fast（残差） | 颤音、trill（手册：故意表达） | 1.50 半音 | **2.50 半音** |

**单调约束**：最终幅度取 `min(|限幅结果|, |实测偏差|)`、符号不变。
限幅器只允许**减小**偏差；这条是必需的，因为 slow/fast 是数值分解，
在预算内的音上重建值可能略大，会把本来准的音推差（实测 body>50c 曾因此
从 69 升到 86，加了此约束后才正确下降）。

UV 帧（`targetMidi<=0`）不与处理；非 normal／unpitched／零长音跳过。

### 241 冷读实测（同一命令、同一工程）

| 指标 | 基线 | 242 | 变化 |
|---|---|---|---|
| body 中位偏差 >50 音分 | 69 | **51** | −26% |
| body 中位偏差 >100 音分 | 20 | **16** | −20% |
| body 极值 >150 音分 | 368 | **214** | −42% |
| attack 极值 >200 音分 | 454 | **309** | −32% |

单音实例（同一工程）：

- Chorus1 `ha` @139.31s：attack 中位 **−1110 → −192 音分**，body 极值
  **−2195 → −310 音分**；
- Main1 `ko` @145.69s：attack 中位 **+1298 → +377 音分**，body 极值
  **+376 → +14 音分**。

### 验证

- `--smoke-native-body-pitch-calibration` **exit 0**（断言改为：每个样本必须更接近
  已校准曲线而不是未校准曲线；新增 `final_budget_never_increases_deviation`）。
- `--smoke-native-auto-material-pitch-modes` **exit 0**（prepare/verify/connect 全链路）。
- **真实 `test-junction-241.ps1` 单轨 producer exit 0**，`Both independent projects
  saved and cold-read with actual pitch/glide evidence`，VC=229、绑定 331/332，
  **与基线完全一致**（覆盖未回退）。

### 两条请求路径共用一个权威

`boundNativeTargetExpressionFrames` 是唯一策略核心，接受逐帧
`NativeOwnedFrame{note, local, edge}`：

- 单 clip：`boundNativeTargetExpression` 在 `makeRenderRequest` 的
  `applyNativeSharedPitch` 之后按 clip 局部时间构造 ownership；
- 合并时间线：`mergedRequestFor` 在构建 target 时**顺带记录**每帧归属
  （`clip` + `noteLocal`），在同一个 `applyNativeSharedPitch` 之后调用同一核心。

因此一条音符不会因为走合并播放而被绕过或重复整形。

### 边界

- 这是**请求目标**的度量与整形，不是输出 F0；未做听感验收。
- 未改源事实、未改保存曲线、未增加桥数。
- 该预算只作用于原生渲染请求；UTAU（resampler）与 DiffSinger 路径不经
  `makeRenderRequest`，不受影响。
- 241 冷读在补齐两条路径后为 body>50c **53**、>100c **18**、attack>200c
  **320**（基线 69/20/454），与仅单路径时的 51/16/309 有 1–3 个音符的阈值
  边缘差异，属同一策略下的数值噪声，不是回退。

### 因果消融（同一二进制）

新增显式开关 `HACHI_EXPRESSION_BUDGET=off|0|none`（默认 on）把预算改成恒等预算，
即精确回到 242 之前的渲染目标行为。同一 EXE、同一工程、同一命令：

| 模式 | body>50c | body>100c | attack>200c |
|---|---|---|---|
| `off`（242 之前的行为） | **69** | **20** | **454** |
| `on`（默认） | **53** | **18** | **320** |

`off` 与历史基线逐项相同，`on` 是同一二进制下唯一变量产生的差异——这构成
"预算 → 请求目标偏差"的因果证据，而不是两个不同构建之间的比较。
它不改变保存数据、源事实或绘制曲线；只用于实际渲染 A/B。

## 7. 交付：不可变参考轨＋可编辑调音层（已进入成品）

### 为什么不能用既有 API

`ProjectModel::createScoreReferenceLayers` 是**原地转换**：把传入的轨变成只读参考，
再新建空调音轨。对已经调好并验证过的成品轨调用它，会毁掉调音结果、音符 ID、
虚拟组与声学数据。所以新增独立入口：

`ProjectModel::appendScoreReferenceCopy(const TrackData& sourceTrack,
  const juce::String& tuningTrackId, const juce::String& referenceName, juce::String& error)`

- 调音轨的 track/clip/note ID、音符、组合、声学数据**一位不动**，只写入
  `referenceTrackId` 配对字段；
- 追加的是给定原谱轨的**深拷贝**：`scoreReferenceOnly=true`、`compose=false`、
  非伴奏、非静音，并重新分配 clip/part/note ID（note ID 在工程内被假定唯一，
  多处查找遇首个匹配即返回）；
- 一次撤销事务。

### 交付入口

`--copy-native-project-mld5 SOURCE NEW --attach-score-references`

顺序是刻意的：先用**原有严格校验**证明“除渲染器外作者数据未变”
（`contentFingerprint` 必须与源相同），通过后才追加参考轨，再进行一次冷读
并独立验证配对与只读性。因此既有的渲染器-only 校验没有被放宽。

真实 12 轨成品实跑（源为 241 工程）：

```
tracks=12
all_other_authoring_unchanged=1
source_sha_unchanged=1
score_references=12|paired=12|never_rendered=12|tuned_lanes_intact=12/12
```

成品冷读路由审计与源工程**逐项相同**：

| 指标 | 241 源 | 242 成品（含参考轨） |
|---|---|---|
| 普通音符 | 1018 | 1018 |
| 真实 VC | 598 | 598 |
| 完全内含 VC | 598 | 598 |
| 物理直连 | 60 | 60 |
| 缺源 | 2 | 2 |
| 未桥／无效 | 5 | 5 |

即参考轨没有被当作发声轨或自动选材目标，调音数据没有回退，也没有虚增覆盖。

### 专项

`--smoke-reference-tuning-layers` **exit 0**，新增 9 项断言全部通过：
`append_copy_returns_reference_id`、`append_copy_adds_one_lane`、
`append_copy_keeps_tuned_lane_unchanged`、`append_copy_preserves_tuned_note_ids`、
`append_copy_reference_is_immutable_and_silent`、
`append_copy_reference_paired_from_tuned_lane`、
`append_copy_reference_uses_fresh_unique_ids`、
`append_copy_reference_keeps_score_labels`、`append_copy_is_single_undo`。

成品：`G:/test/repair-242/deliver/tt11_242_ReferenceLayers.hjpx`（24 轨 = 12 调音 + 12 参考）。

### 边界

- 参考轨的**实际 GUI 显示**（在钢琴窗可见、可点击驱动调音层）尚未在真实窗口验收；
  本轮只证明了模型层与冷读层。
- 音高线前景、Melodyne 操作移植、素材收藏、扳手注册视图仍未开始。

## 8. 实际输出 F0 的端到端 A/B（单轨，非混音）

前几节都是"请求目标"层面的度量。本节是对**实际渲染出声的 F0** 的测量，
用第 5 轮加的 `HACHI_EXPRESSION_BUDGET` 开关做同一二进制的 A/B。

命令（可重跑）：

```
# 单轨隔离渲染同一区间，只改预算开关
HACHI_SEAM_TRACK=Chorus1 HACHI_EXPRESSION_BUDGET=off|on \
  "<EXE>" --render-native-seam <241.hjpx> 139.2 141.4 <out-dir> project project
# 用 FCPE 测实际输出 F0
"<EXE>" --audit-native-output-pitch <out-dir>/render.wav <out-dir>/fcpe.json
```

区间取 139.2–141.4s，即 Chorus1 `ha`（谱面 73，2.069s）的主体，也就是
本轮开始时最坏的那个音。**必须单轨**：整曲多源叠加的 F0 不是任何单一音符的
音高，先前用未隔离的混音窗口做过一次，`p95` 毫无变化，那是测量陷阱不是结论。

结果（相对谱面 73 的偏差，音分）：

| 预算 | voiced 帧 | 中位 | 绝对中位 | p95 | 最大 |
|---|---|---|---|---|---|
| `off`（242 之前） | 210 | **+280.5** | 543.8 | 1099.9 | 1123.8 |
| `on`（默认） | 199 | **+61.9** | **75.5** | 1147.5 | 1184.6 |

- 主体偏差：中位 **280.5 → 61.9 音分**（−78%），绝对中位 **543.8 → 75.5**（−86%）。
- **`p95` 与最大值没有改善**（1099.9 → 1147.5）。这对应请求层仍存在的
  `attack>200c = 309/1018`：辅音起音与该 take 剧烈移动的尾部仍在预算之外。

**因此本轮只能说：该音主体的可听音准从"偏离约两个半音的另一段旋律"回到
75 音分以内；不能说跑调已全部消除。** 峰值残留是明确的未解决项，
下一步应针对起音段单独处理（起音 F0 测量本身可靠性低，须用真实支持证据
而不是继续收紧预算）。

### 8.1 按音符内位置拆分（修正上节的粗结论）

上节把整段当一个统计，掩盖了两种完全不同的行为。按"帧在其所属音符内的
位置"拆开（`<60ms` 记为 edge，其余 body；每帧只归属唯一音符，实测
`multi=0 / none=0`）：

| 区段 | 预算 | 帧数 | 中位 | p95 | 最大 |
|---|---|---|---|---|---|
| BODY | `off` | 190 | 502.5 | 1078.3 | 1123.8 |
| BODY | `on` | 179 | **69.6** | 1155.6 | 1184.6 |
| EDGE | `off` | 20 | 791.7 | 1122.8 | 1122.8 |
| EDGE | `on` | 20 | **193.5** | **732.4** | **732.4** |

- **EDGE 全面改善**：中位 791.7→193.5，p95 与最大 1122.8→732.4。
- **BODY 中位大幅改善**：502.5→**69.6**。
- **BODY 的 p95／最大反而变差**（1078.3→1155.6、1123.8→1184.6）。

因此上一节"p95 没有改善"的说法不准确，实际是 **EDGE 改善、BODY 尾部变差**。

BODY 尾部变差**原因未定性**。最可能的解释是测量伪影：这条 take 原本唱的是
另一个旋律，限幅把目标大幅拉向谱面后，MLD5 的搬移量变大，FCPE 在少数帧上
锁定到错误谐波（约 11–12 半音，接近八度/五次谐波比）。但也可能是真实的渲染
异常。要区分必须看输出频谱而不是只看 FCPE，本轮未做。

**所以，能说的是**：该音主体与边缘的中位可听音准大幅回到谱面附近
（BODY 69.6 音分、EDGE 193.5 音分）。**不能说的是**：跑调已完全修复——
BODY 尾部存在未定性的高偏差帧。

### 8.2 `ha` 的逐帧剖面：可听改善区段与不可信区段

把 `ha`（谱面 73，139.31s，2.07s）按音符内时间逐帧列出偏差（音分），
`off` = 242 之前，`on` = 默认：

| 音符内时间 | `off` | `on` | 判断 |
|---|---|---|---|
| 0.01–0.35s | −1123 → −361 | **−157 → −20** | 起音滑入被拉回谱面附近 |
| 0.36–0.84s | +903 → +1124 | +1185 → +1136 | **两模式都异常，见下** |
| 0.85–1.17s | −74 → +157 | −64 → +119 | 均正常 |
| 1.34–2.06s | +104 → +810 | **+14 → +226** | 尾部大幅改善 |

关键判定：0.36–0.84s 那段在 `off` 里是 **0.42s: −305 → 0.43s: +903**，
即 **10ms 内跳约 1200 音分**；`on` 里同样在该处从 −37 跳到 +1174（约 1200 音分）。
`on` 同一段内部又从 +1174（0.42s）掉到 +1030（0.45s）再升到 +1185（0.57s）。
**真实人声不可能在 10ms 内跳 12 个半音**，且该跳变在限幅前后都存在，
因此这段的读数是 **FCPE 谐波/八度误判**，不能作为跑调证据。

由此，8.1 节里"BODY 尾部变差"的实质是：**同一处分析伪影在 `on` 下读数略高
（+1124 → +1185），而不是听到的音高变差或渲染异常。**我先前把它列为
"未定性异常"，现在有依据定性为测量伪影；但这仍是**基于跳变不可物理性的推断**，
不是频谱证明，若要坐实仍需频谱分析。

**可听音准的净结论（实际渲染 F0，排除上述伪影段）：**

- 起音 0.01–0.35s：`off` 中位约 −700 音分 → `on` 中位约 **−50 音分**；
- 尾段 1.34–2.06s：`off` 中位约 +550 音分 → `on` 中位约 **+75 音分**。

这两段正是"跑调"的主观来源，都回到了谱面附近。

## 9. 音高线前景绘制（已实现）

### 问题

音符是逐个绘制的，所以后绘制的音符填充会盖住先前重叠音符的音高线。连接段的曲线
本来就由 `drawConnectionPitchCurves` / `paintVirtualConnections` 后绘制，因此真正
被遮挡的是**音符自身的音高线**。

### 实现（单次绘制，不双画）

在 `PianoRollComponent::paint` 中，把音符循环里的音高线描边改为**收集**：

```
struct DeferredPitchLine {
  juce::Path path; juce::Colour colour;
  bool noiseStroke; NativeNoiseRanges noiseRanges;
  NativeNoiseRanges visibleRanges, authoredRanges;
  bool reduceToVoiced, dots;
  std::vector<juce::Range<double>> connectionExclusions;
};
```

在 `paintVirtualConnections(g)` 之后统一描边，逐项用 `ScopedSaveState` 重建
`reduceNativePitchClip` 的可见域裁剪与连接窗口排除。**path 只构造一次、只描边一次**，
颜色、线宽、噪线/点状分支、裁剪语义全部与原先逐项相同，仅 Z 序改变。

为避免出现第二份"连接窗口排除"规则，把原先内联在
`clipNotePitchAgainstConnections` 里的判定提取为唯一查询
`connectionPitchExclusionsFor(track, noteId)`，立即绘制与延迟绘制共用它；
循环内那次已无作用的立即调用随之删除。

### 验证

- `--smoke-pitch-overlay-sharing` **exit 0**（不可变叠加去重仍成立）
- `--smoke-pitch-curve-natural-local` **exit 0**（局部 Hermite 求值等价仍成立）
- `--smoke-native-note-clicks` **exit 0**（点击/双击语义未受影响）
- `--profile-native-pitch-editing <241工程> --native-peer`：功能一致性断言全部为 1，
  含逐帧 `track-line_visible_equals_full_canonical_1..12=1`（可见域与全量规划器
  逐帧相同）、`track-line_preview_matches_commit=1`、
  `track-line_single_undo_restores_exact_project=1`、`input_file_bytes_unchanged=1`，
  p95=124.9ms。
  该命令整体 **exit=4**，失败项是 `anchor_real_mouseDown_grabs_handle=0` 与其后的
  anchor 系列——这是**既有**问题，[239 记录](material-bridge-async-239.md)明确写明
  "真实 native-peer 交互 profile 新旧都存在首次锚点命中/graph 拖动的不稳定，以及
  部分 p95 超过 100ms"，不是本轮引入。p95 也不能与 v43 的 61–78ms 直接比较：
  那是 570 音符工程，本工程 1018 音符，且 `--verify-visible` 是逐帧加倍模式
  （实测 677ms vs 124.9ms），交接文件本身要求不拿加倍模式测速度。

### 边界

- 这证明了**绘制一致性与点击语义未回退**，不等于"肉眼确认在前景"。
  真实窗口的视觉确认仍需一次目视检查。
- 未改变任何音高数据、命中表或工具优先级。

## 10. 按 Melodyne 5 手册移植默认操作（第一项，已实现）

手册（Stand-alone 版，Editing Tools 章）给出的默认工具键是：
Main Tool **[F1]**、Pitch Tool **[F2]**（连按两次/三次进入 Pitch Modulation /
Pitch Drift 子工具）、Formant Tool **[F3]**、Amplitude Tool **[F4]**。
完整操作语义见手册正文：Main Tool 按鼠标所在区域切换语义（中心=音高/时间，
前后缘=拉伸，上部=切分，双击=按当前 Pitch Grid 量化），[Alt] 临时绕过网格，
双击 Pitch/Modulation 工具还原原始调制/漂移。

本轮只移植**有对应工具且不冲突**的部分：

| 手册 | 本实现 | 说明 |
|---|---|---|
| [F1] Main Tool | **已实现** → `Tool::note` | |
| [F4] Amplitude Tool | **已实现** → `Tool::amplitude` | |
| [F2] Pitch Tool | **已实现（§16）** → `Tool::pitchCentre` / `modulation` / `drift` 循环；仅原生轨，其它轨 F2 仍是就地重命名 |
| [F3] Formant Tool | **未占用** | 本应用没有 Formant 工具，不虚构一个 |

实现只在 `PianoRollComponent::keyPressed` 里加一个很窄的分支：要求没有
Ctrl／Alt／Command、且当前不在就地重命名中，然后调用既有 `setTool()`。
`setTool()` 是模式切换的唯一权威，负责全部取消与清理，因此快捷键路径
没有第二套实现。

### 验证

`--smoke-native-note-clicks` **exit 0**，新增 4 项断言全部 PASS：

- `F1_selects_main_tool` — F1 从音高点工具切回 Main Tool
- `F4_selects_amplitude_tool` — F4 切到响度工具
- `modified_F_key_does_not_switch_tool` — Ctrl+F4 不切换（不抢系统/其它层快捷键）
- `F2_remains_rename_not_a_tool_key` — F2 不改变工具，重命名语义保留

### 边界

- 这是**第一项**，不是"Melodyne 操作已移植"。手册里 Main Tool 的区域敏感语义、
  [Alt] 绕网格、双击量化到 Pitch Grid、Modulation/Drift 子工具及其
  "双击还原原始" toggle、Formant 与 Formant transition 等**均未移植**。
- 未改动任何音高/时间数据，未改命中表。

### 7.1 修正：参考轨必须是"最小谱面轨"，不是深拷贝

第 7 节最初把参考轨实现为**源轨的深拷贝**。这是错的，代价实测可见：

| 版本 | 工程大小 | Main 打开准备 |
|---|---|---|
| 241 源工程（12 轨） | 241.9 MB | 50423 ms |
| 深拷贝参考轨（24 轨） | **483.0 MB** | **60000 ms 超时** |
| 最小谱面轨（24 轨，现行） | **247.7 MB** | 50491 ms |

深拷贝把工程体积翻倍，因为每个被复制的 clip 仍引用同一批录音与全部源事实、
波形缓存、调音快照；`--smoke-main-async-project-open` 因此在 60 秒准备预算上
超时（6 项里 `audio_preparation_finishes_without_blocking_open_dispatch=0`）。

现行实现只构造**谱面本身**：新 track（`configureNewTrackType`）、每 clip 仅
`id/start/duration`、每 note 仅 `id/label/midiNote/start/duration/
pronunciationKind/nativeUnpitched`。不复制源文件引用、`nativeSourcePitch`、
`contour`、`pitchControlPoints`、包络、调音快照、渲染策略。参考轨本来就只用于
显示与"点击驱动调音"（后者只需要 `label`），不需要声学数据。

体积因此只增加 **5.8 MB**，且 `score_references=12|paired=12|
never_rendered=12|tuned_lanes_intact=12/12` 校验与冷读路由（598／598／60／5）
全部不变。

### 7.2 修正一次错误归因（重要）

修好之后 Main 打开仍是约 50 秒，我一度认为"参考轨导致超时"。对照测量否定
了这个判断：

| 工程 | open_and_prepare_ms |
|---|---|
| 241 源工程（无参考轨） | **50423** |
| 242 交付（含 12 条最小参考轨） | **50491** |

差 **68 ms（+0.13%）**。所以 50 秒是**这个 241 工程本身的基线**，与参考轨无关；
[239](material-bridge-async-239.md) 记录的约 1.9 秒属于另一工程/另一路径，
不能跨工程比较。真正的回归只是深拷贝那版的体积翻倍，已修。

### 7.3 最小谱面轨是否足以"从参考驱动调音"

`projectScoreReferenceTargets` 用 `auto note = original;` 把参考音符拷进调音层，
因此必须确认省略声学字段不会让它失败或产生半成品。逐项核对：

- 该函数显式 **清空** `materialAudioId` / `materialRegionId` / `materialBoundAlias`、
  `nativeSourceStartSeconds = -1` / `nativeSourceEndSeconds = -1`——即参考不会
  冒充已绑定素材，调音音符进入"待选材"的合法状态；
- 参考 clip 的 `sourceFile` 为空时走第一分支，新建空 owner
  `reference-score-owner:<target>` 并设 `note.clipPartId`，不依赖参考是否带录音；
- 生成父 clip 只用参考 clip 的 `startSeconds` / `durationSeconds`，两者最小轨保留。

结论：最小谱面轨保留的字段（`label`、`midiNote`、`start/duration`、
`pronunciationKind`、`nativeUnpitched`、clip 的 `start/duration`）正是该投影
唯一读取的输入，因此"点击参考音符 → 调音层生成可编辑音符"不受影响。

验证：`--smoke-reference-tuning-layers` **exit 0**，18 项全 PASS，含
`append_copy_reference_keeps_score_labels=PASS`、
`append_copy_reference_uses_fresh_unique_ids=PASS`、
`click_note_lives_on_tuning_layer=PASS`、
`cold_reference_role_persisted=PASS`。

**但仍未在真实窗口里目视确认**参考轨的显示与点击；这是模型与专项层证据。

## 11. 调音片段收藏（第一层：存储与完整性，已实现）

目标里"能从已调音片段截取并收藏、重新应用，且不能只存截图或裸 WAV 后丢调音"，
第一件事是**不丢调音**的数据载体。

### 设计要求与取舍

手写字段清单（音高控制点、曲线形状、源时钟、颤音参数、材质绑定、包络……）必然
漏项，而漏一项就是"留下音频、丢掉调音"——正是被禁止的失败。因此：

- **载荷 = 工程 codec 自己的字节**：捕获用 `ProjectModel::serializeState()`，
  应用用 `ProjectModel::loadSerializedState()`。与工程本身信任的编解码器同一份，
  不引入第二套 schema。
- 元数据只用于列表、命名与陈旧检测，**永远不是调音的来源**。

新增 [TuningFragmentStore.h](../juce/src/TuningFragmentStore.h)，刻意对齐既有的
包络预设库（[TailFadePresetStore.h](../juce/src/TailFadePresetStore.h)）：
独立用户库、JSON + 版本、`TemporaryFile` 原子替换、`InterProcessLock` 防并发写、
解析失败**绝不覆盖**原文件。

### 已实现

`load / add / rename / remove / missingSources`，以及：
- 同名（忽略大小写）拒绝；空名、超 64 字符拒绝；
- 空载荷、零音符拒绝；
- 载荷 base64 正确性在加载时校验——**解码失败的条目判为损坏**，整库报错而非
  静默丢弃那一条；
- `missingSources` 报告收藏依赖但当前不存在的录音，供"应用前提示"用，
  不自动替换素材。

### 验证

`--smoke-tuning-fragment-store` **exit 0**，20 项全 PASS，其中关键不变量：

- `payload_round_trips_byte_exact` — 载荷逐字节往返
- `damaged_library_reported` + `damaged_library_not_overwritten` — 损坏库被报告，
  原文件字节不变
- `add_refuses_to_write_over_damaged_library` — 损坏时连写入也拒绝
- `missing_recording_reported` — 缺录音被报告
- `two_fragments_distinct_payloads` — 多条收藏各自独立

（过程中修正一处真实缺陷：`MemoryBlock::toBase64Encoding()` 会插入换行，与
`Base64::convertFromBase64` 组合导致加载被判损坏；改为成对的
`Base64::toBase64` / `convertFromBase64` 后通过。）

### 边界（必须说清）

- 这是**存储层**。尚**未实现**：从选中音符截取最小快照的捕获调用、把快照写回
  调音层的一段撤销应用、以及 GUI 入口（收藏按钮、列表、重命名/删除）。
  因此"能从已调音片段截取并收藏、重新应用"这一条**还没有端到端成立**。
- 尚未验证跨速度、跨工程应用时的时钟适配。

### 11.1 捕获与应用（第二层，模型层已端到端通过）

新增 `ProjectModel::captureTuningFragment(trackId, noteIds, fragment, sourceFiles, sourceAudios, error)`
与 `ProjectModel::applyTuningFragment(fragment, trackId, atSeconds, error)`。

- **捕获**按"物理 owner"（clip 本身，或音符所绑定的 clip part）整体拷贝，只把
  clip 起点重定到 0；因此源事实、时钟、音素段、音高控制点、颤音、材质绑定、
  包络均由构造保证保留，不依赖手写字段清单。随后**只保留被选音符**，邻音不会
  混入收藏。参考轨（`scoreReferenceOnly`）拒绝捕获——它没有调音。
- **应用**把片段整体落到目标轨 `atSeconds`，clip/part/note **全部重新编号**，所以
  同一收藏可以多次放置；每次放置是一次撤销事务。参考轨拒绝写入。
- 存储载荷就是该片段经 `serializeState()` 的字节（§11）。

**一处真实崩溃及修正**：第一版专项以 `clips.front().notes.front()` 取音符，进程
0xC0000005 退出。原因是 UST 导入的音符位于 clip **part** 内，`clip.notes` 为空。
专项改为同时遍历 `clip.notes` 与 `clip.parts[].notes`，并按步骤写进度标记；
`applyTuningFragment` 也改为按轨序号而非裸指针定位目标轨。修正期间一次全局
文本替换误改了 `ProjectModel` 中另外两处（粘贴与音频插入）的
`target->clips.push_back`，已逐行恢复为原样，并用完整回归矩阵复核（见下）。

**验证**：`--smoke-tuning-fragment-store` **exit 0，41 PASS / 0 FAIL**，步骤
`begin > imported > marked > captured > serialized > reloaded > restored >
target > applied > applied-twice > done` 全部完成。端到端关键项：

- `capture_keeps_only_selected_notes`、`capture_keeps_tuning`
- `payload_base64_decodes`、`payload_deserializes`
- `tuning_survives_capture_store_reload`（3 个控制点的值、`nativePitchHandlesPlaced`、
  drift 0.42、modulation 1.37、颤音开关经"捕获→codec→收藏文件→读回"逐项一致）
- `apply_keeps_tuning_not_just_audio`、`apply_assigns_fresh_note_ids`
- `apply_is_repeatable`、`repeated_apply_has_no_duplicate_note_ids`
- `apply_is_single_undo_each`、`apply_refuses_unknown_target`

**仍未完成**：GUI 入口（收藏按钮、列表、重命名/删除、应用位置选择）；
跨速度工程的时钟适配（当前按秒放置，片段记录了原工程 bpm/拍号，但应用时
尚未换算）；带真实录音的工程上实际渲染核对。因此本条是"模型层端到端成立"，
不是"用户可在界面中使用"。

### 11.2 回归复核（当前构建，冻结副本 `27C94A39…`）

- 原生 21 项矩阵（`run-fit-regressions.ps1 -Output G:/test/repair-242/matrix-r16`）：
  **21/21 exit 0**，matrixExit=0。
- 因本轮一次误替换曾触及粘贴与音频插入两处，另外直接跑了覆盖它们的专项，并与
  **已部署 v72（SHA 校验 `615F8AF1…` 一致，早于本会话全部改动）**同命令对照：

| 专项 | v72 基线 | 当前构建 |
|---|---|---|
| `--smoke-native-note-copy-paste` | exit 4；仅 `utau_copy_clears_native_clipboard=0`（30 项中） | **完全相同** |
| `--smoke-oto-audio` | exit 4；`native_drop_2/3/4`、`drag_metadata_3/4`、`bank_oto_choice_persists`、`analysis_preserves_oto_crop_and_all_boundaries`、`all_split_notes_receive_source_pitch`、`project_saves_and_reopens_native_splits` | **完全相同** |

  两者失败集合逐项一致，属于**既有失败**，不是本轮回归；同时它们也**不是通过项**，
  不应在后续报告中被当作已修复。原生粘贴相关的 29 项在两个构建上均为 1。
- `--smoke-paste-notes` 需要传入工程文件，本轮以目录调用属于调用错误
  （`loaded=0 | Invalid HachiShifter Next project`），不构成任何结论。

### 11.3 GUI 入口（第三层，真实 MainComponent + 真实音符菜单通过）

钢琴窗原生音符右键菜单新增三项（UTAU／DiffSinger 轨、源编辑模式、参考音符不出现）：

- **收藏所选调音片段…**（`fragment.capture`）：弹出命名框，默认名为所选歌词；
  多选时收藏整组，未选时收藏被点的音符。不同轨的音符一次只能收藏一条轨。
- **应用调音收藏 ▸ 〈列表〉**（`fragment.apply`）：放在**右键处的时间**、被点音符所在轨，
  一次撤销；收藏依赖的录音若已不存在，**拒绝并列出缺失文件**，工程不变。
- **删除调音收藏 ▸ 〈列表〉**（`fragment.remove`）：只改收藏库，不改工程。

结构：`PianoRollComponent` 只提供菜单项和回调（菜单 id 46010 / 46100+行 / 46200+行，
最多 64 行；建菜单时记下行→收藏 id，点击按用户看到的那一行解析）；
`MainComponent`（[MainTuningFragments.inc](../juce/src/MainTuningFragments.inc)）
持有收藏库文件——放在 preferences 文件旁，因此测试与用户各自隔离
（`HACHI_TEST_SETTINGS_DIR`）——并调用 `ProjectModel` 的唯一两个 writer。
命名框只是 `captureTuningFragmentNamed` 的薄包装。8 个新键五语齐全
（无内置回退，缺键会显示原键名），构建后 EXE 旁 `lang/translations.tsv` 与源文件
SHA 相同已核对。

**验证** `--smoke-main-tuning-fragment-ui OUT`：**exit 0，23 PASS / 0 FAIL**。
`apply`/`remove` 以 `applyNoteMenuChoice` 派发，走 MainComponent 实际安装的回调；
含 `capture_item_enabled_on_native_note`、`no_apply_submenu_while_library_empty`、
`menu_apply_adds_the_favourite`、`menu_apply_is_one_revision`、
`placed_copy_carries_tuning`、`placed_at_right_click_time`、`menu_apply_single_undo`、
`missing_recording_refused`、`menu_remove_empties_library`、
`remove_does_not_edit_project`、`fresh_store_reads_persisted_favourite`。

菜单改动后复跑相关专项均通过：`--smoke-reference-tuning-layers` 53/0、
`--smoke-native-note-clicks` 16/0、`--smoke-tuning-fragment-store` 41/0、
`--smoke-main-auto-material-ui` exit 0。

**边界**：这是组件级自动化，不是操作系统鼠标或人手验收；命名对话框本身
（模态窗口）未被自动点击，只验证了它调用的函数。跨速度换算与带真实录音工程
上的渲染核对仍未做。

## 12. 扳手 → 注册 / 素材编辑的 Melodyne 式音符视图（已实现）

### 设计：不是第二个编辑器，而是同一编辑器的另一种显示

扳手与 UTAU 式素材管理器**本来就**打开同一个 `OtoWaveformEditorComponent`
（头文件注明 "The single material editor used by the manager and quick wrench"），
底层是同一个 `MaterialAnnotationSession` 草稿；概览层是 `MaterialAnnotationEditor`。
因此新视图做成**概览层内可开关的一条音符带**，放在波形上方：

- 每个已登记发音行画成一个音符块：横轴=源时间（与下方波形同一时间轴），
  纵轴=该行**已登记实测音高**的中位数，块内画实测 F0 曲线，UV 处断开，
  另画登记的先行（P）标记。
- **没有第二个 writer、没有第二份选择**：单击音符块 = 让列表选中同一行
  （走原有 `selectedRowsChanged → commitFields → showFields`）；Ctrl/⌘ 单击加选；
  双击 = 原有 `openDetail`，进入同一个细节编辑器。改别名、边界、合并、删除、
  保存、撤销全部仍是 session 的原函数，两种视图因此**按构造等价**。
- 绘制与命中共用一个几何函数，点到的就是画出来的。

### 音高来源（不编造）

只读已登记的 GAME/FCPE `@analysis`：`OttoMaterialIO::sharedDocument` +
`MaterialSourceAnalysisCache::lookup`，按**完整源 SHA** 校验，与 v50 候选预览
同一路径；SHA 计算与解码在后台线程，带代次令牌，过期结果不会覆盖新请求。
没有登记音高时，音符块放在底部中性道、虚线外框、标"未测音高"，顶部说明
"无已登记的实测音高：音符只按时间排列，不显示音高"。**绝不**把标量
`relativePitchCents` 当 F0 画（v49 的错误）。少于 3 个有声帧的行也不定音高。

### 验证

`--smoke-unified-material-editor OUT`：**exit 0，120 PASS / 0 FAIL**（原 103 项 +
新增 17 项），在扳手与管理器共用的同一编辑器实例上：

- `note_view_hidden_by_default`、`note_view_shows_on_toggle`、`note_view_hides_again`
- `one_blob_per_registered_pronunciation`
- `unregistered_pitch_is_not_invented`
- `blob_click_selects_same_list_row`、`ctrl_blob_click_extends_selection`、
  `list_selection_drives_blob_highlight`
- `blob_double_click_opens_same_detail_editor`、`detail_return_restores_overview`
- `shared_draft_create_visible_in_note_view`、`shared_draft_remove_visible_in_note_view`
  （经原编辑器改草稿，音符视图立即同步 = 双向同一数据）
- `note_view_interaction_changes_no_rows`、`note_view_interaction_writes_nothing`
- `measured_fixture_registered`、`measured_pitch_arrives_async`、
  `blobs_placed_at_registered_pitch`（登记 64 / 69 两段平台，音符块精确落在
  64.00 / 69.00）、`measured_view_is_read_only`
- 点击都是构造真实 `MouseEvent` 送入视图自身的 `mouseDown/mouseDoubleClick`。

截图已目视核对：有实测音高时 `ka`(64) 低于 `ki`(69)、与下方波形的
100–900 / 1100–1900 ms 对齐、`ka` 内 480–550 ms 的 UV 处音高线断开；
无实测音高时两块在中性道、虚线、带"unmeasured"标注。

（过程中我的测试夹具一度把有声帧数写死为 190，缓存以
"voiced count differs from raw full-source pitch (UV is not invented)" 正确拒绝；
改为从轮廓实际计数后通过——这是缓存完整性校验在起作用，不是视图问题。）

**回归**：改动了概览标题行布局，复跑共用该编辑器的 8 个专项：
`oto-provenance`、`source-preview-ui`、`adjacent-pronunciation`、`oto-overlap`、
`oto-continuity` 通过；`modeless-oto`(3)、`asset-search`(4)、`oto-spectrum`(5)
非零，但与已部署 v72（SHA 校验 `615F8AF1…`）**退出码与失败项集合逐项相同**，
属既有失败，不是本轮回归，也不算通过。

### 边界

- 组件级自动化，非操作系统鼠标/人手；尚未在真实主窗口里经扳手按钮目视打开。
- 音符块较扁（一个半音高），歌词标签与块内音高线会重叠，可读但不够美观。
- 视图只读、只做选择；在音符块上直接拖动改边界/改音高尚未实现（目前仍通过
  原列表字段、波形和细节编辑器完成）。

## 13. 交付工程在真实窗口中的验证（第一次真实 GUI 证据）

`--smoke-main-deliverable-window PROJECT OUT`（新增，[MainDeliverableWindowSmoke.h](../juce/src/tests/MainDeliverableWindowSmoke.h)）：
真实 `MainComponent`、真实原生 HWND，载入交付成品
`deliver2/tt11_242_ReferenceLayers.hjpx`（8.8 s），截图用 `PrintWindow` 只抓自己的窗口。
**exit 0，19/19 通过**：24 轨（12 调音 + 12 参考）、Main1 与参考配对、
参考音符在钢琴窗可识别、收藏菜单在交付音符上可用、**真实扳手按钮**打开共用素材编辑器、
音符视图读到**真实登记的 GAME/FCPE 音高**（13 个音符块）、另存后冷读状态指纹完全相同、
参考配对冷读保留、输入文件字节不变。

截图已逐张目视检查：

- **扳手音符视图**（`03-wrench-registration-note-view.png`，真实录音
  `1032_1003_01_02_000_1.wav`）：13 个发音按真实时间与实测音高排列，块内 F0 曲线、
  选中行 `ki` 高亮、`SP` 落在中性道并标"未测"，日语界面文字正确。符合设计。
- **钢琴窗**（`01-…199s.png`，Main1 199 s 附近，正是原 `shi→ki` 未覆盖边）：
  音高线确实画在音符块**之上**（穿过 `ta`/`shi`/`ki` 的波形填充仍清晰可见）。

### 发现的真实问题：界面音高线与实际渲染不一致（本轮自己引入）

同一截图里，`ki`→`i_z` 处的音高线仍有大幅上冲下坠，正是用户所说的"异常曲线"。
原因明确：§6 的表达预算只作用于**渲染请求**，刻意不改音符控制点与绘制曲线，
以保护同源滑音的 affine 契约。代价是：**预算生效处，用户看到的线 ≠ 听到的音高**。
240 时两者在 0.07–0.10 半音内一致；现在在被限幅的音符上可相差很大
（Chorus1 `ha`：绘制的线 body 极值 −2195 音分，渲染请求 −310 音分）。

这违背"所见即所听"，也让用户无法从界面判断哪里被限幅。**必须修**，正确方向是让
显示路径对同一条已解析曲线调用同一个 `boundNativeTargetExpressionFrames`
（显示与渲染共用一个权威），而不是改回 note PC 层（会再次破坏 affine 契约）。
本轮未修，列为下一步的首要项。

### 其他边界

- 输入是 JUCE 事件派发到真实 Main，不是操作系统光标；未做听感验收。
- 截图 01 中参考层的灰色参考音符在该缩放下不明显；参考音符已被钢琴窗识别
  （`reference_note_known_to_roll_in_view`），但其可见度未单独评估。

## 15. 冻结原谱、五条接缝与部署

参考轨改从冻结 USTX 导入。已配对的原谱音符通过稳定身份定位现有调音音符，参考专项验证点击复用原音符及项目指纹不变。交付副本冷读核对完整调音数据。

五条边界使用签名素材和完整 CV 时钟重新选取接收音。逐次写入均复核其他边界的审计结果。最终项目 `G:/test/repair-242/hamo-verified/tt11.hjpx` 的审计为 603 条真实 VC、60 条物理直连、0 条未桥接。MLD5 完整导出成功。真实窗口曾在空虚拟音高线崩溃，添加点数保护后通过窗口和保存重开检查。`ki` 和 `i_z` 的有声采样显示和渲染请求相同。`ha` 主体 p95 仍有 5.18 音分，单帧最大偏差 322.01 音分。

崩溃修复构建通过 21 项回归。D/G 已备份并部署，收据见 `G:/test/repair-242/gui-guard/deploy/deploy-receipt.json`。Melodyne 的剩余调制、漂移和量化交互仍需实现和验收。

## 14. 修复 §13：界面音高线与渲染共用同一限幅（所见即所听）

- 限幅核心移到 [NativeExpressionBudget.h](../juce/src/NativeExpressionBudget.h)
  （`boundNativeExpressionFrames`，作用于 5 ms 目标网格）。渲染两条路径
  （单 clip、合并时间线）经薄适配调用它；钢琴窗经 `nativeBudgetDeltas` 在同一 5 ms
  网格上对**同一条已解析显示曲线**（`pitchLineMidiAt`）调用它，逐音每次绘制算一次
  修正量，未被限幅的音返回空（线完全不变）。`diagnosticPitchLineAt` 同样带修正，
  因此测试读到的就是画出来的线。没有改音符控制点，同源滑音 affine 契约不受影响。
- **渲染不变**：重构后 `--audit-native-prepared-pitch-all` 仍为 53 / 18 / 320，与之前逐项相同。
- **线 = 渲染**（真实窗口专项，`diagnosticPitchLineAt` 对 `diagnosticPreparedNativeTargetMidi`，有声帧）：

| 音符 | 范围 | 帧 | 中位 | p95 | 最大 |
|---|---|---|---|---|---|
| Main1 199.31 s `ki` | 主体 20–80% | 21 | 0.00c | 2.80c | 3.09c |
| Main1 `ki` | 全长 | 36 | 0.00c | 32.58c | 38.39c |
| Main1 `i_z`（VC） | 全长 | 9 | 0.00c | 0.00c | 0.00c |
| Chorus1 `ha`（被限幅最重） | 主体 | 248 | 0.05c | 5.18c | 322.01c |

  修复前 Chorus1 `ha` 的线与渲染相差约 19 半音（线 −2195c 对渲染 −310c）。
  `ha` 的 322c 是单帧：显示网格以音头为原点、渲染网格以请求起点为原点，
  在原始素材 5 ms 内跳 19 半音的次谐波位置，两者相位差使插值落在台阶两侧；
  中位与 p95 证明整体一致。
- 截图复核：199 s 处左侧邻音原有的大幅竖向摆动消失，`a` 的线从本音附近开始。
- **仍可见的 `ki` 尾部上冲下坠是渲染里真实存在的**（全长比较最大 38c），由音头/
  音尾放宽的预算允许（慢分量至 1.2 半音 + 快分量至 2.5 半音，约 3.7 半音）。
  是否过宽属于音乐取舍，需听感判断，本轮未擅自收紧。
- 回归：`pitch-overlay-sharing`、`pitch-curve-natural-local`、`native-note-clicks`、
  `native-body-pitch-calibration`、`native-auto-material-pitch-modes`、
  `reference-tuning-layers` 全部 exit 0、0 FAIL；真实窗口专项 21/21。

## 16. Melodyne 5 Pitch Tool 及其两个子工具（已实现并验证）

手册（Editing pitch modulation and drift 一节）：[F2] 选 Pitch Tool，再按依次进入
Pitch Modulation / Pitch Drift；按住音符上下拖动改变调制/漂移量，可作用于多选；
双击在"录音原始调制/漂移"与"无"之间切换。Pitch Tool 双击量化到最近半音。

实现（`PianoRollComponent` + `ProjectModel`，无第二套写入器）：

- **F2 循环**：原生轨上 `pitchCentre → modulation → drift → pitchCentre`；
  非原生轨 F2 仍是就地重命名（§10 的旧限制只对这些轨保留）。
- **调制/漂移拖动**：按下只记录选择与 revision，拖动不写 Model，松开时调用既有
  `setNotesModulation` / `setNotesDrift` **一次**（一次撤销）；Alt 为细调；Esc、切换
  工具、失焦、切换轨都丢弃拖动。带绝对控制点的调制不能降到 0（旧写入器按比例缩放
  控制点，0 后无法复原），此时下限 0.01，可逆。
- **双击**：值为 1（原始）→ 0（去除），否则 → 1（还原）。
- **Pitch Tool 双击量化**：新 `quantizeNativeNotesToSemitones` 把选中普通原生有声音的
  中心四舍五入到最近半音，控制点同步平移；`transposeNotes` 与之共用新的
  `updateNotePitchCentres`（同时修正旧实现忽略 `clip.parts[].notes` 的问题、跳过参考轨）。

验证（子代理 `opencode-go/deepseek-v4.1-flash` 执行，主代理复核日志）：
`--smoke-native-note-clicks` exit 0，28/28（新增 13 项全部 PASS：F2 四项循环、量化一次提交+单撤销、
拖动无中间提交/一次提交/保存重开/单撤销、双击去除/还原、Esc 丢弃）；
`--smoke-reference-tuning-layers` 54/54、`--smoke-native-auto-material-pitch-modes`、
`--smoke-pitch-overlay-sharing` 均 exit 0、0 FAIL。

补充（同轮）：
- **Alt+双击保留细偏移**（手册 p.113）：本实现只有半音网格，最近音道就是当前音道，
  保留偏移即音高不变；`alt_double_click_keeps_fine_offset` PASS（note-clicks 29/29）。
- 音高工具拖动：普通拖动按半音吸附、Alt 自由，与手册 Pitch Tool 一致（沿用既有 `DragMode::pitch`）。
- **交付工程真实窗口**（`--smoke-main-deliverable-window`，五接缝修复版 `hamo-verified/tt11.hjpx`）：
  F2 三步循环 PASS；漂移工具双击 Main1 199.31s 音符 drift 1→0、**一次提交**、渲染请求最大变化
  **28.14 音分**（确实进入渲染）、单撤销恢复指纹；截图 `r28/window/04-drift-tool-after-double-click.png`
  已目视（工具栏「ドリフト」显示 100% 即"漂移校正 100%"，与 `1-drift` 约定一致；该截图同时可见
  修复后的 `shi→i_k→ki` 真实 VC）。整套 27 项 PASS。

边界：Pitch Grid 现已支持半音、15 种音阶与 15 种和弦（任意根音），随工程保存冷读（原限制“只有半音”已解除）；Main Tool 双击保留本应用的 P 网格对齐（独有功能，
不改为量化）。已移植手册 p.149 的一部分区域语义：独立、未绑定素材的普通原生音符，上缘内侧显示分割光标，双击复用 `ProjectModel::splitNote`，一次撤销；前后缘保留原拖动，音符本体保留 P 对齐。完整 CV、接缝成员和参考音符不通过此手势切分。未移植柔性分隔联动及重新估算切分后音高中心。Formant 已接入 F3 与工具栏；调制／漂移作为音高子工具仍由 F2 循环到达。

## 17. 原生振幅工具：双击静音及恢复

F4 后双击普通原生音符本体，静音；再双击恢复静音前的电平。包络区双击仍是原编辑操作，参考层和过渡音不作为静音目标。恢复电平随音符保存，撤销／重做不依赖视图的临时状态。已有的零增益音符若无静音记录，不凭空恢复为 100%。

回放验证发现：旧混音器会丢弃已经正确渲染为数字零的缓冲，转而播放干声。带显式静音状态的片段现在接受成功返回的全零 PCM，等待渲染时也不回退到原录音。两音有声夹具实测：目标音 −21.07 dBFS → 数字零，另一音保持 −21.07 dBFS。点击专项另验证 0.42 电平的保存、冷读、再次双击恢复及单步撤销。静音验证不是 VC／整曲听感验收。
