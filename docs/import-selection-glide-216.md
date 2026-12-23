# 导入自动选材、自动连续、UTAU对照与滑音幅度（216）

本次需求：增加 UST/USTX、带歌词 MIDI 导入后弹出自动选素材的选项；自动连续独立开关（尽可能多字选取）；关闭时按用户定制 UTAU DLL 选材；修复自动滑音并增加幅度控制。

## 用户入口

- 文件菜单与自动选材面板均提供“导入后弹出自动选素材”。偏好 `import.autoMaterialPrompt`，默认关闭；开启只打开面板，不选择素材根、不自动应用。
- 原生 GUI 导入默认参考/调音分层保持。导入后提示排入消息队列，并校验 documentIdentity，旧导入回调不能打开新工程的选择器。纯 MIDI 无歌词不弹出。
- 自动选材面板“自动连续（尽可能多字选取）”保存为 `native.autoMaterial.automaticContinuity`。开启后在覆盖与材料硬资格之后优先真实连续边，最多64音符链；关闭后只枚举单音符，不给予连续奖励；原生额外的PCM/elastic-fit/声学资格排序不覆盖原始赢家，仍保留实际时钟与原始来源硬证明。独立选中两段恰好同源连续时仍承认其物理事实，不强造额外VC。
- 关闭连续需要选择**原始 UTAU oto.ini**；面板有独立文件选择按钮，偏好 `native.autoMaterial.utauReferenceOto`。不从DS派生音高、PCM稳定性或另一套时长代价猜历史赢家。
- 自动选材面板记录滑音幅度0–100%；原生“生成滑音”命令会弹出幅度输入。0%不生成新覆盖，保持原目标；100%为有边界保护的完整桥；中间值只混合新生成的偏差。已保存手动/导入曲线不被滑杆自动重写。

## UTAU 精确决策来源

原始 OTO SHA256 `b134a4e93a6f03705eedbe9379c7f8a9339cddc5dcb11031a42eb5635750551b`，定制DLL SHA256 `c5b26c625f01fb939db08ea4248128eb5cc3f16b1268f30788dafa78251976a7`。

独立只读元数据任务在 `G:/test/utau-tt11-parity-216` 使用实际安装版本的 `PhonemizerRunner.Phonemize` 与该DLL，不构造renderer/resampler，不调用模型、不合成音频、不保存全局设置。冻结tt11权威节拍是174BPM（旧根bpm120不权威）。实际自定义DLL作用于轨1–6、8–11；轨0空，轨7 Wisper 无歌手且使用Default，不能冒称同一个DLL跑过它。

原OTO14600行、10452唯一别名。`NativeUtauIndependentSelector.h`/Tables是经过此实际任务逐项核对的C++17元数据移植：先按有序base bucket查找，再按声色、`|后缀MIDI−目标MIDI| + 线性tick时长差/30ms对应tick`选择，短缺×3、过长×1；保持原始行顺序和重复alias最终第一行解析。VC由前音当前tone与下一CV先行预算选取，方向为current→next。

证据 `cpp-parity-receipt.json`、`port-equality.json`：1005音符、1644发音，别名/绝对tick/原WAV/Offset、Consonant、Cutoff、Preutter、Overlap **0差异**。这证明选择器在冻结输入及默认声色范围的等价性，不等于原生最终工程已全覆盖。

原生适配另外要求相同完整WAV SHA与同一原始音素核，引用完整源/标注/时钟证明。原始OTO在resolve与Model提交前重验。原OTO与原生P可能在同一原始元音核内存在主动偏移，映射以同WAV完整SHA与原始元音区间包含关系证明，不用任意5%距离门槛误删。完整C/VC仍必须有真实交接与有向图支持；曾试验放宽先行预算，但实际图拒绝，已撤回，未部署。仍无法满足原生完整CV/VC来源或非负时间等硬条件的原始赢家必须明确标为未覆盖；不得悄悄用另一录音换取覆盖率，也不得把有缺口工程宣称与UTAU全量听感一致。带多音色映射、任意Unicode正规化、跨重叠/连音组等未验证输入不冒充完整Host兼容。

## 自动滑音修复

1. 原稀疏“起点/中点/终点 natural”并不精确编码给定端点斜率的Hermite三次曲线。现使用原canonical绝对手柄编码与精确细分，检查完整三次曲线极值，保留7半音/MIDI/已证Mod100音身边界。
2. 同源滑音此前交给画笔API，后者会线性化控制并加入1ms边缘斜坡。现用原精确切片拼接前缀/局部桥/后缀，不改变窗外目标。
3. 真实tt11回归发现统一音高线按“最大物理音频贡献”选目标owner，让下一CV的先行在当前音身抢占目标。现先选半开谱面区间中的普通音符，才在空白源支持区按物理贡献回退；显式局部滑音窗口仍具有覆盖权。源F0、UV、原clock和声源贡献不改。

## CLI与可复查输出

```text
--build-native-auto-material-variants SCORE BANK DICTIONARY NEW_OUTPUT --all-tracks --read-only-library-receipt RECEIPT --no-automatic-continuity --utau-reference-oto ORIGINAL_OTO --glide-amplitude 100
--smoke-native-utau-independent OUT
--smoke-native-auto-glide-pitch-guard OUT
--smoke-native-virtual-generate-pitch OUT
--smoke-native-auto-material-pitch-modes OUT
--smoke-main-auto-material-ui OUT
```

producer语义升为v11，automaticContinuity/glideAmplitude进入原输出resume身份检查，不复用不同策略的旧成品。原始CSV/OTTO/字典/WAV保持不变。开发版本仍dev、内部0.0.0、WCSNDM0.0803；dev-1暂停。

## 验证与交付状态

最终安全源码的21项原生矩阵在 `G:/test/native-options-216-release-matrix` 全部通过；实际Main导入UST/纯MIDI负例/歌词MIDI正例、连续/幅度持久化、独立选择器、滑音guard/generate/pitch-modes在 `G:/test/native-options-216-release-acceptance` 全通过。仓库实际selector头再次独立编译对照1005/1644，0差异，见 `G:/test/utau-tt11-parity-216/repo-selector-proof`。真实Main1修复stage已通过既有AudioEngine导出完整MLD5 WAV，`rendered=1`、backend=`mld5-recovered-period-v5…+melodyne-hybrid`、warning为空；证据 `G:/test/glide-real-216/mld5-audio-proof`，这是实际渲染成功而非全曲主观听验。

最终备份部署v57 `7114F1220975C2A6FC7F644EB8C3BD9D638E5D7E4DC21ED7282EE8A50285D0F5`，D/G收据 `G:/hjm-perf215/deploy-v57-final-safe-independent/deploy-receipt.json`。最初两次关闭连续试跑输出仅作诊断，不得交付：第一轮在无歌手轨7遇到空分配；第二轮被窗外目标检查拒绝。保留原始失败证据，不把失败文件当最终版本。
