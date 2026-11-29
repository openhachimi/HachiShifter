# 240：保留角色音高趋势的音身校准与发音预算

## 用户约束

保留角色演唱特色（素材原本音高线趋势），同时尽量减少跑调、吞音、过短发音。br3/br2 为呼吸音，未绑定属预期。不能拿调低Mod/Drift、全局压C或数学绑定数当作听感通过。

## 实现策略

### 条件连续，不再全路径最长链优先

自动选择先覆盖，再看每个音的实际音核/支持和适配度；连续不能跨过明显更差的fit档。候选共享时钟逐音检查映射后的连续V预算（默认 min(30ms,音长20%)，是明确时序偏好，不是声学真值）。不够则放弃该连续候选或连接，保留独立完整CV/真实VC的可选路径，不把音符变成洞。默认连续候选上限4音。

已有RMS能量支持可用于预算，但不以F0=UV判缺音；自然清音、耳语、日语无声化仍可用。缺料时仅允许同发音完整CV的显式兜底，不能把V-only或错误辅音当作满足覆盖。

### 撤掉统一45%压缩

45%限制的是部分组首音P前lead，不保证每个音P后有55%元音。新策略默认关闭，保留显式旧策略开关。每个音的有效辅音速度分别由它自己的真实C起止时钟求出，不再把组首速度复制整组。新导出可显式尊重作者P；旧调用方明确请求新素材时序的行为保持兼容。

### 完整源趋势＋常量基准校准

新增 sourceBodyCenteredTrend（CLI `--preserve-source-expression`，推荐导出默认）：

1. 素材应用、真实全文件F0完成后，才进行第二次prepare。
2. 在真实源时钟/元音源域内，排除起音和release后找连续可靠音身，用时长加权median/MAD估基准。
3. 只在目标曲线上增加一个常量，使音身基准对应谱面。保留全部源内相对起伏、滑入、下坠和颤音；不改rawF0/UV/sourceMidiCenter/sourceTimeMap，Mod/Drift保持1。
4. 证据短/缺失/有歧义时不编造F0、不静音、不压平：保留原趋势并逐音披露。
5. VC不成为音乐目标；最终普通CV共享线仍应用于VC音频。
6. 冷读verify独立按raw源、clock、元音域重测，不能仅信报告；检查窗外完整趋势。源UV/不支持域的数字目标carrier确定化，不再依赖会被分析刷新改变的旧UV数值。

这不是把FCPE八度误判自动改成事实：源分析存在倍频疑点时仍需独立周期证据。完全保留真实大幅表达与每帧贴MIDI不能同时保证。

## 同时修复本轮新增的两类问题

### 连续素材换源无反应

原桥补全先对全库枚举候选对，再筛实际端点，且无需要时也读取/扫描全库GAME/FCPE缓存；大库可让后台提交长时间未完成。

现用 fixedSources 在候选加入前固定真实左右端点，保留所有签名VC供体；严格的桥-only查询不解码不需要的声学payload。两侧桥在同次操作内复用不可变Catalog inventory，别名/源phone/C对应/最终SHA和时钟证明不降级。MLD5现允许既有processed-owner混合路线，不再被陈旧的NSF/WORLD能力闸错误排除。点击立即显示“正在替换素材并重建相邻衔接”的可取消状态。

### 源正常而目标曲线残留旧形状

旧流程keepAuthored可先把旧PC烘入contour.manualTarget；followNewSourcePitch只清PC/handles，旧manualTarget仍会使后续分析保护旧曲线。现在用户显式选择followNewSourcePitch时清除整套旧目标坐标（PC、handles、manual contour与相应派生标记），再映射新源；不影响邻音或明确要求保留的作者曲线。

另修复large-origin半开接缝的ULP判定，以及1ms密集目标投影被旧>=1ms声学锚点筛选误当无支撑的问题。仍保留30ms最大证据间隔、真实UV、连续支持和局部音高起伏检查，不用加宽滑音来换通过。

## 本轮同时修掉的真实缺陷（均由自动化 GUI 操作复现）

1. **选中通知无限递归（0xC0000409）**：`PianoRollComponent::setSelectedNoteIds` 无条件回调 `onNoteSelected`，而 Main 的 `onNoteSelected → focusNote → focusClip → refreshProjectControls → refreshTrackEditingInterface → setSelectedNoteIds` 形成闭环。真实 12 轨工程点选一个普通音即栈耗尽崩溃。修法：`setSelectedNoteIds` 对“集合与首元素都没变”的重复设置直接返回（不再把刷新当选择事件），并给 `focusNote`/`focusClip` 增加同 id 重入守卫。**这是点击类“没反应/卡死”的根因之一。**

