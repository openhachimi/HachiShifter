## 0.31 → dev 276 集成导航（优先）

## UTAU 音源入口与原始音高

- MainComponent.cpp 管理音源标题和选库。TrackEditingInterfacesUiSmoke.h 与 ModelessOtoSmoke.h 覆盖交互。
- NativeF0Editor.h、NativeF0Analysis.h 和 NativeF0Curve.h 处理源基频编辑、检测和时间映射。
- [FlatPitchHost.h](../juce/src/FlatPitchHost.h)负责「借刀杀人」与编辑器的连接。[构建和安装](../tools/flatpitch-plugin/README.md)

<a id="recording-audio"></a>
## 原生录音剪辑

### 压缩源与渲染

- [AudioFileReader.cpp](../juce/src/backend/AudioFileReader.cpp) 的 `openProjectReader` 按文件路径和版本共用顺序解码样本，各消费者单独持有读取器。`setSourceThumbnail` 供钢琴窗、时间线和候选预览使用。`createAudioReader` 供 Native、GAME 和 FCPE 分析使用。
- [RenderService.cpp](../juce/src/backend/RenderService.cpp) 的 `FileRenderJob` 负责原生文件片段、边界上下文和亚采样偏移对齐。从文件取样必须与分析共用源坐标，内存组装输入保持独立。
- [SourceImportDiagnostics.h](../juce/src/tests/SourceImportDiagnostics.h) 的 `--smoke-compressed-source <新结果目录> <MP3>` 验证文件后段渲染和分析逐样本一致，并核对源文件版本变化后的缓存隔离。

### 音符与录音范围

- [NativeUnpitchedRegions.h](../juce/src/NativeUnpitchedRegions.h) 的 `nativeNoteSlices` 按保留音符合并连续区间，复用物理录音的非线性时间映射。`appendNativeUnpitchedRegions` 用于显式无音高音符，删除后不调用。
- [ProjectModel.cpp](../juce/src/ProjectModel.cpp) 的 `cropNativeRecording` 处理物理片段，`cropNativeRecordings` 负责工程打开、导入和导入历史回填。`removeNotes` 在删除前计算保留区间。分析缓存和素材片段的内存解码不执行文件迁移。
- [PianoRollAudioCoverage.inc](../juce/src/PianoRollAudioCoverage.inc) 仅绘制真实音符的原声或渲染波形，仍按录音边界限制拖动预览。`--smoke-native-audio-coverage <输出目录> [工程副本]` 检查绘制、命中、整组移动和撤销。默认样例另测旧工程、删除、导入、覆盖和导出静音。
- [NativeAudioOverlap.h](../juce/src/NativeAudioOverlap.h) 的 `appendNativeAudioWindows` 统一计算编辑前后的录音范围。测试用例见 [NativeAudioCoverageSmoke.h](../juce/src/tests/NativeAudioCoverageSmoke.h)。

## 拼接视图及原生辅音

