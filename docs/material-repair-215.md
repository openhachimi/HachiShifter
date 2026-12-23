# 215：真实多轨 USTX 修复

> 当前验收以[交付与实测记录](<material-delivery-215.md>)末节为准；下文包含早期定位记录，不代表所有问题仍未修或所有推断已获声学验证。2026-11-12 新要求：目标音高/实际弹性时长匹配优先于连续同源，正在合入并测试；`ba`（非 `bal`）搜索与 Alt 滚轮已通过 build21 真实组件专项，尚待新排序版回归及部署。

公开版本仍为 dev / 数值 0.0.0 / WCSNDM 0.0803。214 的两处已部署磁盘 EXE 都是 `9DA5212EAB4973EBF6783A446CEA7D55095A5571FF1D27624E1F9C99B86BA4B0`；用户反馈证明其局部回归没有覆盖实际使用，不能再称这些功能已彻底修好。以下源码改动不等于实际回归/音频已经通过。

## 已定位的实际缺陷

- [NativeAutoMaterialPlan.h](<../juce/src/NativeAutoMaterialPlan.h>) 原来只给裸跨源 CV→CV 加成本，仍能无桥提交；[NativeAutoMaterialApply.inc](<../juce/src/NativeAutoMaterialApply.inc>) 只检查传来的桥，不检查遗漏的相邻边。
- 214 注册的 OTO 风格 VC 在爆破前/接收元音前截断，并不是完整 C。原真实库 `u_m` 有末端比接收 `ma` 的 P 少 10 ms、V-prefix 超过既有 70 ms 物理闸门的例子；不能把登记数 4629 等同 4629 个可直接接 P-start body 的原生桥。
- 用户真实已绑定多轨工程的主 parent 没有 sourceFile，真实源在 parts。旧 picker 的根发现/绑定别名与固定初始查询没有完整覆盖这种场景、自由歌词、空 MIDI；延迟单击 picker 还可能在 Alt+wheel 后覆盖轮换会话。
- 旧“素材选择器”是另一套重叠物理源聚焦卡片，与“替换素材”同时出现。
- USTX 原来只归档 per-phoneme `vel`，没有把可表示的明确辅音速度传入原生时钟；空音轨也被省略。辅音速度/移动原来只改 pitch-control 的 X 坐标，跨实际时钟折点的 Bezier 会变成另一条曲线。

## 权威及本轮契约

1. 自动选择的普通相邻非连续边必须有真 VC 和实际启用的 `[left,VC,right]` 虚拟组。完整同源连续链仍复用原 non-full-cut owner/clock。rest/gap/release、已声明 pure-V/+ 例外必须有显式诊断，不以 VCV/VV 或裸 CV 静默降级。
2. [NativeContextMaterialViews](<../juce/src/NativeContextMaterialViews.h>) 共用 `validateFullConsonantBridge` 校验签名、原始 phone timeline/inventory、完整 C/P；短 cut VC 仍是可浏览源事实，但不是自动完整 C 的证据。源库计划使用 contextual=false、bridges=true、vowelBodies=true、prefixFraction=.6、minimumPrefix=.001、maximumPrefix=.070；base 不掺短 VC。原 WAV/CSV/dictionary 不改。发布前仅在隔离 staging 验证。
3. Index/Model 都核验三端真实来源及 phone 配对；choice 携带 manifest 路径与完整文档 SHA256，不按桥复制几十 MB 的 manifest bytes。Catalog session / 完整源 SHA / 最终修订与派生引用 CAS 不降级。
4. [NativeSourceReplacementPlan.h](<../juce/src/NativeSourceReplacementPlan.h>) 仍是单一 source clock 权威。完整 C 使用右 score note 的明确速度（含小数），新30ms/.75自然目标保护与自动压速**仅作用于缺省 unknown**；明确作者100/200/134.5的实际C必须按原exp2时长，不能套自动floor或暗压到预算。先裁V-prefix/换合法完整桥，完整作者C仍不fit原basecap+20ms则明确拒绝。quality2的自动unknown分支保C下限并将overrun限20ms，原empty epoch保旧行为、旧clock不追溯重写；裁掉的只可为donor V-prefix，源C样本不截。该预算是明确原生策略，不冒称Melodyne未知预测器；速度与attack-slope的exp2/log2沿既有字段换算。
5. [NativePitchCurveTimeWarp.h](<../juce/src/NativePitchCurveTimeWarp.h>) 是无 IO 的公共曲线组合 helper：沿真实 piecewise-affine clock 折点调用既有精确 cubic slicer，再分段映射时间，不采样/平线替代作者曲线，不插经验 bell；等 X 方向跳变不加假 ramp。[NativeNoteTiming.h](<../juce/src/NativeNoteTiming.h>) 与 Model 辅音速度编辑复用。无法精确表示时不部分写 live。
6. [UstxImporter.cpp](<../juce/src/backend/UstxImporter.cpp>) 保留原 track 顺序、空 lane、音量/声像/mute/solo，原 absolute tick/tempo/PB/VBR 不顺序化。可用的 index-0/uniform 明确 `vel` 保精确 double；不同 per-phoneme 速度须有明确 phone 映射，否则保原数据且拒绝猜值，不当成缺省。缺省仍是 unknown，不制造 authored 100。相关新字段通过 Model HJPX 编码保存/冷读，显式编辑可解除原导入 override。
7. UI 只有“替换素材”：旧物理聚焦能力迁入同一窗口。默认按真正绑定 alias 排同音；手动输入发音以 350 ms debounce 在 owned worker 重查同一 Index/Catalog，候选内过滤 API 仍是过滤。SourceEdit 禁用、普通滚轮语义、author lyrics/目标/一次 undo、取消与迟到结果保护保留；加载/无结果/错误分开显示。

