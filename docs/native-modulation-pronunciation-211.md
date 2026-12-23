# 211：原生起伏量与日语标签工具（已部署验证）

211已部署D/G。原生实际控件/Model/冷读及实际音频已验证；不扩大成全曲或所有音源听感保证。公开dev、数值0.0.0、WCSNDM0.0803不变。

## 原生起伏量

- 原工具栏音高参数改为直接显示现有`NoteData.modulation`因子：100%保留起伏（默认）、200%为既有Model允许上限。0%遵循原`renderedPitchCents`整条派生源音高底线归平规则，包含可听慢漂移；非零值才按漂移/起伏分解缩放。不是UTAU MOD/音量，不改漂移参数字段或不可变源音高数据；不能将“字段未改”声称成0%时漂移的声学效果不变。
- `MainComponent::refreshSelectedNoteParameter/applySelectedNoteParameter`复用父Model新增的`canSetNotesModulation/setNotesModulation`。只对能力检查通过的完整选区应用；存在更高优先级绝对作者目标或没有可编辑源起伏时禁用并说明，不删除作者控制点来强制生效。
- 多选不同值显示“—”；无编辑不提交。真实Slider通知/文本输入复用同一提交，一次拖动只在松开时提交一次；revision、选区、参数模式变化时取消迟到提交。文本输入等于第一项当前数值也能对整个mixed选区明确赋值。

## 日语工具

静态实查当前checkout没有此前描述的UTAU JP Pronunciation/Converter实现；只有汉字→拼音、DiffSinger中英处理，以及原生选样器私有单mora假名表。因此本次把原表完整抽到唯一`JapanesePronunciation`，不在GUI再写另一张表。

- `kanaMoraToRomaji`保留原选样器精确单mora语义；`NativeAutoMaterialIndex::readingAlias`只委托它。u1/e1/a1/N等非假名符号不折叠大小写。
- `convertJapanesePronunciation(kanaOnly)`离线最长mora匹配；促音/拨音沿原表为cl/n。连续多mora输出空格分隔，长音符仅在前一转换mora有明确元音时扩展该元音。空白/换行/Latin原符号保留；不能完整转换的行原文不变且有诊断，不猜Kanji读音。半角、组合浊点等不在原表的形式有限支持，明确拒绝而不猜。
- `systemReading`模式只对含Kanji标签请求已安装Windows `MSIME.Japan`的SDK `IFELanguage::GetPhonetic`，再走同一假名authority。无provider、失败、残留Kanji或未知假名均诚实保原文；不下载、安装、注册、遍历或改写声库。非Windows/旧SDK亦返回明确不可用，纯假名仍可用。
- `MainJapanesePronunciation.cpp`为Edit菜单866/867共同GUI权威：有选区只处理所选、否则当前轨道；适用于Hachi原生UST/USTX和普通手工标签，不要求注册、不调用renderer切换。排除伴奏/DS（DS保留其原编辑器）。一次最多128音符，单标签最多1024字符。
- 先展示逐note来源、读音/结果、诊断；输出JSON字符串数组可手改。多mora明确不保证声库存在单音别名，不拆音符/移动时值。确认时校验revision、轨道和数组形状，最后只调用原`ProjectModel::setNoteLabels`批事务，一次撤销。没有改动的行不提交。

## 新专项入口（父统一登记/运行）

[MainNativeModulationInspectorSmoke.h](<../juce/src/tests/MainNativeModulationInspectorSmoke.h>) 仅由 [MainComponent.cpp](<../juce/src/MainComponent.cpp>) 包含一次：

- `MainComponent::diagnosticNativeModulationInspectorUi(OUT)`：实际Slider通知/生产gesture回调（不是物理鼠标）、0/50/100/200、mixed文本、多选/单步撤销、no-op/过期保护、保存冷读、源引用/漂移不变、作者CP保护。自有合成源，无NN。
- `MainComponent::diagnosticJapanesePronunciationUi(OUT)`：共享单mora与自定义符号、长音/促音/n/换行/空缺、真实可选系统读音调用或明确失败、实际菜单preview/confirm/cancel、自有UST与USTX原生导入标签转换、backend/nativeNsfAudio/IDs/时值/MIDI/PB/CP不变。

上述专项、Index单mora/同音回归、AudioEngine最终目标及安装版回归均已执行通过。实际系统读音東京→とうきょう→to u kyo u，非fallback。物理匹配的自有WORLD波形在mod0/50/100下调制RMS约2.22/21.71/43.09音分，111个规则分析窗口全保留；先前不一致的纯sine/假contour失败例单独保留，不被计为通过。未推送、未复制模型，原始数据与210交付保留。

语言：规范TSV仅新增`native.modulation.*`4条和`jp.pronunciation.*`13条，均五语。不覆盖原有词条。

系统接口参考：[Microsoft IFELanguage](https://learn.microsoft.com/en-us/windows/win32/api/msime/nn-msime-ifelanguage)。
