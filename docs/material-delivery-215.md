# 215 交付与验证记录（dev）

> **build v7 已部署 D/G（EXE `B52CCAAA2374681C444121234C94F21D1AB7FD931D55B5412FB39B8089BD828E`，语言 `D2FB35ED0E4E9412AD1BE7D1E0B0635B1D0982025A369D40A4249A75A7BE85B3`）。本版实测修复：**
> 1. **正常长音不再被静音**：57.586–59.310 秒的 `ba`（Main1/Hamo）此前被 2.5× 硬门留空、PCM 全零；现由完整 `e_b` 桥供辅音 + 贴合 `/a/` 音身覆盖。Main1 时长比 1.756×、Hamo 1.064×，两轨 147/147 帧有声，中位误差 5.4/28.7 音分。
> 2. **辅音不再被压短**：自动几何审计 `compressedC=0`、压缩比恒为 1.000、自然C下限违反 0；缺口改由 ≤45ms 有界前移承担（本次实测最大 38.7ms）。
> 3. **工程显示实际辅音速度**：新增 `automaticConsonantVelocity`，写入工程、序列化，并在选择界面与钢琴卷按实际生效值显示（作者显式值仍优先），不再一律显示 100。
> 4. **手动替换按新规则**：素材管理器内全部同音素材可列可选，不受前方衔接限制；列表与 Alt 滚轮只按音高+长度排序；提交是一次 staged 事务、一次撤销；无关联时的作者曲线逐字节保留。
> 5. 真实替换素材 scope **132 项全 PASS**，21 项回归全 PASS。
>
> 完整 12 轨与 11 条独立音轨正在重新生成；下文的 v5 文件与表格为历史版本。

> **历史（v5，已废弃）**：`G:\hjm-perf215\ba-real-24-first` 的 Main1/Hamo 里 ba 曾被 `stretchLimit` 留空、PCM 无声。根因之一：JUCE `var` 的数组 `isObject()` 也为 `true`，字典 `["b","a"]` 被当对象取 `phones` 而清空，导致长a音身路线无法取得目标字典证明。该缺陷已修。

公开版本仍为 **dev**（数值 0.0.0 / WCSNDM 0.0803）。本文件只记录**实际执行过**的结果；未执行或未通过的项目明确标注。

> **2026-11-12 当前状态**：D/G 已部署 build23，EXE SHA256 `A22464FD2DC0ADA14730098DFA6EEF16C316780D3A05820BA5E62AD9B4D6442B`，语言 SHA256 `B424FA792714FD7B1D12BD4DAFCC08A2B6215F8528AAE3FFDABAC61729CD2227`。注册缓存/来源硬门保留；新增 ba/busy/Alt 修复、仅unknown速度的保守 C 保护与 fit-first 选材。21 项回归 exit0；最终该 binary 的真实 MLD5/ba 专项起止 SHA 一致、选择/Alt/单次撤销 PASS。build22b 中自动floor误改明确UST/X速度的可达边界已修：100/200/134.5的真实clock正反例通过，作者值预算不fit只拒绝不暗改。新 v5 交付已完成：`G:\hjm-perf215\tt11-fit-final-v5`（完整12轨、两个HJPX）与 `G:\hjm-perf215\stems-fit-final-v5`（11条独立WAV）。最终验收：[delivery verification](<G:/hjm-perf215/verification-fit23-final/delivery-verification.json>)：11条音频逐条零削波、实际FCPE与音高中心、两变体安装版冷开均通过；source neural calls=0、278注册分析缓存命中。旧 `tt11-fit-final` 已取消，partial未复用。下文旧“最终”表格为历史 build17，不冒充当前结果。部署收据：[fit23 receipt](<G:/hjm-perf215/deploy-fit23/deploy-receipt.json>)。

## 一、用户指定真实输入

只读输入：`C:\Users\funny\Downloads\tt11.ustx`，SHA256 `19EBF4241B623EA70A7C5563DAFC4E354A9A8FCFB8661E544B681895B0317CDD`（验证前后一致）。

真实导入结果：**12 个音轨 / 1018 个有声音符**，顺序与名称原样保留：

