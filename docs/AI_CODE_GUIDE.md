# HachiShifter 代码功能总览与维护指南

<a id="handles375"></a>
### 更新 375 · 原生录音时间锚点

[操作示例](updates.md) · [交互](../juce/src/PianoRollTimeHandles.h) · [写入](../juce/src/NativeTimeHandles.inc) · [自动验证](../juce/src/tests/NativeTimeHandlesSmoke.h) · [原作者授权](TimeHandles-LICENSE.txt)

使用音符相对秒数调用 `ProjectModel::editTimeHandle`，携带按下时的工程修订号。显式固定仅设置 `SourceTimePoint::userHandle`，右键解除保留折点。拖动只在两侧最近的固定点、音符边界、音频边界或同源重叠边界内分段线性重排。原始 contour、齿音标记和辅音边界随录音移动，手绘音高、包络和线性 FLAG 留在乐谱时间。工程存储和裁剪还原时钟保存可选属性 `timeHandle`。MCP 读出手动点时附带 `time_handle`。

<a id="window374"></a>
### 更新 374 · 高缩放笔记本窗口适配

[MainWindow](../juce/src/Main.cpp) 以编辑区首选尺寸启动，创建系统窗口后按 [WindowLayout](../juce/src/WindowLayout.h) 的工作区与原生边框限制可用客户区。显示器工作区或缩放变化后异步校正普通窗口，避免在拖动每一帧重新居中。模型和音频时钟不参与布局。

[ModelessWindows](../juce/src/ModelessWindows.h) 和高级包络、HAMOOD 使用同一套工具窗计算。超过可用空间时仅缩放该弹窗，内容仍由 DialogWindow 直接持有，查找已打开的面板和鼠标坐标保持一致。

`--smoke-integrated-ui <输出目录>` 检查 1280×672 的逻辑工作区、负坐标副屏、手动调整后的窗口和大小屏工具栏。在 900×560 至 1600×800 的窗口中检查钢琴卷帘、播放和 FLAG 控件，生成深浅主题快照。

<a id="otoconfirm373"></a>
### 更新 373 · 音源库写入确认

[VoicebankSettingsComponent](../juce/src/VoicebankSettingsComponent.cpp) 的 `confirmOtoChange` 统一处理窗口生命周期和确认按钮。只在窗口仍存在且返回 1 时执行写入。生成按音源库处理，删除锁定弹窗前的条目，复制在原对话框读取别名。取消和 Esc 均返回 0。按钮和提示的本地化见 [translations.tsv](../juce/resources/lang/translations.tsv)。

`--smoke-voicebank-multiselect` 使用临时音源库检验点击、取消、Esc、确认及选区保持。`--smoke-mou-to-jie` 单独覆盖转换结果。

<a id="otosort371"></a>
### 更新 371–372 · 音源库设置排序

[VoicebankSettingsComponent](../juce/src/VoicebankSettingsComponent.cpp) 以 JUCE 表头保存当前列和方向。只有文件名和别名支持排序。加载音库、局部重载或点击这两列表头时更新 `orderedRows`。搜索从该顺序生成 `filteredRows`，单选、多选、删除和修订仍按 OTO 条目身份定位。文件名比较取录音文件名，相同再比较完整路径和别名。空心圆和未登记计数来自 `lineIndex < 0`，无需再次扫描目录。

用 `--smoke-voicebank-multiselect <输出目录> [参考音库]` 核对三种模式、文件名和别名双向排序、六个参数表头点击后顺序不变、选区、筛选、刷新和删除后的滚动位置。可选参考库仅用于读取和截取列表，写入测试在输出目录中进行。

<a id="mld370"></a>
### 更新 370 · MLD 互斥选择

[MldVariantPicker](../juce/src/MldVariantPicker.h) 在主工具栏、文件导入页和接缝诊断中各有一份实例。下拉项目 1 表示 MLD，实际算法由选中的勾选项决定。主界面回写走 `setTrackEditingType`，刷新用 `preferredMldVariant()`，以静默通知恢复选择。判断同源处理、响度包络和稳健线时使用实际算法。导入偏好仍使用 1、5、13，诊断向命令行传具体算法名。详见 [MLD 操作说明](mld3-melodic-integration.md)。

回归运行 `--smoke-mld5-picker 输出目录`，检查真实按钮单击、重复点击、撤销重做、按轨恢复、导入偏好和界面截图。另查 `--smoke-mld5-render-order-ui`、`--smoke-mld3-melodic`、`--smoke-mld5-recovered` 及 `--smoke-native-seam-ui 工程 输出目录`。

<a id="utau369"></a>
### 更新 369 · UTAU 只拖末点

[UtauPointCurve.h](../juce/src/UtauPointCurve.h) 在前音已编辑且尾点早于后音首点时补上这段连线。未启用自动过渡的后音可以直接提供零时刻的隐式首点，保留其密集音头。导入的显式弯音沿用实际首点时间。预览、卷帘和重采样均复用 AudioEngine 的轨道投影。

用 `--smoke-point-first-pitch 输出目录 工程.hjpx` 检查 tail_only 用例和 tail-only.png。测试只拖前音末点，核对两侧请求、撤销、重新打开、导入滑音和不应连接的边界。

### 更新 368 · AI 侧栏授权

