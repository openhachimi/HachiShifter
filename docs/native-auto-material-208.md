# 更新208：原生自动素材选取与无损数据集导入（实施/验证中）

用户授权：先实施；用户现已提供 `st1.ustx` 并授权仅测第一声轨，要求两份独立 HJPX（保留 UTAU 目标曲线 / 原素材起伏幅度100%，两者均实际自动滑音并使用虚拟连接）。原等待文件的暂停条件已解除，真实生成仍在进行中，未声称交付。**不使用旧工程冒充此次验收，不覆盖原 USTX/WAV，不推送 GitHub。**公开版本仍 dev，数值0.0.0，WCSNDM0.0803。

## 单一权威

- `CommunityDatasetIO` 仍是 CSV/dictionary/read → plan → publish 适配器；`OttoMaterialIO` 仍是唯一原子标注 writer。
- 原始逐音素/词/音符/自定义列和原 CSV/dictionary 字节属于**源标注事实**，独立于 native 播放用 C/V 区，不把训练音素或 F0 帧强行当人工元音拆分。
- `NativeContextMaterialViews` 仅从已读且 SHA/时间一致的源事实派生三个独立 annotation variants：真实 VCV/VV、VC、vowelBody；不复制或切割音频，不把辅助重叠行塞入 base variant 打断原连续链。派生元数据含生成签名，手工修改/无签名的旧 view 不静默覆盖。
- `NativeAutoMaterialIndex` 是 worker/operation-local 适配器：复用 `MaterialPronunciationCatalog::index/matchSequences/resolve`，用 `planNativeScoreMaterialClocks` 作候选源时钟验证；不建另一套 clip 时钟或 renderer。
- `native_auto_material::plan` 是唯一选样决策：状态必须保留上一候选（不能每个音符位置只存一个最优值）。连续单位覆盖多个乐谱音符，VC 是真正额外源引用，不消费/改写乐谱音符。
- `ProjectModel::applyAutomaticMaterialSources` 复用现有多音符替换、共同 material clip builder 和 virtual graph setter，在一个 staged 快照中准备，最后只提交一次 live undo。常规 manual picker 不变；自动策略显式使用新素材先行，不把旧 UTAU bank 先行误套给新 vowelBody。

## 无损与兼容

OTTO 无元数据时仍写 version1；存在原始数据集事实时写 version2，在 `[otto]` 与各音频节内用保留键 `@dataset=base64(JSON)`。旧 v1 内容、普通项目和 writer 冲突保护不改；旧程序不理解 v2，不能声称旧 reader 可读取新标注。

Document 元数据存原 CSV（含可选 MIDI CSV）及字典的精确字节/摘要一次；Audio 元数据存 phone `symbol/start/end/durationText`、音节映射、原 `ph_num` 分词、note pitch/duration/slur、全部字段和事件。编辑播放行不能丢失这些源事实。`note_slur` 兼容旧 `note_glide`；多源 CSV 的 phone 三列必须严格相同才可补 MIDI，不能凭同名文件偷偷混配。原始词典保留 u1/e1/a1/r1 等自定义，不把 wo 当 o。

UI 按实际录音文件显示，下面显示发音，展开看源时间；勾选变化后须重新预览。可选择自动词典分组、保留声明事件和派生真实上下文视图。P=C=核起点仍需用户显式确认，导入不是重新 ASR 或强制对齐。cl/EP/GS 保留原事件而不猜普通发音或通用 transition。

## da re ga 的真实路由

- 同源 `da` + `re` 由已有连续行证据组合成共享 owner/clock，不完全切割，不分别重启一份虚假源。
- 若需 CVVC 衔接，选真实 `e_g` 的源片段：前 V 尾部最多70ms，物理中界为 g 起点，尾界为下一元音起点，完整 g 归该 bridge。
- 接收 `ga` 必须选另一个明确注册的 vowelBody，起点就是标注的 P=a 起点，不再包含 g；不能向 full-CV ga 再叠一个完整 g。
- bridge 保持自然1:1时长，结束于右音符的乐谱锚点，放不进前音符80%支持就拒绝。通过既有 typed transition/virtual handover 权威淡入与交接，而非套用 OpenUtau `q=N-p` 或10tick规则。
- 物理源本来连续的 bridge/body 不能冒充虚拟拼接；现有 source-continuity guard 不绕过。虚拟组能力目前按现有 renderer 边界，仅支持合格 native NSF/WORLD，不偷偷切换 MLD5 或其他引擎，不丢作者不支持的 robust/tension/breath 控制。

