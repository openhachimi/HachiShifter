# Melodyne 操作对照：本地编辑监听

## 参考行为与当前缺口

[官方 Multitrack Editing：The Editing Mix Fader](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_Multitrack_ARA?env=standAlone#chapter-7) 将编辑监听与主传输分开：左端仅编辑轨，中点再加灰色参考轨，右端再加其余 Melodyne 轨。从音符编辑器启动是本地播放，从 DAW 启动听完整编曲。这三个状态对应「轨道 → 本地编辑试听」的三个入口；主工具下双击音符编辑区空白也能从点击位置开始，用本次会话最近的混音位置。同一子菜单的「调节试听混音」已提供连续推子；角色互换仍未接入。

[轨道配对](<../juce/src/ProjectModel.cpp#L2268>)仍只存关系、不改变普通播放；[显式本地入口](<../juce/src/MainComponent.cpp#L4083>)改用单独的试听传输状态。正常准备会按 mute/solo/当前选轨排除素材参考；符合条件的明确配对参考由 worker 单独预读，不进入普通渲染缓存、重叠归一化或导出。若参考未准备、需合成或超出预算，不猜作干声。

## 首版边界

- 明确启动本地监听；空格与普通导出保持原路径。监听位置和当前编辑焦点为临时状态，不写歌曲、不产生撤销。
- 优先复用已准备的音频；原规则排除的配对参考只在确认真实直读素材且有明确本地监听请求时准备。静音、solo 和只读谱面守卫仍有效。不把未知处理链降为干声，不拿谱面参考当参考音频。
- 左/中/右分别验证编辑、配对、其余；还要用普通播放和导出做双对照，证明临时参考不被写入成品。背景双击在音符、接缝和参数手势之后派发，不能代替素材双击写入；角色互换和多编辑轨仍待做。

MLD5 开发基线 `87E8E3CC…` 在开始监听改动前通过 [23 项回归](<G:/test/repair-242/mld5-grid-ui033/matrix/matrix.json>)。首版本地监听构建 `3AC6DFEB…` 已通过 [五个位置、普通播放、静音与导出隔离的音频回调检查](<G:/test/repair-242/editing-monitor-menu036/results/verification.txt>)；同一构建 [两旧工程普通整曲导出逐字节一致](<G:/test/repair-242/editing-monitor-menu036/regression.json>)。构建 `9A9D8608…` 进一步通过 [实际 Main 菜单构建、命令派发及回调 PCM](<G:/test/repair-242/editing-monitor-ui037/results/verification.txt>)：停止清除待启动请求，切轨终止旧试听而非跌回完整混音，非编辑轨不能派发，工程指纹与 revision 不变。[同构建回归](<G:/test/repair-242/editing-monitor-ui037/regression.json>) 两首整曲 PCM 仍逐字节一致。构建 `46EBCB49…` 的[真实编辑器手势专项](<G:/test/repair-242/editing-monitor-gesture038/results/verification.txt#L7-L11>)通过：空白双击从指针时刻开始并沿用上次混音；键盘区及带修饰键的双击不触发；项目不变。相同构建的本地 PCM、Melodyne 工作流、原生上下文及参考层专项均通过。构建 `8C4FEADC…` 的[连续推子专项](<G:/test/repair-242/editing-monitor-fader039/results/verification.txt#L7-L13>)从菜单打开真实控件，在播放中从 1 调到 .25：下一块 PCM 即变为编辑轨 + 半参考，播放头连续，准备代数不变，背景双击沿用该位置。普通导出隔离、Melodyne 工作流、原生上下文和参考层复测通过。此为离线组件级验证，不等于桌面鼠标/声卡听验；未修改两首工程、未部署。
