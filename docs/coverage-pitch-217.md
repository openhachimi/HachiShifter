# 217：有素材却未覆盖的修复与 Mod100 跑调根因

## 219/220 增补（v59，`5BE15F71…`）

- **移除了“展开／收起源贡献”面板**：成员百分比/波形条卡片、右键菜单项、双击展开一并删除；握手手柄只在选中组时显示。
- **辅音压缩**：压缩本来就允许，缺的是把压缩结果写成可编辑的辅音速度。`planNativeAutomaticBridgeClock` 的非自动质量分支原先以“前音支撑放不下”直接拒绝，现按真实前音支撑拟合自然 C（下限 `max(20ms, 25% 自然C)`），置 `compressedC`，并把实际使用速度写入 `automaticConsonantVelocity`（作者显式速度优先）。注意：本轮实测 Main3 仍是 153/157，说明这 4 个 `prefixBudget` 走的是**完整 CVVC** 路径（右 CV 自带 C，其时钟由右源唯一决定），不在该桥时钟分支，因此未因此减少——不要声称这 13 个缺口已被压缩修好。
- **音高线平稳指标** `hachi.pitch-line-stability.v1`：按 variant 写入 producer 报告，含 maximum / median / p95 斜率（半音每秒）与超过 12 半音每秒的段数；只按 `dt>=5ms` 计算，近 ULP 的密集锚点不算运动。明确不是听验。
- **关键实测**：滑音窗口 0.1s → 0.16s，指标几乎不变（max 69.91 半音/秒 完全相同，median 9.79→10.41，over-12 99→100）。**所以“滑音太激进”主要不来自滑音窗口，而来自每音自身的残差曲线**；加长窗口不能解决。
- **已发现未修缺陷**：`--glide-amplitude 55` 时 after-glide 校验以 `bodyOvershootCents=4.158782959` 拒绝，0.22s 与 0.1s 两个窗口给出**完全相同**数值，说明部分幅度路径本身有问题、与窗口无关。**不得声称幅度控制当前可用。**
- 对比工程：`G:/test/tt11_217_A_current`（0.1s / 100%）与 `G:/test/tt11_217_B_stable`（0.16s / 100%），均 12 轨导出成功。二者音乐结果差异极小，符合上面“窗口不是主因”的结论。

## 结论摘要

1. **“数据里有却不覆盖”不是一个原因**，逐音分成四类并把每一类都改到可路由或明确披露。tt11 冻结 12 轨覆盖率 **937/1018 → 1001/1018**，未覆盖 **81 → 17**，真实 VC 桥 **550 → 637**，新增神经网络分析 **0** 次。
2. **跑调与 Mod100 数值无关**，是原生把录音自身的**缓慢音高走向（慢趋势）**当成新旋律，而 UTAU 的 Mod100 只取**快变化（调制）**。旧工程第二版 `source_mod100` 实测 drift=1、modulation=1；第一版 UTAU 目标版正常。所以不是保守滑音、不是 DSP、不是源音高中心。
3. 实测真实渲染（同一素材、同一后端）首个最坏 `to` 起音：旧 **MIDI 69.66（+866 音分）**，新 **60.72（−28 音分）**，谱面 61。Main1 全轨 329 个普通音起音绝对误差中位 **96.9 → 35.9 音分**，p95 **1337 → 274**，>600 音分 **52 → 16**。
4. **没有**声称已达到 moresampler 等价或听感验收；仍有 16 个 >600 音分点未逐一定性（其中已验证至少一例是分析器泛音/次谐波歧义，不是渲染八度错误）。

## 覆盖：四类根因与修复

