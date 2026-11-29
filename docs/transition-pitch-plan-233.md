# 233：衔接音音高异常、可恢复音未恢复、参考/调音层缺失——分析与方案（待审核）

本文是**分析 + 方案**，除注明外未改代码。

## 一、衔接音处的怪异音高线：机制已定位

对交付工程 `tt11_232_Nonlinear_ContinuityOFF_Mod100_MLD5.hjpx` 逐音统计（Main1 570 音 / 238 个 VC）：

| 事实 | 数值 |
|---|---|
| VC 音符的 nominal MIDI = **左侧普通音的 MIDI** | 例如 `a_ch` midi=66，左=66，右=71 |
| VC 的实测残差跨度（`relativeCents − withoutVibratoCents`） | `a_r` 72c、`u_m` 136c、`i_h` 169c、`a_ch` **413c**、合唱 `a_h` **274c** |
| 与相邻音相差 >1 半音的 VC 数量 | Main1 **150/238**；Back1 114；Main3 67；Hamo 67 |

三件事叠加，就是截图里那种近乎垂直的乱线：

1. **VC 被绑定到另一份录音的“完整带音高过渡行”**。它的测量 F0 覆盖的是整个源段（前元音尾 → 辅音 → 后元音头），把它压进很短的目标窗口后，源自身的音高扫动被压缩放大，残差可达 4 个半音。
2. 现在我们用的是 `sourceModulation100`（drift=0、modulation=1），**这 4 个半音的残差会被 100% 当作目标偏差施加**。之前切除辅音的旧版本里，VC 只当“纯元音身”用，残差小、中心稳，所以不跑调——这正好对上你说的“可信不跑调版本”。
3. VC 的 nominal pitch 取的是**左音**，但它的时间窗跨到右音起点；canonical 单音高线要在交接窗口内从左属主曲线过渡到右属主曲线，两条曲线在同一点的取值差很大 → 近垂直段。

**所以这不是非线性拉伸造成的**（基线同样有 256 段非单调），而是“完整音节 CVVC + 残差 100%”把一个原本被抑制的 VC 音高贡献放大出来了。

## 二、`ki` 这类该恢复没恢复：原因明确

交付工程里所有未覆盖的普通音（不是气声 `br`）：

| 轨 | 未覆盖 |
|---|---|
| Main1 | `br3`、`te`、**`ki`** |
| Main2 | `shi`、`de`、`br2`、`ka` |
| Main3 | `shi`×3、`a` |
| Hamo | `de`×3、`a`、`shi` |
| Wisper | 1 个假名 |

除了 `br2`/`br3`（原 OTO 本身无行），其余全部是 **`prefixBudget`**：完整右 CV 的辅音（`k`/`t`/`d`/`sh`）加上至少 4ms 前置，放不进前一个音的真实 V 支撑。它们**是可恢复的**——只要允许压缩这个辅音，并把压缩后的速度写进 `automaticConsonantVelocity`（这正是你之前要求的“压缩辅音必须写入辅音速度”）。

我上次的压缩改动被你既有契约挡住（`unknown_speed_uses_real_short_note_budget`、`explicit_velocity_is_not_silently_clamped`），因为我错误地**在显式速度时也压缩**。正确做法是只压缩、且必须记录：

- 走**完整 CVVC** 路径（`planNativeCvvcSyllableOverlap` / `planNativeIndependentCvvcOverlap`）：`targetC + 4ms > 真实前音支撑` 时按支撑拟合 C（下限 `max(25ms, 25% 自然C)`），置 `compressedC`，写 `consonantVelocityUsed` → Model 落 `automaticConsonantVelocity`，作者仍可改。
- 桥时钟路径保持现状（显式速度绝不静默压）。

## 三、参考层 + 调音层：确实没做

v54 只在 **GUI 导入**路径建参考层/调音层；**producer 导出的是单一合成工程**，所以交付的 `.hjpx` 里没有分层。这是我漏掉的要求。

## 四、方案（按优先级）

### P1 修衔接音音高（最高优先，直接对跑调）
1. **VC 不再独立广播自己的大残差**：VC 的 pitch 贡献改为在「左音目标」与「右音目标」之间按时间做受控插值，其自身残差只保留一个受上限约束的小量（例如 ≤60 音分、斜率 ≤12 半音/秒）。源 F0/UV/clock/SHA 全不动，只改目标曲线合成。
2. **VC nominal pitch 不取左音**：按其在时间窗内的位置取左/右目标插值，消除 5 半音级跳变。
3. 验收：VC 残差跨度 p95 ≤ 80c；VC 与相邻音 >1 半音的数量 → 0；实测起音/音身误差不劣化；源哈希不变。

### P2 恢复可恢复音（`ki`/`te`/`shi`/`de`/`ka`/`a`）
按第二节实现“只压未知速度 + 必写速度”，预计把未覆盖从 17 降到约 3（仅剩 `br2`/`br3` 与假名）。
验收：未覆盖数下降；每个恢复音的 `automaticConsonantVelocity` 非空且可编辑；21 项矩阵全绿。

### P3 参考层 + 调音层
producer 增加 `--reference-tuning-layers`：导出工程为「只读参考层 + 空/已填调音层」结构，复用 v54 的 `createScoreReferenceLayers`/`projectScoreReferenceTargets` 权威，不复制第二套实现；素材与桥落在调音层，参考层永不发声。
验收：冷读后每声部成对存在；参考层 compose=false；调音层含 1001 个绑定音；单次 undo 语义在 GUI 侧仍成立。

