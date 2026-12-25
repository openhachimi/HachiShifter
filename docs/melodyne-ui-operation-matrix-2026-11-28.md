# Melodyne UI 操作矩阵（当前构建）

## 已验证

| 操作 | 当前映射 | 证据 |
|---|---|---|
| F1 | Main Tool | `NativeNoteClickInteractionSmoke` |
| F2 | Pitch Centre → Modulation → Drift 循环 | `NativeNoteClickInteractionSmoke` |
| F3 | Formant Tool | `NativeNoteClickInteractionSmoke` |
| F4 | Amplitude Tool | `NativeNoteClickInteractionSmoke` |
| F6 | 音符分割。再次按 F6 进入分割类型。两个工具也可从「编辑」菜单切换 | [菜单切换验证](<G:/test/repair-242/separation-menu117/main-auto-material-ui/main-auto-material-b34a29ea926340cba7c8220e0a1e4c04/verification.txt#L9>) |
| Pitch Grid | Chromatic / Scale / Chord / No Snap | `NativeNoteClickInteractionSmoke` |
| Alt | 保留细偏移、绕过吸附 | `NativeNoteClickInteractionSmoke` |
| Reference Pitch | 菜单、对话框、持久化、单次撤销 | `NativeNoteClickInteractionSmoke` |
| Local Monitor | 背景双击、焦点轨、切轨取消、普通播放隔离 | `EditingMixMenuSmoke`、`EditingMixAudioSmoke` |
| 参考轨 | 只读 ghost/blob；不可进入普通 note hit；真实音频参考 blob 可角色交换 | layered Main UI / role-swap evidence |

## 明确为 Hachi 独创扩展

- Hachi 的本地监听保留三档混音与连续推子。

## 尚未完成或与 Melodyne 不同

- Hachi 原生音符在 F1 主工具下使用中央双击吸附到当前音高网格，Alt 保留细偏移。符合条件的上缘双击插入分割。原生音符的中央双击保持时间位置。先行量对齐可从原生音符右键菜单执行。[主工具与菜单测试](<G:/test/repair-242/main-tool111/native-note-clicks/native-note-click-a47200d24ff84d98ab3c8f9a26d3a73b/verification.txt#L8>)
- 音符分割工具与分割类型工具是工具栏上的普通工具按钮（与 F1/F6/编辑菜单同一 Tool 状态，刷新时会把工具行同步到当前工具），不再只能通过快捷键或菜单到达。F6 仍可循环两个工具。[工具栏断言](<G:/test/repair-242/toolbar-final134/matrix/main-auto-material-ui/main-auto-material-1707544cc4e04fbab9ae5449b15038be/verification.txt#L10>)
- F6 支持在同一时刻切开选中的重叠音符，支持批量删除选中音符末尾满足同源合并条件的分割线，也支持多选移动分割线（同向等量、一次撤销）。Trill 分割已从 Note Separation 右键菜单提供。Transition Inspector 目前是右键「Transition Inspector」分组加 source middle 对话框，不是独立停靠面板。
- 虚拟路由的端点音符不能被改型为过渡音（模型与右键菜单同时拒绝），只有内部成员可以成为单一半桥。
- Reference Pitch 尚未统一通用音高轴及所有 legacy backend 的 A4 换算。
- 尚未生成覆盖所有工具的真实桌面声卡截图；现有截图是实际 Main 自动选材窗口及组件快照。

## 当前证据

- [102 项 Melodyne/Native 手势验证](<G:/test/repair-242/melodyne-ui-matrix080/native-note-click-7668d7caf5974a02801925aed22b5243/verification.txt>)
- [Main1 钢琴窗，参考谱与调音叠加](<G:/test/repair-242/main1-waveforms089/01-open-reference-over-tuning.png>)、[移调后](<G:/test/repair-242/main1-waveforms089/02-tuning-note-moved.png>)、[隐藏参考谱](<G:/test/repair-242/main1-waveforms089/03-reference-closed.png>)。截图等待可见区源波形加载完成。[截图检验](<G:/test/repair-242/main1-waveforms089/verification.txt>)
- 「视图 → 显示参考轨谱面」控制灰色谱面，可逆并保存显示偏好。[菜单验证](<G:/test/repair-242/score-reference-view088/engine-view-capabilities/engine-view-capabilities.txt#L22>)
- [自动选材预览面板](<G:/test/repair-242/reference-import-ui079/main-auto-material-19beefb10026481da6c49504d2d53603/preview.png>)
- [29 项当前构建回归](<G:/test/repair-242/reference-clip-edit096/matrix.json>)包含导入、右键放置、分割和裁剪。[参考片段专项](<G:/test/repair-242/reference-clip-edit096/matrix/reference-tuning-layers/verification.txt#L15>)覆盖同轨移动、跨轨拖放、混选、分割、裁剪和分析写入。