- [SpliceEditor.h](../juce/src/SpliceEditor.h) 处理矩形选区、Tab 追加、拖动预览、方向键、移到音轨菜单。[SpliceModel.inc](../juce/src/SpliceModel.inc) 的 `ProjectModel::moveSpliceNotes` 在同一修订号下校验选区、片段归属和目标音轨，整批撤销。
- [NativeFragmentJoin.h](../juce/src/NativeFragmentJoin.h) 判定同源相邻及主体音节并合并。`nativeFragmentNeighbour` 供菜单一次查询，`nativeFragmentJoinable` 复核指定一对。调音区、拼接区、扳手视图共用模型约束。
- [ProjectModel.cpp](../juce/src/ProjectModel.cpp) 中 `setNotePitchCurve` 保留完整的实测网格，`removeNativeSeparations` 处理合并。使用 [拼接测试](../juce/src/tests/SpliceEditingSmoke.h)、[时长测试](../juce/src/tests/SplicePitchSmoke.h) 和 `--smoke-unified-draw-action` 验证。详见[拼接验证记录](MIGRATION-031.md#splice-19)。

## PSOLA 与念白 · 变调算法

- `ProjectModel.h/.cpp` 定义 `psola`、`speech` 的工程键、菜单映射及 `trackIsSpeech`。`MainComponent.cpp`、`SettingsComponent.cpp`、`TrackListComponent.cpp` 处理轨道选择、导入默认值及显示。`PianoRollComponent`、`SpliceEditor`、`MainComponentMcp.cpp` 和 `backend/McpServer.cpp` 与模型共用念白限制。
- `AudioEngine.cpp` 构造目标、时间映射和缓存标识，`backend/RenderService.cpp` 分发到 `backend/PsolaRenderer.cpp` 或 Signalsmith 保调拉伸。`tests/PsolaSmoke.h` 检查播放和导出，`tests/Mld5PickerSmoke.h` 检查真实菜单和工具，另见[记录](MIGRATION-031.md#psola-speech)。

**跨轨提示显示**　[MainComponent.cpp](../juce/src/MainComponent.cpp) 的 `clipContextMenuItemChosen` 调用 `ProjectModel::setClipNoteHints` 设置片段开关。工程钢琴窗 [PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) 的 `paint` 在音符和波形前绘制 `drawNoteHints`，由 `clipIsVisible` 排除已经正常显示的片段。简洁样式、参考谱和目标音符开关均不控制提示。用 [NoteHintsSmoke.h](../juce/src/tests/NoteHintsSmoke.h) 的 `--smoke-note-hints` 对比不同轨道聚焦后的像素及可编辑音符数。见[验证记录](MIGRATION-031.md#mode-hints)。

**删音符后伴奏消失**　[ProjectModel.cpp](../juce/src/ProjectModel.cpp) 的 `removeNotes` 和 `removeNotesRippling` 仅对有删除目标的片段及其切分结果调用 `pruneAfterNoteRemoval`。伴奏、未分析录音和空乐谱都允许没有音符。`--smoke-clip-editor-scope` 的输出目录可预置 `delete-scope.hjpx` 测试副本，要求有伴奏且上次激活的原生轨首个片段包含至少两个音符。验证内容见 [ClipEditorScopeSmoke.h](../juce/src/tests/ClipEditorScopeSmoke.h) 和[验证记录](MIGRATION-031.md#delete-scope)。

**旧素材轨有波形但钢琴窗空白**　先查 `referenceOnly`、`compose` 和片段内的音符。在 [ProjectModel.cpp](../juce/src/ProjectModel.cpp) 中，`fromValueTree` 识别旧版未标记的已分析素材轨，`toValueTree` 用 `materialTuningVersion` 区分新版保存的 C 状态。跨轨移动和复制走 `moveClips`、`duplicateClips` 和 [duplicateGraphLocked](../juce/src/DuplicateTrack.inc)，重叠检查见 [NativeAudioOverlap.h](../juce/src/NativeAudioOverlap.h)。`--smoke-editing-mix-menu` 的输入目录可附加 `legacy-material.hjpx`，该副本上次选中的轨道应是已分析的独立原生素材轨，保存的视口内应有带音高的音符。见[验证记录](MIGRATION-031.md#material-visible)。

**素材轨调音和拖放**　[MainComponent.cpp](../juce/src/MainComponent.cpp) 的 `addReferenceTrackFromMenu` 负责初始选中和调音模式，`audioDropTarget`、`filesDropped`、`importMaterialPronunciations` 负责选轨。`referenceOnly` 用于素材轨的播放身份，`compose` 决定是否调音。由 [ProjectModel.h](../juce/src/ProjectModel.h) 的 `trackAcceptsNativeAudio` 判断能否接收音频，成功插入时在同一撤销步骤内调用 `enableMaterialTuningOnInsert`。编辑时沿用 `trackShowsAllNativeRegions`。回归入口为 [EditingMixMenuSmoke.h](../juce/src/tests/EditingMixMenuSmoke.h) 的 `--smoke-editing-mix-menu` 和 `--smoke-note-hints`。见[验证记录](MIGRATION-031.md#material-tuning)。

**素材轨道互斥播放**　[MainComponent.cpp](../juce/src/MainComponent.cpp) 在同步播放数据时传入选中轨道。[AudioEngine.cpp](../juce/src/AudioEngine.cpp) 的 `rebuildLoadedClips` 在轨道复用后设置临时监听范围，`getNextAudioBlock` 的重叠计算和混音、`pendingAudioInRange` 的等待检查按此过滤。入口为 [EditingMixAudioSmoke.h](../juce/src/tests/EditingMixAudioSmoke.h) 的 `--smoke-editing-mix-audio`。见[行为和验证](MIGRATION-031.md#material-playback)。

**发音身份切换**　[详细参数](../juce/src/NativeMaterialWaveformEditor.cpp) 与 [发音总览](../juce/src/MaterialAnnotationEditor.cpp) 共用 [editPronunciationKind](../juce/src/PronunciationTiming.cpp)。退出过渡形态时清理中点及自动分区，保护手工元音、源边缘窗口。运行 `--smoke-native-transition-detection <测试目录>` 检查 [身份往返测试](../juce/src/tests/NativeTransitionDetectionSmoke.h) 中的 `kind_*` 结果。[迁移记录](MIGRATION-031.md#material-kind)

**删除素材音符**　[SpliceEditor::deleteSelection](../juce/src/SpliceEditor.h) 统一处理 Delete、Backspace、删除按钮和菜单。它直接调用 [ProjectModel::cutNativeAudioNotes](../juce/src/ProjectModel.cpp) 裁去播放区间，保留剪贴板。定向测试见 [SpliceSmoke.h](../juce/src/tests/SpliceSmoke.h) 的 `delete_short_*`、`delete_tail_*` 与 [WrenchSyncSmoke.h](../juce/src/tests/WrenchSyncSmoke.h) 的删除用例。[迁移记录](MIGRATION-031.md#splice-delete)

**素材轨道右键菜单**　[SpliceEditor.h](../juce/src/SpliceEditor.h) 的 `mouseDown` 记录鼠标按下时的屏幕位置和编辑时间。`contextMenu` 与空白区粘贴入口共用 `popupAt`。菜单命令仍用时间参数，轨道头另走 `laneMenu`。回归入口为 [SpliceSmoke.h](../juce/src/tests/SpliceSmoke.h) 内的 `splice_popup_*`，执行 `--smoke-splice-editor <测试目录>`。见[验证记录](MIGRATION-031.md#splice-popup)。

**UTAU 与 DiffSinger 互换**　轨道菜单由 `MainComponent::addEditorTypeMenu` 构建，`selectTrackEditor` 按目标轨 ID 调用 `ProjectModel::setTrackEditingType`。音高偏移在 `PianoRollComponent::pitchLineBreaks` 与 `AudioEngine.cpp` 的 `prepareVoicebankPitch` 处理。见[回归入口](MIGRATION-031.md#score-switch)。

**MIDI 与新建 UTAU 轨道**　默认模式在 `ProjectModel.cpp` 的 `configureNewTrackType`。整份、单轨分别走 `addMidiFile` 和 `addMidiTrack`，界面在 `MainComponent::addMidiTrackFrom` 定位到第一条新轨。见[回归入口](MIGRATION-031.md#midi-mou)。

**绘制 UTAU 音符**　从 `MainComponent.cpp` 的 `drawNoteButton` 进入 `PianoRollComponent::beginDrawingNote`，松键后由 `ProjectModel::addNoteFrom` 提交。图标在 `Theme.cpp`，界面检查在 `tests/ProjectSafetySmoke.h`。

**五音版**　[合入与验证记录](MIGRATION-031.md#fbfq-1225)。嵌套分割看 `ProjectModel.cpp`，音频复制看 `NativeAudioClipboard.h`，扳手同步看 `MainRegistrationView.inc`，拼接音高看 `SpliceEditor.h` 和 `SpliceModel.inc`，实时混音看 `MainComponentMcp.cpp` 和 `AudioEngine.cpp`。DiffSinger 入口为 `backend/DiffSingerRenderer.cpp`，转入 `backend/DiffSingerNative.cpp` 与 `backend/DiffSingerLexicon.cpp`。

**变调菜单显示名称**　[辅伴赋曲](../juce/src/FbfqLabels.h) 的 FBFQ·羽 对应 `mld5`，FBFQ·角 清脆对应 `mld3`，FBFQ·角 平滑对应 `mld3-smooth`。下文保留历史名称。

121：扳手实时对应工程音符。入口 `MainRegistrationView.inc`（`showPlacementInRegistration`、`commitRegistrationEdit`、`refreshRegistrationFromProject`），诊断 `--smoke-wrench-sync <输出> [工程]`。125：辅音碎片合并见 `NativeFragmentJoin.h`，换轨与整组移动见 `ProjectModel::moveSpliceNotes`，诊断 `--smoke-splice-editing`。124：拼接素材音高见 `NativeTrimSource.h` 的 `adoptSplicePitch`，诊断 `--smoke-splice-pitch`。122：跨片段分段见 `registrationPieces` 与 `ProjectModel::editWrenchPieces`。

120：DiffSinger 改为 `DiffSingerNative.cpp`／`DiffSingerLexicon.cpp` 进程内 ONNX，不再启动 Python；参考对比见 `tools/diffsinger-native`。

117 最终：`MainMaterialCycleSmoke.h` 区分真实手绘保护和未手绘对照。严格 86/86；外部记录 `qa117l-all.json`、`consonant-117.csv`。具体限制见迁移台账。

117 续：`PianoRollComponent` 的 `virtualExpandItem` 显示只读贡献区间；`ProjectModel::setNotesPortamento` 区分纯乐谱与物理录音。DS 歌手及工作台本体验收按用户要求暂缓。

117 外部 MCP 单轨纯混音：`MainComponentMcp.cpp` → `ProjectModel::applyTrackMix`，状态 `preparation_generation` 可用于核对混音不重排准备。

117：真实工程路径由 `SpliceSmoke.h` 的隔离夹具接入，模型比对见 `FullSourceFcpeSmoke.h`；日语窗口同一工程冲突与重开文档分别处理。

116：`cutNativeAudioNotes`、`editAcrossHardSeamsLocked` 和 `I18n::translationFile`；并排运行使用独立语言表。`AudioEngine::rebuildLoadedClips` 按请求冻结公共依赖，严格 81 项通过，另行联调待验。

115 统一构建与离线结果以 [台账](MIGRATION-031.md) 为准，替代以下各项开发中的待测状态；外部运行依赖与实机仍未验收。

QA：`tools/run-editor-smoke.py` 新增 `ds-jobs`、`native-separation-ui`、`native-note-copy-paste`、`native-partial-cut-move`、`native-partial-cut-drag-gesture`。外部输入与实机要求见交接第 5 节。

G1c52c：`MainJapaneseAutoAnnotation.cpp` 处理标注会话与工程切换；`ModelessWindows::showExisting` → `windowLayout::revealTitleBar` 恢复离屏工具窗。真实模型与显示设备待统一验收。

G1b7：`MainComponent::saveProjectWithMaterials` 汇合同步与 MCP 保存，异步入口 `saveProjectAsync` 同样通过 `ProjectModel::saveWithPendingTts` 迁移录音及更新引用。

N2h：`MainComponent::scheduleAnalysis` 的任务身份与取消保护；`linkCopiedAnalysis` 和 `deliverCopiedAnalysis` 仍负责复制期间的收尾交付。

N1j：`PianoRollComponent::openPaintedNoteMenu` 负责音身右键命中，`showNoteContextMenu` 处理锚点和异步作用域，F6 和主工具复用。

V2m：`MainComponentMcp.cpp` 的 `editor_cancel_job`、`checkLiveDsJobs`、`pollLiveMcp` 处理取消、作用域与待播，实时播放和文件导出分别计算指纹。待统一验收。

115 续：`NativeAudioClipboard.h` 收集选区内部连接与完整虚拟组，`insertNativeAudioClips` 重建引用。相应验收用例位于 `NativeNoteSeparationSmoke.h` 和 `SpliceSmoke.h`，待统一运行。

115 续：两视图 F6 共用 `ProjectModel::nativeSeparationState` / `setNativeSeparationHard`；`editAcrossHardSeamsLocked` 首次位移时拆分，`NativeCoupledSelectionMove.h` 负责恢复后的联动。复制与粘贴走 `MainComponent::copySelectedNotes` / `pasteCopiedNotes`，不写入原录音。

115 待合批：`AudioEngine::updateTrackMix` → `mixSequence` → `getNextAudioBlock` 统一混音快照；`cancelSupersededPlayback` 与 `finishPendingEditingMixPlayback` 区分纯混音和音乐修改。已推送的 `0.32-rc1` 对应 114，不含此项。

114：`tests/WavExportSmoke.h` 的 `diagnosticIsolatedExport` 覆盖写入中途取消和播放回调交错；扩展组同时检查虚拟连接播放/导出一致性、MIDI 导出范围和编辑混音。

113：界面 F8FQ-A = `mld5`，F8FQ-B 清脆 = `mld3`，平滑 = `mld3-smooth`。历史文档和命令继续使用内部标识。

112：`project-voicebank-assets` 和 `asset-search` 加入扩展组。自动识别是唯一格式来源，不能因历史诊断恢复手动覆盖。交接范围见 [验收记录](AGENT_HANDOFF.md#qa112)。

111：`Main.cpp` 的 `ust-pitch` 明确 UTAU，`ust-import` 验证替换谱面历史；素材别名与分区检查见 `MaterialBindingSmoke.h`、`MaterialInsertionSmoke.h`。扩展验收不含缺失的 WCSNDM 实测。

110：`--check-mld-consonant-clocks` → `tests/ConsonantClockCheck.h`，再用 `tools/check-consonant-clocks.py` 独立检查 PCM，见[辅音时钟验收](CONSONANT-CLOCK-110.md)。

109：`TrackListComponent::onMixPreview` / `ProjectModel::onlyTrackMixSince` → `AudioEngine::updateTrackMix` → `LoadedClip::mix`，混音控制不触发项目准备；音乐编辑仍按原有播放保护延后。

108：`SpliceEditor::onSelection` 静默同步调音选区；`gain` 为音符、`clipLevel` 为独立片段。未调音拼接导入由 `resizeNativeNoteEdge` 复用 `splice::retimeOwner`。

107：`SpliceEditor::envelopePicker` → `PianoRollComponent::applyEnvelopePresetToSelection` → `ProjectModel::setNotesAmplitudeEnvelopes`。显示 `displayedNoteEnvelope`，原声轨 `LoadedClip::rawSpliceEnvelope`，见 `SpliceSmoke.h`。

106：`backend::openProjectReader` 为播放与缩略图提供无外部转码的读取路径；分析侧 `createAudioReader` 保留转码后备。压缩源共用分代 PCM，`audioReaderPending` / `audioReaderFailed` 区分未完成与失败。

105：`nativeSeamAt` 定位 F6 同一录音边界；`sourceTrillCuts` 以源时钟找峰谷。`planNativeNoteJoin` 仅重建已证明的原始接缝。空隙折叠只针对链接代理的无音频区间。

104：`PianoRollComponent::requestTimePreview` → `ProjectModel::projectTimingGesture` → `stretchSelectedTiming` → `planNativeNoteMove`；双选共边和多音尾部缩放共用 dev 的预览与提交。虚拟组、物理耦合来源不替换原路径。

103：`restoreLegacyNativeSourceUsages` 只在载入旧工程时推断来源；`native-separation-ui` 传录音，`legacy-native-source-usage` 和 `native-gap-stretch` 传新目录及可选工程。六个新增入口均待集中测试。

102：`UtauNoteWaveform::PrefixMix` → `PianoRollComponent::drawUtauNoteWaveforms`，仅同一次渲染的自动交叠窗口。五个真实声库相关诊断参数见迁移台账第 102 层，尚未运行。

101：`NativeAutoMaterialDiagnostics.cpp` 接入 `native-auto-material` 及 `material-library-flow`；`Main.cpp` 接入手工拼接、自动选材 UI 和收藏。全部待集中测试，真实输入仅最终验收。

100：`--smoke-material-source-cache <新目录>` 串联模型身份和 dev 缓存；`--smoke-main-community <目录>` 复用社区导入主窗。均待集中测试，99 层旧程序不可调用新参数。

99：`AssetManagerComponent::setProjectVoicebanks` 处理嵌套录音临时目录；`ensureSearchFiles`、`requestManifestLoad` 分别隔离旧工程与旧请求。`--smoke-asset-context`、`--smoke-project-material-memory` 均传新目录。剩余入口见 [99 清单](cli-pending-099.tsv)。

98：`JapaneseAnnotationBatch::verifyAppend` 供主窗和实际发布复用。上游 `--smoke-main-japanese <输出> <录音> <模型>` 与 dev `--smoke-main-japanese-annotation <输出> <模型> <录音>` 顺序相反，真实运行留验收。

97：`AssetManagerComponent::onJapaneseMaterialLanguage` → `MainComponent::registerJapaneseMaterialLanguage` → `material_japanese::publish`。`--smoke-material-language-ui <新目录>` 只用人工别名，不调用推理。

96：`MaterialJapaneseLanguage.h` 的 `prepareMaterialJapanese` → `JapaneseNoteAsr`；`--smoke-material-japanese-fixture <新目录>` 注入识别结果，真实 `--smoke-material-japanese-language <新目录> <录音> <模型>` 留验收。

95：`OttoMaterialIO::Audio::originalLanguage` 按变体持久化，`AudioReplacement` 未指定保留，`JapaneseAnnotationBatch` 只写新变体，`AssetManagerComponent` 缓存显示。无模型检查 `--smoke-material-language-fixture <新目录>`。

94：`MainJapanesePronunciation.cpp` 管理日语文字预览与选区校验。`--smoke-japanese-modes <新目录>` 不加载模型；`japanese-dialog`、`japanese-safety`、`japanese-packaged` 需要真实输入，留验收。

93：`MainComponent::cancelSupersededPlayback` 校验待播范围；`SettingsComponent::resamplerPicked` 统一设置回调。`run-editor-smoke.py --only selection-transport-fixture output-selection utau-resampler-settings voicebank-multiselect` 仅用临时目录与路径占位。

92：`MainComponent::armSelectionPlayback` → `PianoRollComponent::selectedNotesTimeSpan`。中间用 `--smoke-selection-transport-fixture`，空歌词钢琴、实际钢琴播放、UTAU 选区播放三项仅最终验收。

91：中间检查 `--smoke-ds-timing-fixture`、`--smoke-ds-history-fixture` 均传新目录。`--smoke-diffsinger-timing-selection`、`--smoke-diffsinger-history-playback` 需要真实输入，留最终验收。

90：`PianoRollComponent::batchLyricTargets` → `showBatchLyricDialog`，仅原生单音延续整句；`--smoke-utau-selection-scope <新目录>` 使用禁用合成的选区编辑夹具。

89：`AudioEngine::OutputWatch::observe` → `pollPlaybackOutput` → `MainComponent` 定时器。中间验证仅用 `--smoke-output-watch-fixture <新目录>`；`--smoke-playback-recovery` 会操作本进程真实设备并调用外部重采样器，留最终验收。

88：`AudioEngine::exportWavPinned` 对播放中直接导出隔离混音；`getNextAudioBlock` 截止到选区末采样。`--smoke-project-sharing` 增加无设备、无合成的临时伴奏 PCM 对照，非速度测试。

87：`MainComponent::askToKeepTtsMaterials` → `finishTtsMaterialChoice` → 后台复制 → 消息线程复核保存点后继续。`--smoke-unsaved-project` 验证失败中止与保存后打开顺序。

86：`ProjectRecovery::entries` → `restore` → `ProjectModel::decodeProjectState`，普通文件和内存导入不继承 TTS 暂存身份。复核 `--smoke-tts-transfer`、`--smoke-unsaved-project` 和 `--smoke-project-safety`，均需独立设置及新目录。

85：`ProjectModel::readSnapshot` 按修订号共享 `publishedRead`，无修订变化的写入必须在锁内失效。`--smoke-project-sharing <新目录>` 为纯正确性夹具，不运行测速或真实合成。

84：`MainComponent::applyPendingTrackEditorView` 按时间而非像素同步上下视口；`finishProjectLoad` 先调用 `TimelineComponent::prepareViewExtent`。`--smoke-track-views` 覆盖原生、UTAU、DS 及恢复，`--smoke-save-point` 检查空白关闭与撤销至已保存状态。

83：`TimelineComponent::mouseUp` 区分片段数字单击与拖动。`--smoke-decibel-input`、`--smoke-track-reorder` 各取新目录；`--smoke-pane-split set` 和 `restore` 必须在两个进程共用同一份全新隔离设置，不能指向用户偏好。

82：[三版命令差异](cli-review-082.tsv)。`--smoke-duplicate-track <新目录> [临时工程]` 复测复制、另存、重开与 MIDI 对照。钢琴项目检查和 MLD3 Smooth 有实际发声路径，不用于中间合成。

81：命令修改后先 `python -B tools/generate-interface-reference.py`，核验 `--verify-index`，再构建。`python -B tools/run-editor-smoke.py --exe <隔离程序> --output <外部新目录> --profile maintenance --strict --verify-index` 先查二进制再跑维护组。未验收不使用 all 或其他引擎组。

80：以[实际接口及命令索引](AI_API_REFERENCE.md)为准。`python -B tools/generate-interface-reference.py --verify-index` 和 `python -B tools/test-interface-index.py` 均为静态核对，不向程序传递未知开关。旧表格仅供追溯。

79：`build-windows-native.ps1 -Offline -YamlSource <yaml-cpp> -BuildDirectory <新目录> -Jobs 16` 用于独立完整构建，参见 [离线配置](windows-build.md#build)。

78：`tools/ci-model-free-resources.sh` 只用于 GitLab 无模型构建资源检查；GitHub 对应逻辑在 `windows-build.yml`。两者不可替代正式 full/light。旧单包入口已移除。

77：`python -B tools/audit-profile-policy.py` 仅静态核对 [双版本规则](packaging.md) 和 DS 等共享输入。未验收不调用分包命令或真实安装目录。

76：`tools/build-isolated.ps1 -BuildDirectory <build> -Profile Check05 -CheckOnly` 先预检；去掉 `-CheckOnly` 执行 16 线程 Ninja。仅用于已有专用清单，参见 [Windows 构建](windows-build.md)。

75：`tools/source-inventory.py <历史目录> <层号> <外部新文件>`；加 `--check` 核对既有输出。见 [源码状态](SOURCE_STATUS.md)。指定层号不是产品版本或提交号。

74：`tools/audit-external-inputs.py <build> <Check05>` 只读校验 Windows 离线缓存和运行库，见 [外部输入与声明](external-inputs.md) 及 [指纹](external-inputs.tsv)。

73：`tools/hamood_audio/arrange_continuous_harmony.py --input <音符JSON> --output <新JSON>` 为标准库离线编配工具。输入 `notes` 各含 `id/midi/start_seconds/duration_seconds`；可选 `evidence` 以目标 MIDI 字符串为键，值含 0..1 的 `quantile/occupancy/mean/lead/chord/support`。`tools/test-hamood-plan.py` 提供示例。输出区分编配衔接与证据支持，非原曲还原，不接入自动渲染。

72：`tools/hamood_audio/verify_kara2_portable.py` 仅用于最终验收，要求 `--runtime`、`--input` 和全新 `--output`，`--start` 指定 22 秒片段起点。中间检查只运行 `tools/audit-hamood-inputs.py`，不推理。

71：`python -B tools/audit-hamood-inputs.py` 静态分类 HAMOOD 入口并核对 KARA2 文件名与校验值，不导入模型或执行旧工程脚本。编辑器入口见 `HamoodAudio.h::analyse`。

70：`python -B tools/audit-build-inputs.py` 检查 [显式构建与许可指纹](build-inputs.tsv)。后续源码变化必须复核后用 `--write` 更新快照，再无参数检查；不配置、下载或安装依赖。

69：`tools/audit-ui-translations.py::unique_aliases` 只生成内存候选；`docs/translation-alias-review.tsv` 记录 51 个冲突名。`--smoke-translation-file` 验证旧表优先级与场景译文。

68：`tools/audit-ui-translations.py::catalog_data` 共用外部词库解析，`python -B tools/test-translation-aliases.py` 验证优先级与旧表。精简副本和历史内嵌词表已移除，运行时只使用主表。

67：`resources/lang/translations.tsv` → `I18n.cpp` → FLAG、OTO 等界面。`python -B tools/validate-translations.py resources/lang/translations.tsv`，再分别运行 `--smoke-translation-file`、`--smoke-file-only-translation-ui`，各用全新目录。

66：`WindowLayout.h::dialogBounds` → `MainComponentHamood.cpp`、`SettingsComponent::openAdvancedAudioPanel` 和高级包络；`--smoke-track-views` 与 `--smoke-hamood` 各用独立目录。

65：`CodexChatTransport::run` → `LocalAiTurn.cpp::tuningProgram`；独立模式仍为 `localAiExecutablePath`。`--smoke-ai-tool-contract <新目录>` 仅用空文件检查启动路径，不执行夹具。

64：`AiChatPanel::resized`、`LocalAiPanel::switchMode`、`LinkedChatHistory::mergePage`。`--smoke-ai-tool-contract <新目录>` 现含离线面板和纯内存历史，不使用会读取外部记录的旧 `local-ai` 入口。

63：`MainComponentAi.cpp::capabilities/bindEditorRequest` → `AiChatSession::execute`。`--smoke-ai-tool-contract <新目录>` 仅验证调音工具权限，不启动独立客户端或读取历史。

62：`tools/HachiAI.ps1` 默认 `--mcp-live-background` → `Main.cpp` → `LiveMcpBridge::runProxy` → `handleLiveMcp`。`juce/tests/mcp_proxy_modes.py` 仅使用私有模拟邮箱，参数为程序、全新目录和 PowerShell 路径。

61：`MainMaterialSourcePicker.inc::liveMaterialChoice` 与 `MainComponentMcp.cpp::native_curve_preview`；`--smoke-material-owner`、`--smoke-mcp-transport-guard` 各用独立新目录，验证候选与曲线的过期拒绝。

60：`backend/McpServer.cpp::validCurveRows` 和 `dispatch` 负责点数据及目标校验；`--smoke-mcp-transport-guard <新目录>` 同时验证独立分发和实时目录。

59：`MainComponentMcp.cpp::native_engine_preview` → `native_tuning_audition/native_tuning_commit` → `ProjectModel::setTrackPitchAlgorithm`。`--smoke-mcp-transport-guard <新目录>` 验证无音频引擎切换契约。

58：`McpServer::resolveUtauRenderSelection` 是实时与独立 `utau_render_selection` 的共同入口；`--smoke-mcp-transport-guard <新目录>` 覆盖空选、整工程与无效身份，不触发声库合成。

57：`MainComponentMcp.cpp::toolsForWindow/validateValue/handleLiveMcp`；`--smoke-mcp-transport-guard <新目录>` 导出运行时 `tools.json`，整理为 `docs/mcp-live-tools.json`，与独立 `--smoke-mcp-schema` 分开核对。

56：`MainComponent::placeClipBlock` → `ProjectModel::duplicateClips` → `duplicateGraphLocked`。`--smoke-timeline-selection`、`--smoke-duplicate-track` 各用独立新目录。

55：`ProjectModel::duplicateClip/duplicateTrack` → `DuplicateTrack.inc::duplicateGraphLocked`。`--smoke-duplicate-track` 和 `--smoke-native-consonant-merge-model` 各用新目录，核实子片段与档案独立性。

54：`NativeAudioOverlap.h::completeClipRoutes` → 时间线预览和 `ProjectModel::moveClips`；`duplicateClip` 校验粘贴目标。`--smoke-duplicate-track` 与 `--smoke-timeline-selection` 各用独立新目录。

53：`ProjectModel::removeTrack/removeClips/removeNotes` → `detachRemovedOwners`；`--smoke-duplicate-track <新目录>` 覆盖删除、参考谱与撤销。

52：`TrackListComponent::updateReorderTarget` → `ProjectModel::moveTrackBefore/exchangeTrackOrderLocked`。`--smoke-duplicate-track` 和 `--smoke-clip-length` 各用新目录，覆盖参考谱联动及拖放取消。

51：`TrackListComponent::mouseDown` → `MainComponent::showTrackMixDialog`，片段入口 `showClipGainDialog`。`--smoke-clip-length <新目录>` 含读数分流与精度测试。

50：`ParameterLaneTabs` → `MainComponent::setEnvelopeLane` / `PianoRollComponent::setBottomControlHeight`。`--smoke-track-views <新目录>` 包含标签和右下缩放控件避让。

49：`WindowLayout.h` → `MainWindow::fitToDisplay` 和 `ModelessWindows::show`。`--smoke-track-views <新目录>` 含主窗与对话框几何测试。实际跨屏验收另行执行。

48：`tools/tts-plugin/test-offline.py` 验证候选句、布局、裁剪和音色预设辅助逻辑。外部工作台边界见 `docs/tts-generator-plugin.md`；无需安装或打包即可运行离线测试。

47：`AssetManagerComponent::setProjectHidden/restoreHiddenMaterials` → `saveProjectFolders` 和 `rebuildTreeRows`。`--smoke-tts-transfer <新目录>` 覆盖工程隐藏、搜索与恢复。

46：`MainComponent::askToKeepTtsMaterials` → `TtsMaterialExport.h`，恢复归属见 `ProjectData::ttsStagingId`。`--smoke-save-point`、`--smoke-tts-transfer` 各用独立新目录和隔离设置。

45：`TtsMaterialMove::pendingFolder` → `ProjectModel::saveWithPendingTts/adoptTtsSave` → `MainComponent::finishProjectSave`。`--smoke-tts-transfer <新目录>` 覆盖首次迁移和回滚；保留暂存原件。

44：`AssetManagerComponent::folderActionsMenu` → `openTtsGenerator` → `importGeneratedAudio` → `registerProjectFolder`。`--smoke-tts-transfer <新目录>` 验证已保存工程 WAV 注册、碰撞与失败回滚。

43：`AssetManagerComponent::registerProjectFolder` → `ProjectModel::setMaterialBrowserState`，独立于全局 `registerMaterialRoot`。`--smoke-tts-transfer` 包含工程切换、旧目录、保存点与重开。旧手动 OTO 断言冲突见台账 43。

42：`TtsGeneratorPlugin.inc`（由 `AssetManagerComponent.cpp` 单次包含）、`TtsPluginLocation.h`、`tools/tts-plugin/hachi_bridge.py`。`--smoke-tts-transfer <新目录>` 使用预制 WAV，既不启动插件也不登记用户素材。

41：`MainComponent::linkCopiedAnalysis` → `deliverCopiedAnalysis`；`--smoke-analysis-delivery <新目录>` 在后台队列分批交付预制音符，不启动推理。

40：`ProjectModel::finishImportLocked` → `transferHistoryLocked`、`ProjectRecovery::tick`。`--smoke-project-safety` 与 `--smoke-save-point` 分别传新目录，覆盖分音晚于工程快照的情况。

39：`ProjectModel::duplicateClip/duplicateTrack` → `MainComponent::linkCopiedAnalysis` → `setClipAudioAnalysis`。`--smoke-material-owner <新目录>` 包含分析中多接收者模拟。

38：`MainComponent::scheduleAnalysis` → `ProjectModel::restorePendingTrimAnalysis` / `completeMaterialSourceAnalysis`。`--smoke-material-source-replacement <新目录>` 检查普通与精确缓存隔离、结构撤销和换文件。

37：`MainComponent::applySelectedNoteParameter` → `ProjectModel::setNoteGains` → `saveLevelsLocked` / `transferHistoryLocked`。`--smoke-clip-length <新目录>` 含多音连续拖动与迟到源分析。

36：`ProjectModel::saveClipFieldLocked` → `transferHistoryLocked`，`ClipData::requestedMute` 区分分析静音和用户选择。`--smoke-clip-length <新目录>` 含迟到源音高与片段混音回退。

35：`ProjectModel::saveVirtualGroupLocked` → `recordHistoryLocked` → `transferHistoryLocked`。`--smoke-native-virtual-pitch-edit <新目录>` 验证混合历史和迟到预测。

34：`PianoRollComponent::showConnectionPitchPointMenu` → `ProjectModel::generateNativeVirtualPitch` 支持精确接缝 ID；实体重叠见 `resolvedConnectionPitchCurves`。模型与请求验证用 `--smoke-native-virtual-generate-pitch`、`--smoke-native-virtual-pitch-request`，各用新目录。

33：`MainComponent::materialViewCurrent` → `MainMaterialSourcePicker.inc` 与 `finishMaterialPronunciationInput`。`--smoke-material-owner <新目录>` 含模拟选区变化与旧会话拒绝，不运行真实声库。

32：`PianoRollComponent::cancelToolGesture` 由切工具、轨道、源编辑和 Esc 共用。`--smoke-time-handles-mld5 <新目录>` 包含跨工具撤销及后续编辑验证。

31：`PianoRollTimeHandles.inc::timeMouseDown/finishTimeHandle` → `NativeTimeHandleEdit.inc::editTimeHandle/editTimeHandles`。中间验证仅 `--smoke-time-handles-mld5 <新目录>`，原 `--smoke-time-handles` 涉及其他引擎，留待最终验收。

30：`ProjectModel.cpp::readStoredWcsTone` 仅处理工程兼读；`ProjectModel::exportUst` 在副本上把 USTX 来源转为单轨 UST，不回写 USTX。`--smoke-wcs-dialect`、`--smoke-ustx-importer` 各传一个新目录。

29：`MainComponent::checkLiveDsJobs` / `liveMcpDocumentChanged` → `AudioEngine::expectWaveformDocument`。`--smoke-ds-jobs` 和 `--smoke-ds-history-fixture` 各传新目录，模拟过期任务及旧图迟到发布。

28：`MainComponent::stopEditorTransport` / `cancelPendingMcpPlayback` → `pollLiveMcp` 核对文档与准备代次。`--smoke-mcp-transport-guard <新目录>` 使用空工程检查任务状态，不播放音频。

27：`MainComponent::validateDsScope` 供窗口与 `handleLiveMcp` 共用。`--smoke-ds-scope <新目录>` 在进程内验证局部请求、选区失败和清除边界，不调用推理。

26：`PianoRollComponent::prefixBadges` 共用绘制与拾取几何，`PianoRollPointGroup.h::mouseDown` 拦截标记，`mouseDoubleClick` 编辑歌词。`--smoke-prefix-pair <新目录>` 包含 UTAU 三模式及预制 DS 音素右键检查。

25：`PianoRollComponent::applyNoteMenuChoice` → `ProjectModel::insertPrefixNote` / `mergeNotes` → `mergeUtauPitch`。`--smoke-prefix-pair <新目录>` 见 `tests/PrefixPairSmoke.h`，仅模型和请求，不同于带音频的 `--smoke-prefix-note`。

24：`UtauPitchPlan` / `utauPointCurves` → `AudioEngine.cpp::projectTrackPitchImpl` → `PianoRollComponent::pitchAnchorsFor`。用 `--smoke-host-pitch-projection <新目录>` 检查相邻手绘端点与显示边界。

23：`AudioEngine.cpp::hasUstPitchLead` → `projectTrackPitchImpl` → `ProjectedNotePitch::ustTakeoverSeconds`；钢琴卷帘 `pitchLineBreaks` / `pitchHandleOffered`。`--smoke-host-pitch-projection <新目录>` 包含 Mode 2 实际文件导入和重开。

22：`AudioEngine.cpp::prepareVoicebankPitch` → `makeUtauRequest` → `backend::UtauPitchTimeline::bind`；`--smoke-host-pitch-projection <新目录>` 验证跨片段头尾、局部选区与速度继承，不做合成。

21：`MainComponent::outputEngineItemChosen(108, …)` → `ProjectModel::setTrackPianoPreview`；`AudioEngine::selectAllRenderedUtauNotes` / `blankPianoEligible` 只拓展无选区试听。`--smoke-ds-history-fixture` 和 `--smoke-track-editing-interfaces-ui` 各传一个新目录。

20：`AudioEngine::selectAllRenderedUtauNotes` → `rebuildLoadedClips` → `DiffSingerHistory.inc` → `refreshUtauWaveformSnapshot`。`--smoke-ds-history-fixture <新目录>` 为预制采样夹具，不运行模型。

19：`MainComponent::addEditorTypeMenu` / `selectTrackEditor` → `ProjectModel::setTrackEditingType`，轨头显示见 `TrackListComponent.cpp`。`--smoke-track-editing-interfaces-ui <新目录>` 检查三类界面、五个选项、只读切换和定向修改。

18：`ProjectModel::setTrackEditingType` 显式转换，与 `setTrackVoicebankDirectory` 分开；`applyDiffSingerParameters` 校验整批后按通道替换。`--smoke-diffsinger-parameters <新目录>` 不传真实声库，仅模型/编辑器/请求测试。

17：`ClipParts.h::exactMaterialOwner` → `MainComponent::resolveSelectedMaterial` / `MainMaterialSourcePicker.inc`；`--smoke-material-owner <新目录>` 见 `tests/MaterialOwnerSmoke.h`。语音源通过 `forVoicebankSample`，原生按物理子片段时钟定位。

16：`clipContextMenu` → `ClipEditDialog` → `ProjectModel::setClipEditableLength`。不要用 `resizeClip` 代替编辑外框，它会改变音乐计时。`Main.cpp` 注册 `--smoke-clip-length <新目录>`，用例见 `tests/ClipLengthSmoke.h`。

15：`ProjectModel.cpp::stageJoinedVirtualBake` 复用 `overlayNativeVirtualSingleLine` 和 `stageNativeVirtualPitchTarget`。`--smoke-joined-vibrato` 包含真实鼠标事件、工具切换、虚拟组重开及 MLD5 前后波形。

14：`JoinedVibrato.h` 分组与参数复制，`JoinedVibratoBake.h` 将颤音转换为可编辑曲线；`ProjectModel::setNotesVibrato` 和 `bakeNoteVibratoIntoPitch` 为模型入口。`Main.cpp` 注册 `--smoke-joined-vibrato <新目录>`，仅音频部分用 MLD5。

13：`PianoRollComponent::setFocusedTrack` → `MainComponent::rememberTrackEditorView/restoreTrackEditorView` → `ProjectModel::setTrackEditorView`；`--smoke-track-views <新目录>` 见 `tests/ProjectSafetySmoke.h`。视图状态不作为音乐变更，选区仅会话内有效。

12：`MainComponent::duplicateTrackFromMenu` → `ProjectModel.cpp` 包含的 `DuplicateTrack.inc` → `backend/UstExchange.h::remapBaselineNotes`。`Main.cpp` 注册 `--smoke-duplicate-track <新目录>`；同步运行 `--smoke-native-consonant-merge-model` 和无外部探针的 `--smoke-ust-fidelity`。

11：`AudioEngine::configuredUtauResampler` 统一路径判定；`applyUtauOutputPreferences` 区分显式配置和随附工具，`SettingsComponent::updateUtauResampler` 保持手动选择。`Main.cpp` → `tests/OutputSelectionSmoke.h`：`--smoke-output-selection <新目录>`，仅检查设置和持久化。

10：`backend/UstxImporter.cpp` → `ProjectModel::addUstFile` → HJPX；`--smoke-ustx-importer` 现在含模型继承、撤销和重开，`--smoke-ustx-pitch-corners` 保留 dev 折点。`MainComponent`、`SettingsComponent` 共用 `VoicebankFolderChooser`，目录历史由 `--smoke-track-types` 核对。

09：`flagCurveFitsNote` 校验归属，`AudioEngine.cpp` 的 `WcsFrameSampler` 与 `fitResamplerCurve` 分别处理原生和语音请求；`--smoke-wcs-dialect` 同时覆盖请求数据。独立 LLSM2 / PSOLA 非目标；旧长度诊断实际是 WCS K2，改名 `--smoke-wcs-k2-length`，仅最终验收可运行。

08：`Main.cpp` → `tests/WcsDialectSmoke.h`（`--smoke-wcs-dialect <新目录>`）→ `ProjectModel.cpp` 方言读取、音色投影与重开；不调用合成器。进度报告必须列出未完成项和已做未验收项。

按[清单](CHANGELIST-031.md)和[回退手册](AGENT_HANDOFF.md)核对每层 TSV 与源码，旧行号不是证据。`Main.cpp` 注册 `--smoke-isolated-export`、`--smoke-save-point`、`--smoke-project-safety`、`--smoke-auto-crossfade`。`NativeMaterialWaveformEditor` 是原生入口，`OtoWaveformEditorComponent` 是语音入口；`ProjectModel::savePoint` 不能替代异步 revision。`tools/migration_history.py` 管理离线相邻层。任何新入口必须补齐三方对比和逆向验证。

## 276：拼接淡入淡出

`NativeVocalEnvelope.h::bindSpliceFades/remaining` 仅在混音与显示投影中分配已配对的淡入淡出；`SpliceEditor` 复用原毫秒框。`VocalEnvelopeProject.h` 写 `-SpliceFades.hjpx`，替代 275 的窗口副本。

## 275：人声包络

`NativeVocalEnvelope.h`：音符、片段、交接、显示。`NativeLevelEnvelope.h`：源窗口测量和缓存。`tests/VocalEnvelopeProject.h`：`--native-vocal-envelope PROJECT OUT [write-copy]`。[说明](vocal-envelope-275.md)

## 274：原生编曲与锁定播放版本

`TimelineComponent::paint`、`SourceWaveformPreview.h` 管理概览；`MainComponent::syncAudioSnapshot/flushStoppedSong` 负责停播更新；`ProjectModel.h::visibleWcs` 控制三个选择入口。验证 `--smoke-splice-editor`、`--smoke-editing-mix-menu`、`--smoke-mld5-render-order-ui`、`--smoke-wcs-native`。[说明](native-playback-274.md)

## 273：原生工具栏和简洁图层

`EditorToolBank.h` 负责长按、拖选、单列弹层；`MainComponent::configureNativeTools/reflectNativeTools` 负责命令与状态；`Theme.cpp` 复用现有图标并增加同网格工具图形。`SpliceSmoke.h` 验证实际绘制、原谱开关和工具切换。见[说明](native-tools-273.md)。

## 272：调音显示与局部试听

`MainComponent` 的 `viewOptionsFrom / applyViewOptions / applyEditorViewChoice / menuItemSelected`、`PianoRollComponent::drawNativeNoteWaveforms / paintVirtualConnections`；`AudioEngine::rebuildLoadedClips / pendingAudioInRange / getNextAudioBlock`、`PlaybackRenderQueue::endUpdate`、`Mld5AnalysisBank`。`--smoke-live-edit OUT [HJPX]`、`--smoke-engine-view-capabilities OUT`、`--smoke-splice-editor OUT`。见[说明](native-tuning-272.md)。

## 271：跨进程分析缓存

`backend/NativeAnalysisCache.{h,cpp}` 管理有界内存、内容键、临时文件替换及校验。`backend/Mld5AnalysisBank.h` 与 `third_party/mld5-re/src/spectral_frame.*` 仅复用掩膜前的精确加窗 FFT；`backend/WcsAnalysisCache.*`、`third_party/wcs_k{0,1}/analysis_cache.inc` 读写源声学模型。`tests/AnalysisCacheSmoke.h`：`--smoke-analysis-cache` 和 `--smoke-cache-project`。[操作与验证](native-analysis-cache-271.md)

## 270：原生时间锚点与起音工具

`NativeTimeHandles.h`：物理归属、可动范围、实际起音区间。`NativeTimeHandleEdit.inc`：`ProjectModel::editTimeHandle` 和同次撤销的 `editTimeHandles`。`PianoRollTimeHandles.inc`：两种工具的手势、提示及选择；F5 顺序在 `PianoRollComponent::editorShortcuts`。`tests/TimeHandlesSmoke.h` → `--smoke-time-handles OUT [HJPX]`。[说明](native-time-handles-270.md)

## 269：逐音内核、连续曲线、HF/HN

`WcsTonePanel.h` → `ProjectModel::editWcsSelection`，工程属性 `nativeWcsKernel` 独立于轨道算法和 `nativeWcsTone`。`AudioEngine.cpp` 将单素材/同源乐句覆盖投影为 `wcsSpans`，虚拟组按成员 ID 写 `wcsPartKernels`。`backend/WcsRouting.inc` 分组，`WcsPower.inc` 物理功率与实测谐波，`WcsNeural.inc` 只复用 NSF 原生模型与推理设施。`--smoke-wcs-native OUT PROJECT` 要明确检查神经模型未跳过。[说明](wcs-native-269.md)

## 268：原生连续相位与混合分量

`third_party/wcs_k1/wcs_k1.cpp` 负责源声学分析、分源控制、连续相位和独立噪声时钟；`backend/WcsSynthesis.inc` 负责构造实测源 Hz、V1 谐波细化、混合能量和一次输出特效。`WcsNativeRenderer::Components` 仅测试时收集该次渲染的真实分量。`tests/WcsNativeSmoke.h` 配合 `tests/Mld5RenderOrderUiSmoke.h` 检查六核和两种顺序。[操作与覆盖范围](wcs-native-268.md)

## 267：原生 WCSNDM

`backend/WcsTone.h`、`WcsTonePanel.h`、`ProjectModel::editWcsLane` → `AudioEngine::makeRenderRequest`（文件内自由函数）、`mergedRequestFor`、`rebuildLoadedClips` → `RenderService::FileRenderJob` → `backend/WcsNativeRenderer.cpp` / `WcsSynthesis.inc`。`third_party/wcs_native` 仅 C DSP；`third_party/wcs_k0` 私有 C++ 静态内核。`tests/WcsNativeSmoke.h`：`--smoke-wcs-native OUT [PROJECT]`，可选工程按《冬の花》主唱轨和指定时间验证；`--smoke-mld5-render-order-ui OUT` 覆盖三项选择器及其他轨道不变。[说明](wcs-native-267.md)

## 266：简洁调音与播放跟随

`MainComponent::applyViewOptions` / `updatePlaybackFollow`、`SpliceEditor::followPlayback` / `Block::hasP`、`PianoRollComponent::nativeDisplayOrder` / `transitionInView` / `paintVirtualConnections`。菜单 616、617，偏好 `ui.cleanNotes`、`ui.followPlayback`。检查 `--smoke-splice-editor`（带真实工程）、`--smoke-engine-view-capabilities`、`--smoke-gui198-layout`、`--smoke-follow-rule`。

## 265：拼接时间编辑器

`EditorTimeGrid.h` 统一时间轴、调音、拼接的网格解析与时间换算；`SpliceReference.h` 仅持有节拍和配对参考音符的时间、名称、音高。`SpliceEditor::alignToReference` 调用 `ProjectModel::updateNotePitchCentres` 一次提交。`MainComponent::syncSpliceToolbar` 管理同一组控件。MIDI/UST/USTX 走 `layerImportedScore`；`ImportedScoreReference.h` 声明 MPD 原谱快照入口，由 `MelodyneImportOptimization.h` 在导入优化前调用，`ProjectModel.cpp` 与既有交付参考层共享轻量构造。

`SpliceTiming.h` 确定可拉伸元音和 VC 中点；`SpliceModel.inc` 的 `editSpliceNote` 定位复合父片段内的真实录音，多音符连续源复用 `NativeNoteTiming.h` 的邻音规划。`AudioEngine::LoadedClip::prepareSpliceFades` 在丢弃音符前解析可听边界，混音与虚拟源拼装读取同一淡化。

[设计和验收](splice-262.md)。`MainComponent::setSpliceView`、`SpliceEditor.h`、`SpliceModel.inc`（由 `ProjectModel.cpp` 引入）、`AudioEngine::rebuildLoadedClips`、`tests/SpliceSmoke.h`（`--smoke-splice-editor OUT`）。

## 261：AI 模型和交互延迟

[阶段实测](ai-performance-261.md)。`SettingsComponent`、`LocalAiPanel.h`、`MainComponentAi.cpp`、`backend/LocalAiTurn.cpp`（统一路径、模型）、`AudioEngine.cpp`（准备键）、`ProjectModel.cpp`、`NativeVirtualSinglePitch.h`、`NativeVirtualSharedPitch.h`、`PianoRollComponent.cpp`、`TimelineComponent.cpp`。

## 260：原生 AI 侧栏与本机 CLI

[操作说明](local-ai-260.md)。`MainComponentAi.cpp` 连接 `AiChatPanel.h`、`AiChatLink.inc`、`backend/CodexChatTransport`、`backend/LinkedChatHistory.h` 和 `backend/SharedChatLog.h` 到现有 Live MCP；`LocalAiPanel.h` 使用 `backend/LocalAiHistory`、`backend/LocalAiTurn` 对接真实会话。隔离诊断 `--smoke-local-ai OUT`。

## 259：四轨工程交互与保存延迟

[基准和剩余问题](performance-259.md)。`NativeAudioFocus.h`、`TimelineComponent`、`TrackListComponent`、`PianoRollComponent`、`ClipParts.h`、`ProjectModel`、`NativeVirtualPitchPlan.h`、`NativeVirtualRenderPlan.h`、`AudioEngine`、`MainComponent`、`MainComponentMcp.cpp`。测试入口 `--profile-interaction`（可选 `HACHI_PROFILE_SAVE_COPY=1`）、`--profile-main-native-pitch-editing`，均接 `PROJECT OUT`。

## 258：原生演唱、连续音与批量校对

[命令与边界](singing-258.md)。`NativeScoreLyric.h`、`NativeAutoMaterialDiagnostics.cpp`、`NativeAutoMaterialPitchModes.cpp`、`NativeAutoMaterialProjectBuilder.cpp`、`MaterialRegistrationAnalysis.cpp`、`backend/McpServer.cpp`、`MainComponentMcp.cpp`。

## 257：连续创作与试听

[操作、接口和测试](simple-creation-257.md)。`PianoRollRegistrationView.inc`、`MaterialAnnotationSession::nameSelection`、`MainRegistrationView.inc`、`ProjectModel::applyWrenchRegions`、`MainMaterialSourcePicker.inc`、`MaterialCollection.h::renderRange`、`MainComponentMcp.cpp`。

## 256：扳手保存同步调音片段

`MainRegistrationView.inc::saveRegistration` → `ProjectModel::applyWrenchRegions`，`ClipData::followsWrenchRegions` 持久化直拖来源。非直拖素材仍走 `applySourceSettingsWithReport`。隔离设置在输出目录下，`HACHI_TEST_INBOX=1` + `--smoke-main-material-variants`，另测 `material-topology`、`material-topology-audio`、`local-material-scope`。

## 255：关于与精简语言表

`MainComponent.cpp` 帮助菜单 50 → `AboutPanel.h`，`resources/lang/translations.tsv` 中 `help.aboutText`、`help.aboutProjects`、`help.aboutDisclaimer`。复测 `--smoke-translation-file`。

## 254：原音直拖黄紫分色

`ProjectModel.cpp::setClipNotesIfEmpty` 写入估算源 P；`NativeMaterialContinuity.h::nativeNoteVisualSpan` 兼容旧估算占位。回归 `--smoke-native-material-appearance`、`--smoke-main-material-variants`。

## 253：钢琴窗直拖和选区表情

[说明](roll-expression-253.md)：`MainComponent.cpp::filesDropped` → `MainRegistrationView.inc` → `MaterialAnnotationSession::suggestBasicRegions`；`MainComponentMcp.cpp::native_expression_preview` 复用 `ProjectModel::applyNativeTuning`。验证见 `MainMaterialVariantHandoffSmoke.h` 与 `native_tuning_live.mjs`。

## 252：日语标注声学复核

[复核与验证](japanese-evidence-252.md)：`JapaneseAnnotationBatch.cpp` 的 `reviewNucleus` 与 `preview`、`JapaneseAutoAnnotationDialog.cpp` 的配置交接、`MainJapaneseAutoAnnotation.cpp` 的追加发布通知。回归 `JapaneseAutoAnnotationSmoke.h`、`MainJapaneseAutoAnnotationSmoke.h`。

## 251：录音收录与素材收藏

[用法、边界和验收](material-collection-251.md)。`MaterialInbox.h`：源身份、托管、缓存、音频证据与发布；`MaterialCollection.h`：收藏存取、组装、试听；`TuningFragmentStore.h`：兼容旧库；`ProjectModel.cpp`：闭合连接和新 ID；`AssetManagerComponent.cpp`、`MainComponent.cpp`、`MainTuningFragments.inc`：拖放与菜单；`MainComponentMcp.cpp`：Live 工具；`juce/tests/native_tuning_live.mjs`：隔离窗口复测。

## 250：MLD 默认顺序和静音分组并行

[实现与验收](phrase-render-250.md)：`ProjectModel.cpp` 首次顺序，`MainComponent.cpp` 轨道选择，`AudioEngine.cpp` 支撑区间，`backend/PlaybackRenderQueue.h` 乐句调度，`backend/RenderService.cpp` 工作线程拼接，`backend/NsfHifiganRenderer.cpp` 共享设备锁。以下 249 为历史实验。

## 249：先拼接后变调的烘焙

[拼接烘焙修复](split-order-249.md)：`backend/MldSourceAssemblyTrial.h` 的 `mldBakeSinc` 与 formant 抵消。回归 `--smoke-mld5-recovered`、`--smoke-mld3-melodic`、`--smoke-mld5-continuous-audio`、`--smoke-native-virtual-multi-split`。

## 248：原生编辑与 AI 辅助调音

[原生工作流与 Live MCP](native-tuning-248.md)：`MainComponentMcp.cpp` 负责会话、预览和试听，`MainMaterialSourcePicker.inc` 复用候选与提交，`ProjectModel.cpp` 的 `applyNativeTuning`、`previewPointCurves`、`generateNativeVirtualPitch` 是编辑入口。钢琴窗参考音符菜单在 `PianoRollComponent.cpp`。真实窗口回归 `juce/tests/native_tuning_live.mjs`。

## 247：MLD 辅音与衔接试听候选

[声学验证](acoustic-247.md)：`backend/MldUvTransport.h`、`Mld3Renderer.cpp`、`Mld5Renderer.cpp`、`AudioEngine.cpp` 的预移和 VC 接收方、`Mld5ContinuousSource.h` 的同源计划。测试见 `Mld3MelodicSmoke.h`、`Mld5ContinuousAudioSmoke.h`。

## 246：通用选材与角色参考中心

[自然度实验](naturalness-246.md)：`NativeAutoMaterialPlan.h`、`NativeAutoMaterialProjectBuilder.cpp`、`NativeExpressionBudget.h`；`MainComponentMcp.cpp` 的 `editor_review_material` 只发起单音复核。

## 245：原生合成与接缝分层验证

[音源恢复、UV 时钟与交接试验](acoustic-245.md)：`backend/MldUvTransport.h`、`NativeSeamDiagnostics.cpp` 的 `HACHI_SEAM_TAP_OWNER_ID` 与 `AudioEngine.cpp` 的 `HACHI_SEAM_LOCAL_ENERGY`。仅实验，不改变默认拼接。

## 244：引擎准备阶段性能（身份摘要化、相对锚点、按组并行）

[准备阶段与渲染并行架构](<perf-parallel-architecture.md>)：键材料（render cache key、pitch context、source-session、虚拟组 blob、虚拟曲线后缀）改为定长摘要，绝对时间改为相对组/轨锚点（`HACHI_WAVE_IDENTITY_TRANSLATION`、`HACHI_VIRTUAL_PEER_IDENTITY_TRANSLATION`、`HACHI_VIRTUAL_PITCH_SUFFIX_TRANSLATION`、`HACHI_FP_TRACK_ANCHOR`；后者的 per-track 键在 [ProjectModel.cpp](<../juce/src/ProjectModel.cpp>) 的 `canonicalStateFingerprint` → `toValueTree`），虚拟渲染投影按组并行（[NativeVirtualRenderPlan.h](<../juce/src/NativeVirtualRenderPlan.h>)），准备期逐 clip 循环在 [AudioEngine.cpp](<../juce/src/AudioEngine.cpp>)。文档给出全部开关的源码默认值与 `=0` 回退语义、逐段前后数字、被实测否定而未做的方案与剩余限制；验证入口 `--smoke-native-async-preparation`、`--smoke-render-key`、`--smoke-score-baseline`、`--smoke-native-rendered-waveform` 与整曲 `--render-project-mld5` SHA。

谱面导入计时：`--profile-native-score-import SCORE_UST_OR_USTX`（[NativeAutoMaterialDiagnostics.cpp](<../juce/src/NativeAutoMaterialDiagnostics.cpp>)）串行运行五次 Model 原生导入，分别报告首次和后四次耗时；不含界面、选材和渲染，不清除系统文件缓存。

## MLD5：原始 MPD 分析证据

[MelodyneImporter.cpp](<../juce/src/backend/MelodyneImporter.cpp>) 在支持的 MPD 记录上保留主分量原始周期、分析振幅和对象身份；[Mld5OriginalAnalysis.h](<../juce/src/Mld5OriginalAnalysis.h>) 定义只读证据与有界编解码，`ClipData` 及其 part 共享同一存档入口。`--smoke-mld5-original-analysis INPUT_MPD NEW_OUT` 验证实际导入、保存冷读和原件不变。不生成播放倍率或改动现有渲染路径。[Mld5Renderer.h](<../juce/src/backend/Mld5Renderer.h>) 提供明确原始采样函数的单元素渲染入口，仅接受经调用方核定的零起点、恒等时钟、单声道同率输入；`--smoke-mld5-sampled-element FIXTURE NEW_OUT [COLD_HJPX]` 分别验证目标时间与 cached R；带冷存档时还验证 [RenderService](<../juce/src/backend/RenderService.cpp>) 的显式限定分支和媒体哈希拒绝，不从 MPD 标记自动选择。见 [MLD5 集成状态](<mld5-integration-status.md>)。

## 242：钢琴窗内素材标注与锚点绘制

扳手入口由 [MainRegistrationView.inc](<../juce/src/MainRegistrationView.inc>) 管理，在现有钢琴窗内进入 [PianoRollRegistrationView.inc](<../juce/src/PianoRollRegistrationView.inc>)。视图使用同一类素材草稿与 OTTO 发布校验。UTAU 式管理器有独立入口。两种显示复用 [MaterialMeasuredPitch.h](<../juce/src/MaterialMeasuredPitch.h>) 读取登记 F0。真实窗口验证命令为 `--smoke-main-deliverable-window PROJECT OUT`。

[PianoRollComponent.cpp](<../juce/src/PianoRollComponent.cpp>) 的 `shownPitchHandles` 为密集原生曲线提供按像素间距筛选的可编辑手柄。绘制、命中和诊断使用同一筛选，完整曲线保留。性能与预览一致性用 `--profile-native-pitch-editing PROJECT OUT --native-peer --check-budget` 复测。

Main Tool 的 `mainToolSeparationAt` 供悬停提示和上缘双击共用，只允许独立、未绑定素材的普通原生音符在辅音区之后切分；写入复用 `ProjectModel::splitNote`，原有 P 对齐、前后缘拖动和注册 CV 保护不变。专项 `--smoke-native-note-clicks OUT` 覆盖上缘分割、一次撤销和绑定音符保护。

## 242：单轨 PCM 音准复测

[实际输出报告](<isolated-output-pitch-242.md>)：用 `--render-native-seam` 隔离目标声部并保留完整声源，`--audit-native-output-pitch` 获得实际 PCM 的 FCPE，再由 [audit-isolated-output-f0.py](<../tools/audit-isolated-output-f0.py>) 做独立周期估计和逐音／交接统计。它校对 WAV 哈希，不用谱面给周期估计设先验，不把两法不一致自动视为跑调。报告范围为五处补桥与 Chorus1 `ha`，未做整曲听感验收。

`--probe-native-vc-alternatives PROJECT LIBRARY TRACK LEFT_ID RIGHT_ID --include-outgoing --reselect-left --list-receivers` 在 [NativeVcEdgeRepair.h](<../juce/src/NativeVcEdgeRepair.h>) 报告同一选材图上的候选准确绑定、源区间、连接边和能经前驱接入的入边数。这个计数不是完整计划或写入证明。`--receiver WAV AUDIO_ID REGION_ID ALIAS --write-repair NEW_PROJECT` 固定一个接收候选做保全局部谱音的试写；仍走原 clock/Model/冷读审计，不能覆盖输入或已有输出。详见 [Hamo 候选复查](<isolated-output-pitch-242.md>)。

## 242：原生音符振幅静音

F4 振幅工具下双击普通原生音符本体，经过 [ProjectModel.cpp](<../juce/src/ProjectModel.cpp>) 的 `toggleNativeNoteAmplitudeMute` 单步提交，音符保存静音前的电平；振幅包络区域仍按原方式编辑。 [AudioEngine.cpp](<../juce/src/AudioEngine.cpp>) 对带此静音状态的原生片段不播放原录音作为后备，成功解码的全零 PCM 仍可发布。`--smoke-native-note-clicks OUT` 检验手势、撤销及冷读后恢复，`--smoke-native-envelope OUT` 检验包络手势和实际静音／恢复电平的 WAV。

## 242：旧素材编辑器内的辅助音符视图

[MaterialAnnotationEditor](<../juce/src/MaterialAnnotationEditor.cpp>) 内部 `NoteView`：同一 `MaterialAnnotationSession` 的发音行按 源时间×已登记实测音高 画成音符块，单击=选中同一列表行，双击=同一细节编辑器，无第二 writer。音高经 `sharedDocument`+`MaterialSourceAnalysisCache::lookup`（完整源 SHA，后台线程，代次令牌）；无登记音高不编造。测试入口 `OtoWaveformEditorComponent::diagnosticNoteView*`；专项 `--smoke-unified-material-editor OUT`（120 项）。详见 [242说明](<pitch-budget-242.md>) §12。

## 242：调音收藏（存储 / 捕获应用 / 菜单入口）

[TuningFragmentStore.h](<../juce/src/TuningFragmentStore.h>) 独立收藏库，载荷为工程 codec 字节；`ProjectModel::captureTuningFragment` / `applyTuningFragment` 是唯一两个 writer；[MainTuningFragments.inc](<../juce/src/MainTuningFragments.inc>) 持有库文件（preferences 旁）并接钢琴窗音符菜单 46010/46100+/46200+。专项：`--smoke-tuning-fragment-store OUT`（存储+模型端到端，41 项）、`--smoke-main-tuning-fragment-ui OUT`（真实 Main+菜单，23 项）。详见 [242说明](<pitch-budget-242.md>) §11。

## 242：241 跑调定位、未覆盖边归因、最终目标层音高预算（note PC 层方案已撤回）

[242说明](<pitch-budget-242.md>)。新增只读 `--audit-native-prepared-pitch-all PROJECT OUT.json`（[NativeAutoMaterialDiagnostics.cpp](<../juce/src/NativeAutoMaterialDiagnostics.cpp>)）与 `AudioEngine::diagnosticPreparedNativeTargetsAll`：同一 `makeRenderRequest` 一次准备全工程 owner，按 attack/body/release 把实际 targetMidi 与谱面对比。241 基线 69/20/368/454。跑调成因实测为"绑定的是另一段旋律"+"5ms 次谐波毛刺"+"C 区高次谐波"，不是压平问题。**音高预算不可做在 note pitch-control-point 层**：`Modes::verify` 的同源滑音 affine 契约 `saved = baseline + a·(glide−baseline), a∈[0,1]` 会拒绝任何非线性整形，该方案已完整撤回。5 条未覆盖边全部为合法时序冲突（右 CV 完整 C 180.59ms > 前音 172.41ms），需按 `planNativeAutomaticBridgeClock` 压缩 C 并同比重建 clock。

## 241：真实衔接音与中间音换源

[规则与冷读证据](<vc-retention-241.md>)。完整 CVVC 选材优先保住已证明的同源直连或真实 VC；回退的完整 CV 不算桥。`--audit-native-vc-routes PROJECT OUT.json` 按冷读真实 owner/clock 统计已提交 VC 与完整内含区间。

## 240：保留角色音高趋势、三滑块、连续素材换源

[实现与交付](<character-articulation-240.md>)。[NativeBodyPitchCalibration.h](<../juce/src/NativeBodyPitchCalibration.h>) 在完整源分析后按可靠元音音身做常量基准校准（保留整条源趋势，不改 rawF0/UV/center/clock）；Mode::sourceBodyCenteredTrend + CLI --preserve-source-expression。[NativeSourceReplacementPlan.h](<../juce/src/NativeSourceReplacementPlan.h>) 新增 
ativeScoreArticulationBudget（逐音目标域连续V/支持/短差）供 Index 做链式候选资格；[NativeAutoMaterialPlan.h](<../juce/src/NativeAutoMaterialPlan.h>) 连续性不再压过适配度。[MainComponent.cpp](<../juce/src/MainComponent.cpp>) 常驻 driftSlider、equired 辅音速度组、mod 0..200%、ocusNote/ocusClip 重入守卫；[PianoRollComponent.cpp](<../juce/src/PianoRollComponent.cpp>) setSelectedNoteIds 幂等（相同选择不再回调）。GUI 验证命令：--smoke-main-native-three-slider OUT PROJECT LIBRARY；音核审计：--audit-native-articulation PROJECT OUT.json。
## 239：替换自动补桥与大工程后台/增量准备

[239实测与边界](<material-bridge-async-239.md>)。[NativeManualMaterialBridge](<../juce/src/NativeManualMaterialBridge.cpp>)收集原直连边界，用Index既有桥枚举和Catalog解析固定端点真实素材；[手动writer](<../juce/src/NativeScoreMaterialReplacement.inc>)保留双侧VC/邻音源clock与控制点、同事务调用bridge-only writer。[AudioEngine](<../juce/src/AudioEngine.cpp>)的`syncProjectAsync`提供latest-only后台准备/短锁发布/按轨artifact复用；同步CLI保留精确屏障。Main菜单打开/拖入走owned I/O pool，自动注册提示的full fingerprint仅后台计算。新增命令：`--smoke-native-manual-material-bridge OUT`、`--smoke-native-async-preparation OUT [HJPX]`、`--smoke-main-async-project-open HJPX OUT`。

## 2026-11-16：导入选材提示、独立连续策略、UTAU逐音对照与滑音幅度（216）

[当前说明与证据边界](<import-selection-glide-216.md>)。Main菜单865与面板管理导入提示；Index::Options::automaticContinuity独立控制多音候选/连续奖励；OFF使用 `NativeUtauIndependentSelector.h`/Tables按原始OTO行序执行定制DLL元数据决策，`NativeUtauIndependentAdapter.h`转换原score时钟并携带原OTO SHA，native adapter只允许同SHA/同音素核，不用另一材料暗补原生不可达。实际Host与独立C++在tt11的1005notes/1644phones逐项0差异，原生最终覆盖另验。`NativeVirtualPitchPlan`精确三次编码/全曲线极值/幅度，`NativeAutoMaterialPitchModes`精确同源局部拼接；`NativeVirtualSinglePitch`半开名义音身ownership优先，避免下一CV先行抢当前target。CLI `--no-automatic-continuity --utau-reference-oto PATH --glide-amplitude 0..100`；`--smoke-native-utau-independent OUT`。

## 2026-11-16：默认分层，参考右键驱动调音层自动选材（v54）

[当前说明](<reference-tuning-layers-216.md>)：Main 原生 UST/USTX/MIDI 默认为每个新声部建立只读参考与空调音层，旧 opt-in 不再生效。`ProjectModel::projectScoreReferenceTargets` 是纯快照投影，稳定目标 ID 保留原谱父片段连续关系；`materializeScoreReferenceNote` 复用它处理点击输入；`applyAutomaticMaterialSources` 可接收目标轨上下文，在原 staged 事务中投影并原子提交真实素材/桥，预览与取消不改 live。参考 popup 仅提供自动选材而非破坏性编辑。此前错误命令 `--smoke-main-native-score-replacement-ui` 未执行测试，所谓基线挂起结论撤销。

## 2026-11-16：参考层点击输入（v53，历史行为已由v54纠正）

参考层音符在 `noteHits` 中带 `scoreReference` 标记并排在真实音符之前；点击只回调 `onReferenceNoteClicked`，不选中/不编辑，右键菜单禁用。`MainComponent::createTuningNoteFromReference()` 在配对调音层同一位置创建或选中可编辑音符并复制歌词，参考层不变。`PianoRollComponent::referenceNote()` 提供只读几何。`--smoke-reference-tuning-layers` 29/29 PASS。

## 2026-11-16：Melodyne 式参考层/调音层（v52）

[参考层与调音层](<reference-tuning-layers-216.md>)：`TrackData::scoreReferenceOnly` + `ProjectModel::createScoreReferenceLayers()` 把导入谱面转为只读参考层并配对空调音层（一次 undo）；`scoreReferenceFor()` 读配对。AudioEngine 渲染/电平表、`nativeScoreScope()`、钢琴卷帘命中表都排除参考层；`drawScoreReferenceGhosts()` 仅绘制。导入是否分层由 `import.scoreReferenceLayers` 控制，默认关闭以保留既有导入→自动选材流程。`--smoke-reference-tuning-layers` 24/24 PASS。`--smoke-main-native-score-replacement-ui` 挂起属既有问题（v51 基线同样挂起）。

## 2026-11-16：PCM 音身资格与非对称有效长度（v51）

[PCM 音身资格](<native-material-audible-selection-216.md>)：`NativeMaterialAudibility.h`/`NativeMaterialAudibilityCache.h` 以完整源 SHA 缓存约 5ms RMS；仅整域近数字零声才硬排除，弱音身分层优先于适配，有效长度沿 canonical stretchable V 积分并做 3 倍/1 倍非对称代价。`useAudibleMaterialQualification` 只对自动 UI/producer 启用。`--smoke-native-material-audibility` 22 项通过；改进版 12 轨工程在 `G:\test\new100mod_improved`。

## 2026-11-15：UTAU生成器＋定制DLL选材审计 / 12轨Mod100交付

[审计与导出导航](<utau-cvvc-selection-audit-215.md>)：首末OTO程序、精确MyRomajiPhonemizer DLL、文件身份及候选资格对照，P0–P3只改选材/标注层的计划；完整报告与最终MLD5 Mod100 HJPX在`G:\test\new100mod`。新增`--copy-native-project-mld5 SOURCE NEW_OUTPUT`（NativeAutoMaterialDiagnostics.cpp）用原Model codec生成只换渲染器元数据的副本，恢复元数据后要求完整指纹相同。NativeAutoMaterialProjectBuilder对新导入空MLD5轨的默认策略通过原setter预初始化，避免合并冷读空轨元数据误判；实际12轨重生成和完整逐轨SHA/图验证通过。未实施新资格筛选，未部署覆盖安装版v50。

## 2026-11-15：真实源F0预览与原生波形（v50）

[真实F0预览](<material-preview-measured-f0-215.md>)：移除v49的relativePitchCents标量假横线。可见行通过原hydrate/cache codec读取已登记GAME/FCPE sourcePitchNotes，全源SHA匹配才允许跨根复用，0 NN，按源时钟裁剪并保留UV。共享`nativeNotePhaseColour`/`drawNativePeakShape`匹配钢琴窗黄P前区/紫音身/浅F0。实际组件截图、真实CVVC换源、21项矩阵与安装版复验通过。

## 2026-11-15：素材候选波形/音高线/颜色布局（v49，横线错误已由v50纠正）

`CandidateWaveformCache` 在 `AudioThumbnail` 异步峰值完成后主动 repaint；候选块改用钢琴窗同组 noteFill/noteLight/noteEdge/pitchLine，波形区域加长，已有 relativePitchCents 画成可见 pitch guide，发音与素材时长放在波形右侧，来源第二行。无标注时不虚构 F0。v49 收据：`G:\hjm-perf215\deploy-v49-material-preview\deploy-receipt.json`。

## 2026-11-15：素材替换弹窗不可点击（v48）

真实 picker 不再使用顶层异步 CallOutBox；嵌入 MainComponent 以避免窗口可见但鼠标激活丢失。Main 30Hz timer 轮询 picker 状态。Alt+wheel 原路径不变。v48 收据：`G:\hjm-perf215\deploy-v48-interactive-picker\deploy-receipt.json`。

## 2026-11-15：素材替换 queued/0 卡死（v47）

工程打开时不再向 picker/import 共用 worker 排队 OTTO 预热；替换点击直接进入索引，仍复用 `OttoMaterialIO::sharedDocument` 缓存。queued/projecting 超过20秒会给出可重试错误，正常大清单仍有60秒超时。v47 收据：`G:\hjm-perf215\deploy-v47-picker-queue-fix\deploy-receipt.json`。

## 2026-11-15：替换素材加载与自动滑音稀疏锚点（v46）

替换素材首开不再串行等待大 OTTO 清单：工程加载后 Main-owned worker 预热只读 OTTO 文档，`sharedDocument` 缓存上限 16，真实 7 根冷启动首个候选约 8.75s、后续约 0.2s；加载超过 2s 时明确提示“候选尚未完成，不是 0 项”。新增/修复诊断位于 `MainInteractionProfile.h` 与 `MainMaterialSourcePicker.inc`。自动生成滑音不再写 5ms 密集折线，`NativeVirtualPitchPlan.h` 生成起点/中点/终点 3 个 `natural` 锚点；手动/导入曲线保持原样。v46 收据：`G:\hjm-perf215\deploy-v46-loading-sparse-glide\deploy-receipt.json`。


## 2026-11-15：素材选择器音符式行、波形与时长

[素材选择器音符式行](<material-picker-note-rows-215.md>)：候选行画成音符块（宽度=素材时长），块内是该素材波形、块上写发音别名，右侧显示**时长**与**已标注相对音高**（不再显示 `[起,止] ms`）。`CandidateWaveformCache`（`juce/src/CandidateWaveformCache.h`）按需懒加载、同时打开上限 8 个 LRU；列表/查询/换页不读音频。新增 `--smoke-candidate-note-row OUT`（`tests/CandidateNoteRowSmoke.h`）验证块宽随时长、时长文本、懒加载上限与 41 行 <50ms。`--smoke-main-material-picker-scope` 与 `--smoke-main-source-replacement-ui` 各有一条**既有失败**（v43 安装版同样失败），不得当作已解决。

## 2026-11-15：音高线编辑开销（未达标）

[音高线编辑开销](<pitch-edit-performance-215.md>)：已用真实原生窗口确认 Direct2D / RTX 4070 Ti SUPER，主要成本是CPU整曲连接参考重建，不是GPU未启用。`--profile-native-pitch-editing PROJECT_HJPX OUT --native-peer [--software-peer] [--check-budget] [--verify-visible]`（`tests/NativePitchEditingPerformance.h`）区分原生重绘与软件离屏；可见完整组复用同一规划器，`--verify-visible`逐帧对照全量结果，不拿此加倍计算模式测速度。新增 `--profile-main-native-pitch-editing INPUT OUT`（`tests/MainNativePitchEditingUi.h`），覆盖实际Main回调、MLD5引擎输入失效及撤销，未打开音频输出设备。`--smoke-pitch-curve-natural-local`与`--smoke-pitch-overlay-sharing`分别验证局部Hermite求值与不可变共享叠加的旧实现等价性。仍以最新实测和部署收据为准，不凭离屏数据宣称已流畅或所有平台GPU通过。

## 2026-11-15：换源分析前交接性能

[分析前空档优化](<material-picker-handoff-performance-215.md>)：`MainMaterialSourcePicker.inc` 手动水合使用已存在的 stored-facts mode，不在每次选择前重哈希全部 detector 权重；`NativeAutoMaterialIndex::hydrateSelectedSource` 复用不可变清单 SHA 并保留逐字节比较；`NativeScoreMaterialReplacement.inc` 跳过空 freeze/postflight 的无用投影。`MainMaterialCycleSmoke.h` 增加已知源 <1秒点击断言，须带真实模型配置验证；真实CVVC总耗时仍6.38/4.67秒。`HACHI_MATERIAL_TRACE` 含 Model阶段及 `[ui-sync]` 记录。

## 2026-11-15：素材面板实际提交回归

[素材提交修复](<material-picker-commit-repair-215.md>)：`MainMaterialSourcePicker.inc` 手动排名分支必须调用 `replaceNotesMaterialSources`，不能只读取默认 `appliedReport`；`tests/MainMaterialCycleSmoke.h` 的 `--smoke-main-material-cycle OUT` 走实际候选控件与通知链，验证连续换源/显示线/MLD5 输出/单步撤销。可用 `HACHI_CYCLE_REAL_PROJECT` 与 `HACHI_CYCLE_REAL_ROOT` 加跑真实 CVVC 工程，输入只读，结果另存 OUT。原有 21 项矩阵不能覆盖这条 GUI 分支。

## 完整音节 CVVC 修复（2026-11-13，验证中，未部署）

见 [完整音节与性能证据](<cvvc-full-syllable-repair-215.md>)。新自动路径保留完整 base CV，真实 VC 与其共享原始辅音并使用右 CV 实际时钟，不再自动裁成纯元音；[NativeCvvcSyllablePlan.h](<../juce/src/NativeCvvcSyllablePlan.h>) 为 Index/Model/冷审计共同配对与逐折点时钟证明。旧工程和 legacy API 路径不隐式迁移，producer v8 不复用旧 v7 结果。

[NativeContextMaterialViews::ValidationSession](<../juce/src/NativeContextMaterialViews.h>) 新的逐行 bridge-body proof 复用已核验清单中的签名与库存，静态/会话共享同一几何/原始音素检查；实测旧路径13音符循环从约121秒降至0.39秒，不通过截掉候选或少验来源提速。[原生自动提交测试](<../juce/src/tests/NativeAutoMaterialApplySmoke.h>) 新增完整 CV 保留、真实重叠、冷读、撤销、拒绝纯 V、C 区内时钟不一致与实际黄色 P 前区间检查。现有完整源码说明中的“VC+P-start V-body”属于 legacy 契约，不作为最新用户要求。

## 215：严格自动桥接、唯一换源、注册内分析缓存与质量策略（dev，build23已部署；v5多轨交付已完成）

[215行为与真实验收边界](<material-repair-215.md>)；[交付记录](<material-delivery-215.md>)；[OTTO v3 格式](<otto-format.md>)。

- 严格自动桥：`NativeContextMaterialViews` 公共 `validateFullConsonantBridge` / `validatePureVowelSource`（Index+Model+edge audit 同权威）；`NativeAutoMaterialPlan.h` 无裸跨源降级；`NativeAutoMaterialApply.inc` 逐边 pre/post 真 group 校验。
- 注册内分析缓存：`MaterialSourceAnalysisCache.{h,cpp}`（v3 `@analysis`、`signature/lookup/store/storeBatch/LookupSession/LookupReceipt`）；`MaterialRegistrationAnalysis.{h,cpp}`（唯一 owned-worker 注册分析编排，GUI/CLI 共用）；`ProjectModel::serializeState/loadSerializedState/canonicalStateFingerprint` 为唯一内存 codec。
- 质量策略：`NativeAutomaticMaterialQuality.h`（epoch `native-auto-215-quality-2`，旧1 marker可读；**2.5×为排序偏好而非静音线**，越过绝对上限16×才留空；自动缺省速度保持自然C全长不压缩，缺口由≤45ms有界前移承担；明确作者速度含小数保原exp2公式；实际使用的速度记入`NoteData.automaticConsonantVelocity`供工程显示/编辑）；`NativeAutoMaterialPlan.h` / `NativeAutoMaterialIndex.cpp` 的 shared `RecommendationCost.fit` 统一Top-K/单音/DP匹配优先于连续，fit不重复计入scalar total，unknown实测音高不造零差；`NativeAutomaticMaterialQualitySmoke.h` / `NativeMaterialRecommendationSmoke.h` 正反例；`MaterialPreparationTasks.h`（有界并行准备）。
- picker状态：`MainMaterialSourcePicker.inc` / `PronunciationCandidateBox` 统一pending-query、busy阶段/elapsed、零结果/超时Retry、同文本零结果强制重查、同音wheel排队；Index `QueryDiagnostics` / `searchAliases` / `browseAliases` 只读同一Catalog，搜索不赋予提交资格。build23真实ba/MLD5 UI与Alt/undo已实际通过。
- 精确时钟：`NativePitchCurveTimeWarp.h`（按真实 clock 折点 exact cubic）；`NativeSourceReplacementPlan.h`（`nativeConsonantTargetScale` / `planNativeAutomaticBridgeClock` / `nativeScoreElasticBudget`）。
- 多轨：`NativeAutoMaterialProjectBuilder` 的 `--all-tracks` / `--source-track-index` / `--reuse-completed-tracks`（同 epoch 才复用）/ `producerSemanticsVersion`。
- 命令：`--register-material-analysis`、`--reissue-native-material-library-receipt`、`--replay-native-material-selection`、`--smoke-native-automatic-material-quality`、`--smoke-material-source-analysis-cache`、`--smoke-native-only-compatibility`、`--smoke-native-nonlinear-timing`；索引阶段计时由 `HACHI_INDEX_PERF_ROOT` 等 env 驱动。
- 质量诊断脚本（本机 `D:\hjm\perf215\`）：`audit-quality-set.ps1`（汇总）、`audit_stretch_ratios.py`、`audit_prefix_bleed.py`、`audit_early_fade.py`、`audit_score_centres.py`、`audit_clicks.py`、`sweep-quality.ps1`、`regenerate-tt11.ps1`、`deploy-dev.ps1`。


## 214：真实素材交互修复（已部署，实际范围见说明）

见 [214修复与验证边界](<material-interaction-214.md>)：`CvvcPosition`/`CommunityDatasetIO` 使用原始 phone witness 登记具名 VC；`NativeAutoMaterialIndex` 重验该证明，`NativeContextMaterialViews` 可仅生成内部 V-body 而不增 VCV。`MainMaterialSourcePicker.inc` 在 worker 从真实 owner 发现临时根，非 score picker/Alt+wheel 共用推荐与物理换源。`ProjectModel::documentIdentity` 与 staged exact/trim completion 保护迟到分析；`MainComponent` 的清单/分析排程不在 UI 全 SHA/缓存映射。既有 cvvc/picker/source-replacement/main-auto-ui 命令扩展实际端到端回归，真实素材树截图由 `--profile-material-performance BANK OUT` 输出。测试存在不代表已全部运行通过。

## 当前211：同音推荐、稀疏音源与短音串滑（已部署）

见 [211工作流说明](<native-material-workflow-211.md>) 与 [mod/日语发音](<native-modulation-pronunciation-211.md>)。同音候选和有界分页仍由既有Index/Catalog/Model权威负责；新Model批mod、显式自动线重生及低资源空source事务见各模块，不新增平行renderer/chooser。公开版本不变；真实大库首次索引约一分钟，整曲听感仍待用户验收。

## 210基线：可选素材、长音预算及源能力

- [NativeSourceSustain.h](<../juce/src/NativeSourceSustain.h>)：真实source-grid的版本化pitch-supported核，完整SHA/域/引用由调用方证明；窗口OLS/范围/残差与形状约束，不改raw/vibrato/P。仍由 [NativeSourceReplacementPlan.h](<../juce/src/NativeSourceReplacementPlan.h>) 输出原SourceTimePoint；短目标/无证据保旧clock，作者map不覆盖。
- [NativeAutoMaterialPlan.h](<../juce/src/NativeAutoMaterialPlan.h>) / [NativeAutoMaterialIndex.cpp](<../juce/src/NativeAutoMaterialIndex.cpp>)：覆盖优先、清晰/时长/其它分层，DP和两个Top-K一致；单音picker/Alt滚轮同一推荐。已测多音高/slur不能仅靠时长被误当held兼容，源音乐能力资格已完成真实素材与正反回归：whole-V实质多音符、已观察slow-baseline漂移及主导固定边缘粗偏移按retainedHeld意图约束，UV不填、unknown不假good，不伪造clarity。
- [MainMaterialSourcePicker.inc](<../juce/src/MainMaterialSourcePicker.inc>) 与Main-owned session：owned索引/resolve、当前绑定重验、typed UI-dismiss与source-commit区分；仅真Model变更一次undo。SourceEdit/普通scroll/zoom/无注册无候选不强制换样。
- [AssetManagerComponent.cpp](<../juce/src/AssetManagerComponent.cpp>)：非伴奏/非DiffSinger的原生项目明确素材根临时可见，显式注册与显示区分；签名VC按真实middle穿插base-P chronology，保原variant/row IDs及base链。[NativeLogicalTransitionSource.h](<../juce/src/NativeLogicalTransitionSource.h>)、[NativeLogicalTransitionIO.h](<../juce/src/NativeLogicalTransitionIO.h>)、注册Facts复用显式publicationAlias保存a_r；未知诚实transition，不猜歌词。
- [ProjectModel.cpp](<../juce/src/ProjectModel.cpp>)：普通导入分析不隐式SampleSettings.save；原始文件导入可忽略已存/损坏源注释，显式素材/OTO动作才消费。真实native-audio混合pitch组里无音频rest/br协议PB不能污染短音；纯host分组、真实audio-breath及envelope分组保留。source-mod100只对完整实测全UV域允许无可估中心，空/假UV/voiced负中心仍拒绝。
- [NsfHifiganRenderer.cpp](<../juce/src/backend/NsfHifiganRenderer.cpp>) /AudioEngine：读取实际模型分析窗半宽的相邻PCM，支持/clock/gain不扩大，默认HNSEP与raw carrier仍OFF，assembly epoch5。真实A/B用户确认补窗更清楚且无额外发音，不外推整曲验收。
- 新命令：`--smoke-native-source-sustain OUT`、`--smoke-native-material-recommendation OUT`、`--smoke-native-unregistered-manual OUT`、`--smoke-native-asset-transition-display OUT`、`--smoke-native-logical-transition-name OUT`、`--smoke-native-analysis-context OUT`、`--smoke-main-material-cycle OUT`；`--audit-native-sustain PROJECT OUT_JSON`只读原Model/引用核验，不跑新NN。现有Modes/Index/Apply/UI/最终F0入口保留。实际运行与未通过边界见 [210说明](<native-material-clarity-210.md>)。

## 当前209：真实接缝、最终F0、失声与冷开修正（验收中）

- [非同源拼接：OpenUtau 对照与固定读速试验](<cross-source-splice-openutau.md>)：原生 `processedOwnerMix` 诊断候选，尚未启用默认播放／导出。
- `--render-project-mld3 HJPX WAV`、`--render-project-mld5 HJPX WAV`：整曲同条件比较，分别选择 MLD3 Crisp / MLD5，只改内存快照的原生调音轨算法及先合成后拼接选项，不改工程。阶段试听专用 `--render-project-mld3-splice` / `--render-project-mld5-splice` 需显式设置 `HACHI_MLD_ASSEMBLY_ACCEPTANCE=1`，复用虚拟贡献几何，由 [MldSourceAssemblyTrial.h](../juce/src/backend/MldSourceAssemblyTrial.h) 先按素材时钟拼成 PCM，再交给各自的 MLD 渲染器；超出周期支持的帧保留拼接 PCM。不改变正常 UX 或默认路径。
- `NativeSeamDiagnostics.{h,cpp}`：现有原生Model/AudioEngine的whole-owner/graph-closure有界WAV渲染、实测FCPE输出F0、全VC登记与完整同步准备profile；`--render-native-seam HJPX FROM TO OUT [off|on|project] [project|mld5]`、`--audit-native-output-pitch WAV JSON`、`--audit-native-vc-registration OTTO JSON`、`--profile-native-open HJPX OUT`。不另写数据格式/renderer/clock；原数据SHA核验。
- `NsfHifiganSourcePart::gainDefinesSupport` / `nativeSourceAssemblyGainAt`：明确原absolute虚拟贡献已含半开支持时，不再重复使用origin相减的local门禁；普通外部part缺省仍local半开。NSF/WORLD共用，内部assembly缓存epoch4，不改公开版本。
- `AudioEngine::NativePreparationContext`：每次sync栈上snapshot的canonical原字节复用，减少整轨parts展开/hash/请求重建；`diagnosticNativePreparation`验证缓存与canonical等价，不依赖revision、不删除源F0。`NativeVirtualRoute::processedOwnerMix`用于MLD5以及NSF/WORLD的真实先处理后拼接；NSF/WORLD仅先拼接后处理时走单次source assembly。
- 专项：`--smoke-native-hnsep-default OUT [MODEL]`、`--smoke-native-final-pitch-editing OUT`、`--smoke-native-mld5-virtual-owner-mix OUT`、`--smoke-native-auto-glide-pitch-guard OUT`、`--smoke-native-preparation-cache OUT`、`--smoke-native-assembly-support-clock OUT`。测试文件存在不等于运行通过；`--smoke-native-source-assembly OUT MODEL`必须传真实模型，缺参数不能当DSP回归失败。证据与限制见 [209说明](native-seam-repair-209.md)。

## 当前208：自动素材路径与无损源标注（实施/验证中）

- `NativeDatasetAnnotation.h`：受限UTF8/严格JSON/base64与源事实schema；`CommunityDatasetIO`统一JSON/TXT词典、全phone分组、MIDI companion一致性和完整source归档；`OttoMaterialIO` v1/v2唯一writer。
- `NativeContextMaterialViews.{h,cpp}`：base不变、三个独立annotation variants；明确源phone中界、单C所有权、生成签名与编辑保护。`--smoke-native-dataset-lossless OUT`、`--smoke-native-context-views OUT`。
- `NativeAutoMaterialPlan.h`：纯last-candidate DAG DP、真实bridge引用、覆盖优先/成本次之、硬门槛与已报告近似；`NativeAutoMaterialIndex.{h,cpp}`：operation-local Catalog适配、原clock验证、source SHA/manifest重验，不建第二placer。`--smoke-native-auto-material-plan OUT`、`--smoke-native-auto-material-index OUT`。
- `NativeAutoMaterialApply.inc`：复用Model多音符替换、抽出的同一material clip builder与虚拟图setter，一次live undo；新素材先行不复用旧bank值；真实桥自然1:1且右vowelBody无重复C。`--smoke-native-auto-material-apply OUT`。
- `MainAutoMaterialSelection.cpp`：File/Edit/原生音符右键共享自动入口、owned worker预览/resolve/Model preflight→confirm，发布gate与cancel/shutdown保护，committed票据才排分析。`CommunityDatasetImportDialog`按录音下挂发音，复用既有publish事务。st1首声轨两份新HJPX已通过原文件SHA/冷读/实际NSF全长导出，用户听感仍待验收；详见 [208说明](native-auto-material-208.md)。

- `NativeAutoMaterialPitchModes.{h,cpp}`：原host PB/VBR冻结与full-file F0源起伏100%两策略，使用原曲线规划/Model setter/全局source clock；`replayFile`从已分析阶段恢复，严格live+cold后原子发布，不重新NN/换样。`--smoke-native-auto-material-pitch-modes`、`--smoke-ustx-pitch-corners`、`--audit-native-auto-pitch PROJECT TIME OUT_JSON`、`--finalize-native-auto-material-variant STAGE utau|source-mod100 OUT_HJPX`。
- `NativeAutoMaterialProjectBuilder.{h,cpp}`：原CSV/dict→已校验素材库→首声轨索引/原子绑定→GAME+FCPE完整实测源F0→两策略→冷读，content-SHA receipt避免重导相同50MB native manifest，source-F0缓存用同一Model HJPX writer保存，不另写工程格式。`--build-native-auto-material-variants SCORE DATASET DICT OUT`；prepare-only入口明确不生成HJPX。
- `MaterialPronunciationCatalog::ResolutionSession`：operation-local trusted document/header/immutable rows缓存，预期原字节、alias/IDs/物理界及最终fullSHA仍验证；`--smoke-material-catalog-resolution-session`。`OttoMaterialIO::replaceAudios`：单candidate单终校验的原merge authority批量入口，旧single wrapper委托，原子writer不变；`--smoke-otto-material-batch`。
- 数据边界专项：`--smoke-native-dataset-physical-projection`显式<=10ms物理末尾播放投影不改raw；`--smoke-native-dataset-standalone-consonant`明确库存C独立事件不补元音。USTX同x真跳变按原渲染右连续语义，host/explicit/global shared最终点列保留左右角点，UI共同joint仍right-owned；`evaluatePitchCurve` exact控制点优先于tiny-span退化规则。

## 当前207：真元音假UV回落与同流触接断音

- `backend/MelodyneImporter.{h,cpp}`：小pure source-item支持helper，不能把propertyPoints首末±half-grid当有声域；实际source支持内允许首尾hold，显式silent/无pitch仍UV。`--smoke-melodyne-pitch-support OUT [MPD]`覆盖用户4秒真元音与不改作者参数。
- `backend/Mld5SourcePitchRecovery.h`：仅同note显式hint/target intent允许的缺失pair，native PCM主/局部周期证据合格后恢复声源MIDI并保留target intent；无模型/IO，不改GUI/project数据。证据不足的旧尾段跳过，不能降低门限当通用UV填充。`--smoke-mld5-source-pitch-recovery OUT`、`--smoke-mld5-false-uv-audio OUT`分开检验恢复条件与实际输出420→784Hz，不是finite-only。
- `backend/Mld5NativeControl.h`：只有count/anchor边界刷新source endpoint-current/count与R ramp，S/R/C持续、不逐sample覆盖，验证native UPDATED_R C。`--smoke-mld5-native-control OUT`含3个解析sine波形oracle、chunk不变性与跨Q1真实FULL/ADD/noCOPY。原period/rolling/FFT/OLA仍唯一core，WSL新transition/stretch primitives不冒充完整跨源波形。
- `AudioEngine::diagnosticMld5SourceSessions()`记录最终分配/拒绝候选与请求控制；`--render-mld5-original-authoring SOURCE OUT`保留原音高/音量/归一化/连接设置，不再用改作者状态诊断冒充原状验收。仅选择MLD5及第三顺序到自有副本；原文件/媒体SHA验证。
- 同源session触接不应重复clip.crossfade半窗导致归零：只去掉已证明同流内成对touch join权重，显式clip.fade及音量包络保留；真正重叠互补窗、外端及不同源不变。EOF与terminal/pending-empty分离。第二项不再双DSP，单一相容组件可与第三项相同，不能为了菜单看起来不同故意增加伪影。MLD5 cache revision v5-voicing-join；NSF默认及公共版本dev/WCS0.0803不变。

## 历史206：MLD5重叠接缝及渲染顺序

- `Mld5ContinuousSource.h`：无IO纯规划器，证明原owner/source-use/明确双向连接、同真实音频身份、重叠全部clock断点及7类控制一致；相容组使用actual timeline union，不是累计时长，生成MLD5请求，不调用NSF concat。
- `AudioEngine`新增MLD5专用pending source sessions，复用既有phrase异步缓存；内缝保留DSP状态/抑制自动declick，真首尾及作者fade保留。Slice记录全局采样偏移和buffer guard，normalization在真实mixer采样点应用，不预烘焙进PCM导致分数边界阶跃；window快照无owner循环引用，不抵消clip gain/envelope。
- `RenderService::mld5SpliceBeforePitch`：item2调用共用pitch-neutral时长阶段再进逆向pitch core；item3保持source-driven连续周期合成再切回。内部source cut的componentEndIsPhysicalEnd=false，不能触发最后component退出；真实文件末端仍由原退出逻辑处理。
- `initialiseMld5RenderPolicy(TrackData&)`：首次选MLD5或新导入／缺字段load默认processThenSplice+merge=true；私有mld5RenderPolicyInitialized保存，显式顺序／旧字段保留；不改NSF default或stretch。Main的三顺序combo只作用于有效当前Hachi MLD5/NSF轨，stale隐藏事件不全轨广播，MCP维持render_order＋merge_contiguous_source。
- `--smoke-mld5-continuous-plan OUT`，`--smoke-mld5-continuous-audio OUT`，`--smoke-mld5-render-order-ui OUT`：规划负例、真实低电平PCM整段oracle及分数边界／gain／三种顺序冷读。`--render-mld5-orders SOURCE.hjpx|mpd OUT`输出真实工程三种全长音频、后端和组数，并验证原工程／源音频SHA不变；明确诊断关闭未支持virtual assembly，不把它说成虚拟组MLD5支持。

## 历史205：MLD5逆向内核与可选入口

- `juce/third_party/mld5-re/src`：从用户G盘成果纳入的14个独立生产模块，严格浮点，无原DLL／模型／Python／参考音频依赖。`HACHI-ADAPTER.md`记录两处动态frame-Q兼容扩展及有限域声明。
- `backend/Mld5Renderer.cpp`：目标时钟曲线→源周期表及R/Q；32k principal／48k DSP内部时钟、输出恢复原rate/channel/count。恒等map＋恒定Q＋全有声走原`source_time_gain`，其他前向map／Q经Hachi受控seam调用相同period core；UV由原PCM lane保护、gain只乘一次。无旧remap／RMS拟合／MLD5_*环境旋钮。
- `RenderService`继续是统一调度与后置expression／归一化权威；MLD5失败带原因返回，backend为`mld5-recovered-period-v1`，无偷换。`AudioEngine`只对MLD5音频和波形key加入同revision，不清其他引擎缓存。
- `MainComponent`两菜单与ID1双向映射、Settings、TrackList、MCP `set_track`开放MLD5，旧工程`mld5`字串不改；MLD3仍disabled，默认NSF／已保存值不改。组源／分离能力未随菜单放宽。
- `--smoke-mld5-recovered OUT [HJPX]`：真实新DSP的rate/length/stereo/F0/Q/gain/UV/动态clock、MCP及任选实际工程源；`--smoke-mld5-picker OUT`：真实UI切选／换轨／undo/redo／保存冷读。老`--smoke-nsf-picker`含过时跨轨型UTAU切换假设，不等于新MLD5可选专项。

## 当前204：dev滚动版本与GitHub扁平发布

公开版本文字改为`dev`，内部合法数值版本0.0.0用于CMake／Windows，WCSNDM0.0803不改。新增Windows `resources/windows/HachiVersion.rc.in` 通过JUCE已有自定义VERSIONINFO入口提供dev文字和prerelease/special-build标记；程序／MCP共同使用HACHI_DISPLAY_VERSION。`--version`输出当前版本，容许命令行末尾空token。

GitHub dev仓库继续根CMake、src、engines、resources、third_party布局与既有Windows云编译、app-only／with-models分包；外部lang必入云包并校验新增导入词条。云脚本、固定资源URL／哈希与独立构建补丁保留，不将旧嵌套juce/源码目录搬入仓库，不提供维护者独立维护的README。

## 当前203：真实Melodyne先行锚、G盘翻译部署及默认处理顺序

先行不是齿音或UV：Importer此前漏读`MUElement.anchorPoint`，SampleSettings错误以stable F0起点猜P。现以真实element anchor经原source time function投影为source-P，显式零／缺锚不制造P；保留原时钟，C=P反投影源／目标单位正确。实际test1 228音符=87正锚／141零锚，83个起点有声音符仍有先行；普通先行和齿音字段独立。新oracle及两样式像素／边界／UV／完整音频验证通过。旧HJPX作者手调P不盲改。

用户实际运行`G:\\HachiShifter-0.2.4-Windows-x64`只拷EXE，G盘语言目录仍1491条而D盘1509，已原位复现10个`mpd.options.*`缺键。现在D盘bin与G盘EXE+lang成套备份更新，G盘冷测缺键0，不改模型／引擎／用户偏好。以后移动程序必须同时携带lang目录。

统一默认权威：`defaultPitchAlgorithm`=NSF、`defaultRenderOrder`=stretchSpliceThenPitch、`defaultImportedPitchAlgorithm`保留显式偏好，`pitchAlgorithmPickerItem`/`renderOrderPickerItem`统一toolbar映射。仅引擎与处理顺序默认改变，`stretchAlgorithm`默认及已存选择不动。新增`--smoke-focused-defaults OUT`；既有`--smoke-native-melodyne-yellow OUT MPD`已改为真实anchor证据oracle而非stable-F0自证。详细取证与安装见本机 validation/ordinary-lead203。

## 当前202：旧HJPX连接恢复、导入选项与先行颜色

用户确认新版／新导入的移动正确，问题是旧HJPX缺少源usage字段，不应重写新版编辑器。新增 [LegacyNativeSourceUsage.h](../juce/src/LegacyNativeSourceUsage.h)：仅加载时对缺字段clip，凭已有双向note/glide标记、同源及唯一精确source/target接缝恢复稳定usage身份；不改音频、clock、ID或明确解除。真实旧Downloads/teio.hjpx恢复38接缝，整工程76方向移动／撤销及实际鼠标／冷读通过，原文件SHA不变。

导入UI提取为 [MelodyneTrackSelector.h](../juce/src/MelodyneTrackSelector.h)，轨道选择框常显本次导入的衔接音识别／虚拟连接／自动滑音／辅音合并开关，默认值沿用原偏好但不回写偏好；捕获同次选项传入既有prepare→convert→finish权威。普通音符与已标注衔接音可先连接一侧再延长另一侧，半路由只保持普通参考，不以桥源音高为第三目标。相关错误已接外部TSV五语，共1509条。

先行填充／波形已有物理P，修复外框、mld底线、包络轮廓全紫覆盖窄黄区。只分色不改P来源／clock／render；真实test1的6个有效稍后P，两样式像素／边界／UV／transition通过。专项：`--smoke-legacy-native-usage OUT old.hjpx`、`--smoke-transition-pair-import-options OUT`、`--smoke-native-melodyne-yellow OUT real.mpd`。完整音频4份SHA均与201一致，详见本机 validation/legacy-project202。

## 当前201：非完全切割永久接缝与虚拟组一次组源渲染（已本地安装，旧文件兼容见202）

用户明确要求：所有非完全切割（含虚拟连接）上下左右移动／伸缩不得断开；未连接素材允许重叠。已修复共同编辑轴、真实鼠标预览提交、极限夹持与旧自由移动入口。虚拟组现在在内存中按源时钟／支持区／作者增益／贡献窗组装，NSF幅度Mel或WORLD power/AP一次合成一个组输出，再切片到成员，不再逐源变调后混音。未连接声部仍各自保留。见 `validation/permanent-seam201/FINAL-REPORT.md`。

专项：`--smoke-native-permanent-seam`（4种源结构×移动／edge／上下鼠标／撤销冷读）、`--smoke-native-source-assembly`、`--smoke-world-source-assembly`；最终实际 AudioEngine、teio完整导出及旧单F0专项均通过。启用虚拟连接的teio两版因真正组源而为新声音，需重新试听；关闭版与WORLD默认基线不变。当前明确阻断WCS/HiFiShifter、robust组控件、分离导出和UTAU voicebank组装。

## 当前200：外部翻译文件为唯一语言来源（已验证并本地安装）

用户要求补全漏译，所有运行时翻译来自文件。`I18n.cpp` 已移除内置五语言表，统一 `text/uiText/pairText` 从 EXE 同目录 `lang/translations.tsv` 加载；空格子仅可回退该文件的英文，缺键显示 `[key]`，坏／缺文件保留上次有效文件目录，不偷偷回读内置译文。源码规范目录为 [translations.tsv](../resources/lang/translations.tsv)，CMake复制至构建程序目录，不编译进EXE。原七列后增加 `aliases` JSON元数据以保留旧源码字面量查词，用户修改译文不会破坏键。

新增 `--smoke-translation-no-file` 与文件唯一来源哨兵测试；`HACHI_TRANSLATION_AUDIT_FILE` 可选导出实际缺键。静态校验工具 `tools/validate-translations.py` 检查空格／占位符／别名／模型稳定FLAG显示标签；字段ID／用户歌词／别名／路径不做语言变换。当前1491条五语／7455格全部非空，主窗／OTTO／高级包络／和声／DS发音／素材选择等实际场景缺键为0；五语设置与面板截图、14专项及安装后3专项通过，完整NSF三版和WORLD基线音频哈希不变。`--smoke-file-only-translation-ui` 为五语真实组件覆盖；`I18n::message` 在显示边界匹配同一文件中的固定或单参数消息别名，保留技术详情，不更改后端协议。内置预设显示延迟取词以免冻结首次语言。维护说明见 [翻译文件](translation-file.md)，进度／备份见本机 validation/translation-file-only/STATE.md。

## 最新199反馈：字母按钮与虚拟组唯一目标线

轨道头恢复C/M/S/A/N，摘要去掉齿轮。新 [NativeVirtualSinglePitch.h](../juce/src/NativeVirtualSinglePitch.h) 只派生完整组目标，复用现有SharedPitchLine／resolved overlay，无新DSP／持久副本。正常素材贡献决定基线，typed衔接音／逻辑两半桥不叠第三个音高，组内颤音只计一次；源UV掩码不变。所有成员使用同一目标对象，绘图区间不重叠，关闭原素材／独立颤音／虚拟图形的重复描线；标点仍可编辑。

`--smoke-native-virtual-single-line` 检查重叠F0、不同颤音、桥源移低、UV和绘制分区；`--smoke-native-virtual-multi-split` 新增逻辑半桥F0检查（84个重叠点最大差0）；共享节点实际鼠标预览／提交、同高Bezier等复验通过。最终真实渲染已确认消费新F0：完整NSF三版均成功，全关闭版保持原SHA，开启虚拟连接的两版按用户新规则改变（需重听）；WORLD默认关全工程基线仍53879EF9…C3E22。已观察真实主窗与桥接示例；细节见本机 validation/gui-review-198/STATE.md 的最新补充。

## GUI198 界面／操作整改（已本地安装，后续反馈整改中）

用户 2026-10-26 在虚拟连接验收后恢复 GUI198。进度权威：本机 validation/gui-review-198/STATE.md。摘要见 [更新记录198](updates.md)。

- **Melodyne 先行 P**：`SampleSettings::convertMelodyneProject` 取第一个稳定有声帧（连续两帧），上限 min(300 ms, 音长 40%, attackDuration)；起点有声／无证据 P=起点；C=P 经冻结原时钟。`AudioEngine::renderCapabilityWarnings` 把 `nativeProvenance=="melodyne"` 的源快照 P 视为原生几何，不报 UTAU-only 覆盖。门：`--render-teio-full-virtual … baseline` WAV SHA 与 197 一致；`--smoke-melodyne-timing OUT real.mpd`（参数顺序：输出在前），现在使用 `publishAnnotations=false`。
- **单行编辑栏**：`MainComponent::resized` 按 Group.priority/required/menuable/optional 规划；溢出组件进入 `showMoreActionsMenu`（TextEditor 以弹窗编辑，回调同原控件）。紧凑传输栏隐藏说明标签。主窗口最小 760×460 逻辑像素。门：`--smoke-gui198-layout OUT`（中／日×深／浅×侧栏×四尺寸，单行、无重叠、状态栏/位置/传输可见、分隔条双击、自适应 20–50%）。实窗截图脚本 validation/gui-review-198/capture.ps1。
- **重叠标记**：`PianoRollComponent::nativeOverlapMarkers`（绘制于重叠绘制循环）、`nativeOverlapMarkerMouseDown`、`applyNativeOverlapOrganize(index, 1保留|2裁前尾|3裁后头|4连接)` 复用 `setNativeAudioOverlap`／`trimNativeNoteEdge`／`linkNativeAudio`。
- **翻译**：`I18n::loadTranslations` 重复键首行生效；`exportTranslations` 遇未知表头拒绝覆盖；新增 `engine.*` 渲染能力提示键。
- **OTTO**：`OtoWaveformEditorComponent::formatNumber` 与 `MaterialAnnotationEditor::msText` 统一 0.1 ms；未改动文本不回写。两个波形视图都画淡入／淡出斜坡并可拖动内侧端点（写同一 edge 字段）。
- **联动**：`materialSourcesChanged` 末尾对打开的素材选择框重建索引；`showStatusText(text, holdMs)` 保持提示。
- **已知 197 同样失败的专项**（非本轮回归）：timeline-selection(6)、material-binding(3)、oto-spectrum（环境）、native-vibrato/tempo-change 截图与最小宽度断言、accompaniment 1 项。
- **测试素材库隔离**：validation/otto.ini（空清单）阻止测试写入上级 D:\hjm\otto.ini；后者已被历史测试写入约 680 个 validation 段，待用户同意后清理。

## 已完成：虚拟连接收尾（NSF声音已获用户验收）

**最新用户验收与最终停点：** 用户确认 NSF／先拼接后合成三版自动滑音提升效果。四项收尾现已完成，最终12专项全过，重新完整渲染的三份NSF WAV与用户已验收文件SHA各自完全一致；**在此停止，未开始GUI198**。此前“未验收／仍待”阶段说明已被此条替代。操作与测试摘要见本机 validation/virtual-connections/CLOSURE-READY.md。

**邻接联动：** `NativeCoupledSelectionMove` 复用现有编辑时间轴warp后还原原物理owner；默认coupledMovement=true，菜单可选独立移动，已分离／大交叉不夹回也不造源。多音符／嵌套owner有无关音符时明确保护，改独立移动或先分离owner，不擅自伸缩da。`--smoke-native-virtual-coupled-move`20项含实际接缝、冷读PCM通过。

**贡献窗双柄：** [NativeVirtualHandoverWindow.h](../juce/src/NativeVirtualHandoverWindow.h)＋Model单事务setter/reset，稳定物理端点ID和相对偏移，限制真实支持／typed-middle。音符工具选组显示左右小柄，拖动预览／抬起提交，Esc取消、双击单窗复位。`--smoke-native-virtual-handover-window`27项、`--smoke-native-virtual-handover-gesture`10项含真实PCM最大差1.56e-8通过；失支持保留资料并报警而不静音。

**同高直接起拱：** `nativeVirtualCurveFromAbsoluteGrips` 复用原V2精确cubic/de Casteljau细分；两点同高不再拒绝控制柄，原标点预览／提交权威不变。`--smoke-native-virtual-flat-bezier`10项真实拖柄／实际目标／撤销冷读通过，无折线近似或新DSP。

**新增音符右键身份切换：** `ProjectModel::setNativeNoteTransition` 复用真实源覆盖／`validateNativeTransitionShape`，明确中间源分界、单步撤销／冷读，不写源库、不改 P/C／时钟／F0；nullopt恢复普通音。原生音符菜单提供切换／编辑中间分界／恢复普通，真实对话框按鼠标源时钟位置预填、用户确认，取消／过期不写；已有逻辑半桥、失效组端点／手调交接整体保护。`--smoke-native-note-transition-menu out`22项通过，9相关专项通过。

**用户指定保存工程的 NSF 三版渲染：** `--render-saved-nsf-three saved.hjpx models/nsf_hifigan OWN-output` 只加载指定HJPX，不替换为旧MPD、不重新转换源标注。实际已确认 Downloads/teio.hjpx（原写hjps未找到，经用户确认），BPM192/81片段81音符/约9.812秒；三版均实际 `nsf-hifigan-onnx[cpu]+variable-mel-hop-splice-first`、先拼接后合成、48kHz/24bit立体声。16虚拟组／18有效滑音窗口，歧义7对保守跳过；逐帧核对及31源WAV/13模型文件完整性通过。结果在 validation/virtual-connections/teio-hjpx-nsf-three/render46；不代表此前开发总目标或用户听觉已通过。

**完整 teio 最终技术核对（非用户验收）：** `--render-teio-full-virtual real.mpd OWN-output baseline|disabled|off|on` 四模式均完整228片段／228音符、221.201333秒，原MPD＋98源WAV字节不变。新全关基线／禁用组／安装197只读打开同一完整基线HJPX的WORLD导出，全部10,617,664帧以及WAV SHA逐位一致；安装EXE不变。完整滑音OFF／ON有真实差异但未试听判定。文件在validation/virtual-connections/fullteio45，原时间轴前约197秒空白必须提示，不裁成短片冒充整首。目标仍ACTIVE，未安装／未恢复GUI198。

**最高验收前提／全 teio 已渲染：** 用户要求完整工程可渲染后才评价自动滑音。`--render-teio-full-virtual real.mpd OWN-output off|on`保留全部228片段／228音符及原时间轴，明确WORLD，开／关均约5秒导出221.201333秒完整文件（实际音频区约197秒后）。全帧读回和10,617,664帧A/B比较完成，但试听／有效性未判定。修复实测219.35秒0.975ms自动窗口冲突：只自动／自动重寻真实锚点，不改手调或绕警告。`--profile-teio-request-fingerprint real.mpd`不复制素材，定点实测旧函数完整请求约1022ms，历史长等待本次未复现，不能声称原因已修复。9专项全过，安装未动。

**实际主窗缩放：** `--smoke-main-real-multi-bridge-window OWN-project.hjpx OWN-output`19项通过，实际Main HWND/UI1.25/GetDpiForWindow120DPI，原生2080×1265在工作区内；只捕获自有窗口。7成员选择／源贡献卡／两逻辑桥曲线／可见控制点预览提交撤销验证。截图发现卡片遮挡，现切入点工具收起卡片，不改模型；7相关专项全过。输入是向实际组件派发JUCE事件，不是用户物理鼠标／试听验收，安装197未动。

**真实多桥局部音频：** `--smoke-native-real-multi-split-audio real.mpd OWN-output` 提取实际共享端点的两条两半桥，只渲染7片段短窗（WORLD明确诊断），产出无组／仅路由／加滑音三份A/B。12项实际通过：作者事实指纹、原MPD/5WAV字节、A/B关逐位恢复、冷读逐位一致、播放导出差1.19e-7、两个滑音窗口实际活跃。**首交接20ms能量相对原叠加降低约5dB，已明确记录，未盲补增益，仍须试听**；这不是NSF或整句质量验收。

**长链逐交接手调：** 组内 `hopPitchCurves` 以左右端点 ID 定位；`nativeVirtualPitchHops` 共用逻辑桥投影，`prepareNativeVirtualPitchCurve` 共用整组／局部 V2 权威。原点工具现可编辑局部交接，前插成员不重命名旧曲线；共享底线之后叠加手调，菜单可只恢复当前段自动。`--smoke-native-virtual-hop-curve out` 验证鼠标／冷读／撤销／延伸／共享覆盖，`--smoke-native-virtual-multi-split` 增加局部两半桥手调＋UV／证明保护。后续窗口变更冲突仅暂停相交音高段、保留源绑定并明确诊断，远端交接不受影响。下文“逐 hop 仍未接”的旧阶段说明已由此替代；实际桌面与试听仍未验收。

**波形一致性：** [NativeVirtualWaveformContext.h](../juce/src/NativeVirtualWaveformContext.h) 给作者波形键加入组内 peer 实际时钟／音高／UV／源文件戳依赖，不波及无关音符。引擎组 owner 发布原作者键，不拿清除 connected 标志的投影当 UI 身份。峰值控制线程复用 mixer 同一虚拟贡献对实际 PCM 逐桶测量；明确只含逐源路由权重，不是最终混音。弱 entry＋作者 hash 缓存跨重建复用，无关编辑不重测。`--smoke-native-virtual-peer-waveform out`14项通过，11专项全过；后续真实演唱／桌面试听仍待验收。

**虚拟曲线实际鼠标工具：** 原 ConnectionPitch 点工具现接受虚拟组 DTO，Model 草稿预览／一次提交携带组；顶点、端点时间、Bézier 两柄、曲率菜单、加点／删点／Esc／整轨笔刷共用既有路径。精确笔刷提取为 `composeResolvedConnectionPitchStroke`（旧／虚拟共用同一 splice），不是平行实现。`--smoke-native-virtual-curve-tool out`15项真实鼠标通过，原完整连接UI45项也通过。旧声明“专用鼠标交互全部未接”已由此替代；多 hop 逐段独立手调和实际桌面／试听仍待完成。

**非线性曲线新权威：** [NativeVirtualCurveCodec.h](../juce/src/NativeVirtualCurveCodec.h) V2 保存原形状／控制柄，实时锚点通过整曲线仿射变换适配；同高端点退化时精确 de Casteljau 细分，不采样成折线。Model setter 接受五种既有非线性、真实有声端点时间编辑和手柄 no-op 检测，内部极值／不支持端点整体拒绝；旧V1解释不变。卷帘手调组曲线覆盖源共享线。`--smoke-native-virtual-nonlinear-curve out`19项通过，12专项全过；**专用组曲线／端点手柄鼠标交互仍待接入**，此阶段不是完整UI验收。

**最新直接用户纠正——同文件非连续也允许：** a、b、c 中 a→c、重复／反向使用源区间都可走虚拟组。`NativeVirtualMember` 派生实际源范围，`nativeVirtualMembersSourceContinuous` 同时供规划与 Model 入口分流；不再仅按文件名判“同源不准虚拟”。真正连续相接的新源切片仍保留 partial-cut 权威，既有组不自动改类／断链。`--smoke-native-virtual-same-file-skip out`12项通过含实际PCM、音频链接分流、非零源时钟、撤销冷读与连续源反例，7相关专项全过。此前任何“同一录音一概拒绝”的阶段说明均由此纠正。

**统一 GUI／CLI／MCP：** [MelodyneImportOptimization.h](../juce/src/MelodyneImportOptimization.h) 两阶段复用现有检测与 Model。MCP `project_open`(MPD)／`import_melodyne` 支持3个默认false布尔 `auto_merge_consonants`／`auto_virtual_connections`／`auto_virtual_pitch`；恢复工具 `restore_merged_consonant` 同一存档权威、显式布尔确认。CLI `--import-mpd in.mpd NEW-out.hjpx` 配套3个 `--auto-*` 开关，不覆盖目标。各入口源转换显式 `publishAnnotations=false`，仅工程内标注，不隐式写原素材库；明确注册仍走原发布服务。`--smoke-melodyne-optimization-entry out [real.mpd]` 11项含实际MCP调用通过；实际CLI默认／仅滑音均0组、全开27组／35连接提交，源哈希不变。接口静态导航已重新生成，非音频验收证明。

**多两半桥长链：** [NativeVirtualGroupPlan.h](../juce/src/NativeVirtualGroupPlan.h) 将旧单证明＋附加证明解析为原物理成员／逻辑角色／索引范围；标量实时贡献按逻辑角色再分给唯一半段。扩展、自动导入、逐逻辑桥滑音、所有半段联动和视图身份共用这些证明。`--smoke-native-virtual-multi-split out` 14项通过含真实7源PCM、冷重开、UV及显示；真实 test1 只读模型预览已提交全部3个两半桥（证明计数1＋2），无原文件写入、无NN。下文“多两半桥仍未完成”的阶段说明已被此项取代；真实演唱／整窗验收尚未完成。

**已有链延伸新入口：** [NativeVirtualChainExtension.h](../juce/src/NativeVirtualChainExtension.h) 保留旧有向边及组 ID，在同一 Model 事务中延伸／合并普通链，拒绝分叉环路、真额外声部及会丢失手工曲线的合并。自动新候选可共享端点，不重写输入已有组；长链自动 pitch 按2音／完整桥3音分成局部窗口，渲染消费各窗口而非覆盖全链。`--smoke-native-virtual-chain-extension out` 20项通过含生产请求、撤销／冷读及两条完整 typed bridge 共享端点。**多个两半桥的长链仍未完成**，现有四片段证据不会被丢弃来强行延伸。

**共享节点／故障隔离新专项：** `--smoke-native-virtual-shared-pitch-gesture out` 11项通过，实际卷帘抓取共同节点、两侧预览、提交／撤销／冷读和渲染目标一致（原 owner 不合并）。[NativeVirtualRenderPlan.h](../juce/src/NativeVirtualRenderPlan.h) 新增可选不可用组诊断；作者校验仍严格，生产播放逐组隔离缺失成员／WAV，禁止坏组使整首静音；显示警告且导出仍阻止静默忽略。`--smoke-native-virtual-unavailable-group out` 6项通过含真实回调逐位对照与明确导出拒绝。

**最新入口（任意链／共享模式）：** 用户已确认音频链接也只能提交虚拟组，并为组增加 `sharedPitch`。`ProjectModel::linkNativeAudio` 跨源→同一 `setNativeVirtualConnectionForNotes(...sharedPitch=true)`，不绕回旧复合 writer。普通链不再限2／3／32；AudioEngine／贡献卡统一用无分配标量 `nativeVirtualMemberContribution`。新 [NativeVirtualSharedPitch.h](../juce/src/NativeVirtualSharedPitch.h) 临时投影复用 `sharedPitchLines`，原 owner／文件／ID 不变，UI 与请求均消费同一线。`--smoke-native-virtual-chain-shared out` 12项通过（含40成员、7源逐样本PCM、冷重开和真实卷帘共享线）；最终12专项全部 exit0。已有组延伸共享端点、多个两半桥共处长链、完整共享节点编辑及 peer 变更后的波形身份仍待完成。下文旧阶段说明是历史，不代表当前所有能力仍未接入。

[设计及实施边界](native-virtual-connections-design.md)。[NativeMld5HandoverSupport.h](../juce/src/NativeMld5HandoverSupport.h) 是供 `--render-native-seam` 与 `--render-project-mld5` 的 `HACHI_SEAM_TEST_HANDOVER_SUPPORT=1` 有界诊断试验调用的资格与权重规划器（非默认），使用已对齐的三路 PCM，不以 F0 缺失推定静音；[当前实测边界](mld5-cross-source-reference-audit.md)。[Mld5SourceCycleEvidence.h](../juce/src/backend/Mld5SourceCycleEvidence.h) 是尚未接入渲染器的局部 PCM 周期复测模块，要求多个窗及自相关/归一化绝对差相互支持，不修改任何已保存曲线。[Mld5VcCandidateGuard.h](../juce/src/backend/Mld5VcCandidateGuard.h) 是合成后接受/回退判定（前中后分段、电平与样点台阶），[MldSourceAssemblyTrial.h](../juce/src/backend/MldSourceAssemblyTrial.h) 是显式 `HACHI_MLD_ASSEMBLY_ACCEPTANCE=1` 下的先拼接后合成诊断；两者均非默认。[NativeVirtualConnectionPlan.h](../juce/src/NativeVirtualConnectionPlan.h) 只派生明确端点的双素材／带识别衔接音三素材窗口，不提交工程、不新增DSP。桥接身份来自 kind 与 source middle，不使用 `e_g` 等名称猜测。专项入口 `--smoke-native-virtual-plan out`；[NativeVirtualGroupIO.h](../juce/src/NativeVirtualGroupIO.h) 与 ProjectModel 已接持久组/撤销/解除，`--smoke-native-virtual-model out` 已验证基础往返。跨源旧操作转发 `setNativeVirtualConnectionForNotes`，`--smoke-native-virtual-entrypoints out` 检查没有第二套 legacy 写入。[NativeVirtualRenderPlan.h](../juce/src/NativeVirtualRenderPlan.h) 是 render-snapshot 路径投影，暂时抑制原内部直接边而保留原工程数据；AudioEngine LoadedClip 复用统一 fadeEnvelope 消费组权重，`--smoke-native-virtual-mixer out` 为控制 PCM 校验。后两项新专项实施中，以实际运行报告为准；能量谷补偿、独立源拆分、自动滑音、辅音合并和导入选项尚未完成，不能把规划／模型测试冒充用户试听验收。

[NativeVirtualPitchPlan.h](../juce/src/NativeVirtualPitchPlan.h) 的 `--smoke-native-virtual-pitch-plan out` 验证稳定有声锚点、目标走势、手工保护和跨无声桥参考规划（16 项通过）。已复用 `overlayResolvedConnectionPitchCurves` 接入原 request 路径，并加入仅作用于相关片段的组曲线缓存摘要；`--smoke-native-virtual-pitch-request out` 验证目标改变/UV保护/关闭恢复，不代替演唱试听。AudioEngine 的 `virtualBindingAt` 将组增益严格限制在成员实际支持内，支持 da_re 的 re 接组而 da 保持原 PCM；mixer 专项11项通过。`nativeVirtualOwnersIndependentlyRenderable` 现仅拒绝同一已混合 owner 内的实际重叠、无法分别加权的音符，而非所有多音符片段。

移动绑定专项 `--smoke-native-virtual-move out` 覆盖单音／组原生移动、移调、交叉、嵌套、撤销／重做、冷重开及实际音频回调（20 项通过）。`NativeVirtualResolveMode` 将新建候选验证与已有连接解析分开：后者保留成员 ID 和方向，纯几何移动不拆链。当前真实空隙仍静音而关系保留，尚未完成同源式邻接伸缩，不能把这项测试当作全部操作／声音适配完成。

手工组曲线基础：`setNativeVirtualPitchCurve`／`resetNativeVirtualPitchCurve`，旧 `setConnectionPitchCurve/Point` 遇组 ID 转发同一 writer，跨源旧图只读，不能旁路。`NativeVirtualGroupIO` 持久 normalized-time／live-chord residual，支持移动、移调、冷重开与撤销。`--smoke-native-virtual-pitch-edit out` 17 项通过。当前提交仅接受固定首尾锚点及线性段，完整曲率/端点拖动与界面未完成，明确拒绝非线性手柄而非静默近似。

[NativeVirtualAutoConnect.h](../juce/src/NativeVirtualAutoConnect.h) 为导入候选发现，提交仍只调用 Model 公共虚拟组动作；typed 桥优先，不按名称，已有组不覆盖。导入页 `import.autoVirtualConnections` / `import.autoVirtualPitch` 均默认关，Main 两条用户确认分支在最终轨道配置后调用同一优化入口。`--smoke-native-virtual-auto out` 16 项通过（含真实设置控件默认值）。辅音合并、CLI/MCP 显式优化参数、真实工程识别质量仍待完成。

两半衔接音新基础：[NativeSplitTransitionPlan.h](../juce/src/NativeSplitTransitionPlan.h) 区分“独立识别到的一个逻辑桥”和原始 join/source 证据，验证四物理片段→三逻辑角色。内部实际源切点直接为桥中间分界，不按能量中点，不把左右正常音重叠当第四声部。`--smoke-native-split-transition-plan out` 16 项通过（纯规划，不是实际四源渲染/自动识别完成）。[MelodyneImporter.cpp](../juce/src/backend/MelodyneImporter.cpp) 的只读 `inspectJoinGraph` / `--inspect-mpd-joins input.mpd output.json` 输出原始 graph 字段，不解析/复制媒体；真实 test1 只读运行通过并核对原 SHA 不变。当前 detector 仍会跳过连接片段，后续需要接逻辑桥识别/登记及四物理组混音，不能以这项基础宣称图示已自动支持。

四片段实际组路径：`NativeVirtualGroupPlan.h::resolveNativeVirtualGroup` 是模型/混音/显示共用分发器，桥源证据由 `NativeVirtualGroup.splitTransition` 经同一创建接口持久保存，`NativeVirtualGroupIO` 严格验证14字段。render 缓存四物理成员/三逻辑贡献，无内部额外虚拟边；`--smoke-native-split-transition-mixer out` 已验证实际回调、关闭 PCM 逐位恢复、撤销/重做、冷重开、同一入口及不按交叉 start 排错桥前后。自动两半识别和OTTO单逻辑行登记尚未接入；四片段自身各半单独移动的连续伸缩还需实现，不把当前纯整体移动等同完整操作验收。

最新两半检测：[NativeSplitTransitionDetection.h](../juce/src/NativeSplitTransitionDetection.h) 消费导入器在图销毁前保存的 `MelodyneImportResult.continuousSourceJoins`（明确 source/element/join/非默认时钟证据），组合短连续片段、稳定有声前半、真实切点能量谷与唯一左右上下文，名称无关。`--smoke-native-split-transition-detection out` 15 项通过；开启自动虚拟连接时优先经同一 Model 提交四物理组。默认关闭无音频扫描。只读 `--inspect-mpd-split-transitions input.mpd output.json` 不递归找媒体、不转标注、不复制/渲染；真实 test1 保留17对源事实、输出3候选，无缺失、原SHA不变，不是人工正确率验收。OTTO 单逻辑桥登记仍未接入；默认身份登记不能因此宣称已经支持两半桥。完整相邻多桥链共享端点也仍需扩展，现有单组成员互斥会跳过后续共享端点候选。

独立身份／明确注册：`ProjectData.logicalTransitions` 保存两半属于一个发音的完整源范围与真实切点，`NativeLogicalTransitionIO.h` 与组共用源证据 codec；身份不触发音频优化、不改半片段 C/P/voicing，注册音乐指纹排除它。`ProjectMaterialRegistrationFacts::derive` 在用户确认注册时合并两个 source facts 为一条 transition 行/两个绑定成员，由既有 prepare/stage/publish 发布；`--smoke-native-logical-transition-registration out` 13 项通过含实际 OTTO 冷读一行。导入旧 sidecar 转换尚未做相同合并，不混淆两条路径。

`--smoke-native-virtual-connection-ui out` 验证真实 PianoRoll 缓存、两半绿色视图身份（原 NoteData 不变）、两个外连接标记、菜单整组选中/贡献卡/开关对照/滑音请求/解除/撤销；软件固定1100×700预览已检查，非真实整窗 DPI 验收。原 `--smoke-registration-facts` 的“两个独立 variant ID”断言在当前与已安装197均失败，其他项通过，已记录而未伪称历史专项全通过。

导入 sidecar 一致性：[NativeLogicalTransitionSource.h](../juce/src/NativeLogicalTransitionSource.h) 共用完整逻辑 transition 行构造及精确源半行匹配；Main 在转换前识别逻辑身份，SampleSettings 只整理证明充分的 fresh half rows，再走原 save。显式注册 Facts 使用同一构造权威，其他行不改、冲突警告、重复幂等。`--smoke-native-logical-transition-registration out` 现17项通过，包含实际 sidecar 冷读一行与两半原时钟/请求精确一致。此前“旧 sidecar 仍是半行”的阶段说明仅属历史状态。

辅音合并基础：[NativeConsonantMergePlan.h](../juce/src/NativeConsonantMergePlan.h) 为纯同源规划，不走跨源虚拟连接。明确齿音决定＋原始相向 join/source 事实＋精确源切点，合并保留元音 ID/中心/走势/颤音和所有 warp 节点；P=切点，C=元音原P，否则C=P，逻辑桥任一半排除。`--smoke-native-consonant-merge-plan out` 18项通过。原片段目前仅完整复制到规划输出，持久 Model 合并／冷重开拆回／自动检测／默认关闭开关尚待接入；不同表达增益/包络明确拒绝而非丢失。不能把纯规划通过冒充辅音合并功能已交付。

辅音实际提交／持久拆回：Model `mergeMelodyneConsonant`／`restoreMelodyneConsonant` 通过原 `toValueTree/fromValueTree` 二进制 codec 保留两片段，不另做通用分割；`NativeConsonantMergeIO.h` 严格版本/身份/SHA/有界存档。当前源路径+原SHA支持同字节注册搬移，恢复编辑后状态需要显式确认。`NoteData.consonantMergeId` 经存档核验保护转换中的独立 P/C，普通导入不变。`--smoke-native-consonant-merge-model out`16项通过（含冷重开完整原指纹拆回、源搬移、OTTO P/C、转换请求一致），自动识别/默认关闭开关/恢复UI仍待接入，不能提前称已交付。

默认关闭辅音优化：[NativeConsonantMergeDetection.h](../juce/src/NativeConsonantMergeDetection.h) 验证真实源 join/warp + explicit-UV + 稳定元音，再用短 PCM 高频/过零/非周期证据；marker 仅支持，纯高频周期音/呼吸/逻辑桥/竞争候选不吞并。`autoMergeMelodyneConsonants` 只委托既有 Model 持久合并。导入页 `import.autoMergeConsonants=false`，Main 在旧P被转换之前处理；新右键19820走存档恢复并明确确认后续编辑丢弃。`--smoke-native-consonant-merge-detection out`15项通过含真实设置及菜单。只读检查实际 test1 为17源事实/3桥候选/0辅音候选，17前段都未通过明确全UV门槛，未强行合并；不是实际齿音演唱验收。CLI/MCP优化参数仍待接入。

导入非完全切割的移动联动：[NativeCoupledSelectionMove.h](../juce/src/NativeCoupledSelectionMove.h) 按真实导入证据（同 usage group／同录音／相向连接标志／源与目标接缝吻合）联动，复用既有 warp 投影，`moveNativeNotes` 先走此路径并保持单次撤销；未触及该关系时原独立移动不变。只有同源的 `splitTransition` 两半联动，普通跨源虚拟成员仍可自由分离／交叠／交叉。[AudioEngine.cpp](../juce/src/AudioEngine.cpp) 的 `virtualBindingAt`／`fadeEnvelope` 改用与混音一致的采样时钟（修复移动重叠时 0.0605 的 PCM 偏差）。`--smoke-native-partial-cut-move out` 15 项通过，四片段混音入口另加 5 个移动渲染用例；真实工程拖动试听仍待完成。

## 更新197：衔接音、自然源音高与 MIDI

`PronunciationTiming.h/.cpp` 的 `NativeTransitionShape` 只持有严格内部源分界；`OtoWaveformEditorComponent` 在过渡发音模式下复用已有边界／fade 编辑，不显示 C/P/V 控件。`NativeTransitionDetection.h` 是 Melodyne 导入的保守短完全切割能量谷分类器，默认开关由 `SettingsComponent` 的 `import.autoRegisterTransitions` 管理；`ProjectMaterialRegistrationModel.inc` 的音乐源指纹排除纯身份注释，避免类型登记制造音频变更。

`NativeScoreMaterialReplacement.inc` 与 `ProjectModel.cpp` 的 `nativeSourceTrendTranspose` 让新原生绑定沿既有 owner clock 保留真实源走势并移到目标中心，显式用户音高编辑优先。`ProjectModel.cpp` MIDI 全文件／单轨共用精确 Lyric onset，缺省 `-`。聚焦入口：`--smoke-native-transition-detection`、`--smoke-native-transition-shape`、`--smoke-native-source-trend`、`--smoke-native-midi-material`；teio 专用 `--smoke-teio-transition-registration`。仅 teio 做真实 CPU PCM gate，东京工程未运行。

## 更新196：单标签与设置主题同步

PianoRoll 普通原生发音统一在音符级标签路径输出，不能按 C/V 各画一次；`nativeWaveformLabelBounds` 使用每音符的实际样式高度和先行支持起点。[SettingsComponent.cpp](../juce/src/SettingsComponent.cpp) 的 themeEdited 区分明确主题改动和其他设置；`lookAndFeelChanged` 同步页／标签页／现有文本字形色，Main 为设置的独立窗口共享自身 HachiLookAndFeel。`--smoke-native-material-appearance out` 增加重复别名分段截图与真实主题／样式控件回归；final25 证据不冒充音频验收。

## 更新195：登记源切点与音符外观

[NativeMaterialContinuity.h](../juce/src/NativeMaterialContinuity.h) 只派生真实后继／同源时钟切点、先行显示支持和相位颜色，不新增持久时钟或音频写者。PianoRoll 展开子源前缓存切点，源／渲染波形按同一所有权分配；每个所有者的时钟在绘制／命中循环共享。NativeNoteTiming 的连续组移动保留完整 score-aligned 源支持，UST/MID 协议乐谱的起点即目标 P；PronunciationTiming 统一登记衔接音无先行的 getter/setter。

[SettingsComponent.cpp](../juce/src/SettingsComponent.cpp) 的界面项 `ui.noteStyle=mld/rep` 由 Main 应用到 PianoRoll，非法值回 mld。 [SourceWaveformPreview.h](../juce/src/SourceWaveformPreview.h) 使用相位同色包络，不再用原火焰色带。新命令 `--smoke-native-material-appearance out`，验证切点、两样式／两主题亮度、命中／移动和真实设置保存；[测试源码](../juce/src/tests/NativeMaterialAppearanceSmoke.h) 明确使用控制事实，不冒充 NN 验收。[完整说明](native-material-appearance-195.md)。

## 更新194：鼠标操作分工（仅界面）

[PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) 在已有音符命中／移动权威上记录再次短单击意图，释放后通过系统双击间隔延迟，最后仍调用原菜单33素材动作；快速双击取消待执行意图、保留 `alignNotePreutteranceToGrid`。长按、拖动、键盘、失焦、修订／选中变化会使延迟请求失效。[操作专项](../juce/src/tests/NativeNoteClickInteractionSmoke.h) 入口 `--smoke-native-note-clicks out`，没有 AudioEngine、NN 或音频对照。不再将双击写作选择素材入口；193的历史完整音频证据保留，不重复运行。

## 更新193：乐谱原生替换／C=P／物理交叠强制连接（待用户验收）

[行为及实际证据](native-score-replacement-193.md)。[NativeSourceReplacementPlan.h](../juce/src/NativeSourceReplacementPlan.h) 为纯时钟规划；[NativeScoreMaterialReplacement.inc](../juce/src/NativeScoreMaterialReplacement.inc) 仅由 ProjectModel 引入，批量提交和单音乐谱替换不得另建写者。[MainMaterialSourcePicker.inc](../juce/src/MainMaterialSourcePicker.inc) 持有 Main 的同一选择会话，复用 Catalog 精确连续行和最终重解析；候选试听复用 Main 原音传输。

[NativeOverlapConnection.h](../juce/src/NativeOverlapConnection.h) 是现场物理交叠证明。[PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) 展开显示子片之前缓存有效边界／滑音投影，绘制不额外复制整工程；AudioEngine 新式交叠的滑音／缓存键使用原物理轨，无该结构的旧路径不变。SampleSettings 转换 Melodyne 时默认源 C=P，保存旧时钟后再同步目标锚点。

新命令：`--smoke-native-score-material-replacement out`、`--smoke-native-score-replacement-ui out NSFmodel`、`--smoke-native-force-connection out`、`--smoke-native-force-connection-ui out`、`--smoke-melodyne-timing out actual.mpd [legacy.hjpx]`。实际 UI 测试仅由 MainComponent TU 引入，不在 Main TU 重复定义。teio 仍使用 `--smoke-registered-project-audio project out NSFmodel`，必须比较冻结版本、注册前／收纳后／冷重开三阶段实际 PCM，不以接口清单代替验证。

## 用户实际保存／三模式／重叠放入修复（2026-10-23 更新192）

`JapaneseAutoAnnotation::infer` 接收显式 `InferenceMode`，不得依手工栏是否为空猜执行阶段；`JapaneseAnnotationBatch` 分开只读 `recognitions` 和可发布的对齐 `results`。Dialog 只适配三模式、回填及确认，OTTO 仍由 Batch 的同一原子发布权威写入。实际提交后释放门闩，再由 Main 刷新同一干净人工窗口的新确切 Session／指纹；源发布和普通重开统一经 Main 前检／完成回调，将稳定 Session audioVariantId 传给 `ProjectModel::applySourceSettingsWithReport` 的可选确切 scope。不能以一套变体的行覆盖其他变体或给 bare 音符猜登记。

`NativeMaterialSelectionPlan.h` 为真实 `addMaterialPronunciations` 服务：保留支持快照，按用户实际选择规划物理并集与不重叠的所有权，使用明确源锚点而非中点猜测。裁剪实际关系供既有 `NativeSourceEdgePlan` 验证；源别名保存不得清除项目实际使用后继。

新增命令：`--smoke-japanese-inference-modes out realAudio models`、`--smoke-japanese-inference-dialog out realAudio models`、`--smoke-native-material-overlap out`、`--smoke-native-source-reopen-scope out`；真实 Main 入口沿用 `--smoke-main-japanese-annotation out models realAudio`。实际结果、旧绑定专项既存失败和包内推理证据见 verification/annotation-save-modes，不以接口或测试文件存在代替运行。

## 自动标注人工修正闭环（2026-10-23 后续）

`PronunciationTiming` 的 affine／clip／merge／default／edit NativePronunciationEdges 函数是边界编辑共同权威，供 Session、现有概览／精确编辑器及自动标注生产者复用。未明确改边界字段时，源范围修改按既有语义仿射映射；源标注拆分裁剪物理窗、合并仅取真正最外侧。`NativeSourceEdgePlan` 使用组合时钟分配已激活外沿跨切片的增益贡献，拓扑外沿身份与窗口覆盖分开；AE 对带 profile 的采样时间使用同一实际 sample-grid，不改变无 profile 算式。`NativeNoteTiming` 对 profile 与已知物理端点、当前时钟仅相差数值容差的投影保留原精确锚点，不放宽 codec。

新增：`--smoke-native-pronunciation-edge-edit <输出目录>`、`--smoke-native-edge-profile-gui <输出目录>`、`--smoke-native-source-slice-edges <输出目录>`。分别验证真实 Session 保存／撤销、现有 GUI 源及局部目的地、实际 ProjectModel 拆分与跨子素材 PCM。结果以 verification/annotation-editing 为准。

## 显示菜单能力修复（2026-10-23）

旧配布 r 编译成功后定点移植：`MainComponent::viewMenuItemEnabled(int, TrackType)` 为显示菜单与调用守卫的共同策略，`selectedEditorTrackType` 从模型读取选中轨道类型，不读算法下拉框。Hachi 灰禁拼字信息，UTAU／DiffSinger 使用实际音素显示；原生实际波形与辅音虚线仅 Hachi 可用。`Theme.cpp` 的弹出菜单禁用文字保持 opaque muted 灰色。`tests/EngineViewCapabilitiesSmoke.h` 由 MainComponent.cpp 单次包含，命令 `--smoke-engine-view-capabilities <输出目录>` 记录三轨菜单、守卫、偏好及深浅主题 PNG；测试结果以实际报告为准。保留自动注音、源试听与 CSV 门闩入口，未覆盖 Main 整文件或改动 DSP。

## 开发包修复入口（2026-10-22）

当前修改基线为 `HachiShifter-0.2.6-dev/source`。别名发布由 `ProjectModel::applySourceSettingsWithReport` 同步显示元数据（局部调音快照仍保留）；`PianoRollComponent` 不用继承的“-”区段文字遮挡已命名发音。`AssetManagerComponent::refreshMaterialAnnotations` 供快速／精确编辑保存复用，`OtoWaveformEditorComponent::materialSourceSaved` 刷新共用发音外层。此修复按用户要求仅编译、不执行测试或渲染。Melodyne 导入将真实同录音连接组保存为 `ClipData::materialSourceUsageGroupId`，由 `ProjectMaterialRegistrationFacts::derive` 生成实际多行变体，`prepare` 合并相同完整标注集；旧工程缺失端点时不猜分组。

## 当前整合导航（2026-10-22，开发中，尚未整体验收）

公开版本仍为 **0.25**，WCSNDM 仍为 **0.0803**。阶段一已获用户验收；2026-10-22 后已授权接通社区 CSV 与日语 ASR／TIFA 并要求实际专项测试。当前导航优先于以下历史暂缓记录。

第二阶段权威入口：`MainCommunityDatasetImport.cpp` 复用 `CommunityDatasetIO`、导入向导和 OTTO 原子写入；`JapaneseAutoAnnotation` 调用原生 `JapanesePhonemeAsr`／`TifaJapaneseAligner` 生成音节提案，`JapaneseAnnotationBatch`／`MainJapaneseAutoAnnotation.cpp` 负责预览、明确发布及生命周期。`NativeSourceEdgePlan` 解析当前明确同源链接的实际外沿，`AudioEngine::fadeEnvelope(LoadedClip,...)` 复用混音权威，无 profile 旧路径不启用。`MainComponent::startSourcePreview/stopSourcePreview` 与 OTO `PlaybackHost` 共用 raw audition，文件全段、发音精确区域，不改音乐。流程、包内模型、许可和限制见 [日语注音说明](japanese-annotation.md)。

新增专项以 Main.cpp 参数为准：`--smoke-main-community-import`、`--smoke-japanese-auto-annotation`、`--smoke-main-japanese-annotation`、`--smoke-japanese-annotation-safety`、`--smoke-native-source-edge-plan`、`--smoke-native-source-edge-mixer`、`--smoke-source-preview-ui`、`--smoke-engine-view-capabilities`。实际结果见随包 verification；模型 ready、测试文件存在或历史记录均不替代本次运行证据。

| 功能 | 当前权威入口与边界 |
| --- | --- |
| 三种轨道 | [ProjectModel.h](../juce/src/ProjectModel.h) 的 `TrackType`、`effectiveTrackType`、`addTypedTrack`；Hachi／UTAU／DiffSinger 与渲染器、伴奏标记分离。`addUstFile` 默认目的类型为 Hachi。[MainComponent.cpp](../juce/src/MainComponent.cpp) 的 `refreshTrackEditingInterface` 负责现有界面的类型分流，不另建工程模型。 |
| USTX 格式边界 | [UstxImporter.h](../juce/src/backend/UstxImporter.h) 的严格 YAML 读取进入既有 `UstProject` 公共映射。0.8 的 480 ticks、声部绝对位置、多轨道及不支持字段警告不等于完整 OpenUTAU 行为兼容。 |
| 音源家族保护 | [UtauRenderer.h](../juce/src/backend/UtauRenderer.h) 的 `RequestedVoicebankFamily`／`resolveRequestedVoicebankFamily`；请求明确声明 UTAU 或 DiffSinger，错误家族拒绝而不静默换引擎。真实 DiffSinger 神经模型正向验证仍缺资源。 |
| 同录音多套注音 | [OttoMaterialIO.h](../juce/src/OttoMaterialIO.h) 的 `listAudioVariants` 及带 `audioId` 的加载／保存／替换；同一路径可对应多个稳定音频 ID，物理文件不复制成多份。未指定 ID 且路径歧义时拒绝。 |
| 社区数据集 | [CommunityDatasetIO.h](../juce/src/CommunityDatasetIO.h)：openvpi `transcriptions.csv` 的读取、显式字典／分组、规划与原子发布；不是自动对齐器。[CommunityDatasetImportDialog.h](../juce/src/CommunityDatasetImportDialog.h) 是调用同一服务的导入选择向导；当前已进入宿主模拟 GUI 测试但尚未报告通过；生产 Main 整合未验收。 |
| 工程素材登记 | [ProjectMaterialRegistration.h](../juce/src/ProjectMaterialRegistration.h) 的 `prepare`／`makeCandidate`／`stage` 与租约发布；[ProjectMaterialRegistrationFacts.h](../juce/src/ProjectMaterialRegistrationFacts.h) 默认拒绝未确认事实，仅接受用户明确确认的现有摆放解释。模型由 `adoptRegisteredMaterialBindings` 一次撤销地收纳引用，不重分析、不重排原时钟。 |
| 当前音符局部参数 | [MaterialAnnotationSession.h](../juce/src/MaterialAnnotationSession.h) 的 `EditScope`／`NoteScopeBinding` 与 [ProjectModel.h](../juce/src/ProjectModel.h) 的 `getNoteMaterialLocalBinding`／`applyNoteMaterialLocalRow`／`restoreNoteMaterialLocalRow`。源发布和项目局部应用分离；完整两个 GUI 入口仍待验收。 |
| 重叠线与选择器 | [PianoRollComponent.h](../juce/src/PianoRollComponent.h) 的 `setShowOverlap` 默认关闭；现有 View 菜单 613／`ui.showOverlap` 只控制音符内黄色交叠线，不改工程。素材选择器仍只能右键显式打开一个，与此显示开关独立。 |

新增命令以 [Main.cpp](../juce/src/Main.cpp) 实际分支为准：

- 各取一个输出目录：`--smoke-track-types`、`--smoke-track-editing-interfaces-ui`、`--smoke-voicebank-family`、`--smoke-ustx-importer`、`--smoke-material-variants`、`--smoke-main-material-variants`、`--smoke-project-material-registration`、`--smoke-project-material-registration-model`、`--smoke-registration-facts`、`--smoke-note-material-local-override`、`--smoke-local-material-scope`、`--smoke-connection-pitch-ui`、`--smoke-overlap-selector`。
- `--smoke-community-dataset <输出目录> [NSF模型目录]`；模型缺省时不能据此声称神经音频通过。
- `--smoke-community-import-gui <输出目录> <NSF模型目录>` 是新向导测试分支，登记了命令不等于已经编译或通过。
- `--audit-project-material-registration <工程> <输出目录>` 只审计携带事实，不把每个音符／分析帧认作词或音节。
- `--smoke-registered-project-audio <输出目录> <工程> <NSF模型目录>` 用于登记前／收纳后／冷重开实际音频门槛；28b 真实 teio 的 23 项检查通过，31 个物理录音／81 套变体，三阶段实际 CPU ONNX 无警告／回退且解码 PCM 完全一致，见 [实测输出](<G:/hjs-tc/tmp/teio-reg28/stdout.txt>)；这不是 Main 登记 GUI 的验收。

当前结果及限制见 [实现状态](native-material-implementation.md)。接口清单／指纹待可变头文件稳定后统一再生成，本次未运行接口生成器。

## 原生素材基础导航（早期整合记录）

- `juce/src/OttoMaterialIO.{h,cpp}`: compact folder-level codec, stable IDs, strict validation and atomic conflict-protected writes.
- `juce/src/OttoMaterialMigration.{h,cpp}`: explicit all-or-nothing legacy migration and lossy path-aware standard OTO export.
- `juce/src/MaterialAnnotationSession.{h,cpp}`: shared non-destructive multi-pronunciation draft/history/publication service.
- `OtoWaveformEditorComponent::forMaterial`: the single precise editor extends the existing UTAU component; native overview/default and double-click detail share one draft. `MaterialAnnotationEditor` is only its internal overview child; there is no parallel compatibility editor action.
- [NativeExpression.h](../juce/src/backend/NativeExpression.h): one shared native gain/tension/breath DSP used by native-file and real NSF voicebank rendering. Native semitone formants are applied to final Mel before ONNX inference, not guessed FLAG units.
- [PronunciationTiming](../juce/src/PronunciationTiming.h): one P/C interpretation for all annotation views, default one C/one elastic V; `vowelSplitsExplicit` allows only explicitly named manual subdivisions. Source analysis epochs never imply authoring regions. Simplified consonant mode stores only its boolean intent; C-P is derived.
- `MaterialAnnotationSession::splitVowel/editVowel/mergeVowels`: atomic named authoring planners shared with the detailed editor. Draft normalization does not publish or rewrite the recording.
- `ProjectModel::alignNotePreutteranceToGrid`: default note-tool double-click translates the note onto the nearest feasible tempo grid without flattening pitch or changing selected duration/automation. The existing timing planner preserves C/pre-P and allocates stretch only to elastic V.
- `ProjectModel::setNotesPortamento`: explicit pitch-only graph edges; no source join, amplitude splice or note-control duplication. Graph-aware `sharedPitchLines(track, connections)` and `connectionPitchDigest` are shared editor/render contracts; protocol-note display also uses the canonical `AudioEngine::projectTrackNotePitch`. Compiled graph-handle, mixed-batch, strict global-seam and real forced-pitch audio fixtures have passed; this does not replace all-backend or final human acceptance.
- `PianoRollComponent::PitchScope`: focused versus whole-current-track editing. View item 612/preferences choose scope without musical undo or audio changes. Track strokes use the common `composeNativePitchStroke` and atomic `setPointCurves` pipeline.
- New acceptance commands: `--smoke-pronunciation-timing`, `--smoke-named-vowel`, `--smoke-adjacent-pronunciation`, `--smoke-vowel-stretch-alignment`, `--smoke-material-source-replacement`, `--smoke-forced-portamento`, `--smoke-track-pitch-scope` each take output; `--smoke-vowel-timing-audio <output> <nsfModel>` requires actual ONNX inference. Source/test presence alone is not a pass.
- `ProjectModel::applySourceSettingsWithReport(..., apply=false)`: publication preflight; default true applies one identity-based project transaction.
- Pure/model checks: `--smoke-otto-material`, `--smoke-material-annotation`, `--smoke-material-binding`, `--smoke-material-insertion`, `--smoke-native-connection-graph`, `--smoke-material-topology`, `--smoke-native-nsf-compatibility`, `--smoke-midi-export-scope` (each takes an output directory).
- Compiled UI captures: `--smoke-unified-material-editor`, `--smoke-material-asset-tree`, `--smoke-unified-draw-action`, `--smoke-single-entry-ui`. Capture existence is not visual acceptance: open and inspect the images.
- Real offline PCM fixture: `--smoke-material-topology-audio <output>` (two placements, source splits, save/reopen and exact stereo PCM). `AudioEngine(false)` does not open a device; normal GUI construction remains unchanged.
- Combined workflow: `--smoke-native-workflow-e2e <output> <nsfModelDirectory>`; requires isolated `HACHI_TEST_SETTINGS_DIR`, real GAME+FCPE resources and NSF model, and fails on analysis/fallback/automation/audio mismatch. This generated fixture does not replace the previous real-project references.
- Native controls: `--smoke-nsf-native-expression <output> [modelDirectory] [recording]`; without a model only DSP/mapping is tested, not real ONNX.
- `--render-project <project> <wav> [voicebank] [resampler] [nsfModel] [soloIndex] [splice|process|process-merge]` uses the same engine offline. Optional diagnostic ablations are explicitly labelled in logs and are not acceptance at unchanged settings. The old-project noise-protection default and decoder UV carrier are covered by `--smoke-native-nsf-compatibility`; new projects keep the explicit new feature defaults.
- Explicit CLI actions: `--migrate-otto-folder <folder> [classic|jie|mou] [--include-bare]`; `--export-otto-folder <folder> <output.ini> [--replace]`.
- Read [implementation status](native-material-implementation.md) for verified checkpoints and unfinished requirements. New annotation writes no longer use HJM CSV; historical entries below are retained for provenance, not current write policy.

更新 185：素材管理器增加声音文件名搜索框、清空按钮和无结果提示。搜索跨全部已注册及工程音源文件夹，包含未展开的子目录；文件名包含匹配忽略英文大小写，支持中文。结果平铺显示“文件名（音源／素材文件夹名字）”，同名录音保留各自来源；清空搜索恢复原展开状态。`AssetManagerComponent::ensureSearchFiles` 在单工作线程枚举尚未加载的文件列表，后续输入只筛选缓存，不解码音频或建立 OTO 索引。结果回主线程按仍存在的文件夹归并，使用最新搜索词，项目移除的音源不会重新出现。点击、Enter、右键、双击和拖拽继续使用原文件与所属音源 OTO 设置。新增 `--smoke-asset-search`，回归树视图、OTO 裁剪拆分、普通音频加载和大型音源注册；结果与界面截图见 `test-output/update185/`。

更新 184：工程文件记录素材管理器打开／关闭状态。`ProjectData::assetManagerVisible` 随工程保存及恢复快照写入，旧文件缺省为关闭。`MainComponent::setAssetManagerVisible` 统一应用界面状态，加载工程、新建与替换工程同步恢复；用户切换通过 `ProjectModel::setAssetManagerVisible` 标记工程待保存，不新增音乐撤销项或触发音频重同步。音乐撤销／重做与普通 replace 保持当前面板状态。新增保存开／关、不同工程切换、全新模型读取、旧工程缺省、恢复快照与撤销重做验证，构建及安装版工程安全专项通过。报告 `test-output/update184/verification.json`。

更新 183：OTO 别名选择菜单在录音拖放位置附近弹出。`itemDropped` 将落点由主界面坐标转为屏幕坐标，传给 `importAssetAudio`；菜单先指定主窗口以保持 DPI 缩放，再使用 withTargetScreenArea 指定该落点，不再锚定素材管理器整块面板的下沿。位置在读取音频与 OTO 前捕获，鼠标随后移动不会改变落点。右键／Enter 加载按调用时鼠标位置显示。导入时间、目标轨道、别名内容与取消行为不变。构建与安装版 OTO 专项共 66 项检查通过；专项验证导入流程，未模拟实体鼠标菜单操作。报告 `test-output/update183/verification.json`。

更新 182：修复素材拖拽时整块素材管理器跟随鼠标显示。`AssetManagerComponent::mouseDrag` 原先未指定拖拽图，JUCE 因而截图整个源组件；现显式提供 220×26 逻辑像素的录音文件名标签，使用 2 倍像素图保持高 DPI 清晰。拖拽源、文件路径、所属音源与 OTO 类型数据及导入流程保持不变。构建与安装版 `--smoke-oto-audio` 共 66 项检查通过，覆盖三种 OTO 拖入、裁剪拆分及导出音频；该专项验证导入逻辑，不模拟实体鼠标拖拽。报告 `test-output/update182/verification.json`。

更新 181：OTO 类型选择移入每个素材音源文件夹行的右下角，使用 100×18 小下拉菜单，保留 40 像素文件夹行高，移除顶部全局选择行。每个音源独立选择普通 OTO、界 OTO、谋 OTO 或不读取；按音源绝对路径记忆，重新排序、切换工程与重启均保留。已有安装首次沿用原全局选择，之后各音源互不影响。

主入口 `AssetManagerComponent::otoImportKind(fileOrFolder)` / `setOtoImportKind(folder, kind)`；路径归一后以 SHA256 作为 PropertiesFile 键。内部拖拽、右键加载与 Enter 均按源录音所属音源读取类型，沿用更新 180 的统一解析、裁剪和拆分入口。树视图专项新增多音源独立设置、非当前音源拖拽、重排与磁盘重开验证，并检查 320/220 像素面板截图；回归 OTO 实际音频输出、普通素材加载与真实大型音源导入。报告 `test-output/update181/`。

更新 180：素材管理器新增统一且持久记忆的“OTO 类型”下拉框：普通 OTO（二区）、界 OTO（四区）、谋 OTO（二至四区）以及不读取（完整录音），首次默认普通 OTO。素材内部拖入音轨、右键加载和 Enter 共用 `MainComponent::importAssetAudio`。按选定格式读取录音所属的最近 OTO，普通用 oto.ini，界优先独立 oto.jie.ini 并合并 oto4.ini，谋用 oto.ini 与 otomou.ini；不跨格式静默替代。一个录音有多个条目时列出别名供选择，取消不改工程。

`SampleSettings::loadAudioOto` 只读该录音的祖先文件夹中相关 OTO，不扫描整库；`nativeAudioFromOto` 将 offset／正负 cutoff 转成真实源范围，普通固定区按 consonant 拆分，界按三边界拆成四区，谋按 C/V/S 与有效边界数拆分；零长度区不生成音符。`ProjectModel::addAudioFile` 接收可选 OTO，直接生成原生 ClipData 与独立 NoteData，复用既有插入、一次撤销、异步音高分析和保存，不转换或覆盖 HJM。分析只补充源音高，保留作者边界。不读取模式保留更新 179 的普通音频/HJM 行为。内部拖拽携带文件、根目录与所选类型；外部拖拽沿用原文件/副本策略。同时修复谋 OTO 二区简写 CV,offset,b1 被四字段门槛误跳过的问题。

专项 `--smoke-oto-audio <输出目录>` 验证三种格式、二／三／四区、正负截尾、无效范围、单步撤销／重做、真实拖入处理、选择持久化、音高分析后边界、工程重开及导出 PCM。回归普通素材加载、文件夹树和 3219 文件音源注册，报告 `test-output/update180/`。公开版本保持 0.25。

更新 179：素材管理器在非 U 模式也可导入、展开 UTAU 文件夹。右键录音选择“加载为音频素材”，或选中后按 Enter，按播放头位置导入并聚焦素材。选中原生调音轨道时复用该轨道和算法；选中 UTAU、DiffSinger、伴奏等轨道时新建普通音频轨道。文件夹导入后自动展开。浏览只枚举文件，加载复用普通音频分析，不应用 OTO 别名／拆音或修改录音与 OTO。分析后沿用普通音频流程生成 HJM 注释，已有 HJM 侧文件沿用原导入规则，双击参数编辑与拖动保持。

主入口：`AssetManagerComponent::loadAudio` 经 `onLoadAudio` 委托 `MainComponent::addAnalysedAudioFile` → `ProjectModel::addAudioFile`／`scheduleAnalysis`；右键与 Enter 共用，异步菜单捕获原文件并用 SafePointer 检查组件生命周期。新增 `--smoke-asset-audio <输出目录> <真实录音>`，验证原生轨道、UTAU 选区分流、异步音高分析、保存重开和源文件不变；复用音源导入性能与树视图回归。

更新 178：HN-SEP 完整谐波波形磁盘缓存由内置 HiFiSampler、非 U 噪声保护与 WCSNDM HN1 共用。实际输入 PCM、模型和配置内容 SHA256 加分离算法版本／声学网格决定身份；实际 PCM 相同才互用，保留两边原有预处理。内容校验、跨进程互斥、原子发布、512 MiB 磁盘预算及模型字节快照会话详见 [HN 模式说明](wcsndm-hn.md)。入口为 `backend/HnsepDiskCache.inc` 与外置 `hf_backend/hn_cache.py`，既有 `hifiSeparate`／`hn_mel.separate` 接入。测试入口 `--smoke-hn-cache`、外置 `src/test-hn-cache.py`／`test-hn-cache-render.py`；报告 `test-output/update178/`。

更新 177：音高、响度与线性 FLAG 标点支持 Ctrl 加选／取消，可跨音符及 CVVC 音素。拖动任一已选点，以相同秒数和显示值位移整组平移；共享边界约束防止选中点越过未选中邻点，首尾保护沿用既有规则。Ctrl+R／多选右键菜单初始化所选点，保留时间：音高回音符音高、响度到 100%、FLAG 回参数默认值，DiffSinger 实参回模型参考值。Delete／Backspace 批量删除，连按不误删整音符；松开鼠标保留选择，普通点击新点替换整组。原生共享包络去重并同步预览。高级包络混合模式节点支持相同多选、平移、默认值与删除操作，仍为草稿，应用后保存。

主入口：`PianoRollPointGroup.h` 复用现有命中检测与参数读取，`PointGroupEdit.h` 计算整组位移边界；`ProjectModel::setPointCurves` 使用已有各参数提交函数并合并为一次撤销，不复制新的工程格式。高级包络使用 `AdvancedEnvelopePanel::editKnots`。回归：`--smoke-point-group`、`--smoke-envelope-point-selection`、`--smoke-pitch-point-selection`、`--smoke-advanced-envelope-panel`；报告 `test-output/update177/{build,installed}/verification.json`。

更新 176：高级包络混合模式的节点在点击／拖动并松开后保持选中高亮，Delete／Backspace 调用既有 deleteKnot 删除该节点；音头、音尾、原生音频及 CVVC 音素共用。选择与拖动状态分离，点击其他位置／面板控件、失焦、切换形状／预览、替换草稿时清除选择。连按 Delete 不继续删除其他节点，首尾边界点和贝塞尔控制柄沿用原有规则。删除只改草稿，应用时走原有提交入口，关闭不应用则不改工程。 入口 `AdvancedEnvelopePanel::Graph`，回归 `--smoke-advanced-envelope-panel <目录>`；报告 `test-output/update176/{build,installed}/verification.json`。

更新 175：响度包络和线性 FLAG 包络沿用音高标点的持久选择；点击或拖动后松开仍高亮，Delete／Backspace 删除所选标点，继续按键不会转而删除整音符。统一 PointSelection 记录类型、音符、点序号、CVVC 分片及 FLAG 键；点击其他位置、切换工具／FLAG／选区、失焦时清除。右键删除与快捷键共用 deleteEnvelopePoint，响度沿用已有选区／粘连组映射，FLAG 只改当前参数，CVVC 只改对应音素的对应包络；保留原来的响度／CVVC 两端与 FLAG 最后一个点。普通响度及 FLAG 纯点击不再提交工程编辑。 回归入口：`--smoke-envelope-point-selection <输出目录>`，复测 `--smoke-pitch-point-selection`；报告 `test-output/update175/{build,installed}/verification.json`。

更新 174：音高标点的选中状态独立于拖动状态；点击并松开或拖动后松开，标点继续高亮，Delete／Backspace 优先删除该点。点击其他位置、切换工具／轨道／片段、失去键盘焦点或重新选择音符时清除。删除使用与标点右键菜单相同的 deletePitchAnchor 入口，沿用端点保留和 DiffSinger 隐藏采样整理规则；通过既有 setNotePitchCurve 提交，支持撤销、重做及工程保存。删除完成或版本过期后保留按键消费状态直到下一次选择，防止连续 Delete 误删整音符。选择本身不改工程、不触发合成。 回归入口：`--smoke-pitch-point-selection <输出目录>`；测试文件 `juce/src/tests/PitchPointSelectionSmoke.h`，报告 `test-output/update174/{build,installed}/verification.json`。

更新 173：“自动交叉淡化”按钮增加右键直线／曲线菜单，默认直线，偏好 ui.autoCrossfadeCurve 记住选择。菜单只改后续操作方式，左键仍对同轨两个音符的已有发声重叠执行，不移动音符。PianoRollComponent::crossfadeSelectedNotes 将方式传给唯一提交入口 ProjectModel::crossfadeNotes；曲线复用 CVVC UtauMixRamp 的互补 smoothstep，以 32 段幅度直线保存到既有包络点格式，普通音符及 CVVC 分片共用，继续支持保存、撤销与重做。切回直线清除重叠区内的曲线中间点；无选区时仍可右键设置。

更新 172 补充核验：HN1 八类谐波参数在普通 UTAU 线性 FLAG 及带标注的二／三／四段分区中通过 145 次真实模型合成、660 项检查；曲线／分区继承、优先级、零长度段和短音已验证。普通 UTAU 的经典二区不暴露独立分区 FLAG。详见 [HN 模式说明](wcsndm-hn.md)。

更新 172：HN1 接入 g、Mo、QX/ME、Mr、Mq、Mt、Rd、NA 八类谐波参数及逐帧 FLAG 曲线。C 端复用现有声道编辑和 LF 模型生成相对中性谱的 dB 变化，Python 仅将功率增益作用于 HN-SEP 谐波；不重新合成 LLSM 谐波。源时间映射携带同帧增益，内部服务协议升级 HN2，公开开关仍只有 HN1。零参数保持上一版谐波功率完全一致；Mq 与普通路径共用实现。见 [wcsndm-hn.md](wcsndm-hn.md)。

更新 171：仅 HN1 选择 HN-SEP 谐波＋LLSM 非谐波神经内核，与 HF2、V1、V2、K/L/M 并列互斥；继续使用第一个有效内核优先。裸 HN、HN0、HN2 等不启用、不占内核位置，也不拦截后面的 HN1。编辑器分离导出资格识别同步采用相同规则；合成算法未改。见 [wcsndm-hn.md](wcsndm-hn.md)。

更新 170：WCSNDM 新增可选 HN/HN1 实验内核，HN-SEP 谐波波形的 STFT 功率按现有源时间映射拉伸，与 LLSM 非谐波功率相加后统一生成 log-Mel，目标 F0 交给 PC-NSF。HN0／不填保持默认 HF2；不混入 HN-SEP 噪声残差。独立版本化服务防止旧服务误处理；编辑器同步识别 HN 内核并禁止不支持的分离导出。详细范围、谐波 FLAG 限制与验证见 [wcsndm-hn.md](wcsndm-hn.md)。

更新 169：高级包络图表沿用主编辑器滚轮快捷键：滚轮纵向滚动，Shift＋滚轮横向滚动，Ctrl＋滚轮纵向缩放，Ctrl＋Shift＋滚轮横向缩放。共用 ZoomScrollBar.h 的修饰键映射；缩放锚定鼠标所在时间／响度，边缘按可见范围限位。支持横向触控板滚动和反向缩放事件，拖动控制点时忽略滚轮；视图操作不改包络草稿。图表悬停提示显示快捷键。

更新 168：高级包络图表增加横轴／纵轴独立缩放、倍率显示、滚动条与“适应全图”。时间轴最高 32 倍，响度轴最高 16 倍；图形、坐标刻度、控制柄与鼠标编辑共用视图变换。缩放和滚动仅属于面板视图，不写工程或预设；普通音符、音头／音尾、原生音频与 CVVC 单音素共用。

更新 167：包络预设下拉菜单的六个选项恢复绿色形状缩略图，左图右文，复用原预设数据和缩略图比例。菜单保留键盘选择和无障碍名称，应用仍走既有 applyEnvelopePreset；不修改包络或合成规则。

更新 166：工具栏六个包络预设按钮合并为“包络预设”下拉菜单，按原顺序提供标准、柔起、缓起、渐弱、句尾、短收。选择后仍调用 PianoRollComponent::applyEnvelopePreset，保留整音符和 CVVC 单音素选区语义；操作后清空菜单选中值，允许再次选择同一预设。移除旧的六按钮和重复标题，沿用原 UTAU 显示范围。

更新 165：中文 CVVC 的音符右键菜单将“辅音强制重置”改为“强制重置”。现有菜单动作按轨道发音方式分流，ProjectModel::resetCvvcBoundaries 批量清除所选音符的手动拆音位置和派生缓存，恢复发音器自动位置；一次撤销，多次点击无额外修改。菜单不依赖后台拼字布局是否已就绪。响度／FLAG 包络、辅音速度及父音符起止保留，普通 UTAU 与四区模式继续使用原辅音重置。

更新 164：CVVC 音符内部的 VC/CV、CV/尾音分界可左右拖动，固定相邻两片的外端点和父音符时长。NoteData::cvvcBoundaries 按右侧角色保存相对音符时长的位置；ProjectModel::setCvvcBoundary 是唯一提交入口，松手提交一次、支持保存及撤销，Esc 放弃草稿。CvvcTiming.h 的 applyCvvcBoundaries 统一发音规划和辅音速度预览的限位；上下包络复用实际分片布局，渲染键和派生拼字缓存随位置失效。分界手势不调用音源读取或合成，后台布局返回前保留已提交的位置。

2026-10-13 增补：[功能接口与架构审计](AI_INTERFACE_ARCHITECTURE.md) 回答每项功能应调用谁、数据在哪里多次复制、如何最小化改造；[实际接口声明清单](AI_API_REFERENCE.md) 为公开签名和协议命令目录，由 `tools/generate-interface-reference.py` 生成。扫描范围、位置及源码指纹在 [interface-audit-inventory.json](interface-audit-inventory.json)。本页继续作为逐文件导航，不重复维护另一份接口表。

更新日期：2026-10-15。实现基线：0.25 内部更新 166（包络预设下拉菜单）。先读 [代码功能总览](AI_CODE_GUIDE.md)。

更新 163：单独选中 CVVC 音素后，“高级包络”不再被提前返回拦截。PianoRollComponent::selectedCvvcEnvelope 提供当前音素的范围与曲线；MainComponent 复用 AdvancedEnvelopePanel 的整段编辑界面，应用仍统一调用 setCvvcEnvelope，仅提交该角色。包络点可保存可选贝塞尔控制柄，cvvcEnvelopeValue 与两个 UTAU 渲染器共用同一插值，曲线加入混音缓存键。打开／未改动应用不写工程；草稿应用、试听、修订保护、保存和撤销保留。恢复默认使用该音素标准梯形。

`tests/CvvcAdvancedEnvelopeSmoke.inc` 在中文 CVVC 专项中执行三个音素标签 → 高级包络按钮 → 应用／撤销／保存的实际交互，并检查两条渲染路径；沿用 `--smoke-chinese-cvvc`。

更新 162：修复旧 CVVC 工程保存的整音符默认分贝包络继续叠乘，造成句首弯曲起音和收尾弯曲淡出。ProjectModel::fromValueTree 仅对缺少 cvvcEnvelopeVersion、无高级包络及 UST 原始段的中文 CVVC 音符，识别四点 0 dB 平台、5/15 ms 起音、35 ms 收尾的历史默认形状，恢复为各音素独立标准梯形。新工程保存 cvvcEnvelopeVersion=1；现代显式曲线、非标准时长／音量、线性手绘和非 CVVC 曲线保持。音频与拼字混音缓存版本同步更新。真实“CVVC测试”工程专项覆盖修复前失败、保存重开、首尾像素位置、两种交叉方式逐采样增益及 HiFiSampler／WCSNDM 合成。

新增 `juce/src/tests/CvvcLegacyEnvelopeSmoke.h`，由 `HifisamplerEnvelopeSmoke.h` 的真实工程分支调用，命令仍为 `--smoke-hifisampler-envelope`。包含旧文件模板迁移、保留自定义曲线、工程副本往返与句首／句尾实际像素检查。

更新 161：CVVC 默认梯形与“标准”预设统一使用 standardCvvcEnvelope 的 5 ms／35 ms 线性幅度规则。自动混音 useStandardUtauEnvelope 在重叠边缘接管标准淡入／淡出，避免手动默认梯形与自动层重复相乘产生转折；保留非标准手动曲线。发音器菜单新增“默认交叉方式→直线／曲线”，TrackData::cvvcCurveCrossfade 随工程保存、撤销，并参与声音与混音元数据缓存键。曲线为互补 smoothstep，两端斜率为零；传统 UTAU 与 HiFiSampler 共享增益描述。replacesStandardEnvelope 标记让上下包络显示使用同一实际增益。整音符 CVVC 预设按音素批量提交 setCvvcEnvelopes，原单片接口委托此入口，一次撤销。

更新 160：CVVC 音符上方增加 VC／CV／尾音可点击标签，复用父音符 ID 加 envelopePart 的选区，不生成独立假音符。选中音素时响度预设只提交 setCvvcEnvelope，响度／FLAG 面板仅保留当前音素的编辑曲线和控制点，其他音素淡显实际曲线；点击主体或显式整音符选择恢复整音符操作。上方包络改为逐音素绘制实际自动混音增益，移除父音符包络的重复外形。音素选择时高级包络入口聚焦分片响度编辑，整音符 OTO 设置需点击主体。选择不写工程；曲线复用既有保存、撤销和渲染入口。

更新 159：`mixNsfUtauNotes` 的自动淡出完成后保持零增益，消除前一 VC/CV 在交叉区后恢复音量的错误；负 OTO 重叠按间隔提前结束前音并使用 3 ms 去爆音，长正重叠按相邻音符时序为前音补足尾部。`UtauMixEnvelope` 的显示元数据与实际混音使用同一持久淡出规则；手动包络仍先应用再乘自动层。HiFiSampler 音频缓存与 CVVC 混音元数据版本更新。专项 `--smoke-hifisampler-envelope <输出目录> [工程] [模型] [重采样器]` 覆盖多音重叠、短后音、零／负重叠及用户工程只读合成；现有 CVVC 专项增加真实模型淡出保持及跨节拍长重叠。

更新 158：CVVC 音头手柄按已解析的 VC／CV／收尾 OTO 与相邻音符时长构造纯时序求值器，通过二分反求整数辅音速度；拖动过程不读文件、不跑发音器或声码器。`cvvcTransitionDuration` 统一 VC 提前量规则，`scaledUtauPreutterance` 统一源时长封顶和固定辅音区缩放，移除 CVVC 独有的 0–200 限制；松手等待后台布局时保留已提交的预览音头位置。旧拼字与音频派生缓存按时序规则版本失效。`tests/CvvcConsonantDragSmoke.h` 随中文 CVVC 专项验证负值、快速辅音、饱和上限、实际渲染、撤销及松手前后位置。

更新 157：新增 `backend/CvvcPhonemeCache.h`（派生拼字缓存序列化）及 `tests/CvvcLayoutCacheSmoke.h`（真实消息循环下验证无选择、多片段后台补全和保存重开）。主入口 `ProjectModel::rememberCvvcPhonemes`；卷帘内 `requestCvvcLayouts` 调用现有发音器，`setUtauNoteWaveforms` 合并有效元数据。“显示”菜单第 9 项为拼字信息，显示偏好 `ui.showPhonemeInfo`；不改变声码器和合成算法。

更新 156：`MainComponent.cpp` 新增全模式“自动交叉淡化”按钮；`PianoRollCvvcEnvelope.h` 内的 `crossfadeSelectedNotes` 复用所有模式响度布局数据；`ProjectModel::crossfadeNotes` 是唯一生成／原子提交入口。测试 `tests/AutoCrossfadeSmoke.h`（`--smoke-auto-crossfade <目录>`），CVVC 实际渲染验证仍归 `tests/CvvcEnvelopeSmoke.h`。不新设混音器或工程字段。

更新 155：`backend::standardCvvcEnvelope` 统一生成各 CV／VC／收尾的默认四点直线梯形（5 ms 起音、35 ms 释放，短片段用三等分避免点序倒置）。`planChineseCvvc` 与 `PianoRollCvvcEnvelope.h` 复用该函数；仅在无手动父包络、无分片响度覆盖时使用。已有手动曲线及导入曲线保留，默认值不写回工程。`cvvcDefaultEnvelopeGain` 传递默认包络的基准音量，防止调节音量后被误判为手工平直曲线；CVVC 渲染键升级至 v3。

更新 154：`backend/UtauMixEnvelope.h` 保存渲染器实际使用的采样级自动淡化窗口，传统 UTAU 与 HiFisampler 混音、CVVC 响度可视化共享增益计算。`noteMixEnvelope` 经发音器折回 `UtauPhonemeSpan::mixEnvelope`，只读数据不写工程；实线显示手动包络乘自动淡化，虚线／圆点保留编辑值，VC／CV／收尾用不同颜色，交叉区着色。HiFisampler CVVC 波形回调移到已确定自动混音增益之后，避免预览缺少淡化。`utauPhonemeMixContextHash` 防止邻音时序或引擎变化后继续显示过期交叉曲线；包络／FLAG 编辑保留布局和有效淡化。

更新 153：`backend/CvvcEnvelope.h` 是分片曲线类型／存储格式；`PianoRollCvvcEnvelope.h` 为原卷帘的响度／FLAG 分片绘制和鼠标交互；`ProjectModel::setCvvcEnvelope` 是唯一提交入口，`ChineseCvvcPhonemizer.h` 是唯一合成映射入口。`tests/CvvcEnvelopeSmoke.h` 随 `--smoke-chinese-cvvc` 验证，未增加第二套发音器或独立音符模型。

更新 152：`MainComponent::phonemizerMenu/showPhonemizerMenu` 复用轨道发音器菜单；按钮位于拉伸算法下方。`ChineseCvvcRules::aliases` 统一配置别名展开；`tests/ChineseCvvcSmoke.h` 扩展分隔符、候选／代表元音、旧式配置优先级、手写覆盖和工具栏检查。沿用 `--smoke-chinese-cvvc`，不添加平行发音器接口。

更新 151：`AssetManagerComponent::importVoicebankDialog` 复用轻量 `registerFolder`；[tests/VoicebankImportSmoke.h](../juce/src/tests/VoicebankImportSmoke.h) 提供 `--smoke-voicebank-import 输出目录 音源目录`。`backend/ChineseCvvcPhonemizer.h` 加入受音源规则及 OTO 约束的等价拼写选择；`tests/ChineseCvvcSmoke.h` 增加元音继承、精确别名／替换优先及衔接回归。配置研究见 [chinese-cvvc.md](chinese-cvvc.md)。

更新 150：`MainComponent::selectVoicebank` 统一选择和默认音源的轻量绑定；[tests/VoicebankSelectionSmoke.h](../juce/src/tests/VoicebankSelectionSmoke.h) 提供 `--smoke-voicebank-selection 输出目录 音源目录`，验证真实音源选择及界面刷新。本页列出自有源码、测试和脚本；第三方供应代码按目录归类。

更新 148：素材管理器音频项改为 24 像素单行，只显示一次相对文件名；音源文件夹保持 40 像素名称／路径双行。`TreeRow` 缓存每行位置和高度，绘制、命中与滚动范围统一使用这些坐标，保持展开／收起、拖拽及参数编辑行为。

更新 147：素材管理器改为全宽可折叠文件列表；音源左侧箭头展开／收起，双击文件夹名称也可切换。展开后列出包含子目录在内的音频文件，显示文件名和相对路径；单击选中、拖拽使用素材、双击编辑参数。多个文件夹可同时展开，滚轮与纵向滚动条浏览长音源库。`AssetManagerComponent` 缓存已展开成员，绘制只遍历可见行；工程更新保留现存文件夹展开状态，换工程清除失效引用。扩展 `tests/ProjectVoicebankAssetsSmoke.h` 验证窄面板点击、展开／收起、子目录、滚动末尾和工程切换。

更新 146：`AssetManagerComponent.*` 新增工程音源文件夹同步、去重、工程标记和手动登记分离；`MainComponent.cpp` 的 `showAssetManager`／`changeListenerCallback` 调用同步。`tests/ProjectVoicebankAssetsSmoke.h` 由 `Main.cpp` 接入，命令 `--smoke-project-voicebank-assets 输出目录`，检查工程切换、保存重开、共用音源、合成类型过滤、全局登记隔离及缺失引用；输出实际面板截图。既有 `--smoke-asset-manager` 继续覆盖素材导入、参数及 OTO 导出。

更新 145：`AccompanimentTempo.*` / `AccompanimentTempoPanel.h` 和 `tools/hamood_audio/tempo_worker.py` 提供伴奏音频右键“识别曲速”。只运行已有 Beat This! small0，后台读取裁剪／合并片段，显示 BPM，不写工程；取消及析构回收进程和临时文件。新增 `tests/AccompanimentTempoSmoke.h`，命令 `--smoke-accompaniment-tempo 输出目录 [真实伴奏]`。

更新 144：新增 [backend/WcsNonLoopFeatures.cpp](../juce/src/backend/WcsNonLoopFeatures.cpp)／[WcsNonLoopFeatures.h](../juce/src/backend/WcsNonLoopFeatures.h)，非 U NSF 的 WCSNDM 非循环参数拉伸、物理 Mel、源特征缓存及分块取消。`RenderService` 传递源 MIDI，`NsfHifiganRenderer` 在既有噪声保护及可选 F0 平滑之后生成新特征。新增 [backend/WcsNonLoopSmoke.inc](../juce/src/backend/WcsNonLoopSmoke.inc)，由 NSF 渲染源包含；命令 `--smoke-wcs-nonloop 输出目录 NSF模型目录 [真实录音]`。`NsfPickerSmoke.h` 增加选择、撤销重做、工程保存、单段／整句请求、缓存失效和实际界面截图验证。值 6／菜单 ID 7／键 `wcsndm-nonloop` 追加，不改旧工程枚举含义。无需新模型，不启动外置引擎；没有增加发音时长保护。报告在 `test-output/update144/`。

更新 143：`NativePitchVoicingDisplay.*` 增加人为目标范围与真实圆点绘制，无 F0 处的人工曲线显示为圆点线，未编辑源曲线仍断开。`PianoRollComponent` 支持共享／独立曲线、边界外端点及手绘／直线预览；`ProjectModel::setNotePitchCurve` 保留无声帧目标形状而不改变清音掩码。扩展 `NativePitchVisibilitySmoke.h` 验证像素、圆点／短划线区别、滚动相位、手绘、撤销及无新增渲染 F0。报告在 `test-output/update143/`。

更新 142：`NativePitchVoicingDisplay.*` 增加真实有声区间与绘制裁切，`PianoRollComponent` 对普通／共享目标曲线、原始参考和颤音隐藏无 F0 区域，取消缺失音高的虚线参考。新增 `tests/NativePitchVisibilitySmoke.h`，命令 `--smoke-native-pitch-visibility 输出目录` 检查实际像素、特殊片段、普通音符内部清音、批量拉直、颤音、拉伸、占位和渲染不变；更新气声显示专项以验证其开关不会填补缺失 F0。报告在 `test-output/update142/`，无需新增模型。

更新 141：新增 `NativeUnpitchedRegions.h`，非 U 自动／右键补齐无音高片段，灰色斜纹区分；删除会切掉真实播放源范围，沿用裁剪／响度／剪贴板与撤销。`nativeUnpitched` 通过工程、HJM 与 MCP 保存，渲染不生成 F0。新增 `tests/NativeUnpitchedRegionsSmoke.h` 和 `--smoke-native-unpitched-regions 输出目录 [真实录音] [分析模型根目录]`，验证实际 PCM、源映射、保存、裁剪、响度与复制。无需新增模型。

更新 140：显示项更名“气声虚线”。新增 `backend/SourceBreathiness.h` 独立显示证据，使用周期抵消残差与多频段噪声分析，覆盖带音高气声；`NativePitchVoicingDisplay.*` 继续后台缓存和源时间映射，音频渲染 `SourceVoicing` 仍保守保护清音。新增 `tests/SourceBreathinessSmoke.h`，`--smoke-source-breathiness 输出目录 [真实录音]` 检查弱气声／低频气声、干净元音、滑音、颤音、边界、取消及实际录音；现有显示专项新增气声元音虚线验证。报告在 `test-output/update140/`，无需新增模型。

更新 139：`MainComponent::nativeVibratoButton` 提供非 U 颤音入口，`PianoRollComponent::showSelectedNativeVibratoDialog` 复用批量参数对话框并可选实际音高线显示；`ProjectModel::setNotesVibrato` 可将显示选择纳入同一步撤销。新增 `juce/src/tests/NativeVibratoSmoke.h`：`--smoke-native-vibrato 输出目录` 通过实际按钮、对话框和拖动验证界面及工程；`--smoke-native-vibrato-render 输出目录 NSF模型目录` 检查单段／整句／粘连目标、清音、缓存及真实音频 F0。报告在 `test-output/update139/`。

本页覆盖 `juce/src` 下的自有非测试 C++／头文件／包含单元，测试在后面单列。头文件也可能包含完整实现，`.inc` 文件通过其他源文件编译。

## 编辑器与工程模块

| 文件 | 功能 |
| --- | --- |
| [AccompanimentTempo.h](../juce/src/AccompanimentTempo.h) / [AccompanimentTempo.cpp](../juce/src/AccompanimentTempo.cpp) | 伴奏可见音频范围的只读曲速分析、后台解码、Beat This! 进程及取消回收 |
| [AccompanimentTempoPanel.h](../juce/src/AccompanimentTempoPanel.h) | 右键“识别曲速”的非模态进度／BPM 结果窗口，不写工程 |
| [AdvancedEnvelopePanel.h](../juce/src/AdvancedEnvelopePanel.h) | 原生音频、OTO 音头和音尾的高级包络草稿、曲线与预设界面 |
| [AssetManagerComponent.cpp](../juce/src/AssetManagerComponent.cpp) / [AssetManagerComponent.h](../juce/src/AssetManagerComponent.h) | 素材资源管理界面 |
| [AudioEngine.cpp](../juce/src/AudioEngine.cpp) / [AudioEngine.h](../juce/src/AudioEngine.h) | 音频设备、工程同步、合成缓存、波形、播放混音和导出 |
| [ClipParts.h](../juce/src/ClipParts.h) | 组合区域展开、源切片、坐标转换和父层增益继承 |
| [DiffSingerParameterCurves.h](../juce/src/DiffSingerParameterCurves.h) | DS 预测实参和偏移曲线 |
| [DiffSingerPhonemeDisplay.h](../juce/src/DiffSingerPhonemeDisplay.h) | DS 辅音元音和实际音素范围显示 |
| [DiffSingerPhonemeEditor.h](../juce/src/DiffSingerPhonemeEditor.h) | DS 音素时长和边界编辑窗口 |
| [DiffSingerPitchHandles.h](../juce/src/DiffSingerPitchHandles.h) | DS 音高控制点和拖动把手 |
| [DiffSingerPitchRestore.h](../juce/src/DiffSingerPitchRestore.h) | DS 原始预测音高恢复 |
| [DiffSingerPronunciationEditor.h](../juce/src/DiffSingerPronunciationEditor.h) | DS 读音覆盖编辑窗口 |
| [DiffSingerRequest.h](../juce/src/DiffSingerRequest.h) | 从工程音符组织 DS 请求 |
| [FlagCurveDrawing.h](../juce/src/FlagCurveDrawing.h) | FLAG 曲线绘制辅助 |
| [Hamood.cpp](../juce/src/Hamood.cpp) / [Hamood.h](../juce/src/Hamood.h) | 调性分析、声部方案和和声生成 |
| [HamoodAudio.h](../juce/src/HamoodAudio.h) | 伴奏分析进程、缓存查询和工程时间转换 |
| [HamoodProject.h](../juce/src/HamoodProject.h) | 工程内和声信息和持久化辅助 |
| [HamoodTimelinePanel.h](../juce/src/HamoodTimelinePanel.h) | 和声调性时间轴面板 |
| [I18n.cpp](../juce/src/I18n.cpp) / [I18n.h](../juce/src/I18n.h) | 多语言界面文本 |
| [Main.cpp](../juce/src/Main.cpp) | 程序启动、窗口生命周期、CLI 分支和内联诊断 |
| [MainComponent.cpp](../juce/src/MainComponent.cpp) / [MainComponent.h](../juce/src/MainComponent.h) | 主窗口布局、菜单工具栏、选择同步、设置与工程操作 |
| [MainComponentDiffSinger.cpp](../juce/src/MainComponentDiffSinger.cpp) | 主界面 DS 推理任务、发音和参数操作 |
| [MainComponentHamood.cpp](../juce/src/MainComponentHamood.cpp) | 主界面和声配置、分析与生成 |
| [MainComponentMcp.cpp](../juce/src/MainComponentMcp.cpp) | 窗口实时 MCP、选区、修订校验、事务和后台任务 |
| [ModelessWindows.h](../juce/src/ModelessWindows.h) | 非模态窗口共用封装 |
| [NativeAudioClipboard.h](../juce/src/NativeAudioClipboard.h) | 原生分段复制粘贴的素材和参数组织 |
| [NativeAudioDisconnect.h](../juce/src/NativeAudioDisconnect.h) | 关联音频分离成独立区域 |
| [NativeUnpitchedRegions.h](../juce/src/NativeUnpitchedRegions.h) | 生成无音高片段与实际播放范围删除 |
| [NativeAudioFocus.h](../juce/src/NativeAudioFocus.h) | 重叠音频显示聚焦、亮度和绘制次序 |
| [NativeAudioLink.h](../juce/src/NativeAudioLink.h) | 不同素材按原时钟组装为粘连区域 |
| [NativeAudioOverlap.h](../juce/src/NativeAudioOverlap.h) | 碰撞、重叠许可与关闭时的裁切处理 |
| [NativeAudioTrim.h](../juce/src/NativeAudioTrim.h) | 自由端点裁剪计划、源映射和音高包络保留 |
| [NativeTrimSource.h](../juce/src/NativeTrimSource.h) | 隐藏源时间映射、完整源音高参考、扩展音高恢复及持久化 |
| [NativeNoteJoin.h](../juce/src/NativeNoteJoin.h) | 相邻同源粘连段的非破坏合并、统一拉伸与曲线保留 |
| [NativeNoteTiming.h](../juce/src/NativeNoteTiming.h) | 移动、拉伸、分段联动和源范围绑定 |
| [NativePitchIdentity.h](../juce/src/NativePitchIdentity.h) | 真实源 F0 已知和未编辑音高判断 |
| [NativeSharedEnvelope.h](../juce/src/NativeSharedEnvelope.h) | 原生粘连音频的公共响度包络、插值、分段存储与断开／复制时物化 |
| [NativeSourceTimeMap.h](../juce/src/NativeSourceTimeMap.h) | 源目标时间互换和有效音频窗口转换 |
| [NoteDanceAnimation.h](../juce/src/NoteDanceAnimation.h) | 音符舞动显示动画 |
| [OtoRegionGuides.h](../juce/src/OtoRegionGuides.h) | OTO 分区参考位置与绘制辅助 |
| [OtoWaveformEditorComponent.cpp](../juce/src/OtoWaveformEditorComponent.cpp) / [OtoWaveformEditorComponent.h](../juce/src/OtoWaveformEditorComponent.h) | OTO 波形、频谱和分段边界编辑 |
| [PianoRollComponent.cpp](../juce/src/PianoRollComponent.cpp) / [PianoRollComponent.h](../juce/src/PianoRollComponent.h) | 钢琴卷帘、音符音高包络 FLAG 绘制、命中、拖动和菜单 |
| [PianoRollDiffSingerOffset.h](../juce/src/PianoRollDiffSingerOffset.h) | 卷帘 DS 音高偏移辅助 |
| [Pinyin.cpp](../juce/src/Pinyin.cpp) / [Pinyin.h](../juce/src/Pinyin.h) | 中文拼音转换 |
| [PinyinTable.inc](../juce/src/PinyinTable.inc) | 生成的拼音映射数据包含单元 |
| [ProjectFileIO.h](../juce/src/ProjectFileIO.h) | 工程二进制完整性、临时写入、备份和安全替换 |
| [ProjectModel.cpp](../juce/src/ProjectModel.cpp) / [ProjectModel.h](../juce/src/ProjectModel.h) | 数据结构、正式编辑、快照、撤销重做、保存和加载 |
| [ProjectRecovery.h](../juce/src/ProjectRecovery.h) | 异步自动恢复快照和租约 |
| [RenderedWaveformPeaks.h](../juce/src/RenderedWaveformPeaks.h) | 已渲染音频峰值数据 |
| [SampleSettings.cpp](../juce/src/SampleSettings.cpp) / [SampleSettings.h](../juce/src/SampleSettings.h) | 素材设置与注释数据 |
| [SettingsComponent.cpp](../juce/src/SettingsComponent.cpp) / [SettingsComponent.h](../juce/src/SettingsComponent.h) | 用户设置、算法、模型路径和推理选项 |
| [SourceWaveformPreview.h](../juce/src/SourceWaveformPreview.h) | 按时间映射绘制拉伸后的原音近似波形 |
| [NativePitchVoicingDisplay.cpp](../juce/src/NativePitchVoicingDisplay.cpp) / [NativePitchVoicingDisplay.h](../juce/src/NativePitchVoicingDisplay.h) | 真实有声区间的绘制遮罩、人为曲线的圆点引导；气声虚线后台证据缓存、源／目标时钟映射和分区绘制；不改变合成 |
| [StartupLog.h](../juce/src/StartupLog.h) | 启动诊断日志 |
| [TailFadePresetStore.h](../juce/src/TailFadePresetStore.h) | 自定义高级包络预设保存、读取和删除 |
| [Theme.cpp](../juce/src/Theme.cpp) / [Theme.h](../juce/src/Theme.h) | 配色、控件外观和工具图标 |
| [TimelineComponent.cpp](../juce/src/TimelineComponent.cpp) / [TimelineComponent.h](../juce/src/TimelineComponent.h) | 上方轨道区域、框选、跨轨移动和波形预览 |
| [TimelineGainEnvelope.h](../juce/src/TimelineGainEnvelope.h) | 区域增益包络辅助 |
| [TrackGainEnvelope.h](../juce/src/TrackGainEnvelope.h) | 轨道增益包络和求值 |
| [TrackListComponent.cpp](../juce/src/TrackListComponent.cpp) / [TrackListComponent.h](../juce/src/TrackListComponent.h) | 轨道名称、引擎标识和混音控件 |
| [UtauOutputEnginePanel.h](../juce/src/UtauOutputEnginePanel.h) | 每轨重采样器与 wavtool 配置 |
| [VoicebankSettingsComponent.cpp](../juce/src/VoicebankSettingsComponent.cpp) / [VoicebankSettingsComponent.h](../juce/src/VoicebankSettingsComponent.h) | 音源库与 OTO 设置 |
| [WavExportOptions.h](../juce/src/WavExportOptions.h) | WAV 格式、范围相关选项与分量类型 |
| [ZoomScrollBar.h](../juce/src/ZoomScrollBar.h) | 带端点缩放的滚动条 |

## 分析 合成与自动化后端

| 文件 | 功能 |
| --- | --- |
| [AdvancedEnvelope.h](../juce/src/backend/AdvancedEnvelope.h) | 高级包络曲线和效果求值 |
| [AmplitudeEnvelopeCurve.h](../juce/src/backend/AmplitudeEnvelopeCurve.h) | 响度包络求值和时长适配 |
| [AnalysisService.cpp](../juce/src/backend/AnalysisService.cpp) / [AnalysisService.h](../juce/src/backend/AnalysisService.h) | GAME、FCPE、native-hq 统一分析和源 F0 附着 |
| [AudioFileReader.cpp](../juce/src/backend/AudioFileReader.cpp) / [AudioFileReader.h](../juce/src/backend/AudioFileReader.h) | 音频读取与转码缓存 |
| [DiffSingerOptions.h](../juce/src/backend/DiffSingerOptions.h) | DS 设备和预览导出质量配置 |
| [DiffSingerProjectCache.h](../juce/src/backend/DiffSingerProjectCache.h) | DS 工程缓存 |
| [DiffSingerRenderer.cpp](../juce/src/backend/DiffSingerRenderer.cpp) / [DiffSingerRenderer.h](../juce/src/backend/DiffSingerRenderer.h) | DS 请求入口、工程缓存和合成 |
| [DiffSingerNative.cpp](../juce/src/backend/DiffSingerNative.cpp) / [DiffSingerLexicon.cpp](../juce/src/backend/DiffSingerLexicon.cpp) | DS 进程内 ONNX 推理、读音转换；对比工具 `tools/diffsinger-native`，诊断入口 `--ds-native` |
| [DiffSingerTiming.h](../juce/src/backend/DiffSingerTiming.h) | DS 时长上下文与边界覆盖 |
| [FcpeAnalyzer.cpp](../juce/src/backend/FcpeAnalyzer.cpp) / [FcpeAnalyzer.h](../juce/src/backend/FcpeAnalyzer.h) | FCPE 连续 F0 ONNX 分析 |
| [GameAnalyzer.cpp](../juce/src/backend/GameAnalyzer.cpp) / [GameAnalyzer.h](../juce/src/backend/GameAnalyzer.h) | GAME 音符 ONNX 分析 |
| [HifisamplerDsp.inc](../juce/src/backend/HifisamplerDsp.inc) | 内置 HiFisampler DSP 包含实现 |
| [HifisamplerFlags.h](../juce/src/backend/HifisamplerFlags.h) | 文本 FLAG、参数范围、曲线和优先级 |
| [HifisamplerSmoke.inc](../juce/src/backend/HifisamplerSmoke.inc) | HiFisampler 专项验证包含实现 |
| [LegacyTextCodec.h](../juce/src/backend/LegacyTextCodec.h) | 旧文本编码兼容 |
| [LiveMcpBridge.cpp](../juce/src/backend/LiveMcpBridge.cpp) / [LiveMcpBridge.h](../juce/src/backend/LiveMcpBridge.h) | 实时窗口发现、会话绑定和进程通信 |
| [Llsm2Renderer.cpp](../juce/src/backend/Llsm2Renderer.cpp) / [Llsm2Renderer.h](../juce/src/backend/Llsm2Renderer.h) | LLSM2 合成适配 |
| [McpServer.cpp](../juce/src/backend/McpServer.cpp) / [McpServer.h](../juce/src/backend/McpServer.h) | 独立 MCP 工具 schema 和执行 |
| [MelodyneImporter.cpp](../juce/src/backend/MelodyneImporter.cpp) / [MelodyneImporter.h](../juce/src/backend/MelodyneImporter.h) | 独立 MPD 解析和工程转换 |
| [MelodyneProvider.cpp](../juce/src/backend/MelodyneProvider.cpp) / [MelodyneProvider.h](../juce/src/backend/MelodyneProvider.h) | 安装发现、VST3 探测和能力开关 |
| [Mld3Renderer.cpp](../juce/src/backend/Mld3Renderer.cpp) / [Mld3Renderer.h](../juce/src/backend/Mld3Renderer.h) | [MLD3 旋律 Case 5 / Case 6 集成及测试](mld3-melodic-integration.md) |
| [Mld5Renderer.cpp](../juce/src/backend/Mld5Renderer.cpp) / [Mld5Renderer.h](../juce/src/backend/Mld5Renderer.h) | MLD5 兼容和自有渲染实现 |
| [NativeAnalyzer.cpp](../juce/src/backend/NativeAnalyzer.cpp) / [NativeAnalyzer.h](../juce/src/backend/NativeAnalyzer.h) | 无神经模型的原生音频分析 |
| [NsfHifiganRenderer.cpp](../juce/src/backend/NsfHifiganRenderer.cpp) / [NsfHifiganRenderer.h](../juce/src/backend/NsfHifiganRenderer.h) | NSF 模型、声学特征、帧对齐和 ONNX 推理 |
| [NsfRenderChunkCache.h](../juce/src/backend/NsfRenderChunkCache.h) | 非 U NSF 会话内核心音频复用；完整输入指纹、LRU 内存限制及不可变共享读者 |
| [OrtExecution.cpp](../juce/src/backend/OrtExecution.cpp) / [OrtExecution.h](../juce/src/backend/OrtExecution.h) | 原生 ONNX 环境、执行后端和设备支持 |
| [OtoAudioAnalysis.cpp](../juce/src/backend/OtoAudioAnalysis.cpp) / [OtoAudioAnalysis.h](../juce/src/backend/OtoAudioAnalysis.h) | OTO 音频与频谱分析 |
| [PlaybackRenderPriority.h](../juce/src/backend/PlaybackRenderPriority.h) | 按播放位置计算合成优先级 |
| [PlaybackRenderQueue.h](../juce/src/backend/PlaybackRenderQueue.h) | 任务排队、并发隔离、取消和过期清理 |
| [RenderService.cpp](../juce/src/backend/RenderService.cpp) / [RenderService.h](../juce/src/backend/RenderService.h) | 原音保真判断、调度和各合成后端调用 |
| [NativeEnvelope.h](../juce/src/backend/NativeEnvelope.h) | 原生独立包络参数、序列化、求值、显示和贝塞尔裁剪 |
| [MixedEnvelopeIO.h](../juce/src/backend/MixedEnvelopeIO.h) | 混合包络分段点与各段形状的工程／预设 JSON 编解码和合法性检查 |
| [SourceBreathiness.h](../juce/src/backend/SourceBreathiness.h) | 显示用气声／噪声证据，周期抵消残差、多频段平坦度和短时确认；带音高气声不抹去 F0 |
| [SourceVoicing.h](../juce/src/backend/SourceVoicing.h) | 渲染／分析用的保守清音保护，独立于气声显示，不把有声气声元音整体归为清音 |
| [TailFadeSettings.h](../juce/src/backend/TailFadeSettings.h) | 高级音头音尾包络参数与形状 |
| [UstExchange.h](../juce/src/backend/UstExchange.h) | UST 导出、兼容字段和警告 |
| [UstImporter.cpp](../juce/src/backend/UstImporter.cpp) / [UstImporter.h](../juce/src/backend/UstImporter.h) | UST 导入解析 |
| [UstText.h](../juce/src/backend/UstText.h) | UST 文本结构和辅助 |
| [UtauOtoOverride.h](../juce/src/backend/UtauOtoOverride.h) | 单音 OTO 覆盖 |
| [ChineseCvvcPhonemizer.h](../juce/src/backend/ChineseCvvcPhonemizer.h) | 中文 CVVC presamp 规则、严格别名编排、父音符时钟和波形聚合；标准 UTAU 两种后端共用 |
| [UtauRenderer.cpp](../juce/src/backend/UtauRenderer.cpp) / [UtauRenderer.h](../juce/src/backend/UtauRenderer.h) | 音源与 OTO、传统重采样器、内置 NSF 句段、缓存和 HF 进程管理 |
| [UtauMixEnvelope.h](../juce/src/backend/UtauMixEnvelope.h) | 混音与 CVVC 包络显示共用的采样级自动淡化窗口和增益；只读渲染元数据，不保存到工程 |
| [WorldRenderer.cpp](../juce/src/backend/WorldRenderer.cpp) / [WorldRenderer.h](../juce/src/backend/WorldRenderer.h) | WORLD 合成适配 |

## DiffSinger Python 模块

位于 `juce/engines/diffsinger/`，由构建复制到运行资源目录。

| 文件 | 功能 |
| --- | --- |
| [bridge.py](../juce/engines/diffsinger/bridge.py) | 0.31 参考实现，仅供对比，不部署；现行入口为 `DiffSingerNative.cpp` |
| [compatibility.py](../juce/engines/diffsinger/compatibility.py) | 采样输入兼容和音源预检 |
| [english_g2p.py](../juce/engines/diffsinger/english_g2p.py) | 英文读音预测 |
| [expressions.py](../juce/engines/diffsinger/expressions.py) | 能力和参数采样、variance、音色混合 |
| [inference.py](../juce/engines/diffsinger/inference.py) | 推理配置、执行后端、Context 和 Session |
| [pronunciation.py](../juce/engines/diffsinger/pronunciation.py) | 多语言前缀、词典、Resolver 和发音覆盖 |
| [runtime.py](../juce/engines/diffsinger/runtime.py) | 后台请求服务、缓存指纹、父进程存活和退出 |
| [timing.py](../juce/engines/diffsinger/timing.py) | 时长上下文与边界覆盖应用 |
| [variance_retake.py](../juce/engines/diffsinger/variance_retake.py) | 局部重生成 mask、结构键和预测 |

## 原生测试文件

检查项摘录仅用于定位，不表示已执行通过。完整运行参数在 Main.cpp 中确认。

| 文件 | 检查项摘录 |
| --- | --- |
| [SourceBreathinessSmoke.h](../juce/src/tests/SourceBreathinessSmoke.h) | 弱／低频气声、滑音和颤音隔离、静音、边界、取消及真实录音显示证据 |
| [AccompanimentSmoke.h](../juce/src/tests/AccompanimentSmoke.h) | `source_written`；`source_sidecar_written`；`independent_track_type` |
| [AccompanimentTempoSmoke.h](../juce/src/tests/AccompanimentTempoSmoke.h) | 实际右键入口与非模态窗口、已有节拍模型、裁剪／合并、任务取消、缺资源及工程快照不变 |
| [AdvancedEnvelopePanelSmoke.h](../juce/src/tests/AdvancedEnvelopePanelSmoke.h) | `settings_validate`；`reversed_range_rejected`；`nonfinite_level_rejected` |
| [AdvancedEnvelopeSmoke.h](../juce/src/tests/AdvancedEnvelopeSmoke.h) | `voice_fixture_written`；`oto_fixture_loaded`；`oto_regions_written` |
| [ClassicFlagUiSmoke.h](../juce/src/tests/ClassicFlagUiSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [ClipEditorScopeSmoke.h](../juce/src/tests/ClipEditorScopeSmoke.h) | `split_created_two_regions`；`left_click_focuses_only_left_notes`；`select_all_is_region_local` |
| [ClipGainKnobSmoke.h](../juce/src/tests/ClipGainKnobSmoke.h) | `source_written`；`export_succeeded`；`export_length_unchanged` |
| [ClipMergeSmoke.h](../juce/src/tests/ClipMergeSmoke.h) | `source_written`；`export_succeeded`；`export_length_unchanged` |
| [ClipSplitSmoke.h](../juce/src/tests/ClipSplitSmoke.h) | `source_written`；`export_succeeded`；`right_click_mute_badge_opens_menu_without_muting` |
| [ClipTrimSmoke.h](../juce/src/tests/ClipTrimSmoke.h) | `source_written`；`export_succeeded`；`export_keeps_outer_clip_length` |
| [ComponentExportSmoke.h](../juce/src/tests/ComponentExportSmoke.h) | `component_fixture`；`world_component_capability`；`llsm_component_capability` |
| [ContinuousFlagSmoke.h](../juce/src/tests/ContinuousFlagSmoke.h) | `existing_point_mode_toolbar`；`mode_preference_roundtrip`；`right_click_menu_checked` |
| [CrossRegionEditingSmoke.h](../juce/src/tests/CrossRegionEditingSmoke.h) | `mouse_down_retains_cross_region_selection`；`ui_moves_both_regions_by_same_time_and_pitch`；`ui_keeps_selection_and_hidden_region_unchanged` |
| [DiffSingerCacheSmoke.h](../juce/src/tests/DiffSingerCacheSmoke.h) | `project_saved`；`real_render_ok`；`expected_disk_hit` |
| [DiffSingerConsonantSmoke.h](../juce/src/tests/DiffSingerConsonantSmoke.h) | `user_project_render`；`user_project_export`；`real_zhang_wang_render` |
| [DiffSingerExpressionsSmoke.h](../juce/src/tests/DiffSingerExpressionsSmoke.h) | `ordinary_U_DF_eligible`；`ordinary_UTAU_WCSNDM_eligible`；`DF_namespace_rejected_in_WCSNDM` |
| [DiffSingerInferenceSmoke.h](../juce/src/tests/DiffSingerInferenceSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [DiffSingerParameterRetakeSmoke.h](../juce/src/tests/DiffSingerParameterRetakeSmoke.h) | `retake_completed`；`DS_button_named_FLAG`；`FLAG_click_opens_actual_without_enabling_offsets` |
| [DiffSingerParametersSmoke.h](../juce/src/tests/DiffSingerParametersSmoke.h) | `accept_prediction`；`stale_prediction_rejected`；`only_selected_note` |
| [DiffSingerPitchHandlesSmoke.h](../juce/src/tests/DiffSingerPitchHandlesSmoke.h) | `generation_applied`；`full_prediction_and_reference_preserved`；`generation_has_2_to_16_key_handles` |
| [DiffSingerPitchOffsetSmoke.h](../juce/src/tests/DiffSingerPitchOffsetSmoke.h) | `DS_offset_mode_available`；`DS_offset_mode_enabled`；`default_line_click_does_not_edit` |
| [DiffSingerPitchPersistenceSmoke.h](../juce/src/tests/DiffSingerPitchPersistenceSmoke.h) | `fresh_process_keeps_loaded_reference`；`fresh_process_keeps_reference_provenance`；`fresh_process_keeps_manual_curve_separate` |
| [DiffSingerPitchReferenceSmoke.h](../juce/src/tests/DiffSingerPitchReferenceSmoke.h) | `generation_applied`；`one_undo_for_generation_and_reference`；`reference_matches_prediction` |
| [DiffSingerPitchRestoreSmoke.h](../juce/src/tests/DiffSingerPitchRestoreSmoke.h) | `DS_reference_enables_mode`；`restore_mode_enabled`；`anchor_context_menu_also_offers_restore` |
| [DiffSingerSmoke.h](../juce/src/tests/DiffSingerSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [DiffSingerTimingSmoke.h](../juce/src/tests/DiffSingerTimingSmoke.h) | `legacy_DS_migrated_to_mou`；`DS_stays_in_mou`；`real_duration_prediction` |
| [DiffSingerUiSmoke.h](../juce/src/tests/DiffSingerUiSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [EmptyTuningClipSmoke.h](../juce/src/tests/EmptyTuningClipSmoke.h) | `non_backing_menu_enabled`；`backing_menu_disabled`；`outside_lanes_has_no_entry` |
| [GameDefaultsSmoke.h](../juce/src/tests/GameDefaultsSmoke.h) | `default_medium`；`portable_game_and_fcpe_ready`；`portable_runtime_ready` |
| [HamoodPersistenceSmoke.h](../juce/src/tests/HamoodPersistenceSmoke.h) | `opening_hamood_does_not_dirty_project`；`manual_key_is_stored_without_generating_harmony`；`closing_and_reopening_retains_manual_keys` |
| [HamoodUtauSmoke.h](../juce/src/tests/HamoodUtauSmoke.h) | `real source sample copied into isolated bank` |
| [IndependentZoomSmoke.h](../juce/src/tests/IndependentZoomSmoke.h) | `upper_wheel_leaves_lower_scale_and_position_unchanged`；`upper_wheel_changes_upper_scale`；`lower_wheel_leaves_upper_scale_and_position_unchanged` |
| [IntegratedSmoke.h](../juce/src/tests/IntegratedSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [ModelessOtoSmoke.h](../juce/src/tests/ModelessOtoSmoke.h) | `modeless_audio_fixture`；`bank_window_is_modeless`；`main_transport_and_roll_are_not_blocked` |
| [MouToJieSmoke.h](../juce/src/tests/MouToJieSmoke.h) | `fixture_cp932_written`；`conversion_succeeds`；`all_four_region_rows_converted_once` |
| [NativeUnpitchedRegionsSmoke.h](../juce/src/tests/NativeUnpitchedRegionsSmoke.h) | 自动／手动补齐、实际 PCM 删除、撤销、非线性时钟、保存、响度、裁剪与剪贴板 |
| [NativePitchVisibilitySmoke.h](../juce/src/tests/NativePitchVisibilitySmoke.h) | 源曲线断线／人为曲线圆点的实际像素、线型区别、滚动相位、局部手绘、边界外端点、批量拉直、撤销与零 F0 |
| [NativeAudioDisconnectSmoke.h](../juce/src/tests/NativeAudioDisconnectSmoke.h) | `source_written`；`single_selection_cannot_disconnect`；`right_marquee_selects_three` |
| [NativeAudioLinkSmoke.h](../juce/src/tests/NativeAudioLinkSmoke.h) | `single_selection_cannot_link`；`multi_source_selection_offers_link`；`three_sources_linked_without_unselected_neighbor` |
| [NativeAudioOverlapFocusSmoke.h](../juce/src/tests/NativeAudioOverlapFocusSmoke.h) | `chosen_source_stays_bright`；`other_overlapping_source_dims`；`nonoverlapping_source_keeps_brightness` |
| [NativeAudioOverlapSmoke.h](../juce/src/tests/NativeAudioOverlapSmoke.h) | `two_sources_written`；`default_prohibits_overlap`；`note_move_stops_at_neighbor` |
| [ChineseCvvcSmoke.h](../juce/src/tests/ChineseCvvcSmoke.h) | 发音规则、边界／编码／多音高、上下文试听、两种实际合成、菜单／工程保存和缓存 |
| [NativeEnvelopeSmoke.h](../juce/src/tests/NativeEnvelopeSmoke.h) | `--smoke-native-envelope 输出目录`；原生响度通道鼠标加点／拖动／删除／多选及高级包络、持久化、裁剪、实际导出验证 |
| [NativeAudioTrimSmoke.h](../juce/src/tests/NativeAudioTrimSmoke.h) | `source_written`；`subpixel_left_trim_ignores_coarse_grid_and_drag_threshold`；`undo_restores_full_audio` |
| [NativeNoteCopyPasteSmoke.h](../juce/src/tests/NativeNoteCopyPasteSmoke.h) | `source_written`；`three_native_segments_created`；`head_moved_and_middle_stretched` |
| [NativeNoteMoveSmoke.h](../juce/src/tests/NativeNoteMoveSmoke.h) | `source_written`；`split_creates_three_contiguous_notes`；`utau_drag_fixture_saved` |
| [NativeRenderedWaveformSmoke.h](../juce/src/tests/NativeRenderedWaveformSmoke.h) | `real_waveform_is_an_optional_view`；`real_waveform_toggle_does_not_change_source_toggle`；`real_waveform_option_persists` |
| [NativeShutdownSmoke.h](../juce/src/tests/NativeShutdownSmoke.h) | `cpu_model_available`；`fixture_written`；`oto_written` |
| [NativeIncrementalRenderSmoke.h](../juce/src/tests/NativeIncrementalRenderSmoke.h) | 真实 NSF 局部音高／Mel、重叠边界、缓存清理、取消恢复和过期任务回写验证；记录冷／热耗时与推理块数 |
| [NativeNoiseOptionSmoke.h](../juce/src/tests/NativeNoiseOptionSmoke.h) | 谐波／噪声开关的真实模型与 RenderService、清音 PCM、非线性时间映射、关闭后的核心复用和原音直通 |
| [NativeSourcePitchRestoreSmoke.h](../juce/src/tests/NativeSourcePitchRestoreSmoke.h) | `native_context_offers_restore`；`right_marquee_selects_two_fragments`；`restore_keeps_timeline_and_nonlinear_source_clock` |
| [NativeSourcePitchSmoke.h](../juce/src/tests/NativeSourcePitchSmoke.h) | `fixture_written`；`fixture_written`；`real_analysis_models_available` |
| [NativeWaveformPreviewSmoke.h](../juce/src/tests/NativeWaveformPreviewSmoke.h) | `fixture_written`；`fixture_written`；`background_source_peaks_loaded` |
| [NormalDisplaySmoke.h](../juce/src/tests/NormalDisplaySmoke.h) | `normal_display_starts_disabled`；`empty_tuning_region_can_enable`；`backing_region_cannot_enable` |
| [NoteDancePreview.h](../juce/src/tests/NoteDancePreview.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [NoteHintsSmoke.h](../juce/src/tests/NoteHintsSmoke.h) | `start_hint_menu_on_note_region`；`backing_and_empty_regions_disabled`；`menu_enables_only_target_region` |
| [NsfPickerSmoke.h](../juce/src/tests/NsfPickerSmoke.h) | `--smoke-nsf-picker`：空轨算法往返、响应时间、默认音源无整库转换、原生／旧版 NSF 区分、撤销重做与保存重开 |
| [NsfProjectNoteSmoke.h](../juce/src/tests/NsfProjectNoteSmoke.h) | `actual_project_native_render_succeeds`；`saved_short_envelope_reproduces_reported_silence`；`fitted_envelope_preserves_actual_shang_latter_half` |
| [NsfRegionsSmoke.h](../juce/src/tests/NsfRegionsSmoke.h) | `recursive_oto_and_independent_jie_timing`；`resolver_preserves_jie_regions_and_mou_classes`；`mou_oto_loads_two_and_three_region_entries` |
| [OtoContinuitySmoke.h](../juce/src/tests/OtoContinuitySmoke.h) | `line_scanner_preserves_unicode_and_mixed_line_endings`；`continuity_audio_fixture`；`real_voicebank_dialog_opens` |
| [OtoOverlapSmoke.h](../juce/src/tests/OtoOverlapSmoke.h) | `snapshot` |
| [OtoSpectrumSmoke.h](../juce/src/tests/OtoSpectrumSmoke.h) | `source_fixture_written`；`background_analysis_finishes`；`spectrum_and_fcpe_loaded` |
| [OutputEngineSmoke.h](../juce/src/tests/OutputEngineSmoke.h) | `duplicate_nsf_jie_mou_algorithms_removed`；`ordinary_mou_mode_visible`；`region_menu_has_three_output_engine_choices` |
| [PlaybackRenderSmoke.h](../juce/src/tests/PlaybackRenderSmoke.h) | `sounding_before_future`；`future_before_past`；`nearest_past_first` |
| [ProjectSafetySmoke.h](../juce/src/tests/ProjectSafetySmoke.h) | `ordinary_edit_remains_undoable`；`ordinary_edit_redo`；`new_document_clears_undo_and_redo` |
| [ScrollZoomSmoke.h](../juce/src/tests/ScrollZoomSmoke.h) | `custom_scrollbar_installed`；`endpoint_changes_zoom_in_correct_direction`；`opposite_endpoint_stays_anchored` |
| [TempoChangeSmoke.h](../juce/src/tests/TempoChangeSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [TimelineNotePreviewSmoke.h](../juce/src/tests/TimelineNotePreviewSmoke.h) | `preview_written`；`notes_visible_without_source_or_render`；`note_start_and_duration_align_with_timeline` |
| [TimelinePitchSmoke.h](../juce/src/tests/TimelinePitchSmoke.h) | 查看文件的 run／diagnostic 实现和 Main.cpp 调用 |
| [TimelineSelectionSmoke.h](../juce/src/tests/TimelineSelectionSmoke.h) | `cross_track_marquee_selects_only_intersections`；`marquee_does_not_seek_or_change_project`；`marquee_preview_written` |
| [TrackGainEnvelopeSmoke.h](../juce/src/tests/TrackGainEnvelopeSmoke.h) | `source_written`；`preview_written`；`empty_gap_does_not_create_points` |
| [UstFidelitySmoke.h](../juce/src/tests/UstFidelitySmoke.h) | `ust_`；`ust_`；`ust_` |
| [WavExportSmoke.h](../juce/src/tests/WavExportSmoke.h) | `modal_callback_completed`；`fixture_stereo_tones_written`；`write_stereo_` |

## Main.cpp 命令行入口

以下扫描实际 `arguments[0] == ...` 分支，参数数量含命令本身。行号可能随代码移动，可按命令字符串重新搜索。执行前阅读完整分支；有的需要模型、音源、WAV 或探针 EXE，有的会启动窗口或写出文件，不要批量执行全部命令。

| 命令 | 参数数量条件 | 分支位置 |
| --- | --- | --- |
| `--audit-hamood-keys` | `size >= 3` | [Main.cpp L108](../juce/src/Main.cpp#L108) |
| `--smoke-hamood-utau` | `size >= 4` | [Main.cpp L127](../juce/src/Main.cpp#L127) |
| `--smoke-hamood` | `size >= 2` | [Main.cpp L133](../juce/src/Main.cpp#L133) |
| `--smoke-diffsinger-pitch-offset` | `size >= 2` | [Main.cpp L140](../juce/src/Main.cpp#L140) |
| `--smoke-accompaniment` | `size >= 2` | [Main.cpp L147](../juce/src/Main.cpp#L147) |
| `--smoke-wav-export-options` | `size >= 2` | [Main.cpp L154](../juce/src/Main.cpp#L154) |
| `--smoke-diffsinger-pitch-persistence` | `size >= 3` | [Main.cpp L164](../juce/src/Main.cpp#L164) |
| `--smoke-diffsinger-pitch-handles` | `size >= 2` | [Main.cpp L172](../juce/src/Main.cpp#L172) |
| `--smoke-diffsinger-pitch-restore` | `size >= 2` | [Main.cpp L178](../juce/src/Main.cpp#L178) |
| `--smoke-diffsinger-pitch-reference` | `size >= 2` | [Main.cpp L185](../juce/src/Main.cpp#L185) |
| `--smoke-continuous-flag` | `size >= 2` | [Main.cpp L191](../juce/src/Main.cpp#L191) |
| `--smoke-classic-flag-ui` | `查看分支` | [Main.cpp L198](../juce/src/Main.cpp#L198) |
| `--smoke-diffsinger-inference` | `size >= 3` | [Main.cpp L207](../juce/src/Main.cpp#L207) |
| `--smoke-diffsinger-parameter-retake` | `size >= 3` | [Main.cpp L213](../juce/src/Main.cpp#L213) |
| `--smoke-diffsinger-cache` | `size >= 4` | [Main.cpp L220](../juce/src/Main.cpp#L220) |
| `--smoke-diffsinger-parameters` | `size >= 2` | [Main.cpp L225](../juce/src/Main.cpp#L225) |
| `--smoke-diffsinger-expressions` | `查看分支` | [Main.cpp L230](../juce/src/Main.cpp#L230) |
| `--smoke-diffsinger-consonants` | `size >= 3` | [Main.cpp L237](../juce/src/Main.cpp#L237) |
| `--smoke-diffsinger-timing` | `size >= 3` | [Main.cpp L243](../juce/src/Main.cpp#L243) |
| `--smoke-diffsinger-ui` | `size >= 3` | [Main.cpp L250](../juce/src/Main.cpp#L250) |
| `--smoke-diffsinger` | `size >= 3` | [Main.cpp L259](../juce/src/Main.cpp#L259) |
| `--smoke-chinese-cvvc` | `size >= 2`，可选模型目录 | [Main.cpp L266](../juce/src/Main.cpp#L266) |
| `--smoke-output-engine` | `size >= 4` | [Main.cpp L274](../juce/src/Main.cpp#L274) |
| `--smoke-native-incremental` | 输出目录、NSF 模型目录 | [Main.cpp](../juce/src/Main.cpp) |
| `--smoke-native-noise-option` | 输出目录、NSF 模型目录 | [Main.cpp](../juce/src/Main.cpp) |
| `--smoke-native-shutdown` | `size >= 3` | [Main.cpp](../juce/src/Main.cpp) |
| `--smoke-hifisampler` | `size >= 3` | [Main.cpp L291](../juce/src/Main.cpp#L291) |
| `--smoke-nsf-regions` | `size >= 3` | [Main.cpp L298](../juce/src/Main.cpp#L298) |
| `--smoke-nsf-picker` | `查看分支` | [Main.cpp L306](../juce/src/Main.cpp#L306) |
| `--smoke-cross-region-editing` | `size >= 2` | [Main.cpp L315](../juce/src/Main.cpp#L315) |
| `--smoke-hamood-persistence` | `size >= 2` | [Main.cpp L315](../juce/src/Main.cpp#L315) |
| `--smoke-mou-to-jie` | `size >= 2` | [Main.cpp L322](../juce/src/Main.cpp#L322) |
| `--smoke-oto-overlap` | `size >= 2` | [Main.cpp L328](../juce/src/Main.cpp#L328) |
| `--smoke-modeless-oto` | `size >= 2` | [Main.cpp L334](../juce/src/Main.cpp#L334) |
| `--smoke-oto-continuity` | `size >= 2` | [Main.cpp L339](../juce/src/Main.cpp#L339) |
| `--smoke-advanced-envelope` | `size >= 2` | [Main.cpp L344](../juce/src/Main.cpp#L344) |
| `--smoke-advanced-envelope-panel` | `size >= 2` | [Main.cpp L344](../juce/src/Main.cpp#L344) |
| `--smoke-playback-priority` | `size >= 3` | [Main.cpp L349](../juce/src/Main.cpp#L349) |
| `--smoke-ust-fidelity` | `size >= 2` | [Main.cpp L350](../juce/src/Main.cpp#L350) |
| `--smoke-project-safety` | `size >= 2` | [Main.cpp L351](../juce/src/Main.cpp#L351) |
| `--smoke-normal-display` | `size >= 2` | [Main.cpp L359](../juce/src/Main.cpp#L359) |
| `--smoke-note-hints` | `size >= 2` | [Main.cpp L367](../juce/src/Main.cpp#L367) |
| `--smoke-clip-editor-scope` | `size >= 2` | [Main.cpp L375](../juce/src/Main.cpp#L375) |
| `--smoke-empty-tuning-clip` | `size >= 2` | [Main.cpp L383](../juce/src/Main.cpp#L383) |
| `--smoke-track-gain-envelope` | `size >= 2` | [Main.cpp L391](../juce/src/Main.cpp#L391) |
| `--smoke-native-rendered-waveform` | `size >= 2` | [Main.cpp L399](../juce/src/Main.cpp#L399) |
| `--smoke-native-note-move` | `size >= 2` | [Main.cpp L406](../juce/src/Main.cpp#L406) |
| `--smoke-native-source-pitch-restore` | `size >= 2` | [Main.cpp L412](../juce/src/Main.cpp#L412) |
| `--smoke-native-audio-overlap-focus` | `size >= 2` | [Main.cpp L418](../juce/src/Main.cpp#L418) |
| `--smoke-native-audio-overlap` | `size >= 2` | [Main.cpp L424](../juce/src/Main.cpp#L424) |
| `--smoke-native-audio-link` | `size >= 2` | [Main.cpp L430](../juce/src/Main.cpp#L430) |
| `--smoke-native-audio-trim` | `size >= 2` | [Main.cpp L436](../juce/src/Main.cpp#L436) |
| `--smoke-native-audio-disconnect` | `size >= 2` | [Main.cpp L442](../juce/src/Main.cpp#L442) |
| `--smoke-native-note-copy-paste` | `size >= 2` | [Main.cpp L448](../juce/src/Main.cpp#L448) |
| `--smoke-native-source-pitch` | `size >= 3` | [Main.cpp L455](../juce/src/Main.cpp#L455) |
| `--smoke-native-waveform-preview` | `size >= 2` | [Main.cpp L463](../juce/src/Main.cpp#L463) |
| `--smoke-timeline-notes` | `size >= 2` | [Main.cpp L471](../juce/src/Main.cpp#L471) |
| `--smoke-clip-gain-knob` | `size >= 2` | [Main.cpp L479](../juce/src/Main.cpp#L479) |
| `--smoke-clip-merge` | `size >= 2` | [Main.cpp L487](../juce/src/Main.cpp#L487) |
| `--smoke-timeline-selection` | `size >= 2` | [Main.cpp L495](../juce/src/Main.cpp#L495) |
| `--smoke-clip-trim` | `size >= 2` | [Main.cpp L503](../juce/src/Main.cpp#L503) |
| `--smoke-clip-split` | `size >= 2` | [Main.cpp L512](../juce/src/Main.cpp#L512) |
| `--smoke-independent-zoom` | `查看分支` | [Main.cpp L521](../juce/src/Main.cpp#L521) |
| `--smoke-scroll-zoom` | `size >= 2` | [Main.cpp L530](../juce/src/Main.cpp#L530) |
| `--preview-note-dance` | `size >= 2` | [Main.cpp L539](../juce/src/Main.cpp#L539) |
| `--smoke-tempo-change` | `查看分支` | [Main.cpp L547](../juce/src/Main.cpp#L547) |
| `--smoke-timeline-pit` | `size > 1` | [Main.cpp L556](../juce/src/Main.cpp#L556) |
| `--mcp-live` | `查看分支` | [Main.cpp L562](../juce/src/Main.cpp#L562) |
| `--smoke-native-envelope` | `输出目录` | [Main.cpp](../juce/src/Main.cpp) |
| `--mcp-list-sessions` | `查看分支` | [Main.cpp L562](../juce/src/Main.cpp#L562) |
| `--smoke-nsf-project-note` | `size >= 5` | [Main.cpp L570](../juce/src/Main.cpp#L570) |
| `--mcp` | `查看分支` | [Main.cpp L576](../juce/src/Main.cpp#L576) |
| `--smoke-oto-playback` | `size >= 1` | [Main.cpp L590](../juce/src/Main.cpp#L590) |
| `--smoke-oto-editor` | `size >= 3` | [Main.cpp L790](../juce/src/Main.cpp#L790) |
| `--smoke-splice-envelope` | `size >= 2` | [Main.cpp L913](../juce/src/Main.cpp#L913) |
| `--smoke-dialog-enter` | `查看分支` | [Main.cpp L1023](../juce/src/Main.cpp#L1023) |
| `--smoke-source-edit-view` | `size >= 2` | [Main.cpp L1081](../juce/src/Main.cpp#L1081) |
| `--smoke-consonant-hold` | `size >= 1` | [Main.cpp L1143](../juce/src/Main.cpp#L1143) |
| `--smoke-mou-panel-counts` | `size >= 2` | [Main.cpp L1363](../juce/src/Main.cpp#L1363) |
| `--smoke-mou-consonant-ticks` | `size >= 3` | [Main.cpp L1454](../juce/src/Main.cpp#L1454) |
| `--smoke-mou-boundary-drag` | `size >= 3` | [Main.cpp L1607](../juce/src/Main.cpp#L1607) |
| `--smoke-prefix-map` | `size >= 3` | [Main.cpp L1696](../juce/src/Main.cpp#L1696) |
| `--repair-mou-oto` | `size >= 2` | [Main.cpp L1737](../juce/src/Main.cpp#L1737) |
| `--smoke-mou-oto-file` | `size >= 2` | [Main.cpp L1758](../juce/src/Main.cpp#L1758) |
| `--smoke-utau-mode` | `size >= 2` | [Main.cpp L1957](../juce/src/Main.cpp#L1957) |
| `--smoke-lane-marquee` | `size >= 2` | [Main.cpp L2097](../juce/src/Main.cpp#L2097) |
| `--smoke-flag-lane` | `size >= 3` | [Main.cpp L2198](../juce/src/Main.cpp#L2198) |
| `--smoke-keyboard-labels` | `size >= 2` | [Main.cpp L3059](../juce/src/Main.cpp#L3059) |
| `--smoke-lane-labels` | `查看分支` | [Main.cpp L3113](../juce/src/Main.cpp#L3113) |
| `--smoke-export-targets` | `查看分支` | [Main.cpp L3141](../juce/src/Main.cpp#L3141) |
| `--smoke-audition-position` | `size >= 2` | [Main.cpp L3247](../juce/src/Main.cpp#L3247) |
| `--smoke-lyric-envelope` | `size >= 4` | [Main.cpp L3289](../juce/src/Main.cpp#L3289) |
| `--smoke-lyric-timing` | `size >= 5` | [Main.cpp L3361](../juce/src/Main.cpp#L3361) |
| `--smoke-vibrato-bake` | `size >= 2` | [Main.cpp L3460](../juce/src/Main.cpp#L3460) |
| `--smoke-mou-note-regions` | `size >= 4` | [Main.cpp L3573](../juce/src/Main.cpp#L3573) |
| `--smoke-region-guides` | `size >= 2` | [Main.cpp L3859](../juce/src/Main.cpp#L3859) |
| `--smoke-rest-playback` | `size >= 4` | [Main.cpp L3933](../juce/src/Main.cpp#L3933) |
| `--smoke-rest-lyric` | `size >= 3` | [Main.cpp L4029](../juce/src/Main.cpp#L4029) |
| `--smoke-missing-alias-piano` | `size >= 1` | [Main.cpp L4192](../juce/src/Main.cpp#L4192) |
| `--smoke-flag-curve-mode` | `size >= 1` | [Main.cpp L4319](../juce/src/Main.cpp#L4319) |
| `--smoke-flag-point-value` | `size >= 2` | [Main.cpp L4504](../juce/src/Main.cpp#L4504) |
| `--smoke-flag-overlap` | `size >= 3` | [Main.cpp L4594](../juce/src/Main.cpp#L4594) |
| `--smoke-load-timing` | `size >= 2` | [Main.cpp L4709](../juce/src/Main.cpp#L4709) |
| `--smoke-flatten-pitch-line` | `size >= 1` | [Main.cpp L4822](../juce/src/Main.cpp#L4822) |
| `--smoke-note-across-tracks` | `size >= 1` | [Main.cpp L4958](../juce/src/Main.cpp#L4958) |
| `--smoke-clip-across-tracks` | `size >= 1` | [Main.cpp L5114](../juce/src/Main.cpp#L5114) |
| `--smoke-reference-track` | `size >= 1` | [Main.cpp L5263](../juce/src/Main.cpp#L5263) |
| `--smoke-native-pitch-seam` | `size >= 1` | [Main.cpp L5411](../juce/src/Main.cpp#L5411) |
| `--smoke-native-pitch-points` | `size >= 1` | [Main.cpp L5483](../juce/src/Main.cpp#L5483) |
| `--smoke-paste-at-pointer` | `size >= 1` | [Main.cpp L5707](../juce/src/Main.cpp#L5707) |
| `--smoke-note-menu-split` | `size >= 1` | [Main.cpp L5850](../juce/src/Main.cpp#L5850) |
| `--smoke-lyric-gate` | `size >= 1` | [Main.cpp L6032](../juce/src/Main.cpp#L6032) |
| `--smoke-lyric-tab` | `size >= 1` | [Main.cpp L6129](../juce/src/Main.cpp#L6129) |
| `--smoke-syllable-cuts` | `size >= 1` | [Main.cpp L6329](../juce/src/Main.cpp#L6329) |
| `--smoke-single-syllable` | `size >= 1` | [Main.cpp L6511](../juce/src/Main.cpp#L6511) |
| `--smoke-deleted-notes-silent` | `size >= 1` | [Main.cpp L6618](../juce/src/Main.cpp#L6618) |
| `--smoke-delete-clip` | `size >= 1` | [Main.cpp L6765](../juce/src/Main.cpp#L6765) |
| `--smoke-draw-unit` | `size >= 1` | [Main.cpp L6862](../juce/src/Main.cpp#L6862) |
| `--smoke-new-track-draw` | `size >= 1` | [Main.cpp L6955](../juce/src/Main.cpp#L6955) |
| `--smoke-draw-drag` | `size >= 1` | [Main.cpp L7062](../juce/src/Main.cpp#L7062) |
| `--smoke-draw-overlap` | `size >= 1` | [Main.cpp L7233](../juce/src/Main.cpp#L7233) |
| `--smoke-dropdown-arrow` | `size >= 1` | [Main.cpp L7417](../juce/src/Main.cpp#L7417) |
| `--smoke-pitch-line` | `size >= 1` | [Main.cpp L7508](../juce/src/Main.cpp#L7508) |
| `--smoke-native-unpitched-regions` | 输出目录；可选真实录音与 GAME／FCPE 模型根目录 | [Main.cpp](../juce/src/Main.cpp) |
| `--smoke-source-breathiness` | `size >= 2`；输出目录，可选真实录音 | [Main.cpp](../juce/src/Main.cpp#L507) |
| `--smoke-native-consonant-display` | `size >= 2`；输出目录，可选真实录音 | [Main.cpp](../juce/src/Main.cpp) |
| `--smoke-view-menu` | `size >= 1` | [Main.cpp L7799](../juce/src/Main.cpp#L7799) |
| `--inspect-melodyne-tracks` | `size >= 2` | [Main.cpp L7898](../juce/src/Main.cpp#L7898) |
| `--smoke-melodyne-provider` | `size >= 1` | [Main.cpp L7909](../juce/src/Main.cpp#L7909) |
| `--probe-melodyne-vst3-instance` | `size >= 1` | [Main.cpp L7934](../juce/src/Main.cpp#L7934) |
| `--smoke-native-timing` | `size >= 1` | [Main.cpp L7946](../juce/src/Main.cpp#L7946) |
| `--smoke-integrated-ui` | `size >= 2` | [Main.cpp L8003](../juce/src/Main.cpp#L8003) |
| `--smoke-integrated` | `查看分支` | [Main.cpp L8012](../juce/src/Main.cpp#L8012) |
| `--smoke-native-hjm` | `size >= 1` | [Main.cpp L8018](../juce/src/Main.cpp#L8018) |
| `--smoke-batch-lyrics` | `size >= 1` | [Main.cpp L8085](../juce/src/Main.cpp#L8085) |
| `--smoke-envelope-lanes` | `size >= 1` | [Main.cpp L8177](../juce/src/Main.cpp#L8177) |
| `--smoke-wheel` | `size >= 1` | [Main.cpp L8236](../juce/src/Main.cpp#L8236) |
| `--smoke-waveform-toggle` | `size >= 1` | [Main.cpp L8277](../juce/src/Main.cpp#L8277) |
| `--smoke-envelope-base` | `size >= 1` | [Main.cpp L8387](../juce/src/Main.cpp#L8387) |
| `--smoke-amplitude-waveform` | `size >= 1` | [Main.cpp L8708](../juce/src/Main.cpp#L8708) |
| `--smoke-vibrato-end` | `size >= 1` | [Main.cpp L9166](../juce/src/Main.cpp#L9166) |
| `--smoke-hanzi-pinyin` | `size >= 1` | [Main.cpp L9426](../juce/src/Main.cpp#L9426) |
| `--smoke-shared-pitch-line` | `size >= 1` | [Main.cpp L9565](../juce/src/Main.cpp#L9565) |
| `--smoke-waveform-alignment` | `size >= 3` | [Main.cpp L10223](../juce/src/Main.cpp#L10223) |
| `--smoke-note-waveform` | `size >= 3` | [Main.cpp L10422](../juce/src/Main.cpp#L10422) |
| `--smoke-utau-waveform` | `size >= 3` | [Main.cpp L10728](../juce/src/Main.cpp#L10728) |
| `--smoke-voicebank-index` | `size >= 1` | [Main.cpp L10902](../juce/src/Main.cpp#L10902) |
| `--smoke-ust-pitch` | `size >= 1` | [Main.cpp L11368](../juce/src/Main.cpp#L11368) |
| `--smoke-hf-daemon-owner` | `size >= 3` | [Main.cpp L11792](../juce/src/Main.cpp#L11792) |
| `--smoke-hf-prewarm` | `size >= 2` | [Main.cpp L11805](../juce/src/Main.cpp#L11805) |
| `--smoke-ust-vibrato` | `size >= 1` | [Main.cpp L11938](../juce/src/Main.cpp#L11938) |
| `--smoke-mcp-roots` | `size >= 1` | [Main.cpp L12183](../juce/src/Main.cpp#L12183) |
| `--smoke-mcp-schema` | `size >= 1` | [Main.cpp L12290](../juce/src/Main.cpp#L12290) |
| `--smoke-dragged-transition` | `size >= 1` | [Main.cpp L12455](../juce/src/Main.cpp#L12455) |
| `--smoke-forward-bend` | `size >= 1` | [Main.cpp L12678](../juce/src/Main.cpp#L12678) |
| `--smoke-midi-track-import` | `size >= 1` | [Main.cpp L12850](../juce/src/Main.cpp#L12850) |
| `--smoke-midi-export` | `size >= 1` | [Main.cpp L13179](../juce/src/Main.cpp#L13179) |
| `--smoke-ust-import` | `size >= 1` | [Main.cpp L13472](../juce/src/Main.cpp#L13472) |
| `--smoke-ust-encoding` | `size >= 2` | [Main.cpp L13613](../juce/src/Main.cpp#L13613) |
| `--smoke-ust` | `size >= 2` | [Main.cpp L13765](../juce/src/Main.cpp#L13765) |
| `--smoke-active-resampler` | `size >= 1` | [Main.cpp L13970](../juce/src/Main.cpp#L13970) |
| `--smoke-bundled-resampler` | `size >= 1` | [Main.cpp L14015](../juce/src/Main.cpp#L14015) |
| `--smoke-anchor-frequency` | `size >= 1` | [Main.cpp L14073](../juce/src/Main.cpp#L14073) |
| `--smoke-note-oto` | `size >= 1` | [Main.cpp L14259](../juce/src/Main.cpp#L14259) |
| `--smoke-prefix-jie` | `size >= 1` | [Main.cpp L14689](../juce/src/Main.cpp#L14689) |
| `--smoke-prefix-note` | `size >= 1` | [Main.cpp L14843](../juce/src/Main.cpp#L14843) |
| `--smoke-utau-overlap` | `size >= 1` | [Main.cpp L15200](../juce/src/Main.cpp#L15200) |
| `--smoke-note-stp` | `size >= 1` | [Main.cpp L15515](../juce/src/Main.cpp#L15515) |
| `--smoke-track-toggle-tips` | `size >= 1` | [Main.cpp L15754](../juce/src/Main.cpp#L15754) |
| `--smoke-track-area-menu` | `size >= 1` | [Main.cpp L16001](../juce/src/Main.cpp#L16001) |
| `--smoke-stretch-items` | `size >= 1` | [Main.cpp L16102](../juce/src/Main.cpp#L16102) |
| `--smoke-render-order` | `size >= 1` | [Main.cpp L16154](../juce/src/Main.cpp#L16154) |
| `--smoke-llsm2-length` | `size >= 1` | [Main.cpp L16286](../juce/src/Main.cpp#L16286) |
| `--smoke-glide-seam` | `size >= 1` | [Main.cpp L16338](../juce/src/Main.cpp#L16338) |
| `--smoke-native-envelope-base` | `查看分支` | [Main.cpp L16402](../juce/src/Main.cpp#L16402) |
| `--smoke-nsf-utau-phrase` | `查看分支` | [Main.cpp L16486](../juce/src/Main.cpp#L16486) |
| `--smoke-nsf-utau-synth` | `查看分支` | [Main.cpp L16518](../juce/src/Main.cpp#L16518) |
| `--smoke-nsf-utau-f0` | `查看分支` | [Main.cpp L16566](../juce/src/Main.cpp#L16566) |
| `--smoke-nsf-utau-mix` | `查看分支` | [Main.cpp L16611](../juce/src/Main.cpp#L16611) |
| `--smoke-nsf-utau-plan` | `查看分支` | [Main.cpp L16676](../juce/src/Main.cpp#L16676) |
| `--smoke-render-capability` | `查看分支` | [Main.cpp L16733](../juce/src/Main.cpp#L16733) |
| `--smoke-oto-hjm-discipline` | `size >= 2` | [Main.cpp L16784](../juce/src/Main.cpp#L16784) |
| `--smoke-asset-register-dir` | `size >= 2` | [Main.cpp L16854](../juce/src/Main.cpp#L16854) |
| `--smoke-asset-manager` | `查看分支` | [Main.cpp L16898](../juce/src/Main.cpp#L16898) |
| `--smoke-gap-menu` | `size >= 2` | [Main.cpp L17018](../juce/src/Main.cpp#L17018) |
| `--smoke-insert-gap` | `size >= 2` | [Main.cpp L17137](../juce/src/Main.cpp#L17137) |
| `--smoke-ripple-delete` | `size >= 2` | [Main.cpp L17253](../juce/src/Main.cpp#L17253) |
| `--smoke-paste-notes` | `size >= 2` | [Main.cpp L17342](../juce/src/Main.cpp#L17342) |
| `--smoke-consonant-edge` | `size >= 2` | [Main.cpp L17518](../juce/src/Main.cpp#L17518) |
| `--smoke-consonant-reset` | `size >= 2` | [Main.cpp L17674](../juce/src/Main.cpp#L17674) |
| `--smoke-region-split` | `size >= 3` | [Main.cpp L17781](../juce/src/Main.cpp#L17781) |
| `--smoke-vibrato-presets` | `查看分支` | [Main.cpp L17873](../juce/src/Main.cpp#L17873) |
| `--smoke-follow-rule` | `查看分支` | [Main.cpp L17943](../juce/src/Main.cpp#L17943) |
| `--smoke-play-until` | `size >= 2` | [Main.cpp L18015](../juce/src/Main.cpp#L18015) |
| `--smoke-flags-field` | `size >= 3` | [Main.cpp L18074](../juce/src/Main.cpp#L18074) |
| `--smoke-vertical-drag` | `size >= 2` | [Main.cpp L18139](../juce/src/Main.cpp#L18139) |
| `--smoke-scroll-sync` | `size >= 2` | [Main.cpp L18232](../juce/src/Main.cpp#L18232) |
| `--smoke-edit-follow` | `size >= 2` | [Main.cpp L18313](../juce/src/Main.cpp#L18313) |
| `--smoke-note-drag-threshold` | `size >= 2` | [Main.cpp L18413](../juce/src/Main.cpp#L18413) |
| `--smoke-roll-drag` | `size >= 2` | [Main.cpp L18488](../juce/src/Main.cpp#L18488) |
| `--smoke-playhead-band` | `size >= 2` | [Main.cpp L18619](../juce/src/Main.cpp#L18619) |
| `--smoke-roll-cull` | `size >= 2` | [Main.cpp L18672](../juce/src/Main.cpp#L18672) |
| `--smoke-roll-timing` | `size >= 2` | [Main.cpp L18745](../juce/src/Main.cpp#L18745) |
| `--smoke-envelope-shapes` | `size >= 1` | [Main.cpp L18791](../juce/src/Main.cpp#L18791) |
| `--smoke-envelope-presets` | `size >= 2` | [Main.cpp L19114](../juce/src/Main.cpp#L19114) |
| `--smoke-piano-roll` | `size >= 2` | [Main.cpp L19152](../juce/src/Main.cpp#L19152) |
| `--render-project` | `size >= 3` | [Main.cpp L19200](../juce/src/Main.cpp#L19200) |
| `--inspect-project` | `size >= 2` | [Main.cpp L19277](../juce/src/Main.cpp#L19277) |
| `--inspect-settings` | `查看分支` | [Main.cpp L19313](../juce/src/Main.cpp#L19313) |
| `--smoke-oto-spectrum` | `size >= 2` | [Main.cpp L19340](../juce/src/Main.cpp#L19340) |
| `--smoke-game-defaults` | `size >= 2` | [Main.cpp L19347](../juce/src/Main.cpp#L19347) |
| `--inspect-analysis` | `查看分支` | [Main.cpp L19353](../juce/src/Main.cpp#L19353) |
| `--inspect-fcpe` | `size >= 3` | [Main.cpp L19375](../juce/src/Main.cpp#L19375) |
| `--smoke-export` | `size >= 3` | [Main.cpp L19401](../juce/src/Main.cpp#L19401) |
| `--smoke-mld5` | `size >= 4` | [Main.cpp L19431](../juce/src/Main.cpp#L19431) |
| `--smoke-utau-selection` | `size >= 2` | [Main.cpp L19524](../juce/src/Main.cpp#L19524) |
| `--smoke-utau-voicebank` | `size >= 2` | [Main.cpp L19638](../juce/src/Main.cpp#L19638) |
| `--smoke-utau` | `查看分支` | [Main.cpp L19721](../juce/src/Main.cpp#L19721) |
| `--inspect-midi` | `size >= 2` | [Main.cpp L19807](../juce/src/Main.cpp#L19807) |
| `--inspect-audio` | `size >= 2` | [Main.cpp L19830](../juce/src/Main.cpp#L19830) |
| `--inspect-mpd` | `size >= 2` | [Main.cpp L19865](../juce/src/Main.cpp#L19865) |

## Python 集成测试

位于 `juce/tests/`。运行前读脚本参数；真实模型、外置引擎和运行中窗口要求不同。

- [advanced_envelope_live.py](../juce/tests/advanced_envelope_live.py)
- [advanced_envelope_settings_live.py](../juce/tests/advanced_envelope_settings_live.py)
- [consonant_untouched_smoke.py](../juce/tests/consonant_untouched_smoke.py)
- [diffsinger_expressions.py](../juce/tests/diffsinger_expressions.py)
- [diffsinger_inference.py](../juce/tests/diffsinger_inference.py)
- [diffsinger_parameters.py](../juce/tests/diffsinger_parameters.py)
- [diffsinger_pronunciation_retake.py](../juce/tests/diffsinger_pronunciation_retake.py)
- [diffsinger_runtime.py](../juce/tests/diffsinger_runtime.py)
- [diffsinger_smoke.py](../juce/tests/diffsinger_smoke.py)
- [diffsinger_timing.py](../juce/tests/diffsinger_timing.py)
- [diffsinger_variance_retake.py](../juce/tests/diffsinger_variance_retake.py)
- [envelope_stretch_smoke.py](../juce/tests/envelope_stretch_smoke.py)
- [envelope_tail_smoke.py](../juce/tests/envelope_tail_smoke.py)
- [export_tracks_smoke.py](../juce/tests/export_tracks_smoke.py)
- [flag_curve_smoke.py](../juce/tests/flag_curve_smoke.py)
- [flag_precedence_smoke.py](../juce/tests/flag_precedence_smoke.py)
- [flag_rerender_smoke.py](../juce/tests/flag_rerender_smoke.py)
- [game_default_smoke.py](../juce/tests/game_default_smoke.py)
- [game_fcpe_smoke.py](../juce/tests/game_fcpe_smoke.py)
- [hamood_context_live.py](../juce/tests/hamood_context_live.py)
- [hamood_live_smoke.py](../juce/tests/hamood_live_smoke.py)
- [hifisampler_curve_smoke.py](../juce/tests/hifisampler_curve_smoke.py)
- [mcp_live_smoke.py](../juce/tests/mcp_live_smoke.py)
- [mcp_smoke.py](../juce/tests/mcp_smoke.py)
- [melodyne_import_smoke.py](../juce/tests/melodyne_import_smoke.py)
- [mou_mixed_counts_smoke.py](../juce/tests/mou_mixed_counts_smoke.py)
- [mou_oto_smoke.py](../juce/tests/mou_oto_smoke.py)
- [native_pitch_smoke.py](../juce/tests/native_pitch_smoke.py)
- [native_source_pitch_smoke.py](../juce/tests/native_source_pitch_smoke.py)
- [native_unedited_audio_smoke.py](../juce/tests/native_unedited_audio_smoke.py)
- [nsf_hifigan_model_smoke.py](../juce/tests/nsf_hifigan_model_smoke.py)
- [project_safety_live.py](../juce/tests/project_safety_live.py)
- [region_flag_smoke.py](../juce/tests/region_flag_smoke.py)
- [rest_lyric_smoke.py](../juce/tests/rest_lyric_smoke.py)
- [splice_smoke.py](../juce/tests/splice_smoke.py)
- [ust_fidelity_live.py](../juce/tests/ust_fidelity_live.py)
- [utau4_mode_smoke.py](../juce/tests/utau4_mode_smoke.py)

## 构建与通用工具

| 文件 | 用途 |
| --- | --- |
| [CMakeLists.txt](../juce/CMakeLists.txt) | C++ 目标、依赖、资源和版本 |
| [build-local.ps1](../build-local.ps1) | 本机 MSVC 增量构建 |
| [build-windows-native.ps1](../build-windows-native.ps1) | MSYS2 clang-cl 与 xwin 路线 |
| [windows-build.yml](../.github/workflows/windows-build.yml) | Windows 无模型构建与启动验证 |
| [.gitlab-ci.yml](../.gitlab-ci.yml) | GitLab 构建与配布 |
| [check_mcp_roots.py](../tools/check_mcp_roots.py) | MCP 根路径检查 |
| [check_mcp_schemas.py](../tools/check_mcp_schemas.py) | MCP schema 检查 |
| [integration-package-smoke.py](../tools/integration-package-smoke.py) | 配布包检查 |
| [integration-regression.py](../tools/integration-regression.py) | 整合回归驱动 |
| [make_fixtures.py](../tools/make_fixtures.py) | 测试素材生成 |
| [make_mcp_doc.py](../tools/make_mcp_doc.py) | MCP 文档生成 |
| [make_pinyin_table.py](../tools/make_pinyin_table.py) | 拼音表生成 |
| [audit-profile-policy.py](../tools/audit-profile-policy.py) | 双版本规则离线检查，不执行打包 |
| [organize-distribution.py](../tools/organize-distribution.py) | 配布根目录整理；默认预览，`--apply` 将验证报告和旧 EXE 备份归入子目录，校验内容并记录迁移 |
| [prepare-diffsinger-pronunciation.py](../tools/prepare-diffsinger-pronunciation.py) | DS 发音数据准备 |
| [prepare-note-dance.py](../tools/prepare-note-dance.py) | 音符舞动资源准备 |
| [prepare-nsf-model.py](../tools/prepare-nsf-model.py) | NSF 模型准备 |
| [regress.sh](../tools/regress.sh) | 回归驱动 |
| [run_breaks.sh](../tools/run_breaks.sh) | 边界／分段开发检查 |
| [verify_midi.py](../tools/verify_midi.py) | MIDI 验证 |

## HAMOOD 音频工作流脚本

运行时核心是 worker.py、runtime.json 和 client.py；其余为分析、KARA2、连续和声、东京泰迪熊等任务与配布验证入口。带具体歌曲名称的脚本可能硬编码工程和输出路径，不应直接用于新工程。

- [analyse_kara2.py](../tools/hamood_audio/analyse_kara2.py)
- [analyse_reference.py](../tools/hamood_audio/analyse_reference.py)
- [apply_reference.py](../tools/hamood_audio/apply_reference.py)
- [arrange_continuous_harmony.py](../tools/hamood_audio/arrange_continuous_harmony.py)
- [build_continuous_harmony.py](../tools/hamood_audio/build_continuous_harmony.py)
- [build_kara2_project.py](../tools/hamood_audio/build_kara2_project.py)
- [client.py](../tools/hamood_audio/client.py)
- [continuous_harmony_artifacts.py](../tools/hamood_audio/continuous_harmony_artifacts.py)
- [corroborate_kara2.py](../tools/hamood_audio/corroborate_kara2.py)
- [deploy_local.py](../tools/hamood_audio/deploy_local.py)
- [export_tokyo.py](../tools/hamood_audio/export_tokyo.py)
- [export_tokyo_cached.py](../tools/hamood_audio/export_tokyo_cached.py)
- [finish_tokyo_audio.py](../tools/hamood_audio/finish_tokyo_audio.py)
- [generate_tokyo.py](../tools/hamood_audio/generate_tokyo.py)
- [generate_tokyo_final.py](../tools/hamood_audio/generate_tokyo_final.py)
- [kara2-model.json](../tools/hamood_audio/kara2-model.json)
- [kara2.cmd](../tools/hamood_audio/kara2.cmd)
- [kara2.py](../tools/hamood_audio/kara2.py)
- [kara2_artifacts.py](../tools/hamood_audio/kara2_artifacts.py)
- [package_full.py](../tools/hamood_audio/package_full.py)
- [prepare_full_package.py](../tools/hamood_audio/prepare_full_package.py)
- [prepare_reference.py](../tools/hamood_audio/prepare_reference.py)
- [prepare_tokyo.py](../tools/hamood_audio/prepare_tokyo.py)
- [recheck_chorus_artifacts.py](../tools/hamood_audio/recheck_chorus_artifacts.py)
- [recheck_chorus_filters.py](../tools/hamood_audio/recheck_chorus_filters.py)
- [recheck_chorus_report.py](../tools/hamood_audio/recheck_chorus_report.py)
- [recheck_chorus_separation.py](../tools/hamood_audio/recheck_chorus_separation.py)
- [reference_polyphony.py](../tools/hamood_audio/reference_polyphony.py)
- [render_continuous_baseline.py](../tools/hamood_audio/render_continuous_baseline.py)
- [render_continuous_harmony.py](../tools/hamood_audio/render_continuous_harmony.py)
- [render_kara2.py](../tools/hamood_audio/render_kara2.py)
- [render_reference.py](../tools/hamood_audio/render_reference.py)
- [runtime.json](../tools/hamood_audio/runtime.json)
- [validate_tokyo.py](../tools/hamood_audio/validate_tokyo.py)
- [verify_installed.py](../tools/hamood_audio/verify_installed.py)
- [verify_kara2_portable.py](../tools/hamood_audio/verify_kara2_portable.py)
- [verify_portable_live.py](../tools/hamood_audio/verify_portable_live.py)
- [worker.py](../tools/hamood_audio/worker.py)
- [tempo_worker.py](../tools/hamood_audio/tempo_worker.py)：只运行现有 Beat This! small0 的伴奏曲速任务，不写工程。

## 资源和依赖

- `juce/resources/`：编辑器资源，由 CMake 引用。
- `juce/third_party/`：WORLD、LLSM2、ciglet 等依赖实现与许可。
- `.deps/` 和构建目录 `_deps/`：获取的 JUCE、ONNX Runtime 等依赖。
- `third_party/hifisampler/`：当前为 LICENSE 和 NOTICE，适配实现位于 backend。
- `models/`：本地权重及来源信息，不保证随源码包提供。
- `juce/engines/diffsinger/pronunciation-data/`：词典和供应的读音依赖。
- `tools/hamood_audio/deps/`、`vendor/`、`reference-deps/`：分析依赖与验证用第三方代码。

## 专题文档

- [chinese-cvvc.md](chinese-cvvc.md)：标准 UTAU 中文 CVVC 使用方法、规则、实现及当前边界。

部分专题记录历史设计或验证范围，当前行为先看总览与源码。

- [accompaniment.md](accompaniment.md)：伴奏轨道
- [advanced-envelope.md](advanced-envelope.md)：原生音频与 OTO 高级包络（0.25 / 内部更新 116）
- [audio-export.md](audio-export.md)：WAV 音频导出（0.25，文档更新 034）
- [diffsinger-audit.md](diffsinger-audit.md)：DiffSinger 使用完整性检查 · 0.2.3
- [diffsinger.md](diffsinger.md)：DiffSinger 兼容（0.25）
- [game-analysis.md](game-analysis.md)：GAME 默认识别（0.25 内部更新 060）
- [hamood-audio.md](hamood-audio.md)：HAMOOD 伴奏分析与和声 MCP
- [hamood.md](hamood.md)：HAMOOD 自动和声（0.25 / 内部更新 055）
- [hifisampler-flags.md](hifisampler-flags.md)：HiFisampler（PC-NSF-HiFiGAN）
- [integration-notes.md](integration-notes.md)：UTAU / Melodyne Integration Notes
- [kara2.md](kara2.md)：KARA2 主唱 / 背景和声分离
- [local-integration-20260924.md](local-integration-20260924.md)：HachiShifter 本机整合版 0.2.1
- [mcp-live.md](mcp-live.md)：MCP 连接当前编辑器窗口（0.25）
- [mcp.md](mcp.md)：HachiShifter Next 的 MCP 接口
- [nsf-hifigan-model.md](nsf-hifigan-model.md)：Native NSF-HiFiGAN model installation
- [pitch-timeline-fix-20260921.md](pitch-timeline-fix-20260921.md)：2026-09-21 跨音符音高时间线修复
- [playback-rendering.md](playback-rendering.md)：按播放位置优先渲染
- [tempo-change-options.md](tempo-change-options.md)：局部曲速的音符处理选项（0.2.2）
- [unified-editor-design.md](unified-editor-design.md)：Unified Native Editor — Design
- [updates.md](updates.md)：编辑器更新记录
- [ust-fidelity.md](ust-fidelity.md)：音源编码与 UST 数据保真
- [utau-feature-parity.md](utau-feature-parity.md)：UTAU Feature Parity — Checklist
- [utau-linear-flags.md](utau-linear-flags.md)：WCSNDM 线性 FLAG（0.25 · 更新 011）
- [utau-output-engine.md](utau-output-engine.md)：UTAU 输出引擎
- [windows-build.md](windows-build.md)：Native Windows Build (MSYS2 + xwin)

## 索引维护

新增源码补齐职责和链接；新增 CLI 核对参数并更新入口表。功能语义变化同步更新 AI_CODE_GUIDE.md。测试记录放到本次输出目录，不把“有入口”写成“已通过”。

更新 121：`juce/src/tests/NativeBatchFlattenSmoke.h` 由 `--smoke-flatten-pitch-line` 调用，验证原生多选框选后双击批量拉平与最近半音吸附（普通／标点工具），跨区域、选区保留、未选中隔离和整组撤销重做。

更新 122 新增：`juce/src/tests/NativeLinkedPitchSmoke.h`，入口 `--smoke-native-linked-pitch <输出目录>`；检查原生粘连音频的共享线、渲染一致性、控制点交互及缓存依赖。实现位于 `ProjectModel.cpp::nativeSharedPitchLines`、`ClipParts.h::expandProjectClipParts` 与 `AudioEngine.cpp::applyNativeSharedPitch/writeNativePitchContext`。

更新 123 新增：`juce/src/NativeSharedEnvelope.h`（原生组包络合并、插值、切片、物化）；`juce/src/tests/NativeLinkedEnvelopeSmoke.h`，入口 `--smoke-native-linked-envelope <输出目录>`，检查跨切口编辑、显示／请求一致性、源音高保留、撤销、保存重开、复制和断开。

更新 124 新增：`NativeTrimSource.h`；`NativeTrimExpandSmoke.h`，入口 `--smoke-native-trim-expand <输出目录>`，覆盖向外恢复原文件、分离后删除恢复、双向文件边界、非线性时钟、重叠限制、保存重开、旧工程后台音高补齐和实际 PCM 原音对比。

更新 125 新增：`NativeNoteJoin.h` 和 `NativeNoteJoinSmoke.h`；入口 `--smoke-native-note-join <输出目录>`，验证真实双击事件、无连接误切换、统一拉伸、源时钟、曲线、单步撤销、同源子素材、保存重开和实际 PCM。

更新 126：`NativeNoteTiming.h` 修正跨音符控制点的分段时钟；`ProjectModel::resizeClip` 修正原生整段拉伸的源锚点、响度与颤音。沿用上述合并专项及 `--smoke-native-note-move <输出目录>`，加入长拉伸、共享曲线、区域增益、子素材和源映射检查；设置 `HACHI_TEST_NSF_MODEL_DIR` 增加真实 NSF 长拉伸音频检查。

## 更新 127：原生导入性能复测

`--smoke-native-import-performance <测试音频副本.wav> <models目录>`：使用 GAME＋FCPE 实际分析，记录导入、源音高附着、渲染请求、完整离屏截图及可见区域软件重绘耗时；检查分析前原声逐采样一致和显式音高编辑不被跳过。请传入独立测试目录的音频与同名 HJM 副本，避免诊断流程接触正式素材标注。完整离屏截图包含图像后端开销，不能直接换算成实际编辑器帧率。实现：[NativeImportPerformanceSmoke.h](../juce/src/tests/NativeImportPerformanceSmoke.h)。

## 更新 128：拉直后的原生音高独立

`NativeBatchFlattenSmoke.h`（`--smoke-flatten-pitch-line`）新增实际显示曲线／渲染目标逐点独立平直及共享响度保持检查；`NativeLinkedPitchSmoke.h`（`--smoke-native-linked-pitch <输出目录>`）检查保存重开、后续单段编辑不牵动邻段，并生成 `independent-pitch.png`。

## 更新 129：原生独立音高的最小间隔连接

`NativeLinkedPitchSmoke.h`（`--smoke-native-linked-pitch <输出目录>`）检查边界控制点相隔 1 ms、短直线连续、主体平直、合成目标一致、空隙／重叠不连接和后续邻段独立。使用现有 `SharedPitchLine::Piece` 表达分段过渡；`nativeBoundaryAnchors` 仅用于派生显示和标点操作，不替代持久化原始控制点。

更新 130：`backend/HiFiShifterMelSmoke.inc` 是 `NsfHifiganRenderer.cpp` 包含的专项测试，覆盖上游参考插值、压缩／扩展／单帧、非均匀时钟／源跳接、尾部长度对齐与真实 ONNX 的 0.5／1／2／8 倍时长。CLI：`--smoke-hifishifter-mel <输出目录> <模型目录>`。

更新 131：`backend/SourceVoicing.h` 独立源周期性与清音保护掩码；`backend/NativeNoiseSmoke.inc` 覆盖清辅音／混合气声元音、FCPE 判定、真实 HN-SEP 与用户录音、源噪声时钟、未调音辅音 PCM 和音高变换。整句零 F0 回归见 `tests/NativeLinkedPitchSmoke.h`。

更新 132：`--smoke-flatten-pitch-line` 覆盖默认工具批量规整与标点工具加点／不规整／撤销；更新 121 中普通与标点都双击规整的行为已被替换。

更新 133：`NativeLinkedPitchSmoke.h` 增加端点水平拖动、无重生控制点、越过音频边缘、插值渲染及保存撤销回归。实际端点状态 `NoteData::nativePitchHandlesPlaced` 在 `ProjectModel` 写入和保存，`AudioEngine` 纳入缓存，`PianoRollComponent` 提供统一拖动约束。

更新 134：`backend/NsfPitchTransitionsSmoke.inc`（由 NSF 渲染源包含）检查突变平滑开关的数值和真实模型；`tests/NsfPickerSmoke.h` 检查非 U NSF 复选框、按轨道设置、撤销重做、保存重开、单段／整句请求和缓存失效。新命令 `--smoke-nsf-pitch-transitions <输出目录> <nsf模型目录>`。

更新 135：`NativePitchVoicingDisplay.*` 负责可选清辅音显示的后台源分析、缓存、非线性源时钟和曲线虚线分区；`tests/NativeConsonantDisplaySmoke.h` 由 `--smoke-native-consonant-display <输出目录> [真实录音]` 调用，覆盖旧工程 F0、气声元音、普通／标点视图、缺失 F0 断线（更新 142）、显示恢复、UTAU 隔离、工程不变、裁剪／拉伸及真实录音缓存。`--smoke-view-menu` 验证菜单第 8 项和 `ui.consonantPitchDashed` 设置的往返与默认关闭。
