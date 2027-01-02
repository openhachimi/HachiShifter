# 实际功能主入口、数据流与架构审计

## 第 35 层 · 音高生成器更名为「借刀杀人」

「借刀杀人」沿用 FlatPitchHost.h 提供的连接和写入接口。插件标识、清单、文件名及管道协议保持不变。

## 第 30 层 · FlatPitch 音高生成

可选的 hachi-flatpitch-v1 会话只连接启动窗口与对应子进程。capture 返回时序、音高、标签与一次写入凭据，ping 检查失效，apply 传入确认标记及按时间排列的 float32 绝对 MIDI 目标。消息线程校验文档、修订、轨、选区、点数与范围后调用一次 ProjectModel::setPointCurves。模型在进程外运行。保留 TTS 文件传输协议，未新增公共 MCP 命令或工程字段。[验证与回退](MIGRATION-031.md#flatpitch-30)

> [迁移规则](../AGENTS.md)强制执行。对比 UI → 模型 → 渲染/持久化 → 重开及 MCP，不只比较文件名。复用 dev 权威入口，补入 0.31 更好的操作链路；改公共接口必须列出依赖、回退次序和复测项并更新[清单](CHANGELIST-031.md)。

## 276：原拼接控件是唯一淡化入口

不再增加独立交叉窗口。成对的原生音符淡入淡出通过虚拟组现有权重入口消费一次，已配对侧不再进入独立混音乘法。仅在调音投影显示综合曲线，拼接只显示原手柄与斜线。

## 275：包络和接缝

`PianoRollComponent` 与 `SpliceEditor` 从同一投影获取逐音曲线；`AudioEngine` 在帧控制、物理源分配、混音三个时钟分别计算对应层。虚拟交接使用既有成对 writer，保留撤销、重开与零宽边界语义。[说明](vocal-envelope-275.md)

## 274：先改模型，停播再发布

播放期间同文档编辑只置待同步标记；原有播放图和未完成任务继续执行。停播后在主线程读最终快照，经原来的异步入口更新。换文档与离线导出不继承待播放版本。详见[说明](native-playback-274.md)。

## 273：模式与工具选择

`MainComponent` 负责模式、分组可用性与参数，`EditorToolPalette` 只派发工具选择，`PianoRollComponent` 和 `SpliceEditor` 仍拥有编辑行为。退出扳手复用 `requestRegistrationExit` 的保存/放弃/取消分支。视图菜单单独管理图层，不重写编辑模式。[说明](native-tools-273.md)

## 272：显示、试听和导出隔离

`MainComponent::syncAudioSnapshot` 传文档身份给 `queueSnapshot`。渲染键与仅供试听的兼容性摘要分开；后者不可用于跳过重算。队列在发布时更新同一任务的多个放置范围。显示选项只修改 UI 偏好，不生成新的工程修订。[说明](native-tuning-272.md)

## 271：源分析与渲染缓存分层

`AnalysisService` 仍为分析入口。源 F0、分段、频谱在各算法原本的分析边界复用；工程与播放器原有渲染失效逻辑不变。手动重分析在工作线程持有 `acache::Refresh`，忽略已有条目并在成功后更新。视图菜单只通过工作线程收集统计，不扫描于音频回调。[说明](native-analysis-cache-271.md)

## 270：时间和起音的编辑边界

[时间锚点与起音](native-time-handles-270.md)。钢琴窗只负责预览、选择和提交；手势完成时校验文档和修订号。调音区按钮和编辑菜单与 F5 进入相同的 Tool，时间工具只水平移动。起音工具、速度框和速度滑块使用同一速度事务，时间锚点只重排相邻固定点之间的时钟。存档、裁剪历史和 MCP 读取沿用 `SourceTimePoint`，不写第二张映射。

## 240：选择事件幂等与“可听音核”资格权威

[240实现与交付](<character-articulation-240.md>)。**选择通知只能是状态变化**：PianoRollComponent::setSelectedNoteIds 对相同集合+相同首音直接返回，MainComponent::focusNote/focusClip 另有同 id 重入守卫，防止 onNoteSelected → focusNote → focusClip → refreshProjectControls → refreshTrackEditingInterface → setSelectedNoteIds 自激（真实点选即栈耗尽 0xC0000409）。刷新函数不得把“重设一次选择”当刷新手段。

自动选材资格：连续性只在逐音 
ativeScoreArticulationBudget（真实时钟映射后的连续V/已有PCM支持/随音长缩放阈值）通过时局部启用，适配度优先于连续边数；缺料兜底仅允许同发音完整CV，不把V-body/错音当覆盖。音高侧：
ativeBodyPitch::measure/projected 是唯一音身校准权威（prepare 与冷读 verify 共用），只施加一个常量，禁止以 drift0/压 mod 换取音准，也不得把报告的校准量当已证明事实（verify 从 raw+clock 重算）。

布局：编辑栏控件必须属于某个 required 组，或同时注册到溢出菜单的类型分支；可 setVisible(true) 却不进入任何组会产生保留旧 bounds 的幽灵可点击控件。
## 239：同一桥writer与后台准备权威

[239实现与实测](<material-bridge-async-239.md>)。手动替换只把原来真实直连的相邻边界送入`NativeManualMaterialBridge`，复用Index/Catalog候选和`applyAutomaticMaterialSources(...,preserveExistingSources=true)`；后一模式要求精确live端点见证，跳过解绑/换源/重拉伸，但保留phone/row/manifest/WAV-SHA与真实右CV clock证明。已有两侧VC按原ordered IDs恢复，不能用preuttered起点猜邻音。原普通音高线适用于VC，不新增第三个owner。

`AudioEngine::syncProjectAsync`为GUI提交不可变快照的唯一入口，单worker/latest-only，昂贵重建不持renderLock；短锁接受最新generation/设置epoch后发布，旧资源后台回收。同步API/导出走同一准备lane和mixer。按轨artifact缓存以完整author+derived codec、rawF0内容摘要、运行态/外部stamp/本轨图等为依赖；不可用source-layout-only摘要短路。Main工程打开另用owned I/O pool，revision/document/token防旧请求覆盖新编辑；注册提示fingerprint后台化。实测不等于绝对零延迟，见报告。

## 217：有素材却不覆盖的四类根因与 Mod100 语义

[覆盖与跑调](<coverage-pitch-217.md>)。覆盖不足**不是**“库里没素材”：①`setNativeVirtualConnectionForNotes` 曾一律按回放起点排序，丢掉自动 `{左,VC,右}` 语义，右 CV 先行早于 VC 时被判反向/分叉——现仅对**显式自动三连**保留调用方顺序，所有真实交接/有向图守卫不变；②完整右 CV 的 C 属该音自身，不得从前音分数尾上限扣除，分数上限只约束附加 V 前缀，完整重叠只受真实前音支撑与非负起点约束（不裁 C/不压 C）；③原 OTO 无行或原生不可达时走**显式** `recoverAvailablePronunciations`，用同库可证单一规范发音补位并逐音写恢复见证，绝不冒充 UTAU 同源；④`br3`/`br2` 原 OTO 本身无行，保持显式未覆盖、不猜成 AP。跑调根因是 `sourceTrendMod100` 的 `drift=1,modulation=1` 把录音整段慢趋势当新旋律（无二次移调）；新 `Mode::sourceModulation100` 取 drift0/mod1，源 F0/UV/center/clock/SHA 与渲染器均不改。自动选材 GUI 与 producer 默认采用，`--retain-source-macro-drift` 显式回到旧行为。`NativeScoreMaterialReplacement.inc` 曾无条件重置 `drift=modulation=1`，会抹掉已准备策略，现只对锁定源趋势的自动绑定保留既有因子。**moresampler 实测 Mod100 仍保留部分宏观（同素材起音 64.75 vs 原生旧 70.20、目标 61），两者不等价，不得称等价或听感验收。**

## 216：独立原OTO选择与完整自然C重叠

[导入/连续/滑音说明](<import-selection-glide-216.md>)。`NativeUtauIndependentSelector`只做元数据决策，原生Catalog/完整CVVC clock/虚拟组仍各自唯一权威。关闭连续不使用新声学/长度taste重选。原OTO/原生P偏移只允许在同SHA、同一原始元音区间内映射；完整辅音时钟与实际至少4ms交接/有向图不放宽，原赢家不可达时必须显式披露，不能暗换源。曾试验扩大重叠预算但真实图拒绝，已撤回。Index与Model均使用同一CVVC时钟helper；不得只让Index看似可达而Model改选。canonical单音高线先取半开名义普通音身owner，音频贡献权重不再抢占音乐target；显式局部曲线仍覆盖。

## 216：参考谱面驱动调音输出（2026-11-16）

参考只读不等于无法驱动调音。GUI 原生导入默认配对参考层/空调音层，参考右键自动选材使用既有 Main 控制器。Model 的 `projectScoreReferenceTargets` 纯快照投影负责稳定身份与原父片段连续关系；点击输入由 `materializeScoreReferenceNote` 复用，自动 apply 在原 staged transaction 中复用。不要在打开面板/预览/取消时 live 建音符，不要复制另一套 Catalog/placer/bridge writer。完整来源/clock/NN/音高策略不变。历史 v52/v53 默认关闭与禁用右键的实现不符合用户意图，已纠正。

## 215：逐边完整C与真实多轨（实现/中央验证中）

[215契约/证据边界](<material-repair-215.md>)：自动非连续普通edge不得CV/VCV/VV静默降级；Index和Model都证明三端raw phones/完整C/manifest digest及真正虚拟组，连续链仍non-full-cut。choice只携带manifest路径+SHA，禁止每桥复制大manifest。真实clock仍唯一；明确UST/X速度不暗改，缺省用自然C+已有目标预算，不声称未知Melodyne预测器；`NativePitchCurveTimeWarp`仅精确组合时间，不新增renderer/源F0估计器。UI保留单一替换权威与owned debounce，SourceEdit/取消/late result安全保留。多轨producer复用原单轨Index/Model/NN/pitch策略，Model自身codec的`canonicalStateFingerprint`验证完整合并而非64bit quick hash或会清reference的registration fingerprint；冷读/逐边/逐轨音频仍须实际执行。

## 214：源事实与异步完成边界（已部署，非任意大工程响应保证）

[214说明](<material-interaction-214.md>)：VC 显示别名只是由精确 phone 符号产生的文字；是否真桥接仍需原始索引/timeline/inventory/几何证明，不能由名称、confidence 或 `physicalContext=true` 自证。右端 V-body 只供原有组装去重 C，不为素材树添加 VCV。真实物理 owner 的本次临时根在 Main-owned worker 发现，不强制注册。原物理源 replacement 的 preserveLabel 保留歌词/作者目标，不把普通音符强设为 score。分析 runtime documentIdentity 不持久化，exact/trim 由 owned stage+完整 SHA+revision/derived-pointer CAS 只合并派生字段；禁止后台任务直接触碰 UI，关闭必须 join。不可用任意 bell warp 冒称 Melodyne 或以小 synthetic dispatch 时长外推真实整段 UI 响应。

## 211新增边界（已部署）

[工作流](<native-material-workflow-211.md>) / [mod和读音工具](<native-modulation-pronunciation-211.md>)：推荐只物化同音Index原序，GUI不另做打分；自动动作显式选择已注册标注根，missing使用既有无source owner、一次staged事务，不全局裁邻音C。批mod与显式自动线Generate复用Model唯一writer/编码、既有最终线；日本语单表复用原alias映射，可选系统读音不冒充声库phonemizer。旧显式曲线、分析票据及已编辑音符的优先权不因UI假显示被绕过。

## 210新增边界（基线，整曲主观听验待验收）

- source truth身份经完整会话/逐字节核验；最新CSV已经含自动4150＋21修复/后7人工overlay及278保留，不能按文件名重导旧OTO或重引人工拒绝音频。WORLD历史可用性是有scope的派生证据，不是全后端物理真值。
- sourceSustain证据只派生原clock内固定attack／弹性body／固定release，不改源F0、幅度、P或作者V切分；未知不造核。原始时间Map仍唯一，raw vib与slow baseline分清。更长素材若有实质多音高/slur，必须按当前音乐意图验证资格，不能叫作更清晰或让duration覆盖已证不兼容。
- 推荐、手动单音picker、Alt滚轮与自动DP复用同一Catalog/metric比较/Model原子替换；cache仅owned快照，外部变化失效，UI-dismiss绝不计成source commit。实际成功一次undo，stale分析票据仍旧权威。
- 源标注注册是显式发布，不是导入录音/分析的副作用。原生项目根临时显示不迁移/持久注册；投影VC的顺序/颜色是display-only，不把跨variant选中偷偷合成一份源链。逻辑过渡别名需显式或完整真实绑定证据，原始歌词与源发布意图分开。
- native混合音频组的F0参与者不能包含无音源rest/br协议PB；纯host原协议与真实音频breath、音量分组仍保留。完整实测全UV域确实没有可估中心时保UV，不编造pitch；缺数据/有声负中心仍拒绝。
- NSF模型分析窗的相邻PCM与可听支持两层分清：默认半个实际model window，新增缓存epoch5；不是提前发声/双C或改最终音高。音质与真实长音逐窗F0仍须另验，见 [210说明](<native-material-clarity-210.md>)。

## 用户真实反馈修正的权威边界（209，验收中）

- HNSEP分离由显式default-OFF独立字段控制；旧UV保护不是HNSEP opt-in。UV标记及decoder策略保留，但不再默认向处理后音频硬插原PCM；legacy carrier仅诊断显式ON。存储/Model/UI/request/cache同字段，renderer唯一分离入口。
- 原生画线、scope切换、point与设置滑音面向resolved最终有效F0域，复用`planTrackPitchStroke`/`setPointCurves`与Model portamento，不让隐含底线writer被上层graph覆盖。HiFiShifter式一条有效线不要求内部丢弃note/hop/source分段。
- 虚拟真实支持与贡献的absolute时间是一次权威；NN/WORLD不得用逆origin local支持再作冲突门禁而打穿单sample，外部无该契约的part仍严格半开。作者fade/gain不可借修接缝任意抹除；内部legacy join与作者显式fade分清。
- source-mod100自动滑音须用有可靠时间支持的普通音身锚，不能把短高起音残差经Hermite扩散成整音跑调；typed VC不是第三个音高。旧saved manual曲线不因automaticPitch标志被覆盖；实际输出FCPE与用户参考另验，不只豁免window外数值。
- MLD5不支持NSF式source assembly并不允许吞组成员：既有逐owner DSP/同一最终F0/贡献混合单独声明，非single-decoder。每sync准备缓存只复用同一snapshot的canonical字节，不用revision掩盖late-analysis/source-reference变动。详细事实/尚未听验见 [209说明](native-seam-repair-209.md)。

## 原生自动选素材与数据集事实权威（208，实施/验证中）

- 原始CSV音素/词/音符/自定义字段是source truth，不等同native播放zones；OTTO v2同一writer事务保留，两层不可互相覆写。辅助VCV/VC/vowelBody有独立annotation variant和完整生成签名，不能污染base source chain或按e_g名字猜过渡身份。
- Catalog仍唯一索引/resolve，原生score-clock仍唯一时间规划；DP只负责选哪段以及真实bridge引用，上一candidate必须在状态里，Top-K不是绝对全局最优。未知pitch/quality/stable显式惩罚，不能捏造F0或质量通过real gates。
- `applyAutomaticMaterialSources`通过staged snapshot复用原score replacement、material clip builder、virtual setter；不另造placer/图writer。最后live revision及无revision分析指针重验后一次undo提交，普通手动picker策略不变。完整g属bridge，右main是真实P起点的vowelBody，不叠两个fullC。
- Main-owned worker处理prepare/resolve/IO/Model验证；GUI只呈现和确认，commit gate独立于panel生命周期回收。只有真实提交tickets可scheduleAnalysis；取消预览不改源文件/工程，st1首轨双音高新HJPX已生成，源F0实际推断、曲线/UV保真、冷读与默认NSF全长导出已通过；听感仍由用户验收。

## MLD5音高／voicing／连接贡献权威（207）

- 声学voicing缺失不等于作者要求无音高：fresh Melodyne source support由item真实样本范围权威给出，property格覆盖仅采样数据范围；显式silent仍优先。旧HJPX保存数据不被替写，MLD5请求另外传同note source hint和target intent，仅强PCM周期证据可恢复未知pair，target仍由原编辑曲线决定。
- `Mld5SourcePitchRecovery`是Hachi分析前端的保守补缺，不是Melodyne原separator。不得用正period/文件名/最近MIDI覆盖任意UV，不得把不稳定尾段低置信候选强行补声。原P/C/timeMap和用户自动化不改。
- 已共享的连续PCM、内部touch且存在成对successive-join amplitude窗时，只能保留一次连续stream贡献；将两个非重叠半窗各衰减到零会制造断音。系统join权重与作者fadeIn/fadeOut、clip.gain/envelope是不同层，修系统权重不能抵消作者音量动作。
- native source-time控制与输出pitch/read clocks独立，endpoint/count及UPDATED_R推进由一个适配器权威负责；同输出网格UV/dry与processed混合，EOF不等于queue-empty。第二项不再先Signalsmith再MLD5；同一组件两种布局可以等价。WSL新source_transition的简化compat/dispatch不是完整native child/phase/队列，不可据其compatible放宽独立源复用。

## 历史：MLD5同源连续session及贡献权威（206）

- 同源连续音频是一次DSP状态，不是多个独立音符渲染后叠加。严格规划证明owner／source-use、源文件与全部clock／控制相容，拒绝独立同WAV层、不同variant、源回退／冲突F0，不靠时间邻近或nativePitchGroupId猜声源身份。
- 组输出以真实timeline union合成，保留一次逆向周期状态和单目标F0；切回共用全局样本网格、分数偏移与插值guard。重复窗口贡献归一化在mixer绝对采样时钟计算，作者clip.gain/envelopes、track gain各一次，不用EQ/limiter拟合。内部source cut不是最后component，退出／自动declick只在真实外端，不取消作者边缘。
- MLD5默认同源先合成后拼接由Model helper+持久化marker权威给出；UI/MCP只调用它和现有setter，NSF默认／拉伸各自独立。item2有真实前置时长阶段，不和item3共用假结果；同源source会话不是跨源虚拟组assembly能力，不放宽原guard。

## MLD5独立逆向DSP权威（205）

- 用户2026-10-31提供的独立库取代旧Mld5Renderer中的经验remap。DSP权威在`third_party/mld5-re`，Hachi适配只负责PCM/rate、已有源F0、目标曲线、clock、UV和单次gain，不重新检测F0、修改作者曲线或用其他引擎代替。
- sourceMidi/targetMidi都已是目标5ms网格；只有构建源时间period数组时做inverse clock一次。R=target/source pitch ratio，Q=R/formant ratio。高精度原组合与一般Hachi受控时钟/Q入口不同证据范围，见该库接入说明，不能把一个fixture的近逐位复现宣传成全部工程等价。
- 原`mld5`序列化/ID1保持；UI、MCP共用既有Model setter。缓存revision只加在MLD5两key，无全引擎cache失效。真实源直通条件、NSF默认、MLD3禁用、virtual assembly／separated export拒绝不变。

## 滚动版本与发布格式（204）

`HACHI_DISPLAY_VERSION=dev` 是公开版本权威，主程序/MCP/EXE文字共用；CMake数值tuple0.0.0与项目文件schema不是公开版本，不能混改。JUCE自定义RC只替换VERSIONINFO，仍保留原图标/manifest。Github扁平发布在独立工作树映射现有JUCE源码，保留远端云原生compiler与分包设施；lang是运行依赖，随EXE入包，不允许隐藏内置翻译回退。固定模型资源包独立下载/校验，权重不纳Git。

## 普通先行同步锚与默认值权威（203）

- 普通P来自Melodyne element `anchorPoint`经已有source-time函数投影，不来自齿音、F0有声／无声分类、attackDuration或固定长度。Importer只补现有P字段，显式零与缺锚分开；SampleSettings复用该源P建立C=P，没有第二个P估算器。原时钟／音长／UV／render request保持不变。
- 引擎与处理顺序缺省统一到ProjectModel默认函数；UI映射复用同一picker helpers。拉伸算法不是处理顺序，不修改默认stretch或显式保存值，读取偏好不写入它。
- 外部翻译属于EXE同目录`lang`运行依赖。D/G成套部署，实际G盘冷测试作为安装门；不通过C++内置回退掩盖旧目录缺词，不因更新语言文件触及模型目录。

## 旧工程兼容与本次导入选择（202）

- `ProjectModel::load` 在 `fromValueTree` 后仅调用 `restoreLegacyNativeSourceUsages` 恢复缺失身份。已有双端连接flags＋同源＋唯一精确接缝是证据，不能按文件名或位置猜连，显式空字段／解除／现有usage不覆盖。恢复后仍用201共同编辑轴，不创建第二套move实现。
- `MelodyneTrackSelector` 是从旧匿名轨道选择组件提取的同一个UI，四开关快照跨unsaved确认传入原`optimiseImportedVirtualConnections`，复用prepare→convert→finish，不在呈现选择之前执行这些可选优化，不改变用户默认偏好。
- typed bridge可先连a→b或b→c再延长为a→b→c。纯衔接音且无普通参考仍需明确提示；部分路由不根据桥源pitch生成自动滑音，canonical唯一参考保持普通端点，完整路由继续同一曲线权威。
- 先行黄色恢复仅按既有`nativeNoteVisualSpan.p`分割轮廓和包络墨线；没有从名称、attack或颜色猜P，没有改变source时钟/音频。

## 非完全切割永久接缝与虚拟组一次组源（201）

- `NativeNoteTiming::planNativeNoteMove` 与 `NativeCoupledSelectionMove` 是所有非完全切割／虚拟组移动和边缘伸缩的共同编辑轴；没有达到边界后的独立移动 fallback。解除连接是唯一拆开动作，未连接素材不受 native collision blocker 强迫排队。
- 虚拟组的 render-only assembly 复用现有 `RenderService`、NSF Mel、WORLD spectral analysis 和 AudioEngine cache/mixer：保留各 source 时钟与 UV，在共同目标轴组装一次后使用一条 F0／一次 infer 或 synthesis，成员支持只切片一次，未绑定 DA 不吞掉。不是临时 WAV，也不是新持久 owner。
- NSF 组装覆盖普通 target／formant／normalize（明确不接 WCS/HiFiShifter、robust、分离 export、UTAU voicebank）；WORLD 组装覆盖不同采样率／非线性 map／gain² power／AP noise／UV gap。所有不支持情形显式 warning，禁止静默 per-source。
- 源组装与真实鼠标、multi-split、handover、单线 F0及 teio 完整导出专项见 `validation/permanent-seam201/FINAL-REPORT.md`。

## 外部翻译文件唯一权威（200）

- `I18n` 的 Catalog 只由程序旁TSV载入，统一 `text`／`uiText`／旧 `pairText`；内置五语言表已移除。`aliases` 文件元数据承接稳定字面量映射，语言值不再随C++编译，也不依赖中文／英文双语helper回退。
- 空格只回退文件英文；无有效文件的新进程显示缺键而不是编译译文，坏文件保留最后有效文件目录。单次解析后内存共享读锁查词，非每帧磁盘I/O。新增组件继承当前选定语言，不能每次构造重设OS语言。
- `I18n::message` 仅在UI边界以文件消息模板翻译已知提示，保留参数／第三方技术数据，不修改后台错误协议、音乐模型或自动轨道命名。
- 固定振音／包络预设以稳定数据身份存在，显示时取文件译名；不把首次语言翻译缓存到静态对象，不翻译用户自定义名称。设置重载继续复用原通知路径。
- CMake的翻译目标仅复制外部规范TSV；维护工具只审计JSON／验证目录，不再生成C++语言回退。文件唯一来源、五语真实界面及完整音频不变均有实际专项，见 [说明](translation-file.md)。

## GUI198（已恢复，本地待验收）

- 编辑栏单行规划只在 `MainComponent::resized` 一处决定内联／溢出；“更多…”菜单转发到原控件对象（按钮 triggerClick、组合框 setSelectedId、文本框弹窗后 setText+onReturnKey），没有平行回调。
- 重叠整理不新增 Model 写者：保留＝`setNativeAudioOverlap(true)`，裁剪＝`trimNativeNoteEdge`，连接＝`linkNativeAudio`（虚拟组／非完全切割唯一入口）。标记仅视图状态。
- Melodyne 先行只改注释几何（P／C／段），渲染请求不变；渲染能力提示把 melodyne 来源快照视作原生几何。
- OTTO 编辑器 0.1 ms 是显示约定；比较“文本是否改动”用同一格式函数，未改动不回写，避免量化原数据。

## 虚拟连接收尾已完成

用户已验收指定 teio.hjpx 的 NSF／先拼接后合成三版，确认自动滑音提升效果。最后四项操作收尾全部验证，12专项通过、三份完整NSF输出SHA与已验收文件完全一致；不恢复GUI198，不擅自安装／上传。历史未验收描述不再作为当前状态。

- 普通虚拟链邻接运动只使用现有 `NativeNoteTiming::planNativeNoteMove` 的共同编辑轴，再投影各源原时钟；临时投影不提交复合owner，结果恢复独立owner身份。`coupledMovement=false` 为显式自由模式；分离／交叉不造源，不豁免无关声部，多音符owner明确防误改。
- 源贡献窗以稳定物理端点ID＋canonical支持内相对偏移保存；`prepareNativeVirtualHandoverWindow` 同时给UI预览与Model单事务，原 scalar contribution／fadeEnvelope 消费，不能新建混音器。左右柄、Esc、单窗复位；移动失支持保留数据并报警。
- 同高Bezier绝对控制柄经单位高度参考送回原V2 cubic／de Casteljau编码，不新增DSP或采样折线。右键音符类型只改项目身份和显式中间源分界，不猜P/C／不写素材库；既有半桥／手调局部曲线受保护。

## 当前虚拟链／共享连续音高实施

- 用户确认任意成员跨源链与共享连续音高模式；新跨源音频链接仍只提交 Model 虚拟组，不恢复旧复合 owner writer。
- `NativeVirtualSharedPitch.h` 仅创建临时选中源投影，复用既有 `sharedPitchLines`，不复制整工程或无关轨道媒体；原源文件／owner／note ID 与时钟保留。UI 缓存、预览及 render target 共用该权威。
- `nativeVirtualMemberContribution` 为任意链标量实时消费，不分配 vector、不截断到4成员；作者增益与连接权重保持独立。
- 共享节点、已有链延伸、多逻辑两半桥、精确 V2 非线性曲线、专用鼠标工具及 peer 波形依赖／路由加权峰值现已接入，专项见 [命令索引](AI_SOURCE_INDEX.md)；仍不是实际桌面与真实演唱听觉验收。
- 长链局部手调保存在组内 `hopPitchCurves`，以左右端点 ID 派生稳定编辑身份；`nativeVirtualPitchHops` 是规划／Model／UI 的同一个逻辑交接投影，`prepareNativeVirtualPitchCurve` 是整组／局部同一 V2 准备权威。禁止另建源 owner、重排旧链或用首尾全局曲线覆盖中间音符。
- 共享底线和局部手调按底→覆盖顺序消费既有 resolved overlay。窗口冲突只暂停冲突音高段，保留成员／曲线数据与真实源贡献，报警并阻止静默导出；新重叠编辑原子拒绝。

## 更新197：衔接音类型、自动识别和源走势

- 衔接音是 source annotation 身份加一个内部边界；左右 fade／overlap 继续由 `NativePronunciationEdges`／AudioEngine 原有路径处理，不增第二混音器。typed transition 阻断 partial source continuity 与 native-overlap join，独立文件和长文件切片共用同一 source clock。
- Melodyne 自动识别只改变可回写登记的身份元数据；检测不按文件名猜，导入的 clock、F0、contour、gain、fade 和 request fingerprint 保持。注册 fingerprint 归一化纯 annotation，真实 teio adoption／cold reopen／三阶段 CPU PCM gate 仍一致。
- 新 native score binding 只在无明确用户 pitch edit 时消费同次 GAME／FCPE 源事实，保留趋势并作中心移调；旧工程和手工目标不被重写。MIDI 复用 UST/native selection，不另建素材 writer。

## 更新195：源边界、乐谱 P 与视觉分工

- 已登记连续源的切割取 incoming source begin，经当前共同时钟投影；P 是实际音符的对拍点，不是切点。音频边缘和波形所有权采用该边界，不新增持久 seam 数值或第二音频混合器。无精确变体／后继／时钟证据不猜线。
- NativeMaterialContinuity 派生视图支持和切点，PianoRoll 在展开前缓存；每所有者共享时钟，不在 paint 复制整工程。mld／rep 只是视觉偏好，不存到音乐撤销或产生另一套 sourceTimeMap。
- 完整发音身份 transition 与内部过渡 segment role 分开；前者统一无先行、整块绿，后者不决定整音色。先行黄和实际紫按 P 分界，不按 C 分界。
- 选中颜色从同一暗基色增亮，透明度不按选中变化，以免浅色主题出现越选越暗；不再随焦点给其他重叠音符额外降亮度。详见 [195说明](native-material-appearance-195.md)。

## 更新193：乐谱替换与现场物理交叠（本地待验收）

- 发音索引／精确身份重读只归 Catalog；Main 持有可取消、带修订保护的暂存选择会话，最终调用同一批量 ProjectModel 提交。单音乐谱替换委托该提交；普通旧物理源替换维持原适配器。不另写第二套登记、分析或音频生成服务。
- 完整源支持与乐谱 P 的单调时钟只归 NativeSourceReplacementPlan。目标先行与源边缘语义分开，原始 O 字段保留，不把目标 O 当源标注覆盖；缺失参数不能凭默认值宣称原文件明确给定。`nativeScoreMaterialAligned` 显式区分新时钟，旧工程默认不启用。
- native-overlap 必须有真实父级结构、独立子源和实际交叠证明。模型、视图缓存和音频均复用同一证明；不能在展开后的绘制／渲染片段上仅凭类型字符串激活滑音。视图只缓存小型派生边界／滑音，不在 paint 复制整工程。音频的该类滑音及缓存摘要使用物理原轨，其余旧路径保持原计算。
- `preserveFullSourcePitch` 显式保留同次 FCPE 的整文件事实，避免 GAME 随机语义 rest 覆盖抹掉已登记源行的 F0。默认直接分析／MCP仍不启用，Main 文件任务为可能合并的精确源票据保留事实；普通导入仍消费原语义音符。精确替换只由 `completeMaterialSourceAnalysis` 完成，通用 trim 回调即使同哈希也不能抢占等待绑定；增量重绑通过同一缓存重新应用事实，无第二次 NN 或新提交权威。
- 候选预览复用 Main 的源文件范围传输，关闭／提交／进入下一个候选取消迟到预览并停止原音，不恢复歌曲播放。最终代码和入口详见 [本轮说明](native-score-replacement-193.md)；接口生成结果仍不是运行或用户验收证明。

## 更新192：已验证的动作权威与边界（0.25）

- 日语 `infer(mode)` 显式分配 ASR／TIFA 阶段。仅识别只能产生文本提案，不借 `ready` 标志伪造可发布标注；对齐只读当前确切录音的手工序列。GUI、批处理和诊断复用同一服务，不新增第二套推理器。
- 发布仍用 `OttoMaterialIO` 原子写入。实际提交后先释放 Main 门闩，再把同一干净来源编辑器刷新到新精确变体的 Session；`ModelessWindows` 键与内容一起校验迁移。普通重开、快速编辑和本次刷新使用同一 Main 前检／完成动作，带 Session 稳定变体 ID（空行也不丢 ID）。
- `applySourceSettingsWithReport` 的可选 scope 限制到同一变体；未绑定和其他变体不参与范围猜测／未解析标记。混合所有者的未知时钟重写仍拒绝。Source 行的后继并非项目实际使用关系，带 scope 的裁剪绑定保留后者。
- `NativeMaterialSelectionPlan` 为实际放入划分完整支持与不重复所有权；同源录音和精确变体、源顺序和锚点都是必要证据。既有 `NativeSourceEdgePlan`／AudioEngine 继续负责实际外沿／统一增益，不为重叠引入新音频混合器或虚拟桥。
- 实际按钮、确认框正负、冷保存、普通重开、真实拖放和正常 PCM 测试已运行；旧绑定专项仍有上一交付也失败的三个旧断言，详见随包 annotation-save-modes。旧评估和以下历史文字不替代本轮证据。

## 当前整合任务（0.25，尚未整体验收）

以下历史更新不是新素材编辑规则的权威；当前进度见 [实现状态](native-material-implementation.md) 和 [源码索引](AI_SOURCE_INDEX.md)。

- `MaterialPronunciationCatalog::index/resolve` 是只读发音目录与选择时重验证入口；复用 `OttoMaterialMigration::convertOtoEntry` 的原有转换和稳定 ID，不另写 OTO 解析器。OTTO 优先且缺失音频节不回退，重复别名保留物理来源；浏览不登记、不迁移、不写注音或 PCM。
- `PronunciationTiming` 是 P/C、默认单 C/V、显式命名 V 与保护区伸缩的共同权威。分析帧不成为作者切点。
- `ProjectModel::setPointCurves` 的共享规划器同时供提交与 `previewPointCurves` 使用；音符及显式连接图可原子混合编辑，一次撤销。连接曲线只存在连接图，不复制进音符。
- `AudioEngine::projectTrackNotePitch` 共用既有宿主音高规划：逐音符基础曲线、名义自动过渡、最后显式连接窗口。UI 与实际 UTAU 数据包读同一结果；原生文件渲染策略独立保留。显式 `pitchSupportAuthored` 仅由实际越界编辑设置，不按来源或旧控制点形状推断，也不随视图开关改变。
- 同一个 `MaterialAnnotationSession` 按保存目的地分流源文件发布与当前音符回调；局部保存必须在会话层阻止源发布，不能只拦截某一个 Save 按钮。目前目的地回调专项已通过，完整项目局部适配及入口整合仍待验收。
- 实际测试结果和未通过项须分开报告。模型状态 ready 不证明此次分析使用了该模型；需记录实际 worker 后端及回退警告。阶段一已获用户验收；2026-10-22 后授权社区 CSV 和原生 ASR／TIFA。`MainCommunityDatasetImport` 与 `MainJapaneseAutoAnnotation` 使用同一宿主管理 worker／发布门闩，复用 OTTO 原子写入；推理、音节提案和实际发布分离。`NativeSourceEdgePlan` 是可选源外沿的唯一当前拓扑规划器，真实混音仍用 AudioEngine 共同增益；未带 profile 的旧工程不启用。文件／发音试听共用 raw audition，不另建播放器。具体边界见 japanese-annotation.md。公开版本仍为 0.25、WCSNDM 仍为 0.0803。

### 新模块与事务边界（2026-10-22，仍在集成）

- [ProjectModel.h](../juce/src/ProjectModel.h) 的 `TrackType` 明确区分 Hachi／UTAU／DiffSinger；`effectiveTrackType` 兼容旧工程，新建／UST 导入缺省 Hachi。轨道类型、伴奏与输出引擎是不同维度；[MainComponent.cpp](../juce/src/MainComponent.cpp) 只在既有编辑器上切换类型界面，不能靠选择另一个轨道提交旧轨未确认文本。`cancelPendingEditingForTrackChange` 是无模型写入的放弃入口。
- [UtauRenderer.h](../juce/src/backend/UtauRenderer.h) 的 `RequestedVoicebankFamily` 是请求契约，`resolveRequestedVoicebankFamily` 是调度／工作线程的共同家族检查。禁止把错误家族的银行交给另一个渲染器来掩盖失败。家族拒绝专项通过不等于真实 DiffSinger 模型正向神经测试通过。
- [UstxImporter.h](../juce/src/backend/UstxImporter.h) 只负责严格 YAML 格式边界，进入既有 `UstProject` 和公共工程映射，不新增平行谱面模型／渲染器。保留不支持字段及警告不代表完整 OpenUTAU 保真。
- [OttoMaterialIO.h](../juce/src/OttoMaterialIO.h) 的音频 ID 是“注音登记变体”身份，不是物理文件身份。同路径可以多 ID；必须显式传所选 ID，缺少 ID 的歧义查找拒绝。模型／目录／拖放都应保持这层身份，不能靠文件名或行序重绑定。
- [CommunityDatasetIO.h](../juce/src/CommunityDatasetIO.h) 是社区 CSV 读取、显式分组、P/C 确认、规划与冲突保护发布的唯一业务权威。[CommunityDatasetImportDialog.h](../juce/src/CommunityDatasetImportDialog.h) 只是导入选择向导，不是第三个注音编辑器；任务由宿主管理的 worker 执行，发布前由宿主取得修订门闩并调用既有预检。新向导当前宿主模拟 GUI 测试在运行、未报告通过，生产 Main 接线也未验收；已通过的是服务与合成数据集真实渲染链。
- [ProjectMaterialRegistration.h](../juce/src/ProjectMaterialRegistration.h) 规划／暂存／发布文件，[ProjectMaterialRegistrationFacts.h](../juce/src/ProjectMaterialRegistrationFacts.h) 只在用户确认携带摆放解释后提供事实；默认拒绝，不由音符数或 F0 帧猜音节。复制一次物理录音，按独立变体生成稳定 ID。`ProjectModel::adoptRegisteredMaterialBindings` 只改引用与绑定，一次撤销，保留音乐、源时钟和原始分区；`registrationMusicSourceFingerprint` 是这种保留的校验，不能替代实际导出音频比较。
- 登记事务边界不是分布式原子提交：先预检修订与来源指纹，再发布租约、模型收纳；收纳成功即 `retainAfterAdoption()`，之后偏好登记失败仅警告／重试，不允许析构回滚删除项目已采用的录音。未收纳的暂存目录才能按所有权凭据安全清理。
- 局部编辑以 [MaterialAnnotationSession.h](../juce/src/MaterialAnnotationSession.h) 的 `EditScope::thisNote`／`NoteScopeBinding` 及模型局部应用／恢复接口为权威，必须同时检查稳定 ID、修订与源指纹；源范围、局部基线 `-1` 哨兵及第三方调音字段不得自行归一化。28b 已验证基线哨兵保留／指纹修正及真实 teio 登记三阶段实际 PCM 一致（[23 项输出](<G:/hjs-tc/tmp/teio-reg28/stdout.txt>)），但不代表局部两个生产入口或 Main 登记控制器已全面验收。
- View 菜单的 `ui.pitchScope`／`ui.showOverlap` 只影响编辑范围或显示，不做音乐撤销或重渲染。重叠显示缺省关闭，只有音符内黄色交叠线，无整高竖带；素材选择器仍由右键显式打开一个目标，与显示开关独立。

最新已运行与待运行事项分别见 [实现状态](native-material-implementation.md)，命令和模块见 [逐文件索引](AI_SOURCE_INDEX.md)。接口声明清单和源码指纹待可变头文件稳定后重生成；本次不以静态清单作为运行通过证据。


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

更新 163：单独选中 CVVC 音素后，“高级包络”不再被提前返回拦截。PianoRollComponent::selectedCvvcEnvelope 提供当前音素的范围与曲线；MainComponent 复用 AdvancedEnvelopePanel 的整段编辑界面，应用仍统一调用 setCvvcEnvelope，仅提交该角色。包络点可保存可选贝塞尔控制柄，cvvcEnvelopeValue 与两个 UTAU 渲染器共用同一插值，曲线加入混音缓存键。打开／未改动应用不写工程；草稿应用、试听、修订保护、保存和撤销保留。恢复默认使用该音素标准梯形。

更新 162：修复旧 CVVC 工程保存的整音符默认分贝包络继续叠乘，造成句首弯曲起音和收尾弯曲淡出。ProjectModel::fromValueTree 仅对缺少 cvvcEnvelopeVersion、无高级包络及 UST 原始段的中文 CVVC 音符，识别四点 0 dB 平台、5/15 ms 起音、35 ms 收尾的历史默认形状，恢复为各音素独立标准梯形。新工程保存 cvvcEnvelopeVersion=1；现代显式曲线、非标准时长／音量、线性手绘和非 CVVC 曲线保持。音频与拼字混音缓存版本同步更新。真实“CVVC测试”工程专项覆盖修复前失败、保存重开、首尾像素位置、两种交叉方式逐采样增益及 HiFiSampler／WCSNDM 合成。

核对日期：2026-10-13。对象是本机 `HachiShifter-integrated` **当前工作树，包括未提交源码**；公开版本 0.2.4，导航基线更新 148。不是 GitHub 某个提交或已配布 EXE 的等价性证明。本次只整理文档和可再生成的接口索引，没有重构运行时代码。

先读本页理解“一个功能由谁负责”，再查 [实际接口声明清单](AI_API_REFERENCE.md) 获取完整签名／源位置、[代码指南](AI_CODE_GUIDE.md) 获取行为细节、[逐文件索引](AI_SOURCE_INDEX.md) 找外围模块。历史更新不是另一份接口定义。

后续落地（0.25／更新 150–151）：手动选择和默认 UTAU 音源绑定统一使用 `MainComponent::selectVoicebank`，素材管理器显式导入复用 `AssetManagerComponent::registerFolder`。两个 GUI 入口均去掉只为统计数量而调用的整库 `SampleSettings::importVoicebank`；OTO 仍由编辑器／既有后台渲染索引按需读取。旧库存接口只留在独立 MCP 命令与历史测试，未作接口删除。本页其余条目保持原静态审计语境。

## 结论与使用原则

后续落地（0.25／更新 157）：拼字布局缓存复用 `UtauPhonemeSpan`，由 `CvvcPhonemeCache.h` 有界序列化，唯一写入口 `ProjectModel::rememberCvvcPhonemes` 带 revision 保护；它属于派生数据，不推入撤销、不改变渲染键。背景补全只调用 `planChineseCvvc`，禁止为显示标签调用完整声码器。`toValueTree` 的 `includeDerived` 区分实际文件保存与内容指纹，递归片段遵循相同规则。

后续落地（0.25／更新 156）：自动交叉淡化的唯一写入入口为 `ProjectModel::crossfadeNotes`，输入为已解析发声区及原始包络、预期工程修订号。GUI `PianoRollComponent::crossfadeSelectedNotes` 只收集已有布局，不在按钮事件中扫描音源；结果复用普通／CVVC 响度曲线，合成、保存、撤销沿用现有链路。原来的 `spliceSelectedNotes`／“强制连接”用途保留，不能替代本动作。

更新 155：`backend::standardCvvcEnvelope` 统一生成各 CV／VC／收尾的默认四点直线梯形（5 ms 起音、35 ms 释放，短片段用三等分避免点序倒置）。`planChineseCvvc` 与 `PianoRollCvvcEnvelope.h` 复用该函数；仅在无手动父包络、无分片响度覆盖时使用。已有手动曲线及导入曲线保留，默认值不写回工程。`cvvcDefaultEnvelopeGain` 传递默认包络的基准音量，防止调节音量后被误判为手工平直曲线；CVVC 渲染键升级至 v3。

更新 154：`backend/UtauMixEnvelope.h` 保存渲染器实际使用的采样级自动淡化窗口，传统 UTAU 与 HiFisampler 混音、CVVC 响度可视化共享增益计算。`noteMixEnvelope` 经发音器折回 `UtauPhonemeSpan::mixEnvelope`，只读数据不写工程；实线显示手动包络乘自动淡化，虚线／圆点保留编辑值，VC／CV／收尾用不同颜色，交叉区着色。HiFisampler CVVC 波形回调移到已确定自动混音增益之后，避免预览缺少淡化。`utauPhonemeMixContextHash` 防止邻音时序或引擎变化后继续显示过期交叉曲线；包络／FLAG 编辑保留布局和有效淡化。

更新 153：CVVC 分片包络直接归属于 `NoteData::cvvcEnvelopes`，按角色／参数保存，鼠标工具统一提交 `ProjectModel::setCvvcEnvelope`，规划器统一转换为合成片段时间。界面仍用父音符 ID 加角色标识，避免构造虚拟工程再写回父音符。布局校验与声音校验分开：`utauNotePhonemeHash` 不包含包络／FLAG，编辑时保持可抓取的布局；最终声音仍按完整渲染键失效。没有新增音源扫描或 UI 线程模型推理。

更新 152：工具栏和右键菜单共用 `MainComponent::phonemizerMenu`，选择仍统一进入 `outputEngineItemChosen`。`ChineseCvvcRules::aliases` 是中文 CVVC 配置模板展开的唯一入口；`UtauRenderer` 在既有音源索引中增加大小写精确项，自动发音的查询与已解析片段的合成均通过 `indexedAlias`。人工别名的原查询语义保留，不增加重复扫描；中文 CVVC 缓存键包含规则修订标识。

主要问题是**同一份工程内容反复复制、全量通知后重新推导，以及播放线程与重建流程共享大锁**。不是算法后端数量多本身导致慢。应先缩小数据与失效范围，再整理职责；把大文件拆成很多类而保留原数据往返，不会解决这些问题。

“一个功能一个接口”指一个业务动作只有一个权威实现。按钮、右键、快捷键、MCP 可以是多个入口，但应调用同一动作；单对象调用可以包装批量入口。不是把所有功能塞进一个 `execute(string, JSON)`，也不是让一个动作只允许一个调用者。

最小设计约束：

1. 正式工程修改只由 `ProjectModel` 提交；交互预览保留局部草稿，完成手势提交一次。
2. 源音频／源 F0 是事实，目标曲线／时间映射是编辑意图，PCM 是派生结果。三者不互相冒充。
3. 同一次修订的只读数据能共享就共享；后台任务只捕获所需轨道、区域、源资源及修订，不无条件复制整工程。
4. 需要不同结果的能力保留参数或策略；不为菜单位置、显示样式或输入格式复制业务实现。
5. 用户明确选择的合成后端失败应报告失败，不私自换算法。兼容旧工程在读取边界转换，不能让旧语义持续扩散。
6. 取消、撤销、原子保存、修订校验属于正确性，不应作为“兜底冗余”删除。去除的是重复执行和隐藏替代路径。

## 核对范围

静态清点 `juce/src` 的自有非测试 `.cpp/.h/.inc` 共 **143 个文件、91,708 行**，含注释和空行；`Main.cpp` 仍包含内联诊断，因此并非纯产品代码行数。另核对 DiffSinger Python 桥、HAMOOD/曲速任务入口、现有维护文档与测试入口。第三方算法实现按适配边界归类，不逐个列其内部函数。

[接口清单](AI_API_REFERENCE.md) 覆盖 11 个边界类的 **342 个公开声明**（重载和生命周期分别计数），其中 `ProjectModel` 162 个；列出 **71 个 MCP 注册命令**及 Main.cpp 中 **243 个启动参数字面量**。数字不是功能数，也不代表 243 项测试已通过。源码指纹和统计口径见 [扫描记录](interface-audit-inventory.json)。UI 私有事件和数学辅助函数不作为额外产品接口；重要辅助规则在下表标出唯一归属。

## 功能到主入口的对应

以下 `PM` 表示 [ProjectModel](../juce/src/ProjectModel.h)，`AE` 表示 [AudioEngine](../juce/src/AudioEngine.h)。每行是一项业务能力；“主入口”是当前实际存在且应优先复用的实现，不是已经完成接口收敛的承诺。为避免重复目录，详细字段、重载和辅助查询集中在接口清单。

### 工程、交换格式与轨道

| 功能 | 当前主入口 | 输入 → 输出／副作用 |
| --- | --- | --- |
| 读取工程 | `PM::snapshot` | 当前模型 → 值类型 ProjectData；现为整工程复制 |
| 判断过期结果 | `PM::revisionNumber` | 模型 → 修订号；异步提交前比对 |
| 新建／打开后切换文档 | `PM::resetDocument` | 新 ProjectData → 清除旧文档撤销历史 |
| 提交整份编辑草稿 | `PM::replace` | ProjectData → 一次工程替换及撤销 |
| 撤销 | `PM::undo` | 恢复上一状态并通知 |
| 重做 | `PM::redo` | 恢复后一状态并通知 |
| 保存 HJPX | `PM::save` | 路径 → 成功／错误；ProjectFileIO 原子写入和校验 |
| 读取 HJPX／兼容工程 | `PM::load` | 文件 → 工程；格式转换集中在边界 |
| 自动恢复 | `ProjectRecovery::tick` | 模型修订／工程文件 → 后台恢复快照；`saveRecoverySnapshot` 写盘 |
| 导入普通音频 | `PM::addAudioFile` | 文件、时长、位置、轨道 → clip ID；UI/MCP 负责发起分析 |
| 导入 MIDI | `PM::addMidiFile` | 文件 → 音符与曲速；选轨入口 `addMidiTrack` 复用 MIDI 领域规则 |
| 导出 MIDI | `PM::writeMidiFile` | ProjectData → MIDI |
| 导入 UST | `PM::addUstFile` | UST + 导入模式 → 添加轨道或替换工程 |
| 导出 UST | `PM::exportUst` | 单轨 → UST；保留可往返的原格式数据 |
| 导入 Melodyne MPD | `backend::MelodyneImporter::importProject` | MPD → ProjectData；`SampleSettings::convertMelodyneProject` 转原生注释，不另建一套编辑器 |
| 新建轨道 | `PM::addTrack` | 名称、创作／素材／伴奏属性 → track ID |
| 删除轨道 | `PM::removeTrack` | track ID → 删除及撤销 |
| 轨道重命名 | `PM::setTrackName` | ID、名称 → 工程显示信息 |
| 创作状态 | `PM::setTrackCompose` | ID、开关 → 音符编辑／合成状态 |
| 素材轨试听语义 | `PM::setTrackReferenceOnly` | ID、开关 → 是否只在工作轨试听 |
| 静音 | `PM::setTrackMuted` | ID、开关 → 混音可听状态 |
| 独奏 | `PM::setTrackSolo` | ID、开关 → 混音可听状态 |
| 轨道音量 | `PM::setTrackVolume` | ID、线性增益 → 混音增益 |
| 轨道声像 | `PM::setTrackPan` | ID、声像 → 混音声道权重 |
| 全局曲速／拍号 | `PM::setTempo` | BPM、分子、分母 → 曲速结构 |
| 曲速变化点 | `PM::setTempoChange` | 四分音符位置、BPM → 曲速映射；按参数同步音符 |
| 时间／拍位置转换 | `ProjectData::secondsForQuarterPosition` | 拍 → 秒；逆向 `quarterPositionForSeconds`，不能用固定 BPM 在调用处重算 |
| 网格显示 | `PM::setGridDivision` | 分度 → 工程网格 |
| 音符编辑最小单位 | `PM::setNoteEditDivision` | 分度 → 编辑约束；原生自由裁剪不使用该量化 |
| 基准调 | `PM::setBaseScale` | 调名 → 工程基准调 |

### 区域、音符和源时间

| 功能 | 当前主入口 | 输入 → 输出／副作用 |
| --- | --- | --- |
| 创建区域 | `PM::addClip` | 轨道／范围 → clip ID |
| 创建空调音区域 | `PM::addEmptyTuningClip` | 轨道／范围 → 可编辑空区域；由 canAdd… 检查重叠 |
| 区域移动 | `PM::moveClips` | IDs、时间偏移、轨道偏移 → 批量移动；单区域另有 moveClip |
| 区域整体拉伸 | `PM::resizeClip` | 新起点／长度 → 统一调整曲线和源时钟 |
| 区域裁剪 | `PM::trimClip` | 新可见范围 → 保留素材时钟，区别于拉伸 |
| 区域分割 | `PM::splitClip` | ID、绝对切点 → 新 clip ID；canSplitClip 是可用性查询 |
| 区域合并 | `PM::mergeClips` | IDs → 组合区域，保留源 parts |
| 区域复制 | `PM::duplicateClip` | 源 ID、位置 → 新 ID 与深复制的编辑内容 |
| 区域删除 | `PM::removeClips` | IDs → 删除；单项 removeClip 尚有独立实现 |
| 区域增益 | `PM::setClipGain` | ID、线性增益 → 混音参数 |
| 区域增益包络 | `PM::setClipGainEnvelope` | ID、点集 → 区域自动化 |
| 区域淡入淡出 | `PM::setClipFades` | ID、两端秒数 → 混音包络 |
| 区域静音 | `PM::setClipMuted` | ID、开关 → 播放状态 |
| 创建音符 | `PM::addNote` | 区域、时间、音高 → note ID；addNoteFrom 用模板内容 |
| 普通音符复制 | `PM::duplicateNotes` | IDs、目标区域、时间偏移 → 新 note IDs |
| 粘贴原生切片 | `PM::insertNativeAudioClips` | NativeAudioClipboard 组织的素材／源映射 → 新区域及音符 |
| 普通音符删除 | `PM::removeNotes` | IDs → 删除；无音高录音对象还要删除对应源播放范围 |
| 波纹删除 | `PM::removeNotesRippling` | IDs → 删除并收拢后续内容；不同于普通删除 |
| UTAU 音符移动 | `PM::moveUtauNotes` | IDs、时间／音高差 → 保留合成音符时序规则 |
| 原生音符移动 | `PM::moveNativeNotes` | IDs、差值 → NativeNoteTiming 计算源映射及联动 |
| 原生端点拉伸 | `PM::resizeNativeNoteEdge` | ID、差值、左／右 → 调整发音速度和关联段 |
| 原生端点自由裁剪／拓展 | `PM::trimNativeNoteEdge` | ID、差值、左／右 → `planNativeNoteTrim`，受源文件边界约束 |
| 普通音符长度 | `PM::resizeNote` | ID、新起点／时长 → UTAU 等普通音符时长编辑 |
| 音符分割 | `PM::splitNote` | ID、切点 → 两部分 |
| 普通音符合并 | `PM::mergeNotes` | IDs → 一个音符 |
| 原生相邻切点消除 | `PM::joinNativeNotes` | 两个可合并 ID → 总长度不变、统一拉伸的音符 |
| 音符连接关系 | `PM::setNotesConnection` | IDs、连接开关 → 相邻连接；toggleNoteConnection 是单项入口 |
| 跨素材粘连音频 | `PM::linkNativeAudio` | IDs → nativeAudioLinked 组合，保留不同源时钟 |
| 断开音频 | `PM::disconnectNativeAudio` | IDs → 独立区域，物化共享曲线；不是只清一个连接标志 |
| 允许／关闭音频重叠 | `PM::setNativeAudioOverlap` | track ID、开关 → 关闭时按既有规则裁掉后段重叠头部 |
| 插入音符前空隙 | `PM::insertGapBeforeNote` | ID、秒数 → 后移内容 |
| 收拢音符前空隙 | `PM::closeGapBeforeNote` | ID、秒数 → 前移内容 |
| 补齐无音高片段 | `PM::markNativeUnpitchedRegions` | clip ID → 可编辑无音高对象，不是语义噪声分类器 |
| 更新隐藏源分析 | `PM::setNativeTrimSourceAnalysis` | 源文件、分析音符 → 裁剪拓展用源音高事实 |
| 解析源时间映射 | `nativeSourceTimeMap` | ClipData → 单调目标／源秒数映射；正逆查表复用 NativeSourceTimeMap.h |

`splitClip`、`splitNote`、`joinNativeNotes` 的编辑对象和源时钟后果不同，不是应该删掉的三个同义接口。`linkNativeAudio` 与 `setNotesConnection` 也不完全等价；应共用必要的关系计算，不把所有关系压成一个 bool。

### 音高、表达、包络和显示

| 功能 | 当前主入口 | 输入 → 输出／副作用 |
| --- | --- | --- |
| 整体移调 | `PM::transposeNotes` | IDs、半音差 → 平移中心与目标；transposeNote 已包装批量入口 |
| 指定中心音高 | `PM::setNotesMidi` | IDs、MIDI → 指定音高 |
| 取平均音高 | `PM::averageNotesMidi` | IDs → 平均中心 |
| 吸附音高 | `PM::quantizeNotesMidi` | IDs、步长 → 标准音高网格 |
| 双击拉直并吸附 | `PM::flattenNotePitch` | IDs、snapNativeToSemitone → 每个音独立拉直；默认工具启用，标点工具不调用 |
| 还原原始录音音高 | `PM::restoreNativeSourcePitch` | IDs → 去除目标音高编辑，保留位置／拉伸 |
| 手绘／直线／标点曲线 | `PM::setNotePitchCurve` | ID、稀疏目标 MIDI 点 → 同一目标曲线；工具只是生成点集方式 |
| 共享音高求值 | `sharedPitchLines` | TrackData → SharedPitchLines；显示和单段／整句渲染共用 |
| 漂移 | `PM::setNoteDrift` | ID、强度 → 目标音高表达 |
| 音高起伏 | `PM::setNoteModulation` | ID、强度 → 目标音高表达 |
| 共振峰 | `PM::setNoteFormant` | ID、半音差 → 共振峰参数 |
| 气声 | `PM::setNoteBreath` | ID、强度 → 合成参数，非显示判断 |
| 张力 | `PM::setNoteTension` | ID、强度 → 合成参数 |
| 音符音量 | `PM::setNoteGain` | ID、线性增益 → 音符增益 |
| 辅音／Attack 时钟 | `PM::setNoteAttack` | ID、辅音时长、速度 → 源目标关系；只改速度可用 setNoteAttackSpeed |
| 颤音参数 | `PM::setNotesVibrato` | IDs、参数、可选真实线显示 → 一次提交；`vibratoCentsAt` 求值 |
| 颤音烘焙到音高 | `PM::bakeNoteVibratoIntoPitch` | ID → 将效果写进曲线并关动态颤音，避免叠加两次 |
| 响度包络点编辑 | `PM::setNotesAmplitudeEnvelopes` | 每音符点集 → 响度曲线；单音符入口应为批量的薄包装 |
| 包络基准百分比 | `PM::setNotesAmplitudeEnvelopeBase` | IDs、百分比 → 按线性幅度缩放，保留静音 |
| 原生高级包络 | `PM::setNotesNativeEnvelope` | IDs、NativeEnvelopeSettings → 区间淡变／混合分段 |
| OTO 高级音头／尾包络 | `PM::setNotesTailFade` | IDs、mode、TailFadeSettings → OTO 区间形状；不等同于响度点编辑 |
| 共享响度求值 | `nativeSharedEnvelopes` | 轨道 → 粘连包络；切片及断开时 materializeNativeSharedEnvelope |
| 歌词批量设置 | `PM::setNoteLabels` | ID/文本列表 → 同一步撤销；单项 setNoteLabel 尚有独立实现 |
| 歌词转拼音 | `PM::convertTrackLyricsToPinyin` | 轨道 → 原音符歌词转换 |
| 音高突变平滑 | `PM::setTrackNsfSmoothPitchTransitions` | 轨道、开关 → NSF 目标 F0 条件处理 |
| 谐波／源噪声保护 | `PM::setTrackNsfNoiseProtection` | 轨道、开关 → 非 U HN-SEP／清音 PCM 路由 |
| 渲染稳健音高参数 | `PM::setNoteRobustPitchCurve` | 音符、开关 → 逐音符过滤域；不同于全轨突变平滑 |
| 无音高隐藏／人为圆点线 | `NativePitchVoicingDisplay` | 源有声掩码、人工目标范围 → 绘制裁切，不改 F0 |
| 气声虚线 | `NativePitchVoicingDisplay` + `SourceBreathiness` | 后台声学证据 → 已有音高线的短划样式，不决定合成清音 |
| 原始参考音高线 | `PianoRollComponent` 的参考线显示路径 | 源 F0 → 参考虚线，独立开关，不复制一套目标曲线 |
| 原始／渲染后波形 | `SourceWaveformPreview` / `AE::nativeClipWaveforms` | 源映射预览／实际 PCM 峰值 → 两种不同证据；不能把预览冒充渲染结果 |
| 重叠聚焦和文字 | `NativeAudioFocus` / PianoRoll 绘制 | 当前选中关系 → 层级、亮度、波形上方歌词；不改声音 |
| 音符提示／正常显示 | `PM::setClipNoteHints` / `setClipNormalDisplay` | 区域显示状态 → 布局行为；应产生显示失效而非全音频同步 |

### UTAU、音源与 DiffSinger

| 功能 | 当前主入口 | 输入 → 输出／副作用 |
| --- | --- | --- |
| 选择轨道音源 | `PM::setTrackVoicebankDirectory` | 轨道、目录 → 音源引用，不复制音源 |
| 普通／界／谋 UTAU | `PM::setTrackUtauMode` | 轨道、枚举 → OTO 解释策略；全局 setUtauMode 作用域不同 |
| 自动中文 CVVC 开关 | `PM::setTrackChineseCvvc` | 标准 UTAU 轨道、开关 → 启用发音器 |
| 中文 CVVC 编排 | `backend::planChineseCvvc` | UtauRenderRequest → CV/VC/句尾计划；UI 不单独拆音 |
| 选择输出引擎 | `PM::setTrackOutputEngine` | 轨道、类型／路径 → 引擎覆盖；AE 保存全局默认 |
| 音源 OTO 读取 | `SampleSettings::loadVoicebankOto` | 音源根目录 → OTO 条目；合成查找由 UtauRenderer 索引承接 |
| OTO 波形与参数编辑 | `SampleSettings::updateVoicebankOtoEntry` | 原／新条目 → 写回文件；UI 用 OtoWaveformEditorComponent |
| 界 OTO 写回 | `SampleSettings::updateJieVoicebankOtoEntry` | 条目 → 界格式文件，保留格式语义 |
| 谋 OTO 写回 | `SampleSettings::updateMouOtoEntry` | 条目 → 谋格式文件 |
| 创建界分区 | `SampleSettings::createJieOto` | 音源目录 → 界 OTO；createJieOtoFromMou 是有来源转换的另一操作 |
| 创建谋分区 | `SampleSettings::createMouOto` | 音源目录 → 谋 OTO |
| 音符局部 OTO 覆盖 | `PM::setNoteUtauOto` | note ID、override → 工程覆盖，不改原音源文件 |
| 还原音符 OTO | `PM::clearNotesUtauOto` | IDs → 删除工程局部覆盖 |
| 先行／重叠覆盖 | `PM::setNoteUtauTimingOverrides` | ID、秒数 → 工程级时序 |
| STP | `PM::setNotesUtauStp` | IDs、秒数 → 起始裁剪 |
| 辅音速度 | `PM::setNotesUtauConsonantVelocity` | IDs、速度 → 音符覆盖；轨道继承由 setTrackUtauConsonantVelocity 管理 |
| FLAG 文本 | `PM::setNotesUtauFlags` | IDs、文本 → FLAG；轨道公共项由 setTrackUtauGlobalFlags 管理 |
| FLAG 连续曲线 | `PM::setNoteUtauFlagCurves` | flag、多音符点集 → 同次提交；setNoteUtauFlagCurve 包装单音符 |
| FLAG 启停／清除 | `PM::setNotesUtauFlagCurveEnabled` / `resetNotesUtauFlagCurves` | IDs → 控制使用或恢复；并非另一渲染实现 |
| 界／谋分区覆盖 | `PM::setNotesUtauJieSplit` | IDs、分区参数 → 音符分区；clearNotesUtauJieSplit 还原 |
| 音源合成解析 | `UtauRenderer::resolveVoiceSample` | 音源、别名、音高 → 样本及 OTO；别名查找集中处理 |
| 标准重采样／内置 HiFisampler | `UtauRenderer::render` | UtauRenderRequest → PCM、时序／音素回调、错误 |
| UTAU 原生 NSF 整句 | `RenderService::renderNsfUtau` | UTAU 请求、模型 → NSF 音源合成，不是非 U 录音调音 |
| DS 音源配置 | `PM::setDiffSingerOptions` | 轨道、语言、声库 speaker → 工程配置 |
| DS 能力查询 | `DiffSingerRenderer::invoke`，operation=`inspect` | 音源 → 模型／参数支持信息 |
| DS 读音覆盖 | `PM::applyDiffSingerPronunciation` | 预期修订、读音表 → 提交覆盖并校验过期 |
| DS 音素推断 | `DiffSingerRenderer::invoke`，operation=`timing` | 整句上下文 → 音素边界 |
| DS 音素边界编辑 | `PM::applyDiffSingerTiming` | 预期修订、上下文及起点 → 时长覆盖 |
| DS 音高预测 | `MainComponent::generateDiffSingerPitch` | 选区／整轨 → 后台预测；PM::applyDiffSingerPitch 负责提交 |
| DS 参数预测 | `MainComponent::generateDiffSingerParameters` | 选区／整轨 → 后台预测；PM::applyDiffSingerParameters 提交 |
| DS 独立音高偏移 | `PM::setDiffSingerPitchOffset` | ID、半音偏移点 → 保留预测基准 |
| DS 参数实际值 | `PM::setDiffSingerParameterCurve` | ID、参数键、点集 → ABS 实参；与偏移层区分 |
| DS 预测缓存回收 | `PM::rememberDiffSingerParameters` | 渲染回传的预测曲线 → 工程可用预测；不当作新人工参数 |
| DS 单点恢复 | `PM::restoreDiffSingerPitchPoint` | 修订、点位置 → 还原预测参考 |
| DS 合成 | `DiffSingerRenderer::render` | UtauRenderRequest → 进程内 ONNX（`DiffSingerNative`）→ PCM；没有必要再建一套通用 RPC 层 |

DS 引擎的实际操作是 `inspect / phonemize / timing / pitch / parameters / render`，见 [DiffSingerNative.cpp](../juce/src/backend/DiffSingerNative.cpp) 的 `process`。同一个 `invoke` 是推理边界，操作枚举有业务区别，不能因“只有一个接口”而隐藏这些区别。

### 分析、播放、导出、素材与自动化

| 功能 | 当前主入口 | 输入 → 输出／副作用 |
| --- | --- | --- |
| 原录音分析 | `AnalysisService::analyse` | 文件、配置 → GAME 音符 + FCPE F0／实际后端说明 |
| 附着源 F0 | `AnalysisService::applySourcePitch` | ClipData、源分析 → 保留用户区域和目标编辑 |
| 工程源音高重分析 | `AnalysisService::reanalyseProjectSourcePitch` | 工程、配置 → 更新源事实；不是改用户目标 |
| 变调算法选择 | `PM::setTrackPitchAlgorithm` | track ID、枚举 → 渲染路由 |
| 拉伸算法选择 | `PM::setTrackStretchAlgorithm` | track ID、枚举 → 特征时间映射策略 |
| 先处理／先拼接 | `PM::setTrackRenderOrder` | track ID、顺序 → 单段或成组请求 |
| 播放工程同步 | `AE::syncProject` | ProjectData → loadedClips、缓存、待渲染任务 |
| 原生录音渲染调度 | `RenderService::renderMld5File` | Mld5FileRenderRequest → RenderedAudio；名字历史遗留，实际不只 MLD5 |
| NSF 原生合成 | `NsfHifiganRenderer::render` | PCM、目标 F0、映射、选项 → PCM 与实际后端信息 |
| WCSNDM 非循环拉伸 | `backend::buildWcsNonLoopMel` | 源 PCM/F0 → 源 LLSM 特征缓存 → 按目标映射重建物理 Mel；非外置 EXE 调用 |
| 保留未编辑原音 | `backend::canPreserveNativeSource` | 请求及采样对齐信息 → 是否直通 PCM；不是失败后偷偷兜底 |
| 任务优先级／过期取消 | `PlaybackRenderQueue` | schedule.key、播放位置、有效键集 → 排队／取消；一个队列管理各 lane |
| 开始播放 | `AE::play` | 已同步播放内容 → transport 状态 |
| 停止播放 | `AE::stop` | transport → 停止，区别于销毁全部推理资源 |
| 跳转位置 | `AE::setPosition` | 秒数 → 播放游标和优先级 |
| 素材文件试听 | `AE::setAuditionFile` | 文件 → 试听 reader，不插入工程 |
| WAV 导出 | `AE::exportWav` | 文件、范围／轨道、格式选项 → 离线混音；组件类型由统一选项约束 |
| 检测导出分量能力 | `AE::componentExportIssue` | 工程、引擎、导出范围 → 明确拒绝不支持的分量 |
| 合成后波形更新 | `AE::refreshNativeWaveforms` / `refreshUtauWaveforms` | 渲染代际 → 共享峰值快照；两类音频时序不同 |
| 伴奏 BPM 识别 | `AccompanimentTempoTask` | 捕获的 ClipData → Beat This! 结果；不修改工程 BPM |
| 伴奏和弦／节拍分析 | `hamoodaudio::analyse` | 工程区域、配置 → 缓存的时间戳证据，不直接调音 |
| 和声预览 | `hamood::analyse` | 工程、Options → Plan，无工程写入 |
| 和声生成 | `hamood::generate` | 草稿、Options、Plan → 新轨道 IDs；PM 一次提交 |
| 和声工程元信息 | `PM::setHamoodState` | JSON 状态 → 持久化元信息 |
| 素材 HJM 读写 | `SampleSettings::load` / `save` | 源文件、分段行 → 同格式注释读写，非项目快照 |
| 工程音源列表 | `AssetManagerComponent::setProjectVoicebanks` | ProjectData → 去重的工程音源文件夹，不复制音源 |
| 音源展开／文件选择 | `AssetManagerComponent` 的树行缓存及鼠标处理 | 已展开文件夹 → 可见行／选区；不另存一套工程素材状态 |
| OTO/HJM 素材设置传播 | `PM::applySourceSettings` | 源文件、设置 → 关联工程素材更新 |
| 自动化 headless | `McpServer::executeTool` | 命令／参数 → PM 或服务调用；协议输入只在这一层解析 |
| 自动化 live | `MainComponent::handleLiveMcp` | 窗口命令 → 选区／任务／修订检查 → 复用 McpServer 或 PM；实现于 MainComponentMcp.cpp |
| 连接真实窗口 | `LiveMcpBridge::runProxy` | 会话 ID → 本地文件信箱，不把 GUI 对象跨线程共享 |
| 推理进程退出 | `DiffSingerRenderer::shutdown` / `UtauRenderer::shutdownHfDaemon` | 所属后台资源 → 停止及回收；两个不同进程，不能只调用其中一个 |

显示面板的尺寸、颜色、图标、菜单位置由 `MainComponent / Theme / I18n` 等维护，属于视图职责，不增加领域业务接口。设置文件属于应用配置，工程声学参数属于 ProjectData，不应双写两份权威值。

### GUI 与 MCP 覆盖差异

自动化接口不是 GUI 功能的完整镜像。已核对 McpServer 的注册和分发，不应因为 `set_note` 描述写“全部参数”就推断它覆盖所有后加功能。

| 能力 | 当前 MCP 接入 | 应如何收敛 |
| --- | --- | --- |
| 移动区域／拉伸区域／复制区域 | move_clip / resize_clip / duplicate_clip | 继续复用对应 PM 动作 |
| 音高批处理 | edit_notes_pitch 的 transpose/set/average/quantize | 不等于原生 flattenNotePitch 的独立分段与吸附语义 |
| 画目标音高 | set_pitch_curve | 手绘／直线／标点共用点集，无需三套工具接口 |
| 普通响度包络／FLAG | set_note 的 amplitude_envelope / flag_curve 等字段 | 聚合参数须一次提交；不能循环多个 setter 形成多次撤销 |
| NSF 平滑／噪声保护 | set_track 的 nsf_smooth_pitch_transitions / nsf_noise_protection | 保留轨道级参数复用 |
| DS 读音／音素／参数／偏移 | Live 的 ds_set_* 与 ds_generate_* | 复用 PM 提交和真实窗口生成逻辑 |
| 原生自由裁剪／拓展、粘连、断开、消除切点 | 未发现对应专用 MCP 命令 | 若将来需要暴露，薄适配现有 PM；不能用 resize_note 或 toggle_note_connection 假装同义 |
| 原生批量拉直、原音高还原、动态颤音设置 | 未发现等价的专用 MCP 命令／完整参数组 | 不让自动化自行拼凑近似效果；先复用现有领域动作 |
| 伴奏右键 BPM 识别 | 未发现 AccompanimentTempoTask 的独立 MCP 命令；有和声伴奏分析 | 两者产物和成本不同，不应自动替换 |
| 工程音源树展开、显示样式、缩放 | GUI 视图状态 | 没有自动化需求就不新增协议 API |

这张表记录当前覆盖缺口，不是要求本次添加所有 MCP 工具；“一个功能一个主实现”不意味着每个 UI 状态都必须对外暴露。

## 数据的权威归属和传递

| 数据 | 权威位置 | 消费者 | 约束 |
| --- | --- | --- | --- |
| 原始 PCM | 源文件／解码资源 | 分析、原音播放、声码器 | 编辑不回写源文件 |
| 原始 F0／voiced | `NoteData::pitch` 等源分析字段、裁剪源参考 | 显示、目标求值、清音保护 | 不能由目标线反推“这里有声” |
| 目标音高 | PitchCurveEditPoint、音符中心／表达 | 求值器、请求采样 | 统一 MIDI／音分换算；无 F0 的人工线只是意图 |
| 音符／区域位置 | ProjectData 层级及稳定 ID | 所有视图、编辑和渲染 | UI 像素坐标不能进入模型 |
| 时间映射 | `sourceTimeMap`／NativeSourceTimeMap | 裁剪、伸缩、波形、合成 | 目标局部秒与源局部秒只能在明确边界转换 |
| 组合源 parts | ClipData + clipPartId | 编辑／展开读取 | 展开副本不是另一个可提交工程 |
| 响度 | 音符包络、区域增益、轨道混音 | 对应的合成／混音阶段 | 继承增益不能重复乘；分开是不同作用域，不是重复功能 |
| OTO 原文件 | SampleSettings／音源目录 | OTO 编辑、音源解析 | 工程 override 不直接覆盖音源文件 |
| 渲染缓存 | AudioEngine + 后端缓存 | 播放与峰值显示 | 只缓存派生结果，必须有明确失效键 |
| 选区／焦点／缩放 | GUI 组件 | 用户交互、Live MCP | 不把选区变化当作音高编辑 |
| DS 预测／偏移／手工值 | DS 参数层与工程缓存 | DS 编辑／合成 | 三者有不同语义，不能为了少字段相互覆盖 |

当前主要路径：

```text
鼠标/快捷键 ──> 组件预览 ──> ProjectModel 提交 ──> ChangeBroadcaster
                                              ├─> Timeline: snapshot
                                              ├─> TrackList: snapshot
                                              ├─> PianoRoll: snapshot -> 展开 parts
                                              └─> Main: snapshot -> syncAudio
                                                   -> AudioEngine 写锁
                                                   -> 可选再复制/展开
                                                   -> 求共享曲线/造缓存键/采样请求
                                                   -> RenderService 队列 -> 后端
                                                   -> PCM/峰值 -> 播放/显示

Live MCP 普通编辑 -> 整工程草稿 -> McpServer -> ProjectModel 方法
                 -> fingerprint 比较 -> 再次 snapshot -> 正式 replace

DS -> UtauRenderRequest -> JSON request -> Python worker
   -> JSON result + WAV -> C++ PCM -> AudioEngine
```

每个边界存在有理由；问题在边界传递的**体量、次数、线程和失效范围**。C++ 到 Python 需要格式转换，GUI 到 C++ 服务不需要先转 JSON 再转回来。

## 已确认的架构问题

下面“已确认”表示代码机制存在，不表示已测出占用多少毫秒或它就是用户每次卡顿的唯一原因。P1 优先处理可听卡顿／交互关键路径；P2 处理随工程规模增长的浪费；P3 整理维护成本。

### A01 · P1 · 音频回调等待工程重建使用的同一把锁

证据：[AudioEngine.cpp:1853](../juce/src/AudioEngine.cpp#L1853) 的 `syncProject` 持有 `ScopedWriteLock(renderLock)` 调用整个 `rebuildLoadedClips`；[2787](../juce/src/AudioEngine.cpp#L2787) 的实时回调获取 `ScopedReadLock`。重建内包含排序、共享曲线、文件 reader 创建、缓存键构造及任务组织。读锁是等待型，不是实时安全的无等待读取。

最小改法：在非音频线程构建下一份播放计划和 reader/PCM 引用，准备好后短暂发布；回调只持有本轮不可变播放计划。旧计划和大 buffer 的释放也放在非音频线程，避免“用了 shared_ptr 就认为实时安全”。不在回调里加 sleep、重试、超时兜底。

验收：记录回调超时次数与 p95/p99 时长，边播放边改曲线／拖区域；48 kHz、256 样本时单块预算约 5.33 ms。先测本机基线，再对比，不承诺固定提速倍数。

### A02 · P1 · 实时路径仍有磁盘读取和动态分配

证据：[AudioEngine.cpp:2826](../juce/src/AudioEngine.cpp#L2826) 素材试听 `setSize + reader->read`；[2858](../juce/src/AudioEngine.cpp#L2858) 每块创建重叠归一用 unordered_map/vector 并 assign；[3001](../juce/src/AudioEngine.cpp#L3001) 普通源播放也 `scratch.setSize + reader->read`。已有 capacity 可能让部分 setSize 不分配，但容器构造和 I/O 仍在回调中。

最小改法：准备阶段按设备 block 上限预分配混音 scratch；以已知轨道索引替代每块字符串哈希表；普通源播放加后台预读，回调只消费已就绪样本。WAV 导出可以继续离线读取，不必把实时限制强加给离线路径。

验收：回调路径不进行文件 I/O／堆分配；缓存冷启动、大伴奏、多重叠声部与设备块长变化均验证。不是靠把线程优先级调高来掩盖。

### A03 · P1 · 一次变更多份整工程快照，通知不区分影响范围

证据：[ProjectModel.cpp:1071](../juce/src/ProjectModel.cpp#L1071) 返回 ProjectData 值；[MainComponent.cpp:3723](../juce/src/MainComponent.cpp#L3723)、[PianoRollComponent.cpp:4984](../juce/src/PianoRollComponent.cpp#L4984)、[TimelineComponent.cpp:213](../juce/src/TimelineComponent.cpp#L213)、[TrackListComponent.cpp:112](../juce/src/TrackListComponent.cpp#L112) 分别读取。Main 内部刷新控件还会调用其他 snapshot。不是每次鼠标移动都一定发生，但每个被提交并广播的工程变更会进入这些路径。

证据：[AudioEngine.cpp:2010](../juce/src/AudioEngine.cpp#L2010) 在存在音频窗口或 parts 时另拷贝工程；[ClipParts.h:17](../juce/src/ClipParts.h#L17) 再复制 parts、分发 notes、改写坐标。轨道名称和显示开关也走同一工程通知，缓存可避免重推理，但无法避免前面的同步工作。

最小改法：每修订发布一份只读快照，视图共用；变更附带受影响 ID 和简单的 metadata/geometry/mix/render/source 分类。在现有 sync 路径做选择性更新，不另造多个消息总线。正式编辑用局部草稿，不能把共享快照改成多个消费者都可写。

验收：重命名／显示切换不造声学请求；仅音量变化只更新混音；一次音高编辑只更新依赖区域及其必要上下文。统计 snapshot 深复制次数，而非只统计 render 次数。

### A04 · P2 · 全工程撤销成本与重复 no-op 提交

证据：[ProjectModel.cpp:1083](../juce/src/ProjectModel.cpp#L1083) 每次 `pushUndoLocked` 复制完整工程；上限 [ProjectModel.h:1277](../juce/src/ProjectModel.h#L1277) 为 24，不是无限增长。密集源 F0／多曲线随之重复保存。某些 setter 无变化检查，如 [setTrackVolume:2652](../juce/src/ProjectModel.cpp#L2652) 在查 ID 前先 pushUndo；[setNoteModulation:4900](../juce/src/ProjectModel.cpp#L4900) 找到对象便提交相同值也会产生修订。

最小改法：先统一“找到对象且规范化后的值确实不同才提交”；保留批量一次撤销。下一步只把大、不可变源分析块共享，再按实际瓶颈考虑局部轨道／区域历史。不要第一步重写整套通用命令／事件溯源框架，也不要为省内存取消撤销。

### A05 · P1/P2 · 缓存键重复序列化整轨依赖

证据：[AudioEngine.cpp:824](../juce/src/AudioEngine.cpp#L824) 每个音源 clip 的 `renderKey` 都遍历轨道所有 clip/notes 并写入完整音符渲染字段；[906](../juce/src/AudioEngine.cpp#L906) 返回的是序列化字节构成的 string，不是固定长度摘要。设 C 为区域数，S 为全轨这些字段字节数，该段建键工作约 O(C×S)，并在缓存 key 中持有这些字节。

原生路径 [writeNativePitchContext:785](../juce/src/AudioEngine.cpp#L785) 与 [nativeClipWaveformHash:1726](../juce/src/AudioEngine.cpp#L1726) 又做共享上下文／字段遍历；音频键和波形键应共享依赖描述，但不能简单判定两种键完全等价。

最小改法：一次更新先计算每个音符／共享组／语句的声学摘要，clip 键组合源版本、编辑摘要和必要上下文摘要。跨区共享音高、CVVC、DS 整句上下文仍须计入；不能为了缓存命中只保留 clip 自身字段。仅把整个长字符串最终 hash 一次只能省存储，不能消除每 clip 重复遍历。

验收：单次同步对同一上下文只编码一次；局部编辑使应变的缓存失效、不相干轨道保持；覆核缓存字段覆盖测试和跨区域音高依赖。

### A06 · P2 · 目标采样器按“每帧扫所有音符”工作

证据：[AudioEngine.cpp:186](../juce/src/AudioEngine.cpp#L186) 分配 5 ms 密集曲线；[197](../juce/src/AudioEngine.cpp#L197) 外层 frame、内层 clip.notes 搜索，基础定位为 O(F×N)，连接邻居另有遍历。无音高间隔仍要扫描；这是前端请求生成，后端块缓存命中也不能省掉全部成本。

最小改法：为已排序不重叠音符使用游标；允许重叠时使用活动区间列表并保留当前覆盖优先规则。必要的密集 F0 留到渲染准备阶段生成，UI 继续用稀疏编辑点。不要用同一算法强行处理不重叠和多声部重叠。

验收：有声／无声、1 ms 交界桥、伸出音符的控制点、颤音、重叠、自由裁剪，生成目标数组与旧实现一致或在既定容差内。

### A07 · P2 · 合成整句随后复制成各区域 buffer

证据：[AudioEngine.cpp:2083](../juce/src/AudioEngine.cpp#L2083) `sliceInto` 给每个目标重新分配 buffer、copyFrom、扫描可听边界并计算峰值。整句声学上下文必要，但每片段都持有重复 PCM 不一定必要。

最小改法：区域持有共享整句 PCM + 样本起点／长度，边界和峰值按 slice 求；后处理会改写样本时才物化副本。不要把这一优化误写成“取消整句渲染”，否则破坏拼接和相位连续性。统计峰值生成次数和相同 PCM 的实际持有字节数。

### A08 · P2 · Live MCP 的小操作也经过整工程事务草稿

证据：[MainComponentMcp.cpp:637](../juce/src/MainComponentMcp.cpp#L637) 创建 draft 并 replace(snapshot)，再做 contentFingerprint；[688](../juce/src/MainComponentMcp.cpp#L688) 每条命令又 snapshot 校验目标；[728](../juce/src/MainComponentMcp.cpp#L728) 批量允许 128 命令；[747](../juce/src/MainComponentMcp.cpp#L747) 比较指纹，再 snapshot 回写。草稿 ProjectModel 的普通 setter 也会走全量撤销，仅正式文档最终一次撤销不等于草稿无成本。

最小改法：直接只读查询用同一共享快照；短小写命令在消息线程校验修订后走已有模型动作；长操作捕获最小输入并提交结果。原子 batch 保留事务语义，但草稿阶段禁用内部历史、一次验证 ID 集、最后提交一次。不要另写一份与 GUI 不同的编辑算法。

### A09 · P2/P3 · 单项／批量与多字段 setter 不一致

已正确复用的例子：[transposeNote:3707](../juce/src/ProjectModel.cpp#L3707) 调用 transposeNotes，`setNoteUtauFlagCurve` 调用批量曲线入口。未统一例子：[setNoteLabel:5239](../juce/src/ProjectModel.cpp#L5239) 与 setNoteLabels、[setNoteUtauFlags:5261](../juce/src/ProjectModel.cpp#L5261) 与 setNotesUtauFlags 有独立遍历／提交；removeNote(s)、removeClip(s) 也应逐项核对差异后收敛。

最小改法：每个动作保留一份批量实现，单项只包装；相关的多字段一次用户操作在同一事务中提交。`set_track`／`set_note` 是协议聚合入口，不能因 schema 是一个调用就假定内部只有一次扫描／撤销。不同作用域（全工程、轨道默认、音符覆盖）不直接合并。

### A10 · P3 · 职责集中与命名／边界耦合

静态体量：Main.cpp 20,219 行（大量内联诊断）、PianoRollComponent.cpp 10,467 行、ProjectModel.cpp 8,491 行、MainComponent.cpp 6,191 行。大文件不直接证明运行慢，但编辑事件、曲线几何、菜单、模式条件、存储转换混在一起，增加重复修复概率。

`Mld5FileRenderRequest` 实际服务多个原生后端；`UtauRenderRequest` 同时携带 DS 字段；ProjectModel.h 直接引入 backend 中的 OTO／包络设置类型。是职责与命名债务，不能将简单改名宣传成性能优化。

最小整理：先按已有边界移出纯函数（曲线求值／源时钟／渲染计划），再把内联诊断移至测试编译单元。共享领域数据可放小型无 UI、无进程依赖的类型头；无需每类数据再加 factory/provider/manager。是否把 DS 请求拆成独立类型，以真实字段和生命周期差异为依据。

## 有成本但不应先删除的设计

| 当前设计 | 必要性／边界 | 处理意见 |
| --- | --- | --- |
| `PlaybackRenderQueue` 的 lane | 外置 UTAU、DS、LLSM、神经后端有不同并发约束 | 保留一个调度器；已有播放优先和过期键取消，不再叠加任务中心 |
| NSF 局部推理缓存／WCS 源参数缓存 | 对重复改音高的推理成本有效 | 保留；前端造请求成本独立测量 |
| 波形 generation 与共享峰值 | 避免每个 timer tick 重新复制峰值 | 保留，见 AE::refreshUtauWaveforms / refreshNativeWaveforms 的早退出 |
| 双击、右键、按钮共用功能 | 是可达性，不自动构成重复业务 | 审查是否落到同一 PM 方法，不按 UI 个数删功能 |
| 不同拉伸算法 | 音色／相位／声学假设不同 | 作为策略，不能因名称相近只保留一个实现 |
| 源音高、目标音高、voiced、气声证据 | 分别描述测量、意图、有无周期性、音色显示 | 不混用；同一段可有气声但仍有 F0 |
| 干波形／包络后的波形 | 编辑包络需看到未被自己压没的底图 | 可共享底层峰值与按需求值，不直接删其中一份语义 |
| C++/Python 文件信箱与 WAV | 进程隔离、模型依赖与请求确认 | 先测 JSON/落盘/解码占比；不要无证据换共享内存或引入 RPC 框架 |
| 自动恢复、原子文件写入 | 防止用户工程丢失 | 保留，与算法失败后偷偷替代无关 |
| `canX` + `doX` | UI 可用性与实际提交时可能状态已变 | 共用一份计划/校验规则，不能直接删除提交时校验 |

## 回退与兼容收敛

实际代码 [AnalysisService.cpp:234](../juce/src/backend/AnalysisService.cpp#L234) 在 GAME 无结果时会走 NativeAnalyzer，包括模型缺失和 GAME 返回空音符。该策略存在后端／warning 输出，不能描述为一定静默；但“合法空结果”和“模型失败”共用条件值得明确。

建议让分析结果明确区分 success-with-notes、success-empty、unavailable、failed、cancelled；自动模式才按一个明确策略选可用分析器，显式选择失败就返回错误。不要 GAME→FCPE→native→再造占位音高这种多层补猜。

当前 [RenderService.cpp:915](../juce/src/backend/RenderService.cpp#L915) NSF 缺模型直接返回错误，LLSM2 失败也拒绝替换；末尾还保留 `nsf-hifigan-fallback` 等文案，并不能据字符串证明实际走过该路径。应以分支可达性清理历史文案。

`AE::resolveUtauResampler` 对不存在的配置路径选择随包 WCSNDM，是便携迁移策略。若要严格遵循“不兜底”：区分“未配置，可用默认”与“用户显式路径失效，报错”；不要一刀切移除随包默认，导致正常完整包无法首次使用。

旧格式字段在 load/import 边界转换为当前数据；不能直接删旧枚举值、旧工程字段和来源注释。当前 `NativeSegment/NativeMaterialAnnotation` 已表达共同原生语义，继续沿这一方向收敛输入格式。解析、校验、保存完整性属于必要步骤。

## 最小目标结构与实施顺序

目标只收敛成三个职责层，不增加通用中间平台：

```text
界面 / MCP / CLI 适配
        ↓ 强类型动作或查询
ProjectModel：权威状态、事务、修订、一次变更通知
        ↓ 共享只读快照 + 受影响 IDs/类别
AudioEngine：准备播放计划 → RenderService/现有后端 → 共享 PCM
        ↓ 准备完成后发布
实时回调：读取已就绪计划、混音，不读盘、不做工程转换
```

改动依赖顺序：

| 顺序 | 一次解决的问题 | 最小改动及退出条件 |
| --- | --- | --- |
| 1 | 先建立可信基线 | 给 snapshot、syncProject、缓存建键、请求采样和回调做计数／时长记录；同工程重复测 |
| 2 | 无变化也提交、单项重复 | setter no-op 检查、单项包装批量；相同值不改 revision、不加撤销 |
| 3 | 重复复制与失效范围 | 共用只读快照和受影响范围；显示／混音变化不进声学生成 |
| 4 | 音频线程阻塞和分配 | 锁外准备播放计划、后台预读、预分配；回调无读盘／动态建容器，旧资源后台释放 |
| 5 | 大工程请求准备 | 一次依赖摘要、音符时间索引、成组 PCM slice；保持声音和曲线语义 |
| 6 | MCP 草稿放大 | 最小任务输入、无历史 batch 草稿、统一提交；仍有 revision 冲突保护 |
| 7 | 维护结构 | 根据已稳定边界移动纯函数、请求命名、测试编译单元；避免与声音变更混在一个提交 |

这里的阶段是迁移次序，不是建议新增七个系统。不要同时全面替换存储、撤销、MCP、渲染器和 UI，否则无法定位行为变化。

## 后续验收清单

本次完成静态审计和文档核对，**没有运行音频性能基准，也没有声称上述问题已修复**。建议在同一构建、同设备缓冲、同模型缓存状态下记录：

- 中长度真实录音（叮咚鸡素材）、多段密集 F0、大伴奏、跨素材粘连、UTAU CVVC、DS 长句各一份；冷／热缓存分别测。
- 一次框选拉直／移动／裁剪／重命名／音量变化对应的快照复制次数、复制字节、造键时间、目标采样时间、实际推理块数、峰值内存。
- 播放中的回调 p95/p99、最大时长、超预算块；UI 响应时延与消息线程阻塞分别看，不能用平均 FPS 代替。
- `NativeImportPerformanceSmoke`、`NativeIncrementalRenderSmoke`、`PlaybackRenderSmoke`、原生源时钟／粘连／响度／无音高／颤音专项、DS 时序与参数专项、ProjectSafety 和 MCP live/batch 回归；具体启动参数见 [命令索引](AI_SOURCE_INDEX.md)。
- 输出长度、源时间映射、voiced 掩码、邻接曲线、撤销重做和保存重开应保持；确定性链路可比较 PCM，神经链路按既定数值／听感容差复核。

维护要求：新增一个功能先在本页找到归属，能复用现有动作和一个参数就不增加平行实现；新增真正的领域动作再增加一行。接口签名变动后重跑生成脚本，更新源码指纹；本页分析结论由人工复核，不能用自动目录替代。

本次文档校验已核对本地链接／源码行号范围、表中 PM 方法名与头文件声明、ProjectModel 公开方法提取覆盖及 143 个扫描源文件的 SHA-256 未变化。没有构建 EXE，没有改动合成或编辑行为。