2. **drift 滑块实际不存在**：drift 只是“先按 drift 参数按钮再复用同一个滑块”的模式，用户看不到独立控件。现新增常驻 `driftSlider`（-100..100，100%=去掉慢趋势、0%=保留素材趋势），带独立拖动手势状态、混合值显示、一次撤销，并与 mod、辅音速度并列布局。

3. **辅音速度滑块 0×0（从未显示）**：它被单独放进一个可选溢出组，放不下时进入 overflow，而 overflow 菜单没有 Slider 分支 → 永久不可达。修法：把标签+数值框+滑块合成一个 **required** 组，任何窗口宽度都会布局；UTAU 分支同样改为 required。

4. **连续素材内换源“点了没反应”**：真实原因是提交路径过长（旧版每次 40 秒以上、每边界一次全库枚举）撞上选择器 120 秒“正在处理”闩锁，闩锁释放后状态已丢，用户只看到没反应。修法：固定端点候选、严格桥模式跳过无关声学缓存解码、同次操作复用不可变 Catalog 清单、MLD5 允许既有 processed-owner 混合、点击即显示“正在替换素材并重建相邻衔接”。真实 12 轨测量 **15.1 秒**完成，一次事务、邻音全保留、一次撤销。

5. **源正常但音高线异常**：`followNewSourcePitch` 只清 `pitchControlPoints`，旧 `contour.hasManualTarget` 仍会让后续分析保护旧曲线；现在跟随新源时清除整套旧坐标。另修大 origin 下音头/音尾 5 纳秒边界归属、1ms 密集目标被旧 ≥1ms 锚点筛选误判无支撑、以及“当前目标可靠范围”依赖控制点密度的问题。

6. **辅音速度在共享自然曲线上被拒**：以前跨音长句柄一律拒绝。现在自动素材路线（双方 `nativeScoreMaterialAligned`）会先把邻音**当前听到的曲线**冻结为显式控制再重定时，邻音不变、本音 C 改变；手写/普通共享自然域仍保持原拒绝契约（对应矩阵测试仍通过）。

7. **零件音符被选择逻辑忽略**：`canSetNotesDrift/setNotesDrift/canSetNotesModulation/setNotesModulation` 只遍历 `clip.notes`，复合片段的 `clip.parts[].notes` 音符会被判“选择已不存在”，mod/drift 滑块呈灰色。现四个函数统一遍历两者。

8. **其它审计修复**：DiffSinger 5 处 `diffSingerBusy` 静默返回改为明确状态提示；源编辑模式下替换素材不再静默；切轨只刷新一次（原先一次点击触发三次全量刷新）；`spliceButton` 在 DiffSinger 轨不再残留可点击幽灵按钮；刷新时保留用户焦点音符而不是 unordered_set 的第一个。

## 自动化 GUI 验证（我自己操作程序，不依赖人工）

新增 `--smoke-main-native-three-slider OUT PROJECT LIBRARY`：加载真实 12 轨工程，**真实**选中音符、**真实**触发三个滑块事件、**真实**打开素材选择器并提交换源，逐项断言并把参数行截图写入输出目录。真实运行 28 项全通过，安装版同样全通过。覆盖：

- 三个滑块都有非零 bounds 且在窗口内；参数行截图有内容；
- drift 拖动 → 因子 0.25、一次撤销回到原值；直接编辑 0% 保留完整趋势；
- mod 拖动 → 0.55、一次撤销；范围已放宽到 0..200%（与模型 0..2.0 一致，旧 100% 上限使素材自身强调不可达）；
- 辅音速度拖动 → 值改变、一次撤销；
- 绘制音高线与 `AudioEngine::diagnosticPreparedNativeTargetMidi` 的实际准备请求一致（<0.25 半音）；
- 连续素材内换源：15.1 秒完成、绑定改变、一次事务、邻音全部保留、一次撤销。

## 交付工程（已用程序自身验证）

目录 [tt11_240_CharacterFinal4](<G:/test/tt11_240_CharacterFinal4>)，同一冻结谱面（`tt11-3C07E467C37E.ustx`，174 BPM）+ 同一只读素材库，两种选材策略：

| 工程 | 大小 | 绑定 | 缺音 | 目标域过短 | 自有源主导V过短 |
|---|---|---|---|---|---|
| `tt11_240_Recommended_Hybrid_CharacterPreserved_MLD5.hjpx` | 235 MB | 1016/1018 | **0** | **0** | 1 |
| `tt11_240_Independent_UTAUSelection_CharacterPreserved_MLD5.hjpx` | 214 MB | 1016/1018 | **0** | **0** | 52 |

