# 273 · 原生调音工具栏与显示开关

左侧三枚图标：调音、拼接、设定（原素材标注扳手）。扳手针对所选素材，未保存时沿用原保存确认。拼接模式只允许可用的指针、分割、分割类型和连接操作。

点击图标使用组内上一次选择。点击右下角小三角、按住约 280 毫秒或往下拖，可展开纵向图标列；悬停显示名称，点选或拖到目标后松开。Esc 取消，弹层内可用上下键和回车。绘制和标点保留原右键选项。切换工具不提交音乐修改。

| 组 | 内容 |
|---|---|
| F1 | 主工具、自由绘制、直线、音高标点 |
| F2 | 音高中心、起伏、漂移；重复按键循环 |
| F3 | 共振峰 |
| F4 | 音量包络；音量、呼吸、张力切换参数滑块 |
| F5 | 时间、时间锚点、起音；重复按键循环前三项。裁剪单独从图标列选择 |
| F6 | 分割、分割类型；连接/分离从图标列选择 |

右侧“更多”保留连接、交叉淡化及曲线类型、高级包络、颤音、预设及算法相关操作，依轨道和选区可用性显示。工具组只改变已有入口，不新增合成算法。参考官方手册：[主工具](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolMain?env=standAlone)、[音高](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolPitch_2?env=standAlone)、[时间](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolTiming_2?env=standAlone)、[分割](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolSeparations_2?env=standAlone)。图形来自 Hachi 现有图标与自绘扩展。

## 视图

原谱框默认关，独立于“显示参考轨谱面”。前者是不可拖动的轮廓，优先音符的导入基线；整轨无基线时才取明确配对的只读参考谱。后者控制参考轨背景及其快捷操作。旧版会误存详细视图，首次启用新图层偏好时恢复简洁模式，随后按保存的开关显示。音符边框、音量包络、原音高线在简洁与详细模式下分别记忆。选中和裁剪仍有必要的操作边框。气声虚线依赖音高线；优先显示渲染波形依赖显示波形。跟随播放保留在播放栏。

验证：`--smoke-splice-editor OUT` 配合 `HACHI_SPLICE_FIXTURE` 检查真实画面与输入，`--smoke-engine-view-capabilities OUT` 检查菜单和偏好，`--smoke-gui198-layout OUT` 检查不同语言、主题、窗口与侧栏。旧版 `--smoke-track-pitch-scope` 与本轮视图版均有四项既有直线批量编辑与撤销断言失败，非工具栏验证通过项。
