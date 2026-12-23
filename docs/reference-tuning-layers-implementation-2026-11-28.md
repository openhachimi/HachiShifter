# Hachi 参考轨／调音轨当前实现

## 当前契约

GUI 导入 UST、USTX、MIDI 的每个 Hachi 声部都建立两层：

- `scoreReferenceOnly=true, compose=false`：保留导入音符、歌词、时间和原始分数值；只读、不可编辑、不发声、不进入自动选材。
- `compose=true, scoreReferenceOnly=false, referenceTrackId=<参考轨>`：空的可编辑调音轨；素材选择、自动选材、音高编辑和后续渲染目标都落在这里。

参考轨不会因调音轨的素材提交、撤销或自动选材而改变。自动选材预览以 `reference-target:` 身份读取参考轨，确认时通过配对投影一次提交到调音轨。

## UI 证据

- [真实 Main UI 截图](<G:/test/repair-242/reference-import-ui079/main-auto-material-19beefb10026481da6c49504d2d53603/preview.png>)
- [真实 UI verification](<G:/test/repair-242/reference-import-ui079/main-auto-material-19beefb10026481da6c49504d2d53603/verification.txt>)：参考/调音分层、参考字节不变、素材仅提交到配对调音轨、USTX 异步导入、纯 MIDI 与带歌词 MIDI 行为均 PASS。
- 轨道列表标记「只读参考谱」，参考行的混音和合成控件隐藏。参考片段的拖动、跨轨移入移出、裁剪、分割、增益和分析写入受 Model 保护。
- [真实 Main1 钢琴窗叠加](<G:/test/repair-242/main1-waveforms089/01-open-reference-over-tuning.png>) · [移调后](<G:/test/repair-242/main1-waveforms089/02-tuning-note-moved.png>) · [隐藏参考谱](<G:/test/repair-242/main1-waveforms089/03-reference-closed.png>)
- 导入保留空声部，钢琴窗默认聚焦首个有音符的声部所配对的调音轨。空 UST／USTX 声部不会触发自动选材提示。[真实 tt11 导入验证](<G:/test/repair-242/reference-focus102/main-auto-material-ui/main-auto-material-601433e5214b48469b9a3d0d7613207e/verification.txt#L132>)
- GUI 的整文件 MIDI、单声部 MIDI、同步 UST 和异步 USTX 导入都在临时模型中完成参考／调音分层。每次导入用一个工程事务发布，用一次撤销恢复导入前状态。[导入和撤销验证](<G:/test/repair-242/score-import113/main-auto-material-02f99f05c99841879b7047220666186d/verification.txt>)
- 导入生成的配对由原始声部确定。手动配对菜单排除只读谱面，Model 拒绝将已配对的调音轨改绑到其他轨道。[配对保护验证](<G:/test/repair-242/score-pair114/reference-tuning-layers/verification.txt#L12>)
- MCP 的 MIDI、UST 导入及 MIDI 打开复用同一分层方法。MIDI 打开失败时保留当前工程。[MCP 导入验证](<G:/test/repair-242/score-import115/mcp-verification.json>)
- 桌面文件拖入识别 UST、USTX 和 MIDI。[拖入识别验证](<G:/test/repair-242/score-drop116/matrix/matrix.json>)
- [31 项当前构建回归](<G:/test/repair-242/separation-menu117/matrix.json>)

## 边界

当前证据覆盖真实 Main UI 的导入与自动选材流程；低层 `ProjectModel::addUstFile` / `addMidiFile` 仍是原始解析器入口，生产 GUI 通过 `MainComponent` 的 staged import/layering 统一建立两层。已有 HJPX 不被隐式迁移。Score reference 与真实音频 `referenceOnly` 角色仍是不同概念。
