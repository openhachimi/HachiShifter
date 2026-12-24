# HachiShifter 交接（当前状态）

> 本文取代 `handoff-2026-11-18.md` 的"从这里继续"部分；那份文档中的 241/318、v72 `615F8AF1…`
> 均为历史。逐步明细见 [更新记录](updates.md)，本文只记录**当前可用状态、已证结论和已知陷阱**。

## 1. 当前部署与构建

| 项 | 值 |
|---|---|
| 已部署二进制（D 与 G 相同） | `53D5E803C6A11A8A9FE8730AAB1680E206811BE89855695B1364B0DD923B434D` |
| 收据 | [本轮部署](<G:/test/repair-242/toolbar-wrench138/deploy/deploy-receipt.json>) · [安装哈希核对](<G:/test/repair-242/toolbar-wrench138/deploy/installed-hashes.json>) |
| 安装位置 | `D:\hjm\hachishifter\HachiShifter-0.2.6-dev\bin\HachiShifter Next.exe`、`G:\HachiShifter-0.2.4-Windows-x64\HachiShifter Next.exe` |
| 公开版本 | `dev`（内部 tuple `0.0.0`，WCSNDM `0.0803`）——**不要自行升号** |
| 当前构建 | 与已部署相同（`53D5E803…`）。[43/43 回归](<G:/test/repair-242/toolbar-wrench138/matrix/matrix.json>)覆盖工具栏、虚拟路由端点保护、Trill 导出、原生 NSF 兼容性与 WORLD A4 实测。[真实窗口验证](<G:/test/repair-242/toolbar-wrench138/window/verification.txt#L50>)确认登记模式保留扳手高亮。对应源码提交 [`e7271fd`](https://github.com/openhachimi/HachiShifter/commit/e7271fdf49cf6795c96b59d15b77d1c2fea4a622)，[Windows Actions](https://github.com/openhachimi/HachiShifter/actions/runs/46259022023)。 |

WORLD 设 A4=480 Hz 时，单源和组装路径的 A3 均实测 240 Hz。原生 NSF 的常规和 WCS 目标 F0 接入 A4；未单测 ONNX 输出音准。传统 UTAU 保留原换算。Trill 合成夹具的[分割前](<G:/test/repair-242/trill-listen137/smoke2/trill-before.wav>)、[分割后](<G:/test/repair-242/trill-listen137/smoke2/trill-after.wav>)均通过非静音检查，未重新调音时 WAV 字节一致，不代表真人录音听验。

当前 tt11 [组合候选](<G:/test/repair-242/r429-persist-wo/combined.hjpx>)保留 Hamo `ka` 的真实 VC 与原曲线，并将 Main1 `wo` 的局部残差系数保存为 0.5。关闭诊断开关后的[整曲试听](<G:/test/repair-242/r430-combined-parity/combined.wav>)与 r385 原版仅在[两处局部区间](<G:/test/repair-242/r430-combined-parity/pcm-diff.json>)有差异；安装版冷读也复现了同一 `wo` 片段。候选未覆盖旧工程，局部音准改善不等同于整体听感验收。

**交接时已复核（完好的状态）**：D/G 两处安装哈希一致且等于上表；交付工程 `tt11.hjpx` 仍为 `9209D0B3…`；
用户只读原谱 `shenyang.ustx` 仍为 `61869ffd…`（与附件 SHA 一致）；G: 剩余 26.4 GiB；交接时没有正在运行的实例。

构建命令（必须 `--parallel 1`，同一时间只跑一个重任务）：

```
$env:TEMP='G:\hjs-tc\tmp'; $env:TMP=$env:TEMP
$env:PATH='G:\hjs-tc\packages\clang64\bin;'+$env:PATH
G:\hjs-tc\packages\clang64\bin\cmake.exe --build G:\hjs-tc\build\hachishifter-026-dev --target HachiShifterNext --parallel 1
```

## 1.1 Melodyne 语义收尾（2026-11-29）`r`n`r`n- 参考/调音轨：MIDI/UST/USTX 导入统一走 `layerImportedScore` + `replaceIfCurrent`，桌面与 MCP 同一事务，一次撤销；参考轨 `scoreReferenceOnly` 永不写入、不发声、不进自动选材。`r`n- Trill 分割、多选分割插入/删除/移动、`transition.inspector` + source middle 对话框均已实现并有专项证据。`r`n- Reference Pitch：`AudioEngine` → `RenderRequest.referencePitchHz` → MLD3/MLD5/LLSM2 已使用；本轮把 model-free/vslib 回退路径 `renderFormantPreserved` 也接到该字段。世界/NSF 等仍按自身模型换算，未做全后端统一。`r`n- 已知失败：`native-note-transition-menu` 的 `retyping_a_group_endpoint_never_leaves_a_dangling_bridge`，与本轮改动无关，未修复。`r`n`r`n## 2. 两个验收工程的当前结论

### MLD5 慢速漂移修复（2026-11-23，用户听感反馈驱动）

用户听感：**跑调已大幅降低，但第二个工程（《沈阳大街》）音高线被压得太平，人物特点有少许丧失。**
按 `D:\hjm\MLD5_资料包` 的规范与逐位验证的参考实现定位到根因并修正：

- 依据 `04_洁净规格_v1.1/03_pitch_control.md` §3.7：慢成分的实际系数是 **调制 × 漂移**，不是"二者之一"。
  `02_参考实现源码/engine/Mld5PitchCache.cpp` 的逐位验证代码先按 modulation 缩放整条去颤曲线、
  再按 drift 缩放其平滑部分，因此 `drift=0` 会把**演唱的慢速滑音/落音整段删除**。
- 我方旧式 `renderedPitchCents` 为 `drift*slow + modulation*fast`，缺 m×d 耦合；更重要的是自动选材策略把
  **drift 写成 0**，这正是"压平"的来源。实测只有**《沈阳大街》的 1100 个普通音**被压平，tt11 的 2036 个音
  本就都是 drift=1——与用户"只有第二个工程"的听感一致。
- 修法：①`renderedPitchCents` 改为 MLD5 的 m×d 公式（m=1 时与旧式代数等价，故不改变既有工程）；
  ②自动选材默认 **drift=1**（Melodyne Pitch Drift = 100%），新增 `PrepareOptions::flattenSlowDrift`
  显式保留旧的压平行为；③新增 `--apply-native-slow-drift-policy SOURCE NEW DRIFT`，走 F2 拖动同一
  `setNotesDrift` 权威、一次撤销、只改 drift 因子，并逐项断言其余数据未变。
- 交付：`G:/test/repair-242/r385-mld5-both/` 下 [tt11-mld5.hjpx](<G:/test/repair-242/r385-mld5-both/tt11-mld5.hjpx>)／
  [tt11 WAV](<G:/test/repair-242/r385-mld5-both/tt11-mld5.wav>)、[shenyang-mld5.hjpx](<G:/test/repair-242/r385-mld5-both/shenyang-mld5.hjpx>)／
  [shenyang WAV](<G:/test/repair-242/r385-mld5-both/shenyang-mld5.wav>)。冷读 603／309 真 VC、0 缺桥、1016／543 绑定，
  与原候选一致；构建 `F3D6361D…` 的 21 项回归全过。
- **度量陷阱（重要）**：`--audit-project-pitch` 的 `meanAbsMedian`／`over50` **奖励压平**——曲线越贴谱面数值越好。
  所以"压平后 9.26c、恢复后 11.89c"**不是变差**，而是保留了表现力。不得再用这两个数单独判定音准，
  必须同时看走向保留（slow 带幅度／与源慢曲线相关）。曾尝试"总是再锚定到本音均值"去掉中心偏置，
  实测把误差推到 20.54c，**已完整撤回**；MLD5 本身也只在 drift<0.9 时再锚定。

**本轮交接入口（不是已验收交付）：** [tt11 调音候选](<G:/test/repair-242/r339-hi-retained/hi-candidate.hjpx>)／[试听](<G:/test/repair-242/r339-hi-retained/tt11-hi-retained.wav>)，及[《沈阳大街》带只读参考候选](<G:/test/repair-242/r357-shenyang-reference/paired.hjpx>)／[试听](<G:/test/repair-242/r357-shenyang-reference/paired.wav>)。两工程各自冷读均无缺桥，分别有 603／309 条真 VC；音高改善经证实的是局部，整曲音准与角色走势尚未听验。两工程的真实窗口专项均已有通过记录；100ms 编辑预览门槛仅连接锚点通过。构建 `0416FDC1…` [21 项回归](<G:/test/repair-242/r375-current-review/matrix/matrix.json>)全部通过，[四份输入/候选 SHA](<G:/test/repair-242/r375-current-review/inputs.json>)已存档。以下保留历史定量记录，不要将其误认成最新候选的统计。

### 音准（音频实测，非听感）

用 `--audit-project-pitch PROJECT OUT_DIR FCPE_ONNX`（内部**按轨单独导出整曲**，再用周期法 + FCPE 双估计器逐音测量）：

| 工程 | 音符 | 平均偏差 | 超 50 音分 | 双法一致 |
|---|---|---|---|---|
| tt11（`9209D0B3…`，24 轨） | 918 | **22.15c**（周期法） | **33/915（3.6%）** | 743/918 |
| 《沈阳大街》角色版（`B74464BB…`） | 516 | **17.87c**（FCPE） | 11/513 仅 FCPE 超 | 482/516 |

**当前状态：用户试听明确指出仍有大范围跑调，两工程音准未通过。** 表中数值只是不同估计器的局部统计，不得择低值作结论；《沈阳大街》的 11 项是仅 FCPE 超阈且与周期法不一致的计数，不是 FCPE 的总超阈数。八度歧义须逐段核实，不能整体排除。已用同一工程数据制作 WORLD 后端对照（只改内存中的渲染设置，未写原工程或部署）：[tt11（先处理后拼接）](<G:/test/repair-242/r288-world-render/tt11-world-process.wav>)、[《沈阳大街》](<G:/test/repair-242/r288-world-render/shenyang-world.wav>)。单改 MLD5 的拼接顺序，两曲 PCM 与先前试听版相同；tt11 的 WORLD 先拼接路径欠缺权威单一目标而拒绝导出，故改走先处理后拼接。此为诊断对照，不是已修复版本。

### 未解音准：谱面锚定与声学对照

- [tt11 锚定版](<G:/test/repair-242/r289-score-anchor/tt11-score-anchor.wav>)、[《沈阳大街》锚定版](<G:/test/repair-242/r289-score-anchor/shenyang-score-anchor.wav>) 只去除自动残差，保留作者基线/显式手调/UV。两曲均重新渲染且原工程 SHA 不变，未部署。FCPE 超 50c：tt11 186→130、《沈阳大街》38→27；周期法超 50c：33→23、40→18。检测覆盖略有变化，不是逐音匹配的修复计数。
- [tt11 Back1 对照](<G:/test/repair-242/r290-back1>)：`te`@146.379 是锚定整轨审计的七个重复近八度疑点之一；同片段 WAV 在实际有声音身出现约 437/876/1315 Hz 的谐波列，隔离 FCPE 146.420–146.440 秒读 MIDI 68.8/68.7，谱面 MIDI 69。约 146.45 秒后对齐原声及输出都迅速失去稳定基频。证据不支持把这组整轨 +1146c 直接当作唱高八度；也不等于整轨通过。
- [tt11 Main2 对照](<G:/test/repair-242/r291-main2>)：`to`@75.345 的素材前段记录约 MIDI 76.8，随后转回 67–69；锚定输出 75.445–75.505 秒仍可见整段/隔离 FCPE 报 MIDI 81 左右，但对应 PCM 同时有约 419–460 Hz 基频和三次谐波，不能按八度误唱处理。输出的真实基频也不是全程 440 Hz，须继续对齐分析残余漂移、源时钟和 carrier。下一步在有稳定基频的帧上对比实际 source→request→PCM，先验搜频只作谐波辨别，不能当验收门限。

- [已知有声帧 F0 复测 A/B](<G:/test/repair-242/r292-source-refine/comparison.json>)：只在 MLD5 内用高置信局部原声周期重测已有源 F0，限改 15–180c，不改目标或 UV。两段 WAV 均变化，但同一批周期清晰帧的平均绝对偏差 Main2 55.03→54.04c（17 帧）、Back1 33.46→33.46c（6 帧）。未见有效改善，实验代码已撤回，未部署。统计限于 360–520 Hz 内找到清晰峰的匹配帧，不证明其他帧没有问题。

- [MLD5 时钟边界复现](<G:/test/repair-242/r293-clock-evidence/render.out#L4>)：真实锚点 0.94500000000000028s 与合成控制格点 0.94500000000000006s 映射到同一个源位置 2.38064400000000020s，触发严格递增拒绝。只在浮点噪声范围且映到同一源坐标时省略合成格点，真实锚点与折返检查不变。 [回归](<G:/test/repair-242/r294-clock-grid/recovered/verification.txt#L35>) 的新断言通过；整套仅有同样出现在 [安装基线](<G:/test/repair-242/r294-clock-grid/recovered-base/verification.txt#L38>) 的 MCP 默认轨断言失败。两原工程重渲染与试听基线逐字节相同；此前无法渲染的调制候选成功导出，但既有候选 VC 审计仍有 2 个未桥接，不作为交付；未部署。

- [非线性时钟音准基准](<G:/test/repair-242/r296-chirp-gate/smoke/verification.txt#L34-L42>)：送入已知 F0 的 320–490 Hz 谐波扫频，三段非线性时钟，目标固定 440 Hz。17 个输出测点的最大偏差 2.875c；这排除了该受控条件下的普遍时钟/移调耦合，但未覆盖真实素材的跨音源拼接、瞬态、F0 错标或 UV 切换。MLD5 recovered 专项 exit 0：旧 MCP 检查改为先将目标轨置 WORLD、记录另一轨实际初始算法，再检查只有目标轨切到 MLD5，避免把 NSF 写死为默认。未重新生成两工程，未部署。

- [MLD5 有声控制格点回归](<G:/test/repair-242/r298-voicing-grid/smoke/verification.txt>)：29×5ms 除回帧周期后可能得到 28.999999999999996，旧代码在 UV/有声边界读错前一帧。只在浮点噪声范围归整到精确格点，半帧的交叉淡入仍为 0.5。专项通过；两原工程整曲重渲染及逐轨审计均成功，原工程 SHA 不变。与原试听版相比，tt11 FCPE/周期法的 >50c 计数 186/33→185/32（测量音数 918→917）；《沈阳大街》38/40 不变。因此这是已验证的局部边界修正，不是广泛跑调的解决方案；未部署。另试验对诊断锚定下的 MLD5 恢复意图也应用锚点，两工程的默认及锚定 WAV 均逐字节不变，已撤回该试验。

### 《沈阳大街》的已核对作者弯音

用 [USTX 弯音解析器](<G:/test/repair-242/r264-author-bends/parse.py>)（`pitch.data` 按 `io` 余弦插值、
y 单位 10 音分、取音身 20–80% 中位）对 551 个音符算出作者弯音，与预算后的目标逐条对照，符号与量级全部吻合：
`n`@113.940 作者 −311.7c / 实测 −283.4c；`do`@137.550 −275.5 / −201.1；`de`@20.910 +182.6 / +138.6。
**因此以谱面为基准统计出来的 14 个"偏差大"并非缺陷**；关掉表达预算反而会丢掉作者弯音。

### VC 与覆盖（干净）

| 工程 | 真实 VC | 包含式 VC | 未桥接 |
|---|---|---|---|
| tt11 | **603** | 603 | **0** |
| 《沈阳大街》角色版 | **304** | 304 | **0** |

[当前候选构建覆盖复核](<G:/test/repair-242/r299-coverage/>)：tt11 1016 个普通音均绑定，另有 2 个显式换气音；《沈阳大街》几何审计的 8 个未绑定由 7 个原谱 `br`（生产器选择报告记录为休止/换气边界）和 1 个普通音组成。普通音是 160.110 秒、长 5.760 秒的 `ro`，重生成报告也给出 `stretchLimit`，不是 VC 未桥接。两工程均无几何元音不足；按自有源贡献计算，tt11 仍有 1 个偏短，沈阳有 2 个，不能把几何通过当成完整 CV 或听感验收。

- [《沈阳大街》全曲调制候选](<G:/test/repair-242/r301-mod18/candidate2.wav>)：只在独立生成试验中将伸长上限从 16 提到 18，160.110s 的 5.760s `ro` 恢复绑定；单音报告确认完整辅音保留，单音渲染 57/57 个 100ms 音身窗有能量。全曲候选冷读审计为 543 普通音、0 缺失、307 真 VC、2 未桥接。[逐轨音高报告](<G:/test/repair-242/r301-mod18/pitch2/project-pitch-audit.json>) 的平均绝对偏差为 FCPE 11.36c / 周期法 20.88c；同批原谱音高对照为 13.59c / 23.95c。两种全曲候选拓扑相同，2 个缺桥不是 `ro` 上限调整造成的新增项；相对已安装试听工程的 0 缺桥仍是退步。未部署，不视作音准或听感通过。两条缺桥的诊断探测分别报 [候选边数超限](<G:/test/repair-242/r301-mod18/probe-one.out>)、[固定端点无法唯一解析](<G:/test/repair-242/r301-mod18/probe-two.out>)，需继续缩小探测范围和核对真实端点；原工程、只读原谱哈希不变。

- [调制候选补桥试验](<G:/test/repair-242/r302-bridges/>)：补桥器现在复用规划器的 barrier 判断，不再把接在 `su` 之后的未绑定 `br` 当成必须固定的发声端点。`de→su` 修入专用副本并通过冷读及整曲渲染，现 308 真实/包含 VC、1 未桥接。剩余 `+→ma`（41.79s）：固定左侧和下一音可规划出一条桥，但未选中所求入桥；放开左侧的宽搜索超过边数限制。先查完整可行入/出组合，再固定候选试写；未部署。

- [最后缺桥的固定端点复查](<G:/test/repair-242/r302-bridges/last-list.out#L422>)：`+→ma` 的 209 个 `ma` 候选都有通向固定 `zu` 的出边，但从当前 `+` 来的入边为 0，逐个决策回放也为 0。因此单换接收音不能修复。已从 [0 缺桥原工程的隔离副本](<G:/test/repair-242/r303-last-bridge/source.json>) 取到同处 `+` 与 `ma` 的具体 WAV/音频 ID/区段 ID，确认两个端点的素材都与调制候选不同；下一步只试原有签名素材组合，不全开候选，不省略相邻边的确认。此轮只读，未写工程或部署。

- [固定原左端的只读探测](<G:/test/repair-242/r304-donor-probe/probe.out#L423>)：新增 `--left-from DONOR_HJPX NOTE_ID`，仅限只读 `--reselect-left`，从原工程读取完整素材身份，避免全量开左侧候选。在固定原 `+` 后，209 个 `ma` 中有 137 个拥有原 `+` 的入边和当前 `zu` 的出边（包括原 `ma`）；但 209 次全局严格回放均未选中入桥，普通计划漏选了 `+`，未写入。原零缺桥工程把 `ga→+` 记为有证据的纯元音例外；不能要求它拥有一条不存在的 VC，也不能把两条局部边当作整个四音范围可提交。后续核对严格规划如何处理这个已绑定的纯元音端点，再准许写入。

- [最后缺桥的硬拒绝原因](<G:/test/repair-242/r306-uncovered/probe.out#L5-L11>)：当前候选 `ga` 与原 `+` 的元音均为 `a`，`+` 的素材已知、没有新辅音，也不需要入桥。真正阻止重用原 `+` 的是调制候选的持音资格：`observed_slow_baseline_does_not_fit_held_intent`。因此不能将 137 个相邻配对视为可提交组合，也不能直接绕过资格门禁。后续应在其余 `a` 元音素材中先筛持音合格的左端，再验证前后衔接。新增信息只在只读候选清单中输出；已实际构建与复跑，未写工程或部署。

- [双向固定素材复查](<G:/test/repair-242/r308-held-rejection/>)：此次固定 `ma`、放开 `+`，把宽搜索缩为单接收音。固定原 `ma` 时，`ma` 自身也被持音资格拒绝；固定当前候选 `ma` 时，未能在真实前音支撑内规划接缝，诊断为 `prefixBudget`。只读探针现在即使计划无法 resolve，也逐音输出拒绝原因。再筛的范围应是其余能同时通过持音资格和双侧真实时钟的 `ma`，不能把原两个素材组合直接作为修复。未写工程、未部署。

- [调制候选零缺桥](<G:/test/repair-242/r310-final-edge/audit-native-vc-routes.out#L1>)：固定保有完整 36.1ms 辅音的 `ma` 后，严格规划找到通过持音资格的 `+`，并同时规划两侧真实衔接。补桥 CLI 的 `--reselect-left` 改为用原有 Model writer 一并试换左右端素材；写入仍要求仅消除目标边、不得损失其他路由或覆盖。冷读结果为 309 真 VC、309 含完整区间、2 真连续、0 缺桥；543 普通音已绑定，另 7 个 `br` 为明确换气/休止标记。仍有 2 个音的自有元音贡献偏短，[几何审计](<G:/test/repair-242/r310-final-edge/audit-native-articulation.out#L1>) 不等于听感。候选副本 [closed.hjpx](<G:/test/repair-242/r310-final-edge/closed.hjpx>) 已成功[整曲渲染](<G:/test/repair-242/r310-final-edge/shenyang-closed.wav>)，未部署，音准仍需复测及试听，不能套用补桥前统计。

- [补桥后的整曲逐轨音准复测](<G:/test/repair-242/r311-closed-pitch/audit.out#L1-L3>)：候选 SHA256 `055CE314BAF922DAD56E717F429E02A9F61A71C8ECF4C563A42E100A348E97F4`，审计前后未变。FCPE 11.36c、周期法 20.88c，和补桥前的汇总值在报告精度内一致；审计到的音符 514→513，两法一致 503→502，不能据此声称逐音完全不变。两法仍不一致的极值须保留为待核查项；没有新的听感验收。

- [tt11 保留绑定的调制试验](<G:/test/repair-242/r312-measured-modulation/audit.out#L12>)：只在渲染目标层用素材分析的快速残差替换音身自动曲线，未更换任何素材、VC 或时钟。整曲渲染成功，原工程 SHA 不变，但周期法平均绝对偏差约 22.10→31.32c，超 50c 由 32→64；FCPE 平均由约 165.23→184.35c。因此不将《沈阳大街》经重新选材的成功方向直接套到 tt11 已有绑定，实验源码已撤回，不部署。

- [tt11 局部同目标换料](<G:/test/repair-242/r314-tt11-material/comparison.json>)：从 Main2 75.345s 抽取 `to→ro` 的音高（69→81）和时长（各 172.414ms），用同库重新生成两音对照，原工程不写入。候选两音的选材报告均显示完整 C 保留，冷读 [VC 审计](<G:/test/repair-242/r314-tt11-material/vc.out#L1>) 为 1 真实/包含 VC、0 缺桥。两版均用谱面锚定，在 `to` 同一音内窗口只比较共同通过周期置信门槛的 11 帧（360–520Hz 搜索），绝对偏差均值 47.84→15.39c；候选可测帧 21，原素材 13。此为局部换料方向证据，重生成也改变该两音的源时钟和连接，不能单独归因于一个素材或推为整曲通过；尚未写入完整 tt11 或部署。

- [tt11 完整上下文复查](<G:/test/repair-242/r315-tt11-context/probe.out#L1-L4>)：将局部 A/B 中的 `to`、`ro` 素材固定后，原工程 Main2 的 `to→ro→ke` 范围得到 3 候选、2 条可达且已选 VC，`ke` 固定。新增显式 `--replace-existing-vc` 试写仅接受精确双端素材、新目标文件并要求原有已验证 VC 对保持不变。但 [实际试写](<G:/test/repair-242/r316-tt11-replacement/repair.out#L250>) 被 Model 有向图拒绝：已有连接会分叉或反向。未保存候选、原件哈希未变，没有完整工程音高改善证据。下一步核对局部交换后残留的旧路径，按同一 Model 事务重建受影响的两个衔接，不绕过有向图守卫。该诊断写入分支当前未通过真实工程验收，未部署。

- [tt11 路由保护定位](<G:/test/repair-242/r318-hop-evidence/summary.json>)：在副本试用 Model 现有自动整路事务，而非保留旧 VC 的手工换料 writer；[试写被拒绝](<G:/test/repair-242/r317-tt11-auto-route/repair.out#L247>)，因为 `to→ro→ke` 属于 17 成员的同一虚拟链，里面有一条三点局部音高曲线。新增只读 hop 端点报告确认该曲线在链末两成员 `note_55921587… → note_26b5c874…`，并非待换素材的两处衔接。后续需要有边界的路由局部替换并保留该曲线与非目标成员，不能用授权整体丢弃控制来过门禁。原 tt11 SHA 不变，未保存新副本或部署。

- [tt11 局部路由试写](<G:/test/repair-242/r319-suffix/repair.out#L247>)：在独立草稿中把链首两条边交给现有自动事务，准备在通过后接回原有后缀和三点音高曲线。事务在删除旧辅助 VC 前触发 `authored/ambiguous ownership` 守卫，未保存；截链试验已撤回。下一步要逐个检查这两个旧 VC 的 part、来源和控制点，分清是持久化包装还是确有要保留的作者数据；不关闭守卫，也不以整链重建代替保全。

- [tt11 两条旧 VC 的归属证据](<G:/test/repair-242/r320-vc-ownership/summary.json>)：`o_r`、`o_k` 均为独占单音、无 parts 的物理片段，来源标记 `native-auto-cvvc-full-syllable-v2`，有类型化转接与目标锁定；均无手调标记、句柄和控制点，但两个 contour 都有 `hasManualTarget`。因此不是 clip/part 包装不明，而是保守清理门禁不允许丢弃现有目标样本。`hasManualTarget` 不证明这些样本由用户手写，反过来也不能只凭自动 provenance 证明它们可删；须核对已保存目标与原路由的关系，或在局部替换时明确保留并重映射这些目标。只读报告已构建复跑，原工程 SHA 不变。

- [tt11 旧 VC 的全部目标样本复查](<G:/test/repair-242/r321-vc-target/verified.json>)：`o_r` 的 17 点、`o_k` 的 20 点均恰为 0c 占位；VC 自有目标为 69/81，而解析后的共享目标在取样位置分别约为 69.970/80.887，说明占位曲线不等于实际共享线。刚自动生成的 [新 `o_r`](<G:/test/repair-242/r321-vc-target/generated.json>) 亦为 12/12 点零偏移，支持精确辨别自动占位，不支持放宽所有 `hasManualTarget`。本轮未改写工程；后续应把零占位、独占自动来源、无作者标记、受影响路由范围及作者 hop 保全一起作为前置门禁。

- [tt11 零占位保护试写](<G:/test/repair-242/r323-receiver-guard/repair.out#L245-L247>)：仅在独立草稿内识别两条自动生成、独占、无编辑且所有目标样本为 0c 的 VC；现有 Model 的清理与拼接约束未关闭。试写越过此前的旧桥占位拒绝，随后命中 `a_k→ka` 的完整辅音保护（组 `virtual_a54cfa12…`），并非待换的 `to→ro→ke`。错误现在输出精确组/VC/接收音 ID；下一步核对该组为何落入同一批父片段校验，以及未改接收音是否被旧 V-only 契约误判。未保存候选，原 tt11 SHA 不变，未部署。

- [tt11 校验范围试验](<G:/test/repair-242/r324-exact-route/repair.out#L245-L247>)：在换料前后尝试以三端完整端点载荷指纹证明 `a_k→ka` 未改变，只有全同才不重走旧 V-only 分支；真实工程仍被原守卫拒绝，未获得等价证据，指纹豁免试验已撤回。不能据失败推断音频或时钟实质发生变化：还需逐项区分部件包装、时钟、来源、作者控制。未保存候选，原 tt11 SHA 不变，未部署。

- [tt11 实际保留路由前后证据](<G:/test/repair-242/r326-route-witness/repair.out#L304-L307>)：`a_k→ka` 位于 66.38s 附近，与 75.345s 的换料无关。三端的录音路径、音频与区段身份、绝对播放支持及源区间均不变；左右普通音的 owner ID 因父片段重分区变了。这解释了完整对象指纹不适合作为等价依据，但区间端点一致尚不证明内部时钟、交接窗及控制逐点一致。只读证据通过 `HACHI_TRACE_REPLACEMENT_ROUTE=1` 收集，外层失败保留内层诊断。原守卫仍生效，未保存候选或部署。

- [tt11 非目标路由时钟核查](<G:/test/repair-242/r327-clock-witness/repair.out#L304-L310>)：将换料前后时钟统一到绝对时间，在共同播放区间的两端及两套时钟所有内部锚点上比较。66.38s 的 `a_k` 桥自身不变；左右普通音都从 5 个锚点变为 3 个，源位置最大差分别为 1.9752ms、1.7600ms。因此不是单纯 owner ID 变化，不能豁免校验。下一步应让换料重分片时保留未选音的原非线性时钟，再验证原路由的内部映射和发音不变。试写被守卫拒绝，原件 SHA 不变，未部署。

- [tt11 保留非目标时钟验证](<G:/test/repair-242/r328-retained-clock/repair.out#L249-L255>)：只对显式局部路由替换启用保留时钟，不把未选择的同父片段音重新送进时钟规划；共享物理 owner 复用原有完整源区间切片。复跑中 `a_k→ka` 三端分别保持 5/3/5 个锚点，按两套时钟的节点检测，最大源位置差均为 0。旧 V-only 规则仍拒绝此原已存在的完整 CV 路由；待实现区分“新换接收音”与“有证据的未改完整 CV 路由”的校验，不绕过完整辅音保护。原件 SHA 不变，未保存候选、未部署。

- [tt11 完整工程局部换料成功](<G:/test/repair-242/r330-full-tt11/repair.out#L255>)：对非目标完整 CV 路由，只有三端未被选中、素材身份、绝对时钟每个锚点及两侧交接窗均相等才保留原契约。目标链首两条边由原有自动事务重建，链末 hop 曲线随原后缀复接，新源分析从 SHA 一致的已登记素材事实补齐。候选已保存、冷读并[完成整曲渲染](<G:/test/repair-242/r330-full-tt11/tt11-candidate.wav>)。冷读为 603 条真实且包含 VC、60 条物理连续、0 缺桥，1016 普通音均绑定。尚未用相同目标复测完整工程 75.345s 局部音准和其他区段不变量，不能将两音试验的改善视为已移植到整曲。原工程 SHA 不变，未部署。

- [tt11 完整工程换料复测](<G:/test/repair-242/r331-tt11-proof/comparison.json>)：用同一构建、相同谱面锚定、相同 Main2 隔离区间渲染原工程与候选。75.345s 的 `to` 同时可测 11 帧平均绝对偏差 47.84→15.39c，可测帧 13→21，确认两音试验的改善在完整工程中重现。[默认整曲 PCM 差分](<G:/test/repair-242/r331-tt11-proof/changed-wav-seconds.json>) 仅在 75.214833–77.240125s 有变化，范围外逐样本一致；范围内还含同一路由后续音，不能说只改动两音 PCM。仍是局部音准证据，非整曲听感通过；原工程不变、未部署。

- [tt11 完整换料版逐轨审计](<G:/test/repair-242/r332-tt11-lane/audit.out#L12-L24>)：917 个音，周期法平均绝对偏差 20.97c、31/914 超过 50c；FCPE 平均 163.98c，两法 744 音一致。Main1 `hi`@201.8966 是两法同向偏高的下一处疑点（+194.3/+173.9c），不是从单法极值直接挑。其独立谱面锚定请求在有声帧为 MIDI 64，素材起段记录 MIDI 67.7 后回落。用 270–410Hz 局部周期分析，[共同可测 5 帧](<G:/test/repair-242/r333-main1-outlier/comparison.json>)在默认整轨／锚定隔离分别为绝对偏差均值 79.51/87.41c；样本少且渲染范围不同，不能据此判断锚定恶化，但该对照未证明只改目标足够。下一步在同范围、同目标下比较实际换料，避免将估计器之间的一致误当源 F0 已正确。

- [Main1 四音换料对照](<G:/test/repair-242/r334-hi-material/comparison.json>)：提取 tt11 的 `hi→to→sa→ji` 原音高与时长，用同一库重选并以相同谱面锚定渲染。报告中四音保留完整辅音，[冷读](<G:/test/repair-242/r334-hi-material/audit-native-vc-routes.out#L1>) 有 3 条真实 VC、0 缺桥。`hi` 共同可测仅 3 帧，绝对偏差均值 181.67→8.02c；各版分别有 9/11 个可测帧。仅是小样本局部证据，不能证明问题已修复，不能直接套入整曲。尚未写入完整 tt11，也未部署。

- [Main1 完整上下文探测](<G:/test/repair-242/r335-hi-context/search.out#L457>)：四音试验原 `to` 无法接完整工程的固定 `sa`；固定新 `hi` 后，224 个 `to` 中严格回放仅 1 个可用。但[试写](<G:/test/repair-242/r335-hi-context/write.out#L248>)被作者曲线保护拒绝：`hi→to` 三成员组已有三点整组曲线，`sa` 起的 12 成员组还有三条三点 hop 曲线。[受影响路由的精确身份](<G:/test/repair-242/r335-hi-context/affected-routes.json>)。不能套用 Main2 的无作者前缀替换，需先做同一曲线、仅换 `hi` 的完整工程对照，或证明能精确保全控制。未保存候选、未部署。

- [Main1 `hi` 同范围锚定对照](<G:/test/repair-242/r336-hi-pitch-ownership/comparison.json>)：同一候选、201.72–202.30s、同一轨，默认请求在 `hi` 有声段约 MIDI 63.993–65.182，锚定请求全部为 64。按 270–410Hz 局部周期、同一门槛计算，共同可测 8 帧，默认／锚定平均绝对偏差 82.50／81.81c。该样本不支持仅靠改目标线解决 `hi`，不能把三点组曲线直接当作跑调根因，后续优先保留曲线再做换料。此轮只读，未部署。

- [Main1 单音保留路由试写](<G:/test/repair-242/r339-hi-retained/write.out#L250>)：独立换料 writer 本来会在有 retained VC 的组无条件打开 automaticPitch（[旧/新序列化对照](<G:/test/repair-242/r338-hi-payload/write.out#L253-L274>)）。已有显式整组曲线时保留原模式，诊断写入要求全部组的序列化 payload 与原工程等价、无待分析、VC 和覆盖不退，随后冷读。只换 Main1 `hi` 后保有 603 真 VC／0 缺桥，完整 CV 几何审计与整曲渲染成功。[同范围逐帧 PCM](<G:/test/repair-242/r339-hi-retained/comparison.json>) 共同清晰的 3 帧 182.07→27.20c，可测帧 8→6，仍不足以说整段或整曲通过。Picker 专项 exit 4，候选和安装基线均为同样的既有 manual-author-split 断言，未部署。

- [Main1 单音换料的全曲复核](<G:/test/repair-242/r340-hi-audit/audit.out#L12-L24>)：在 Main2 已换料的候选上再换 `hi`，逐轨周期法平均绝对偏差 20.97→20.80c，超 50c 为 31/914→30/913。由于可测数少 1，不能把计数下降单独视为改善；音准依据仍是同范围局部 A/B 和听感。[整曲 PCM 差分](<G:/test/repair-242/r340-hi-audit/changed-wav-seconds.json>) 进一步确认本次换料只在 201.770896–201.998938s 内影响输出，范围外逐样本相同。[当前构建 21 项回归](<G:/test/repair-242/r340-hi-audit/matrix/matrix.json>) 全过（`6E0C8AC6…`），原 tt11 与沈阳原谱 SHA 均不变，未部署。

- [Main1 `sa`@202.241 的逐段复查](<G:/test/repair-242/r341-sa/isolated-confidence.json>)：整轨报告的高偏差没有在隔离 PCM 里得到可靠复现；远离交接的音身只有 1 个原始 FCPE 读数（+1288.3c，置信度 0.069），周期法未检出。结论为音高证据不足，不判通过也不据此换料。隔离审计现在分列高置信与原始 FCPE，保留低置信帧及原始一致性，空结果显示为未测得；已跑脚本自测及该真实片段复核。未写工程、未部署。

- [tt11 Main1／Main3 高置信排序](<G:/test/repair-242/r342-main-confidence/ranked.json>)：以已导出的独立声部 PCM 重跑 FCPE，只纳入音符 20–80% 窗内至少 4 帧置信度 ≥.65 的音。Main1 合格 236、Main3 合格 85；其余不计为通过。各轨前 12 个候选再用无谱面先验的宽频周期法[逐帧交叉复核](<G:/test/repair-242/r342-main-confidence/pcm-confirmation.json>)。Main3 `o`@175.345 共同 4 帧，双法中位 −59.5／−61.2c；Main1 `su`@113.966 共同 5 帧，中位 −47.8／−58.9c。相比单法的整轨极值，这两处有更一致的偏低证据，仍需用短区间检查源、VC 与目标线后再改。未写工程或部署。

- [tt11 两处偏低的同范围 A/B](<G:/test/repair-242/r343-matched-pitch/comparison.json>)：保持工程、素材、轨道与渲染范围相同，仅锚定普通音的有声目标。Main3 `o` 默认目标中位 −12.79c、范围 −57.68…+52.21c；Main1 `su` 默认目标中位 +7.18c、范围 −60.47…+74.99c；两者锚定后均为 0c。宽频周期法在共同可测的 12／13 帧上平均绝对偏差分别为 64.01→45.64c、48.75→25.92c；[高置信 FCPE 同时间帧](<G:/test/repair-242/r343-matched-pitch/fcpe-matched.json>)（5／7 帧）分别为 43.73→16.11c、54.02→17.79c。两法方向一致，说明这两处受自动目标线影响，且锚定后仍有残差。仅作诊断，不将整曲锚定作为修法；四次渲染成功、候选工程 SHA 未变，无部署。

- [tt11 两音半残差对照](<G:/test/repair-242/r344-half-residual/comparison.json>)：实验开关 `HACHI_EXPRESSION_BUDGET=half-residual` 加显式音符 ID，只软衰减这两音音身的自动目标偏差，前后 25ms 平滑回到原边缘，不写工程。三版共同可测帧上，`o` 周期法绝对偏差 64.01→54.74→45.64c、FCPE 43.73→29.61→16.11c；`su` 周期法 48.75→35.63→25.92c、FCPE 54.02→35.73→17.79c。三列为默认／半残差／全锚定。两法均复现剂量关系，但没有独立证明角色走势保真或整曲改善；默认设置不变，不部署。

- [tt11 半残差整曲核查](<G:/test/repair-242/r345-expression-check/changed-ranges.json>)：独立导出整曲，PCM 变化仅在 113.967708–114.051792s 与 175.345042–175.437229s，其余逐样本相同，输入 SHA 不变。[隔离音身走向](<G:/test/repair-242/r345-expression-check/contour.json>) 与默认结果的相关系数为 `o` 0.981/0.995、`su` 0.930/0.941（周期法/FCPE）；高置信 FCPE 在共同帧上的起伏标准差 32.25→20.08c、48.45→30.26c（全锚定为 6.69/9.14c）。这是相对默认输出的走向保留证据，不是与角色原录音对齐的保真测试，不等于听感通过。默认未改，未部署。

- [《沈阳大街》排除换气标记后的音准审计](<G:/test/repair-242/r346-shenyang-current/barrier.out#L1-L11>)：当前构建重新渲染的整曲 WAV 与零缺桥候选原 WAV 的 SHA256 完全一致（`60D5EEB1…`）。两处两法一致的 +535/+559c 异常（15.600s、57.870s）实际是无素材的 `br`，不是待唱音；整曲审计复用选材规划器的非演唱标记判定。剔除后 511 音，FCPE 9.31c，周期法 18.76c，超过 50c 为 9/508；这是统计归属修正，不是音频改善。当前两法一致的歌唱疑点包含 110.520s（−61.7/−60.9c），另有多处估计冲突待隔离。输入未写、未部署。

- [《沈阳大街》110.520s `ya` 同范围 A/B](<G:/test/repair-242/r347-ya/comparison.json>)：精确锁定第二条同名轨，保持素材、时钟、范围相同。MIDI 70 的音身默认请求中位 −26.26c，锚定后 0c；共同帧上周期法绝对均差 60.06→49.72c（9 帧），高置信 FCPE 61.74→34.14c（5 帧）。两个估计均有残差，优先查声学基频/交接和同库换材，不把目标锚定当成修复。候选 SHA 不变，未部署。

- [《沈阳大街》`he→ya→ma` 重生成对照](<G:/test/repair-242/r348-ya-material/comparison.json>)：按现有谱面时长与 MIDI 重生成，三音保留完整辅音、两条真实 VC、无缺桥。但自动选材给三个音都选回完全相同的 WAV 与区段，故不是换料 A/B。`ya` 的 19 帧锚定对照，周期绝对均差 57.24／57.30c，偏差中位均 −50.01c；复现局部问题，下一步需显式固定不同 `ya` 区段并校验双侧 VC，不能把重新运行默认排名当作换料。整曲候选未写入、未部署。

- [沈阳 `ya` 精确替代源搜索](<G:/test/repair-242/r349-ya-alternatives/probe.out#L59>)：固定前后端点，25 个 `ya` 区段中 15 个通过完整局部回放（含原区段，即 14 个替代区段）。三种不同素材放回完整候选均得到 3 条已选桥，但 [实际试写](<G:/test/repair-242/r349-ya-alternatives/trial-1.out#L251>) 全被既有曲线路由保护拒绝；没有生成新工程，不把局部规划当成可写证明。下一步优先在三音诊断副本中试新素材并做同目标 PCM 对照，只有获益才继续处理完整工程的曲线保全。零缺桥候选输入 SHA 未变，未部署。

- [沈阳 `ya` 真换料的同目标局部复测](<G:/test/repair-242/r350-ya-local/comparison.json>)：使用生成器现有的滑音前检查点，不删除主工程作者控制；诊断写入复用既有严格零占位验证扩展到恰好五成员的链。固定 `he`/`ma` 原区段并把 `ya` 换成 `p_dsc_34f6e8b…`，写入通过、两处真实 VC 都保留且不裁 CV；两版用同一 MLD5 和锚定设置冷读导出。宽带周期法 19 个共同帧，绝对均差 57.27→21.96c，偏差中位 −50.01→+1.29c。仍须在保留整曲曲线的前提下复验，未写原始或整曲工程、未部署。

- [沈阳 `ya` 换料的独立确认](<G:/test/repair-242/r350-ya-local/fcpe-comparison.json>)：同锚定三音副本的 FCPE（置信度 ≥.65）共同 5 帧，平均绝对偏差 35.35→4.25c，与宽带周期法改善方向一致；两版可测 6/5 帧，不据此推全段。已查清整曲约束：[13 成员真 VC 路由](<G:/test/repair-242/r350-ya-local/full-routes.json>)中四个三点 hop，两个正好绑定 `he→ya` / `ya→ma`，不能用 Main2 的只保留后缀方式。需保留以普通音 ID 锚定的控制点、模式、边界偏移并复测求值；本轮未保存新整曲候选或部署。

- [沈阳 `ya` 保留曲线的完整工程试写](<G:/test/repair-242/r352-ya-route-delta/trial.out#L253-L262>)：在诊断草稿重建四音范围的三条 VC，把以普通音 ID 为锚的旧曲线和原组设置原样接回。完整 CV 与 309 条真实/包含 VC、543 普通音均保住，但物理连续从 2 降至 1，新缺边为 `ma` (`note_84ce029…`) → `note_2e6275a…`。最终审计拒绝发布，输入 SHA 不变。下一步是保留末端普通音及其原同源连续时钟；不能只凭桥数量或接受缺边。未部署。

- [沈阳 `ya` 完整候选冷读](<G:/test/repair-242/r353-ya-pinned-ma/audit-native-vc-routes.out#L1>)：末端 `ma` 作为精确已绑定的桥端见证，参与旧桥拆除与新桥验证，不重新分配素材，保留后继同源连续。整曲试写、冷读和[渲染](<G:/test/repair-242/r353-ya-pinned-ma/candidate.wav>)均成功，309 条真 VC、2 处物理连续、0 缺桥、543 普通音已绑定、7 个换气未绑定、几何无短 V。待同目标逐轨复测 `ya`，并核对保留曲线的实际求值。此前局部数据不等于整曲结果，输入候选未变，未部署。

- [沈阳完整候选 `ya` 同范围 PCM 复测](<G:/test/repair-242/r354-ya-proof/comparison.json>)：默认设置下，19 个共同周期帧绝对均差 66.78→28.31c，高置信 FCPE 5 帧 61.74→14.97c；锚定对照也同向（57.24→21.90c／34.14→4.99c）。实测证明局部改善带入完整工程；[整曲 PCM 差分](<G:/test/repair-242/r354-ya-proof/pcm-diff.json>) 仅在 110.393021–111.779958s，区间外逐样本一致。组摘要相同（13 成员、4 条 hop），不是曲线逐点求值证据；绝对音高和角色仍需整曲验收，未部署。

- [当前构建双工程逐轨复测与 5 项门禁](<G:/test/repair-242/r355-current-gates/gates.json>)：EXE `F5954BD8…`，两个候选输入审计前后 SHA 不变，原 tt11 与《沈阳大街》原谱仍为 `9209D0B3…`／`61869FFD…`。[沈阳](<G:/test/repair-242/r355-current-gates/shenyang/audit.out#L1-L3>) 周期法平均 18.76→18.65c、超 50c 9/508→8/508（分母相同）；[tt11](<G:/test/repair-242/r355-current-gates/tt11/audit.out#L12>) 20.80c、30/913，和上一报告一致。自动应用、换料、音高模式、MLD5 恢复、非线性时钟专项全部通过；这不是整曲音准/听感验收或部署依据。

- [当前 tt11 候选真实窗口复测](<G:/test/repair-242/r356-editor/tt11/verification.txt>)通过，包括焦点/前景线对齐、拖动与一次撤销、收藏、共享素材双视图、另存与冷读。《沈阳大街》[成功加载](<G:/test/repair-242/r356-editor/shenyang/verification.txt#L1-L6>)，但该 smoke 固定要求 tt11 的 12+12 轨和 Main1，提前退出；不能推广为沈阳 GUI 通过或推断其正常编辑失败。应按精确轨 ID 和实际参考配对单独验证。两工程哈希检查未变化、未部署。

- [沈阳只读参考轨配对](<G:/test/repair-242/r357-shenyang-reference/attach.out#L1-L5>)：两个同名 Track1 使用普通谱音的时间/时长/MIDI/歌词签名唯一匹配，拒绝歧义与重复使用而非依赖轨顺序。从原件附加 3 个只读参考，冷读验证全部配对、全部不发声、调音数据保全。附加后的整曲 WAV 与未附加版 SHA 一致；[带参考候选](<G:/test/repair-242/r357-shenyang-reference/paired.hjpx>) 另存，两个输入未改变。真实编辑交互仍需项目专用测试，未部署。

- [《沈阳大街》真实窗口专项](<G:/test/repair-242/r359-shenyang-window/verification/verification.txt>)：复用真实 Main 测试，显式传 `HACHI_DELIVERABLE_SMOKE_TRACK_ID` / `HACHI_DELIVERABLE_SMOKE_NOTE_ID` 消除同名轨歧义，收藏放至工程实际空调音轨而非硬编码 Track1。全部断言通过：`ya` 音身 18 帧前景线与渲染请求最大差 0.00c，锚点与漂移一次撤销、收藏另放并一次撤销、共享素材双视图、冷读配对均通过。候选哈希不变；实际鼠标手感、整曲音准与部署未验收。

- [USTX 导入排序去重](<G:/test/repair-242/r370-ustx-order/>)：按部件读取及合并轨道时，已顺序排列的音符不再排序，乱序仍稳定排序；删除建立两种轨道视图之间的重复排序。导入、音高角点专项均通过；用《沈阳大街》原件重新配对三个只读参考轨，调音载荷冷读不变，整曲导出与既有带参考候选 SHA 一致。原件 SHA 不变；未做导入计时，不称端到端提速，未部署。

- [实际谱面导入计时](<G:/test/repair-242/r371-import-profile/shenyang.out#L1-L6>)：`--profile-native-score-import` 串行复用 Model 导入，《沈阳大街》550 个谱音、3 轨，首次 82.75ms，后四次 81.86–87.19ms、中位 83.91ms。[两音 UST 测试件](<G:/test/repair-242/r371-import-profile/legacy-ust.out#L1-L6>) 验证传统路径；不可与真实 USTX 性能直接比较。tt11 历史快照的外部路径当前不存在，未以工程或局部重建替代原谱测量。该计时不含界面、选材与渲染，无旧构建同范围对照，未证明提速。输入哈希不变，未部署。

- [《沈阳大街》导入交错对照](<G:/test/repair-242/r372-import-abba/>)：相同原谱和计时器，含排序去重与原排序两版各四个进程、每进程五次导入，轨数／音数／警告数一致，原谱哈希不变。后四次中位数在各进程间：基线 80.16–84.34ms，试验 81.46–83.07ms；未测得稳定端到端收益，本轮保留原排序行为，测量入口仍保留。未部署。

- [原生导入基线序列化](<G:/test/repair-242/r373-import-layout/profile-native-score-import.out#L1-L6>)：原来仅为取源谱 Tempo/_tempos 还重复生成和序列化整轨布局。改用同一 trackState 一次计算，布局仍按目标工程，基线速度仍取原谱。USTX 导入与音高角点专项、实际沈阳参考配对冷读通过；后一批导入中位 77.82ms（单进程，不作为稳定前后提速证明）。原谱 SHA 未变，未部署。

- [跨速度表追加导入回归](<G:/test/repair-242/r374-import-baseline/corners/ustx-pitch-corners-80dd749deb5a4ec085bc4cd8d7efd28e/verification.txt#L11-L12>)：将 125 BPM 原谱追加到有不同 BPM 及变速点的目标工程，验证新的一次序列化与旧两次序列化的基线 JSON 完全相等，且原谱时间轴和目标布局确实不同。通过，没有改写两份交付工程或部署。

- [构建 0416FDC1 双工程冷读与渲染对照](<G:/test/repair-242/r376-release-parity/parity.json>)：实际重新导出两首均与各自候选 PCM 逐字节一致、工程 SHA 不变。tt11 603 真 VC／60 连续／0 缺桥、1016 普通绑定；沈阳 309 真 VC／2 连续／0 缺桥、543 普通绑定，另 7 换气标记不计入缺音。两首几何短 V 均为 0，但自有元音贡献偏短各有 1／2 音。此证据不替代整曲音准和听感，未部署。
- [重叠音高线回归](<G:/test/repair-242/r377-overlap/green.out#L1-L2>)：早起长音跨过两个短音接缝的反例在旧版复现；反向扫描改用前缀最大结束时间，避免误连，去掉长音的对照仍能连接。两工程整曲 WAV 均与 r376 相同，候选 SHA 不变。

- [最新构建 tt11 真实窗口](<G:/test/repair-242/r379-final-window/tt11/verification.txt>)及[《沈阳大街》真实窗口](<G:/test/repair-242/r379-final-window/shenyang/verification.txt>)均通过，含拖动与撤销、参考只读/冷读、收藏和共享素材双视图；每首焦点音的 21／18 个测点与渲染请求最大差均为 0.00c（报告精度），但不是 PCM 或听感证明。候选输入 SHA 不变。

- [两工程短元音贡献的隔离复核](<G:/test/repair-242/r380-vowel-audit/vowel-pcm.json>)：tt11 Main1 `shi`@56.983s 自身占优段 15/17.24ms；沈阳同一原库区段的两个 `u`@65.955/133.200s 各 2.5/12ms。隔离轨 PCM 在名义音符区间 RMS 分别约 −24.7、−16.0、−15.9 dBFS，中间有可检出的周期成分，不是全静音；但 48ms 周期窗口可含相邻发音，不能证明是该音自身元音或清晰度通过。保存试听与逐帧数据，不据 RMS 放行，工程未改。

- [沈阳两次 `u→wa` 的物理交接对照](<G:/test/repair-242/r380-vowel-audit/u-route-geometry.json>)：两处复用同一 `u`／VC／`wa` 的录音区间。名义 `u` 均为 60ms，实际 `u→VC` 交接从音符起点开始，仅 5.2ms；从 +5.2ms 起完整 `wa` 起音与 VC 交接直至 `u` 末端，且几何审计中自身元音占优仅 2.5ms。应作为重复的交接预算问题继续验证，优先同库筛更短且完整的右侧 C/真 VC，不靠切 C、重标静音或把混合 PCM 的周期值当作 `u` 单源 F0。本轮只读，未部署。

- [沈阳两处 `u→wa` 同库替代筛查](<G:/test/repair-242/r381-wa-alternatives/ranked.json>)：固定 `u` 与 `wa` 后继，按真实 VC 回放分别 74／78 个，均有同一组 6 个通过（含当前 `wa`）。最短完整源辅音区段为 `1089_1003_01_01_002_4.wav` 的 `p_dsc_8a21448b…`，20.177ms，现用区段 54.8ms。该差值是源标注，不能据此断定目标域自身元音已达 12ms。下一步固定此候选、在副本保全相邻连接和曲线后复查完整 C、`u` 自身贡献与 PCM。两个探针 exit 0，候选哈希未变，无部署。

## 3. 已知陷阱（踩过，别再踩）

1. **24-bit WAV 不能按 int16 读。** 曾因此得出"渲染削波、峰值 1.0"的错误结论。正确峰值：隔离导出 0.6215、
   整曲 1.0 但满刻度仅 8 个样本。解码模板见 `r260-isolated/measure2.py`。
2. **整曲混音不能用于逐音音准判定。** 同一音 `a`@198.276 隔离实测 −45.6c、混音读成 −263.1c（差 217c），
   是被其他声部污染。逐音必须用单轨隔离。
3. **测"相对目标的偏差"时搜索带必须锚定谱面 ±3 半音。** 宽频带会让估计器锁到高八度（曾读出 +1154c）。
4. **准备请求不是实际 PCM。** 已复算 `te`@146.379 的 4/7 帧差：批量审计先排除起音（该音前 30%），原手工统计从 20% 起。用相同窗口和上中位数，单音数据精确得到 4 帧、−91.4009c，不是帧归属错误。
5. **收紧 `shortNoteBodySlowLimit` 会让两工程都变差。** 从 `.30` 试到 `.10`：tt11 主体 >50c 11→69、
   >100c 0→20、起音>200c 121→246。`.30` 是调出来的，不要"想当然收紧"。
6. **不要改 `NativeBodyPitchCalibration` 的校准中心。** 改为以谱面为中心会触发 7 条既有契约断言，
   那是有效契约（校准以素材自身音高为中心），不是测试过时。

## 4. 仍未完成

- **听感验收未做。** 上面所有数字都是测量，不能替代与 dev-1／Melodyne 的对照试听。
- **性能未达标（已实测，非估计）。** 交付工程的音高编辑预览 **p95 185–186ms**，
  `--profile-native-pitch-editing … --check-budget` 的 `preview_p95_under_100ms` 断言**不通过**（该命令因此 exit 4，
  是断言失败不是崩溃）。稳态分解：`down ≈10.7ms`、`commit ≈25.5ms`、`notify ≈31ms` 合计约 **67ms**；
  `HACHI_UI_CHANGE_TRACE` 显示每次重建里 **整工程深拷贝 13.9–22.5ms**、`forced seams` 最多约 21ms、
  `clip parts` 展开 8–11ms。这些旧计时与预览 p95 并非同一帧的互斥分段，不能相减归因于绘制。
  [重叠修复后的当前构建复测](<G:/test/repair-242/r378-post-overlap/timed/pitch-edit-profile.json>)：tt11 p95 123.4／84.0／158.9ms，只有连接锚点通过 100ms 门槛；[独立全量曲线对照](<G:/test/repair-242/r378-post-overlap/oracle/verification.txt>)通过，候选哈希不变。
  [不重叠显式音高窗游标](<G:/test/repair-242/r369-window-sweep/timed/pitch-edit-profile.json>)：按时间单向遍历；窗口部分重叠时保留原路由顺序。真实窗 p95 111.1／85.1／128.6ms，仍仅连接锚点达标；[全量曲线对照](<G:/test/repair-242/r369-window-sweep/oracle/verification.txt>)通过，两首完整 WAV 逐字节一致，输入不变。直线较上一轮基线两次更低，但未重复，暂不定量承诺收益。
  [同环境 ABBA 复测](<G:/test/repair-242/r368-paired-perf/>)：撤回上一轮两项试验后重新构建，使用同一候选、Direct2D、每版两次交错测试。基线 p95 范围 113.1–115.6／83.4–88.2／140.0–157.0ms；试验版 112.5–124.5／81.9–90.6／140.5–149.4ms。范围重叠，试验未显示稳定收益，保留撤回状态；四次都只有连接锚点达标，输入哈希不变。
  [避免已排序轮廓排序及非裁切线复制](<G:/test/repair-242/r367-projection/timed/pitch-edit-profile.json>)：p95 135.3／76.4／143.1ms；普通锚点及直线本轮比上轮慢，未证实改动带来净收益，需同环境重复比较，不当作达标。[全量曲线对照](<G:/test/repair-242/r367-projection/oracle/verification.txt>)通过，两工程完整 WAV 与旧候选逐字节一致、输入哈希不变。未部署。
  [共享音高点排序复测](<G:/test/repair-242/r366-point-order/timed/pitch-edit-profile.json>)：按索引引用排序，已排序不调用稳定排序，原地折叠完全相同的点并保留最后所有者。同 X 的不同点顺序不变。真实窗口 p95 101.6／76.3／126.7ms，后两轮连接锚点均低于 100ms，其余仍不达标；[全量曲线对照](<G:/test/repair-242/r366-point-order/oracle/verification.txt>)通过，两首完整 WAV 逐字节一致、输入工程哈希不变。
  [逐音句柄索引复测](<G:/test/repair-242/r365-handle-index/timed/pitch-edit-profile.json>)：同一排序去重后的控制点按所有者一次分桶，去掉音符数×整句点数重复扫描。真实窗口 p95 127.7／91.3／147.3ms，连接锚点首轮达标，普通锚点与直线仍超预算。[全量曲线对照](<G:/test/repair-242/r365-handle-index/oracle/verification.txt>)通过，包括句柄、可见区、单次提交和撤销。未部署。
  [虚拟组交接窗扫描复测](<G:/test/repair-242/r364-pitch-window/timed/pitch-edit-profile.json>)：预先筛出有显式窗的成员，保留原顺序优先权；绘制范围复用端点索引。p95 145.8／114.9／166.9ms，连接锚点单次实测下降，其余近似持平，三个仍超预算。可见区对照通过，两首重新渲染均与各自上一候选逐字节一致、输入哈希不变。
  [虚拟组音高归属扫描](<G:/test/repair-242/r363-owner-sweep/timed/pitch-edit-profile.json>)：复用路由端点索引；顺序且不重叠的谱面音身按递增游标查找，其余保留原优先级和贡献判定。真实窗口 p95 为 144.2／122.8／167.9ms，仍超预算；[可见区全量对照](<G:/test/repair-242/r363-owner-sweep/oracle/verification.txt>) passed，两个完整候选重新渲染 WAV 与各自旧候选逐字节一致，未部署。
  [共享覆盖器减少临时分配](<G:/test/repair-242/r362-overlay/timed/pitch-edit-profile.json>)：只有缺少基础成员才建立全轨端点表，影响 ID 使用非拥有视图。真实窗口 p95 161.3／124.6／191.6ms，均超预算，相较前轮有升有降，不能宣称整体提速；音高模式专项和[可见区对全量曲线的验证](<G:/test/repair-242/r362-overlay/oracle/verification.txt>)均通过。
  [虚拟连接预览复用复测](<G:/test/repair-242/r361-preview-reuse/timed/pitch-edit-profile.json>)：仅编辑互不共享成员的虚拟组曲线时，未编辑组直接复用已提交的音高线。真实窗口 p95 为 154.9／131.5／178.4ms；连接锚点较上一轮单次实测 183.2ms 缩短，但三项仍超预算。[全量曲线对照](<G:/test/repair-242/r361-preview-reuse/oracle/verification.txt>)独立运行，通过可见区一致性、单次提交和一次撤销等断言；不可把带全量对照的耗时当作日常预览耗时。
  [当前 tt11 候选 Direct2D 同帧实测](<G:/test/repair-242/r360-edit-profile/tt11/pitch-edit-profile.json>)：锚点／连接锚点／直线 p95 为 157.0／183.2／182.6ms，三个超预算。各自最慢帧，基础共享音高解析 41.5／46.2／42.7ms，虚拟覆盖 70.7／84.8／92.0ms，均计入 paint CPU，而非另加。先定位这两步为何重复求值；不将纹理、缩略图、声卡或线程数量当作已证根因。输入候选不变。
  **陷阱：剖析里务必区分首次与后续**——缩略图构建首帧 22.8ms、之后仅 0.37–0.94ms，
  把冷开销当稳态热点会得出错误结论（本会话曾因此误判两轮）。
  另：v43 记录的 61.4/78.0/77.8ms 是在**已丢失**的 12 轨 `G:\test\repair-241` 工程上测得，与当前 24 轨交付工程不可直接比较。
- **全源码扫描（目标第三项）尚未开始。**
- `--audit-native-prepared-pitch-all` 的帧数差（陷阱 4）待查。
- 回归套件原脚本 `G:\hjm-perf215\run-fit-regressions.ps1` **已丢失**（该目录整体不在，G: 空间也从约 5GiB
  变为 29.5GiB，非本会话所为）。改用 [重建运行器](<G:/test/repair-242/r267-parity/run-matrix.ps1>)：
  直接调用 21 个 `--smoke-*`，当前 21/21。这不是原套件，原脚本可能带额外参数/分组。

## 5. 改动后的验证顺序（照做，别跳）

1. 构建（`--parallel 1`）。
2. `--smoke-main-deliverable-window <tt11.hjpx> <OUT>` → exit 0（真实窗口专项）。
3. `G:/test/repair-242/r267-parity/run-matrix.ps1`（需把输出目录改到本轮工作目录）→ 21/21。
4. `--render-project <tt11.hjpx> OUT.wav`，与上一发布 WAV 比对：
   若改动**不应**影响音频，必须逐字节相同；若不同，必须能解释是哪个有意的行为变更。
5. `--audit-native-vc-routes` 确认 `realVC` / `unbridged` 未退化。
6. 部署：`D:\hjm\perf215\deploy-dev.ps1 -BuiltExe <EXE> -ReceiptDirectory <OUT>`，
   随后核对两处安装的哈希等于构建产物。

## 6. 已丢失的外部验证资产（务必知道）

本会话开始时还能用、现在**已不存在**的两组资产：

- `G:\hjm-perf215\run-fit-regressions.ps1`（含整个目录）——原 21 项矩阵入口。替代：`G:/test/repair-242/r267-parity/run-matrix.ps1`。
- `G:\test\repair-241\`（含 `full-junction-ranking/tt11_241_CharacterPreserved_CVVC_MLD5.hjpx`）——241 基线对照工程、
  `--profile-native-pitch-editing` 的固定对照、真实窗口专项的 241 oracle。**现在 `G:\test` 下只剩 `repair-242`。**

后果：任何"与 241 对比"的结论都无法复现；若某个验证流程引用 241 工程，须改用交付工程自比或重建对照。
G: 可用空间也由约 5 GiB 变为 29.5 GiB，说明有大量内容被外部清理，**这些删除不是本会话所为**。

## 7. 未改动的受保护对象

- 交付工程 `G:/test/repair-242/r106-hamo/tt11.hjpx`，SHA256 `9209D0B34B2E4E21BFEF86A3ED217D223739C1B2C8533108411DD9D3573E6BDB`（全程未被任何测试修改）。
- 用户提供的只读原谱 `G:/test/repair-242/r227-shenyang/shenyang.ustx`，SHA256 `61869ffd…`（与附件逐字节一致）。
- 素材库 `D:/hjm/perf215/library`、收据与审计证据 JSON 一律只读。

## 8. 2026-11-24 参考+调音轨重构：导入落在可编辑调音轨

依据 [Melodyne 5 操作模型审计](<melodyne-operational-audit.md>)，改掉"导入后变只读参考轨 + 追加空调音轨"这套模型。
**这不是 UI 打磨，是模型错误**：导入后没有任何可选、可听的音；点灰色参考音只会在调音轨造出一个无素材的静音音符，
N 个音要点 N 次；并且 `referenceTrackId` 同时被音频参考配对和乐谱配对写入。

### 8.1 新的三个对象

| 对象 | 是什么 | 存放 | 可编辑 | 发声 | 可点 |
|---|---|---|---|---|---|
| 工作轨 | 每个声部唯一拥有音符与素材的轨 | `TrackData`(compose) | 是，全部工具 | 是 | 是 |
| 参考分数 | 每个音符的来源值（Melodyne 的 "intended note"） | `NoteData::scoreBaseline` | 只能经"还原原始"改 | 否 | 否 |
| 参考角色 | Melodyne 的灰块状态 | `TrackData::referenceOnly` + 配对 `referenceTrackId` | 纯 Model 角色交换、配对方向、撤销／冷读和组件级异步双击已验证 | 是（按工作轨） | 声卡／人耳验收未知 |

规则：**工作轨是唯一可编辑对象**；分数是**值而不是轨**，由 snap/量化/比较/还原读取，
绝不读另一条轨；灰色参考轨保留为**只画不点**的方向参照（旧工程仍然如此显示）。

### 8.2 具体改动

- `ProjectModel.h/.cpp`：新增 `ScoreBaseline{valid,midi,startSeconds,durationSeconds,label,kind}`
  与 `NoteData::scoreBaseline`（仅 valid 时序列化 `scoreBaseline*` 属性）；
  新增 `captureScoreBaseline(trackId)`（幂等、**不入 undo、不改 revision**，因为来源不是音乐）
  与 `restoreNotesToScoreBaseline(noteIds, error)`（"还原原始"，一次撤销）。
- `MainComponent.cpp`：`createScoreReferenceLayersForImport` 与 `createTuningNoteFromReference` **删除**；
  `focusImportedTuning` → `focusImportedLane`；`layerNewNativeScoreTracks` 改为
  `captureScoreBaseline` + 聚焦导入轨本身；同步与异步导入两条路径都改；
  `import.autoMaterialPrompt` 默认改为 **true**（工作轨现在总有音符可作用），仍是"排队打开选择器、不提交"。
- `PianoRollComponent.cpp/.h`：`rebuildNoteHits` 不再把灰块塞进命中表；两处"点灰块就造音符"的分支与
  `onReferenceNoteClicked` 回调删除；`NoteHit::scoreReference` 字段删除；
  新增 `drawIntendedNoteFrames`（只画、来自 `scoreBaseline`，可经 `setShowIntendedNotes` 关掉）；
  `drawScoreReferenceGhosts` 保留，仅供旧工程的灰块显示。

### 8.3 验证

- 新增 `--smoke-score-baseline`（23 项）：导入只有 **1 条可编辑轨**、无空轨；每个导入音都带基线；
  采集不入 undo、不改 revision、二次采集为 0；改音高后基线不变；"还原原始"一次撤销且 undo 回得去；
  手画音无基线且被拒绝还原；冷读后 3 个音基线全部保留。
- `--smoke-reference-tuning-layers` 只改 1 条断言（灰块**不在命中表**），其余旧灰块读取路径仍通过。
- `--smoke-main-auto-material-ui`：默认导入与异步导入改为断言"落在一条可编辑轨且有基线"；
  真实 USTX 导入断言改为与输入无关（`references==0 && lanes>=1 && notes>0 && withBaseline==notes`）。
- `--smoke-main-deliverable-window` 改为两种轨拓扑都接受（旧工程 1:1 灰块配对 / 新工程无灰块），
  Chorus1 与 199.31s 锚点仅在工程确实有时生效，无空调音轨时收藏放置显式记为 skip。
- 结果：**21/21 矩阵**、`--smoke-score-baseline`、`--smoke-reference-tuning-layers`、
  `--smoke-native-note-clicks`、`--smoke-main-auto-material-ui`、`--smoke-native-context-views` 全 exit 0；
  两工程真实窗口专项 **tt11=0、shenyang=0**。
- **行为不变的证据**：`--audit-native-vc-routes` 与 `--audit-native-articulation` 与重构前逐项相同
  （tt11 `603/603/60/0`、`bound=1016 missing=0`；shenyang `309/309/2/0`、`bound=543 missing=7`）。
  构建 `83512C8A…`。

### 8.4 有意没做（连同理由）

- **Main 工具双击=校正音准**（审计 #6）：双击在现版本已绑定"对齐辅音前量到网格"（`alignNotePreutteranceToGrid`），
  且有既有断言。改手势会同时改变一个已发布行为，风险大于收益，留给单独一轮。
- **音符分离工具 + 软/硬分离类型**（#7）现已有限实现并验证：F6/F6 子工具、相邻边界 soft↔hard、provenance、撤销／冷读；颤音分割、拖动分割线、多选仍未做。
- **参考音高 A4**（#9）已持久化并接入 MLD5/LLSM2；通用音高轴及其余 legacy backend 仍保留 440 Hz。
- **时间/淡化等工具词汇**（#8）、**多轨同时可编辑**（#11）：仍未做。
- **删掉 `scoreReferenceOnly` 概念**：保留为**只读方向的旧工程读取路径**（不再由任何 UI 或导入创建），
  这样已交付的 tt11/shenyang 工程仍按原样显示灰块。新一轮导入不会再产生该轨。
- **旧工程自动迁移**：不在 load 时把灰块 lane 折算成基线并删轨——那会丢掉未 materialize 的音的可见信息。
- 顺带发现（未修，需单独验证）：**运行中新建的轨存盘再冷读后 `canonicalStateFingerprint` 不相等**。
  本轮把收藏放置改成用现成空轨后绕开了它，但这是一个真实的存取往返缺口。

## 9. 跑调残余（2026-11-24）：按"可证实"标准只剩 2 音

上一轮的残余清单整体不可信，原因是判定方式本身有问题。本轮先修判定，再下结论。

### 9.1 审计加了稳定性闸门（代码改动）

`tests/ProjectPitchAudit.h` 的 `periodCents` 原来只要 ≥3 帧、periodicity ≥0.65 就返回中位数。
呼吸声起音、重叠声部、低电平尾音都会给出高周期性但滞后持续漂移的帧，于是制造出一个
看起来很确定的数字（沈阳 126.270s 的 +113.6c 就是这样来的）。
现在加闸门：**稳定帧之间的离散度 >120c 直接返回"未测得"**，JSON 记 `periodUnstableNotes`，
每音一行加 `spread=`；`worstNotes` 上限 40→200（按绝对值排序时，真正该处理的 50–60c 音
会被 FCPE 上千音分的条目挤出名单）。

### 9.2 闸门后的实测（构建 `83512C8A…`，21/21 矩阵通过）

| 工程 | 受审音 | 周期法可测 | 周期法均值 | **周期法 >50c** | 稳定性不足 | FCPE 均值 | FCPE >50c |
|---|---|---|---|---|---|---|---|
| tt11 | 916 | 460 | **11.33c** | **2** | 453 | 163.78c（不可靠） | 183 |
| 沈阳 | 511 | 271 | **5.99c** | **0** | 239 | 11.89c | 15 |

对照加闸门之前（周期法均值 tt11 20.80c／沈阳 20.55c，>50c 30／15）：
**原先的"超 50c"基本都来自无稳定音高的窗口。**

### 9.3 唯一两个可证实的残余（均在 tt11）

- `55.8621s Main1 note_6e12f4a2…`：FCPE −31.4c、周期法 **−58.2c**，`agree=1`，spread 113c
- `164.1379s Hamo note_a306de70…`：周期法 **−50.5c**，spread 86c（该处 FCPE +1165.8c 不可信）

两者都只有约四分之一音（−50…−58c），**tt11 没有任何音被证实偏差超过一个半音**；
沈阳没有音被周期法测出超过 50c。

### 9.4 上一轮候选清单的处置

沈阳 126.270s／141.630s、89.640s、50.430s 与 tt11 127.931s／132.414s／129.483s／147.241s／122.759s／
175.345s 全部被闸门判为**无稳定音高**（spread 113–1602c；例如沈阳 126.270s spread=691c、
tt11 147.241s spread=925c）。宽频逐帧复核（100–1500 Hz）同样显示逐帧读数跨越数百音分、
电平仅 0.02–0.17。**这些都撤回，不再作为跑调证据，也不需要改工程。**

### 9.5 已确认修好的

- 沈阳 `ya`@110.43s：−61.7/−60.9c → **−10.4/−25.0c**（r350 换料已在交付工程内）。
- tt11 `su`@113.966 已低于阈值；`sa`@202.241 的 FCPE 1763c 而周期法未测得（r341 结论仍成立）。

### 9.6 仍未完成

- **听感验收未做**（需人耳与 dev-1／Melodyne 对照）。上面全部是测量。
- §9.2–9.5 是旧候选的筛查记录，不是组合候选的验收数据。tt11 两个残余已在[组合候选](<G:/test/repair-242/r429-persist-wo/combined.hjpx>)上局部改善：见 [Hamo `ka` 同窗 FCPE 和整曲差分](<G:/test/repair-242/r424-full-ab/comparison.json>)、[Main1 `wo` 乐句 A/B](<G:/test/repair-242/r428-wo-phrase/phrase-ab.json>)及[组合整曲逐样本差分](<G:/test/repair-242/r430-combined-parity/pcm-diff.json>)；不能推为零偏差或听感通过。
- **撤回工具范围与单位误读**：[周期估计器](<../tools/audit-isolated-output-f0.py#L37-L74>)搜索 **65–1250 Hz**，返回 **MIDI 音高**而非 Hz；不能对返回值再次做 Hz→MIDI 转换。自测包含 780 Hz 且通过。§9.4 不足以排除实际偏差。沈阳两处 `mi` 后续按轨 ID 隔离并分离素材，互补重混误差 ≤1 个 24 位最低有效位；音头后 55 ms 的约 +101c 在单素材上 FCPE 置信度约 0.105，周期法未测得，结论是该点证据不足，不是整音通过或整音跑调。见[所有者分离结果](<G:/test/repair-242/r434-mi-owners/attribution.json>)。

## 10. D/G 部署（2026-11-24，构建 `83512C8A…`）

`D:\hjm\perf215\deploy-dev.ps1 -BuiltExe <EXE> -ReceiptDirectory G:\test\repair-242\r392-deploy` 执行完毕。
两处安装都由 `40545D9D766C6F0946F54E2F666F6855608281808D9CB8DAF6B9F85774E5A68E` 更新为
`83512C8A40D4920933EDE024E19A62548DF5694EBC8EED256FC9C20627CC9DAD`，
翻译表 `98AAB33F…`；旧版已备份进收据目录。公开标识仍 `dev`、内部 tuple `0.0.0`、WCSNDM `0.0803`，**未升版本**。
收据 [deploy-receipt.json](<G:/test/repair-242/r392-deploy/deploy-receipt.json>)。

部署门禁（全部在当前二进制上实测，非沿用旧构建）：

| 门禁 | 结果 |
|---|---|
| 21 项 `--smoke-*` 矩阵 | **21/21** |
| 两工程真实窗口 `--smoke-main-deliverable-window` | tt11 **0**、shenyang **0** |
| **整曲渲染逐字节一致** | tt11 `99C3AC56…`、shenyang `00E96CDB…`（与 r385 交付 WAV 完全相同） |
| VC 路由 / 发音绑定 | tt11 `603/603/60/0`、`1016/0`；shenyang `309/309/2/0`、`543/7` |
| 部署后安装版复测 | `--smoke-score-baseline` exit 0；tt11 VC 审计 `603/603/60/0` |

**整曲逐字节一致是本轮最强的回归证据**：它证明参考＋调音轨重构与审计改动对音频输出
**零影响**——变的只是操作模型和测量方式，不是声音。

### 10.1 部署仍不代表验收通过

- **听感验收未做**：两首都没经过人耳与 dev-1／Melodyne 对照，上面全是测量。
- 残余 2 音（tt11 `55.8621s` −58.2c、`164.1379s` −50.5c）未处理，量级四分之一音。
- 重构清单 #4（参考轨可听的角色权重）、#7（音符分离工具）、#9（参考音高 A4）、
  #10（就地修检测）、#11（多轨同编）仍开放。
- 目标第三项（从头到尾扫描全项目源码）仍未开始。
- 已知未修：运行中新建的轨存盘再冷读后 `canonicalStateFingerprint` 不相等。

## 11. 目标第三项启动：全项目源码扫描（2026-11-24，构建 `FC333704…`）

第一次真正的"从头到尾"扫描，拆成两个只读子代理（UI/消息线程 与 渲染/音频线程），
要求每条发现都给 `file:line` 与调用链，并明确区分"静态阅读"与"实测"。
产出：[UI 审计](<source-audit-260-ui.md>)、[音频审计](<source-audit-260-audio.md>)。

### 11.1 整工程复制的现状（我自己复算，不引用旧数字）

| 范围 | 文件数 | `.snapshot()` 调用 |
|---|---|---|
| 全部源码 | 248 | **2547** |
| 生产代码（排除 `tests/` 与 `Main.cpp` 的 CLI） | 32 | **264** |

旧文档记的 1738/223 已过期：**这个反模式在增长**。生产侧集中在
`MainComponent.cpp` 95、`NativeAutoMaterialDiagnostics.cpp` 26、`McpServer.cpp` 19、
`MainComponentMcp.cpp` 17、`PianoRollComponent.cpp` 17。

### 11.2 本轮已修（三处，均有实测回归）

| # | 位置 | 问题 | 修法 |
|---|---|---|---|
| R1 | `AudioEngine.cpp` `getNextAudioBlock` | 每块在**音频线程**构造两个 `unordered_map` 并对每轨 `assign(numSamples)` 堆分配（512/48k 下约每秒 100 次） | 缓冲改为成员、原地清零复用；尺寸变化才重新分配 |
| R6 | 同函数 `CallbackReadLock` 失败路径 | `tryEnterRead()` 失败时缓冲已被清零 → **句中静音断音** | 重复"紧邻的上一块"（用样本位置校验连续性，跳转后绝不重放旧位置） |
| UI#3 | `MainComponent.cpp:1843` `refreshProjectControls(const ProjectData*)` | 函数**声明了复用快照参数但定义里匿名忽略**，每次编辑仍多一份整工程深拷贝 | 真的复用调用方的快照，只有未提供时才拷贝 |

UI 审计另有一条独立发现：**一次编辑通知会触发 6 份独立的整工程深拷贝**
（`MainComponent.cpp:4953`/`:1862`、`AudioEngine.cpp:2727`、`PianoRollComponent.cpp:6418`、
`TimelineComponent.cpp:245`、`TrackListComponent.cpp:114`）。UI#3 是其中一份的具体修法，其余待做。

### 11.3 验证（全部在 `FC333704…` 上实测）

- **整曲渲染逐字节一致**：tt11 `99C3AC56…`、shenyang `00E96CDB…` —— 与交付 WAV 完全相同。
  这条最关键：它证明 R1 的缓冲复用**取值不变**，R6 只影响实时播放（离线渲染走阻塞锁）。
- **21/21** 矩阵；两工程真实窗口 tt11=0、shenyang=0。
- `--smoke-score-baseline`、`--smoke-native-note-clicks`、`--smoke-main-auto-material-ui`、
  `--smoke-reference-tuning-layers` 均 exit 0（覆盖被改的 `refreshProjectControls`）。

### 11.3b 后续修复（`827DA09D…`、`119839A8…`、`E807F705…`、`8E45F5E9…`）

| # | 位置 | 问题 | 修法 |
|---|---|---|---|
| R2 | `AudioEngine.cpp` `smoothedGain` | 每样本两次**字符串键** `unordered_map` 查找 | 每 clip 解析一次指针（节点式容器地址跨 rehash 稳定；两个插入循环都已先跑完） |
| UI#6 | `PianoRollComponent.cpp` `mouseMove` | `nativeNoteTimingEnabled`（全工程扫描）排在 `bounds.contains()` **之前**，每次鼠标移动都扫 | 几何判断前置；两项都无副作用，只省工作不改选择 |
| **R7** | `AudioEngine.cpp` `writeNoteRenderFields` | 渲染/波形缓存键**漏了发声相关字段**：发音种类、`simplifiedConsonant`、`vowelSplitsExplicit`、`nativeSourceTrendTranspose`、`materialTargetPitchLocked`、源区间、Melodyne 辅音路径、两个 optional 结构的存在位。改这些字段不会换键 → **听到的是旧音频**（正确性缺陷，不是性能） | 一并写入并加键版本号 `2026112401`；明确注释哪些字段**故意不写**（id／clipPartId／scoreBaseline／material 簿记／`cvvcPhonemeCache`／分析簿记）以及理由 |
| UI#5 | `PianoRollComponent.cpp` `nativeRenderedPeaksFor` | 拖动时快照每帧重建 → 以 `&clip` 为键的哈希表全不命中，每个可见 clip 都要**遍历整个工程**找它属于哪条轨（每帧、每 clip） | 加 `clip.id → 所属轨` 表，改为只遍历该轨的 clip；判定条件不变（预览副本仍不得借用过期峰值） |
| UI#2 | `MainComponent.cpp` 30 Hz 状态定时器 | 每次 tick 为拼一句"能力警告"就 `AudioEngine::renderCapabilityWarnings(project.snapshot(), …)`：**每秒 30 次整工程深拷贝**，且与是否有编辑无关 | 按 **(revision, 默认 UTAU 输出引擎)** 缓存字符串；`applyPreferences()` 里作废，避免设置变更后留下过期警告 |
**验证**：整曲渲染仍**逐字节一致**（tt11 `99C3AC56…`、shenyang `00E96CDB…`）——说明 R2 提出来的指针解析与原逐样本查找取值完全相同；
**21/21** 矩阵；两工程真实窗口 tt11=0、shenyang=0；`--smoke-score-baseline` exit 0。UI#2 的构建为 `119839A82C75A2559BFEEC6D2D3D0F298FE0373580D795D3165F2E5621915D4B`（渲染仍逐字节一致、21/21、两窗口 0）。

**实测（`--profile-native-pitch-editing --native-peer`，单次运行）**：anchor p95 **107.5ms**、graph-anchor **76.3ms**、
track-line **131.9ms**（分解 anchor down 24.6／commit 11.4／notify 40.3）。对照 r378 基线 123.4／84.0／158.9ms，
三项都更低。**只有一次运行，方向与改动一致但不足以称稳定收益**；要重复交错测量才能定性（历史上多次出现范围重叠）。
仍只有 graph-anchor 低于 100ms 门槛，anchor 与 track-line 仍超预算。

### 11.4 审计已列出、尚未修的高价值项（下一轮候选）

- **R2** `AudioEngine.cpp` `smoothedGain`：每样本两次**字符串键**哈希查找 + 一次 `std::function` 间接调用；
  可按 clip 提前取出指针。
- **R4** 失效粒度是**整条轨**：`dependencyKey=preparationKey(*author)` 门住整轨，
  voicebank 轨还把全部 clip 折进每个 clip 的 key（`1130-1144`）→ 改一个音要重渲整轨。
- **UI#1** 六份深拷贝（见上）；**UI#2** 30 Hz 定时器为一句状态文字全量扫轨两遍；
  **UI#4** 拖动时每次重绘都 `snapshot()` + `rebuildForcedNativeSeams` + `expandProjectClipParts`；
  **UI#5** `nativeClipHashes` 以 `const ClipData*` 为键，被 #4 每帧作废 → 每帧近平方级重算；
  **UI#6** `mouseMove` 里 `nativeNoteTimingEnabled`（全工程扫）排在 `bounds.contains()` **之前**。
- **R7** 渲染 key 缺 7 个音符字段（可能错命中，中等置信）；**R9** 每次渲染 3–4 次重复全缓冲扫描。
- 两个审计都注明：**没有测量**，全部是静态阅读；`Main.cpp` 的 smoke 路径与约 480 个未分类
  `snapshot()` 站点未覆盖。

### 11.5 已知未修（沿用）

- 听感验收未做；残余 2 音（tt11 −58.2c／−50.5c）未处理。
- 重构 #4/#7/#9/#10/#11 开放。
- 运行中新建的轨存盘再冷读后 `canonicalStateFingerprint` 不相等。

### 11.3c R7 的证据补齐：新门禁 `--smoke-render-key`（构建 `C3151805…`）

上一轮我自己标注过缺口：R7 只有静态差分，没有可复现证据。本轮补上，
新增 `tests/RenderKeySmoke.h`（24 条断言），进 21 项矩阵后矩阵变为 **23 项**。

它同时锁两个方向——

**必须改变键（否则改了就听到旧音频）**：`pronunciationKind` 的 transition / breath 两种
（且两者彼此不同）、`simplifiedConsonant`、`vowelSplitsExplicit`、`nativeSourceTrendTranspose`、
`materialTargetPitchLocked`、`nativeSourceStartSeconds` / `nativeSourceEndSeconds`、
`melodyneConsonantCandidate`、`melodyneVowelNoteId`、`melodyneAttackSeconds`、`consonantMergeId`、
`nativePronunciationEdges` 存在位、`nativeTransition` 存在位。

**必须不改变键（否则无关改动会整轨重渲）**：`id`、`clipPartId`、`scoreBaseline`、
`nativeRole`/`nativeProvenance`/`nativeConfidence`、`materialAudioId`/`materialRegionId`/`materialBoundAlias`。

外加 `equal_notes_share_the_key`（同值同键，缓存才可能命中）。
写这条测试时我自己先写错一条：把 `normal` 当"相反值"去比，而 `normal` 正是默认值——已改成只比
transition / breath 并额外断言两者互不相同。

**这一层证据的性质**：测试证明"当前实现里这些字段确实进/不进键"。它不能证明"旧实现曾经
让用户听到过旧音频"（那需要构造改字段后复听的真实场景，仍未做），但可以保证这条修复不会被
悄悄改回去。

## 12. 角色走势验证（2026-11-24，构建 `C3151805…`）

目标第一项要求两工程通过"音准、VC 衔接、完整 CV、合法覆盖与**角色走势**验证"。
音准／VC／完整 CV／覆盖都有实测（§2、§9、§10）；**角色走势此前只有结构证据**（drift=1 写进工程），
没有声学测量。本轮补上。

方法：用既有诊断开关 `HACHI_DRIFT_OVERRIDE=0` 把《沈阳大街》整曲渲染成"**全部压平**"的假想版本，
与交付版用同一 `--audit-project-pitch` 审计对比。**注意这是"全压平 vs 当前"，不是历史 A/B**——
历史上该工程是 540 个音 drift=0、其余 1 的混合状态，那个对照在 r385 已做（结构：540 个 0→1）
并有试听文件。

| 指标 | 全压平（drift=0） | 交付版（drift=1） |
|---|---|---|
| 周期法均值（加稳定性闸门） | 7.91c | **5.99c** |
| 周期法 >50c | 1/346 | **0/271** |
| 周期法可测音数 | 346 | 271 |
| 稳定性不足（无稳定音高） | 163 | 239 |
| FCPE 均值 | 9.33c | 11.89c（该指标不可靠，见陷阱） |
| `Track1`(第 2 条同名轨) `maxSlowCents` | 662.7c | **1116.2c** |
| `Track1`(第 1 条) `maxSlowCents` | 803.5c | 802.0c |

**结论（按方向拆开说，不合并成一句"更好"）**：

1. **慢成分确实被压平的版本丢掉了一大半**：受影响那条轨的慢成分幅度 1116.2c → 662.7c（压平后只剩约 59%）。
   慢成分承载的正是唱腔的滑音/落音，这就是用户说"人物特点丧失"的物理来源。
2. **恢复慢成分没有牺牲音准**：可信方法（加闸门的周期法）反而更好——均值 5.99c vs 7.91c，
   超 50c 0 个 vs 1 个。
3. **唯一变差的是 FCPE 均值（11.89c vs 9.33c）**，而 FCPE 在 tt11 上已知不可靠、
   其超 50c 标记绝大多数落在稳定性不足的窗口（§9.2：tt11 有 77 个 FCPE-only 超限、
   沈阳闸门后 0 个）。**不能用 FCPE 均值否定慢成分恢复**——这正是"压平让数字更好看"的陷阱。

**这条验证的边界**：`maxSlowCents` 是慢成分幅度的**最大值**，不是逐音分布；
两工程里只有一条轨变化明显（另一条 803.5 vs 802.0 基本不变），与"540 个音曾被压平"的分布吻合，
但本轮没有逐音统计。没有做听感验收。

### 11.3d 一次**已撤回**的优化，以及两个既有红项（构建 `58144004…`）

**试过并撤回**：把 `nativeNoteTimingEnabled`（约 35 处调用、每次全工程扫描）改成重建时构建的 id 集合查表。
改完矩阵仍 23/23、整曲渲染仍逐字节一致，但另外两个**不在门禁矩阵里**的套件报错：

- `--smoke-native-note-move` → exit 3
- `--smoke-native-note-join` → exit 1（`unified_edge_stretch_succeeds`、
  `long_left/right_shared_pitch_handles_follow_audio`、`utau_seam_behavior_unchanged`、
  `render_relative_error` 等）

**完全撤回后（恢复原扫描实现、`grep` 确认两文件里 0 处残留）这两个套件仍然失败，而且失败项更多**
（此前只打印了最后 12 行，所以看起来更少）。结论：**它们是既有红项，不是本次改动引入的**，
因此这次优化被完整撤回、不留在代码里。撤回后重新验证：整曲渲染逐字节一致、**23/23**、已部署。

**为什么仍然撤回**：集合缓存这类优化的正确性依赖"每一次 `snapshot` 变更都同步重建集合"，
而 `snapshot` 有 5 处赋值点、还有拖动预览在临时替换它。只要漏一处，菜单项和命中判断就会静默失效——
这正是上面两个套件暴露的风险类型。性能已被明确降级为"可以暂时接受"，不值得为它承担这种风险。

**两个既有红项记录在此，不作为本次改动的成果或负债**：
`--smoke-native-note-move`、`--smoke-native-note-join` 目前不在 21/23 门禁矩阵内，
本次没有排查它们的根因（需要历史基线，而 `G:\test\repair-241` 已丢失、无版本库）。
**若要修它们，必须先建立基线**，不能凭"改完还红"就断定是旧问题之外的东西。

## 13. 存盘再打开会换渲染顺序（已修，2026-11-24，构建 `57908BA4…`）

这是一个**跨会话的行为改变**，不是性能问题：工程的 `renderOrder` 在保存时写的是
`stretch-splice-then-pitch`，重新打开后却变成 `process-then-splice`。也就是说
**用户保存时听到的版本，与下次打开后渲染出的版本，可能不是同一个管线顺序**。

### 13.1 怎么找到的

上一轮记录的"运行中新建的轨冷读后 `canonicalStateFingerprint` 不相等"没有可靠线索，
所以先写探针而不是猜：新增 `--probe-roundtrip`（`tests/RoundTripProbe.h`），
用**公开**的 `save()` 把同一状态存两次（原始 / 读回后再存），做字节级对比并打印首个差异处
两侧的 ASCII 窗口。第一个版本在尺寸不同时只报尺寸，改成始终打印窗口后就一眼看到：

```
A=[... renderOrder....stretch-splice-then-pitch ...]
B=[... renderOrder....process-then-splice ...]
```

差 6 个字符，与两次保存的 6 字节尺寸差完全吻合。

### 13.2 根因

`initialiseMld5RenderPolicy`（`ProjectModel.cpp:4494`）在
`pitchAlgorithm==mld5 && !mld5RenderPolicyInitialized` 时**强制**写入
`renderOrder=processThenSplice`。而新建/导入的原生轨恰好是
"`renderOrder=stretchSpliceThenPitch` + `mld5RenderPolicyInitialized=false`"
（`addTrack` 的注释就写着新原生轨用 splice-before-synthesis 默认值）。
于是：保存写 `stretch-splice-then-pitch` → 读回时先正确解析、再被 `initialiseMld5RenderPolicy`
覆盖 → 再保存就成了 `process-then-splice`。

`lastRenderOrder` 的两处默认值互相矛盾：创建时说 splice 先行，初始化器说 process 先行。

### 13.3 修法

`fromValueTree` 里：**只要持久化了 `renderOrder`，就视为策略已决定**
（`mld5RenderPolicyInitialized = 存值 || hasProperty("renderOrder")`），
`initialiseMld5RenderPolicy` 因而不覆盖它。保存什么就渲染什么。

### 13.4 验证

- `--probe-roundtrip`：两例尺寸从不等变为**相等**（`6760 vs 6760`、`1293 vs 1293`），
  `renderOrder` 不再分叉。
- **整曲渲染仍逐字节一致**（tt11 `99C3AC56…`、shenyang `00E96CDB…`）——
  这是关键：修复**没有**改变交付工程的声音，说明它们本来就已经是策略已解析状态，
  改动只作用于"显式 false + 持久化 renderOrder"这条有缺陷的往返路径。
- **23/23** 矩阵；两工程真实窗口 tt11=0、shenyang=0。

### 13.5 残余值级差异：已定位范围，不影响交付工程

`--probe-roundtrip` 在修复后仍然报**值级**差异（尺寸相等，首个差异字节落在
`materialSourceFingerprint` 附近且不可打印）。所以指纹往返**并非完全相等**，
只是不再有属性/枚举级的语义分叉。下一步要按值域继续定位（可能是时间戳或指纹缓存类值），
**不要把它误认为已经修好**。

**2026-11-24 更新（§13.5 的收尾）**：把探针改成打印**十六进制窗口**后，差异位置和形态都看清了：
两例都是 `Clip` 元素头部一个字节 `03` vs `02`，而两次保存的总尺寸**相等**——不是丢字段，
而是结构标志位不同。涉及合成构造（同一会话里导入后立即保存的轨、空工程里新建的轨）。

按**影响范围**定性质（比硬解 JUCE 二进制内部格式可靠）：

| 探针用例 | 结果 |
|---|---|
| 同会话导入后立即保存的轨 | 分叉（头部 1 字节） |
| 空工程 + 运行时新建轨 | 分叉（同上） |
| **交付工程 tt11**（`HACHI_PROBE_PROJECT`） | **`none`（逐字节一致）** |
| **交付工程《沈阳大街》** | **`none`（逐字节一致）** |

所以：**真实交付工程保存→读入→再保存是逐字节一致的**，这条残余只命中"新建后尚未编辑/渲染过的合成轨"。
按此结论**不再追这个字节**——它对两首交付工程没有影响，继续深挖 JUCE 二进制内部编码的收益远低于风险。
`--probe-roundtrip` 留作常驻诊断（可设 `HACHI_PROBE_PROJECT` 指向任意工程自查），不进 23 项门禁矩阵。

**部署后复核（安装版 `D3E9B3A7…`）**：直接从 `G:\HachiShifter-0.2.4-Windows-x64\HachiShifter Next.exe`
对 tt11 与沈阳各跑一次，均为 `delivered_project_divergence=none`；只有探针自己生成的 synthetic import/runtime 两例仍有同一字节差异。

## 14. R4 下一轮实施设计：从整轨失效拆到依赖域（只读计划）

R4 是当前最高风险的未修性能项：`preparationKey(*author)` 对整条轨做 fingerprint，voicebank `renderKey`
还把整轨所有 clip 折进每个 clip 的键。不能简单把依赖移除，因为 `sharedPitchLines`、virtual group、
overlap proof、source session 会跨 clip 读数据。

下一轮应按以下顺序做，**每一步都必须保持渲染逐字节一致**：

1. **先增加只读依赖见证，不改缓存命中**：对每个 clip 输出它实际读取的跨 clip 依赖集合（virtual group 成员、
   shared pitch line owners、overlap/source-edge peers、同轨 source stamp），并用 tt11/沈阳采样确认集合完整。
2. **把 `preparationKey` 分成 author-track key 与 per-clip dependency key**：author-track key 只保护真正全轨的
   `sharedPitchLines`/virtual group 规划；per-clip key 加入该 clip 的直接源事实与见证集合 fingerprint。两者并行写入
   `PreparedTrack`，先只记录、不改变复用决定。
3. **只对依赖集合不变的 clip 复用**：一次只改一个普通音的副本，要求未选 clip 的 key、source clock、VC/CV、
   prepared target 与旧版完全一致；选中 clip 允许变化。任何见证不完整就退回整轨旧路径。
4. **再考虑并行化**：只有第 3 步逐点不变量通过后，才把互不相交的 clip preparation 放入 per-track staging；
   live `loadedClips`/`renderCache`/generation 仍由一个发布阶段合并，不能在 worker 中直接写共享容器。

**禁止的捷径**：不能直接删掉 `renderKey` 的 neighbour clip 字段，不能把整轨 key 改成 clip id，不能以"音频听起来没变"
代替 source clock/target/VC/coverage 的逐项证明。R4 目前不改代码。

### R4 只读设计复核（子代理，2026-11-24）

独立复核指出 §14 的一个重要前提需要修正：**跨 clip 读取不等于整轨依赖**。代码实际显示：

- shared pitch / connection 是按连接图组件；
- virtual group 是按 ordered members/owners；
- overlap/source-edge 是按有序邻接与边界组件；
- 只有 MLD5 source-session 明确按同一 `sourceFile` owner 域；
- 全局 backend/model/bank stamp 仍是独立域，不应混进每个 clip 的同轨 key。

因此下一阶段应先做 witness-only：为每 clip 记录 `directKey`、依赖域 ID、clip/note IDs、topology/source-stamp hash，
并对实际 reader 闭包做断言；不改变复用行为。`PreparedTrack` 当前只有一个 dependencyKey 加 flat clips/renders/sourceTrace/warning，
扩展时必须保留 per-clip loaded template 与 per-domain render refs，不能用一个新总 key 取代它们。`writeMld5SourceSessionContext`
明确按同一 `sourceFile`/session membership 闭包，不能泛化成整轨；而 `renderKey` 的全邻居循环只在 voicebank synthesis 下生效，
`preparationKey` 的整轨 gate 只作用于 reusable native 的非 voicebank/non-DiffSinger 路径，R4 实现必须把这两条失效链分开。
第二阶段在新旧 key 并存时仍完整规划，只有 direct key + 所有域 key 都相同才复用 clip，
域成员或拓扑变化就让整个域失效；任何 witness 不完整、source/session membership 变化、unsupported backend 或 generation/settings race 都退回旧整轨路径。
worker 不得直接写 live `loadedClips`/`renderCache`，发布仍单线程。

必须覆盖的 A/B：独立音、shared-pitch peer、virtual member/hop、VC↔CV、overlap/source-edge、同源 MLD5 contiguous/noncontiguous、邻接 join、
mute/rest/selection/undo、source/model/bank stamp、render-order、cold/warm/export；逐项比 PCM SHA、target/timeMap、VC/CV/coverage 与 active keys。


## 14b. R9：融合重复的全缓冲扫描（2026-11-24，构建 `D3E9B3A7…`）

音频审计 R9 指出：每个渲染 buffer 原来被重复走 3–4 次——一次找 audible range、一次测 waveform peaks，
`sliceInto` 和 publish 路径各自重复。修法是在 `measureWeightedNativeRenderedPeaks` 的同一次逐样本遍历里
同时累计 `firstAudibleSample/lastAudibleSample`，让 slice 与 publish 删除自己的第二遍扫描；虚拟路径保持原行为。

验证：tt11／沈阳整曲渲染逐字节一致、23/23 矩阵、两工程真实窗口 0；已部署 D/G，收据
[G:/test/repair-242/r405-r9/deploy/deploy-receipt.json](<G:/test/repair-242/r405-r9/deploy/deploy-receipt.json>)。