| 索引 | 音轨 | 源音符 |
|---|---|---|
| 0 | Track1 | 0（空轨原序保留，不造声音） |
| 1 | Main1 | 332 |
| 2 | Main2 | 67 |
| 3 | Main3 | 157 |
| 4 | Hamo | 187 |
| 5 | Back1 | 176 |
| 6 | Back2 | 34 |
| 7 | Wisper | 13 |
| 8 | Chorus1 | 13 |
| 9 | Chorus2 | 13 |
| 10 | Chorus3 | 13 |
| 11 | Chorus4 | 13 |

## 二、素材注册时写入 GAME/FCPE（用户新要求）

独立、隔离的素材库 `D:\hjm\perf215\library`（278 份原始 WAV 硬链接 + 原 CSV/词典副本），原库 `D:\hjm\teio_full_v1` 全程只读。

- **首次注册**：`registration-first.json` — physicalFiles **278**、neuralAnalysisCalls **278**（真实 GAME+FCPE，directml:gpu0）、manifest `a7b9e301…` → `1f066baf…`。
- **第二次注册**：`registration-second.json` — physicalFiles **278**、cacheHits **278**、**neuralAnalysisCalls = 0**，manifest 前后 SHA 相同（未重写）。两次的 `authoringBefore/AfterSHA256` 都是 `a7b9e301…`、`authoringUnchanged=true`：人工音素、P/C、时间、原始来源一字节未改，只追加派生分析区。
- **缓存后完整性独立审计**（`full-c-after-analysis-integrity.json`）：完整 VC **4629/4629**、V-prefix 上限 70 ms、末 C 与接收原始 P 误差仅为 double 舍入、278 份原 WAV 全 SHA 匹配、CSV/词典归档匹配、0 错误。
- **源完整性**（`source-integrity-after-registration.json`）：原库清单仍 `57EAEECD…`，两份 CSV/词典逐字节等于原文件，tt11.ustx 未变。
- **收据重发**（`native-library-receipt-analysis-v3.json`）：before/current authoring 均 `a7b9e301…`（`analysisCacheExcludedViaOttoCodec=true`），只更新 manifestSHA 并保留原 sourceSignature/projectionPolicy 与 parentReceiptSHA；原只读收据未改动。

## 三、完整多轨工程

> D 盘空间不足，最终产物位于 **G:\hjm-perf215**；D 盘旧中间产物已清理，只保留 `D:\hjm\perf215\evidence-215` 下的小体积证据 JSON。

- 作者完整目标版：`G:\hjm-perf215\tt11-final\tt11_01_utau_pitch_auto_glide.hjpx`
- 实测源起伏 100% 版：`G:\hjm-perf215\tt11-final\tt11_02_source_mod100_auto_glide.hjpx`
- epoch `native-auto-215-fullC-registeredF0-optionalGlide-quality1-v2`，12 轨、1018 音符、986 已绑定。
- 逐边审计：continuous **62**、bridged **578**、pure‑V 例外 178、missing 32、**unbridged 0**。
  - 与 Phase‑1 相比：continuous 102→62、bridged 562→578、missing 12→32。减少的连续链主要来自真实 >2.5× 的链被硬拒（不强行拉伸）；这是质量策略的已知代价，不是回退。

- 自动选材 **0 次 GAME/FCPE**：Main1 单轨报告 `registeredAnalysisCacheHits=278`、`neuralAnalysisCalls=0`、`sourcePitchCompatibility=true`、`currentModelEquivalenceClaimed=true`。
- 合并 gate：逐 lane 冷读与已验证单轨 Model 状态一致；唯一被规范化的差异是"quarterPosition 恰为 0 且 bpm 恰等于根 174"的冗余 tempo 项（导入保留、冷读丢弃），已记录，非零/异 tempo 不规范化。

## 四、逐轨音频（不是混音）