## 新增明确要求：注册时缓存 GAME/FCPE（已实测 0NN 复用）

注册的 owned worker 复用 [MaterialRegistrationAnalysis](<../juce/src/MaterialRegistrationAnalysis.h>)，一次去重物理录音、一次模型内容签名，GAME 检测 notes 和完整 FCPE source pitch notes 通过 [MaterialSourceAnalysisCache](<../juce/src/MaterialSourceAnalysisCache.h>) 写同一个 OTTO v3 的独立 `@analysis` 区。人工音素、边界、P/C、原始 `@dataset` 来源不覆盖。旧 v1/v2 仍可读；无缓存时不强行升级，含缓存时 v3 让旧 reader 明确拒绝而非吞数据。

新建/重注册同内容素材先验证并复用完整缓存；只有缺失、失效或明确重分析才运行。普通 UST/X/MIDI 导入、预览和换样只读，不隐式写标注；Index 将缓存的真实 F0 直接用到原音乐资格/持续核/时钟，应用票据直接映射而不重 GAME。模型齐备时严格验证完整模型内容 SHA/算法 epoch；检测模型缺失时可明确 stored-only 读取原缓存，并说明没有与当前不存在的模型文件比较，不伪称刚运行 NN。完整 source SHA、payload SHA、原子 writer fingerprint 与取消/CAS 不放宽。

模型内容签名在单次注册/预览/应用批次共享，不在每个音符重读模型；同文件多个变体只保存一份大 payload。修改别名或人工 P/C 不使相同物理声学结果失效。坏/未知缓存不吞原人工 rows；真实一次注册→第二次0NN、后续真实UST应用0NN和UI心跳仍待中央执行，不能以 synthetic codec smoke 冒称已验收。

```text
--register-material-analysis BANK [REPORT_JSON] [--source-analysis-cache OWNED_RECOVERY_DIR]
--reissue-native-material-library-receipt OLD_RECEIPT BEFORE_OTTO CURRENT_BANK NEW_RECEIPT
--smoke-material-source-analysis-cache OUT
```

### 实际收据（真实278份素材，独立D:\hjm\perf215\library）

