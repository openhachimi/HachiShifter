# Melodyne 分割类型：当前实现边界

当前实现了有限的 Separation Type 路径：

- F6 进入音符分割工具；再次 F6 进入 Separation Type 子工具；
- 在相邻边界双击可在 soft/hard 之间切换；
- soft→hard 一次 undo；若该边界曾是 soft，hard→soft 可恢复；无 soft provenance 的 hard 边界拒绝恢复；
- 软分割改为硬分割后，工程会保存该边界两侧的音符 ID。恢复软分割要求两个 ID 互相匹配。旧工程如果只有音符级标记，无法确定原来的边界，保留现有硬分割。

F6 支持在同一个绝对时间切开选中的重叠音符：双击其中一个音符的音身，覆盖该时刻的选中音符一并分割，一次撤销恢复。如果其中一项受素材或连接保护，整批不提交。此手势对应 [Melodyne 的重叠音符分割](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolSeparations_2?env=standAlone#chapter-2)。[手势验证](<G:/test/repair-242/separation-batch119/native-note-clicks/native-note-click-cbc1add064bd4953842e73181f37bec5/verification.txt#L32-L34>) · [31/31 回归](<G:/test/repair-242/separation-batch119/matrix.json>)

F6 也支持多选删除分割线：选中分割线左侧的音符，双击其中一处分割线，即可尝试移除这些音符末尾的分割线。只有满足既有同源连续合并条件的分割线才能移除；任一参与边界无法合并，整批不写入。一次撤销恢复所有边界。[钢琴窗手势验证:34–37](<G:/test/repair-242/separation-remove121/gestures/native-note-click-7c2cb5d768de4f74b6fbdb7b18895bd4/verification.txt#L34-L37>)

Trill 分割已实现：在 Note Separation 工具下从音符右键菜单执行「按颤音峰谷分割音符」，按已有 pitch contour 的有声局部峰谷切开，受保护素材/连接/参考轨不参与，全部切点在一个事务内提交、一次撤销恢复。[Trill 验证](<G:/test/repair-242/trill-test125/workflow/melodyne-workflow.txt#L30>)。多选移动分割线已实现：拖动任一处分割线时，所有选中音符的对应边界同向移动相同增量，一次撤销。[批量移动验证](<G:/test/repair-242/separation-batch119/matrix.json>)。圆滑/硬切换、过渡检查器（`transition.inspector` 分组 + source middle 对话框，截图 [transition-inspector.png](<G:/test/repair-242/transition-inspector127/transition/transition-inspector.png>)）均已提供。仍缺少：自动 tonal-center 重算、独立的 Melodyne 式过渡曲线面板，以及 `retyping_a_group_endpoint_never_leaves_a_dangling_bridge` 这一既有失败断言。F6 支持在同一原生片段内拖动相邻音符的分割线。拖动时显示位置引导线，两端总范围保持不变，松手后一次提交。原位点击、Escape、切换轨道和切换工具均不创建撤销记录。涉及登记素材、过渡音、连接或虚拟组的分割线需要单独的素材时间映射处理，目前会拒绝移动。跨片段及复合片段的分割线移动也尚未支持。

[素材保护验证](<G:/test/repair-242/separation-material108/melodyne-workflow/melodyne-workflow.txt#L26>) · [最新 31/31 回归](<G:/test/repair-242/separation-material108/matrix.json>)

[钢琴窗手势测试](<G:/test/repair-242/separation-gesture112/native-note-clicks/native-note-click-d8ade093d44f4f5fbb962132e2f788e3/verification.txt#L29>)验证连续按两次 F6、双击转为硬分割和再次双击恢复。[工程测试](<G:/test/repair-242/separation-gesture112/melodyne-workflow/melodyne-workflow.txt#L23>)覆盖重新打开后的恢复与相邻边界的独立性。
