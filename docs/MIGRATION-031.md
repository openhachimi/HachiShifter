# 0.31 → 本地 dev 276 → 回补上游

<a id="score-switch"></a>
## 2026-12-25 · UTAU 与 DiffSinger 轨道互换

第 08 层基于第 07 层 MIDI 默认谋•UTAU。沿用现有轨道类型与上下文目标定位。旧版和 dev 的音源选择不能替代显式轨道类型。此前五音版的 `MainComponent::addEditorTypeMenu` 提供多级选择，转换时 `ProjectModel::setTrackEditingType` 清除不匹配的音源，并为 DiffSinger 强制启用逐音符曲线。现在轨道头右键菜单直接列出对应方向，子菜单显式选模式时也保留乐谱。

`preserveScore` 只作用于 UTAU 与 DiffSinger 间的转换。沿用原轨、片段和音符，不重算控制点。两种音源目录轮换使用，额外工程属性记录非活动音源、上次 UTAU 子模式和首次切换时的音高处理方式。有音符时，显示和合成继续按原类型处理音符间的衔接。空轨和旧工程使用各自的默认方式。切回 UTAU 时先对合成请求应用 DiffSinger 手绘偏移，再构建共用音高时间线，保留原始控制点。普通 UTAU、原生轨道及程序调用的原有缺省策略保持不变。实际音色和发音仍取决于目标音源与引擎。

用 `--smoke-track-editing-interfaces-ui` 检查直接菜单、非焦点轨道、单步撤销、保存重开和两边音源。用 `--smoke-diffsinger-pitch-offset` 按 5 毫秒间隔检查两个方向的 81 个接缝位置，对照显示、合成请求、偏移与缓存。回退时先撤销后续层，再逆向应用 `08-track-switch.patch`。旧程序不会使用新增的音源记忆与偏移承接属性。

<a id="midi-mou"></a>
## 2026-12-25 · MIDI 和新建 UTAU 轨道

基于第 06 层绘制音符版。`juce/src/ProjectModel.cpp` 在 0.31、迁移基线和此前的五音版里都分开处理整份及单轨 MIDI。此前五音版使用原生轨，导入后按原生乐谱拆成参考轨与空调音轨。第 07 层将两处都改为直接创建可编辑 UTAU 轨，并让新建 UTAU 轨共用谋•UTAU 默认值。选中单轨时仍读取原声部名称，整份导入则选中第一条新轨。

`MainComponent::addMidiTrackFrom` 保留临时工程解析、文档版本核对和一次撤销。独立 MCP 的 `project_open`、`import_midi` 共用模型入口。保留两种导入各自的曲速、拍号、歌词和音符时值处理。保留原生新轨、DiffSinger、手动切换、旧工程缺省值和 UST／USTX 的原有设置。

在原生拼接视图成功新建 UTAU 轨或导入 MIDI 后，编辑器回到调音视图。取消或解析失败时保留当前视图。首次回归中，拼接测试仍要求自动生成原生双轨。修订后的测试先确认谋•UTAU 音符可以直接编辑，再显式切换到原生、建立参考层，继续检查原有的吸附、对齐、撤销和多选行为。

专项检查涵盖菜单新建、整份拖放、单轨选择与取消、手动改回其他模式、保存重开和撤销。回退时先撤销后续层，再逆向应用 `07-midi-mou.patch`。已保存的显式轨道模式继续随工程读取。

<a id="utau-draw-note"></a>
## 2026-12-25 · UTAU 绘制音符

以五音版 `698c155` 为基线，沿用 `juce/src/PianoRollComponent.cpp` 中原画笔的按格定位、预览和可用时长计算。此前需在画笔菜单选择音符或音高，新入口 `Tool::drawNote` 让二者可直接切换，保留旧画笔偏好。工具栏仅对可编辑的三种 UTAU 轨道开放，模型再次核对轨道身份。

新工具拖动期间只预览。松开时，`ProjectModel::addNoteFrom` 在当前轨创建空音符，必要时同时生成首个片段。首笔只有一次撤销，取消不建片段。工程格式与合成逻辑保持不变。

本层实测通过 `--smoke-track-views` 新增的 33 项检查，包括工具位置、三种模式下的首笔与续画、取消与撤销、切轨保护，以及 DiffSinger 和伴奏轨禁用。独立的 `--smoke-draw-unit`、`--smoke-draw-drag`、`--smoke-new-track-draw` 也通过。使用独立设置和测试工程，用户工程待验收。

额外运行的两个历史测试在本层与上一版均有相同失败。`--smoke-draw-overlap` 期望在已有音符上点击时拒绝绘制，现行画笔会寻找之后的空位，实际未产生重叠。`--smoke-unified-draw-action` 通过 68/69，失败项为原生模式下的 `native_curve_preserves_source_facts`。原始 WAV 字节检查和 UTAU 部分通过。两次测试结果逐项核对一致，本层保留这两项原有断言。

回退时先退后续改动，再逆向应用基于五音版的第 06 层 `06-utau-note.patch`。回退不需要修改已保存的音符。