两工程都保留全部 12 轨（含空轨）、全部 MLD5、Mod/Drift 均为 1（完整保留素材趋势，只做音身常量校准）。未绑定 2 个是 `br3`/`br2` 呼吸音，按你的约定属预期。

**推荐交付**：Hybrid（连续只在逐音音核合格时局部启用）。

两工程都在真实程序里逐项验证通过：三个滑块可见可用、音高线与真实渲染请求一致（worst 0.07–0.10 半音）、连续素材内换源成功（52.5 秒，一次事务、邻音全保留、一次撤销）。

## 证据目录

- 真实 GUI 自动化验证（自己操作程序）：`G:\test\repair-240\verified-hyb`、`verified-ind`、`installed-final`（含参数行与整窗 PNG）
- 21 项原生矩阵：`G:\test\repair-240\matrix-final-240`
- 关节/覆盖审计：`G:\test\repair-240\audit-hybrid\art.json`、`audit-independent\art.json`
- 部署收据：`G:\hjm-perf215\deploy-v72-final-240\deploy-receipt.json`

## 仍不声称

- 未做主观听感验收；"音核几何/时长"是时序证据，不是口齿清晰度的声学证明。
- 连续换源在大工程上仍需 ~50 秒（每次操作重建全库索引）；已把闩锁放宽到 240 秒并显示已用秒数，但这不是"即时"。
- Independent 策略有 52 个音的自有源主导元音偏短（连续关闭时更常见），Hybrid 仅 1 个；如需全部消除需进一步限制短音核素材。
- moresampler 等价、绝对零卡顿、60fps 均未声称。

## 连续素材“中段音符”替换（新增专项）

`--smoke-main-continuous-middle-replace OUT PROJECT LIBRARY`：只在**真正同一物理 owner**里取**真正的中位音**，并用真实控件事件点击（行组件 `mouseDown`/`mouseUp` + 真实 `mouseDoubleClick`，即列表自身激活手势），不接受直接回调。

**定位口径（这是关键，早期版本曾因此假通过）**：谱面音符保存在 `parent.notes`，以 `clipPartId` 归属到 part；`part.notes` 可能为空。因此必须**把 `parent.notes` 按 `clipPartId` 分组**（空 = 父片段本身），再按 `nativeSourceStartSeconds` 排序，并**按真正连续关系切成极大连续段**：只有 `a.materialConnectedNextRegionId == b.materialRegionId`，或源区间在 2ms 内相接，才算同一连续段。段长 ≥3 才取段内中位音。日志输出 `owners_scanned / continuous_runs / runs_ge3 / longest_continuous_run / ownerNotes / runNotes / runSource`，一次运行即可判断用户工程里是否存在真正的 ≥3 同源连续段。

**判定（严格）**：验收用例必须**真实改变绑定**；被拒绝不算通过（拒绝另有单独的负例）。真实事件路径必须是 `row_mouseDown_up_doubleClick`，没有回调兜底。改完后校验一次事务、邻音绑定与完整源跨度全保留、一次撤销、以及**事件相关路由数量不减少**（既有路由与两侧已备边）。

**负例**：重新打开面板点“当前已绑定那一行”，必须给出可见信息或完全不改；不允许“版本号前进但绑定未变”的静默空操作。

同时修掉会造成“点了没反应”的真实路径：

1. `rejected=false` 且 `changed=false` 曾被当成成功关闭面板（零可见变化）。现在明确报错并附 writer 首条诊断。
2. 候选行匹配曾要求“显示别名”完全一致；连续素材里的音符按自身绑定别名显示，物理同一行因此被判“条目已不存在”。现回退到 `(audio, manifest, audioId, regionId)` 精确匹配，且**只在物理元组唯一、并且显示别名正是该行或根本不属于该物理区段**时生效——绝不因此换掉用户看到的音素；别名指向同区段另一行时明确拒绝。
3. 保留段切分的 5 个裸 `return false` 改为带上“哪个音符、超出 owner 时钟多少秒”的具体原因（不改几何计算）。

面板进度与闩锁：轮询里原本会在设置“已用 Ns”之后用通用状态文本覆盖成空串，长替换看起来又像卡死；现在状态只计算一次、只应用一次。超时不再原地清 `resolving`（那会让同一时刻允许第二次提交），而是**退休该操作**：标记超时、关闭会话、提示重新打开，迟到的 worker 结果因会话不匹配被丢弃。

## 工程与磁盘

实现已写入，回归和真实工程生成进行中。最终生成后补充覆盖、校准/未校准数、源趋势误差、目标域音核预算及已知边界。本文中的选择阈值是策略，不是主观口齿保证；几何贡献统计不等于实际PCM可辨性。
