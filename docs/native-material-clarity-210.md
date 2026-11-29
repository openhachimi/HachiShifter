# 210 · 清晰度、长音持续区与可选素材工作流（已部署；整曲主观听验待验收）

本轮来自209试听反馈：mod100仍跑，尤其长音；发音口齿不清；新工程素材未在管理器出现；要求发音清晰→时长→连续性、推荐滚轮换样、具名异色衔接音，以及所有注册保持可选。209短段B/C基本正常不等于这些问题已经解决。

## 标注来源核实，不因文件名断言旧数据

完整审计目标会话「日语歌声标注校对与生成」（不是同名分叉）的1908个压缩帧及最后人类消息。事实为：当前输入CSV已是final5_1（含4150自动边界修复、再修21边界）＋后7份人工overlay＋278保留文件；3强杂音和17人工拒绝文件确实不在当前输入。原208库CSV、MIDI CSV、最终词典与这些冻结输入逐字节一致，不能再说导入了旧CSV。

纯CVVC第7版与后来的VCV优先/CVVC后备试验不同，前者没有后7份边界；更晚交付仍明确待试听，最后人类是批准方案而非音质验收。完整标注与下游可用区间/稳定区/后端风险分层：394个历史F0风险区间、WORLD代理拒绝及fallback不能都当全后端真值，也不能删phone冒充过滤。当前极短wa元音在v7的确因无可伸稳定区被CV策略拒绝，而两个su和ro在v7有记录但保护attack/提前截止；不能按同文件别处风险一票否决。详见 [来源审计](<D:/hjm/hachishifter/validation/native-material-clarity210/SOURCE-LINEAGE.md>) 与 [已选长音源评估](<D:/hjm/hachishifter/validation/native-material-clarity210/SELECTED-LONG-SOURCE-ASSESSMENT.md>)。

## 一个推荐权威

`native_auto_material::RecommendationCost`使用分层比较：覆盖范围仍最先，然后清晰/质量证据、实际弹性时长匹配、其它音高与连续性成本。全DP的last-candidate状态、最终选择、bridge选择及两个Top-K剪枝点都用同一比较，不能靠巨大的连续性奖励买通较差发音/时长。旧double totalCost仅保兼容报告，不再决定上述主次。

`phoneticClarity`只接受真实评审/声学证据，未知明确unknown；标注confidence=1不等于口齿清晰。已有硬约束仍核phone完整性、C所有权、实际几何与可用源支持。时长使用既有clock的可伸V源预算及对应目标预算，不以整段WAV长度代替。例如54.8ms固定C＋35.7ms V不能被算成90.5ms可伸元音。

`NativeAutoMaterialIndex::rankedSingleEntries`给单音手动picker与滚轮同一顺序；已有VC右音只推荐兼容body类，不按requiresIncomingBridge代替真正kind。多音上下文picker保留原sequence匹配路径，整段自动DP仍遵循新分层顺序；不宣称Top-K近似是全库绝对最优。

## Alt＋滚轮，不吞普通滚动

命中普通原生音符时Alt＋滚轮按推荐前后切换；Cmd/Ctrl或Shift的既有滚动/缩放、空白区域、SourceEdit与无候选未注册音频不被强制改样。初次索引在原owned worker，不在GUI线程读50MB标注/跑NN；同一gesture快照保持推荐序列，自己成功后的revision/binding更新继续步进，外部乐谱/源/manifest改变则失效。

提交复用既有choose→Catalog resolve→Model原子替换及guarded分析票据，不建第二placer。UI dismiss/track界面刷新不等于源提交；typed completion只在真实`report.changed`时计一次提交和undo，避免未ready时假计成功、两档误跳样。

## 长音：稳定持续核承接增量，不削平源F0

实际su出现整音median约−4c但前100–200ms高约369c；强周期点actual仅比final target差几c。原331ms V被拉至2.145s、180ms V至2.25s、35.7ms V至700.5ms、123.7ms V至5.76s：源attack/release被长时展开。不能以整note median或finite通过称音准修好，也不能把drift改0、mod减小或暗加loop。

`NativeSustainEvidence`绑定真实音频SHA、audio/row IDs、精确原V范围与版本。纯 [NativeSourceSustain.h](<../juce/src/NativeSourceSustain.h>) 只在真实source-grid上寻找有声、连续、≥80ms的pitch-supported窗口；v2对slow-baseline用窗口回归而非噪声敏感的5ms逐点微分，保留100c/s与35c excursion界、残差/曲率/half-window反例约束。原始relative及vibrato完全不改。它不是PCM清晰度证明；全程滑音、短wa、过大或未知窗口诚实none，不伪造稳定区。