`G:\hjm-perf215\stems-final\` 共 **11 条独立音轨**（Track1 为空轨，不造音频），每条 235.747s / 48kHz / 24bit / 立体声 / 零削波：

| 文件 | 时长 | 峰值 | RMS | 削波 |
|---|---|---|---|---|
| 01_Main1.wav | 235.747s | 0.5229 | 0.03977 | 0 |
| 02_Main2.wav | 235.747s | 0.4635 | 0.01718 | 0 |
| 03_Main3.wav | 235.747s | 0.4625 | 0.03108 | 0 |
| 04_Hamo.wav | 235.747s | 0.5439 | 0.03283 | 0 |
| 05_Back1.wav | 235.747s | 0.3586 | 0.02621 | 0 |
| 06_Back2.wav | 235.747s | 0.2976 | 0.00945 | 0 |
| 07_Wisper.wav | 235.747s | 0.3712 | 0.00611 | 0 |
| 08_Chorus1.wav | 235.747s | 0.3630 | 0.02471 | 0 |
| 09_Chorus2.wav | 235.747s | 0.3438 | 0.02316 | 0 |
| 10_Chorus3.wav | 235.747s | 0.3551 | 0.02096 | 0 |
| 11_Chorus4.wav | 235.747s | 0.3652 | 0.02012 | 0 |

48kHz/24bit/立体声，各文件哈希互不相同且 RMS>0（确为独立内容）。

**可复现性已实测**：用交付的 `tt11_01_utau_pitch_auto_glide.hjpx` 重新渲染 Main1（同一 NSF 模型），与已交付的 `01_Main1.wav` **逐字节一致**（`2F333FCAC8C58116…`），说明交付音频可由交付工程确定性复现，不是一次性偶然产物。

Main1 实际输出 FCPE 对照原始乐谱中心：有声 323/332，中位误差 **4.66 音分**、p95 **32.66 音分**、8 个 >100 音分（已单独审计：多为后接辅音占据中心或 FCPE 取高谐波，非稳定元音跑调；不作为听感通过）。

## 五、替换素材与 Alt 滚轮（真实工程）

真实设置 + 真实工程（新导入 USTX 与已绑定 `1001_1003_01_001.hjpx`）均通过：实际搜索出候选、选择后 source tuple 真改变、歌词/作者 F0/时间保持、一次撤销、单击后立即 Alt 滚轮不被延迟弹窗覆盖、同音轮换真换源。

性能（真实 6 个素材根 / 19524 条目录）：

- 首次打开 inventory **19.3s**（此前 42s）。
- **改搜索词 192ms 重排**（含 350ms 编辑消抖总 666ms）；空 source 重查 187ms。
- `inventoryBuilds/inventory_reuses` 证明复用生效（不再每次重建）。

## 六、部署（已执行）

- 最终部署版本：D `D:\hjm\hachishifter\HachiShifter-0.2.6-dev\bin\HachiShifter Next.exe` 与 G `G:\HachiShifter-0.2.4-Windows-x64\HachiShifter Next.exe` 均为 **`9E8670511AC092C3F811C57024B578D67C39A991B5DF2FDEBDF6AC281229848D`**（build17：严格 VC + 注册内分析缓存 + 质量策略 + 连续链偏好）。
- 部署经过两次：先 `E5DB1CCD…`（Phase‑1，验收期），再用最终 `9E867051…` 覆盖。G 盘当时正被你运行占用，未强杀进程，等你关闭后自动完成覆盖。
- `lang/translations.tsv` 同步部署（SHA256 `29CA5971BD4E03C19817E6C482A5AF84EEBEEE9B21C7C528363344A8CC4DAACE`，含新增的 `material.reconnectRequired` 五语条目）。
- 旧 EXE 与旧语言文件备份在 `D:\hjm\perf215\deploy-215\backup-215-a\`（`9DA5212E…` 214 版）与 `…\backup-215-b\`（`E5DB1CCD…`），收据 `deploy-receipt.json` 记录前后 SHA、目标路径、运行时 DLL 指纹。
- 部署后实测版本输出 `dev`，并能冷开最终 12 轨工程。
- **兼容性提醒**：新 EXE 会写 OTTO `version=3`（含 `@analysis`）。一旦对某素材库执行注册分析，214 及更旧的 EXE 会明确拒绝该清单（不会静默丢数据）。因此旧 EXE 只应配合注册前的库备份使用；本次未改动用户原库 `D:\hjm\teio_full_v1`。

## 七、索引性能（build13 实测）

`index-perf-13`，真实 6 素材根 / 19524 目录 / 831 变体 / 4629 桥：

| 阶段 | build12 | build13 |
|---|---|---|
| inventory 总计 | 58.1s | **22.2s** |
| fresh query | 38.3s | **16.2s** |
| 纯 retarget 重排 | 0.18s | **0.19s** |
| 完整 VC 证明 | 135s→36ms | **26ms**（4629/4629 仍全过） |

- 串行 oracle 24.4s vs 并行(4) 17.7s：并行有小幅收益，剩余热区为 catalog 冷解析（3.5–8.6s）、源音高解码（7–8s）、variant 索引（4.5s）、生成视图签名（4.3s）。
- 因此**改搜索词/重查已降到约 190ms**，但**首次打开仍需 16–22s**：这是下一步要解决的（持久化已解析 inventory 缓存，按 manifest 完整 SHA 失效）。

## 八、质量策略实测（默认 0.25/0.5、拉伸上限 2.5×，含连续链偏好修复后）

同一真实 Main1、同一素材库、同一输入的前后对比（**final** 列为最终采用值）：

| 指标 | 修复前（Phase‑1） | 无链中间版 | **最终（链已恢复）** |
|---|---|---|---|
| 连续链步数 (`multiNoteSteps`) | 19 | 0 | **15** |
| 拉伸 >1.5× | 23 | 7 | **15** |
| 拉伸 >2× | 14 | 2 | **7** |
| 拉伸 >3× | 8 | 0 | **0** |
| 最大拉伸 | 6.741× | 2.155× | **2.463×**（硬门 ≤2.5） |
| 前音尾部(下一音前 30–70ms) | −6.13 dB | −2.40 dB | **−2.53 dB** |
| 实际 F0 中位误差 | 4.66 音分 | 3.91 | **4.11 音分** |
| 实际 F0 p95 | 32.66 音分 | 12.14 | **12.41 音分** |
| >100 音分偏差 | 8 | 0 | **2** |
| 有声中心 | 323/332 | 327 | **323/332** |
| 桥数量 | 220 | 239 | **221** |
| 未覆盖 | 1 | 4 | **4**（3 个真实 >2.5× + 1 无候选） |
| `prefixBudget` 拒绝 | — | 0 | **0** |

- 连续链恢复的代价是 >1.5×/>2× 数量从 7/2 回到 15/7，但**全部 ≤2.5×**（硬门），且 >3× 仍为 0；这是保持"能连续就非完全切割"所接受的取舍，不是放宽上限。
- 边界爆音检查：前后均 0 个异常跳变；修复后全局最大样点跳变更低。
- 最后 30ms 更"静"是完整 C 在边界开始的预期行为（对齐 UTAU 的 VC 切割），已用跳变检查排除截断爆音。- 诊断用 env 覆盖（`HACHI_NATIVE_QUALITY_PREFIX_TAIL_FRACTION` / `..._LEAD_TAIL_FRACTION` / `..._MAX_STRETCH`）已验证可用；更松的 0.35/0.75 档在真实链上触发"物理连续切片"拒绝，故**未采用**，默认 `.25/.5` 达标。

仍未解决/未声称：语义清晰的"HNR/杂音"测量（只用 V 段 UV 比例与最长 UV 段作为可测风险，未声称已消除噪声）；长音若全库无 ≤2.5× 源则留空而非循环延音（UTAU 用 loop，我们尚未实现等价 loop）。

**已知待修（发现于 12 轨真实生成）**：质量策略生效后 `continuous` 从 Phase‑1 的 **102** 掉到 **0**（同一 Main1 的 `multiNoteSteps` 从 19 掉到 0），即连续同源链被整体卡掉、退化为"独立 CV + 桥"（bridged 562→627、missing 12→32）。这与用户"能连续就用非完全切割"的要求冲突，正在修：连续链的弹性预算应按**整条连续源跨度**（受相邻受保护段约束）计算，而不是按单音节隔离的 V 判断超限。已用真实数据确认根因是**排序偏好**把"综合质量风险"放到连续能力之前，而不是 2.5× 上限本身（Phase‑1 的 19 条链中 14 条每个成员都 ≤2.5×）。

**无法直接验证的一项**：手头没有同曲同库的 UTAU CVVC/VCV 参考渲染，因此"是否已达到 UTAU 同等听感"**不能**用 A/B 直接证明。可测的缺陷指标（过度拉伸、前音被吃掉、F0 偏差）已显著改善；辅音存在度的粗略测量（5–45ms 辅音带 vs 60–120ms 元音带）从中位 +1.24 dB 变为 +0.72 dB，差异很小，**不据此声称口齿更清晰**。

## 十、待修（用户试听后新增）

**已用只读几何审计定位（`D:\hjm\perf215\caudit-final\quality-audit.json`，不调音频/NN）：**

| 项目 | 实数 |
|---|---|
| bridge 总数 | 578 |
| C 被压缩的 bridge | **506** |
| 压缩比 min / median / mean | **0.132** / **0.755** / 0.726 |
| 违反"≥0.75×自然C 且 ≥30ms"下限 | **314** |
| bridge 目标 C 长度 min / median / max | **10.0ms** / 43.1ms / 120ms |
| 音符自身 C 压缩 | **0**（比≈1.000） |
| 音符自身下限违反 | 8 |
| handover 时长 median / p95 / max | 0 / 21.4ms / 70ms |
| handover 穿越 C 主体次数 | **0** |

几何证据确认旧策略存在激进 C 压缩，但不能仅凭几何证明全部口齿问题的声学原因。原“辅音存在度”窗口为 score onset 后 5–45ms，而这些桥 C 在 onset 前结束；该数值实际偏向右元音起音，不能作为前置 C 能量或清晰度的证明。未观察到 handover 穿越 C 主体，也不等于所有听感问题已排除。

自动缺省（unknown）速度的 bridge 与音符自身 C 使用 `actualTargetC ≥ max(0.75×naturalC, 30ms)`；**明确作者速度不适用该floor/自动压速**，只按原速度公式，放不下则裁V-prefix/换源/有界超预算后拒绝。unknown放不下时按"压 V-prefix → 换更短完整 C 桥/连续链 → 允许 lead 有界超出(≤+20ms)并计数 → 最后 uncovered(prefixBudget)"，不得降级裸 CV、不得截 C 源样本。

**build19 几何进展**：`naturalTargetCLowerBoundViolations` **314 → 0**、压缩比 min **0.132 → 0.750**、bridge 最短 C **10ms → 30ms**、音符自身违反 0。q19 Main1 的 218 桥中，172 条压缩桥全部为零 V-prefix、零 handover；实际贡献权威计算的 V/C 重叠全部为 0，不能再以 nominal support 相交推断掩蔽。218 条真实前置 C 中央 ≤40ms 原电平比较的 RMS 中位 −4.728dB（47 条低于 −6dB），但 mono 源对 stereo 均值先天含中心声像 −3.0103dB，另含作者电平/NSF 谱色，不能全归于 C 被吞；尚待同源普通 native 控制组区分。0.633→0.814dB 只保留为 post-onset 指标，不作为 C 达标门。

**build21 替换素材专项（实际通过，尚待新排序版回归/部署）**：用户截图输入是 **`ba` + 光标，不是 `bal`**。真实设置与 MLD5/ba 副本得到 `ready/ok/exact`、33 候选（rendererEligible=82），实际 UI 选择与 Alt 滚轮均改变 source tuple，保留歌词、257 点作者 F0 与时间，且各一次撤销。真实 teio 的 `-` 输入保留，改为 `to` 后得到 214 候选；该旧物理布局只验证查询，不冒称其提交安全。报告分别在 [ba scope](<G:/hjm-perf215/picker-build21-ba-agent-20261112-1721/picker-scope-7b7ed9b0602845ccaf044e24fc38af21/picker-scope.txt#L294-L312>)、[teio scope](<G:/hjm-perf215/picker-build21-teio-agent-20261112-1721/picker-scope-29ac603a7c924c259067e011c2501101/picker-scope.txt#L228-L230>)。两实际进程 exit0；24065 条与 3 条候选控件均 13 个直接子组件、growth=0。无 PCM/听感通过声明。

**2026-11-12 用户更新策略（build22b 已合入；21 项回归 exit0，真实选材重生成中）**：音高与实际弹性时长的目标匹配优先于连续同源；连续只在前述 fit 与质量风险比较之后择优。coverage 与来源/完整 C/2.5× 硬门仍优先约束，不为了连续保留大变调或短源强拉伸。producer 语义更新为 `native-auto-215-fullC-registeredF0-optionalGlide-quality2-fit-first-v4`，旧 lane 收据不得复用，旧保存工程的 clock/marker 不追溯重写。独立原乐谱索引对齐审计（`G:\hjm-perf215\selection-fit-q19-before.json`）确认旧 q19 Main1 326 个已选择音符全部有实测源音高：源与目标绝对音高距离中位 3.854、均值 4.420、p95 10.973 半音，90 个 >6 半音、12 个 >12 半音；真实弹性拉伸 18 个 >1.5×、8 个 >2×、最大 2.463×。这是源选材距离，不是渲染 F0 误差；新排序须在同一音符交集上比较，不能用减少覆盖制造改善。

### build22b 同音符选材与渲染实测

同一原 USTX SHA、同326已选且全实测pitch音符（未覆盖仍6）：

| 指标 | q19 连续优先 | fit22 匹配优先 |
|---|---:|---:|
| 源/目标音高距离中位（半音） | 3.854 | 0.281 |
| 距离 >6 / >12 半音 | 90 / 12 | 15 / 2 |
| 实际弹性拉伸 >1.5× / >2× | 18 / 8 | 14 / 1 |
| 最大拉伸 | 2.463× | 2.155× |
| 时长绝对 log 距离均值 | .194 | .256（变差） |
| 压缩到 <0.5× | 13 | 24（增多） |
| 多音符连续步骤 | 15 | 0 |
| 同覆盖326音符 weighted fit 总和 | 2486.519 | 939.552（−62.21%，不是音质百分比） |

数据：[选材对照](<G:/hjm-perf215/selection-fit-q19-vs-fit22.json>)；[21项矩阵](<G:/hjm-perf215/regress-22b/matrix.json>)；[最终 binary ba/Alt](<G:/hjm-perf215/picker-build22b-ba-agent-final-20261112/picker-scope-c27f9738582744d0a082bd29e500342c/picker-scope.txt#L294-L312>)。剩余大变调为 bi≈12.96、sa≈14.95 半音，是否有更佳合法候选被Top-K裁掉未知，不能宣称绝对全局最优。连续步骤下降不是另一个“连续必须优先”的缺陷：本次按用户新要求不再用连续奖励换更差fit，仍保同等fit下连续胜的正例。

实际 NSF Main1 输出：[WAV](<G:/hjm-perf215/fit22-audio/01_Main1.wav>)，235.747s/48k/24bit/stereo、零削波；FCPE有声中心323/332，中位3.45、p95 13.93音分、>100音分2；前音尾窗−2.75dB、长音尾窗−1.56dB（8音样本，不外推全域听感）。新237桥实际C最短30ms、下限违反0、weighted V/C overlap全部0、overrun44/最大19.912ms；185桥仍有≤25%有界压缩，不冒称完全自然1:1。完整12轨新项目/逐轨音频尚在生成，以上是Main1专项。

- 并行的诊断文件重写曾把我加入的旧工程兼容回归清掉，导致该 flag 未注册、进程回落到 GUI 常驻（表现为"测试挂死"）。已恢复测试并**改正断言**：本完整版（dev）仍支持 UTAU/DS 轨，正确行为是"旧轨保留自身身份、不被静默当原生"，未知显式轨型仍被拒且不改动文档；"丢弃退役轨"是原生-only 版本的策略，不属于本版。
- JUCE 8 已移除 `Thread::setCurrentThreadPriority`，并行准备代码原先调用它导致编译失败；已改为"由有界 worker 数保证交互余量"，不依赖已删除 API。
