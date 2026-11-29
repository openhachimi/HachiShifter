# 211：同音推荐、稀疏音源与短音串滑（已部署）

211已在D/G两处成套部署并备份210；公开dev、数值0.0.0、WCSNDM0.0803不变。

## 推荐面板与同音范围

[MainMaterialSourcePicker.inc](<../juce/src/MainMaterialSourcePicker.inc>) 的替换候选只从 [Index](<../juce/src/NativeAutoMaterialIndex.h>) 的 `rankedSingleEntries` 取得，不能把全库追加后依靠前缀/包含搜索。音符为a时不混入ka/ha/u；有真实零C、P在开始、全V几何的`- a`/`a a`可由同一Index归一，原Catalog别名/variant/region身份仍原样用于解析。不同V前缀或含C的未知上下文不能胡乱降级。

[PronunciationCandidateBox](<../juce/src/PronunciationCandidateBox.cpp>) 本来已有ListBox虚拟绘制。本轮修的是候选范围、构造时不先展开空query全库、去除逐entry扫全部recommendations、权威顺序不被二次字串排序覆盖、128项有界页索引/屏幕尺寸，以及销毁回调/过期worker/取消重开生命周期。不能把“加了虚拟列表”说成原崩溃根因已实证。

已运行自有24065条元数据/真实CallOutBox/24次快速重开、取消、换音符、Main销毁、一次提交/undo；第一次真实大库测试175个同音a候选、128行页、约25.6MiB增量，所有源WAV/CSV/INI SHA不变。初次索引约59秒仍慢，不能声称已经快速；最终大库嵌入式实际组件、全部分页、Index顺序SHA及源文件SHA回归通过。Windows后台启动工具无法保证前台权限；两个原浮动窗口测试因正常失焦而取消，未关闭生产的失焦行为，也不把peerless嵌入式截图称为Windows前台实鼠操作。全文件解析/签名不能为了快而省略，后续优化要先测Catalog加载、source验证、facts和候选时钟各阶段，复用operation-local不可变事实而非mtime猜缓存。

## 显式自动选样与缺音

[MainAutoMaterialSelection](<../juce/src/MainAutoMaterialSelection.cpp>) 打开时先选一个素材管理器明确注册的目录，默认未选、不立即索引，不偷用所有根/项目临时根。只对该目录的Catalog标注规划；目录没有可用标注不允许应用。普通原始音频编辑仍无需注册。

[Plan](<../juce/src/NativeAutoMaterialPlan.h>) 在真实性、几何和音乐意图资格/覆盖优先后，按合法连续context/chain、真正VC＋V body、独立CV动态分层，层内仍是清晰度→弹性V时长→音高/连续性。同一lastCandidate DP及两个Top-K保留各合法lane，不伪造质量/稳定区；未知声学事实不等于坏源。旧sourceContext真实证明不省，legacy `a k`没有typed中界时不捏造VC，允许安全CV fallback。

[原子应用](<../juce/src/NativeAutoMaterialApply.inc>) 将未覆盖的非屏障音符移到既有无sourceFile的score owner，保音符、歌词、时值、音高和PB/CP，不借音、不留下旧采样。重跑已有绑定、全缺失、已空no-op、一undo、分析旧票据无复活及冷读都在独立低资源回归中通过。无新silence renderer或隐式文件写入。

“素材空”不是整个名义节拍的全局静音闸：旧共享owner的缺音持续V会移除，但下一合法CV的真实C/P先行不可再被第二次裁掉；独立邻音不动，有证旧C用同一原clock投影保留，无证不造C。只有完全选择的既有自动无手控图能安全重建；有明确连接曲线时需用户勾选“重建选定范围连接”，可一次undo，仍不改音符自身PB/CP或范围外作者内容。

## Mod与日本语发音

见 [mod与发音工具说明](<native-modulation-pronunciation-211.md>)。Model使用单一 `setNotesModulation` 批事务和原final target resolver，0–200%、默认100%、混合值—，手绘绝对曲线优先且不可伪装滑块有效。现有精确0保留旧Melodyne整体派生线归平语义；非零才按原slow/fast分解，原source/drift字段不改。

实际AudioEngine目标缩放、单/多选gesture、undo、stale、冷读已通过；实际Slider后缀曾出现—%/100%%，现据JUCE格式链定点修复并通过实际Label回归。真实匹配PCM/源F0/音符contour的自有WORLD例子在mod0/50/100下，可听调制RMS分别约2.22/21.71/43.09音分；未用不一致的纯sine/假F0失败例冒称通过。日本语单表从旧Index搬至 [JapanesePronunciation](<../juce/src/JapanesePronunciation.h>)，纯假名离线可转；系统Kanji读音仅调用可用MSIME.Japan。真实已测東京→とうきょう→to u kyo u，非假fallback；多mora输出不是自动声库匹配或重排乐谱，缺provider明确不改原文。

## 短音连续滑音

[唯一自动planner](<../juce/src/NativeVirtualPitchPlan.h>) 之前已有auto/auto重叠分配，真实问题不只是窗口相交：连续短音的两窗不交叠却占91–100%音身，shi仅4ms own-only、zu/mu无驻留，实际输出跟随这条过早滑动的最终线。此处不应怪DSP、无音频br或改source centre来凑。

新增集中musical geometry默认：真实可声V支持的25%驻留、请求30–60ms，同一个source clock/P/C/物理域内重找原voiced anchor并用原Hermite构造；无支持撤退并明示原因，不扩大PCM、不压mod。GUI可靠source-trend动态空control automatic和producer新source shadow共用该policy；保存的明确曲线、manual/hop和UTAU冻结目标不静默改变。

纯几何多拍长/转调/同源异源/C/UV/作者线矩阵及同源checkpoint重建live/cold通过；两段实际NSF/FCPE逐20ms保留全部帧，shi/zu/mu自身音高驻留有所恢复，source原振幅仍保留。不同机制的极短源起音残差/弱尾检测歧义未被冒称该补丁都解决。用户已对两段短音A/B确认“明显改善，衔接也自然”，未扩大成全曲主观通过。现有shared组右键生成使用新增显式Model动作，复用原编码/唯一candidate staging，一次undo；已有整体/hop控制需明确确认，pending或缺完整源证据直接拒绝且不降级，作者音符PB/CP/时钟不清。实际Model、已安装菜单支持路径与冷读回归通过，普通打开旧文件不会自行重写保存线。

## 运行入口

- `--smoke-main-material-picker-scope OUT [READONLY_LIBRARY]`
- `--smoke-native-auto-material-low-resource OUT`
- `--smoke-main-auto-material-ui OUT`
- `--smoke-native-modulation-inspector OUT`
- `--smoke-native-modulation-resolved OUT`
- `--smoke-japanese-pronunciation OUT`
- `--smoke-native-automatic-body-dwell OUT`
- `--smoke-native-virtual-generate-pitch OUT`

测试存在不等于通过；工作中的失败、修正及真实输出以本机211验证收据为准。尚不宣称全曲/所有音源听感通过。