[使用说明](mcp-live.md#allow-all)。AiChatPanel.h 在确认卡和输入框上方复用一个开关。MainComponentAi.cpp 中 AiChatSession::execute 每次取出操作时读取开关。用户勾选时如有挂起请求，立即进入 approve 复查并执行。finish 保留勾选，terminate 清除。工具权限仍由 accessFor 管理。
离线 --smoke-ai-sidebar 检查勾选与撤回、界面布局和新对话重置。--with-codex 另在隔离测试工程上验证两条音高线、下一轮改曲速与恢复逐项确认。

### 更新 367 · 原生 PSOLA

轨道键为 psola，算法下拉项 ID 14，渲染枚举 11。三者各自独立。控制与音高恢复提示来自 [AudioEngine.cpp](../juce/src/AudioEngine.cpp)。[PSOLA 内核](../juce/src/backend/PsolaRenderer.cpp) 用源 PCM 相关性追踪脉冲，按目标音高累计相位，混合周期波形与独立的非周期颗粒，再交给 RenderService 统一调节力度和音色。未变调、未拉伸的中性素材沿用原声直通。切换前先读取 [AI 预览与确认](mcp-live.md#psola)。

运行 `--smoke-psola OUT` 验证播放与导出，`--smoke-mld5-continuous-audio OUT` 包含 PSOLA 的连续源测试。诊断命令 `--render-psola IN.wav LANE.json OUT.wav` 使用尚不存在的输出路径，sourceMidi 和 targetMidi 为同长度数组，按目标秒数每 framePeriodMs 毫秒一次。timeMap 是从零严格递增的目标秒数和原声秒数对，末点对应 targetDurationSeconds 和输入长度。0 表示无声调帧。

### 更新 366 · 按 Codex 会话共享公开文字

侧栏使用 [AiChatLink.inc](../juce/src/AiChatLink.inc) 发起只读分页请求。桌面会话用 thread/list 按当前账号校验，每次读取固定 ID 的 thread/turns/list。侧栏仍由本机独立临时会话控制工程，turn/start 使用 untrusted additionalContext。首次读取会话失败时禁止发送。编辑器侧写入 SharedChatLog，桌面使用 HachiAI.ps1 chat 读取。参阅[使用与存储说明](mcp-live.md)。

--smoke-ai-sidebar 使用隔离 APPDATA 和全新 HACHI_TEST_SETTINGS_DIR，其父目录必须是隔离的 APPDATA。离线测布局、选择、链接解析。--read-linked 还要求该隔离目录下的关联配置与 CODEX_THREAD_ID 一致，验证读取、翻页、草稿保留和解除关联。关联历史诊断只读。离线测试用虚构会话验证日志、角色过滤和历史上下文。--with-codex 仅使用不含关联的空白测试环境。

### 更新 365 · 侧栏与后台操作

参阅[侧栏用法](mcp-live.md)。MainComponentAi.cpp 处理会话、核对修订号和选区、批准、作业及前后试听。AiChatPanel.h 管理显示与输入。backend/CodexChatTransport.cpp 仅在首次发送后用隐藏的子进程和管道连接 codex app-server，退出时关闭当前会话进程树。动态工具来自当前窗口的 tools/list，由 accessFor 筛选，handleLiveMcp 是唯一的编辑入口。新增工具要逐项确定权限级别，不允许透传任意命令或参数路径。

使用新的 HACHI_TEST_SETTINGS_DIR 和临时 APPDATA 运行 --smoke-ai-sidebar 做离线布局测试。显式追加 --with-codex 会在空白测试工程及合成测试音符上向本机登录的 Codex 发起真实请求。juce/tests/mcp_picker_smoke.py 增加 --background 验证最小化和前台不受影响。

<a id="liveai364"></a>
### 更新 364 · AI 选材、调音与前后对比试听

实时接口使用 --mcp-live，绑定当前窗口。工具和例子见 [实时操作文档](mcp-live.md) 和 [窗口导出的 92 个工具定义](mcp-live-tools.json)。--mcp 保留独立工程能力。用户选区通过 editor_selection 读取，跨轨比较使用 editor_query，写入前检查窗口、修订号与文档，不将无选区解释为全选。

MainComponentMcp.cpp 负责协议和会话。McpLiveToolSchemas.inc 为移植自 dev 1f89c43 的 19 个工具声明参数。McpNativeWorkflow.inc 复用原生轨，首次从另一轨建立目标会记录 referenceTrackId 和 scoreReferenceNoteId，保存重开仍能复用，原轨不变。McpNativeTuning.inc 使用当前音符参数、音高与包络编辑逻辑，独立 A/B 渲染不回写工程。McpMaterialPickerMethods.inc 复用 GUI 的换音和候选框。McpMaterial.inc 与素材收藏共用托管录音、音频校验和放置。所有文件写入与合成须遵守原有会话和后台作业约束。

回归从 juce/tests 下运行 mcp_live_smoke.py <程序> <空目录> --native <两音录音工程>、mcp_glide_smoke.py <程序> <空目录>、mcp_picker_smoke.py <程序> <空目录>、mcp_material_smoke.py <程序> <空目录> <两音录音工程>。实时接口的实际数量以窗口 tools/list 为准，静态接口目录单独记录后端工具。测试生成的工程、临时 WAV 和配置只用于隔离验证。

<a id="nativeextras363"></a>
### 更新 363 · 原生轨音高重测、素材收藏和模型自检

本机移植自 openhachimi/HachiShifter 的 dev 版本 1f89c43，沿用本地 0.31 的工程结构、原生粘贴和设备管理。

- 源音高重测从「轨道」菜单 888 进入 MainSourcePitch.inc。只提交目标轨到现有后台队列。AnalysisService::reanalyseProjectSourcePitch 的 forceRefresh 分支重新测量录音，包括合并片段的来源，保留手动音高和切分。回写前核对工程会话、修订号与模型配置，写入一次撤销。已有工程打开和自动分析仍可使用缓存。
- 素材管理器的收藏回调由 MainMaterialCollection.inc 连接。整段和发音分段都经过 ProjectModel::addMaterialPronunciations。原生调音选区复用 NativeAudioClipboard 切片和保留包络，再通过 ProjectMaterialCollection.inc 复用工程编解码。放置时分配新片段、音符、连接与虚拟组标识，遵守目标轨的禁止重叠设置，保留目标轨合成引擎。
- 用户配置文件旁的 tuning-fragments.json 保存收藏，MaterialInbox/Audio 存放托管录音。托管和引用在读取时都校验 SHA-256。试听在独立渲染会话生成临时 WAV，退出收藏或停止时恢复主播放位置。移除条目不会清理共享的录音文件。
- 模型自检由 SettingsComponent 使用当前编辑框值和运行时配置解析结果，检查 GAME 变体、模型文件、FCPE 和编译支持的推理后端。自检不启动完整推理，也不改写用户配置。
- 回归命令为 --smoke-track-source-pitch <临时目录>、--smoke-material-collection <临时目录>、--smoke-model-self-check。给每次测试单独创建空目录，HACHI_TEST_SETTINGS_DIR 指向其中的 settings 子目录。

<a id="voicelist362"></a>
### 更新 362 · 删除音源条目后保留列表位置

`VoicebankSettingsComponent::requestDeleteEntries` 统一处理删除按钮和 Delete 键。音源重读由 `reload` 保存当前选择及视口。单选时，`applyFilter` 分开处理条目匹配和滚动位置恢复。原条目已移除时清空选区，恢复原横纵坐标，超出新范围的部分由 JUCE 视口限制。输入搜索词和按别名定位继续使用原来的定位规则。

`--smoke-voicebank-multiselect <临时目录>` 使用 121 个不同文件名模拟列表滚动，覆盖单删、筛选后按键删除、多选、删到末尾和取消。另用 `--smoke-oto-continuity <临时目录>` 验证三种 UTAU 模式下编辑并保存后仍能定位原条目。

<a id="prefixmerge361"></a>
### 更新 361 · 拼字合并保留音高线

`ProjectModel::mergeNotes` 仅对同一 UTAU 片段、同拍的一枚零时长拼字和一枚正时长普通音使用专门处理。普通音的 ID、歌词、时长、音高与音源设置保留，移除拼字并返回普通音 ID。普通音之间合并仍沿用原流程。

`UtauPointCurve.h` 中的 `mergeUtauPitch` 稳定合并同一时间原点下的真实控制点。只有拼字有手绘点、普通音依赖自动控制点时，才需要提取普通音原有可见范围。`utauPitchAttackOffset` 记录合并前自动过渡的相对音高。读写工程和音频缓存键都包含此字段，旧工程默认无此项。`UtauPitchPlan` 只在音高计算时使用这个零时长衔接，不创建额外发声请求或可选音符。另加拼字、普通合并和拉平音高会清除旧衔接，分割时只保留左半边的音头。

`--smoke-prefix-note [输出目录] [工程副本.hjpx]` 包含三种 UTAU 菜单合并、前后音逐毫秒比较、普通合并对照、撤销重做与保存重开。可选的工程副本测试在输出目录下的独立子目录生成 `merged.hjpx`。该测试合并各 UTAU 轨上的同拍拼字对，并检查保留音符的音高投影。请使用包含配对音符的测试副本。

<a id="segments360"></a>
### 更新 360 · 卷帘分段与音符对齐

`PianoRollComponent::paint` 的 `segmentXAt` 在常规音源轨上用音符当前起点、当前时长及段内相对位置绘制色块、分界、别名和对齐虚线，并限制在实际发声范围内。音符可能由 UST/USTX 导入后再复制或拉伸，片段的原始录音时长和音符导入时长不能代表现在的音符位置。保留原生录音与源编辑的原有时间映射、OTO 分区和其他片段提示。

`--smoke-note-hints` 对照片段变长、缩短、音符时长改变和非线性源映射下的分段像素，同时验证正常提示仍可显示。用 `--smoke-roll-cull <工程> <输出目录> <起始秒> <中心 MIDI 音高> [每秒像素]` 对照指定位置的局部绘制与完整绘制。测试请使用工程副本。

<a id="prefix359"></a>
### 更新 359 · 拼字音符上角标

`ProjectModel::insertPrefixNote` 生成零标称时长的 UTAU 拼字音符。钢琴卷帘的 `rebuildNoteHits` 在更新命中表时同步记录这些音符的下标，排除源编辑和 DiffSinger。角标沿用发声区的起点，不依赖歌词、交叉淡化类型或波形缓存。常规短音符保持原操作。

`PianoRollComponent::prefixBadges` 统一计算角标位置和点击范围。`PianoRollPointGroup.h` 的鼠标入口先处理角标，再进入标点和工具逻辑。角标沿用普通音符的选择、菜单与行内歌词编辑功能，不开始音符拖动或绘制曲线。回归使用 `--smoke-prefix-note`，用 `--smoke-prefix-waveform` 查看双音符工程的实际布局。

<a id="output358"></a>
### 更新 358 · 播放断连恢复

- `MainComponent::timerCallback` 在消息线程轮询 `AudioEngine::pollPlaybackOutput`。只在已开始的实时播放期间判断。实时回调只递增取块次数和实际等待媒体的次数，不扫描设备、不写日志。不要用全局渲染进度替代当前缓冲的等待信号。
- 输出没有回调或回调正常却不再推进光标时，首次阈值为 800 ms 与 4 个设备缓冲周期中的较大值。每次重试后延长观察期，上限三次。JUCE 对相同配置可能直接返回成功，因此先关闭、刷新列表，再按记录的配置重开。设备调用会同步触发 `prepareToPlay`，调用前释放混音锁。恢复只延续当前播放，不重新执行 `armSelectionPlayback`。
- `prepareToPlay` 按新采样率换算工程和试听的帧位置，选区结束时间保持秒值。失败时暂停并清理本次试听范围。手动停止直接取消后续自动重试。窗口状态 `output_reconnecting` 标明当前是否正在恢复。会话日志见 `%TEMP%/HachiShifterNext/startup-*.log`。
- `--smoke-playback-recovery 选区副本.hjpx 重采样器.exe` 用单轨单片段的 UTAU 选区副本和可用音频输出。测试进程将自身音频播放器增益设为零，模拟设备停流、光标卡住、缺失设备和手动停止，检查恢复后选区终点与配置。另跑 `--smoke-utau-selection-playback`、`--smoke-piano-transport`、`--smoke-audition-position` 与 `--smoke-play-until`。

<a id="utau357"></a>
### 更新 357 · UTAU 自动交叉淡化与拼字波形

- `AudioEngine.cpp` 和 `ChineseCvvcPhonemizer.h` 将工程已有的 `autoFade` 标记传给渲染器，渲染及预览缓存区分自动边缘和手绘边缘。勿按曲线外观推断来源。
- `UtauRenderer.h` 的 `utauAutoFadeCoverage` 检查边缘连续标记、静音端和增益方向。`applyUtauAutoFadeCoverage` 仅在两个端点都匹配混音窗口（允许两采样舍入差）时消除重复增益。`UtauMixEnvelope.h` 仍负责窗口外静音。传统渲染与 HiFisampler 复用此规则，保留手绘、标准包络和时间不匹配的处理。
- 同起点、同音高的零时长拼字前缀和主音都有自动标记时，`AudioEngine.cpp` 从实际混音结果取交叉区峰值。`PianoRollComponent.cpp` 核对两个音符的位置和渲染哈希，只画一次混合波形。拖动、单音预览或缓存失配时仍用独立峰值。
- `--smoke-prefix-waveform 双音工程.hjpx 重采样器.exe 输出目录` 检查混合区，输出 `wave.png` 和 `seam.csv`。同时跑 `--smoke-auto-crossfade 输出目录` 与 `--smoke-nsf-utau-mix`。实音验收可用同一拼字去掉自动标记作为手绘对照，对比更新前后 PCM。

<a id="utau356"></a>
### 更新 356 · UTAU 控制点与音高线

- `UtauPointCurve.h` 按绝对时间连接相邻音上的手工控制点。导入时自动补齐的 `ustBaseline` 不能用于判定编辑后的负时间点仍是原版 Mode 2 滑音。判断时同时看控制点、源段和人工编辑记录。休止、空档和独立重叠声部断开。
- `AudioEngine.cpp` 的轨道投影统一提供绘制、重采样和选区播放所需的曲线。新旧请求由音高缓存版本隔开。`PianoRollComponent.cpp` 和 `PianoRollPointGroup.h` 复用首点时间范围和编辑草稿投影，拖动不落盘，松手提交。
- 回归用 `--smoke-point-first-pitch 输出目录 工程.hjpx`，再运行 `--smoke-ust-pitch`、`--smoke-host-pitch-projection 输出目录` 和 `--smoke-utau-overlap-pitch 输出目录 重采样器 K2`。核对两点之间的音高、首点左拖过程及松手后的实际请求，也检查导入后未动的 PBS。

<a id="native355"></a>
### 更新 355 · 原生合成、静音和时长控制

- `AudioEngine.cpp` 在分配原生渲染状态后移除该片段的混音直读通道，已发布的静音与极弱电平仍可用于播放、波形和导出。无任务的原始录音、伴奏与声库渲染维持原有路径。`nativeJoinPitch` 计算前音的实际衔接音高，供请求和 `writeNativePitchContext` 缓存共用。连续组按音符区分稳健线编号，重试时同步登记切片。
- `RenderService.cpp` 对 WORLD、LLSM2 和 WCSNDM 在用户增益前匹配响度。新建原生合成器时需同样区分空缓冲与合法静音。WCSNDM 解码失败、NSF 张量截断或非有限数据均报告错误。
- `WorldRenderer.cpp` 保留 Harvest 检测结果。存在连续漏检时才用 DIO 的稳定周期补空，合成时仍要求目标有声。虚拟组按功率叠加贡献，非周期比率按能量加权，每个源独立使用共振峰。极短合成至少提供两个控制帧。
- `NsfHifiganRenderer.cpp` 在 Mel 帧时钟读取各源共振峰。混合相对音色后，在声码器输出上应用整体电平。受保护清音和分离噪声通过 `MldUnvoicedStretch.h` 与 MLD 共用原速短窗拼接，按素材时钟与剪切点分开处理。
- 在完整运行目录检查 `--smoke-native-reference-pitch OUT`、`--smoke-native-virtual-groups OUT PROJECT NSF_DIR`、`--smoke-native-noise-option OUT NSF_DIR`、`--smoke-native-noise OUT NSF_DIR WAV`。等速段按采样值验证，变时段核对频谱与电平。对照脚本与测试结果在工作区 `.tools/native-355-20261215/`。

<a id="llsm354"></a>
### 更新 354 · 原生 LLSM2

`ProjectModel.cpp::ownPitchPoints` 从实测轮廓生成自动音高点时，依据原音中心识别旧工程的无声零值，防止移调让它在共享端点变成低音。保留手动目标和已保存的控制点。原始清浊标记仍由 `AudioEngine.cpp::contourAt` 读取。

`Llsm2Renderer.cpp` 在目标时间轴取目标 MIDI，反查原声各帧时只在两个有声值之间插值。跨清浊边界按最近帧决定，有效低频保护仍生效。连续参数保持线性。默认 5 ms 步长，源与目标各最多 24000 帧，超限需切短片段。该路径直接使用 libllsm2，独立于 WCSNDM。

`RenderService` 可直接返回无需变时变调的中性原声，其他情况须发布有效的 LLSM2 合成结果或报告失败。已安排 LLSM2 渲染的片段不持有混音器的原声替补，零增益结果仍发布波形。音频和波形共用 `writeNativePitchContext` 中的原生渲染版本标识。回归覆盖 `--smoke-llsm2-length`、`--smoke-native-reference-pitch OUT`、`--smoke-native-rendered-waveform OUT`、`--smoke-wav-export-options OUT`。

<a id="mld353"></a>
### 更新 353 · MLD 漏检与清音拉伸

`AudioEngine.cpp::makeRenderRequest` 在目标帧网格传递同一音符的实测音高参考与目标音高意图，沿用 `mld5SourceMidiHint` 和 `mld5TargetMidiIntent` 两个字段。共享音高线与 A4 校准作用于目标。显式无音高、静音、噪声、气声或缺少实测依据的音符不授权恢复。切勿通过填充源音高曲线来补洞。

`RenderService` 将控制传给 MLD3 Case 5/6 与 MLD5。两者在生成周期参数前用 `Mld5SourcePitchRecovery::recoverForRender` 按原声时钟验证周期、能量和短周期歧义。只补源与目标都缺失的帧。渲染副本分块复核，不回写工程或素材分析。状态栏的 `source-recovered` 是单次渲染恢复的帧数。

`MldUnvoicedStretch.h` 仅在清音和过渡区按时间映射选取短窗，以原速读取、搜索波形相似位置并重叠相加。清音和有声合成在既有门控位置混合，立体声共享拼接点。MLD5 兼容采样网格的校正路径在两个采样率使用同一处理。变更时核对 AudioEngine 两处缓存标识，运行 `--smoke-mld3-melodic`、`--smoke-mld5-recovered`、`--smoke-mld5-false-uv-audio`、`--smoke-mld5-continuous-audio` 和 `--smoke-native-reference-pitch`，每项各传一个输出目录。

<a id="pcm352"></a>
### 更新 352 · 压缩音频的共享读取

[AudioFileReader](../juce/src/backend/AudioFileReader.cpp) 是读取原声 PCM 的入口。需要按采样点取声时用 `backend::createAudioReader(formats, file)`，显示源波形用 `setSourceThumbnail`。只探测时长、采样率及读取渲染输出 WAV 可继续使用格式管理器。

- MP3、WMA、AAC、M4A、OGG、FLAC 等已支持的压缩源在进程内按路径、文件标识、长度和修改时间区分。两个工作线程可处理不同文件。每个文件只由一个解码器从头向前读。每个消费者有独立读头，按源采样率取已发布的通道数据。
- 32 MiB 以内分配内存，更大的 PCM 使用系统临时文件映射。最近使用的缓存最多 16 份、合计 192 MiB，活跃读者仍持有自己的数据。缓存只供当前进程复用，重启后重新解码。直接可定位的 WAV 维持原读取方式。原有 FFmpeg 转码通道另有临时 WAV 缓存。
- 音频回调先查就绪状态，不在回调里等待解码。后台任务可等待读取范围。高倍率源波形只绘制已生成的范围。渲染时钟、工程内音高线和引擎算法保持原样。
- 验证命令为 `--smoke-compressed-source <独立临时目录> <非静音 MP3>`。测试对比同一解码器顺序读取的采样，检查并发、越界、裁剪、同路径文件替换和 WAV 直读。不同解码器去除 MP3 编码延迟的方式可能不同，跨解码器对比先核对时间原点。

<a id="maintenance350"></a>
### 更新 350 · 修改功能时如何选入口和测试

**先定位实际写入。** GUI 负责选择和手势，快捷键复用已有动作，MCP 负责协议校验和参数转换。对同一编辑，模型内只判定一次目标、有效值、变化和撤销范围。先查看下表的入口和回归，再加新逻辑。

| 操作 | 修改入口 | 要保护的行为 |
| --- | --- | --- |
| 原生辅音、起音速度 | `ProjectModel::setNoteAttack` | 只传需要改变的值。单独改时长保留速度，反向亦然。 |
| UTAU 拖动辅音 | `setNotesUtauConsonantVelocity` | 拖动手势可同时解除固定时序，一次撤销恢复。普通改速度保留原有固定时序。 |
| 轨道算法与模式 | `updatePitchSettings`、`setTrackRenderOrder` | 文件和 MCP 共用算法键，未知命令参数需先拒绝。保留 DiffSinger 类型约束。 |
| 片段淡化 | `setClipFades` | 缺省值在模型锁内读取。任一侧单独修改不影响另一侧。 |

这些操作的交叉检查位于 [NoopHistorySmoke.h](../juce/src/tests/NoopHistorySmoke.h)，随 `project-sharing` 运行。新增编辑至少检查同值、实际修改、撤销、重做。涉及持久化还要检查重开与保存点。

**添加诊断。** 在对应 [测试模块](AI_SOURCE_INDEX.md#命令行入口) 的命令表登记名称、最少参数数目、处理函数，必要时用最后一个布尔字段要求精确数量。参数数目不含开关。同步的一至两个文件参数可使用 `fileCheck`、`twoFileCheck`，模板末参数可指定旧命令的失败码。异步命令在最终回调完成时调用一次 `completeCommand`。需要跨回调持有的合成服务由 `cli::Session` 管理。加新模块时把源文件列入 CMake，并把表接入 `cli::dispatch`。主体启动文件只负责应用和窗口。

**运行验证。** 在源码根目录使用带运行库的新版编辑器。示例中 `$exe` 是可执行文件绝对路径，`$out` 是本次独立结果目录。运行库位于其他目录时加 `--runtime`。每次使用新的或空的输出目录。

```powershell
python -B tools/generate-interface-reference.py
python -B tools/tests/test_run_editor_smoke.py
python -B tools/run-editor-smoke.py --exe $exe --output $out --profile all --strict --verify-index
```

默认组为 16 项。可选 `--profile wcsndm`、`--profile nsf` 或 `--only project-sharing native-loudness`。工具查询实际二进制，按用例分配独立偏好目录，记录完整参数、耗时、日志、失败或跳过原因。严格模式下有任何跳过都会失败。结果位于 `results.json`。`--verify-index` 比较所有名称、参数数量和匹配规则。无参数集成回归入口为 `tools/integration-regression.py`，可通过 `HACHI_EDITOR_EXE` 指定二进制。

### 更新 349 · 导出和保存的状态归属

- 设备播放只读已发布的混音数据。GUI 在 `startExport` 读取一次工程快照，通过 `AudioEngine::createExportSession` 建立独立的渲染队列和选区。定时器等候准备，再由 `beginExportWrite` 后台写入。结束时只回收该会话，禁止用旧状态覆盖实时播放。
- GUI、独立 MCP 和编辑器 MCP 分别保留自己的任务控制。三者都用 `exportWav` 和 `mixBlock`。播放和导出可以共用算法，文件读取游标、混音缓冲、限幅状态和电平表必须隔离。独立会话会占用额外的合成资源。
- `revisionNumber` 用于并发校验。关闭提示使用 `hasUnsavedChanges` 校验保存点，自动恢复按 `persistenceVersion` 获取最新快照。新操作先比较最终有效值，确认存在变化再记入撤销记录。
- 后台首次填充音符时，`finishImportLocked` 将结果关联到仍在等待同一片段的历史记录，遇到来源、时间映射或已有音符改变就停止。恢复记录时再展开共享分析，避免在回填时为每一步复制整首歌。

### 更新 348 · 长工程维护要点

- `AudioEngine::syncProject` 在控制线程构建新列表。若需两把锁，先 `renderLock` 再 `playbackLock`。播放回调只用后者。切换前准备好所有权、缓冲与等待状态，释放锁后才销毁旧对象。不要在命中缓存后改写已发布音频的时间原点。
- `PianoRollComponent::prepareTimePreview` 只对本次拖动生成显示数据。控制计划仍使用原始父片段。复合来源的显示分组由 `projectClipParts` 统一标记。新增手势参数必须同时更新 `TimePreview::Request` 以免旧波形残留。
- 拖动和撤销按依赖范围保存。横移只保留起点，跨轨移动保留片段身份、顺序与时间，轨道增删和排序记录位置，控制点编辑记录目标音符和连接。回放历史前验证目标。首次保存移动 TTS 文件时，完整历史、局部片段、整轨和移除轨道历史中的文件引用都要重映射。
- `VoicebankScoreRuns` 依据实际音符时间合并相连及重叠的依赖。单次同步内所有缺失的音源请求复用同一个 `VoicebankPitchPlan`。更改 UST 接管、端点容差、音高传播或连接作用范围时，同时检查缓存键测试。

### 更新 347 · 工程数据的读写边界

- 只读调用拿住 `auto view = model.readSnapshot()`，在该句柄存活期间使用 `*view` 和它的子对象。一次读取需要一致的数据时复用同一句柄。跨异步任务须按值持有句柄并校验工程修订号。禁止通过去掉 const 修改已经发布的对象。
- 可写草稿仍用 `snapshot()`。两条路径由 `projectForReaders` 投影 A4 和手动连接。提交后由 `advanceRevisionLocked` 使缓存失效。写入不产生撤销记录的视图状态、分析或发音信息时也必须在锁内清空 `published`。只读缓存不参与工程序列化。
- `HistoryEntry` 包含整工程、轨道控制或按稳定音符 ID 记录的单字段数值。新增参数优先复用 `setTrackControl` 或 `setNoteValues`，批量写入先核对全部目标。改变拓扑或多个关联对象时继续使用完整历史。撤销和重做走 `transferHistory`，不保存指向可移动音符的裸指针。
- 音源缓存键在 `syncProject` 中按音源路径复用文件元数据摘要、按轨复用 `voicebankScoreDigest`。引擎、片段和邻音依赖仍有效。修改合成输入时检查 `writeNoteRenderFields` 并补缓存失效测试。

更新 346 由 `AudioEngine::configuredUtauResampler` 统一核对路径，设置页、GUI 启动和离线引擎共用这一规则。只有可用文件才能成为默认外部重采样器。空路径或失效路径走 HiFisampler，随附的外部程序仍可供明确选择外部引擎的轨道使用。运行中在消息线程定期检查，播放、导出及 `syncProject` 时复核。切换引擎后清理渲染缓存，按新的默认引擎更新能力提示及轨道标签。实时音频回调不访问路径。

更新 345 由 SettingsComponent::updateUtauResampler 处理浏览和键入路径触发的选择。载入设置时记录当前路径，避免每次启动、切换语言或保存时覆盖用户主动指定的 HiFisampler。applyPreferences 通过 AudioEngine::setUtauResamplerFile、setUtauOutputDefaults 及 syncAudio 刷新继承默认设置的 UTAU 轨。单轨优先级和渲染后端解析保持不变。

更新 344 的诊断窗口通过 MainComponent::showNativeSeam 统一打开。NativeSeamPanel 持有独立临时目录和音频播放器，关闭时停止子进程并回收资源。离线命令 runNativeSeamDiagnostic 复用 AudioEngine、RenderService 和真实导出混音器。诊断数据存放在 NativeSeamTrace，不经全局首选项或撤销栈。只有工程命令行对照显式开启交接试验时才在导出前读取三路渲染缓存。Mld5OriginalAnalysis 保存原始 MPD 证据，不能替代整段 FCPE 或用户编辑。原生自动选材的相邻分层搜索保留累计桥接候选数供回归验证。

更新 343 的 MLD 路径见 [接入和诊断](mld3-melodic-integration.md)。工程字符串为 mld3 与 mld3-smooth。原生轨经 AudioEngine 的 makeRenderRequest 投影至实际频率对应的 MIDI，工程 A4 只换算一次。RenderService 将旋律内核输出交给统一的 applyNativeExpression，避免增益重复。音频缓存与波形缓存都包含算法和实现标记。虚拟连接的 processedOwnerWeight 同时用于混音及真实波形，MLD3 清脆与 MLD5 的整组源拼接仅供显式试验。Melodyne 原编辑的增益与淡化在 ClipData 中生效。诊断会话只挂接到离线引擎，试验参数不得默认用于普通工程。

更新 342 的 UST Mode 2 提前弯音在 `AudioEngine.cpp` 的 `projectTrackPitchImpl` 中统一处理。以当前控制点决定起点，顺着连续音符回填被覆盖的尾部，再应用手绘连接曲线。卷帘按投影的 `ustTakeoverSeconds` 隐藏被覆盖的线和手柄。不要在导入或保存时裁掉前音控制点。中文 CVVC 的采样基准与瞬时音高分开，由 `UtauPitchTimeline` 对同一时刻的音高按各片段基准换算音分。

更新 341 由 `fitResamplerCurve` 在 UTAU 整音和 CVVC 子音的请求阶段控制采样数，WCSNDM 的 `fc_insert` 也保护外部调用的首尾点。分轨导出按轨道 ID 取音，生成文件名后再去重。原生 WCSNDM 在编辑器内用文件版本使声音、波形缓存失效，在引擎内用 WAV 内容摘要匹配整段分析。软件目录内的同名缓存仍可保存多种录音。

更新 340 将 WAV 导出范围接入「文件」菜单。菜单通过 `ProjectModel::trackListEntries` 读取轨道名称、ID 和是否有片段，按建菜单时的轨道 ID 打开导出设置。

更新 339 增加原生多音符等比缩放。钢琴卷帘把选区起点作为固定点，以被拖音符的原音尾确定缩放比例。源录音仍使用原来的采样范围，横向缩放通过目标时间映射实现。

更新 338 让音符菜单命中可见辅音区。钢琴卷帘从最上层可见音符开始查找，使用与绘制相同的发声矩形，未覆盖处仍可右键谱面音符。左键编辑沿用原来的命中规则。

更新 337 修复钢琴卷帘在写入交叉淡化后自行切换到响度工具的问题。下方参数面板的显示仍由用户选择的工具和标签控制。

更新 336 的音源目录选择器单独持久化上次选择的库所在目录，轨道与设置页面共用；Windows 的系统文件对话框也按用途隔离历史。

更新 335 将上下工作区默认为 3∶7，调音区高度包含工具栏。拖动分隔线后存入本机设置，收起上方编曲区仍保留比例。

更新 334 支持在响度包络展开时从上下两个视图拖动界／谋的可调分界。音头与拍点对齐的分界沿用原有先行时序。生成交叉淡化保留当前底部面板状态。

更新 333 在钢琴卷帘的水平滚动条上方加入可添加、收起和移除的响度包络与线性 FLAG 标签。可用类型随当前轨道变化。

更新 331 修复打开工程或切换轨道时包络菜单已勾选、音符上却看不到包络线的问题。

更新 330 的自动交叉淡化按当前发声范围替换接缝两侧的淡化点。UTAU 单选时以该音和前一音为一对。钢琴卷帘在包络工具中按点击位置区分音符歌词和参数曲线。

更新 329 支持选中单个音符后按 Enter 编辑歌词。钢琴卷帘与双击歌词、F2 共用行内编辑器，确认和取消由输入框处理。

更新 328 将整份 MIDI 和单轨导入统一到 `ProjectModel::importMidiParts`。首份节拍 MIDI 可为单一空轨工程建立曲速图，后续导入和顶部 BPM 编辑均使用工程拍位。SMPTE 时间格式的 MIDI 按文件的绝对时间读入。

更新 327 在 `ProjectModel::insertPrefixNote` 创建拼字音符时复制原音符的辅音速度设置，包括轨道继承状态和导入 USTX 时记录的速度信息。

更新 326 的普通、界、谋 UTAU 共用选区试听。播放范围取自钢琴卷帘当前选中的音符，含音源先行；仅有历史合成缓存时，仍按普通播放处理。

更新 325 的“复制当前轨道”通过 `ProjectModel::duplicateTrack` 复制轨道，保留原音频引用、当前调音和轨道视图。副本拥有独立的音符、片段与连接身份。

更新 324 的音源库条目多选由 `VoicebankSettingsComponent` 管理。在列表中选中多行后，可删除所选登记，或在谋模式设定段数。删除最后一条登记后，仍在磁盘上的录音可作为未登记素材重新编辑。

更新 323 的同名选材规则集中在 `PronunciationName.h`，用于区分录音别名、显式与文件同名的发音和文件名。UTAU 按当前音阶的前后缀解析后，在同名候选中优先使用别名。原生选材在可用候选中应用同一优先级。

更新 322 的 OTO 转换由 `SampleSettings` 按原 `oto.ini` 的有效行生成界、谋分区。独立时序按录音、原始别名和出现次数复用。编辑器读取旧文件时仍支持按录音和偏移共享分区。

更新 321 的缺源取音由 WCSNDM 的 `wcs_cs.py` 统一选择声音来源。原生轨和 UTAU 音源索引通过 `WcsSourceRecovery.h` 复用引擎，保留工程里的原始路径。

更新 320 的 MLD5 原采样率开关按轨传入渲染请求。原生音符分割工具通过 ProjectModel 一次提交选区，硬分界约束实际共享音高线。手动换材由素材选择器准备换源和所需过渡，提交前复核工程与素材身份，再一次应用到原轨道。

更新 319 的素材登记、导入和发音预览通过 `MaterialRecordingAnalysis` 复用整段 GAME／FCPE 分析。检测边界和逐帧原始参考独立于素材标注及工程内的音高编辑。USTX 由 `UstxImporter` 读取混音和辅音速度，`ProjectModel` 负责应用到轨道、音符和原生素材时间映射。

更新 316 的原生自动选材使用已有素材索引和单音换源的模型入口。面板后台建立预览，提交前复核工程、素材身份与时序，在一次撤销内更新匹配音符。工程 A4 储存在 ProjectData，快照中的轨道向原生渲染传递该值，渲染请求把最终目标转换为内核使用的 440 Hz 制 MIDI。FCPE 原始参考与素材缓存仍记录实测频率。

更新 315：普通原生录音通过 `filesDropped` 导入。待分析的波形由钢琴卷帘读取已有的音频缩略图；`nativeTimingOnlyPitchPlaceholder` 区分素材时序占位和已写入的音高。后台分析经 `setClipAudioAnalysis` 发布实测数据。

更新 314：上方时间轴在 `TimelineComponent` 的工程快照生命周期内复用波形时间映射，缩放只改几何尺寸，局部重绘仍会保留完整命中区域。原生单音时序编辑位于 `NativeNoteTiming.h`，音频碰撞由 `NativeAudioOverlap.h` 依据片段的实际音频范围计算。

更新 313：长录音的 GAME 推理与跨窗音符衔接位于 `backend/GameAnalyzer.cpp` 和 `GameRegionPitch.h`。FCPE 源参考独立于可编辑音符；已有参考的空原生片段通过钢琴卷帘的原始音高线开关查看。

更新 311：`AnalysisResult::sourcePitch` 保存 FCPE 在原文件时间轴上的完整测量。普通音频、素材管理器和源替换共享这份参考。GAME 的初始分段由 `gameAnalysis::coverVoicedEdges` 接上连续的 FCPE 音头、音尾，调音与渲染采用映射到音符时间的轮廓。

更新 310：Windows 上，`TtsGeneratorPlugin` 在启动时把工作台及其子进程归入当前编辑器持有的作业对象。工程切换只停用旧传输会话，编辑器退出时关闭该实例启动的全部工作台。

更新 309：无显式偏好时画笔使用创建音符模式。空调音轨的第一笔在钢琴卷帘中预览，松手后由 `ProjectModel::addNoteToEmptyTrack` 同时提交片段和音符。

更新 308：在界面放弃未保存工程前，`MainComponent::askToKeepTtsMaterials` 允许单独保留暂存素材。选择目标后由 `TtsMaterialExport.h` 复制 WAV 和标注，复制成功再执行原先的退出或换工程操作。

更新 307：“无中生有”的传输重试和未保存工程的暂存清理分别由插件接收端和编辑器的工程切换、退出流程处理。验证入口见[插件说明](tts-generator-plugin.md)。

更新 306：`importGeneratedAudio` 为未保存工程使用按会话隔离的暂存目录。首次显式保存由 `MainComponent::saveProjectTo` 发起迁入；另存为复用已有文件。整句和裁剪单音节通过同一插件接收入口。

更新 305：`AssetManagerComponent::importGeneratedAudio` 在接收 WAV 时读取 `MainComponent::currentProjectFile`，将素材写入同级“无中生有”目录。

更新 304：拼音候选确认窗口与目标字位置校验在 `tools/tts-plugin/candidate_sentences.py`。安装器把该步骤接入工作台的批次规划，原句文本和字符索引随同一候选传递给合成与对齐。

更新 303：轻量编辑器识别独立安装的 `plugins/tts/index-tts.json`，按相对路径启动“无中生有”。独立包的构建入口和安装方式见 [TTS 插件](tts-generator-plugin.md)。

更新 297：历史音色的“管理音色”菜单支持重命名、确认删除、导入及导出单个 `.voice.zip` 音色包。文件操作复用 `voice_presets.py`，导入分配新身份避免覆盖；导出剔除原始本机路径，只包含清单、参考音频和 safetensors 特征。新增按模型内容计算的便携兼容指纹，不受盘符及修改时间影响；兼容旧 296 预设并在原环境导出时升级。 `test-voice-transfer.py` 覆盖管理菜单、导入导出和不同目录/时间的兼容检查；真实合成回归仍使用 `test-voice-presets.py`，在保存和重开之间增加导出再导入。

更新 296：IndexTTS 工作台加入本地历史音色。`VoiceSession` 复用既有合成进程，在成功生成后保留参考音色的分析特征；显式命名保存为参考音频、safetensors 特征和版本清单。选择历史音色后整句和拼音候选使用同一入口恢复特征。参考音频被替换、模型或计算模式不匹配、特征文件损坏时明确报错，不静默重新分析。 安装迁移为 `tools/tts-plugin/voice_preset_install.py`，实现为 `voice_presets.py`；验证入口为 `test-voice-presets.py` 和 `test-voice-preset-ui.py`。不复制基础模型权重、不增加另一套推理路径。

更新 294：素材录音已登记但发音列表为空时，双击和拖入统一通过 `MainComponent::importMaterialPronunciations` 完成身份校验后，交给既有 `addAnalysedAudioFile` 导入整段 PCM。`importAssetAudio` 复用同一入口，不再将非空音频变体 ID 等同于存在分段。显式丢失身份、歧义变体和失效分段仍拒绝；已有标注按原分段导入。TTS 旧结果无需重新生成或重新发送。

更新 292：素材管理器加入可选 IndexTTS 2.5 声音生成器插件。外部工作台保留整句及拼音候选、语速、试听、裁剪和恒定音高导出，以显式发送和原子回执接入既有素材复制／登记。会话绑定当前工程，重复请求不重复导入；切换工程或退出后禁止旧会话写入。入口为 `AssetManagerComponent::openTtsGenerator/importGeneratedAudio`、`TtsGeneratorPlugin` 和 `tools/tts-plugin`，见 [TTS 插件](tts-generator-plugin.md)。

更新 291：WCSNDM RE 支持 13 项逐音符线性 FLAG，保存为 RE 参数曲线，按输出时间轴在合成、混合和滤波阶段读取。普通音符和三/四段共享同一曲线时钟。实现入口为引擎 `re_curves.h`、`re_curve_overlay.py` 和编辑器的 FLAG 包络通道。见 [RE 内核](wcsndm-re.md)。

更新 290：RE 构建适配层仅在 `WCS_RE_TRACE=1` 时设置采样日志路径，普通渲染跳过逐行 CSV 写入。使用方法见 [RE 内核](wcsndm-re.md)。

更新 289：RE 接入 WCS 2/3/4 段源时间映射和逐区静态 FLAG。`re_regions.h` 复用 `wcs_regions.h`，在 RE 的激励及频谱后处理内部使用同一源时间映射；音高仍读取输出时间轴。原版 L 按用户确认命名为 `RL`，L1/L2 保留内核语义。`UtauRenderer` 并行排空子进程输出，防止分区多次合成填满管道。支持范围和重名表见 [RE 内核](wcsndm-re.md)。

更新 288：WCSNDM 的经典 UTAU 路径新增 `RE` 内核，和 K/HF 等共用第一个内核选择器优先规则。适配器 `src/re_backend.h` 调用独立 `WCSNDM-RE.exe`；编辑器复用 `WcsK0Compatibility` 判断互斥，在 `UtauRenderer` 中包含伴随程序版本的缓存身份，并禁止 RE 失败后原生回退。入口、测试及支持边界见 [RE 内核](wcsndm-re.md)。

更新 287：旧工程连续源身份由 `LegacyNativeSourceUsage.h::restoreLegacyNativeSourceUsages` 在 `ProjectModel::load` 解码后、安装文档前恢复。仅原生轨道、缺失字段的单音物理片段参与，要求双向音符/滑音标记及唯一源/目标接缝；显式空值、已有身份、虚拟组和歧义分支不覆盖。新保存明确写入空值，恢复不重写音高、时间或包络，不自动覆盖原文件。专项 `--smoke-legacy-native-source-usage <输出目录> [真实工程]`。

更新 286 的裁剪边缘判定位于 `juce/src/NativeTrimEdges.h`。`nativeNoteEdgeHasConnectedSeam` 查询指定方向，`planNativeOuterNoteTrim` 共用于 PianoRoll 预览和 ProjectModel 提交。自由外侧保留连接拓扑，内部接缝需先断开。普通未连接的同源分界仍走 NativeAudioTrim 重分配。回归入口 `--smoke-native-trim-edges`。

更新 284 的 MLD5 响度入口在原生工具栏。“响度包络”打开已有曲线编辑区。“音量”保留整音增益，“高级包络”叠加音头和音尾形状。RenderService 先进行音量匹配，再应用作者表情。同源片段的音高与时间映射相容时，Mld5ContinuousSource 保留一个合成请求；响度、张力或气声不同的片段由 AudioEngine 在切回音符后应用各自的控制曲线，再测量波形。

原生 MLD5 的入口为轨道算法选择器、AudioEngine 的同源连续片段规划，以及 RenderService → Mld5Renderer → 静态 DSP。[适配边界](../juce/third_party/mld5-re/HACHI-ADAPTER.md)

原生缓存采用原始素材名，按录音时长与片段复用分析。见[分析缓存说明](wcsndm-cs.md#原生模式)。

原生四核内容缓存和旧目录复用见[分析缓存说明](wcsndm-cs.md#原生模式)。

更新 280 的 WAV 分析缓存、旧文件收录与失效规则见[分析缓存说明](wcsndm-cs.md)。

更新 279 新增引擎命令、转换工具和 K1 源模型格式，见[音频 CS v1](wcsndm-cs.md)。

更新 278 的 K0 接口、混合内核数据流与性能核对见[功能接口与架构审计](AI_INTERFACE_ARCHITECTURE.md)。

更新 277 的嘶吼 FLAG 及旧工程迁移见 [原生 FLAG](wcsndm-native-flags.md)。单音与虚拟连接组使用 v4 十四通道协议。

更新 276 的 WCSNDM 大小写 FLAG、旧工程迁移和原生十通道协议见 [原生 FLAG](wcsndm-native-flags.md)。

更新 275 的原生 FLAG 曲线使用现有控制点编辑通道，按 `WCS:` 参数名存储，开关为 `nativeWcsCurveEnabled`。单源和虚拟组共用 `NativeWcsFlagEnvelope` 的音符时间采样。[操作说明](wcsndm-native-flags.md)

更新 274 增加 `NoteData::nativeWcsKernel`，音符内核和 FLAG 批量事务由 `setNotesNativeWcsControls` 处理。原生单源按音符边界路由，虚拟组在同一贡献权重下按内核分工。见 [原生 WCSNDM FLAG](wcsndm-native-flags.md)。

更新 273 的原生内核记忆位于 `TrackData::lastWcsKernel`。轨道的算法切换统一维护此值，工程以 `lastWcsKernel` 存储，界面通过 `preferredWcsKernel()` 恢复。

更新 272：原生工具栏将 WCSNDM 主模式与内核选择分开显示。两个选择框使用同一轨道算法事务，旧工程的四种内核继续独立恢复。入口见 [原生 WCSNDM](wcsndm-native.md)。

更新 271：原生模式新增 WCSNDM K0，直接接收浮点音高线和源时间映射，不套 UTAU 时钟。单源和虚拟连接组复用原生响度/交叉权重及缓存，K0 组装参数后一次合成；原生六项 FLAG 同步生效。见 [原生 K0](wcsndm-k0-native.md)。

更新 270：K0 接入 WCS 常用音色 FLAG、2/3/4 区分配和线性自动化；LMIX 网格增量适配保留 K0 合成，未支持参数仍明确提示。`k0_wcs_bridge` 复用既有 DSP，宿主缓存版本 17。测试和边界见 [K0 兼容](wcsndm-k0.md)。

更新 269：修复实际工程 K0 被拼入全局 `HF2Mf100` 和 WCS FLAG 曲线后拒绝、回退为内置声音的问题。`backend/WcsK0Compatibility.h` 在发往引擎时适配能力，原工程控制保留并提示未应用；K0 失败不再换引擎或影响其他音符。真实东京泰迪熊工程回归见 [K0 合成](wcsndm-k0.md)。

更新 268：修复 WCSNDM K0 往返循环拉伸的插值游标不回退，避免读到尾帧后冻结。原快照保留，构建副本应用 `k0-patches.json`；新增源时间与葛平实际音高回归，主/后端同步更新以失效旧结果。详见 [K0 合成](wcsndm-k0.md)。

更新 267：WCSNDM 新增显式 K0，将基础 UTAU resampler 调用转交用户提供的未改动 Moresampler 重实现快照；K1/K2/HF 和原生音高/连接组逻辑保留。K0 与同条件直接运行参考程序按 WAV/模型字节对照；必需后端同时进入 full/light。详见 [K0 合成](wcsndm-k0.md)。

更新 266：K1／K2／HF 连接组的音高、响度、片段包络及交叉形状共同决定声音/波形缓存；旧任务不发布为新结果。组内开放现有交叉手柄，默认交接不变，音量曲线不改变颤音音高。新增选中音符 WCSNDM FLAG 输入（g/Mo/ME/Mr/NA/Mt）；逐源应用后整组合成，独立于 UTAU FLAG。详见 [原生 WCSNDM FLAG](wcsndm-native-flags.md)。

更新 265：K1／K2／HF 支持显式虚拟连接组整组合成；复用原生组目标音高、源映射及单次贡献权重，先组装声学参数再统一合成。原录音切点保留分析上下文，真实空隙静音。入口仍为 `WcsNativeRenderer`／`AudioEngine`，回归扩充 `--smoke-wcs-native`；详见 [原生 WCSNDM](wcsndm-native.md)。

更新 264：原生 K1／K2／HF 复用现有音高线／时间映射／混音；`backend/WcsNativeRenderer` 通过独立协议调用配套引擎，`--smoke-wcs-native` 使用现有工程验证。范围和依赖见 [原生 WCSNDM](wcsndm-native.md)。

更新 263：`PianoRollNativeCrossfade.h` 直接读取音符命中矩形的纵向边界，交叉淡化显示随音符缩放并保持框内描边；声音和保存格式不变。

更新 262：原生重叠默认交叉淡化与下方波形右上角手柄。`NativeCrossfade.h` 解析真实音频窗口并统一增益，`ProjectModel::setNativeCrossfade` 负责持久事务，`PianoRollNativeCrossfade.h` 负责交互，`AudioEngine` 在混音阶段应用同一规则。旧作者淡化与整组合成保留。详见 [原生交叉手柄](native-crossfade-handles.md)，回归 `--smoke-native-crossfade-handle <目录>`。

更新 261：每轨保存调音视图的水平时间／垂直音高位置与横向／纵向缩放，切换轨道即时记忆并恢复，正式保存／另存为／恢复快照带入工程。依轨道 ID 隔离，跨工程同 ID 用文档会话身份拒绝旧回调；视图状态不进入音乐修订、撤销步骤或内容指纹。恢复使用新工程的画布，等待有效布局并同步上方时间位置，保留上方独立缩放。

入口：`MainTrackEditorView.cpp`、`ProjectData::trackEditorViews`／`ProjectModel::setTrackEditorView`、PianoRoll 的轨道焦点前后通知；回归 `tests/TrackEditorViewSmoke.cpp`／`--smoke-track-editor-view <目录>`。使用与兼容说明见 [轨道视图记忆](track-editor-view.md)。

更新 260：工程保存时记录当前轨道 ID，打开／恢复存档时恢复上次保存的轨道。普通保存与另存为共用 saveProjectTo，自动恢复在快照前捕获选择；新建清空记录，旧文件／失效 ID 回到原有默认轨道。轨道改名或重排不影响身份，项目之间独立。切换轨道不增加音乐修订、不占撤销、不触发音频同步，也不改变内容指纹。

入口：`ProjectData::lastActiveTrackId`、`ProjectModel::setLastActiveTrack/toValueTree/fromValueTree`、`MainComponent::saveProjectTo/loadProjectFile/timerCallback`。持久化回归复用 `--smoke-project-safety <目录>`，未保存保护回归使用 `--smoke-unsaved-project <目录>`。

更新 259：核查旧真实波形测试六项失败，修正四处边框颜色误判和一处不一致的合并测试数据；修复原生片段平移重复合成、连接合并片段的上方波形标识，以及虚拟组合并片段的上下波形坐标标识。音高上下文缓存采用片段相对时间，仍包含邻段音高依赖；只规范化缓存键，不改音高线和合成数值。

详见 [真实波形检查与修复](native-waveform-validation.md)。专项实现移到 `juce/src/tests/NativeRenderedWaveformSmoke.cpp`；命令仍为 `--smoke-native-rendered-waveform <输出目录> <nsf_hifigan模型目录>`。

更新 258：WCSNDM 新增独立 PK 内核，以 LF 声门模型重建声源相位，复用 K2 全部 FLAG 处理链；原 K1/K2 保持原输出。支持原有线性／分区参数与纯 PK 分量导出。公开版本保持编辑器 0.28、引擎 0.0803。用法、实现边界和测试见 [PK 模式](wcsndm-pk.md)。

更新 257：原生工具栏增加默认关闭的虚拟连接组。显式选中相邻／重叠音符后启用整组源数据合成，保留本地控制点→音高线→合成的编辑逻辑；已有稀疏共享线直接复用。NSF-HiFiGAN／WORLD 使用一份组目标；保存、关闭、解除和撤销复用 ProjectModel，组外原有合成链保持独立。

入口与边界：[虚拟连接组](native-virtual-groups.md)。`NativeVirtualConnectionPlan.h` 管理只读源时间／组权重；`NativeVirtualPitchLine.h` 复用本地音高权威；`AudioEngine` 组装 sourceAssembly，`RenderService` 调用 NSF/WORLD 一次整组解码。回归命令：`--smoke-native-virtual-groups <输出目录> <现有工程.hjpx> <nsf_hifigan模型目录>`。

更新 256：文件菜单的导入区域增加“导入社区 CSV（DiffSinger）…”直接入口；素材下拉／文件夹右键统一使用同一五语名称，全部调用已有 CSV 预览与发布流程。

更新 255：接通素材文件夹菜单／文件夹右键的社区 CSV 导入向导，复用 CommunityDatasetIO 只读预览与确认发布。原生素材发音总览增加“为当前录音生成日语注音…”按钮，复用现有 ASR/TIFA 主流程；未保存草稿不隐式丢弃或发布。CSV 发布期间阻止关闭／切换工程与冲突编辑，旧项目预览不得登记到新项目。

更新 254：公开版本 0.28；参考 dev 接入原生 ASR/TIFA 日语自动标注，三模式推理、人工修正、预览确认后追加独立 OTTO 变体。保持本地原生连接/合成体系。以后打包必读 docs/packaging.md 与 packaging/profiles.json，tools/package-windows-profiles.py 默认生成 full/light 两版；调音/发声关键模型均保留。

更新 253：启动或新建后未编辑的空工程不再触发未保存提示。hasUnsavedProject 先判断实际修订变化，再保护从未保存的非空工程；删除已有内容或修改工程参数仍提示，保存/取消流程不变。

更新 252：Melodyne 导入读取真实 anchorPoint，经原有源时间映射保存源域先行 P，并反投影目标域辅音 C。转换复用 nativeClipClock/nativeNoteSourceTiming，保留原有切割、音高与音频时钟；GUI/MCP 导入不覆盖原音频旁的标注。未移植 dev 的虚拟连接／自动滑音／辅音合并系统。

更新 251：五语全部改由 EXE 同目录 lang/translations.tsv 读取。简体中文保留本地 0.27，繁体／日／韩／英以 GitHub dev 905c132 为主并补齐本地词条。统一 I18n::text/uiText/pairText/message，设置增加打开／重载；构建与 Windows 打包同步外置目录。显示层补齐 DS、素材选择、高级包络、HAMOOD 和内置预设；工程数据／用户名称不翻译。详见 [外置翻译说明](translation-file.md)。

更新 250：退出/新建/打开统一调用 performWithUnsavedCheck。从未保存的空工程也提示；保存成功才继续，失败/取消保留工程，重复请求不叠加。检查和写盘前提交行内歌词与焦点输入框。

更新 249：公开版本按用户要求统一为 0.27。CMake 是程序与 EXE 版本的唯一入口，完整便携包及现行说明同步；历史记录保留生成时版本。WCSNDM 仍为 0.0803。

更新 248：跨音符颤音转音高标点时，从任一成员触发都会整体转换并同时关闭整组颤音层。转换读取既有共享基础曲线及全局颤音时钟，保留相位、淡入淡出与显式连接曲线，转换后可逐点编辑。

更新 247：跨音符颤音使用一套整段控制柄。选中任一成员即可调整整段参数、显示方式或关闭；拖动预览同步全部成员，起止及淡入淡出按完整时长计算。兼容更新 246 保存的共同时间基准，载入时统一旧参数副本。

更新 246：给多选音节添加颤音时，同轨、同音高且首尾相接的选中音节按一个完整音符计算长度、起振、淡入淡出和相位。音符及歌词不合并；未选音节、不同音高、真实间隔与重叠声部切断分组。

更新 245：原生标点右键曲线菜单依据共享音高线的实际控制点顺序判断上一段，支持稀疏初始化后分属不同音符的端点及跨音符移动的点；自然、直线、平滑、缓入、缓出、自定义贝塞尔均写入终点并复用显示/合成共享线。

更新 244：原生音高连线容纳不超过 2 ms 的片段正间隙，避免跨界控制点落入邻音后仍生成两条相互冲突的线。只改变音高连续性分组，实际音频间隙与音符时间不变；明显间隔及重叠声部继续隔离。

更新 243：原生普通音符工具下，先选中恰好两个首尾相接的音符，再拖两者共同边界，可在固定总长度内一长一短地拉伸。两端和前后未选音符不动，音频源时钟、音高及包络共同变形；两侧保留最小正时长。裁剪工具和单选边缘操作沿用原语义，Esc 取消本次联动。

更新 242：原生初始化音高线将选区内首尾相接且音高相同的连续段简化为首尾两个控制点；内部音符读取共享线，不再重建内部标点。单点与多选标点可跨越邻点和音符边界，按时间重新排序并保持拖动身份；保留时间轴零点及 MIDI 范围约束。保存重开仍保留稀疏控制点，恢复源音高/画笔改写会退出对应音符的稀疏状态。

更新 241：原生标点编辑先将连续音符的控制点按绝对时间排序，生成共享音高线，再由音符读取各自区间；跨录音边界的控制点也参与连接。显示与原生合成请求共用 SharedPitchLine，邻音控制变化会刷新受影响的音频/波形缓存。旧乱序、重时刻点仅在派生曲线中规范化，不自动改写工程文件。

更新 240：原生“响度”支持空白处框选及多选批量调整；拖动选中音符时保留选区，以相同 dB 增减全部选中且可见的原生音符，未选中音符不受影响。点击未选中音符改为单选，Shift/Ctrl 可追加；波形和 dB 同步预览，松开一次提交。

更新 239：按用户要求用“响度”替换原生工具栏的“拉伸”。上下拖动单个音符调节 note.gain，原始波形垂直幅度实时预览，松开一次提交；Esc/切换工具取消。沿用既有音符增益的渲染、撤销及存储。裁剪和普通音符边缘时间编辑保留。

更新 238：原生裁剪工具移动同一源中连续两字的共享边界，一侧缩短另一侧等量延长，录音时钟和完整区域保持；最外侧裁剪和拉伸按钮语义保留。

更新 237：原生拉伸不再给源音频之间的空白强留 10 ms。真正的空隙可填满，真实音频与音符保持最小时长和碰撞保护；连接素材两侧源映射同步闭合。

更新 236：原生录音删除有/无音高音符都切除真实源片段，上下显示和播放统一；时序删除同步移动保留的音频与音符。复用源时钟与裁剪，保留原文件及未选重叠音符。

更新 235：暂时移除钢琴卷帘中的齿音短竖线绘制（sibilantMarkers）；分析与工程数据保留。

更新 234：原生音符双击恢复初始化音高（拉直并吸附半音），仅无作者编辑且仍等于测量音高的音符可用；已调音/未知 F0/连接音高不覆盖，不再双击对齐时间网格。按 0.25 更新185 源码恢复 planNativeNoteMove 的比例源时钟与相邻音符刚性联动，取消原生编辑中的只拉元音限制。独立拉伸按钮同时控制上方整段、下方音符边缘，边缘优先于淡化/辅音手柄。

更新 233：原生模式工具栏在裁剪旁增加“拉伸”按钮。选择后拖动上方时间轴区域左右边缘，复用 resizeClip 等比例缩放整段音频、内部音符、音高及包络；裁剪按钮/默认时间线裁剪行为保留，按钮互斥，切到 UTAU/DS 自动退出。

更新 232：素材浏览器的手动登记、移除文件夹/录音记录随工程保存，非 DS 音源及原生录音仍由当前工程引用自动收集。旧全局素材记录不自动归属任何工程；切换文档清除搜索、展开、选择及旧异步结果，DS 模型和 DS 轨道来源不自动进入素材列表。

更新 231：DS 波形/音素显示读取当前上下文内全部已完成的历史渲染，切换选区、等待新推理或选择失败不再清掉其他已完成音符的显示。复用已有 DS 历史生命周期，不改变精确试听范围；同一音符由最新完成结果覆盖，工程/音源上下文变化继续失效。

更新 230：UTAU/DS 批量填词即使单选也只写入选区，原生素材的顺序填词保持原规则。`McpServer::resolveUtauRenderSelection` 统一 GUI/MCP 和无窗口渲染范围：显式空数组清空、缺省使用当前 GUI 选区，无窗口缺省为空；整工程需 `whole_project=true`。CVVC 的静音上下文保留邻接信息，但不因未选中的缺失别名触发警告或混合音源家族拒绝。

更新 229：DS 发音转换、音素查询、局部 pitch/实参和选区渲染统一在作用范围内转换歌词；无关乐句的错误读音不再阻塞当前操作，相邻中文词组及延音上下文仍保留。MCP 音素查询补传选区，失效目标不退回整轨。打开实参通道时检查当前选区，不再用其他音符已有实参跳过预测；弹窗期间暂缓保存后台派生实参，防止误判工程已变化。

更新 228：DS 音素时长预测与窗口使用同一选区。选中正常音符时，同轨其他位置的重叠不再误阻止打开；相邻正常音符仍作为预测上下文。选中真实重叠成员仍警告，无选择时保留整轨检查。

更新 227：同一次打开工程中，取消选择后按空格，DS 直接回放已完成的音频。历史模式不再合并曾选过的音符重做 DS 合成；失败/未完成选区不进入音频历史。多次完成的选区按音素发声范围累积，重叠覆盖而非叠加。正常选区合成及整轨导出仍走原渲染流程。

更新 226：DS 界面显示「响度包络」与已有「包络预设」。复用 amplitudeEnvelope 编辑/存储/渲染，默认空包络是平直 100%（0 dB），加点默认线性。包络在 DS 合成后施加，与 DS:ENE 能量分离，DS:DYN 偏移保持原有行为。入口只切换视图；实际编辑支持撤销与保存。

更新 225：DS 音符工具双击任意音符可编辑歌词，沿用行内输入、全选、取消／提交逻辑；原生 OTTO 不变。DS 合成和局部音高／实参生成按请求作用范围检查重叠，未选中的重叠块只分隔上下文，不再阻止正常选区。选中重叠块中的任意音符仍明确报错，整轨生成仍校验全轨。

更新 224：UTAU／DS 模式下，紫色算法下拉框右侧改为当前绑定的音源／模型文件夹名称，未绑定显示“未选择音源”；后面的选择音源按钮不再重复显示名称。悬停显示完整路径，UTAU 名称双击打开 OTO 的功能保留。原生模式仍显示轨道名。

更新 223：左上角统一为紫色高亮的算法／模式下拉框，提供 nsf-hifigan、WORLD、llsm2、普通／界／谋 UTAU 和 DiffSinger (DS)。右侧只显示轨道名，删除更新 222 的重复标题菜单和工具栏中原来的算法位置。选择时同时更新轨道类型及算法，整次切换可撤销；按选中模式显示原生、UTAU 或 DS 控件。

更新 222：点击编辑器左上角“模式 | 轨道名 ▾”打开轨道模式菜单，可将已有轨道在 HachiShifter、UTAU、DiffSinger 之间转换。统一模型事务设置轨道类型及对应算法，保留区域、音符、歌词、音高及表达编辑；不兼容的音源绑定清空，由用户选择对应模型。支持一次撤销及保存重开。

更新 221：UTAU 标点曲线采用点→连线→音符读取的顺序。连续自动过渡链先收集作者点和未编辑音符的默认锚点，再由 `UtauPointCurve` 连接为共享曲线；固定名义边界过渡不再覆盖作者点。UI 与合成继续共用宿主投影，显式连接图仍在其窗口内优先，原生／DiffSinger 路径不变。

UTAU 调音区由 `pitchLineBreaks` 按音符本体和实际控制点（无控制点时取轮廓）的范围截取投影样点。合成器为辅音和尾音预留的采样范围可以超出这里的绘制边界。休止、相邻滑音和显式越界点的显示范围见 `--smoke-host-pitch-projection`。

卷帘上的连接线只遮盖两端音符在连接区间内的线段。协议音符的投影已包含颤音；普通工具显示真实颤音线时直接使用投影音高。宿主音高回归同时检查独立声部与颤音的绘制像素。

更新 220：普通／界／谋 UTAU 的提前发声和交叉尾部同样使用整轨时间轴音高。`UtauPitchTimeline` 从更新 219 的 CVVC 适配提取为共同入口，按连续非休止链读取宿主投影，单音符选区和跨 Clip 渲染保留相邻音高上下文；后台工作线程保留该读取器。UTAU 作者曲线保留所有支持范围内的控制点，并细化非线性段到 0.1 音分插值误差，修复不足 5 ms 的转折被漏采样；DiffSinger／原生文件音高策略不变。

更新 219：CVVC 各音素按同一宿主时间轴读取音高，提前发声的 VC/CV 和延长的交叉尾部不再钳制到歌词所属音符的曲线端点。`CvvcPitchTimeline` 只组合已有 `projectTrackNotePitch` 结果，不重新生成音乐曲线或改变 OTO／辅音速度；间隙、休止和独立重叠音符分隔读取链。经典重采样器与 HiFisampler 共用，CVVC 合成缓存版本同步更新。

更新 218：普通／界／谋 UTAU 的初始响度包络统一为 5 ms 起音、35 ms 收尾的线性音量梯形；“柔起”等主动应用的预设仍保留对应效果。旧版六项预设继续通过“包络预设”下拉菜单调用。真实工程五次直线／曲线切换的实际混音、旧缓存失效、包络像素及保存重开通过回归。

更新 217：CVVC 行内填词不再写入整音符的 15 ms 柔起默认包络，初始响度由各音素的标准直线和一次交叉淡化确定。加载版本 0／1 工程或将手动轨道切换为 CVVC 时，识别并清除精确匹配的旧自动模板；非标准包络、UST 包络和高级包络保留。保存的 `cvvcEnvelopeVersion=2` 防止后续显式编辑重复迁移。交叉默认保持直线。

更新 216：从 UTAU 音符打开素材编辑时，按轨道普通／界／谋模式打开实际解析别名的 OTO 参数，不再送入原生 `otto.ini` 发音总览。每次直接编辑一个音素，原生录音的单音节偏好不变。选择音源库右侧的名称支持双击打开当前模式的音源库 OTO 编辑列表。

更新 215：UTAU 音符工具双击任意音符均进入歌词／别名编辑，不再限制空歌词。已有中文、带空格别名、休止符、未解析别名均可改；打开时回显并全选现有内容，Enter 提交、Esc 取消。原生 OTTO 和其他编辑工具不变。此行为替代更新 214 的“仅空歌词”限制。

更新 214：音符工具双击 UTAU 空歌词（含纯空白）音符恢复行内歌词输入，普通／界／谋模式、未选音源均可用。原生 OTTO 的双击对齐行为和其他工具保持不变。

更新 213：UTAU 编辑栏的“选择音源库…”右侧显示当前选中区域所属轨道绑定的音源文件夹名称，未绑定显示“未选择音源”，悬停显示完整路径。切换轨道或恢复工程时读取当前绑定，不使用全局默认值。

更新 212：轨道声像 `P` 数字支持单击输入 -1 到 1 的小数，-1 最左、0 居中、1 最右。Enter 应用、Esc 取消；每轨独立，支持撤销和工程保存，原声像滑杆保留。

更新 211：左侧轨道音量 dB 和区域增益数字支持单击输入。`DecibelGainDialog` 共用精确回显和严格数值校验，Enter 应用、Esc 取消，支持小数及 `-inf` 静音；空值、非数值和超范围输入不可应用。轨道上限沿用线性 2、区域上限沿用 4，有限负值最低 -120 dB。区域数字原拖动调节保留。

更新 210：左侧轨道名称栏支持拖动排序。5 像素阈值启动，显示插入线，松开提交一次撤销事务；边缘自动滚动，Esc 或横向移出面板取消。`ProjectModel::moveTrackBefore` 按稳定 ID 改变轨道向量顺序，轨道内容和工程序列化保持原有结构。

更新 209：UTAU 工具栏在发音器右侧提供“钢琴试听”，普通／界／谋轨道各自记住 `TrackData::utauPianoPreview`（默认 true），工程保存和撤销均保留。关闭仅静音空歌词及缺失样本的钢琴回退，正常样本合成不变；HiFisampler 同样生效，导出空歌词仍静音。状态参与渲染缓存身份。

更新 208：未选中音符时直接播放，`selectAllRenderedUtauNotes(project)` 将普通 UTAU 空歌词纳入钢琴预览范围，不再要求先框选以建立渲染历史。非空歌词合成继续使用已有历史；显式框选仍是精确试听范围，DiffSinger 家族验证和导出空歌词静音不变。播放入口专项见 `--smoke-piano-transport`，验证状态见更新记录。

更新 207：素材树右键菜单用鼠标屏幕坐标构造 1×1 锚点，修正误用双对角点矩形导致左上角错位。文件夹、工程音源及录音菜单提供“移除”，仅持久隐藏浏览项／取消手动登记，不删除磁盘文件、不解绑轨道；工程同步和搜索遵守隐藏记录，显式重新导入文件夹恢复其中录音。

更新 206：UTAU 空歌词在已加载音源时同样播放内置钢琴预览，显式休止仍静音；导出准备阶段将空歌词保持静音。`syncProject(..., forExport)` 区分预览／导出，空歌词片段缓存身份包含用途，GUI／MCP 导出结束恢复预览；HiFisampler 共用同一个钢琴音生成器。专项 `--smoke-empty-lyric-piano` 覆盖实际播放混音、WAV 导出和重复切换。

更新 205：移除 UTAU 模式切换和应用偏好时的默认音源自动绑定。未手动选音源的轨道保持空，历史 `algorithm.utauVoicebank` 仅作为显式选择目录时的初始位置。工程已有音源引用继续恢复，不清除作者绑定。钢琴预览仍是渲染器自动行为，空歌词在无音源时预览、有音源时休止；未解析的非空别名按原规则回退。

更新 204：恢复 UTAU 工具栏“选择音源库…”按钮，位于强制连接右侧；普通／界／谋三种模式共用原文件夹选择和轨道绑定入口。两按钮作为同组换行，窄窗口也保持相邻；悬停显示当前音源路径。

更新 203：左侧旋律音轨头右键增加“导入 MIDI…”，选择文件后确认一条 MIDI 轨道，在打开菜单时的播放线位置新增区域。保留已有音符、音源、引擎和工程速度；MIDI 开头空白保留，节拍从插入点按工程速度图换算，SMPTE 文件保留秒时间。原新建音轨导入入口保留。

更新 202：区域右键“拆分”按打开菜单时红色播放线的位置执行，不再按鼠标横坐标。菜单可用性与实际拆分使用同一捕获时间；红线不在可拆分范围内时禁用。

更新 201：区域右键菜单增加带勾选状态的“静音”，仅切换被点击片段，复用 `ProjectModel::setClipMuted`，与原 M 按钮、播放、撤销及工程保存共用状态。

更新 200：区域右键“编辑…”提供原长度字段及整轨输出引擎选择，原外部引擎菜单保留。重采样器配置沿用现有面板，先编辑草稿，主窗口应用时经验证写入；长度继续只改变可编辑范围。

更新 199：原生单音节详情允许直接拖两端紫线，重合标记时外边界优先命中并置顶绘制；显式保存到 OTTO 后重开保持范围。原生多音节详情始终锁定外边界，不再按当前行数临时解锁。

更新 198：单音节音素控件和提示文字补齐 I18n 翻译；仅原生标注总览／详情显示，三种 UTAU 视图均隐藏，录音偏好保持。

更新 197：共用素材编辑器顶栏提供每录音独立记忆的“单音节音素”，勾选跳过总览，取消恢复总览；已标注录音仅切换视图，不合并发音。未标注录音显式勾选后建立单发音草稿，保存仍经原 OTTO 会话和预检。偏好保存于应用设置而非源标注。

更新 196：音符右键“编辑素材标注…”定位后停留在原生发音总览，直接提供起止范围编辑；已有详情窗口也返回总览并选择新目标。内部元音字段未改动时不做重新命名校验，保留默认占位名。

更新 195：从原生音符右键进入素材标注会自动定位到原录音发音区域；已有标注 ID 优先，旧工程未绑定 ID 时使用实际源时间映射在当前标注版本中定位唯一发音。无法唯一匹配时显示原音频选区，保持草稿、工程和 OTTO 不被自动改写；复用窗口也会跟随新的右键目标。

更新 194：原生音符右键的“编辑素材标注…”直接复用素材管理器原生编辑器。菜单携带被点击音符的 ID，经现有源录音解析保留合并片段归属及标注版本／发音身份；普通未标注录音同样支持，无需先在素材树中查找。

更新 193：外部录音导入后自动打开素材管理器，并以“工程素材”显示实际引用的录音，可右键“编辑素材标注…”直接使用原生编辑器。`AssetManagerComponent::setProjectVoicebanks` 同时同步音源和工程录音（含嵌套合并 parts），引用不变时不重建列表。未登记的父目录仅显示实际引用文件，不扫描其他录音、不复制 PCM、不自动创建 OTTO 或写入全局登记；已有素材根复用。列表从工程源引用恢复，删除／撤销／重新打开自动同步。标注仅在用户保存时通过既有 `MaterialAnnotationSession` 写入 `otto.ini`。

更新 191：区域右键“编辑长度…”仅调整可编辑外框末端，音符位置／时长、曲线及录音时钟不变。主入口 `ProjectModel::setClipEditableLength`，与 `resizeClip` 拉伸、`trimClip` 裁剪区分。缩短时保留区域外内容，保存重开不裁掉显式音频窗口，可再次延长恢复范围。专项 `--smoke-clip-length`。

**Active implementation (2026-10-20):** Native annotations are moving from per-audio HJM CSV writes to compact folder-level `otto.ini`. Read [implementation status](native-material-implementation.md) and [format specification](otto-format.md) before changing material loading, source-update or asset insertion paths. Version stays 0.25. Legacy sections below describe historical behavior and are not authority for new annotation writes. The complete approved consolidation is not finished yet.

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

更新 176：高级包络混合模式的节点在点击／拖动并松开后保持选中高亮，Delete／Backspace 调用既有 deleteKnot 删除该节点；音头、音尾、原生音频及 CVVC 音素共用。选择与拖动状态分离，点击其他位置／面板控件、失焦、切换形状／预览、替换草稿时清除选择。连按 Delete 不继续删除其他节点，首尾边界点和贝塞尔控制柄沿用原有规则。删除只改草稿，应用时走原有提交入口，关闭不应用则不改工程。

更新 175：响度包络和线性 FLAG 包络沿用音高标点的持久选择；点击或拖动后松开仍高亮，Delete／Backspace 删除所选标点，继续按键不会转而删除整音符。统一 PointSelection 记录类型、音符、点序号、CVVC 分片及 FLAG 键；点击其他位置、切换工具／FLAG／选区、失焦时清除。右键删除与快捷键共用 deleteEnvelopePoint，响度沿用已有选区／粘连组映射，FLAG 只改当前参数，CVVC 只改对应音素的对应包络；保留原来的响度／CVVC 两端与 FLAG 最后一个点。普通响度及 FLAG 纯点击不再提交工程编辑。

更新 174：音高标点的选中状态独立于拖动状态；点击并松开或拖动后松开，标点继续高亮，Delete／Backspace 优先删除该点。点击其他位置、切换工具／轨道／片段、失去键盘焦点或重新选择音符时清除。删除使用与标点右键菜单相同的 deletePitchAnchor 入口，沿用端点保留和 DiffSinger 隐藏采样整理规则；通过既有 setNotePitchCurve 提交，支持撤销、重做及工程保存。删除完成或版本过期后保留按键消费状态直到下一次选择，防止连续 Delete 误删整音符。选择本身不改工程、不触发合成。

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

2026-10-13 增补：[实际功能主入口、数据流与架构审计](AI_INTERFACE_ARCHITECTURE.md) 按业务能力对应权威接口，记录重复快照、音频回调、大锁、缓存键、请求采样和 MCP 草稿问题及最小改造顺序；[接口声明清单](AI_API_REFERENCE.md) 列出核心公开方法、MCP 和启动参数。此次为静态核对，不代表性能优化已经实施；下面更新 148 的行为记录继续有效。

更新日期：2026-10-15。实现基线：公开版本 **0.25**、内部更新 **176**、外置 WCSNDM **0.0803**。本指南覆盖当前整合版的界面、工程数据、音频编辑、UTAU、HiFisampler、DiffSinger、分析、和声、MCP、构建与验证。

更新 163：单独选中 CVVC 音素后，“高级包络”不再被提前返回拦截。PianoRollComponent::selectedCvvcEnvelope 提供当前音素的范围与曲线；MainComponent 复用 AdvancedEnvelopePanel 的整段编辑界面，应用仍统一调用 setCvvcEnvelope，仅提交该角色。包络点可保存可选贝塞尔控制柄，cvvcEnvelopeValue 与两个 UTAU 渲染器共用同一插值，曲线加入混音缓存键。打开／未改动应用不写工程；草稿应用、试听、修订保护、保存和撤销保留。恢复默认使用该音素标准梯形。

更新 162：修复旧 CVVC 工程保存的整音符默认分贝包络继续叠乘，造成句首弯曲起音和收尾弯曲淡出。ProjectModel::fromValueTree 仅对缺少 cvvcEnvelopeVersion、无高级包络及 UST 原始段的中文 CVVC 音符，识别四点 0 dB 平台、5/15 ms 起音、35 ms 收尾的历史默认形状，恢复为各音素独立标准梯形。新工程保存 cvvcEnvelopeVersion=1；现代显式曲线、非标准时长／音量、线性手绘和非 CVVC 曲线保持。音频与拼字混音缓存版本同步更新。真实“CVVC测试”工程专项覆盖修复前失败、保存重开、首尾像素位置、两种交叉方式逐采样增益及 HiFiSampler／WCSNDM 合成。

更新 161：CVVC 默认梯形与“标准”预设统一使用 standardCvvcEnvelope 的 5 ms／35 ms 线性幅度规则。自动混音 useStandardUtauEnvelope 在重叠边缘接管标准淡入／淡出，避免手动默认梯形与自动层重复相乘产生转折；保留非标准手动曲线。发音器菜单新增“默认交叉方式→直线／曲线”，TrackData::cvvcCurveCrossfade 随工程保存、撤销，并参与声音与混音元数据缓存键。曲线为互补 smoothstep，两端斜率为零；传统 UTAU 与 HiFiSampler 共享增益描述。replacesStandardEnvelope 标记让上下包络显示使用同一实际增益。整音符 CVVC 预设按音素批量提交 setCvvcEnvelopes，原单片接口委托此入口，一次撤销。

更新 160：CVVC 音符上方增加 VC／CV／尾音可点击标签，复用父音符 ID 加 envelopePart 的选区，不生成独立假音符。选中音素时响度预设只提交 setCvvcEnvelope，响度／FLAG 面板仅保留当前音素的编辑曲线和控制点，其他音素淡显实际曲线；点击主体或显式整音符选择恢复整音符操作。上方包络改为逐音素绘制实际自动混音增益，移除父音符包络的重复外形。音素选择时高级包络入口聚焦分片响度编辑，整音符 OTO 设置需点击主体。选择不写工程；曲线复用既有保存、撤销和渲染入口。

更新 159：`mixNsfUtauNotes` 的自动淡出完成后保持零增益，消除前一 VC/CV 在交叉区后恢复音量的错误；负 OTO 重叠按间隔提前结束前音并使用 3 ms 去爆音，长正重叠按相邻音符时序为前音补足尾部。`UtauMixEnvelope` 的显示元数据与实际混音使用同一持久淡出规则；手动包络仍先应用再乘自动层。HiFiSampler 音频缓存与 CVVC 混音元数据版本更新。专项 `--smoke-hifisampler-envelope <输出目录> [工程] [模型] [重采样器]` 覆盖多音重叠、短后音、零／负重叠及用户工程只读合成；现有 CVVC 专项增加真实模型淡出保持及跨节拍长重叠。

更新 158：CVVC 音头手柄按已解析的 VC／CV／收尾 OTO 与相邻音符时长构造纯时序求值器，通过二分反求整数辅音速度；拖动过程不读文件、不跑发音器或声码器。`cvvcTransitionDuration` 统一 VC 提前量规则，`scaledUtauPreutterance` 统一源时长封顶和固定辅音区缩放，移除 CVVC 独有的 0–200 限制；松手等待后台布局时保留已提交的预览音头位置。旧拼字与音频派生缓存按时序规则版本失效。`tests/CvvcConsonantDragSmoke.h` 随中文 CVVC 专项验证负值、快速辅音、饱和上限、实际渲染、撤销及松手前后位置。

更新 157：`NoteData::cvvcPhonemeCache` 保存经哈希校验的派生拼字布局；`backend/CvvcPhonemeCache.h` 负责有界 JSON 读写。`ProjectModel::rememberCvvcPhonemes` 静默存储、不增加 revision／undo；工程和恢复文件序列化包含缓存，内容指纹与音频缓存键不包含。`PianoRollComponent::requestCvvcLayouts` 只在后台调用现有发音器补缺，`rebuildUtauSoundSpans` 优先恢复已保存布局，再接收有效渲染元数据。“显示→拼字信息”对应偏好 `ui.showPhonemeInfo`，开启后所有音符显示实际音素别名，关闭后仅选中项。验证见 `--smoke-cvvc-layout-cache <测试音源> <输出目录>`、`--smoke-chinese-cvvc`、`--smoke-view-menu`。

更新 156：“自动交叉淡化”全模式按钮 → `PianoRollComponent::crossfadeSelectedNotes` 从现有发声布局收集未乘自动混音的曲线 → `ProjectModel::crossfadeNotes` 按重叠区统一写入普通响度／CVVC 分片响度。只选同轨两个前后重叠音符，一次撤销，修订号校验，无重叠不移动音符，重复执行不累积衰减。原有基准音量和 OTO 自动混音层保持生效。验证入口 `--smoke-auto-crossfade` 和 `--smoke-chinese-cvvc`，详见更新记录 156。

更新 155：`backend::standardCvvcEnvelope` 统一生成各 CV／VC／收尾的默认四点直线梯形（5 ms 起音、35 ms 释放，短片段用三等分避免点序倒置）。`planChineseCvvc` 与 `PianoRollCvvcEnvelope.h` 复用该函数；仅在无手动父包络、无分片响度覆盖时使用。已有手动曲线及导入曲线保留，默认值不写回工程。`cvvcDefaultEnvelopeGain` 传递默认包络的基准音量，防止调节音量后被误判为手工平直曲线；CVVC 渲染键升级至 v3。

更新 154：`backend/UtauMixEnvelope.h` 保存渲染器实际使用的采样级自动淡化窗口，传统 UTAU 与 HiFisampler 混音、CVVC 响度可视化共享增益计算。`noteMixEnvelope` 经发音器折回 `UtauPhonemeSpan::mixEnvelope`，只读数据不写工程；实线显示手动包络乘自动淡化，虚线／圆点保留编辑值，VC／CV／收尾用不同颜色，交叉区着色。HiFisampler CVVC 波形回调移到已确定自动混音增益之后，避免预览缺少淡化。`utauPhonemeMixContextHash` 防止邻音时序或引擎变化后继续显示过期交叉曲线；包络／FLAG 编辑保留布局和有效淡化。

更新 153：标准中文 CVVC 的 VC、CV／VCV、收尾具有独立响度／FLAG 曲线。`NoteData::cvvcEnvelopes` 按稳定角色与参数存储归一化曲线，`ProjectModel::setCvvcEnvelope` 负责修订校验和一次撤销提交；`backend/CvvcEnvelope.h` 提供共用类型及持久化。`planChineseCvvc` 将曲线映射到实际生成片段，两个输出后端共用。`PianoRollCvvcEnvelope.h` 是同一钢琴卷帘的片段绘制和鼠标实现，不创建假音符 ID 或另一份工程；`UtauNoteWaveform::phonemeLayoutHash` 让包络修改期间保留有效布局。分片继承原曲线，只有编辑过的角色产生覆盖。具体使用和边界见 [chinese-cvvc.md](chinese-cvvc.md)。

更新 152：标准 UTAU 的拉伸算法下方增加发音器按钮，`phonemizerMenu` 是按钮与右键菜单的共同菜单定义，选择仍走 `outputEngineItemChosen`／`setTrackChineseCvvc`。中文 CVVC 扩展 `ChineseCvvcRules::aliases`，统一生成配置指定的 CV、VC、VCV、句首、收尾候选，真实 OTO 决定是否可用；支持分隔符、代表元音、旧式 ENDTYPE 与逐音节 PRIORITY。不要在界面复制发音器状态，不按录音表品牌增加平行算法。完整范围见 [chinese-cvvc.md](chinese-cvvc.md)。

更新 151：素材管理器导入音源直接复用 `AssetManagerComponent::registerFolder`，只登记目录并枚举成员；编辑／渲染按需读 OTO。不再使用只为统计而逐 WAV 重读 OTO 的 `SampleSettings::importVoicebank`；该旧接口仅保留在独立 MCP 库存命令／历史测试中，不应接回 GUI。导入完成提示改为真实音频数量，不声称生成 HJM。`--smoke-voicebank-import 输出目录 音源目录` 验证同一登记入口耗时、去重、持久化及不构建音源索引。

中文 CVVC 的 `ChineseCvvcRules::spellingVariants/lookup` 和 `planChineseCvvc` 在本音源定义及真实 OTO 的约束下兼容 nve/nue、lve/lue 与 ü 输入，精确别名及显式 REPLACE 优先。不得强制合并各录音方案的元辅音标记；兼容边界、公开样本来源和测试记录见 [chinese-cvvc.md](chinese-cvvc.md)。

更新 150：手动选择与默认音源通过 `MainComponent::selectVoicebank` 绑定。普通 UTAU 不调用整库 `SampleSettings::importVoicebank`，仅更新轨道和默认目录，OTO 仍按需使用后台索引；选择状态栏只显示名称。真实音源回归：`--smoke-voicebank-selection 输出目录 音源目录`，包含消息线程响应、撤销重做、重复选择与轨道隔离；不写音源。

更新 148：素材管理器音频项改为 24 像素单行，只显示一次相对文件名；音源文件夹保持 40 像素名称／路径双行。`TreeRow` 缓存每行位置和高度，绘制、命中与滚动范围统一使用这些坐标，保持展开／收起、拖拽及参数编辑行为。

更新 147：素材管理器改为全宽可折叠文件列表；音源左侧箭头展开／收起，双击文件夹名称也可切换。展开后列出包含子目录在内的音频文件，显示文件名和相对路径；单击选中、拖拽使用素材、双击编辑参数。多个文件夹可同时展开，滚轮与纵向滚动条浏览长音源库。`AssetManagerComponent` 缓存已展开成员，绘制只遍历可见行；工程更新保留现存文件夹展开状态，换工程清除失效引用。扩展 `tests/ProjectVoicebankAssetsSmoke.h` 验证窄面板点击、展开／收起、子目录、滚动末尾和工程切换。

更新 146：素材管理器自动列出当前工程轨道使用的 UTAU 音源文件夹，置顶并标记“工程音源”。`AssetManagerComponent::setProjectVoicebanks` 读取工程快照，按路径去重；`MainComponent` 在面板打开和工程变更通知时同步。包含 UTAU／HiFisampler／原生 NSF 的音源库合成轨道，排除伴奏、非 U 录音和 DiffSinger。工程引用不写全局 `assets.materialFolders`，也不复制音源或生成 HJM；手动登记过的同路径素材保留。新建／打开工程、切换音源和移除最后一个使用轨道时自动更新，缺失路径仍显示并提示重新定位。使用中的工程音源不可直接从面板移除，应在轨道上变更音源。列表不变时不重新扫描成员，其他文件夹变化保留当前选中素材。验证入口：`--smoke-project-voicebank-assets 输出目录`，另运行既有 `--smoke-asset-manager` 回归。

先读本页确定功能归属，再用 [逐文件索引](AI_SOURCE_INDEX.md) 找到实际源文件和命令分支。历史变更在 [updates.md](updates.md)。不要将历史评估中的“待实现”直接当成当前缺失项，也不要把一个测试文件存在等同于测试已通过。

更新 144：非 U NSF 拉伸菜单新增“WCSNDM 非循环拉伸”，`StretchAlgorithm::wcsNonLoop` 追加为值 6（菜单 ID 7，工程／MCP 键 `wcsndm-nonloop`）。`backend/WcsNonLoopFeatures.*` 对源 PCM 和源 F0 作 LLSM layer-1 分析，按既有单调时间映射插值 Rd、声道 dB 包络、噪声 PSD 与残差；在采样后的目标 F0 上重建谐波功率谱，再生成物理 Mel，交给已有 NSF ONNX。它不是给旧 Mel 拉伸换名，也不先合成一遍 PCM。没有新增 OTO／C-V 识别、固定辅音头或发音时长保护；普通整段均匀拉长会同时拉长声学变化，手动分段、裁剪和源跳跃仍遵循项目时钟。源零 F0 不插值成有声，原有谐波／噪声保护、音高突变平滑、响度、颤音及原音直通继续有效。

源参数分析使用 256 帧核心、两侧 16 帧上下文，块间和输出帧检查取消；同一源 PCM／F0／模型特征配置的参数保存于 64 MiB、最多 4 项缓存，目标音高改动可复用，程序退出时清空。超过 24000 源或目标模型帧显式报错，不替换用户选择的算法。物理 Mel 按原素材 STFT 标定电平，不将每次拉伸输出强行对齐固定响度。此路径在 C++ 内运行，不启动外置 WCSNDM EXE／Python daemon，不添加模型。专项命令 `--smoke-wcs-nonloop 输出目录 NSF模型目录 [真实录音]`；菜单、撤销、保存及单段／整句路由验证加入 `--smoke-nsf-picker`。

## 先确定目录和版本

| 位置 | 当前用途 |
| --- | --- |
| 本仓库根目录 | `.`，当前维护的整合版源码 |
| `juce/src/` | 自有 C++ 编辑器、工程模型、音频引擎、后端适配和原生测试 |
| `juce/engines/diffsinger/` | DiffSinger 的 Python 推理桥、后台运行时、发音和参数处理 |
| `juce/tests/` | Python 集成、音频、MCP 和真实模型测试 |
| `tools/` | 回归、模型准备、打包和开发辅助脚本；部分是历史快照脚本 |
| `tools/hamood_audio/` | 和声分析工作进程、伴奏分析、KARA2 与具体歌曲验证脚本 |
| `models/` | 本地模型资源，不保证包含在源码归档中 |
| `juce/third_party/`、`third_party/` | 算法依赖与来源许可；不是所有同名外部项目的完整源码 |
| `build-integrated/`、`.deps/` | 本地构建产物与依赖缓存，不作为业务源码修改入口 |
| `test-output/`、`integration-tests/` | 测试产物、报告、截图、音频与夹具；不要当作正式源素材 |
| `../HachiShifter-整合版-0.25-DiffSinger/` | 现用便携配布，EXE、运行库、模型、说明和构建信息 |
| `../HachiShifter-github-0.2.3-20261006/` | 曾用于团队仓库发布的独立工作副本；目录名不等于当前内容版本 |

当前用户要求保持公开版本 0.25，普通修复只增加文档内部更新号。版本约束见 [AGENTS.md](../AGENTS.md)。旧目录中的 0.2.3 名称、旧打包脚本默认值、旧日志不应驱动当前版本回退。

团队发布目标曾明确为 `openhachimi/HachiShifter` 的 `next`，不是用户个人 fork。每次发布仍需核对实际工作树、远端、分支与本次授权；本指南不是自动推送、删分支或发布的授权。

## 总体结构与调用方向

```text
Main.cpp                         程序启动和窗口生命周期
cli/                             命令分派、离线工具与服务
  MainComponent                  界面组合、菜单、工具选择、设置和任务协调
    Timeline / TrackList         上方轨道与区域
    PianoRoll                    下方音符、音高、包络、FLAG 和拖动预览
    ProjectModel                 正式编辑、撤销、快照、保存、加载
    AudioEngine                  渲染请求、缓存、试听、混音、波形、导出
      AnalysisService            GAME / FCPE / native-hq 原音分析
      RenderService              排队、取消、后端路由
        Native renderers         WORLD / LLSM2 / NSF 等录音调音
        UtauRenderer             OTO、传统重采样器、内置 HiFisampler
        DiffSingerRenderer       C++ 请求与 Python 后台进程桥
          diffsinger/*.py         音素、时长、pitch、variance、声学、声码器

MCP headless -> McpServer -> 独立 ProjectModel 与 AudioEngine
MCP live -> LiveMcpBridge -> MainComponentMcp -> 当前窗口真实工程
```

编辑通常走“鼠标或命令 → 预览草稿 → ProjectModel 一次提交 → change listener → AudioEngine 同步”。预览不得反复写入正式工程。新增声音相关字段一般要同时核对：数据结构、保存加载、复制粘贴、撤销、渲染请求、缓存键与波形失效。

更新 138：非 U NSF 的“谐波/噪声分离”按轨道控制 `TrackData::nsfNoiseProtection`，默认 true；旧工程缺字段也为 true，以延续更新 131 的声音。开启时只对 HN-SEP 分出的谐波变调，源噪声按源时间映射混回，明确清音恢复原 PCM；关闭时跳过这三项，对完整素材进入声码器。缺少 HN-SEP 模型时开启只提供明确清音保护。该值参与保存、撤销、单段／整句请求、音频与波形缓存，以及 MCP `nsf_noise_protection`。UTAU 不使用这个轨道开关，未编辑原音在两种状态下都保持 PCM 直通。

更新 139：非 U 参数栏“响度包络”旁增加普通按钮“颤音”，只有当前选中有效原生音符时可用，复用原有右键颤音对话框、预设及可拖动范围／深度／周期控制。支持多选，默认导入仍不开启。非 U 对话框增加实际音高线显示复选框，新颤音默认勾选；参数和显示作为同一次撤销写入 `setNotesVibrato(..., optionalRealLine)`，拖动等旧调用不覆盖显示选择。音高基线、源 F0、时间与响度不被覆写；单段和共享曲线／整句请求已在密集目标 MIDI 上叠加一次 `vibratoCentsAt`，保留零 F0 掩码。保护开启时清辅音沿用源波形保护。关闭颤音恢复基线，原音无其他编辑时恢复 PCM 直通。测试入口 `--smoke-native-vibrato 输出目录` 和 `--smoke-native-vibrato-render 输出目录 NSF模型目录`。

`RenderService` 非 U 请求独立传入 `NsfHifiganRenderer::render` 的新增末尾 `incrementalNativeRender=true`；即使关闭噪声保护，更新 137 的局部核心复用仍有效。直接旧调用的默认值为 false，原 `protectNativeNoise=true` 也保留核心复用；UTAU 默认两者均 false，维持旧推理块。该开关与 `nsfSmoothPitchTransitions` 相互独立，界面提示不能再写“清辅音保护始终有效”。验证 `--smoke-native-noise-option 输出目录 NSF模型目录`、扩展 `--smoke-nsf-picker`，分别检查实际声音／映射／PCM／缓存，以及界面／工程／撤销／旧工程。

更新 134：`TrackData::nsfSmoothPitchTransitions` 默认 true，在非 U NSF 的“音高突变平滑”复选框中按轨道编辑。`Mld5FileRenderRequest` 单段／整句传递到 `NsfHifiganRenderer::render` 末尾 `smoothPitchTransitions` 参数；false 时 `conditionNsfPitchTransitions` 不改写采样后的 F0，并取消邻音上下文 F0 过渡。清音保护和幅度去脉冲／边缘保护是独立处理，不随此开关关闭。字段需参与工程保存、撤销、音频／波形缓存及 MCP `nsf_smooth_pitch_transitions`。UTAU 默认调用仍为 true。验证入口 `--smoke-nsf-pitch-transitions` 和 `--smoke-nsf-picker`。

更新 133：非 U 手工曲线通过 `nativePitchHandlesPlaced` 区分实际控制点与初次拉直／旧工程的默认边界点。`setNotePitchCurve`（含拖动预览）使用真实点，`nativeSharedPitchLines` 在实际相邻端点之间连接，不得刷新后在音频边界补点。此字段需要持久化和参与缓存；再次拉直重置为初始 1 ms 过渡。原生点的水平拖动以同线相邻控制点排序约束，不能以音符起止为硬边界。`--smoke-native-linked-pitch` 检查首尾往返拖动、不增点、曲线与渲染一致、撤销及保存重开。

更新 132：`PianoRollComponent::mouseDoubleClick` 的非 U 拉直／标准半音吸附只允许 `Tool::note`；`Tool::points` 对原生及 UTAU 曲线均使用加点路径，沿共享曲线判定时间归属，禁止抢先批量拉直。真实事件回归见 `--smoke-flatten-pitch-line` 的 `NativeBatchFlattenSmoke.h`。

更新 131：`SourceVoicing.h` 独立于 FCPE bin confidence，结合归一化自相关、高频能量与频谱平坦度判断明确非周期区域；FCPE 导入清音掩码保留到源曲线。`AudioEngine::mergedRequestFor` 不再沿用清音前的 F0。`NsfHifiganRenderer::render` 末尾参数 `protectNativeNoise` 只由非 U `RenderService` 开启：默认模型有 HN-SEP 时仅谐波经过变调，源噪声按同一分段时钟混回，明确清音插值回原 PCM；缺失 HN-SEP 时保留独立清音保护。原生清音帧不得被 F0 防爆音逻辑重新发声；神经直流／孤立脉冲修复必须先于源噪声和清音 PCM 混回，最终仅做边缘渐变。未编辑 PCM 直通、UTAU FLAG 合成不变。旧工程不必重做调音即可获得渲染保护，更新原始音高显示需重新分析源音。专项命令 `--smoke-native-noise <输出目录> <nsf模型目录> <原始录音>`。

更新 130：非 U NSF 增加 `StretchAlgorithm::hifiShifterMel`（值 5，菜单 ID 6，持久化／MCP 键 `hifishifter-mel`）。`NsfHifiganRenderer.cpp::stretchHiFiShifterMel` 使用上游 HiFiShifter 的目标帧数取整与首尾对齐线性插值规则；`alignHiFiShifterTail` 按两 Hop 尾部渐弱对齐实际样本数。多段编辑保留源时间映射。它只对齐拉伸方法，继续使用本地 F0 防爆音、模型上下文及分块。真实模型与数值验证入口 `--smoke-hifishifter-mel <输出目录> <模型目录>`，GUI 持久化检查并入 `--smoke-nsf-picker`。

更新 129：独立原生音高在同一素材／显式粘连组内精确相邻时，用交界两侧各 0.5 ms 的端点和 1 ms 直线过渡连接，音符内部仍是独立插值分段。`SharedPitchLine` 按主体—短桥—主体分段，`nativeBoundaryAnchors` 为编辑器提供与实际曲线一致的边界标点；不跨空隙、重叠或其他穿越交界的声部建立连接，极短音符缩短窗口。恢复整组原始 F0 不创建额外过渡；响度分组不变。

更新 128：非 U 双击拉直／批量拉直将每个目标音符标记为 `nativeIndependentPitch`，分别吸附标准音高并关闭自动过渡和颤音。共享音高分组在这些音符处断开，显示、单素材渲染和整句渲染均不可重新跨段插值；后续编辑某段也不能牵动邻段。响度包络分组使用 `sharedPitchLines` 的 `nativeEnvelopeGrouping` 模式忽略音高独立标记，保持原有响度、时间粘连和源映射。标记随工程保存、撤销及音符复制保留，参与渲染／波形缓存键。未拉直的粘连片段仍共享原有音高。

## 工程数据与时间坐标

核心类型定义在 [ProjectModel.h](../juce/src/ProjectModel.h)，主要实现位于 [ProjectModel.cpp](../juce/src/ProjectModel.cpp)。

| 类型或字段 | 职责与容易混淆的地方 |
| --- | --- |
| `ProjectData` | 全部轨道、曲速／拍号等工程信息、原生连接关系；工程快照的顶层 |
| `TrackData` | 区域列表、调音算法、伴奏／创作状态、音源、输出引擎覆盖、重叠开关及轨道混音参数 |
| `nativeNsfAudio` | 明确选择原生 NSF 后置为 true 并保存，避免记住的 UTAU 音源路径把模式重新判定为旧版 NSF＋OTO；旧数据缺省为 false，保留兼容迁移 |
| `ClipData` | 时间轴区域位置和长度、原文件、源截取、音频有效窗口、时间映射、子区域、音符与区域增益 |
| `NoteData` | 音符位置、长度、歌词、MIDI 中心、原始 F0、目标音高控制、包络、颤音、OTO、分段、FLAG、DS 状态 |
| `PitchPoint` | 密集原始相对音分、去颤音曲线、有声状态以及可选的手动目标 |
| `PitchCurveEditPoint` | 稀疏目标 MIDI 控制点及其连接形状／贝塞尔参数，不能当成原始 F0 |
| `sourceOffsetSeconds` / `sourceDurationSeconds` | 实际源文件读取范围，与目标时间轴长度不同 |
| `sourceTimeMap` | 目标局部时间到源局部时间的映射；拉伸、裁剪、波形和音高应使用同一映射 |
| `audioStartSeconds` / `audioDurationSeconds` | 区域内实际有音频的窗口，可区别于区域外框 |
| `parts` / `clipPartId` | 组合区域的子素材；父层音符列表通过 ID 指向对应子素材 |
| `nativeSourceStartSeconds` / `nativeSourceEndSeconds` | 音符对应的真实源区间，分离和裁剪后要重新绑定 |
| `nativeConnections`、连接标记、`nativeAudioLinked` | 显式音符连接、兼容标记与多素材组合关系，不能只清除一个标记就假定完全独立 |

时间轴音符位置通常是 `clip.startSeconds + note.startSeconds`。音高点、音符包络等一般使用音符内秒数；子区域和 `forView` 展开有专门转换。先检查 [ClipParts.h](../juce/src/ClipParts.h) 的 `expandedClipParts` / `expandProjectClipParts`，不要给已展开的坐标重复加父层偏移或重复乘父层增益。

`ProjectModel` 管理操作原子性、修订号与撤销历史；`ProjectFileIO.h` 负责保存时的临时文件、写后读回、完整性验证、文件替换与备份保护；`ProjectRecovery.h` 负责异步自动恢复快照和进程间租约。`.hjpx` 是 JUCE ValueTree 二进制工程，不是可以随意文本替换的 JSON。`.hjm` 是素材注释侧文件，读写与素材设置相关逻辑还要查 `SampleSettings` 和模型导入路径。

## 界面和交互

更新 143：无 F0 区间仅对明确人为目标显示圆点线（2.2 px 圆点、6 px 间隔），与“气声虚线”的短划线区分；未编辑源曲线及原始参考继续留空。`nativeAuthoredPitchDisplayRanges` 使用真实控制点范围／逐帧手动目标范围，`PianoRollComponent` 按共享曲线合并、缓存并对拖动失效；`strokeNativeAuthoredPitchDots` 沿完整曲线取圆点，保留相位，跳过屏外点。标点可伸出音频范围，手绘／直线预览与提交同样显示圆点。非 U `setNotePitchCurve` 现在保留无声帧的手动目标几何，仍保持 `voiced=false`，不改变声码器源 F0／清音；无需新工程字段或新模型。验证扩展 `--smoke-native-pitch-visibility 输出目录`，检查实线／短划线／圆点区别、普通与共享曲线、范围外端点、手绘、撤销及实际渲染 F0。

更新 142：非 U 音高线只在 `PitchPoint::voiced` 连续有效的源区间绘制，`nativeUnpitched` 与待分析的中性占位曲线不画音高。`NativePitchVoicingDisplay::nativePitchDisplayRanges` 用当前音符时钟构造可见区间，`PianoRollComponent` 随快照缓存、拖动预览失效，并将粘连成员的有效区间并入同线遮罩；不能用稀疏手动目标点填补无 F0 区域。目标曲线、原始参考、分离显示的颤音均遵循遮罩，标点仍可编辑。移除缺失 F0 的虚线补线，带实际 F0 的气声继续由“气声虚线”切换线型。只改绘制，不改项目或渲染请求；旧工程已有的无声掩码立即生效，检测器误报的有声音高仍需重新分析／修正。专项 `--smoke-native-pitch-visibility 输出目录`，并更新气声显示验证。

更新 113：`MainComponent::bindDefaultUtauVoicebank` 自动绑定普通 UTAU 默认音源时仅设置路径，渲染器按需读取 OTO；不得在算法切换的消息线程上调用整库 `SampleSettings::importVoicebank`。显式音源导入入口仍保留。`AudioEngine` 对无区域轨道跳过音源缓存依赖扫描。选择原生 NSF 必须经模型 setter 设置 `nativeNsfAudio`；音源路径可以保留，模式判定应统一使用 `trackUsesVoicebankSynthesis`。

| 模块 | 当前职责 |
| --- | --- |
| `Main.cpp` | JUCE 应用生命周期、主窗口以及调用 cli::dispatch |
| `MainComponent` | 所有面板的协调层；菜单、参数工具栏、选择同步、工程操作、设置、导入导出、后台任务 |
| `TimelineComponent` | 上方区域外框、缩略音符与波形、播放线、区域选择／框选、跨轨拖动及区域操作 |
| `TrackListComponent` | 左侧轨道选择、名称、混音控件与引擎标识 |
| `PianoRollComponent` | 下方音符、源音高和目标音高、波形、包络、分区、FLAG、颤音、工具命中与拖动预览 |
| `SettingsComponent` | 默认算法、模型与工具路径、推理、音频和界面等用户设置 |
| `Theme` / `I18n` | 配色、控件和工具图标；中简、中繁、日、韩、英文本 |
| `ZoomScrollBar` | 滚动条端点缩放与独立视图缩放交互 |
| `ModelessWindows` | 非模态工具窗口相关共用实现 |
| `AssetManagerComponent` / `SampleSettings` | 素材管理、素材参数和注释数据 |

目前工具排列是选择、自由绘制、标点、直线、扳手、裁剪、连接／分离，再到各增减按钮。图标在 `Theme.cpp`，创建与排列在 `MainComponent.cpp`，行为枚举和事件分派在 `PianoRollComponent`。不要仅交换图标而漏掉按钮位置、提示文本、状态或命中逻辑。

显示开关包括歌词、音高、原始音高虚线、波形等。非 U 模式的歌词在波形上方；选中重叠素材时其他重叠素材降低显示亮度，**只改变显示，不改变音量**。

更新 141：非 U 导入分析完成后，以灰色斜纹“无音高”片段覆盖源音频中未被音符占用的空隙（至少 5 ms，包含静音）。旧工程在上方音频右键菜单选择“标记无音高片段”；不重新分析、不覆盖现有调音。该标记表示缺少可编辑的音高对象，不是人声／背景噪声分类，漏识别的人声也可能落入其中。`NativeUnpitchedRegions.h` 按实际音频窗口补齐、保持源时钟并防止重复添加。`NoteData::nativeUnpitched` 使显示音高仅作为行位置；音高绘制、规整、颤音和源音高刷新不会赋予 F0，渲染请求中该片段 F0 为零。沿用裁剪、响度包络和源音频剪贴板。删除这种片段时，`removeNotes` 使用 `slicedClipParts` 将实际播放源范围分割并移除对应时间段，前后素材绝对位置与源映射不变，原文件不改，单步撤销可恢复；重叠未选音符保留自己的范围。普通音符删除语义沿用原行为。工程保存、HJM CSV 末列 `native_unpitched` 与 MCP 属性 `native_unpitched` 保存类型；MIDI 不导出虚假音高，转入 UTAU 时作为休止、DiffSinger 不生成歌词。无新增模型。专项 `--smoke-native-unpitched-regions <输出目录> [真实录音] [分析模型根目录]`，报告位于 `test-output/update141/` 与配布 `verification/update141/`。

更新 140：“显示 → 气声虚线”默认关闭，仍用 `ui.consonantPitchDashed` 保存，兼容原“虚线辅音”设置。`NativePitchVoicingDisplay.*` 单个后台线程按源文件路径／大小／修改时间缓存 `SourceBreathiness` 的气声／噪声证据；40 ms 窗／10 ms 步长结合归一化周期性、分数周期抵消残差和分频段频谱平坦度，覆盖带音高的弱气声、低频气声及清摩擦音，排除静音、孤立帧和正常滑音／颤音的窄带残差。它是显示用的声学启发式，不是语义音素识别或精确分离，粗糙嗓音／录音噪声也可能被标记。带音高的气声仍保留 F0；渲染继续使用更保守的 `SourceVoicing` 清音保护，两者不得混用。区间按 `nativeSourceTimeMap` 跟随裁剪／拉伸，粘连组共享曲线，重叠声部独立；只改变线型，不改控制点、工程音高或声音。更新 142 起，缺失 F0 处不画参考线，也不补写基频；后台完成前也不能填补已测清音空隙。不得在绘制中同步解码或重新分析原音。本次无需新增模型。专项入口 `--smoke-source-breathiness <输出目录> [真实录音]`、`--smoke-native-consonant-display`；开发版及配布报告见 `test-output/update140/` 和 `verification/update140/`。

## 非 U 原生音频编辑

适用范围用 `trackShowsAllNativeRegions` / `nativeNoteTimingEnabled` 等实际条件判断，不能简单写成“不是普通 UTAU”；DiffSinger 和伴奏有不同语义。

### 导入和未编辑原音

更新 127：GAME／FCPE 分析线程限制为最多 4 个、低核数机器取逻辑核心数的一半；ONNX 会话关闭等待时忙轮询，避免多个常驻模型线程池争抢界面和音频线程。带纯时间标注的 HJM 初始占位音高可保留原音播放，不在分析完成前启动不必要的整段合成；显式音高编辑、拉伸及非中性音色参数仍受正常渲染判定约束。

`AnalysisService` 汇总 GAME 音符识别、FCPE 连续 F0 与 `NativeAnalyzer` 回退。默认 GAME Medium + FCPE；模型缺失或失败可回退 native-hq。`applySourcePitch` 将真实 F0 按源时间映射附着到已有音符，避免覆盖用户划分和目标控制点。

直接拖入的原音，在没有调音操作时应保留原始音高与平直的 100% 响度包络。显示或分析原始 F0 本身不是变调操作。`NativePitchIdentity.h`、`AudioEngine.cpp` 中的 `makeRenderRequest` 和 `RenderService::canPreserveNativeSource` 控制原音保真路径；有真实变调、拉伸、共振峰或其他需要重合成的编辑时才走对应后端。

### 移动 拉伸 分离与裁剪

| 文件 | 行为 |
| --- | --- |
| `NativeSourceTimeMap.h` | 统一源／目标时间转换，以及音频窗口到预览区域的转换 |
| `NativeNoteTiming.h` | 移动、左右拉伸、源区间绑定；处理普通、组合和粘连素材 |
| `NativeAudioTrim.h` | `planNativeNoteTrim`，向内裁短、向外读取隐藏源素材，保留已有时钟，供预览和提交共用 |
| `NativeAudioClipboard.h` | 将选中分段及所属源素材、映射、参数组织为可粘贴内容 |
| `NativeAudioDisconnect.h` | 将选中的关联素材分离为独立区域并维护源范围 |
| `NativeUnpitchedRegions.h` | 未覆盖源音频补成无音高编辑对象；删除时切掉实际播放源范围 |
| `NativeAudioLink.h` | `assembledLinkedAudio`，保留不同文件／源时钟的同时组装多素材 |
| `ClipParts.h` | 子素材展开、切片、父层增益继承与坐标转换 |

普通工具的端点拖动仍是拉伸；原生连接分段的移动／拉伸有联动规则。首段、尾段移动可改变中间跨度；中间左右拉伸应移动外侧片段而不是压缩外侧片段。多个选中片段整体移动应保持相对位置。具体规则及老工程兼容集中在 `NativeNoteTiming.h` 与 `NativeNoteMoveSmoke.h`。

更新 126：原生音符的控制点（含负时间和跨相邻段的共享点）使用录音整体分段时钟 `warp(note.startSeconds + point.timeSeconds) - newStart`，不能按所属音符长度比例处理范围外的点。响度曲线跨时钟斜率变化处补插值支持点，保持淡入／淡出位置。上方区域拉伸的 `resizeClip` 在修改辅音速度前固定原生源时钟，避免 UI 的 0.05–20 倍速度范围改变大比例拉伸的源边界；原生响度、区域增益及继承层、分割颤音时钟随区域长度一起缩放。检查入口 `--smoke-native-note-join` 与 `--smoke-native-note-move`；后者设置 `HACHI_TEST_NSF_MODEL_DIR` 可加入真实 NSF 模型长拉伸播放与尾部发声检查。

裁剪工具位于连接工具左侧，仅原生模式启用。端点向内拖动裁去首尾，向外拖动读取原文件中的隐藏内容（更新 124），可以恢复曾经裁去或分离后删除的发音范围。双向均不使用网格、最小音符单位或普通 6 像素启动阈值。扩展上限为源文件边界、时间轴零点与禁止重叠时的相邻音频，不改变已有部分的源时间映射。源文件不修改。内部片段裁剪保留空隙、邻段位置和长度，解除切口的显式连接。

裁剪保留源时间映射、包络和音高插值；密集源 F0 在新边界插值截断，不能继续画到被删除区域。颤音通过 `vibratoReferenceDurationSeconds` / `vibratoTimeOffsetSeconds` 保留原相位及渐变时钟；相关字段已纳入工程保存与渲染键。DSP 对自由裁剪的半采样位置保留分数对齐，不能因独立取整相差一个采样就误触发声码器。

### 音高 波形与重叠

更新 122：`sharedPitchLines` 对原生同一录音的分段及 `nativeAudioLinked` 多素材组生成一条公共目标曲线，内部切口不做独立起头和重复尾端点。`ClipData.nativePitchGroupId` 只在 `expandProjectClipParts` 的读取副本中标记来源组，不写工程；实际素材编辑通过 `expandedClipParts` 不携带该临时关系。`PianoRollComponent` 的普通／标点显示和预览、`AudioEngine` 的逐素材及 NSF 整句请求共用曲线；未编辑原音目标和清音掩码保持。渲染及真实波形缓存通过 `writeNativePitchContext` 纳入同组邻段依赖。普通合并的独立子源、断开的素材和重叠声部不自动粘连。

- 默认编辑工具下双击原生音频将音符中心吸附到最近整数 MIDI 半音，并将目标音高线拉直（更新 118／121；双击已选中音符时批量处理全部选中音符，各自吸附最近半音，整组共用一次撤销；双击未选中音符只处理该音符）；标点工具双击则添加控制点，不规整音高（更新 132）。原始 F0 虚线仍可独立显示。右键“还原为原始素材音高”保留时间位置和拉伸，只还原音高相关编辑。
- `SourceWaveformPreview.h` 给出按当前源映射拉伸后的原音波形近似；`RenderedWaveformPeaks.h` 与 AudioEngine 的波形快照显示当前渲染音频。二者含义不同，不能把近似源波形标成真实合成结果。
- `NativeAudioOverlap.h` 负责默认禁止重叠、移动／拉伸／跨轨／粘贴碰撞约束，以及关闭允许重叠时的裁切。前段长度保留；后段裁去被覆盖的头部，结束位置不变；完全覆盖的后段可被移除。
- `NativeAudioFocus.h` 负责重叠的显示聚焦、绘制次序和提示；钢琴卷帘有重叠区间提示与两条素材预览。显示聚焦不能改合成数据。
- 原生模式同轨区域默认可相互看到；点击某个区域不应使编辑区只剩该区域唯一音符。聚焦、选区、可见范围和可编辑范围需要分开处理。

## UTAU OTO 与输出引擎

`PitchAlgorithm::utau` 下有普通、界、谋三个 `UtauMode`。**调音模式与输出引擎是两条独立维度**：普通／界／谋决定 OTO 与分段语义，轨道输出覆盖决定使用传统重采样器还是内置 HiFisampler。不要重新添加独立的“NSF 界”“NSF 谋”编辑模式。

主要文件：`backend/UtauRenderer.*`、`backend/UtauOtoOverride.h`、`VoicebankSettingsComponent.*`、`OtoWaveformEditorComponent.*`、`OtoRegionGuides.h`、`backend/OtoAudioAnalysis.*`、`UtauOutputEnginePanel.h`。

OTO 路径包括音源选择、别名解析、全局／单音 OTO、先行发声、重叠、固定段／可拉伸段、界／谋的可变段数与 C/V/S 分类、手动分界、辅音速度和区域 FLAG。不要假设所有音符固定四段，也不要用 DS 音素边界冒充 OTO。

轨道／区域右键的“选择输出引擎”提供跟随设置、HiFisampler、重采样器配置。轨道覆盖优先于全局默认；跟随设置需要真正撤销轨道覆盖。显式工具缺失不能悄悄换后端。引擎名显示在轨道和区域标题。兼容序列化键仍使用 `pc-nsf-hifigan`。

传统路径调用外置 resampler，支持 wavtool 配置并有内置混音；外置 wavtool 处理已应用编辑器包络和交接的句段，不应重复套包络。UST 文本、编码、导入和导出在 `UstText.h`、`LegacyTextCodec.h`、`UstImporter.*`、`UstExchange.h`。参考 [输出引擎](utau-output-engine.md)、[UST 保真](ust-fidelity.md)、[线性 FLAG](utau-linear-flags.md)。

### 标准 UTAU 中文 CVVC（更新 112）

轨道／区域右键的“发音器”可选择手动别名或中文 CVVC，按轨道保存为 `utauPhonemizer`。旧工程默认手动；目前仅标准 UTAU 启用。`backend/ChineseCvvcPhonemizer.h` 在两个合成后端之前读取 presamp、编排 VC/CV/收尾音并聚合原音符波形；`UtauRenderer::mappedAliasTiming` 严格查询 OTO，已解析别名不能再次套前后缀。

选区保留同一区域内邻音上下文，未选片段只保留衔接参数、不合成；父音符的音高、包络与 FLAG 时钟随生成片段平移。音符 ID 和歌词不拆改。发音方式、presamp、prefix.map 和邻音变更参与渲染缓存。生成片段使用共享只读音素显示，不得给普通 UTAU 音符启用 DiffSinger 专属编辑语义。详见 [中文 CVVC 使用与边界](chinese-cvvc.md)。

## 内置 HiFisampler

这是 PC-NSF-HiFiGAN 的 C++／ONNX 内置音源合成路径，不等于启动上游 Python 程序，也不等于外置 WCSNDM 的 HF 服务。关键文件：

| 文件 | 职责 |
| --- | --- |
| `backend/NsfHifiganRenderer.*` | 原生神经渲染、模型和特征、源目标帧映射、推理和取消 |
| `backend/UtauRenderer.cpp` | OTO 句段请求、`renderNsfUtauPhrase` 与音源合成的连接 |
| `backend/HifisamplerFlags.h` | 支持的 FLAG、解析、范围、优先级和曲线处理 |
| `backend/HifisamplerDsp.inc` | 内置 HiFisampler 的 DSP 实现，作为包含单元使用 |
| `backend/HifisamplerSmoke.inc` | 相应 DSP 和模型相关验证入口 |
| `third_party/hifisampler/` | Apache-2.0 LICENSE 与来源 NOTICE；完整源逻辑已适配进上述 C++ 文件 |

已移植上游实际处理的 `g Hb Hv Ht HG P t A G He`。数值曲线使用 `HIFI:` 前缀与 WCSNDM 曲线隔离；有曲线时覆盖同名文本参数，分区覆盖音符、音符覆盖全局。`G` 强制刷新；`He` 才显式开启可伸缩段的反射循环。默认按照 OTO 把每个源段读取一次并拉伸到目标长度，不能重新回到默认循环补长度。

`P` 未填写时不做响度归一化；裸 `P` 是 100。Hb/Hv/Ht 按需要启用 HN-SEP 分离模型，默认路径不必加载它。完整录音提供真实声学上下文；目标 Mel 使用半 hop 中心。音高、FLAG、帧和音符时间轴对齐要共同检查。

文件大小／修改时间参与音源刷新；源音频同大小同时间原位替换时可用 G 强制重算。长音的包络尾部要按当前音符时长和交接位置适配，不能留在旧结束点导致后半段静音。详细范围、模型、优先级和限制见 [hifisampler-flags.md](hifisampler-flags.md)。

## 响度包络 FLAG 与预设

更新 117：用户所需的“响度包络”是钢琴卷帘下方的标点通道。非 U 工具栏的“响度包络”及音符右键入口现在切换 `Tool::amplitude`，不再打开高级包络弹窗；“音量”仍调整整体音量。通道共用 UTAU 的百分比坐标、双击加点、拖动、右键删内部点及多选按时长比例映射。绘制、命中与提交允许 `nativeNoteTimingEnabled` 的音符；原生默认两个端点 100%，新通道按线性振幅插值，旧有包络保留其插值标记。编辑写入 `NoteData::amplitudeEnvelope`，不写 `nativeEnvelope`。刷新工程与切换原生轨道不应关闭通道。原生源波形按拉伸时钟显示在通道背景，修改点位即时预览；已有高级包络开启时以虚线显示叠加结果。原生高级弹窗仍可通过右键“音量”打开。

更新 116 增加了独立的原生高级包络弹窗（当前通过右键“音量”进入）。`NoteData::nativeEnvelope` 独立于 OTO 参数，默认关闭且增益为 1；启用后按整段音频归一化位置定义线性、贝塞尔或混合包络，可上升和下降。`backend/NativeEnvelope.h` 负责参数编解码、求值、显示采样及裁剪；原生包络乘在基础响度包络上，进入 AudioEngine 的逐帧 noteGain 和缓存键，纯响度编辑仍可保留原音路径。分离、自由裁剪和关闭重叠后的自动裁剪以 de Casteljau 截取三次曲线，拉伸沿归一化时间缩放；旧式幂 S 曲线裁剪使用线性密集近似。原生预设单独保存为 `native-envelope-presets.json`。多选一次应用、撤销重做、工程保存支持完整参数；合并音符延续原有清空音符曲线的语义，也清空此独立包络。

`AdvancedEnvelopePanel.h` 是原生音频与 OTO 高级音头／音尾共用界面；`backend/AdvancedEnvelope.h`、`TailFadeSettings.h` 与 `AmplitudeEnvelopeCurve.h` 提供效果参数及曲线求值；`TailFadePresetStore.h` 保存、读取与删除用户预设；`FlagCurveDrawing.h` 是 FLAG 绘制辅助。

界面采用草稿，应用后成为工程编辑，关闭未应用的草稿不应改变工程。原始包络与实际效果曲线分开，预览的密集采样不应反写成大量控制点。音头和音尾按对应 OTO 区域比例定位，自定义曲线／贝塞尔与预设必须同渲染求值一致。DS 没有 OTO，不能启用 OTO 专属效果。

更新 114：高级包络新增“混合”，音头／音尾独立保存分段点（范围内归一化时间、0–200% 响度）和各段直线／贝塞尔曲线。`mixed` 与 `knots` 位于 `TailFadeSettings`／`HeadEnvelopeSettings`，混合使用原有 mode=2 并由 mixed 标记区分；`MixedEnvelopeIO.h` 统一 JSON 编解码，工程属性 `utauTailMixed`／`utauHeadMixed` 和 v4 用户预设保存完整形状，兼容旧预设。包络预览、混音与导出共享同一求值函数，节点及段型参与混音缓存键。更新 115：每个分段独立保存 `EnvelopeBezier`，首段用 `firstBezier`，内部点用 `EnvelopeKnot::bezier` 表示到下一点的曲线；统一按局部贝塞尔横坐标反解再求响度。缺少控制柄的旧混合数据使用等效 S 曲线默认值；v1–v3 预设可继续读取。选中曲线段共用图中方形控制柄及四个数值框，修改仅影响该段。操作见 [高级包络](advanced-envelope.md)。

## DiffSinger

入口在 `MainComponentDiffSinger.cpp`；音源检测和 C++ 后台桥在 `backend/DiffSingerRenderer.*`。选择受支持的 `dsconfig.yaml` 音源后走 DS 乐句合成，沿用编辑器的音符界面，不走普通 OTO 分区。

| 模块 | 功能 |
| --- | --- |
| `DiffSingerRequest.h` | 从工程／音符组合 DS 请求和上下文 |
| `DiffSingerPhonemeEditor.h` / `DiffSingerTiming.h` | 音素时长草稿、预测边界与手动覆盖、保持元音拍点 |
| `DiffSingerPhonemeDisplay.h` | 主界面显示实际辅音／元音及提前发声范围 |
| `DiffSingerPronunciationEditor.h` | 逐音读音覆盖及发音编辑 |
| `DiffSingerParameterCurves.h` | 模型预测实参和用户参数偏移分层 |
| `DiffSingerPitchHandles.h` / `DiffSingerPitchRestore.h` / `PianoRollDiffSingerOffset.h` | pitch 参考、手动偏移、恢复、控制点与拖动 |
| `backend/DiffSingerOptions.h` | auto／CPU／DirectML、设备、预览与导出质量、步数和 depth |
| `backend/DiffSingerProjectCache.h` | 工程相关的预测缓存管理 |
| `engines/diffsinger/bridge.py` | 模型／音源加载、词元、时长、pitch／variance／声学／声码器请求 |
| `runtime.py` | 常驻后台、请求缓存、指纹、进程存活与退出 |
| `compatibility.py` / `inference.py` | 音源预检、旧／新采样接口、输入兼容、推理后端与会话 |
| `pronunciation.py` / `english_g2p.py` | 多语言前缀、词典与中英文发音处理、英文预测 |
| `timing.py` / `variance_retake.py` / `expressions.py` | 时长覆盖、局部重生成掩码、模型能力与表达曲线 |

DS 保留原始预测、实际编辑、用户偏移等不同层；重新生成所选区域时保留完整上下文和未选区编辑。生成结果提交前检查工程修订，避免覆盖预测期间的新编辑。提前发声的辅音归所属音符，前音符尾部静音或 DYN 不能误削掉它。音源不支持的参数不能仅因 UI 存在就宣称生效。

当前已存在 GPU／DirectML 与质量设置、模型后台复用、局部 retake 等代码，不能照抄 `diffsinger-audit.md` 中早期的“尚未实现”。另一方面，不应把当前兼容层描述成完整 OpenUtau 发音器插件运行环境或完整 USTX 工程交换。功能细节见 [diffsinger.md](diffsinger.md)。

## 播放 混音 缓存与导出

`AudioEngine` 管理音频设备、原音试听、工程同步、渲染请求、播放位置、混音、音量声像、源和渲染波形、WAV 导出。`RenderService` 分派后端；`PlaybackRenderQueue.h` 与 `PlaybackRenderPriority.h` 按播放位置给待处理任务排序，隔离需串行运行的同类后端并清理过期任务。

播放只先等附近所需区域，遇到未就绪区域时所有轨道一起等待，不能让伴奏独自继续。导出等待所需范围完整渲染。不要为了提高优先级切断 DS 的乐句预测上下文。新优先级不表示必须打断正在执行的任务。

更新 137 借鉴 HachiTune 的局部合成及过期任务取消思路：`PlaybackRenderQueue::endUpdate` 对不在当前渲染键集合中的运行任务发出取消信号，异步等待其自行退出并释放 scheduled 状态，不在界面线程等待。仍有效的其他轨道任务保留；只移动播放头不会取消任务。ONNX Run、外部重采样和 DS 继续使用原有取消传播。

非 U NSF 的 `infer` 使用固定 512 帧核心块（44.1k/512 时约 5.94 秒），保留 32 帧前后上下文与 16 帧重叠混合。`NsfRenderChunkCache.h` 按完整 Mel、F0、输入形状及裁剪范围的 SHA256 复用已完成核心；缓存属于具体模型／执行配置的会话，LRU 上限 64 MiB／256 项，关闭会话时释放。改音高、共振峰或时间映射时，仅输入真正改变的块重新推理。取消／失败不发布半成品，已完成的有效核心可以供下一次编辑复用。UTAU 继续使用原 4096 帧路径，DS 保留完整乐句上下文。

此优化集中于声码器推理；当前源解码、清辅音判定与 Mel 特征仍按整段请求准备，HN-SEP 复用既有源缓存。未编辑原音仍走 PCM 直通。清辅音／气声保护、音高突变平滑开关、时间映射和后置响度包络保持原有规则。诊断 `inferredChunks`／`reusedChunks` 只用于验证，不进入工程文件。检查入口：`--smoke-native-incremental 输出目录 NSF模型目录`、`--smoke-playback-priority 输出目录 探针EXE`、`--smoke-native-shutdown`；真实录音复用与气声回归见 `--smoke-native-noise`。

`writeNoteRenderFields` 是音符渲染键和波形失效签名的重要共用入口。参数已经改动但声音／波形仍旧时，先检查参数是否进入请求与签名、文件指纹及任务会话，而不是只清空所有缓存。

`TrackGainEnvelope.h` 和 `TimelineGainEnvelope.h` 处理轨道／区域增益。`WavExportOptions.h` 及 AudioEngine 的导出路径处理导出范围、采样率、位深、声道和分量；默认立体声 24-bit 等行为需查当前配置。伴奏按原音播放，不进入人声调音合成。

## 进程和资源退出

更新 108 的相关入口包括 `MainComponent` 析构、AudioEngine 生命周期、`RenderService::cancelAll`、`DiffSingerRenderer::shutdown`、`UtauRenderer::shutdownHfDaemon` 及 `NsfHifiganRenderer` 的取消检查。

`UtauRenderer.cpp` 中 `OwnedHfDaemon` / `HfDaemonLifetime` 管理编辑器自己启动的 WCSNDM/HF 后台进程；Windows Job 使用 `KILL_ON_JOB_CLOSE` 回收其子进程。已有的其他服务不应被接管或按进程名批量结束。内置 NSF/HN-SEP 推理有取消传播，外置重采样器等待会分段检查取消；取消结果不能发布到当前工程。ONNX 会话与环境的销毁顺序也会影响能否完整退出。

## HAMOOD 和声与伴奏分析

更新 145：伴奏音频右键“识别曲速”调用 `AccompanimentTempoTask` 与 `tools/hamood_audio/tempo_worker.py`，仅运行已有 Beat This! small0，不运行 BTC 和弦模型。`AccompanimentTempoPanel.h` 在非模态窗口中显示 BPM、估计限制及变速提示，只有取消／关闭按钮。分析持有片段副本，读取可见裁剪范围；合并区域按各子音频偏移拼出分析输入。后台逐块解码，取消／关闭窗口／程序退出回收自己的子进程和临时目录，不接触 ProjectModel、工程 BPM、位置、长度或撤销状态。不下载模型；运行环境沿用 `HACHI_HAMOOD_RUNTIME` 或配布 `engines/hamood/runtime.json`。单个编辑器窗口只允许一个曲速结果窗口，重复点击将其置前。`--smoke-accompaniment-tempo 输出目录 [真实伴奏]` 验证实际菜单、模型、裁剪／合并、取消、错误和工程不变。

`Hamood.*` 是原生调性／和声计划与生成；`HamoodProject.h` 保存工程中的和声分析信息；`HamoodTimelinePanel.h` 显示时间轴相关结果；`MainComponentHamood.cpp` 负责菜单、任务与界面操作。生成通常创建新声部，继承需要保留的音源和唱法信息，原旋律不应被隐式改写。

`HamoodAudio.h` 与 `tools/hamood_audio/worker.py` 对接伴奏音频分析。beat-this、BTC 与低频音级统计提供拍点、和弦等旁路证据；结果缓存到工程旁 `.hamood-cache`。`kara2.py` 等脚本提供更具体的分析／验证工作流；东京泰迪熊等命名脚本是具体任务用例，不是所有工程的默认处理。

和弦分数不是准确率；分析 BPM 不自动覆盖工程 BPM。复杂拉伸音频不一定符合伴奏分析接口条件。详见 [hamood.md](hamood.md)、[hamood-audio.md](hamood-audio.md)、[kara2.md](kara2.md)。

## Melodyne 兼容与其他后端

`MelodyneImporter.*` 保留独立的 MPD 读取／兼容转换；`MelodyneProvider.*` 隔离安装发现、VST3 描述和实例化尝试，以及是否真正开放原生导入／渲染。当前 `nativeImportAvailable()`、`nativeRenderAvailable()` 返回 false，`experimentalSelfImportEnabled()` 返回 true，实验合并渲染关闭。发现已安装 Melodyne 不等于获得完整 ARA／工程访问能力。

`Mld3Renderer`、`Mld5Renderer`、`WorldRenderer`、`Llsm2Renderer`、`NsfHifiganRenderer` 是不同算法路径，名称和历史兼容字段不能证明其等同于商业 Melodyne 内部算法。界面隐藏的实验路径不要未经验证恢复为默认。`OrtExecution` 统一原生 ONNX 的设备选择、环境与执行支持；Python DS 有自己的 inference 层。

## MCP 自动化入口

| 入口 | 作用 |
| --- | --- |
| `--mcp` | `backend/McpServer.*`，独立无界面工程会话 |
| `--mcp-live` | `backend/LiveMcpBridge.*`，连接现有编辑器窗口的 stdio 代理 |
| `--mcp-list-sessions` | 枚举当前可连接窗口；多窗口不能猜测目标 |
| `MainComponentMcp.cpp` | 在真实窗口上读取选区、编辑工程、排队后台任务和管理修订 |

真实窗口查询优先 `editor_status` / `editor_selection`；空选区不能扩成整轨。编辑使用实际稳定 ID 和 `expected_revision`；长任务接收成功不等于完成，应继续查询任务及 `result.isError`。`editor_batch` 对允许的普通编辑合并撤销；文件、播放和长推理不是普通批量事务。结果未知的写操作先查询状态，不盲目重发。

MCP 参数以当前 `tools/list`、`McpServer` 的 schema 和 Live handler 为准。不要假定新增 GUI 裁剪按钮已经自动增加了专门的 MCP 方法。完整协议见 [mcp.md](mcp.md) 与 [mcp-live.md](mcp-live.md)。

## 构建和配布

`juce/CMakeLists.txt` 是 C++20／JUCE 8.0.8 构建入口，公开版本定义为 0.25，并管理 ONNX／DirectML、引擎资源和第三方算法依赖。`build-local.ps1` 是当前本机 MSVC 整合版构建脚本，读取已有 CMakeCache，支持 ASCII junction；`build-windows-native.ps1` 和 `juce/cmake/` 是另一条 MSYS2 clang-cl/xwin 构建路线，不要混用同一缓存。

本机最近成功构建使用：

```powershell
# 在 HachiShifter-integrated 根目录执行。先检查该缓存仍指向当前源码。
cmake --build `
  './build-integrated' `
  --config RelWithDebInfo --parallel 2
```

这是本机现有路径，不是其他开发机的前置条件。产物位于 `build-integrated/HachiShifterNext_artefacts/RelWithDebInfo/HachiShifter Next.exe`。构建可能需要 SDK 目录权限；通过正常权限流程处理，不改系统安全设置。链接前确认目标 EXE 是否在运行，不擅自结束用户未保存的编辑器。

源码归档、无模型 CI 包和本机完整配布是不同产物。`.github/workflows/windows-build.yml` 当前在 new／next 触发无模型 Windows 构建并打包运行库、引擎资源与许可，不等于包含全部本机权重和用户音源。`tools/package-current-distribution.py` 仍带历史 0.2.2 默认路径，不能凭文件名直接运行发布当前版本。先读脚本参数、路径与排除规则。

2026-10-08 已整理当前配布根目录：116 份历史 JSON 验证报告位于 `verification/reports/`，旧版 `HachiShifter Next.previous-update065.bin` 位于 `backups/previous-executables/`；主程序、DLL、`build-info.json`、`mcp-live.json`、引擎和模型位置不变。历史报告中的原路径是当时的记录，现位置查 `verification/directory-layout.json`；配布的 `docs/目录结构.txt` 提供用户导航。新的测试输出统一写入 `verification/update编号/` 或 `verification/reports/`，不要再堆积根目录。`tools/organize-distribution.py` 默认预览，`--apply` 才移动，检查目标、内容校验和碰撞并保留迁移记录。本次目录整理不更新 EXE 或功能基线。

部署应核对 EXE 校验值、运行库、引擎资源与 `build-info.json`，并在目标配布环境验证；不能只依据开发构建成功宣称日常使用版已更新。更新 117 的验证入口是 `test-output/update117/verify.py`，包含原生包络 43 项（含实际 PCM 导出、原音路径、分离／裁剪／去重叠、界面与持久化）、OTO 包络 219 项（含各段贝塞尔、混合分段、旧曲线、预设、持久化、混音与界面截图）、空轨算法切换 22 项、中文 CVVC 48 项（含 HiFisampler 和外部重采样器实际合成），以及 `--smoke-integrated`。部署结果查 `test-output/update117/deployment.json` 的 `verified` 与 `installed_checks`，配布报告放在 `verification/update117/`。更新 112 的 OTO 重叠与编辑连续性证据保留在原测试目录。这类本地产物可能不在源码归档中。

## 验证入口和已有证据

测试分为 `juce/src/tests/*Commands.cpp` 登记的命令、`juce/src/tests/*Smoke.h` 等原生验证、`juce/tests/*.py` / `tools/` 集成验证。逐项命令见 [索引](AI_SOURCE_INDEX.md)。执行前读命令分支，某些测试还需要模型、音源、输入 WAV 或探针 EXE，不是所有命令都只有输出目录一个参数。

| 修改范围 | 优先查看的验证 |
| --- | --- |
| 裁剪 | `NativeAudioTrimSmoke.h`，`--smoke-native-audio-trim` |
| 非 U 移动拉伸 | `NativeNoteMoveSmoke.h`，`--smoke-native-note-move` |
| 重叠／显示聚焦 | `NativeAudioOverlapSmoke.h`、`NativeAudioOverlapFocusSmoke.h` |
| 粘连、断开、复制 | `NativeAudioLinkSmoke.h`、`NativeAudioDisconnectSmoke.h`、`NativeNoteCopyPasteSmoke.h` |
| 原音 F0／保真／还原／波形 | `NativeSourcePitch*`、`NativeWaveformPreviewSmoke.h`、`NativeRenderedWaveformSmoke.h` 与相应 Python 测试 |
| 原生音频包络 | `NativeEnvelopeSmoke.h`，`--smoke-native-envelope 输出目录` |
| OTO／包络／FLAG | `AdvancedEnvelope*`、`Oto*`、`ContinuousFlagSmoke.h`、`hifisampler_curve_smoke.py` |
| DS | `DiffSinger*Smoke.h` 与 `juce/tests/diffsinger_*.py`；替身测试不能取代真实音源验证 |
| 排队、导出、退出 | `PlaybackRenderSmoke.h`、`WavExportSmoke.h`、`NativeShutdownSmoke.h` |
| 保存和 MCP | `ProjectSafetySmoke.h`、`project_safety_live.py`、`mcp_live_smoke.py` |
| 工具栏和布局 | `--smoke-integrated-ui` 输出截图；同时核对浅／深色及不同宽度 |

功能更新 110 的本地记录：最终裁剪 smoke **22 项通过**，已安装 EXE 再次通过；同轮普通移动／拉伸 **116 项**、重叠 **45 项**和 integrated layout 通过。裁剪最后的 F0 显示边界修正后重跑裁剪测试；此前回归的二进制校验值保留在 `validation.json` 的嵌套记录中，不应声称所有历史检查都在最终哈希上重跑。

文档整理不需要重新执行神经模型或全套音频测试。以修改范围选验证；声音变化必须检查输出音频或指标，不能只看截图；交互变化要检查实际命中／拖动，不能只调用底层模型函数。

## 按问题定位

| 现象或需求 | 首先追踪 |
| --- | --- |
| 按钮位置、图标、提示不对 | `MainComponent::resized`、按钮 onClick、`Theme`、`I18n` |
| 预览正确但松手后位置错误 | `PianoRollComponent::mouseDrag/mouseUp` 与共用 plan，再查 ProjectModel |
| 拉伸变成循环、长音后半段无声 | OTO 分区映射、He 判定、当前包络适配、源读取范围和输出帧长度 |
| 只显示原始 F0 却改变原音 | `NativePitchIdentity`、请求中的 source/target MIDI、`canPreserveNativeSource` |
| 裁剪后声音变化 | 源／目标映射、采样取整、分数偏移、包络支持点和颤音参考时钟 |
| 改参数仍播放旧声音 | `writeNoteRenderFields`、请求键、文件／模型指纹、任务修订和缓存发布 |
| 波形不随修改更新 | 源近似还是渲染波形、波形 generation/signature、拖动期间旧缓存隐藏 |
| 单独点击区域后其他音符消失 | 原生编辑 scope、焦点／选区、`trackShowsAllNativeRegions`、子区域展开 |
| 关闭后进程残留 | 进程所有权、Job 句柄、取消传播、线程退出、ORT 生命周期 |
| DS 重生成覆盖手调 | 完整上下文、选区 mask、reference／actual／offset 层及修订校验 |
| 保存后恢复错误 | ProjectModel 序列化双向字段、默认值、ID／clipPartId、路径解析与工程缓存 |

## 后续维护这份导航

增加或拆分模块时更新本页对应职责，并更新逐文件索引；命令变化时重新核对 `--list-commands` 与测试脚本参数。优先记录当前行为和关键不变量，历史过程留在 updates 与专门的评估文档。修改前用 `rg` 找实际符号，避免依赖会漂移的旧行号。保留已有用户改动，不把整个脏工作区当成本次修改。

更新 118 的定向回归：`test-output/update118/verify.py` 检查双击最近半音吸附、普通／标点工具、一次撤销恢复、原始音高参考与时间位置保留，并回归 UTAU 歌词双击和整合功能。结果与部署状态见 `test-output/update118/deployment.json`。右键拉直继续调用默认 `snapNativeToSemitone=false`，仅原生双击请求吸附。

更新 119：“响度包络／高级包络”入口使用普通 `juce::TextButton`，去掉下拉箭头，文字按按钮全宽居中；真正打开显示菜单的按钮仍使用 `DropdownButton`。验证与按钮截图查 `test-output/update119/`。

更新 121 的定向回归：`--smoke-flatten-pitch-line` 包含 `NativeBatchFlattenSmoke.h`，通过真实框选及完整双击按下／抬起序列，检查普通工具、标点控制点、跨区域分离音符批量吸附与拉直、多选保留、未选中音符隔离、源音高与时序保留，以及整组撤销／重做。结果与安装验证见 `test-output/update121/deployment.json`。

更新 122 的定向回归：`--smoke-native-linked-pitch <目录>` 验证三素材共享、接缝几何和 F0、控制点拖动预览、显示与请求逐帧一致、邻段渲染／波形缓存刷新、源音高保留、清音掩码、断开、撤销和工程重开，并生成普通／标点工具截图。另回归音频粘连、批量拉平、UTAU 共享线和原生波形预览。报告见 `test-output/update122/deployment.json`。

更新 123：`NativeSharedEnvelope.h` 按原生共享音高线的素材成员关系组织响度包络，以绝对时间合并真实控制点并移除内部切口的普通端点。`PianoRollComponent` 的包络面板、波形及拖动预览和 `AudioEngine` 的逐素材／整句 `noteGain` 共用同一曲线。编辑时切片存回各音符，合成的切口端点不成为新的组控制点；`AmplitudeEnvelopePoint.nativeSeamAnchor` 标记手动切口控制点并保存，避免其在重开时丢失。复制和断开前物化当前共享形状。独立重叠声部与 UTAU 不参与。回归入口 `--smoke-native-linked-envelope <目录>`，报告见 `test-output/update123/deployment.json`。

更新 124：`NativeTrimSource.h` 保存绝对源文件 F0 参考与可包含当前范围外锚点的 `ClipData.nativeTrimClock`。裁短保留隐藏时钟；扩展读取原文件并恢复源 F0，已有音高／响度控制点和颤音相位保持绝对时间位置。完整源 F0 通过不可变共享引用保留、二进制持久化；旧工程缺少隐藏 F0 时标记 `nativeSourcePitchPending`，由 MainComponent 后台分析源文件补齐，不在鼠标拖动中运行分析。时间轴拉伸、音符时间编辑、分离、复制与重开同时维护隐藏时钟。验证入口为 `--smoke-native-trim-expand <输出目录>`；测试报告在 `test-output/update124/` 与配布 `verification/update124/`。

更新 124 的开发版和日常配布均通过 12 组回归检查；新增向外扩展专项 41 项通过，包括裁剪恢复及剪切删除恢复两种实际 PCM 原音比对。证据：`test-output/update124/development/results.json`、`test-output/update124/deployment.json` 和配布 `verification/update124/`；部署报告已标记 `verified: true`。

更新 125：连接／分离工具中，双击同一原始录音的相邻粘连分割点调用 `joinNativeNotes`，删除该分界、保持总时间跨度，并改为一个统一拉伸音符。`NativeNoteJoin.h` 保留源时钟、源 F0、目标音高、共享响度与源参考；高级包络和颤音折入当前曲线。原有通用 `mergeNotes`（清空曲线）不用于此交互。分割点附近单击只选中，避免双击前先切换连接关系。支持同一源内部及连续同源子素材；有间隙、重叠、断开的独立区域不会隐式合并。音色参数不相容或源文件／源选区不连续时不移除分界，以免丢失素材信息。测试入口 `--smoke-native-note-join <输出目录>`。

更新 285：素材管理器的「选择原始语言 → 日语」调用 MainJapaneseAutoAnnotation.cpp 的 registerJapaneseMaterialLanguage，按素材版本与物理音符边界识别，借用既有日语 ASR 与 OTTO 原子保存。导入流程不调用识别。回归入口为 --smoke-material-japanese-language。