五音版的[合入与验证记录](#fbfq-1225)见文末。以下迁移日志保留了当时的进度、目录和验证范围。

当前为未提交的集成工作树，尚未完成集成验收。先看[用户进度与修改清单](CHANGELIST-031.md)和[合作者回退手册](AGENT_HANDOFF.md)。正式交接以同级 `new-031-history` 的逐层清单为准，下文临时目录和累计补丁仅为历史证据。0.31 是 Git 历史起点，不是原生实现主体。旧方向的 00–03j 测试只作为历史对照，不证明本树可用。

## 分层记录

|层|Git 对象|内容|
|---|---|---|
|原版|`6c9180a0a2de38332e24ec9b077dfa63112778f8`|0.31 分支不动，原树 `0298f240875ff1257a7baa836f01f522800ccfb8`。|
|01|`0bb11166ce23a84611a4cce02eddce24d9e4c9d2`|本地 dev 276，保留实际目录布局，1405 个文件逐字节核对，不含本地验证输出和缓存。|
|02|`3b7d005aa6925abad1b82a84651fb4353a812a17`|恢复上游语音专用文件及维护、构建配置；141 项保护表按原版检查。未带回 reverse 目录 11 个历史记录、反编译片段及探针。仅同名文件哈希通过不等于接口或混轨通过。|

隔离证据目录 `G:/hjs-tc/tmp/new031/dev-first`。有效顺序为 `01-switch-dev276.patch` → `02-voice-clean.patch`；`combined-clean.patch` 是从原版直接到 02 的替代路径，不要重复叠加。以上均已在临时索引正反应用并核对树。未清理的预演补丁和原先 `archived-upstream-first` 不属于交付。回退先在独立检出验证，逆序使用反向补丁；禁止在有其他修改的工作区直接清理或强制重置。验收前不提交、推送、打包、安装或覆盖原件。

## 接下来逐项对照

### 03 语音依赖和原生编辑器分流

- 以 02 为起点，`03-routing/since02.patch` 是追加补丁；`03-routing/full.patch` 是从原版直接恢复到本阶段的替代路径。使用 `dev-first/checkpoint.py` 验证两条路径，不再使用旧方向的脚本。`new031-dev` 为新构建目录，不能用旧 `new031` 二进制验收。
- dev 的 `NativeMaterialWaveformEditor` 负责原生素材管理、快速扳手、音符视图、日语标注和源区间试听；0.31 `OtoWaveformEditorComponent` 负责音源设置和单音 OTO。共用素材草稿，不在语音文件内注入原生控件。恢复 0.31 音源文件夹选择、同名次序、区域策略、批量删除和区域数编辑，保留 dev 的 Melodyne 导入和衔接检测。
- 0.31 的语音分析侧缓存使用 `VoiceRecordingCache`，与 dev 内嵌 OTTO 分开，配置签名区分不同分析实现。补入上游模型身份、WCS 外部伴随程序查找及 RE 参数入口，不替换 dev 内置 WCS 内核。
- 16 线程 Release 编译和链接通过（`routing4.log`）。`route-tests2`：原生衔接形状、检测、边缘编辑、边缘 GUI、命名元音、相邻发音、素材标注、多变体界面共 8/8。首次 `named-vowel` 失败：无中点旧行被当作有中点 VC，清掉原有 C/P；现保留带旧 C/V 分区的行，原断言未放宽。未进行合成引擎或性能测试。
- 尚待：合并 0.31 共享语音行为和持久化、避免只读快照重复复制、核对原生/语音 FLAG 与 CVVC 异步完成、清除原生编辑器中未使用的旧语音路径。整窗、混轨、真实音源合成和独立导出仍未验收。

### 04 独立导出与文件保护

- 采用 0.31 的独立离线引擎、选区隔离、文件选择器文档检查及分轨命名防冲突；保留 dev 的异步准备代次、可取消写入线程、原生 MLD5 实现和停播同步。GUI 和通过 `startExport` 发起的 MCP 导出不再借用预听引擎。排除只读谱的独奏、分轨与时长影响。取消时只取消离线任务，写入线程退出后由后台回收会话。
- `export1.log` 16 线程 Release 构建成功。`export-tests1/isolated-export` 真实 Main 写入路径 7 项通过：重名避让、独立无设备准备、排队取消、写入完成、采样率与参考谱排除、预听位置/采样率/代次不变、既有文件保留。直通测试 44100 Hz、单声道 22050 帧非静音。`export-targets` 通过。另用新构建 `--render-project-mld5` 验证冬の花短句，后端 `mld5-recovered-period-v6-native-grid-ref1ms-tail-384k`，无警告，58–60 秒峰值 0.3271。此 CLI 验证不是 GUI 混轨验收。
- 未验收：真实语音选区、混合轨、长文件写入中取消、音频设备持续播放。`04-export/since02.patch` 包含 03，不要叠加；`04-export/full.patch` 从 0.31 起算。

### 05 原生工作链路与交叉淡化

- 以操作链而非按文件取舍。0.31 的“选音符→源范围→标注”加入 dev 的扳手、快速标注与素材管理器。先按稳定 ID，缺失时在同一录音变体内按精确、包含、相交顺序定位。精确编辑器在多个候选并列或无候选时显示并可试听实际范围，不代用户选别名或发布。复用窗口时避免把未改动的 `-` 当成手工命名错误。组合片段没有明确源坐标时不猜测。
- 采用上游响度自动淡化侧标记、HJPX 往返、调整重叠后重建、保留手绘点和 CVVC 贝塞尔、异步音源就绪后复核选择再执行、包络上方语音音符双击改词。原生响度双击静音、主工具量化及 276 拼接手柄不改成语音行为。
- 在用 Release 未关闭或覆盖，使用独立 Check05 输出（16 线程，`fade5.log`）。`fade-tests5` 九组通过，含 `auto-crossfade`、`variant-asset-ui`、`adjacent-pronunciation`；首次发现语音双击被截获和占位名阻止窗口重新定位，均已修正。仅校验请求和编辑，不宣称真实语音合成通过。`05-workflow/since02.patch` 包含 03、04，完整替代路径为 `05-workflow/full.patch`。

### 06 保存、撤销与恢复

- 0.31 将编辑身份与单调版本分离；dev 原来只比较 revision，撤销到已保存状态仍提示。现用文档、历史身份和独立面板状态判断，保留异步冲突令牌和自动选材移交历史的路径。保存与恢复在同一把锁下捕获数据和版本；保存前处理输入中的歌词与焦点字段。GUI 标题、恢复、关闭和实时 MCP 使用同一判断。未替换 dev 全部历史为上游增量结构。
- `savepoint2.log` 为 16 线程隔离构建，`savepoint-tests2` 共 8 组通过。新增 `--smoke-save-point` 检查异步保存期间编辑、磁盘快照、撤销/重做、重复关窗和过期确认；`--smoke-project-safety` 扩展分支、恢复与独立面板状态。后续需对照晚到分析的持久化行为。

### 07 可逆交接

- 前六个检查点转为相邻补丁，附逐文件前后对象、离线基线、保护表和独立验证脚本。禁止依赖源库中未引用的树长期存在。只在新目录还原指定层；修改已验证行为须新增修订，不重写边界。

### 08 WCS 工程方言与音色载入（V1a）

- 00 的 WCS 方言区分大小写；01 的参数表缺少部分键，旧曲线可能被当作 g 限幅，且没有读取 `nativeWcsFlags`。08 在 `ProjectModel` 采用 00 迁移规则：旧 WCS 全局、音符、四区文本及曲线按方言转换，明确指定其他重采样器的普通参数不改。保存标记方言 3，不改产品或工程版本。保留 dev `nativeWcsTone` 优先级，只有缺失时才将受支持的上游静态参数投影到 dev 音色通道。显式清空也保存，避免重新载入旧值。
- 16 线程 `Check05`，本地 `dev-first/dialect1.log`、`dialect-tests1`；`--smoke-wcs-dialect`、`save-point`、`project-safety`、`auto-crossfade`、`native-transition-shape`、`adjacent-pronunciation`、`variant-asset-ui` 七组通过。未做音频合成。未知混合词串（包括迁移后解析器不接受的 NG/NC）保留文本，不承诺可听；上游 WCS 曲线向 dev 请求的映射、语音导入导出与实际输出仍待验证。回退至 07 仅影响源码，不逆改用户文件。

### 09 曲线请求及原生引擎范围

- 00 有重采样器曲线端点保护和 RE 条件；01 只做插值，且原生只采样 dev 音色。现在模型和钢琴卷帘共用归属检查，传统重采样器传输最多 64 点，不精简工程数据、HIFI 或 RE。WCS 原生自动化不流入 UTAU；单段与合并请求复用音符级绑定，同参数已启用的 dev 音色曲线优先。
- 用户修订：不回补 00 的独立 LLSM2 和 PSOLA。01 无独立 PSOLA；清除旧 LLSM2 的 MCP 选项和通用解析入口；旧文件读取保留 K2 映射。旧内部枚举别名仅对应 K2，非独立执行路径。WCS 共享分析库、声库缓存识别与许可保留。未替换 dev 的 MLD3/MLD5 实现。
- 16 线程 `flags1.log`，`flags-tests1` 与 08 相同七组通过；新增请求断言覆盖 101 点曲线、RE 相邻音符、原生优先级和旧文件读取。未运行其他引擎音频测试。下一批处理输出设置与导入导出。退回 08 会撤销本层请求和入口调整，不应当作当前引擎选择政策。

### 10 USTX → HJPX 与声库选择

- 00 将歌曲名、轨道名、默认辅音速度与音符覆盖分开。01 对小数精度、音高折点、空轨顺序及并行准备有优势，但把默认速度写死到音符。10 保留这些 dev 路径，加上默认值来源标记、继承切换和撤销；兼读 00 的 `ustxDefaultVelocity`、`ustxVelocity`、`ustxVelocityAmbiguous`。同位置同 BPM 合并，不同 BPM 仍拒绝。旧 dev 文件未标明继承时不凭值相等猜测。
- 轨道和设置页均使用上游 `VoicebankFolderChooser`，记住声库父目录而非更改默认声库。选择后校验文档身份；沿用 dev 轻量轨道快照及异步音源索引。
- `ustx2.log`，16 线程 Check05，`ustx-tests2`：`--smoke-` 后接 `ustx-importer`、`ustx-pitch-corners`、`ust-fidelity`（不传探针）、`track-types`、`project-safety`、`save-point`、`wcs-dialect`、`auto-crossfade`，各用独立目录，共 8/8。未运行语音合成。尚未实测系统目录对话框；本层不提供 USTX 格式导出。退回 09 会失去上游字段兼容和目录历史入口，不改用户数据。

### 11 输出设置与路径失效

- 01 将找到的随附工具视作全局选择，设置页关闭与运行时选择可能不一致。按 00 区分实际配置和随附文件：仅有效显式路径可作为全局外部默认；空路径、失效路径回到 HiFisampler，随附工具仍供逐轨使用。手动 HiFisampler 不因重新检查自动切换，明确重新选择路径才切换。保留 dev 设置代次、播放图和独立导出会话，不清空整个渲染缓存。播放中不做定时切换。
- 保护检查发现面板变动，已恢复上游面板原字节，改由主窗口在面板回调中校验路径和文档身份；轻量轨道快照补齐 wavtool，MCP 先校验工具路径再修改轨道。重新构建 `output3.log` 16 线程 Check05，`output-tests3` 的 `--smoke-` 后接 `output-selection`、`bundled-resampler`、`isolated-export`、`ustx-importer`、`track-types`、`project-safety`、`save-point`、`wcs-dialect` 共 8/8。输出专项 15 个断言使用隔离设置与占位文件，不启动外部工具，不能证明模型可用或混轨正确。回退至 10 不还原磁盘偏好，实际偏好需自行备份，禁止覆盖用户配置。

### 12 整轨复制与副本隔离

- 00 通过轨道菜单复制，按父片段映射子 ID，重新绑定 UST 原始布局；01 只有片段复制与调音收藏。12 新增轨道菜单、轨头右键和时间线轨道区入口，共用 `ProjectModel::duplicateTrack`，不把 00 的交叉窗口引回 276。保留素材录音及注册 ID；新建轨道、片段、音符、源使用组和音高组身份。连接、虚拟组、逐跳曲线、交接区间、逻辑衔接、辅音恢复档案按 dev 根级结构复制。配对只读谱随调音轨复制，不单独复制；重写投影目标避免原谱出现两个调音归属。损坏的组或归档拒绝写入，整次复制只入一次历史。
- `duplicate2.log` 16 线程 Check05；`duplicate-tests2` 使用 `--smoke-` 加 `duplicate-track`、`native-consonant-merge-model`、`ust-fidelity`（无探针）、`ustx-importer`、`track-types`、`project-safety`、`save-point`、`auto-crossfade`、`output-selection`，9/9。验证副本改词、引用隔离、撤销重做、重新打开和复制后恢复原辅音。菜单手势、分析任务临界时刻和真实语音播放另验。退回 11 会移除复制命令，不删除已保存副本。

### 13 逐轨视图和选区

- 00 记录活动轨、缩放与左侧时间/顶部 MIDI；01 使用整窗缩放和上下独立滚动。13 按 00 字段读写 HJPX，保留 dev 上方时间线独立缩放滚动。切换时从模型单独读取一条视图，不为视图读写复制完整曲谱。文档身份校验防止同名旧轨覆盖；视图不进入音乐指纹、修订和撤销步骤。保存和恢复捕获前更新当前视图，恢复在定时到期时捕获而非每帧写入。
- 轨头切换按会话记忆可见音符，不触发点击定位；副本通过 12 的映射选择副本音符，不跨文档恢复选区。拼接、源编辑和注册模式不写入普通钢琴卷帘位置。暂未覆盖所有工具状态和窗口切换组合。
- `views1.log` 16 线程 Check05；`views-tests1` 的 `--smoke-` 加 `track-views`、`duplicate-track`、`native-consonant-merge-model`、`ust-fidelity`（无探针）、`ustx-importer`、`track-types`、`project-safety`、`save-point`、`auto-crossfade`、`output-selection` 共 10/10。回退 12 后不再记录视图，测试请使用工程副本。

### 14 联合颤音与曲线转换

- 00 按共用时钟识别同音连续组；01 的裁剪片段也有时钟。14 对新分组加显式标记，旧 0.31 按完整共享跨度识别，旧 dev 裁剪不自动合组。共用手柄、参数和实线切换；普通音符保留 dev 原转换路径。显式连接仅处理相关端点，受启用虚拟路由控制时拒绝整组转换，不做部分写入。
- 首测显示线偏差约 71 音分；只标记转换结果为手绘会导致请求偏差。最终让显式联合颤音与其转换后的手绘点一致遵循 dev 的用户音高优先规则，不关闭其他音符的自动限制。`vib4.log` 16 线程 Check05；`vib-tests4` 的 `--smoke-` 加 `joined-vibrato`、`track-views`、`duplicate-track`、`ust-fidelity`（无探针）、`ustx-importer`、`project-safety`、`save-point`、`auto-crossfade` 共 8/8。样例显示误差 0.00496 音分，请求误差 0.00306 音分以内，MLD5 转换前后 PCM 相对误差 0.00001726。非真实项目听感验收。退回 13 不支持组编辑。

### 15 虚拟单线颤音与工具切换

- 00 普通组按连续曲线拟合，01 的虚拟路由在唯一目标线上叠加一次颤音。替代 14 的全拒绝：按实际单线折点投影到音符，必要时调用 dev 原有组/逐跳编码器。在候选状态比较新旧折点并集，超 0.01 音分、无有效来源或无法编码则不提交编辑。切换工具取消未释放的拖动；过期确认不改工程。
- 首测在 0.50115 秒偏差 0.0347 音分，故保留原采样点而非放宽阈值。`virtualbake4.log` 16 线程 Check05，`virtualbake4-tests` 的 `--smoke-` 加 `joined-vibrato`、`track-views`、`duplicate-track`、`ust-fidelity`（无探针）、`ustx-importer`、`project-safety`、`save-point`、`auto-crossfade` 共 8/8。三音虚拟组 MLD5 两份 WAV SHA-256 同为 `22fba4f3b4c5e239e13e8ea519c972c9f98f386027785f7bf4fad9ff627545f3`，验证拖动、工具切换、撤销重做、重开及无效源拒绝。复杂自动滑音和逐跳编辑仍待专项，不据此承诺任意路由均可转换。退回 14 恢复原拒绝策略。

### 16 片段编辑范围与输出设置

- 00 可直接输入片段编辑长度；01 已有精确拉伸、裁剪和独立音频时钟，但重开会按外框裁短时钟。16 新增右键「编辑…」和静音，复用 dev 的输出面板和上游参数验证；不改拉伸/裁剪入口。编辑长度只改外框，不挪音符、不拉伸录音。保留音频起点、时长与非线性映射。只读谱禁改；对话框校验修订号、工具路径和模型，长度与整轨输出一次提交和撤销。
- `clip2.log` 16 线程 Check05；`clip-tests2` 的 `--smoke-` 加 `clip-length`、`track-views`、`duplicate-track`、`ust-fidelity`（无探针）、`ustx-importer`、`project-safety`、`save-point`、`auto-crossfade`、`output-selection` 共 9/9。包含原生、UTAU、DiffSinger、伴奏的范围模型，非语音合成验证。退回 15 前先保留工程副本，旧版重存可能截断已隐藏的音频映射。

### 17 多片段来源与替换校验

- 00 先将父片段中的音符换算到子片段局部坐标，语音源另开模式对应的 OTO 编辑器。01 有素材变体和替换事务，但部分调用会退回父文件；05 未处理合并区域的源范围。17 复用 dev 的 `nativeClipClock` 与 `nativeNoteSourceTiming`，优先保留显式变体与发音身份。明确失效或重复的子片段 ID 均拒绝，无 ID 且只有一个子片段才允许旧工程回退。播放展开逻辑不作为编辑依据。
- 手动选材加载、校验和提交完成前检查文档身份，保留 dev 对同文档无关分析更新的容忍。UTAU 音源查找使用受管理任务和文档、修订、请求序号检查，按经典/界/谋打开上游语音编辑器，不走原生 OTTO 发布。
- `owner1.log` 16 线程 Check05；`owner-tests1` 的 `--smoke-` 加 `material-owner`、`material-source-replacement`、`adjacent-pronunciation`、`variant-asset-ui`、`clip-length`、`track-views`、`duplicate-track`、`project-safety`、`save-point` 共 9/9。来源专项 10 项覆盖非线性偏移、显式切片、歧义、撤销重做和保存重开；未验真实声库、异步选区突变和合成。退回 16 恢复旧定位逻辑，不更改用户素材。

### 18 DiffSinger 局部实参与音高参考

- 00 的 `setTrackEditingType` 明确区分选择声库与切换编辑器；01 与 17 缺这个模型入口。18 保留 dev 的 MLD5 默认方案，不引入独立 LLSM2。清空声库不改变编辑器；显式切换后按目标类型处理不兼容目录，可一次撤销。UI/MCP 接线尚待完成。
- 00/01 的 `applyDiffSingerParameters` 会先清空整音实参。18 只替换返回通道的 REF/AUTO/ABS/PTS，留住其他通道、偏移与其他引擎的数据，空列表保留主动解除冻结语义。批次验证拒绝过期、目标缺失、重复通道与只读谱；禁止普通编辑改写自动层。未动受保护的语音推理与请求入口。
- 首轮 4 组失败：旧夹具把清空或选择声库当成切换类型；采用 00 的手柄与参考线断言，其他夹具明确切换类型，保留原判断；二轮工具栏仍用原数据，改为复用转换后的快照。`dsparam3.log` 16 线程 Check05，`dsparam-tests3` 的 `--smoke-` 加 `diffsinger-parameters`（无声库）、`diffsinger-expressions`、`diffsinger-pitch-offset`、`diffsinger-pitch-handles`、`diffsinger-pitch-reference`、`diffsinger-pitch-restore`、`wcs-dialect`、`output-selection`、`project-safety`、`save-point` 共 10/10。不代表真实模型预测、历史播放或合成。退回 17 后不要对含多通道实参的工程做局部重算。

### 19 编辑器切换菜单和布局

- 00 统一算法框切换编辑器，01 按轨道类型裁剪算法框且 DS 隐藏该框。沿用 18 的 `setTrackEditingType`，在轨道菜单、轨头及时间线右键加入五种选择，保留 dev 原生工具组和默认 MLD5。UTAU 模式切换不再附带绑定全局目录；后台预测、源编辑等状态禁止切换。轨头区分 DS 与谋模式，不再将 DS 显示为谋•UTAU。
- 初次构建更正 JUCE 菜单布尔字段；首测旧夹具查找已隐藏的独立原生按钮，改查 dev F2/F4/F5/F6 工具及动作。窄屏原有 DS 信息移出后无菜单文字，改为更多菜单分组标题，宽屏优先展示语言/歌手。`editor4.log` 16 线程 Check05，`editor-tests4` 的 `--smoke-` 加 `track-editing-interfaces-ui`、`track-views`、`duplicate-track`、`clip-length`、`diffsinger-parameters`、`diffsinger-pitch-reference`、`diffsinger-pitch-restore`、`output-selection`、`project-safety`、`save-point` 共 10/10。未做实际声库合成。退回 18 保留模型，无新增切换菜单。

### 20 DiffSinger 历史试听与选区隔离

- 00 在控制线程合并已完成的选区音频，01 与 19 用访问过的音符 ID 重建请求。20 在 dev 准备线程中合并 DS 已就绪的音频，重叠区按后选覆盖，不叠加。仅最终发布时交换历史，保留异步代次检查。完整谱面、声库、文档、音符标识及片段绝对位置参与校验；导出不读试听历史。未改 DS 模型服务及原生 DSP。
- 初测空工程仍读旧显示，夹具补调用与编辑器一致的 `refreshUtauWaveforms`。`dshist2.log` 16 线程 Check05，`dshist-tests2` 的 `--smoke-` 加 `ds-history-fixture`、`track-editing-interfaces-ui`、`track-views`、`duplicate-track`、`clip-length`、`diffsinger-parameters`、`diffsinger-pitch-reference`、`output-selection`、`project-safety`、`save-point` 共 10/10。11 项历史夹具使用预制缓冲区，不启动 DS 推理。真实声库连续框选、失败返回、清空选区后空格播放和混轨留作最终验收。退回 19 取消历史音频复用。

### 21 UTAU 空歌词试听与导出隔离

- 00 有逐轨钢琴开关、无选区首次播放及空歌词静音导出。01 未接入；20 已有上游经典后端，仍缺共享请求与 HiFisampler 的接线。21 复用 00 语音分支七段改动，保留 dev NSF 原生实现、异步准备和独立导出。轨头、片段和时间线菜单共用开关，旧工程默认开；首播附加可发声的空歌词，不扩展手动框选，不给 DS 加钢琴。区分空歌词与缺失样本，不找回缺音或更改 OTO、重采样器、wavtool、四区拉伸。
- `piano2.log` 16 线程 Check05；`piano-tests2` 的 `--smoke-` 加 `ds-history-fixture`、`track-editing-interfaces-ui`、`track-views`、`ust-fidelity`（无探针）、`ustx-importer`、`clip-length`、`diffsinger-parameters`、`output-selection`、`project-safety`、`save-point` 共 10/10。验证开关、冷重开、撤销、缓存变化、静音与只读边界以及预制试听缓存被拒绝导出。未运行钢琴或语音合成，真实导出留到最终验收。退回 20 不保留新开关。

### 22 UTAU 跨片段音高请求

- 00 的 `prepareVoicebankPitch` 为同轨请求共用投影，01 和 21 在 `makeUtauRequest` 重建投影，经典 UTAU 送出前还会清空连续读取器。22 保留 dev 投影精度和异步准备，每轨按需创建一次上游计划，按绝对起点绑定相接非休止音符。CVVC 展开与 DS 偏移不重复叠加。逐音辅音速度优先于轨道继承的实现已经一致，不改 OTO、重采样器、wavtool、四区拉伸。手绘优先与 UST 接管另列，不将当前投影等同于 00 全部行为。
- `voiceplan2.log` 16 线程 Check05，`voiceplan-tests2` 的 `--smoke-` 加 `host-pitch-projection`、`ds-history-fixture`、`track-editing-interfaces-ui`、`ust-fidelity`（无探针）、`ustx-importer`、`diffsinger-parameters`、`diffsinger-pitch-offset`、`output-selection`、`project-safety`、`save-point` 共 10/10。音高投影 58 项，含三模式、跨片段、重定位、空歌词和间隙、旧请求持有及速度失效。仅请求与编辑测试；退回 21 取消整轨绑定。

### 23 UST Mode 2 前导弯音

- 00 的 `hasUstPitchLead` 识别原始负 PBS，01 和 22 在相接前音结束前仍只读前音本身。23 将前导部分投影到它覆盖的连续音符，保留 dev 的点数上限、原始数据与显式连接优先级。钢琴卷帘同步裁掉已接管的前音显示与手柄，限制拖动边界。已手绘支持点和手动轮廓不按导入弯音处理；未把普通相邻控制点插值一并替换。
- 文件夹具首测误用默认原生目标，跨两音及重开两项失败；改为显式导入 UTAU，不改变原生默认值。`ustlead3.log` 16 线程 Check05，`ustlead-tests3` 的 `--smoke-` 加 `host-pitch-projection`、`ds-history-fixture`、`track-editing-interfaces-ui`、`ust-fidelity`（无探针）、`ustx-importer`、`diffsinger-parameters`、`diffsinger-pitch-offset`、`output-selection`、`project-safety`、`save-point` 共 10/10。投影 74 项，含文件回写字节一致；未运行语音合成。退回 22 移除派生接管范围，不修改工程字段。

### 24 相邻 UTAU 手绘点优先

- 00 的 `UtauPointCurve.h` 在 23 已有但未接入。01 和 23 的固定接缝过渡不区分相邻手绘点。24 在 UTAU 主机路径按实际端点插值，保留极短折点、百万点上限与显式连接优先。卷帘显示不外延至仅供渲染器读取的区域，自动手柄只保留未被手绘覆盖的部分。同拍音高偏移可读写且不新增发音；辅音拆合操作另批。
- `pointfirst2.log` 16 线程 Check05，`pointfirst-tests2` 的 `--smoke-` 加 `host-pitch-projection`、`ds-history-fixture`、`track-editing-interfaces-ui`、`ust-fidelity`（无探针）、`ustx-importer`、`diffsinger-parameters`、`diffsinger-pitch-offset`、`output-selection`、`project-safety`、`save-point` 共 10/10。投影 85 项：原生保留 dev 固定包断言，UTAU 采用上游独立三次插值判据，非手绘导入夹具明确添加来源。未做合成。退回 23 前保留带同拍节点的工程副本。

### 25 同拍拼字音符合并与插入

- 00 为 UTAU 同拍零时长前缀保留元音，01 与 24 使用普通合并，会清空歌词和曲线并多算 0.01 秒。25 在 `mergeNotes` 复用 `mergeUtauPitch`，仅删除前缀，保留元音 ID、手绘点、颤音与选区；显式连接端点拒绝删除。`insertPrefixNote` 清除旧的虚拟起音并复制速度、精确值及歧义标记。未改原生辅音档案和普通音符合并。
- `prefixpair1.log` 16 线程 Check05；`prefixpair-tests1` 的 `--smoke-` 加 `prefix-pair`、`host-pitch-projection`、`ds-history-fixture`、`track-editing-interfaces-ui`、`ust-fidelity`（无探针）、`ustx-importer`、`diffsinger-parameters`、`diffsinger-pitch-offset`、`project-safety`、`save-point` 共 10/10。移入 00 `PrefixVelocitySmoke.h` 的模型与菜单用例，适配 dev 速度字段。12 种模式/速度组合，9 次各 2233 个投影采样最大差 0 音分。未执行真实声库合成或鼠标标记测试。退回 24 后勿用普通合并替代保真拼字合并。

### 26 拼字标记与辅音右键菜单

- 00 在独立标记上优先选取拼字，01 和 25 仅按音符网格打开菜单。26 复用上游标记几何和绘制，适配 dev 注册视图、音量和 FLAG 编辑区、原生工具与多选逻辑。语音辅音覆盖前音时先按实际发声区域拾取，空白尾部仍可用网格。三种 UTAU 模式均测试六种工具、Shift/Ctrl、右键、多标记和双击歌词，不写音乐数据。
- 新增 DS 右键测试初次未设置声库目录，无法建立音素显示区；补独立空目录和预制音素后通过。`badge3.log` 16 线程 Check05；`badge-tests3` 的 `--smoke-` 加 `prefix-pair`、`host-pitch-projection`、`track-views`、`track-editing-interfaces-ui`、`ust-fidelity`（无探针）、`ustx-importer`、`diffsinger-parameters`、`clip-length`、`project-safety`、`save-point` 共 10/10。真实声库、不同缩放屏幕及高密度拖动待验。退回 25 不改变工程数据。

### 27 DiffSinger 局部预测与实时 MCP 选区

- 00、01 和 26 的实时命令检查静音片段，但未排除请求实际跳过的无音高音符；局部菜单还会在选区清空后按整轨处理。27 在窗口和实时入口复用 `validateDsScope`，局部与整轨分开，过期弹出菜单不写入；实参清除只作用于有效目标，保留偏移。`editor_select` 先核对指定轨道与所有音符再修改焦点。未改受保护 DS 推理服务。
- `scope2.log` 16 线程 Check05；`scope-tests2` 的 `--smoke-` 加 `ds-scope`、`ds-history-fixture`、`host-pitch-projection`、`track-views`、`track-editing-interfaces-ui`、`diffsinger-parameters`、`diffsinger-pitch-offset`、`clip-length`、`project-safety`、`save-point` 共 10/10。19 项范围测试通过，含进程内 `tools/call` 拒绝路径、请求上下文、清除及撤销；非外部桥接、真实推理或合成验收。退回 26 后局部命令需特别注意空选区。

### 28 实时播放与准备版本

- 00 停止命令复用窗口停止入口；01 与 27 的实时入口在取消之前轮询，且没有校验 dev 异步准备版本。28 在 GUI/MCP 共用停止逻辑，保留工具栏归零与远程停止保留位置的差别。播放与准备任务绑定工程身份和准备代次；过期、取消、选区改变或本地混音已接管时不启动播放。取消实时等待不强行中止共享的 GUI 准备或独立导出。播放范围在设备可用后才设置。
- `transport1.log` 16 线程 Check05；`transport-tests1` 的 `--smoke-` 加 `mcp-transport-guard`、`ds-scope`、`ds-history-fixture`、`host-pitch-projection`、`track-views`、`track-editing-interfaces-ui`、`diffsinger-parameters`、`clip-length`、`project-safety`、`save-point` 共 10/10。任务专项 10 项，使用空工程和进程内请求，不启动实际设备或语音合成。外部连接、实际播放和长写入取消待验。退回 27 失去新代次与停止优先保护。

### 29 DiffSinger 迟到任务与工程隔离

- 00、01 和 28 的 DS 回调共用取消标记，没有实时 DS 任务超时检查。29 在 `checkLiveDsJobs` 校验文档、修订、焦点和局部选区，轮询到期请求取消并保留失败原因；音素与能力查询在回调前复查。模型生成仍使用受保护的原版回调和修订保护，不承诺两次轮询之间的硬截止。窗口和 MCP 换工程统一撤销旧请求、重置能力检查并按文档身份拦截迟到波形，避免相同音符 ID 的预测串入新工程。
- `dsjobs2.log` 16 线程 Check05；`dsjobs-tests2` 的 `--smoke-` 加 `ds-jobs`、`mcp-transport-guard`、`ds-scope`、`ds-history-fixture`、`host-pitch-projection`、`track-views`、`track-editing-interfaces-ui`、`diffsinger-parameters`、`project-safety`、`save-point` 共 10/10。模拟过期时间戳，不测速度；12 项任务断言及新旧图发布检查通过。外部桥接、真实模型和取消临界点待验。退回 28 后不再提供上述超时与波形保护。

### 30 旧 WCS 混合参数与 USTX 导出边界

- 00 更新记录明确 NG/NC 是旧噪声控制，不等于新 Mg/Mc。08 至 29 遇到 NG/NC 时严格解析器拒绝整个字符串；30 只在工程兼读时跳过这两个无 dev 音色通道的标量，保留原文与未截断曲线值，不猜测声音含义，不修改受保护的后端。其他非法组合仍整体拒绝，已有 dev 音色或显式清空优先。
- 00、01、29 的 `ProjectModel::exportUst` 均只调用 `ustexchange::write`，无 USTX 写入器。USTX 导入标记 `voice_parts[…].notes[…]` 不是 UST 段落。30 在导出快照中分离归档，生成单轨 Mode 2 UST，阻止向 .ustx 写入 UST；不承诺无损转换。首轮检查发现继承速度为空，现将有效整数速度写入 UST，工程保留小数原值。
- `compat2.log` 16 线程 Check05；`compat-tests2` 的 `--smoke-` 加 `wcs-dialect`、`ustx-importer`、`ust-fidelity`（无探针）、`prefix-pair`、`host-pitch-projection`、`ds-scope`、`diffsinger-parameters`、`output-selection`、`project-safety`、`save-point` 共 10/10。包含旧新参数混用、非法串、保存重开、源文件保护、转换后重新导入。未合成；回退 29 不应从 USTX 归档导出 UST。

### 31 原生时间手柄

- 00 单击加点、右键解除；01 和 30 支持多点、双击添加和恢复、起音速度、前置辅音及局部非线性时钟。31 保留 dev 模型及 F5 工具组，新增单击和直接按下拖动，鼠标释放才写入，双击第二次不删除刚加的点。起音目标在按下时捕获，换选区不写；批量重复或非法坐标拒绝。右键同步清理裁剪时钟中的恢复标记。保留 HS-TimeHandles 许可。
- `pin2.log` 16 线程 Check05；`pin-tests2` 的 `--smoke-` 加 `time-handles-mld5`、`track-views`、`track-editing-interfaces-ui`、`clip-length`、`material-owner`、`host-pitch-projection`、`mcp-transport-guard`、`prefix-pair`、`project-safety`、`save-point` 共 10/10。包含源坐标、恢复、组合失败回滚、重开、滑块与 MLD5 起音实测。不运行多引擎入口。退回 30 仍可双击添加，失去单击与本批保护。

### 32 跨工具手势取消

- 00 切工具取消画音符及部分拉伸，01 和 31 仅切往部分时间/分离工具才完整清除拖动。32 共用 `cancelToolGesture`，保留 dev 异步时间预览取消、虚拟连接与 CVVC 预览恢复，取消未完成的音符、点组、擦写及框选状态。切工具不清音符选区，换轨时按旧规则清理；相同工具不取消当前操作。源标记回滚只通知预览，不提交。
- `gesture2.log` 16 线程 Check05；`gesture-tests2` 的 `--smoke-` 加 `time-handles-mld5`、`track-views`、`track-editing-interfaces-ui`、`clip-length`、`material-owner`、`host-pitch-projection`、`mcp-transport-guard`、`prefix-pair`、`project-safety`、`save-point` 共 10/10。验证移动切往五类工具、缩放、时间锚点、切轨、源编辑、Esc、画音符中断及正常提交撤销；仅 MLD5 合成。真实多窗口和源标记联动待验。回退 31 无工程格式变化。

### 33 异步选材视图归属

- 00 `MainComponent.cpp` 对后台选材不调用 `focusNote`；01 与 32 的 `MainMaterialSourcePicker.inc` 在提交后无条件恢复选区。33 在打开时独立捕获轨、片段、主音符、选区和文档，不以排序后的替换目标代替原视图；查询、预览、滚轮续步、弹窗聚焦和歌词恢复检查归属。确认的最终替换仍按原音符绑定完成并安排分析，不回抢新选区。上下文预览副本用独立文档号，迟到时复查真实工程。
- `picker-view2.log` 16 线程 Check05；`picker-view-tests2` 的 `--smoke-` 加 `material-owner`、`track-views`、`track-editing-interfaces-ui`、`clip-length`、`host-pitch-projection`、`mcp-transport-guard`、`prefix-pair`、`project-safety`、`save-point` 共 9/9。18 项归属与模拟会话检查；未运行带速度统计的大库测试、不合成。真实弹窗、连续滚轮、后台提交与试听待验。回退 32 无工程格式变化。

### 34 逐段滑音和实体重叠接缝

- 00 `ProjectModel::setConnectionPitchCurve` 处理连接曲线；01 和 33 可逐段编辑但 `generateNativeVirtualPitch` 只接受整组。34 复用 dev 完整链规划及停留预算，按准确两端 ID 只写目标段；连接点菜单确认后提交，换工程、轨道、工具或修订失效。保留原整组命令、相邻手绘、显式确认与撤销。
- `hoplocal1.log` 首测 8/9：实体重叠已有曲线中点应同为 62，独立音符限制却使请求成为 60.621395/63.423988。将有效实体重叠曲线区间纳入既有共享保护，保留区外限制和原断言，新增 19 帧双侧对照。`hoplocal2.log` 16 线程 Check05；`hoplocal-tests2` 的 `--smoke-` 加 `native-virtual-generate-pitch`、`native-virtual-pitch-edit`、`native-virtual-pitch-plan`、`native-virtual-pitch-request`、`native-transition-shape`、`track-views`、`host-pitch-projection`、`project-safety`、`save-point` 共 9/9。未运行多引擎音频验证，真实交互、听感待验。退回 33 已存逐跳控制仍可读，但不再有单段生成命令。

### 35 虚拟拼接组增量历史

- 00 `ProjectModel::saveClipLocked/transferHistory` 有局部历史，01 和 34 `pushUndoLocked` 保存整工程。35 复用 dev 撤销栈与保存点，针对单组音高、重新生成、启用、联动、接缝及钢琴卷帘局部曲线只保存该组，按组、轨道和端点序列校验后交换。结构变更与跨组编辑仍走全量路径。保留自动选材的移动语义和 24 步上限。晚到 DS 预测不因单组撤销被回滚，也不能错误恢复旧保存点。
- `history2.log` 16 线程 Check05；`history-tests2` 的 `--smoke-` 加 `native-virtual-pitch-edit`、`native-virtual-generate-pitch`、`native-virtual-pitch-request`、`track-views`、`clip-length`、`material-owner`、`host-pitch-projection`、`project-safety`、`save-point`、`ds-history-fixture` 共 10/10。含模型预测注入、历史分支、过期编辑及上限；未测性能或真实推理。退回 34 不改变工程格式，恢复全量历史。

### 36 片段字段历史与分析中静音

- 00 `ProjectModel::saveClipLocked` 保存整个片段，01 和 35 片段混音使用整工程历史。36 `saveClipFieldLocked` 仅记录对应字段，长度和同时指定的输出工具仍为一项，`transferHistoryLocked` 按轨和片段 ID 定位，不交换音符、源音高或分析状态。`ClipData::requestedMute` 将用户意图与分析期间强制静音分开，菜单和时间线共用，渲染仍读取实际静音。
- `clipdelta2.log` 16 线程 Check05；`clipdelta-tests2` 的 `--smoke-` 加 `clip-length`、`native-virtual-pitch-edit`、`native-virtual-generate-pitch`、`native-virtual-pitch-request`、`track-views`、`material-owner`、`host-pitch-projection`、`project-safety`、`save-point`、`ds-history-fixture` 共 10/10。预制源音高经正式分析接收入口写入，七次撤销和重做均保留引用；覆盖菜单勾选、非法数值、重复 ID。未合成，真实并发待验。退回 35 恢复片段全量历史，无工程格式变化。

### 37 音符响度字段与多选滑块

- 00 `ProjectModel::setNoteGains` 有带修订的批量接口；01 和 36 `setNoteGain` 只写主音符并保存全工程。37 单音与主窗口多选音量复用 `setNoteGains`，保留 dev 单音快速刷新、静音前增益、共享包络基准和 CVVC 分区。`saveLevelsLocked` 只记对应响度数据，恢复前先定位全部音符，拒绝失效批次。滑块以当前 dB 值统一设置选中音符，拖动结束一次提交。
- `leveldelta2.log` 16 线程 Check05；`leveldelta-tests2` 的 `--smoke-` 加 `clip-length`、`native-virtual-pitch-edit`、`native-virtual-generate-pitch`、`native-virtual-pitch-request`、`track-views`、`material-owner`、`host-pitch-projection`、`project-safety`、`save-point`、`ds-history-fixture` 共 10/10。验证多音滑块、切换选区拒绝、迟到源分析、静音记忆、五步撤销重做及保存点。未合成，实际窗口与真实并发待验。退回 36 恢复单音增益入口与整工程历史。

### 38 结构撤销和源分析缓存

- 00、01、37 的 `setNativeTrimSourceAnalysis` 和 `completeMaterialSourceAnalysis` 共用按文件 SHA 的缓存。38 分离普通裁剪与精确选材缓存；普通缓存仅在原文档待分析片段复用，通过 dev 的分阶段映射和写入前 SHA 复核。`scheduleAnalysis` 保留已注册缓存签名优先，区分任务来源与文件版本；导入仍需语义音符。新文档清空，手动替换的同文档内部草稿保留精确缓存。撤销本身不读磁盘、不调用分析。
- `trimcache3.log` 16 线程 Check05；`trimcache-tests3` 的 `--smoke-` 加 `material-source-replacement`、`clip-length`、`native-virtual-pitch-edit`、`native-virtual-pitch-request`、`track-views`、`material-owner`、`host-pitch-projection`、`project-safety`、`save-point`、`ds-history-fixture` 共 10/10。预制事实验证撤销后模型显式恢复、重做、同路径字节变化、旧文档与票据隔离；未启动模型推理或音频合成，真实线程调度待验。退回 37 恢复旧缓存，不改工程格式。

### 39 导入分析中复制片段和轨道

- 00 有整轨及片段复制，01 只有片段复制，38 的窗口只给仍在接收的整轨副本转接导入任务。39 `ProjectModel::duplicateClip` 可返回身份映射，`MainComponent::linkCopiedAnalysis` 统一整轨、片段和粘贴转接，保留原始导入时的音符集合。任务已取走列表但回调未交付时，副本在原执行器重新校验源字节后复用结果。`setClipAudioAnalysis` 拒绝不同片段身份；`setClipNotesIfEmpty` 防止多次导入相同分析结果产生重复音符 ID。
- `multianalysis1.log` 16 线程 Check05；`multianalysis-tests1` 的 `--smoke-` 加 `material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`native-virtual-pitch-edit`、`track-views`、`host-pitch-projection`、`project-safety`、`save-point`、`ds-history-fixture` 共 10/10。模拟任务验证去重、四个位置独立身份、过期文档及手绘保护，不启动推理或合成。真实异步收尾和再次连续复制待验。退回 38 不改工程格式。

### 40 导入分音的持久化和恢复

- 00 `ProjectModel::finishImportLocked` 会使已保存的空片段失效；01 与 39 的 `setClipNotesIfEmpty` 仅广播变化，恢复计时器与关闭检查可能漏掉新音符。40 对首次生成乐谱更新修订和保存身份，不增加撤销步骤；前后历史中同片段、同录音和相同局部时钟的空位置共享一份不可变分音结果，按需还原，遇到替换、删除或手绘边界停止。普通源音高缓存刷新仍不算乐谱编辑。
- `importdirty2.log` 16 线程 Check05；`importdirty-tests2` 的 `--smoke-` 加 `project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`native-virtual-pitch-edit`、`track-views`、`host-pitch-projection`、`ds-history-fixture` 共 10/10。预制分音、实际异步写入隔离目录，验证恢复更新、旧保存不可批准关闭、重新保存、跨来源拒绝和混合历史；无真实推理。退回 39 不改变磁盘格式，分音后应主动保存。

### 41 分析收尾的连续复制

- 00、01 的 `MainComponent::scheduleAnalysis` 在完成回调移除任务，40 对晚到副本仅补发一批，补发期间的复制无法继续登记。41 `deliverCopiedAnalysis` 在消息线程截取追加名单，后台按批校验文件和文档、复用原分音结果，直到确认没有新接收者才移除任务和递减计数。取消或换工程不再报告旧任务成功。保留原注册缓存和分析执行器。
- `delivery1.log` 16 线程 Check05；`delivery-tests1` 的 `--smoke-` 加 `analysis-delivery`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`native-virtual-pitch-edit`、`track-views`、`host-pitch-projection` 共 10/10。实际后台队列、预制分音，两批四个独立音符及任务注销、取消、换工程、文件字节变化等 7 项通过。不运行真实推理、合成或性能测试。退回 40 不改变工程格式。

### 42 TTS 插件定位和文件传输

- 01、41 无 00 的 TTS 模块。按 00 Git blob 核对 `TtsGeneratorPlugin.cpp`（a1336e34）、头文件（34fe296e）、`TtsPluginLocation.h`（9aa5de7d）和 `tools/tts-plugin/hachi_bridge.py`（416a6826）。实现以 `.inc` 单次纳入 dev `AssetManagerComponent.cpp`，保留独立工作台进程、便携优先和外部设置回退。抽出同一会话建立和收件路径用于测试；拒绝软链接音频及父目录。尚未接通正式 UI 和工程素材目录，未引入安装包或模型。
- `ttsbridge1.log` 首次编译遇到本地 JUCE 空 File 赋值歧义，改显式类型。`ttsbridge2.log` 16 线程 Check05；`ttsbridge-tests2` 的 `--smoke-` 加 `tts-transfer`、`analysis-delivery`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`track-views`、`host-pitch-projection` 共 10/10。宿主 13 项；另用 Python `-B` 和静音 WAV 核对发送快照、模拟回执、保留原件、切工程拒绝。未启动 Python 工作台或合成。退回 41 移除协议与夹具，无工程格式变化。

### 43 工程素材目录与全局库并存

- 00 `AssetManagerComponent` 使用 `materialBrowserState` 和临时会话，01、42 只保存全局目录和临时工程声库。43 保留 dev 全局注册，单列工程目录，按路径合并显示但不自动提升至全局。保存点、历史和 HJPX 保留浏览器状态，不写入运行时会话号。搜索、清单及注音后台回调核对代次。00 隐藏项原数据保留，显示行为待接。退回 42 不再写工程目录字段，勿用旧层覆盖新文件。
- `browser2.log` 16 线程 Check05；`browser-tests2` 的 `--smoke-` 加 `tts-transfer`、`material-format-auto`、`material-root-registration`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`track-views` 通过。`project-voicebank-assets` 两轮均前 25 项通过、末 5 项失败，合计 9/10。00、01、42 `setOtoImportKind` 均明确忽略手动选择，而旧测试断言手动 3/4 可持久化；`material-format-auto` 要求手动无效且通过。不修改 OTO、不改断言，留 QA 决策。未启动工作台或合成。

### 44 TTS 菜单及已保存工程的 WAV 注册

- 00 `AssetManagerComponent::openTtsGenerator/importGeneratedAudio` 使用菜单 21。01、43 的 21 已用于日语自动标注，因此 44 使用 22，保留轻量版入口条件和五语文本。主窗口按当前工程会话与已保存路径提供“无中生有”目录。只注册工程文件夹，不提升至全局、不触发 OTO 迁移或生成假注音。目录锁、重名分配及拒绝注册时只删除新副本。未保存工程暂提示先保存，后续接暂存和迁移。
- `ttsregister1.log` 16 线程 Check05；`ttsregister-tests1` 的 `--smoke-` 加 `tts-transfer`、`material-format-auto`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`track-views` 共 10/10。33 项 TTS 与浏览器断言，含预制 WAV、登记、重开、更换目标、回滚和旧会话拒绝。43 的旧手动 OTO 测试失败未解决；未启动工作台或合成。退回 43 保留浏览器状态，移除工作台入口。

### 45 TTS 暂存与首次保存

- 00 `TtsMaterialMove.h`（42a86c03）和 `saveWithPendingTts` 为同步迁移，01 和 44 的 `saveProjectAsync` 冻结快照后台写入。45 保留 dev 后台保存，迁移副本与工程文件均成功才更新当前文档及完整历史中的路径，拒绝跨文档接管。保留原暂存供恢复和未结束读取，不照搬递归清理。失败按本次复制清单回滚，不删除无关新增文件。普通另存不移动已保存的录音。
- `ttsmove2.log` 16 线程 Check05；`ttsmove-tests2` 的 `--smoke-` 加 `tts-transfer`、`material-format-auto`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`track-views` 共 10/10。预制 WAV，含重名、写入失败、嵌套片段、两向历史、会话失效与外部新增文件保护。实际关闭、恢复后再保存与工作台未验；43 冲突仍保留。退回 44 不要删除暂存目录。

### 46 TTS 暂存导出与恢复

- 00 `TtsMaterialExport.h`（529c4e02）与 `askToKeepTtsMaterials` 在放弃工程后询问录音去向，01、45 只有工程确认。46 保留 dev 单一关闭确认和旧保存点拒绝，在已有暂存 WAV 时追加独立选择，后台导出副本并在完成时复核工程；不另存不删原件。恢复文件保留暂存 ID，工作台会话重新生成；正常工程不保存恢复 ID。
- `ttsexport2.log` 16 线程 Check05；`ttsexport-tests2` 的 `--smoke-` 加 `tts-transfer`、`material-format-auto`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`track-views` 共 10/10。含实际弹窗回调、取消、过期拒绝、独立导出重名和嵌套拒绝、二次恢复。未运行真实工作台、系统选目录或合成。43 冲突未解决。退回 45 后需另行保留暂存位置。

### 47 素材浏览器的工程级隐藏

- 00 `AssetManagerComponent` 支持 `hiddenFolders/hiddenAudio`；01 只有取消登记，46 保留了字段但未按字段过滤。47 右键隐藏是工程视图操作，区别于 dev 全局移除。树与搜索使用相同过滤条件，显式重新登记只恢复该目录下的录音；TTS 导入只重新显示目录。保留音符绑定及磁盘文件，过期菜单不跨工程写入。
- `hidden1.log` 16 线程 Check05；`hidden-tests1` 的 `--smoke-` 加 `tts-transfer`、`material-format-auto`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`track-views` 共 10/10。含隐藏、同目录其他录音、搜索、重开和拒绝回滚。未合成；43 旧断言待 QA。回退 46 不过滤隐藏路径。清理仅限本会话 replay27–36 的干净临时检出；原分层补丁、树号及验证记录保留，可另选空目录复现。

### 48 工作台适配源码与资源

- 00 `tools/tts-plugin` 17 个源文件及资源，01 无此目录，47 仅有桥接客户端。按 Git blob 复核 17 项及插件说明，保留现有客户端，恢复上游工作台适配、候选布局和裁剪、音色预设、验收脚本、两个图标及配套维护源码。安装与便携脚本仅作源码保留，未运行，未带入模型、解释器、生成物或私人数据。00 本身不含 `studio.py` 等外部工作台本体。修复未补零候选行排序、无效时长和 Python 3.10 文件摘要兼容，说明按 46 的保留原件策略更新。
- `ttshelpers1.log`：`python -B tools/tts-plugin/test-offline.py` 6/6，读音、设备列表为夹具；检查适配文本、预设设置和资源，不运行合成或安装。`workbench1.log` 16 线程 Check05 增量检查无 C++ 重编；`workbench-tests1` 的 `--smoke-` 加 `tts-transfer`、`material-format-auto`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`material-source-replacement`、`clip-length`、`track-views` 共 10/10。真实工作台、模型及声学特征待验，43 冲突未解决。退回 47 仅移除本层配套源码与资源。

### 49 插件宿主及跨屏工作区

- 00、01、48 的 `backend/MelodyneProvider.cpp`（935e19d8）与头文件（8120e88e）相同，三版均开启 `JUCE_PLUGINHOST_VST3`。保留 dev 实现，不启动外部插件。00 `WindowLayout.h`（7f9a8fdf）提供工作区、边框和缩放约束；01、48 有位置记忆和 760×460 紧凑布局。49 在恢复位置后校正边界，换屏异步调整，保留最大化、最小化和普通拖动。公共非模态窗口仍由 `ModelessWindows` 管理，模态入口按可用空间缩放。
- `winfit1.log` 16 线程 Check05；`winfit-tests1` 的 `--smoke-` 加 `track-views`、`tts-transfer`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`clip-length` 共 8/8。新增 6 项逻辑坐标断言，覆盖任务栏、手动位置、负屏、小屏及对话框；未测真实显示器热插拔、插件和合成。43 冲突仍保留。回退 48 不改偏好设置格式。

### 50 参数轨底部标签

- 00 `ParameterLaneTabs.h`（0e99bcab）提供添加、切换、关闭和偏好记忆，01、49 只有工具栏且右下角有五个缩放按钮。50 复用 `setEnvelopeLane` 和原工具入口，保留 DS 偏移入口、WCS 能力和源编辑限制，给缩放按钮留位并调整卷帘绘图及拾取边界。过小区域隐藏标签，原工具栏仍可用。
- `tabs2.log` 16 线程 Check05；`tabs-tests2` 的 `--smoke-` 加 `track-views`、`track-editing-interfaces-ui`、`diffsinger-parameters`、`tts-transfer`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track`、`clip-length` 共 10/10。验证标签启闭、偏好、编辑工具、819×486 和 1340×820 的滚动条及缩放避让、WCS 切换。实际多屏与声库待验，43 冲突未解决。退回 49 不改变工程格式。

### 51 轨头与片段的精确混音输入

- 00 `DecibelGainDialog.h`（1ed6e32c）、`PanValueDialog.h`（dfc4fd5d）支持精确数值，01 和 50 的轨头仅拖动，片段输入舍入一位并把 -60 dB 当静音。51 保留 dev 轨头和片段旋钮，按实际显示位置分流读数点击，增加选区与修订保护；-120 dB 和零增益分开，时间线极低电平不再显示为静音。未动输入直接确认沿用原值。
- `mixinput2.log` 16 线程 Check05；`mixinput-tests2` 的 `--smoke-` 加 `clip-length`、`track-views`、`track-editing-interfaces-ui`、`tts-transfer`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`duplicate-track` 共 9/9。含读数点击、滑轨拖动、过期拒绝、分贝和声像合法范围及静音边界。未合成，实际听感和系统交互待验。43 冲突保留；退回 50 不改变工程格式。

### 52 轨道拖放排序与参考谱

- 00 `TrackListComponent` 标题拖动 → `ProjectModel::moveTrackBefore` 只移动单行，01 与 51 无排序。52 保留 dev 轨头控件和 51 的读数点击，标题区拖动 5 像素后显示插入线，支持边缘滚动、Esc、横向越界和过期取消。独占参考谱随调音轨移动，不拆开目标对；共享谱不随单轨移动。历史仅存轨道 ID 顺序，不交换分析数据。
- `reorder1.log` 首编夹具坐标重载歧义，显式 `Point<int>` 修复。`reorder3.log` 16 线程 Check05；`reorder-tests3` 的 `--smoke-` 加 `duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`tts-transfer`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner` 共 9/9。模拟拖放、错误身份、撤销重做、保存重开与共享参考谱；真实长列表自动滚动待验。未合成，43 冲突保留。退回 51 无工程格式变化。

### 53 删除关联清理

- 00 `ProjectModel::removeTrack` 只移除轨道，01 同样，52 另清理轨道视图。53 统一 `detachRemovedOwners`，按已消失的音符身份移除相关连接、虚拟组、逻辑过渡和辅音档案；保留共享参考谱和无关轨道数据。普通引用目标被删除时解除引用，仍使用的只读参考谱拒绝删除，窗口确认复核修订和选中轨，MCP 删轨失败不再返回成功。原件及素材文件不动。
- `remove2.log` 16 线程 Check05；`remove-tests2` 的 `--smoke-` 加 `duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`tts-transfer`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner` 共 9/9。含跨层删除、共享谱、拒绝混合只读片段、重复身份和单次撤销。未合成，外部 MCP 和真实工程待验，43 冲突保留。退回 52 无格式变化，但旧删除路径不清理上述关联。

### 54 跨轨移动与粘贴目标

- 00、01、53 `TimelineComponent` → `constrainedNativeClipMoves` → `ProjectModel::moveClips`，dev 已拒绝参考谱写入。`duplicateClip` 指定目标失效却回退原轨；54 拒绝缺失、重名或只读目标，重映射两侧软连接与元音链接。纵向移动预览与写入共用完整性检查，整组迁移更新虚拟组、辅音档案归属及连接时间；保留 dev 碰撞约束，未替换历史系统。
- `cross-tests1` 8/10：只读谱的来源标记被误判为物理连接；旧时间线夹具默认禁重叠却要求重叠成功。修正连接检查，按 00 `TimelineSelectionSmoke.h:142–145` 新增默认拒绝断言再显式允许重叠，未移除原断言。`cross2.log` 16 线程 Check05；`cross-tests2` 的 `--smoke-` 加 `duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`tts-transfer`、`variant-asset-ui`、`project-safety`、`save-point`、`material-owner`、`timeline-selection` 共 10/10。未合成，复杂副本与并发待验，43 冲突保留。退回 53 无格式变化。

### 55 复合片段复制及独立还原

- 00、01 `ProjectModel::duplicateClip` 只复制顶层身份，54 额外检查目标和软连接。55 由 `DuplicateTrack.inc::duplicateGraphLocked` 共用 12 层整轨复制的递归改号、内部连接及档案校验；单片段只复制完整包含的组，重算实际落点上的连接和档案时间，标注、录音和来源时钟不变。失败不写历史或返回半份映射。
- `copygraph1.log` 16 线程 Check05；`copygraph-tests1` 的 `--smoke-` 加 `duplicate-track`、`native-consonant-merge-model`、`analysis-delivery`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`project-safety`、`save-point`、`material-owner`、`timeline-selection` 共 10/10。复合子片段、跨轨内部连接、撤销重做、失效子片段和 4.0/4.1 秒副本档案重开恢复均通过。未合成，实际多选粘贴待验，43 冲突保留。退回 54 不改工程格式。

### 56 时间线多选复制粘贴

- 00、01、55 `MainComponent::copySelectedClip` 只存主片段，时间线已有多选。56 时间线焦点优先复制选区，沿用同文档 ID 剪贴板和指针/播放头落点。`ProjectModel::duplicateClips` 按轨准备副本，复用 55 的内部连接重建；保持时间差与轨距，目标不足、只读、冲突或无效时整组拒绝，不逐行错开；一次撤销、分析接收者转接并选中新片段。
- `block2.log` 16 线程 Check05；`block-tests2` 的 `--smoke-` 加 `duplicate-track`、`native-consonant-merge-model`、`analysis-delivery`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`project-safety`、`save-point`、`material-owner`、`timeline-selection` 共 10/10。含批量粘贴、行距、内部连接和撤销。真实多轨与后台分析并行待验，43 冲突保留。未合成。退回 55 无工程格式变化。

### 57 实时工具目录与参数校验

- 00 `MainComponentMcp.cpp` 与 `McpLiveToolSchemas.inc` 分离，01、56 将工具及实现放在同一文件。保留 dev 表情预览和辅音还原，补全 00 的可选文档断言、跨轨精确 ID 过滤。实际工具表与分发共用批量白名单，约束数量、嵌套对象及数值范围；子命令不可覆盖外层会话、文档及修订。
- `catalog2.log` 16 线程 Check05；`catalog-tests2` 的 `--smoke-` 加 `mcp-transport-guard`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`project-safety`、`save-point`、`timeline-selection` 共 10/10。进程内实际 `tools/list` 输出按 UTF-8 两空格缩进生成 `docs/mcp-live-tools.json`。00 92 项，57 为 93 项，91 同名；缺 `native_engine_preview` 和 `utau_render_selection.whole_project`，新增 `native_expression_preview`、`restore_merged_consonant`。同名字段类型、枚举和语义仍需核对。未连接在用实例、未合成，43 冲突保留。退回 56 需同步撤回目录和外层断言。

### 58 声库渲染选区

- 00 `McpServer::resolveUtauRenderSelection` 区分省略、空数组和 `whole_project`；01、57 两个入口在空选区隐式全选，且数组元素错误声明为对象。58 实时省略使用当前选区，独立省略为空，显式空数组清空；排除只读参考谱、伴奏及非声库音符，拒绝冲突、错误类型和不明确身份。保留 dev 音频与正式导出链路。回退 57 须停止依赖空数组清空的调用。
- `voicescope1.log` 16 线程 Check05；`voicescope-tests1` 的 `--smoke-` 加 `mcp-transport-guard`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`project-safety`、`save-point`、`timeline-selection` 共 10/10。进程内测试范围解析与独立分发，实测工具目录该项与 00 完全一致，其余 92 项不变。未合成、未接外部客户端，43 冲突保留。仅回收核验干净且已退回基线的临时检出 replay37–46，保留验证记录。

### 59 实时原生引擎预览

- 00 `McpLiveToolSchemas.inc` 和 `McpNativeTuning.inc` 有整轨预览，01、58 只有表达、曲线等预览。59 在 `MainComponentMcp.cpp` 共用预览令牌和试听草稿，支持 00 排除 PSOLA、独立 LLSM2 后的四项，沿用 dev `setTrackPitchAlgorithm` 初始化 MLD。选区仅限试听范围，整轨修改须 `confirmed:true`；复核文档、修订、选区和焦点。
- `enginepreview1.log` 16 线程 Check05；`enginepreview-tests1` 的 `--smoke-` 加 `mcp-transport-guard`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`project-safety`、`save-point`、`timeline-selection` 共 10/10。空轨验证预览无写入、拒绝非法引擎/声库轨、焦点改变与未确认、应用和撤销。实测 94 个名称覆盖 00 的 92 个，另有 dev `native_expression_preview`、`restore_merged_consonant`。未合成、未做外部 A/B；43 冲突保留。退回 58 需撤回调用端新预览。

### 60 MCP 嵌套音符与曲线参数

- 00 `McpServer.cpp::pitchPointShape` 以音符起点为零，01、59 误写片段起点，音符 ID 和区域 FLAG 数组还误报对象。60 按实际字符串和点数组公布参数形状，独立及实时分发共用写前检查：拒绝缺失、重复或只读批量目标，拒绝不完整、有误或逆序的曲线点；显式空数组和 FLAG 负起音时间保留。未修改 OTO、拉伸或音频引擎。
- `nested1.log` 16 线程 Check05；`nested-tests1` 的 `--smoke-` 加 `mcp-transport-guard`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`track-editing-interfaces-ui`、`project-safety`、`save-point`、`timeline-selection` 共 10/10。运行时目录仍 94 项，只有 `edit_notes_pitch`、`duplicate_notes`、`set_notes_portamento`、`set_note`、`set_pitch_curve` 更新。外部调用、其他参数组合待验。未合成，43 冲突保留。退回 59 要同步撤回目录说明。

### 61 素材候选与调音预览隔离

- 00 `McpMaterialPicker.inc` 与 `McpNativeTuning.inc` 分离处理，01、60 内联于 `MainComponentMcp.cpp`，另有 dev 上下文试听。61 保留 `context`，候选令牌增加文件及片段起止，拒绝重复候选、跨文档读取及视图过期；仅远程选择在后台写入前重验原修订，手动路径继续按绑定判断。曲线校验目标唯一性、整组选区、焦点与点对形状；预览不直接写项目。
- `pickercurve1.log` 16 线程 Check05；`pickercurve-tests1` 的 `--smoke-` 加 `mcp-transport-guard`、`material-owner`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`project-safety`、`save-point`、`timeline-selection` 共 10/10。实测目录只更新曲线预览、素材查找和动作三项。未合成，外部桥接和前后台分流待核对，43 冲突保留。退回 60 后重新查找候选。

### 62 前后台代理与复核弹窗分流

- 00 `ApplicationCommands.cpp` 注册后台代理，01、61 `Main.cpp` 未注册，旧程序可能将参数当作普通启动。62 保留 dev 单文件入口与无弹窗素材查询，补齐代理强制 `background`、后台目录提示和人工复核明确拒绝。恢复 00 `tools/HachiAI.ps1`（e6568180），仅检查代理模式，不读取会话历史。回退 61 前先停用该后台启动参数及配套客户端。
- `background1.log` 16 线程 Check05；`background-tests1` 的 `--smoke-` 加 `mcp-transport-guard`、`material-owner`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`project-safety`、`save-point`、`timeline-selection` 共 10/10。首次模拟邮箱检查缺 `pwsh`，改用系统 PowerShell 5.1；`python -B juce/tests/mcp_proxy_modes.py <Check05程序> <全新隔离目录> <powershell.exe>` 在 `bridge62b` 验证六个请求，前后台标识分别正确。未接用户实例、未合成；真实多窗口待验。43 冲突保留。

### 63 侧栏与独立会话的工具边界

- 00 `MainComponentAi.cpp` 使用独立调音侧栏及通用文档断言，01、62 另有 `LocalAiPanel` 五模式、模型配置、引导开关和独立历史。保留 dev 主体与 `isShowing()` 可见性检查。63 所有调音调用注入当前窗口、文档和修订；轮询核对窗口、文档。补齐整轨引擎与表情预览，禁止由模型填写 `confirmed`，专门批准不由通用开关代替。传输端应用包定位与 CLI 回退仍待独立核验。
- `sidecontract2.log` 16 线程 Check05；`sidecontract-tests2` 的 `--smoke-` 加 `ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`project-safety`、`save-point` 共 10/10。新入口仅用模拟参数验证权限、工程与选区，不创建侧栏、不启动模型，不运行会访问真实历史的 `local-ai`。未合成，真实交互、模拟会话及 43 冲突待验。回退 62 后侧栏缺少新增预览的完整归属检查。

### 64 侧栏紧凑布局与模拟历史

- 00 `AiChatPanel` 单层面板，01、63 `LocalAiPanel` 叠加模式与模型选择栏，紧凑尺寸下原固定高度挤压历史。64 保留 dev 五模式并压缩小窗垂直间距。`LinkedChatHistory` 记录关联归属，切换时清空缓存和游标，拒绝旧会话分页；使用内存消息及离线面板测试，不查询真实历史、模型缓存或客户端。
- `sidefixture1.log` 16 线程 Check05；`sidefixture-tests1` 的 `--smoke-` 加 `ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`project-safety`、`save-point` 共 10/10。侧栏 26 项含 340×433、410×459、640×850 同时审批与试听按钮边界、迟到分页拒绝与四种独立草稿。未合成；实机、启动依赖和 43 冲突仍待验。退回 63 无工程格式变化。

### 65 调音助手程序定位

- 00 `CodexChatTransport.cpp` 只从 Windows 应用包定位；01、64 与独立 CLI 共用 PATH 优先的 `localAiExecutablePath`。65 复用 dev `packagedCodex` 优先定位调音助手，其次检查固定安装位置及 Node 安装登记，直接程序优先于 npm 脚本；脚本与 Node 一次解析，不在启动时二次查 PATH。独立四种 CLI 保留 dev 搜索方式和模型选择。仅配置自定义 PATH 的调音助手需另核兼容性，未验证签名或外部版本。
- `sideresolve1.log` 16 线程 Check05；`sideresolve-tests1` 的 `--smoke-` 加 `ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`mcp-schema`、`ds-scope`、`duplicate-track`、`clip-length`、`track-views`、`project-safety`、`save-point` 共 10/10。侧栏 32 项含 6 项空文件定位夹具；未运行真实客户端、未读历史、未合成。43 冲突保留。回退 64 后调音助手恢复 PATH 优先。

### 66 其余窗口与负坐标边界

- 00 `MainComponentHamood.cpp` 两处已用 `windowLayout::launchDialog`，01、65 仍直接启动；三版高级音频面板均未指定父控件。66 接入和声、资料与高级音频对话框，补齐两处高级包络父控件；工作区按四条边向内取整避免负坐标舍入漂移。三版 DS 两处仍直接启动；`MainComponentDiffSinger.cpp` 受保护，不改，留实机验收。
- `dialogfit1.log` 16 线程 Check05；`dialogfit-tests1` 的 `--smoke-` 加 `track-views`、`hamood`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`duplicate-track`、`clip-length`、`project-safety`、`save-point` 共 10/10。4 尺寸 × 3 工作区 × 4 缩放 × 3 锚点均保留面板范围，另验无效比例和空屏回退。未合成、未改真实设备设置，43 冲突保留。退回 65 恢复旧弹窗启动方式。

### 67 五语词库补齐

- 00 `juce/resources/lang/translations.tsv` 1830 键；01 `resources/lang/translations.tsv` 2047 键；66 主表 2074 键，无缺失 dev 键。三版 `I18n.cpp` 同一对象 c2e2c1c6。按实际源码字面量和外部别名筛出 23 个缺失上游条目，保留 dev 手柄文案（`tool.timeHandle` 仅组件 ID），另补 21 个独立 FLAG 参数名。未改 OTO、FLAG 处理或模型定义。
- `lang67-before.json` 原检查报告 31 个缺失描述符位置；`validate-translations.py` 现在缺失也返回失败。`lang67-after.json` 2118 键、10590 个语言单元、无缺失描述符或格式错误。`lang67-1.log` 16 线程 Check05；`lang67-tests1` 的 `--smoke-` 加 `translation-file`、`file-only-translation-ui`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。五语设置六页、选材、发音、和声窗口的缺键报告为空，不代表所有动态路径或翻译质量均验收。未合成，43 冲突保留。退回 66 需同时撤回新增检查和词条。

### 68 别名审计和旧词库清理

- 00、01、67 `I18n.cpp` 仅读取主表。01、67 的 `translations_concise.tsv`（1ee09038）1838 键均在主表，唯一译文差异为旧关于页，两个独有别名仅为旧版关于文字；`UiLiterals.inc`（f40c86ab）已无构建引用。移除这两份旧文件，反向补丁可还原，最终接口清单再生时更新历史索引。工具按运行时显式键优先、首行保留、别名排序和旧文件兼容规则解析。两个扫描器独立发现 20 项：补齐 19 项文案，TTS 固定目录不再经翻译。
- `test-translation-aliases.py` 夹具通过，`lang68validate2.json` 2137 键、10685 语言单元，`lang68audit2.json`、`lang68discover2.json` 静态缺键 0；33 项多归属和 18 项显式遮蔽保留待复核。`lang68-1.log` 16 线程 Check05；`lang68-tests1` 的 `--smoke-` 加 `translation-file`、`file-only-translation-ui`、`tts-transfer`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`project-safety`、`save-point` 共 10/10。未合成、43 冲突保留；退回 67 可能重新出现本地化路径问题。

### 69 词库归属复核

- 00、01、68 多归属别名/显式遮蔽分别为 12/10、31/18、33/18。68 的 51 个名称中 27 个涉及不同译文，其余五语相同。保留 `I18n.cpp` 现有键优先级，只从未命中的行移除 60 个重复声明。`docs/translation-alias-review.tsv` 逐项记录原胜出键、移除位置和差异语种，未改变各场景显式键或任何语言值。旧外部表仍由运行时兼容，源码验证新增冲突阻断。
- `test-translation-aliases.py` 夹具及幂等验证通过。对照 68 全部 3820 个查找名映射相同，2137 行除 aliases 外完全相同。`lang69audit.json` 与 `lang69validate.json` 均无冲突、无静态缺键。`lang69-1.log` 16 线程 Check05；`lang69-tests1` 的 `--smoke-` 加 `translation-file`、`file-only-translation-ui`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未合成，43 冲突保留；退回 68 同步恢复旧校验规则和词库。

### 70 构建输入与许可指纹

- 00 `juce/CMakeLists.txt` 仍有独立 Llsm2Renderer/PsolaRenderer；01、69 均不含。01、69 `juce/third_party` 同树 6384e516，主构建仅新增四个必需编译单元。保留 MLD3 周期模块、MLD5 的 16 个本地源文件及严格浮点设置。`WcsNativeRenderer.cpp`、`WcsNonLoopFeatures.cpp` 均引用 `llsm.h`，共享 llsm → ciglet 必留。时间手柄许可与 00 忽略行尾一致；保留 WCSNDM 0.0803 许可和说明。三版 `tools/hamood_audio/research` 同树 eda49124，四份 UVR 研究副本无代码、构建引用，移除；保留 KARA2、运行 worker、BTC 和 UVR 许可。旧 SOURCE-MANIFEST 仍需收尾核对。
- `python -B tools/audit-build-inputs.py` 复核 [构建清单](build-inputs.tsv) 的 188 个显式构建输入、25 个许可或声明和 6 个支持文件。仅静态范围，不含所有间接头文件或外部下载物，不作授权结论。构建输入改动后先评审再 `--write` 刷新。`input70.log` 16 线程 Check05 增量检查，`input70-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未合成；43 冲突仍保留。回退 69 恢复研究副本。本轮仅回收已核实干净的临时回放检出 replay47–56，D 盘证据保留。

### 71 HAMOOD 运行入口与旧工程脚本

- 00、01、70 的 `tools/hamood_audio` 除第 70 层研究副本外相同。`HamoodAudio.h` 按运行配置调用 `worker.py`；保留主分析、节拍、KARA2 入口及模型说明、BTC 模块与许可、UVR 声明和通用客户端。删除无外部调用的 `prepare_tokyo`、两份 `generate_tokyo`、两份 `export_tokyo`、`finish_tokyo_audio`、`validate_tokyo` 和指向旧 0.2.3 试作安装的 `verify_installed`。未读写外部试作工程及会话。其余试作和部署脚本仅分类，尚未认定可删。
- `python -B tools/audit-hamood-inputs.py` 静态核对源码、入口、声明及 KARA2 描述一致性，`hamood71audit.log` 保留结果；构建快照 219 项不变。`hamood71.log` 16 线程 Check05；`hamood71-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未合成、未部署，外部模型和许可未验，43 冲突保留。退回 70 只恢复脚本。

### 72 固定工程脚本和旧部署入口

- 00 与 01 的 HAMOOD 脚本树相同，71 仍有固定 0.2.3 安装、单包复制及单曲工程操作入口。确认没有其他运行或构建调用后，删除固定安装、准备单包、旧压缩与旧便携窗口验证四项；删除参考试作的准备/写入/导出、KARA2 和连续和声的固定工程构建及三种固定渲染，共 8 项。保留独立客户端和 KARA2 数值检查；后者要求显式输入、独立新输出目录及配套解释器，不复用旧分离结果。余下 11 个分析和证据脚本仍需分类。
- `hamood72audit.log` 只做 AST 和运行入口检查，`audit-build-inputs.py` 219 项不变。`hamood72.log` 16 线程 Check05；`hamood72-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未执行旧脚本、模型、打包或安装，真实 KARA2 检查未验，43 冲突保留。回退 71 会恢复旧路径，勿运行。

### 73 离线和声规划与旧试作分析

- 00、01、72 的 11 个剩余试作脚本相同。实际 `worker.py`、`tempo_worker.py`、`kara2.py` 不导入这些脚本；仅试作间互引。移除 10 份绑定旧工程、固定时间窗及外部研究环境的分析/报告脚本。保留连续和声规划中的音程评分、主唱泄漏惩罚、动态规划及证据区分，独立工具以显式音符和预计算证据替代私有音频、固定八度及段落；不再从旧试作自动推理或导出特定歌曲 MIDI。并非原曲重建或编辑器渲染替代。第 72 层可还原历史流程。
- 首次合成数据检查发现同音中间缺证据时产生 55→56→55；增加两端证据支持、同主音、短间隙约束，仍标记为编配。`python -B tools/test-hamood-plan.py` 复验通过，含拒绝覆盖和音符局部时钟。`hamood73audit.log`、219 项构建指纹通过；`hamood73.log` 16 线程 Check05，`hamood73-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未运行模型、音频合成或旧试作；43 冲突和实机听感待验。

### 74 Windows 外部构建输入与声明

- 00、01、73 `juce/CMakeLists.txt` 的 JUCE 8.0.8、yaml-cpp 0.8.0、ONNX Runtime DirectML 1.22.0、DirectML 1.15.4 获取声明相同。`tools/audit-external-inputs.py` 从隔离缓存读取离线覆盖路径，核对本地版本、依赖、11 份声明和 3 个运行库副本。[复核说明](external-inputs.md) 区分文件一致性、原始下载物来源和分发权限，不修改许可原文或外部依赖。
- 首次检查因 Windows 缓存非 UTF-8 字节失败，改为只严格解码相关字段。`python -B tools/audit-external-inputs.py <build> <Check05>` 复验成功，其他源码树、非离线和模拟 DLL 不匹配三项均拒绝。`external74.log` 16 线程增量检查，`external74-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未下载、未合成，43 冲突仍保留。退回 73 不影响构建输入。

### 75 按层核对源码范围

- 00 构建标识 0.31；01、74 保持 dev / 0.0.0，但沿用 0.25 更新 185 的旧清单及 0.2.4 说明。旧清单 660 项对照 74：36 个路径消失、819 项未列、146 项同路径摘要不同。移除旧清单和 20261019 生成说明，更新首页及源码状态，不改程序版本。`tools/source-inventory.py` 以已核验的相邻链和指定层 Git 树为准，按原始对象输出全文件清单，不遍历个人安装，不打包。退回 74 仅可把旧清单视为历史。
- `inventory75-{0,1,74}.json` 生成及 `--check` 均通过，分别 1078、1405、1443 文件。拒绝覆盖、清单错层、未知层号及源码树内输出。`inventory75.log` 16 线程增量检查；`inventory75-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未合成、未打包，43 冲突保留。

### 76 隔离构建入口

- 00、01、75 的两个根构建脚本对象一致（2c969ae5、d746c65a），默认 4 线程，原生脚本指向旧构建路径。新增 `tools/build-isolated.ps1`，要求已审查的独立 Ninja 清单，核验本树、离线缓存、dev、输出和进程，固定 16 线程，不降级到默认 Release。旧 MSVC 路径改核对实际 Git 目录及缓存，原生初配需显式全新目录。同步维护入口，未更改产品版本。
- 三个脚本语法检查通过。错误源码、生成器、非离线、错误版本、普通 Release 输出及旧目录重配六项拒绝。`guard76.log` 为 Check05 预检后 Ninja 增量检查，仅同步语言资源；`guard76-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。219 项指纹一致。未验证全新配置和 MSVC 实编，未合成，43 冲突保留。回退 75 恢复旧脚本，勿自动调用。

### 77 双版本入口与共享依赖静态核对

- 00 `tools/package-windows-profiles.py` 9fca46a1、`docs/packaging.md` cade4ba8，01、76 缺失，76 只有规则 db023b24。核对原对象后补回入口和说明，保留默认 full/light、未知模型拒绝和排除路径。增加共享运行库、10 个 DS 桥接输入及发音数据和许可、完整版 HAMOOD 权重和声明。区分 dev 显示名与数值版本，拒绝重定向和大小写冲突、要求新输出目录并使预览不写盘。未改产品版本。
- `python -B tools/audit-profile-policy.py` 只解析脚本语法和规则：43 项共享、27 项完整附加必需、4 项轻量省略；路径越界、重复路径、排除全部 ONNX、排除 DS 四项均拒绝。219 项指纹不变。`profile77.log` 16 线程 Check05；`profile77-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未运行分包脚本或预览、未合成，实际运行目录与授权仍待验，43 冲突保留。回退 76 将恢复手册入口缺失状态。

### 78 无模型 CI 资源边界

- 00/77 GitHub ae34abc6 比 01 多外置词库；三版 GitLab 4f2f8387 均缺词库及 DS 资源。GitLab 两个新构建任务补齐翻译、桥接和声明，复用旧 Linux 产物时恢复 TLS 验证。GitHub 精确定位 Release 主程序，限定复制 DS 子目录；两端检查共享 DS 输入、拒绝常见模型扩展，保留 G2P 数据。统一为 16 线程。移除三版相同的 0.2.2 单包入口 3917cb92；不改正式双版本规则。退回 77 会恢复旧入口和资源缺项。
- 离线解析两份 YAML、PowerShell 步骤、`sh -n` 及内嵌 Python AST 通过。分包静态四个负例、219 项指纹通过。`ci78.log` 16 线程隔离增量；`ci78-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未运行 CI、打包或合成，远端工具链、证书与产物内容未验，43 冲突仍保留。

### 79 全新目录离线构建

- 00/01 原生脚本 d746c65a，78 a96ce89a，均未强制断网或指定本地 yaml-cpp。增加 `-Offline -YamlSource`、16 线程及独立路径检查，私有 JUCE 与临时目录，退出恢复环境。首次 `new031-check79` 遇 PowerShell 5.1 把重定向的 CMake 弃用警告当作异常，改以原生命令退出码判定。在另一新目录 `G:/hjs-tc/build/new031-check79b` 用 `-Offline -Jobs 16 -YamlSource G:/hjs-tc/build/hachishifter-integrated-otto/_deps/yaml_cpp-src` 完整构建，两个断网标志均 ON，五个共享 JUCE 补丁目标哈希不变。只回收已核对干净的临时回放 57–66，历史证据保留。
- `fresh79b.log`，新产物 `fresh79b-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。219 项内部指纹、外部四版本、11 份声明、3 个 DLL 与主词库通过。既有目录、缺失 yaml、错误线程、源码内输出均拒绝。未合成或安装；43 冲突保留。退回 78 不应直接运行旧初配入口。

### 80 内联命令与公开接口

- 00 生成器 97be0a9a 扫描独立命令表，含已去除的独立 LLSM2；01/79 f94835c5 仅扫描 11 类和参数字面量。保留 dev 内联命令分流，扩展至 32 类；`--verify-index` 为生成器只读核验，不替代上游运行时查询。首次发现 OTTO 文件夹嵌套选择被判重复，改按外层分支和函数内数量检查提取；多行命令改指向各自所在行。未动受保护源文件。
- `python -B tools/generate-interface-reference.py` 后 `--verify-index` 和 `tools/test-interface-index.py` 通过：369 个非测试源文件、1466 个公开声明、464 个直接分支名，排除 10 个附加选项，94 个 MCP 名称与实际目录一致；79 新程序导出 JSON 与文档一致。`index80.log` 16 线程隔离增量；`index80-tests1` 的 `--smoke-` 加 `hamood`、`translation-file`、`track-views`、`ai-tool-contract`、`mcp-transport-guard`、`material-owner`、`ds-scope`、`clip-length`、`project-safety`、`save-point` 共 10/10。未合成，未运行全部命令，43 冲突保留。退回 79 同步恢复旧生成器与索引。

### 81 二进制命令查询及隔离回归入口

- 00 `cli/CommandLine.cpp` 从注册表提供 `--list-commands`，01/80 没有查询。保留 dev 内联分流，生成 `ApplicationCommandIndex.inc` 供二进制只读查询；补入选材、接缝、MLD3 前端合计 90 个委托入口。修正空参数时直接取首项的旧诊断分支。仅解析历史 MLD3 非 UTF-8 注释，不修改该文件。补回上游 `editor_commands.py` 及适配后的 `run-editor-smoke.py`，去除耗时记录及已排除引擎用例。改分支须先再生成、重建，再核对二进制；目录一致不代表执行过每项。
- `commands81.log` 16 线程 Check05。首次 `commands81-tests1` 6/10，偏好目录提前占用四个用例要求的新路径；将结果分到独立 `result` 子目录后 `commands81-tests2` 以 `--profile maintenance --strict --verify-index` 通过 10/10，无跳过。554 个命令名及参数条件一致；24 个候选用例仅校验参数。模拟禁止进程启动时拒绝无标记的 79 旧程序。接口静态核验通过，219 项构建指纹只刷新 Main.cpp。未合成或测速；43 冲突保留。退回 80 后旧程序不支持查询。

### 82 上游命令与同名参数

- 对照 00 注册目录、01 诊断字面量、81 源码索引，见 [70 项差异](cli-review-082.tsv)。66 个缺名中排除旧引擎 5 项，补 `--inspect-piano-project` 和 `--render-project-mld3-smooth`，余 59 个诊断逐批复核。保留 dev 原生轨筛选和合并策略；钢琴检查仅针对 16.8 秒特定静音夹具，不是任意工程通用判定。4 个同名参数差异中，片段长度和复制改至少一个参数；保留 dev 的 WCS 可选路径和接缝实际四参数门槛。复制试验按 ID 对照并随调音轨复制参考谱，不单独复制孤立参考谱。
- `cli82.log` 16 线程 Check05；`cli82-tests1` 维护组 `--strict --verify-index` 10/10，556 项二进制目录一致。`cli82-extra1` 临时生成 2 轨 4 片段 6 音符工程，再复制、另存、重开、对比 MIDI，输入字节不变。两项音频命令仅以不存在的路径验证错误退出 4/2、未生成 WAV；真实发声留最终验收。219 项构建清单仅更新 Main.cpp。43 冲突保留；退回 81 须一起撤回生成表、索引及新测试。

### 83 轨道手势和面板恢复

- 00 `EditorCommands.cpp` 的五个入口在 01、82 均无同名注册。82 已支持轨头数值、拖动和片段双击，但片段底部增益数字单击未打开精确输入。现按实际绘制区域区分数字与旋钮，拖动不弹窗、工程变更后丢弃旧手势。接入 `decibel-input`、`track-reorder`，`pane-split set/restore` 保留 dev 内容自适应初始分配而非强制 30%，验证手动 43% 和折叠跨进程恢复。`track-editor-view`、`unsaved-project` 复用 dev 逐轨视图及异步保存点夹具，尚未覆盖上游全部三模式及关闭流程；不把同名视为等效。第 82 层差异表为历史基准，不就地改写。另 54 个诊断名未接，工程共享涉及大型夹具先审查，不运行速度测试。
- 初次构建发现 `mouseUp` 原参数未命名，修正后 `track83b.log` 16 线程 Check05 成功。`track83-extra1` 六次退出 0：增益 39 项、重排 23 项、视图、未保存及分隔条两进程。`track83-tests1` 维护组 `--strict --verify-index` 10/10，561 项命令一致。构建指纹仅刷新五个已审查源码，未合成，43 冲突保留。退回 82 同步撤回组件、测试及索引。

### 84 上下视口同步及保存状态

- 00 `TrackEditorViewSmoke.cpp` 检查横向滚动、三模式、恢复及旧格式，01 无同名入口，83 仅恢复下方视图，记录上方旧位置导致定时器不再同步。现在恢复时按下方实际时间换算上方坐标，保持各自缩放及跟随播放优先权；加载时使用已有快照时长准备上方画布，不额外复制整个工程。补正常空白关闭、撤销到保存点不提示及重做脏状态。00 `ProjectSharingSmoke.h` 含测速段，不执行；83 `readSnapshot()` 每次新建副本，不能将不可变性等同于共享，后续先审查失效边界。
- `views84.log` 16 线程 Check05，`views84-tests1` 维护组 `--strict --verify-index` 10/10，561 项目录一致。原生、UTAU、DS 上下对齐、窄画布重开、恢复选轨、延迟布局、键盘边缘、旧工程、异常视图及空白关闭断言通过。219 项指纹仅刷新 MainComponent.cpp 与 TimelineComponent.cpp/h。未合成或测速，43 冲突保留；退回 83 同步撤回视口修正和测试。

### 85 只读快照共享

- 00 `ProjectModel::readSnapshot` 复用已发布视图；01 无此入口，84 每次新建整份副本。现按修订号在模型锁内共享不可变读视图；不推进音乐修订的逐轨视图、音高网格、原始谱面基线、源分析和 CVVC 缓存显式失效。相同视图保持共享，私有草稿不使用缓存。保留 dev 的可写快照和差量历史，不改变渲染或 OTO。任何新增无修订写入也必须显式失效。退回 84 同步撤回共享实现、测试、命令表和指纹。
- `shared85.log` 16 线程 Check05；`shared85-extra1` 的 `project-sharing`、`track-editor-view`、`unsaved-project`、`track-reorder`、`decibel-input` 5/5，模型共享 17 项通过；`shared85-tests1` 维护 10/10，562 个命令与索引一致，219 项构建指纹通过。仅用两个音符检查共享和隔离，不执行 00 测速段及音频推理。持续播放与独立导出另验，43 冲突保留。

### 86 恢复认领与素材原件保护

- 00、85 普通工程解码会继承恢复里的暂存 ID，01 没有此机制。改为仅 `ProjectRecovery::restore` 在恢复根目录认领文件并核对扫描时的 SHA-256，直接解码同一批字节，成功才切换所有权；普通打开、内存导入不继承。清理已认领文件前复查内容，避免移除后来替换的工程。使用原有恢复锁，不递归删除暂存。回退 85 会恢复旧身份传递路径。
- `claim86b.log` 16 线程 Check05，`claim86-tests1` 维护组 10/10，`claim86-extra2` 的 `tts-transfer`、`project-sharing`、`track-editor-view`、`unsaved-project`、`project-safety` 5/5。覆盖错误目录、过期摘要、重复恢复及撤销、普通另存后原件保留、新建时两次取消及重复请求。562 命令目录、接口、219 项构建指纹通过。未运行真实 TTS、合成或测速，43 冲突保留。

### 87 保存后打开与素材导出

- 00 `finishTtsMaterialChoice` 同步复制后继续切换，01 无此入口，86 在选择器内联异步处理。提取统一完成路径并保留后台任务；选择时和投递时都核对保存点、暂存目录与待确认状态。错误或过期停止，后台异常也返回消息线程解除等待，只有成功才继续。回到 86 会恢复内联回调及原有测试范围。
- `switch87.log` 16 线程 Check05，`switch87-extra1` 的 `tts-transfer`、`project-sharing`、`track-editor-view`、`unsaved-project`、`project-safety` 5/5；`switch87-tests1` 维护 10/10。新检查覆盖选择取消、递归导出失败、投递前编辑、仅继续一次且 WAV 与标注原件和副本一致、异步保存写入后再打开临时目标。562 个命令和 219 项指纹通过。模拟素材不代表真实音频或工作台验收，未操纵系统文件选择器，43 冲突保留。

### 88 播放期间的直接导出与选区终点

- 00 使用独立离线混音缓冲；01 直接导出会停止播放，87 GUI 已独立但直接调用仍会停播。现对播放中或连接设备的直接导出复制已准备好的片段路由，共享已完成的渲染结果，独立打开原音读取器，不借用播放缓冲、电平表或限幅器。保留 dev 的异步准备、写入取消、原生预卷及现有 GUI 会话。选区在块中结束时只混至指定采样，尾部保持静音。回退 87 将恢复旧停播路径。
- `mix88.log` 16 线程 Check05，`mix88-extra1` 的 `project-sharing`、`tts-transfer`、`track-editor-view`、`unsaved-project`、`project-safety` 5/5，`mix88-tests1` 维护组 10/10。新增 9 项仅用临时伴奏 PCM、无设备无推理：成功、失败、取消保留目标、独立准备、与连续对照逐样本一致、末块 125 帧后静音、32 kHz 单声道 24 位冻结输出与新静音混音分离。562 项目录及 219 项指纹通过。未验证真实设备并发、外部源被替换、长写入或其他引擎，43 冲突仍保留。

### 89 播放输出中断恢复

- 00 `pollPlaybackOutput` 处理播放途中设备断开，01/88 仅在开始前检查输出。保留 dev 非阻塞音频回调、局部混音和独立导出，在消息线程重开原设备；另记真实回调、等待素材和有效推进，手动定位不算恢复。最多重试三次，失败暂停且不回卷。采样率变化同时换算当前和原音试听前的工程采样位置。恢复两个上游五语提示及 `--smoke-playback-recovery` 入口；后者需要真实设备及外部重采样器，未执行。退回 88 同步撤回新增入口、状态与词库。
- `watch89.log` 16 线程 Check05。`watch89-extra1` 的 `output-watch-fixture`、`ds-history-fixture`、`project-sharing`、`track-editor-view`、`project-safety` 5/5；模拟时间与计数验证 14 项，不测速。`watch89-tests1` 维护回归 10/10。564 命令、219 项指纹及 2139 个五语键通过。未执行真实声库或模型，设备热插拔和历史试听留验收。回收已核验的临时回放检出 67–73，保留 D 盘证据。43 冲突仍保留。

### 90 声库歌词选区与失效回调

- 00 `batchLyricTargets` 声库单选不扩展，01/89 单选会填入同片段后续音符。按 00 限定声库轨，保留原生整句输入。确认时再查文档、修订、焦点轨、选区与有序目标；清空选择同步释放 CVVC 局部目标。未修改 OTO、语音引擎或受保护文件。退回 89 后单音批量输入会恢复旧行为。
- `scope90b.log` 16 线程 Check05，`scope90-extra2` 的 `utau-selection-scope`、`ds-history-fixture`、`project-sharing`、`track-editor-view`、`project-safety` 5/5，`scope90-tests1` 维护 10/10。新增入口基于上游编辑段，67 项覆盖经典、界、谋、中文 CVVC、原生与 DS，含跨工程、非连续选区、音符参数、包络、撤销、MCP 范围解析及重开。未运行上游真实 PCM 和实时会话段，留验收。565 项目录与 219 项指纹通过。43 冲突保留。

### 91 DS 时序与历史诊断分流

- 00 `SynthesisCommands.cpp` 提供时序选区与历史试听，01/90 仅有常规 UI 流程。保留 dev 原有 UI 用例，另接 `--smoke-diffsinger-timing-selection <两音符临时工程> <新目录>` 的远端重叠与选中重叠检查、`--smoke-diffsinger-history-playback <声库> <新目录>` 的历史试听，等待包含 dev 异步准备。后者将打开音频设备；二者都未运行。受保护 DS 实现未改。上游后续局部预测、读音及 MCP 串联仍待真实声库复测，不能以夹具代替。
- `ds91.log` 16 线程 Check05；`ds91-extra1` 的 `ds-timing-fixture`、`ds-history-fixture`、`utau-selection-scope`、`track-editor-view`、`project-sharing` 5/5；`ds91-tests1` 维护 10/10。新增十项预制时序检查覆盖上下文、隐藏边界、元音锁定、负偏移、局部重置与撤销重做、连音只读。568 项二进制目录核对，两个真实入口均至少两参数；219 项指纹通过。未合成或测速，43 冲突保留。退回 90 同步撤回测试及索引。

### 92 选区重播、等待取消与逐轨钢琴开关

- 00 `armSelectionPlayback` 以选区实际发声范围重播，01/91 可能停留在反向框选末端，91 钢琴开关仅在轨道菜单。现按有效音频哈希合并缓存波形起尾，显式试听与 MCP 定位优先，原生与 DS 不强制回跳；等待中再次播放即取消。dev 轨道设置面板补逐轨开关及五语提示，保留菜单。补 `empty-lyric-piano`、`piano-transport`、`utau-selection-playback` 三个上游真实诊断入口，未执行，须最终验收。未修改受保护 OTO、声库后端或另行实现重采样。
- 初次构建遇 `juce::File` 空初始化歧义，显式构造后 `transport92b.log` 16 线程 Check05 通过。`transport92-extra1` 的 `selection-transport-fixture`、`ds-history-fixture`、`utau-selection-scope`、`output-watch-fixture`、`project-sharing` 5/5，`transport92-tests1` 维护 10/10；572 项目录、2140 个五语键及 219 项指纹验证。仅预制波形和无推理夹具，未执行设备或合成测试。43 冲突保留；退回 91 同步撤回播放逻辑、开关及索引。

### 93 准备中播放范围与声库多选

- 00 `SettingsComponent::resamplerPicked` 统一浏览回调，01 缺多选和两项诊断，92 已保留 00 多选和 dev 输出面板，等待播放仍只记录开关及可选起点。现等待时保存文档身份、修订、轨道、片段和排序后音符集合；换目标即丢弃旧请求，不因相同选区反向框选而失效。正式浏览与上游设置夹具共用回调。未改受保护声库或 OTO 实现。回退 92 同步撤回设置回调、范围与命令注册。
- `pending93.log` 16 线程 Check05，`pending93-extra1` 的 `selection-transport-fixture` 15 项、`output-selection` 15 项、`utau-resampler-settings` 29 项、`voicebank-multiselect` 164 项、`utau-selection-scope`、`project-sharing` 均通过，`pending93-tests1` 维护 10/10。设置用不可执行文本占位，声库用全新目录的测试数据；未传真实参考声库、未合成、未测速。574 项目录、219 项指纹通过。43 冲突仍保留。

### 94 日语读音预览与模式兼容

- 00 的 `JapaneseInferenceModeSmoke`、`JapaneseAnnotationSafetySmoke`、`JapaneseInferenceDialogSmoke` 与 93 忽略行尾逐行相同。保留 01/93 原命令及原生读音、清音处理和双边界，新增 00 的 `japanese-modes`、`japanese-dialog`、`japanese-safety`、`japanese-packaged` 四个诊断。模式可仅传新目录；提供真实参数时要求录音与模型齐全。预览复用共享快照，确认前核对文档、修订、轨、片段及选区，禁止编辑只读参考轨。退回 93 同步撤回预览、夹具和命令表。
- `jp94-extra1` 4/5：USTX 测试导入后尚未处理视图恢复即开启预览。夹具先派发待处理变更再模拟选择，不放宽转换、音高或曲线断言。`jp94b.log` Check05 16 线程，`jp94-extra2` 的 `japanese-modes`、`japanese-pronunciation`、`utau-selection-scope`、`track-editor-view`、`selection-transport-fixture` 5/5，`jp94-tests1` 维护 10/10，578 项目录、219 项指纹通过。只检查本机文字读音、编辑与无模型模式；未运行 ASR/TIFA、打包或合成。上游素材语言与主窗标注不是同名替代项，另批核查。43 冲突保留。

### 95 原生 OTTO 原始语言按变体持久化

- 00 `OttoMaterialIO` 在音频节保存 `;@hachi-original-language=ja`，01/94 把它当普通注释丢弃。保留 dev 并行解析、单录音分析缓存、数据集源注释和冲突保护，将语言归到具体 audioId。未指定时保留，显式空值清除，非法、重复或错位拒绝。日语批量标注只标新建变体，素材列表缓存显示 `[JA]`。未触及经典 OTO；回退 94 前须保留带标记原件，旧程序重写会丢弃该注释。
- `lang95.log` Check05 16 线程，`lang95-extra1` 的 `material-language-fixture` 16 项、`otto-material`、`japanese-modes`、`japanese-pronunciation`、`material-format-auto`、`tts-transfer` 全通过；`lang95-tests1` 维护 10/10，579 命令与 219 项指纹通过。未使用真实素材或模型，素材菜单、逐段自动命名、主窗确认和实机显示仍待验证，43 冲突保留。

### 96 日语逐段识别预览与会话

- 00 `prepareMaterialJapanese` 按变体为未命名普通发音识别，同录音复用 ASR 会话；01/95 仅有整段标注与 Melodyne 切片。引入独立预览，保留 dev 极短切片补零及物理源指纹；新增单音模式两侧静音，校验录音、模型及词典，保留人工主别名和附加别名。预览本身不写盘。回退 95 同步撤回新头文件、会话、命令及构建声明。
- `slice96.log` Check05 16 线程，`slice96-extra1` 的 `material-japanese-fixture`、`melodyne-japanese-slice-contract`、`material-language-fixture`、`otto-material`、`japanese-modes`、`japanese-pronunciation` 6/6；`slice96-tests1` 维护 10/10。使用受控 PCM 与注入式结果，未运行真实模型、声库或测速。581 命令，补列两份新头文件后 221 项构建指纹通过。上游 `material-japanese-language` 仅接入未执行；菜单与主窗发布待接，43 冲突保留。回收已核验临时检出 74–80，保留回放记录。

### 97 日语素材菜单、确认及发布

- 00 录音菜单直接异步保存，01 仅有整批向导，96 已有逐段预览。现接入原生素材录音行菜单及五语提示，保留 dev 主窗工作池、发布互斥和标注草稿检查，确认前核对工程、修订和浏览会话，写前核对录音与清单。修复 95 后批量预检仍按旧语言字段比较的问题，比较作者数据时排除派生分析缓存。退回 96 撤回菜单、确认、校验修订与词库。
- `publish97b.log` Check05 16 线程；`publish97-extra2` 的 `material-language-ui`、`material-japanese-fixture`、`melodyne-japanese-slice-contract`、`material-language-fixture`、`otto-material`、`japanese-modes`、`japanese-pronunciation` 7/7，`publish97-tests1` 维护 10/10。主窗以人工别名临时文件驱动实际回调、取消、确认和重开；模拟识别覆盖重复确认、标注及录音冲突。582 项目录、2147 个五语键和 221 项指纹通过。未鼠标操作真实菜单，未调用模型，未验证真实批量声学结果。43 冲突保留。

### 98 主窗日语入口和批量追加校验

- 00 `--smoke-main-japanese` 为输出、录音、模型，01/97 `--smoke-main-japanese-annotation` 为输出、模型、录音。保留两种调用方式，使用 dev 原生编辑器与多阶段测试，增加真实可见按钮、保存后语言及原作者检查。将 97 主窗独有的比对提取为 `JapaneseAnnotationBatch::verifyAppend`，在写入路径同样重建并校验追加结果，只有本批录音允许派生缓存变化。退回 97 将恢复主窗单独校验。
- `append98.log` 16 线程 Check05；`append98-extra1` 主窗、模拟识别、切片、变体、OTTO、模式、读音 7/7，新增 10 项覆盖人工别名、标记、区域边界、身份、缺失变体、不完整结果、重复结果、缓存及只发布一次。`append98-tests1` 维护 10/10，583 命令、221 项指纹通过。`append98-invalid` 两入口缺输入均返回 4 且未写输出。真实模型、按钮及编辑器重定向未运行，43 冲突保留。

### 99 工程录音显示与搜索隔离

- 00 `updateProjectAudio` 收集嵌套来源，01/98 `setProjectVoicebanks` 只认显式目录。引入按实际引用显示的临时录音目录，保留 dev 全局库及工程独立隐藏，不把临时父目录注册为素材库；刷新、展开和搜索不能引入同目录其他录音，排除 DS。上游夹具按 dev 的全局库与工程库共存规则分开验证，隐藏后通过恢复操作而非迁移经典 OTO 实现重显。回退 98 需撤回浏览器和命令变更。
- `browser99-extra1` 3/6 暴露恢复隐藏后未填充、搜索未调度及同步清单计数遗漏。修复并为异步清单加请求标识，防旧结果覆盖刷新。`browser99c.log` Check05 16 线程，`browser99-extra3` 的 `asset-context`、`project-material-memory`、`material-asset-tree`、`tts-transfer`、`material-language-ui`、`material-format-auto` 6/6；`browser99-tests1` 维护 10/10，585 项目录、221 项指纹通过。`cli-pending-099.tsv` 以 82 对照及当前二进制目录列出 36 个待查名称，不代表同名行为均已通过。未合成或测速，43 冲突保留。

### 100 素材缓存与社区导入入口（待集中测试）

- 00 `LibraryCommands.cpp` 合并模型身份与来源缓存诊断，01/99 在 `NativeAutoMaterialDiagnostics.cpp` 有独立内嵌缓存夹具。新增 `--smoke-material-source-cache`，复用 dev OTTO v3 事务，保留原入口，不改成上游旁路缓存。模型身份对照加入迁移路径、同长度同修改时间更换内容、FCPE、后端和设备。00 主窗检查工程会话，01/99 导入侧只在预检时取修订。新增 `--smoke-main-community` 复用 dev 主窗，按文档和浏览会话防跨工程发布及回写。退回 99 撤回入口及保护。
- 按用户新顺序只做静态接入和补丁还原；587 个源码命令、221 项指纹已生成，未编译、未跑任何诊断，不以 99 层程序替代。集中测试须区分无推理缓存夹具与可能调用真实分析的社区导入；禁止性能测试。全部移植后再做拼接/调音双向同步、即时混音，最后验证 MLD3/5 辅音伸缩。

### 101 素材流程五入口（待集中测试）

- 00 使用 `NativeAutomaticMaterial`、独立分析缓存和收藏夹具。01/100 的权威实现是 dev 计划与应用、手工桥接、内嵌 OTTO 缓存和收藏存储。`manual-material-join` 复用无计时手工桥接，`native-auto-material` 串联计划及应用，另传声库才进行真实索引和分析；`native-auto-material-ui` 复用主窗流程并去除耗时统计，只保留超时保护。`material-collection` 加入托管/引用、源变更、去重、跨工程放置和调音撤销，既有收藏库拒绝覆盖。`material-library-flow` 只分析复制到新目录的录音，核对内嵌缓存二次读取与重开。回退 100 撤回五个入口、夹具和生成目录。
- 仅静态生成 592 项命令和 221 项指纹。未构建或运行，不能据此认定上游测试完全等效。真实库与声库分支、自动选材界面及可能触发分析的路径留最终验收；上游完整音高、收藏试听和局部裁剪仍需结合后续链路核对。第 43 层冲突保留。

### 102 声库诊断及前缀混合波形（待集中测试）

- 00 使用 `UtauNoteWaveform::PrefixMix` 展示前缀与元音自动重叠的实际混合峰值，01/101 只有独立单音测量。本层在现有渲染完成后提取同音高、同拍点前缀的交叠窗口，共享峰值只绘制一次。两音渲染哈希和时间都须匹配；包络拖动及组编辑仍各自显示。保留 dev 波形发布和独立包络，不改受保护渲染器、OTO、wavtool 或四区拉伸。回退 101 同时撤回共享字段、测量与绘制。
- 静态接入 `prefix-waveform`（工程、重采样器、新目录）、`utau-overlap-pitch`（新目录、重采样器、可选 flags）、`cvvc-pitch-project`、`cvvc-linear-project`（新目录、工程、重采样器，前者可选 flags）及 `wcs-case`（新目录，RE 环境变量可触发真实合成）。生成目录 597、指纹 221，未编译、未执行；真实合成仅最终验收，43 冲突保留。

### 103 原生分离和旧工程来源保护（待集中测试）

- 00 `LegacyNativeSourceUsage.h` 按轨道匹配并计入已有身份的竞争接缝，01/102 在全工程收集缺字段 ID，过滤保护片段后才判歧义，且重存时省略空身份。改为按轨校验唯一身份、时钟、变体和录音指纹；保留 dev 工程级虚拟组，现代工程显式保存空字段，不改已登记或断开的来源。回退 102 同步撤回恢复、序列化及诊断改动。
- 00 音符分离和 F6 夹具适配 dev 菜单与源时钟，旧工程测试适配工程级组。`native-trim-edges` 复用 dev 裁剪、扩展，留真实引擎验收；`native-time-handles` 复用 MLD5 专项，不引回上游 PSOLA；`native-gap-stretch` 以 MLD5 代替 WORLD，保留实际空隙和撤销断言。`native-separation-ui` 参数是录音文件而非目录。源码 603 项、指纹 221 项，未编译、未运行，不能推断行为通过。边界拉伸和交叉淡化手柄另批核对。已回收核实过的临时回放 81–87，保留外部证据。43 冲突保留。

### 104 原生多选拉伸与诊断合并（部分通过）

- 00 `nativeBoundaryStretchDelta` 与 `nativeSelectionScale` 有多选共边和比例拉伸；01/103 `resizeNativeNoteEdge` 走单边或耦合移动，不能等价代替。只取缺失的操作：两音后音首部移动共边，多选尾部按首个起点和被拖尾部缩放。沿用 dev `planNativeNoteMove`、源区间分配、共享曲线、工作线程预览、冲突约束和单步提交；虚拟组和已连接物理来源继续走 dev 既有路径，不引入上游独立时钟。保留辅音与颤音手柄优先级。待集中核对多音缩放、取消、切换工程和非线性源时钟。
- 用户追加约束：0.31 不作为整体升级，默认保留 dev；一个子代理只接诊断，不再派生。主代理负责主要功能、复核和整合。
- 99 清单剩余 18 个命令已按本地接口接入，非旧实现整包回填。`all104.log` Check05 16 线程统一编译、621 项命令目录通过；`all104-tests1` 维护 10/10，`all104-extra1` 专项 15/18。多选共边和缩放模型检查通过；`native-point-first` 的合并、断开与桥接，`native-note-separation` 的硬边、曲线和颤音切分，`native-gap-stretch` 的部分小间隙拖动失败。保留原断言和日志，须对照 276 判断，不能按旧假设回退。TTS 仅模拟、侧栏仅离线，外部模型和其余引擎未运行。回退 103 同步撤回多选手势、诊断与目录。43 冲突仍保留。

### 105 原音切分、硬边与链接空隙

- 01/104 只查相邻帧斜率，移入 00 `NativeNoteSeparation.inc` 的峰谷显著性判据，优先使用源 FCPE，按 dev 子录音时钟投影，不用人工目标；保存非线性隐式时钟和 FLAG 插值守卫，过期拒绝。保留 276 默认硬切、F6 切换和单音独立存储；只对可证明的硬边断开共享线，删除时在草稿重建。重叠音符按同一物理所有者和最近行命中，等距拒绝，不跨片段配对。
- `all105a` 定位到链接空白区残留 1 微秒；只允许临时代理中无音符且无物理音频的空隙收至零，实际录音保持严格递增。音高旧夹具遗漏手绘标志、错误要求断开物理组就清空轨道线和桥接指针同址，改查逐帧手绘目标、所有者和接缝实际音高，不改 dev 表情预算。原先三组失败均有保留日志。
- Check05 Ninja 16 线程 `all105c.log`，`all105-final` 18/18、`all105-final-maint` 10/10、`all105-uic` 自制录音 F6 11/11。保留 43 冲突；真实录音、模型、拼接同步和混音未验收。回退 104 一并撤销模型、时钟、UI 和夹具修订。

### 106 压缩媒体时钟及导入

- 01/105 `AudioFileReader` 直接用独立编解码器随机 seek，`media106a` 自制颤音 MP3 与顺序读取不等，退出 4。采纳 00 顺序解码与分代缓存；保留 dev 无损 FLAC 和 WAV 直读、异步缩略图分批和离线隔离。工程与缩略图读取不启动同步转码；试听和实时播放不等待解码锁，离线输出在写入前检查完整解码和取消。回退 105 同撤读取器、调用点与断言。
- 00 单独传源帧，01/105 已有 `preserveFullSourcePitch` → `fullSourcePitch` → `setNativeTrimSourceAnalysis` 及文档、指纹、素材票据校验，不回填旧数据流。隔离树无真实 ONNX 模型，不用测试假模型冒充推理。`media106c` 自制短单声道、长立体声映射 MP3 独立顺序基线及修改时间跨代、WAV/MP3 导入显示、TTS 素材迁入、整轨源音高重分析共 6 项通过。Check05 16 线程 `all106c.log`、`all106-final` 18/18、`all106-final-maint` 10/10。43 冲突、真实设备与全引擎仍待验收。

### 107 拼接包络预设及共享显示

- 00/01/106 `envelopePresetMenu` 都以钢琴选区为目标，dev 拼接工具栏无法使用。现在拼接顶栏独立选取同一预设目录和图形菜单，当前剪辑块选区、轨道、文档和修订校验通过才执行 `applyEnvelopePresetToSelection`，复用 `setNotesAmplitudeEnvelopes` 单次历史。UTAU/CVVC 独立音素分支不变。
- `splice107a` 暴露基础曲线与有效显示不同：拼接改为按可见块缓存调音有效包络，包含增益、淡化、连接等，不保存第二份曲线。原声轨绕开了音高渲染，单独在混音时应用音符包络，离线副本同样保留；不在合成轨重复施加。`splice107b` 新增 8 项通过，验证菜单、单次修改、原声尾部变小且主体不变、两向逐点相同、撤销重做及冷重开。`all107-final` 18/18、`all107-final-maint` 10/10；仅自制夹具，其他共有特性仍待核对。回退 106 同步撤回音频、界面、模型及夹具。

### 108 拼接与调音选区和增益分层

- 00 无 dev 完整拼接编辑器。01/107 独立拼接块改片段增益，调音改音符增益，导致同名控制显示不同。保留原有独立片段增益，另以 `setNoteGains` 同步多选音量；原声直通也应用音符增益一次。位置或增益编辑不再将自动淡化写入手动值。拼接选择静默传回钢琴，避免自动寻址或重新聚焦。切换轨道保留多选。
- `splice108c/d` 发现未分析独立拼接录音被默认共享自然线拒绝反向拉伸。仅对无控制点、无源轮廓、无绑定的完整独立导入沿用 `splice::retimeOwner`，不放宽已有手绘共享曲线约束；原声轨不允许变速。`splice108e` 通过：原声 PCM 增益、焦点与清空、多选一次撤销、淡化、位置时长、绘制后虚拟连接、接缝往返、重做及冷重开。`all108-final` 18/18、`all108-final-maint` 10/10。真实工程、设备和 43 冲突留验收；回退 107 同撤两视图、音频和模型分派。

### 109 实时轨道混音

- 00/01/108 在准备阶段过滤静音和非独奏轨，01/108 播放中延迟整个项目更新。现在仅编辑器实时工程提前准备这些轨，保留参考轨、声谱只读、离线导出边界。每个文档按轨道 ID 绑定独立混音槽，异步准备完成时绑定最新值；音频回调不获取混音表锁。直接离线导出固定当下增益、声像和可听性。
- `saveMixLocked` 只保存单轨混音历史；`onlyTrackMixSince` 判断连续变更，混合音乐编辑不丢失停播更新。轨头点击不切换编辑焦点，按下即更新，拖动预听、松开一个历史、取消恢复。`splice109b` 使用自制 MLD5 工程和无设备实际回调，验证首次取消独奏/解除静音、音量声像、轨头连续点击、撤销重做、播放位置推进及准备代号不变；待播音符编辑保持旧 PCM 但混音立即变。`all109-final` 18/18、`all109-final-maint` 10/10。初始准备工作量可能增加，未测速；实机设备及多引擎待验收。回退 108 同撤混音槽、UI、历史与夹具。

### 110 MLD3/5 辅音专项

- 00/01/109 对照后不替换本地 MLD 实现；新增隔离夹具与标准库独立测量，走真实模型编辑和导出，命令目录 622。`clocks110a` 非手绘目标已偏离原声，`clocks110b` 明确指定同音高后 12 组通过，维护 `all110-maint` 10/10。受控输入未见整段变速导致的错误移调，详见[方法、数据和限制](CONSONANT-CLOCK-110.md)。回退 109 仅撤销验证代码、接口和记录，保留外部音频证据。43 冲突和实机验收仍在。

### 111 隔离验收第一轮

- `qa111-extended` 47 通过、4 失败、1 跳过。00 InterchangeCommands 显式选 UTAU，01/110 的弯音诊断误走默认原生轨；按 00 明确类型，保留接管和手柄断言。三版 `TrackTypeSmoke` 都要求替换谱面为一次撤销，故改为核对原谱、重做与错误文件保护，不改生产行为。
- 采用 00 素材夹具的别名修复、六音符显示同步、局部编辑不变以及自动辅音和元音分区断言，01/110 旧夹具把别名修复视为无修改、把两个区当一个区。`qa111b` 6/6。Check05 `qa111c-maintenance` 10/10、`qa111c-extended` 51 通过、0 失败、1 跳过（`wav-export-options` 需独立 WCSNDM）。未运行外部模型和真实插件，43 冲突未处理。622 命令、221 项指纹、4 个依赖版本、11 声明和 3 DLL 核对通过，不等价于组合许可批准。回收已确认干净的临时回放 88–97，原始日志及补丁保留。退回 110 仅影响测试和目录。

### 112 声库格式契约与交接核对

- 00、01、111 的 `AssetManagerComponent::setOtoImportKind` 都明确不允许手动覆盖。原 43 失败保留；新的 `ProjectVoicebankAssetsSmoke` 改为真实隔离 OTTO / OTO 目录、旧设置值 4、手动尝试、拖放来源、重排、重开和原文件散列检查，未改 OTO 或语音路径。搜索用 00 默认值 1 而不是 01 失效的手动 3；`qa112a` 发现工程切换会清空旧查询，改为验证清空后重新输入并等后台完成，`qa112b` 7/7。
- `qa112c` 维护 10 通过，扩展 53 通过、1 跳过，WCSNDM 1 跳过，NSF 3 跳过；后两组无可执行案例，按脚本规则返回 1，不能称通过。外部报告 `qa112-*.json`，交接见 `AGENT_HANDOFF.md`。回退 111 只影响夹具和测试目录。旧冲突按此层修订，实机和授权输入仍需单列。

### 113 F8FQ 显示名

- 按用户要求，主界面、导入设置、轨头和五语采样网格使用 F8FQ-A（原 MLD5）和 F8FQ-B（原 MLD3，清脆和平滑保持区分）。不更改原版本、算法、序列化、缓存、CLI 或 MCP 参数。`names113a` 15/15（含撤销重做和重开），`qa113-maintenance` 10/10、`qa113-extended` 53 通过 1 缺引擎。112 层另两组共 4 项外部依赖仍缺。Check05 新程序 SHA-256 `BDB0229AF2B3E753960012A7B279419F9839801E77893BFE41E2FC3438485DB4`，语言表和源码散列一致。回退 112 不需转换工程。

### 114 离线导出验收

- 沿用 04/88 独立导出及 109 实时混音，未替换 276 的可取消写入或改产品。`isolated-export` 对 12 秒自制工程在导出取消检查中交错调用 48 kHz 播放回调，核对每块有声、位置推进、准备代号不变、取消不替换已有文件；完成版 44.1 kHz 双声道为 529200 帧。非真实设备、非多线程压力测试。未运行含性能统计的排队诊断。
- Check05 SHA-256 `5F41DAFD9B7C64836B868DAA0DEF050935208D950D13DAADA5B0CDD3A2BE4B9F`。`qa114b` 8/8；`qa114-final` 共 71 通过、0 失败、5 项跳过。外部 `qa114-all.json`、`qa114-export.log`。回退 113 只撤回夹具与注册。仍需授权运行依赖及实机验收。

### 115 本地待合批：实时混音一致性

- 用户授权的 `0.32-rc1` 直接父提交是 `6c9180a0`，提交 `acb6b23` 对应 114 层。此后工作仅在本地，不自动同步 GitHub。
- 109–114 每个片段独立读取实时混音槽，切换独奏时就绪检查、重叠计算和混合可能看到不同版本。`AudioEngine.h/.cpp` 增加块级快照与发布序号；遇到同时写入保留上一组参数，不阻塞音频线程。直接导出的固定副本与混音写入互斥。待全部功能完成统一核对连续切换、长音跨片段和离线导出。未构建、未测试、未回放，回退目标 114。

- `MainComponent.cpp`：原待播请求按任何修订变化取消。仅在同一文档、轨道、剪辑、选区且连续变化全为混音时保留选区待播；编辑监听也按混音历史区分。`SelectionTransportFixture.h` 增加混音批量更新、撤销、音乐编辑后混音三项待测案例，未运行。

- 115 续：按 [Melodyne 分割工具](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolSeparations_2?env=standAlone) 和 [时间工具](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolTiming_2?env=standAlone)，不添加独立命令。`ProjectModel` / `SpliceModel.inc` 在首次移动硬边时按实际映射拆分物理所有者；两视图绘制方括号和软线。`MainComponent`、`NativeAudioClipboard.h`、钢琴卷帘与拼接右键共用选区音频复制和粘贴，重映射身份及曲线时刻，菜单使用音符屏幕区域。仍需处理跨所有者恢复和虚拟连接。最终统一验证修复后再推送。

- 115 续：F6 切开连续音先保留软边。两视图通过同一模型判定相邻关系；跨片段恢复需原始双向音符 ID、源文件和源时钟相接。再次切分会把后续相邻关系转交新的右半音。显式虚拟路线和手绘过渡不可因双击被删除，需先解除对应连接。未构建或验证。

- 115 续：整组选中才转移虚拟组、交接窗口与逻辑过渡；复制件的音符、音高组、连接、片段身份独立，缺失源文件时不以纯乐谱剪贴板覆盖原音频。恢复软连接后拼接也走跨片段联动。追加双向粘贴、硬边移动后时长与源时钟、撤销重做和冷重开夹具，未执行。

- 回到首次推送前 V2m：`MainComponentMcp.cpp` 复用既有 DS 取消令牌和终态保护，客户端取消不再等待轮询才显示取消；音符 ID 顺序变化不等于更换选区。仅实时待播忽略混音参数，文件导出仍要求固定快照。后台回调同时核对文档序号与会话。增加取消与晚回调夹具，未运行，未连接在用 MCP 或改受保护的 DS 实现。待统一验收，回退随 115 返回 114。

- N1j：`PianoRollComponent.h/.cpp` 原先 F6 会吞掉右键，原生前置辅音可能选到下层音符。改由 `openPaintedNoteMenu` 先查可见音身，保留调音点和滑音手柄的优先级。弹出时绑定文档、音轨、选区和菜单序号，选材或生成滑音不再沿用过时作用域；纯混音不取消菜单。未运行实机或真实工程。

- N2h：`MainComponent::scheduleAnalysis` 在缓存查找后和第二次回填前重新读取取消状态；异步进度回调同时要求文档、任务键及活动实例相符，避免已结束的任务覆盖新进度。沿用原分批交付、手绘保护及历史恢复，未执行真实分析。

- G1b7：114 的 `MainComponentMcp.cpp` 仍直接保存裸快照，而窗口已有 `saveWithPendingTts` 事务。新增 `MainComponent::saveProjectWithMaterials` 供同步保存和实时 MCP 共用；异步保存与同步保存均在采纳成功后更新音频剪贴板。`TtsMaterialMove.h` 不把未复制的暂存项指向猜测的同名目标。原始暂存与恢复输入不删除。工作台、自有模型和恢复操作未运行。

- G1c52c：设置窗口关闭和退出都调用 `AudioEngine::saveDeviceState`，断线或离线导出无有效输出时保留原偏好，不修改重试次数、播放位置和原有设备选择。未触碰实际设备，真实重连待统一验收。

- G1c52c 续：`MainJapaneseAutoAnnotation.cpp` 在预检、发布回调及旧窗口复用时核对工程身份，保留已提交素材但不把旧任务结果登记到新工程；从源编辑器开启时以发起窗口定位。`ModelessWindows.h` / `WindowLayout.h` 重新唤起最小化或标题栏已移出可用屏幕的工具窗口，保留用户可达的跨屏布局。未运行实机和模型。

- QA：`tools/run-editor-smoke.py` 增加五个统一入口；F6 UI 使用临时 WAV 和夹具内显式曲线，不借用真实人声。`NativeSeparationUiSmoke.h` 同时约束两层初始软边、仅命中目标层及来回切换；`NativeNoteCopyPasteSmoke.h` 明确先恢复共享软边，保留原时钟、音频差异、撤销及重开的检查。只准备，不把登记当成执行。真实独立输入需求见交接。

#### 115 统一验收记录（替代上述开发阶段的未执行状态）

首次 16 线程构建发现 JUCE 弹窗缩放方法访问受限，改用公开组件接口。`qa115b` 为 73 通过、3 失败、5 跳过。修正 DS 超时范围提示、明确 UTAU 夹具轨型、按 F6 连续录音初始软边验证软→硬→软双向操作。重新构建 `qa115c` 76 通过、0 失败、5 跳过，`--strict` 返回 1。两份报告保留在外部历史目录。新 Check05 SHA-256 `3A598853EEC2726B1C7A84D82D36F84EB4274192AEF66DA2BD9320D5BC2A7394`。622 命令目录、221 项输入、4 个离线包版本、11 份声明、3 个运行库核对通过。

受控夹具：硬边移动 B 后时长与 A 时钟不变，移回重开可恢复软边，双向粘贴、多选与历史通过，复制音频样本最大差 0。首次解除静音、待播混音与撤销、DS 取消终态通过。WCSNDM、NSF 五项未执行，外部实机及权利复核未通过验收门槛，禁止推送。

### 116 嵌套录音、音频剪切与并排回归

- 新授权：安装目录资源可用于独立文件名的编辑器和自由测试，保护原有数据与源码。核对 WCSNDM 0.0803、NSF、GAME 与 FCPE 路径。仅回收 98–114 已回退至基线、无额外改动的临时回放副本，释放约 6.54 GiB；115 回放与全部外部历史保留。新输出放 E 盘。
- `ProjectModel`、`MainComponent`、`PianoRollComponent`、`SpliceEditor`：双视图剪切先保存曲线与音频时钟，再按物理片段移除，保留时间空隙和原始文件。F6 嵌套边界按准确子片段定位，首次独立移动只提取命中录音。`I18n` 支持与程序同名的私有语言表。未运行功能测试，回退至 115。

- 116 集中验收：`qa116a` 79/81，通过嵌套移动、剪切、撤销及 Ctrl+X 跨视图。按 00 的 VC 前音高和 CV 自身音高、缺 CV 保留歌词契约替换旧测试；设置面板采用统一坐标、菜单按语言表比对。显式选中整音时退出音素子选区而不递归通知。`qa116b` 只剩 HF 后端缺失，复制安装目录的 `hf_backend`、解释器和模型到 E 盘，`qa116c` 五个引擎项目均通过。未改变语音后端。
- 并排放置 `HachiShifter Next-0.32-rc1.exe`（SHA-256 `898A2453697D180F7BF43B3AC4147AE1BC5C9D6FAC27394044BF5721918A1E35`）和对应私有语言表，原程序与原表散列未变。安装环境 `qa116d` 数值对话框异常，`qa116e` 单独 5/5 且实际设备回调和重连通过，`qa116f` 再现 `decibel-input` 和 `track-views` 进程异常。不能用单独通过覆盖崩溃，继续排查；未推送。

- 116 修复：`traceB2` 中止栈位于 `rebuildLoadedClips` 并行轨道键计算 → `File::existsAsFile` → UTF-16 转换 → 分配失败。`AudioEngine.cpp` 改为每次请求预先读取共享文件信息，WCS 身份按需一次构造，片段各自使用局部路径，保持原键字节顺序与并行处理。临时栈追踪已撤下。并排程序 SHA-256 `AD17690DC7C038978B54E51CC1677FF15E758C402ABF7891694385E21BF93925`，两项各 12 次通过，`qa116g` 严格 81/81 无跳过；接口、构建输入、离线依赖复核通过。原安装程序和语言表散列未变。另行联调与许可不包含在 81 项中。

### 117 真实工程及模型联调

- 经授权使用冬之花 SpliceFades 工程及 Teio 副本。116 并排版 `integration117/winter1.log`：797 个块、338 过渡、777 标记，参考谱、拖动、保存重开、淡化与时钟、编辑后可听渲染通过；原件与隔离输入的工程、清单和 349 个 WAV 散列相同。截取该工程 25.0187 s 的 ta 对应录音 5.88–6.28 s，前后各补 150 ms 静音，导入、迁移与重开通过；FCPE 逐帧 33 有声 / 37 无声，缺失和不匹配均为 0，起音移调 4 帧通过。
- `MainJapaneseAutoAnnotationSmoke.h` 原诊断在模拟同工程素材冲突时重置了文档身份，115 引入的跨文档保护因此拒绝后续发布。只将冲突演练改为同文档 replace，不改产品保护。`integration117/jp2` 使用冬之花同一条完整录音，实际 ASR / TIFA、取消、同窗刷新、手动校正保存及文件夹发布通过。原始输入和测试产物不进入 Git。

- 独立 MCP：使用全新临时目录、显式会话 ID、后台代理和测试窗口，不连接在用工程。116 处理 `set_track` 仍以整份草稿替换；117 在 `ProjectModel::applyTrackMix` 对单轨纯混音一次存史并同步发布，`MainComponentMcp.cpp` 暴露准备代号，保留非混音草稿校验。`liveC` 撤销正确还原了独奏，不能作为全混导出；`liveD` 先核对撤销后独奏和音量，再重做并导出。94 工具可见，冬之花片段与第二轨实机播放时静音、独奏、声像、音量变化保持准备代号 5，游标推进。双轨 48 kHz 输出 471895 帧，首段峰值 6775，右置伴奏独奏段左右峰值 0/426。`qa117b` 完整严格 81/81，程序 SHA-256 `C9128EFC3F60F9FDACF9FE9BB18CC515902149BDA2106A0F70434D07B892DAA9`。未推送。

- 用户暂缓 DS 歌手和工作台实测。补充 `analysis-delivery`、`native-edge-profile-gui`、`joined-vibrato` 通过。`native-virtual-connection-ui` 发现来源显示入口和绘制缺失，已接回只读区间条；无声端点先确认幅度而不直接生成。`native-force-connection-ui` 原断言要求废弃的跨源实体拼接，现检查虚拟组、原片段与手绘保护、连续有声端点滑音、开关 PCM 和热缓存一致性。纯乐谱无物理源时走音高图，不能误入虚拟音频组。`suppC`、`suppF` 分别通过；后续重新统一部署。

- `wheelH` 暴露真实工程绝对路径与副本目录不匹配，测试限同名且字节一致的录音重定位。`wheelI`–`wheelK` 确认该 ba 原本已有手绘音高，不能清空；`wheelL` 分别检验保留手绘与内存中未手绘的对照，不改原件。三次替换命中目标，19 点最大音高差分别 0.00000763、1.43869781、0.94815063 半音；音符位置、歌词、时长和 MIDI 不变。去除该诊断的速度门槛与计时输出，保留操作完成超时保护。
- 新增五个补充入口后 `qa117g` 和最终 `qa117l` 严格 86/86，无跳过。最终并排 SHA-256 `3A52D5D3852096BAE355E115C629A1471C40764D1E578E14A992980B921B0752`；`liveL` 经独立 MCP 启动两个 GAME/FCPE 任务，一项正常完成、一项取消，静音撤销恢复干净保存点，双轨播放期间代号不变，导出 471895 帧。351 项原始输入比对相同。真实跨屏仅有单屏环境，布局夹具不能替代；DS 歌手与工作台按用户要求暂缓。
- 许可：本次相对 114 不增第三方源码、模型或二进制。保留 MIT、GPL 和第三方声明；JUCE 授权路径、K0 与本地 MLD 转授权及组合分发条件见 `external-inputs.md`，不能凭文件比对声称获准配布。未推送。

### 118 整首工程实机记录（仅文档）

- 程序仍为 117 最终并排版，未改源码。`integration117/fullB`：独立 MCP 打开整首冬之花副本，4 轨、342 片段、1296 音符；音量修改后撤销与原快照一致，另存并重开后轨道混音、片段位置和 MCP 快照公开的全部音符字段一致；从 24 s 实机播放，游标推进且无合成警告。`fullA` 失败原因是脚本字段名错误，与程序无关。原工程和声库清单散列未变。
- 该比对只覆盖 MCP 快照公开的字段，不含未公开的内部字段；播放只核对游标和警告，未做听感评价。
- 仍未验收：真实 DS 歌手（预测、取消临界点、历史试听、弹窗）、工作台本体与自有模型（用户暂缓）、实机跨屏（本机单屏）、组合分发授权（需人工确认）。推送条件未满足，未推送。

### 119 F6 与连接提示

- 核实“虚拟连接与硬分割配合”：同一录音的连续切片按既有规则不能建虚拟组，常规操作下不会与 F6 冲突；可达的冲突是切口上的滑音。保留现有保护（不自动删除用户的滑音），去掉滑音后可正常切换。`NativeNoteSeparationSmoke.h` 加入该流程回归。
- 分割、滑音、虚拟连接共 38 条提示原来只有英文，已在 `translations.tsv` 补齐五种语言；日、韩、繁文未经母语者校对。`SpliceEditor::report` 统一经 `I18n::message` 显示。数据损坏类内部诊断保留英文原文。
- `qa119a` 85/86，失败项为新用例的错误前提（对连续切片建虚拟组），改为真实路径后 `qa119b` 严格 86/86，在构建目录运行；并排版只复跑 5 项，通过。并排程序 SHA-256 `571A4C50C5D22FB5986FE34BD18F1DD9C959B533D556EA4344795E90C664CD1E`，私有语言表同步更新，原程序和原语言表未变。未推送。
- 回退至 118：提示恢复英文，工程数据不受影响。

### 120 DiffSinger 进程内 ONNX 推理

- 保护表：2026-12-24 用户明确同意修改 `DiffSingerRenderer.cpp`，只更新这一条（`02fefc855b07e650fe18a54bb6e336d730ba5f43f4ec7f655e0fceebd3eb5db4` → `3b2c44a8d291856595a7dcba038c937ec618d81374b34c5a16b319f6498f001f`），其余 140 条不变；旧表存 `new-031-history/protected-before-120.tsv`，归档工具中整张表的封签同步为 `5d3325cbdcb5a4a101005680119202868f1a1e432d8e0994df5030a154325d19`（旧工具存 `migration_history-before-120.py`），回退至 119 时须一并恢复。
- 推送条件（用户最新要求）：等用户提供模型、DiffSinger 最终测试通过后才能推送，此前不推送。
- 发布：用户明确授权后，119 层以提交 `b5b651153c8474b35056acf85d0f46f6543b0230` 追加到 `0.32-rc1`（父提交 `acb6b23`）；提交说明列出未验收项。120 层未推送。
- 改动：新增 `DiffSingerNative.cpp/.h`（音源、规划、预测、合成、推理线程）和 `DiffSingerLexicon.cpp/.h`（拼音、CMUdict、英文生词预测），`DiffSingerRenderer` 不再启动 Python 进程。请求与返回格式、界面、工程数据、参数锁定规则不变。`engines/diffsinger/*.py` 原样保留作参考（保护表未动），不再部署；打包清单同步去掉这些脚本，`python.exe` 仍供 HF 后端、HAMOOD 等其他功能使用。
- 参照 OpenUtau 的部分：模型输入、时长分组、起始辅音、采样接口。相对原 Python 版的有意差异仅一处：`max_depth` 大于 1 且未启用连续加速时按 1000 步换算（OpenUtau 做法），原版直接报错。
- 对比（合成音源 A/B/C：固定随机权重，非真实歌手）：84 个请求全部一致，21 段音频最大差 3.65e-06；12000 条中文和 1560 条英文读音全部一致；四个时刻取消后可继续合成，结果与未取消时相同；DirectML 与 CPU 相关系数 0.999999。`exp2` 单精度末位误差会使声码器相位漂移，已改为双精度换算。
- `qa120c` 严格 86/86。编辑器 DS 诊断 13 项全部通过。修复两处既有缺陷：① 合成完成时自动写回预测参数会改变工程版本号，从而取消正在等待的空格播放，用户需再按一次（`MainComponent::timerCallback`）；② 右键其他轨道的 DS 音符时，“局部重算”只认当前轨道而误拒，现按被点音符找轨道（`validateDsScope`）。其余失败为诊断过时：写死中文界面、旧工程歌词、无参数预测的音源、旧菜单入口，已改夹具；用户文档中“未选音符时生成整轨”改为现行的两个独立菜单。
- 夹具：`DiffSingerSmoke.h` 改用无设备引擎，原写法与真实声卡回调并发会崩溃（119 同样偶发）；`DiffSingerParametersSmoke.h` 补上轨道类型。
- 构建：新增源文件后须重新运行 CMake，再由 `build.ninja` 派生 `check05.ninja`（把 `HachiShifterNext_artefacts/Release` 换成 `Check05`）。
- `DiffSingerProjectCache.h` 受保护，未改；引擎标识由 `DiffSingerRenderer.cpp` 写入请求参与缓存键：旧工程的 DS 缓存会重新合成一次。并排程序 SHA-256 `86441A4EC18DDF9B6137805795CBDEF1C71749CF702A0075F7AC137E689CB4D5`。真实歌手的听感和兼容性未验收。
- 回退至 119：恢复 Python 后台，须同时恢复部署脚本与 CMake 配置；工程文件无需转换。

### 121 扳手与调音、拼接实时对应

- 用户报告：拖入的 `a` 切成 x、y 后，扳手仍只有整个 `a`，点 x 或 y 都无法调整对应音符。
- 根因：① 库里有该录音标注时，扳手只读库内行，忽略工程音符；② 扳手改动只在草稿里，保存才写回；③ 扳手打开时不接收工程变化；④ 选中不互传，也没有整体与分段的上下级显示。
- 改动：未入库的摆放（raw placement）以工程音符为唯一依据，每次编辑立即写回，共用工程撤销。切分、合并、改名、删除调用调音界面同一组命令；边界和发声点由 `applyWrenchRegions` 的 `WrenchPlacement` 只改动过的音符。库内整条留在 `MaterialAnnotationSession::contextRows`，画成上方总条，保存入库时原样写回并追加分段。块的高度取工程音符音高。修复横幅中的 `Â·` 乱码。
- 保留：未切分且库内标注与音符一一对应时，仍先显示库内标注，第一次编辑起转为实时写回。
- 已入库的摆放仍须保存才写回，因为会改共享素材库；调音界面仍不能切分已入库音符（沿用原规则）。打开时若库内有包含分段的整条，同样显示为总条。
- 验证：新增 `--smoke-wrench-sync`（35 余项断言，合成录音）并加入回归；`qa121a` 严格 87/87；`main-material-variants`、`variant-asset-ui` 通过。`single-entry-ui` 两项失败，120 程序同样失败（诊断仍查旧编辑器类），未修，不计通过。未做真实录音的人工操作验收。
- 并排程序 SHA-256 `643DC39EAB2D4B663F01FB49966AE37B901F204346CC245A0F5B51F1325C94AC`；未推送。回退至 120 无需转换工程。

### 122 扳手支持拼接切分出的独立片段

- 用户以实际工程反馈：在拼接界面切开“鸡掰”后，选任一段进扳手都只有 1 个发音，且选中不对。121 的合成用例只覆盖同一片段内的切分，漏了这种情况。
- 根因：① 拼接切分（以及切开后移开一半）把两段放进不同片段，仅靠音符的 `originallySoftNext/PreviousNoteId` 相连，121 只看一个片段；② 拼接点选不改变当前片段，扳手却按当前片段定位；③ 先前入库的 0–284 ms 标注几乎等于第一段，被当成整体显示。
- 改动：`registrationPieces` 按切分关系收集同轨、同一录音、源时间不重叠的片段；按选中音符定位。跨片段编辑走 `ProjectModel::editWrenchPieces`：外边裁剪或露出原录音，合并、删除后保持剩余分段相连，整体一次撤销；合并会丢失调音数据时拒绝。与某段重合超过九成的库内标注不再画成总条，多条总条分层。
- 验证：`--smoke-wrench-sync <输出> [工程]` 增加跨片段的选中、改名、边界、合并、切分、删除、移动、入库与撤销；用户工程副本两段均通过，工程内容不变。`qa122a` 严格 87/87，`main-material-variants`、`variant-asset-ui` 通过。用户原工程未改动。
- 并排程序 SHA-256 `1DD1CACA546B1FD9F026A0737C8DB55EDDCA25BCC2216825CACCC019EE50D857`；未推送。回退至 121 无需转换工程。

### 123 拼接界面删除选中音符

- 用户要求拼接模式也能删除音符。原先删除按钮和 Delete 只处理独立的单音符片段；同一片段内切出的音符、相连音符和多选均无反应，右键菜单没有删除，Backspace 不支持。
- 改动：`SpliceEditor::deleteSelection` 删除全部选中音符，调用调音界面同一个 `ProjectModel::removeNotes`，一次撤销，空片段一并移除。Delete、Backspace、工具栏按钮、右键菜单共用。
- 验证：`--smoke-wrench-sync` 增加同片段、跨片段、多选、原声轨、按钮、空选区与撤销；`qa123a` 严格 87/87。
- 并排程序 SHA-256 `139555D33101AF2346DFB25CCB46EBD27AC7D28AC7E43E13F5BBE6E5E682EF93`；未推送。回退至 122 无需转换工程。

### 124 拼接素材音高测量与登记提示条误报忙碌

- 用户报告（实际工程）：① 标注时一直提示“请等待当前任务完成”，实际没有任务；② 拖入的素材音高没有正确识别，无法正常调音。
- 根因①：打开工程会自动探测未入库录音并显示登记提示条；`projectRegistrationOperation` 在用户点选前一直非空，被 20 处检查当作任务进行中。改为 `projectRegistrationBusy()`：用户确认登记后到结束才算忙，提示条本身不阻塞。
- 根因②：拼接界面拖入不安排音高分析，音符停在占位 C4；分析前切分会把占位值存成参考；后来即使拿到真实参考，中心仍留 60，移调按错误起点计算（“鸡掰”实测约 64.5，差约 4.5 半音）。
- 改动：`splicePitchMissing` 的片段自动进入现有分析队列（也覆盖旧工程和切分后的片段）；`adoptSplicePitch` 按各段自己的源区间取中位数和完整轮廓，保持整块不拆分；用户已设的目标音高不变，未设过的从实测音高开始；手绘曲线保留。读取旧工程时，已有真实参考但中心仍是占位值的，打开即纠正。无声段标记为已测但不可调。
- 验证：新增 `--smoke-splice-pitch <输出> [工程] [录音…]` 并加入回归；`qa124a` 严格 88/88。真实素材使用 GAME+FCPE：两段录音音高跳变 0 处、2 处（内置检测器为 3 处、27 处），与独立 YIN 算法一致；用户工程副本 5 个音符全部测得。用户原工程未改动。听感未验收。
- 旧工程的合成结果会变化：同一目标音高下，移调量按实测起点重算。
- 并排程序 SHA-256 `8DECE6CB6B5BD853651B8D64F23E88C6E5E3C1E53884A609C122C902A412F032`；未推送。回退至 123 无需转换工程。

### 125 拼接换轨、辅音碎片合并、多选整组移动

- 用户报告（实际工程）：① 素材误放进衔接轨后移不出来；② 辅音被切成或识别成两部分后，无法合并到正确位置；③ 选中多个音符后不能一起移动。
- 根因①：只有独立单音符片段可换轨，含相连音符的片段一律拒绝；没有存储音轨编号、按类型自动显示在衔接轨的片段，移回一号轨时因编号相同被当成无变化。改为 `ProjectModel::moveSpliceNotes`，整个片段换轨并记录为明确选择；原声轨仍只接受未变速的单个素材并说明原因。拖动、右键“移到音轨”共用。
- 根因②：合并命令拒绝无音高音符，扳手不显示它；普通合并保留前一个音符，会丢掉后面音节的音高和发声点。新增 `NativeFragmentJoin.h`：无音高块，或短且基本无声的碎片，并入相邻音节；音节的音高、曲线、发声点在时间上不动，只把声音和辅音区补回。调音 F6 边界、连接工具、右键“并入相邻音符”、拼接连接、扳手合并共用；分属两个片段也可合并。夹在两个音节之间时右键优先并入后一个。扳手显示“无音高”块，但不写入素材库。普通音节的合并规则不变。
- 根因③：拼接界面拖动前会清掉多选，也没有框选。现可框选、Ctrl/Shift/按住 Tab 点选，拖动或方向键整组移动，一次撤销；整片段平移保持时长，与未选音符相连时沿用调音界面的移动规则。调音界面增加按住 Tab 点选和框选追加。
- 验证：新增 `--smoke-splice-editing <输出> [工程]` 并加入回归；`qa125a` 严格 89/89。用户工程副本：两个衔接轨片段可移出；“踩踩背”开头无音高块并入后，起点 14.5413、发声点 14.7188、音高 64 不变；全部拼接音符整组移动准确。Tab 按住点选依赖实体键盘状态，自动测试只覆盖按键不丢焦点，未实机点按。
- 并排程序 SHA-256 `BF526CC0BCB4DD0A630BBCE2F60BBD87123CBC4B92DD5E49BB3BF23861E3EEFB`；未推送。回退至 124 无需转换工程。

### 126 合入 dev 的五音名称、轨道互换与绘制音符

- 来源：`dev` 在 `fc04513` 之后由 AT-15A 追加 `698c155`（FBFQ 五音名称、MSVC 兼容）和 `c427ace`（UTAU／DiffSinger 轨道互换、绘制音符、MIDI 默认谋）。以 `fc04513` 为基线三方合并 125 层：产品代码无文本冲突，对方新增行逐行核对无丢失；仅说明文档两处两边保留，三份生成文件重新生成。
- 合并验收发现并修复 124 层引入的问题：同轨有一段素材未测出音高时，已测素材无法改长短。原因是整条轨的音高线变成共享曲线，单个片段的重新规划被拒。`resizeNativeNoteEdge` 对没有跨片段联系的素材改用其自身音高线，相邻素材仍限制长度。
- `SpliceSmoke.h` 的界面部分先等待后台测音高完成，再比较逐字节内容；比较标准不变。原写法偶发失败，差异仅为音高数据。
- 验证：`qa126b` 严格 89/89；`splice-editor` 重复 40 次通过；对方文档列出的检查通过，仅 `unified-draw-action` 的 `native_curve_preserves_source_facts` 失败，125 层与对方记录相同；DiffSinger 84 项对照一致；用户工程副本通过。用户工程中虚拟连接两端的音符仍不能单独改长短，属原有规则。
- 已验证的构建 SHA-256 `244FDC1318AB0566CF103E0434CC5CA4D9373D1FE1D4B271F246D290C4695760`。归档时编辑器正在使用，并排程序仍是 125 层，未替换。回退至 125 会同时去掉对方的功能。

### 128 合并分割时误存整条音轨的音高线

- 用户报告（实际工程）：一个音符的音高在数个八度间密集乱跳。工程中该音符长 0.302 秒，却存有 1624 个控制点，1559 个在音符之外，横跨 2.37 至 14.5 秒。
- 根因：`planNativeNoteJoin` 把共享音高线的全部片段写入合并后的音符。同轨只要有一段编辑过音高，共享线就包含其他音符；此后这些旧点与其他音符自身的音高按时间交错。上游原有写法，非 125 层引入。
- 改动：合并只保留两段自身（含原有越界控制点）的范围；`repairJoinedTrackPitch` 在读取工程时裁掉已写入的多余点，条件为原生轨、越界点不少于 32 个、覆盖其他完整音符，且没有 `pitchSupportAuthored`（用户画到音符外的曲线）。
- 验证：`--smoke-splice-editing` 增加合并前后全轨音高比较（最大差 3.8e-06）、旧工程修补、用户越界曲线保留；`qa128a` 严格 89/89；用户工程副本打开后越界音符为 0。用户原工程未改动。
- 未改：该素材为嘶吼音，检测到的低八度成分（约 48 与 55，主音约 67）仍保留在源音高中；另有音符的元音被压缩到接近零长，点集中成竖线。
- 已验证构建 SHA-256 `1A771D5C2527925CCE59451243CF86E28474773E94A3FB91C700A80F3D75739F`，并排程序已更新为该构建。未推送。


### 129 删除音符时移除录音残音

0.31 没有同名删除辅助函数；dev276 与 128 的 ProjectModel::removeNotes 仅对无音高块切除实际录音。现在普通原生录音音符也走同一源时钟裁剪，保护未删音符重叠区和其他录音的双向软边，保留按谱绑定、UTAU/DS 及原文件。旧工程缺口不能一概推断为删除，不批量改写。工程副本单独修正 7.203–7.462 秒该录音的开头，独立导出前 250ms 峰值 0.363914 → 0；其余片段和绝对音符时刻核对不变。qa129a 90/90，另测裁剪恢复；听感待确认。并排版 F876E3FE，未推送。反向补丁恢复 128，不需格式转换。


### 130 拖动预览、先行点锁拍、AstraF0

沿用 dev276 / 129 的编辑器时钟和 ONNX 会话，不替换为 0.31 的拖动路径，不变更受保护 UTAU/DS 实现。旧预览在新帧求解时被清空，现保留完整帧、只提交最新鼠标位置。已有 P 标注的原生录音改变辅音速度或扳手 P 时，按源映射补偿工程时间，保持 P 与末端，连续段从前一元音借时；无法保持合法时钟则拒绝。无显式 P 的纯起音时柄仍按原约定。

设置 → 算法 → 音高线提取，默认 AstraF0；可选 FCPE。切换时询问是否重测当前原生调音轨。重测只跑基频识别，目标线与手绘控制、时值、颤音保留，整次一次撤销，版本失配丢弃。模型按摘要隔离缓存。模型与许可来自 https://github.com/KakaruHayate/libastraf0/tree/a37947ab5b85b21d58a174355dad352944125396/models （FP32，MIT）；使用 https://github.com/KdaiP/AstraF0 的默认解码与特征参数，未复制 MPL 库实现。构建前运行 `tools/prepare-astraf0.ps1`，模型外置，不含在源码补丁中。缺模型时设置自检会提示，普通分析可回退，显式重测拒绝错用引擎。

qa130a 两项失败，修正无 P 和普通切分边界后 qa130b 专项 3/3，qa130c 严格 90/90。真实工程副本：55 次速度编辑最大 P 偏移 1.78e-15 秒；57 个音符切换两向各 6646 个合成目标，最大误差 7.63e-6 MIDI。设置取消、接受、保存重开、撤销，拖动期间重绘检查均通过。未做主观听感和实机长拖目视验收，不宣称所有素材识别更准。并排版 8E40F43D，备份 E:/HachiShifter-QA-rc1-116/astra130/before129。回退时还原 129 程序和私有语言表、源码逆向 130；重测后如需原始测量请撤销或打开重测前副本。未推送。


### 131 GAME 命名权重优先

0.31、纯 dev276、130 的 AnalysisService::resolveGameDirectory 均先返回平铺根，导致安装目录中已有 medium/small 时选错模型。新规则优先匹配命名子目录；纯平铺仍兼容，有完整命名子目录时不把未标注的平铺文件冒充缺失档。沿用显式路径及原生降级逻辑，不改 UTAU/DS。130 安装版补测 qa130d 严格 90/90，但额外四项失败。131 在 medium 和完整混合模型两份隔离目录各通过 18 项 GAME 检查，qa131a 严格 90/90。其余绘制和工具窗口三项仍待查，未换并排版、未推送。逆向 131 恢复 130，模型无需改动。


### 132 绘制与窗口回归契约

补查 130 的额外失败。0.31、纯 dev276、131 的 PianoRollComponent::beginDrawingNote 均自动找空位，精确插入 ProjectModel::addNote 才拒绝占用处。原诊断把两者混为一谈，且默认 1/64 时值小于吸附格。现分别验证严格拒绝、连续点击定位下一空位、同格不叠音、1/16 格下点击命中，并独立保留 1/64 拖动及单位测试。原生手绘按 0.31 的源元组契约检查所有原始时刻、音高、去颤及清浊值不变，新增时刻只能是邻点插值；语音与新增音符仍要求数量一致。dev276/131 诊断仍找旧 OTO 类型，实际 openMaterialEditor 打开 NativeMaterialWaveformEditor，现核对其概览、窗口与内容身份且不发布标注。没有改业务动作或受保护合成。

qa132a 隔离和 qa132b 安装各严格 95/95，独立六项包含混合 GAME 自检通过。并排程序 4BE4166D108E00224ED8BC3205C8DA05EF085349C487860CFA2FFAAFBE7A6D92，130 备份在 E:/HachiShifter-QA-rc1-116/draw132/previous130.exe；原程序、原表哈希未变。反向 132 到 131，再逆 131 到 130。实际长拖、跨屏及分发许可未验收，未推送。


### 133 原生窗口连续拖动与离屏恢复

0.31 没有 dev276 的异步 startTimePreview，132 保留 dev 预览和 130 的旧帧交接；0.31、dev276 的 ModelessWindows 均无 115 的 revealTitleBar。只在 SplicePitchSmoke 增加可选原生窗口夹具，不改变产品或触碰在用会话。连续多次改变方向、每次发三条组件事件再核对实际窗口绘制的音符时间，松手必须采用最新位置、只产生一次撤销。另将测试窗移出桌面并复用，检查标题可达、可达时不重定位、最小化后恢复。三轮各 128 次绘制均未退回原位，qa133a 严格 95/95。测试不是性能计时或屏幕像素录像。仅检测到一台显示器，未验证真实跨屏；许可策略自检不代替人工授权。安装版 132 未更换。逆向 133 仅撤诊断与文档，未推送。


### 134 默认分析资源和声明核对

0.31 有 FCPE/GAME 两版共同清单，纯 dev276 无同路径规则；133 保留共享模型但未纳入 130 的 AstraF0。按 AnalysisService 的实际路径补上权重与模型目录 MIT 声明，另补 GAME medium 必需的 config.json 和 bd2dur.onnx。prepare-astraf0.ps1 对两个文件独立验证固定版 SHA-256，增加不联网不落盘的 -CheckOnly。保留 WCS、UTAU、DS、FCPE 及全部既有排除项。

源、隔离构建和安装目录三组摘要相同；缺失/错误文件四组拒绝，缺目录不创建。E 盘新目录固定版本下载和重复执行未覆盖通过。规则 36 个两版必需项、27 个完整版项、4 类省略，9 个负例通过；构建输入 194/25/6。未动产品二进制、未运行打包器。逆向 134 只还原清单、脚本和文档，不删除本地模型。声明和哈希不等于组合分发授权，多屏及人工许可仍待验。


### 135 轨道菜单与空隙编辑验收

0.31、dev276 和 134 均有 noteMenuItemsFor；dev276 诊断沿用导入即 UTAU 和固定中文标题、总项数假设，实际已有原生导入、翻译和音高网格子菜单。初次额外八项有六项通过，另两项为菜单前提失效、误传输出路径代替工程。以显式轨道类型核对每个旧命令 ID 的唯一性及高级菜单次序，并核对原生音高网格三项。gap-menu 新增内建 8 音符夹具，先存原坐标再检查前音不动；无首轨、首片段或不足七音时受控拒绝，避免越界。不改变用户菜单和音频逻辑。

qa135a 隔离与 qa135b 安装严格各 103/103。安装版原生长拖 128 次重绘、撤销及窗口恢复通过；短工程返回 3 和明确原因。并排程序 BCB6CCBE3F687DC749958ADD0F74FF84D203149AA7AAE74804E84B45E273A505，132 备份 E:/HachiShifter-QA-rc1-116/menus135/previous132.exe，原程序和语言表未变。逆向 135 恢复 134；未打包。目标 0.32-rc1 的 65eb666 是 acb6b23 后继。单屏、真实 DS 歌手与工作台暂缓、组合分发许可仍未验收，未推送。

### 后续核对


115 不是终点。处理分割后继续 114 之前遗留的六组任务；开发期间保留相邻差异、改动理由和逐文件记录，最后集中核对补丁链从 00 正向至末层、末层逆向至 00，另标出回到 114（`acb6b23`）的方法。未通过全部验收不追加推送，不改写 `0.31` 和 `0.32-rc1` 既有历史。

- dev 主体：原生编辑器、工具栏、拼接、素材、声学、缓存、播放调度、优化和界面以 276 源码为准。逐条检查 0.31 原生模式更好的思路和工作链路，融入 dev；对照操作步骤、状态保持、回退和重新打开后的结果。不要用前一轮的局部重写替换。
- 0.31 语音：独立文件已回补，仍需在共享模型、播放、参数、导入、设置、GUI、MCP 和构建入口逐项接线。仅原生模式可用不能作为完成条件。
- 上游独有及更优实现：按实际行为对比独立导出、恢复与撤销、轨道视图、窗口适配、联合颤音、插件、MCP、原生后端等。记录采用、融合、已有更优或不适用的理由与证据；不能只检查上游独有路径。历史日志、逆向记录、生成物和过期清单不作为功能回补。保留必要运行源码、依赖、版权和许可证。
- 构建用 16 线程，合并相关改动再验证，不跑性能测试。中间音频验证只用 MLD5，其他引擎留到最终验收。版本标识和源码清单收尾单独复核，不升级原工程或已有安装。

<a id="fbfq-1225"></a>
<a id="fbfq"></a>
## 2026-12-25 · 辅伴赋曲五音版

### 源码范围

`dev` 的合并提交 `fc04513` 与 `0.32-rc1` 的 `65eb666` 具有相同的源码树。此前的 `b5b6511` 和 `65eb666` 已包含 F6 嵌套分割、带音频剪贴板、实时混音、进程内 DiffSinger、扳手联动和拼接音高修复。本次在该基线上保留原生、UTAU 与 DiffSinger 的合成逻辑。

- 原编号 1 至 5 对应宫、商、角、徵、羽。[显示映射](../juce/src/FbfqLabels.h)与[翻译表](../resources/lang/translations.tsv)共用。菜单项 ID 1、5、13 仍分别绑定羽、角 清脆、角 平滑。工程、缓存和 MCP 保留原机器标识。
- 修正 MSVC 编译时的捕获与构造兼容性，并为主程序设置 16 MiB 栈。构建标识仍为 `dev`，CMake 版本仍为 `0.0.0`。
- [DiffSinger 对照工具](../tools/diffsinger-native/make-banks.py)避免对已经使用 `[1, 帧数, 128]` 的声码器重复转置。比较器和误差阈值不变。

### Windows x64 验证

| 检查 | 结果 |
| --- | --- |
| 编辑器严格回归 | 维护 10 项、扩展 74 项、WCSNDM 1 项、NSF 与中文 CVVC 3 项，合计 88 项通过，无跳过。 |
| 五音与工程兼容 | 选择器 17 项、渲染顺序与采样网格 75 项通过。合并前后两个五音版本双向读取羽与角平滑测试工程，保留原标识。 |
| DiffSinger 对照 | 84 个请求均与 Python 参考端一致，其中 68 个成功，16 个按预期返回错误。21 段音频长度一致，采样最大绝对差为 2.56 × 10⁻⁶。 |
| 实际音源 | 挚彬与 Umidaji 的“你好”测试通过音高生成、保存重开、DYN 调整、缓存刷新与 WAV 导出。4 个输出均有有效的非静音采样，每个 2.4 秒，44.1 kHz。 |
| 其他 | 150% 缩放下完成启动、最大化、还原与手动调整窗口。核对了 625 个命令行入口及 94 个 MCP 工具。 |

验证使用独立设置和测试工程。音频结果为数字检查，未覆盖主观听感、所有第三方音源、多屏操作和独立 TTS 工作台。完整回归需要模型与外置引擎，见 [README 的验证步骤](../README.md#验证)。