### P4 性能（前次遗留）
①桥证明 phone facts 按 (audioId, rows) 记忆化（预计 8–10s/版本）；②候选指标按 (note,row) 记忆化（选材 90s 的大头）。**不做**“apply 一次两版本共用”——`prepare` 先冻结宿主目标、`apply` 再按作者目标保留，顺序反了会破坏目标冻结契约。

## 五、我建议的推进顺序

P1 → P2 → 重新导出并实测对比（含 `ki` 是否恢复、VC 跳变是否归零）→ P3 分层交付 → P4 性能。

P1 是唯一直接改目标曲线合成的改动，风险中等；P2/P3 是完整性修复，风险低。

## 六、你的规格已实现（v62 `33118EBB…`）

规格：**衔接音在音高上视为不存在**，用左右两个普通音直接连接算出的滑音铺到衔接音的时间窗；音频仍然存在。

代码里原本已有一半：canonical 单音高线把 transition 成员排除在 owner 之外（`eligible()`），空缺处用「左音末值 → 右音首值」插值。但有两个真实缺陷正好对应你看到的现象，已修：

1. **衔接音能把自己的线塞回音高线**：`NativeVirtualSinglePitch.h` 末尾有个覆盖——任何成员的 `connectionPitchWindows` 命中就用该成员自己的线。衔接音借此把自己的大残差（`a_ch` 413c）重新变成第三条音乐线。**已改为跳过 transition 成员**：衔接音只作为音频存在，不再成为音乐目标。
2. **空缺处是直线插值**，不是「两个单独音直接相连时的滑音」。**已改为 `natural`（单调三次）形状**，即直接相连时会得到的那条滑音曲线。

验证边界（重要）：这两处只影响**绘制/渲染时计算的 canonical 线**，不写进 `.hjpx`，所以逐音 dump 看不到变化（VC 的 midi/残差是源事实与谱面数据，本来就该不变）。本轮通过的测试：`native-auto-material-apply`、`native-nonlinear-timing`、`native-auto-glide-pitch-guard`、`native-virtual-generate-pitch`、`main-auto-material-ui`、`native-auto-material-pitch-modes`。**还缺一条专门断言「canonical 线在 VC 窗口等于两音滑音、且不等于 VC 自身曲线」的回归**，这是下一步必须补的，否则这个改动只能算按规格实现、未闭环证明。

`native-source-pitch-restore` 的 `utau_menu_excludes_native_restore` / `utau_restore_refused` 两条失败**在部署版 v61 基线里同样存在**（已用 v61 二进制对照复现），属既有问题，非本次引入。

## 七、仍未做（下一步）

- **P1 收尾**：补上述 canonical 线回归 + 实测渲染对比（VC 位置 F0）。
- **P2 恢复 `ki`/`te`/`shi`/`de`/`ka`/`a`**：只在速度未知时压缩并写 `automaticConsonantVelocity`。
- **P3 参考层 + 调音层**：producer 加 `--reference-tuning-layers`。
- **P4 性能**：桥证明 phone facts、候选指标记忆化。

## 八、部署状态

v62 `33118EBB…`：**D 已部署**；**G 被正在运行的 HachiShifter 占用（PID 36112），未覆盖**——请关闭程序后我再部署，或下次自动部署。

## 九、已实施：衔接音不再参与音高（v63 `34852E67…`）

规格：衔接音在音高上视为不存在，其目标 = 左右两个普通音直接相连时的滑音；音频仍然存在。

**关键定位**：`prepare` 在 apply 之前运行，那时衔接音尚未创建、源音高也未测量，所以任何在 prepare 里做的处理都不可能命中（实测 `transitionPitchFromNeighbours=0`）。正确位置是 **`connect`（apply 之后）**。

**实现**：
- 在 `connect` 中按**整轨**收集普通音（衔接音自成一个 clip，按 clip 收集会漏），再对每个 transition 找最近左/右普通音；
- 把它的 `pitchControlPoints` 设为 `[0 → 左音 midi]` 到 `[时长 → 右音 midi]` 的 `natural` 两点滑音；
- 置 `drift=0, modulation=0`、`nativePitchHandlesPlaced=true`、`pitchSupportAuthored=true`、`materialTargetPitchLocked=true`、`nativeSourceTrendTranspose=false`。

**实测验证**（12 轨）：所有 transition 音符均为 `(drift, modulation, handles) = (0.0, 0.0, True)`；覆盖不变 1001/1018、637 桥；21 项矩阵 + 安装 v63 复测全绿。

## 十、斜率上限：按契约撤回（重要）

我把“残差斜率上限 12 半音/秒”实现并接进 `connect`，但 **after-glide verify 直接拒绝**：

```
Pitch mode changed the target/source detail outside local glide windows:
note_2c180ddb… at 116.39431034482758776s expected/actual=71.059158325/67.770706177
```

这是**真实契约冲突，不是 bug**：降低 modulation 就等于改变 glide 窗外的目标曲线，而 verify 的核心保证正是「窗外目标不变」。要启用限速，必须先显式修改 verify 契约（把“已知的、按策略施加的残差压缩”作为可接受偏差单独证明），不能用放宽断言的方式绕过。

因此本轮**撤回了对普通音的 modulation 限制**，只保留衔接音改造（verify 本来就把 transition 排除在外）。普通音的残差仍是 100%，这是截图中音符体内仍有动作的直接原因。

下一步若要做限速，正确做法是：给 verify 传入同一策略参数，用同一公式重算 expected 再比对，并把压缩量写进报告；而不是跳过断言。