- 首次注册：`registration-first.json`，physicalFiles=278、neuralAnalysisCalls=278（真实 GAME+FCPE，directml:gpu0）、manifest a7b9e301…→1f066baf…。
- **第二次注册**：`registration-second.json`，physicalFiles=278、cacheHits=278、**neuralAnalysisCalls=0**，manifestBefore==manifestAfter（未重写）。
- 两次的 `authoringBeforeSHA256`/`authoringAfterSHA256` 都是 `a7b9e301…`（注册前原标注），`authoringUnchanged=true`：人工音素/P/C/时间/来源一字节未改，只追加分析区。
- 缓存后完整性独立审计 `full-c-after-analysis-integrity.json`：4629/4629 完整C、V-prefix 上限70ms、278 原WAV 全SHA、CSV/词典归档匹配、0 错误。
- 源完整性 `source-integrity-after-registration.json`：原库清单仍 57EAEECD…，两份CSV/词典逐字节等于原文件，你的 tt11.ustx 仍 19EBF424…。
- 收据重发 `native-library-receipt-analysis-v3.json`：before/current authoring 均 a7b9e301…（`analysisCacheExcludedViaOttoCodec=true`），只把 manifestSHA 更新为 1f066baf…，保留原 sourceSignature/projectionPolicy 与 parentReceiptSHA；原 readonly 收据未改。
- **注册后自动选材 0 次 GAME**：真实 tt11 Main1 单轨构建的 `st1-native-auto-material-verification.json` 记录 `registeredAnalysisCacheHits=278`、`neuralAnalysisCalls=0`、`sourcePitchCompatibility=true`、`currentModelEquivalenceClaimed=true`（模型内容确实比对过，不是 stored-only 降级），选出 331 音符 + **220** 个真实 VC 桥（缓存前同轨为 204），首索引在 26s 就进入计划阶段。

尚未覆盖：检测模型缺失时的 stored-only 生产路径、注册期间 UI 心跳数值、以及缓存后整曲听感。

### 已暴露、正在修的真实缺陷

- **质量劣势（用户试听反馈，第二阶段处理）**：用户对比 UTAU CVVC/VCV 认为更易选到烂素材、口齿不清、杂音多、短素材被强行拉伸产生异响、素材提前 fade、长音怪。真实 Main1 选择数据（`main1-stretch-audit.json`，来自已产出的 331 源）：中位拉伸 1.01×，但 23 个 >1.5×、14 个 >2×、8 个 >3×，最大 **6.74×**（`ba` 源弹性 0.23s → 目标 1.55s）、`su` 6.61×、`tsu` 6.32×。这是异响/模糊的直接可量化来源；不是主观猜测。修复方向（不得用 EQ/抹平音高掩盖）：对所需拉伸比设显式上限与强成本、用注册缓存里的真实 measured F0 做 voicing/稳定性质量代价（替代未知惩罚）、并测清“提前 fade”是源本身衰减还是我方包络/交叉淡化造成。UTAU 本身用 loop 区维持长音，我们不得谎称已等价实现。
- **“提前 fade”已定位（真实音频测量）**：`01_Main1.prefix-bleed.json` — 277 个紧邻音符中，前音在下一音开始前 30–70ms 相对音身中段已平均 **−6.13 dB**（139 个低于 −6dB），最后 30ms 中位 −5.21dB、61 个低于 −12dB。而长音自身的中段→尾部并无系统性衰减（`main1-early-fade.json`，11 个长音 tail 中位 −1.40dB）。因此"提前 fade"主要来自**邻音/VC 前缀抢走前音尾部**，不是源衰减；这是可修的时钟/预算问题，不是听感玄学。
- **素材索引性能（真实库阶段计时，build11）**：`index-perf-11` 报告 `real_inventory totalMs=175469`，其中 `fullCMs=134895`（4629 桥≈29ms/条，根因是每条 row 又重新 `validateGeneratedView→fingerprint→Otto.encode/decode` 整个 variant）；`catalog 16136 / sourceIndex 13132 / generatedView 10558 / sourcePitch 10307 / facts 790`。同一份 inventory 的 **`real_pure_retarget_query=188ms`**，说明“inventory 一次 + 只重排 target”方向正确。已定位并正在做纯结构去冗余：每 variant 一次 `ValidationSession`（签名/row/phone/inventory 索引一次，逐 region 仍走同一完整 fullC 校验）、`parseObject` 无转义 key 快路（escaped 仍走原 JSON 解码、最终完整 parse/唯一 key/预算不变）、cache 前置结构检查不再重复整写往返（最终仍完整 Model validatedTree 比对）、Catalog 把本次读取的 manifest 快照交给 Index 复用（最终 resolve 仍完整 SHA 复核）。目标 inventory 到个位数秒、4629/4629 与所有负例不变。
- **多轨合并 header 不一致**：12 轨 producer 在逐轨全部成功（Main1 331 音符 / 220 真实 VC，两版均 saved+cold-read+实际 pitch/glide 证据）后，合并阶段以 `project tempo/header metadata differs between lane builds` 拒绝，未生成总工程。正在逐字段比对并修正，原 USTX 的真实 tempo/拍号/网格必须保留，不得用默认值覆盖。