## 评分与“最优”的边界

音高/前音高/对数时长比/稳定长度/质量/风险使用统一评分函数；连续链与准确 VC 上下文有奖励。未知音高/质量/稳定性显式惩罚，不能用默认 C4 或0惩罚假装更匹配。`note_seq` 是注释的音高参考，不等于实测 F0；没有实际质量/稳定证据的真实 VCV 不伪造数值来通过硬闸门，同源 chain 与合格 CV 后备仍可工作。

小输入精确搜索；大输入 Top-K 按位置/种类/链长度保留候选，明确 `approximate`。声称的是**保留候选图内**的最短路径，不是任意库规模绝对全局最优。桥的左右候选身份绑定；同一个左右状态间保留最低成本合格桥是安全支配约简。没有素材的音符保持不变并报告缺口，空/特殊事件和间隔断开上下文。

## 诊断入口与当前证据

新专项：
- `--smoke-native-dataset-lossless OUT`
- `--smoke-native-context-views OUT`
- `--smoke-native-auto-material-plan OUT`
- `--smoke-native-auto-material-apply OUT`
- `--smoke-native-auto-material-index OUT`
- `--smoke-native-auto-material-pitch-modes OUT`
- `--smoke-native-dataset-physical-projection OUT`
- `--smoke-native-dataset-standalone-consonant OUT`
- `--smoke-otto-material-batch OUT`
- `--smoke-main-auto-material-ui OUT`
- `--prepare-native-auto-material-library SCORE STAGED_DATASET DICTIONARY OUT`：只校验/发布隔离原标注库，明确不产HJPX。
- `--build-native-auto-material-variants SCORE STAGED_DATASET DICTIONARY OUT`：复用同一导入/规划/Model/分析/连接/保存权威，实测F0完成后生成首声轨两版，拒绝覆盖已有目标。

前端 async 入口由 `MainComponent::diagnosticAutomaticMaterialSelectionUi` 驱动同一真实 GUI 工作流。新测试使用自身隔离合成 WAV/CSV/score DTO，**不等于用户真实 USTX 听感验收**。

当前实际证据：完整程序编译通过；批量事务、无损往返、上下文、独立C、物理尾投影、last-candidate规划、原子应用、真实GUI、V1全UTAU线/V2源起伏保真等新专项全部执行通过。最新 `smoke-batch-final/matrix.json` 11项全0；原始相关回归另已执行。虚拟路由NSF mixer在给定已有模型后旧/新均通过；另一个七路全UV WORLD route-only PCM专项在旧207安装版与本版都失败，是已实测的既有边界，不伪称修复或把它冒充本次新回归。

真实278录音原始库还暴露了两项已保守兼容的问题：末尾<=10ms实体投影（原raw时间/字节不变，默认strict仍拒，显式opt-in），和词典C库存中确有裸k等独立C（原TextGrid有据，不补u、不当V核）；新专项覆盖。批量导入改用同一Otto merge权威的一次candidate副本/一次最终校验，避免每行/variant重复全库元数据编码；旧single API委托batch，原子writer与冲突保护不改。真实阶段耗时有时间戳，不能用增加timeout掩盖。

两种音高：`NativeAutoMaterialPitchModes`冻结原host完整PB/VBR；第一版followImportedTarget=true全线保留，包括连接窗口，不把新Hermite冒充原UTAU；第二版source raw residual 100%，只在明确滑音窗口允许新过渡。最终single-target统一采样保留全部真实折点/窗口/单侧边界，修复非整1ms跨度丢掉UTAU step与UV后角点的数值失真；预算超限明确拒，不截断。真实USTX生成、全文件实测F0及冷读仍以最终生产报告为准，未得到用户试听验收。
