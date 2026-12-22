# HachiShifter Next 本地工程交接

基线为 2026-12-22 核对的 Windows x64 编辑器 **0.31／内部更新 375**，配套 WCSNDM **0.0803**。HachiShifter Next 是歌声调音编辑器。上方编曲区安排轨道和片段，下方钢琴卷帘编辑音符、音高、时序、响度和引擎参数。原生模式能直接调录音，UTAU 和 DiffSinger 使用各自的音源与合成流程。本文从用户操作追到负责的代码、落盘位置和验证入口，供第一次接手本工程时使用。

## 1. 先找对源码、程序和包

下表中的目录沿用开发环境的命名。使用 Git 检出时，仓库根目录即源码根目录。下文的源码链接也能随整个源码目录一起移动。

| 要找什么 | 位置及用途 |
| --- | --- |
| 在哪里改编辑器 | `review-026-dev-20261023/HachiShifter-0.2.6-dev/source/`。目录沿用历史名称，当前程序版本由 [juce/CMakeLists.txt](../juce/CMakeLists.txt) 定义。该目录在本机是源码快照。需要提交或对比 GitHub 时，另行核对实际 Git 工作树、分支和提交。 |
| 用户实际运行什么 | `HachiShifter-0.31-本机构建/HachiShifter Next.exe`。同目录有运行资源和 `local-build-info.json`。核对一次安装是否生效，应检查这个 EXE 的哈希。 |
| 编译输出在哪里 | `review-026-dev-20261023/build-msvc-ascii/HachiShifterNext_artefacts/Release/`。仓库构建路径见[首页](../README.md)。 |
| 在哪里改引擎 | 工作区的 `WCSNDM-0.0803-Windows-x64/src/` 是引擎侧源码。编辑器侧的调用、参数转换和缓存管理在当前源码的 `juce/src/`。改引擎时分别核对实际运行的 EXE、辅助程序和来源清单。[原生 WCSNDM](wcsndm-native.md) |
| 当前源码 | 0.31／更新 375，二进制配布情况见 [GitHub Releases](https://github.com/openhachimi/HachiShifter/releases)。 |

工作区还有 `HachiShifter-integrated/`、旧配布和多份日期备份。开始改动前读当前源码的 [AGENTS.md](../AGENTS.md)。查近期行为用[更新记录](updates.md)，查职责用[代码总览](AI_CODE_GUIDE.md)，查文件和诊断命令用[源码索引](AI_SOURCE_INDEX.md)，查现有接口用[架构审计](AI_INTERFACE_ARCHITECTURE.md)和[公开签名](AI_API_REFERENCE.md)。

## 2. 一次编辑如何变成声音

主程序采用 C++20、JUCE 8.0.8 和 CMake。原生神经模型使用 ONNX Runtime，Windows 配布带 DirectML。Python 主要出现在特定引擎、分析任务和插件里。排查启动或渲染错误时先确认出错的是编辑器进程、外置引擎还是插件工作台，再查相应资源和日志。

| 层次 | 从哪里跟踪 | 维护要点 |
| --- | --- | --- |
| 操作与界面 | [MainComponent](../juce/src/MainComponent.cpp)、[TimelineComponent](../juce/src/TimelineComponent.cpp)、[PianoRollComponent](../juce/src/PianoRollComponent.cpp) | 上方负责片段和轨道，下方负责音符、曲线、选区和拖动。菜单、快捷键、手柄和自动化如果表达同一动作，应调用同一个模型操作。 |
| 工程与撤销 | [ProjectModel.h](../juce/src/ProjectModel.h)、[ProjectModel.cpp](../juce/src/ProjectModel.cpp)、[ProjectFileIO.h](../juce/src/ProjectFileIO.h) | 主关系是 `ProjectData → TrackData → ClipData → NoteData`。检查工程字段、稳定 ID、序列化、旧档默认值及撤销事务。复制轨道要保留设置、生成独立的编辑身份，并继续引用原素材。 |
| 原声分析 | [AnalysisService](../juce/src/backend/AnalysisService.cpp)、[GameAnalyzer](../juce/src/backend/GameAnalyzer.cpp) | 新原生录音导入后可先显示波形。FCPE 保存原文件时间轴上整段实测 F0，GAME 给出初始音符分段。音高尚未测出时只显示已有数据。 |
| 合成、混音和显示 | [AudioEngine](../juce/src/AudioEngine.cpp)、[RenderService](../juce/src/backend/RenderService.cpp) | 后台按引擎派发，音频层管理播放、混音、渲染波形与 WAV 导出。显示原声缩略图、读取源分析和显示合成后波形是三个不同的数据入口。 |

排查某个音“画对了却唱错了”时，先核对时间坐标。普通片段里，音符在工程上的起点是 `clip.startSeconds + note.startSeconds`。裁剪、拉伸、OTO 先行和虚拟连接组都会影响发声位置；读取源 F0 还要经过源时间映射。工程基准 A4 默认 440 Hz，可设 300–600 Hz，原生目标音高与播放、波形、导出共用该基准，FCPE 保留录音实际测得的 Hz。

## 3. 按用户报告的问题找入口

| 场景 | 当前行为和首查位置 |
| --- | --- |
| 原生录音调音 | 调音区有共享音高线、稀疏控制点、跨相邻同音高音符的颤音，以及真实重叠区的交叉淡化手柄。颤音转为标点时要覆盖整段。虚拟连接组默认关闭，启用时要检查连接处的音高、包络和交叉权重。先看 [NativeNoteTiming](../juce/src/NativeNoteTiming.h) 和[交叉淡化手柄](native-crossfade-handles.md)。 |
| 原生 WCSNDM | 用户选 WCSNDM 后再选 K0、K1、K2、HF，初始使用 HF。没有音符选区时改轨道默认，选中音符时可以单独或批量改内核和 FLAG。静态 FLAG 与逐音符线性曲线都要传入实际渲染。名称区分大小写，如 `Mo` 与 `MO`。从 [WcsNativeRenderer](../juce/src/backend/WcsNativeRenderer.cpp) 追到[原生 FLAG 说明](wcsndm-native-flags.md)。外部 WCSNDM 的 RE 有自己的[分区与 FLAG 对照](wcsndm-re.md)。 |
| 原生 MLD5 | 新轨按源采样率处理，满足时长、音高、音色、增益等条件时可逐样本原样回放。旧工程按轨保留兼容设置。多音符分割、软硬分界和按原声颤音峰谷分割会影响接缝。手动换音可为左右两侧重新匹配过渡，撤销应能还原整次操作。[Mld5Renderer](../juce/src/backend/Mld5Renderer.cpp) |
| UTAU 与音源库 | 普通、界、谋共用钢琴卷帘，OTO 负责偏移、重叠、先行和分段等源时序。查接缝要同时看前音尾部、后音辅音速度及重叠。修改重叠或先行后可以重新生成交叉淡化。选择少量音符时播放到选区末尾暂停。别名与另一录音文件名同名时，优先登记的别名。入口为 [UtauRenderer](../juce/src/backend/UtauRenderer.cpp)、[SampleSettings](../juce/src/SampleSettings.cpp) 和 [PronunciationName](../juce/src/PronunciationName.h)。 |
| DiffSinger 与导入 | DiffSinger 使用对应歌手的配置、音素和乐句上下文，由 [DiffSingerRenderer](../juce/src/backend/DiffSingerRenderer.cpp) 对接后端。USTX 导入要保留轨道、混音和辅音速度。首份节拍 MIDI 可让单空轨工程采用文件曲速，后续 MIDI 服从工程曲速图。Melodyne 导入的分段、先行和源时间映射从 [MelodyneImporter](../juce/src/backend/MelodyneImporter.cpp) 查。 |
| 素材管理与自动选材 | [AssetManagerComponent](../juce/src/AssetManagerComponent.cpp) 管理素材、发音标注和导入。原生自动选材可预览并一次撤销，手动选择的录音有独立身份。日语标注是导入后对素材发起的操作，使用可选的 ASR／TIFA。社区 CSV 有文件菜单和素材管理器入口。 |
| “无中生有” | [TtsGeneratorPlugin](../juce/src/TtsGeneratorPlugin.cpp) 从当前编辑器旁的 `plugins/tts/index-tts.json` 定位独立 IndexTTS 2.5 工作台。拼音候选默认两组单字、三组短句，可改原句和裁剪余量。整句和单字 WAV 都回传启动它的工程。已保存工程写到工程目录的 `无中生有/`；未保存工程先暂存，首次保存迁入，另存为复用已有文件。放弃未保存工程时可单独导出素材。编辑器退出时关闭其启动的工作台。[安装及回传协议](tts-generator-plugin.md) |

还有内置 HiFisampler、伴奏回放及 HAMOOD 和声／伴奏分析。HiFisampler 是内置的 PC-NSF-HiFiGAN 路径，WCSNDM 的 HF 有独立的调用入口。改界面文案时通过现有翻译接口更新[五语外置词表](../juce/resources/lang/translations.tsv)。候选素材、文件名、歌词等用户内容保留原文。

## 4. 哪些数据应该保留，哪些应该重算

| 数据 | 保存位置或身份 | 复用与失效规则 |
| --- | --- | --- |
| 工程编辑结果 | `.hjpx` 保存音符、曲线、轨道设置、上次活动轨道和各轨道的编辑位置、缩放等 | 旧档缺少新字段时给兼容默认值。验证时至少走一次保存、关闭、重开。涉及外部 WAV 时还要核对重开后能解析到同一素材。 |
| 编辑器使用习惯 | 本机设置 | 上下分隔比例、已添加的参数标签、上次打开音源的文件夹属于编辑器。轨道和设置页选择音源时共用这一条独立历史；确认后记住音源所在的父目录，取消保留原记录。 |
| 素材库分析 | 素材库根目录 `.hachi-analysis`；库不可写时用本机用户目录 | 持久保存整段 GAME 分段和 FCPE 音高，可跨工程复用。源内容、模型或推理配置变化后重新分析。手工发音标注独立保存。 |
| WCSNDM 源分析 | 原生使用软件目录 `Cache/WCSNDM/Native/原始素材名.cs`；不可写时转到本机用户缓存。独立引擎直接处理 WAV 时默认使用 WAV 旁的同名 `.cs`。 | 原生按原名定位，包内用时长、采样率和整段 WAV 内容摘要区分不同录音。裁剪、声道和组装输入各有 PCM 摘要。切换内核只补缺失分析。优先使用 WAV，缺失时查可还原声音的原生中间文件，最后查兼容的 `.llsm`。[格式与恢复顺序](wcsndm-cs.md) |
| 合成音频与渲染波形 | 与目标音高、时序、内核、FLAG、包络及接缝相关的渲染请求和缓存 | 编辑后允许命中源分析，但要重新产生受影响音符或连接组的声音，并刷新相应渲染波形。验证时做冷／热缓存对照，检查相邻音和导出。单纯平移或缩放视口应复用波形与时间映射。 |

排查长音频卡顿时，分别计量平移时间轴、拖动中的预览、松手后的模型提交、后台合成。平移只改变显示范围；拖动中的像素变化适合局部重绘；松手再提交一次可撤销操作。旧后台任务返回时要核对工程和修订号，尤其要防止快速切换工程、撤销或拖动之后把旧结果重新画出来。

## 5. 最近几次更新的界面约定

| 更新 | 接手时应保留的表现 |
| --- | --- |
| 332–333 | 对外版本改为 0.30。调音区横轴上方的“＋”添加响度包络或线性 FLAG 标签；点击标签展开或收起，“×”移除标签。音符上的曲线数据持续保留。 |
| 334 | 界／谋可移动的 OTO 分界可从音符或下方包络拖动，两处实时同步。分界与包络控制点重合时优先控制点。生成淡入淡出保留底部面板开合状态。 |
| 335 | 首次启动上方编曲区占 30%，下方调音区连同工具栏占 70%。调整后重启恢复；临时收起上方仍保留原比例。 |
| 336 | Windows 打开音源与工程打开／保存分别记忆浏览位置。复测应交替打开工程、选择音源、取消选择并重启，确保两套历史独立。 |
| 337 | 自动交叉淡化只更新音符包络，保留当前工具；移除或收起的参数面板不会因生成淡化重新出现。 |
| 338 | 右键拍点前的可见辅音可打开所属音符的菜单，适用于零时长拼字音符。用 `--smoke-prefix-note` 检查同音高前后音符的归属。 |
| 339 | 原生调音区框选多个音后，拖任一选中音的右端，以最早音头为固定点等比缩放。相邻双音的后音起点仍可调整共同分界。用 `--smoke-native-boundary-stretch` 验证手势与实际音频。 |
| 340 | 「文件 → 导出 WAV」在旁边展开轨道选择，选定全部或指定轨道后进入 WAV 格式设置。 |
| 341 | 线性 FLAG 保留尾段，分轨 WAV 避免重名覆盖，WCSNDM 按整段文件内容匹配原生分析。 |
| 342 | UST Mode 2 负时间弯音覆盖相邻前音尾部，保留零时长转折。中文 CVVC 音高换算保留精度，测试区分采样基准音和瞬时音高。 |
| 375 | [时间锚点](AI_CODE_GUIDE.md#handles375)。使用 --smoke-native-time-handles 和 --smoke-render-order 检查。测试和回退在 .tools/time-handles-375-20261222/。 |
| 374 | [笔记本高缩放窗口适配](AI_CODE_GUIDE.md#window374)。使用 --smoke-integrated-ui 检查。测试和回退在 .tools/dpi-374-20261221/。 |
| 373 | [音源库写入确认](AI_CODE_GUIDE.md#otoconfirm373)。测试和回退在 `.tools/oto-confirm-373-20261219/`。 |
| 372 | [仅文件名和别名可排序](AI_CODE_GUIDE.md#otosort371)。测试和回退在 `.tools/oto-sort-372-20261219/`。 |
| 371 | [音源库设置排序](AI_CODE_GUIDE.md#otosort371)。测试和回退在 `.tools/oto-sort-371-20261218/`。 |
| 370 | [MLD 统一选择](AI_CODE_GUIDE.md#mld370)。测试和回退在 `.tools/mld-selector-370-20261218/`。 |
| 369 | [UTAU 尾点衔接](AI_CODE_GUIDE.md#utau369)。复现截图、测试及回退在 .tools/utau-pitch-369-20261218/。 |
| 368 | [侧栏允许所有操作](mcp-live.md#allow-all)。本机验证和备份在 .tools/ai-approve-368-20261218/。 |
| 367 | [原生 PSOLA 与 AI 试听](mcp-live.md#psola)。本机对照、验证及备份在 .tools/psola-367-20261218/。 |
| 366 | [关联指定 Codex 对话](mcp-live.md)。本机验证和备份在 .tools/ai-share-366-20261218/。 |
| 365 | [侧栏对话与后台调音](mcp-live.md)。本机验证、截图和安装备份在 .tools/ai-sidebar-365-20261218/。 |
| 364 | [AI 选材、调音与试听](AI_CODE_GUIDE.md#liveai364)和[实时连接示例](mcp-live.md)。安装备份和实测结果在 .tools/live-ai-364-20261218/。 |
| 363 | [原生轨音高重测、素材收藏和模型自检](AI_CODE_GUIDE.md#nativeextras363)。回归与安装备份在 .tools/native-extras-363-20261218/。 |
| 362 | [删除音源条目后保留列表位置](AI_CODE_GUIDE.md#voicelist362)。回归与安装备份在 `.tools/voice-list-362-20261218/`。 |
| 361 | [拼字合并保留音高线](AI_CODE_GUIDE.md#prefixmerge361)。以同拍普通音为主体，回归与安装备份在 `.tools/prefix-merge-361-20261217/`。 |
| 360 | 修复[音源轨分段虚影](AI_CODE_GUIDE.md#segments360)，保持实际发声区和原生源时间映射。验证和回退目录为 `.tools/roll-ghost-360-20261217/`。 |
| 359 | 三种 UTAU 模式的拼字音符增加可点击的[上角标](AI_CODE_GUIDE.md#prefix359)，支持选中、歌词编辑和右键菜单。验证和回退目录为 `.tools/prefix-badge-359-20261217/`。 |
| 358 | 播放时检测输出断流和光标停滞，重开设备后保留选区与播放位置。见[断连恢复](AI_CODE_GUIDE.md#output358)。验证和回退目录为 `.tools/playback-recovery-358-20261216/`。 |
| 357 | UTAU 拼字的重复淡化与交叉区混合波形。见[自动交叉淡化](AI_CODE_GUIDE.md#utau357)。验证和回退目录为 `.tools/utau-splice-357-20261216/`。 |
| 356 | UTAU 手工音高线的句首拖动、跨音过渡和预览。见[音高线](AI_CODE_GUIDE.md#utau356)。验证和回退目录为 `.tools/utau-curve-356-20261215/`。 |
| 355 | 原生合成静音与失败处理、响度顺序、WORLD 漏检、NSF 清音和虚拟组。见[原生渲染](AI_CODE_GUIDE.md#native355)。验证与回退目录为 `.tools/native-355-20261215/`。 |
| 354 | LLSM2 清浊音交界与原生共享音高线修复。见 [LLSM2 渲染](AI_CODE_GUIDE.md#llsm354)。本机验证与回退目录为 `.tools/llsm2-354-20261215/`。 |
| 353 | MLD3 漏检恢复、MLD3 与 MLD5 清音保频拉伸。见 [渲染路径](AI_CODE_GUIDE.md#mld353)。验证和回退文件位于 `.tools/mld-353-20261215/`。 |
| 352 | MP3 等压缩源顺序解码、按采样点取片段。见 [共享读取](AI_CODE_GUIDE.md#pcm352)。本机验证和回退文件位于 `.tools/pcm-352-20261215/`。 |
| 351 | 公开版本改为 0.31，WCSNDM 保持 0.0803。版本核对与安装前文件见 `.tools/version-031-351-20261215/`。 |
| 350 | 拆出 12 组诊断与工具命令，合并编辑入口，修订历史回归。备份为 `源码备份/HachiShifter-0.30-更新349-维护整理前-20261215-141727.zip`，验证和安装前文件见 `.tools/maintenance-350-20261215/`。 |
| 349 | 独立离线导出、历史保存点、同值编辑保留重做、异步分析随导入恢复。修复前源码见 `源码备份/HachiShifter-0.30-更新348-播放导出及保存修复前-20261215-134429.zip`，验证与安装回退见 `.tools/export-history-349-20261215/`。 |
| 348 | 播放与工程重建分离、按需生成拖动预览、局部结构撤销、按连贯乐句复用音源合成缓存。优化前源码在 `源码备份/HachiShifter-0.30-更新347-长工程优化前-20261214-111846.zip`。核对记录和安装前程序在 `.tools/long-project-348-20261214/`。 |
| 347 | 工程只读快照、常用参数的精简撤销、混音缓冲与音源缓存键。工作区 `源码备份/HachiShifter-0.30-更新346-数据结构优化前-20261214-105235.zip` 为修改前源码。回归记录、音频对比与安装回退文件在 `.tools/editor-data-347-20261214/`。 |
| 346 | UTAU 重采样器留空或路径失效时，继承默认引擎的轨道使用 HiFisampler。重选有效文件即可切回。已单独指定引擎的轨道不变。回归和安装备份见工作区 `.tools/resampler-fallback-346-20261213/`。 |
| 345 | 选择有效重采样器会联动 UTAU 默认输出。若 HF2 返回 ERR 而 K2 成功，核对 hf_daemon.py 的工作目录是否还存在。临时测试目录清理前注意回收自己启动的空闲 HF 进程，避免影响正式安装。安装备份和验证见工作区 `.tools/resampler-pick-345-20261213/`。 |
| 344 | [MLD5 接缝诊断](mld3-melodic-integration.md) 入口在编辑菜单和原生音符右键。离线进程使用临时快照。验证及回退文件在工作区 `.tools/seam-ui-344-20261213/`。 |
| 343 | 原生轨增加 MLD3 清脆和平滑。Melodyne 素材增益和淡化归片段，MLD 虚拟连接对已充分交接的边缘免除重复保护。诊断和回归入口见 [MLD 使用与验证](mld3-melodic-integration.md)。 |

## 6. 构建、验证和交付

1. **构建。** 本机 336 使用 VS 2022、MSVC x64 Release 和 Windows SDK 10.0.26100.0。下例从工作区根运行，复用已配置的本机构建树及现有依赖。若换机器或要重建依赖，从 [CMake 工程](../juce/CMakeLists.txt) 核对工具链、模型和运行库；[Windows 另一套构建说明](windows-build.md) 描述 MSYS2／Clang 路径。
2. **选测试。** 用 [维护测试工具](../tools/run-editor-smoke.py) 选择场景。EXE 的 `--list-commands` 列出命令与参数个数，[接口目录](AI_API_REFERENCE.md#命令行入口) 给出源文件位置。改工程保存跑 `project-safety`，改视图记忆跑 `track-editor-view`，改音源目录跑 `voicebank-selection`（另需真实音源目录）。原生接缝可从 `native-crossfade-handle` 或 `wcs-native` 着手。需要操作已打开的窗口时，用[实时 MCP 会话](mcp-live.md)；独立工程自动化另见 [MCP 文档](mcp.md)。
3. **验到用户操作。** 如果问题只在已保存的旧工程出现，要用副本经过打开、编辑、撤销、保存重开。涉及声音的修改，再比较试听、渲染波形和导出 WAV。比如“连接处修改无效”，用同一对音符分别改音高、响度和交叉淡化，逐个切内核，确认有变化的接缝实际重新合成，同时已有源分析继续命中。
4. **本机安装与对外配布分开核对。** 用构建输出完成回归后，再核对实际使用目录的程序和依赖。更新本机运行文件前先让用户保存并关闭正在使用的编辑器。对外版本依用户要求变更，行为修改按约定记到 [updates.md](updates.md)。打包以[打包说明](packaging.md)和 [profiles.json](../packaging/profiles.json) 为准，用 [package-windows-profiles.py](../tools/package-windows-profiles.py) 先做 `--dry-run`。默认打 full、light 两份，正式 Windows 更新默认发布 light 附 SHA-256。两版都保留调音发声必需的 FCPE、GAME、声码器及共享运行依赖；日语分析模型、指定的伴奏分析模型和“无中生有”按规则归入完整版。

从仓库根目录执行以下命令构建 Windows x64 版本。

~~~powershell
cmake -S juce -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target HachiShifterNext --parallel 4
~~~

独立验证已安装编辑器的工程读写，使用临时目录隔离测试偏好和工程。下面的 PowerShell 命令会等待 Windows 图形程序退出，并输出返回码：

~~~powershell
$editor = 'C:\HachiShifter\HachiShifter Next.exe'
$runDir = Join-Path ([IO.Path]::GetTempPath()) ('hachi-check-' + [guid]::NewGuid().ToString('N'))
$projectOut = Join-Path $runDir 'project'
$previousSettings = $env:HACHI_TEST_SETTINGS_DIR
try {
    $env:HACHI_TEST_SETTINGS_DIR = Join-Path $runDir 'settings'
    $arguments = '--smoke-project-safety "{0}"' -f $projectOut
    $check = Start-Process -FilePath $editor -WorkingDirectory (Split-Path $editor) -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
    $check.ExitCode
} finally {
    $env:HACHI_TEST_SETTINGS_DIR = $previousSettings
}
~~~

**本次交接的验证记录。** 2026-12-08 对已安装的 336 使用隔离设置重跑 `project-safety`、`track-editor-view`、`voicebank-selection`，三项退出码均为 0。当时的 EXE SHA-256 为 `ca20121060a8593d57ad9cd37c197e13d2e05cf56acf7138cc314d6739feeb9d`，与本机安装清单一致。引擎听感、所有模式的端到端回归及 GitHub 当前发布状态均不在这三项检查的覆盖范围。

更新 337 的本机安装验证通过 `advanced-envelope`、`auto-crossfade`、`native-envelope` 和 `envelope-lanes`。已安装 EXE 的 SHA-256 为 `b4e0dc6df2c178fd8d73eb95b8cdb3667142da57a9d99a6999a1c29107cd372a`。中文 CVVC 的延迟淡化和实际音频检查通过，整套 CVVC 回归另有两项音高断言、一项工具栏布局断言在更新前后均未通过。