## 当前实测进度（仍未部署）

- 真实 USTX 的 12 lane / 1018 个有声音符已按原顺序导入并保存到一个 HJPX 冷读；这只是乐谱导入，不是全部素材/音频已完成。
- 隔离库实际得到 278 base + 275 bridge variant + 278 vowelBody，0 VCV。独立 raw-phone/几何/完整 SHA 审计确认 4629/4629 完整 C，V-prefix 最大约 70 ms，末 C 与接收原始 P 误差仅 double 舍入；278 原 WAV、两份 CSV、词典匹配归档原值。原正式库未动。
- 中央 build4 的新 nonlinear/parts/shared-natural/CP/速度专项及新的 Model Apply PB/VBR/组换样专项已实际 exit0；其余11个独立 native/USTX 专项 exit0。真实设置+TT11的 UI source tuple/作者 F0/歌词/时间/一次 undo/Alt 防延迟单击均通过。首次 signed-VC UI fixture 的4条失败已定位为 pending bootstrap 派生完成竞争及 wheel queue 丢失，保留原断言修正后 build5 的整个 signed/原生组件专项实际 exit0；仍需最新完整用户两工程重跑和真实音频验证。
- 多轨 producer 的 Windows 最后空 token 已修。真实 Main1 的332音符已计划331素材+204真实VC，但 Model 随后将 score 别名 `n`（原词典明确 `n=[N]`、库存 N 是元音，另有小写 n 辅音）误按 literal whitelist 拒绝，尚未进入 NN。正在让 Model/audit 共用原始单 phone/库存证据判 pure-V，绝不把 C-only n 放行；有界 checkpoint/selectedPath replay 将复用原 Catalog/Model 而不重跑6分钟DP。没有生成或导出全部音轨时，不得将上述导入/签名/组件结果冒称完整交付。

## 用户指定的真实验收

只读输入：`C:\Users\funny\Downloads\tt11.ustx`，SHA256 `19EBF4241B623EA70A7C5563DAFC4E354A9A8FCFB8661E544B681895B0317CDD`。必须输出一个完整多音轨 HJPX；有声部的测试 WAV 按音轨分别导出，不以总混音冒称逐轨通过。空轨原序也保留。

[NativeAutoMaterialProjectBuilder](<../juce/src/NativeAutoMaterialProjectBuilder.h>) 的 `--all-tracks` 逐有声 lane 复用既有单轨 importer/Index/Model/AnalysisService/pitch-policy/save，再冷读、保身份合并 track 和全部 graph/archive 数组；未知跨轨引用/碰撞明确拒绝。共享 SHA+Model 源分析缓存不限制全库，只有原明确 verified-pitch-cache 模式才限制。每 lane 和总工程都逐边 audit，不用总 group>0 作为证明。

中央验证入口（测试存在不等于已经通过）：

```text
--smoke-native-nonlinear-timing OUT
  HACHI_TIMING_REAL_USTX=C:/Users/funny/Downloads/tt11.ustx
--smoke-native-auto-material-multitrack OUT
--smoke-native-auto-material-plan OUT
--smoke-native-auto-material-index OUT
--smoke-native-auto-material-apply OUT
--smoke-main-material-picker-scope OUT [BANK]
  HACHI_PICKER_REAL_SETTINGS=C:/Users/funny/AppData/Roaming/HachiShifterNext/HachiShifterNext.settings
  HACHI_PICKER_REAL_PROJECT=C:/Users/funny/Downloads/tt11.ustx
  第二次 REAL_PROJECT=C:/Users/funny/Downloads/1001_1003_01_001.hjpx
--smoke-main-material-cycle OUT
--smoke-overlap-selector OUT
--build-native-auto-material-variants SCORE STAGED_BANK DICTIONARY NEW_OUT --all-tracks
--render-project ALL_TRACKS.hjpx TRACK.wav "" "" NSF_MODEL SOLO_INDEX
```

最后一个命令的 SOLO_INDEX 是完整 HJPX 的 0-based 音轨序号。不得省略它导出混音后命名为某个音轨。模型只引用现有路径、不复制；原 USTX、原工程、WAV/CSV/原库在测试期完整 SHA 不变。部署与逐轨真实音频/F0、UI/冷读、响应收据仍须中央实际执行后追加。