在同一`NativeSourceReplacementPlan`中，仅派生fixed attack／elastic body／fixed release分区，仍输出原SourceTimePoint并保留P/C/速度/实际源覆盖；短目标无法容纳时只撤回派生保护，原作者保护和旧可编辑性不变。不能假设把NativeSegment切三V并设false就生效：原canonical会合并V并重算stretchable。本实现不改raw注释或伪造作者vowelSplitsExplicit。`NativeNoteTiming`仅已符合canonical保护clock时复用共同分区，作者custom map及无注册手切保原算法。

合成矩阵覆盖不同源时长、声区、flat/vibrato/attack-release/线性滑音/U形/UV/测量微噪声、短目标与6秒目标、source SHA/域陈旧，以及无注册/有固定C/非零offset的作者knot保留。真实旧项目v2核覆盖102/395（初版逐点斜率仅1/395），su恢复115ms/24个真实source点；a/ro/短wa未凭空造核，应由时长推荐选更合适源。首轮真实新长音已经逐100ms渲染/实测：wa和ro音身改善，但仅按duration可把含6.49st实质跨音阶的长a、长su末段漂移选进一个held音，actual依然准确跟随错误意图。该结果没有作为修好交付。独立三态的 [源音乐能力资格](<../juce/src/NativeMusicalSourceCapability.h>) 对retainedHeld仅排已有原note占用或真实continuous-voiced baseline正证的不兼容；UV/gap不填，也不能抹去已测大漂移。unknown不冒充compatible，expressive/authored/release不施加held限制，raw宽vibrato与绝对transpose不惩罚。重选后的su/a/ro短段已获用户确认基本正常；整曲额外发现短to的固定高音头125ms占240ms大半、相对105ms稳定核偏4.9st，说明clock保护不等于音乐资格。只有已验证kernel且fixed目标总占比>可配置50%、一侧有≥80ms/6点真实支持且baseline偏差>held容差，才追加held-incompatible；比例本身、短/UV/未知边缘不是坏源。该一般规则保留已验长音的小比例真实attack，最终统一重选完成395歌唱音符/217真实VC：短to原+6st首段的前80ms已回到约MIDI60.86/59.93，后续正常换音滑音保留，未人工单改该工程音符。两份165.87秒完整音频/33175帧实测F0/安装版冷开均已复验；395个音乐音符整音median无≥300c项，但所有逐100ms波动/头尾/检测歧义仍保留，不用该指标冒称全部瞬时或整曲主观听感通过。

## 模型分析窗上下文

用户同段A/B确认补24ms真实源分析上下文更清楚且无额外发音；控制中素材、finalTarget、routes、所有权和时钟相同。默认改为实际NSF模型配置的半个analysis window，而非硬编码这份素材的24ms。只多读相邻PCM供频谱分析，不增加可听支持/复制辅音/改P；raw carrier和HNSEP仍默认不启用。内部assembly epoch5失效旧缓存。WORLD不盲套NSF窗长。

## 管理可见性、具名衔接音与可选注册

管理器以前只收voicebank合成轨的项目根，遗漏Hachi native明确引用的素材根。现在非伴奏/非DiffSinger的明确项目提示均可临时显示，不迁移、不自动注册或保存偏好；`registeredMaterialRoots()`仅显式选择，不能把临时显示根当必需的全局注册。

有签名的派生VC视图通过原`validateGeneratedView`确认来源，再只读投影到base展开列表：normal按P、VC按真实middle排序，显示`da,a_r,re,e_g,ga`，复用原transition语义绿色。TreeRow始终保真实variant/region身份，未改原base连续链或另造跨variant合成payload；原独立变体仍可访问。

逻辑过渡原helper硬写`-`且注册Facts未填publicationAlias显式意图，现用可选`NativeLogicalTransition.pronunciation`或严格完整bound source别名；未知诚实`transition`，不从任意歌词猜a_r。v1旧无名codec兼容，显式注册后source row及实际插入/cold音符必须保持a_r。参考采纳不偷偷改作者音乐歌词。

普通音频分析`setClipNotesIfEmpty`不再无条件写HJM/OTTO源注释。File/Open及普通外部录音导入走原始音频路径，可忽略甚至损坏的已存素材标注；显式素材/发音/OTO动作才消费注册行。没有素材库或注册，仍能分割、画音高、拉时长、undo和保存/冷读。不能为满足管理器可见性而强迫注册。

## 验证边界

新增原生T树图/绿色像素/两套不同音素、真实注册别名发布与插入、无注册完整操作、分层推荐与异步滚轮都有实际回归。五条旧OTO选择偏好断言在已部署209和210同样失败（现有自动格式权威合同），不是新功能通过的证据；不要伪报旧测试全绿。真实新两工程、长音WAV/F0/逐100ms、部署与整曲听感结果以后续收据为准。