| 类别 | 数量(旧) | 根因 | 修复 |
|---|---:|---|---|
| 语义图反向 | 2 | `setNativeVirtualConnectionForNotes` 总是按回放起点排序，丢弃自动 `{左,VC,右}` 语义；右 CV 的先行常早于 VC 起点，排序后成反向/分叉被拒 | 仅对**显式自动三连**（左普通+中带 `nativeTransition`+右普通且时间递增）保留调用方顺序；所有真实交接/有向图守卫不变 |
| 预算误杀 | 54 | 完整右 CV 的辅音已属该音自身，却仍从“前音分数尾上限”里扣掉整个 C，长辅音源被拒 | 分数尾上限只约束附加 V 前缀；完整重叠只受**真实前音支撑**与右谱面起点约束。不裁 C、不压 C、不允许负起点 |
| 别名/多摩拉 | 8+13 | `tou` 在本定制 OTO 里 OTO 为空；Wisper 是假名、且该轨无指定歌者 | 显式**原生发音恢复**开关：仅在真实 UTAU 行缺失或原生不可达时，用同库可证的单一规范发音补位；逐音写入“恢复”见证，明确标注**不是** UTAU 同源 |
| 无行素材 | 2 | `br3`/`br2` 在原 OTO 中本身无行；库中只有 AP | 不猜、不静默映射成 AP，保持显式未覆盖 |

剩余 17 个：`br3`/`br2` 各 1；13 个 `prefixBudget`（长 `sh`/`d`/`t`/`k` 接短前音，完整 C 放不进真实前音支撑，除非压缩 C 或越过前音起点，两者都不允许）；Wisper `mo` 1。这些是契约内的真实限制，不是“库里没有素材”的误报。

## 跑调：为什么 Mod100 会这么偏

渲染链路：`source = center + relativeCents/100`，`target = score + renderedPitchCents/100`，MLD5 只做一次 `exp2((target-source)/12)`。因此**不存在二次移调**。

`renderedPitchCents` 把测量轮廓拆成**慢趋势 × drift** 与**快残差 × modulation**。旧 `sourceTrendMod100` 显式设 `drift=1, modulation=1`，等于把录音自己的整段慢走向也搬到新谱面；对首个 `to`（`1083_1003_01_01_004_2.wav`，源 1.1925–1.46，P=1.28，center 60.687）源起音实测约 MIDI 69.6，于是目标被拉到约 70，谱面是 61。

真实 moresampler 0.8.3 对照（同 WAV、同原始 OTO offset1218/con102/cutoff−212、Mod100）：起音 64.75、Mod0 起音 60.99。**即 moresampler 的 Mod100 也保留部分宏观变化，但幅度远小于原生整段搬运**；两者算法/中心/分析不同，不能声称等价。

### 修复：显式“只取调制”

新增 `Mode::sourceModulation100`（`drift=0, modulation=1`，源 F0/UV/center/clock/SHA 全部不变，无渲染器改动），并提供：

- 自动选材 GUI 默认使用该策略（`MaterialSourceChoice::modulationOnlySourcePitch`，绑定后 `drift=0`）
- producer 默认输出该策略；`--retain-source-macro-drift` 可显式回到旧行为
- `--source-modulation100` / `--retain-source-macro-drift` 显式切换

`NativeScoreMaterialReplacement.inc` 此前无条件 `drift=modulation=1`，会把已准备好的策略重置，已修：锁定源趋势的自动绑定保留既有因子，手动换源/作者曲线不受影响。

## 演示与验证

- `--no-automatic-continuity --recover-available-pronunciations --source-modulation100` 全 12 轨导出：`G:/test/tt11_repair_217_final`
- 冷读：12 轨 / 235.747 s / 全部有声轨 mld5；1001 个已绑定普通音**全部 Mod100**、**全部 drift=0**
- Main1 单独 MLD5 渲染成功、`warning=` 空
- 21 项原生矩阵、`native-auto-material-pitch-modes`（含新增 6 项残差策略/冷存/拒绝全趋势）、apply/index/plan、`main-auto-material-ui`、`native-auto-glide-pitch-guard`、`reference-tuning-layers` 全通过

## 仍未证明

- 16 个 >600 音分起音点未逐一定性；已证至少一例为分析器泛音歧义。没有逐音人工听验。
- 恢复音符的来源与 UTAU 不一致（本来就是原 OTO 无行/不可达），只是可播放且可证来源。
- 13 个 `prefixBudget` 若要覆盖，必须压缩辅音或允许越过前音起点，属于契约变更，未做。
- 未做全曲 moresampler 逐音对照渲染，因此不声称听感等价。
