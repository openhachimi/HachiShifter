# Melodyne 操作对照：音符分割

[官方 Note Separation Tools](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolSeparations_2?env=standAlone#chapter-1) 把音身双击分割、分割线双击移除、拖动边界、软硬分割以及多选操作分开。首轮只实现独立 F6 分割模式及可验证边界的移除；不把软硬类型、拖动边界或选区批量操作算作已实现。F1 回到主工具。

不得绕过物理源/发音/VC 边界，也不将资料包的合成组件 join 当作编辑器任意连音。F6 复用原主工具分割资格、[Model 分割 writer](<../juce/src/ProjectModel.cpp#L6458>)及[Model 合并 writer](<../juce/src/ProjectModel.cpp#L6721-L6729>)。保留现有主工具上缘分割、辅音对齐、单击选材与连接工具。

## 基线与验证计划

在实施前的 `8C4FEADC…` 构建上，[原生点击专项](<G:/test/repair-242/melodyne-f6-note-separation040/baseline-native-note-clicks.out>)通过；更广的[原生 join 专项](<G:/test/repair-242/melodyne-f6-note-separation040/baseline-native-note-join.out>)已失败。基线本身能切分、移除边界、一次撤销及冷读，但跨片段拖伸与部分预备音高/增益帧一致性未过。不能用基本双击操作的通过掩盖这些既有失败。

[原生点击](<../juce/src/tests/NativeNoteClickInteractionSmoke.h>)已新增 F6 选择、单击不写、音身双击、撤销/重做、同源可移除边界、素材拒绝及 F1 返回的真实组件断言。开发构建 `6BB883E2…` 实际通过这些断言（`F6_selects_distinct_native_separation_tool` 至 `F1_returns_to_main_tool_after_F6`），且 23 项矩阵全部通过。[专项输出](<G:/test/repair-242/melodyne-f6-separation041/clicks/native-note-click-23ba08032cd84f5cabb01086aecfd9e1/verification.txt>) · [矩阵](<G:/test/repair-242/f6-final-regression042/matrix/matrix.json>)。合成器和两首交付工程不在本次编辑范围内。
